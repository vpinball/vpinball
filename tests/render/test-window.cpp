// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "renderer/Window.h"

#include "core/player.h"
#include "parts/pintable.h"
#include "plugins/MsgPluginManager.h"
#include "renderer/Renderer.h"
using namespace MsgPI;

#include "doctest.h"

TEST_CASE("VR output window")
{
   // The playfield window used in VR is a headless output (no SDL window): it must always report
   // being focused and visible so that the player does not pause when the desktop display loses
   // focus (e.g. another person using the computer while playing in VR)
   VPX::Window wnd(1920, 1080);
   CHECK(wnd.GetCore() == nullptr);
   CHECK(wnd.IsFocused());
   CHECK(wnd.IsVisible());
   CHECK(!wnd.IsMinimized());
}

TEST_CASE("OS windows are reused across player sessions [render]")
{
   ResetVPX();

#if defined(ENABLE_BGFX) // See the rendering backend note in the in-place switch test
   g_settingsService.GetAppSettings().SetPlayer_GfxBackend("Vulkan"s, false);
#endif

   CComObject<PinTable>* table;
   CComObject<PinTable>::CreateInstance(&table);
   table->AddRef(); // Reference owned by the test
   TestFileFeedback feedback;
   CHECK(SUCCEEDED(table->LoadGameFromFilename(GetAssetPath() / "test000-default-table.vpx", feedback)));
   table->GetSettings().SetWindow_Mode(VPXWindowId::VPXWINDOW_Backglass, VPX::RenderOutput::OM_WINDOW, true);
   table->GetSettings().SetWindow_Width(VPXWindowId::VPXWINDOW_Backglass, 320, true);
   table->GetSettings().SetWindow_Height(VPXWindowId::VPXWINDOW_Backglass, 240, true);
   table->GetSettings().SetWindow_WndX(VPXWindowId::VPXWINDOW_Backglass, 64, true);
   table->GetSettings().SetWindow_WndY(VPXWindowId::VPXWINDOW_Backglass, 48, true);

   VPX::Window* playfieldWindow = nullptr;
   VPX::Window* backglassWindow = nullptr;
   SDL_Window* playfieldCoreWindow = nullptr;
   SDL_Window* backglassCoreWindow = nullptr;
   int initialBackglassX = 0;
   int initialBackglassY = 0;
   {
      LoadProgress loadProgress;
      auto player = std::make_unique<Player>(table, Player::PlayMode::Play, loadProgress);
      playfieldWindow = player->m_playfieldWnd;
      playfieldCoreWindow = playfieldWindow->GetCore();
      if (player->m_backglassOutput.GetMode() == VPX::RenderOutput::OM_WINDOW)
      {
         backglassWindow = player->m_backglassOutput.GetWindow();
         backglassCoreWindow = backglassWindow->GetCore();
         CHECK(backglassWindow->GetPixelWidth() == 320);
         if (backglassWindow->IsPositioningSupported())
         {
            SDL_GetWindowPosition(backglassCoreWindow, &initialBackglassX, &initialBackglassY);
            SDL_SetWindowPosition(backglassCoreWindow, initialBackglassX + 32, initialBackglassY + 24); // Simulate a live drag
            SDL_SyncWindow(backglassCoreWindow);
            int movedX, movedY;
            SDL_GetWindowPosition(backglassCoreWindow, &movedX, &movedY);
            CHECK(movedX == initialBackglassX + 32);
            CHECK(movedY == initialBackglassY + 24);
         }

         // Exercise the difficult reuse case: the next session must be able to reconfigure a shared
         // fullscreen window that stayed visible back to its windowed layout.
         backglassWindow->Show();
         SDL_SetWindowFullscreen(backglassCoreWindow, true);
         SDL_SyncWindow(backglassCoreWindow);
         CHECK((SDL_GetWindowFlags(backglassCoreWindow) & SDL_WINDOW_FULLSCREEN) != 0);
      }
   }
   int persistedBackglassX = 0;
   int persistedBackglassY = 0;
   uint64_t persistedBackglassRevision = 0;
   bool checkPersistedPosition = false;
   {
      LoadProgress loadProgress;
      auto player = std::make_unique<Player>(table, Player::PlayMode::Play, loadProgress);
      CHECK(player->m_playfieldWnd == playfieldWindow);
      CHECK(player->m_playfieldWnd->GetCore() == playfieldCoreWindow);
      if (backglassWindow != nullptr)
      {
         CHECK((SDL_GetWindowFlags(backglassCoreWindow) & SDL_WINDOW_FULLSCREEN) == 0);
         CHECK(player->m_backglassOutput.GetWindow() == backglassWindow);
         CHECK(player->m_backglassOutput.GetWindow()->GetCore() == backglassCoreWindow);
         CHECK(player->m_backglassOutput.GetWindow()->GetPixelWidth() == 320);
         if (backglassWindow->IsPositioningSupported())
         {
            int x, y;
            SDL_GetWindowPosition(backglassCoreWindow, &x, &y);
            CHECK(x == initialBackglassX);
            CHECK(y == initialBackglassY);

            // Persisting a live drag back to the window settings must not make the next session
            // reapply the layout (and recreate the swapchain) since the window is already in place.
            SDL_SetWindowPosition(backglassCoreWindow, initialBackglassX + 16, initialBackglassY + 8);
            SDL_SyncWindow(backglassCoreWindow);
            SDL_GetWindowPosition(backglassCoreWindow, &x, &y);
            SDL_Rect displayBounds;
            const SDL_DisplayID display = SDL_GetDisplayForWindow(backglassCoreWindow);
            if (display != 0 && SDL_GetDisplayBounds(display, &displayBounds))
            {
               const int storedX = backglassWindow->LogicalToPixel(x - displayBounds.x);
               const int storedY = backglassWindow->LogicalToPixel(y - displayBounds.y);
               if (displayBounds.x + backglassWindow->PixelToLogical(storedX) == x && displayBounds.y + backglassWindow->PixelToLogical(storedY) == y)
               {
                  table->GetSettings().SetWindow_WndX(VPXWindowId::VPXWINDOW_Backglass, storedX, true);
                  table->GetSettings().SetWindow_WndY(VPXWindowId::VPXWINDOW_Backglass, storedY, true);
                  persistedBackglassX = x;
                  persistedBackglassY = y;
                  persistedBackglassRevision = backglassWindow->GetConfigurationRevision();
                  checkPersistedPosition = true;
               }
            }
         }
      }
   }
   if (checkPersistedPosition)
   {
      LoadProgress loadProgress;
      auto player = std::make_unique<Player>(table, Player::PlayMode::Play, loadProgress);
      CHECK(player->m_backglassOutput.GetWindow() == backglassWindow);
      CHECK(backglassWindow->GetConfigurationRevision() == persistedBackglassRevision);
      int x, y;
      SDL_GetWindowPosition(backglassCoreWindow, &x, &y);
      CHECK(x == persistedBackglassX);
      CHECK(y == persistedBackglassY);
   }

   if (backglassWindow != nullptr)
   {
      // A fullscreen output may be hidden while its table disables it, then enabled again by the next
      // table without any window setting change. Hiding leaves fullscreen to keep the hidden window
      // reconfigurable, so showing it must restore its configured fullscreen state.
      table->GetSettings().SetWindow_FullScreen(VPXWindowId::VPXWINDOW_Backglass, VPX::Window::WindowMode::BorderlessFullscreen, true);
      backglassWindow->Configure(table->GetSettings(), false, 0, 0, false, true);
      backglassWindow->Show(false);
      CHECK((SDL_GetWindowFlags(backglassCoreWindow) & SDL_WINDOW_FULLSCREEN) == 0);
      backglassWindow->Show();
      SDL_SyncWindow(backglassCoreWindow);
      CHECK((SDL_GetWindowFlags(backglassCoreWindow) & SDL_WINDOW_FULLSCREEN) != 0);
      backglassWindow->Show(false);
   }

   table->Release();
}

