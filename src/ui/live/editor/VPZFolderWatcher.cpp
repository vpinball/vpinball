// license:GPLv3+

#include "core/stdafx.h"
#include "VPZFolderWatcher.h"

#include "core/editablereg.h"
#include "core/vpversion.h"
#include "parts/Collection.h"
#include "parts/Material.h"
#include "parts/PartGroup.h"
#include "parts/pintable.h"
#include "parts/primitive.h"
#include "physics/PhysicsEngine.h"
#include "physics/hittimer.h"
#include "renderer/RenderProbe.h"
#include "renderer/Renderer.h"
#include "renderer/Texture.h"
#include "ui/live/EditorUI.h"
#include "ui/live/LiveUI.h"
#include "utils/BiffReader.h"
#include "utils/BiffWriter.h"
#include "utils/JSONSerializer.h"

#include <set>

using namespace std::chrono_literals;

namespace VPX::EditorUI
{

namespace
{

   std::string PackPath(const std::filesystem::path &path)
   {
      std::string result = PathToUTF8(path.lexically_normal());
      for (char &c : result)
         if (c == '\\')
            c = '/';
      return result;
   }

   bool ReadJsonDocument(const std::filesystem::path &path, nlohmann::ordered_json &doc)
   {
      const vector<uint8_t> data = read_file(path);
      if (data.empty())
         return false;
      try
      {
         doc = nlohmann::ordered_json::parse(data.begin(), data.end());
         return doc.is_object();
      }
      catch (const nlohmann::json::exception &)
      {
         return false;
      }
   }

