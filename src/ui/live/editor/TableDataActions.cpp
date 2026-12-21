// license:GPLv3+

#include "core/stdafx.h"
#include "TableDataActions.h"

#include "core/player.h"
#include "core/SettingsService.h"
#include "parts/Collection.h"
#include "parts/Material.h"
#include "parts/Sound.h"
#include "renderer/RenderProbe.h"
#include "renderer/Texture.h"
#include "ui/live/EditorUI.h"
#include "ui/live/FileDialog.h"
#include "ui/live/IconsLucide.h"
#include "ui/live/ImGuiHelpers.h"
#include "ui/live/LiveUI.h"

#include "PropertyPane.h"

#include <fstream>

namespace VPX::EditorUI
{
namespace
{

   template <class T> bool ContainsItem(const vector<T *> &items, T *const item) { return std::ranges::find(items, item) != items.end(); }

   template <class T> vector<T *> ExistingItems(const vector<T *> &items, const vector<T *> &targets)
   {
      vector<T *> existing;
      for (T *const item : targets)
         if (ContainsItem(items, item) && !ContainsItem(existing, item))
            existing.push_back(item);
      return existing;
   }

   // Targets of a resource context menu: the whole selection when the row is selected, otherwise the row itself
   template <class T> vector<T *> MenuTargets(T *const item, const vector<T *> &selection)
   {
      if (item == nullptr)
         return {};
      if (ContainsItem(selection, item))
         return selection;
      return { item };
   }

   // Replaces 'old' by the image loaded from 'path', keeping 'old's name. When the file holds the
   // very same content, 'old' is kept and returned; when it fails to load, nullptr is returned.
   // 'dup' is set to another table image with the same content, when there is one.
   Texture *ReimportImageFile(PinTable *table, Texture *const old, const std::filesystem::path &path, Texture **dup = nullptr)
   {
      if (dup != nullptr)
         *dup = nullptr;
      Texture *const image = Texture::CreateFromFile(path);
      if (image == nullptr)
         return nullptr;
      if (dup != nullptr && !image->HasSameContent(*old))
         *dup = table->FindImageByContent(image);
      image->m_name = old->m_name;
      return table->ReImportImage(old, image);
   }

   void OpenMultipleFilesDialog(SDL_Window *window, const SDL_DialogFileFilter *filters, const char *dir, const std::shared_ptr<vector<string>> &result)
   {
      ShowOpenFileDialog(
         [](void *userdata, const char *const *filelist, int filter)
         {
            auto *res = static_cast<std::shared_ptr<vector<string>> *>(userdata);
            if (filelist != nullptr)
               for (int i = 0; filelist[i] != nullptr; i++)
                  (**res).push_back(filelist[i]);
            delete res;
         },
         new std::shared_ptr<vector<string>>(result), window, filters, 1, (dir != nullptr && *dir != '\0') ? dir : nullptr, true);
   }

   void OpenSingleFileDialog(SDL_Window *window, const SDL_DialogFileFilter *filters, const char *dir, const std::shared_ptr<string> &result)
   {
      ShowOpenFileDialog(
         [](void *userdata, const char *const *filelist, int filter)
         {
            auto *res = static_cast<std::shared_ptr<string> *>(userdata);
            if (filelist != nullptr && filelist[0] != nullptr)
               **res = filelist[0];
            delete res;
         },
         new std::shared_ptr<string>(result), window, filters, 1, (dir != nullptr && *dir != '\0') ? dir : nullptr, false);
   }

   void SaveFileDialog(SDL_Window *window, const SDL_DialogFileFilter *filters, const char *dir, const std::shared_ptr<string> &result)
   {
      ShowSaveFileDialog(
         [](void *userdata, const char *const *filelist, int filter)
         {
            auto *res = static_cast<std::shared_ptr<string> *>(userdata);
            if (filelist != nullptr && filelist[0] != nullptr)
               **res = filelist[0];
            delete res;
         },
         new std::shared_ptr<string>(result), window, filters, 1, (dir != nullptr && *dir != '\0') ? dir : nullptr);
   }

