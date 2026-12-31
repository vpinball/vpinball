// license:GPLv3+

// Implementation of WinMain (Windows with UI) or main (Standalone)

#include "core/stdafx.h"

#include "FileLocator.h"

#include "parts/pintable.h"
#include "ui/VPXFileFeedback.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/threading.h>
#endif

FileLocator::FileLocator()
   : m_appPath(EvaluateAppPath())
{
   SetupPrefPath();
   UpdateFileLayoutMode();
}

// Evaluate path of exe (without the exe's filename)
std::filesystem::path FileLocator::EvaluateAppPath()
{
   std::filesystem::path appPath;
#ifdef __ANDROID__
   // Android may not open files in the APK resources through fopen so we copy them outside of the apk in the internal storage
   appPath = std::filesystem::path(SDL_GetAndroidInternalStoragePath()) / ""sv;
#elif defined(__APPLE__) && defined(TARGET_OS_IOS) && TARGET_OS_IOS && !defined(__LIBVPINBALL__)
   // Pref path is hidden on iOS, so we use Documents to be able to access/drag'n drop through Finder via UIFileSharingEnabled info.plist key
   // FIXME still app path is for readonly files, so shouldn't it just be SDL_GetBasePath() ?
   appPath = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS);
#else
   appPath = SDL_GetBasePath();
#endif
   return appPath;
}

void FileLocator::SetupPrefPath()
{
   std::filesystem::path basePrefPath;
#if defined(__ANDROID__)
   char* szPrefPath = SDL_GetPrefPath(NULL, "");
   basePrefPath = szPrefPath;
   SDL_free(szPrefPath);
#elif defined(__APPLE__) && defined(TARGET_OS_IOS) && TARGET_OS_IOS
   // Pref path is hidden on iOS, so we use Documents to be able to access/drag'n drop through Finder via UIFileSharingEnabled info.plist key
   basePrefPath = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS);
#else
   char* szPrefPath = SDL_GetPrefPath(nullptr, "VPinballX");
   basePrefPath = szPrefPath;
   SDL_free(szPrefPath);