TEST_CASE("Output window visibility is preserved across player sessions [render]")
{
   ResetVPX();

#if defined(ENABLE_BGFX)
   g_settingsService.GetAppSettings().SetPlayer_GfxBackend("Vulkan"s, false);
#endif

   CComObject<PinTable>* table;
   CComObject<PinTable>::CreateInstance(&table);
   table->AddRef(); // Reference owned by the test
   TestFileFeedback feedback;
   CHECK(SUCCEEDED(table->LoadGameFromFilename(GetAssetPath() / "test000-default-table.vpx", feedback)));
   table->GetSettings().SetWindow_Mode(VPXWindowId::VPXWINDOW_Backglass, VPX::RenderOutput::OM_WINDOW, true);

   VPX::Window* playfieldWindow = nullptr;
   VPX::Window* backglassWindow = nullptr;
   {
      LoadProgress loadProgress;
      auto player = std::make_unique<Player>(table, Player::PlayMode::Play, loadProgress);
      playfieldWindow = player->m_playfieldWnd;
      backglassWindow = player->m_backglassOutput.GetWindow();
      REQUIRE(playfieldWindow != nullptr);
      REQUIRE(backglassWindow != nullptr);
      backglassWindow->Show();
      CHECK(playfieldWindow->IsVisible());
      CHECK(backglassWindow->IsVisible());
   }

   CHECK(playfieldWindow->IsVisible());
   CHECK(backglassWindow->IsVisible());

   {
      LoadProgress loadProgress;
      auto player = std::make_unique<Player>(table, Player::PlayMode::Play, loadProgress);
      CHECK(player->m_playfieldWnd == playfieldWindow);
      CHECK(player->m_backglassOutput.GetWindow() == backglassWindow);
   }

   CHECK(playfieldWindow->IsVisible());
   CHECK(backglassWindow->IsVisible());

   table->Release();
}

