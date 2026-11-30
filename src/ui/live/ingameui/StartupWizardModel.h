// license:GPLv3+

#pragma once

#include "core/Settings.h"
#include "renderer/Window.h"

namespace VPX::InGameUI
{

// UI-independent draft and layout model of the startup wizard. All edits are
// made in a detached Settings copy; Finish is the only operation which writes
// them back to the application settings.
class StartupWizardModel final
{
public:
   enum class MainMode
   {
      Desktop,
      SingleScreen,
      Cabinet,
      VR,
   };
   enum class HostMode
   {
      Desktop,
      SingleScreen,
      Cabinet,
   };

   static constexpr int kStartupWizardVersion = 1;

   StartupWizardModel(const Settings& appSettings, const vector<VPX::Window::DisplayConfig>& displays, bool generatePreset, bool openXRHMDAvailable = false);

   Settings& GetDraft() { return m_draft; }
   const Settings& GetDraft() const { return m_draft; }
   const Settings& GetInitial() const { return m_initial; }
   const vector<VPX::Window::DisplayConfig>& GetDisplays() const { return m_displays; }

   MainMode GetMainMode() const { return m_mainMode; }
   // User-driven mode selection: a mode the user chose is never overridden by late HMD detection
   void SetMainMode(MainMode mode);
   // Adopts a newly detected HMD as the machine mode, unless the user already chose a mode or
   // customized the layout (which the adoption's preset regeneration would discard). Manual runs
   // start layout-customized by design and are therefore never adopted. Returns whether it changed.
   bool AdoptDetectedHMD();
   HostMode GetVRHostMode() const { return m_vrHostMode; }
   void SetVRHostMode(HostMode mode);
   bool ShowsCabinetStep() const { return m_mainMode == MainMode::Cabinet || m_mainMode == MainMode::VR; }

   bool IsDisplayActive(int index) const;
   bool SetDisplayActive(int index, bool active);
   int GetActiveDisplayCount() const;
   vector<int> GetOrderedActiveDisplays() const;

   // Outputs were configured before the wizard opened: kept by default, or replaced by the detected setup
   bool HasExistingSetup() const { return m_hasExistingSetup; }
   bool IsUsingDetectedSetup() const { return m_usingDetectedSetup; }
   void UseDetectedSetup(bool detected);
   // One output's settings from the detected layout (current mode and active displays), taking its display from another output
   void UseDetectedOutput(VPXWindowId output);
   // The kept setup put this output on a display that is not connected anymore: it was moved to a free display, or disabled
   bool IsOutputDisplayMissing(VPXWindowId output) const { return m_missingDisplayOutputs[output]; }

   void ApplyModePreset();
   void SanitizeLayoutForActiveDisplays();
   bool IsLayoutCustomized() const { return m_layoutCustomized; }
   void SetLayoutCustomized(bool customized) { m_layoutCustomized = customized; }

   int GetDisplayIndex(const string& displayId) const;
   int GetOutputDisplayIndex(VPXWindowId output) const;
   VPXWindowId GetDisplayMainOutput(int displayIndex) const;
   bool AssignOutputToDisplay(VPXWindowId output, int displayIndex);
   void SetOutputEmbedded(VPXWindowId output, bool embedded);

   bool NeedsRestart() const;
   void Finish(Settings& appSettings);
   bool IsFinished() const { return m_finished; }
   bool IsRestartRequired() const { return m_restartRequired; }

   // Auto open until the wizard is finished or dismissed with 'Don't ask again'
   static bool ShouldAutoOpen(const Settings& appSettings);
   // Main mode an existing setup was made for, fallback when the settings are not conclusive
   static MainMode GetConfiguredMainMode(const Settings& settings, MainMode fallback);
   // View mode, playfield display or an ancillary output configured (e.g. before the wizard existed)
   static bool HasExistingOutputSetup(const Settings& appSettings);

private:
   HostMode GetEffectiveHostMode() const;
   int SelectPlayfieldDisplay() const;
   vector<int> GetAncillaryDisplayOrder(int playfieldDisplay) const;
   void SetFloatingOutput(VPXWindowId output, int displayIndex);
   void SetEmbeddedOutput(VPXWindowId output, int x, int y, int width, int height);
   void DisableOutput(VPXWindowId output);
   void CopyOutputSettings(Settings& dst, const Settings& src) const;
   void CopyOutputSettings(Settings& dst, const Settings& src, VPXWindowId output) const;
   void KeepExistingSetup();
   void ReassignMissingDisplay(VPXWindowId output);

   Settings m_initial;
   Settings m_draft;
   vector<VPX::Window::DisplayConfig> m_displays;
   vector<bool> m_activeDisplays;
   MainMode m_mainMode = MainMode::Desktop;
   MainMode m_detectedMode = MainMode::Desktop; // Headset, else main display orientation
   HostMode m_vrHostMode = HostMode::Desktop;
   bool m_hasExistingSetup = false;
   bool m_usingDetectedSetup = false;
   std::array<bool, VPXWindowId::VPXWINDOW_Topper + 1> m_missingDisplayOutputs {};
   bool m_mainModeUserSet = false;
   bool m_layoutCustomized = false;
   bool m_finished = false;
   bool m_restartRequired = false;
};

}