#endif

   // Preference are stored per minor version (grouping all minor revision together, as minor revisions are not allowed to need user setup changes)
   static const string versionPath(STR(VP_VERSION_MAJOR) "." STR(VP_VERSION_MINOR));
   m_prefPath = basePrefPath / versionPath;
   if (DirExists(m_prefPath))
      return;

   // We need to migrate, fix or setup the install for proper operation
   if (std::error_code ec; !std::filesystem::create_directories(m_prefPath, ec))
   {
      PLOGE << "Unable to create pref path: " << m_prefPath;
      return;
   }
   PLOGI << "New preference folder created: " << m_prefPath;

   // A settings file along the exe selects the portable layout (see VPApp::InitInstance) if this version wrote it (the user may have deleted
   // the preference folder after upgrading), or if it has no version: VPX always stores it (before, settings were in the registry), so the
   // user created the file for this layout (e.g. empty). Then only the preference folder is created (done above), nothing is imported
   if (FileExists(GetAppPath(FileLocator::AppSubFolder::Root) / "VPinballX.ini"sv))
   {
      mINI::INIStructure m_ini;
      const bool readable = mINI::INIFile(GetAppPath(FileLocator::AppSubFolder::Root) / "VPinballX.ini"sv).read(m_ini);
      if (readable && !(m_ini.has("Version"s) && m_ini["Version"s].has("VPinball"s)))
         return;
      if (readable)
      {
         const string existingVersionString = m_ini["Version"s]["VPinball"s];
         std::istringstream iss(existingVersionString);
         std::string token;
         int minor;
         int major;
         if ((iss >> token) && try_parse_int(token, major) && (major == VP_VERSION_MAJOR) && (iss >> token) && try_parse_int(token, minor) && (minor == VP_VERSION_MINOR))
            return;
      }
   }

   // Try to migrate settings from a previous install folder, we test:
   // - Folders corresponding to previous location, so %AppData%/VPinballX/major.minor
   // - Base %AppData%/VPinballX which was used before migrating to the 'major.minor' subfolder layout
   std::filesystem::path prevPref;
   for (int major = VP_VERSION_MAJOR; prevPref.empty() && major >= 10; major--)
   {
      for (int minor = (major == VP_VERSION_MAJOR ? VP_VERSION_MINOR : 9); prevPref.empty() && minor >= 0; minor--)
      {
         const string testVersion = std::format("{}.{}", major, minor);
         if (auto testPath = basePrefPath / testVersion; testPath != m_prefPath && DirExists(testPath))
            prevPref = testPath;
      }
   }
   if (prevPref.empty() && DirExists(basePrefPath))
      prevPref = basePrefPath;
   if (!prevPref.empty())
   {
      PLOGI << "Initializing new preference folder from previous install in: " << prevPref;
      for (const auto& entry : std::filesystem::recursive_directory_iterator(prevPref))
      {
         // Handle upgrading from settings stored in %AppData%/VPinballX and not in %AppData%/VPinballX/version, so the new folder is a child of the old one
         if (entry.path() == m_prefPath)
            continue;
         try
         {
            std::filesystem::path destPath = m_prefPath / std::filesystem::relative(entry.path(), prevPref);
            if (std::filesystem::is_directory(entry.status()))
               std::filesystem::create_directories(destPath);
            else
               std::filesystem::copy_file(entry.path(), destPath, std::filesystem::copy_options::overwrite_existing);
         }
         catch (const std::filesystem::filesystem_error& e)
         {
            PLOGE << "Error processing " << entry.path() << ": " << e.what();
         }
      }
   }

   // If we did not find a setting file to migrate but we have an old setting file along the exe, use it for the migration
   if (!FileExists(m_prefPath / "VPinballX.ini"sv) && FileExists(GetAppPath(FileLocator::AppSubFolder::Root) / "VPinballX.ini"sv))
   {
      PLOGI << "Initializing preferences from old settings file: " << (GetAppPath(FileLocator::AppSubFolder::Root) / "VPinballX.ini"sv);
      std::filesystem::copy_file(GetAppPath(FileLocator::AppSubFolder::Root) / "VPinballX.ini"sv, m_prefPath / "VPinballX.ini"sv);
   }

   // If we did not find any settings file, migrate settings from Windows registry (used before 10.8)