namespace
{

constexpr int transitionPatternWidth = 64;
constexpr int transitionPatternHeight = 64;
uint32_t transitionPattern[transitionPatternWidth * transitionPatternHeight];

int MSGPIAPI TransitionCheckerRender(VPXRenderContext2D* ctx, void* context)
{
   const VPXTexture tex = *static_cast<VPXTexture*>(context);
   ctx->DrawImage(ctx, tex, 1.f, 1.f, 1.f, 1.f, 0.f, 0.f, (float)transitionPatternWidth, (float)transitionPatternHeight, 0.f, 0.f, 0.f, 0.f, 0.f, ctx->srcWidth, ctx->srcHeight);
   return 1;
}

double MeanAdjacentLumaDelta(const BaseTexture& bmp, const int x0, const int y0, const int x1, const int y1)
{
   const uint8_t* const data = static_cast<const uint8_t*>(bmp.datac());
   const unsigned int bytesPerPixel = bmp.pitch() / bmp.width();
   double sum = 0.;
   size_t count = 0;
   for (int y = y0; y < y1; y++)
      for (int x = x0; x + 1 < x1; x++)
      {
         const uint8_t* const rgb0 = data + y * bmp.pitch() + x * bytesPerPixel;
         const uint8_t* const rgb1 = rgb0 + bytesPerPixel;
         const double luma0 = (rgb0[0] + rgb0[1] + rgb0[2]) / 3.;
         const double luma1 = (rgb1[0] + rgb1[1] + rgb1[2]) / 3.;
         sum += fabs(luma1 - luma0);
         count++;
      }
   return count == 0 ? 0. : sum / count;
}

struct HighFrequencyTile
{
   double energy = 0.;
   int x = 0;
   int y = 0;
   int size = 64;
};

HighFrequencyTile FindHighFrequencyTile(const BaseTexture& bmp)
{
   HighFrequencyTile best;
   for (int y = 0; y + best.size <= (int)bmp.height(); y += best.size)
      for (int x = 0; x + best.size <= (int)bmp.width(); x += best.size)
      {
         const double energy = MeanAdjacentLumaDelta(bmp, x, y, x + best.size, y + best.size);
         if (energy > best.energy)
            best = { energy, x, y, best.size };
      }
   return best;
}

double MeanLuma(const BaseTexture& bmp)
{
   const uint8_t* const data = static_cast<const uint8_t*>(bmp.datac());
   const unsigned int bytesPerPixel = bmp.pitch() / bmp.width();
   double sum = 0.;
   for (unsigned int y = 0; y < bmp.height(); y++)
      for (unsigned int x = 0; x < bmp.width(); x++)
      {
         const uint8_t* const rgb = data + y * bmp.pitch() + x * bytesPerPixel;
         sum += (rgb[0] + rgb[1] + rgb[2]) / 3.;
      }
   return sum / (static_cast<double>(bmp.width()) * bmp.height());
}

void MeanColor(const BaseTexture& bmp, const int x0, const int y0, const int x1, const int y1, double mean[3])
{
   const uint8_t* const data = static_cast<const uint8_t*>(bmp.datac());
   const unsigned int bytesPerPixel = bmp.pitch() / bmp.width();
   mean[0] = mean[1] = mean[2] = 0.;
   size_t count = 0;
   for (int y = y0; y < y1; y++)
      for (int x = x0; x < x1; x++)
      {
         const uint8_t* const rgb = data + y * bmp.pitch() + x * bytesPerPixel;
         mean[0] += rgb[0];
         mean[1] += rgb[1];
         mean[2] += rgb[2];
         count++;
      }
   if (count != 0)
      for (int channel = 0; channel < 3; channel++)
         mean[channel] /= static_cast<double>(count);
}

std::filesystem::path WriteColorGradeLUT()
{
   const std::shared_ptr<BaseTexture> lut = BaseTexture::Create(256, 16, BaseTexture::SRGB);
   for (int g = 0; g < 16; g++)
      for (int b = 0; b < 16; b++)
         for (int r = 0; r < 16; r++)
         {
            uint8_t* const texel = static_cast<uint8_t*>(lut->data()) + g * lut->pitch() + (b * 16 + r) * 3;
            texel[0] = static_cast<uint8_t>((r * 17) / 4); // Strong first-channel attenuation, making LUT application unambiguous
            texel[1] = static_cast<uint8_t>(g * 17);
            texel[2] = static_cast<uint8_t>(b * 17);
         }
   const std::filesystem::path path = GetTestTmpDir() / "embedded-output-colorgrade-lut.png";
   REQUIRE(lut->Save(path));
   return path;
}

void CheckStaleContentCleared(const std::filesystem::path& sharpPath, const std::filesystem::path& clearedPath, const string& name)
{
   INFO(name);
   const std::shared_ptr<BaseTexture> sharp = BaseTexture::CreateFromFile(sharpPath);
   const std::shared_ptr<BaseTexture> cleared = BaseTexture::CreateFromFile(clearedPath);
   REQUIRE(sharp != nullptr);
   REQUIRE(cleared != nullptr);
   REQUIRE(sharp->width() == cleared->width());
   REQUIRE(sharp->height() == cleared->height());
   // The sharp capture must hold high frequency content, proving the window was showing the first session
   const HighFrequencyTile tile = FindHighFrequencyTile(*sharp);
   INFO("tile ", tile.x, ',', tile.y, " sharp energy ", tile.energy);
   CHECK(tile.energy > 10.);
   // The window must be cleared once the new session has taken over without rendering to it
   const double clearedLuma = MeanLuma(*cleared);
   INFO("cleared mean luma ", clearedLuma);
   CHECK(clearedLuma < 1.);
}

} // namespace

