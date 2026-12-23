// license:GPLv3+

#pragma once

#include <cassert>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <cstdarg>
#include <cstdlib>
#include <format>

#include <thread>
#include <mutex>

#include <algorithm>
#include <ranges>

#include <string>
using std::string;
using namespace std::string_literals;
using namespace std::string_view_literals;

#include <vector>
using std::vector;

#include <sstream>

#include <memory> // needed for std::shared_ptr on Linux
#include <filesystem>
#include <fstream>

#include <unordered_dense.h>

#include <SDL3/SDL_surface.h>

// Shared logging
#include "plugins/LoggingPlugin.h"

// Shared string and path helpers
#include "plugins/PluginStrings.h"

// Scriptable API
#include "plugins/ScriptablePlugin.h"

// Controller API
#include "plugins/ControllerPlugin.h"

// VPX main API
#include "plugins/VPXPlugin.h"

namespace PUP
{

LPI_USE_CPP();
#define LOGD PUP::LPI_LOGD_CPP
#define LOGI PUP::LPI_LOGI_CPP
#define LOGW PUP::LPI_LOGW_CPP
#define LOGE PUP::LPI_LOGE_CPP

#ifdef _DEBUG
   #define NOT_IMPLEMENTED(x) { assert(false); LOGE(x); }
#else
   #define NOT_IMPLEMENTED(x) LOGE(x)
#endif

PSC_USE_ERROR();

#ifdef _MSC_VER
#define PATH_SEPARATOR_CHAR '\\'
#else
#define PATH_SEPARATOR_CHAR '/'
#endif

#if defined(__GNUC__) && (__GNUC__ < 12)
#define CONSTEXPR
#else
#define CONSTEXPR constexpr
#endif

template <typename T> constexpr T clamp(const T x, const T mn, const T mx) { assert(!(mx < mn)); const T c = x < mx ? x : mx; return c < mn ? mn : c; }
template <typename T> constexpr T lerp(const T x1, const T x2, const float alpha) { return (1.f - alpha) * x1 + alpha * x2; }
template <typename T> constexpr T saturate(const T x) { const T c = x < T { 1 } ? x : T { 1 }; return c < T { 0 } ? T { 0 } : c; }

// Media decoding provided by the VPX core (video & audio)
extern MediaAPI *mediaApi;

// Rendering provided through plugin messages
// Surfaces are uploaded as they are when their bytes are r,g,b,a (SDL_PIXELFORMAT_RGBA32) or b,g,r,a (SDL_PIXELFORMAT_BGRA32, which is
// what SDL_ttf renders and many image decoders produce), other formats are converted to RGBA32 first
inline bool IsUploadableFormat(const SDL_PixelFormat format) { return format == SDL_PIXELFORMAT_RGBA32 || format == SDL_PIXELFORMAT_BGRA32; }
inline VPXTextureFormat GetTextureFormat(const SDL_Surface* surf) { return surf->format == SDL_PIXELFORMAT_BGRA32 ? VPXTEXFMT_sBGRA8 : VPXTEXFMT_sRGBA8; }
extern VPXTexture CreateTexture(SDL_Surface* surf);
extern VPXTextureInfo* GetTextureInfo(VPXTexture texture);
extern void UpdateTexture(VPXTexture* texture, int width, int height, VPXTextureFormat format, const void *image);
extern void UpdateTexture(VPXTexture* texture, SDL_Surface* surf); // Any pitch, RGBA32 or BGRA32 (see IsUploadableFormat)
extern void UpdateTextureFromFrame(Media media, MediaFrame frame, VPXTexture *texture);
extern void DeleteTexture(VPXTexture texture);

extern void UpdateAudioStream(AudioUpdateMsg *msg);
extern void StopAudioStream(uint32_t streamId);

string trim_string(const string &str);

// The following function are duplicates from the main VPX codebase

// trims leading whitespace or similar
int string_to_int(const string &str, int defaultValue = 0);
// trims leading whitespace or similar
float string_to_float(const string &str, float defaultValue = 0.0f);
vector<string> parse_csv_line(const string &line);
string string_replace_all(const string &szStr, const string &szFrom, const string &szTo, const size_t offs = 0);
string string_replace_all(const string &szStr, const string &szFrom, const char szTo, const size_t offs = 0);
string extension_from_path(const string &path);
string normalize_path_separators(const string &szPath);
std::filesystem::path find_case_insensitive_file_path(const std::filesystem::path &searchedFile);
std::filesystem::path find_case_insensitive_directory_path(const std::filesystem::path &searchedFile);
bool StrCompareNoCase(const string &strA, const string &strB);
string lowerCase(string input);
std::filesystem::path lowerCase(std::filesystem::path input);
void SetThreadName(const string &name);

void ClipDrawImage(VPXRenderContext2D* ctx, VPXTexture texture,
   float tintR, float tintG, float tintB, float alpha,
   float texX, float texY, float texW, float texH,
   float pivotX, float pivotY, float rotation,
   const SDL_FRect& dest, const SDL_Rect& clipRect);

}