#ifdef _WIN32
   if (!FileExists(m_prefPath / "VPinballX.ini"sv))
   {
      PLOGI << "Initializing preferences from Window registry";
      mINI::INIStructure ini;
      static const vector<string> regKeys
         = { "Controller"s, "Editor"s, "Player"s, "PlayerVR"s, "RecentDir"s, "Version"s, "CVEdit"s, "TableOverride"s, "TableOption"s, "DefaultProps\\Bumper"s, "DefaultProps\\Decal"s,
              "DefaultProps\\EMReel"s, "DefaultProps\\Flasher"s, "DefaultProps\\Flipper"s, "DefaultProps\\Gate"s, "DefaultProps\\HitTarget"s, "DefaultProps\\Kicker"s, "DefaultProps\\Light"s,
              "DefaultProps\\LightSequence"s, "DefaultProps\\Plunger"s, "DefaultProps\\Primitive"s, "DefaultProps\\Ramp"s, "DefaultProps\\Rubber"s, "DefaultProps\\Spinner"s,
              "DefaultProps\\Wall"s, "DefaultProps\\Target"s, "DefaultProps\\TextBox"s, "DefaultProps\\Timer"s, "DefaultProps\\Trigger"s, "Defaults\\Camera"s };
      for (const string& regKey : regKeys)
      {
         string regpath = (regKey == "Controller" ? "Software\\Visual Pinball\\"s : "Software\\Visual Pinball\\VP10\\"s) + regKey;
         HKEY hk;
         LSTATUS res = RegOpenKeyEx(HKEY_CURRENT_USER, regpath.c_str(), 0, KEY_READ, &hk);
         if (res != ERROR_SUCCESS)
            continue;
         for (DWORD Index = 0;; ++Index)
         {
            DWORD dwSize = MAX_PATH;
            TCHAR szName[MAX_PATH];
            res = RegEnumValue(hk, Index, szName, &dwSize, nullptr, nullptr, nullptr, nullptr);
            if (res == ERROR_NO_MORE_ITEMS)
               break;
            if (res != ERROR_SUCCESS || dwSize == 0 || szName[0] == '\0')
               continue;
            dwSize = MAXSTRING;
            BYTE pvalue[MAXSTRING];
            DWORD type = REG_NONE;
            res = RegQueryValueEx(hk, szName, nullptr, &type, pvalue, &dwSize);
            if (res != ERROR_SUCCESS)
               continue;
            if (type == REG_SZ)
            {
               string value((char*)pvalue);
               // old Win32xx and Win32xx 9+ docker keys
               if (value == "Dock Windows") // should not happen, as a folder, not value.. BUT also should save these somehow and restore for Win32++, or not ?
                  continue;
               if (value == "Dock Settings") // should not happen, as a folder, not value.. BUT also should save these somehow and restore for Win32++, or not ?
                  continue;
               ini[regKey][szName] = value;
            }
            else if (type == REG_DWORD)
               ini[regKey][szName] = std::to_string(*(DWORD*)pvalue);
         }
         RegCloseKey(hk);
      }
      mINI::INIFile file(m_prefPath / "VPinballX.ini"sv);
      if (!file.write(ini, true))
      {
         PLOGE << "Failed to save imported settings.";
      }
   }
#endif
}

void FileLocator::SetPrefPath(const std::filesystem::path& path)
{
   m_prefPath = path;
   if (!DirExists(m_prefPath))
   {
      PLOGE << "Custom pref path is missing, aborting: " << m_prefPath;
      exit(1);
   }
   UpdateFileLayoutMode();
}

void FileLocator::UpdateFileLayoutMode()
{
   std::filesystem::path defaultPath = m_prefPath / "VPinballX.ini"sv;
   std::filesystem::path appPath = m_appPath / "VPinballX.ini"sv;
   if (FileExists(defaultPath))
      m_fileLayoutMode = FileLayoutMode::AppPrefData;
   else if (FileExists(appPath))
      m_fileLayoutMode = FileLayoutMode::AppOnly;
   else
      m_fileLayoutMode = FileLayoutMode::AppPrefData;
   PLOGI << "File layout mode set to " << (m_fileLayoutMode == FileLayoutMode::AppOnly ? "AppOnly" : "AppPrefData");
}

std::filesystem::path FileLocator::ResolveSettingPath(const std::filesystem::path& path) const
{
   if (path.empty() || path.is_absolute())
      return path;
   return (GetAppPath(AppSubFolder::Root) / path).lexically_normal();
}

std::filesystem::path FileLocator::GetSettingPath(const std::string& text) const { return ResolveSettingPath(PathFromUTF8OrString(text)); }

std::vector<std::string> FileLocator::SplitSettingList(const std::string& list)
{
   std::vector<std::string> entries;
   size_t start = 0;
   while (start <= list.size())
   {
      const size_t end = list.find(';', start);
      if (std::string entry = list.substr(start, end == std::string::npos ? std::string::npos : end - start); !entry.empty())
         entries.push_back(std::move(entry));
      if (end == std::string::npos)
         break;
      start = end + 1;
   }
   return entries;
}

std::vector<std::filesystem::path> FileLocator::GetSettingPaths(const std::string& list) const
{
   std::vector<std::filesystem::path> paths;
   for (const std::string& entry : SplitSettingList(list))
      paths.push_back(GetSettingPath(entry));
   return paths;
}

