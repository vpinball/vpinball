// license:GPLv3+

#include "core/stdafx.h"
#include "renderer/Renderer.h"

#include "math/matrix.h"
#include "math/math.h"
#include "parts/Collection.h"
#include "utils/denormals.h"

#ifdef _MSC_VER
#include "dwmapi.h"
#pragma comment(lib, "Dwmapi.lib")
#endif

#include <thread>

#ifdef __LIBVPINBALL__
#ifdef __APPLE__
#include <pthread.h>
#include <sys/qos.h>
#endif
#endif

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/threading.h>
#endif

#if !defined(DISABLE_FORCE_NVIDIA_OPTIMUS) && defined(ENABLE_DX9)
#include "nvapi/nvapi.h"
#endif

#include "RenderDevice.h"
#include "RenderCommand.h"
#include "Shader.h"
#include "ThreadPool.h"
#include "VRDevice.h"
#include "renderer/AreaTex.h"
#include "renderer/SearchTex.h"
#include "utils/color.h"
#include "miniz/miniz.h"
#include <fstream>

#if defined(ENABLE_BGFX)
#if defined(__STANDALONE__) && !defined(_MSC_VER) // wine's headers (non MSVC standalone builds) define _WIN64 on any 64 bit target
#pragma push_macro("_WIN64")
#undef _WIN64
#endif
#include <bx/platform.h>
#include <bx/string.h>
#include <bgfx/bgfx.h>
#include <bimg/bimg.h>
#if defined(__STANDALONE__) && !defined(_MSC_VER)
#pragma pop_macro("_WIN64")
#endif

#elif defined(ENABLE_OPENGL)
#include "typedefs3D.h"
#include "TextureManager.h"

#elif defined(ENABLE_DX9)
#include "parts/Material.h"
#endif

#ifdef __LIBVPINBALL__
#include "lib/src/VPinballLib.h"
#endif

// MSVC Concurrency Viewer support (requires to add the MSVC Concurrency SDK to the project)
//#define MSVC_CONCURRENCY_VIEWER
#ifdef MSVC_CONCURRENCY_VIEWER
#include <cvmarkersobj.h>
using namespace Concurrency::diagnostic;
marker_series series;
#define BEGIN_SPAN(name, label) span* name = new span(series, 1, _T(label));
#define END_SPAN(name) delete name;
#else
#define BEGIN_SPAN(name, label)
#define END_SPAN(name)
#endif

#if BX_PLATFORM_WINDOWS
#include "PresentMon/PresentMonProvider.h"
#include "PresentMon/PresentMonProvider.cpp"
#endif

// Define to 1 to get full BGFX log in debug build
#define LOG_BGFX 0



////////////////////////////////////////////////////////////////////

#if defined(ENABLE_BGFX)
void RenderDevice::tBGFXCallback::fatal(const char* _filePath, uint16_t _line, bgfx::Fatal::Enum _code, const char* _str)
{
   PLOGE << _filePath << ':' << _line << "BGFX FATAL " << _code << ": " << _str;
   if (bgfx::Fatal::DebugCheck == _code)
      bx::debugBreak();
   else
      abort();
}

void RenderDevice::tBGFXCallback::traceVargs(const char* _filePath, uint16_t _line, const char* _format, va_list _argList)
{
#if LOG_BGFX
   char temp[2048];
   char* out = temp;
   va_list argListCopy;
   va_copy(argListCopy, _argList);
   int32_t len = bx::snprintf(out, std::size(temp), "%s (%d): ", _filePath, _line);
   int32_t total = len + bx::vsnprintf(out + len, std::size(temp) - len, _format, argListCopy);
   va_end(argListCopy);
   if ((int32_t)std::size(temp) < total)
   {
      out = (char*)alloca(total + 1);
      bx::memCopy(out, temp, len);
      bx::vsnprintf(out + len, total - len, _format, _argList);
   }
   out[total] = '\0';
   bx::debugOutput(out);
   if (total > 0 && out[total - 1] == '\n')
      out[total - 1] = '\0';
   PLOGI << out;
#endif
}

void RenderDevice::tBGFXCallback::screenShot(
   const char* _filePath, uint32_t _width, uint32_t _height, uint32_t _pitch, bgfx::TextureFormat::Enum _format, const void* _data, uint32_t _size, bool _yflip)
{
   if (RenderDevice* const rd = m_rd; rd != nullptr)
      rd->OnScreenshotCaptured(_filePath, _width, _height, _pitch, _format, _data, _size, _yflip);
}

// Converts a RGB10A2 backbuffer capture to 8 bit sRGBA. The packing is the same for DXGI R10G10B10A2_UNORM and Vulkan
// A2B10G10R10_UNORM_PACK32: R in bits 0-9, G in bits 10-19, B in bits 20-29, A in bits 30-31.
// - sRGB swapchain: the data is already sRGB encoded, it is only requantized to 8 bits
// - HDR10 swapchain: PQ (SMPTE ST.2084) BT.2020 is decoded to linear, converted to Rec.709, scaled so that the display SDR white
//   level maps to 1.0, then sRGB encoded. Highlights above the SDR white level are clipped as a 8 bit sRGB file can not store them.
static void ConvertRGB10A2ToSRGBA8(uint8_t* const dst, const uint8_t* const src, const uint32_t width, const uint32_t height, const uint32_t pitch, const bool pq, const float sdrWhiteNits)
{
   // PQ EOTF lookup for the 1024 possible code values, output normalized so that 1.0 is SDR white
   std::array<float, 1024> pqToLinear;
   if (pq)
   {
      constexpr double m1 = (2610. / 4096.) / 4.;
      constexpr double m2 = (2523. / 4096.) * 128.;
      constexpr double c1 = 3424. / 4096.;
      constexpr double c2 = (2413. / 4096.) * 32.;
      constexpr double c3 = (2392. / 4096.) * 32.;
      const double nitsScale = 10000. / static_cast<double>(max(sdrWhiteNits, 1.f));
      for (int i = 0; i < 1024; i++)
      {
         const double ep = pow(static_cast<double>(i) / 1023., 1. / m2);
         const double y = pow(max(ep - c1, 0.) / (c2 - c3 * ep), 1. / m1); // Linear, 1.0 is 10000 nits
         pqToLinear[i] = static_cast<float>(y * nitsScale);
      }
   }
   for (uint32_t y = 0; y < height; y++)
   {
      const uint32_t* const srcRow = reinterpret_cast<const uint32_t*>(src + static_cast<size_t>(y) * pitch);
      uint8_t* dstPixel = dst + static_cast<size_t>(y) * width * 4;
      for (uint32_t x = 0; x < width; x++, dstPixel += 4)
      {
         const uint32_t v = srcRow[x];
         const uint32_t r10 = v & 0x3FFu, g10 = (v >> 10) & 0x3FFu, b10 = (v >> 20) & 0x3FFu;
         if (pq)
         {
            const float r2020 = pqToLinear[r10], g2020 = pqToLinear[g10], b2020 = pqToLinear[b10];
            // Linear BT.2020 to linear Rec.709 (inverse of the matrix used in fs_pp_tonemap.sc), negative values are out of Rec.709 gamut and clipped
            const float r = 1.6605f * r2020 - 0.5876f * g2020 - 0.0728f * b2020;
            const float g = -0.1246f * r2020 + 1.1329f * g2020 - 0.0083f * b2020;
            const float b = -0.0182f * r2020 - 0.1006f * g2020 + 1.1187f * b2020;
            dstPixel[0] = static_cast<uint8_t>(clamp(sRGB(clamp(r, 0.f, 1.f)) * 255.f + 0.5f, 0.f, 255.f));
            dstPixel[1] = static_cast<uint8_t>(clamp(sRGB(clamp(g, 0.f, 1.f)) * 255.f + 0.5f, 0.f, 255.f));
            dstPixel[2] = static_cast<uint8_t>(clamp(sRGB(clamp(b, 0.f, 1.f)) * 255.f + 0.5f, 0.f, 255.f));
         }
         else
         {
            dstPixel[0] = static_cast<uint8_t>((r10 * 255u + 511u) / 1023u);
            dstPixel[1] = static_cast<uint8_t>((g10 * 255u + 511u) / 1023u);
            dstPixel[2] = static_cast<uint8_t>((b10 * 255u + 511u) / 1023u);
         }
         dstPixel[3] = 255;
      }
   }
}

// Converts a scRGB RGBA16F backbuffer capture (linear Rec.709, 1.0 is 80 nits) to 8 bit sRGBA: scaled so that the display SDR white level
// maps to 1.0, then sRGB encoded. Highlights above the SDR white level, and colors outside of the Rec.709 gamut (negative values), are clipped
static void ConvertScRGBToSRGBA8(uint8_t* const dst, const uint8_t* const src, const uint32_t width, const uint32_t height, const uint32_t pitch, const float sdrWhiteNits)
{
   const float scale = 80.f / max(sdrWhiteNits, 1.f);
   for (uint32_t y = 0; y < height; y++)
   {
      const uint16_t* const __restrict srcRow = reinterpret_cast<const uint16_t*>(src + static_cast<size_t>(y) * pitch);
      uint8_t* __restrict dstPixel = dst + static_cast<size_t>(y) * width * 4;
      for (uint32_t x = 0; x < width; x++, dstPixel += 4)
      {
         for (int c = 0; c < 3; c++)
         {
            const float v = half2float(srcRow[x * 4 + c]) * scale;
            dstPixel[c] = static_cast<uint8_t>(clamp(sRGB(clamp(v, 0.f, 1.f)) * 255.f + 0.5f, 0.f, 255.f));
         }
         dstPixel[3] = 255;
      }
   }
}

// Encodes linear Rec.709 values (1.0 is 10000 nits) to 16 bit HDR10 (PQ BT.2020) samples, with the same steps as LinearSRGBToPQBT2020 (common.sh)
static void LinearRec709ToPQ16(const float r, const float g, const float b, uint16_t* const out)
{
   constexpr float m1 = (float)((2610. / 4096.) / 4.);
   constexpr float m2 = (float)((2523. / 4096.) * 128.);
   constexpr float c1 = (float)( 3424. / 4096.);
   constexpr float c2 = (float)((2413. / 4096.) * 32.);
   constexpr float c3 = (float)((2392. / 4096.) * 32.);
   const float rgb2020[3] = { //
      0.6274f * r + 0.3293f * g + 0.0433f * b, //
      0.0691f * r + 0.9195f * g + 0.0113f * b, //
      0.0164f * r + 0.0880f * g + 0.8956f * b };
   for (int c = 0; c < 3; c++)
   {
      const float cp = powf(clamp(rgb2020[c], 0.f, 1.f), m1);
      const float pq = powf((c1 + c2 * cp) / (1.f + c3 * cp), m2);
      out[c] = static_cast<uint16_t>(clamp(pq * 65535.f + 0.5f, 0.f, 65535.f));
   }
}

// Saves a HDR capture as a lossless 16 bit RGB PNG, tagged as HDR10 by a cICP chunk (PNG Third Edition: colour primaries
// 9 = BT.2020, transfer function 16 = SMPTE ST.2084 PQ, matrix 0 = RGB, full range). readRow fills the 16 bit PQ BT.2020 RGB
// samples of a row (width * 3 values, top to bottom), and a sBIT chunk records the significant bits of these samples.
// Viewers that do not support cICP display the PQ values as if they were sRGB, which looks washed out.
static bool SaveHDR10PNG(const std::filesystem::path& filepath, const uint32_t width, const uint32_t height, const uint8_t significantBits, const std::function<void(uint32_t y, uint16_t* rgb)>& readRow)
{
   // Raw scanlines: filter type byte (0 = none) followed by 16 bit big endian RGB samples
   const size_t rowSize = 1 + static_cast<size_t>(width) * 6;
   vector<uint8_t> raw(rowSize * height);
   vector<uint16_t> row(static_cast<size_t>(width) * 3);
   for (uint32_t y = 0; y < height; y++)
   {
      readRow(y, row.data());
      uint8_t* dst = raw.data() + static_cast<size_t>(y) * rowSize;
      *dst++ = 0;
      for (const uint16_t c16 : row)
      {
         *dst++ = static_cast<uint8_t>(c16 >> 8);
         *dst++ = static_cast<uint8_t>(c16 & 0xFFu);
      }
   }

   mz_ulong compressedSize = mz_compressBound(static_cast<mz_ulong>(raw.size()));
   vector<uint8_t> compressed(compressedSize);
   if (mz_compress2(compressed.data(), &compressedSize, raw.data(), static_cast<mz_ulong>(raw.size()), MZ_DEFAULT_COMPRESSION) != MZ_OK)
      return false;

   vector<uint8_t> png;
   png.reserve(compressedSize + 128);
   static constexpr uint8_t signature[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
   png.insert(png.end(), std::begin(signature), std::end(signature));
   const auto appendU32 = [&png](const uint32_t v)
   {
      png.push_back(static_cast<uint8_t>(v >> 24));
      png.push_back(static_cast<uint8_t>(v >> 16));
      png.push_back(static_cast<uint8_t>(v >> 8));
      png.push_back(static_cast<uint8_t>(v));
   };
   const auto appendChunk = [&png, &appendU32](const char (&type)[5], const uint8_t* const data, const size_t size)
   {
      appendU32(static_cast<uint32_t>(size));
      const size_t typePos = png.size();
      png.insert(png.end(), type, type + 4);
      if (size > 0)
         png.insert(png.end(), data, data + size);
      appendU32(static_cast<uint32_t>(mz_crc32(MZ_CRC32_INIT, png.data() + typePos, 4 + size))); // CRC covers the chunk type and data
   };
   const uint8_t ihdr[13] = {
      static_cast<uint8_t>(width >> 24), static_cast<uint8_t>(width >> 16), static_cast<uint8_t>(width >> 8), static_cast<uint8_t>(width), //
      static_cast<uint8_t>(height >> 24), static_cast<uint8_t>(height >> 16), static_cast<uint8_t>(height >> 8), static_cast<uint8_t>(height), //
      16, // Bit depth
      2, // Color type: RGB
      0, 0, 0 // Compression, filter and interlace methods
   };
   appendChunk("IHDR", ihdr, sizeof(ihdr));
   const uint8_t cicp[4] = { 9, 16, 0, 1 }; // BT.2020 primaries, SMPTE ST.2084 (PQ) transfer, RGB (identity matrix), full range
   appendChunk("cICP", cicp, sizeof(cicp));
   const uint8_t sbit[3] = { significantBits, significantBits, significantBits }; // Significant bits per channel
   appendChunk("sBIT", sbit, sizeof(sbit));
   appendChunk("IDAT", compressed.data(), compressedSize);
   appendChunk("IEND", nullptr, 0);

   bool success = false;
   try
   {
      if (filepath.has_parent_path())
         std::filesystem::create_directories(filepath.parent_path());
      if (std::ofstream file(filepath, std::ios::binary | std::ios::trunc); file)
      {
         file.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
         success = file.good();
      }
   }
   catch (const std::filesystem::filesystem_error& e)
   {
      PLOGE << "Failed to save file " << PathToUTF8(filepath) << ": " << e.what();
   }
   if (!success)
   {
      std::error_code ec;
      std::filesystem::remove(filepath, ec);
   }
   return success;
}

bool RenderDevice::ProcessScreenshotJob(const ScreenshotProcessJob& job) const
{
   const uint32_t _width = job.width;
   const uint32_t _height = job.height;
   const uint32_t _pitch = job.pitch;
   const bgfx::TextureFormat::Enum _format = job.format;
   const void* const _data = job.data != nullptr ? job.data->data() : nullptr;
   const bool _yflip = job.yflip;
   const std::filesystem::path path = job.filename;
   if (_data == nullptr)
      return false;
   bool success = false;
   bool hdrSaved = false; // Set when the capture was already written to disk as HDR, bypassing the 8 bit texture
   if (auto tex = BaseTexture::Create(_width, _height, BaseTexture::SRGBA); tex)
   {
      switch (_format)
      {
      case bgfx::TextureFormat::RGBA8:
         if (_pitch == _width * 4)
            memcpy(tex->data(), _data, static_cast<size_t>(_height) * _pitch);
         else
         {
            for (unsigned int i = 0; i < _height; i++)
               bx::memCopy(static_cast<uint8_t*>(tex->data()) + i * (_width * 4), static_cast<const uint8_t*>(_data) + i * _pitch, _width * 4);
         }
         success = true;
         break;

      case bgfx::TextureFormat::BGRA8:
         if (_pitch == _width * 4)
            copy_bgra_rgba<false>(static_cast<uint32_t*>(tex->data()), static_cast<const uint32_t*>(_data), (size_t)_width * _height);
         else
         {
            for (unsigned int i = 0; i < _height; i++)
            {
               const uint32_t* src = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(_data) + i * _pitch);
               uint32_t* dst = static_cast<uint32_t*>(tex->data()) + i * _width;
               copy_bgra_rgba<false>(dst, src, _width);
            }
         }
         success = true;
         break;

      case bgfx::TextureFormat::RGB10A2:
      {
         // HDR10 swapchains saved as PNG are exported as HDR (see SaveHDR10PNG), other file formats get a SDR conversion. RGB10A2 can also
         // be a 10 bit sRGB swapchain (ancillary window sharing the playfield HDR display, see AddWindow), always saved as SDR.
         const bool pq = job.colorSpace == VPX::BackBufferColorSpace::HDR10_PQ;
         if (pq && lowerCase(PathToUTF8(path.extension())) == ".png")
         {
            const uint8_t* const src = static_cast<const uint8_t*>(_data);
            success = SaveHDR10PNG(path, _width, _height, 10,
               [src, _height, _pitch, _yflip, _width](uint32_t y, uint16_t* __restrict rgb)
               {
                  const uint32_t* const __restrict srcRow = reinterpret_cast<const uint32_t*>(src + static_cast<size_t>(_yflip ? _height - 1 - y : y) * _pitch);
                  for (uint32_t x = 0; x < _width; x++)
                  {
                     const uint32_t v = srcRow[x]; // R in bits 0-9, G in bits 10-19, B in bits 20-29 (see ConvertRGB10A2ToSRGBA8)
                     for (int c = 0; c < 3; c++)
                     {
                        const uint32_t c10 = (v >> (10 * c)) & 0x3FFu;
                        *rgb++ = static_cast<uint16_t>((c10 << 6) | (c10 >> 4)); // The 10 bit PQ values are stored unchanged, exactly widened to 16 bits (0 -> 0, 1023 -> 65535)
                     }
                  }
               });
            if (!success)
            {
               PLOGE << "Failed to save HDR screenshot " << PathToUTF8(path);
            }
            hdrSaved = true;
            break;
         }
         if (pq)
         {
            PLOGI << "Screenshot " << PathToUTF8(path) << " is converted to SDR as its file format can not store HDR10 (use .png for a HDR export)";
         }
         const float sdrWhiteNits = job.sdrWhiteNits;
         ConvertRGB10A2ToSRGBA8(static_cast<uint8_t*>(tex->data()), static_cast<const uint8_t*>(_data), _width, _height, _pitch, pq, sdrWhiteNits);
         success = true;
         break;
      }

      case bgfx::TextureFormat::RGBA16F:
      {
         // Floating point swapchains are only created for scRGB output (linear Rec.709, 1.0 is 80 nits). Saved as PNG, exported as HDR10
         // (see SaveHDR10PNG), other file formats get a SDR conversion (highlights above the display SDR white level are clipped)
         if (job.colorSpace == VPX::BackBufferColorSpace::SCRGB && lowerCase(PathToUTF8(path.extension())) == ".png")
         {
            const uint8_t* const src = static_cast<const uint8_t*>(_data);
            success = SaveHDR10PNG(path, _width, _height, 16,
               [src, _height, _pitch, _yflip, _width](uint32_t y, uint16_t* __restrict rgb)
               {
                  const uint16_t* const __restrict srcRow = reinterpret_cast<const uint16_t*>(src + static_cast<size_t>(_yflip ? _height - 1 - y : y) * _pitch);
                  constexpr float scRGBToPQ = 80.f / 10000.f; // scRGB 1.0 is 80 nits, PQ 1.0 is 10000 nits
                  for (uint32_t x = 0; x < _width; x++, rgb += 3)
                     LinearRec709ToPQ16(half2float(srcRow[x * 4 + 0]) * scRGBToPQ, half2float(srcRow[x * 4 + 1]) * scRGBToPQ, half2float(srcRow[x * 4 + 2]) * scRGBToPQ, rgb);
               });
            if (!success)
            {
               PLOGE << "Failed to save HDR screenshot " << PathToUTF8(path);
            }
            hdrSaved = true;
            break;
         }
         if (job.colorSpace == VPX::BackBufferColorSpace::SCRGB)
         {
            PLOGI << "Screenshot " << PathToUTF8(path) << " is converted to SDR as its file format can not store HDR (use .png for a HDR export)";
         }
         ConvertScRGBToSRGBA8(static_cast<uint8_t*>(tex->data()), static_cast<const uint8_t*>(_data), _width, _height, _pitch, job.sdrWhiteNits);
         success = true;
         break;
      }

      case bgfx::TextureFormat::RGB8: // Unsupported yet
      default: // Other formats are not supported either
         break;
      }

      if (success && !hdrSaved)
      {
         if (_yflip)
            tex->FlipY();
         success = tex->Save(path);
      }
   }
   return success;
}

void RenderDevice::QueueScreenshotProcessing(ScreenshotProcessJob&& job)
{
   auto jobPtr = std::make_shared<ScreenshotProcessJob>(std::move(job));
   {
      std::lock_guard lock(m_screenshotMutex);
      for (ScreenshotBatch& batch : m_screenshotBatches)
         if (batch.id == jobPtr->batchId)
         {
            batch.jobsPending++;
            break;
         }
   }
   m_screenshotProcessPool->enqueue_block(
      [this, jobPtr]()
      {
         const bool success = ProcessScreenshotJob(*jobPtr);
         std::lock_guard lock(m_screenshotCompletionMutex);
         m_screenshotProcessCompletions.push_back({ jobPtr->filename, jobPtr->batchId, success });
      });
}

void RenderDevice::ProcessScreenshotCompletions()
{
   const std::lock_guard handoffLock(m_screenshotHandoffMutex);
   vector<ScreenshotProcessResult> completions;
   {
      std::lock_guard lock(m_screenshotCompletionMutex);
      completions.swap(m_screenshotProcessCompletions);
   }
   for (const ScreenshotProcessResult& result : completions)
   {
      std::function<void(bool)> callback;
      bool fireCallback = false;
      bool callbackSuccess = false;
      {
         std::lock_guard lock(m_screenshotMutex);
         for (auto it = m_screenshotBatches.begin(); it != m_screenshotBatches.end(); ++it)
            if (it->id == result.batchId)
            {
               it->jobsPending--;
               it->success &= result.success;
               if (it->outputsPending == 0 && it->jobsPending == 0)
               {
                  fireCallback = true;
                  callbackSuccess = it->success;
                  callback = it->callback;
                  m_screenshotBatches.erase(it);
               }
               break;
            }
      }
      if (fireCallback)
         callback(callbackSuccess);
   }
}

void RenderDevice::OnScreenshotCaptured(
   const char* _filePath, uint32_t _width, uint32_t _height, uint32_t _pitch, bgfx::TextureFormat::Enum _format, const void* _data, uint32_t _size, bool _yflip)
{
   // Copy pixels synchronously because BGFX window captures only lend them for the callback,
   // then process conversion, encoding and disk I/O on the worker pool.
   const std::lock_guard handoffLock(m_screenshotHandoffMutex);
   ScreenshotProcessJob job;
   {
      std::lock_guard lock(m_screenshotMutex);
      const std::filesystem::path path = PathFromUTF8(_filePath);
      int index = -1;
      for (int i = 0; i < (int)m_screenshotFilename.size(); i++)
         if (m_screenshotFilename[i] == path)
         {
            index = i;
            break;
         }
      if (index < 0)
         return;
      const uint32_t batchId = m_screenshotBatchId[index];
      for (ScreenshotBatch& batch : m_screenshotBatches)
         if (batch.id == batchId)
         {
            batch.outputsPending--;
            break;
         }
      m_screenshotFilename.erase(m_screenshotFilename.begin() + index);
      const VPX::Window* const capturedWnd = index < (int)m_screenshotWindow.size() ? m_screenshotWindow[index] : nullptr;
      if (index < (int)m_screenshotWindow.size())
         m_screenshotWindow.erase(m_screenshotWindow.begin() + index);
      if (index < (int)m_screenshotRenderTarget.size())
         m_screenshotRenderTarget.erase(m_screenshotRenderTarget.begin() + index);
      if (index < (int)m_screenshotTargetReadback.size())
         m_screenshotTargetReadback.erase(m_screenshotTargetReadback.begin() + index);
      if (index < (int)m_screenshotBatchId.size())
         m_screenshotBatchId.erase(m_screenshotBatchId.begin() + index);
      if (index < (int)m_screenshotFrameDelay.size())
         m_screenshotFrameDelay.erase(m_screenshotFrameDelay.begin() + index);

      job.filename = path;
      job.batchId = batchId;
      job.width = _width;
      job.height = _height;
      job.pitch = _pitch;
      job.format = _format;
      job.yflip = _yflip;
      job.colorSpace = capturedWnd != nullptr ? capturedWnd->GetBackBufferColorSpace() : VPX::BackBufferColorSpace::SRGB;
      job.sdrWhiteNits = capturedWnd != nullptr ? capturedWnd->GetSDRWhitePoint() * 80.f : 80.f;
      auto pixels = std::make_shared<vector<uint8_t>>();
      if (_data != nullptr && _size != 0)
      {
         const uint8_t* const bytes = static_cast<const uint8_t*>(_data);
         pixels->assign(bytes, bytes + _size);
      }
      job.data = std::move(pixels);
   }
   QueueScreenshotProcessing(std::move(job));
}

// The functions below check backend capabilities, evaluated by BGFX once at init for the main window surface. They are not a display
// state: the display must also be in HDR mode (see allowHDRColorSpace in RenderThread).
static bool IsBackBufferFormatSupported(bgfx::TextureFormat::Enum format)
{
   return (bgfx::getCaps()->formats[format] & BGFX_CAPS_FORMAT_TEXTURE_BACKBUFFER) != 0;
}

