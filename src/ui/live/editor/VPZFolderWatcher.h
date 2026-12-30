// license:GPLv3+

#pragma once

#include <chrono>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace VPX::EditorUI
{

class EditorUI;

// Watches the folder pack of the edited table and hot-applies external additions/edits.
// The watcher is deliberately polling based: VPZ folder packs are mostly edited by DCC tools
// which rewrite files non atomically, so changes are only applied after their file metadata
// has remained stable across two scans.
class VPZFolderWatcher final
{
public:
   explicit VPZFolderWatcher(EditorUI &editor);

   void Update();

private:
   struct FileState
   {
      uintmax_t size = 0;
      std::filesystem::file_time_type writeTime = {};
      bool operator==(const FileState &) const = default;
   };

   struct PendingChange
   {
      FileState state;
      bool isNew = false;
      std::chrono::steady_clock::time_point firstSeen;
   };

   EditorUI &m_editor;
   std::filesystem::path m_root;
   bool m_active = false;
   bool m_suspended = false;
   bool m_scanFailed = false;
   std::chrono::steady_clock::time_point m_nextScan = {};
   std::map<std::string, FileState> m_files;
   std::map<std::string, PendingChange> m_pending;
   std::vector<std::vector<uint8_t>> m_retiredFontBuffers; // Replaced font data still read by open fonts (see UpdateFont)
   uint64_t m_knownScriptRevision = 0; // Script revision as last loaded, saved or reloaded: any other revision has unsaved edits

   void Reset();
   std::optional<std::map<std::string, FileState>> ScanFolder() const;
   void TakeSnapshot();
   void ApplyChanges(const std::vector<std::pair<std::string, bool>> &changes);

   bool UpdateImage(const std::string &dataRelPath);
   bool UpdateSound(const std::string &dataRelPath);
   bool UpdateFont(const std::string &dataRelPath);
   bool UpdateMesh(const std::string &meshRelPath);
   bool UpdateMaterial(const std::string &materialRelPath);
   bool UpdateRenderProbe(const std::string &probeRelPath);
   bool UpdateCollection(const std::string &collectionRelPath);
   bool UpdatePart(const std::string &partRelPath);
   bool UpdateScript();
   bool UpdateTable();
};

}