std::string FileLocator::GetSettingPathText(const std::string& stored, const std::filesystem::path& path) const
{
   return (!stored.empty() && GetSettingPath(stored).lexically_normal() == path.lexically_normal()) ? stored : PathToUTF8(path);
}

std::vector<std::filesystem::path> FileLocator::GetPluginFolders() const
{
   std::vector<std::filesystem::path> folders { GetAppPath(AppSubFolder::Plugins) };
   if (const std::filesystem::path userPlugins = m_prefPath / "plugins"sv; DirExists(userPlugins))
      folders.push_back(userPlugins);
   return folders;
}

std::filesystem::path FileLocator::GetAppPath(AppSubFolder sub, const std::filesystem::path& file) const
{
   std::filesystem::path path;
   switch (sub)
   {
   // Readonly deployment files, always located along executable file
   case FileLocator::AppSubFolder::Root: path = m_appPath; break;
   case FileLocator::AppSubFolder::Assets: path = m_appPath / "assets"sv; break;
   case FileLocator::AppSubFolder::Plugins:
#if defined(__APPLE__) && defined(TARGET_OS_OSX) && TARGET_OS_OSX
      path = (m_appPath / ".."sv / "PlugIns"sv).lexically_normal();
#else
      path = m_appPath / "plugins"sv;
#endif
      break;
   case FileLocator::AppSubFolder::GLShaders: path = m_appPath / ("shaders-" + std::to_string(VP_VERSION_MAJOR) + '.' + std::to_string(VP_VERSION_MINOR) + '.' + std::to_string(VP_VERSION_REV)); break;
   case FileLocator::AppSubFolder::Docs:
      // A bit hacky as doc files have moved over time, so we check the various locations they may be in
      if (file.empty())
         path = m_appPath / "docs"sv;
      else if (FileExists(m_appPath / file))
         path = m_appPath;
      else if (FileExists(m_appPath / "Doc"sv / file))
         path = m_appPath / "Doc"sv;
      else if (FileExists(m_appPath / "docs"sv / file))
         path = m_appPath / "docs"sv;
      break;

   // Scripts are special as the file is searched through a few different paths
   // Maybe we should change this to be a table relative path instead (searching through the usual path but also inside table folder)
   case FileLocator::AppSubFolder::Scripts:
      if (file.empty())
         // No file: just return the default read only core scripts folder
         return m_appPath / "scripts";
      else
         // Search for the script file, without a table specified
         return SearchScript(nullptr, file);
      break;

   // Application settings (read/write, not usually exposed to user)
   case FileLocator::AppSubFolder::Preferences: path = m_prefPath; break;

   // Read/write user documents
   case FileLocator::AppSubFolder::Tables:
      // This used to be a subfolder of the main application installation folder, but as this is not ok for most system, we simply go
      // to the system's defined user documents folder on first run. Later on, UI will use the last location visited.
      // Note: SDL_GetUserFolder returns NULL on Android (see SDL_sysfilesystem.c) and some Linux distros, so use app path instead (usually /data/data/org.vpinball.vpinball/files)
      {
         const char* docPath = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS);
         path = docPath == nullptr ? m_appPath : std::filesystem::path(docPath);
         break;
      }

   default: assert(false); break;
   }

   return file.empty() ? path : (path / file);
}