// Whether the backend can present a RGB10A2 swapchain in the HDR10 (PQ BT.2020) colorspace. BGFX_CAPS_HDR10 alone is not enough:
// under Vulkan, it is also set when the surface only lists RGBA16F in scRGB, and HDR10 would then silently fall back to sRGB.
// Caps::colorSpace[Bt2100Pq] requires the surface to list the PQ colorspace (with any format). DX11/DX12 and Metal set both together.
static bool IsHDR10OutputSupported()
{
   const bgfx::Caps* const caps = bgfx::getCaps();
   return (caps->supported & BGFX_CAPS_HDR10) != 0 && caps->colorSpace[bgfx::ColorSpace::Bt2100Pq] && IsBackBufferFormatSupported(bgfx::TextureFormat::RGB10A2);
}

// Whether the backend can present a RGBA16F swapchain in the scRGB (linear Rec.709, 1.0 is 80 nits) colorspace. DX11/DX12: same condition
// as HDR10 (a display in HDR mode at init). Metal: macOS displays with EDR headroom, where 1.0 is the SDR white (BGFX checks the main
// screen, not the one of the window, so a window on another screen may get the wrong capability). Vulkan: the surface must
// list VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT (with any format, see the Vulkan note in RenderThread). OpenGL: never.
static bool IsScRGBOutputSupported()
{
   return bgfx::getCaps()->colorSpace[bgfx::ColorSpace::ScRgb] && IsBackBufferFormatSupported(bgfx::TextureFormat::RGBA16F);
}

// Backbuffer format for HDR output (RGB10A2 for HDR10, RGBA16F for scRGB) following Player.HDROutputColorSpace (RenderDevice::m_hdrOutputMode)
// and the backend support, or Count if HDR output is not supported.
static bgfx::TextureFormat::Enum SelectHDRBackBufferFormat(const int hdrOutputMode)
{
   const bgfx::TextureFormat::Enum hdr10 = IsHDR10OutputSupported() ? bgfx::TextureFormat::RGB10A2 : bgfx::TextureFormat::Count;
   const bgfx::TextureFormat::Enum scRGB = IsScRGBOutputSupported() ? bgfx::TextureFormat::RGBA16F : bgfx::TextureFormat::Count;
   if (hdrOutputMode == 1) // scRGB first, HDR10 as fallback
      return scRGB != bgfx::TextureFormat::Count ? scRGB : hdr10;
   return hdr10 != bgfx::TextureFormat::Count ? hdr10 : scRGB; // HDR10 first, scRGB as fallback (default)
}

// Colorspace to request for a swapchain: HDR10 (PQ BT.2020) or scRGB if format is the requested HDR format (hdrFormat, see SelectHDRBackBufferFormat),
// otherwise sRGB if explicitSRGB is set (Player.ColorManagedSDR), or the platform default (bgfx::ColorSpace::Count: sRGB under DX11/DX12/Vulkan/
// OpenGL, the display colorspace without color management under Metal).
static bgfx::ColorSpace::Enum SelectBackBufferColorSpace(bgfx::TextureFormat::Enum format, bgfx::TextureFormat::Enum hdrFormat, bool explicitSRGB)
{
   if (hdrFormat != bgfx::TextureFormat::Count && format == hdrFormat)
      return format == bgfx::TextureFormat::RGBA16F ? bgfx::ColorSpace::ScRgb : bgfx::ColorSpace::Bt2100Pq;
   return explicitSRGB ? bgfx::ColorSpace::Srgb : bgfx::ColorSpace::Count;
}

static const char* ColorSpaceName(bgfx::ColorSpace::Enum colorSpace)
{
   switch (colorSpace)
   {
   case bgfx::ColorSpace::Srgb: return "sRGB";
   case bgfx::ColorSpace::DisplayP3: return "Display P3";
   case bgfx::ColorSpace::ScRgb: return "scRGB";
   case bgfx::ColorSpace::Bt2100Pq: return "HDR10";
   case bgfx::ColorSpace::Bt2100Hlg: return "HLG";
   default: return "default colorspace";
   }
}

static VPX::BackBufferColorSpace ToVPXColorSpace(bgfx::ColorSpace::Enum colorSpace)
{
   switch (colorSpace)
   {
   case bgfx::ColorSpace::Bt2100Pq: return VPX::BackBufferColorSpace::HDR10_PQ;
   case bgfx::ColorSpace::ScRgb: return VPX::BackBufferColorSpace::SCRGB;
   default: return VPX::BackBufferColorSpace::SRGB;
   }
}

bgfx::TextureFormat::Enum RenderDevice::SelectBackBufferFormat(const VPX::Window* wnd, bgfx::TextureFormat::Enum defaultFormat, bgfx::TextureFormat::Enum hdrFormat) const
{
   // If we already have a backbuffer on this display, use the same format (it seems to cause issues on Linux otherwise, and the selection process should lead to the same result anyway)
   // Except a RGBA16F one, only created for scRGB output (and composited as scRGB by DXGI whatever the requested colorspace): only reused for scRGB
   SDL_DisplayID displayId = SDL_GetDisplayForWindow(wnd->GetCore());
   for (const VPX::Window* existingWnd : m_outputWnd)
   {
      if (existingWnd == nullptr || existingWnd == wnd || existingWnd->GetBackBuffer() == nullptr)
         continue;
      if (SDL_DisplayID existingDisplayId = SDL_GetDisplayForWindow(existingWnd->GetCore()); existingDisplayId == displayId)
      {
         const bgfx::TextureFormat::Enum existingFormat = existingWnd->GetBackBuffer()->GetCoreColorFormat();
         if (existingFormat == bgfx::TextureFormat::RGBA16F && hdrFormat != bgfx::TextureFormat::RGBA16F)
            continue;
         return existingFormat;
      }
   }

   // Use the display format as a default if no default is provided
   if (defaultFormat == bgfx::TextureFormat::Count)
   {
      const SDL_DisplayMode* displayMode = displayId == 0 ? nullptr : SDL_GetDesktopDisplayMode(displayId);
      if (displayMode)
      {
         switch (displayMode->format)
         {
         case SDL_PIXELFORMAT_RGB24: defaultFormat = bgfx::TextureFormat::RGB8; break;
         case SDL_PIXELFORMAT_BGR24: defaultFormat = bgfx::TextureFormat::RGB8; break;
         case SDL_PIXELFORMAT_XRGB8888: defaultFormat = bgfx::TextureFormat::RGBA8; break;
         case SDL_PIXELFORMAT_RGBX8888: defaultFormat = bgfx::TextureFormat::RGBA8; break;
         case SDL_PIXELFORMAT_XBGR8888: defaultFormat = bgfx::TextureFormat::BGRA8; break;
         case SDL_PIXELFORMAT_BGRX8888: defaultFormat = bgfx::TextureFormat::BGRA8; break;
         case SDL_PIXELFORMAT_ARGB8888: defaultFormat = bgfx::TextureFormat::RGBA8; break;
         case SDL_PIXELFORMAT_RGBA8888: defaultFormat = bgfx::TextureFormat::RGBA8; break;
         case SDL_PIXELFORMAT_ABGR8888: defaultFormat = bgfx::TextureFormat::BGRA8; break;
         case SDL_PIXELFORMAT_BGRA8888: defaultFormat = bgfx::TextureFormat::BGRA8; break;
         case SDL_PIXELFORMAT_RGB565: defaultFormat = bgfx::TextureFormat::R5G6B5; break;
         case SDL_PIXELFORMAT_BGR565: defaultFormat = bgfx::TextureFormat::B5G6R5; break;
         case SDL_PIXELFORMAT_ABGR1555: defaultFormat = bgfx::TextureFormat::BGR5A1; break;
         case SDL_PIXELFORMAT_BGRA5551: defaultFormat = bgfx::TextureFormat::BGR5A1; break;
         case SDL_PIXELFORMAT_ARGB1555: defaultFormat = bgfx::TextureFormat::RGB5A1; break;
         case SDL_PIXELFORMAT_RGBA5551: defaultFormat = bgfx::TextureFormat::RGB5A1; break;
         case SDL_PIXELFORMAT_XRGB2101010: defaultFormat = hdrFormat != bgfx::TextureFormat::Count ? hdrFormat : bgfx::TextureFormat::RGBA8; break;
         case SDL_PIXELFORMAT_ARGB2101010: defaultFormat = hdrFormat != bgfx::TextureFormat::Count ? hdrFormat : bgfx::TextureFormat::RGBA8; break;
         case SDL_PIXELFORMAT_XBGR2101010: defaultFormat = hdrFormat != bgfx::TextureFormat::Count ? hdrFormat : bgfx::TextureFormat::BGRA8; break;
         case SDL_PIXELFORMAT_ABGR2101010: defaultFormat = hdrFormat != bgfx::TextureFormat::Count ? hdrFormat : bgfx::TextureFormat::BGRA8; break;
         default:
            PLOGE << "Unsupported SDL pixel format encountered: " << SDL_GetPixelFormatName(displayMode->format);
            defaultFormat = bgfx::TextureFormat::RGBA8;
            break;
         }
      }
      else
      {
         PLOGE << "SDL failed to gather the screen back buffer format, defaulting to RGBA8 for " << SDL_GetWindowTitle(wnd->GetCore());
         defaultFormat = bgfx::TextureFormat::RGBA8;
      }
   }

   // Search and select in the list of texture format that can be used as a backbuffer target
   bgfx::TextureFormat::Enum selectedFormat = bgfx::TextureFormat::RGBA8;
   int colorSelect = INT_MIN;
   for (int i = 0; i < bgfx::TextureFormat::Count; i++)
   {
      if ((bgfx::getCaps()->formats[i] & BGFX_CAPS_FORMAT_TEXTURE_BACKBUFFER) != 0)
      {
         auto fmt = bimg::TextureFormat::Enum(i);
         if (bimg::isColor(fmt))
         {
            int heuristic = 0;
            // Search for a standard default 24 or 32 bit format (BGRA8 / RGBA8)
            heuristic += bimg::getBitsPerPixel(fmt) == 24 ? 10 : 0;
            heuristic += bimg::getBitsPerPixel(fmt) == 32 ? 100 : 0;
            heuristic += bgfx::TextureFormat::Enum(fmt) == defaultFormat ? 200: 0; // To avoid switching uselessly, and to favor display format
            heuristic += bimg::isCompressed(fmt) ? -1000 : 0;
            heuristic += bimg::isFloat(fmt) ? -1000 : 0;
#if defined(__ANDROID__)
            // Temporary: prefer RGBA8 over BGRA8 as some Android drivers reject BGRA8 Vulkan swapchains,
            // until the swapchain format is negotiated against vkGetPhysicalDeviceSurfaceFormatsKHR in bgfx
            heuristic += fmt == bimg::TextureFormat::RGBA8 ? 1 : 0;
#endif
            // The HDR format needs a display in HDR mode, and the backend to support its colorspace (see SelectHDRBackBufferFormat)
            if (hdrFormat != bgfx::TextureFormat::Count)
               heuristic += bgfx::TextureFormat::Enum(fmt) == hdrFormat ? 50000 : 0;
            if (heuristic > colorSelect)
            {
               colorSelect = heuristic;
               selectedFormat = bgfx::TextureFormat::Enum(fmt);
            }
         }
      }
   }

   if (colorSelect == INT_MIN)
   {
      // Linux/Vulkan does not report backbuffer caps in headless mode, Still BGRA8 seems to be supported everywhere, so this is not fully clean but ok
      PLOGE << "Driver did not report any supported backbuffer format for " << SDL_GetWindowTitle(wnd->GetCore()) << ". Defaulting to BGRA8";
      selectedFormat = bgfx::TextureFormat::BGRA8;
   }

   return selectedFormat;
}

colorFormat RenderDevice::BGFXtoVPXTextureFormat(bgfx::TextureFormat::Enum format)
{
   colorFormat vpxFormat;
   switch (format)
   {
   case bgfx::TextureFormat::R16F: vpxFormat = colorFormat::RED16F; break;
   case bgfx::TextureFormat::RG16F: vpxFormat = colorFormat::RG16F; break;
   case bgfx::TextureFormat::RGBA16F: vpxFormat = colorFormat::RGB16F; break;
   case bgfx::TextureFormat::RGBA32F: vpxFormat = colorFormat::RGB32F; break;
   case bgfx::TextureFormat::RGB5A1: vpxFormat = colorFormat::RGB5; break;
   case bgfx::TextureFormat::RGB8: vpxFormat = colorFormat::RGB8; break;
   case bgfx::TextureFormat::RGBA8: vpxFormat = colorFormat::RGBA8; break;
   case bgfx::TextureFormat::BGRA8: vpxFormat = colorFormat::RGBA8; break; // FIXME incorrect format in VPX (should not have any effect but still...)
   case bgfx::TextureFormat::RGB10A2: vpxFormat = colorFormat::RGB10; break;
   case bgfx::TextureFormat::R8: vpxFormat = colorFormat::GREY8; break;
   default:
      PLOGE << "Unsupported format requested: " << bimg::getName(bimg::TextureFormat::Enum(format)) << " replacing by RGBA8";
      vpxFormat = colorFormat::RGBA8;
      break;
   }
   return vpxFormat;
}


static const string& bgfxRendererName(const bgfx::RendererType::Enum type);

#ifdef __EMSCRIPTEN__
// A canvas can only be transferred once to a worker, so a single thread owns it for the whole application
// lifetime and runs the render loop of each render device, idling between them to serve proxied canvas calls
class CanvasRenderHost final
{
public:
   static CanvasRenderHost& Get()
   {
      static CanvasRenderHost host;
      return host;
   }

   bool IsCurrentThread() const { return std::this_thread::get_id() == m_threadId; }

   void Run(std::function<void()>&& job)
   {
      m_job = std::move(job);
      m_jobPending.release();
   }

   void Wait() { m_jobDone.acquire(); }

private:
   CanvasRenderHost()
   {
      pthread_attr_t attr;
      pthread_attr_init(&attr);
      emscripten_pthread_attr_settransferredcanvases(&attr, "#canvas");
      pthread_t thread;
      pthread_create(&thread, &attr, &Main, this);
      pthread_attr_destroy(&attr);
   }

   static void* Main(void* arg)
   {
      CanvasRenderHost* host = static_cast<CanvasRenderHost*>(arg);
      host->m_threadId = std::this_thread::get_id();
      while (true)
      {
         while (!host->m_jobPending.try_acquire())
            emscripten_sleep(10);
         host->m_job();
         host->m_job = nullptr;
         host->m_jobDone.release();
      }
      return nullptr;
   }

   std::thread::id m_threadId;
   std::function<void()> m_job;
   std::binary_semaphore m_jobPending { 0 };
   std::binary_semaphore m_jobDone { 0 };
};
using RenderThreadHost = CanvasRenderHost;
#else
// A single thread runs the render loop of each render device for the whole application lifetime, idling between
// them. This allows to keep BGFX initialized from one render device to the next (see RenderThread)
class RenderThreadHost final
{
public:
   static RenderThreadHost& Get()
   {
      static RenderThreadHost host;
      return host;
   }

   bool IsCurrentThread() const { return std::this_thread::get_id() == m_threadId; }

   void Run(std::function<void()>&& job)
   {
      m_job = std::move(job);
      m_jobPending.release();
   }

   void Wait() { m_jobDone.acquire(); }

private:
   RenderThreadHost()
   {
      std::thread thread(
         [this]()
         {
            while (true)
            {
               m_jobPending.acquire();
               m_job();
               m_job = nullptr;
               m_jobDone.release();
            }
         });
      m_threadId = thread.get_id();
      thread.detach();
   }

   std::thread::id m_threadId;
   std::function<void()> m_job;
   std::binary_semaphore m_jobPending { 0 };
   std::binary_semaphore m_jobDone { 0 };
};
#endif

RenderDevice::tBGFXCallback RenderDevice::s_bgfxCallback;

// State of the BGFX context kept alive between render devices (only accessed from the render thread)
static bool s_bgfxAlive = false;
static bgfx::RendererType::Enum s_bgfxRequestedType = bgfx::RendererType::Count;
static void* s_bgfxNativeWindow = nullptr;
static void* s_bgfxNativeDisplay = nullptr;

void RenderDevice::ShutdownSharedBackend()
{
   RenderThreadHost::Get().Run(
      []()
      {
         if (s_bgfxAlive)
         {
            bgfx::shutdown();
            s_bgfxAlive = false;
         }
      });
   RenderThreadHost::Get().Wait();
}

void RenderDevice::RenderThread(RenderDevice* rd, bgfx::Init init)
{
   s_bgfxCallback.SetRenderDevice(rd);
   SetThreadName("RenderThread"s);
   set_denormals_flush_to_zero(); // FPU mode is per thread
   g_pplayer->m_renderProfiler->SetThreadLock();
#ifdef __LIBVPINBALL__
#ifdef __APPLE__
   // Set render thread to User-interactive QoS to match main thread and prevent priority inversion
   pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
#endif
#endif

   // Workflow and latency considerations:
   // - Visual latency is finger to photon latency, defined by the following sequence:
   //    >>> finger to game state, game state to GPU submit, GPU submit to rendered, rendered to displayed <<<
   //   . finger to game state is continuously done on the main thread at a sub millisecond pace
   //   . game state snapshot by the main thread is prepared when the render thread ask for it. It should be done as
   //     late as possible but to limit stutter, we perform it while the previous frame is submitted to the GPU which
   //     guarantee optimal parallelism between the CPU and GPU.
   //   . submit to GPU (via BGFX) is performed as late as possible after we have a free swapchain slot (to avoid 
   //     increasing latency, see below), and at display pace using sleeping either against VBlank or based on previous
   //     frame timings (with a small margin). We update ball position based on latest game state and expected time of 
   //     display as this is the most latency sensitive part of the frame.
   //   . rendered to displayed mostly depends on the operating system. On Windows, it mostly depends on the compositor
   //     behavior. If the compositor is in the way, the rendered frame goes through the compositor queue for composition,
   //     adding 1 frame of latency (PresentMon will report 'Composed Flip').
   // - The overall aim is to prepare the frame as late as possible, just before it is presented to the player, taking
   //   in account the latest game state. To reach this aim, we should never have multiple frames enqueued either 
   //   waiting for rendering (GPU render queue defined by BGFX's maxLatency) or waiting for presenting. This requires 
   //   us to know when the swapchain has an empty slot. We modified BGFX to add support for managing swapchain latency:
   //   . For DirectX, we use the 'waitable' swapchain offered by DXGI, that is to say that DXGI allows us to wait for
   //     the swapchain queue to have at least one empty slot. This needs the swapchain queue to be limited to 1 frame
   //     (maxFrameLatency = 1) to avoid having more than 1 frame enqueued (beside the displayed frame) for lowest latency.
   //     When running in fullscreen exclusive mode, there is no waitable support but the compostior is disabled so we
   //     can simply run at the display refresh rate (eventually aligning to the display with a VSYNC to limit tearing).
   //   . For Vulkan, we use the vkWaitForPresentKHR extension which allows to wait for a specific presented frame to be 
   //     displayed. We wait for the last presented frame to be displayed before submitting the next one (in turn 
   //     enforcing a maxFrameLatency of 1).
   //   . Metal & OpenGL do not have support for swapchain latency management yet
   // - OpenXR offers its own frame display time prediction that we use when in VR mode.

   init.swapChain.numBackBuffers = 2; // Simple flip model with 2 buffers: one locked for the GPU (rendering), one locked for the swapchain (displayed or queued)
   init.swapChain.maxFrameLatency = clamp(g_settingsService.GetActiveSettings().GetPlayer_MaxPrerenderedFrames(), 1, 3); // Default to 1 (User should set swapchain queue to 1 or 2 to limit latency)
   init.reset = 0;
   init.reset |= BGFX_RESET_MAXANISOTROPY;
   //init.reset |= BGFX_RESET_FLUSH_AFTER_RENDER; // Not really needed as we are doing a present after submit which in turn triger sending the commands to the GPU
   init.reset |= BGFX_RESET_FLIP_AFTER_RENDER;
   // BGFX despite proposing a reset flag (BGFX_RESET_FULLSCREEN) does not implement exclusive fullscreen, so we do not support it on this backend (exclusive fullscreen is
   // somewhat deprecated anyway as some OS do not offer it at all, and others implement it through GPU multiplane overlay to actually achieve zero-overhead backbuffer flips)
   assert(rd->m_outputWnd[0]->GetWindowMode() != VPX::Window::WindowMode::ExclusiveFullscreen);

   // HDR output needs the display to be in HDR mode, as SelectHDRBackBufferFormat only checks backend capabilities: a 10 bit SDR display
   // would otherwise be driven with PQ, without SDR white point nor headroom for the tonemapper to target.
   // 'WCG' here means HDR output only (HDR10 or scRGB, see Player.HDROutputColorSpace). Wide color gamut on SDR
   // displays (e.g. Windows Auto Color Management, which needs scRGB) is not supported: DX11/DX12 only offer scRGB, like HDR10, when a
   // display is in HDR mode at init (supporting it needs a BGFX change). The caps are only evaluated at init: changing the HDR mode needs a restart.
   // With Player.ColorManagedSDR (experimental), SDR output requests sRGB instead of the platform default: no change under DX11/DX12/Vulkan/
   // OpenGL, color managed output under Metal.
   const bool explicitSRGB = rd->m_colorManagedSDR;
   const bool allowHDRColorSpace = true //
      && rd->m_outputWnd[0]->IsWCGDisplay() // Display must be in HDR mode
      && g_pplayer->m_playMode != Player::PlayMode::CaptureAttract // Disable WCG colorspace as it causes issues with video recording for the time being
      && !rd->m_isAnaglyph // Anaglyph stereo requires an sRGB colorspace
      && !g_pplayer->IsVR(); // Not yet supported (not sure if there exists HDR headset)

   // If using OpenXR, we need to create a graphics layer adapted to OpenXR requirements
   if (g_pplayer->IsVR())
   {
#ifdef ENABLE_XR
      assert((init.reset & BGFX_RESET_VSYNC) == 0); // Display VSync must be disabled as we are synced by OpenXR on the headset display
      init.type = g_pplayer->m_vrDevice->GetGraphicContextType();
      init.platformData.context = g_pplayer->m_vrDevice->GetGraphicContext();
      if ((init.type == bgfx::RendererType::Vulkan && !g_isAndroid) || init.type == bgfx::RendererType::Metal || init.type == bgfx::RendererType::Direct3D12)
         init.platformData.queue = g_pplayer->m_vrDevice->GetGraphicPlatformQueue();
      assert(init.platformData.context != nullptr);
      // For the time being, we do not support having a desktop swapchain along the headset swapchain under Vulkan, so we run BGFX in headless mode
      // Note that this is needed for native VR (running directly on the headset)
      if (init.type == bgfx::RendererType::Vulkan && g_isAndroid)
         init.swapChain.nwh = nullptr;
#endif
   }

   // BGFX default behavior is to set its 'API' thread (the one where bgfx API calls are allowed)
   // as the one from which init is called, and spawn a BGFX render thread in charge of submitting
   // render queue from the CPU to the GPU.
   // Since VPX already splits the logic/prepare frame thread (CPU only) from the submit/flip (CPU-GPU)
   // we do not really need BGFX to create its additional thread. Calling bgfx::renderFrame allows
   // to do so, ending up with this thread being the only BGFX thread. It needs to be called before each bgfx::init
   // This is also required for OpenXR which needs all the GPU submission calls to be performed after WaitFrame (sync) and between Begin/EndFrame

   // BGFX is kept initialized between render devices: initializing it loads the graphics drivers, and doing so for each player session
   // is slow and, on Linux, leaks the static TLS of these drivers until they fail to load (BGFX then silently falls back to another
   // backend or device). It is only initialized again if the backend or the main window changed. VR uses its own graphics context.
   const bool keepBackendAlive = !g_pplayer->IsVR();
   const bgfx::RendererType::Enum requestedType = init.type;
   const bool reuseBackend = s_bgfxAlive && keepBackendAlive && requestedType == s_bgfxRequestedType && init.swapChain.nwh != nullptr
      && init.swapChain.nwh == s_bgfxNativeWindow && init.swapChain.ndt == s_bgfxNativeDisplay;
   if (s_bgfxAlive && !reuseBackend)
   {
      bgfx::shutdown();
      s_bgfxAlive = false;
   }

   // We first run in headless mode to initialize the underlying backend and try to gather information to select a supported backbuffer format
   // This is needed to select a safe backbuffer format but will fail under OpenGL or Linux. For these, we start using BGRA8 which seems to be supported everywhere and adjust afterward
   init.swapChain.formatColor = bgfx::TextureFormat::BGRA8;
   bgfx::TextureFormat::Enum headlessHDRFormat = bgfx::TextureFormat::Count; // HDR backbuffer format if HDR output is allowed and supported, as reported by the headless pass
   if (reuseBackend)
   {
      // BGFX is already initialized: its capabilities are available without a headless pass

      // TODO the HDR output capabilities are the ones detected when BGFX was initialized: if the display's HDR mode was switched since (or the
      // window moved to another display), the wrong backbuffer format/colorspace is selected until BGFX is initialized again (backend or main
      // window change). Query the current display HDR state here (e.g. through the window's output) and initialize BGFX again if it changed
      headlessHDRFormat = allowHDRColorSpace ? SelectHDRBackBufferFormat(rd->m_hdrOutputMode) : bgfx::TextureFormat::Count;
      init.swapChain.formatColor = rd->SelectBackBufferFormat(rd->m_outputWnd[0], bgfx::TextureFormat::Count, headlessHDRFormat);
   }
   else if (init.swapChain.nwh && init.type != bgfx::RendererType::OpenGL && init.type != bgfx::RendererType::OpenGLES && init.type != bgfx::RendererType::Direct3D12)
   {
      const uint32_t width = init.swapChain.width;
      const uint32_t height = init.swapChain.height;
      void* nativeWindow = init.swapChain.nwh;
      void* nativeDisplayType = init.swapChain.ndt;
      void* context = init.platformData.context;
      void* queue = init.platformData.queue;
      init.platformData.queue = nullptr;
      init.swapChain.width = 0;
      init.swapChain.height = 0;
      init.swapChain.colorSpace = bgfx::ColorSpace::Count;
      init.swapChain.nwh = nullptr;
      init.swapChain.ndt = nullptr;
      init.platformData.context = nullptr;
      bgfx::renderFrame();
      if (bgfx::init(init))
      {
         // Select the backbuffer color format, after initializing in headless mode to have access to the list of supported backbuffer format
         // This may fail on some backends that need a surface to report its capabilities (for example Linux/Vulkan)
         headlessHDRFormat = allowHDRColorSpace ? SelectHDRBackBufferFormat(rd->m_hdrOutputMode) : bgfx::TextureFormat::Count;
         init.swapChain.formatColor = rd->SelectBackBufferFormat(rd->m_outputWnd[0], bgfx::TextureFormat::Count, headlessHDRFormat);
         bgfx::shutdown();
      }
      else
      {
         PLOGE << "Failed to initialize BGFX for backbuffer format selection, defaulting to BGRA8";
      }
      init.swapChain.width = width;
      init.swapChain.height = height;
      init.swapChain.nwh = nativeWindow;
      init.swapChain.ndt = nativeDisplayType;
      init.platformData.context = context;
      init.platformData.queue = queue;
   }

   // The swapchain colorspace is requested explicitly (see SelectBackBufferColorSpace), BGFX ignores one not listed in Caps::colorSpace.
   // BGFX_SWAP_CHAIN_HDR10 is not used: it is BGFX's legacy way to derive the colorspace from the format, ignored when a colorspace is requested.
   // Backends without a headless pass (OpenGL, DX12, or when it failed) start in SDR and get their colorspace from the validation below.
   init.swapChain.flags &= ~BGFX_SWAP_CHAIN_HDR10;
   init.swapChain.colorSpace = SelectBackBufferColorSpace(init.swapChain.formatColor, headlessHDRFormat, explicitSRGB);
   if (reuseBackend)
   {
      bgfx::reset(init.reset, &init.swapChain);
      rd->InvalidateUniformCache();
   }
   else
   {
      bgfx::renderFrame();
      if (!bgfx::init(init))
      {
         PLOGE << "BGFX initialization failed";
         exit(-1);
      }
   }

   // A specific backend was requested but BGFX created a different one (init.fallback let it fall back to
   // the next best because the requested backend failed to initialize), so make that explicit.
   if (init.type != bgfx::RendererType::Count && bgfx::getRendererType() != init.type)
   {
      PLOGW << "Requested graphics backend " << bgfxRendererName(init.type) << " is unavailable; BGFX fell back to "
            << bgfx::getRendererName(bgfx::getRendererType());
   }

   if (init.swapChain.nwh)
   {
      // Validate the backbuffer format now that we have a swapchain (handles buggy platforms like Linux/Vulkan where capabilities of the swapchain is only reported after creation of the swapchain...)
      // The colorspace as well, as the surface capabilities may differ from the headless ones (or the headless pass was skipped).
      const bgfx::TextureFormat::Enum initFormatColor = init.swapChain.formatColor;
      const bgfx::ColorSpace::Enum initColorSpace = init.swapChain.colorSpace;
      const bgfx::TextureFormat::Enum hdrFormat = allowHDRColorSpace ? SelectHDRBackBufferFormat(rd->m_hdrOutputMode) : bgfx::TextureFormat::Count;
      init.swapChain.formatColor = rd->SelectBackBufferFormat(rd->m_outputWnd[0], initFormatColor, hdrFormat);
      init.swapChain.colorSpace = SelectBackBufferColorSpace(init.swapChain.formatColor, hdrFormat, explicitSRGB);
      if (initFormatColor != init.swapChain.formatColor || initColorSpace != init.swapChain.colorSpace)
      {
         bgfx::reset(init.reset, &init.swapChain);
         rd->InvalidateUniformCache();
      }
      // Note: under Vulkan, the colorspace BGFX finally uses is not reported back. The caps tell that the surface lists the HDR10 (or scRGB)
      // colorspace with any format, and RGB10A2 (or RGBA16F) with any colorspace. If the driver does not list the exact pair, BGFX silently
      // falls back to sRGB while we still output HDR values (washed out or overblown image). Undetectable, so only log a hint.
      // DX11/DX12 and Metal are not affected (their HDR caps imply RGB10A2 in HDR10 and RGBA16F in scRGB).
      if (bgfx::getRendererType() == bgfx::RendererType::Vulkan
         && (init.swapChain.colorSpace == bgfx::ColorSpace::Bt2100Pq || init.swapChain.colorSpace == bgfx::ColorSpace::ScRgb))
      {
         const char* const hdrName = init.swapChain.colorSpace == bgfx::ColorSpace::ScRgb ? "scRGB" : "HDR10";
#if BX_PLATFORM_WINDOWS
         PLOGW << hdrName << " output requested under Vulkan: the driver may not support the " << hdrName << " colorspace for this display, which can not "
                  "be verified. If the image looks washed out, try updating the graphics driver, select the Direct3D 11 or Direct3D 12 "
                  "backend, or disable HDR in the OS";
#else
         PLOGW << hdrName << " output requested under Vulkan: the driver may not support the " << hdrName << " colorspace for this display, which can not "
                  "be verified. If the image looks washed out, try updating the graphics driver, or disable HDR in the OS";
#endif
      }
   }

   rd->m_hdrOutputAllowed = allowHDRColorSpace;
   rd->m_scRGBOutputSupported = IsScRGBOutputSupported();

   PLOGI << (reuseBackend ? "BGFX reused with " : "BGFX initialized using ") << bgfx::getRendererName(bgfx::getRendererType()) << " backend (" << init.swapChain.width << 'x' << init.swapChain.height << " "
         << bimg::getName(bimg::TextureFormat::Enum(init.swapChain.formatColor)) << ' ' << ColorSpaceName(init.swapChain.colorSpace) << ')';
   rd->ConfigureUniformCacheBackend();

   const uint16_t vendorId = bgfx::getCaps()->vendorId;
   string vendorString;
   switch (vendorId)
   {
      case BGFX_PCI_ID_SOFTWARE_RASTERIZER: vendorString = "Software Raster"; break;
      case BGFX_PCI_ID_NVIDIA: vendorString = "NVIDIA"; break;
      case BGFX_PCI_ID_AMD:
      case 0x1022: vendorString = "AMD"s; break;
      case BGFX_PCI_ID_INTEL: vendorString = "Intel"; break;
      case BGFX_PCI_ID_ARM: vendorString = "arm"; break;
      case 0x5143: vendorString = "Qualcomm"; break;
      case 0x1010: vendorString = "ImgTec (PowerVR)"; break;
      case BGFX_PCI_ID_APPLE: vendorString = "Apple"; break;
      case BGFX_PCI_ID_MICROSOFT: vendorString = "Microsoft"; break;
      default: vendorString = "Unknown"; break;
   }
   rd->m_GPU_name = vendorString + '/' + std::to_string(bgfx::getCaps()->deviceId);
   rd->m_driver_name = bgfx::getRendererName(bgfx::getRendererType()) + " backend"s;

   if (g_pplayer->IsVR())
   {
#ifdef ENABLE_XR
      g_pplayer->m_vrDevice->CreateSession();
      rd->m_frameRequested = false; // Delay first frame preparation until the first swapchain image is acquired
#endif
   }
   else
   {
      RenderTarget* backbuffer = new RenderTarget(rd, SurfaceType::RT_DEFAULT, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, init.swapChain.formatColor, BGFX_INVALID_HANDLE,
         init.swapChain.formatDepthStencil, "BackBuffer", init.swapChain.width, init.swapChain.height, BGFXtoVPXTextureFormat(init.swapChain.formatColor));
      rd->m_outputWnd[0]->SetBackBuffer(backbuffer, ToVPXColorSpace(init.swapChain.colorSpace));
      rd->m_framePending = false; // Request first frame to be prepared as soon as possible
   }

   // Unlock requesting thread and start render loop
   rd->m_rendererInitialized.release();

#if defined(__STANDALONE__) && !defined(_WIN32) // bgfx/GLES lockup workaround for Android, not needed on Windows
   std::this_thread::sleep_for(std::chrono::milliseconds(500));
#endif

#ifdef ENABLE_XR
   if (g_pplayer->m_vrDevice)
      rd->BGFXOpenXRRenderLoop(init);
   else
#endif
      rd->BGFXDesktopRenderLoop(init);

   rd->DestroyRenderTargetScreenshotTextures();

   // Signal that the render loop has fully exited (no more rendering) so the destructor can free render
   // resources without racing an in-flight frame still using them
   rd->m_renderThreadStopped.release();

   // Wait until main thread has released all native resources
   rd->m_rendererInitialized.acquire();
   if (keepBackendAlive)
   {
      // Process the destruction of the resources of this render device, including the swapchains of its windows. BGFX only releases
      // GPU resources a few frames after their destruction: with less frames, they would be kept until the next session renders
      for (int i = 0; i < 4; i++)
         bgfx::frame(BGFX_FRAME_FLUSH);
      const bgfx::Stats* const stats = bgfx::getStats();
      PLOGI << "BGFX kept alive, remaining resources: " << stats->numTextures << " textures, " << stats->numFrameBuffers << " framebuffers, " << stats->numShaders << " shaders, "
            << stats->numPrograms << " programs, " << stats->numUniforms << " uniforms, " << stats->numVertexBuffers << '+' << stats->numDynamicVertexBuffers << " vertex buffers, "
            << stats->numIndexBuffers << '+' << stats->numDynamicIndexBuffers << " index buffers, " << stats->numVertexLayouts << " vertex layouts";
      s_bgfxAlive = true;
      s_bgfxRequestedType = requestedType;
      s_bgfxNativeWindow = init.swapChain.nwh;
      s_bgfxNativeDisplay = init.swapChain.ndt;
   }
   else
   {
      bgfx::shutdown();
      s_bgfxAlive = false;
   }
   s_bgfxCallback.SetRenderDevice(nullptr);
   rd->m_renderDeviceAlive = true;
}

