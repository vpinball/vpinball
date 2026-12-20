// license:GPLv3+

#include "core/stdafx.h"

#include "utils/PackInventory.h"

#include "utils/fileio.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <sstream>


PackInventory::PackInventory(const std::filesystem::path& packRoot)
   : m_root(packRoot)
{
}

bool PackInventory::IsHiddenPath(const std::filesystem::path& relPath)
{
   for (const std::filesystem::path& component : relPath)
      if (const std::string name = PathToUTF8(component); name.starts_with('.'))
         return true;
   return false;
}

std::string PackInventory::CanonicalKey(const std::filesystem::path& relPath)
{
   std::string key = lowerCase(PathToUTF8(relPath.lexically_normal()));
   std::ranges::replace(key, '\\', '/');
   return key;
}

std::vector<std::filesystem::path> PackInventory::ListVisibleFiles(const std::filesystem::path& root)
{
   std::vector<std::filesystem::path> files;
   std::error_code ec;
   std::filesystem::recursive_directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied, ec), end;
   while (!ec && it != end)
   {
      // Hidden entries are invisible to the pack: not reported, not recursed into (e.g. a '.git' tree)
      const std::filesystem::path rel = it->path().lexically_relative(root);
      if (!rel.empty() && IsHiddenPath(rel))
      {
         if (it->is_directory(ec))
            it.disable_recursion_pending();
         it.increment(ec);
         continue;
      }
      if (it->is_regular_file(ec) && !ec)
         files.push_back(rel);
      it.increment(ec);
   }
   std::ranges::sort(files);
   return files;
}

void PackInventory::LoadSidecar()
{
   m_keptFiles.clear();
   m_deletableFiles.clear();
   std::ifstream in(m_root / std::filesystem::path(kSidecarFileName), std::ios::binary);
   std::stringstream content;
   if (!in || !(content << in.rdbuf()))
      return;
   const nlohmann::json doc = nlohmann::json::parse(content.str(), nullptr, false);
   if (!doc.is_object() || doc.value("file_format", ""s) != "vpinball-pack-annotations"s)
   {
      PLOGW << "Invalid pack annotations sidecar in " << PathToUTF8(m_root) << ", its entries are ignored";
      return;
   }
   const auto readList = [this, &doc](const char* key, std::set<std::string>& target)
   {
      if (!doc.contains(key) || !doc[key].is_array())
         return;
      for (const nlohmann::json& item : doc[key])
         if (item.is_string())
            target.insert(CanonicalKey(PathFromUTF8(item.get<std::string>())));
   };
   readList("kept", m_keptFiles);
   readList("deletable", m_deletableFiles);
   // A path marked both ways is ambiguous: kept wins, it is the safe one
   for (const std::string& key : m_keptFiles)
      m_deletableFiles.erase(key);
}

bool PackInventory::SaveSidecar() const
{
   std::lock_guard lock(m_mutex);
   return SaveSidecarUnlocked();
}

bool PackInventory::SaveSidecarUnlocked() const
{
   nlohmann::ordered_json doc;
   doc["file_format"] = "vpinball-pack-annotations";
   doc["file_version"] = 1;
   const auto writeList = [](const std::set<std::string>& keys)
   {
      nlohmann::ordered_json list = nlohmann::ordered_json::array();
      for (const std::string& key : keys)
         list.push_back(key);
      return list;
   };
   doc["kept"] = writeList(m_keptFiles);
   doc["deletable"] = writeList(m_deletableFiles);

   const std::filesystem::path target = m_root / std::filesystem::path(kSidecarFileName);
   const std::filesystem::path tmpPath = std::filesystem::path(target) += ".tmp";
   {
      std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
      out << doc.dump(2);
      out.close();
      if (out.fail())
      {
         PLOGE << "Failed to write pack annotations sidecar: " << PathToUTF8(tmpPath);
         return false;
      }
   }
   return ReplaceFileWith(target, tmpPath);
}

void PackInventory::MarkFormatFiles(const std::vector<std::filesystem::path>& files)
{
   std::lock_guard lock(m_mutex);
   for (const std::filesystem::path& file : files)
      if (!IsHiddenPath(file))
         m_formatFiles.insert(CanonicalKey(file));
}

void PackInventory::SetFormatFiles(const std::vector<std::filesystem::path>& files)
{
   std::lock_guard lock(m_mutex);
   m_formatFiles.clear();
   for (const std::filesystem::path& file : files)
      if (!IsHiddenPath(file))
         m_formatFiles.insert(CanonicalKey(file));
}

PackFileClass PackInventory::ClassOf(const std::filesystem::path& relPath) const
{
   std::lock_guard lock(m_mutex);
   return ClassOfUnlocked(relPath);
}

