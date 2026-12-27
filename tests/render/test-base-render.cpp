// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "core/VPApp.h"
#include "core/player.h"
#include "parts/kicker.h"
#include "parts/light.h"
#include "parts/Material.h"
#include "parts/pintable.h"
#include "renderer/Renderer.h"

#include "doctest.h"

#include "plugins/MsgPluginManager.h"
using namespace MsgPI;

enum class VPXBackends : int
{
   DX9 = 0x01,
   GL = 0x02,
   BGFX_DX11 = 0x04,
   BGFX_DX12 = 0x08,
   BGFX_VULKAN = 0x10,
   BGFX_GL = 0x20,
   BGFX_GLES = 0x40,

   ALL = 0x7F,
   ALL_BUT_DX9 = 0x7E
};

static void TestRender(const string& tableFile, const string& imageName, VPXBackends backends)
{

#if defined(ENABLE_DX9)
   if ((int)backends & (int)VPXBackends::DX9)
      SUBCASE("Direct3D9")
      {
         // DX9 rendering does not match other backends
         CaptureRender(tableFile, imageName + "-DX9-Test.webp");
         CHECK(CheckMatchingBitmaps(imageName + "-DX9-Test.webp", imageName + "-Ref.webp"));
      }

#elif defined(ENABLE_OPENGL)

   if ((int)backends & (int)VPXBackends::GL)
      SUBCASE("OpenGL")
      {
         CaptureRender(tableFile, imageName + "-GL-Test.webp");
         CHECK(CheckMatchingBitmaps(imageName + "-GL-Test.webp", imageName + "-Ref.webp"));
      }

#elif defined(ENABLE_BGFX)

   if ((int)backends & (int)VPXBackends::BGFX_VULKAN)
      SUBCASE("BGFX-Vulkan")
      {
         g_settingsService.GetAppSettings().SetPlayer_GfxBackend("Vulkan"s, false);
         CaptureRender(tableFile, imageName + "-BGFX-Vulkan-Test.webp");
         CHECK(GetLastRenderer() == bgfx::RendererType::Vulkan);
         CHECK(CheckMatchingBitmaps(imageName + "-BGFX-Vulkan-Test.webp", imageName + "-Ref.webp"));
      }

   if ((int)backends & (int)VPXBackends::BGFX_GL)
      SUBCASE("BGFX-OpenGL")
      {
         g_settingsService.GetAppSettings().SetPlayer_GfxBackend("OpenGL"s, false);
         CaptureRender(tableFile, imageName + "-BGFX-GL-Test.webp");
         CHECK(GetLastRenderer() == bgfx::RendererType::OpenGL);
         CHECK(CheckMatchingBitmaps(imageName + "-BGFX-GL-Test.webp", imageName + "-Ref.webp"));
      }

   /* Not available on Windows desktop
   if ((int)backends & (int)VPXBackends::BGFX_GLES) SUBCASE("BGFX-OpenGLES")
   {
      g_settingsService.GetAppSettings().SetPlayer_GfxBackend("OpenGLES"s, false);
      CaptureRender(tableFile, imageName + "-BGFX-GLES-Test.webp");
      CHECK(GetLastRenderer() == bgfx::RendererType::OpenGLES);
      CHECK(CheckMatchingBitmaps(imageName + "-BGFX-GLES-Test.webp", imageName + "-Ref.webp"));
   }*/

   if ((int)backends & (int)VPXBackends::BGFX_DX11)
      SUBCASE("BGFX-Direct3D11")
      {
         g_settingsService.GetAppSettings().SetPlayer_GfxBackend("Direct3D11"s, false);
         CaptureRender(tableFile, imageName + "-BGFX-DX11-Test.webp");
         CHECK(GetLastRenderer() == bgfx::RendererType::Direct3D11);
         CHECK(CheckMatchingBitmaps(imageName + "-BGFX-DX11-Test.webp", imageName + "-Ref.webp"));
      }

   if ((int)backends & (int)VPXBackends::BGFX_DX12)
      SUBCASE("BGFX-Direct3D12")
      {
         g_settingsService.GetAppSettings().SetPlayer_GfxBackend("Direct3D12"s, false);
         CaptureRender(tableFile, imageName + "-BGFX-DX12-Test.webp");
         CHECK(GetLastRenderer() == bgfx::RendererType::Direct3D12);
         CHECK(CheckMatchingBitmaps(imageName + "-BGFX-DX12-Test.webp", imageName + "-Ref.webp"));
      }

#endif
}