#ifdef ENABLE_XR
void RenderDevice::BGFXOpenXRRenderLoop(const bgfx::Init& init)
{
   // OpenXR renderloop, synchronized on headset (using xrWaitFrame), with game logic preparing frames when headset request them
   m_frameIndex = 0;
   while (m_renderDeviceAlive)
   {
      // Process OpenXR events (headset status, ...)
      g_pplayer->m_vrDevice->PollEvents();

      // Let OpenXR throttle rendering, preparing frame on demand when view positions are acquired and predicted display time is defined
      g_pplayer->m_vrDevice->RenderFrame(this,
         [this](RenderTarget* vrRenderTarget)
         {
            // FIXME No VR target, we should still render to the desktop display
            if (vrRenderTarget == nullptr)
               return;

            // Set acquired swapchain images as render target, request a new renderframe from GameLogic thread, and wait for it
            BEGIN_SPAN(tagSpanFF, "vpxWaitFrame")
            g_pplayer->m_renderProfiler->EnterProfileSection(FrameProfiler::PROFILE_RENDER_WAIT);
            m_outputWnd[0]->SetBackBuffer(vrRenderTarget);
            m_frameRequested = true; // Open the render frame gate while a valid output target is bound
            m_frameReadySem.acquire();
            m_frameRequested = false;
            m_outputWnd[0]->SetBackBuffer(nullptr); // as the vrRenderTarget is not valid outside of this scope
            g_pplayer->m_renderProfiler->ExitProfileSection();
            END_SPAN(tagSpanFF)
            if (!m_framePending)
               return; // Nothing was submitted (spurious release or shutdown), wait for the next swapchain acquire

            // Submit frame to BGFX (which contains all rendering commands, for VR headset but also other windows like the desktop display,...)
            bool noPresent;
            {
               BEGIN_SPAN(tagSpan, "VPX->BGFX")
               std::lock_guard lock(m_frameMutex);
               g_pplayer->m_renderProfiler->NewFrame(g_pplayer->m_time_msec);
               g_pplayer->m_renderProfiler->EnterProfileSection(FrameProfiler::PROFILE_RENDER_SUBMIT);
               SubmitRenderFrame();
               noPresent = m_frameNoPresent;
               m_frameNoPresent = false;
               m_framePending = false; // Frame consumed: release producers waiting for its submission
               g_pplayer->m_vrDevice->UpdateVisibilityMask(this);
               g_pplayer->m_renderProfiler->ExitProfileSection();
               END_SPAN(tagSpan)
               ProcessScreenshotRequests(vrRenderTarget);
            }

            // Request BGFX to submit to GPU (calls bgfx::frame())
            BEGIN_SPAN(tagSpan, "BGFX->GPU")
            g_pplayer->m_renderProfiler->EnterProfileSection(FrameProfiler::PROFILE_RENDER_FLIP);
            if (noPresent)
               SubmitAndFlipFrame(false); // Submit-only frames (e.g. texture uploads) are flushed without being presented
            else
               Flip();
            m_frameIndex++;
            ProcessVRScreenshot();
            ProcessRenderTargetScreenshots();
            ProcessScreenshotCompletions();
            const bgfx::Stats* stats = bgfx::getStats();
            const uint64_t bgfxSubmit = (stats->cpuTimeEnd - stats->cpuTimeBegin) * 1000000ull / stats->cpuTimerFreq;
            g_pplayer->m_logicProfiler.OnPresented(SDL_GetTicksNS() / 1000 - bgfxSubmit);
            g_pplayer->m_renderProfiler->ExitProfileSection();
            g_pplayer->m_renderProfiler->AdjustBGFXSubmit(static_cast<uint32_t>(bgfxSubmit));
            END_SPAN(tagSpan)
         });
   }
   g_pplayer->m_vrDevice->ReleaseSession();
   if (bgfx::isValid(m_vrScreenshotTex))
   {
      bgfx::destroy(m_vrScreenshotTex);
      m_vrScreenshotTex = BGFX_INVALID_HANDLE;
   }
}

void RenderDevice::RequestVRScreenshot(RenderTarget* vrRenderTarget, const std::filesystem::path& filename)
{
   const uint16_t width = static_cast<uint16_t>(vrRenderTarget->GetWidth());
   const uint16_t height = static_cast<uint16_t>(vrRenderTarget->GetHeight());
   if (bgfx::isValid(m_vrScreenshotTex) && (m_vrScreenshotWidth != width || m_vrScreenshotHeight != height))
   {
      bgfx::destroy(m_vrScreenshotTex);
      m_vrScreenshotTex = BGFX_INVALID_HANDLE;
   }
   if (!bgfx::isValid(m_vrScreenshotTex))
   {
      m_vrScreenshotTex = bgfx::createTexture2D(width, height, false, 1, bgfx::TextureFormat::RGBA8, BGFX_TEXTURE_BLIT_DST | BGFX_TEXTURE_READ_BACK);
      m_vrScreenshotWidth = width;
      m_vrScreenshotHeight = height;
      m_vrScreenshotData.resize(static_cast<size_t>(width) * height * 4);
   }
   NextView();
   bgfx::TextureRegion src;
   src.init(vrRenderTarget->GetColorSampler()->GetCoreTexture(false), 0, 0, width, height);
   src.mip = 0;
   src.z = 0;
   src.depth = 1;
   bgfx::TextureRegion dst;
   dst.init(m_vrScreenshotTex, 0, 0, width, height);
   dst.mip = 0;
   dst.z = 0;
   dst.depth = 1;
   bgfx::blit(m_activeViewId, dst, src);
   m_vrScreenshotReadyFrame = bgfx::read(dst, m_vrScreenshotData.data());
   m_vrScreenshotFilename = filename;
}

void RenderDevice::ProcessVRScreenshot()
{
   if (m_vrScreenshotFilename.empty() || m_lastPresentFrameIdx < m_vrScreenshotReadyFrame)
      return;
   const std::filesystem::path filename = m_vrScreenshotFilename;
   m_vrScreenshotFilename.clear();
   const string path = PathToUTF8(filename);
   // Texture readbacks come in the texture memory row order: bottom-up on OpenGL/GLES (window captures get their flag from BGFX)
   OnScreenshotCaptured(path.c_str(), m_vrScreenshotWidth, m_vrScreenshotHeight, m_vrScreenshotWidth * 4, bgfx::TextureFormat::RGBA8, m_vrScreenshotData.data(),
      static_cast<uint32_t>(m_vrScreenshotData.size()), bgfx::getCaps()->originBottomLeft);
}
#endif

void RenderDevice::BGFXDesktopRenderLoop(const bgfx::Init& init)
{
   uint64_t lastSubmitTimestamp = 0;
   uint64_t frameStart = 0, previousFrameStart = 0;
   float displayDelays[3] = {};
   uint64_t lastSyncTimestamp = 0;
   bool bgfxVSync = false; // Is VSync requested on BGFX's Present operation (note that the VSync on Present will only block if the present queue is filled)
   int framePacingFlushing = 0;
   uint32_t lastFrameVSync = 0; // Id of the last frame when we performed a VBlank synchronization
   m_frameIndex = 0;
   std::array<uint64_t, 8> gpuLengths; // Ring buffer of last frame GPU lengths to compute average
   int gpuLengthPos = 0;
   uint32_t lastGpuFrameNum = 0;
   uint64_t avgGPUFrameLength = 0;

   const bool waitableSwapchain = (bgfx::getCaps()->supported & BGFX_CAPS_WAITABLE_SWAPCHAIN) != 0;
   if (waitableSwapchain)
      bgfx::waitForSwapchain();

#if BX_PLATFORM_WINDOWS
   // Use highest priority for better timing and lower jitter (as we are doing software pacing)
   SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);

   m_presentMonProvider = PresentMonProvider_Initialize();
   if (m_presentMonProvider)
      PresentMonProvider_Application_SleepStart(m_presentMonProvider, m_frameIndex);
#endif

   // Desktop renderloop, synchronized on main display (playfield window), with game logic preparing frames as soon as possible
   while (m_renderDeviceAlive)
   {
#ifdef __EMSCRIPTEN__
      // Return to the worker event loop to let WebGPU resolve its pending operations and present the canvas
      emscripten_sleep(0);
#endif
      g_pplayer->m_renderProfiler->NewFrame(g_pplayer->m_time_msec);

      // wait for a frame to be prepared by the logic thread
      g_pplayer->m_renderProfiler->EnterProfileSection(FrameProfiler::PROFILE_RENDER_WAIT);
      m_frameReadySem.acquire();
      g_pplayer->m_renderProfiler->ExitProfileSection();

      if (!m_renderDeviceAlive)
         break;

      if (!m_framePending)
         continue;

#if defined(__ANDROID__)
      void* nwh = SDL_GetPointerProperty(SDL_GetWindowProperties(m_outputWnd[0]->GetCore()), SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, NULL);
      if (nwh == nullptr)
      {
         std::lock_guard lock(m_frameMutex);
         m_renderFrame->Discard();
         m_frameNoPresent = false;
         m_framePending = false;
         continue;
      }
      static void* prevNwh = init.swapChain.nwh;
      if (nwh != prevNwh)
      {
         prevNwh = nwh;
         bgfx::SwapChain swapChain = init.swapChain;
         swapChain.width = m_outputWnd[0]->GetBackBuffer()->GetWidth();
         swapChain.height = m_outputWnd[0]->GetBackBuffer()->GetHeight();
         swapChain.nwh = nwh;
         bgfx::reset(init.reset | (bgfxVSync ? BGFX_RESET_VSYNC : BGFX_RESET_NONE), &swapChain);
         InvalidateUniformCache();
      }
#endif

      if (m_frameNoPresent)
      {
         std::lock_guard lock(m_frameMutex);
         SubmitRenderFrame();
         m_frameNoPresent = false;
         m_framePending = false;
         SubmitAndFlipFrame(false);
         continue;
      }

      const VideoSyncMode syncMode = g_pplayer->GetVideoSyncMode();
      const int64_t displayFrameLength = static_cast<int64_t>(1000000. / static_cast<double>(m_outputWnd[0]->GetRefreshRate())); // us

      // Toggle synchronisation against hardware VSync
      bool needsVSync;
      {
         if (syncMode != VideoSyncMode::VSM_FRAME_PACING)
         {
            // Use managed VSync setting
            needsVSync = syncMode != VideoSyncMode::VSM_NONE;
            m_renderLatency = !needsVSync ? -1.f : (static_cast<float>(m_lastPresentFrameIdx - bgfx::getStats()->gpuFrameNum) / m_outputWnd[0]->GetRefreshRate());
         }
         else if (waitableSwapchain)
         {
            // Perform a fixed pacing at the display rate and rely on swapchain synchronization to guarantee that we do not push more than one frame.
            const int64_t vpxToBGFX = static_cast<int64_t>(g_pplayer->m_renderProfiler->GetSlidingAvg(FrameProfiler::PROFILE_RENDER_SUBMIT));
            const int64_t renderLength = vpxToBGFX // VPX to BGFX submission
               + avgGPUFrameLength // GPU actual render length
               + 1000; // Magic value to account for the length of unmeasured operation (delay between submit and GPU start, present duration, ...)
            // Use VSync to prevent tearing if we have enough margin to not risk any stuttering
            needsVSync = renderLength < displayFrameLength;
            // If we are low on margin, we do still periodically realign on VBlank to prevent tearing but only when balls are stalled to avoid impacting gameplay
            needsVSync |= m_noMovingBalls && (lastFrameVSync + 200 < m_frameIndex);
         }
         else
         {
            // Evaluate number of 'frames in flight', that is to say frames that have been submitted to the GPU but not yet processed
            // We target 2 frames in flight (one just submitted, one being processed). If we have more than 3 we are in a situation
            // where the GPU is too much behind and we are piling up frames in the GPU queue, which is bad for latency. In this case,
            // we start a flush sequence:
            // - process a few frames without VSync to flush the queue (as they will be discarded or presented directly)
            // - then process a few frame with VSync enabled, to measure the new number of frames in flights
            // This is not really correct as gpuFrameNum is the last processed frame, not the last presented frame. Therefore
            // if all frames are quickly processed, gpuFrameNum will be the same as m_lastPresentFrameIdx, but the present queue
            // will be filled up anyway, leading to high latency. The user needs to limit the maximum number of prerendered frame to
            // avoid this situation. Still, the tests seem to show that the estimate is good enough.
            if (framePacingFlushing > 0)
               framePacingFlushing--;
            const uint32_t framesInFlight = m_lastPresentFrameIdx - bgfx::getStats()->gpuFrameNum;
            if (framesInFlight > 3)
               framePacingFlushing = 8;
            if (framesInFlight <= bgfx::getStats()->maxGpuLatency)
               m_renderLatency = framePacingFlushing ? -1.f : (static_cast<float>(framesInFlight) / m_outputWnd[0]->GetRefreshRate());
            needsVSync = framePacingFlushing < 4; // Frame pacing use VSync synchronization (not catching up or using swapchain synchronization)
         }
         if (needsVSync)
            lastFrameVSync = m_frameIndex;
         g_pplayer->m_lastFrameSyncOnVBlank = needsVSync;
      }
         
      // Handle backbuffer resize, surface lost and VSync toggling
      {
         if (bgfxVSync != needsVSync)
         {
            bgfxVSync = needsVSync;
            bgfx::SwapChain swapChain = init.swapChain;
            swapChain.width = m_outputWnd[0]->GetBackBuffer()->GetWidth();
            swapChain.height = m_outputWnd[0]->GetBackBuffer()->GetHeight();
#if defined(__ANDROID__)
            swapChain.nwh = nwh;
#endif
            bgfx::reset(init.reset | (bgfxVSync ? BGFX_RESET_VSYNC : BGFX_RESET_NONE), &swapChain);
            InvalidateUniformCache();
         }
      }

      // Latency reduction by performing part of the sleep before submitting to BGFX (as we update ball position when submitting)
      // TODO This works but is disabled as it needs a dynamic stability margin evaluation to be fully robust
      if (false) {
         const int64_t latencySleepMargin = (displayFrameLength * 20) / 100; // 20% margin
         int64_t latencySleep;
         if (needsVSync)
         {
            // We do not have a direct measure of the sleep time (as it happens in the Present operation), estimate it from the render time against frame length
            const int64_t vpxToBGFX = static_cast<int64_t>(g_pplayer->m_renderProfiler->GetSlidingAvg(FrameProfiler::PROFILE_RENDER_SUBMIT));
            const int64_t renderLength = vpxToBGFX // VPX to BGFX submission
               + avgGPUFrameLength // GPU actual render length
               + 1000; // Magic value to account for the length of unmeasured operation (delay between submit and GPU start, present duration, ...)
            latencySleep = displayFrameLength - latencySleepMargin - renderLength;
         }
         else
         {
            // VSync may have been turned on/off making this measure imprecise but still a lower value than the the actual sleep (as the sleep time is 0 when VSync is on) so we can use it safely
            latencySleep = static_cast<int64_t>(g_pplayer->m_renderProfiler->GetSlidingAvg(FrameProfiler::PROFILE_RENDER_SLEEP)) - latencySleepMargin;
         }
         if (latencySleep > 0)
         {
            g_pplayer->m_renderProfiler->EnterProfileSection(FrameProfiler::PROFILE_RENDER_SLEEP);
            uSleep(latencySleep);
            g_pplayer->m_renderProfiler->ExitProfileSection();
         }
      }

#if BX_PLATFORM_WINDOWS
      if (m_presentMonProvider)
      {
         PresentMonProvider_Application_SleepEnd(m_presentMonProvider, m_frameIndex);
         PresentMonProvider_Application_SimulationStart(m_presentMonProvider, m_frameIndex);
      }
#endif

      // Lock prepared frame and let BGFX encode it (for PresentMon we consider this as the simulation since ball positions are updated here, this is not true for flipper bats though)
      {
         BEGIN_SPAN(tagSpan, "VPX->BGFX")
         g_pplayer->m_renderProfiler->EnterProfileSection(FrameProfiler::PROFILE_RENDER_SUBMIT);
         std::lock_guard lock(m_frameMutex);
         previousFrameStart = frameStart;
         frameStart = SDL_GetTicksNS() / 1000;
         SubmitRenderFrame();

         // Handle swapchain resize while we hold the mutex on the render frame and before the backbuffer rendertarget are used for rendering
         for (VPX::Window* wnd : m_outputWnd)
         {
            const int windowWidth = wnd->GetPixelWidth();
            const int windowHeight = wnd->GetPixelHeight();
            const bool isMainSwpachain = wnd == m_outputWnd[0];
            if ((windowWidth != wnd->GetBackBuffer()->GetWidth()) || (windowHeight != wnd->GetBackBuffer()->GetHeight()))
            {
               PLOGI << "Resizing the back buffer from " << wnd->GetBackBuffer()->GetWidth() << 'x' << wnd->GetBackBuffer()->GetHeight() << " to " << windowWidth << 'x' << windowHeight << (isMainSwpachain ? " (playfield)" : "");
               // Request BGFX to process the submitted render frame before reseting / deleting the swapchain it rely on
               Flip();
               if (isMainSwpachain)
               {
                  bgfx::SwapChain swapChain = init.swapChain;
                  swapChain.width = windowWidth;
                  swapChain.height = windowHeight;
#if defined(__ANDROID__)
                  swapChain.nwh = nwh;
#endif
                  bgfx::reset(init.reset | (bgfxVSync ? BGFX_RESET_VSYNC : BGFX_RESET_NONE), &swapChain);
                  InvalidateUniformCache();
                  m_outputWnd[0]->GetBackBuffer()->SetSize(windowWidth, windowHeight);
               }
               else
               {
                  auto backbuffer = wnd->GetBackBuffer();
                  wnd->SetBackBuffer(nullptr);
                  RemoveWindow(wnd);
                  delete backbuffer;
                  bgfx::frame(BGFX_FRAME_FLUSH); // We must destroy the swapchain before attaching a new swapchain
                  InvalidateUniformCache();
                  AddWindow(wnd);
               }
               break;
            }
         }

         m_framePending = false;
         g_pplayer->m_renderProfiler->ExitProfileSection();
         END_SPAN(tagSpan)
         ProcessScreenshotRequests();
      }

#if BX_PLATFORM_WINDOWS
      if (m_presentMonProvider)
      {
         PresentMonProvider_Application_SimulationEnd(m_presentMonProvider, m_frameIndex);
         // We do not track Render Start/End as BGFX performs the 2 directly and only the Present event is mandatory for PresentMon
         PresentMonProvider_Application_PresentStart(m_presentMonProvider, m_frameIndex);
      }
#endif

      // Submit from BGFX to GPU and schedule swapchain flip, eventually blocking until a VSYNC happens if enabled and the swapchain queue is filled
      {
         const uint64_t now = SDL_GetTicksNS() / 1000;
         BEGIN_SPAN(tagSpan, "BGFX->GPU")
         lastSubmitTimestamp = now;
         g_pplayer->m_renderProfiler->EnterProfileSection(FrameProfiler::PROFILE_RENDER_FLIP);
         Flip();
         g_pplayer->m_renderProfiler->ExitProfileSection();
         // Split time spent in Flip between GPU submission and time spent in GPU present
         if (!(syncMode == VideoSyncMode::VSM_FRAME_PACING && waitableSwapchain))
         {
            const bgfx::Stats* const stats = bgfx::getStats();
            const uint64_t bgfxSubmit = ((stats->cpuTimeEnd - stats->cpuTimeBegin) * 1000000ULL) / stats->cpuTimerFreq;
            g_pplayer->m_renderProfiler->AdjustBGFXSubmit(static_cast<uint32_t>(bgfxSubmit));
         }
         // If we have waited for a VSYNC, we can adjust the estimated present time to be just before the end of the wait
         if (needsVSync)
            m_presentTimestampReference = SDL_GetTicksNS() / 1000;
         END_SPAN(tagSpan)
      }

#if BX_PLATFORM_WINDOWS
      if (m_presentMonProvider)
         PresentMonProvider_Application_PresentEnd(m_presentMonProvider, m_frameIndex);
#endif

      // Next frame starts here (Sleep / Logic Thread -> Render Thread / VPX -> BGFX / BGFX -> GPU / Present)
      m_frameIndex++;

#if BX_PLATFORM_WINDOWS
      if (m_presentMonProvider)
         PresentMonProvider_Application_SleepStart(m_presentMonProvider, m_frameIndex);
#endif

      // Ensure we have an empty swapchain slot before submitting next frame to GPU
      // On Vulkan, MaxPrerenderedFrames = 1 waits for the last present to be displayed, 2 or 3 for the one before (one frame queued).
      // Mesa on Wayland only ends that wait once the compositor reports the frame on screen (Hyprland: after the page flip), so 1 leaves little slack:
      // https://gitlab.freedesktop.org/mesa/mesa/-/blob/mesa-26.1.8/src/vulkan/wsi/wsi_common_wayland.c#L2753
      // If 1 does not hold the refresh rate on Linux, check the CPU governor first: 'powersave' clocks down during this wait.
      if (syncMode == VideoSyncMode::VSM_FRAME_PACING && waitableSwapchain)
      {
         BEGIN_SPAN(tagSpan, "WaitSC")
         g_pplayer->m_renderProfiler->EnterProfileSection(FrameProfiler::PROFILE_RENDER_WAIT_SC);
         const bool waitSucceeded = bgfx::waitForSwapchain();
         g_pplayer->m_renderProfiler->ExitProfileSection();
         // Evaluate latency as the delay between when we submitted the frame data and when the swapchain has an empty slot (as this denotes that the Present operation has been performed)
         const uint64_t now = SDL_GetTicksNS() / 1000;
         m_renderLatency = static_cast<float>((double)(now - lastSubmitTimestamp) / 1000000.0) // Time spent since pushing data to the GPU until consumed by swapchain
            + static_cast<float>(init.swapChain.maxFrameLatency - 1) / m_outputWnd[0]->GetRefreshRate(); // Time that will be spent in the GPU queue before display (if any)
         // On Vulkan, the wait ends when the awaited frame is displayed, so we can measure its delay. The median ignores a single stall
         if (waitSucceeded && bgfx::getRendererType() == bgfx::RendererType::Vulkan)
         {
            displayDelays[m_frameIndex % 3] = static_cast<float>(now - (init.swapChain.maxFrameLatency > 1 ? previousFrameStart : frameStart)) / 1000000.f;
            const auto [a, b, c] = displayDelays;
            m_measuredDisplayDelay = max(min(a, b), min(max(a, b), c));
         }
         END_SPAN(tagSpan)
      }

      // Software FPS throttling
      int64_t targetFrameLength = 0;
      if (syncMode == VideoSyncMode::VSM_FRAME_PACING && needsVSync)
      {
         // We rely on VSync for the sync, so disable software sync
      }
      else if (syncMode == VideoSyncMode::VSM_FRAME_PACING && !needsVSync)
      {
         // We are using frame pacing, that is to say we aim at low latency by trying to push frames in sync with the display rate to avoid piling up frames in the GPU queue
         targetFrameLength = displayFrameLength;
         // Little timing errors tends to accumulate over frames and would lead to a stutter when turning on VSync, so continuously compensate them
         int64_t accumulatedDeviation = (lastSyncTimestamp - m_presentTimestampReference) % targetFrameLength;
         if (accumulatedDeviation > targetFrameLength / 2)
            accumulatedDeviation -= targetFrameLength;
         targetFrameLength -= accumulatedDeviation;
      }
      else if (!needsVSync && g_pplayer->IsUIOnlyFrameRateLimited())
      {
         targetFrameLength = displayFrameLength;
         if (g_pplayer->GetTargetRefreshRate() < m_outputWnd[0]->GetRefreshRate())
            targetFrameLength = static_cast<int64_t>(1000000. / static_cast<double>(g_pplayer->GetTargetRefreshRate()));
      }
      else if (!needsVSync && g_pplayer->GetTargetRefreshRate() < 10000.f)
      {
         // User has disabled VSync with a FPS bound, so apply it
         targetFrameLength = static_cast<int64_t>(1000000. / static_cast<double>(g_pplayer->GetTargetRefreshRate()));
      }
      else if (needsVSync && g_pplayer->GetTargetRefreshRate() < m_outputWnd[0]->GetRefreshRate())
      {
         // User has enabled VSync with a max FPS below the display FPS
         // Keep some margin since, in the end, the sync will be done on hardware VSync (somewhat hacky, disallow VSync with low FPS ?)
         targetFrameLength = static_cast<int64_t>(1000000. / static_cast<double>(g_pplayer->GetTargetRefreshRate())) - 2000;
      }
      if (targetFrameLength)
      {
         BEGIN_SPAN(tagSpan, "WaitSync")
         g_pplayer->m_renderProfiler->EnterProfileSection(FrameProfiler::PROFILE_RENDER_SLEEP);
         const uint64_t now = SDL_GetTicksNS() / 1000;
         if (const uint64_t targetTimeStamp = lastSyncTimestamp + targetFrameLength; now < targetTimeStamp)
         {
            // PLOGI << std::format("Soft sleep: {:5.3f}ms", (targetTimeStamp - now) / 1000.);
            uSleep(targetTimeStamp - now);
         }
         g_pplayer->m_renderProfiler->ExitProfileSection();
         END_SPAN(tagSpan)
      }
      lastSyncTimestamp = SDL_GetTicksNS() / 1000;

      {
         // Push present event (used to evaluate input latency) as we have either waited for VSync or performed software FPS throttling
         g_pplayer->m_logicProfiler.OnPresented(lastSyncTimestamp);

         // Also collect frame stats as the frame is likely rendered at this point
         if (const bgfx::Stats* const stats = bgfx::getStats(); stats->gpuFrameNum != lastGpuFrameNum)
         {
            m_lastGPUFrameLength = (stats->gpuTimeEnd - stats->gpuTimeBegin) * 1000000ULL / stats->gpuTimerFreq;
            lastGpuFrameNum = stats->gpuFrameNum;
            gpuLengths[gpuLengthPos] = m_lastGPUFrameLength;
            gpuLengthPos = (gpuLengthPos + 1) % gpuLengths.size();
            uint64_t avg = 0;
            for (const uint64_t length : gpuLengths)
               avg += length;
            avgGPUFrameLength = avg / gpuLengths.size();
         }
      }

      ProcessRenderTargetScreenshots();
      ProcessScreenshotCompletions();
   }

