// license:GPLv3+

#include "core/stdafx.h"

#include "TournamentFile.h"

#include "core/extern.h"
#include "core/VPApp.h"
#include "ui/live/LiveUI.h"
#define XXH_INLINE_ALL
#include "xxhash.h"
#ifdef __STANDALONE__
#define _WINDOWS_
#endif
#include "FreeImage.h"

#include <atomic>
#include <thread>

namespace VPX::TournamentFile
{

static constexpr uint8_t lookupRev[16] = { 0x0, 0x8, 0x4, 0xc, 0x2, 0xa, 0x6, 0xe, 0x1, 0x9, 0x5, 0xd, 0x3, 0xb, 0x7, 0xf };

static constexpr inline uint8_t reverse(const uint8_t n) { return (lookupRev[n & 0x0f] << 4) | lookupRev[n >> 4]; }

// 32 bit checksum of a data stream fed in chunks: XXH3 hash, folded
class Checksum final
{
public:
   Checksum() { XXH3_INITSTATE(&m_state); XXH3_64bits_reset(&m_state); }
   void Add(const void *const data, const size_t size) { XXH3_64bits_update(&m_state, data, size); }
   unsigned int Get() const { const XXH64_hash_t hash = XXH3_64bits_digest(&m_state); return static_cast<unsigned int>(hash ^ (hash >> 32)); }

private:
   XXH3_state_t m_state;
};

// In game as a notification, otherwise (validation from the command line) in an error box
static void ReportError(const string &message)
{
   if (g_pplayer && g_pplayer->m_liveUI)
      g_pplayer->m_liveUI->PushNotification(message, 4000);
   else
      ShowError(message);
}

// Feeds a file in chunks, false if it can not be opened
static bool ReadFileContent(const std::filesystem::path &path, const std::function<void(const uint8_t *, size_t)> &process)
{
   FILE *const f = open_file(path, "rb");
   if (f == nullptr)
      return false;
   vector<uint8_t> tmp(64 * 1024); // 3x faster than just 4 KB chunks on large tables; also on the heap, as table loading runs on worker threads
   size_t r;
   while ((r = fread(tmp.data(), 1, tmp.size(), f)) != 0)
      process(tmp.data(), r);
   fclose(f);
   return true;
}

// Feeds a table file, or for a folder pack its files sorted by relative path, each preceded by that path (so moving a file counts),
// without hidden entries (e.g. a '.git' kept by JSONSerializer). False if a file can not be read
static bool ReadTableContent(const std::filesystem::path &table, const std::function<void(const uint8_t *, size_t)> &process)
{
   std::error_code ec;
   if (!std::filesystem::is_directory(table, ec))
      return ReadFileContent(table, process);
   vector<std::pair<string, std::filesystem::path>> files;
   for (auto it = std::filesystem::recursive_directory_iterator(table, ec); !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec))
   {
      std::error_code entryEc;
      if (PathToUTF8(it->path().filename()).starts_with('.'))
      {
         if (it->is_directory(entryEc))
            it.disable_recursion_pending();
         continue;
      }
      if (it->is_regular_file(entryEc))
      {
         string relative = PathToUTF8(it->path().lexically_relative(table));
         std::ranges::replace(relative, '\\', '/');
         files.emplace_back(std::move(relative), it->path());
      }
   }
   if (ec)
      return false;
   std::ranges::sort(files, [](const auto &a, const auto &b) { return a.first < b.first; });
   for (const auto &[relative, path] : files)
   {
      process(reinterpret_cast<const uint8_t *>(relative.c_str()), relative.size() + 1); // With its terminating 0
      if (!ReadFileContent(path, process))
         return false;
   }
   return true;
}

// The file (or folder pack) of a table: a folder pack may be named with a trailing separator
static std::filesystem::path TableFilePath(const PinTable *const table)
{
   return table->m_filename.has_filename() ? table->m_filename : table->m_filename.parent_path();
}

bool TableChecksum(const std::filesystem::path &table, unsigned int &checksum)
{
   Checksum hash;
   if (!ReadTableContent(table, [&hash](const uint8_t *const data, const size_t size) { hash.Add(data, size); }))
      return false;
   checksum = hash.Get();
   return true;
}

static bool FileChecksum(const std::filesystem::path &path, unsigned int &checksum)
{
   Checksum hash;
   if (!ReadFileContent(path, [&hash](const uint8_t *const data, const size_t size) { hash.Add(data, size); }))
      return false;
   checksum = hash.Get();
   return true;
}