TEST_CASE("Base render [render]")
{
   ResetVPX();
   TestRender("test000-default-table.vpx"s, "test000-default-table"s, VPXBackends::ALL);
   ResetVPX();
}

TEST_CASE("Stereo top/bottom render [render]")
{
   ResetVPX();
   Settings& settings = g_settingsService.GetAppSettings();
   settings.SetPlayer_Stereo3D(STEREO_TB, false);
   TestRender("test000-default-table.vpx"s, "test000-stereo-tb"s, VPXBackends::ALL_BUT_DX9);
   ResetVPX();
}

TEST_CASE("Stereo interleaved render [render]")
{
   ResetVPX();
   Settings& settings = g_settingsService.GetAppSettings();
   settings.SetPlayer_Stereo3D(STEREO_INT, false);
   TestRender("test000-default-table.vpx"s, "test000-stereo-int"s, VPXBackends::ALL_BUT_DX9);
   ResetVPX();
}

TEST_CASE("Stereo side by side render [render]")
{
   ResetVPX();
   Settings& settings = g_settingsService.GetAppSettings();
   settings.SetPlayer_Stereo3D(STEREO_SBS, false);
   TestRender("test000-default-table.vpx"s, "test000-stereo-sbs"s, VPXBackends::ALL_BUT_DX9);
   ResetVPX();
}

TEST_CASE("Stereo anaglyph render [render]")
{
   ResetVPX();
   Settings& settings = g_settingsService.GetAppSettings();
   settings.SetPlayer_Stereo3D(STEREO_ANAGLYPH_1, false);
   TestRender("test000-default-table.vpx"s, "test000-stereo-anaglyph"s, VPXBackends::ALL_BUT_DX9);
   ResetVPX();
}

TEST_CASE("SMAA postprocess antialiasing render [render]")
{
   ResetVPX();
   Settings& settings = g_settingsService.GetAppSettings();
   settings.SetPlayer_FXAA(Quality_SMAA, false);
   TestRender("test000-default-table.vpx"s, "test000-smaa"s, VPXBackends::ALL_BUT_DX9);
   ResetVPX();
}

TEST_CASE("SMAA stereo anaglyph render [render]")
{
   ResetVPX();
   Settings& settings = g_settingsService.GetAppSettings();
   settings.SetPlayer_Stereo3D(STEREO_ANAGLYPH_1, false);
   settings.SetPlayer_FXAA(Quality_SMAA, false);
   TestRender("test000-default-table.vpx"s, "test000-stereo-anaglyph-smaa"s, VPXBackends::ALL_BUT_DX9);
   ResetVPX();
}

TEST_CASE("SMAA stereo side by side render [render]")
{
   ResetVPX();
   Settings& settings = g_settingsService.GetAppSettings();
   settings.SetPlayer_Stereo3D(STEREO_SBS, false);
   settings.SetPlayer_FXAA(Quality_SMAA, false);
   TestRender("test000-default-table.vpx"s, "test000-stereo-sbs-smaa"s, VPXBackends::ALL_BUT_DX9);
   ResetVPX();
}