#if BX_PLATFORM_WINDOWS
   if (m_presentMonProvider)
   {
      PresentMonProvider_ShutDown(m_presentMonProvider);
      m_presentMonProvider = nullptr;
   }
#endif
}

#if BX_PLATFORM_WINDOWS
void RenderDevice::OnInputSampled()
{
   if (m_presentMonProvider)
      PresentMonProvider_Application_InputSample(m_presentMonProvider, m_frameIndex, PresentMonProvider_Input_NotSpecified);
}
#endif

#elif defined(ENABLE_OPENGL)
GLuint RenderDevice::m_samplerStateCache[3 * 3 * 6];
static const char* glErrorToString(const int error)
{
   switch (error)
   {
   case GL_INVALID_ENUM: return "GL_INVALID_ENUM";
   case GL_INVALID_VALUE: return "GL_INVALID_VALUE";
   case GL_INVALID_OPERATION: return "GL_INVALID_OPERATION";
#ifndef __OPENGLES__
   case GL_STACK_OVERFLOW: return "GL_STACK_OVERFLOW";
   case GL_STACK_UNDERFLOW: return "GL_STACK_UNDERFLOW";
#endif
   case GL_OUT_OF_MEMORY: return "GL_OUT_OF_MEMORY";
   case GL_INVALID_FRAMEBUFFER_OPERATION: return "GL_INVALID_FRAMEBUFFER_OPERATION";
   default: return "unknown";
   }
}

// Callback function for printing debug statements
#if defined(_DEBUG) && !defined(__OPENGLES__)
void APIENTRY GLDebugMessageCallback(GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei length, const GLchar* msg, const void* data)
{
   const char* _source;
   switch (source)
   {
   case GL_DEBUG_SOURCE_API: _source = "API"; break;
   case GL_DEBUG_SOURCE_WINDOW_SYSTEM: _source = "WINDOW SYSTEM"; break;
   case GL_DEBUG_SOURCE_SHADER_COMPILER: _source = "SHADER COMPILER"; break;
   case GL_DEBUG_SOURCE_THIRD_PARTY: _source = "THIRD PARTY"; break;
   case GL_DEBUG_SOURCE_APPLICATION: _source = "APPLICATION"; break;
   case GL_DEBUG_SOURCE_OTHER: _source = "UNKNOWN"; break;
   default: _source = "UNHANDLED"; break;
   }
   const char* _type;
   switch (type)
   {
   case GL_DEBUG_TYPE_ERROR: _type = "ERROR"; break;
   case GL_DEBUG_TYPE_DEPRECATED_BEHAVIOR: _type = "DEPRECATED BEHAVIOR"; break;
   case GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR: _type = "UNDEFINED BEHAVIOR"; break;
   case GL_DEBUG_TYPE_PORTABILITY: _type = "PORTABILITY"; break;
   case GL_DEBUG_TYPE_PERFORMANCE: _type = "PERFORMANCE"; break;
   case GL_DEBUG_TYPE_OTHER: _type = "OTHER"; break;
   case GL_DEBUG_TYPE_MARKER: _type = "MARKER"; break;
   case GL_DEBUG_TYPE_PUSH_GROUP: _type = "GL_DEBUG_TYPE_PUSH_GROUP"; break;
   case GL_DEBUG_TYPE_POP_GROUP: _type = "GL_DEBUG_TYPE_POP_GROUP"; break;
   default: _type = "UNHANDLED"; break;
   }
   const char* _severity;
   switch (severity)
   {
   case GL_DEBUG_SEVERITY_HIGH: _severity = "HIGH"; break;
   case GL_DEBUG_SEVERITY_MEDIUM: _severity = "MEDIUM"; break;
   case GL_DEBUG_SEVERITY_LOW: _severity = "LOW"; break;
   case GL_DEBUG_SEVERITY_NOTIFICATION: _severity = "NOTIFICATION"; break;
   default: _severity = "UNHANDLED"; break;
   }
   //if (severity != GL_DEBUG_SEVERITY_NOTIFICATION)
   if (type != GL_DEBUG_TYPE_MARKER && type != GL_DEBUG_TYPE_PUSH_GROUP && type != GL_DEBUG_TYPE_POP_GROUP)
   {
      PLOGE << "OpenGL Msg #" << id << " [" << _severity << '/' << _type << " from " << _source << "]: " << msg;
   }
}
#endif

void RenderDevice::CaptureGLScreenshot()
{
   assert(!m_screenshotFilename.empty());
   const vector<std::filesystem::path> screenshotFilenames = m_screenshotFilename;
   const vector<VPX::Window*> screenshotWindows = m_screenshotWindow;
   const vector<RenderTarget*> screenshotRenderTargets = m_screenshotRenderTarget;
   m_screenshotFilename.clear();
   m_screenshotWindow.clear();
   m_screenshotRenderTarget.clear();
   m_screenshotFrameDelay = 0;
   bool success = true;
   for (size_t outputIndex = 0; outputIndex < screenshotFilenames.size(); outputIndex++)
   {
      RenderTarget* captureTarget = screenshotRenderTargets[outputIndex];
      if (captureTarget == nullptr && screenshotWindows[outputIndex] != nullptr)
         captureTarget = screenshotWindows[outputIndex]->GetBackBuffer();
      bool outputSuccess = false;
      if (captureTarget != nullptr)
      {
         const int width = captureTarget->GetWidth();
         const int height = captureTarget->GetHeight();
         if (auto tex = BaseTexture::Create(width, height, BaseTexture::SRGBA); tex)
         {
            captureTarget->Activate();
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadBuffer(captureTarget->IsBackBuffer() ? GL_BACK : GL_COLOR_ATTACHMENT0);
            glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, tex->data());
            tex->FlipY();
            outputSuccess = tex->Save(screenshotFilenames[outputIndex]);
         }
      }
      success = outputSuccess && success;
   }
   m_screenshotCallback(success);
}

void RenderDevice::SetBasicShaderScreenSpaceMatrices(const Matrix3D& matWorldViewProj)
{
   const Matrix3D identity = Matrix3D::MatrixIdentity();
   if (m_nEyes == 2)
   {
      struct
      {
         Matrix3D matWorld;
         Matrix3D matView[2];
         Matrix3D matWorldView[2];
         Matrix3D matWorldViewInverseTranspose[2];
         Matrix3D matWorldViewProj[2];
      } matrices;
      matrices.matWorld = identity;
      for (int eye = 0; eye < 2; eye++)
      {
         matrices.matView[eye] = identity;
         matrices.matWorldView[eye] = identity;
         matrices.matWorldViewInverseTranspose[eye] = identity;
         matrices.matWorldViewProj[eye] = matWorldViewProj;
      }
      m_basicShader->SetUniformBlock(ShaderUniform::basicMatrixBlock, &matrices.matWorld.m[0][0]);
   }
   else
   {
      struct
      {
         Matrix3D matWorld;
         Matrix3D matView;
         Matrix3D matWorldView;
         Matrix3D matWorldViewInverseTranspose;
         Matrix3D matWorldViewProj;
      } matrices;
      matrices.matWorld = identity;
      matrices.matView = identity;
      matrices.matWorldView = identity;
      matrices.matWorldViewInverseTranspose = identity;
      matrices.matWorldViewProj = matWorldViewProj;
      m_basicShader->SetUniformBlock(ShaderUniform::basicMatrixBlock, &matrices.matWorld.m[0][0]);
   }
}

#elif defined(ENABLE_DX9)
#include <DxErr.h>
#pragma comment(lib, "legacy_stdio_definitions.lib") //dxerr.lib needs this
static constexpr D3DVERTEXELEMENT9 VertexTexelElement[] = { { 0, 0 * sizeof(float), D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0 }, // pos
   { 0, 3 * sizeof(float), D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0 }, // tex0
   D3DDECL_END() };
static constexpr D3DVERTEXELEMENT9 VertexNormalTexelElement[] = { { 0, 0 * sizeof(float), D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0 }, // pos
   { 0, 3 * sizeof(float), D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_NORMAL, 0 }, // normal
   { 0, 6 * sizeof(float), D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0 }, // tex0
   D3DDECL_END() };
// Matches ImDrawVert (and VertexUI): 2D position, texcoords, packed RGBA color
static constexpr D3DVERTEXELEMENT9 VertexImGuiElement[] = { { 0, 0 * sizeof(float), D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0 }, // pos
   { 0, 2 * sizeof(float), D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0 }, // tex0
   { 0, 4 * sizeof(float), D3DDECLTYPE_UBYTE4N, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_COLOR, 0 }, // color
   D3DDECL_END() };

void RenderDevice::CaptureDX9Screenshot()
{
   assert(!m_screenshotFilename.empty());
   const vector<std::filesystem::path> screenshotFilenames = m_screenshotFilename;
   const vector<VPX::Window*> screenshotWindows = m_screenshotWindow;
   const vector<RenderTarget*> screenshotRenderTargets = m_screenshotRenderTarget;
   m_screenshotFilename.clear();
   m_screenshotWindow.clear();
   m_screenshotRenderTarget.clear();
   m_screenshotFrameDelay = 0;
   IDirect3DDevice9* pd3dDevice = GetCoreDevice();
   const auto captureOutput = [pd3dDevice](RenderTarget* captureTarget, const std::filesystem::path& screenshotFilename)
   {
      IDirect3DSurface9* const pSourceSurface = captureTarget == nullptr ? nullptr : captureTarget->GetCoreColorSurface();
      if (pSourceSurface == nullptr)
         return false;
      D3DSURFACE_DESC desc;
      pSourceSurface->GetDesc(&desc);
      LPDIRECT3DSURFACE9 pSurface = NULL;
      if (FAILED(pd3dDevice->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &pSurface, NULL)))
         return false;
      bool success = false;
      if (SUCCEEDED(pd3dDevice->GetRenderTargetData(pSourceSurface, pSurface)))
      {
         D3DLOCKED_RECT lockedRect;
         if (SUCCEEDED(pSurface->LockRect(&lockedRect, nullptr, D3DLOCK_READONLY)))
         {
            auto tex = BaseTexture::Create(desc.Width, desc.Height, BaseTexture::SRGBA);
            if (tex)
            {
               // Row by row: the locked surface rows may be padded (lockedRect.Pitch >= width * 4), the texture rows are not
               uint8_t* const __restrict bits = static_cast<uint8_t*>(tex->data());
               const uint8_t* const __restrict pixels = static_cast<const uint8_t*>(lockedRect.pBits);
               const size_t texPitch = tex->pitch();
               for (unsigned int i = 0; i < desc.Height; ++i)
               {
                  uint8_t* const row = bits + i * texPitch;
                  copy_bgra_rgba<true>(reinterpret_cast<unsigned int*>(row), reinterpret_cast<const unsigned int*>(pixels + (size_t)i * lockedRect.Pitch), desc.Width); // Backbuffer is BGRA
                  for (unsigned int j = 0; j < desc.Width; ++j)
                     row[j * 4 + 3] = 0xFF; // Make the image opaque
               }
               success = tex->Save(screenshotFilename);
            }
            pSurface->UnlockRect();
         }
      }
      pSurface->Release();
      return success;
   };
   bool success = true;
   for (size_t outputIndex = 0; outputIndex < screenshotFilenames.size(); outputIndex++)
   {
      RenderTarget* captureTarget = screenshotRenderTargets[outputIndex];
      if (captureTarget == nullptr && screenshotWindows[outputIndex] != nullptr)
         captureTarget = screenshotWindows[outputIndex]->GetBackBuffer();
      success = captureOutput(captureTarget, screenshotFilenames[outputIndex]) && success;
   }
   m_screenshotCallback(success);
}

#endif


////////////////////////////////////////////////////////////////////

RenderDeviceState::RenderDeviceState(RenderDevice* rd)
   : m_rd(rd)
   , m_uiShaderState(new ShaderState(m_rd->m_uiShader, m_rd->UseLowPrecision()))
   , m_basicShaderState(new ShaderState(m_rd->m_basicShader, m_rd->UseLowPrecision()))
   , m_DMDShaderState(new ShaderState(m_rd->m_DMDShader, m_rd->UseLowPrecision()))
   , m_FBShaderState(new ShaderState(m_rd->m_FBShader, m_rd->UseLowPrecision()))
   , m_flasherShaderState(new ShaderState(m_rd->m_flasherShader, m_rd->UseLowPrecision()))
   , m_lightShaderState(new ShaderState(m_rd->m_lightShader, m_rd->UseLowPrecision()))
   , m_ballShaderState(new ShaderState(m_rd->m_ballShader, m_rd->UseLowPrecision()))
   , m_stereoShaderState(m_rd->m_stereoShader ? new ShaderState(m_rd->m_stereoShader, m_rd->UseLowPrecision()) : nullptr)
{
}

RenderDeviceState::~RenderDeviceState()
{
   delete m_uiShaderState;
   delete m_basicShaderState;
   delete m_DMDShaderState;
   delete m_FBShaderState;
   delete m_flasherShaderState;
   delete m_lightShaderState;
   delete m_ballShaderState;
   delete m_stereoShaderState;
}

////////////////////////////////////////////////////////////////////

#if defined(ENABLE_BGFX)
// Human-readable name for a bgfx renderer type. Index bgfx::RendererType::Count maps to "Default"
// (let bgfx auto-select the platform default). Keep aligned with the bgfx::RendererType enum.
static const string& bgfxRendererName(const bgfx::RendererType::Enum type)
{
   // One entry per bgfx::RendererType, plus a trailing "Default" for RendererType::Count (auto-select).
   static const string names[]
      = { "Noop"s, "Agc"s, "Direct3D11"s, "Direct3D12"s, "Gnm"s, "Metal"s, "Nvn"s, "OpenGLES"s, "OpenGL"s, "Vulkan"s, "WebGPU"s, "Default"s };
   static_assert(std::size(names) == bgfx::RendererType::Count + 1,
      "bgfxRendererName is out of sync with bgfx::RendererType - add/remove a name when bgfx changes its renderer list");
   return names[type];
}

string RenderDevice::GetDefaultBackendInUse() const
{
   return m_defaultBackendRequested ? bgfxRendererName(bgfx::getRendererType()) : string();
}

std::vector<std::string> RenderDevice::GetSelectableBackendNames()
{
   bgfx::RendererType::Enum supported[bgfx::RendererType::Count];
   const int n = bgfx::getSupportedRenderers(bgfx::RendererType::Count, supported);
   std::vector<std::string> result;
   for (int i = 0; i < n; ++i)
   {
      const bgfx::RendererType::Enum renderer = supported[i];
      if (renderer == bgfx::RendererType::Noop || renderer == bgfx::RendererType::WebGPU)
         continue; // no-op / web backend, not a usable desktop choice
      result.push_back(bgfxRendererName(renderer));
   }
   return result;
}
#endif

