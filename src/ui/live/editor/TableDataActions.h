// license:GPLv3+

#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

class Collection;
class Material;
class RenderProbe;
class Texture;

namespace VPX
{
class Sound;
}

namespace VPX::EditorUI
{

class EditorUI;
class PropertyPane;

// Actions of the table data resources, shared by the property panes and the outliner context menus.
// The file dialogs are asynchronous: their results are stored here and applied by Update, whichever
// pane was used to request the action (and whichever panes are visible when it completes).
class TableDataActions final
{
public:
   explicit TableDataActions(EditorUI &editor)
      : m_editor(editor)
   {
   }

   void Update();
   void RenderModal();
   // Drops the pending dialog results and the pending confirmation: they target the previous table's items
   void OnTableSwitch();

   void RenderImageActions(PropertyPane &props);
   void RenderSoundActions(PropertyPane &props);
   void RenderMaterialActions(PropertyPane &props);
   void RenderRenderProbeActions(PropertyPane &props, RenderProbe *probe);
   void RenderCollectionActions(PropertyPane &props, Collection *collection);

   // Context menu items of a resource row. nullptr renders the category menu, limited to
   // the actions that do not target a specific item.
   void RenderImageMenuItems(Texture *item, const std::function<void(std::function<void()>)> &defer = nullptr);
   void RenderSoundMenuItems(VPX::Sound *item, const std::function<void(std::function<void()>)> &defer = nullptr);
   void RenderMaterialMenuItems(Material *item, const std::function<void(std::function<void()>)> &defer = nullptr);
   void RenderRenderProbeMenuItems(RenderProbe *item, const std::function<void(std::function<void()>)> &defer = nullptr);
   void RenderCollectionMenuItems(Collection *item, const std::function<void(std::function<void()>)> &defer = nullptr);

private:
   void AddImages();
   void ExportImages(const std::vector<Texture *> &targets);
   void DeleteImages(std::vector<Texture *> targets);
   void ReimportImages(std::vector<Texture *> targets);
   void ReimportImageFrom(Texture *target);
   void ReimportAllImages();

   void AddSounds();
   void ExportSounds(const std::vector<VPX::Sound *> &targets);
   void DeleteSounds(std::vector<VPX::Sound *> targets);
   void ReimportSounds(std::vector<VPX::Sound *> targets);
   void ReimportSoundFrom(VPX::Sound *target);
   void ToggleSoundOutput(const std::vector<VPX::Sound *> &targets);

   void AddMaterial();
   void CloneMaterials(const std::vector<Material *> &targets);
   void ImportMaterials();
   void ExportMaterials(const std::vector<Material *> &targets);
   void DeleteMaterials(std::vector<Material *> targets);

   void AddRenderProbe();
   void DeleteRenderProbe(RenderProbe *probe);

   void DeleteCollection(Collection *collection);
   void MoveCollection(Collection *collection, int direction);

   void ApplyPendingImageActions();
   void ApplyPendingSoundActions();
   void ApplyPendingMaterialActions();
   void ReplaceImageInSelection(Texture *oldImage, Texture *newImage);

   template <class T> void RemoveFromSelection(std::vector<T *> &multiSel, T *&anchor, const std::vector<T *> &removed);
   void RequestConfirm(const std::string &message, const std::function<void()> &action);

   EditorUI &m_editor;

   // Results of the asynchronous SDL file dialogs. Since the dialogs are asynchronous, the item
   // selection at the time the action was requested is captured along the way.
   std::shared_ptr<std::vector<std::string>> m_pendingImageImport;
   std::shared_ptr<std::string> m_pendingImageReimport;
   Texture *m_pendingImageReimportTarget = nullptr;
   std::shared_ptr<std::string> m_pendingImageExport;
   std::vector<Texture *> m_pendingImageExportSel;
   std::shared_ptr<std::vector<std::string>> m_pendingSoundImport;
   std::shared_ptr<std::string> m_pendingSoundReimport;
   VPX::Sound *m_pendingSoundReimportTarget = nullptr;
   std::shared_ptr<std::string> m_pendingSoundExport;
   std::vector<VPX::Sound *> m_pendingSoundExportSel;
   std::shared_ptr<std::string> m_pendingMaterialImport;
   std::shared_ptr<std::string> m_pendingMaterialExport;
   std::vector<Material *> m_pendingMaterialExportSel;

   // Pending destructive action confirmation popup
   std::string m_confirmMessage;
   std::function<void()> m_confirmAction;
   bool m_confirmRequested = false;

   // When enabled, exported resource files are named after the object name instead of the import file name
   bool m_exportUseNames = false;
   // Last resource action result displayed in the actions section (e.g. files not found on reimport)
   std::string m_actionStatus;
};

}