#if defined(ENABLE_BGFX)
TEST_CASE("Continuously updated ancillary textures have stable GPU memory [render]")
{
   ResetVPX();
   const char* const testBackend = SDL_GetEnvironmentVariable(SDL_GetEnvironment(), "VPX_TEST_GFX_BACKEND");
   g_settingsService.GetAppSettings().SetPlayer_GfxBackend(testBackend != nullptr ? testBackend : "Default"s, false);

   struct DynamicTextureState
   {
      VPXTexture texture = nullptr;
      AncillaryRendererDef renderer {};
      vector<uint32_t> pixels;
      int texWidth = 0;
      int texHeight = 0;
      bool registered = false;
   };
   struct MemoryTestState
   {
      DynamicTextureState textures[4];
      int64_t firstTotal = 0;
      int64_t lastTotal = 0;
      int64_t first[bgfx::MemoryType::Count] = {};
      int64_t last[bgfx::MemoryType::Count] = {};
   } state;
   static constexpr int textureSizes[][2] = { { 256, 64 }, { 1280, 720 }, { 640, 360 }, { 1280, 720 } };
   static const char* const rendererIds[] = { "DynamicTextureMemoryTest0", "DynamicTextureMemoryTest1", "DynamicTextureMemoryTest2", "DynamicTextureMemoryTest3" };
   for (int i = 0; i < 4; i++)
   {
      state.textures[i].texWidth = textureSizes[i][0];
      state.textures[i].texHeight = textureSizes[i][1];
      state.textures[i].pixels.resize(static_cast<size_t>(textureSizes[i][0]) * textureSizes[i][1]);
   }

   CComObject<PinTable>* table;
   CComObject<PinTable>::CreateInstance(&table);
   table->AddRef();
   TestFileFeedback feedback;
   REQUIRE(SUCCEEDED(table->LoadGameFromFilename(GetAssetPath() / "test000-default-table.vpx", feedback)));
   table->GetSettings().SetPlayer_SyncMode(static_cast<int>(VideoSyncMode::VSM_NONE), true);
   table->GetSettings().SetPlayer_MaxFramerate(0.f, true);
   table->GetSettings().SetWindow_Width(VPXWindowId::VPXWINDOW_Playfield, 320, true);
   table->GetSettings().SetWindow_Height(VPXWindowId::VPXWINDOW_Playfield, 240, true);
   table->GetSettings().SetWindow_Mode(VPXWindowId::VPXWINDOW_Backglass, VPX::RenderOutput::OM_WINDOW, true);
   table->GetSettings().SetWindow_Width(VPXWindowId::VPXWINDOW_Backglass, 320, true);
   table->GetSettings().SetWindow_Height(VPXWindowId::VPXWINDOW_Backglass, 240, true);

   msgpi_msg_callback onPrepareFrame = [](const unsigned int msgId, void* context, void* msgData)
   {
      MemoryTestState* state = reinterpret_cast<MemoryTestState*>(context);
      Player* const player = g_pplayer;
      int updateOrder[4] = { 0, 1, 2, 3 };
      uint32_t updateRandom = player->m_overall_frames * 1664525u + 1013904223u;
      for (int n = 3; n > 0; n--)
      {
         updateRandom = updateRandom * 1664525u + 1013904223u;
         const int swapWith = static_cast<int>(updateRandom % static_cast<uint32_t>(n + 1));
         std::swap(updateOrder[n], updateOrder[swapWith]);
      }
      const int updateCount = player->m_overall_frames < 2 ? 4 : 1 + static_cast<int>((updateRandom >> 8) % 4);
      for (int orderIndex = 0; orderIndex < updateCount; orderIndex++)
      {
         const int i = updateOrder[orderIndex];
         DynamicTextureState& textureState = state->textures[i];
         if (textureState.texture == nullptr)
         {
            player->m_pluginAPI.getAPI().UpdateTexture(&textureState.texture, textureState.texWidth, textureState.texHeight, VPXTEXFMT_sRGBA8, textureState.pixels.data());
            textureState.renderer = { rendererIds[i], "Dynamic Texture Memory Test", "Dynamic texture memory test", &textureState.texture, TransitionCheckerRender };
            auto& backglassRenderers = player->m_ancillaryWndRenderers[VPXWindowId::VPXWINDOW_Backglass];
            if (!textureState.registered)
            {
               backglassRenderers.insert(backglassRenderers.begin(), textureState.renderer);
               textureState.registered = true;
            }
         }
         const size_t movingRow = static_cast<size_t>(player->m_overall_frames % textureState.texHeight) * textureState.texWidth;
         for (int x = 0; x < textureState.texWidth; x++)
            textureState.pixels[movingRow + x] = 0xFF000000u | static_cast<uint32_t>((x + player->m_overall_frames + i * 17) & 0xFF) << 16;
         const int updatePasses = (player->m_overall_frames + i) % 3 == 0 ? 2 : 1;
         for (int pass = 0; pass < updatePasses; pass++)
            player->m_pluginAPI.getAPI().UpdateTexture(&textureState.texture, textureState.texWidth, textureState.texHeight, VPXTEXFMT_sRGBA8, textureState.pixels.data());
      }
      if (player->m_overall_frames == 160 || player->m_overall_frames == 500)
      {
         const bgfx::Stats* stats = bgfx::getStats();
         int64_t* target = player->m_overall_frames == 160 ? state->first : state->last;
         int64_t& totalTarget = player->m_overall_frames == 160 ? state->firstTotal : state->lastTotal;
         totalTarget = stats->gpuMemoryUsed;
         for (int type = 0; type < bgfx::MemoryType::Count; type++)
            target[type] = stats->gpuMemoryUsedByType[type];
      }
      if (player->m_overall_frames >= 600)
         player->SetCloseState(Player::CS_STOP_PLAY);
   };

   LoadProgress loadProgress;
   auto player = std::make_unique<Player>(table, Player::PlayMode::Play, loadProgress);
   REQUIRE(player->m_backglassOutput.GetWindow() != nullptr);
   const unsigned int msgId = player->m_pluginManager.GetMsgAPI().GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_PREPARE_FRAME);
   player->m_pluginManager.GetMsgAPI().SubscribeMsg(player->m_pluginAPI.GetVPXEndPointId(), msgId, onPrepareFrame, &state);
   player->GameLoop();
   for (DynamicTextureState& textureState : state.textures)
      if (textureState.texture)
         player->m_pluginAPI.getAPI().DeleteTexture(textureState.texture);
   player->m_pluginManager.GetMsgAPI().UnsubscribeMsg(msgId, onPrepareFrame, &state);
   player->m_pluginManager.GetMsgAPI().ReleaseMsgID(msgId);

   // Not all backends report the total (e.g. Direct3D 11 only through NVAPI, OpenGL never), but textures and render targets are always
   // reported or estimated by type, and they are what grows when native textures churn
   INFO("GPU memory total: ", state.firstTotal, " -> ", state.lastTotal);
   if (state.firstTotal > 0 && state.lastTotal > 0)
      CHECK(state.lastTotal <= state.firstTotal + 16 * 1024 * 1024);
   REQUIRE(state.first[bgfx::MemoryType::Texture] >= 0);
   REQUIRE(state.last[bgfx::MemoryType::Texture] >= 0);
   static const char* const names[] = { "Texture", "RenderTarget", "Buffer", "UniformBuffer", "Staging", "SwapChain", "Internal" };
   for (int type = 0; type < bgfx::MemoryType::Count; type++)
   {
      if (state.first[type] < 0 || state.last[type] < 0) // Not reported by this backend
         continue;
      INFO(names[type], " memory: ", state.first[type], " -> ", state.last[type]);
      CHECK(state.last[type] <= state.first[type] + 4 * 1024 * 1024);
   }

   table->Release();
}
#endif