std::filesystem::path FileLocator::GetTablePath(const PinTable* table, TableSubFolder sub, bool searchForWriting) const
{
   std::filesystem::path path;
   auto withSubFolder = [&sub](const std::filesystem::path& basePath)
   {
      std::filesystem::path folder;
      switch (sub)
      {
      case TableSubFolder::Music: return basePath / "music"sv; break;
      case TableSubFolder::Cache: return basePath / "cache"sv; break;
      case TableSubFolder::User: return basePath / "user"sv; break;
      case TableSubFolder::AutoSave: return basePath / "autosave"sv; break;
      default: return basePath; break;
      }
   };

   switch (m_fileLayoutMode)
   {
   // App/Pref/Data mode: table files are stored along table (to avoid mixing everything together and store files in a place with write access)
   case FileLayoutMode::AppPrefData:
      if (table != nullptr && table->IsOnDisk())
      {
         path = withSubFolder(table->m_filename.parent_path());
         if (sub == TableSubFolder::Cache)
            path = path / table->m_filename.stem(); // File name, not the title (which may end with ' [READ ONLY]'), as expected by the frontend cache cleanup
         if (!DirExists(path))
         {
            if (searchForWriting)
            {
               string type;
               switch (sub)
               {
               case TableSubFolder::Root: type = "Root"sv; break;
               case TableSubFolder::Music: type = "Music"sv; break;
               case TableSubFolder::Cache: type = "Cache"sv; break;
               case TableSubFolder::User: type = "User"sv; break;
               case TableSubFolder::AutoSave: type = "Autosave"sv; break;
               }
               std::error_code ec;
               std::filesystem::create_directories(path, ec);
               if (ec)
               {
                  // The table folder is not writable (e.g. a read only install): return an empty path, letting the caller disable the feature relying on it
                  PLOGE << "Failed to create " << type << " folder for table '" << table->m_filename << "': " << path << " (" << ec.message() << ')';
                  return std::filesystem::path();
               }
               PLOGI << type << " folder was created for table '" << table->m_filename << "': " << path;
            }
            else
            {
               // Not found and path searched for read only, retry in app mode only which was the only file layout used before 10.9.0
               // This ease the transition, especially for music (if the user did not migrate it) and user folders (which will read for previous plays, but saved in new location)
               const_cast<FileLocator*>(this)->m_fileLayoutMode = FileLayoutMode::AppOnly;
               path = GetTablePath(table, sub, searchForWriting);
               const_cast<FileLocator*>(this)->m_fileLayoutMode = FileLayoutMode::AppPrefData;
            }
         }
      }
      break;

   // App mode: store everything inside the application path, needing write access to the application folder, defaulting to table then preference if folder has been removed after install
   case FileLayoutMode::AppOnly:
      switch (sub)
      {
      case TableSubFolder::Cache:
         // Cache is stored inside preference directory with a sub folder per table title
         if (table != nullptr)
         {
            path = GetAppPath(FileLocator::AppSubFolder::Preferences) / "Cache"sv / table->m_title; // table's title is its file name without extension
            if (searchForWriting && !DirExists(path))
            {
               std::error_code ec;
               std::filesystem::create_directories(path, ec);
               if (ec)
               {
                  PLOGE << "Failed to create Cache folder for table '" << table->m_filename << "': " << path << " (" << ec.message() << ')';
                  return std::filesystem::path();
               }
            }
         }
         break;

      case TableSubFolder::User:
         // Shared user folder along the application path. This requires write access to the application path
         path = GetAppPath(FileLocator::AppSubFolder::Root) / "user"sv;
         if (searchForWriting && !DirExists(path))
         {
            std::error_code ec;
            std::filesystem::create_directories(path, ec);
            if (ec)
            {
               PLOGE << "Failed to create User folder for table '" << (table ? table->m_filename : "null table") << "': " << path << " (" << ec.message() << ')';
               return std::filesystem::path();
            }
            PLOGI << "User folder was created for table '" << (table ? table->m_filename : "null table") << "': " << path;
         }
         break;

      case TableSubFolder::AutoSave:
         // AutoSave along main application
         path = m_appPath;
         break;

      default:
         path = withSubFolder(m_appPath);
         if (!DirExists(path))
         {
            if (table == nullptr || !table->IsOnDisk())
            {
               // No table: defaults to preference folder (even if it does not exist)
               path = withSubFolder(m_prefPath);
            }
            else
            {
               path = withSubFolder(table->m_filename.parent_path());
               if (!DirExists(path))
               {
                  path = withSubFolder(m_prefPath);
                  if (!DirExists(path))
                  {
                     // Not found: defaults to folder along table, not creating the dirs (backward compatibility behavior)
                     path = withSubFolder(table->m_filename.parent_path());
                  }
               }
            }
         }
         break;
      }
      break;
   }
   return path;
}

