// license:GPLv3+

#include "core/stdafx.h"
#include "DisplayProfileSettingsPage.h"

#include "math/matrix.h"
#include "renderer/RenderCommand.h"
#include "renderer/Renderer.h"
#include "ui/live/LiveUI.h"
#include "utils/color.h"


namespace VPX::InGameUI
{

DisplayProfileSettingsPage::DisplayProfileSettingsPage()
   : InGameUIPage("Display Profile Settings"s, ""s, SaveMode::Both)
   , m_dmdTexture(BaseTexture::Create(128, 32, BaseTexture::Format::BW_FP32))
{
}

constexpr int nDMDProfiles = 8; // The edited profile list: the DMD profiles, then the alphanumeric segment ones

void DisplayProfileSettingsPage::BuildPage()
{
   AddItem(std::make_unique<InGameUIItem>(
      VPX::Properties::EnumPropertyDef(""s, ""s, "Edited profile"s, "Select the DMD or alphanumeric segment display profile you want to adjust."s, false, 0, 0,
         vector<string> { //
            "DMD: Legacy VPX"s, "DMD: Neon Plasma"s, "DMD: Red LED"s, "DMD: Green LED"s, "DMD: Yellow LED"s, "DMD: Generic Plasma"s, "DMD: Generic LED"s, "DMD: Colorized"s, //
            "Alpha: Neon Plasma"s, "Alpha: Blue VFD"s, "Alpha: Green VFD"s, "Alpha: Red LED"s, "Alpha: Green LED"s, "Alpha: Yellow LED"s, "Alpha: Generic Plasma"s, "Alpha: Generic LED"s }),
      [this]() { return m_selectedProfile; }, // Live
      [this](const Settings&) { return m_selectedProfile; }, // Stored
      [this](int, int v)
      {
         m_selectedProfile = v;
         RequestRebuild();
      },
      [](Settings&) { /* UI state, not persisted */ }, //
      [](int, Settings&, bool) { /* UI state, not persisted */ }));

   if (m_selectedProfile < nDMDProfiles)
      BuildDMDPage();
   else
      BuildAlphaPage();

   AddItem(std::make_unique<InGameUIItem>(
      VPX::Properties::FloatPropertyDef(""s, ""s, "Preview Brightness"s, "Adjust the brightness level of the preview."s, false, 0.1f, 5.f, 0.1f, 1.f), 1.f, "%4.1f"s, //
      [this]() { return m_previewBrightness; }, // Live
      [this](const Settings&) { return m_previewBrightness; }, // Stored
      [this](float, float v) { m_previewBrightness = v; },
      [](Settings&) { /* UI state, not persisted */ }, //
      [](float, Settings&, bool) { /* UI state, not persisted */ }));

   // The glow (Diffuse Glow) is only seen through rough glass, which the displays have when their part or overlay sets one (not with the legacy DMD renderer)
   if (m_selectedProfile >= nDMDProfiles || !m_player->m_renderer->IsLegacyDMDRenderer(m_selectedProfile))
   {
      AddItem(std::make_unique<InGameUIItem>(
         VPX::Properties::FloatPropertyDef(""s, ""s, "Preview Glass Roughness"s, "Adjust the glass roughness of the preview, to see the glow of the dots or segments (Diffuse Glow)."s, false, 0.f, 1.f, 0.05f, 0.f), 1.f, "%4.2f"s, //
         [this]() { return m_previewGlassRoughness; }, // Live
         [this](const Settings&) { return m_previewGlassRoughness; }, // Stored
         [this](float, float v) { m_previewGlassRoughness = v; },
         [](Settings&) { /* UI state, not persisted */ }, //
         [](float, Settings&, bool) { /* UI state, not persisted */ }));
   }
}

void DisplayProfileSettingsPage::BuildDMDPage()
{
   const int profile = m_selectedProfile;

#if defined(ENABLE_BGFX) // Other backends always use the legacy renderer (see Renderer::IsLegacyDMDRenderer)
   if (profile == 0) // Only the Legacy profile can use the legacy renderer
      AddItem(std::make_unique<InGameUIItem>( //
         Settings::m_propDMD_Profile1Legacy, //
         [this]() { return m_player->m_renderer->m_dmdUseLegacyRenderer; }, //
         [this](bool v)
         {
            m_player->m_renderer->m_dmdUseLegacyRenderer = v;
            RequestRebuild(); // Shows or hides the settings below
         }));
#endif

   // The legacy renderer uses none of the settings below, only the color and intensity of the part (see Renderer::SetupDMDRender)
   if (m_player->m_renderer->IsLegacyDMDRenderer(profile))
      return;

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propDMD_ProfileDotBrightness[profile], 1.f, "%4.1f"s, //
      [this, profile]() { return m_player->m_renderer->m_dmdDotColor[profile].w; }, //
      [this, profile](float, float v) { m_player->m_renderer->m_dmdDotColor[profile].w = v; }));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propDMD_ProfileDotSize[profile], 1.f, "%4.2f"s, //
      [this, profile]() { return m_player->m_renderer->m_dmdDotProperties[profile].x; }, //
      [this, profile](float, float v) { m_player->m_renderer->m_dmdDotProperties[profile].x = v; }));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propDMD_ProfileDotSharpness[profile], 1.f, "%4.2f"s, //
      [this, profile]() { return m_player->m_renderer->m_dmdDotProperties[profile].y; }, //
      [this, profile](float, float v) { m_player->m_renderer->m_dmdDotProperties[profile].y = v; }));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propDMD_ProfileBrightnessCompensation[profile], //
      [this, profile]() { return m_player->m_renderer->m_dmdBrightnessCompensation[profile]; }, //
      [this, profile](int, int v) { m_player->m_renderer->m_dmdBrightnessCompensation[profile] = v; }));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propDMD_ProfileDiffuseGlow[profile], 1.f, "%4.1f"s, //
      [this, profile]() { return m_player->m_renderer->m_dmdDotProperties[profile].w; }, //
      [this, profile](float, float v) { m_player->m_renderer->m_dmdDotProperties[profile].w = v; }));

   // The tint and the color fade only apply to luminance frames: colorized frames keep their authored colors
   if (profile != Renderer::kColorizedDMDProfile)
   {
#if defined(ENABLE_BGFX) // Only used by the BGFX display shader (see Renderer.cpp GetDisplayLevel)
      AddItem(std::make_unique<InGameUIItem>( //
         Settings::m_propDMD_ProfileColorFade[profile], 1.f, "%4.2f"s, //
         [this, profile]() { return m_player->m_renderer->m_dmdColorFade[profile]; }, //
         [this, profile](float, float v) { m_player->m_renderer->m_dmdColorFade[profile] = v; }));
#endif

      // TODO it would be nice to implement a pincab friendly color picker
      m_srgbLit.r = static_cast<int>(sRGB(m_player->m_renderer->m_dmdDotColor[profile].x) * 255.f);
      m_srgbLit.g = static_cast<int>(sRGB(m_player->m_renderer->m_dmdDotColor[profile].y) * 255.f);
      m_srgbLit.b = static_cast<int>(sRGB(m_player->m_renderer->m_dmdDotColor[profile].z) * 255.f);
      AddItem(std::make_unique<InGameUIItem>(
         VPX::Properties::IntPropertyDef(""s, ""s, "Dot Tint Red"s, ""s, false, 0, 255, 128), "%3d / 255"s, //
         [this, profile]() { return m_srgbLit.r; }, //
         [this, profile](const Settings& settings) { return settings.GetDMD_ProfileDotTint(profile) & 0xFF; }, //
         [this, profile](int, int v)
         {
            m_srgbLit.r = v;
            m_player->m_renderer->m_dmdDotColor[profile].x = InvsRGB(static_cast<float>(v) / 255.f);
         }, //
         [profile](Settings& settings) { settings.ResetDMD_ProfileDotTint(profile); }, // we reset the 3 channels at once
         [profile](int v, Settings& settings, bool isTableOverride) { settings.SetDMD_ProfileDotTint(profile, (settings.GetDMD_ProfileDotTint(profile) & 0xFFFF00) | v, isTableOverride); }));
      AddItem(std::make_unique<InGameUIItem>(
         VPX::Properties::IntPropertyDef(""s, ""s, "Dot Tint Green"s, ""s, false, 0, 255, 128), "%3d / 255"s, //
         [this, profile]() { return m_srgbLit.g; }, //
         [this, profile](const Settings& settings) { return (settings.GetDMD_ProfileDotTint(profile) >> 8) & 0xFF; }, //
         [this, profile](int, int v)
         {
            m_srgbLit.g = v;
            m_player->m_renderer->m_dmdDotColor[profile].y = InvsRGB(static_cast<float>(v) / 255.f);
         }, //
         [profile](Settings& settings) { settings.ResetDMD_ProfileDotTint(profile); }, // we reset the 3 channels at once
         [profile](int v, Settings& settings, bool isTableOverride)
         { settings.SetDMD_ProfileDotTint(profile, (settings.GetDMD_ProfileDotTint(profile) & 0xFF00FF) | (v << 8), isTableOverride); }));
      AddItem(std::make_unique<InGameUIItem>(
         VPX::Properties::IntPropertyDef(""s, ""s, "Dot Tint Blue"s, ""s, false, 0, 255, 128), "%3d / 255"s, //
         [this, profile]() { return m_srgbLit.b; }, //
         [this, profile](const Settings& settings) { return (settings.GetDMD_ProfileDotTint(profile) >> 16) & 0xFF; }, //
         [this, profile](int, int v)
         {
            m_srgbLit.b = v;
            m_player->m_renderer->m_dmdDotColor[profile].z = InvsRGB(static_cast<float>(v) / 255.f);
         }, //
         [profile](Settings& settings) { settings.ResetDMD_ProfileDotTint(profile); }, // we reset the 3 channels at once
         [profile](int v, Settings& settings, bool isTableOverride)
         { settings.SetDMD_ProfileDotTint(profile, (settings.GetDMD_ProfileDotTint(profile) & 0x00FFFF) | (v << 16), isTableOverride); }));
   }

   // TODO it would be nice to implement a pincab friendly color picker
   m_srgbUnlit.r = static_cast<int>(sRGB(m_player->m_renderer->m_dmdUnlitDotColor[profile].x) * 255.f);
   m_srgbUnlit.g = static_cast<int>(sRGB(m_player->m_renderer->m_dmdUnlitDotColor[profile].y) * 255.f);
   m_srgbUnlit.b = static_cast<int>(sRGB(m_player->m_renderer->m_dmdUnlitDotColor[profile].z) * 255.f);
   AddItem(std::make_unique<InGameUIItem>(
      VPX::Properties::IntPropertyDef(""s, ""s, "Unlit Dot Color Red"s, ""s, false, 0, 255, 128), "%3d / 255"s, //
      [this, profile]() { return m_srgbUnlit.r; }, //
      [this, profile](const Settings& settings) { return settings.GetDMD_ProfileUnlitDotColor(profile) & 0xFF; }, //
      [this, profile](int, int v)
      {
         m_srgbUnlit.r = v;
         m_player->m_renderer->m_dmdUnlitDotColor[profile].x = InvsRGB(static_cast<float>(v) / 255.f);
      }, //
      [profile](Settings& settings) { settings.ResetDMD_ProfileUnlitDotColor(profile); }, // we reset the 3 channels at once
      [profile](int v, Settings& settings, bool isTableOverride)
      { settings.SetDMD_ProfileUnlitDotColor(profile, (settings.GetDMD_ProfileUnlitDotColor(profile) & 0xFFFF00) | v, isTableOverride); }));
   AddItem(std::make_unique<InGameUIItem>(
      VPX::Properties::IntPropertyDef(""s, ""s, "Unlit Dot Color Green"s, ""s, false, 0, 255, 128), "%3d / 255"s, //
      [this, profile]() { return m_srgbUnlit.g; }, //
      [this, profile](const Settings& settings) { return (settings.GetDMD_ProfileUnlitDotColor(profile) >> 8) & 0xFF; }, //
      [this, profile](int, int v)
      {
         m_srgbUnlit.g = v;
         m_player->m_renderer->m_dmdUnlitDotColor[profile].y = InvsRGB(static_cast<float>(v) / 255.f);
      }, //
      [profile](Settings& settings) { settings.ResetDMD_ProfileUnlitDotColor(profile); }, // we reset the 3 channels at once
      [profile](int v, Settings& settings, bool isTableOverride)
      { settings.SetDMD_ProfileUnlitDotColor(profile, (settings.GetDMD_ProfileUnlitDotColor(profile) & 0xFF00FF) | (v << 8), isTableOverride); }));
   AddItem(std::make_unique<InGameUIItem>(
      VPX::Properties::IntPropertyDef(""s, ""s, "Unlit Dot Color Blue"s, ""s, false, 0, 255, 128), "%3d / 255"s, //
      [this, profile]() { return m_srgbUnlit.b; }, //
      [this, profile](const Settings& settings) { return (settings.GetDMD_ProfileUnlitDotColor(profile) >> 16) & 0xFF; }, //
      [this, profile](int, int v)
      {
         m_srgbUnlit.b = v;
         m_player->m_renderer->m_dmdUnlitDotColor[profile].z = InvsRGB(static_cast<float>(v) / 255.f);
      }, //
      [profile](Settings& settings) { settings.ResetDMD_ProfileUnlitDotColor(profile); }, // we reset the 3 channels at once
      [profile](int v, Settings& settings, bool isTableOverride)
      { settings.SetDMD_ProfileUnlitDotColor(profile, (settings.GetDMD_ProfileUnlitDotColor(profile) & 0x00FFFF) | (v << 16), isTableOverride); }));
}