void OnScriptLoaded(PinTable *const table, const std::filesystem::path &path)
{
   if (!table->IsLocked()) // Only locked tables generate tournament files
      return;
   // Once per file. Same-named files from different folders are each recorded: the validation finds one file for both and fails
   const string file = lowerCase(PathToUTF8(path));
   if (std::ranges::any_of(table->m_loadedScripts, [&file](const PinTable::LoadedScript &script) { return lowerCase(PathToUTF8(script.path)) == file; }))
      return;
   unsigned int checksum = 0;
   // Then generating fails, on the same read error
   if (!FileChecksum(path, checksum))
   {
      PLOGE << "Tournament: cannot read the loaded script " << PathToUTF8(path);
   }
   // By lower case file name only: no folders of the player, found as the game did on any file system (SearchScript ignores case)
   table->m_loadedScripts.push_back({ lowerCase(PathToUTF8(path.filename())), path, checksum });
}

// Scrambles the DMD data with the table, the script files and the executable and computes their checksums (if asked, also per script
// file). Returns the position reached in the DMD data, continued by GenerateTournamentFileInternal2 with this function's code, or ~0u on
// a (reported) error
static unsigned int GenerateTournamentFileInternal(uint8_t *const dmd_data, const unsigned int dmd_size, const std::filesystem::path &tablefile, const vector<std::filesystem::path> &scriptFiles, unsigned int &tablefileChecksum, unsigned int &vpxChecksum, unsigned int &scriptsChecksum, vector<unsigned int> *const scriptFileChecksums = nullptr)
{
   tablefileChecksum = vpxChecksum = scriptsChecksum = 0;
   unsigned int dmd_data_c = 0;
   const auto scramble = [dmd_data, dmd_size, &dmd_data_c](const uint8_t *const data, const size_t size)
   {
      for (size_t i = 0; i < size; ++i)
      {
         dmd_data[dmd_data_c++] ^= reverse(data[i]);
         if (dmd_data_c == dmd_size)
            dmd_data_c = 0;
      }
   };

   Checksum tableHash;
   if (!ReadTableContent(tablefile, [&scramble, &tableHash](const uint8_t *const data, const size_t size) { scramble(data, size); tableHash.Add(data, size); }))
   {
      ReportError("Cannot open Table"s);
      return ~0u;
   }
   tablefileChecksum = tableHash.Get();

   // The script files the game loaded, in their loading order (see OnScriptLoaded)
   Checksum scriptsHash;
   for (const std::filesystem::path &scriptFile : scriptFiles)
   {
      Checksum fileHash;
      if (!ReadFileContent(scriptFile, [&scramble, &scriptsHash, &fileHash](const uint8_t *const data, const size_t size) { scramble(data, size); scriptsHash.Add(data, size); fileHash.Add(data, size); }))
      {
         ReportError("Cannot open script " + PathToUTF8(scriptFile));
         return ~0u;
      }
      if (scriptFileChecksums)
         scriptFileChecksums->push_back(fileHash.Get());
   }
   scriptsChecksum = scriptsHash.Get();

   //

#if defined(_MSC_VER) || defined(__MINGW32__)
   const std::filesystem::path path = GetExecutablePathW();
#elif defined(__APPLE__) //!! ??
   const char *const basePath = SDL_GetBasePath();
   const std::filesystem::path path = basePath ? basePath : "";
#else
   char exePath[MAXSTRING];
   const ssize_t len = ::readlink("/proc/self/exe", exePath, sizeof(exePath) - 1);
   exePath[len != -1 ? len : 0] = '\0';
   const std::filesystem::path path = exePath;
#endif
   Checksum vpxHash;
   if (!ReadFileContent(path, [&scramble, &vpxHash](const uint8_t *const data, const size_t size) { scramble(data, size); vpxHash.Add(data, size); }))
   {
      ReportError("Cannot open Executable"s);
      return ~0u;
   }
   vpxChecksum = vpxHash.Get();

#if defined(_M_IX86) || defined(_M_X64) || defined(_M_AMD64) || defined(__i386__) || defined(__i386) || defined(__i486__) || defined(__i486) || defined(i386) || defined(__ia64__)           \
   || defined(__x86_64__)
   _mm_sfence();
#else // for now arm only
   std::atomic_thread_fence(std::memory_order_seq_cst);
#endif

   return dmd_data_c;
}