RenderDevice::RenderDevice(
   VPX::Window* const wnd, const bool isStereo, const bool isAnaglyph, const bool isVR, const bool useNvidiaApi, const bool compressTextures, int nMSAASamples, VideoSyncMode& syncMode)
   : m_texMan(*this)
   , m_compressTextures(compressTextures)
   , m_nEyes(isStereo ? 2 : 1)
   , m_isAnaglyph(isAnaglyph)
   , m_isVR(isVR)
{
#ifdef ENABLE_BGFX
   m_screenshotProcessPool = std::make_unique<progschj::ThreadPool>(std::clamp(std::thread::hardware_concurrency(), 2u, 4u));
#endif

   // Main render target (playfield window or VR target)
   m_outputWnd.push_back(wnd);
   VPX::Window* swapchainWnd = wnd;

   // Create the desktop display in the render device as it holds the desktop swapchain (not really clean and should be refactored for all windows to be added/removed by the client)
   // It is configured as the playfield display: all of its settings come from the playfield window properties
   if (isVR && !g_isAndroid)
   {
      VPX::Window* desktopWnd
         = VPX::Window::GetOrCreate("Visual Pinball Desktop Display"s, g_settingsService.GetActiveSettings(), VPXWindowId::VPXWINDOW_Playfield, false, 0, 0, false, true);
#ifdef ENABLE_BGFX
      // Color and depth format are likely wrong => use the ones selected by the OpenXR backend
      RenderTarget* backbuffer = new RenderTarget(this, SurfaceType::RT_DEFAULT, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, bgfx::TextureFormat::RGBA8, BGFX_INVALID_HANDLE,
         bgfx::TextureFormat::D32F, "BackBuffer", desktopWnd->GetPixelWidth(), desktopWnd->GetPixelHeight(), colorFormat::RGBA8);
#else
      RenderTarget* backbuffer = new RenderTarget(this, SurfaceType::RT_DEFAULT, desktopWnd->GetPixelWidth(), desktopWnd->GetPixelHeight(), colorFormat::RGBA8);
#endif
      desktopWnd->SetBackBuffer(backbuffer);
      desktopWnd->Show();
      if (g_pplayer->m_playMode == Player::PlayMode::Play)
         desktopWnd->RaiseAndFocus();
      m_outputWnd.push_back(desktopWnd);
      swapchainWnd = desktopWnd;
   }

   assert(!isVR || m_nEyes == 2);

   #if defined(ENABLE_DX9)
      m_useNvidiaApi = useNvidiaApi;
      m_INTZ_support = false;
      NVAPIinit = false;
   #endif

   #if !defined(__STANDALONE__) && !defined(ENABLE_BGFX)
      BOOL dwm = 0;
      DwmIsCompositionEnabled(&dwm);
      m_dwm_enabled = !!dwm;
   #endif

   assert(g_pplayer != nullptr); // Player must be created to give access to the output window

   // 0 means disable limiting of draw-ahead queue
   int maxPrerenderedFrames = isVR ? 0 : g_settingsService.GetActiveSettings().GetPlayer_MaxPrerenderedFrames();

#if defined(ENABLE_BGFX)
   m_hdrOutputMode = g_settingsService.GetActiveSettings().GetPlayer_HDROutputColorSpace();
   m_colorManagedSDR = g_settingsService.GetActiveSettings().GetPlayer_ColorManagedSDR();
   m_hdrAncillaryWindows = g_settingsService.GetActiveSettings().GetPlayer_HDRAncillaryWindows();

   ///////////////////////////////////
   // BGFX device initialization
   bgfx::Init init;

   // Adaptive VSync is not implemented for BGFX
   if (syncMode == VideoSyncMode::VSM_ADAPTIVE_VSYNC)
      syncMode = VideoSyncMode::VSM_VSYNC;
   
   // Select backend
   const string& gfxBackend = g_settingsService.GetActiveSettings().GetPlayer_GfxBackend();
   bgfx::RendererType::Enum supportedRenderers[bgfx::RendererType::Count];
   const int nRendererSupported = bgfx::getSupportedRenderers(bgfx::RendererType::Count, supportedRenderers);
   init.type = bgfx::RendererType::Count; // Tells BGFX to select the default backend for the running platform
   bool backendMatched = false;
   for (int i = 0; i < nRendererSupported; ++i)
      if (gfxBackend == bgfxRendererName(supportedRenderers[i]))
      {
         init.type = supportedRenderers[i];
         backendMatched = true;
      }
   // Valid GfxBackend values: 'Default' (let BGFX auto-select the platform default) plus the backends
   // usable on this platform (same list as the in-game graphics settings).
   string validBackends = "Default"s;
   for (const string& name : GetSelectableBackendNames())
      validBackends += ", " + name;
   // The setting is case sensitive and an unknown/unsupported value silently falls back to the platform
   // default, so warn rather than leave the user guessing (e.g. 'opengl' instead of 'OpenGL').
   if (!backendMatched && !gfxBackend.empty() && gfxBackend != "Default") {
      PLOGW << "Ignoring unknown or unsupported graphics backend '" << gfxBackend << "' (case sensitive), using platform default. Valid values: " << validBackends;
   }
   if (init.type == bgfx::RendererType::Noop)
      init.type = bgfx::RendererType::Count;
   m_defaultBackendRequested = init.type == bgfx::RendererType::Count;
   if (g_pplayer->m_vrDevice == nullptr)
   {
      // Requested only: BGFX may fall back to another backend if the requested one cannot initialize. The
      // backend actually selected is logged from the render thread once BGFX is initialized ("BGFX
      // initialized using ... backend").
      PLOGI << "Requested graphics backend: " << (init.type == bgfx::RendererType::Count ? "Default (auto-selected by BGFX)"s : bgfxRendererName(init.type))
            << " (valid values: " << validBackends << ')';
   }

   init.callback = &s_bgfxCallback;
   init.fallback = true;
   init.swapChain.width = swapchainWnd->GetPixelWidth();
   init.swapChain.height = swapchainWnd->GetPixelHeight();
   init.platformData.context = nullptr;
   #if BX_PLATFORM_LINUX || BX_PLATFORM_BSD
   if (SDL_GetCurrentVideoDriver() == "x11"sv) {
      init.swapChain.ndt = SDL_GetPointerProperty(SDL_GetWindowProperties(swapchainWnd->GetCore()), SDL_PROP_WINDOW_X11_DISPLAY_POINTER, NULL);
      init.swapChain.nwh = (void*)SDL_GetNumberProperty(SDL_GetWindowProperties(swapchainWnd->GetCore()), SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
   }
   else if (SDL_GetCurrentVideoDriver() == "wayland"sv) {
      init.platformData.type = bgfx::NativeWindowHandleType::Wayland;
      init.swapChain.ndt = SDL_GetPointerProperty(SDL_GetWindowProperties(swapchainWnd->GetCore()), SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, NULL);
      init.swapChain.nwh = SDL_GetPointerProperty(SDL_GetWindowProperties(swapchainWnd->GetCore()), SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, NULL);
   }
   #elif BX_PLATFORM_OSX
   {
      // The window is shared between player sessions: reuse its renderer (creating a second one fails)
      SDL_Renderer* renderer = SDL_GetRenderer(swapchainWnd->GetCore());
      if (renderer == nullptr)
         renderer = SDL_CreateRenderer(swapchainWnd->GetCore(), "Metal");
      init.swapChain.nwh = SDL_GetRenderMetalLayer(renderer);
   }
   #elif BX_PLATFORM_IOS
   init.swapChain.nwh = VPinballLib::VPinballLib::Instance().GetMetalLayer();
   #elif BX_PLATFORM_ANDROID
   init.swapChain.nwh = SDL_GetPointerProperty(SDL_GetWindowProperties(swapchainWnd->GetCore()), SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, NULL);
   #elif BX_PLATFORM_WINDOWS
   init.swapChain.nwh = swapchainWnd->GetNativeHWND();
   #elif BX_PLATFORM_STEAMLINK
   init.swapChain.ndt = wmInfo.info.vivante.display;
   init.swapChain.nwh = wmInfo.info.vivante.window;
   #elif BX_PLATFORM_EMSCRIPTEN
   init.swapChain.nwh = (void*)"#canvas";
   #endif // BX_PLATFORM_
   #ifdef DEBUG
   // Disable Direct3D12 debug layer as it crashes on some NVIDIA drivers
   init.debug = true && (init.type != bgfx::RendererType::Direct3D12);
   //init.profile = true;
   #endif

   ResetActiveView();

   m_frameMutex.lock();
   m_renderDeviceAlive = true;
   // On Emscripten, the render thread owns the canvas (transferred as an OffscreenCanvas) since it is the one creating the WebGPU surface
   RenderThreadHost::Get().Run([this, init] { RenderThread(this, init); });
   while (!m_rendererInitialized.try_acquire())
   {
      g_pplayer->ProcessOSMessages(false);
#ifdef __EMSCRIPTEN__
      emscripten_sleep(1);
#else
      Sleep(0);
#endif
   }
   m_useLowPrecision = bgfx::getRendererType() == bgfx::RendererType::OpenGLES;

#elif defined(ENABLE_OPENGL)
   ///////////////////////////////////
   // OpenGL device initialization
   const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(m_outputWnd[0]->GetCore()));
   if (mode == nullptr)
   {
      ShowError("Failed to setup OpenGL context");
      exit(-1);
   }
   colorFormat back_buffer_format;
   switch (mode->format)
   {
   case SDL_PIXELFORMAT_RGB565: back_buffer_format = colorFormat::RGB5; break;
   case SDL_PIXELFORMAT_XRGB8888: back_buffer_format = colorFormat::RGB8; break;
   case SDL_PIXELFORMAT_ARGB8888: back_buffer_format = colorFormat::RGBA8; break;
   case SDL_PIXELFORMAT_ARGB2101010: back_buffer_format = colorFormat::RGBA10; break;
   #ifdef __OPENGLES__
   case SDL_PIXELFORMAT_ABGR8888: back_buffer_format = colorFormat::RGBA8; break;
   case SDL_PIXELFORMAT_RGBX8888: back_buffer_format = colorFormat::RGBA8; break;
   case SDL_PIXELFORMAT_RGBA8888: back_buffer_format = colorFormat::RGBA8; break;
   #endif
   default:
   {
      ShowError("Invalid Output format: " + std::to_string(mode->format));
      exit(-1);
   }
   }

   memset(m_samplerStateCache, 0, sizeof(m_samplerStateCache));

   #if defined(__OPENGLES__) || (defined(__APPLE__) && (defined(TARGET_OS_IOS) && TARGET_OS_IOS))
   m_useLowPrecision = true;
   #else
   m_useLowPrecision = false;
   #endif

   // FIXME We only set bit depth for fullscreen desktop modes (otherwise, use the desktop bit depth)
   int channelDepth = m_outputWnd[0]->GetBitDepth() == 32 ?  8 :
                      m_outputWnd[0]->GetBitDepth() == 30 ? 10 :
                                                             5;
   if (m_outputWnd[0]->GetWindowMode() == VPX::Window::WindowMode::ExclusiveFullscreen)
   {
      SDL_GL_SetAttribute(SDL_GL_RED_SIZE, channelDepth);
      SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, channelDepth);
      SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, channelDepth);
      SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 0);
      SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
   }

   // Multisampling is performed on the offscreen buffers, not the window framebuffer
   SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 0);
   SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 0);

   #ifndef __OPENGLES__
      #if defined(__APPLE__) && defined(TARGET_OS_MAC)
         SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
         SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
         SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
         SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
      #else
         SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
         //This would enforce a 4.1 context, disabling all recent features (storage buffers, debug information,...)
         //SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
         //SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
      #endif
   #else
      SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
      SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
      SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
   #endif

   SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

   m_sdl_context = SDL_GL_CreateContext(m_outputWnd[0]->GetCore());

   SDL_GL_MakeCurrent(m_outputWnd[0]->GetCore(), m_sdl_context);

   #ifndef __OPENGLES__
   if (!gladLoadGL((GLADloadfunc)SDL_GL_GetProcAddress))
   #else
   if (!gladLoadGLES2((GLADloadfunc)SDL_GL_GetProcAddress))
   #endif
   {
      ShowError("Glad failed");
      exit(-1);
   }

   #ifdef __STANDALONE__
   unsigned int num_exts_i = 0;
   glad_glGetIntegerv(GL_NUM_EXTENSIONS, (int*) &num_exts_i);
   PLOGD.printf("%d extensions available", num_exts_i);
   for(int index = 0; index < num_exts_i; index++) {
      PLOGD << glad_glGetStringi(GL_EXTENSIONS, index);
   }
   #ifdef __OPENGLES__
   int range[2];
   int precision;
   glGetShaderPrecisionFormat(GL_VERTEX_SHADER, GL_HIGH_FLOAT, range, &precision);
   PLOGD.printf("Vertex shader high precision float range: %d %d precision: %d", range[0], range[1], precision);
   glGetShaderPrecisionFormat(GL_FRAGMENT_SHADER, GL_HIGH_FLOAT, range, &precision);
   PLOGD.printf("Fragment shader high precision float range: %d %d precision: %d", range[0], range[1], precision);
   #endif
   #endif

   const char* renderer = (char*)glGetString(GL_RENDERER);
   const char* vendor = (char*)glGetString(GL_VENDOR);
   if (renderer)
      m_GPU_name = renderer;
   if (vendor)
      m_driver_name = vendor;

   int gl_majorVersion = 0;
   int gl_minorVersion = 0;
   glGetIntegerv(GL_MAJOR_VERSION, &gl_majorVersion);
   glGetIntegerv(GL_MINOR_VERSION, &gl_minorVersion);

   #ifndef __STANDALONE__
   if (gl_majorVersion < 4 || (gl_majorVersion == 4 && gl_minorVersion < 3))
   {
      const string errorMsg = "Your graphics card only supports OpenGL " + std::to_string(gl_majorVersion) + '.' + std::to_string(gl_minorVersion) + ", but VPX requires OpenGL 4.3 or newer.";
      ShowError(errorMsg);
      exit(-1);
   }
   #endif

   m_driver_name += "(OpenGL " + std::to_string(gl_majorVersion) + '.' + std::to_string(gl_minorVersion) + ')';

   m_GLversion = gl_majorVersion * 100 + gl_minorVersion;

   // Enable debugging layer of OpenGL
   #if defined(_DEBUG) && !defined(__OPENGLES__)
   glEnable(GL_DEBUG_OUTPUT); // on its own is the 'fast' version
   //glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS); // callback is in sync with errors, so a breakpoint can be placed on the callback in order to get a stacktrace for the GL error
   if (glad_glDebugMessageCallback)
   {
      glDebugMessageCallback(GLDebugMessageCallback, nullptr);
   }
   #endif
   #if 0
   glDebugMessageControl(GL_DONT_CARE, GL_DONT_CARE, GL_DONT_CARE, 0, nullptr, GL_FALSE); // disable all
   glDebugMessageControl(GL_DEBUG_SOURCE_API, GL_DEBUG_TYPE_ERROR, GL_DONT_CARE, 0, nullptr, GL_TRUE); // enable only errors
   #endif

   // Flip scheduling: 0 for immediate, 1 for synchronized with the vertical retrace, -1 for adaptive vsync (i.e. synchronized on vsync except for late frame)
   switch (syncMode)
   {
   case VideoSyncMode::VSM_NONE: SDL_GL_SetSwapInterval(0); break;
   case VideoSyncMode::VSM_VSYNC: SDL_GL_SetSwapInterval(1); break;
   case VideoSyncMode::VSM_ADAPTIVE_VSYNC: SDL_GL_SetSwapInterval(-1); break;
   case VideoSyncMode::VSM_FRAME_PACING: SDL_GL_SetSwapInterval(0); break;
   default: break;
   }

   m_maxaniso = 0;
   glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &m_maxaniso);
   int max_frag_unit, max_combined_unit;
   glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &max_frag_unit);
   glGetIntegerv(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, &max_combined_unit);
   int n_tex_units = min(max_frag_unit, max_combined_unit);
   for (int i = 0; i < n_tex_units; i++)
   {
      Sampler::SamplerBinding* binding = new Sampler::SamplerBinding();
      binding->unit = i;
      binding->use_rank = i;
      binding->sampler = nullptr;
      binding->filter = SamplerFilter::SF_UNDEFINED;
      binding->clamp_u = SamplerAddressMode::SA_UNDEFINED;
      binding->clamp_v = SamplerAddressMode::SA_UNDEFINED;
      m_samplerBindings.push_back(binding);
   }

   SetRenderState(RenderState::ZFUNC, RenderState::Z_LESSEQUAL);

   // Retrieve a reference to the back buffer.
   wnd->SetBackBuffer(new RenderTarget(this, SurfaceType::RT_DEFAULT, wnd->GetWidth(), wnd->GetHeight(), back_buffer_format));

#elif defined(ENABLE_DX9)
   ///////////////////////////////////
   // DirectX 9 device initialization

   m_pD3DEx = nullptr;
   m_pD3DDeviceEx = nullptr;

   m_useLowPrecision = false;

   HRESULT hr = Direct3DCreate9Ex(D3D_SDK_VERSION, &m_pD3DEx);
   if (FAILED(hr) || (m_pD3DEx == nullptr))
   {
      ShowError("Could not create D3D9Ex object.");
      throw 0;
   }
   m_pD3DEx->QueryInterface(__uuidof(IDirect3D9), reinterpret_cast<void**>(&m_pD3D));

   constexpr UINT adapterId = D3DADAPTER_DEFAULT;

   D3DADAPTER_IDENTIFIER9 adapterInfo;
   if (SUCCEEDED(m_pD3DEx->GetAdapterIdentifier(adapterId, 0, &adapterInfo)))
   {
      m_GPU_name = adapterInfo.Description;
      m_driver_name = adapterInfo.Driver;
   }

   constexpr D3DDEVTYPE devtype = D3DDEVTYPE_HAL;
   D3DCAPS9 caps;
   m_pD3D->GetDeviceCaps(adapterId, devtype, &caps);

    // check which parameters can be used for anisotropic filter
    m_mag_aniso = (caps.TextureFilterCaps & D3DPTFILTERCAPS_MAGFANISOTROPIC) != 0;
    m_maxaniso = caps.MaxAnisotropy;
    memset(m_bound_filter, 0xCC, TEXTURESET_STATE_CACHE_SIZE * sizeof(SamplerFilter));
    memset(m_bound_clampu, 0xCC, TEXTURESET_STATE_CACHE_SIZE * sizeof(SamplerAddressMode));
    memset(m_bound_clampv, 0xCC, TEXTURESET_STATE_CACHE_SIZE * sizeof(SamplerAddressMode));

    if (((caps.TextureCaps & D3DPTEXTURECAPS_NONPOW2CONDITIONAL) != 0) || ((caps.TextureCaps & D3DPTEXTURECAPS_POW2) != 0))
        ShowError("D3D device does only support power of 2 textures");

    // get the current display format
    D3DFORMAT format;
    if (m_outputWnd[0]->GetWindowMode() != VPX::Window::WindowMode::ExclusiveFullscreen)
    {
       D3DDISPLAYMODE mode;
       CHECKD3D(m_pD3D->GetAdapterDisplayMode(adapterId, &mode));
       format = mode.Format;
    }
    else
    {
       format = m_outputWnd[0]->GetBitDepth() == 32 ? D3DFMT_X8R8G8B8 :
                m_outputWnd[0]->GetBitDepth() == 30 ? D3DFMT_A2R10G10B10 :
                                                      D3DFMT_R5G6B5;
    }
    colorFormat back_buffer_format;
    switch (format)
    {
    case D3DFMT_R5G6B5: back_buffer_format = colorFormat::RGB5; break;
    case D3DFMT_X8R8G8B8: back_buffer_format = colorFormat::RGB8; break;
    case D3DFMT_A8R8G8B8: back_buffer_format = colorFormat::RGBA8; break;
    case D3DFMT_A2R10G10B10: back_buffer_format = colorFormat::RGBA10; break;
    default:
    {
        ShowError("Invalid Output format: " + std::to_string(format));
        exit(-1);
    }
    }

    D3DPRESENT_PARAMETERS params;
    params.BackBufferWidth = wnd->GetWidth();
    params.BackBufferHeight = wnd->GetHeight();
    params.BackBufferFormat = format;
    params.BackBufferCount = 1;
    params.MultiSampleType = D3DMULTISAMPLE_NONE;
    params.MultiSampleQuality = 0;
    params.SwapEffect = D3DSWAPEFFECT_DISCARD;
    params.hDeviceWindow = m_outputWnd[0]->GetNativeHWND();
    params.Windowed = m_outputWnd[0]->GetWindowMode() != VPX::Window::WindowMode::ExclusiveFullscreen;
    params.EnableAutoDepthStencil = FALSE;
    params.AutoDepthStencilFormat = D3DFMT_UNKNOWN; // ignored
    params.Flags = /*fullscreen ? D3DPRESENTFLAG_LOCKABLE_BACKBUFFER :*/ /*(stereo3D ?*/ 0 /*: D3DPRESENTFLAG_DISCARD_DEPTHSTENCIL)*/
       ; // D3DPRESENTFLAG_LOCKABLE_BACKBUFFER only needed for SetDialogBoxMode() below, but makes rendering slower on some systems :/
    params.FullScreen_RefreshRateInHz = m_outputWnd[0]->GetWindowMode() == VPX::Window::WindowMode::ExclusiveFullscreen ? (UINT)m_outputWnd[0]->GetRefreshRate() : 0;
    params.PresentationInterval = syncMode == VideoSyncMode::VSM_VSYNC ? D3DPRESENT_INTERVAL_ONE : D3DPRESENT_INTERVAL_IMMEDIATE;

   // check if our HDR texture format supports/does sRGB conversion on texture reads, which must NOT be the case as we always set SRGBTexture=true independent of the format!
   hr = m_pD3D->CheckDeviceFormat(adapterId, devtype, params.BackBufferFormat, D3DUSAGE_QUERY_SRGBREAD, D3DRTYPE_TEXTURE, (D3DFORMAT)colorFormat::RGBA32F);
   if (SUCCEEDED(hr))
      ShowError("D3D device does support D3DFMT_A32B32G32R32F SRGBTexture reads (which leads to wrong tex colors)");
   // now the same for our LDR/8bit texture format the other way round
   hr = m_pD3D->CheckDeviceFormat(adapterId, devtype, params.BackBufferFormat, D3DUSAGE_QUERY_SRGBREAD, D3DRTYPE_TEXTURE, (D3DFORMAT)colorFormat::RGBA8);
   if (!SUCCEEDED(hr))
      ShowError("D3D device does not support D3DFMT_A8R8G8B8 SRGBTexture reads (which leads to wrong tex colors)");

   // check if auto generation of mipmaps can be used, otherwise will be done via d3dx
   m_autogen_mipmap = (caps.Caps2 & D3DCAPS2_CANAUTOGENMIPMAP) != 0;
   if (m_autogen_mipmap)
      m_autogen_mipmap = (m_pD3D->CheckDeviceFormat(adapterId, devtype, params.BackBufferFormat, textureUsage::AUTOMIPMAP, D3DRTYPE_TEXTURE, (D3DFORMAT)colorFormat::RGBA8) == D3D_OK);

   //m_autogen_mipmap = false; //!! could be done to support correct sRGB/gamma correct generation of mipmaps which is not possible with auto gen mipmap in DX9! at the moment disabled, as the sRGB software path is super slow for similar mipmap filter quality

   #ifndef DISABLE_FORCE_NVIDIA_OPTIMUS
   if (!NVAPIinit && NvAPI_Initialize() == NVAPI_OK)
      NVAPIinit = true;
   #endif

   // Determine if INTZ is supported
   m_INTZ_support = (m_pD3D->CheckDeviceFormat(adapterId, devtype, params.BackBufferFormat, D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_TEXTURE, ((D3DFORMAT)(MAKEFOURCC('I','N','T','Z'))))) == D3D_OK;

   // check if requested MSAA is possible
   DWORD MultiSampleQualityLevels;
   if (!SUCCEEDED(m_pD3D->CheckDeviceMultiSampleType(adapterId,
      devtype, params.BackBufferFormat,
      params.Windowed, params.MultiSampleType, &MultiSampleQualityLevels)))
   {
      ShowError("D3D device does not support this MultiSampleType");
      params.MultiSampleType = D3DMULTISAMPLE_NONE;
      params.MultiSampleQuality = 0;
   }
   else
      params.MultiSampleQuality = min(params.MultiSampleQuality, MultiSampleQualityLevels);

   const bool softwareVP = g_settingsService.GetActiveSettings().GetPlayer_SoftwareVertexProcessing();
   const DWORD flags = softwareVP ? D3DCREATE_SOFTWARE_VERTEXPROCESSING : D3DCREATE_HARDWARE_VERTEXPROCESSING;

   // Create the D3Dex device. This optionally goes to the proper fullscreen mode.
   // It also creates the default swap chain (front and back buffer).
   {
      D3DDISPLAYMODEEX mode;
      mode.Size = sizeof(D3DDISPLAYMODEEX);
      if (m_outputWnd[0]->GetWindowMode() == VPX::Window::WindowMode::ExclusiveFullscreen)
      {
         mode.Format = params.BackBufferFormat;
         mode.Width = params.BackBufferWidth;
         mode.Height = params.BackBufferHeight;
         mode.RefreshRate = params.FullScreen_RefreshRateInHz;
         mode.ScanLineOrdering = D3DSCANLINEORDERING_PROGRESSIVE;
      }

      hr = m_pD3DEx->CreateDeviceEx(
         adapterId,
         devtype, m_outputWnd[0]->GetNativeHWND(),
         flags /*| D3DCREATE_PUREDEVICE*/,
         &params,
         m_outputWnd[0]->GetWindowMode() == VPX::Window::WindowMode::ExclusiveFullscreen ? &mode : nullptr,
         &m_pD3DDeviceEx);
      if (FAILED(hr))
      {
         if (m_outputWnd[0]->GetWindowMode() == VPX::Window::WindowMode::ExclusiveFullscreen)
         {
            const int result = GetSystemMetrics(SM_REMOTESESSION);
            const bool isRemoteSession = (result != 0);
            if (isRemoteSession)
               ShowError("Try disabling exclusive Fullscreen Mode for Remote Desktop Connections");
         }
         ReportFatalError(hr, __FILE__, __LINE__);
      }

      m_pD3DDeviceEx->QueryInterface(__uuidof(IDirect3DDevice9), reinterpret_cast<void**>(&m_pD3DDevice));

      // Get the display mode so that we can report back the actual refresh rate.
      // Not done anymore as the refresh rate is validated before creation
      // CHECKD3D(m_pD3DDeviceEx->GetDisplayModeEx(0, &mode, nullptr)); //!! what is the actual correct value for the swapchain here?
      // refreshrate = mode.RefreshRate;
   }

   if (maxPrerenderedFrames > 0 && maxPrerenderedFrames <= 20)
   {
      CHECKD3D(m_pD3DDeviceEx->SetMaximumFrameLatency(maxPrerenderedFrames));
   }

   // Retrieve a reference to the back buffer.
   wnd->SetBackBuffer(new RenderTarget(this, SurfaceType::RT_DEFAULT, wnd->GetWidth(), wnd->GetHeight(), back_buffer_format));

   /*if (m_outputWnd[0]->GetWindowMode() == WindowMode::ExclusiveFullscreen)
       hr = m_pD3DDevice->SetDialogBoxMode(TRUE);*/ // needs D3DPRESENTFLAG_LOCKABLE_BACKBUFFER, but makes rendering slower on some systems :/
#endif

   // Substitute for anything that has no valid texture to upload (e.g. out of mem):
   // An 8x8 magenta checker tex to be recognizable however far it gets stretched. Should even this fail, the machine is completely out of memory
   m_fallbackTexture = BaseTexture::Create(8, 8, BaseTexture::Format::SRGBA);
   if (m_fallbackTexture == nullptr)
      ReportError("Fatal Error: unable to create the fallback texture!"s, -1, __FILE__, __LINE__);
   else
   {
      uint32_t* const __restrict texels = static_cast<uint32_t*>(m_fallbackTexture->data());
      for (unsigned int i = 0; i < 8u * 8u; ++i)
         texels[i] = ((i ^ (i >> 3u)) & 1u) ? 0xFFFF00FFu : 0xFF400040u;
   }

   // Create default texture
   {
      std::shared_ptr<BaseTexture> surf = BaseTexture::Create(1, 1, BaseTexture::Format::RGBA);
      if (surf)
         memset(surf->data(), 0, 4);
      m_nullTexture = std::make_shared<Sampler>(this, "Null"s, OrFallback(surf), false);
   }

   // create default vertex declarations for shaders
   #if defined(ENABLE_BGFX)
   m_pVertexTexelDeclaration = new bgfx::VertexLayout; // TODO remove Pos/TexCoord format and only use one Pos/Normal/TexCoord
   m_pVertexTexelDeclaration->begin()
      .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
      .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
      .end();
   m_pVertexNormalTexelDeclaration = new bgfx::VertexLayout;
   m_pVertexNormalTexelDeclaration->begin()
      .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
      .add(bgfx::Attrib::Normal, 3, bgfx::AttribType::Float)
      .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
      .end();
   // Matches ImDrawVert (and VertexUI): 2D position, texcoords, packed RGBA color normalized to [0,1]
   m_pVertexImGuiDeclaration = new bgfx::VertexLayout;
   m_pVertexImGuiDeclaration->begin()
      .add(bgfx::Attrib::Position, 2, bgfx::AttribType::Float)
      .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
      .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
      .end();