void DisplayProfileSettingsPage::BuildAlphaPage()
{
   const int profile = m_selectedProfile - nDMDProfiles;

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propAlpha_ProfileBrightness[profile], 1.f, "%4.1f"s, //
      [this, profile]() { return m_player->m_renderer->m_segColor[profile].w; }, //
      [this, profile](float, float v) { m_player->m_renderer->m_segColor[profile].w = v; }));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propAlpha_ProfileDiffuseGlow[profile], 1.f, "%4.1f"s, //
      [this, profile]() { return m_player->m_renderer->m_segUnlitColor[profile].w; }, //
      [this, profile](float, float v) { m_player->m_renderer->m_segUnlitColor[profile].w = v; }));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propAlpha_ProfileColorFade[profile], 1.f, "%4.2f"s, //
      [this, profile]() { return m_player->m_renderer->m_segColorFade[profile]; }, //
      [this, profile](float, float v) { m_player->m_renderer->m_segColorFade[profile] = v; }));

   // TODO it would be nice to implement a pincab friendly color picker
   m_srgbLit.r = static_cast<int>(sRGB(m_player->m_renderer->m_segColor[profile].x) * 255.f);
   m_srgbLit.g = static_cast<int>(sRGB(m_player->m_renderer->m_segColor[profile].y) * 255.f);
   m_srgbLit.b = static_cast<int>(sRGB(m_player->m_renderer->m_segColor[profile].z) * 255.f);
   AddItem(std::make_unique<InGameUIItem>(
      VPX::Properties::IntPropertyDef(""s, ""s, "Segment Tint Red"s, ""s, false, 0, 255, 128), "%3d / 255"s, //
      [this, profile]() { return m_srgbLit.r; }, //
      [this, profile](const Settings& settings) { return settings.GetAlpha_ProfileColor(profile) & 0xFF; }, //
      [this, profile](int, int v)
      {
         m_srgbLit.r = v;
         m_player->m_renderer->m_segColor[profile].x = InvsRGB(static_cast<float>(v) / 255.f);
      }, //
      [profile](Settings& settings) { settings.ResetAlpha_ProfileColor(profile); }, // we reset the 3 channels at once
      [profile](int v, Settings& settings, bool isTableOverride) { settings.SetAlpha_ProfileColor(profile, (settings.GetAlpha_ProfileColor(profile) & 0xFFFF00) | v, isTableOverride); }));
   AddItem(std::make_unique<InGameUIItem>(
      VPX::Properties::IntPropertyDef(""s, ""s, "Segment Tint Green"s, ""s, false, 0, 255, 128), "%3d / 255"s, //
      [this, profile]() { return m_srgbLit.g; }, //
      [this, profile](const Settings& settings) { return (settings.GetAlpha_ProfileColor(profile) >> 8) & 0xFF; }, //
      [this, profile](int, int v)
      {
         m_srgbLit.g = v;
         m_player->m_renderer->m_segColor[profile].y = InvsRGB(static_cast<float>(v) / 255.f);
      }, //
      [profile](Settings& settings) { settings.ResetAlpha_ProfileColor(profile); }, // we reset the 3 channels at once
      [profile](int v, Settings& settings, bool isTableOverride)
      { settings.SetAlpha_ProfileColor(profile, (settings.GetAlpha_ProfileColor(profile) & 0xFF00FF) | (v << 8), isTableOverride); }));
   AddItem(std::make_unique<InGameUIItem>(
      VPX::Properties::IntPropertyDef(""s, ""s, "Segment Tint Blue"s, ""s, false, 0, 255, 128), "%3d / 255"s, //
      [this, profile]() { return m_srgbLit.b; }, //
      [this, profile](const Settings& settings) { return (settings.GetAlpha_ProfileColor(profile) >> 16) & 0xFF; }, //
      [this, profile](int, int v)
      {
         m_srgbLit.b = v;
         m_player->m_renderer->m_segColor[profile].z = InvsRGB(static_cast<float>(v) / 255.f);
      }, //
      [profile](Settings& settings) { settings.ResetAlpha_ProfileColor(profile); }, // we reset the 3 channels at once
      [profile](int v, Settings& settings, bool isTableOverride)
      { settings.SetAlpha_ProfileColor(profile, (settings.GetAlpha_ProfileColor(profile) & 0x00FFFF) | (v << 16), isTableOverride); }));


   // TODO it would be nice to implement a pincab friendly color picker
   m_srgbUnlit.r = static_cast<int>(sRGB(m_player->m_renderer->m_segUnlitColor[profile].x) * 255.f);
   m_srgbUnlit.g = static_cast<int>(sRGB(m_player->m_renderer->m_segUnlitColor[profile].y) * 255.f);
   m_srgbUnlit.b = static_cast<int>(sRGB(m_player->m_renderer->m_segUnlitColor[profile].z) * 255.f);
   AddItem(std::make_unique<InGameUIItem>(
      VPX::Properties::IntPropertyDef(""s, ""s, "Unlit Segment Color Red"s, ""s, false, 0, 255, 128), "%3d / 255"s, //
      [this, profile]() { return m_srgbUnlit.r; }, //
      [this, profile](const Settings& settings) { return settings.GetAlpha_ProfileUnlit(profile) & 0xFF; }, //
      [this, profile](int, int v)
      {
         m_srgbUnlit.r = v;
         m_player->m_renderer->m_segUnlitColor[profile].x = InvsRGB(static_cast<float>(v) / 255.f);
      }, //
      [profile](Settings& settings) { settings.ResetAlpha_ProfileUnlit(profile); }, // we reset the 3 channels at once
      [profile](int v, Settings& settings, bool isTableOverride) { settings.SetAlpha_ProfileUnlit(profile, (settings.GetAlpha_ProfileUnlit(profile) & 0xFFFF00) | v, isTableOverride); }));
   AddItem(std::make_unique<InGameUIItem>(
      VPX::Properties::IntPropertyDef(""s, ""s, "Unlit Segment Color Green"s, ""s, false, 0, 255, 128), "%3d / 255"s, //
      [this, profile]() { return m_srgbUnlit.g; }, //
      [this, profile](const Settings& settings) { return (settings.GetAlpha_ProfileUnlit(profile) >> 8) & 0xFF; }, //
      [this, profile](int, int v)
      {
         m_srgbUnlit.g = v;
         m_player->m_renderer->m_segUnlitColor[profile].y = InvsRGB(static_cast<float>(v) / 255.f);
      }, //
      [profile](Settings& settings) { settings.ResetAlpha_ProfileUnlit(profile); }, // we reset the 3 channels at once
      [profile](int v, Settings& settings, bool isTableOverride)
      { settings.SetAlpha_ProfileUnlit(profile, (settings.GetAlpha_ProfileUnlit(profile) & 0xFF00FF) | (v << 8), isTableOverride); }));
   AddItem(std::make_unique<InGameUIItem>(
      VPX::Properties::IntPropertyDef(""s, ""s, "Unlit Segment Color Blue"s, ""s, false, 0, 255, 128), "%3d / 255"s, //
      [this, profile]() { return m_srgbUnlit.b; }, //
      [this, profile](const Settings& settings) { return (settings.GetAlpha_ProfileUnlit(profile) >> 16) & 0xFF; }, //
      [this, profile](int, int v)
      {
         m_srgbUnlit.b = v;
         m_player->m_renderer->m_segUnlitColor[profile].z = InvsRGB(static_cast<float>(v) / 255.f);
      }, //
      [profile](Settings& settings) { settings.ResetAlpha_ProfileUnlit(profile); }, // we reset the 3 channels at once
      [profile](int v, Settings& settings, bool isTableOverride)
      { settings.SetAlpha_ProfileUnlit(profile, (settings.GetAlpha_ProfileUnlit(profile) & 0x00FFFF) | (v << 16), isTableOverride); }));
}

