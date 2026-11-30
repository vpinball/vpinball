// license:GPLv3+

#include "core/stdafx.h"
#include "StartupWizardModel.h"

#include "renderer/Window.h"

namespace VPX::InGameUI
{

StartupWizardModel::StartupWizardModel(const Settings& appSettings, const vector<VPX::Window::DisplayConfig>& displays, bool generatePreset, bool openXRHMDAvailable)
   : m_displays(displays)
   , m_activeDisplays(displays.size(), true)
{
   m_initial.Load(appSettings);
   m_draft.Load(appSettings);
   m_hasExistingSetup = HasExistingOutputSetup(appSettings);

   // Detected mode: headset, else main display orientation
   if (openXRHMDAvailable)
      m_detectedMode = MainMode::VR;
   else
   {
      int mainDisplay = GetOutputDisplayIndex(VPXWindowId::VPXWINDOW_Playfield);
      if (mainDisplay < 0)
         for (int i = 0; i < (int)m_displays.size(); ++i)
            if (m_displays[i].isPrimary)
            {
               mainDisplay = i;
               break;
            }
      if (mainDisplay < 0 && !m_displays.empty())
         mainDisplay = 0;
      m_detectedMode = mainDisplay >= 0 && m_displays[mainDisplay].videomode.GetPixelHeight() > m_displays[mainDisplay].videomode.GetPixelWidth() ? MainMode::SingleScreen : MainMode::Desktop;
   }

   if (generatePreset)
      UseDetectedSetup(true);
   else
      KeepExistingSetup(); // Manual runs preserve the existing output assignment instead of silently replacing it
}

void StartupWizardModel::UseDetectedSetup(const bool detected)
{
   if (!detected)
   {
      KeepExistingSetup();
      return;
   }
   m_usingDetectedSetup = true;
   m_missingDisplayOutputs = {};
   m_mainMode = m_detectedMode;
   m_mainModeUserSet = false;
   const int bgSet = m_initial.GetPlayer_BGSet();
   m_vrHostMode = bgSet == 1 ? HostMode::Cabinet : bgSet == 2 ? HostMode::Desktop : HostMode::SingleScreen;
   std::fill(m_activeDisplays.begin(), m_activeDisplays.end(), true);
   ApplyModePreset();
}

void StartupWizardModel::KeepExistingSetup()
{
   m_usingDetectedSetup = false;
   m_mainModeUserSet = false;
   CopyOutputSettings(m_draft, m_initial);
   m_draft.SetPlayer_BGSet(m_initial.GetPlayer_BGSet(), false);
   m_draft.SetPlayerVR_AskToTurnOn(m_initial.GetPlayerVR_AskToTurnOn(), false);
   m_mainMode = GetConfiguredMainMode(m_draft, m_detectedMode); // The mode the existing setup was made for
   const int bgSet = m_draft.GetPlayer_BGSet();
   m_vrHostMode = bgSet == 1 ? HostMode::Cabinet : bgSet == 2 ? HostMode::Desktop : HostMode::SingleScreen;

   // Derive the active set from the existing output assignment
   std::fill(m_activeDisplays.begin(), m_activeDisplays.end(), false);
   const int playfield = GetOutputDisplayIndex(VPXWindowId::VPXWINDOW_Playfield);
   if (playfield >= 0)
      m_activeDisplays[playfield] = true;
   else if (!m_displays.empty() && m_draft.GetWindow_Display(VPXWindowId::VPXWINDOW_Playfield).empty()) // Missing displays are reassigned below
      m_activeDisplays[SelectPlayfieldDisplay()] = true;
   for (int output = VPXWindowId::VPXWINDOW_Backglass; output <= VPXWindowId::VPXWINDOW_Topper; ++output)
      if (m_draft.GetWindow_Mode(output) == VPX::RenderOutput::OM_WINDOW)
         if (const int display = GetOutputDisplayIndex((VPXWindowId)output); display >= 0)
            m_activeDisplays[display] = true;
   m_layoutCustomized = true;

   // Outputs set up for a display that is not connected anymore (e.g. replaced, or renumbered by the OS)
   for (int output = VPXWindowId::VPXWINDOW_Playfield; output <= VPXWindowId::VPXWINDOW_Topper; ++output)
   {
      const string& displayId = m_draft.GetWindow_Display(output);
      const bool usesDisplay = output == VPXWindowId::VPXWINDOW_Playfield ? !displayId.empty() : m_draft.GetWindow_Mode(output) == VPX::RenderOutput::OM_WINDOW;
      m_missingDisplayOutputs[output] = usesDisplay && GetDisplayIndex(displayId) < 0;
   }
   for (int output = VPXWindowId::VPXWINDOW_Playfield; output <= VPXWindowId::VPXWINDOW_Topper; ++output)
      if (m_missingDisplayOutputs[output])
         ReassignMissingDisplay((VPXWindowId)output);
}

void StartupWizardModel::ReassignMissingDisplay(const VPXWindowId output)
{
   // Largest connected display not used by another output (landscape first for the playfield), kept outputs are never displaced.
   // The playfield always needs one: without a free display, it falls back to the detected one, taking it from an ancillary output
   if (m_displays.empty())
      return;
   int best = -1;
   int64_t bestScore = -1;
   for (int i = 0; i < (int)m_displays.size(); ++i)
   {
      const VPXWindowId user = GetDisplayMainOutput(i);
      if (user <= VPXWindowId::VPXWINDOW_Topper && user != output)
         continue;
      const auto& mode = m_displays[i].videomode;
      const bool landscape = mode.GetPixelWidth() >= mode.GetPixelHeight();
      const int64_t score = (int64_t)mode.GetPixelWidth() * mode.GetPixelHeight() + ((output == VPXWindowId::VPXWINDOW_Playfield && landscape) ? (int64_t(1) << 40) : 0);
      if (score > bestScore)
      {
         best = i;
         bestScore = score;
      }
   }
   if (best < 0 && output == VPXWindowId::VPXWINDOW_Playfield)
      best = SelectPlayfieldDisplay();
   if (best < 0)
   {
      DisableOutput(output);
      return;
   }
   m_activeDisplays[best] = true;
   if (output == VPXWindowId::VPXWINDOW_Playfield)
      if (const VPXWindowId user = GetDisplayMainOutput(best); user != VPXWindowId::VPXWINDOW_Playfield && user <= VPXWindowId::VPXWINDOW_Topper)
         DisableOutput(user);
   SetFloatingOutput(output, best);
}

void StartupWizardModel::UseDetectedOutput(const VPXWindowId output)
{
   if (m_displays.empty())
      return;
   // Detected layout for the current mode and active displays, then the draft restored except for this output
   Settings saved;
   CopyOutputSettings(saved, m_draft);
   const int bgSet = m_draft.GetPlayer_BGSet();
   const int askToTurnOn = m_draft.GetPlayerVR_AskToTurnOn();
   const vector<bool> activeDisplays = m_activeDisplays;
   ApplyModePreset();
   Settings detected;
   CopyOutputSettings(detected, m_draft, output);
   CopyOutputSettings(m_draft, saved);
   m_draft.SetPlayer_BGSet(bgSet, false);
   m_draft.SetPlayerVR_AskToTurnOn(askToTurnOn, false);
   m_activeDisplays = activeDisplays;
   CopyOutputSettings(m_draft, detected, output);

   // The output takes its detected display from any other ancillary output using it
   if (output == VPXWindowId::VPXWINDOW_Playfield || m_draft.GetWindow_Mode(output) == VPX::RenderOutput::OM_WINDOW)
   {
      const int display = GetOutputDisplayIndex(output);
      for (int other = VPXWindowId::VPXWINDOW_Backglass; other <= VPXWindowId::VPXWINDOW_Topper; ++other)
         if (other != output && m_draft.GetWindow_Mode(other) == VPX::RenderOutput::OM_WINDOW && GetOutputDisplayIndex((VPXWindowId)other) == display)
            DisableOutput((VPXWindowId)other);
   }
   SanitizeLayoutForActiveDisplays();
   m_layoutCustomized = true;
}

bool StartupWizardModel::ShouldAutoOpen(const Settings& appSettings) { return appSettings.GetPlayer_StartupWizardVersion() != kStartupWizardVersion && !appSettings.GetFrontend_SetupDone(); }

StartupWizardModel::MainMode StartupWizardModel::GetConfiguredMainMode(const Settings& settings, MainMode fallback)
{
   // Reverse of ApplyModePreset where the settings are conclusive: a cabinet view alone may be a desktop
   // preference, so Cabinet also needs an ancillary output window
   if (settings.GetPlayerVR_AskToTurnOn() == 0)
      return MainMode::VR;
   bool hasWindow = false, hasEmbedded = false;
   for (int output = VPXWindowId::VPXWINDOW_Backglass; output <= VPXWindowId::VPXWINDOW_Topper; ++output)
   {
      hasWindow |= settings.GetWindow_Mode(output) == VPX::RenderOutput::OM_WINDOW;
      hasEmbedded |= settings.GetWindow_Mode(output) == VPX::RenderOutput::OM_EMBEDDED;
   }
   if (settings.GetPlayer_BGSet() == 1 && hasWindow)
      return MainMode::Cabinet;
   if (settings.GetPlayer_BGSet() != 1 && hasEmbedded)
      return MainMode::Desktop;
   return fallback;
}

bool StartupWizardModel::HasExistingOutputSetup(const Settings& appSettings)
{
   if (appSettings.GetPlayer_BGSet() != Settings::GetPlayer_BGSet_Default() || !appSettings.GetPlayer_PlayfieldDisplay().empty())
      return true;
   for (int output = VPXWindowId::VPXWINDOW_Backglass; output <= VPXWindowId::VPXWINDOW_Topper; ++output)
      if (appSettings.GetWindow_Mode(output) != VPX::RenderOutput::OM_DISABLED)
         return true;
   return false;
}

void StartupWizardModel::SetMainMode(MainMode mode)
{
   m_mainModeUserSet = true;
   if (m_mainMode == mode)
      return;
   m_mainMode = mode;
   if (mode == MainMode::Cabinet || mode == MainMode::VR)
      std::fill(m_activeDisplays.begin(), m_activeDisplays.end(), true);
   ApplyModePreset();
}

bool StartupWizardModel::AdoptDetectedHMD()
{
   if (m_finished || m_mainModeUserSet || m_layoutCustomized || m_mainMode == MainMode::VR)
      return false;
   m_detectedMode = MainMode::VR;
   m_mainMode = MainMode::VR;
   std::fill(m_activeDisplays.begin(), m_activeDisplays.end(), true);
   ApplyModePreset();
   return true;
}

void StartupWizardModel::SetVRHostMode(HostMode mode)
{
   if (m_vrHostMode == mode)
      return;
   m_vrHostMode = mode;
   if (m_mainMode == MainMode::VR)
   {
      if (mode == HostMode::Cabinet)
         std::fill(m_activeDisplays.begin(), m_activeDisplays.end(), true);
      ApplyModePreset();
   }
}

bool StartupWizardModel::IsDisplayActive(int index) const { return index >= 0 && index < (int)m_activeDisplays.size() && m_activeDisplays[index]; }

int StartupWizardModel::GetActiveDisplayCount() const { return (int)std::count(m_activeDisplays.begin(), m_activeDisplays.end(), true); }

bool StartupWizardModel::SetDisplayActive(int index, bool active)
{
   if (index < 0 || index >= (int)m_activeDisplays.size())
      return false;
   if (!active && m_activeDisplays[index] && GetActiveDisplayCount() <= 1)
      return false;
   if (m_activeDisplays[index] == active)
      return true;
   m_activeDisplays[index] = active;
   if (!m_layoutCustomized)
      ApplyModePreset();
   else
      SanitizeLayoutForActiveDisplays();
   if (active && GetDisplayMainOutput(index) == (VPXWindowId)((int)VPXWindowId::VPXWINDOW_Topper + 1))
      for (int output = VPXWindowId::VPXWINDOW_Backglass; output <= VPXWindowId::VPXWINDOW_Topper; ++output)
         if (m_draft.GetWindow_Mode(output) == VPX::RenderOutput::OM_DISABLED)
         {
            AssignOutputToDisplay((VPXWindowId)output, index);
            break;
         }
   return true;
}

int StartupWizardModel::GetDisplayIndex(const string& displayId) const
{
   for (int i = 0; i < (int)m_displays.size(); ++i)
      if (m_displays[i].displayId == displayId)
         return i;
   return -1;
}

int StartupWizardModel::SelectPlayfieldDisplay() const
{
   int best = -1;
   int64_t bestArea = -1;
   for (int i = 0; i < (int)m_displays.size(); ++i)
   {
      if (!IsDisplayActive(i))
         continue;
      const auto& mode = m_displays[i].videomode;
      if (mode.GetPixelWidth() < mode.GetPixelHeight())
         continue;
      const int64_t area = (int64_t)mode.GetPixelWidth() * mode.GetPixelHeight();
      if (area > bestArea || (area == bestArea && best >= 0 && m_displays[i].isPrimary && !m_displays[best].isPrimary))
      {
         best = i;
         bestArea = area;
      }
   }
   if (best >= 0)
      return best;
   for (int i = 0; i < (int)m_displays.size(); ++i)
      if (IsDisplayActive(i) && m_displays[i].isPrimary)
         return i;
   for (int i = 0; i < (int)m_displays.size(); ++i)
      if (IsDisplayActive(i))
         return i;
   return 0;
}

vector<int> StartupWizardModel::GetAncillaryDisplayOrder(int playfieldDisplay) const
{
   vector<int> result;
   for (int i = 0; i < (int)m_displays.size(); ++i)
      if (i != playfieldDisplay && IsDisplayActive(i))
         result.push_back(i);
   std::ranges::sort(result,
      [this](int a, int b)
      {
         const auto& ma = m_displays[a].videomode;
         const auto& mb = m_displays[b].videomode;
         return (int64_t)mb.GetPixelWidth() * mb.GetPixelHeight() < (int64_t)ma.GetPixelWidth() * ma.GetPixelHeight();
      });
   return result;
}

vector<int> StartupWizardModel::GetOrderedActiveDisplays() const
{
   vector<int> result;
   for (int i = 0; i < (int)m_displays.size(); ++i)
      if (IsDisplayActive(i))
         result.push_back(i);
   return result;
}

StartupWizardModel::HostMode StartupWizardModel::GetEffectiveHostMode() const
{
   switch (m_mainMode)
   {
   case MainMode::Cabinet: return HostMode::Cabinet;
   case MainMode::SingleScreen: return HostMode::SingleScreen;
   case MainMode::VR: return m_vrHostMode;
   default: return HostMode::Desktop;
   }
}

void StartupWizardModel::SetFloatingOutput(VPXWindowId output, int displayIndex)
{
   if (displayIndex < 0 || displayIndex >= (int)m_displays.size())
      return;
   if (output != VPXWindowId::VPXWINDOW_Playfield)
      m_draft.SetWindow_Mode(output, VPX::RenderOutput::OM_WINDOW, false);
   m_draft.SetWindow_Display(output, m_displays[displayIndex].displayId, false);
   m_draft.SetWindow_FullScreen(output, VPX::Window::BorderlessFullscreen, false);
   const auto& mode = m_displays[displayIndex].videomode;
   m_draft.SetWindow_WndX(output, 0, false);
   m_draft.SetWindow_WndY(output, 0, false);
   m_draft.SetWindow_Width(output, mode.GetPixelWidth(), false);
   m_draft.SetWindow_Height(output, mode.GetPixelHeight(), false);
   m_draft.SetWindow_FSWidth(output, mode.GetPixelWidth(), false);
   m_draft.SetWindow_FSHeight(output, mode.GetPixelHeight(), false);
   m_draft.SetWindow_FSRefreshRate(output, mode.refreshrate, false);
   m_draft.SetWindow_FSColorDepth(output, mode.depth, false);
}

void StartupWizardModel::SetEmbeddedOutput(VPXWindowId output, int x, int y, int width, int height)
{
   m_draft.SetWindow_Mode(output, VPX::RenderOutput::OM_EMBEDDED, false);
   m_draft.SetWindow_WndX(output, x, false);
   m_draft.SetWindow_WndY(output, y, false);
   m_draft.SetWindow_Width(output, width, false);
   m_draft.SetWindow_Height(output, height, false);
}

void StartupWizardModel::DisableOutput(VPXWindowId output)
{
   if (output != VPXWindowId::VPXWINDOW_Playfield)
      m_draft.SetWindow_Mode(output, VPX::RenderOutput::OM_DISABLED, false);
}

void StartupWizardModel::ApplyModePreset()
{
   if (m_displays.empty())
      return;

   const HostMode hostMode = GetEffectiveHostMode();
   m_draft.SetPlayerVR_AskToTurnOn(m_mainMode == MainMode::VR ? 0 : 2, false);
   m_draft.SetPlayer_BGSet(hostMode == HostMode::Cabinet ? 1 : hostMode == HostMode::Desktop ? 2 : 0, false);

   const int playfield = SelectPlayfieldDisplay();
   SetFloatingOutput(VPXWindowId::VPXWINDOW_Playfield, playfield);
   const int pfW = m_displays[playfield].videomode.width;
   const int pfH = m_displays[playfield].videomode.height;
   const int embeddedW = std::max(160, pfW / 4);
   const int embeddedH = std::max(90, pfH / 4);

   if (hostMode == HostMode::Desktop)
   {
      for (size_t i = 0; i < m_activeDisplays.size(); ++i)
         m_activeDisplays[i] = (int)i == playfield;
      SetEmbeddedOutput(VPXWindowId::VPXWINDOW_Backglass, 8, 8, embeddedW, embeddedH);
      SetEmbeddedOutput(VPXWindowId::VPXWINDOW_ScoreView, std::max(8, pfW - embeddedW - 8), 8, embeddedW, embeddedH);
      DisableOutput(VPXWindowId::VPXWINDOW_Topper);
   }
   else if (hostMode == HostMode::SingleScreen)
   {
      for (size_t i = 0; i < m_activeDisplays.size(); ++i)
         m_activeDisplays[i] = (int)i == playfield;
      DisableOutput(VPXWindowId::VPXWINDOW_Backglass);
      DisableOutput(VPXWindowId::VPXWINDOW_ScoreView);
      DisableOutput(VPXWindowId::VPXWINDOW_Topper);
   }
   else
   {
      const vector<int> ancillary = GetAncillaryDisplayOrder(playfield);
      const VPXWindowId outputs[] = { VPXWindowId::VPXWINDOW_Backglass, VPXWindowId::VPXWINDOW_ScoreView, VPXWindowId::VPXWINDOW_Topper };
      for (int i = 0; i < 3; ++i)
      {
         if (i < (int)ancillary.size())
            SetFloatingOutput(outputs[i], ancillary[i]);
         else
            DisableOutput(outputs[i]);
      }
   }
   m_layoutCustomized = false;
}

int StartupWizardModel::GetOutputDisplayIndex(VPXWindowId output) const { return GetDisplayIndex(m_draft.GetWindow_Display(output)); }

VPXWindowId StartupWizardModel::GetDisplayMainOutput(int displayIndex) const
{
   if (GetOutputDisplayIndex(VPXWindowId::VPXWINDOW_Playfield) == displayIndex)
      return VPXWindowId::VPXWINDOW_Playfield;
   for (int output = VPXWindowId::VPXWINDOW_Backglass; output <= VPXWindowId::VPXWINDOW_Topper; ++output)
      if (m_draft.GetWindow_Mode(output) == VPX::RenderOutput::OM_WINDOW && GetOutputDisplayIndex((VPXWindowId)output) == displayIndex)
         return (VPXWindowId)output;
   return (VPXWindowId)(VPXWindowId::VPXWINDOW_Topper + 1); // None
}
bool StartupWizardModel::AssignOutputToDisplay(VPXWindowId output, int displayIndex)
{
   if (displayIndex < 0 || displayIndex >= (int)m_displays.size() || !IsDisplayActive(displayIndex))
      return false;
   const int playfieldDisplay = GetOutputDisplayIndex(VPXWindowId::VPXWINDOW_Playfield);
   if (output != VPXWindowId::VPXWINDOW_Playfield && displayIndex == playfieldDisplay)
      return false; // The playfield keeps its display: ancillary outputs use embedded overlays there

   if (const VPXWindowId previous = GetDisplayMainOutput(displayIndex); previous != output && previous != VPXWindowId::VPXWINDOW_Playfield && previous <= VPXWindowId::VPXWINDOW_Topper)
      DisableOutput(previous);
   SetFloatingOutput(output, displayIndex);
   m_layoutCustomized = true;
   return true;
}

void StartupWizardModel::SetOutputEmbedded(VPXWindowId output, bool embedded)
{
   if (output == VPXWindowId::VPXWINDOW_Playfield)
      return;
   if (!embedded)
   {
      DisableOutput(output);
   }
   else
   {
      const int playfield = GetOutputDisplayIndex(VPXWindowId::VPXWINDOW_Playfield);
      const int w = playfield >= 0 ? m_displays[playfield].videomode.width / 4 : 480;
      const int h = playfield >= 0 ? m_displays[playfield].videomode.height / 4 : 270;
      SetEmbeddedOutput(output, 8, 8, std::max(160, w), std::max(90, h));
   }
   m_layoutCustomized = true;
}

void StartupWizardModel::SanitizeLayoutForActiveDisplays()
{
   int playfield = GetOutputDisplayIndex(VPXWindowId::VPXWINDOW_Playfield);
   if (playfield < 0 || !IsDisplayActive(playfield))
   {
      playfield = SelectPlayfieldDisplay();
      SetFloatingOutput(VPXWindowId::VPXWINDOW_Playfield, playfield);
   }
   for (int output = VPXWindowId::VPXWINDOW_Backglass; output <= VPXWindowId::VPXWINDOW_Topper; ++output)
   {
      if (m_draft.GetWindow_Mode(output) != VPX::RenderOutput::OM_WINDOW)
         continue;
      const int display = GetOutputDisplayIndex((VPXWindowId)output);
      if (display < 0 || !IsDisplayActive(display) || display == playfield)
         DisableOutput((VPXWindowId)output);
   }
}

bool StartupWizardModel::NeedsRestart() const
{
   if (m_initial.GetPlayer_BGSet() != m_draft.GetPlayer_BGSet() || m_initial.GetPlayerVR_AskToTurnOn() != m_draft.GetPlayerVR_AskToTurnOn())
      return true;
   if (m_initial.GetWindow_Display(VPXWindowId::VPXWINDOW_Playfield) != m_draft.GetWindow_Display(VPXWindowId::VPXWINDOW_Playfield)
      || m_initial.GetWindow_FullScreen(VPXWindowId::VPXWINDOW_Playfield) != m_draft.GetWindow_FullScreen(VPXWindowId::VPXWINDOW_Playfield)
      || m_initial.GetWindow_WndX(VPXWindowId::VPXWINDOW_Playfield) != m_draft.GetWindow_WndX(VPXWindowId::VPXWINDOW_Playfield)
      || m_initial.GetWindow_WndY(VPXWindowId::VPXWINDOW_Playfield) != m_draft.GetWindow_WndY(VPXWindowId::VPXWINDOW_Playfield)
      || m_initial.GetWindow_Width(VPXWindowId::VPXWINDOW_Playfield) != m_draft.GetWindow_Width(VPXWindowId::VPXWINDOW_Playfield)
      || m_initial.GetWindow_Height(VPXWindowId::VPXWINDOW_Playfield) != m_draft.GetWindow_Height(VPXWindowId::VPXWINDOW_Playfield))
      return true;
   return m_initial.GetPlayer_ScreenWidth() != m_draft.GetPlayer_ScreenWidth() || m_initial.GetPlayer_ScreenHeight() != m_draft.GetPlayer_ScreenHeight()
      || m_initial.GetPlayer_ScreenInclination() != m_draft.GetPlayer_ScreenInclination() || m_initial.GetPlayer_LockbarWidth() != m_draft.GetPlayer_LockbarWidth()
      || m_initial.GetPlayer_LockbarHeight() != m_draft.GetPlayer_LockbarHeight() || m_initial.GetPlayer_ScreenPlayerX() != m_draft.GetPlayer_ScreenPlayerX()
      || m_initial.GetPlayer_ScreenPlayerY() != m_draft.GetPlayer_ScreenPlayerY() || m_initial.GetPlayer_ScreenPlayerZ() != m_draft.GetPlayer_ScreenPlayerZ();
}
void StartupWizardModel::CopyOutputSettings(Settings& dst, const Settings& src) const
{
   for (int output = VPXWindowId::VPXWINDOW_Playfield; output <= VPXWindowId::VPXWINDOW_Topper; ++output)
      CopyOutputSettings(dst, src, (VPXWindowId)output);
}

void StartupWizardModel::CopyOutputSettings(Settings& dst, const Settings& src, const VPXWindowId output) const
{
   if (output != VPXWindowId::VPXWINDOW_Playfield)
      dst.SetWindow_Mode(output, src.GetWindow_Mode(output), false);
   dst.SetWindow_Display(output, src.GetWindow_Display(output), false);
   dst.SetWindow_FullScreen(output, src.GetWindow_FullScreen(output), false);
   dst.SetWindow_WndX(output, src.GetWindow_WndX(output), false);
   dst.SetWindow_WndY(output, src.GetWindow_WndY(output), false);
   dst.SetWindow_Width(output, src.GetWindow_Width(output), false);
   dst.SetWindow_Height(output, src.GetWindow_Height(output), false);
   dst.SetWindow_FSWidth(output, src.GetWindow_FSWidth(output), false);
   dst.SetWindow_FSHeight(output, src.GetWindow_FSHeight(output), false);
   dst.SetWindow_FSRefreshRate(output, src.GetWindow_FSRefreshRate(output), false);
   dst.SetWindow_FSColorDepth(output, src.GetWindow_FSColorDepth(output), false);
   if (output != VPXWindowId::VPXWINDOW_Playfield)
      dst.SetWindow_Rotation(output, src.GetWindow_Rotation(output), false);
}

void StartupWizardModel::Finish(Settings& appSettings)
{
   if (m_finished)
      return;
   m_restartRequired = NeedsRestart();
   appSettings.SetPlayer_StartupWizardVersion(kStartupWizardVersion, false);
   appSettings.SetFrontend_SetupDone(true, false);
   appSettings.SetPlayer_BGSet(m_draft.GetPlayer_BGSet(), false);
   appSettings.SetPlayerVR_AskToTurnOn(m_draft.GetPlayerVR_AskToTurnOn(), false);
   CopyOutputSettings(appSettings, m_draft);
   appSettings.SetPlayer_ScreenWidth(m_draft.GetPlayer_ScreenWidth(), false);
   appSettings.SetPlayer_ScreenHeight(m_draft.GetPlayer_ScreenHeight(), false);
   appSettings.SetPlayer_ScreenInclination(m_draft.GetPlayer_ScreenInclination(), false);
   appSettings.SetPlayer_LockbarWidth(m_draft.GetPlayer_LockbarWidth(), false);
   appSettings.SetPlayer_LockbarHeight(m_draft.GetPlayer_LockbarHeight(), false);
   appSettings.SetPlayer_ScreenPlayerX(m_draft.GetPlayer_ScreenPlayerX(), false);
   appSettings.SetPlayer_ScreenPlayerY(m_draft.GetPlayer_ScreenPlayerY(), false);
   appSettings.SetPlayer_ScreenPlayerZ(m_draft.GetPlayer_ScreenPlayerZ(), false);
   appSettings.SetFrontend_TableFolders(m_draft.GetFrontend_TableFolders(), false);
   appSettings.Save();
   m_finished = true;
}

}
