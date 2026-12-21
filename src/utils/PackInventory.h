// license:GPLv3+

#pragma once

#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <vector>

// The outcome of a folder pack save, written by the save (possibly on a worker thread) and consumed
// on the UI thread after completion (same synchronization as the file operation result).
struct PackSaveReport
{
   std::vector<std::filesystem::path> writtenFiles; // pack-relative format files written (the new deletion authority)
   std::vector<std::pair<std::filesystem::path, std::string>> fileFailures; // per-file reconcile failures (file, error)
   std::vector<std::filesystem::path> spuriousFiles; // unclassified files discovered during the save
   std::filesystem::path tempPath; // the temp folder of the save (empty when none was used)
   bool tempPreserved = false; // partial failure: the temp folder holds the (complete or partial) saved pack
   size_t identicalSkipped = 0; // files not rewritten because their content was already identical
};

// Classification of a file of a VPZ folder pack. Hidden content (dot prefixed entries such as '.git'
// or the classification sidecar itself) is invisible to the inventory and has no class.
enum class PackFileClass
{
   Format, // Part of the pack format: consumed at load or written at a previous save
   Kept, // User-marked as integrated with the pack: preserved, copied along with it
   Deletable, // User-marked as disposable: removed on save
   Unknown, // Not part of the format and not yet classified: never touched, reported to the user
};

// Reports unclassified pack files to the user. Detection may run on a load/save worker thread, so
// implementations must be thread safe and non blocking: they are expected to only enqueue.
class IPackClassificationSink
{
public:
   virtual ~IPackClassificationSink() = default;
   virtual void OnUnclassifiedPackFiles(std::vector<std::filesystem::path> files) = 0;
};

// Tracks which files of a VPZ folder pack belong to the pack format or were classified by the user,
// persisting the user marks in a hidden sidecar file inside the pack. This is the only deletion
// authority of a pack save: a file outside of it (unknown, kept, hidden) must never be deleted.
// Thread safe (a load/save worker may report while the UI polls the pending queue); a worker thread
// save snapshots what it needs before starting (see Snapshot) as classifications must not change mid save.
class PackInventory
{
public:
   static constexpr std::string_view kSidecarFileName = ".vpinball-pack.json"sv;

   explicit PackInventory(const std::filesystem::path& packRoot);

   // A path is hidden when any of its components is dot prefixed ('.git', '.vpinball-pack.json', ...)
   static bool IsHiddenPath(const std::filesystem::path& relPath);

   // The case insensitive canonical form used for all path comparisons (lowercase UTF-8, '/' separators). Only ASCII
   // letters are folded: a key identifies a file for comparisons, the file itself is always addressed by its real path
   static std::string CanonicalKey(const std::filesystem::path& relPath);
   // The pack relative path as stored in the sidecar: '/' separators, case kept
   static std::string PathString(const std::filesystem::path& relPath);

   // Whether a path stays inside the pack: relative, without root, '..' component or (Windows) stream/drive colon.
   // Paths read from pack content (JSON references, sidecar entries) are untrusted: any other path is never recorded
   static bool IsPackRelative(const std::filesystem::path& relPath);

   // Canonical key -> pack relative path as spelled on disk (the path a deletion or copy uses)
   using PathMap = std::map<std::string, std::filesystem::path>;

   // All non hidden regular files below root, as paths relative to it (shared by the load scan and the folder watcher)
   static std::vector<std::filesystem::path> ListVisibleFiles(const std::filesystem::path& root);

   const std::filesystem::path& Root() const { return m_root; }

   // Reads the sidecar classifications. A missing sidecar means nothing is classified yet; a corrupt
   // one is only logged (it is hidden content the pack does not own, so it is never removed).
   // Setup phase only: call right after construction, before the inventory is shared with worker threads
   void LoadSidecar();
   // Persists the user classifications atomically (a complete temporary file, then replaced in place)
   bool SaveSidecar() const;

   // Records files as part of the pack format (consumed at load, written at save): the deletion authority
   void MarkFormatFiles(const std::vector<std::filesystem::path>& files);
   // Replaces the format file set (after a successful save, the written files are the new authority)
   void SetFormatFiles(const std::vector<std::filesystem::path>& files);

   PackFileClass ClassOf(const std::filesystem::path& relPath) const;
   void MarkFile(const std::filesystem::path& relPath, PackFileClass fileClass); // Kept or Deletable, persisted

   // The files classified as kept, as pack relative paths (copied along with the pack)
   std::vector<std::filesystem::path> KeptFiles() const;

   // Reports the files of scanned which are neither format, classified nor hidden through the sinks.
   // Files the user dismissed without marking are skipped, unless includeSessionDismissed (a new
   // encounter: a load or a save; watcher scans pass false). scanned may be partial (changed files only):
   // a dismissed file is only forgotten once it is gone from the disk, so recreating it is a new encounter.
   // Returns the number of files reported.
   size_t ReportUnclassified(const std::vector<std::filesystem::path>& scanned, bool includeSessionDismissed);
   // Marks the currently queued unclassified files as dismissed for this detection session
   void DismissUnclassified();
   // The unclassified files of the last report not yet marked nor dismissed
   std::vector<std::filesystem::path> PendingUnclassified() const;

   // Setup phase only: register the sinks before the inventory is shared with worker threads
   void AddSink(IPackClassificationSink* sink);
   void RemoveSink(IPackClassificationSink* sink);

   // A snapshot of the state a worker thread save needs (taken on the UI thread before starting it)
   struct Snapshot
   {
      std::filesystem::path packRoot; // the pack folder the inventory belongs to
      PathMap formatFiles; // the deletion authority
      PathMap deletableFiles; // user-marked disposable
      std::vector<std::pair<std::filesystem::path, std::filesystem::path>> keptFiles; // (relative, absolute source)
   };
   Snapshot TakeSnapshot() const;

private:
   // Unlocked implementations backing the thread safe entry points (already locked callers)
   PackFileClass ClassOfUnlocked(const std::filesystem::path& relPath) const;
   bool SaveSidecarUnlocked() const;

   mutable std::mutex m_mutex;
   const std::filesystem::path m_root;
   PathMap m_formatFiles; // the deletion authority
   PathMap m_keptFiles;
   PathMap m_deletableFiles;
   PathMap m_dismissedFiles; // dismissed without marking in this session
   std::vector<std::filesystem::path> m_pendingUnclassified; // last reported, not yet answered
   std::vector<IPackClassificationSink*> m_sinks;
};