void DisplayProfileSettingsPage::Update(float elapsedS)
{
   InGameUIPage::Update(elapsedS);

   if (m_selectedProfile < nDMDProfiles)
   {
      memset(m_dmdTexture->data(), 0, 128 * 32 * 4);
      m_particles.resize(128);
      for (auto& particle : m_particles)
      {
         particle.life += elapsedS;
         if (particle.life < particle.lifespan)
         {
            static_cast<float*>(m_dmdTexture->data())[particle.pos] = saturate(1.f - 3.f * fabs(particle.life / particle.lifespan - 0.66f));
         }
         else
         {
            particle.pos = static_cast<int>(rand_mt_01() * (float)(128 * 32));
            particle.lifespan = 0.5f + rand_mt_01() * 1.f;
            particle.life = 0.f;
         }
      }
      BaseTexture::Update(m_dmdTexture, 128, 32, BaseTexture::Format::BW_FP32, m_dmdTexture->data());
   }
}

// Output of the preview, drawn into the UI: sRGB on a SDR backbuffer (or the VR UI panel), else encoded like the UI in the playfield headroom
static Renderer::DisplayOutput GetPreviewOutput(const Player* const player)
{
#ifdef ENABLE_BGFX
   if (player->m_vrDevice == nullptr && player->m_liveUI->GetSDRWhiteEncoding() != 0.f)
      return Renderer::DisplayOutput { Renderer::Encoded_HDR, player->m_playfieldWnd->GetHDRHeadRoom() };
#endif
   return Renderer::kSDRWindowDisplayOutput;
}