std::filesystem::path FileLocator::SearchScript(const PinTable* table, const std::filesystem::path& script) const
{
   // Search along the table path first
   if (table)
   {
      const auto tablePath = table->m_filename.parent_path();
      if (auto path = find_case_insensitive_file_path(tablePath / script); !path.empty())
         return path;
      if (auto path = find_case_insensitive_file_path(tablePath / "user"sv / script); !path.empty())
         return path;
      if (auto path = find_case_insensitive_file_path(tablePath / "scripts"sv / script); !path.empty())
         return path;
   }

   // Search in the application paths
   if (auto path = find_case_insensitive_file_path(m_appPath / script); !path.empty())
      return path;
   if (auto path = find_case_insensitive_file_path(m_appPath / "user"sv / script); !path.empty())
      return path;
   if (auto path = find_case_insensitive_file_path(m_appPath / "scripts"sv / script); !path.empty())
      return path;
   if (auto path = find_case_insensitive_file_path(m_appPath / "tables"sv / script); !path.empty())
      return path;

   // Search in the preference paths
   if (auto path = find_case_insensitive_file_path(m_prefPath / script); !path.empty())
      return path;
   if (auto path = find_case_insensitive_file_path(m_prefPath / "user"sv / script); !path.empty())
      return path;
   if (auto path = find_case_insensitive_file_path(m_prefPath / "scripts"sv / script); !path.empty())
      return path;

   return std::filesystem::path();
}

#ifdef __EMSCRIPTEN__

namespace
{
std::atomic<int> s_fetchResult { -1 };
std::atomic<unsigned int> s_fetchProgress { 0 };
std::atomic<unsigned int> s_fetchLength { 0 };
}

extern "C" EMSCRIPTEN_KEEPALIVE void VPXAppFileFetched(const int ok) { s_fetchResult = ok; }

extern "C" EMSCRIPTEN_KEEPALIVE void VPXAppFileFetchProgress(const unsigned int progress, const unsigned int length)
{
   s_fetchProgress = progress;
   s_fetchLength = length;
}

bool FileLocator::FetchAppFile(const std::filesystem::path& path, VPXFileFeedback& feedback) const
{
   // TODO a fetch failing midway (e.g. network or zip error) leaves a partially extracted, non-empty folder, which is then taken as
   // present by every later call of the session: extract to a temporary folder and rename it on success, or remove it on failure

   if (std::filesystem::exists(path) && (!std::filesystem::is_directory(path) || !std::filesystem::is_empty(path)))
      return true;
   s_fetchResult = -1;
   s_fetchProgress = 0;
   s_fetchLength = 0;
   const string zip = PathToUTF8(path.stem()) + ".zip";
   const string dest = PathToUTF8(path.parent_path());
   MAIN_THREAD_ASYNC_EM_ASM(
      {
         Module.vpxFetchAppFile(UTF8ToString($0), UTF8ToString($1)).then(() => _VPXAppFileFetched(1), (e) => {
            console.error(e);
            _VPXAppFileFetched(0);
         });
      },
      zip.c_str(), dest.c_str());
   while (s_fetchResult < 0)
   {
      feedback.SetLength(s_fetchLength);
      feedback.SetProgress(s_fetchProgress);
      if (emscripten_is_main_runtime_thread())
         emscripten_sleep(50);
      else
         std::this_thread::sleep_for(std::chrono::milliseconds(50));
   }
   return s_fetchResult == 1;
}

#else

bool FileLocator::FetchAppFile(const std::filesystem::path&, VPXFileFeedback&) const { return true; }

#endif