static void GenerateTournamentFileInternal2(uint8_t *const dmd_data, const unsigned int dmd_size, unsigned int dmd_data_c)
{
   uint8_t *fs = (uint8_t *)&GenerateTournamentFileInternal;
   uint8_t *fe = fs;
   while (true)
   {
#if defined(_M_IX86) || defined(_M_X64) || defined(_M_AMD64) || defined(__i386__) || defined(__i386) || defined(__i486__) || defined(__i486) || defined(i386) || defined(__ia64__)           \
   || defined(__x86_64__)
      if (fe[0] == 0x0F && fe[1] == 0xAE && fe[2] == 0xF8)
#else // for now arm only
      if (fe[0] == 0xBF && fe[1] == 0x3B && fe[2] == 0x03 && fe[3] == 0xD5)
#endif
         break;
      fe++;
   } //!! also include the XXH hash ?

   while (fs < fe)
   {
      dmd_data[dmd_data_c++] ^= reverse(*fs);
      fs++;
      if (dmd_data_c == dmd_size)
         dmd_data_c = 0;
   }
}

static void GenerateTournamentFile(vector<uint8_t> &dmd_data, unsigned int dmd_size, int2 dmdSize, const vector<std::filesystem::path> &scriptFiles,
   const std::filesystem::path &tablefile, unsigned int loadedFileChecksum, const vector<PinTable::LoadedScript> &loadedScripts, LiveUI *liveUI);

// The generation reads and hashes the table, the scripts and the executable (hundreds of MB for large tables, seconds in debug builds):
// it runs on this worker, so the game does not freeze meanwhile. Joined before the player releases the UI it reports to
static std::thread s_generator;
static std::atomic<bool> s_generating = false;

void WaitForGeneration()
{
   if (s_generator.joinable())
      s_generator.join();
}