TEST_CASE("Ancillary window content is cleared when the next session does not render it [render]")
{
   ResetVPX();

#if defined(ENABLE_BGFX) // See the rendering backend note in the in-place switch test
   g_settingsService.GetAppSettings().SetPlayer_GfxBackend("Vulkan"s, false);
#endif

   for (int y = 0; y < transitionPatternHeight; y++)
      for (int x = 0; x < transitionPatternWidth; x++)
         transitionPattern[y * transitionPatternWidth + x] = ((x ^ y) & 1) ? 0xFFFFFFFFu : 0xFF000000u;

   CComObject<PinTable>* table;
   CComObject<PinTable>::CreateInstance(&table);
   table->AddRef(); // Reference owned by the test
   TestFileFeedback feedback;
   REQUIRE(SUCCEEDED(table->LoadGameFromFilename(GetAssetPath() / "test000-default-table.vpx", feedback)));
   table->GetSettings().SetWindow_Mode(VPXWindowId::VPXWINDOW_Backglass, VPX::RenderOutput::OM_WINDOW, true);
   table->GetSettings().SetWindow_Width(VPXWindowId::VPXWINDOW_Backglass, 320, true);
   table->GetSettings().SetWindow_Height(VPXWindowId::VPXWINDOW_Backglass, 240, true);

   const std::filesystem::path sharpBackglass = GetAssetPath() / "test-stale-sharp-backglass.png";
   const std::filesystem::path clearedBackglass = GetAssetPath() / "test-stale-cleared-backglass.png";

   // First session: render the checker pattern to the backglass window, capture it once stable, then drop
   // the renderer. The first frame without content presents a black clear instead: it is the only frame
   // presenting the window from then on, so the second capture is requested in the same prepare callback as
   // the removal, landing exactly on it (window screenshots only complete for a frame rendering the window)
   {
      struct RenderedState
      {
         VPXTexture texture = nullptr;
         AncillaryRendererDef backglassRenderer {};
         int phase = 0; // 0: settling, 1: sharp capture in flight, 2: renderer removed, clear capture in flight
         std::atomic<bool> sharpCompleted { false };
         std::atomic<bool> sharpSucceeded { false };
         std::atomic<bool> clearedCompleted { false };
         std::atomic<bool> clearedSucceeded { false };
      } state;

      msgpi_msg_callback onPrepareFrame = [](const unsigned int msgId, void* context, void* msgData)
      {
         RenderedState* state = reinterpret_cast<RenderedState*>(context);
         Player* const player = g_pplayer;
         if (state->texture == nullptr)
         {
            player->m_pluginAPI.getAPI().UpdateTexture(&state->texture, transitionPatternWidth, transitionPatternHeight, VPXTEXFMT_sRGBA8, transitionPattern);
            state->backglassRenderer = { "StaleContentTest", "Stale Content Test", "Stale content test pattern", &state->texture, TransitionCheckerRender };
            auto& backglassRenderers = player->m_ancillaryWndRenderers[VPXWindowId::VPXWINDOW_Backglass];
            backglassRenderers.insert(backglassRenderers.begin(), state->backglassRenderer);
         }

         if (player->m_overall_frames > 1000) // Bound the test if a capture never completes
         {
            player->SetCloseState(Player::CS_STOP_PLAY);
            return;
         }

         vector<VPX::Window*> windows { player->m_backglassOutput.GetWindow() };
         if (state->phase == 0)
         {
            if (player->m_overall_frames < 60 || player->m_renderer->IsTemporalAccumulationInProgress())
               return;
            state->phase = 1;
            player->m_renderer->m_renderDevice->CaptureScreenshot(
               windows, {}, { GetAssetPath() / "test-stale-sharp-backglass.png" },
               [state](bool success)
               {
                  state->sharpSucceeded = success;
                  state->sharpCompleted = true;
               },
               1);
            return;
         }

         if (state->phase == 1)
         {
            if (!state->sharpCompleted.load())
               return;
            state->phase = 2;
            auto& backglassRenderers = player->m_ancillaryWndRenderers[VPXWindowId::VPXWINDOW_Backglass];
            backglassRenderers.erase(
               std::remove_if(backglassRenderers.begin(), backglassRenderers.end(), [](const AncillaryRendererDef& renderer) { return strcmp(renderer.id, "StaleContentTest") == 0; }),
               backglassRenderers.end());
            player->m_renderer->m_renderDevice->CaptureScreenshot(
               windows, {}, { GetAssetPath() / "test-stale-cleared-backglass.png" },
               [state](bool success)
               {
                  state->clearedSucceeded = success;
                  state->clearedCompleted = true;
               },
               1);
            return;
         }

         if (state->clearedCompleted.load())
            player->SetCloseState(Player::CS_STOP_PLAY);
      };

      LoadProgress loadProgress;
      auto player = std::make_unique<Player>(table, Player::PlayMode::Play, loadProgress);
      REQUIRE(player->m_backglassOutput.GetWindow() != nullptr);
      const unsigned int msgId = player->m_pluginManager.GetMsgAPI().GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_PREPARE_FRAME);
      player->m_pluginManager.GetMsgAPI().SubscribeMsg(player->m_pluginAPI.GetVPXEndPointId(), msgId, onPrepareFrame, &state);
      player->GameLoop();
      if (state.texture)
         player->m_pluginAPI.getAPI().DeleteTexture(state.texture);
      player->m_pluginManager.GetMsgAPI().UnsubscribeMsg(msgId, onPrepareFrame, &state);
      player->m_pluginManager.GetMsgAPI().ReleaseMsgID(msgId);

      REQUIRE(state.sharpCompleted.load());
      CHECK(state.sharpSucceeded.load());
      REQUIRE(state.clearedCompleted.load());
      CHECK(state.clearedSucceeded.load());
   }

   CheckStaleContentCleared(sharpBackglass, clearedBackglass, "Backglass");

   // Second session, without any backglass renderer: it inherits the window still presenting the first
   // session's checker. The seeded rendered state makes the very first frame of the session (recorded
   // during construction, before the game loop) present the black clear validated above instead of
   // keeping the stale image. This can not be validated through a window screenshot: captures only
   // complete on frames presenting the window, the constructor frame is the only one presenting it,
   // and screenshot bookkeeping does not count it. The session is still run as a smoke test
   {
      LoadProgress loadProgress;
      auto player = std::make_unique<Player>(table, Player::PlayMode::Play, loadProgress);

      msgpi_msg_callback onPrepareFrame = [](const unsigned int msgId, void* context, void* msgData)
      {
         Player* const player = g_pplayer;
         if (player->m_overall_frames >= 10)
            player->SetCloseState(Player::CS_STOP_PLAY);
      };
      const unsigned int msgId = player->m_pluginManager.GetMsgAPI().GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_PREPARE_FRAME);
      player->m_pluginManager.GetMsgAPI().SubscribeMsg(player->m_pluginAPI.GetVPXEndPointId(), msgId, onPrepareFrame, nullptr);
      player->GameLoop();
      player->m_pluginManager.GetMsgAPI().UnsubscribeMsg(msgId, onPrepareFrame, nullptr);
      player->m_pluginManager.GetMsgAPI().ReleaseMsgID(msgId);
   }

   table->Release();
   ResetVPX();
}

