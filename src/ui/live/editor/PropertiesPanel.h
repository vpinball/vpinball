// license:GPLv3+

#pragma once

#include <optional>

#include "audio/AudioPlayer.h"
#include "imgui/imgui.h"
#include "EditorAreaView.h"

class Collection;
enum class ViewSetupID : int;
class IEditable;
class Material;
class PinTable;
class Texture;
class RenderProbe;
struct WhereUsedInfo;
namespace VPX
{
class Sound;
}

namespace VPX::EditorUI
{

class EditorUI;
class EditorUIPart;
class PropertyPane;

// Panel displaying the properties of the current selection (table, camera view
// setup, image, material, render probe, sound or editable part). Hosted by a
// leaf of the area layout (several instances may coexist).
class PropertiesPanel : public EditorAreaView
{
public:
   explicit PropertiesPanel(EditorUI &editor);
   ~PropertiesPanel();

   AreaType GetType() const override { return AreaType::Properties; }
   void RenderPane(const AreaRect &rect, int leafId) override;
   void AppendStatusHints(vector<StatusHint> &hints) const override;
   nlohmann::json SaveSetup() const override;
   void LoadSetup(const nlohmann::json &j) override;

   // Default width of a newly hosted panel in logical pixels (scaled by the UI DPI)
   static constexpr float PaneWidth = 280.f;

   // Name of the main material of a part (empty when the type has none), e.g. for the outliner's 'm:' filter token
   static string PartMaterial(const IEditable *part);

private:
   void TableProperties(PropertyPane &props);
   bool TableInfoProperties(PropertyPane &props);
   void RenderTableInfoTab(PropertyPane &props);
   void RenderTableNotesTab(PropertyPane &props);
   bool RenderCustomInfoEditor(PropertyPane &props, PinTable *table);
   void ImageProperties(PropertyPane &props, Texture *image);
   void RenderProbeProperties(PropertyPane &props, RenderProbe *probe);
   void CameraProperties(PropertyPane &props, ViewSetupID bgSet);
   void MaterialProperties(PropertyPane &props, Material *material);
   void SoundProperties(PropertyPane &props, VPX::Sound *sound);
   void CollectionProperties(PropertyPane &props, Collection *collection);

   // Surround the pane of a multi-edit selection, exposing the co-edited parts' authored visibility (see EditorUIPart::BeginDirectEdit).
   // End closes the parts opened by Begin, even if the pane changed the selection in between (header part picker)
   void BeginCoEditedParts(const PropertyPane &props);
   void EndCoEditedParts(const PropertyPane &props);
   vector<std::shared_ptr<EditorUIPart>> m_coEditedParts; // Parts opened by BeginCoEditedParts
   // Rebuilds renderables & physics of the parts modified through the pane: the edited one, plus all co-edited parts of a multi-edit selection
   void RefreshEditedParts(PropertyPane &props);

   // Icon tabs of the pane's vertical rail: the item's own pane, a collection membership tab for
   // editable parts, and one tab per resource the displayed item references (materials, images,
   // render probes, sounds, fonts). For the table, the resources of the item tab's own fields
   // (playfield material & image, ball & backdrop images, color grading LUT, environment image)
   enum class PaneTab
   {
      Item,
      Collections,
      Material,
      Image,
      RenderProbe,
      Sound,
      Font,
      Info,
      Notes
   };
   // A rail tab: kind selects the icon and the rendered pane. Resource tabs (Material through Font)
   // are identified by the resource's name (a reimported or deleted object just falls back to the Item
   // tab) and carry the label of the referencing field for the tooltip
   struct UsedResource
   {
      PaneTab kind;
      string name;
      string role;
   };

   static void AddResourceTab(vector<UsedResource> &out, PaneTab kind, const string &name, const string &role);
   static void CollectPartResources(const IEditable *part, vector<UsedResource> &out);
   static void CollectTableResources(const PinTable *table, vector<UsedResource> &out);
   vector<UsedResource> BuildTabs(const PropertyPane &props, IEditable *displayed) const;
   void RenderItemTab(PropertyPane &props, bool uniformPartSel);
   void RenderCollectionsTab(PropertyPane &props, const bool readOnly); // readOnly: inspected live side (not saved)
   void RenderResourceTab(PropertyPane &props, const UsedResource &res);
   void RenderFontTab(PropertyPane &props);
   // The part field edits' undo wrapper (one undo step per edit gesture), shared by the item and font tabs
   void RenderPartEditWithUndo(PropertyPane &props, const std::function<void()> &renderFields);
   // The Startup/Live tab bar of inspection mode, rendered by every pane tab that has two states
   void WithStartupLiveTabs(PropertyPane &props, const std::function<void(bool isLive)> &content);
   static const char *TabIcon(PaneTab tab);
   static const char *TabKindName(PaneTab tab);

   void UsersSection(PropertyPane &props, const vector<WhereUsedInfo> &whereUsed);
   PaneTab m_tab = PaneTab::Item; // Active rail tab (resource tabs are identified by kind + m_tabResource)
   string m_tabResource; // Name of the resource shown by the active resource tab (empty otherwise)
   bool m_inspectShowStartup = false; // Startup/Live side of the inner tab bar while inspecting, mirrored for the rail's resource list
   bool m_inResourceTab = false; // While a resource tab renders, the shared resource panes skip their selection-driven *Actions sections
   bool m_profileChangeDeferred = false; // The physics profile combo opened the conversion wizard/warning: the table is unchanged (not dirty)
   bool m_selectLiveTab = true;
   ImGuiID m_prevActiveId = 0; // Item active on the previous frame (a different item taking the interaction ends the undo chain)
   size_t m_editChainRecord = 0; // Undo count just after the current interaction's record was kept (it is still the latest record while equal)
   int m_customInfoSelected = -1;

   // Sound preview state: the sound whose playback was started from the pane, and whether
   // playback was actually observed (PlaySound commands are dispatched asynchronously)
   VPX::Sound *m_playingSound = nullptr;
   bool m_playingSoundObserved = false;
   VPX::Sound *m_soundInfoFor = nullptr;
   std::optional<VPX::SoundSpec> m_soundInfo;
};

}