void GenerateTournamentFile()
{
   assert(g_pplayer);
   const PinTable *const table = g_pplayer->m_ptable;
   if (!table->TournamentModePossible())
      return;
   if (s_generating)
   {
      g_pplayer->m_liveUI->PushNotification("The tournament file is still being generated"s, 4000);
      return;
   }

   // At most 0xFF scripts, of names up to 0xFFF bytes (file names are far shorter)
   if (table->m_loadedScripts.size() > 0xFF)
   {
      ReportError("Tournament file not generated: too many script files"s);
      return;
   }
   vector<std::filesystem::path> scriptFiles;
   for (const PinTable::LoadedScript &script : table->m_loadedScripts)
      scriptFiles.push_back(script.path);

   // The DMD frame: committed by the script (DMDPixels/DMDColoredPixels), else the default display of the plugins (e.g. PinMAME). A script
   // may set DMDWidth/DMDHeight (e.g. UseVPMDMD) without ever committing pixels when a plugin provides the DMD: m_dmdFrame is then null
   const std::shared_ptr<BaseTexture> scriptFrame = g_pplayer->m_dmdFrame;
   int2 dmdSize(0, 0);
   PinballPlugin::ResURIResolver::DisplayState display;
   if (scriptFrame != nullptr)
      dmdSize = int2(static_cast<int>(scriptFrame->width()), static_cast<int>(scriptFrame->height()));
   else
   {
      display = g_pplayer->m_resURIResolver.GetDisplayState(PinballPlugin::ResURIResolver::DefaultDmdUri);
      if (display.state.frame != nullptr)
         dmdSize = int2(display.source->width, display.source->height);
   }
   unsigned int dmd_size = dmdSize.x * dmdSize.y;
   if (dmd_size == 0)
   {
      g_pplayer->m_liveUI->PushNotification("Tournament file export requires a valid DMD script connection to PinMAME via 'UseVPM(Colored)DMD = True'"s, 4000);
      return;
   }

   vector<uint8_t> dmd_data(dmd_size + 16); // Zero initialized: black for unsupported formats
   if (scriptFrame != nullptr)
   {
      switch (scriptFrame->m_format)
      {
      case BaseTexture::BW: memcpy(dmd_data.data(), scriptFrame->datac(), dmd_size); break;
      case BaseTexture::BW_FP32:
      {
         const float *const __restrict data = static_cast<const float *>(scriptFrame->datac());
         for (unsigned int i = 0; i < dmd_size; ++i)
            dmd_data[i] = static_cast<uint8_t>(clamp(data[i], 0.f, 1.f) * 255.f + 0.5f);
         break;
      }
      case BaseTexture::RGBA:
      case BaseTexture::SRGBA:
      {
         const uint8_t *const __restrict data = static_cast<const uint8_t *>(scriptFrame->datac());
         for (unsigned int i = 0; i < dmd_size; ++i)
            dmd_data[i] = static_cast<uint8_t>((data[i * 4] + data[i * 4 + 1] + data[i * 4 + 2]) / 3);
         break;
      }
      default: break;
      }
   }
   else
   {
      switch (display.source->frameFormat)
      {
      case CTLPI_DISPLAY_FORMAT_LUM32F:
      {
         const float *const __restrict data = static_cast<const float *>(display.state.frame);
         for (unsigned int i = 0; i < dmd_size; ++i)
            dmd_data[i] = static_cast<uint8_t>(clamp(data[i], 0.f, 1.f) * 255.f + 0.5f);
         break;
      }
      case CTLPI_DISPLAY_FORMAT_SRGB888:
      {
         const uint8_t *const __restrict data = static_cast<const uint8_t *>(display.state.frame);
         for (unsigned int i = 0; i < dmd_size; ++i)
            dmd_data[i] = (data[i * 3] + data[i * 3 + 1] + data[i * 3 + 2]) / 3;
         break;
      }
      case CTLPI_DISPLAY_FORMAT_SRGB565:
      {
         const uint16_t *const __restrict data = static_cast<const uint16_t *>(display.state.frame);
         for (unsigned int i = 0; i < dmd_size; ++i)
            dmd_data[i] = (((data[i] >> 11) & 0x1F) * 255 / 31 + ((data[i] >> 5) & 0x3F) * 255 / 63 + (data[i] & 0x1F) * 255 / 31) / 3;
         break;
      }
      case CTLPI_DISPLAY_FORMAT_SBGRA8888:
      {
         const uint8_t *const __restrict data = static_cast<const uint8_t *>(display.state.frame);
         for (unsigned int i = 0; i < dmd_size; ++i)
            dmd_data[i] = (data[i * 4] + data[i * 4 + 1] + data[i * 4 + 2]) / 3;
         break;
      }
      default: break;
      }
   }
   static_assert(sizeof(XXH128_canonical_t) == 16);
   XXH128_canonicalFromHash(reinterpret_cast<XXH128_canonical_t *>(dmd_data.data() + dmd_size), XXH3_128bits(dmd_data.data(), dmd_size)); // Integrity check of the frame
   dmd_size += 16;

   // The worker only uses copies of the game state (the DMD frame above, the table file and the scripts as loaded)
   WaitForGeneration();
   s_generating = true;
   g_pplayer->m_liveUI->PushNotification("Generating the tournament file..."s, 2000);
   s_generator = std::thread([dmd_data = std::move(dmd_data), dmd_size, dmdSize, scriptFiles = std::move(scriptFiles), tablefile = TableFilePath(table),
                                loadedFileChecksum = *table->m_loadedFileChecksum /* Defined, see TournamentModePossible */, loadedScripts = table->m_loadedScripts,
                                liveUI = g_pplayer->m_liveUI]() mutable
   {
      SetThreadName("TournamentFile"s);
      GenerateTournamentFile(dmd_data, dmd_size, dmdSize, scriptFiles, tablefile, loadedFileChecksum, loadedScripts, liveUI);
      s_generating = false;
   });
}