PackFileClass PackInventory::ClassOfUnlocked(const std::filesystem::path& relPath) const
{
   const std::string key = CanonicalKey(relPath);
   if (m_formatFiles.contains(key))
      return PackFileClass::Format;
   if (m_keptFiles.contains(key))
      return PackFileClass::Kept;
   if (m_deletableFiles.contains(key))
      return PackFileClass::Deletable;
   return PackFileClass::Unknown;
}

void PackInventory::MarkFile(const std::filesystem::path& relPath, const PackFileClass fileClass)
{
   std::lock_guard lock(m_mutex);
   const std::string key = CanonicalKey(relPath);
   m_pendingUnclassified.erase(std::ranges::remove(m_pendingUnclassified, relPath).begin(), m_pendingUnclassified.end());
   m_dismissedFiles.erase(key);
   if (fileClass == PackFileClass::Kept)
   {
      m_keptFiles.insert(key);
      m_deletableFiles.erase(key);
   }
   else if (fileClass == PackFileClass::Deletable)
   {
      m_deletableFiles.insert(key);
      m_keptFiles.erase(key);
   }
   else
      return;
   SaveSidecarUnlocked();
}

std::vector<std::filesystem::path> PackInventory::KeptFiles() const
{
   std::lock_guard lock(m_mutex);
   std::vector<std::filesystem::path> files;
   files.reserve(m_keptFiles.size());
   for (const std::string& key : m_keptFiles)
      files.push_back(PathFromUTF8(key));
   return files;
}

size_t PackInventory::ReportUnclassified(const std::vector<std::filesystem::path>& scanned, const bool includeSessionDismissed)
{
   std::lock_guard lock(m_mutex);
   // A dismissed file which disappeared is forgotten: recreating it is a new encounter
   for (auto it = m_dismissedFiles.begin(); it != m_dismissedFiles.end();)
   {
      const bool stillPresent = std::ranges::any_of(scanned, [&it](const std::filesystem::path& file) { return CanonicalKey(file) == *it; });
      if (!stillPresent)
         it = m_dismissedFiles.erase(it);
      else
         ++it;
   }

   std::vector<std::filesystem::path> unclassified;
   for (const std::filesystem::path& file : scanned)
   {
      if (IsHiddenPath(file) || ClassOfUnlocked(file) != PackFileClass::Unknown)
         continue;
      if (!includeSessionDismissed && m_dismissedFiles.contains(CanonicalKey(file)))
         continue;
      unclassified.push_back(file);
   }
   // Files answered since the previous report are dropped from the pending queue
   for (auto it = m_pendingUnclassified.begin(); it != m_pendingUnclassified.end();)
   {
      if (ClassOfUnlocked(*it) != PackFileClass::Unknown)
         it = m_pendingUnclassified.erase(it);
      else
         ++it;
   }
   for (const std::filesystem::path& file : unclassified)
      if (std::ranges::find(m_pendingUnclassified, file) == m_pendingUnclassified.end())
         m_pendingUnclassified.push_back(file);

   if (!unclassified.empty() && !m_sinks.empty())
      for (IPackClassificationSink* sink : m_sinks)
         sink->OnUnclassifiedPackFiles(unclassified);
   return unclassified.size();
}

void PackInventory::DismissUnclassified()
{
   std::lock_guard lock(m_mutex);
   for (const std::filesystem::path& file : m_pendingUnclassified)
      if (ClassOfUnlocked(file) == PackFileClass::Unknown)
         m_dismissedFiles.insert(CanonicalKey(file));
   m_pendingUnclassified.clear();
}

std::vector<std::filesystem::path> PackInventory::PendingUnclassified() const
{
   std::lock_guard lock(m_mutex);
   return m_pendingUnclassified;
}

void PackInventory::AddSink(IPackClassificationSink* sink)
{
   if (std::ranges::find(m_sinks, sink) == m_sinks.end())
      m_sinks.push_back(sink);
}

void PackInventory::RemoveSink(IPackClassificationSink* sink) { m_sinks.erase(std::ranges::remove(m_sinks, sink).begin(), m_sinks.end()); }

PackInventory::Snapshot PackInventory::TakeSnapshot() const
{
   std::lock_guard lock(m_mutex);
   Snapshot snapshot;
   snapshot.packRoot = m_root;
   snapshot.formatFiles = m_formatFiles;
   snapshot.deletableFiles = m_deletableFiles;
   for (const std::string& key : m_keptFiles)
   {
      const std::filesystem::path rel = PathFromUTF8(key);
      snapshot.keptFiles.emplace_back(rel, m_root / rel);
   }
   return snapshot;
}