   void RunMenuAction(const std::function<void(std::function<void()>)> &defer, std::function<void()> action)
   {
      if (defer)
         defer(std::move(action));
      else
         action();
   }

} // namespace

void TableDataActions::Update()
{
   ApplyPendingImageActions();
   ApplyPendingSoundActions();
   ApplyPendingMaterialActions();
}

void TableDataActions::OnTableSwitch()
{
   // A dialog still open keeps its own result holder: dropping ours discards its result once it completes
   m_pendingImageImport = nullptr;
   m_pendingImageReimport = nullptr;
   m_pendingImageReimportTarget = nullptr;
   m_pendingImageExport = nullptr;
   m_pendingImageExportSel.clear();
   m_pendingSoundImport = nullptr;
   m_pendingSoundReimport = nullptr;
   m_pendingSoundReimportTarget = nullptr;
   m_pendingSoundExport = nullptr;
   m_pendingSoundExportSel.clear();
   m_pendingMaterialImport = nullptr;
   m_pendingMaterialExport = nullptr;
   m_pendingMaterialExportSel.clear();
   // An open confirmation modal stays until dismissed, but no longer acts
   m_confirmAction = nullptr;
   m_confirmRequested = false;
   m_actionStatus.clear();
}

void TableDataActions::RequestConfirm(const string &message, const std::function<void()> &action)
{
   m_confirmMessage = message;
   m_confirmAction = action;
   // Opened by RenderModal: popup IDs depend on the ID stack, and requests come from panel or outliner
   // windows while the modal belongs to the editor's overlay window
   m_confirmRequested = true;
}

void TableDataActions::RenderModal()
{
   constexpr const char *title = "Confirm Action###ConfirmTableDataAction";
   if (m_confirmRequested)
   {
      ImGui::OpenPopup(title);
      m_confirmRequested = false;
   }
   if (const MenuPopupPadding menuPad; ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
   {
      ImGui::TextWrapped("%s", m_confirmMessage.c_str());
      ImGui::Separator();
      if (ImGui::Button("OK"))
      {
         if (m_confirmAction)
            m_confirmAction();
         m_confirmAction = nullptr;
         ImGui::CloseCurrentPopup();
      }
      ImGui::SameLine();
      if (ImGui::Button("Cancel"))
      {
         m_confirmAction = nullptr;
         ImGui::CloseCurrentPopup();
      }
      ImGui::EndPopup();
   }
}

template <class T> void TableDataActions::RemoveFromSelection(std::vector<T *> &multiSel, T *&anchor, const std::vector<T *> &removed)
{
   std::erase_if(multiSel, [&removed](T *const item) { return std::find(removed.begin(), removed.end(), item) != removed.end(); });
   if (std::find(removed.begin(), removed.end(), anchor) != removed.end())
      anchor = multiSel.empty() ? nullptr : multiSel.back();
   bool activeRemoved = false;
   for (T *const item : removed)
      activeRemoved |= m_editor.m_selection == Selection(item);
   if (activeRemoved)
      m_editor.m_selection = multiSel.empty() ? Selection() : Selection(multiSel.back());
}


///////////////////////////////////////////////////////////////////////////////////////////////////
// Images

void TableDataActions::ReplaceImageInSelection(Texture *oldImage, Texture *newImage)
{
   EditorUI &editor = m_editor;
   std::replace(editor.m_multiSelImages.begin(), editor.m_multiSelImages.end(), oldImage, newImage);
   if (editor.m_selection == Selection(oldImage))
      editor.m_selection = (newImage != nullptr) ? Selection(newImage) : Selection();
   if (editor.m_outlinerImageAnchor == oldImage)
      editor.m_outlinerImageAnchor = newImage;
}

void TableDataActions::AddImages()
{
   EditorUI &editor = m_editor;
   if (editor.m_player->m_playfieldWnd == nullptr)
      return;
   m_pendingImageImport = std::make_shared<vector<string>>();
   const SDL_DialogFileFilter filters[] = { { "Image Files", "bmp;jpg;jpeg;png;tga;webp;exr;hdr" } };
   const string dir = PathToUTF8(PathFromString(g_settingsService.GetAppSettings().GetRecentDir_ImageDir())); // SDL expects UTF-8
   OpenMultipleFilesDialog(editor.m_player->m_playfieldWnd->GetCore(), filters, dir.c_str(), m_pendingImageImport);
}

void TableDataActions::ExportImages(const vector<Texture *> &targets)
{
   EditorUI &editor = m_editor;
   if (targets.empty() || editor.m_player->m_playfieldWnd == nullptr)
      return;
   m_pendingImageExportSel = targets;
   m_pendingImageExport = std::make_shared<string>();
   const SDL_DialogFileFilter filters[] = { { "Image Files", "bmp;jpg;jpeg;png;tga;webp;exr;hdr" } };
   const string dir = PathToUTF8(PathFromString(g_settingsService.GetAppSettings().GetRecentDir_ImageDir())); // SDL expects UTF-8
   SaveFileDialog(editor.m_player->m_playfieldWnd->GetCore(), filters, dir.c_str(), m_pendingImageExport);
}

void TableDataActions::DeleteImages(vector<Texture *> targets)
{
   RequestConfirm("Delete the selected image(s)?"s,
      [this, targets = std::move(targets)]()
      {
         EditorUI &editor = m_editor;
         PinTable *const table = editor.m_table;
         const vector<Texture *> existing = ExistingItems(table->m_vimage, targets);
         for (Texture *const tex : existing)
            table->RemoveImage(tex);
         RemoveFromSelection(editor.m_multiSelImages, editor.m_outlinerImageAnchor, existing);
         if (!existing.empty())
            table->SetNonUndoableDirty(SaveDirtyState::Dirty);
      });
}

void TableDataActions::ReimportImages(vector<Texture *> targets)
{
   RequestConfirm("Reimport the selected image(s) using their existing file path(s)?"s,
      [this, targets = std::move(targets)]()
      {
         EditorUI &editor = m_editor;
         PinTable *const table = editor.m_table;
         int missing = 0, unchanged = 0, replaced = 0, duplicated = 0;
         for (Texture *const old : ExistingItems(table->m_vimage, targets))
            if (!std::filesystem::exists(old->GetFilePath()))
               missing++;
            else
            {
               Texture *dup = nullptr;
               if (Texture *const tex = ReimportImageFile(table, old, old->GetFilePath(), &dup)) // On failure, the old image is kept
               {
                  if (tex != old)
                  {
                     ReplaceImageInSelection(old, tex);
                     replaced++;
                     if (dup != nullptr)
                        duplicated++;
                  }
                  else
                     unchanged++;
               }
               else
                  missing++;
            }
         if (missing > 0)
            m_actionStatus = std::to_string(missing) + " file(s) not found or failed to load";
         else if (unchanged > 0)
            m_actionStatus = std::to_string(unchanged) + " image(s) already up to date"s;
         if (duplicated > 0)
            editor.m_liveUI.PushNotification(std::to_string(duplicated) + " image(s) are now duplicates of existing images"s, 8000);
         if (replaced > 0)
            table->SetNonUndoableDirty(SaveDirtyState::Dirty);
      });
}

void TableDataActions::ReimportImageFrom(Texture *target)
{
   RequestConfirm("Reimport the selected image using a different file path?"s,
      [this, target]()
      {
         EditorUI &editor = m_editor;
         if (target == nullptr || editor.m_player->m_playfieldWnd == nullptr)
            return;
         m_pendingImageReimportTarget = target;
         m_pendingImageReimport = std::make_shared<string>();
         const SDL_DialogFileFilter filters[] = { { "Image Files", "bmp;jpg;jpeg;png;tga;webp;exr;hdr" } };
         const string dir = PathToUTF8(PathFromString(g_settingsService.GetAppSettings().GetRecentDir_ImageDir())); // SDL expects UTF-8
         OpenSingleFileDialog(editor.m_player->m_playfieldWnd->GetCore(), filters, dir.c_str(), m_pendingImageReimport);
      });
}

void TableDataActions::ReimportAllImages()
{
   EditorUI &editor = m_editor;
   PinTable *const table = editor.m_table;
   const vector<Texture *> all = table->m_vimage;
   int missing = 0, unchanged = 0, replaced = 0, duplicated = 0;
   for (Texture *const old : all)
      if (!std::filesystem::exists(old->GetFilePath()))
         missing++;
      else
      {
         Texture *dup = nullptr;
         if (Texture *const tex = ReimportImageFile(table, old, old->GetFilePath(), &dup)) // On failure, the old image is kept
         {
            if (tex != old)
            {
               ReplaceImageInSelection(old, tex);
               replaced++;
               if (dup != nullptr)
                  duplicated++;
            }
            else
               unchanged++;
         }
         else
            missing++;
      }
   if (missing > 0)
      m_actionStatus = std::to_string(missing) + " file(s) not found or failed to load";
   else if (unchanged > 0)
      m_actionStatus = std::to_string(unchanged) + " image(s) already up to date"s;
   if (duplicated > 0)
      editor.m_liveUI.PushNotification(std::to_string(duplicated) + " image(s) are now duplicates of existing images"s, 8000);
   if (replaced > 0)
      table->SetNonUndoableDirty(SaveDirtyState::Dirty);
}

void TableDataActions::ApplyPendingImageActions()
{
   EditorUI &editor = m_editor;
   PinTable *const table = editor.m_table;
   vector<Texture *> &sel = editor.m_multiSelImages;

   if (m_pendingImageImport && !m_pendingImageImport->empty())
   {
      vector<Texture *> imported;
      int reused = 0;
      for (const string &file : *m_pendingImageImport)
         if (Texture *const loaded = Texture::CreateFromFile(PathFromUTF8(file)))
         {
            Texture *const tex = table->ImportImage(loaded);
            reused += (tex != loaded) ? 1 : 0; // A file identical to an existing image is not imported again: the existing image is used
            imported.push_back(tex);
         }
      g_settingsService.GetAppSettings().SetRecentDir_ImageDir(PathToString(PathFromUTF8(m_pendingImageImport->front()).parent_path()), false);
      m_pendingImageImport = nullptr;
      if (reused > 0)
         editor.m_liveUI.PushNotification(std::to_string(reused) + " file(s) were already in the table: the existing image(s) were used"s, 8000);
      if (!imported.empty())
      {
         sel = imported;
         editor.m_selection = Selection(imported.back());
         editor.m_outlinerImageAnchor = imported.back();
         if (reused < static_cast<int>(imported.size()))
            table->SetNonUndoableDirty(SaveDirtyState::Dirty);
      }
      else
         m_actionStatus = "Failed to import the selected file(s)"s;
   }
   if (m_pendingImageReimport && !m_pendingImageReimport->empty())
   {
      const string file = *m_pendingImageReimport;
      m_pendingImageReimport = nullptr;
      Texture *const old = m_pendingImageReimportTarget;
      m_pendingImageReimportTarget = nullptr;
      if (old != nullptr && ContainsItem(table->m_vimage, old))
      {
         // ReimportImageFile replaces and deletes the old image, unless the file content is unchanged
         Texture *dup = nullptr;
         Texture *const tex = ReimportImageFile(table, old, PathFromUTF8(file), &dup);
         if (tex == nullptr)
            m_actionStatus = "Failed to reimport '"s + file + '\'';
         else
         {
            if (tex != old)
            {
               ReplaceImageInSelection(old, tex);
               table->SetNonUndoableDirty(SaveDirtyState::Dirty);
            }
            else
               editor.m_liveUI.PushNotification("'"s + old->m_name + "' is already up to date"s, 8000);
            if (dup != nullptr)
               editor.m_liveUI.PushNotification("'"s + tex->m_name + "' is now a duplicate of image '"s + dup->m_name + "'"s, 8000);
         }
         g_settingsService.GetAppSettings().SetRecentDir_ImageDir(PathToString(PathFromUTF8(file).parent_path()), false);
      }
   }
   if (m_pendingImageExport && !m_pendingImageExport->empty())
   {
      const std::filesystem::path path = PathFromUTF8(*m_pendingImageExport);
      m_pendingImageExport = nullptr;
      // Like the Win32 dialog: with multiple selected images, only the folder of the picked file is used
      int failed = 0;
      for (Texture *tex : m_pendingImageExportSel)
      {
         if (!ContainsItem(table->m_vimage, tex))
            continue;
         std::filesystem::path file = (m_pendingImageExportSel.size() > 1)
            ? path.parent_path() / (m_exportUseNames ? (PathFromString(tex->m_name) += tex->GetFilePath().extension()) : tex->GetFilePath().filename())
            : path;
         if (m_pendingImageExportSel.size() == 1 && file.extension().empty())
            file += tex->GetFilePath().extension();
         if (!tex->SaveFile(file))
            failed++;
      }
      m_pendingImageExportSel.clear();
      if (failed > 0)
         m_actionStatus = "Failed to export "s + std::to_string(failed) + " image(s)"s;
      g_settingsService.GetAppSettings().SetRecentDir_ImageDir(PathToString(path.parent_path()), false);
   }
}

void TableDataActions::RenderImageActions(PropertyPane &props)
{
   EditorUI &editor = m_editor;
   PinTable *const table = editor.m_table;
   vector<Texture *> &sel = editor.m_multiSelImages;

   if (props.BeginSection("Actions"s))
   {
      const bool canImport = editor.m_player->m_playfieldWnd != nullptr;
      ImGui::BeginDisabled(!canImport);
      if (IconButtonInk(ICON_LC_PLUS " Add", "##ImageAdd"))
         AddImages();
      ImGui::EndDisabled();

      ImGui::SameLine();
      ImGui::BeginDisabled(sel.empty());
      if (IconButtonInk(ICON_LC_TRASH " Delete", "##ImageDelete"))
         DeleteImages(sel);
      ImGui::EndDisabled();

      ImGui::SameLine();
      ImGui::BeginDisabled(sel.empty() || !canImport);
      if (IconButtonInk(ICON_LC_DOWNLOAD " Export", "##ImageExport"))
         ExportImages(sel);
      ImGui::EndDisabled();

      // --

      ImGui::BeginDisabled(sel.empty());
      if (IconButtonInk(ICON_LC_IMPORT " Reimport", "##ImageReimport"))
         ReimportImages(sel);

      ImGui::SameLine();
      ImGui::BeginDisabled(sel.size() != 1);
      if (IconButtonInk(ICON_LC_IMPORT " Reimport From", "##ImageReimportFrom"))
         ReimportImageFrom(sel.empty() ? nullptr : sel.back());
      ImGui::EndDisabled();

      ImGui::SameLine();
      ImGui::BeginDisabled(table->m_vimage.empty());
      if (IconButtonInk(ICON_LC_IMPORT " Reimport All", "##ImageReimportAll"))
         ReimportAllImages();
      ImGui::EndDisabled();

      ImGui::EndDisabled();

      // --
      ImGui::Checkbox("Use names on export", &m_exportUseNames);
      if (!m_actionStatus.empty())
         ImGui::TextColored(ImVec4(1.f, 0.4f, 0.4f, 1.f), "%s", m_actionStatus.c_str());
      props.EndSection();
   }
}

void TableDataActions::RenderImageMenuItems(Texture *item, const std::function<void(std::function<void()>)> &defer)
{
   EditorUI &editor = m_editor;
   PinTable *const table = editor.m_table;
   const vector<Texture *> targets = MenuTargets(item, editor.m_multiSelImages);
   const bool canEdit = editor.m_table->m_liveBaseTable == nullptr && !editor.m_table->IsLocked();
   const bool canImport = canEdit && editor.m_player->m_playfieldWnd != nullptr;
   if (ImGui::MenuItem(ICON_LC_PLUS " Add", nullptr, false, canImport))
      RunMenuAction(defer, [this] { AddImages(); });
   if (item != nullptr)
   {
      if (ImGui::MenuItem(ICON_LC_TRASH " Delete", nullptr, false, canEdit && !targets.empty()))
         RunMenuAction(defer, [this, targets] { DeleteImages(targets); });
      ImGui::Separator();
      if (ImGui::MenuItem(ICON_LC_DOWNLOAD " Export", nullptr, false, canImport && !targets.empty()))
         RunMenuAction(defer, [this, targets] { ExportImages(targets); });
      if (ImGui::MenuItem(ICON_LC_IMPORT " Reimport", nullptr, false, canEdit && !targets.empty()))
         RunMenuAction(defer, [this, targets] { ReimportImages(targets); });
      if (ImGui::MenuItem(ICON_LC_IMPORT " Reimport From", nullptr, false, canEdit && targets.size() == 1))
         RunMenuAction(defer, [this, targets] { ReimportImageFrom(targets.back()); });
   }
   if (ImGui::MenuItem(ICON_LC_IMPORT " Reimport All", nullptr, false, canEdit && !table->m_vimage.empty()))
      RunMenuAction(defer, [this] { ReimportAllImages(); });
}


///////////////////////////////////////////////////////////////////////////////////////////////////
// Sounds

void TableDataActions::AddSounds()
{
   EditorUI &editor = m_editor;
   if (editor.m_player->m_playfieldWnd == nullptr)
      return;
   m_pendingSoundImport = std::make_shared<vector<string>>();
   const SDL_DialogFileFilter filters[] = { { "Sound Files", "wav;ogg;opus;mp3;flac" } };
   const string dir = PathToUTF8(PathFromString(g_settingsService.GetAppSettings().GetRecentDir_SoundDir())); // SDL expects UTF-8
   OpenMultipleFilesDialog(editor.m_player->m_playfieldWnd->GetCore(), filters, dir.c_str(), m_pendingSoundImport);
}

void TableDataActions::ExportSounds(const vector<VPX::Sound *> &targets)
{
   EditorUI &editor = m_editor;
   if (targets.empty() || editor.m_player->m_playfieldWnd == nullptr)
      return;
   m_pendingSoundExportSel = targets;
   m_pendingSoundExport = std::make_shared<string>();
   const SDL_DialogFileFilter filters[] = { { "Sound Files", "wav;ogg;opus;mp3;flac" } };
   const string dir = PathToUTF8(PathFromString(g_settingsService.GetAppSettings().GetRecentDir_SoundDir())); // SDL expects UTF-8
   SaveFileDialog(editor.m_player->m_playfieldWnd->GetCore(), filters, dir.c_str(), m_pendingSoundExport);
}

void TableDataActions::DeleteSounds(vector<VPX::Sound *> targets)
{
   RequestConfirm("Delete the selected sound(s)?"s,
      [this, targets = std::move(targets)]()
      {
         EditorUI &editor = m_editor;
         PinTable *const table = editor.m_table;
         const vector<VPX::Sound *> existing = ExistingItems(table->m_vsound, targets);
         for (VPX::Sound *const sound : existing)
            table->RemoveSound(sound);
         RemoveFromSelection(editor.m_multiSelSounds, editor.m_outlinerSoundAnchor, existing);
         if (!existing.empty())
            table->SetNonUndoableDirty(SaveDirtyState::Dirty);
      });
}

void TableDataActions::ReimportSounds(vector<VPX::Sound *> targets)
{
   RequestConfirm("Reimport the selected sound(s) using their existing file path(s)?"s,
      [this, targets = std::move(targets)]()
      {
         EditorUI &editor = m_editor;
         PinTable *const table = editor.m_table;
         int missing = 0;
         for (VPX::Sound *const sound : ExistingItems(table->m_vsound, targets))
            if (std::filesystem::exists(sound->GetImportPath()))
               table->ReImportSound(sound, sound->GetImportPath());
            else
               missing++;
         if (missing > 0)
            m_actionStatus = std::to_string(missing) + " file(s) not found"s;
         table->SetNonUndoableDirty(SaveDirtyState::Dirty);
      });
}

void TableDataActions::ReimportSoundFrom(VPX::Sound *target)
{
   RequestConfirm("Reimport the selected sound using a different file path?"s,
      [this, target]()
      {
         EditorUI &editor = m_editor;
         if (target == nullptr || editor.m_player->m_playfieldWnd == nullptr)
            return;
         m_pendingSoundReimportTarget = target;
         m_pendingSoundReimport = std::make_shared<string>();
         const SDL_DialogFileFilter filters[] = { { "Sound Files", "wav;ogg;opus;mp3;flac" } };
         const string dir = PathToUTF8(PathFromString(g_settingsService.GetAppSettings().GetRecentDir_SoundDir())); // SDL expects UTF-8
         OpenSingleFileDialog(editor.m_player->m_playfieldWnd->GetCore(), filters, dir.c_str(), m_pendingSoundReimport);
      });
}

void TableDataActions::ToggleSoundOutput(const vector<VPX::Sound *> &targets)
{
   EditorUI &editor = m_editor;
   PinTable *const table = editor.m_table;
   for (VPX::Sound *const sound : ExistingItems(table->m_vsound, targets))
      sound->SetOutputTarget((sound->GetOutputTarget() != VPX::SNDOUT_BACKGLASS) ? VPX::SNDOUT_BACKGLASS : VPX::SNDOUT_TABLE);
   if (!targets.empty())
      table->SetNonUndoableDirty(SaveDirtyState::Dirty);
}

void TableDataActions::ApplyPendingSoundActions()
{
   EditorUI &editor = m_editor;
   PinTable *const table = editor.m_table;
   vector<VPX::Sound *> &sel = editor.m_multiSelSounds;

   if (m_pendingSoundImport && !m_pendingSoundImport->empty())
   {
      vector<VPX::Sound *> imported;
      for (const string &file : *m_pendingSoundImport)
         if (VPX::Sound *const sound = table->ImportSound(PathFromUTF8(file)))
            imported.push_back(sound);
      g_settingsService.GetAppSettings().SetRecentDir_SoundDir(PathToString(PathFromUTF8(m_pendingSoundImport->front()).parent_path()), false);
      m_pendingSoundImport = nullptr;
      if (!imported.empty())
      {
         sel = imported;
         editor.m_selection = Selection(imported.back());
         editor.m_outlinerSoundAnchor = imported.back();
         table->SetNonUndoableDirty(SaveDirtyState::Dirty);
      }
      else
         m_actionStatus = "Failed to import the selected file(s)"s;
   }
   if (m_pendingSoundReimport && !m_pendingSoundReimport->empty())
   {
      const string file = *m_pendingSoundReimport;
      m_pendingSoundReimport = nullptr;
      if (m_pendingSoundReimportTarget != nullptr && ContainsItem(table->m_vsound, m_pendingSoundReimportTarget))
      {
         table->ReImportSound(m_pendingSoundReimportTarget, PathFromUTF8(file));
         table->SetNonUndoableDirty(SaveDirtyState::Dirty);
      }
      m_pendingSoundReimportTarget = nullptr;
      g_settingsService.GetAppSettings().SetRecentDir_SoundDir(PathToString(PathFromUTF8(file).parent_path()), false);
   }
   if (m_pendingSoundExport && !m_pendingSoundExport->empty())
   {
      const std::filesystem::path path = PathFromUTF8(*m_pendingSoundExport);
      m_pendingSoundExport = nullptr;
      // Like the Win32 dialog: with multiple selected sounds, only the folder of the picked file is used
      int failed = 0;
      for (VPX::Sound *sound : m_pendingSoundExportSel)
      {
         if (!ContainsItem(table->m_vsound, sound))
            continue;
         std::filesystem::path file = (m_pendingSoundExportSel.size() > 1)
            ? path.parent_path() / (m_exportUseNames ? (PathFromString(sound->GetName()) += sound->GetImportPath().extension()) : sound->GetImportPath().filename())
            : path;
         if (m_pendingSoundExportSel.size() == 1 && file.extension().empty())
            file += sound->GetImportPath().extension();
         if (!table->ExportSound(sound, file))
            failed++;
      }
      m_pendingSoundExportSel.clear();
      if (failed > 0)
         m_actionStatus = "Failed to export "s + std::to_string(failed) + " sound(s)"s;
      g_settingsService.GetAppSettings().SetRecentDir_SoundDir(PathToString(path.parent_path()), false);
   }
}

void TableDataActions::RenderSoundActions(PropertyPane &props)
{
   EditorUI &editor = m_editor;
   vector<VPX::Sound *> &sel = editor.m_multiSelSounds;

   if (props.BeginSection("Actions"s))
   {
      const bool canImport = editor.m_player->m_playfieldWnd != nullptr;
      ImGui::BeginDisabled(!canImport);
      if (IconButtonInk(ICON_LC_PLUS " Add", "##SoundAdd"))
         AddSounds();
      ImGui::EndDisabled();

      ImGui::SameLine();
      ImGui::BeginDisabled(sel.empty());
      if (IconButtonInk(ICON_LC_TRASH " Delete", "##SoundDelete"))
         DeleteSounds(sel);
      ImGui::EndDisabled();

      ImGui::SameLine();
      ImGui::BeginDisabled(sel.empty());
      if (IconButtonInk(ICON_LC_IMPORT " Reimport", "##SoundReimport"))
         ReimportSounds(sel);
      ImGui::EndDisabled();

      ImGui::SameLine();
      ImGui::BeginDisabled(sel.size() != 1);
      if (IconButtonInk(ICON_LC_IMPORT " Reimport From", "##SoundReimportFrom"))
         ReimportSoundFrom(sel.empty() ? nullptr : sel.back());
      ImGui::EndDisabled();

      ImGui::BeginDisabled(sel.empty() || !canImport);
      if (IconButtonInk(ICON_LC_DOWNLOAD " Export", "##SoundExport"))
         ExportSounds(sel);
      ImGui::EndDisabled();

      ImGui::SameLine();
      ImGui::BeginDisabled(sel.empty());
      if (ImGui::Button("Toggle Table/Backglass"))
         ToggleSoundOutput(sel);
      ImGui::EndDisabled();

      ImGui::Checkbox("Use names on export", &m_exportUseNames);
      if (!m_actionStatus.empty())
         ImGui::TextColored(ImVec4(1.f, 0.4f, 0.4f, 1.f), "%s", m_actionStatus.c_str());
      props.EndSection();
   }
}

void TableDataActions::RenderSoundMenuItems(VPX::Sound *item, const std::function<void(std::function<void()>)> &defer)
{
   EditorUI &editor = m_editor;
   const vector<VPX::Sound *> targets = MenuTargets(item, editor.m_multiSelSounds);
   const bool canEdit = editor.m_table->m_liveBaseTable == nullptr && !editor.m_table->IsLocked();
   const bool canImport = canEdit && editor.m_player->m_playfieldWnd != nullptr;
   if (ImGui::MenuItem(ICON_LC_PLUS " Add", nullptr, false, canImport))
      RunMenuAction(defer, [this] { AddSounds(); });
   if (item != nullptr)
   {
      if (ImGui::MenuItem(ICON_LC_TRASH " Delete", nullptr, false, canEdit && !targets.empty()))
         RunMenuAction(defer, [this, targets] { DeleteSounds(targets); });
      ImGui::Separator();
      if (ImGui::MenuItem(ICON_LC_IMPORT " Reimport", nullptr, false, canEdit && !targets.empty()))
         RunMenuAction(defer, [this, targets] { ReimportSounds(targets); });
      if (ImGui::MenuItem(ICON_LC_IMPORT " Reimport From", nullptr, false, canEdit && targets.size() == 1))
         RunMenuAction(defer, [this, targets] { ReimportSoundFrom(targets.back()); });
      if (ImGui::MenuItem(ICON_LC_DOWNLOAD " Export", nullptr, false, canImport && !targets.empty()))
         RunMenuAction(defer, [this, targets] { ExportSounds(targets); });
      if (ImGui::MenuItem("Toggle Table/Backglass", nullptr, false, canEdit && !targets.empty()))
         RunMenuAction(defer, [this, targets] { ToggleSoundOutput(targets); });
   }
}


///////////////////////////////////////////////////////////////////////////////////////////////////
// Materials

void TableDataActions::AddMaterial()
{
   EditorUI &editor = m_editor;
   PinTable *const table = editor.m_table;
   Material *const pmat = new Material();
   pmat->SetNewPhysicsDefaults();
   table->AddMaterial(pmat);
   editor.m_multiSelMaterials.clear();
   editor.m_multiSelMaterials.push_back(pmat);
   editor.m_selection = Selection(pmat);
   editor.m_outlinerMaterialAnchor = pmat;
   table->SetNonUndoableDirty(SaveDirtyState::Dirty);
}

void TableDataActions::CloneMaterials(const vector<Material *> &targets)
{
   EditorUI &editor = m_editor;
   PinTable *const table = editor.m_table;
   vector<Material *> clones;
   for (Material *const mat : ExistingItems(table->m_materials, targets))
   {
      Material *const pmat = new Material(mat);
      table->AddMaterial(pmat);
      clones.push_back(pmat);
   }
   if (clones.empty())
      return;
   editor.m_multiSelMaterials = clones;
   editor.m_selection = Selection(clones.back());
   editor.m_outlinerMaterialAnchor = clones.back();
   table->SetNonUndoableDirty(SaveDirtyState::Dirty);
}

void TableDataActions::ImportMaterials()
{
   EditorUI &editor = m_editor;
   if (editor.m_player->m_playfieldWnd == nullptr)
      return;
   m_pendingMaterialImport = std::make_shared<string>();
   const SDL_DialogFileFilter filters[] = { { "Material Files", "mat" } };
   const string dir = PathToUTF8(PathFromString(g_settingsService.GetAppSettings().GetRecentDir_MaterialDir())); // SDL expects UTF-8
   OpenSingleFileDialog(editor.m_player->m_playfieldWnd->GetCore(), filters, dir.c_str(), m_pendingMaterialImport);
}

void TableDataActions::ExportMaterials(const vector<Material *> &targets)
{
   EditorUI &editor = m_editor;
   if (targets.empty() || editor.m_player->m_playfieldWnd == nullptr)
      return;
   m_pendingMaterialExportSel = targets;
   m_pendingMaterialExport = std::make_shared<string>();
   const SDL_DialogFileFilter filters[] = { { "Material Files", "mat" } };
   const string dir = PathToUTF8(PathFromString(g_settingsService.GetAppSettings().GetRecentDir_MaterialDir())); // SDL expects UTF-8
   SaveFileDialog(editor.m_player->m_playfieldWnd->GetCore(), filters, dir.c_str(), m_pendingMaterialExport);
}

void TableDataActions::DeleteMaterials(vector<Material *> targets)
{
   RequestConfirm("Delete the selected material(s)?"s,
      [this, targets = std::move(targets)]()
      {
         EditorUI &editor = m_editor;
         PinTable *const table = editor.m_table;
         const vector<Material *> existing = ExistingItems(table->m_materials, targets);
         for (Material *const mat : existing)
            table->RemoveMaterial(mat);
         RemoveFromSelection(editor.m_multiSelMaterials, editor.m_outlinerMaterialAnchor, existing);
         if (!existing.empty())
            table->SetNonUndoableDirty(SaveDirtyState::Dirty);
      });
}

void TableDataActions::ApplyPendingMaterialActions()
{
   EditorUI &editor = m_editor;
   PinTable *const table = editor.m_table;
   vector<Material *> &sel = editor.m_multiSelMaterials;

   if (m_pendingMaterialImport && !m_pendingMaterialImport->empty())
   {
      const string file = *m_pendingMaterialImport;
      m_pendingMaterialImport = nullptr;
      std::ifstream f(PathFromUTF8(file), std::ios::binary);
      int version = 0, count = 0;
      f.read(reinterpret_cast<char *>(&version), sizeof(version));
      if (!f || version != MATERIAL_VERSION)
         m_actionStatus = "Materials are not compatible with this version!"s;
      else
      {
         f.read(reinterpret_cast<char *>(&count), sizeof(count));
         for (int i = 0; i < count && f; i++)
         {
            SaveMaterial mat;
            float elasticity = 0.f, elasticityFalloff = 0.f, friction = 0.f, scatterAngle = 0.f;
            f.read(reinterpret_cast<char *>(&mat), sizeof(SaveMaterial));
            f.read(reinterpret_cast<char *>(&elasticity), sizeof(float));
            f.read(reinterpret_cast<char *>(&elasticityFalloff), sizeof(float));
            f.read(reinterpret_cast<char *>(&friction), sizeof(float));
            f.read(reinterpret_cast<char *>(&scatterAngle), sizeof(float));
            if (!f)
               break;
            Material *const pmat = new Material(mat.bIsMetal ? Material::METAL : Material::BASIC, mat.fWrapLighting, mat.fRoughness, dequantizeUnsigned<8>(mat.fGlossyImageLerp),
               dequantizeUnsigned<8>(mat.fThickness), mat.fEdge, dequantizeUnsigned<7>(mat.bOpacityActive_fEdgeAlpha >> 1), mat.fOpacity, mat.cBase, mat.cGlossy, mat.cClearcoat,
               !!(mat.bOpacityActive_fEdgeAlpha & 1), elasticity, elasticityFalloff, friction, scatterAngle, 0xFFFFFFFF);
            pmat->m_name = string_from_utf8_or_cp1252(mat.szName, strnlen(mat.szName, std::size(mat.szName))); // May not be null terminated in a corrupted file
            table->AddMaterial(pmat);
            sel.push_back(pmat);
            editor.m_selection = Selection(pmat);
            editor.m_outlinerMaterialAnchor = pmat;
         }
         table->SetNonUndoableDirty(SaveDirtyState::Dirty);
         g_settingsService.GetAppSettings().SetRecentDir_MaterialDir(PathToString(PathFromUTF8(file).parent_path()), false);
      }
   }
   if (m_pendingMaterialExport && !m_pendingMaterialExport->empty())
   {
      std::filesystem::path file = PathFromUTF8(*m_pendingMaterialExport);
      if (lowerCase(PathToUTF8(file.extension())) != ".mat"s)
         file += ".mat";
      m_pendingMaterialExport = nullptr;
      std::ofstream f(file, std::ios::binary | std::ios::trunc);
      if (!f)
         m_actionStatus = "Failed to export materials"s;
      else
      {
         constexpr int mv = MATERIAL_VERSION;
         const vector<Material *> existing = ExistingItems(table->m_materials, m_pendingMaterialExportSel);
         const int count = static_cast<int>(existing.size());
         f.write(reinterpret_cast<const char *>(&mv), sizeof(mv));
         f.write(reinterpret_cast<const char *>(&count), sizeof(count));
         for (const Material *const pmat : existing)
         {
            SaveMaterial mat;
            mat.cBase = pmat->m_cBase;
            mat.cGlossy = pmat->m_cGlossy;
            mat.cClearcoat = pmat->m_cClearcoat;
            mat.fRoughness = pmat->m_fRoughness;
            mat.fGlossyImageLerp = quantizeUnsigned<8>(clamp(pmat->m_fGlossyImageLerp, 0.f, 1.f));
            mat.fThickness = quantizeUnsigned<8>(clamp(pmat->m_fThickness, 0.f, 1.f));
            mat.fEdge = pmat->m_fEdge;
            mat.fWrapLighting = pmat->m_fWrapLighting;
            mat.bIsMetal = pmat->m_type == Material::METAL;
            mat.fOpacity = pmat->m_fOpacity;
            mat.bOpacityActive_fEdgeAlpha = pmat->m_bOpacityActive ? 1 : 0;
            mat.bOpacityActive_fEdgeAlpha |= quantizeUnsigned<7>(clamp(pmat->m_fEdgeAlpha, 0.f, 1.f)) << 1;
            strncpy_s(mat.szName, std::size(mat.szName), TruncateToUTF8Length(pmat->m_name, std::size(mat.szName) - 1).c_str()); // Do not split a UTF-8 character
            f.write(reinterpret_cast<const char *>(&mat), sizeof(SaveMaterial));
            f.write(reinterpret_cast<const char *>(&pmat->m_fElasticity), sizeof(float));
            f.write(reinterpret_cast<const char *>(&pmat->m_fElasticityFalloff), sizeof(float));
            f.write(reinterpret_cast<const char *>(&pmat->m_fFriction), sizeof(float));
            f.write(reinterpret_cast<const char *>(&pmat->m_fScatterAngle), sizeof(float));
         }
         m_pendingMaterialExportSel.clear();
         g_settingsService.GetAppSettings().SetRecentDir_MaterialDir(PathToString(file.parent_path()), false);
      }
   }
}

void TableDataActions::RenderMaterialActions(PropertyPane &props)
{
   EditorUI &editor = m_editor;
   vector<Material *> &sel = editor.m_multiSelMaterials;

   if (props.BeginSection("Actions"s))
   {
      if (IconButtonInk(ICON_LC_PLUS " Add", "##MaterialAdd"))
         AddMaterial();

      ImGui::SameLine();
      ImGui::BeginDisabled(sel.empty());
      if (IconButtonInk(ICON_LC_TRASH " Delete", "##MaterialDelete"))
         DeleteMaterials(sel);
      ImGui::EndDisabled();

      ImGui::SameLine();
      ImGui::BeginDisabled(sel.empty());
      if (IconButtonInk(ICON_LC_COPY " Clone", "##MaterialClone"))
         CloneMaterials(sel);
      ImGui::EndDisabled();

      ImGui::SameLine();
      ImGui::BeginDisabled(editor.m_player->m_playfieldWnd == nullptr);
      if (IconButtonInk(ICON_LC_IMPORT " Import", "##MaterialImport"))
         ImportMaterials();
      ImGui::EndDisabled();

      ImGui::SameLine();
      ImGui::BeginDisabled(sel.empty() || editor.m_player->m_playfieldWnd == nullptr);
      if (IconButtonInk(ICON_LC_DOWNLOAD " Export", "##MaterialExport"))
         ExportMaterials(sel);
      ImGui::EndDisabled();

      if (!m_actionStatus.empty())
         ImGui::TextColored(ImVec4(1.f, 0.4f, 0.4f, 1.f), "%s", m_actionStatus.c_str());
      props.EndSection();
   }
}

void TableDataActions::RenderMaterialMenuItems(Material *item, const std::function<void(std::function<void()>)> &defer)
{
   EditorUI &editor = m_editor;
   const vector<Material *> targets = MenuTargets(item, editor.m_multiSelMaterials);
   const bool canEdit = editor.m_table->m_liveBaseTable == nullptr && !editor.m_table->IsLocked();
   const bool canImport = canEdit && editor.m_player->m_playfieldWnd != nullptr;
   if (ImGui::MenuItem(ICON_LC_PLUS " Add", nullptr, false, canEdit))
      RunMenuAction(defer, [this] { AddMaterial(); });
   if (item != nullptr)
   {
      if (ImGui::MenuItem(ICON_LC_TRASH " Delete", nullptr, false, canEdit && !targets.empty()))
         RunMenuAction(defer, [this, targets] { DeleteMaterials(targets); });
      ImGui::Separator();
      if (ImGui::MenuItem(ICON_LC_COPY " Clone", nullptr, false, canEdit && !targets.empty()))
         RunMenuAction(defer, [this, targets] { CloneMaterials(targets); });
   }
   if (ImGui::MenuItem(ICON_LC_IMPORT " Import", nullptr, false, canImport))
      RunMenuAction(defer, [this] { ImportMaterials(); });
   if (item != nullptr && ImGui::MenuItem(ICON_LC_DOWNLOAD " Export", nullptr, false, canImport && !targets.empty()))
      RunMenuAction(defer, [this, targets] { ExportMaterials(targets); });
}


///////////////////////////////////////////////////////////////////////////////////////////////////
// Render probes

void TableDataActions::AddRenderProbe()
{
   EditorUI &editor = m_editor;
   PinTable *const table = editor.m_table;
   int suffix = 1;
   string name;
   do
   {
      name = "RenderProbe"s + std::to_string(suffix++);
   } while (std::ranges::any_of(table->m_vrenderprobe, [&name](const RenderProbe *existing) { return StrCompareNoCase(existing->GetName(), name); }));
   RenderProbe *const probe = table->NewRenderProbe();
   table->RenameRenderProbe(probe, name);
   if (editor.m_renderer != nullptr)
      probe->RenderSetup(editor.m_renderer.get());
   editor.SetSelection(Selection(probe));
   table->SetNonUndoableDirty(SaveDirtyState::Dirty);
}

void TableDataActions::DeleteRenderProbe(RenderProbe *probe)
{
   RequestConfirm("Delete the selected render probe?"s,
      [this, probe]()
      {
         EditorUI &editor = m_editor;
         PinTable *const table = editor.m_table;
         // Membership first: the probe is only dereferenced once known to be alive
         if (probe == nullptr || !ContainsItem(table->m_vrenderprobe, probe) || StrCompareNoCase(probe->GetName(), RenderProbe::PLAYFIELD_REFLECTION_RENDERPROBE_NAME))
            return;
         if (editor.m_selection == Selection(probe))
            editor.m_selection = Selection();
         table->RemoveRenderProbe(probe);
         table->SetNonUndoableDirty(SaveDirtyState::Dirty);
         if (editor.m_renderer != nullptr)
            editor.m_renderer->MarkStaticsDirty();
      });
}

void TableDataActions::RenderRenderProbeActions(PropertyPane &props, RenderProbe *probe)
{
   if (props.BeginSection("Actions"s))
   {
      if (IconButtonInk(ICON_LC_PLUS " Add", "##RenderProbeAdd"))
         AddRenderProbe();
      ImGui::SameLine();
      ImGui::BeginDisabled(probe == nullptr || StrCompareNoCase(probe->GetName(), RenderProbe::PLAYFIELD_REFLECTION_RENDERPROBE_NAME));
      if (IconButtonInk(ICON_LC_TRASH " Delete", "##RenderProbeDelete"))
         DeleteRenderProbe(probe);
      ImGui::EndDisabled();
      props.EndSection();
   }
}

void TableDataActions::RenderRenderProbeMenuItems(RenderProbe *item, const std::function<void(std::function<void()>)> &defer)
{
   EditorUI &editor = m_editor;
   const bool canEdit = editor.m_table->m_liveBaseTable == nullptr && !editor.m_table->IsLocked();
   if (ImGui::MenuItem(ICON_LC_PLUS " Add", nullptr, false, canEdit))
      RunMenuAction(defer, [this] { AddRenderProbe(); });
   if (item != nullptr && ImGui::MenuItem(ICON_LC_TRASH " Delete", nullptr, false, canEdit && !StrCompareNoCase(item->GetName(), RenderProbe::PLAYFIELD_REFLECTION_RENDERPROBE_NAME)))
      RunMenuAction(defer, [this, item] { DeleteRenderProbe(item); });
}


///////////////////////////////////////////////////////////////////////////////////////////////////
// Collections

void TableDataActions::DeleteCollection(Collection *collection)
{
   RequestConfirm("Delete the selected collection?"s,
      [this, collection]()
      {
         EditorUI &editor = m_editor;
         PinTable *const table = editor.m_table;
         for (CComObject<Collection> *const col : table->GetCollections())
            if (col == collection)
            {
               table->RemoveCollection(col);
               break;
            }
         if (editor.m_selection == Selection(collection))
            editor.m_selection = Selection();
         table->SetNonUndoableDirty(SaveDirtyState::Dirty);
      });
}

void TableDataActions::MoveCollection(Collection *collection, const int direction)
{
   EditorUI &editor = m_editor;
   PinTable *const table = editor.m_table;
   for (CComObject<Collection> *const col : table->GetCollections())
      if (col == collection)
      {
         if (direction < 0)
            table->MoveCollectionUp(col);
         else
            table->MoveCollectionDown(col);
         table->SetNonUndoableDirty(SaveDirtyState::Dirty);
         break;
      }
}

void TableDataActions::RenderCollectionActions(PropertyPane &props, Collection *collection)
{
   EditorUI &editor = m_editor;
   PinTable *const table = editor.m_table;

   if (props.BeginSection("Actions"s))
   {
      if (IconButtonInk(ICON_LC_PLUS " Add", "##CollectionAdd"))
         editor.CreateCollection(false);

      const auto &collections = table->GetCollections();
      int colIndex = -1;
      for (size_t i = 0; i < collections.size(); i++)
         if (collections[i] == collection)
            colIndex = static_cast<int>(i);

      ImGui::SameLine();
      ImGui::BeginDisabled(colIndex < 0);
      if (IconButtonInk(ICON_LC_TRASH " Delete", "##CollectionDelete"))
         DeleteCollection(collection);
      ImGui::EndDisabled();

      ImGui::SameLine();
      ImGui::BeginDisabled(colIndex <= 0);
      if (IconButtonInk(ICON_LC_ARROW_UP_FROM_LINE " Move Up", "##CollectionMoveUp"))
         MoveCollection(collection, -1);
      ImGui::EndDisabled();
      if (ImGui::IsItemHovered())
         ImGui::SetTooltip("Move the collection up in the table's collection list");

      ImGui::SameLine();
      ImGui::BeginDisabled(colIndex < 0 || colIndex >= static_cast<int>(collections.size()) - 1);
      if (IconButtonInk(ICON_LC_ARROW_DOWN_FROM_LINE " Move Down", "##CollectionMoveDown"))
         MoveCollection(collection, 1);
      ImGui::EndDisabled();
      if (ImGui::IsItemHovered())
         ImGui::SetTooltip("Move the collection down in the table's collection list");
      props.EndSection();
   }
}

void TableDataActions::RenderCollectionMenuItems(Collection *item, const std::function<void(std::function<void()>)> &defer)
{
   EditorUI &editor = m_editor;
   PinTable *const table = editor.m_table;
   const bool canEdit = table->m_liveBaseTable == nullptr && !table->IsLocked();
   const auto &collections = table->GetCollections();
   int colIndex = -1;
   for (size_t i = 0; i < collections.size(); i++)
      if (collections[i] == item)
         colIndex = static_cast<int>(i);

   if (ImGui::MenuItem(ICON_LC_PLUS " Add", nullptr, false, canEdit))
      RunMenuAction(defer, [&editor] { editor.CreateCollection(false); });
   if (item != nullptr)
   {
      if (ImGui::MenuItem(ICON_LC_TRASH " Delete", nullptr, false, canEdit && colIndex >= 0))
         RunMenuAction(defer, [this, item] { DeleteCollection(item); });
      ImGui::Separator();
      if (ImGui::MenuItem(ICON_LC_ARROW_UP_FROM_LINE " Move Up", nullptr, false, canEdit && colIndex > 0))
         RunMenuAction(defer, [this, item] { MoveCollection(item, -1); });
      if (ImGui::MenuItem(ICON_LC_ARROW_DOWN_FROM_LINE " Move Down", nullptr, false, canEdit && colIndex >= 0 && colIndex < static_cast<int>(collections.size()) - 1))
         RunMenuAction(defer, [this, item] { MoveCollection(item, 1); });
   }
}

}