void DisplayProfileSettingsPage::CollectPanes(vector<InGameUIPane>& panes)
{
   InGameUIPage::CollectPanes(panes);

#if !defined(ENABLE_BGFX)
   if (m_selectedProfile >= nDMDProfiles)
      return; // Segment displays are only implemented by the BGFX shaders
#endif

   InGameUIPane pane;
   pane.id = "displayPreview"s;
   pane.measure = [this](float availW, float availH)
   {
      if (m_selectedProfile < nDMDProfiles)
         return ImVec2(availW, availW / 4.f);
      else
         return ImVec2(availW / 4.f * 96.f / 128.f, availW / 4.f);
   };
   pane.render = [this](const ImVec4& rect) { RenderDisplayPreview(rect); };
   panes.push_back(std::move(pane));

   // Read only: the dot size and sharpness this screen draws the profile with at the preview brightness (see Renderer::GetDMDDrawnDot)
   if (m_selectedProfile < nDMDProfiles && !m_player->m_renderer->IsLegacyDMDRenderer(m_selectedProfile))
   {
      InGameUIPane drawnAs;
      drawnAs.placement = InGameUIPane::Placement::Embedded;
      drawnAs.id = "dmdDrawnAs"s;
      drawnAs.render = [this](const ImVec4&)
      {
         const int profile = m_selectedProfile;
         const Renderer::DisplayOutput output = GetPreviewOutput(m_player);
         const Vertex2D dot = m_player->m_renderer->GetDMDDrawnDot(profile, vec3(1.f, 1.f, 1.f), m_previewBrightness, profile != Renderer::kColorizedDMDProfile, vec3(1.f, 1.f, 1.f), output);
         const bool isHDR = output.colorSpace == Renderer::Encoded_HDR;
         ImGui::Dummy(ImVec2(0.f, ImGui::GetTextLineHeight() * 0.5f));
         ImGui::TextDisabled("Drawn on this %s screen as: dot size %.2f, sharpness %.2f", isHDR ? "HDR" : "SDR", dot.x, dot.y);
      };
      panes.push_back(std::move(drawnAs));
   }
}