namespace
{

struct KickerInLight
{
   double kicker, light; // Luminance (sRGB 8 bit values) at the center of the kicker, and in the light beside it
};

// Renders a dark kicker cup lying inside a classic light
KickerInLight RenderKickerInLight(const bool lightOn, const int msaaSamples)
{
   ResetVPX();
   g_settingsService.GetAppSettings().SetPlayer_MSAASamples(msaaSamples, false);
   CComObject<PinTable>* table;
   CComObject<PinTable>::CreateInstance(&table);
   table->AddRef();
   TestFileFeedback feedback;
   REQUIRE(SUCCEEDED(table->LoadGameFromFilename(GetAssetPath() / "test000-default-table.vpx"s, feedback)));
   table->m_bloom_strength = 0.f;
   struct State
   {
      Vertex2D pos;
      std::filesystem::path path;
      bool requested = false;
      Vertex2D kicker, light; // Screen positions, normalized
   } state;
   state.pos = Vertex2D(0.5f * (table->m_left + table->m_right), 1000.f);
   state.path = GetTestTmpDir() / ("kicker-"s + (lightOn ? "on" : "off") + '-' + std::to_string(msaaSamples) + ".webp");

   Material* const material = new Material(); // Dark
   material->m_name = "TestKicker"s;
   material->m_cBase = RGB(20, 20, 20);
   table->AddMaterial(material);
   Kicker* const kicker = Kicker::COMCreate();
   kicker->Init(state.pos.x, state.pos.y, false);
   kicker->SetName("TestKicker");
   kicker->m_d.m_kickertype = KickerCup;
   kicker->m_d.m_szMaterial = "TestKicker"s;
   kicker->m_d.m_radius = 25.f;
   table->AddPart(kicker);
   kicker->Release();

   Light* const light = Light::COMCreate();
   light->Init(state.pos.x, state.pos.y, false);
   light->SetName("TestLight");
   light->m_d.m_BulbLight = false;
   light->m_d.m_intensity = 5.f;
   light->m_d.m_falloff = 100.f;
   light->m_d.m_color = light->m_d.m_color2 = RGB(255, 255, 255);
   light->m_d.m_fader = Fader::FADER_NONE;
   light->m_d.m_state = light->m_inPlayState = lightOn ? 1.f : 0.f;
   table->AddPart(light);
   light->Release();

   msgpi_msg_callback onPrepareFrame = [](const unsigned int msgId, void* context, void* msgData)
   {
      State* const state = static_cast<State*>(context);
      if (state->requested || g_pplayer->m_overall_frames < 60 || (g_pplayer->m_renderer->IsTemporalAccumulationInProgress() && g_pplayer->m_overall_frames < 512))
         return;
      state->requested = true;
      const Matrix3D& mvp = g_pplayer->m_renderer->GetMVP().GetModelViewProj(0);
      const Vertex3Ds k = mvp * Vertex3Ds(state->pos.x, state->pos.y, 0.f), l = mvp * Vertex3Ds(state->pos.x + 38.f, state->pos.y, 0.f);
      state->kicker = Vertex2D(0.5f + 0.5f * k.x, 0.5f - 0.5f * k.y);
      state->light = Vertex2D(0.5f + 0.5f * l.x, 0.5f - 0.5f * l.y);
      g_pplayer->m_renderer->m_renderDevice->CaptureScreenshot({ g_pplayer->m_playfieldWnd }, {}, { state->path }, [](bool) { g_pplayer->SetCloseState(Player::CS_STOP_PLAY); });
   };
   LoadProgress loadProgress;
   auto player = std::make_unique<Player>(table, Player::PlayMode::Play, loadProgress);
   const unsigned int msgId = player->m_pluginManager.GetMsgAPI().GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_PREPARE_FRAME);
   player->m_pluginManager.GetMsgAPI().SubscribeMsg(player->m_pluginAPI.GetVPXEndPointId(), msgId, onPrepareFrame, &state);
   player->GameLoop();
   player->m_pluginManager.GetMsgAPI().UnsubscribeMsg(msgId, onPrepareFrame, &state);
   player->m_pluginManager.GetMsgAPI().ReleaseMsgID(msgId);
   player = nullptr;
   table->Release();
   ResetVPX();

   const std::shared_ptr<BaseTexture> image = BaseTexture::CreateFromFile(state.path);
   REQUIRE(image != nullptr);
   REQUIRE((image->m_format == BaseTexture::SRGB || image->m_format == BaseTexture::SRGBA));
   const auto luminance = [&image](const Vertex2D& pos)
   {
      const int x = static_cast<int>(pos.x * static_cast<float>(image->width())), y = static_cast<int>(pos.y * static_cast<float>(image->height()));
      const uint8_t* const texel = static_cast<const uint8_t*>(image->datac()) + y * image->pitch() + x * (image->pitch() / image->width());
      return 0.2126 * texel[0] + 0.7152 * texel[1] + 0.0722 * texel[2];
   };
   return { luminance(state.kicker), luminance(state.light) };
}

}

TEST_CASE("Classic lights are drawn over the playfield but below the dynamic parts [render]")
{
   const KickerInLight on = RenderKickerInLight(true, 0);
   CHECK(on.light > RenderKickerInLight(false, 0).light + 60.);
   CHECK(on.kicker < 0.5 * on.light); // Not covered by the light

   // MSAA disables the static prepass: the playfield is then drawn in the same pass as the light, which must stay visible
   CHECK(RenderKickerInLight(true, 1).light > RenderKickerInLight(false, 1).light + 60.);
}