   std::filesystem::path FindDataFile(const std::filesystem::path &root, const std::string &folder, const std::string &stem)
   {
      std::error_code ec;
      const std::filesystem::path dir = root / PathFromUTF8(folder);
      if (!std::filesystem::is_directory(dir, ec))
         return {};
      const std::string wanted = lowerCase(stem);
      for (std::filesystem::directory_iterator it(dir, std::filesystem::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
      {
         if (!it->is_regular_file(ec))
            continue;
         const std::filesystem::path file = it->path();
         if (lowerCase(PathToUTF8(file.extension())) == ".json")
            continue;
         if (lowerCase(PathToUTF8(file.stem())) == wanted)
            return file;
      }
      return {};
   }

   nlohmann::ordered_json ReadSidecar(const std::filesystem::path &root, const std::string &folder, const std::string &stem)
   {
      nlohmann::ordered_json doc = nlohmann::ordered_json::object();
      ReadJsonDocument(root / PathFromUTF8(folder) / PathFromUTF8(stem + ".json"), doc);
      return doc;
   }

   std::string SidecarName(const nlohmann::ordered_json &sidecar, const std::string &defaultName) { return sidecar.is_object() ? sidecar.value("name", defaultName) : defaultName; }

   bool LoadMeshData(const std::filesystem::path &file, Mesh &mesh)
   {
      const vector<uint8_t> data = read_file(file);
      return !data.empty() && mesh.LoadGLB(data.data(), data.size());
   }

} // namespace

VPZFolderWatcher::VPZFolderWatcher(EditorUI &editor)
   : m_editor(editor)
{
}

void VPZFolderWatcher::Reset()
{
   m_root.clear();
   m_active = false;
   m_suspended = false;
   m_scanFailed = false;
   m_nextScan = {};
   m_files.clear();
   m_pending.clear();
}

void VPZFolderWatcher::Update()
{
   PinTable *const table = m_editor.m_table;
   // Use non throwing filesystem queries as it runs every frame, so any table path could trigger it (removed media, network shares, denied access)
   std::error_code fsEc;
   const bool canWatch
      = table != nullptr && table->m_liveBaseTable == nullptr && !table->m_filename.empty() && std::filesystem::is_directory(table->m_filename, fsEc) && !fsEc && JSONSerializer::IsPack(table->m_filename);
   const std::filesystem::path root = canWatch ? std::filesystem::absolute(table->m_filename, fsEc).lexically_normal() : std::filesystem::path();
   if (!canWatch || fsEc)
   {
      if (m_active)
         Reset();
      return;
   }

   if (!m_active || root != m_root)
   {
      Reset();
      m_root = root;
      m_active = true;
      TakeSnapshot();
      return;
   }

   const auto now = std::chrono::steady_clock::now();
   const bool saving = m_editor.IsSaveInProgress() || table->m_savingActive;
   if (saving)
   {
      // A save rewrites the folder as a whole. Waiting for its end also avoids applying the editor's
      // own writes back into the table, and serializes external updates with the table serialization.
      m_suspended = true;
      m_pending.clear();
      return;
   }
   if (m_suspended)
   {
      // Refreshing the baseline is intentional: events are suspended, not coalesced, while saving.
      // This also absorbs the timestamp rewrite of the save-then-replace folder update.
      TakeSnapshot();
      m_suspended = false;
      return;
   }

   if (now < m_nextScan)
      return;
   m_nextScan = now + 1s;
   m_retiredFontBuffers.clear(); // The text parts were reinitialized since (see UpdateFont)

   const std::optional<std::map<std::string, FileState>> scan = ScanFolder();
   if (!scan)
   {
      if (!m_scanFailed)
      {
         m_scanFailed = true;
         m_editor.m_liveUI.PushNotification("VPZ folder: failed to scan '" + PathToUTF8(m_root) + '\'', 8000);
      }
      return;
   }
   m_scanFailed = false;

   std::vector<std::pair<std::string, bool>> ready;
   for (const auto &[rel, state] : *scan)
   {
      const auto previous = m_files.find(rel);
      const bool isNew = previous == m_files.end();
      if (!isNew && previous->second == state)
      {
         m_pending.erase(rel);
         continue;
      }

      const auto pending = m_pending.find(rel);
      if (pending != m_pending.end() && pending->second.state == state && pending->second.isNew == isNew)
      {
         if (now - pending->second.firstSeen >= 500ms)
         {
            ready.emplace_back(rel, isNew);
            m_pending.erase(pending);
         }
      }
      else
         m_pending[rel] = PendingChange { state, isNew, now };
   }
   for (const auto &[rel, state] : m_files)
      if (!scan->contains(rel))
         m_pending.erase(rel); // Deletions are deliberately not applied to the edited table
   // Pending files keep their previous baseline, so that the next scan still sees them changed (and ready once stable)
   std::map<std::string, FileState> files = *scan;
   for (const auto &[rel, change] : m_pending)
   {
      if (const auto previous = m_files.find(rel); previous != m_files.end())
         files[rel] = previous->second;
      else
         files.erase(rel);
   }
   m_files = std::move(files);

   if (!ready.empty())
      ApplyChanges(ready);
}

std::optional<std::map<std::string, VPZFolderWatcher::FileState>> VPZFolderWatcher::ScanFolder() const
{
   std::map<std::string, FileState> files;
   std::error_code ec;
   if (!std::filesystem::is_directory(m_root, ec) || ec)
      return std::nullopt;
   std::filesystem::recursive_directory_iterator it(m_root, std::filesystem::directory_options::skip_permission_denied, ec), end;
   while (!ec && it != end)
   {
      // Hidden entries (dot prefixed, e.g. '.git' or the classification sidecar) are not pack content: never watched
      if (PathToUTF8(it->path().filename()).starts_with('.'))
      {
         if (it->is_directory(ec))
            it.disable_recursion_pending();
         it.increment(ec);
         continue;
      }
      if (it->is_regular_file(ec) && !ec)
      {
         std::error_code sizeEc, timeEc;
         const uintmax_t size = it->file_size(sizeEc);
         const auto writeTime = it->last_write_time(timeEc);
         if (!sizeEc && !timeEc)
         {
            const std::filesystem::path rel = it->path().lexically_relative(m_root);
            if (!rel.empty())
               files[PackPath(rel)] = FileState { size, writeTime };
         }
      }
      it.increment(ec);
   }
   if (ec)
      return std::nullopt;
   return files;
}

void VPZFolderWatcher::TakeSnapshot()
{
   if (const auto scan = ScanFolder())
      m_files = *scan;
   else
      m_files.clear();
   m_pending.clear();
   // The table matches its files here (loaded or just saved)
   m_knownScriptRevision = m_editor.m_table->GetScriptRevision();
   m_nextScan = std::chrono::steady_clock::now() + 1s;
}

void VPZFolderWatcher::ApplyChanges(const std::vector<std::pair<std::string, bool>> &changes)
{
   const auto rank = [](const std::string &rel)
   {
      const size_t slash = rel.find('/');
      const std::string folder = slash == std::string::npos ? std::string() : rel.substr(0, slash);
      if (folder == "images")
         return 0;
      if (folder == "sounds")
         return 1;
      if (folder == "fonts")
         return 2;
      if (folder == "meshes")
         return 3;
      if (folder == "materials")
         return 4;
      if (folder == "renderprobes")
         return 5;
      if (folder == "collections")
         return 6;
      if (folder == "parts")
         return 7;
      if (rel == "script.vbs")
         return 8;
      if (rel == "table.json")
         return 9;
      return 99;
   };
   std::vector<std::pair<std::string, bool>> ordered = changes;
   std::ranges::stable_sort(ordered, [&rank](const auto &a, const auto &b) { return rank(a.first) < rank(b.first); });

   std::set<std::string> handledAssets;
   std::vector<std::filesystem::path> unknownFiles;
   bool structureChanged = false;
   for (const auto &[rel, isNew] : ordered)
   {
      const size_t slash = rel.find('/');
      const std::string folder = slash == std::string::npos ? std::string() : rel.substr(0, slash);
      const bool nested = slash != std::string::npos && rel.find('/', slash + 1) != std::string::npos;
      const std::filesystem::path relPath = PathFromUTF8(rel);
      const std::string extension = lowerCase(PathToUTF8(relPath.extension()));
      bool updated = false;

      if ((folder == "images" || folder == "sounds" || folder == "fonts") && !nested)
      {
         const std::string stem = PathToUTF8(relPath.stem());
         const std::string key = folder + '/' + lowerCase(stem);
         if (handledAssets.contains(key))
            continue;
         handledAssets.insert(key);

         std::string dataRel;
         if (extension == ".json")
         {
            const std::filesystem::path dataFile = FindDataFile(m_root, folder, stem);
            if (!dataFile.empty())
               dataRel = PackPath(dataFile.lexically_relative(m_root));
         }
         else
            dataRel = rel;
         if (dataRel.empty())
            continue;

         if (folder == "images")
            updated = UpdateImage(dataRel);
         else if (folder == "sounds")
            updated = UpdateSound(dataRel);
         else
            updated = UpdateFont(dataRel);
      }
      else if (folder == "meshes" && !nested && extension != ".json")
         updated = UpdateMesh(rel);
      else if (folder == "materials" && !nested && extension == ".json" && !isNew)
         updated = UpdateMaterial(rel);
      else if (folder == "renderprobes" && !nested && extension == ".json" && !isNew)
         updated = UpdateRenderProbe(rel);
      else if (folder == "collections" && !nested && extension == ".json" && !isNew)
         updated = UpdateCollection(rel);
      else if (folder == "parts" && !nested && extension == ".json" && !isNew)
         updated = UpdatePart(rel);
      else if (rel == "script.vbs" && !isNew)
         updated = UpdateScript();
      else if (rel == "table.json" && !isNew)
         updated = UpdateTable();

      structureChanged |= updated && (folder == "collections" || folder == "parts");

      // Files which are not shaped like pack format content are not the watcher's business: they are reported
      // for classification (kept/deletable), the inventory deduplicates within the session
      const bool formatShaped = ((folder == "images" || folder == "sounds" || folder == "fonts" || folder == "meshes") && !nested)
         || ((folder == "materials" || folder == "renderprobes" || folder == "collections" || folder == "parts") && !nested && extension == ".json") || rel == "script.vbs"
         || rel == "table.json" || rel == "manifest.json";
      if (!formatShaped)
         unknownFiles.push_back(relPath);
   }

   if (!unknownFiles.empty())
      if (PinTable *const table = m_editor.m_table; table != nullptr && table->m_packInventory != nullptr)
         table->m_packInventory->ReportUnclassified(unknownFiles, false);

   if (structureChanged)
      m_editor.UpdateEditableList();
}

bool VPZFolderWatcher::UpdateImage(const std::string &dataRelPath)
{
   PinTable *const table = m_editor.m_table;
   const std::filesystem::path relPath = PathFromUTF8(dataRelPath);
   const std::filesystem::path dataPath = m_root / relPath;
   const std::string stem = PathToUTF8(relPath.stem());
   const nlohmann::ordered_json sidecar = ReadSidecar(m_root, "images", stem);
   const std::string assetName = SidecarName(sidecar, stem);

   Texture *existing = table->GetImage(assetName);
   if (existing == nullptr)
      existing = table->GetImage(stem);
   if (existing == nullptr)
      for (Texture *const image : table->GetImageList())
         if (StrCompareNoCase(JSONSerializer::SanitizeFileName(image->m_name), stem))
         {
            existing = image;
            break;
         }

   const auto applyMetadata = [&sidecar](Texture *const image)
   {
      if (const nlohmann::json value = sidecar.value("alpha_test", nlohmann::json()); value.is_number())
         image->m_alphaTestValue = value.get<float>() / 255.f;
      if (const nlohmann::json value = sidecar.value("opaque", nlohmann::json()); value.is_boolean())
         image->SetIsOpaque(value.get<bool>());
   };

   Texture *const loaded = Texture::CreateFromFile(dataPath);
   if (loaded == nullptr)
   {
      m_editor.m_liveUI.PushNotification("VPZ folder: failed to import updated image '" + PathToUTF8(dataPath.filename()) + '\'', 10000);
      return false;
   }

   const std::string importPathString = sidecar.value("import_path", ""s);
   const std::filesystem::path importPath = !importPathString.empty() ? PathFromUTF8(importPathString) : (existing != nullptr ? existing->GetFilePath() : dataPath);
   if (!importPath.empty())
   {
      const uint8_t *const raw = loaded->GetFileRaw();
      loaded->SetFromFileData(importPath, vector<uint8_t>(raw, raw + loaded->GetFileSize()));
   }

   if (existing == nullptr)
   {
      loaded->m_name = assetName;
      applyMetadata(loaded);
      Texture *const imported = table->ImportImage(loaded);
      m_editor.m_liveUI.PushNotification("VPZ folder: imported image '" + imported->m_name + '\'', 8000);
      return true;
   }

   applyMetadata(existing);
   loaded->m_name = existing->m_name; // Asset identity is name based: a content update is not a rename
   loaded->m_alphaTestValue = existing->m_alphaTestValue;
   Texture *const replacement = table->ReImportImage(existing, loaded);
   if (replacement == existing && existing->GetFilePath() != importPath)
   {
      const uint8_t *const raw = existing->GetFileRaw();
      existing->SetFromFileData(importPath, vector<uint8_t>(raw, raw + existing->GetFileSize()));
   }
   if (replacement != existing)
   {
      std::replace(m_editor.m_multiSelImages.begin(), m_editor.m_multiSelImages.end(), existing, replacement);
      if (m_editor.m_selection == Selection(existing))
         m_editor.m_selection = Selection(replacement);
      if (m_editor.m_outlinerImageAnchor == existing)
         m_editor.m_outlinerImageAnchor = replacement;
   }
   m_editor.m_renderer->MarkStaticsDirty();
   m_editor.m_liveUI.PushNotification("VPZ folder: updated image '" + replacement->m_name + '\'', 8000);
   return true;
}

bool VPZFolderWatcher::UpdateSound(const std::string &dataRelPath)
{
   PinTable *const table = m_editor.m_table;
   const std::filesystem::path relPath = PathFromUTF8(dataRelPath);
   const std::filesystem::path dataPath = m_root / relPath;
   const std::string stem = PathToUTF8(relPath.stem());
   const nlohmann::ordered_json sidecar = ReadSidecar(m_root, "sounds", stem);
   const std::string assetName = SidecarName(sidecar, stem);

   const auto applyMetadata = [&sidecar](VPX::Sound *const sound)
   {
      const std::string outputTarget = sidecar.value("output_target", ""s);
      if (outputTarget == "backglass" || outputTarget == "playfield")
         sound->SetOutputTarget(outputTarget == "backglass" ? VPX::SNDOUT_BACKGLASS : VPX::SNDOUT_TABLE);
      if (const nlohmann::json value = sidecar.value("volume_offset", nlohmann::json()); value.is_number_integer())
         sound->SetVolume(value.get<int>());
      if (const nlohmann::json value = sidecar.value("left_right_offset", nlohmann::json()); value.is_number_integer())
         sound->SetPan(value.get<int>());
      if (const nlohmann::json value = sidecar.value("rear_front_offset", nlohmann::json()); value.is_number_integer())
         sound->SetFrontRearFade(value.get<int>());
   };

   VPX::Sound *existing = table->GetSound(assetName);
   if (existing == nullptr)
      existing = table->GetSound(stem);
   if (existing == nullptr)
      for (VPX::Sound *const sound : table->m_vsound)
         if (StrCompareNoCase(JSONSerializer::SanitizeFileName(sound->GetName()), stem))
         {
            existing = sound;
            break;
         }
   if (existing == nullptr)
   {
      VPX::Sound *const sound = table->ImportSound(dataPath);
      if (sound == nullptr)
      {
         m_editor.m_liveUI.PushNotification("VPZ folder: failed to import new sound '" + PathToUTF8(dataPath.filename()) + '\'', 10000);
         return false;
      }
      sound->SetName(assetName);
      if (const std::string importPathString = sidecar.value("import_path", ""s); !importPathString.empty())
         sound->SetImportPath(PathFromUTF8(importPathString));
      applyMetadata(sound);
      m_editor.m_liveUI.PushNotification("VPZ folder: imported sound '" + sound->GetName() + '\'', 8000);
      return true;
   }

   vector<uint8_t> data = read_file(dataPath);
   if (data.empty())
   {
      m_editor.m_liveUI.PushNotification("VPZ folder: failed to read updated sound '" + PathToUTF8(dataPath.filename()) + '\'', 10000);
      return false;
   }
   const std::filesystem::path previousImportPath = existing->GetImportPath();
   existing->SetFromFileData(dataPath, std::move(data));
   if (const std::string importPathString = sidecar.value("import_path", ""s); !importPathString.empty())
      existing->SetImportPath(PathFromUTF8(importPathString));
   else
      existing->SetImportPath(previousImportPath);
   applyMetadata(existing);
   m_editor.m_liveUI.PushNotification("VPZ folder: updated sound '" + existing->GetName() + '\'', 8000);
   return true;
}

bool VPZFolderWatcher::UpdateFont(const std::string &dataRelPath)
{
   PinTable *const table = m_editor.m_table;
   const std::filesystem::path relPath = PathFromUTF8(dataRelPath);
   const std::filesystem::path dataPath = m_root / relPath;
   const std::string stem = PathToUTF8(relPath.stem());
   const nlohmann::ordered_json sidecar = ReadSidecar(m_root, "fonts", stem);
   const std::string assetName = SidecarName(sidecar, stem);
   const std::string importPathString = sidecar.value("import_path", ""s);
   const std::filesystem::path importPath = importPathString.empty() ? dataPath : PathFromUTF8(importPathString);
   vector<uint8_t> data = read_file(dataPath);
   if (data.empty())
   {
      m_editor.m_liveUI.PushNotification("VPZ folder: failed to read updated font '" + PathToUTF8(dataPath.filename()) + '\'', 10000);
      return false;
   }

   PinFont *existing = nullptr;
   for (PinFont *const font : table->GetFontList())
      if (StrCompareNoCase(font->m_name, assetName) || StrCompareNoCase(font->m_name, stem) || StrCompareNoCase(JSONSerializer::SanitizeFileName(font->m_name), stem))
      {
         existing = font;
         break;
      }
   if (existing == nullptr)
   {
      PinFont *const font = new PinFont();
      font->m_name = assetName;
      font->m_path = importPath;
      font->m_buffer = std::move(data);
      table->AddFont(font);
      m_editor.m_liveUI.PushNotification("VPZ folder: imported font '" + font->m_name + '\'', 8000);
   }
   else
   {
      if (!importPathString.empty())
         existing->m_path = importPath;
      // Open fonts read the previous data in place until the text parts are reinitialized (next frame): keep it until the next scan
      m_retiredFontBuffers.push_back(std::move(existing->m_buffer));
      existing->m_buffer = std::move(data);
      m_editor.m_liveUI.PushNotification("VPZ folder: updated font '" + existing->m_name + '\'', 8000);
   }

   // Embedded fonts are rasterized into the text parts: rebuild them to pick up the new font data
   for (IEditable *const part : table->GetParts())
      if (part->GetItemType() == eItemTextbox || part->GetItemType() == eItemDecal)
         m_editor.m_renderer->ReinitRenderable(part->GetIRenderable());
   return true;
}

bool VPZFolderWatcher::UpdateMesh(const std::string &meshRelPath)
{
   PinTable *const table = m_editor.m_table;
   const std::filesystem::path meshPath = m_root / PathFromUTF8(meshRelPath);
   Mesh mesh;
   if (!LoadMeshData(meshPath, mesh))
   {
      m_editor.m_liveUI.PushNotification("VPZ folder: failed to load updated mesh '" + PathToUTF8(meshPath.filename()) + '\'', 10000);
      return false;
   }

   int updated = 0;
   std::error_code ec;
   const std::filesystem::path partsDir = m_root / "parts";
   const std::string wantedMesh = lowerCase(meshRelPath);
   for (std::filesystem::directory_iterator it(partsDir, std::filesystem::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
   {
      if (!it->is_regular_file(ec) || lowerCase(PathToUTF8(it->path().extension())) != ".json")
         continue;
      nlohmann::ordered_json doc;
      if (!ReadJsonDocument(it->path(), doc) || !doc.contains("mesh") || !doc["mesh"].is_string())
         continue;
      std::string ref = doc["mesh"].get<std::string>();
      std::ranges::replace(ref, '\\', '/');
      if (lowerCase(ref) != wantedMesh)
         continue;
      const std::string partName = doc.value("name", PathToUTF8(it->path().stem()));
      for (IEditable *const part : table->GetParts())
         if (part->GetItemType() == eItemPrimitive && StrCompareNoCase(part->GetName(), partName))
         {
            Primitive *const primitive = static_cast<Primitive *>(part);
            primitive->m_mesh = mesh;
            primitive->m_mesh.UpdateBounds();
            m_editor.m_renderer->ReinitRenderable(primitive->GetIRenderable());
            if (primitive->GetIHitable())
               m_editor.m_player->m_physics->Update(primitive);
            updated++;
            break;
         }
   }
   if (updated > 0)
   {
      m_editor.m_liveUI.PushNotification("VPZ folder: updated mesh '" + PathToUTF8(meshPath.filename()) + "' in " + std::to_string(updated) + " part(s)", 8000);
      return true;
   }
   return false;
}

bool VPZFolderWatcher::UpdateMaterial(const std::string &materialRelPath)
{
   PinTable *const table = m_editor.m_table;
   nlohmann::ordered_json doc;
   if (!ReadJsonDocument(m_root / PathFromUTF8(materialRelPath), doc))
      return false;
   const std::string stem = PathToUTF8(PathFromUTF8(materialRelPath).stem());
   const std::string name = doc.value("name", stem);
   Material *existing = nullptr;
   for (Material *const material : table->GetMaterialList())
      if (StrCompareNoCase(material->m_name, name) || StrCompareNoCase(material->m_name, stem))
      {
         existing = material;
         break;
      }
   if (existing == nullptr)
      return false;

   doc["name"] = name;
   const auto pack = JSONSerializer::CreateReader(m_root);
   Material loaded;
   JSONObjectReader reader(doc, JSONSerializer::kMaterialNode, pack.get(), CURRENT_FILE_FORMAT_VERSION);
   loaded.Load(reader);
   if (reader.HasError())
   {
      m_editor.m_liveUI.PushNotification("VPZ folder: failed to update material '" + existing->m_name + '\'', 10000);
      return false;
   }
   loaded.m_name = existing->m_name; // Material identity is name based: a content update is not a rename
   *existing = loaded;

   m_editor.m_renderer->MarkStaticsDirty();
   for (IEditable *const part : table->GetParts())
      if (part->GetIHitable())
         m_editor.m_player->m_physics->Update(part);
   m_editor.m_liveUI.PushNotification("VPZ folder: updated material '" + existing->m_name + '\'', 8000);
   return true;
}

bool VPZFolderWatcher::UpdateRenderProbe(const std::string &probeRelPath)
{
   PinTable *const table = m_editor.m_table;
   nlohmann::ordered_json doc;
   if (!ReadJsonDocument(m_root / PathFromUTF8(probeRelPath), doc))
      return false;
   const std::string stem = PathToUTF8(PathFromUTF8(probeRelPath).stem());
   const std::string name = doc.value("name", stem);
   RenderProbe *existing = table->GetRenderProbe(name);
   if (existing == nullptr)
      existing = table->GetRenderProbe(stem);
   if (existing == nullptr)
      for (RenderProbe *const probe : table->GetRenderProbeList())
         if (StrCompareNoCase(JSONSerializer::SanitizeFileName(probe->GetName()), stem))
         {
            existing = probe;
            break;
         }
   if (existing == nullptr)
      return false;

   doc["name"] = name;
   const auto pack = JSONSerializer::CreateReader(m_root);
   RenderProbe loaded;
   JSONObjectReader jsonReader(doc, JSONSerializer::kRenderProbeNode, pack.get(), CURRENT_FILE_FORMAT_VERSION);
   loaded.Load(jsonReader);
   if (jsonReader.HasError())
   {
      m_editor.m_liveUI.PushNotification("VPZ folder: failed to update render probe '" + existing->GetName() + '\'', 10000);
      return false;
   }

   const auto serialized = std::make_shared<RenderProbe>();
   serialized->CopySerializedStateFrom(loaded);
   const auto applyProbe = [this, existing, serialized]()
   {
      const bool wasRenderSetup = existing->IsRenderSetup();
      if (wasRenderSetup)
         existing->RenderRelease();
      const std::string existingName = existing->GetName();
      existing->CopySerializedStateFrom(*serialized);
      existing->SetName(existingName); // Probe identity is name based: a content update is not a rename
      if (wasRenderSetup)
         existing->RenderSetup(m_editor.m_renderer.get());
      existing->MarkDirty();
      m_editor.m_renderer->MarkStaticsDirty();
   };
   if (existing->IsRenderSetup())
      m_editor.m_renderer->m_renderDevice->AddEndOfFrameCmd(applyProbe);
   else
      applyProbe();
   m_editor.m_liveUI.PushNotification("VPZ folder: updated render probe '" + existing->GetName() + '\'', 8000);
   return true;
}

bool VPZFolderWatcher::UpdateCollection(const std::string &collectionRelPath)
{
   PinTable *const table = m_editor.m_table;
   nlohmann::ordered_json doc;
   if (!ReadJsonDocument(m_root / PathFromUTF8(collectionRelPath), doc))
      return false;
   const std::string stem = PathToUTF8(PathFromUTF8(collectionRelPath).stem());
   const std::string name = doc.value("name", stem);
   Collection *existing = nullptr;
   for (Collection *const collection : table->GetCollections())
      if (StrCompareNoCase(collection->m_name, name) || StrCompareNoCase(collection->m_name, stem))
      {
         existing = collection;
         break;
      }
   if (existing == nullptr)
      return false;

   doc["name"] = name;
   const auto pack = JSONSerializer::CreateReader(m_root);
   CComObject<Collection> *loaded = nullptr;
   if (FAILED(CComObject<Collection>::CreateInstance(&loaded)) || loaded == nullptr)
      return false;
   loaded->AddRef();
   JSONObjectReader jsonReader(doc, eItemCollection, pack.get(), CURRENT_FILE_FORMAT_VERSION);
   loaded->Load(jsonReader);
   if (!jsonReader.HasError())
      loaded->InitPostLoad(table);
   if (jsonReader.HasError())
   {
      loaded->Release();
      m_editor.m_liveUI.PushNotification("VPZ folder: failed to update collection '" + existing->m_name + '\'', 10000);
      return false;
   }

   // Resolving the scratch collection's member names temporarily adds it to the parts' backreferences:
   // drop them before releasing it (the live collection is rebound below)
   const vector<IEditable *> scratchParts = loaded->GetParts();
   InMemStream stream;
   BiffWriter writer(&stream, nullptr);
   loaded->Save(writer, true);
   for (IEditable *const part : scratchParts)
      if (const int index = FindIndexOf(part->m_vCollection, static_cast<Collection *>(loaded)); index != -1)
      {
         part->m_vCollection.erase(part->m_vCollection.begin() + index);
         part->m_viCollection.erase(part->m_viCollection.begin() + index);
      }
   loaded->Release();

   const vector<IEditable *> oldParts = existing->GetParts();
   for (IEditable *const part : oldParts)
      table->RemovePartFromCollection(existing, part);

   BiffReader biffReader(stream.Data(), static_cast<uint32_t>(stream.Size()), CURRENT_FILE_FORMAT_VERSION, nullptr, 0);
   const std::string nameBefore = existing->m_name;
   existing->Load(biffReader);
   if (existing->m_name != nameBefore)
   {
      const std::string restoredName = existing->m_name;
      existing->m_name = nameBefore;
      if (lowerCase(restoredName) == lowerCase(nameBefore) || table->IsNameUnique(restoredName))
         table->RenameCollection(existing, restoredName);
   }
   existing->InitPostLoad(table);

   ankerl::unordered_dense::set<IEditable *> affected(oldParts.begin(), oldParts.end());
   for (IEditable *const part : existing->GetParts())
      affected.insert(part);
   for (IEditable *const part : affected)
   {
      part->m_vEventCollection.clear();
      part->m_viEventCollection.clear();
      part->m_singleEvents = true;
      for (size_t i = 0; i < part->m_vCollection.size(); i++)
      {
         Collection *const collection = part->m_vCollection[i];
         if (collection->m_fireEvents)
         {
            part->m_vEventCollection.push_back(collection);
            part->m_viEventCollection.push_back(part->m_viCollection[i]);
         }
         if (collection->m_stopSingleEvents)
            part->m_singleEvents = false;
      }
      if (part->GetItemType() == eItemPrimitive)
         m_editor.m_renderer->ReinitRenderable(part->GetIRenderable());
   }
   m_editor.m_liveUI.PushNotification("VPZ folder: updated collection '" + existing->m_name + '\'', 8000);
   return true;
}

bool VPZFolderWatcher::UpdatePart(const std::string &partRelPath)
{
   PinTable *const table = m_editor.m_table;
   nlohmann::ordered_json doc;
   if (!ReadJsonDocument(m_root / PathFromUTF8(partRelPath), doc))
      return false;
   const std::string stem = PathToUTF8(PathFromUTF8(partRelPath).stem());
   doc["name"] = doc.value("name", stem);
   const std::string name = doc["name"].get<std::string>();
   const int type = JSONSerializer::GetPartTypeFromName(doc.value("$type", ""s));
   if (type < 0)
      return false;

   IEditable *existing = nullptr;
   for (IEditable *const part : table->GetParts())
      if (StrCompareNoCase(part->GetName(), name) || StrCompareNoCase(part->GetName(), stem))
      {
         existing = part;
         break;
      }
   if (existing == nullptr || existing->GetItemType() != static_cast<ItemTypeEnum>(type))
      return false;

   // Validate and normalize the JSON through a scratch part, then use the same BIFF overwrite path as
   // undo restoration. This avoids partially overwriting the live part when the JSON is invalid.
   IEditable *loaded = EditableRegistry::Create(static_cast<ItemTypeEnum>(type));
   if (loaded == nullptr)
      return false;
   const auto pack = JSONSerializer::CreateReader(m_root);
   JSONObjectReader jsonReader(doc, type, pack.get(), CURRENT_FILE_FORMAT_VERSION);
   loaded->Load(jsonReader);
   if (!jsonReader.HasError() && type == eItemPrimitive)
   {
      Primitive *const primitive = static_cast<Primitive *>(loaded);
      if (primitive->m_d.m_use3DMesh)
      {
         std::string meshRel = doc.value("mesh", ""s);
         if (meshRel.empty())
            meshRel = PackPath(std::filesystem::path("meshes") / (JSONSerializer::SanitizeFileName(name) + ".glb"));
         Mesh mesh;
         if (LoadMeshData(m_root / PathFromUTF8(meshRel), mesh))
            primitive->m_mesh = std::move(mesh);
      }
   }
   if (jsonReader.HasError())
   {
      loaded->Release();
      m_editor.m_liveUI.PushNotification("VPZ folder: failed to update part '" + existing->GetName() + '\'', 10000);
      return false;
   }

   Mesh loadedMesh;
   if (type == eItemPrimitive)
   {
      Primitive *const primitive = static_cast<Primitive *>(loaded);
      if (primitive->m_d.m_use3DMesh)
         loadedMesh = std::move(primitive->m_mesh);
   }
   InMemStream stream;
   BiffWriter writer(&stream, nullptr);
   loaded->Save(writer, true);
   const std::string expectedGroup = loaded->m_onLoadExpectedPartGroup;
   loaded->Release();
   if (writer.HasError())
      return false;

   // An undo step, as it may overwrite edits made in the editor. The reloaded visibility is taken as authored (see EditorUIPart)
   const auto uiPartIt = m_editor.m_editableMap.find(existing);
   EditorUIPart *const uiPart = uiPartIt != m_editor.m_editableMap.end() ? uiPartIt->second.get() : nullptr;
   m_editor.m_undo.BeginUndo();
   m_editor.m_undo.MarkForUndo(existing);
   if (uiPart)
      uiPart->BeginDirectEdit();

   IScriptable *const scriptable = existing->GetIScriptable();
   const std::string nameBefore = scriptable ? scriptable->m_name : std::string();
   const bool timerWasEnabled = existing->m_timerEnabled;
   existing->ClearForOverwrite();
   existing->m_onLoadExpectedPartGroup.clear();
   BiffReader biffReader(stream.Data(), static_cast<uint32_t>(stream.Size()), CURRENT_FILE_FORMAT_VERSION, nullptr, 0);
   existing->Load(biffReader);
   if (type == eItemPrimitive)
   {
      Primitive *const primitive = static_cast<Primitive *>(existing);
      if (primitive->m_d.m_use3DMesh && !loadedMesh.m_vertices.empty())
      {
         primitive->m_mesh = std::move(loadedMesh);
         primitive->m_mesh.UpdateBounds();
      }
      else if (!primitive->m_d.m_use3DMesh)
         primitive->m_mesh.Clear();
   }

   // Load writes the name directly: apply a restored name through the table to keep its name registry (and script panel) in sync
   if (scriptable && scriptable->m_name != nameBefore && table->HasRegisteredName(existing))
   {
      const std::string restoredName = scriptable->m_name;
      scriptable->m_name = nameBefore;
      if (lowerCase(restoredName) == lowerCase(nameBefore) || table->IsNameUnique(restoredName))
         table->RenamePart(existing, restoredName);
   }

   PartGroup *group = nullptr;
   if (!expectedGroup.empty())
      for (IEditable *const part : table->GetParts())
         if (part->GetItemType() == eItemPartGroup && StrCompareNoCase(part->GetName(), expectedGroup))
         {
            group = static_cast<PartGroup *>(part);
            break;
         }
   if (group == existing || (group != nullptr && existing->GetItemType() == eItemPartGroup && group->IsChild(static_cast<PartGroup *>(existing))))
      group = nullptr;
   existing->SetPartGroup(group);

   if (existing->m_phittimer)
   {
      existing->m_phittimer->SetInterval(existing->m_timerInterval);
      if (timerWasEnabled != existing->m_timerEnabled)
         m_editor.m_player->TimerStateChange(existing->m_phittimer.get(), existing->m_timerEnabled);
   }
   if (existing->GetIRenderable())
      m_editor.m_renderer->ReinitRenderable(existing->GetIRenderable());
   if (existing->GetIHitable())
      m_editor.m_player->m_physics->Update(existing);

   if (uiPart)
      uiPart->EndDirectEdit(true);
   m_editor.m_undo.SetLabel("External change of " + existing->GetName());
   m_editor.m_undo.EndUndo();
   m_editor.m_lastUndoPart = nullptr; // Not merged with a following property edit chain
   m_editor.m_lastUndoId = 0;

   m_editor.m_liveUI.PushNotification("VPZ folder: updated part '" + existing->GetName() + "' (undoable)", 8000);
   return true;
}

bool VPZFolderWatcher::UpdateScript()
{
   PinTable *const table = m_editor.m_table;
   const std::filesystem::path scriptPath = m_root / "script.vbs";
   std::error_code ec;
   if (!std::filesystem::is_regular_file(scriptPath, ec))
      return false;
   // Unsaved script edits are never overwritten, as the script is not in the undo history
   if (table->HasPendingScriptEdits() || table->GetScriptRevision() != m_knownScriptRevision)
   {
      m_editor.m_liveUI.PushNotification("VPZ folder: script.vbs changed, but the table script has unsaved edits: not reloaded", 10000);
      return false;
   }
   const vector<uint8_t> data = read_file(scriptPath);
   size_t bom = 0;
   if (data.size() >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF)
      bom = 3;
   table->SetScript(data.empty() ? std::string() : string_from_utf8_or_cp1252(reinterpret_cast<const char *>(data.data() + bom), data.size() - bom));
   m_knownScriptRevision = table->GetScriptRevision();
   m_editor.m_liveUI.PushNotification("VPZ folder: updated table script from script.vbs", 8000);
   return true;
}

bool VPZFolderWatcher::UpdateTable()
{
   PinTable *const table = m_editor.m_table;
   nlohmann::ordered_json doc;
   if (!ReadJsonDocument(m_root / "table.json", doc))
      return false;

   table->m_tableName = doc.value("table_name", ""s);
   table->m_author = doc.value("author", ""s);
   table->m_version = doc.value("table_version", ""s);
   table->m_releaseDate = doc.value("release_date", ""s);
   table->m_authorEMail = doc.value("author_email", ""s);
   table->m_webSite = doc.value("web_site", ""s);
   table->m_blurb = doc.value("blurb", ""s);
   table->m_description = doc.value("description", ""s);
   table->m_rules = doc.value("rules", ""s);
   table->m_numTimesSaved = doc.value("save_rev", 0u);
   table->m_customInfo.clear();
   if (const nlohmann::json tags = doc.value("custom_tags", nlohmann::json::object()); tags.is_object())
      for (const auto &[tag, tagContent] : tags.items())
         if (tagContent.is_string())
            table->m_customInfo.emplace_back(tag, tagContent.get<string>());

   doc.erase("materials"); // Assets of the pack, updated through their own files
   doc.erase("renderprobes");
   const auto pack = JSONSerializer::CreateReader(m_root);
   JSONObjectReader reader(doc, eItemTable, pack.get(), CURRENT_FILE_FORMAT_VERSION);
   // Load also reads the script, which only script.vbs changes update (see UpdateScript): restored, and still known if it was
   std::string script = table->GetScript();
   const bool scriptKnown = table->GetScriptRevision() == m_knownScriptRevision;
   table->Load(reader);
   table->SetScript(std::move(script));
   if (scriptKnown)
      m_knownScriptRevision = table->GetScriptRevision();
   if (reader.HasError())
   {
      m_editor.m_liveUI.PushNotification("VPZ folder: failed to fully update the table from table.json", 10000);
      return false;
   }

   const float slope = table->m_overridePhysics ? table->GetPlayfieldOverridenSlope() : table->GetPlayfieldSlope();
   m_editor.m_player->m_physics->SetGravity(slope, table->m_overridePhysics ? table->m_fOverrideGravityConstant : table->m_Gravity);
   for (IEditable *const part : table->GetParts())
   {
      if (part->GetIRenderable())
         m_editor.m_renderer->ReinitRenderable(part->GetIRenderable());
      if (part->GetIHitable())
         m_editor.m_player->m_physics->Update(part);
   }
   m_editor.m_renderer->MarkStaticsDirty();
   m_editor.m_liveUI.PushNotification("VPZ folder: updated table settings from table.json", 8000);
   return true;
}

}