static void GenerateTournamentFile(vector<uint8_t> &dmd_data, const unsigned int dmd_size, const int2 dmdSize, const vector<std::filesystem::path> &scriptFiles,
   const std::filesystem::path &tablefile, const unsigned int loadedFileChecksum, const vector<PinTable::LoadedScript> &loadedScripts, LiveUI *const liveUI)
{
   unsigned int tablefileChecksum, vpxChecksum, scriptsChecksum;
   vector<unsigned int> scriptFileChecksums;
   const unsigned int res = GenerateTournamentFileInternal(dmd_data.data(), dmd_size, tablefile, scriptFiles, tablefileChecksum, vpxChecksum, scriptsChecksum, &scriptFileChecksums);
   if (res == ~0u)
      return;
   // The game must have run what was just encoded: the files, as read for it, must match their checksums when loaded
   if (tablefileChecksum != loadedFileChecksum)
   {
      ReportError("Tournament file not generated: the table file changed since it was loaded"s);
      return;
   }
   for (size_t i = 0; i < scriptFileChecksums.size(); ++i)
      if (scriptFileChecksums[i] != loadedScripts[i].checksum)
      {
         ReportError("Tournament file not generated: the script " + loadedScripts[i].name + " changed since it was loaded");
         return;
      }
   GenerateTournamentFileInternal2(dmd_data.data(), dmd_size, res);

   if (FILE *f = open_file(std::filesystem::path(tablefile) += ".txt", "w"); f)
   {
      fprintf(f, "%03X", dmdSize.x);
      fprintf(f, "%03X", dmdSize.y);
      fprintf(f, "%01X", GET_PLATFORM_CPU_ENUM);
      fprintf(f, "%01X", GET_PLATFORM_BITS_ENUM);
      fprintf(f, "%01X", GET_PLATFORM_OS_ENUM);
      fprintf(f, "%01X", GET_PLATFORM_RENDERER_ENUM);
      fprintf(f, "%01X", VP_VERSION_MAJOR);
      fprintf(f, "%01X", VP_VERSION_MINOR);
      fprintf(f, "%01X", VP_VERSION_REV);
      fprintf(f, "%04X", GIT_REVISION);
      fprintf(f, "%08X", tablefileChecksum);
      fprintf(f, "%08X", vpxChecksum);
      fprintf(f, "%08X", scriptsChecksum);
      // The loaded script files, by name (see OnScriptLoaded)
      fprintf(f, "%02X", static_cast<unsigned int>(loadedScripts.size()));
      for (const PinTable::LoadedScript &script : loadedScripts)
      {
         fprintf(f, "%03X", static_cast<unsigned int>(script.name.size()));
         for (const char c : script.name)
            fprintf(f, "%02X", static_cast<unsigned int>(static_cast<uint8_t>(c)));
      }
      for (unsigned int i = 0; i < dmd_size; ++i)
         fprintf(f, "%02X", dmd_data[i]);
      fclose(f);

      liveUI->PushNotification("Tournament file saved as " + PathToUTF8(tablefile) + ".txt", 4000);
   }
   else
      liveUI->PushNotification("Cannot save Tournament file"s, 4000);
}

