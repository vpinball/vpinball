// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "ui/live/ingameui/StartupWizardModel.h"

#include "doctest.h"

namespace
{

vector<VPX::Window::DisplayConfig> MakeDisplays(int count, bool portrait = false)
{
   vector<VPX::Window::DisplayConfig> displays;
   for (int i = 0; i < count; ++i)
   {
      VPX::Window::DisplayConfig display {};
      display.display = (SDL_DisplayID)(i + 1);
      display.displayId = std::format("Display{} [{}, 0]", i, i * 1920);
      display.displayName = std::format("Display {}", i + 1);
      display.isPrimary = i == 0;
      display.videomode = portrait ? VPX::Window::VideoMode { 1080, 1920, 1.f, 32, 60.f } : VPX::Window::VideoMode { 1920, 1080, 1.f, 32, 60.f };
      display.left = i * 1920;
      display.top = 0;
      displays.push_back(display);
   }
   return displays;
}

}

using VPX::InGameUI::StartupWizardModel;

TEST_CASE("StartupWizardModel")
{
   SUBCASE("initial mode follows the runtime and main display orientation")
   {
      Settings settings;
      settings.SetPlayer_BGSet(1, false); // A cabinet setting is not an automatic machine-mode indication
      CHECK(StartupWizardModel(settings, MakeDisplays(1), false).GetMainMode() == StartupWizardModel::MainMode::Desktop);
      CHECK(StartupWizardModel(settings, MakeDisplays(1, true), false).GetMainMode() == StartupWizardModel::MainMode::SingleScreen);
      CHECK(StartupWizardModel(settings, MakeDisplays(1), false, true).GetMainMode() == StartupWizardModel::MainMode::VR);
   }

   SUBCASE("late HMD detection adopts VR unless the draft was touched")
   {
      // First-run style preset generation: adoption applies while the user has not chosen a mode
      {
         Settings settings;
         StartupWizardModel model(settings, MakeDisplays(1), true);
         CHECK(model.GetMainMode() == StartupWizardModel::MainMode::Desktop);
         CHECK(model.AdoptDetectedHMD());
         CHECK(model.GetMainMode() == StartupWizardModel::MainMode::VR);
         CHECK(model.GetDraft().GetPlayerVR_AskToTurnOn() == 0);
         CHECK_FALSE(model.AdoptDetectedHMD()); // Already adopted
      }
      // A user-chosen mode is never overridden
      {
         Settings settings;
         StartupWizardModel model(settings, MakeDisplays(1), true);
         model.SetMainMode(StartupWizardModel::MainMode::SingleScreen);
         CHECK_FALSE(model.AdoptDetectedHMD());
         CHECK(model.GetMainMode() == StartupWizardModel::MainMode::SingleScreen);
      }
      // Selecting the initial mode still counts as a user choice
      {
         Settings settings;
         StartupWizardModel model(settings, MakeDisplays(1), true);
         model.SetMainMode(StartupWizardModel::MainMode::Desktop);
         CHECK_FALSE(model.AdoptDetectedHMD());
      }
      // Manual runs preserve the existing layout (layout-customized) and are never adopted
      {
         Settings settings;
         StartupWizardModel model(settings, MakeDisplays(1), false);
         CHECK(model.IsLayoutCustomized());
         CHECK_FALSE(model.AdoptDetectedHMD());
         CHECK(model.GetMainMode() == StartupWizardModel::MainMode::Desktop);
      }
      // A customized layout is preserved over the adoption's preset regeneration
      {
         Settings settings;
         StartupWizardModel model(settings, MakeDisplays(1), true);
         model.SetLayoutCustomized(true);
         CHECK_FALSE(model.AdoptDetectedHMD());
      }
      // Already VR from the constructor probe result: nothing to adopt
      {
         Settings settings;
         StartupWizardModel model(settings, MakeDisplays(1), true, true);
         CHECK(model.GetMainMode() == StartupWizardModel::MainMode::VR);
         CHECK_FALSE(model.AdoptDetectedHMD());
      }
      // Finished wizards are never mutated
      {
         Settings settings;
         StartupWizardModel model(settings, MakeDisplays(1), true);
         model.Finish(settings);
         CHECK_FALSE(model.AdoptDetectedHMD());
      }
   }

   SUBCASE("desktop preset embeds ancillary outputs")
   {
      Settings settings;
      StartupWizardModel model(settings, MakeDisplays(1), true);
      model.SetMainMode(StartupWizardModel::MainMode::Desktop);

      CHECK(model.GetDraft().GetPlayer_BGSet() == 2);
      CHECK(model.GetDraft().GetWindow_Mode(VPXWindowId::VPXWINDOW_Backglass) == VPX::RenderOutput::OM_EMBEDDED);
      CHECK(model.GetDraft().GetWindow_Mode(VPXWindowId::VPXWINDOW_ScoreView) == VPX::RenderOutput::OM_EMBEDDED);
      CHECK(model.GetDraft().GetWindow_Mode(VPXWindowId::VPXWINDOW_Topper) == VPX::RenderOutput::OM_DISABLED);
      CHECK(model.GetDraft().GetWindow_Display(VPXWindowId::VPXWINDOW_Playfield) == model.GetDisplays()[0].displayId);
   }

   SUBCASE("cabinet preset assigns ancillary outputs to ancillary displays")
   {
      Settings settings;
      settings.SetPlayer_BGSet(0, false);
      StartupWizardModel model(settings, MakeDisplays(2), true);
      model.SetMainMode(StartupWizardModel::MainMode::Cabinet);

      CHECK(model.GetDraft().GetPlayer_BGSet() == 1);
      CHECK(model.GetDraft().GetWindow_Mode(VPXWindowId::VPXWINDOW_Backglass) == VPX::RenderOutput::OM_WINDOW);
      CHECK(model.GetDraft().GetWindow_Display(VPXWindowId::VPXWINDOW_Backglass) == model.GetDisplays()[1].displayId);
      CHECK(model.GetDraft().GetWindow_Mode(VPXWindowId::VPXWINDOW_ScoreView) == VPX::RenderOutput::OM_DISABLED);
   }

   SUBCASE("at least one display stays active")
   {
      Settings settings;
      StartupWizardModel model(settings, MakeDisplays(1), true);
      CHECK_FALSE(model.SetDisplayActive(0, false));
      CHECK(model.IsDisplayActive(0));
   }

   SUBCASE("finish persists only at the end")
   {
      Settings settings;
      settings.SetPlayer_BGSet(0, false);
      const string initialPlayfieldDisplay = settings.GetWindow_Display(VPXWindowId::VPXWINDOW_Playfield);
      StartupWizardModel model(settings, MakeDisplays(1), true);
      model.SetMainMode(StartupWizardModel::MainMode::Desktop);
      model.GetDraft().SetFrontend_TableFolders("D:/Tables"s, false);

      CHECK(settings.GetWindow_Display(VPXWindowId::VPXWINDOW_Playfield) == initialPlayfieldDisplay);
      CHECK(settings.GetFrontend_TableFolders().empty());

      model.Finish(settings);
      CHECK(model.IsFinished());
      CHECK(settings.GetPlayer_BGSet() == 2);
      CHECK(settings.GetPlayer_StartupWizardVersion() == StartupWizardModel::kStartupWizardVersion);
      CHECK(settings.GetFrontend_TableFolders() == "D:/Tables");
      CHECK_FALSE(StartupWizardModel::ShouldAutoOpen(settings));
   }

   SUBCASE("dismissal stops auto open, existing output setups are detected")
   {
      Settings settings;
      CHECK(StartupWizardModel::ShouldAutoOpen(settings));
      CHECK_FALSE(StartupWizardModel::HasExistingOutputSetup(settings));
      settings.SetFrontend_SetupDone(true, false);
      CHECK_FALSE(StartupWizardModel::ShouldAutoOpen(settings));

      Settings cabinet;
      cabinet.SetPlayer_BGSet(1, false);
      CHECK(StartupWizardModel::HasExistingOutputSetup(cabinet));
      Settings backglass;
      backglass.SetWindow_Mode(VPXWindowId::VPXWINDOW_Backglass, VPX::RenderOutput::OM_WINDOW, false);
      CHECK(StartupWizardModel::HasExistingOutputSetup(backglass));
   }

   SUBCASE("an existing setup shows the mode it was made for")
   {
      Settings cabinet;
      cabinet.SetPlayer_BGSet(1, false);
      cabinet.SetWindow_Mode(VPXWindowId::VPXWINDOW_Backglass, VPX::RenderOutput::OM_WINDOW, false);
      CHECK(StartupWizardModel(cabinet, MakeDisplays(2), false).GetMainMode() == StartupWizardModel::MainMode::Cabinet);
      CHECK(StartupWizardModel(cabinet, MakeDisplays(2), true).GetMainMode() == StartupWizardModel::MainMode::Desktop); // First run preset: detection only

      Settings desktop;
      desktop.SetWindow_Mode(VPXWindowId::VPXWINDOW_Backglass, VPX::RenderOutput::OM_EMBEDDED, false);
      CHECK(StartupWizardModel(desktop, MakeDisplays(1, true), false).GetMainMode() == StartupWizardModel::MainMode::Desktop);

      Settings vr;
      vr.SetPlayerVR_AskToTurnOn(0, false);
      CHECK(StartupWizardModel(vr, MakeDisplays(1), false).GetMainMode() == StartupWizardModel::MainMode::VR);

      Settings inconclusive;
      inconclusive.SetPlayerVR_AskToTurnOn(2, false);
      CHECK(StartupWizardModel(inconclusive, MakeDisplays(1, true), false).GetMainMode() == StartupWizardModel::MainMode::SingleScreen); // Orientation guess
   }

   SUBCASE("existing setup: keep or detected, per output detected, missing displays")
   {
      Settings fresh;
      CHECK_FALSE(StartupWizardModel(fresh, MakeDisplays(2), true).HasExistingSetup()); // No choice offered to new users

      Settings cabinet;
      cabinet.SetPlayer_BGSet(1, false);
      cabinet.SetWindow_Display(VPXWindowId::VPXWINDOW_Playfield, "Display0 [0, 0]"s, false);
      cabinet.SetWindow_Mode(VPXWindowId::VPXWINDOW_Backglass, VPX::RenderOutput::OM_WINDOW, false);
      cabinet.SetWindow_Display(VPXWindowId::VPXWINDOW_Backglass, "Display1 [1920, 0]"s, false);
      cabinet.SetWindow_Width(VPXWindowId::VPXWINDOW_Backglass, 1234, false);
      StartupWizardModel model(cabinet, MakeDisplays(2), false);
      CHECK(model.HasExistingSetup());
      CHECK_FALSE(model.IsUsingDetectedSetup());
      CHECK(model.GetMainMode() == StartupWizardModel::MainMode::Cabinet);
      CHECK_FALSE(model.IsOutputDisplayMissing(VPXWindowId::VPXWINDOW_Backglass));
      CHECK(model.GetDraft().GetWindow_Width(VPXWindowId::VPXWINDOW_Backglass) == 1234);

      model.UseDetectedOutput(VPXWindowId::VPXWINDOW_Backglass); // Detected for the cabinet mode: full display size
      CHECK(model.GetDraft().GetWindow_Width(VPXWindowId::VPXWINDOW_Backglass) == 1920);
      CHECK(model.GetDraft().GetPlayer_BGSet() == 1);

      model.UseDetectedSetup(true); // Landscape displays: detected desktop preset
      CHECK(model.IsUsingDetectedSetup());
      CHECK(model.GetMainMode() == StartupWizardModel::MainMode::Desktop);
      CHECK(model.GetDraft().GetWindow_Mode(VPXWindowId::VPXWINDOW_Backglass) == VPX::RenderOutput::OM_EMBEDDED);

      model.UseDetectedSetup(false); // Back to the existing setup
      CHECK(model.GetMainMode() == StartupWizardModel::MainMode::Cabinet);
      CHECK(model.GetDraft().GetWindow_Width(VPXWindowId::VPXWINDOW_Backglass) == 1234);

      Settings moved;
      moved.Load(cabinet);
      moved.SetWindow_Display(VPXWindowId::VPXWINDOW_Playfield, "Unplugged [0, 0]"s, false);
      StartupWizardModel movedModel(moved, MakeDisplays(2), false);
      CHECK(movedModel.IsOutputDisplayMissing(VPXWindowId::VPXWINDOW_Playfield));
      CHECK(movedModel.GetOutputDisplayIndex(VPXWindowId::VPXWINDOW_Playfield) == 0); // The free display, not the backglass one
      CHECK(movedModel.GetDraft().GetWindow_Mode(VPXWindowId::VPXWINDOW_Backglass) == VPX::RenderOutput::OM_WINDOW); // Kept output not displaced

      Settings replaced;
      replaced.Load(cabinet);
      replaced.SetWindow_Display(VPXWindowId::VPXWINDOW_Backglass, "Replaced [1920, 0]"s, false);
      StartupWizardModel replacedModel(replaced, MakeDisplays(2), false);
      CHECK(replacedModel.IsOutputDisplayMissing(VPXWindowId::VPXWINDOW_Backglass));
      CHECK(replacedModel.GetOutputDisplayIndex(VPXWindowId::VPXWINDOW_Backglass) == 1); // Moved to the free display
      CHECK(replacedModel.IsDisplayActive(1));
   }
}