#elif defined(ENABLE_DX9)
   CHECKD3D(m_pD3DDevice->CreateVertexDeclaration(VertexTexelElement, &m_pVertexTexelDeclaration));
   CHECKD3D(m_pD3DDevice->CreateVertexDeclaration(VertexNormalTexelElement, &m_pVertexNormalTexelDeclaration));
   CHECKD3D(m_pD3DDevice->CreateVertexDeclaration(VertexImGuiElement, &m_pVertexImGuiDeclaration));
#endif

   // Vertex buffers
   static constexpr float verts[4 * 5] =
   {
       1.0f,  1.0f, 0.0f, 1.0f, 0.0f,
      -1.0f,  1.0f, 0.0f, 0.0f, 0.0f,
       1.0f, -1.0f, 0.0f, 1.0f, 1.0f,
      -1.0f, -1.0f, 0.0f, 0.0f, 1.0f
   };
   std::shared_ptr<VertexBuffer> quadVertexBuffer = std::make_shared<VertexBuffer>(this, 4, verts, false, VertexFormat::VF_POS_TEX);
   m_quadMeshBuffer = std::make_shared<MeshBuffer>("Fullscreen Quad"s, quadVertexBuffer);

   #if defined(ENABLE_OPENGL)
   std::shared_ptr<VertexBuffer> quadPNTDynVertexBuffer = std::make_shared<VertexBuffer>(this, 4, nullptr, true, VertexFormat::VF_POS_NORMAL_TEX);
   m_quadPNTDynMeshBuffer = std::make_shared<MeshBuffer>(quadPNTDynVertexBuffer);

   std::shared_ptr<VertexBuffer> quadPTDynVertexBuffer = std::make_shared<VertexBuffer>(this, 4, nullptr, true, VertexFormat::VF_POS_TEX);
   m_quadPTDynMeshBuffer = std::make_shared<MeshBuffer>(quadPTDynVertexBuffer);
   #endif

   // Force applying a defined initial render state
   m_current_renderstate.m_state = (~m_renderstate.m_state) & ((1 << 21) - 1);
   m_current_renderstate.m_depthBias = m_renderstate.m_depthBias - 1.0f;
   ApplyRenderStates();
   
   // Ensure we have a VSync source for frame pacing
   bool hasVSync = false;
   #if !defined(__STANDALONE__) && !defined(ENABLE_BGFX)
      if (m_dwm_enabled)
      {
         PLOGI << "VSync source set to Windows Desktop compositor (DwmFlush)";
         hasVSync = true;
      }
   #endif
   #if defined(ENABLE_DX9)
      else
      {
         PLOGI << "VSync source set to DX9Ex WaitForBlank";
         hasVSync = true;
      }
   #elif defined(ENABLE_OPENGL) && !defined(__STANDALONE__)
      // DXGI VSync source (Windows 7+, only used for Win32 SDL with OpenGL)
      else if (syncMode == VideoSyncMode::VSM_FRAME_PACING)
      {
         DXGIRegistry::Output* out = m_DXGIRegistry.GetForWindow(m_outputWnd[0]->GetNativeHWND());
         if (out != nullptr)
            m_DXGIOutput = out->m_Output;
         if (m_DXGIOutput != nullptr)
         {
            PLOGI << "VSync source set to DXGI WaitForBlank";
            hasVSync = true;
         }
      }
   #elif defined(ENABLE_BGFX)
      // BGFX implements frame pacing by monitoring frames in flight (instead of relying on a VSync source)
      hasVSync = true;
   #endif
   
   if (syncMode == VideoSyncMode::VSM_FRAME_PACING && !hasVSync)
   {
      // This may happen on some old config where DWM is disabled
      ShowError("Failed to create the synchronization device.\r\nSynchronization switched to adaptive sync.");
      PLOGE << "Failed to create the synchronization device for frame pacing. Synchronization switched to adaptive sync.";
      syncMode = VideoSyncMode::VSM_ADAPTIVE_VSYNC;
      #if defined(ENABLE_OPENGL)
      SDL_GL_SetSwapInterval(-1);
      #endif
   }

   m_uiShader = new Shader(this, Shader::UI_SHADER, m_nEyes == 2);
   m_basicShader = new Shader(this, Shader::BASIC_SHADER, m_nEyes == 2);
   m_ballShader = new Shader(this, Shader::BALL_SHADER, m_nEyes == 2);
   m_DMDShader = new Shader(this, Shader::DMD_SHADER, m_nEyes == 2);
   m_flasherShader = new Shader(this, Shader::FLASHER_SHADER, m_nEyes == 2);
   m_lightShader = new Shader(this, Shader::LIGHT_SHADER, m_nEyes == 2);
   m_stereoShader = m_nEyes == 2 ? new Shader(this, Shader::STEREO_SHADER, true) : nullptr;
   m_FBShader = new Shader(this, Shader::POSTPROCESS_SHADER, m_nEyes == 2);

   if ((m_stereoShader != nullptr && m_stereoShader->HasError()) || m_basicShader->HasError() || m_ballShader->HasError() || m_DMDShader->HasError() || m_FBShader->HasError()
      || m_flasherShader->HasError() || m_lightShader->HasError())
   {
      ReportError("Fatal Error: shader compilation failed!"s, -1, __FILE__, __LINE__);
      throw(-1);
   }

   // Initialize uniform to default value
   m_basicShader->SetVector(ShaderUniform::staticColor_Alpha, 1.0f, 1.0f, 1.0f, 1.0f); // No tinting
   // FIXME XR
   #ifndef ENABLE_XR
   m_DMDShader->SetFloat(ShaderUniform::alphaTestValue, 1.0f); // No alpha clipping
   #endif

   #if !defined(__OPENGLES__)
      // Always load the (small) SMAA textures since SMAA can be toggled at runtime through the live UI
      UploadAndSetSMAATextures();
   #endif

   m_renderFrame = std::make_unique<RenderFrame>(this);
}

RenderDevice::~RenderDevice()
{
   // Wait for the asynchronous vertical blank waits (at most a frame), which write to this device
   while (m_pendingVSyncWaits > 0)
      std::this_thread::yield();

   #if defined(ENABLE_BGFX)
      // Suspend rendering before deleting anything that could be used
      m_renderDeviceAlive = false;
      m_frameReadySem.release();
      // Wait for the render thread to actually leave its render loop: it may still be mid-frame (using the
      // shaders, meshes and textures freed below) since it only re-checks m_renderDeviceAlive between frames
      m_renderThreadStopped.acquire();
      if (m_screenshotProcessPool)
      {
         m_screenshotProcessPool->wait_until_nothing_in_flight();
         m_screenshotProcessPool.reset();
      }
#endif

      m_quadMeshBuffer = nullptr;

#if defined(ENABLE_DX9)
      m_pD3DDevice->SetStreamSource(0, nullptr, 0, 0);
      m_pD3DDevice->SetIndices(nullptr);
      m_pD3DDevice->SetVertexShader(nullptr);
      m_pD3DDevice->SetPixelShader(nullptr);
      m_pD3DDevice->SetFVF(D3DFVF_XYZ);
      m_pD3DDevice->SetDepthStencilSurface(nullptr);
      SAFE_RELEASE(m_pVertexTexelDeclaration);
      SAFE_RELEASE(m_pVertexNormalTexelDeclaration);
      SAFE_RELEASE(m_pVertexImGuiDeclaration);
#endif

      delete m_uiShader;
      m_uiShader = nullptr;
      delete m_basicShader;
      m_basicShader = nullptr;
      delete m_DMDShader;
      m_DMDShader = nullptr;
      delete m_FBShader;
      m_FBShader = nullptr;
      delete m_stereoShader;
      m_stereoShader = nullptr;
      delete m_flasherShader;
      m_flasherShader = nullptr;
      delete m_lightShader;
      m_lightShader = nullptr;
      delete m_ballShader;
      m_ballShader = nullptr;

      m_nullTexture = nullptr;
      m_SMAAareaTexture = nullptr;
      m_SMAAsearchTexture = nullptr;
      m_texMan.UnloadAll();
#if defined(ENABLE_BGFX)
      // Samplers still queued here own BGFX textures: release them before BGFX is shut down
      m_pendingTextureUploads.clear();
#endif

      m_renderFrame = nullptr;

      for (auto wnd : m_outputWnd)
      {
         delete wnd->GetBackBuffer();
         wnd->SetBackBuffer(nullptr);
      }

#if defined(ENABLE_BGFX)
   delete m_pVertexTexelDeclaration;
   delete m_pVertexNormalTexelDeclaration;
   delete m_pVertexImGuiDeclaration;

   for (bgfx::ProgramHandle& program : m_mipmapPrograms)
      if (bgfx::isValid(program))
         bgfx::destroy(program);

   // Shutdown BGFX once all native resources have been cleaned up
   m_rendererInitialized.release();
   while (!m_renderDeviceAlive)
   {
      g_pplayer->ProcessOSMessages(false);
#ifdef __EMSCRIPTEN__
      emscripten_sleep(1);
#else
      Sleep(0);
#endif
   }
   RenderThreadHost::Get().Wait();

#elif defined(ENABLE_OPENGL)
   m_quadPNTDynMeshBuffer = nullptr;
   m_quadPTDynMeshBuffer = nullptr;

   for (auto binding : m_samplerBindings)
   {
      std::shared_ptr<const Sampler> sampler = binding->sampler;
      if (sampler)
         const_cast<Sampler*>(sampler.get())->Unbind();
      delete binding;
   }
   m_samplerBindings.clear();

   for (size_t i = 0; i < std::size(m_samplerStateCache); i++)
   {
      if (m_samplerStateCache[i] != 0)
      {
         glDeleteSamplers(1, &m_samplerStateCache[i]);
         m_samplerStateCache[i] = 0;
      }
   }
   
   SDL_GL_DestroyContext(m_sdl_context);

   assert(m_sharedVAOs.empty());

#elif defined(ENABLE_DX9)
   // Check for resource leak on debug builds
   #ifdef _DEBUG
   IDirect3DSwapChain9* swapChain;
   CHECKD3D(m_pD3DDevice->GetSwapChain(0, &swapChain));

   D3DPRESENT_PARAMETERS pp;
   CHECKD3D(swapChain->GetPresentParameters(&pp));
   SAFE_RELEASE(swapChain);
   pp.SwapEffect = D3DSWAPEFFECT_DISCARD;

   // idea: device can't be reset if there are still allocated resources
   HRESULT hr = m_pD3DDevice->Reset(&pp);
   if (FAILED(hr))
   {
      ShowError("WARNING! Direct3D resource leak detected!");
   }
   #endif

   SAFE_RELEASE_NO_RCC(m_pD3DDeviceEx);
   #ifdef DEBUG_REFCOUNT_TRIGGER
   SAFE_RELEASE(m_pD3DDevice);
   #else
   FORCE_RELEASE(m_pD3DDevice); //!! why is this necessary for some setups? is the refcount still off for some settings?
   #endif

   #ifndef DISABLE_FORCE_NVIDIA_OPTIMUS
   if (NVAPIinit) //!! meh
      CHECKNVAPI(NvAPI_Unload());
   NVAPIinit = false;
   #endif

   SAFE_RELEASE_NO_RCC(m_pD3DEx);
   #ifdef DEBUG_REFCOUNT_TRIGGER
   SAFE_RELEASE(m_pD3D);
   #else
   FORCE_RELEASE(m_pD3D); //!! why is this necessary for some setups? is the refcount still off for some settings?
   #endif

   /*
    * D3D sets the FPU to single precision/round to nearest int mode when it's initialized,
    * but doesn't bother to reset the FPU when it's destroyed. We reset it manually here.
    */
   _fpreset();
#endif

   assert(m_pendingSharedIndexBuffers.empty());
   assert(m_pendingSharedVertexBuffers.empty());
}