void DisplayProfileSettingsPage::RenderDisplayPreview(const ImVec4& rect)
{
   const float posx = rect.x;
   const float posy = rect.y;
   const float width = rect.z;
   const float height = rect.w;

   // Drawn into the UI (see GetPreviewOutput)
#ifdef ENABLE_BGFX
   const float sdrWhite = m_player->m_vrDevice == nullptr ? m_player->m_liveUI->GetSDRWhiteEncoding() : 0.f;
   m_player->m_renderer->m_renderDevice->m_DMDShader->SetVector(ShaderUniform::exposure_wcg, sdrWhite, 0.f, 0.f, 0.f);
#endif
   const Renderer::DisplayOutput displayOutput = GetPreviewOutput(m_player);
   if (m_selectedProfile < nDMDProfiles)
   {
      m_player->m_renderer->SetupDMDRender(m_selectedProfile, true, vec3(1.f, 1.f, 1.f), m_previewBrightness, m_dmdTexture, 1.0f, 0.f, displayOutput, nullptr, vec4(0.f, 0.f, 0.f, 0.f),
         vec3(1.f, 1.f, 1.f), m_previewGlassRoughness, nullptr, vec4(0.f, 0.f, 1.f, 1.f), vec3(0.f, 0.f, 0.f));
   }
   else
   {
      #if !defined(ENABLE_BGFX)
      return; // Segment displays are only implemented by the BGFX shaders
      #endif
      float frame[16];
      for (int i = 0; i < 16; i++)
         frame[i] = 1.f;

      m_player->m_renderer->m_renderDevice->SetRenderState(RenderState::BLENDOP, RenderState::BLENDOP_MAX);
      m_player->m_renderer->m_renderDevice->SetRenderState(RenderState::ALPHABLENDENABLE, RenderState::RS_TRUE);
      m_player->m_renderer->m_renderDevice->SetRenderState(RenderState::SRCBLEND, RenderState::SRC_ALPHA);
      m_player->m_renderer->m_renderDevice->SetRenderState(RenderState::DESTBLEND, RenderState::ONE);
      m_player->m_renderer->m_renderDevice->SetRenderState(RenderState::ZWRITEENABLE, RenderState::RS_FALSE);
      Renderer::SegmentFamily family = Renderer::SegmentFamily::Generic;
      SegElementType type = SegElementType::CTLPI_SEG_LAYOUT_14D;
      switch (m_selectedProfile - nDMDProfiles)
      {
      case 0: // Neon Plasma
         family = Renderer::SegmentFamily::Williams;
         type = SegElementType::CTLPI_SEG_LAYOUT_7C;
         break;
      case 1: // VFD Blueish
         family = Renderer::SegmentFamily::Gottlieb;
         type = SegElementType::CTLPI_SEG_LAYOUT_7;
         break;
      case 2: // VFD Greenish
         family = Renderer::SegmentFamily::Gottlieb;
         type = SegElementType::CTLPI_SEG_LAYOUT_14DC;
         break;
      case 3: // Red LED
         family = Renderer::SegmentFamily::Bally;
         type = SegElementType::CTLPI_SEG_LAYOUT_7C;
         break;
      }
      g_pplayer->m_renderer->SetupSegmentRenderer(m_selectedProfile - nDMDProfiles, true, vec3(1.f, 1.f, 1.f), m_previewBrightness, family, type, frame, displayOutput, nullptr,
         vec4(0.f, 0.f, 0.f, 0.f), vec3(1.f, 1.f, 1.f), m_previewGlassRoughness, nullptr, vec4(0.f, 0.f, 1.f, 1.f), vec3(0.f, 0.f, 0.f));
   }

   ImDrawList* draw_list = ImGui::GetBackgroundDrawList();
   draw_list->AddRectFilled(ImVec2(posx, posy), ImVec2(posx + width, posy + height), IM_COL32_BLACK);

   Vertex3D_NoTex2 vertices[4] = //
      {
         { 1.f, 1.f, 0.f, 0.f, 0.f, 1.f, 1.f, 1.f }, //
         { 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 1.f }, //
         { 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 1.f, 0.f }, //
         { 0.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f } //
      };
   const int orientation = m_player->m_liveUI->GetUIOrientation();
   const bool rotated = orientation == 1 || orientation == 3;
   const ImVec2 displaySize = ImGui::GetIO().DisplaySize;
   const float ow = rotated ? displaySize.y : displaySize.x;
   const float oh = rotated ? displaySize.x : displaySize.y;
   for (unsigned int i = 0; i < 4; ++i)
   {
      const float x = vertices[i].x * width + posx;
      const float y = vertices[i].y * height + posy;
      float rx = x, ry = y;
      switch (orientation)
      {
      case 1:
         rx = ow - y;
         ry = x;
         break;
      case 2:
         rx = ow - x;
         ry = oh - y;
         break;
      case 3:
         rx = y;
         ry = oh - x;
         break;
      default: break;
      }
      vertices[i].x = rx * 2.0f / ow - 1.0f;
      vertices[i].y = 1.0f - ry * 2.0f / oh;
   }
   #ifdef ENABLE_BGFX
   const Matrix3D matWorld = Matrix3D::MatrixIdentity();
   Matrix3D matWorldViewProj[2];
   matWorldViewProj[0].SetIdentity();
   matWorldViewProj[1].SetIdentity();
   const vec4 cameraPos[2] = { { 0.f, 0.f, 0.f, 0.f }, { 0.f, 0.f, 0.f, 0.f } };
   // Uniform count must match the shader variant (stereo arrays are always declared as 2),
   // not the layer count of the current render target (the UI surface is mono even in VR)
   const unsigned int nEyes = m_player->m_renderer->m_renderDevice->m_nEyes;
   m_player->m_renderer->m_renderDevice->m_DMDShader->SetMatrix(ShaderUniform::matWorld, &matWorld);
   m_player->m_renderer->m_renderDevice->m_DMDShader->SetVector(ShaderUniform::cameraPosWorld, &cameraPos[0], nEyes);
   m_player->m_renderer->m_renderDevice->m_DMDShader->SetMatrix(ShaderUniform::matRotViewProj, &matWorldViewProj[0], nEyes);
#else
   Matrix3D matWorldViewProj[2];
   matWorldViewProj[0] = Matrix3D::MatrixIdentity();
   matWorldViewProj[1] = Matrix3D::MatrixIdentity();
   m_player->m_renderer->m_renderDevice->m_DMDShader->SetMatrix(ShaderUniform::matWorldViewProj, &matWorldViewProj[0], m_player->m_renderer->m_renderDevice->m_nEyes);
#endif
   m_player->m_renderer->m_renderDevice->DrawTexturedQuad(m_player->m_renderer->m_renderDevice->m_DMDShader, vertices);
   m_player->m_renderer->m_renderDevice->GetCurrentPass()->m_commands.back()->SetTransparent(true);
   // ImGui draw commands are submitted as transparent render commands with depth
   // starting at -kOverlayDepthShift and decreasing; drawing below all of them puts the preview
   // on top of the UI (it is clipped to its rect, acting as an opaque overlay)
   m_player->m_renderer->m_renderDevice->GetCurrentPass()->m_commands.back()->SetDepth(-2.f * kOverlayDepthShift);
   m_player->m_renderer->UpdateBasicShaderMatrix();
}
}