void GenerateImageFromTournamentFile(PinTable* table, const std::filesystem::path &txtfile)
{
   unsigned int x = 0, y = 0, dmd_size = 0, cpu = 0, bits = 0, os = 0, renderer = 0, major = 0, minor = 0, rev = 0, git_rev = 0;
   unsigned int tablefileChecksum_in = 0, vpxChecksum_in = 0, scriptsChecksum_in = 0;
   vector<uint8_t> dmd_data;
   vector<string> scriptNames;
   bool contentError = false;
   if (FILE *f = open_file(txtfile, "r"); f)
   {
      bool error = false;
      error |= fscanf_s(f, "%03X", &x) != 1;
      error |= fscanf_s(f, "%03X", &y) != 1;
      error |= fscanf_s(f, "%01X", &cpu) != 1;
      error |= fscanf_s(f, "%01X", &bits) != 1;
      error |= fscanf_s(f, "%01X", &os) != 1;
      error |= fscanf_s(f, "%01X", &renderer) != 1;
      error |= fscanf_s(f, "%01X", &major) != 1;
      error |= fscanf_s(f, "%01X", &minor) != 1;
      error |= fscanf_s(f, "%01X", &rev) != 1;
      error |= fscanf_s(f, "%04X", &git_rev) != 1;
      error |= fscanf_s(f, "%08X", &tablefileChecksum_in) != 1;
      error |= fscanf_s(f, "%08X", &vpxChecksum_in) != 1;
      error |= fscanf_s(f, "%08X", &scriptsChecksum_in) != 1;
      if (error)
      {
         fclose(f);
         ShowError("Error parsing Tournament file");
         return;
      }
      // Errors in the rest are reported after the setup and version checks: files of other versions may have another layout
      unsigned int scriptCount = 0;
      error |= fscanf_s(f, "%02X", &scriptCount) != 1;
      for (unsigned int s = 0; !error && s < scriptCount; ++s)
      {
         unsigned int length = 0;
         error |= fscanf_s(f, "%03X", &length) != 1;
         string name;
         for (unsigned int k = 0; !error && k < length; ++k)
         {
            unsigned int v;
            error |= fscanf_s(f, "%02X", &v) != 1;
            name += static_cast<char>(v);
         }
         scriptNames.push_back(std::move(name));
      }
      dmd_size = x * y + 16;
      dmd_data.resize(dmd_size);
      for (unsigned int i = 0; i < dmd_size; ++i)
      {
         unsigned int v;
         error |= fscanf_s(f, "%02X", &v) != 1;
         dmd_data[i] = v;
      }
      fclose(f);
      contentError = error;
   }
   else
   {
      ShowError("Cannot open Tournament file");
      return;
   }

   if (cpu != GET_PLATFORM_CPU_ENUM || bits != GET_PLATFORM_BITS_ENUM || os != GET_PLATFORM_OS_ENUM || renderer != GET_PLATFORM_RENDERER_ENUM)
   {
      // The encoder values come from the file, which may be corrupted
      const auto encoderName = [](const auto &names, const unsigned int index) { return index < std::size(names) ? names[index] : "unknown ("s + std::to_string(index) + ')'; };
      ShowError("Cannot decode Tournament file\nas the setup differs:\nEncoder: " + encoderName(platform_cpu, cpu) + ' ' + encoderName(platform_bits, bits) + "bits "
         + encoderName(platform_os, os) + ' ' + encoderName(platform_renderer, renderer) + "\nDecoder: " + platform_cpu[GET_PLATFORM_CPU_ENUM] + ' '
         + platform_bits[GET_PLATFORM_BITS_ENUM] + "bits " + platform_os[GET_PLATFORM_OS_ENUM] + ' ' + platform_renderer[GET_PLATFORM_RENDERER_ENUM]);
      return;
   }

   if (major != VP_VERSION_MAJOR || minor != VP_VERSION_MINOR || rev != VP_VERSION_REV || git_rev != GIT_REVISION)
   {
      ShowError("Cannot decode Tournament file\nas the VP version differs:\nEncoder: " + std::to_string(major) + '.' + std::to_string(minor) + '.' + std::to_string(rev) + " rev. "
         + std::to_string(git_rev) + "\nDecoder: " + std::to_string(VP_VERSION_MAJOR) + '.' + std::to_string(VP_VERSION_MINOR) + '.' + std::to_string(VP_VERSION_REV) + " rev. "
         + std::to_string(GIT_REVISION));
      return;
   }

   if (contentError)
   {
      ShowError("Error parsing Tournament file");
      return;
   }

   // The script files the game loaded, found as the game did (FileLocator::SearchScript, along the given table first)
   vector<std::filesystem::path> scriptFiles;
   for (const string &name : scriptNames)
   {
      const std::filesystem::path path = g_app->m_fileLocator.SearchScript(table, PathFromUTF8(name).filename());
      if (path.empty())
      {
         ShowError("Cannot decode Tournament file\nas the script " + name + " was not found");
         return;
      }
      scriptFiles.push_back(path);
   }

   unsigned int tablefileChecksum, vpxChecksum, scriptsChecksum;
   const unsigned int res = GenerateTournamentFileInternal(dmd_data.data(), dmd_size, TableFilePath(table), scriptFiles, tablefileChecksum, vpxChecksum, scriptsChecksum);
   if (res == ~0u)
   {
      return;
   }
   if (tablefileChecksum != tablefileChecksum_in)
   {
      ShowError("Cannot decode Tournament file\nas the table version differs");
      return;
   }
   if (vpxChecksum != vpxChecksum_in)
   {
      ShowError("Cannot decode Tournament file\nas VP was modified");
      return;
   }
   if (scriptsChecksum != scriptsChecksum_in)
   {
      ShowError("Cannot decode Tournament file\nas scripts version differs");
      return;
   }
   GenerateTournamentFileInternal2(dmd_data.data(), dmd_size, res);
   XXH128_canonical_t check;
   XXH128_canonicalFromHash(&check, XXH3_128bits(dmd_data.data(), dmd_size - 16));
   if (memcmp(dmd_data.data() + (dmd_size - 16), &check, 16) != 0)
   {
      ShowError("Corrupt Tournament file or non-matching table-version or modified VP used to encode");
      return;
   }

   FIBITMAP *dib = FreeImage_Allocate(x, y, 8);
   BYTE *const pdst = FreeImage_GetBits(dib);
   const unsigned int pitch_dst = FreeImage_GetPitch(dib); // Rows are 32 bit aligned
   for (unsigned int j = 0; j < y; j++)
      for (unsigned int i = 0; i < x; i++)
         pdst[i + (y - 1 - j) * pitch_dst] = dmd_data[i + j * x]; // flip y-axis for image output
#ifdef _WIN32
   if (!FreeImage_SaveU(FIF_PNG, dib, (std::filesystem::path(txtfile) += ".png").c_str(), PNG_Z_BEST_COMPRESSION))
#else
   if (!FreeImage_Save(FIF_PNG, dib, (std::filesystem::path(txtfile) += ".png").c_str(), PNG_Z_BEST_COMPRESSION))
#endif
      ShowError("Tournament file converted image could not be saved");
   FreeImage_Unload(dib);
}

};