void RenderDevice::AddWindow(VPX::Window* wnd)
{
   assert(wnd->GetBackBuffer() == nullptr);

#if defined(ENABLE_BGFX)
   if ((bgfx::getCaps()->supported & BGFX_CAPS_SWAP_CHAIN) == 0)
      return;
   // By default, ancillary windows are SDR. SelectBackBufferFormat may still reuse the RGB10A2 format of a HDR10 backbuffer on the same
   // display, which is then a 10 bit sRGB swapchain, matching the direct sRGB composition of ancillary windows (see Renderer::RenderAncillaryWindow).
   // With the experimental Player.HDRAncillaryWindows, a window on a display in HDR mode uses the main window HDR colorspace instead, and
   // Renderer::RenderAncillaryWindow converts its linear composition to it. The requested colorspace and the one reported to the window
   // (SetBackBuffer) must always match. Note: the HDR caps are those of the main window surface: under Vulkan, a window on another display
   // may not support its colorspace, which BGFX silently replaces by sRGB (see the Vulkan note in RenderThread).
   bgfx::TextureFormat::Enum hdrFormat = bgfx::TextureFormat::Count;
   if (m_hdrAncillaryWindows && wnd->IsWCGDisplay() && !m_outputWnd.empty() && m_outputWnd[0] != nullptr && m_outputWnd[0]->GetBackBuffer() != nullptr
      && g_pplayer->m_playMode != Player::PlayMode::CaptureAttract && !m_isAnaglyph)
   {
      switch (m_outputWnd[0]->GetBackBufferColorSpace())
      {
      case VPX::BackBufferColorSpace::HDR10_PQ: hdrFormat = bgfx::TextureFormat::RGB10A2; break;
      case VPX::BackBufferColorSpace::SCRGB: hdrFormat = bgfx::TextureFormat::RGBA16F; break;
      default: break;
      }
   }
   bgfx::TextureFormat::Enum bgfxFormat = SelectBackBufferFormat(wnd, bgfx::TextureFormat::Count, hdrFormat);
   const bgfx::ColorSpace::Enum colorSpace = SelectBackBufferColorSpace(bgfxFormat, hdrFormat, m_colorManagedSDR);
   colorFormat vpxFormat = BGFXtoVPXTextureFormat(bgfxFormat);
   PLOGD << "Creating BGFX swap chain for window " << SDL_GetWindowTitle(wnd->GetCore()) << " (" << wnd->GetPixelWidth() << 'x' << wnd->GetPixelHeight() << " "
         << bimg::getName(bimg::TextureFormat::Enum(bgfxFormat)) << ' ' << ColorSpaceName(colorSpace) << ')';
   SDL_Window* sdlWnd = wnd->GetCore();
   void* nwh;
#if BX_PLATFORM_LINUX || BX_PLATFORM_BSD
   // Note: swapChainDesc.ndt is left NULL so the swap chain inherits the main window's native display type
   if (SDL_GetCurrentVideoDriver() == "x11"sv) {
      nwh = (void*)SDL_GetNumberProperty(SDL_GetWindowProperties(sdlWnd), SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
   }
   else if (SDL_GetCurrentVideoDriver() == "wayland"sv) {
      nwh = SDL_GetPointerProperty(SDL_GetWindowProperties(sdlWnd), SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, NULL);
   }
#elif BX_PLATFORM_OSX
   {
      SDL_Renderer* renderer = SDL_GetRenderer(sdlWnd);
      if (renderer == nullptr)
         renderer = SDL_CreateRenderer(sdlWnd, "Metal");
      nwh = SDL_GetRenderMetalLayer(renderer);
   }
#elif BX_PLATFORM_IOS
   nwh = VPinballLib::VPinballLib::Instance().GetMetalLayer();
#elif BX_PLATFORM_ANDROID
   nwh = SDL_GetPointerProperty(SDL_GetWindowProperties(sdlWnd), SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, NULL);
#elif BX_PLATFORM_WINDOWS
   nwh = wnd->GetNativeHWND();
#elif BX_PLATFORM_STEAMLINK
   nwh = wmInfo.info.vivante.window;
#else
   return;
#endif // BX_PLATFORM_
   bgfx::SwapChain swapChainDesc;
   swapChainDesc.nwh = nwh;
   swapChainDesc.width = wnd->GetPixelWidth();
   swapChainDesc.height = wnd->GetPixelHeight();
   swapChainDesc.formatColor = bgfxFormat;
   swapChainDesc.colorSpace = colorSpace;
   swapChainDesc.numBackBuffers = 3; // Ancillary windows use a deeper flip queue than the main swapchain (2) to avoid blocking presents
   bgfx::FrameBufferHandle fbh = bgfx::createFrameBuffer(swapChainDesc);
   m_outputWnd.push_back(wnd);
   wnd->SetBackBuffer(new RenderTarget(this, SurfaceType::RT_DEFAULT, fbh, BGFX_INVALID_HANDLE, bgfxFormat, BGFX_INVALID_HANDLE, bgfx::TextureFormat::Count,
      "BackBuffer #" + std::to_string(m_outputWnd.size()), wnd->GetPixelWidth(), wnd->GetPixelHeight(), vpxFormat), ToVPXColorSpace(colorSpace));
#endif
}

void RenderDevice::RemoveWindow(VPX::Window* wnd)
{
   std::erase(m_outputWnd, wnd);
}

void RenderDevice::ReleaseWindow(VPX::Window* wnd)
{
   std::erase(m_outputWnd, wnd);
   RenderTarget* const backBuffer = wnd->GetBackBuffer();
   if (backBuffer == nullptr)
      return;
   wnd->SetBackBuffer(nullptr);
   AddEndOfFrameCmd([backBuffer]() { delete backBuffer; });
}

bool RenderDevice::DepthBufferReadBackAvailable() const
{
#if defined(ENABLE_OPENGL) || defined(ENABLE_BGFX)
   return true;
#elif defined(ENABLE_DX9)
   if (m_INTZ_support && !m_useNvidiaApi)
      return true;
   // fall back to NVIDIAs NVAPI, only handle DepthBuffer ReadBack if API was initialized
   return NVAPIinit;
#endif
}

uint32_t RenderDevice::CaptureScreenshot(
   const vector<VPX::Window*>& wnd, const vector<RenderTarget*>& renderTargets, const vector<std::filesystem::path>& filename, const std::function<void(bool)>& callback, int frameDelay)
{
   assert(frameDelay >= 1);
   assert(wnd.size() == filename.size());
   assert(renderTargets.empty() || renderTargets.size() == wnd.size());
   bool valid = !wnd.empty() && wnd.size() == filename.size() && (renderTargets.empty() || renderTargets.size() == wnd.size());
   for (size_t i = 0; valid && i < wnd.size(); i++)
   {
      RenderTarget* const renderTarget = renderTargets.empty() ? nullptr : renderTargets[i];
      valid = (wnd[i] == nullptr) != (renderTarget == nullptr);
   }
   if (!valid)
   {
      PLOGE << "Invalid screenshot capture request.";
      callback(false);
      return 0;
   }

#if defined(ENABLE_BGFX)
   std::lock_guard lock(m_screenshotMutex);
   const uint32_t batchId = m_nextScreenshotBatchId++;
   m_screenshotBatches.push_back({ batchId, static_cast<int>(wnd.size()), 0, true, callback });
   for (size_t i = 0; i < wnd.size(); i++)
   {
      RenderTarget* const renderTarget = renderTargets.empty() ? nullptr : renderTargets[i];
      m_screenshotBatchId.push_back(batchId);
      m_screenshotFrameDelay.push_back(frameDelay);
      m_screenshotWindow.push_back(wnd[i]);
      m_screenshotRenderTarget.push_back(renderTarget);
      m_screenshotFilename.push_back(filename[i]);
      m_screenshotTargetReadback.emplace_back();
   }
   return batchId;
#else
   {
      std::lock_guard lock(m_screenshotMutex);
      if (m_screenshotFilename.empty())
      {
         m_screenshotSuccess = true;
         m_screenshotWindow = wnd;
         m_screenshotRenderTarget = renderTargets.empty() ? vector<RenderTarget*>(wnd.size(), nullptr) : renderTargets;
         m_screenshotFilename = filename;
         m_screenshotCallback = callback;
         m_screenshotFrameDelay = frameDelay;
         return 1;
      }
   }
   // Fire outside the lock as the callback may re-enter CaptureScreenshot or take other locks
   PLOGE << "Screenshot capture already in progress.";
   callback(false);
   return 0;
#endif
}

void RenderDevice::AbortScreenshots()
{
#if defined(ENABLE_BGFX)
   // Waits for the render thread to leave a hand-off (pixels queued to the pool, batch callbacks), then keeps it out
   const std::lock_guard handoffLock(m_screenshotHandoffMutex);
   {
      std::lock_guard lock(m_screenshotMutex);
      // Pending render target readbacks keep their resource marked in use: BGFX may still write into it
      m_screenshotBatches.clear();
      m_screenshotBatchId.clear();
      m_screenshotFrameDelay.clear();
      m_screenshotWindow.clear();
      m_screenshotRenderTarget.clear();
      m_screenshotFilename.clear();
      m_screenshotTargetReadback.clear();
   }
   if (m_screenshotProcessPool)
      m_screenshotProcessPool->wait_until_nothing_in_flight();
   std::lock_guard lock(m_screenshotCompletionMutex);
   m_screenshotProcessCompletions.clear();
#else
   // Captured on the requesting thread: only the pending request is dropped
   std::lock_guard lock(m_screenshotMutex);
   m_screenshotFrameDelay = 0;
   m_screenshotWindow.clear();
   m_screenshotRenderTarget.clear();
   m_screenshotFilename.clear();
   m_screenshotCallback = [](bool) { };
#endif
}

#if defined(ENABLE_BGFX)

void RenderDevice::ProcessScreenshotRequests(RenderTarget* vrRenderTarget)
{
   std::lock_guard lock(m_screenshotMutex);
   vector<size_t> failed;
   for (size_t i = 0; i < m_screenshotWindow.size(); i++)
   {
      int& frameDelay = m_screenshotFrameDelay[i];
      frameDelay--;
      const bool initialRequest = frameDelay == 0;
      const bool retryRequest = frameDelay < -60;
      if (!initialRequest && !retryRequest)
         continue;
      if (retryRequest)
      {
         PLOGE << "Screenshot capture timed out. Requesting it again";
      }
      bool issued = false;
      if (m_screenshotRenderTarget[i] != nullptr)
      {
         const ReadbackRequest request = RequestRenderTargetScreenshot(i);
         if (request == ReadbackRequest::Failed)
         {
            failed.push_back(i);
            continue;
         }
         issued = request == ReadbackRequest::Issued;
      }
#ifdef ENABLE_XR
      else if (vrRenderTarget != nullptr && m_screenshotWindow[i] == m_outputWnd[0])
      {
         RequestVRScreenshot(vrRenderTarget, m_screenshotFilename[i]);
         issued = true;
      }
#endif
      else if (m_screenshotWindow[i] != nullptr && m_screenshotWindow[i]->GetBackBuffer() != nullptr)
      {
         bgfx::requestScreenShot(m_screenshotWindow[i]->GetBackBuffer()->GetCoreFrameBuffer(), PathToUTF8(m_screenshotFilename[i]).c_str());
         issued = true;
      }
      if (!issued)
         frameDelay = 1; // A readback ring slot is not free yet: retry on the next submitted frame
      else
      {
         if (initialRequest)
            m_lastIssuedScreenshotBatchId.store(m_screenshotBatchId[i], std::memory_order_release);
         if (retryRequest)
            frameDelay = -1;
      }
   }
   for (auto it = failed.rbegin(); it != failed.rend(); ++it) // Last first: removing an output shifts the ones after it
      FailScreenshotOutput(*it);
}

RenderDevice::ReadbackRequest RenderDevice::RequestRenderTargetScreenshot(size_t index)
{
   assert(index < m_screenshotRenderTarget.size() && index < m_screenshotTargetReadback.size());
   RenderTarget* const target = m_screenshotRenderTarget[index];
   if (target == nullptr || target->GetColorSampler()->GetCoreTexture(false).idx == bgfx::kInvalidHandle)
   {
      // Nothing to read back: fail the output, else its batch would wait forever (retried every 60 frames)
      PLOGE << "Render-target screenshot requested for a target without a color texture";
      return ReadbackRequest::Failed;
   }
   RenderTargetScreenshot& readback = m_screenshotTargetReadback[index];
   if (readback.pending)
      return ReadbackRequest::Issued; // A read for this output is already in flight
   const int width = target->GetWidth();
   const int height = target->GetHeight();
   RenderTargetReadbackResource* resource = nullptr;
   for (RenderTargetReadbackResource& candidate : m_renderTargetReadbackResources)
      if (!candidate.inUse && candidate.target == target && candidate.width == width && candidate.height == height)
      {
         resource = &candidate;
         break;
      }
   if (resource == nullptr)
   {
      // A ring slot is needed for each capture frame concurrently in flight for this output.
      resource = &m_renderTargetReadbackResources.emplace_back();
      resource->target = target;
      resource->width = width;
      resource->height = height;
      resource->texture
         = bgfx::createTexture2D(static_cast<uint16_t>(width), static_cast<uint16_t>(height), false, 1, bgfx::TextureFormat::RGBA8, BGFX_TEXTURE_BLIT_DST | BGFX_TEXTURE_READ_BACK);
      resource->data.resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
   }
   if (resource->texture.idx == bgfx::kInvalidHandle)
   {
      PLOGE << "Failed to create render-target screenshot readback texture";
      return ReadbackRequest::Retry;
   }
   resource->inUse = true;
   NextView();
   bgfx::TextureRegion src;
   src.init(target->GetColorSampler()->GetCoreTexture(false), 0, 0, static_cast<uint16_t>(width), static_cast<uint16_t>(height));
   src.mip = 0;
   src.z = 0;
   src.depth = 1;
   bgfx::TextureRegion dst;
   dst.init(resource->texture, 0, 0, static_cast<uint16_t>(width), static_cast<uint16_t>(height));
   dst.mip = 0;
   dst.z = 0;
   dst.depth = 1;
   bgfx::blit(m_activeViewId, dst, src);
   readback.filename = m_screenshotFilename[index];
   readback.resource = resource;
   readback.readyFrame = bgfx::read(dst, resource->data.data());
   readback.pending = true;
   return ReadbackRequest::Issued;
}

void RenderDevice::FailScreenshotOutput(size_t index)
{
   // Completed as a failed processing job: its batch ends (failed) in ProcessScreenshotCompletions
   const uint32_t batchId = m_screenshotBatchId[index];
   for (ScreenshotBatch& batch : m_screenshotBatches)
      if (batch.id == batchId)
      {
         batch.outputsPending--;
         batch.jobsPending++;
         break;
      }
   {
      std::lock_guard lock(m_screenshotCompletionMutex);
      m_screenshotProcessCompletions.push_back({ m_screenshotFilename[index], batchId, false });
   }
   m_screenshotFilename.erase(m_screenshotFilename.begin() + index);
   m_screenshotWindow.erase(m_screenshotWindow.begin() + index);
   m_screenshotRenderTarget.erase(m_screenshotRenderTarget.begin() + index);
   m_screenshotTargetReadback.erase(m_screenshotTargetReadback.begin() + index);
   m_screenshotBatchId.erase(m_screenshotBatchId.begin() + index);
   m_screenshotFrameDelay.erase(m_screenshotFrameDelay.begin() + index);
}

void RenderDevice::ProcessRenderTargetScreenshots()
{
   for (;;)
   {
      std::filesystem::path filename;
      RenderTargetReadbackResource* resource = nullptr;
      {
         std::lock_guard lock(m_screenshotMutex);
         for (RenderTargetScreenshot& readback : m_screenshotTargetReadback)
         {
            if (readback.pending && m_lastPresentFrameIdx >= readback.readyFrame)
            {
               filename = readback.filename;
               resource = readback.resource;
               readback.pending = false;
               break;
            }
         }
      }
      if (resource == nullptr)
         break;
      const string path = PathToUTF8(filename);
      // Texture readbacks come in the texture memory row order: bottom-up on OpenGL/GLES (window captures get their flag from BGFX)
      OnScreenshotCaptured(path.c_str(), resource->width, resource->height, resource->width * 4, bgfx::TextureFormat::RGBA8, resource->data.data(),
         static_cast<uint32_t>(resource->data.size()), bgfx::getCaps()->originBottomLeft);
      resource->inUse = false; // Pixels were synchronously copied to the worker job above
   }
}

void RenderDevice::DestroyRenderTargetScreenshotTextures()
{
   for (RenderTargetScreenshot& readback : m_screenshotTargetReadback)
      readback.pending = false;
   for (RenderTargetReadbackResource& resource : m_renderTargetReadbackResources)
   {
      if (resource.texture.idx != bgfx::kInvalidHandle)
         bgfx::destroy(resource.texture);
      resource.texture = BGFX_INVALID_HANDLE;
      resource.inUse = false;
   }
}

#endif

float RenderDevice::GetVisualLatency() const
{
   // FIXME implement for VR using OpenXR predicted display time
   if (g_pplayer->m_vrDevice)
   {
      return 0.f;
   }

   // Visual latency is the sum of these 3 estimates:
   // - finger to frame preparation latency => average estimate as half of the frame time (since the input is not synced to the frame, it can happen at any time during the frame, so on average at mid frame
   // - render latency (frame preparation to frame presentation) => use BGFX estimate or estimate based on sync strategy (note that both ways are somewhat imprecise)
   // - display latency (frame presentation to display) => varies a lot between displays, from just a few ms on high end gaming monitor to ~15ms on TV with gaming mode (and even more on cheaper TV or without gaming mode)
   float delay = 0.5f / g_pplayer->GetTargetRefreshRate();
#ifdef ENABLE_BGFX
   if (m_renderLatency > 0.f)
      delay += m_renderLatency;
   else
      delay += 2.f / g_pplayer->GetTargetRefreshRate();
#else
   if (g_pplayer->GetVideoSyncMode() == VideoSyncMode::VSM_VSYNC || g_pplayer->GetVideoSyncMode() == VideoSyncMode::VSM_ADAPTIVE_VSYNC)
      delay += 5.f / g_pplayer->GetTargetRefreshRate();
   else
      delay += 2.f / g_pplayer->GetTargetRefreshRate();
#endif
   delay += 0.005f; // basic display latency estimate
   return delay;
}

unsigned int RenderDevice::GetTargetFrameLength() const
{
   const VideoSyncMode syncMode = g_pplayer->GetVideoSyncMode();
   if (syncMode == VideoSyncMode::VSM_FRAME_PACING)
   {
      // Frame pacing targets the display refresh rate
      return static_cast<unsigned int>(1000000. / (double)m_outputWnd[0]->GetRefreshRate());
   }
   else if (syncMode == VideoSyncMode::VSM_VSYNC || syncMode == VideoSyncMode::VSM_ADAPTIVE_VSYNC)
   {
      if (g_pplayer->GetTargetRefreshRate() < m_outputWnd[0]->GetRefreshRate())
      {
         // The user has enabled VSync with a max FPS below the display FPS
         return static_cast<unsigned int>(1000000. / (double)g_pplayer->GetTargetRefreshRate());
      }
      else
      {
         // The user has enabled VSync with a max FPS above the display FPS => target is the display FPS
         return static_cast<unsigned int>(1000000. / (double)m_outputWnd[0]->GetRefreshRate());
      }
   }
   else if (g_pplayer->GetTargetRefreshRate() < 10000.f)
   {
      // The user has disabled VSync with a custom target FPS
      return static_cast<unsigned int>(1000000. / (double)g_pplayer->GetTargetRefreshRate());
   }
   else
   {
      // Unbound target FPS without any synchronization (so aiming at the slowest possible frame time)
      return 0;
   }
}

float RenderDevice::GetPredictedDisplayDelay() const
{
   const uint64_t nowNs = SDL_GetTicksNS();
   const uint64_t now = nowNs / 1000;
   if (g_pplayer->m_vrDevice)
   {
      // Use OpenXR display time prediction
      const int64_t delayNs = g_pplayer->m_vrDevice->GetPredictedDisplayTimestampNs() - static_cast<int64_t>(nowNs);
      return delayNs > 0 ? static_cast<float>(static_cast<double>(delayNs) / 1000000000.) : 0.f;
   }
   else if (const uint64_t targetFrameLength = GetTargetFrameLength(); targetFrameLength == 0)
   {
      // No synchronization (run as fast as possible), just disable predicted time correction
      return 0.f;
   }
#ifdef ENABLE_BGFX
   else if (g_pplayer->GetVideoSyncMode() == VideoSyncMode::VSM_FRAME_PACING && m_measuredDisplayDelay > 0.f)
   {
      return m_measuredDisplayDelay;
   }
#endif
   else
   {
      // We evaluate the next frame presentation as the delay to next displayed frame (from a fixed reference) + an integral number of GPU queue frames
      uint64_t delayToNextFrame = targetFrameLength - ((now - m_presentTimestampReference) % targetFrameLength);
      #ifdef ENABLE_BGFX
      if (delayToNextFrame < m_lastGPUFrameLength)
         delayToNextFrame += targetFrameLength;
      #else
      if (delayToNextFrame < g_pplayer->m_renderProfiler->GetAvg(FrameProfiler::ProfileSection::PROFILE_RENDER_SUBMIT))
         delayToNextFrame += targetFrameLength;
      #endif
      if (g_pplayer->GetVideoSyncMode() != VideoSyncMode::VSM_FRAME_PACING && g_settingsService.GetActiveSettings().GetPlayer_MaxPrerenderedFrames() > 1)
      {
         const uint64_t displayFrameLength = static_cast<uint64_t>(1000000. / (double)m_outputWnd[0]->GetRefreshRate());
         delayToNextFrame += (g_settingsService.GetActiveSettings().GetPlayer_MaxPrerenderedFrames() - 1) * displayFrameLength;
      }
      // PLOGI << std::format("Display Delay: {:5.3f}ms / Now: {:5.3f}ms / VSync: {:5.3f}ms", delayToNextFrame / 1000., now / 1000., m_presentTimestampReference / 1000.);
      return static_cast<float>(static_cast<double>(delayToNextFrame) / 1000000.);
   }
}

void RenderDevice::WaitForVSync(const bool asynchronous)
{
   // - DWM can be either on or off for Windows Vista/7, it is always enabled for Windows 8+ except on stripped down versions of Windows like Ghost Spectre
   // - Windows XP does not offer any way to sync beside the present parameter on device creation, so this is enforced there and the vsync parameter will be ignored here
   //   (note that the present parameter does not directly sync: it schedules the flip on vsync, leading the GPU to block on another render call, since no backbuffer is available for drawing then)
   auto lambda = [this]()
   {
#ifndef __STANDALONE__
      #if !defined(ENABLE_BGFX)
      if (m_dwm_enabled)
         DwmFlush(); // Flush all commands submitted by this process including the 'Present' command. This actually syncs to the vertical blank
      #endif
      #if defined(ENABLE_OPENGL)
      else if (m_DXGIOutput != nullptr)
         m_DXGIOutput->WaitForVBlank();
      #elif defined(ENABLE_DX9)
      // When DWM is disabled (Windows Vista/7), exclusive fullscreen without DWM (pre-windows 10), special Windows builds with DWM stripped out (Ghost Spectre Windows 10)
      else
         m_pD3DDeviceEx->WaitForVBlank(0);
      #endif
#endif
      m_presentTimestampReference = SDL_GetTicksNS() / 1000;
      m_vsyncCount++; // Last: signals the vertical blank (and its timestamp) to the logic thread
   };
   if (asynchronous)
   {
      // The thread writes to this device after the vertical blank: it is counted so that the destructor waits for it (a thread
      // still blocked in DwmFlush when play ends would otherwise write into the freed device)
      m_pendingVSyncWaits++;
      std::thread([this, lambda]()
         {
            lambda();
            m_pendingVSyncWaits--; // Last access to this device
         }).detach(); // Reuse thread ? (we always at most one running at a time)
   }
   else
      lambda();
}

#if defined(ENABLE_BGFX)
void RenderDevice::ConfigureUniformCacheBackend()
{
   switch (bgfx::getRendererType())
   {
   case bgfx::RendererType::Direct3D11:
   case bgfx::RendererType::Direct3D12:
   case bgfx::RendererType::Vulkan:
   case bgfx::RendererType::OpenGL:
   case bgfx::RendererType::OpenGLES:
   case bgfx::RendererType::WebGPU: m_uniformCacheMode = BGFXUniformCacheMode::PerFrameConservative; break;
   case bgfx::RendererType::Metal: m_uniformCacheMode = BGFXUniformCacheMode::MetalAlwaysCommit; break;
   default: m_uniformCacheMode = BGFXUniformCacheMode::Disabled; break;
   }
   InvalidateUniformCache();
}

void RenderDevice::InvalidateUniformCache()
{
   m_uniformCacheGeneration++;
   if (m_uniformCacheGeneration == 0)
      m_uniformCacheGeneration = 1;
}

bool RenderDevice::TrySkipUniformUpload(bgfx::UniformHandle handle, uint64_t revision, const uint8_t* data, size_t size)
{
   if (!IsUniformCacheEnabled() || !bgfx::isValid(handle) || handle.idx >= m_uniformCache.size())
      return false;

   UniformCacheEntry& entry = m_uniformCache[handle.idx];
   if (entry.generation != m_uniformCacheGeneration || entry.bytes.size() != size)
      return false;

   if (revision != 0 && entry.revision == revision)
   {
      m_curUniformCacheFastHits++;
      m_curUniformCacheSkippedBytes += static_cast<unsigned int>(size);
      return true;
   }

   if (memcmp(entry.bytes.data(), data, size) == 0)
   {
      if (revision != 0)
         entry.revision = revision; // Same bytes reached through another lineage: subsequent draws can use the integer fast path
      m_curUniformCacheShadowHits++;
      m_curUniformCacheSkippedBytes += static_cast<unsigned int>(size);
      return true;
   }
   return false;
}

void RenderDevice::CommitUniformUpload(bgfx::UniformHandle handle, uint64_t revision, const uint8_t* data, size_t size)
{
   if (!IsUniformCacheEnabled() || !bgfx::isValid(handle))
      return;
   if (handle.idx >= m_uniformCache.size())
      m_uniformCache.resize(static_cast<size_t>(handle.idx) + 1);

   UniformCacheEntry& entry = m_uniformCache[handle.idx];
   entry.revision = revision;
   entry.generation = m_uniformCacheGeneration;
   entry.bytes.assign(data, data + size);
   m_curUniformCacheUploads++;
}

void RenderDevice::NextView()
{
   if (m_activeViewId == bgfx::getCaps()->limits.maxViews - 1)
   {
      PLOGE << "BGFX view limit reached: flushing the views encoded so far (without presenting) to continue the frame. [BGFX was compiled with a maximum of " << bgfx::getCaps()->limits.maxViews << " views]";
      // Flush the views encoded so far, then keep on recording the remaining passes with fresh view ids.
      // Do not re-enter SubmitRenderFrame/RenderFrame::Execute here as we may be called from inside it.
      bgfx::frame(BGFX_FRAME_FLUSH);
      InvalidateUniformCache();
      ResetActiveView();
   }
   m_activeViewId++;
   bgfx::resetView(m_activeViewId);
   bgfx::setViewMode(m_activeViewId, bgfx::ViewMode::Sequential);
   bgfx::setViewClear(m_activeViewId, BGFX_CLEAR_NONE);
   bgfx::touch(m_activeViewId);
   m_activeViewClearFlags = BGFX_CLEAR_NONE;
}

void RenderDevice::ResetActiveView()
{
   RenderTarget::OnFrameFlushed();
   m_activeViewId = 1; // view 0 & 1 are reserved for mipmap generation (so 1 is before the first available for rendering)
}

void RenderDevice::SubmitAndFlipFrame(bool present)
{
   // Process pending texture upload/mipmap generation before flipping the frame
   // The list is written by the logic thread under its own mutex: swap it out then process without holding the
   // mutex, as GetCoreTexture may block on a sampler's update mutex (e.g. while a compression is in progress)
   vector<std::shared_ptr<Sampler>> pendingUploads;
   {
      std::lock_guard lock(m_pendingTextureUploadsMutex);
      pendingUploads.swap(m_pendingTextureUploads);
   }
   for (auto it = pendingUploads.cbegin(); it != pendingUploads.cend();)
   {
      (*it)->GetCoreTexture(true);
      if (!(*it)->IsUploadPending())
      {
         it = pendingUploads.erase(it);
      }
      else
      {
         ++it;
      }
   }
   if (!pendingUploads.empty())
   {
      std::lock_guard lock(m_pendingTextureUploadsMutex);
      m_pendingTextureUploads.insert(m_pendingTextureUploads.end(), pendingUploads.begin(), pendingUploads.end());
   }
   const uint32_t frameIdx = bgfx::frame(present ? BGFX_FRAME_NONE : BGFX_FRAME_FLUSH);
   InvalidateUniformCache();
   m_texMan.OnFrameStats(bgfx::getStats());
   if (present)
      m_lastPresentFrameIdx = frameIdx;
   ResetActiveView();
}
#endif

// Schedule frame presentation (usually by flipping the front & back buffer)
void RenderDevice::Flip()
{
   // The calls below may or may not block, depending on the device configuration and the state of its frame queue. The driver may also
   // block on the first draw call that needs to access a backbuffer when they are all waiting to be presented. To ensure non blocking 
   // calls, we need to schedule frames at a pace adjusted to the actual render speed (to avoid filling up the queue, leading to subsequent call to wait).
   //
   // This matters and should be avoided since these blocking calls will delay the input/physics update (they catchup afterward) and that 
   // it will break some PinMAME video modes (since input events will be fast forwarded, the controller misses some like in Lethal 
   // Weapon 3 fight) and make the gameplay (input lag, input-physics sync, input-controller sync) to depend on the framerate.

   // reset performance counters
   m_frameDrawCalls = m_curDrawCalls;
   m_curDrawCalls = 0;
   m_frameStateChanges = m_curStateChanges;
   m_curStateChanges = 0;
   m_frameTextureChanges = m_curTextureChanges;
   m_curTextureChanges = 0;
   m_frameParameterChanges = m_curParameterChanges;
   m_curParameterChanges = 0;
   m_frameTechniqueChanges = m_curTechniqueChanges;
   m_curTechniqueChanges = 0;
   m_frameDrawnTriangles = m_curDrawnTriangles;
   m_curDrawnTriangles = 0;
   m_frameTextureUpdates = m_curTextureUpdates;
   m_curTextureUpdates = 0;
   m_frameLockCalls = m_curLockCalls;
   m_curLockCalls = 0;
#if defined(ENABLE_BGFX)
   m_frameUniformCacheFastHits = m_curUniformCacheFastHits;
   m_curUniformCacheFastHits = 0;
   m_frameUniformCacheShadowHits = m_curUniformCacheShadowHits;
   m_curUniformCacheShadowHits = 0;
   m_frameUniformCacheUploads = m_curUniformCacheUploads;
   m_curUniformCacheUploads = 0;
   m_frameUniformCacheSkippedBytes = m_curUniformCacheSkippedBytes;
   m_curUniformCacheSkippedBytes = 0;
#endif

   // Schedule frame presentation (non blocking call, simply queueing the present command in the driver's render queue with a schedule for execution)
#if defined(ENABLE_BGFX)
   SubmitAndFlipFrame(true);

#elif defined(ENABLE_OPENGL)
   SDL_GL_SwapWindow(m_outputWnd[0]->GetCore());
   if (!m_isVR)
      g_pplayer->m_logicProfiler.OnPresented(SDL_GetTicksNS() / 1000);
   if (m_screenshotFrameDelay > 0)
      CaptureGLScreenshot();

#elif defined(ENABLE_DX9)
   CHECKD3D(m_pD3DDevice->Present(nullptr, nullptr, nullptr, nullptr));
   if (!m_isVR)
      g_pplayer->m_logicProfiler.OnPresented(SDL_GetTicksNS() / 1000);
   if (m_screenshotFrameDelay > 0)
      CaptureDX9Screenshot();

#endif
}

void RenderDevice::UploadAndSetSMAATextures()
{
   // TODO use standard BaseTexture / Sampler code instead
   /* std::shared_ptr<BaseTexture> searchBaseTex = BaseTexture::Create(SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT, BaseTexture::BW);
   memcpy(searchBaseTex->data(), searchTexBytes, SEARCHTEX_SIZE);
   m_SMAAsearchTexture = std::make_shared<Sampler>(this, "SMAA Search"s, searchBaseTex, true);
   m_SMAAsearchTexture->SetName("SMAA Search"s); */

#if defined(ENABLE_BGFX)
   bgfx::TextureHandle smaaAreaTex = bgfx::createTexture2D(AREATEX_WIDTH, AREATEX_HEIGHT, false, 1, bgfx::TextureFormat::RG8, BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP, bgfx::makeRef(areaTexBytes, AREATEX_SIZE));
   m_SMAAareaTexture = std::make_shared<Sampler>(this, "SMAA Area"s, SurfaceType::RT_DEFAULT, smaaAreaTex, bgfx::TextureFormat::RG8, AREATEX_WIDTH, AREATEX_HEIGHT, true);

   bgfx::TextureHandle smaaSearchTex = bgfx::createTexture2D(SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT, false, 1, bgfx::TextureFormat::R8, BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP, bgfx::makeRef(searchTexBytes, SEARCHTEX_SIZE));
   m_SMAAsearchTexture = std::make_shared<Sampler>(this, "SMAA Search"s, SurfaceType::RT_DEFAULT, smaaSearchTex, bgfx::TextureFormat::R8, SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT, true);

#elif defined(ENABLE_OPENGL)
   auto tex_unit = m_samplerBindings.back();
   if (tex_unit->sampler != nullptr)
      tex_unit->sampler->m_bindings.erase(tex_unit);
   tex_unit->sampler = nullptr;
   glActiveTexture(GL_TEXTURE0 + tex_unit->unit);
   GLuint glTexture[2];
   glGenTextures(2, glTexture);

   glBindTexture(GL_TEXTURE_2D, glTexture[0]);
   glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
   glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
   glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
   glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
   glTexStorage2D(GL_TEXTURE_2D, 1, GL_R8, SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT);
   glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
   glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT, GL_RED, GL_UNSIGNED_BYTE, (void*)searchTexBytes);
   m_SMAAsearchTexture = std::make_shared<Sampler>(this, "SMAA Search"s, SurfaceType::RT_DEFAULT, glTexture[0], true);

   glBindTexture(GL_TEXTURE_2D, glTexture[1]);
   glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
   glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
   glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
   glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
   glTexStorage2D(GL_TEXTURE_2D, 1, GL_RG8, AREATEX_WIDTH, AREATEX_HEIGHT);
   glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
   glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, AREATEX_WIDTH, AREATEX_HEIGHT, GL_RG, GL_UNSIGNED_BYTE, (void*)areaTexBytes);
   m_SMAAareaTexture = std::make_shared<Sampler>(this, "SMAA Area"s, SurfaceType::RT_DEFAULT, glTexture[1], true);

#elif defined(ENABLE_DX9)
   {
      IDirect3DTexture9 *sysTex, *tex;
      HRESULT hr = m_pD3DDevice->CreateTexture(SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT, 0, 0, D3DFMT_L8, D3DPOOL_SYSTEMMEM, &sysTex, nullptr);
      if (FAILED(hr))
         ReportError("Fatal Error: unable to create texture!"s, hr, __FILE__, __LINE__);
      hr = m_pD3DDevice->CreateTexture(SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT, 0, 0, D3DFMT_L8, D3DPOOL_DEFAULT, &tex, nullptr);
      if (FAILED(hr))
         ReportError("Fatal Error: out of VRAM!"s, hr, __FILE__, __LINE__);

      //!! use D3DXLoadSurfaceFromMemory
      D3DLOCKED_RECT locked;
      CHECKD3D(sysTex->LockRect(0, &locked, nullptr, 0));
      void* const pdest = locked.pBits;
      const void* const psrc = searchTexBytes;
      memcpy(pdest, psrc, SEARCHTEX_SIZE);
      CHECKD3D(sysTex->UnlockRect(0));

      CHECKD3D(m_pD3DDevice->UpdateTexture(sysTex, tex));
      SAFE_RELEASE(sysTex);

      m_SMAAsearchTexture = std::make_shared<Sampler>(this, "SMAA Search"s, tex, true);
   }
   {
      IDirect3DTexture9 *sysTex, *tex;
      HRESULT hr = m_pD3DDevice->CreateTexture(AREATEX_WIDTH, AREATEX_HEIGHT, 0, 0, D3DFMT_A8L8, D3DPOOL_SYSTEMMEM, &sysTex, nullptr);
      if (FAILED(hr))
         ReportError("Fatal Error: unable to create texture!"s, hr, __FILE__, __LINE__);
      hr = m_pD3DDevice->CreateTexture(AREATEX_WIDTH, AREATEX_HEIGHT, 0, 0, D3DFMT_A8L8, D3DPOOL_DEFAULT, &tex, nullptr);
      if (FAILED(hr))
         ReportError("Fatal Error: out of VRAM!"s, hr, __FILE__, __LINE__);

      //!! use D3DXLoadSurfaceFromMemory
      D3DLOCKED_RECT locked;
      CHECKD3D(sysTex->LockRect(0, &locked, nullptr, 0));
      void* const pdest = locked.pBits;
      const void* const psrc = areaTexBytes;
      memcpy(pdest, psrc, AREATEX_SIZE);
      CHECKD3D(sysTex->UnlockRect(0));

      CHECKD3D(m_pD3DDevice->UpdateTexture(sysTex, tex));
      SAFE_RELEASE(sysTex);

      m_SMAAareaTexture = std::make_shared<Sampler>(this, "SMAA Area"s, tex, true);
   }
#endif

   m_FBShader->SetTexture(ShaderUniform::areaTex, m_SMAAareaTexture);
   m_FBShader->SetTexture(ShaderUniform::searchTex, m_SMAAsearchTexture);
}

void RenderDevice::UploadTexture(ITexManCacheable* texture, const bool linearRGB)
{
   UploadTextures({ { texture, linearRGB } });
}

void RenderDevice::UploadTextures(const vector<std::pair<ITexManCacheable*, bool>>& textures)
{
#if defined(ENABLE_BGFX)
   // BGFX uploads and generates mipmaps on the render thread. Batched, as each submission costs two frames, while bounding a frame's work
   constexpr size_t batchSize = 64;
   for (size_t start = 0; start < textures.size(); start += batchSize)
   {
      vector<std::shared_ptr<Sampler>> samplers;
      for (size_t i = start; i < min(start + batchSize, textures.size()); i++)
         samplers.push_back(m_texMan.LoadTexture(textures[i].first, textures[i].second, false));
      // The frame mutex must only be acquired when no frame is pending: the render thread needs it to consume a pending frame
      while (m_framePending || !m_frameMutex.try_lock())
      {
         g_pplayer->ProcessOSMessages();
#ifdef __EMSCRIPTEN__
         emscripten_sleep(0);
#else
         Sleep(0);
#endif
      }
      {
         std::lock_guard lock(m_pendingTextureUploadsMutex);
         m_pendingTextureUploads.insert(m_pendingTextureUploads.end(), samplers.begin(), samplers.end());
      }
      SubmitRenderFrame(); // Submit texture uploads to render thread
      SubmitRenderFrame(); // Block until render thread has processed the pending texture uploads and mipmap generations
      m_frameMutex.unlock();
   }
#else
   for (const auto& [texture, linearRGB] : textures)
      m_texMan.LoadTexture(texture, linearRGB, false);
#endif
}