TEST_CASE("Unclaimed embedded ancillary output keeps scene postprocessing [render]")
{
   ResetVPX();

#if defined(ENABLE_BGFX) // See the rendering backend note in the in-place switch test
   g_settingsService.GetAppSettings().SetPlayer_GfxBackend("Vulkan"s, false);
#endif

   CComObject<PinTable>* table;
   CComObject<PinTable>::CreateInstance(&table);
   table->AddRef(); // Reference owned by the test
   TestFileFeedback feedback;
   REQUIRE(SUCCEEDED(table->LoadGameFromFilename(GetAssetPath() / "test000-default-table.vpx", feedback)));

   // Place an embedded output over the flat saturated desktop backdrop, without any renderer claiming it.
   // It must not exist at all in the postprocessing: in particular, the table color grade must remain
   // continuous across its boundary instead of being redone without the LUT inside the rectangle.
   table->m_colorbackdrop = RGB(0x40, 0x80, 0xC0);
   REQUIRE(table->ImportImage(WriteColorGradeLUT(), "EmbeddedOutputColorGradeTest"s) != nullptr);
   table->m_imageColorGrade = "EmbeddedOutputColorGradeTest";
   constexpr int outputX = 1500;
   constexpr int outputY = 840;
   constexpr int outputW = 320;
   constexpr int outputH = 180;
   table->GetSettings().SetWindow_Mode(VPXWindowId::VPXWINDOW_Backglass, VPX::RenderOutput::OM_EMBEDDED, true);
   table->GetSettings().SetWindow_WndX(VPXWindowId::VPXWINDOW_Backglass, outputX, true);
   table->GetSettings().SetWindow_WndY(VPXWindowId::VPXWINDOW_Backglass, outputY, true);
   table->GetSettings().SetWindow_Width(VPXWindowId::VPXWINDOW_Backglass, outputW, true);
   table->GetSettings().SetWindow_Height(VPXWindowId::VPXWINDOW_Backglass, outputH, true);

   struct CaptureState
   {
      std::filesystem::path path;
      bool renderersCleared = false;
      bool captureRequested = false;
      std::atomic<bool> captureSucceeded { false };
      int logicalWidth = 0;
      int logicalHeight = 0;
   } state = { GetTestTmpDir() / "unclaimed-embedded-output.png" };
   msgpi_msg_callback onPrepareFrame = [](const unsigned int msgId, void* context, void* msgData)
   {
      CaptureState* const state = static_cast<CaptureState*>(context);
      Player* const player = g_pplayer;
      if (!state->renderersCleared)
      {
         player->m_ancillaryWndRenderers[VPXWindowId::VPXWINDOW_Backglass].clear();
         state->renderersCleared = true;
      }
      if (player->m_overall_frames > 1000) // Bound the test if a capture never completes
      {
         player->SetCloseState(Player::CS_STOP_PLAY);
         return;
      }
      if (state->captureRequested || player->m_overall_frames < 60)
         return;
      if (player->m_renderer->IsTemporalAccumulationInProgress() && player->m_overall_frames < 512)
         return;
      state->captureRequested = true;
      state->logicalWidth = player->m_playfieldWnd->GetWidth();
      state->logicalHeight = player->m_playfieldWnd->GetHeight();
      player->m_renderer->m_renderDevice->CaptureScreenshot({ player->m_playfieldWnd }, {}, { state->path },
         [state](bool success)
         {
            state->captureSucceeded.store(success);
            g_pplayer->SetCloseState(Player::CS_STOP_PLAY);
         });
   };

   LoadProgress loadProgress;
   auto player = std::make_unique<Player>(table, Player::PlayMode::Play, loadProgress);
   const unsigned int msgId = player->m_pluginManager.GetMsgAPI().GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_PREPARE_FRAME);
   player->m_pluginManager.GetMsgAPI().SubscribeMsg(player->m_pluginAPI.GetVPXEndPointId(), msgId, onPrepareFrame, &state);
   player->GameLoop();
   player->m_pluginManager.GetMsgAPI().UnsubscribeMsg(msgId, onPrepareFrame, &state);
   player->m_pluginManager.GetMsgAPI().ReleaseMsgID(msgId);
   player = nullptr;

   REQUIRE(state.captureRequested);
   REQUIRE(state.captureSucceeded.load());
   const std::shared_ptr<BaseTexture> image = BaseTexture::CreateFromFile(state.path);
   REQUIRE(image != nullptr);
   REQUIRE(state.logicalWidth > 0);
   REQUIRE(state.logicalHeight > 0);

   const auto scaledX = [image, &state](const int x) { return static_cast<int>(static_cast<double>(x) * image->width() / state.logicalWidth); };
   const auto scaledY = [image, &state](const int y) { return static_cast<int>(static_cast<double>(y) * image->height() / state.logicalHeight); };
   const int y0 = scaledY(outputY + 30);
   const int y1 = scaledY(outputY + outputH - 30);
   double inside[3], outside[3];
   MeanColor(*image, scaledX(outputX + 12), y0, scaledX(outputX + 52), y1, inside);
   MeanColor(*image, scaledX(outputX - 52), y0, scaledX(outputX - 12), y1, outside);
   const double maxDelta = max(fabs(inside[0] - outside[0]), max(fabs(inside[1] - outside[1]), fabs(inside[2] - outside[2])));
   INFO("mean across the embedded boundary: inside ", inside[0], ',', inside[1], ',', inside[2], " / outside ", outside[0], ',', outside[1], ',', outside[2]);
   CHECK(maxDelta < 4.);

   table->Release();
   ResetVPX();
}