void RenderDevice::SetSamplerState(int unit, SamplerFilter filter, SamplerAddressMode clamp_u, SamplerAddressMode clamp_v)
{
#if defined(ENABLE_BGFX)
#elif defined(ENABLE_OPENGL)
   assert(std::size(m_samplerStateCache) == 3*3*6);
   int samplerStateId = min((int)clamp_u, 2) * 6 * 3
                      + min((int)clamp_v, 2) * 6
                      + min((int)filter, 5);
   GLuint sampler_state = m_samplerStateCache[samplerStateId];
   if (sampler_state == 0)
   {
      m_curStateChanges += 5;
      glGenSamplers(1, &sampler_state);
      m_samplerStateCache[samplerStateId] = sampler_state;
      static constexpr int glAddress[] = { GL_REPEAT, GL_CLAMP_TO_EDGE, GL_MIRRORED_REPEAT, GL_REPEAT };
      glSamplerParameteri(sampler_state, GL_TEXTURE_WRAP_S, glAddress[static_cast<unsigned int>(clamp_u)]);
      glSamplerParameteri(sampler_state, GL_TEXTURE_WRAP_T, glAddress[static_cast<unsigned int>(clamp_v)]);
      switch (filter)
      {
      default: assert(!"unknown filter");
      case SamplerFilter::SF_NONE: // No mipmapping
         glSamplerParameteri(sampler_state, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
         glSamplerParameteri(sampler_state, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
         glSamplerParameterf(sampler_state, GL_TEXTURE_MAX_ANISOTROPY, 1.0f);
         break;
      case SamplerFilter::SF_BILINEAR: // Bilinear texture filtering.
         glSamplerParameteri(sampler_state, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
         glSamplerParameteri(sampler_state, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
         glSamplerParameterf(sampler_state, GL_TEXTURE_MAX_ANISOTROPY, 1.0f);
         break;
      case SamplerFilter::SF_TRILINEAR: // Trilinear texture filtering.
         glSamplerParameteri(sampler_state, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
         glSamplerParameteri(sampler_state, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
         glSamplerParameterf(sampler_state, GL_TEXTURE_MAX_ANISOTROPY, 1.0f);
         break;
      case SamplerFilter::SF_ANISOTROPIC: // Anisotropic texture filtering.
         glSamplerParameteri(sampler_state, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
         glSamplerParameteri(sampler_state, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
         glSamplerParameterf(sampler_state, GL_TEXTURE_MAX_ANISOTROPY, m_maxaniso);
         break;
      case SamplerFilter::SF_PIXELATED: // Point magnification, filtered (anisotropic) minification.
         glSamplerParameteri(sampler_state, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
         glSamplerParameteri(sampler_state, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
         glSamplerParameterf(sampler_state, GL_TEXTURE_MAX_ANISOTROPY, m_maxaniso);
         break;
      }
   }
   glBindSampler(unit, sampler_state);
   m_curStateChanges++;
#elif defined(ENABLE_DX9)
   if (filter != m_bound_filter[unit])
   {
      switch (filter)
      {
      default:
      case SamplerFilter::SF_NONE:
         // Don't filter textures, no mipmapping.
         CHECKD3D(m_pD3DDevice->SetSamplerState(unit, D3DSAMP_MAGFILTER, D3DTEXF_POINT));
         CHECKD3D(m_pD3DDevice->SetSamplerState(unit, D3DSAMP_MINFILTER, D3DTEXF_POINT));
         CHECKD3D(m_pD3DDevice->SetSamplerState(unit, D3DSAMP_MIPFILTER, D3DTEXF_NONE));
         m_curStateChanges+=3;
         break;

      case SamplerFilter::SF_BILINEAR:
         // Interpolate in 2x2 texels, no mipmapping.
         CHECKD3D(m_pD3DDevice->SetSamplerState(unit, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR));
         CHECKD3D(m_pD3DDevice->SetSamplerState(unit, D3DSAMP_MINFILTER, D3DTEXF_LINEAR));
         CHECKD3D(m_pD3DDevice->SetSamplerState(unit, D3DSAMP_MIPFILTER, D3DTEXF_NONE));
         m_curStateChanges += 3;
         break;

      case SamplerFilter::SF_TRILINEAR:
         // Filter textures on 2 mip levels (interpolate in 2x2 texels). And filter between the 2 mip levels.
         CHECKD3D(m_pD3DDevice->SetSamplerState(unit, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR));
         CHECKD3D(m_pD3DDevice->SetSamplerState(unit, D3DSAMP_MINFILTER, D3DTEXF_LINEAR));
         CHECKD3D(m_pD3DDevice->SetSamplerState(unit, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR));
         m_curStateChanges += 3;
         break;

      case SamplerFilter::SF_ANISOTROPIC:
         // Full HQ anisotropic Filter. Should lead to driver doing whatever it thinks is best.
         CHECKD3D(m_pD3DDevice->SetSamplerState(unit, D3DSAMP_MAGFILTER, m_mag_aniso ? D3DTEXF_ANISOTROPIC : D3DTEXF_LINEAR));
         CHECKD3D(m_pD3DDevice->SetSamplerState(unit, D3DSAMP_MINFILTER, D3DTEXF_ANISOTROPIC));
         CHECKD3D(m_pD3DDevice->SetSamplerState(unit, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR));
         CHECKD3D(m_pD3DDevice->SetSamplerState(unit, D3DSAMP_MAXANISOTROPY, min(m_maxaniso, (DWORD)16)));
         m_curStateChanges += 4;
         break;

      case SamplerFilter::SF_PIXELATED:
         // Keep crisp texels when magnified, but filter (and mipmap) when minified to avoid aliasing.
         CHECKD3D(m_pD3DDevice->SetSamplerState(unit, D3DSAMP_MAGFILTER, D3DTEXF_POINT));
         CHECKD3D(m_pD3DDevice->SetSamplerState(unit, D3DSAMP_MINFILTER, D3DTEXF_ANISOTROPIC));
         CHECKD3D(m_pD3DDevice->SetSamplerState(unit, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR));
         CHECKD3D(m_pD3DDevice->SetSamplerState(unit, D3DSAMP_MAXANISOTROPY, min(m_maxaniso, (DWORD)16)));
         m_curStateChanges += 4;
         break;
      }
      m_bound_filter[unit] = filter;
   }
   if (clamp_u != m_bound_clampu[unit])
   {
      switch (clamp_u)
      {
         case SamplerAddressMode::SA_REPEAT: CHECKD3D(m_pD3DDevice->SetSamplerState(unit, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP)); m_curStateChanges++; break;
         case SamplerAddressMode::SA_CLAMP: CHECKD3D(m_pD3DDevice->SetSamplerState(unit, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP)); m_curStateChanges++; break;
         case SamplerAddressMode::SA_MIRROR: CHECKD3D(m_pD3DDevice->SetSamplerState(unit, D3DSAMP_ADDRESSU, D3DTADDRESS_MIRROR)); m_curStateChanges++; break;
      }
      m_bound_clampu[unit] = clamp_u;
   }
   if (clamp_v != m_bound_clampv[unit])
   {
      switch (clamp_v)
      {
         case SamplerAddressMode::SA_REPEAT: CHECKD3D(m_pD3DDevice->SetSamplerState(unit, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP)); m_curStateChanges++; break;
         case SamplerAddressMode::SA_CLAMP: CHECKD3D(m_pD3DDevice->SetSamplerState(unit, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP)); m_curStateChanges++; break;
         case SamplerAddressMode::SA_MIRROR: CHECKD3D(m_pD3DDevice->SetSamplerState(unit, D3DSAMP_ADDRESSV, D3DTADDRESS_MIRROR)); m_curStateChanges++; break;
      }
      m_bound_clampv[unit] = clamp_v;
   }
#endif
}

void RenderDevice::SetRenderState(const RenderState::RenderStates p1, const RenderState::RenderStateValue p2) 
{
   m_renderstate.SetRenderState(p1, p2);
}

void RenderDevice::SetRenderStateDepthBias(float bias)
{
   m_renderstate.SetRenderStateDepthBias(bias);
}

void RenderDevice::EnableAlphaBlend(const bool additiveBlending, const bool set_dest_blend, const bool set_blend_op)
{
   SetRenderState(RenderState::ALPHABLENDENABLE, RenderState::RS_TRUE);
   SetRenderState(RenderState::SRCBLEND, RenderState::SRC_ALPHA);
   if (set_dest_blend)
      SetRenderState(RenderState::DESTBLEND, additiveBlending ? RenderState::ONE : RenderState::INVSRC_ALPHA);
   if (set_blend_op)
      SetRenderState(RenderState::BLENDOP, RenderState::BLENDOP_ADD);
}

void RenderDevice::CopyRenderStates(const bool copyTo, RenderState& state)
{
   if (copyTo)
   {
      state.m_state = m_renderstate.m_state;
      state.m_depthBias = m_renderstate.m_depthBias;
   }
   else
   {
      m_renderstate.m_state = state.m_state;
      m_renderstate.m_depthBias = state.m_depthBias;
   }
}

void RenderDevice::ApplyRenderStates()
{
   m_renderstate.Apply(this);
}

void RenderDevice::CopyRenderAndShaderStates(const bool copyTo, RenderDeviceState& state)
{
   assert(state.m_rd == this);
   CopyRenderStates(copyTo, state.m_renderState);
   m_uiShader->m_state->CopyTo(copyTo, state.m_uiShaderState);
   m_basicShader->m_state->CopyTo(copyTo, state.m_basicShaderState);
   m_DMDShader->m_state->CopyTo(copyTo, state.m_DMDShaderState);
   m_FBShader->m_state->CopyTo(copyTo, state.m_FBShaderState);
   m_flasherShader->m_state->CopyTo(copyTo, state.m_flasherShaderState);
   m_lightShader->m_state->CopyTo(copyTo, state.m_lightShaderState);
   m_ballShader->m_state->CopyTo(copyTo, state.m_ballShaderState);
   if (m_stereoShader)
      m_stereoShader->m_state->CopyTo(copyTo, state.m_stereoShaderState);
}

void RenderDevice::SetClipPlane(const vec4 &plane, [[maybe_unused]] const Matrix3D &modelViewProj)
{
#if defined(__OPENGLES__)
   // FIXME GLES implement (or use BGFX OpenGL ES implementation)
   return;
#elif defined(ENABLE_BGFX)
   if (m_DMDShader->HasUniform(ShaderUniform::clip_plane)) // Used by the world space (in scene) display techniques
      m_DMDShader->SetVector(ShaderUniform::clip_plane, &plane);
   m_basicShader->SetVector(ShaderUniform::clip_plane, &plane);
   m_lightShader->SetVector(ShaderUniform::clip_plane, &plane);
   m_flasherShader->SetVector(ShaderUniform::clip_plane, &plane);
   m_ballShader->SetVector(ShaderUniform::clip_plane, &plane);
#elif defined(ENABLE_OPENGL)
   m_DMDShader->SetVector(ShaderUniform::clip_plane, &plane);
   m_basicShader->SetVector(ShaderUniform::clip_plane, &plane);
   m_lightShader->SetVector(ShaderUniform::clip_plane, &plane);
   m_flasherShader->SetVector(ShaderUniform::clip_plane, &plane);
   m_ballShader->SetVector(ShaderUniform::clip_plane, &plane);
#elif defined(ENABLE_DX9)
   // DX9 clip planes are expressed in clip space: transform the plane by the inverse transpose of the model view projection (reflection,
   // jitter and flip included). RenderView::ApplyClipPlane calls this again after each change of these transforms. The model is identity
   // after a space switch, so parts drawn with an object transform are still clipped in the coordinates of their reference space.
   Matrix3D mT = modelViewProj; // = world * reflected view * proj
   mT.Invert();
   mT.Transpose();
   const D3DXMATRIX m(mT);
   D3DXPLANE clipSpacePlane;
   const D3DXPLANE dxplane(plane.x, plane.y, plane.z, plane.w);
   D3DXPlaneTransform(&clipSpacePlane, &dxplane, &m);
   // Not set on the device here: draws are executed later, with the frame, and each probe and space switch records its own plane.
   // Each draw command captures the recorded plane and sets it when executed (see RenderCommand::Execute).
   m_recordedClipPlane = vec4(clipSpacePlane.a, clipSpacePlane.b, clipSpacePlane.c, clipSpacePlane.d);
   // The ball impostor cannot rely on the hardware clip plane (which is evaluated at the impostor quad depth, not at the
   // analytic surface depth), so it receives the plane and performs the clip test in its fragment shader
   m_ballShader->SetVector(ShaderUniform::clip_plane, &plane);
#endif
}

void RenderDevice::SubmitRenderFrame()
{
   // A pending command dependency is only valid for the frame being recorded: drop it to avoid keeping a pointer on a recycled pass
   m_nextRenderCommandDependency = nullptr;
   #ifdef ENABLE_BGFX
   if (!RenderThreadHost::Get().IsCurrentThread())
   {
      // post semaphore and wait for render thread to process frame
      assert(!m_framePending);
      m_framePending = true;
      m_frameNoPresent = true;
      m_frameMutex.unlock(); // release the lock and wait for render thread to process the frame
      m_frameReadySem.release();
      while (m_framePending || !m_frameMutex.try_lock())
      {
         g_pplayer->ProcessOSMessages();
#ifdef __EMSCRIPTEN__
         emscripten_sleep(0);
#else
         Sleep(0);
#endif
      }
      return;
   }
   #endif

   m_currentPass = nullptr;
   const bool rendered = m_renderFrame->Execute(m_logNextFrame);
   if (rendered)
      m_logNextFrame = false;
   m_lastPresentFrameTick = SDL_GetTicksNS() / 1000;
}

void RenderDevice::DiscardRenderFrame()
{
   m_currentPass = nullptr;
   // A pending command dependency is only valid for the frame being recorded: drop it to avoid keeping a pointer on a recycled pass
   m_nextRenderCommandDependency = nullptr;
   m_renderFrame->Discard();
   #ifdef ENABLE_BGFX
   ResetActiveView();
   #endif
}

void RenderDevice::SetRenderTarget(const string& name, RenderTarget* rt, const bool useRTContent, const bool forceNewPass)
{
   if (rt == nullptr)
   {
      m_currentPass = nullptr;
   }
   else if (m_currentPass == nullptr || !useRTContent || rt != m_currentPass->m_rt || forceNewPass)
   {
      m_currentPass = m_renderFrame->AddPass(name, rt);
      m_currentPass->m_mergeable = !forceNewPass;
      // Single layer rendering only applies to stereo (2 layers) render targets (other layered render targets like cubemap probes need all of their layers)
      m_currentPass->m_singleLayerRendering = rt->m_nLayers == 2 ? m_singleLayerRendering : -1;
      if (useRTContent && rt->m_lastRenderPass != nullptr)
      {
         for (auto precursors : rt->m_lastRenderPass->m_dependencies)
            m_currentPass->AddPrecursor(precursors);
         m_currentPass->AddPrecursor(rt->m_lastRenderPass);
      }
      rt->m_lastRenderPass = m_currentPass;
   }
}

bool RenderDevice::ResumePass(RenderPass* const pass)
{
   if (pass == nullptr || pass->m_rt->m_lastRenderPass != pass)
      return false;
   m_currentPass = pass;
   return true;
}

void RenderDevice::AddRenderTargetDependency(RenderTarget* rt, const bool needDepth)
{
   if (m_currentPass != nullptr && rt->m_lastRenderPass != nullptr)
   {
      rt->m_lastRenderPass->m_depthReadback |= needDepth;
      m_currentPass->AddPrecursor(rt->m_lastRenderPass);
   }
}

void RenderDevice::AddRenderTargetDependencyOnNextRenderCommand(RenderTarget* rt)
{
   assert(m_nextRenderCommandDependency == nullptr); // Only one dependency can be added on a render command
   m_nextRenderCommandDependency = rt->m_lastRenderPass;
}

void RenderDevice::Clear(const DWORD flags, const DWORD color)
{
   ApplyRenderStates();
   RenderCommand* cmd = m_renderFrame->NewCommand();
   cmd->SetClear(flags, color);
   cmd->m_dependency = m_nextRenderCommandDependency;
   m_nextRenderCommandDependency = nullptr;
   m_currentPass->Submit(cmd);
}

void RenderDevice::BlitRenderTarget(RenderTarget* source, RenderTarget* destination, bool copyColor, bool copyDepth, const int x1, const int y1, const int w1, const int h1, const int x2,
   const int y2, const int w2, const int h2, const int srcLayer, const int dstLayer)
{
   assert(m_currentPass->m_rt == destination); // We must be on a render pass targeted at the destination for correct render pass sorting
   AddRenderTargetDependency(source);
   RenderCommand* cmd = m_renderFrame->NewCommand();
   cmd->SetCopy(source, destination, copyColor, copyDepth, x1, y1, w1, h1, x2, y2, w2, h2, srcLayer, dstLayer);
   cmd->m_dependency = m_nextRenderCommandDependency;
   m_nextRenderCommandDependency = nullptr;
   m_currentPass->Submit(cmd);
}

void RenderDevice::DrawTexturedQuad(Shader* shader, const Vertex3D_TexelOnly* vertices, const bool isTransparent, const float depth)
{
   assert(shader == m_FBShader || shader == m_stereoShader); // FrameBuffer/Stereo shaders are the only ones using Position/Texture vertex format
   ApplyRenderStates();
   RenderCommand* cmd = m_renderFrame->NewCommand();
   cmd->SetDrawTexturedQuad(shader, vertices, isTransparent, depth);
   cmd->m_dependency = m_nextRenderCommandDependency;
   m_nextRenderCommandDependency = nullptr;
   m_currentPass->Submit(cmd);
}

void RenderDevice::DrawTexturedQuad(Shader* shader, const Vertex3D_NoTex2* vertices, const bool isTransparent, const float depth)
{
   assert(shader != m_FBShader && shader != m_stereoShader); // FrameBuffer/Stereo shaders are the only ones using Position/Texture vertex format
   ApplyRenderStates();
   RenderCommand* cmd = m_renderFrame->NewCommand();
   cmd->SetDrawTexturedQuad(shader, vertices, isTransparent, depth);
   cmd->m_dependency = m_nextRenderCommandDependency;
   m_nextRenderCommandDependency = nullptr;
   m_currentPass->Submit(cmd);
}

void RenderDevice::DrawFullscreenTexturedQuad(Shader* shader)
{
   assert(shader == m_FBShader || shader == m_stereoShader); // FrameBuffer/Stereo shaders are the only ones using Position/Texture vertex format
   static constexpr Vertex3Ds pos { 0.f, 0.f, 0.f };
   // A fullscreen pass is 2D: the clip plane a reflection probe enables (as the default state of its passes) must not apply to it.
   // Under DX9 the clip plane is fixed function, applied to every draw, and would clip the quad, which is given in clip space
   // (other backends only clip in the scene shaders)
   const RenderState::RenderStateValue clipPlane = m_renderstate.GetRenderState(RenderState::CLIPPLANEENABLE);
   m_renderstate.SetRenderState(RenderState::CLIPPLANEENABLE, RenderState::RS_FALSE);
   DrawMesh(shader, false, pos, 0.f, m_quadMeshBuffer, TRIANGLESTRIP, 0, 4);
   m_renderstate.SetRenderState(RenderState::CLIPPLANEENABLE, clipPlane);
}

void RenderDevice::DrawMesh(Shader* shader, const bool isTranparentPass, const Vertex3Ds& center, const float depthBias, std::shared_ptr<MeshBuffer> mb, const PrimitiveTypes type, const uint32_t startIndex, const uint32_t indexCount)
{
   RenderCommand* cmd = m_renderFrame->NewCommand();
   float depth;
   if (g_pplayer->m_renderer == nullptr)
      // This happens during startup for offscreen rendering (somewhat hacky)
      depth = 0.f;
   else if (g_pplayer->m_renderer->GetShadeMode() != Renderer::ShadeMode::Default)
      // Used by the new wireframe renderer: sort along the left eye view vector
      //depth = isTranparentPass ? g_pplayer->m_renderer->GetMVP().GetModelView().MultiplyVectorNoPerspective(center).z : -g_pplayer->m_renderer->GetMVP().GetModelView().MultiplyVectorNoPerspective(center).z;
      // back to front
      depth = g_pplayer->m_renderer->GetMVP().GetModelView(0).MultiplyVectorNoPerspective(center).z;
   else
      // Legacy sorting order (only along negative z axis, which is reversed for reflections).
      // This is completely wrong, but needed to preserve backward compatibility. We should sort along the view axis (especially for reflection probes)
      depth = g_pplayer->m_renderer->IsRenderPass(Renderer::REFLECTION_PASS) ? depthBias + center.z : depthBias - center.z;
   // We can not use the real opacity from render states since some legacy code uses the alpha part that writes to the depth buffer (rendered during transparent pass) to mask out opaque parts
   cmd->SetDrawMesh(shader, mb, type, startIndex, indexCount, isTranparentPass /* && !GetRenderState().IsOpaque() */, depth);
   cmd->m_dependency = m_nextRenderCommandDependency;
   m_nextRenderCommandDependency = nullptr;
   m_currentPass->Submit(cmd);
}

#if defined(ENABLE_BGFX)
void RenderDevice::DrawTransientMesh(Shader* shader, const bool isTransparentPass, const float depth, std::shared_ptr<UIListGeometry> geo,
   const PrimitiveTypes type, const uint32_t startIndex, const uint32_t indexCount)
{
   RenderCommand* cmd = m_renderFrame->NewCommand();
   cmd->SetDrawTransientMesh(shader, std::move(geo), type, startIndex, indexCount, isTransparentPass, depth);
   cmd->m_dependency = m_nextRenderCommandDependency;
   m_nextRenderCommandDependency = nullptr;
   m_currentPass->Submit(cmd);
}
#endif

void RenderDevice::DrawGaussianBlur(RenderTarget* source, RenderTarget* tmp, RenderTarget* dest, float kernel_size, int singleLayer)
{
   ShaderTechnique tech_h, tech_v;
   if (kernel_size < 8)
   {
      tech_h = ShaderTechnique::fb_blur_horiz7x7;
      tech_v = ShaderTechnique::fb_blur_vert7x7;
   }
   else if (kernel_size < 10)
   {
      tech_h = ShaderTechnique::fb_blur_horiz9x9;
      tech_v = ShaderTechnique::fb_blur_vert9x9;
   }
   else if (kernel_size < 12)
   {
      tech_h = ShaderTechnique::fb_blur_horiz11x11;
      tech_v = ShaderTechnique::fb_blur_vert11x11;
   }
   else if (kernel_size < 14)
   {
      tech_h = ShaderTechnique::fb_blur_horiz13x13;
      tech_v = ShaderTechnique::fb_blur_vert13x13;
   }
   else if (kernel_size < 17)
   {
      tech_h = ShaderTechnique::fb_blur_horiz15x15;
      tech_v = ShaderTechnique::fb_blur_vert15x15;
   }
   else if (kernel_size < 21)
   {
      tech_h = ShaderTechnique::fb_blur_horiz19x19;
      tech_v = ShaderTechnique::fb_blur_vert19x19;
   }
   else if (kernel_size < 25)
   {
      tech_h = ShaderTechnique::fb_blur_horiz23x23;
      tech_v = ShaderTechnique::fb_blur_vert23x23;
   }
   else if (kernel_size < 31)
   {
      tech_h = ShaderTechnique::fb_blur_horiz27x27;
      tech_v = ShaderTechnique::fb_blur_vert27x27;
   }
   else
   {
      tech_h = ShaderTechnique::fb_blur_horiz39x39;
      tech_v = ShaderTechnique::fb_blur_vert39x39;
   }

   RenderPass* const initial_rt = GetCurrentPass();
   RenderState initial_state;
   CopyRenderStates(true, initial_state);
   ResetRenderState();
   SetRenderState(RenderState::ALPHABLENDENABLE, RenderState::RS_FALSE);
   SetRenderState(RenderState::CULLMODE, RenderState::CULL_NONE);
   SetRenderState(RenderState::ZWRITEENABLE, RenderState::RS_FALSE);
   SetRenderState(RenderState::ZENABLE, RenderState::RS_FALSE);
   {
      m_FBShader->SetTextureNull(ShaderUniform::tex_fb_filtered);
      SetRenderTarget(initial_rt->m_name + " HBlur", tmp, false); // switch to temporary output buffer for horizontal phase of gaussian blur
      m_currentPass->m_singleLayerRendering = max(singleLayer, m_singleLayerRendering); // We support blurring a single layer (for anaglyph defocusing)
      AddRenderTargetDependency(source);
      m_FBShader->SetTexture(ShaderUniform::tex_fb_filtered, source->GetColorSampler());
      m_FBShader->SetVector(ShaderUniform::w_h_height, (float)(1.0 / source->GetWidth()), (float)(1.0 / source->GetHeight()), 1.0f, 1.0f);
      m_FBShader->SetTechnique(tech_h);
      DrawFullscreenTexturedQuad(m_FBShader);
   }
   {
      m_FBShader->SetTextureNull(ShaderUniform::tex_fb_filtered);
      SetRenderTarget(initial_rt->m_name + " VBlur", dest, false); // switch to output buffer for vertical phase of gaussian blur
      m_currentPass->m_singleLayerRendering = max(singleLayer, m_singleLayerRendering); // We support blurring a single layer (for anaglyph defocusing)
      AddRenderTargetDependency(tmp);
      m_FBShader->SetTexture(ShaderUniform::tex_fb_filtered, tmp->GetColorSampler());
      m_FBShader->SetVector(ShaderUniform::w_h_height, (float)(1.0 / tmp->GetWidth()), (float)(1.0 / tmp->GetHeight()), 1.0f, 1.0f);
      m_FBShader->SetTechnique(tech_v);
      DrawFullscreenTexturedQuad(m_FBShader);
   }
   CopyRenderStates(false, initial_state);
   SetRenderTarget(initial_rt->m_name, initial_rt->m_rt, true);
   initial_rt->MarkInterrupted();
}


////////////////////////////////////////////////////////////////////

void ReportFatalError(const HRESULT hr, const char* file, const int line)
{
#if defined(ENABLE_BGFX)
   const string msg = std::format("Fatal Error {:#010X} in {}:{}", (unsigned int)hr, file, line);
#elif defined(ENABLE_OPENGL)
   const string msg = std::format("Fatal Error {:#010X} {} in {}:{}", (unsigned int)hr, glErrorToString(hr), file, line);
#elif defined(ENABLE_DX9)
   const string msg = std::format("Fatal Error {} ({:#010X}: {}) at {}:{}", DXGetErrorString(hr), (unsigned int)hr, DXGetErrorDescription(hr), file, line);
#endif
   ShowFatalError(msg);
   assert(false);
   exit(-1);
}

void ReportError(const string& errorText, const HRESULT hr, const char* file, const int line)
{
#if defined(ENABLE_BGFX)
   const string msg = std::format("Error {:#010X} in {}:{}\n{}", (unsigned int)hr, file, line, errorText);
#elif defined(ENABLE_OPENGL)
   const string msg = std::format("Error {:#010X} {} in {}:{}\n{}", (unsigned int)hr, glErrorToString(hr), file, line, errorText);
#elif defined(ENABLE_DX9)
   const string msg = std::format("{} {} ({:#010X}: {}) at {}:{}", errorText, DXGetErrorString(hr), (unsigned int)hr, DXGetErrorDescription(hr), file, line);
#endif
   ShowError(msg);
}
