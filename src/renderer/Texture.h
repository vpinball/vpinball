// license:GPLv3+

#pragma once

#include "unordered_dense.h"

#include "math/math.h"
#include "parts/pinbinary.h"

#include <atomic>

#define MIN_TEXTURE_SIZE 8u

class ITexManCacheable
{
public:
   virtual ~ITexManCacheable() = default;
   virtual uint64_t GetLiveHash() const = 0;
   virtual bool IsOpaque() const = 0;
   virtual std::shared_ptr<const class BaseTexture> GetRawBitmap(bool resizeOnLowMem, unsigned int maxTexDimension) const = 0;
   virtual const string& GetName() const = 0;
};


///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
//
// Image data block stored in main memory, meant to be uploaded for GPU sampling
//
class BaseTexture final : public ITexManCacheable
{
public:
   enum Format
   { // RGB/RGBA formats must be ordered R, G, B (and optionally A), except SBGRA
      BW,        // Linear BW image, 1 byte per texel
      BW_FP32,   // Linear BW image, 1 float per texel
      RGB,       // Linear RGB without alpha channel, 1 byte per channel
      RGBA,      // Linear RGB with alpha channel, 1 byte per channel
      SRGB,      // sRGB without alpha channel, 1 byte per channel
      SRGBA,     // sRGB with alpha channel, 1 byte per channel
      SRGB565,   // sRGB without alpha channel, 5.6.5 RGB encoding
      RGB_FP16,  // Linear RGB, 1 half float per channel
      RGBA_FP16, // Linear RGB with alpha channel, 1 half float per channel
      RGB_FP32,  // Linear RGB, 1 float per channel
      RGBA_FP32, // Linear RGB with alpha channel, 1 float per channel
      SBGRA,     // sRGB with alpha channel, 1 byte per channel, ordered B, G, R, A (a little endian 0xAARRGGBB: plugin frames, SDL_ttf text)
   };

   ~BaseTexture() override;

   static std::shared_ptr<BaseTexture> Create(const unsigned int w, const unsigned int h, const Format format) noexcept;
#if defined(ENABLE_BGFX)
   static std::shared_ptr<BaseTexture> CreateCompressedOnly(std::shared_ptr<const struct CompressedTexture> compressed, const Format format, const bool isOpaque) noexcept;
#endif
   static std::shared_ptr<BaseTexture> CreateFromFile(const std::filesystem::path &filename, unsigned int maxTexDimension = 0, bool resizeOnLowMem = false) noexcept;
   static std::shared_ptr<BaseTexture> CreateFromData(const void *data, const size_t size, const bool isImageData = true, unsigned int maxTexDimension = 0, bool resizeOnLowMem = false) noexcept;
   static void Update(std::shared_ptr<BaseTexture>& texture, const unsigned int w, const unsigned int h, const Format format, const void *image); // Update eventually recreating the texture

   static constexpr bool IsLinearFormat(const Format format) { return (format != SRGB && format != SRGBA && format != SRGB565 && format != SBGRA); }
   static Format GetFormatWithAlpha(const Format format)
   {
      switch (format)
      {
         case BW:        assert(false); return BW; // return RGBA ?
         case BW_FP32:   assert(false); return BW_FP32; // return RGBA_FP32 ?
         case RGB:       return RGBA;
         case RGBA:      return RGBA;
         case SRGB:      return SRGBA;
         case SRGBA:     return SRGBA;
         case SRGB565:   return SRGBA;
         case SBGRA:     return SBGRA;
         case RGB_FP16:  return RGBA_FP16;
         case RGBA_FP16: return RGBA_FP16;
         case RGB_FP32:  return RGBA_FP32;
         case RGBA_FP32: return RGBA_FP32;
         default:        assert(false); return format;
      }
   }
   static const string& GetFormatString(const Format format)
   {
      static const std::array<string, 12> FormatNames{ "BW"s, "BW FP32"s, "RGB"s, "RGBA"s, "sRGB"s, "sRGBA"s, "sRGB 565"s, "RGB FP16"s, "RGBA FP16"s, "RGB FP32"s, "RGBA FP32"s, "sBGRA"s };
      if (format >= BW && format <= SBGRA)
         return FormatNames[format];
      else
      {
         assert(false);
         static const string invalid = "Invalid"s;
         return invalid;
      }
   }

   uint64_t GetLiveHash() const override { return m_liveHash; }
   std::shared_ptr<const BaseTexture> GetRawBitmap(bool resizeOnLowMem, unsigned int maxTexDimension) const override { std::shared_ptr<const BaseTexture> ptr = m_selfPointer.lock(); assert(ptr); return ptr; }
   void SetName(const string& name) { m_name = name; }
   const string& GetName() const override { return m_name; }

   void FlipY();
   bool Save(const std::filesystem::path& filepath) const;

   unsigned int width() const  { return m_width; }
   unsigned int height() const { return m_height; }
   unsigned int pitch() const; // pitch in bytes = m_width * bytes_per_pixel, no padding/alignment
   void* data()                { return m_data; }
   const void* datac() const   { return m_data; }
   bool HasAlpha() const       { return m_format == RGBA || m_format == SRGBA || m_format == RGBA_FP16 || m_format == RGBA_FP32; }

   std::shared_ptr<BaseTexture> GetAlias(Format format) const; // Get an alias of this texture in a different format. Alias share the texture life and update cycle

   std::shared_ptr<BaseTexture> Convert(Format format) const; // Always create a new instance, even if target format is source format are matching
   std::shared_ptr<BaseTexture> ToBGRA() const; // swap R and B channels, also tonemaps floating point buffers during conversion and adds an opaque alpha channel (if format with missing alpha), solely triggered by windows UI
   std::shared_ptr<BaseTexture> NewWithAlpha() const { return Convert(GetFormatWithAlpha(m_format)); }
   struct SDL_Surface* ToSDLSurface() const; // Create a new SDL_Surface initialized with this texture content

   bool m_resizedOnLowMem = false;
   unsigned int m_realWidth, m_realHeight;
   const Format m_format;

#if defined(ENABLE_BGFX)
   mutable std::shared_ptr<const struct CompressedTexture> m_compressed;
#endif

   bool IsOpaqueComputed() const { return !m_isOpaqueDirty; }
   bool IsOpaque() const override { UpdateOpaque(); return m_isOpaque; }
   void SetIsOpaque(const bool v) const { const std::lock_guard<std::mutex> lock(m_lazyMutex); m_isOpaque = v; m_isOpaqueDirty = false; }

   static size_t EstimateGPUSize(Format format, unsigned int width, unsigned int height); // Uncompressed, with mipmaps
   size_t GetEstimatedGPUSize() const; // On the GPU: of the compressed data if any, with mipmaps

private:
   BaseTexture(const unsigned int w, const unsigned int h, const Format format, const bool allocate = true);
   static std::shared_ptr<BaseTexture> CreateFromFreeImage(struct FIBITMAP *dib, const bool isImageData, unsigned int maxTexDimension, bool resizeOnLowMem) noexcept; // also free's/delete's the dib inside!

   void UpdateOpaque() const;

   const unsigned int m_width, m_height;
   const uint64_t m_liveHash;
   uint8_t* const m_data;

   string m_name;

   // Keep a weak pointer on ourself to be able to derive a shared_ptr to implement ITexManCacheable without maintaining a strong reference
   std::weak_ptr<BaseTexture> m_selfPointer;

   // These field are (lazily) computed from the data, therefore they do not impact the constness of the object
   // Written under m_lazyMutex (shared between threads). Dirty flags are cleared after the value is set, so a reader seeing a clear flag needs no lock
   mutable std::mutex m_lazyMutex; // Taken after m_aliasMutex
   mutable std::atomic<bool> m_isOpaqueDirty { true };
   mutable std::atomic<bool> m_isOpaque { true };
   mutable std::mutex m_aliasMutex;
   mutable ankerl::unordered_dense::map<Format, std::shared_ptr<BaseTexture>> m_aliases;
};


///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
//
// Image definition, based on a source file data blob
//
class Texture final : public ITexManCacheable
{
public:
   static Texture *CreateFromFile(const std::filesystem::path& filename, const bool isImageData = true);
   static Texture *CreateFromObjectReader(IObjectReader& reader, PinTable * const pt);
   ~Texture() override;

   void Save(IObjectWriter &writer, class PinTable *pt) const;

   uint64_t GetLiveHash() const override { return m_liveHash; }
   const string& GetName() const override { return m_name; }
   void SetIsOpaque(const bool v) const;

   std::shared_ptr<const BaseTexture> GetRawBitmap(bool resizeOnLowMem, unsigned int maxTexDimension) const override; // Lazily created view of the image, suitable for GPU sampling

   size_t GetEstimatedGPUSize() const; // Of the decoded image if alive, otherwise from the image's size

   size_t GetFileSize() const { return m_ppb->m_buffer.size(); }
   const uint8_t *GetFileRaw() const { return m_ppb->m_buffer.data(); }
   const std::filesystem::path& GetFilePath() const { return m_ppb->m_path; }
   bool SaveFile(const std::filesystem::path &filename) const { return m_ppb->WriteToFile(filename); }

   // Replaces the stored file blob (e.g. re-encoded to another format), keeping the cached bitmap: after a lossy re-encode, it
   // shows the previous decode until the table is reloaded
   void SetFromFileData(const std::filesystem::path &filename, vector<uint8_t> filedata)
   {
      m_ppb->m_path = filename;
      m_ppb->m_buffer = std::move(filedata);
      m_isContentHashDirty = true;
   }

   uint64_t GetContentHash() const; // Hash (XXH3) of the image file data, computed when first needed
   // Same image file data, exactly: file sizes, then hashes (computing them if needed) and, when both match, the whole file data
   // byte by byte. Matches are rare, so the full comparison mostly runs on actual duplicates
   bool HasSameContent(const Texture &other) const;
   bool IsOpaque() const override { UpdateOpaque(); return m_isOpaque; }
   bool IsHDR() const;

public:
   string m_name; // Image name (used as a unique identifier)
   float m_alphaTestValue = static_cast<float>(-1.0 / 255.0); // Alpha test value (defaults to negative, that is to say disabled)
   // FIXME should be const, but invalid sizes from some files are fixed when decoding the image datablock (atomic as this may run on a worker thread)
   mutable std::atomic<unsigned int> m_width { 0 };
   mutable std::atomic<unsigned int> m_height { 0 };

private:
   Texture(string name, PinBinary* ppb, unsigned int width, unsigned int height); // Private to forbid uninitialized objects

   void UpdateOpaque() const;

   PinBinary *const m_ppb; // Original data blob of the image, always defined
   const uint64_t m_liveHash;

   // These fields are (lazily) computed from the data, therefore they do not impact the constness of the object
   mutable std::weak_ptr<BaseTexture> m_imageBuffer; // Decoded version of the texture in a format suitable for GPU sampling. Note that width and height of the decoded block can be different than width and height of the image since the surface can be limited to smaller sizes by the user or memory
   mutable std::mutex m_decodeMutex; // Serializes the lazy decode, so concurrent requests decode once (taken before m_imageBufferMutex)
   mutable std::mutex m_imageBufferMutex; // Guards m_imageBuffer and the hash/opacity writes below, held briefly (preload & compression workers race the logic thread)
   // Dirty flags are cleared after the value is set, so a reader seeing a clear flag needs no lock
   mutable std::atomic<bool> m_isContentHashDirty { true };
   mutable uint64_t m_contentHash = 0;
   mutable std::atomic<bool> m_isOpaqueDirty { true };
   mutable std::atomic<bool> m_isOpaque { true };
};


///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
//
// Helper functions
//

#ifdef ENABLE_SSE_OPTIMIZATIONS
// SSSE3 paths: static if the build targets SSSE3 (BGFX, GCC/Clang builds, ARM through sse2neon), else checked at runtime (MSVC GL/DX9: SSE2)
#if !defined(__SSSE3__) && defined(_MSC_VER) && !(defined(_M_ARM) || defined(_M_ARM64) || defined(__arm__) || defined(__arm64__) || defined(__aarch64__))
__forceinline bool HasSSSE3()
{
   static const bool ssse3 = [] { int cpuInfo[4]; __cpuid(cpuInfo, 1); return (cpuInfo[2] & (1 << 9)) != 0; }();
   return ssse3;
}
#else
constexpr bool HasSSSE3() { return true; }
#endif
#if defined(_M_ARM64) || defined(__aarch64__)
// AArch64: RGB <-> RGBA conversions with NEON's (de)interleaving loads/stores instead of emulated SSSE3 shuffles
#define TEXTURE_NEON_INTERLEAVE
#endif
#endif

// Copy and convert from BGRA to RGBA (=swap R and B channels), optionally overwriting alpha (forced to 0xFF if opaque=true).
// Source and destination buffers must be 4 bytes per pixel
template<bool opaque>
inline void copy_bgra_rgba(unsigned int* const __restrict dst, const unsigned int* const __restrict src, const size_t size)
{
    size_t o = 0;

#ifdef ENABLE_SSE_OPTIMIZATIONS
    // align output writes
    for (; ((reinterpret_cast<size_t>(dst+o) & 15) != 0) && o < size; ++o)
    {
       const unsigned int rgba = src[o];
       unsigned int tmp = (_rotl(rgba, 16) & 0x00FF00FFu) | (rgba & 0xFF00FF00u);
       if (opaque)
          tmp |= 0xFF000000u;
       dst[o] = tmp;
    }

    const __m128i alphaFF = _mm_set1_epi32(0xFF000000u);
    if (HasSSSE3())
    {
       // swap bytes 0 and 2 (b and r) of each pixel
       const __m128i swapBR = _mm_setr_epi8(2, 1, 0, 3, 6, 5, 4, 7, 10, 9, 8, 11, 14, 13, 12, 15);
       for (; o+3 < size; o+=4)
       {
          __m128i rgba = _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(src+o)), swapBR);
          if (opaque)
             rgba = _mm_or_si128(rgba, alphaFF);
          _mm_store_si128(reinterpret_cast<__m128i*>(dst+o), rgba);
       }
    }
    else
    {
       const __m128i brMask = _mm_set1_epi32(0x00FF00FFu);
       for (; o+3 < size; o+=4)
       {
          const __m128i srco = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src+o));
          __m128i ga = _mm_andnot_si128(brMask, srco);    // mask g and a
          if (opaque)
             ga = _mm_or_si128(ga, alphaFF);
          const __m128i br = _mm_and_si128(brMask, srco); // mask b and r
          // swap b and r, then or g and a back again
          const __m128i rb = _mm_shufflehi_epi16(_mm_shufflelo_epi16(br, _MM_SHUFFLE(2, 3, 0, 1)), _MM_SHUFFLE(2, 3, 0, 1));
          _mm_store_si128(reinterpret_cast<__m128i*>(dst+o), _mm_or_si128(ga, rb));
       }
    }
    // leftover writes below
#else
#pragma message ("Warning: No SSE texture conversion")
#endif

    for (; o < size; ++o)
    {
       const unsigned int rgba = src[o];
       unsigned int tmp = (_rotl(rgba, 16) & 0x00FF00FFu) | (rgba & 0xFF00FF00u);
       if (opaque)
          tmp |= 0xFF000000u;
       dst[o] = tmp;
    }
}

// Copy and convert from RGBA to RGB, optionally swapping R and B channels (bgr=true).
// Source must be 4, and destination buffer 3 bytes per pixel
template<bool bgr>
inline void copy_rgba_rgb(unsigned char* const __restrict dst, const unsigned int* const __restrict src, const size_t size)
{
    size_t o = 0;

#ifdef ENABLE_SSE_OPTIMIZATIONS // actually uses SSSE3
    if (HasSSSE3())
    {
       // align output writes
       if (!bgr)
       {
          for (; ((reinterpret_cast<size_t>(dst + o*3) & 15) != 0) && o < size; ++o)
          {
             const unsigned int rgba = src[o];
             dst[o*3    ] = rgba & 0xFF;
             dst[o*3 + 1] = (rgba >> 8) & 0xFF;
             dst[o*3 + 2] = (rgba >> 16) & 0xFF;
          }
       }
       else
          for (; ((reinterpret_cast<size_t>(dst + o*3) & 15) != 0) && o < size; ++o)
          {
             const unsigned int rgba = src[o];
             dst[o*3    ] = (rgba >> 16) & 0xFF;
             dst[o*3 + 1] = (rgba >> 8) & 0xFF;
             dst[o*3 + 2] = rgba & 0xFF;
          }

#ifdef TEXTURE_NEON_INTERLEAVE
       for (; o+15 < size; o+=16)
       {
          const uint8x16x4_t c = vld4q_u8(reinterpret_cast<const uint8_t*>(src + o));
          const uint8x16x3_t d = { { bgr ? c.val[2] : c.val[0], c.val[1], bgr ? c.val[0] : c.val[2] } };
          vst3q_u8(dst + o*3, d);
       }
#else
       // Shuffle masks to extract RGB from RGBA (discard alpha channel)
       const __m128i mask0a = bgr ? _mm_setr_epi8(2, 1, 0, 6, 5, 4, 10, 9, 8, 14, 13, 12, -1, -1, -1, -1) : _mm_setr_epi8(0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14, -1, -1, -1, -1);
       const __m128i mask0b = bgr ? _mm_setr_epi8(-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 2, 1, 0, 6) : _mm_setr_epi8(-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 0, 1, 2, 4);
       const __m128i mask1a = bgr ? _mm_setr_epi8(5, 4, 10, 9, 8, 14, 13, 12, -1, -1, -1, -1, -1, -1, -1, -1) : _mm_setr_epi8(5, 6, 8, 9, 10, 12, 13, 14, -1, -1, -1, -1, -1, -1, -1, -1);
       const __m128i mask1b = bgr ? _mm_setr_epi8(-1, -1, -1, -1, -1, -1, -1, -1, 2, 1, 0, 6, 5, 4, 10, 9) : _mm_setr_epi8(-1, -1, -1, -1, -1, -1, -1, -1, 0, 1, 2, 4, 5, 6, 8, 9);
       const __m128i mask2  = bgr ? _mm_setr_epi8(8, 14, 13, 12, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1) : _mm_setr_epi8(10, 12, 13, 14, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1);
       const __m128i mask2b = bgr ? _mm_setr_epi8(-1, -1, -1, -1, 2, 1, 0, 6, 5, 4, 10, 9, 8, 14, 13, 12) : _mm_setr_epi8(-1, -1, -1, -1, 0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14);

       for (; o+15 < size; o+=16)
       {
          const __m128i c[4] = { 
             _mm_loadu_si128((__m128i *)(src + o)), 
             _mm_loadu_si128((__m128i *)(src + o + 4)), 
             _mm_loadu_si128((__m128i *)(src + o + 8)), 
             _mm_loadu_si128((__m128i *)(src + o + 12)) 
          };
          
          _mm_store_si128((__m128i *)(dst + o*3     ), _mm_or_si128(_mm_shuffle_epi8(c[0], mask0a), _mm_shuffle_epi8(c[1], mask0b)));
          _mm_store_si128((__m128i *)(dst + o*3 + 16), _mm_or_si128(_mm_shuffle_epi8(c[1], mask1a), _mm_shuffle_epi8(c[2], mask1b)));
          _mm_store_si128((__m128i *)(dst + o*3 + 32), _mm_or_si128(_mm_shuffle_epi8(c[2], mask2),  _mm_shuffle_epi8(c[3], mask2b)));
       }
#endif
    }
    else
#endif
    {
       for (; o+3 < size; o+=4)
       {
          if (!bgr)
          {
             const unsigned int rgba0 = src[o];
             dst[o*3     ] = rgba0 & 0xFF;
             dst[o*3 +  1] = (rgba0 >> 8) & 0xFF;
             dst[o*3 +  2] = (rgba0 >> 16) & 0xFF;
             const unsigned int rgba1 = src[o + 1];
             dst[o*3 +  3] = rgba1 & 0xFF;
             dst[o*3 +  4] = (rgba1 >> 8) & 0xFF;
             dst[o*3 +  5] = (rgba1 >> 16) & 0xFF;
             const unsigned int rgba2 = src[o + 2];
             dst[o*3 +  6] = rgba2 & 0xFF;
             dst[o*3 +  7] = (rgba2 >> 8) & 0xFF;
             dst[o*3 +  8] = (rgba2 >> 16) & 0xFF;
             const unsigned int rgba3 = src[o + 3];
             dst[o*3 +  9] = rgba3 & 0xFF;
             dst[o*3 + 10] = (rgba3 >> 8) & 0xFF;
             dst[o*3 + 11] = (rgba3 >> 16) & 0xFF;
          }
          else
          {
             const unsigned int rgba0 = src[o];
             dst[o*3     ] = (rgba0 >> 16) & 0xFF;
             dst[o*3 +  1] = (rgba0 >> 8) & 0xFF;
             dst[o*3 +  2] = rgba0 & 0xFF;
             const unsigned int rgba1 = src[o + 1];
             dst[o*3 +  3] = (rgba1 >> 16) & 0xFF;
             dst[o*3 +  4] = (rgba1 >> 8) & 0xFF;
             dst[o*3 +  5] = rgba1 & 0xFF;
             const unsigned int rgba2 = src[o + 2];
             dst[o*3 +  6] = (rgba2 >> 16) & 0xFF;
             dst[o*3 +  7] = (rgba2 >> 8) & 0xFF;
             dst[o*3 +  8] = rgba2 & 0xFF;
             const unsigned int rgba3 = src[o + 3];
             dst[o*3 +  9] = (rgba3 >> 16) & 0xFF;
             dst[o*3 + 10] = (rgba3 >> 8) & 0xFF;
             dst[o*3 + 11] = rgba3 & 0xFF;
          }
       }
    }

    if (!bgr)
    {
       for (; o < size; ++o)
       {
          const unsigned int rgba = src[o];
          dst[o*3    ] = rgba & 0xFF;
          dst[o*3 + 1] = (rgba >> 8) & 0xFF;
          dst[o*3 + 2] = (rgba >> 16) & 0xFF;
       }
    }
    else
       for (; o < size; ++o)
       {
          const unsigned int rgba = src[o];
          dst[o*3    ] = (rgba >> 16) & 0xFF;
          dst[o*3 + 1] = (rgba >> 8) & 0xFF;
          dst[o*3 + 2] = rgba & 0xFF;
       }
}

// Copy and convert from RGB to RGBA, optionally swapping R and B channels (bgr=true).
// Source must be 3, and destination buffer 4 bytes per pixel
template<bool bgr>
inline void copy_rgb_rgba(unsigned int* const __restrict dst, const unsigned char* const __restrict src, const size_t size)
{
    size_t o = 0;

#ifdef ENABLE_SSE_OPTIMIZATIONS // actually uses SSSE3
    if (HasSSSE3())
    {
       // align output writes
       if (!bgr)
       {
          for (; ((reinterpret_cast<size_t>(dst + o) & 15) != 0) && o < size; ++o)
             dst[o] = (unsigned int)src[o*3] | ((unsigned int)src[o*3 + 1] << 8) | ((unsigned int)src[o*3 + 2] << 16) | (255u << 24);
       }
       else
          for (; ((reinterpret_cast<size_t>(dst + o) & 15) != 0) && o < size; ++o)
             dst[o] = (unsigned int)src[o*3 + 2] | ((unsigned int)src[o*3 + 1] << 8) | ((unsigned int)src[o*3] << 16) | (255u << 24);

#ifdef TEXTURE_NEON_INTERLEAVE
       const uint8x16_t alpha = vdupq_n_u8(255);
       for (; o+15 < size; o+=16)
       {
          const uint8x16x3_t c = vld3q_u8(src + o*3);
          const uint8x16x4_t d = { { bgr ? c.val[2] : c.val[0], c.val[1], bgr ? c.val[0] : c.val[2], alpha } };
          vst4q_u8(reinterpret_cast<uint8_t*>(dst + o), d);
       }
#else
       const __m128i mask  = bgr ? _mm_setr_epi8(2, 1, 0, -1, 5, 4, 3, -1, 8, 7, 6, -1, 11, 10, 9, -1) : _mm_setr_epi8(0, 1, 2, -1, 3, 4, 5, -1, 6, 7, 8, -1, 9, 10, 11, -1);
       const __m128i alpha = _mm_set1_epi32(0xFF000000u); // alpha set to be 255
       for (; o+15 < size; o+=16)
       {
          const __m128i c[3] = { _mm_loadu_si128((__m128i *)(src + o*3)), _mm_loadu_si128((__m128i *)(src + o*3 + 16)), _mm_loadu_si128((__m128i *)(src + o*3 + 32)) };
          _mm_store_si128((__m128i *)(dst + o     ), _mm_or_si128(_mm_shuffle_epi8(                           c[0], mask), alpha));
          _mm_store_si128((__m128i *)(dst + o +  4), _mm_or_si128(_mm_shuffle_epi8(_mm_alignr_epi8(c[1], c[0], 12), mask), alpha));
          _mm_store_si128((__m128i *)(dst + o +  8), _mm_or_si128(_mm_shuffle_epi8(_mm_alignr_epi8(c[2], c[1],  8), mask), alpha));
          _mm_store_si128((__m128i *)(dst + o + 12), _mm_or_si128(_mm_shuffle_epi8(_mm_alignr_epi8(c[2], c[2],  4), mask), alpha));
       }
#endif
    }
    else
#endif
    {
       for (; o+3 < size; o+=4)
       {
          const unsigned int tmpa = *((unsigned int *)&src[o*3]);
          const unsigned int tmpb = *((unsigned int *)&src[o*3 + 4]);
          const unsigned int tmpc = *((unsigned int *)&src[o*3 + 8]);

          const unsigned tmp0 = (tmpa & 0xFFFFFFu) | (255u << 24);
          const unsigned tmp1 = (((tmpa >> 24) | (tmpb << 8)) & 0xFFFFFFu) | (255u << 24);
          const unsigned tmp2 = (((tmpb >> 16) | (tmpc << 16)) & 0xFFFFFFu) | (255u << 24);
          const unsigned tmp3 = (tmpc >> 8) | (255u << 24);

          if (bgr)
          {
             dst[o    ] = (_rotl(tmp0, 16) & 0x00FF00FFu) | (tmp0 & 0xFF00FF00u);
             dst[o + 1] = (_rotl(tmp1, 16) & 0x00FF00FFu) | (tmp1 & 0xFF00FF00u);
             dst[o + 2] = (_rotl(tmp2, 16) & 0x00FF00FFu) | (tmp2 & 0xFF00FF00u);
             dst[o + 3] = (_rotl(tmp3, 16) & 0x00FF00FFu) | (tmp3 & 0xFF00FF00u);
          }
          else
          {
             dst[o    ] = tmp0;
             dst[o + 1] = tmp1;
             dst[o + 2] = tmp2;
             dst[o + 3] = tmp3;
          }
       }
    }

    if (!bgr)
    {
       for (; o < size; ++o)
          dst[o] = (unsigned int)src[o*3] | ((unsigned int)src[o*3 + 1] << 8) | ((unsigned int)src[o*3 + 2] << 16) | (255u << 24);
    }
    else
       for (; o < size; ++o)
          dst[o] = (unsigned int)src[o*3 + 2] | ((unsigned int)src[o*3 + 1] << 8) | ((unsigned int)src[o*3] << 16) | (255u << 24);
}

// Copy and convert from RGB565 (16bpp) to RGBA (32bpp), expanding the 5/6/5-bit channels to 8 bits.
// Magic-constant algos (x*527+23)>>6 and (x*259+33)>>6 for proper mapping white to white, black to black, and inbetween
inline void copy_rgb565_rgba(unsigned int* const __restrict dst, const uint16_t* const __restrict src, const size_t size)
{
   static constexpr uint8_t lum32[] = { 0, 8, 16, 25, 33, 41, 49, 58, 66, 74, 82, 90, 99, 107, 115, 123, 132, 140, 148, 156, 165, 173, 181, 189, 197, 206, 214, 222, 230, 239, 247, 255 };
   static constexpr uint8_t lum64[] = { 0, 4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 45, 49, 53, 57, 61, 65, 69, 73, 77, 81, 85, 89, 93, 97, 101, 105, 109, 113, 117, 121, 125, 130, 134, 138,
                                        142, 146, 150, 154, 158, 162, 166, 170, 174, 178, 182, 186, 190, 194, 198, 202, 206, 210, 215, 219, 223, 227, 231, 235, 239, 243, 247, 251, 255 };

   size_t o = 0;

#ifdef ENABLE_SSE_OPTIMIZATIONS
   // align output writes
   for (; ((reinterpret_cast<size_t>(dst + o) & 15) != 0) && o < size; ++o)
   {
      const uint16_t rgb565 = src[o];
      dst[o] = 0xFF000000u | (lum32[rgb565 & 0x1F] << 16) | (lum64[(rgb565 >> 5) & 0x3F] << 8) | lum32[(rgb565 >> 11) & 0x1F];
   }

   const __m128i mask5   = _mm_set1_epi16(0x1F);
   const __m128i mask6   = _mm_set1_epi16(0x3F);
   const __m128i c527    = _mm_set1_epi16(527);
   const __m128i c23     = _mm_set1_epi16(23);
   const __m128i c259    = _mm_set1_epi16(259);
   const __m128i c33     = _mm_set1_epi16(33);
   const __m128i alphaHi = _mm_set1_epi16(static_cast<short>(0xFF00u));
   for (; o + 8 <= size; o += 8)
   {
      const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + o)); // 8x rgb565

      const __m128i hi5 = _mm_srli_epi16(v, 11);                      // bits 11..15 (0..31) -> byte0
      const __m128i g6  = _mm_and_si128(_mm_srli_epi16(v, 5), mask6); // bits  5..10 (0..63) -> byte1
      const __m128i lo5 = _mm_and_si128(v, mask5);                    // bits  0.. 4 (0..31) -> byte2

      // exact expansion, bit-identical to lum32/lum64; max product 31*527+23=16360 fits in unsigned 16-bit, result is in the low byte
      const __m128i e_hi = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(hi5, c527), c23), 6);
      const __m128i e_g  = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(g6,  c259), c33), 6);
      const __m128i e_lo = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(lo5, c527), c23), 6);

      // pack two bytes into each 16-bit lane, then interleave the two halves into AoS RGBA
      const __m128i rg = _mm_or_si128(e_hi, _mm_slli_epi16(e_g, 8)); // lane = [byte0, byte1]
      const __m128i ba = _mm_or_si128(e_lo, alphaHi);                // lane = [byte2, 0xFF]

      _mm_store_si128(reinterpret_cast<__m128i*>(dst + o    ), _mm_unpacklo_epi16(rg, ba));
      _mm_store_si128(reinterpret_cast<__m128i*>(dst + o + 4), _mm_unpackhi_epi16(rg, ba));
   }
#else
#pragma message ("Warning: No SSE RGB565 texture conversion")
#endif
   for (; o < size; ++o)
   {
      const uint16_t rgb565 = src[o];
      dst[o] = 0xFF000000u | (lum32[rgb565 & 0x1F] << 16) | (lum64[(rgb565 >> 5) & 0x3F] << 8) | lum32[(rgb565 >> 11) & 0x1F];
   }
}

// Copy and convert from fp16 RGB to RGBA.
// Source must be 3, and destination buffer 4 uint16s per pixel
inline void copy_rgb_rgba(uint16_t *const __restrict dst, const uint16_t *const __restrict src, const size_t size)
{
    size_t o = 0;

#ifdef ENABLE_SSE_OPTIMIZATIONS // actually uses SSSE3
    if (HasSSSE3())
    {
#ifdef TEXTURE_NEON_INTERLEAVE
       const uint16x8_t alpha = vdupq_n_u16(0x3C00); // = 1.f in fp16
       const size_t simd_end = size & ~(size_t)7;
       for (; o < simd_end; o += 8)
       {
          const uint16x8x3_t c = vld3q_u16(src + o*3);
          const uint16x8x4_t d = { { c.val[0], c.val[1], c.val[2], alpha } };
          vst4q_u16(dst + o*4, d);
       }
#else
       // process 8 pixels per iteration (3 loads of 128bits RGB -> 4 stores of 128bits RGBA)
       const __m128i shuf  = _mm_setr_epi8(0, 1, 2, 3, 4, 5, -1, -1, 6, 7, 8, 9, 10, 11, -1, -1);
       const __m128i shuf2 = _mm_setr_epi8(4, 5, 6, 7, 8, 9, -1, -1, 10, 11, 12, 13, 14, 15, -1, -1);
       const __m128i alpha = _mm_setr_epi16(0, 0, 0, 0x3C00, 0, 0, 0, 0x3C00); // 0x3C00 = 1.f in fp16
       const size_t simd_end = size & ~(size_t)7;
       for (; o < simd_end; o += 8)
       {
          const __m128i s0 = _mm_loadu_si128((const __m128i*)(src + o*3));      // R0 G0 B0 R1 G1 B1 R2 G2
          const __m128i s1 = _mm_loadu_si128((const __m128i*)(src + o*3 + 8));  // B2 R3 G3 B3 R4 G4 B4 R5
          const __m128i s2 = _mm_loadu_si128((const __m128i*)(src + o*3 + 16)); // G5 B5 R6 G6 B6 R7 G7 B7

          _mm_storeu_si128((__m128i*)(dst + o*4),      _mm_or_si128(_mm_shuffle_epi8(s0, shuf), alpha));
          _mm_storeu_si128((__m128i*)(dst + o*4 + 8),  _mm_or_si128(_mm_shuffle_epi8(_mm_alignr_epi8(s1, s0, 12), shuf), alpha));
          _mm_storeu_si128((__m128i*)(dst + o*4 + 16), _mm_or_si128(_mm_shuffle_epi8(_mm_alignr_epi8(s2, s1, 8), shuf), alpha));
          _mm_storeu_si128((__m128i*)(dst + o*4 + 24), _mm_or_si128(_mm_shuffle_epi8(s2, shuf2), alpha));
       }
#endif
    }
#endif
    for (; o < size; ++o)
    {
       dst[o*4 + 0] = src[o*3 + 0];
       dst[o*4 + 1] = src[o*3 + 1];
       dst[o*4 + 2] = src[o*3 + 2];
       dst[o*4 + 3] = 0x3C00; // = 1.f in fp16
    }
}

// Copy and convert from fp32 RGB to RGBA.
// Source must be 3, and destination buffer 4 floats per pixel
inline void copy_rgb_rgba(float* const __restrict dst, const float* const __restrict src, const size_t size)
{
    size_t o = 0;

#ifdef ENABLE_SSE_OPTIMIZATIONS // actually uses SSSE3
    if (HasSSSE3())
    {
#ifdef TEXTURE_NEON_INTERLEAVE
       const float32x4_t alpha = vdupq_n_f32(1.f);
       const size_t simd_end = size & ~(size_t)3;
       for (; o < simd_end; o += 4)
       {
          const float32x4x3_t c = vld3q_f32(src + o*3);
          const float32x4x4_t d = { { c.val[0], c.val[1], c.val[2], alpha } };
          vst4q_f32(dst + o*4, d);
       }
#else
       // process 4 pixels per iteration (3 loads of 128bits RGB -> 4 stores of 128bits RGBA)
       const __m128i mask  = _mm_setr_epi32(0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0);
       const __m128i alpha = _mm_setr_epi32(0, 0, 0, 0x3F800000); // = 1.f in fp32
       const size_t simd_end = size & ~(size_t)3;
       for (; o < simd_end; o += 4)
       {
          const __m128i s0 = _mm_loadu_si128((const __m128i*)(src + o*3));     // R0 G0 B0 R1
          const __m128i s1 = _mm_loadu_si128((const __m128i*)(src + o*3 + 4)); // G1 B1 R2 G2
          const __m128i s2 = _mm_loadu_si128((const __m128i*)(src + o*3 + 8)); // B2 R3 G3 B3

          _mm_storeu_si128((__m128i*)(dst + o*4),      _mm_or_si128(_mm_and_si128(s0, mask), alpha));
          _mm_storeu_si128((__m128i*)(dst + o*4 + 4),  _mm_or_si128(_mm_and_si128(_mm_alignr_epi8(s1, s0, 12), mask), alpha));
          _mm_storeu_si128((__m128i*)(dst + o*4 + 8),  _mm_or_si128(_mm_and_si128(_mm_alignr_epi8(s2, s1,  8), mask), alpha));
          _mm_storeu_si128((__m128i*)(dst + o*4 + 12), _mm_or_si128(_mm_srli_si128(s2, 4), alpha));
       }
#endif
    }
#endif
    for (; o < size; ++o)
    {
       dst[o*4 + 0] = src[o*3 + 0];
       dst[o*4 + 1] = src[o*3 + 1];
       dst[o*4 + 2] = src[o*3 + 2];
       dst[o*4 + 3] = 1.f;
    }
}


#ifdef ENABLE_SSE_OPTIMIZATIONS
// Expands an RGB half pixel to 4 float lanes (lane 3 is 0), exactly as half2float, including denormals, Inf and NaN.
// Reads only the 6 bytes of the pixel, so it is safe on the last pixel of a buffer
#if defined(HALF_FLOAT_NATIVE) && (defined(_M_ARM64) || defined(__aarch64__))
// ARM64: one native conversion of 4 halves (base ARMv8.0; __m128 is float32x4_t through sse2neon), the conversion half2float uses
#define HALF_SIMD_NATIVE_ARM64
inline __m128 half3_to_float4(const uint16_t* __restrict const s)
{
   const uint16_t h[4] = { s[0], s[1], s[2], 0 };
   return vcvt_f32_f16(vreinterpret_f16_u16(vld1_u16(h)));
}
#else
// Integer only, apart from denormals, which are computed from normal floats: and float math on denormal operands costs a lot, so use FTZ!
inline __m128 half3_to_float4(const uint16_t* __restrict const s)
{
   int32_t lo;
   memcpy(&lo, s, sizeof(lo));
   const __m128i h = _mm_unpacklo_epi16(_mm_insert_epi16(_mm_cvtsi32_si128(lo), s[2], 2), _mm_setzero_si128());
   const __m128i em = _mm_and_si128(h, _mm_set1_epi32(0x7FFF));
   // Normal: exponent rebiased from 15 to 127. Inf/NaN (exponent 31): rebiased twice, to 255, keeping the mantissa (NaN payload)
   __m128i bits = _mm_add_epi32(_mm_slli_epi32(em, 13), _mm_set1_epi32(112 << 23));
   bits = _mm_add_epi32(bits, _mm_and_si128(_mm_cmpgt_epi32(em, _mm_set1_epi32(0x7BFF)), _mm_set1_epi32(112 << 23)));
   // Denormal or zero (exponent 0, mantissa m): one more exponent step gives 2^-14 * (1 + m/1024), minus 2^-14 leaves m * 2^-24, exactly (Sterbenz lemma)
   const __m128i isDenorm = _mm_cmplt_epi32(em, _mm_set1_epi32(0x0400));
   const __m128 denorm = _mm_sub_ps(_mm_castsi128_ps(_mm_add_epi32(bits, _mm_set1_epi32(1 << 23))), _mm_set1_ps(1.f / 16384.f));
#ifdef __SSE4_1__
   const __m128 f = _mm_blendv_ps(_mm_castsi128_ps(bits), denorm, _mm_castsi128_ps(isDenorm));
#else
   const __m128 f = _mm_or_ps(_mm_and_ps(_mm_castsi128_ps(isDenorm), denorm), _mm_andnot_ps(_mm_castsi128_ps(isDenorm), _mm_castsi128_ps(bits)));
#endif
   return _mm_or_ps(f, _mm_castsi128_ps(_mm_slli_epi32(_mm_and_si128(h, _mm_set1_epi32(0x8000)), 16)));
}
#endif
#endif

// Copy and convert from fp16 RGB to fp32 RGBA (alpha 1), exactly as half2float.
// Source must be 3 uint16s, and destination buffer 4 floats per pixel
inline void half2float_rgb_rgba(float* const __restrict dst, const uint16_t* const __restrict src, const size_t size)
{
   for (size_t o = 0; o < size; ++o)
   {
#ifdef ENABLE_SSE_OPTIMIZATIONS
      // Lane 3 is +0.0 (all bits clear): OR-ing in 1.0 sets alpha
      _mm_storeu_ps(dst + o * 4, _mm_or_ps(half3_to_float4(src + o * 3), _mm_setr_ps(0.f, 0.f, 0.f, 1.f)));
#else
      dst[o * 4 + 0] = half2float(src[o * 3 + 0]);
      dst[o * 4 + 1] = half2float(src[o * 3 + 1]);
      dst[o * 4 + 2] = half2float(src[o * 3 + 2]);
      dst[o * 4 + 3] = 1.f;
#endif
   }
}

// Copy and convert from BGR to RGB (=swap R and B channels).
// Source and destination buffers must be 3 bytes per pixel
inline void copy_bgr_rgb(unsigned char *const __restrict dst, const unsigned char *const __restrict src, const size_t size)
{
    size_t o = 0;

#ifdef ENABLE_SSE_OPTIMIZATIONS // actually uses SSSE3
    if (HasSSSE3())
    {
       // align output writes
       for (; ((reinterpret_cast<size_t>(dst + o*3) & 15) != 0) && o < size; ++o)
       {
          dst[o*3    ] = src[o*3 + 2];
          dst[o*3 + 1] = src[o*3 + 1];
          dst[o*3 + 2] = src[o*3 + 0];
       }

#ifdef TEXTURE_NEON_INTERLEAVE
       for (; o+15 < size; o+=16)
       {
          const uint8x16x3_t c = vld3q_u8(src + o*3);
          const uint8x16x3_t d = { { c.val[2], c.val[1], c.val[0] } };
          vst3q_u8(dst + o*3, d);
       }
#else
       const __m128i mask0a = _mm_setr_epi8(2, 1, 0, 5, 4, 3, 8, 7, 6, 11, 10, 9, 14, 13, 12, -1);
       const __m128i mask0b = _mm_setr_epi8(-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 1);
       const __m128i mask1a = _mm_setr_epi8(-1, 15, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1);
       const __m128i mask1b = _mm_setr_epi8(0, -1, 4, 3, 2, 7, 6, 5, 10, 9, 8, 13, 12, 11, -1, 15);
       const __m128i mask1c = _mm_setr_epi8(-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 0, -1);
       const __m128i mask2a = _mm_setr_epi8(14, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1);
       const __m128i mask2b = _mm_setr_epi8(-1, 3, 2, 1, 6, 5, 4, 9, 8, 7, 12, 11, 10, 15, 14, 13);
       for (; o+15 < size; o+=16)
       {
          const __m128i c[3] = { _mm_loadu_si128((__m128i *)(src + o*3)), _mm_loadu_si128((__m128i *)(src + o*3 + 16)), _mm_loadu_si128((__m128i *)(src + o*3 + 32)) };
          _mm_store_si128((__m128i *)(dst + o*3     ), _mm_or_si128(_mm_shuffle_epi8(c[0], mask0a), _mm_shuffle_epi8(c[1], mask0b)));
          _mm_store_si128((__m128i *)(dst + o*3 + 16), _mm_or_si128(_mm_or_si128(_mm_shuffle_epi8(c[0], mask1a), _mm_shuffle_epi8(c[1], mask1b)), _mm_shuffle_epi8(c[2], mask1c)));
          _mm_store_si128((__m128i *)(dst + o*3 + 32), _mm_or_si128(_mm_shuffle_epi8(c[1], mask2a), _mm_shuffle_epi8(c[2], mask2b)));
       }
#endif
    }
#endif

    for (; o < size; ++o)
    {
       dst[o*3    ] = src[o*3 + 2];
       dst[o*3 + 1] = src[o*3 + 1];
       dst[o*3 + 2] = src[o*3 + 0];
    }
}

// Convert fp32 (4 bytes) to fp16 (2 bytes)
// As float2half_noLUT(): rounds toward zero; and |src| < 2^-14 is 20-30x slower on x86 without FTZ!
inline void float2half(uint16_t* const __restrict dst, const float* const __restrict src, const size_t size)
{
    size_t o = 0;

#if !(defined(_M_ARM) || defined(_M_ARM64) || defined(__arm__) || defined(__arm64__) || defined(__aarch64__)) || defined(__RPI__) || defined(__RK3588__)
#ifdef ENABLE_SSE_OPTIMIZATIONS
    // align output writes
    for (; ((reinterpret_cast<size_t>(dst+o) & 15) != 0) && o < size; ++o)
       dst[o] = float2half_noLUT(src[o]);

    // see https://gist.github.com/rygorous/2156668, extended to 2 values/loop-iteration
    const __m128 mabs = _mm_castsi128_ps(_mm_set1_epi32(0x7FFFFFFF));
    const __m128 f32infty = _mm_castsi128_ps(_mm_set1_epi32(255 << 23));
    const __m128 expinf = _mm_castsi128_ps(_mm_set1_epi32((255 ^ 31) << 23));
    const __m128 f16max = _mm_castsi128_ps(_mm_set1_epi32((127 + 16) << 23));
    const __m128 magic = _mm_castsi128_ps(_mm_set1_epi32(15 << 23));

    for (; o+7 < size; o+=8)
    {
       const __m128 srco[2] = { _mm_loadu_ps(src + o), _mm_loadu_ps(src + o + 4) };

       const __m128 fabs[2] = { _mm_and_ps(mabs, srco[0]), _mm_and_ps(mabs, srco[1]) };
       const __m128 justsign[2] = { _mm_andnot_ps(mabs, srco[0]), _mm_andnot_ps(mabs, srco[1]) };

       const __m128 infnancase[2] = { _mm_xor_ps(expinf, fabs[0]), _mm_xor_ps(expinf, fabs[1]) };
       const __m128 clamped[2] = { _mm_min_ps(f16max, fabs[0]), _mm_min_ps(f16max, fabs[1]) };
       const __m128 b_notnormal[2] = { _mm_cmpnlt_ps(fabs[0], f32infty), _mm_cmpnlt_ps(fabs[1], f32infty) };
       const __m128 scaled[2] = { _mm_mul_ps(clamped[0], magic), _mm_mul_ps(clamped[1], magic) };

#ifdef __SSE4_1__
       const __m128 merged[2] = { _mm_blendv_ps(scaled[0], infnancase[0], b_notnormal[0]), _mm_blendv_ps(scaled[1], infnancase[1], b_notnormal[1]) };
#else
       const __m128 merge1[2] = { _mm_and_ps(b_notnormal[0], infnancase[0]), _mm_and_ps(b_notnormal[1], infnancase[1]) };
       const __m128 merge2[2] = { _mm_andnot_ps(b_notnormal[0], scaled[0]), _mm_andnot_ps(b_notnormal[1], scaled[1]) };
       const __m128 merged[2] = { _mm_or_ps(merge1[0], merge2[0]), _mm_or_ps(merge1[1], merge2[1]) };
#endif

       const __m128i shifted[2] = { _mm_slli_epi32(_mm_castps_si128(merged[0]), 3), _mm_slli_epi32(_mm_castps_si128(merged[1]), 3) };
       __m128i result[2] = { _mm_or_si128(shifted[0], _mm_castps_si128(justsign[0])), _mm_or_si128(shifted[1], _mm_castps_si128(justsign[1])) };

#ifdef __SSE4_1__
       // the fp16 values are the upper halves of the 32 bit lanes (so packus cannot saturate)
       _mm_store_si128((__m128i*)(dst+o), _mm_packus_epi32(_mm_srli_epi32(result[0], 16), _mm_srli_epi32(result[1], 16)));
#else
       result[0] = _mm_shufflelo_epi16(result[0], _MM_SHUFFLE(3, 1, 3, 1));
       result[1] = _mm_shufflelo_epi16(result[1], _MM_SHUFFLE(3, 1, 3, 1));
       result[0] = _mm_shufflehi_epi16(result[0], _MM_SHUFFLE(3, 1, 3, 1));
       result[1] = _mm_shufflehi_epi16(result[1], _MM_SHUFFLE(3, 1, 3, 1));
       const __m128 resultc = _mm_shuffle_ps(_mm_castsi128_ps(result[0]), _mm_castsi128_ps(result[1]), _MM_SHUFFLE(2, 0, 2, 0));
       _mm_store_ps((float*)(dst+o), resultc);
#endif
    }
    // leftover writes below
#else
#pragma message ("Warning: No SSE texture conversion")
#endif
#endif

    for (; o < size; ++o)
       dst[o] = float2half_noLUT(src[o]);
}

// Convert fp32 (4 bytes) to fp16 (2 bytes), with removed f16max/inf/nan handling (i.e. if this is sure to be NOT there in the input data)
// As float2half_noLUT(): rounds toward zero; and |src| < 2^-14 is 20-30x slower on x86 without FTZ!
inline void float2half_noF16MaxInfNaN(uint16_t *const __restrict dst, const float *const __restrict src, const size_t size)
{
    size_t o = 0;

#if !(defined(_M_ARM) || defined(_M_ARM64) || defined(__arm__) || defined(__arm64__) || defined(__aarch64__)) || defined(__RPI__) || defined(__RK3588__)
#ifdef ENABLE_SSE_OPTIMIZATIONS
    // align output writes
    for (; ((reinterpret_cast<size_t>(dst+o) & 15) != 0) && o < size; ++o)
       dst[o] = float2half_noLUT(src[o]);

    // see https://gist.github.com/rygorous/2156668, extended to 2 values/loop-iteration, removed f16max/inf/nan handling
    const __m128 sign = _mm_castsi128_ps(_mm_set1_epi32(0x80000000));
    const __m128 magic = _mm_castsi128_ps(_mm_set1_epi32(15 << 23));

    for (; o+7 < size; o+=8)
    {
       const __m128 srco[2] = { _mm_loadu_ps(src + o), _mm_loadu_ps(src + o + 4) };

       const __m128 scaled[2] = { _mm_mul_ps(srco[0], magic), _mm_mul_ps(srco[1], magic) };
       const __m128 justsign[2] = { _mm_and_ps(srco[0], sign), _mm_and_ps(srco[1], sign) };
       const __m128i shifted[2] = { _mm_slli_epi32(_mm_castps_si128(scaled[0]), 3), _mm_slli_epi32(_mm_castps_si128(scaled[1]), 3) };
       __m128i result[2] = { _mm_or_si128(shifted[0], _mm_castps_si128(justsign[0])), _mm_or_si128(shifted[1], _mm_castps_si128(justsign[1])) };

#ifdef __SSE4_1__
       // the fp16 values are the upper halves of the 32 bit lanes (so packus cannot saturate)
       _mm_store_si128((__m128i*)(dst+o), _mm_packus_epi32(_mm_srli_epi32(result[0], 16), _mm_srli_epi32(result[1], 16)));
#else
       result[0] = _mm_shufflelo_epi16(result[0], _MM_SHUFFLE(3, 1, 3, 1));
       result[1] = _mm_shufflelo_epi16(result[1], _MM_SHUFFLE(3, 1, 3, 1));
       result[0] = _mm_shufflehi_epi16(result[0], _MM_SHUFFLE(3, 1, 3, 1));
       result[1] = _mm_shufflehi_epi16(result[1], _MM_SHUFFLE(3, 1, 3, 1));
       const __m128 finalc = _mm_shuffle_ps(_mm_castsi128_ps(result[0]), _mm_castsi128_ps(result[1]), _MM_SHUFFLE(2, 0, 2, 0));
       _mm_store_ps((float*)(dst+o), finalc);
#endif
    }
    // leftover writes below
#else
#pragma message ("Warning: No SSE texture conversion")
#endif
#endif

    for (; o < size; ++o)
       dst[o] = float2half_noLUT(src[o]);
}

// Convert fp32 (4 bytes) to fp16 (2 bytes), with removed signed/f16max/inf/nan handling (i.e. if this is sure to be NOT there in the input data)
// As float2half_noLUT(): rounds toward zero; and |src| < 2^-14 is 20-30x slower on x86 without FTZ!
inline void float2half_pos_noF16MaxInfNaN(uint16_t *const __restrict dst, const float *const __restrict src, const size_t size)
{
    size_t o = 0;

#if !(defined(_M_ARM) || defined(_M_ARM64) || defined(__arm__) || defined(__arm64__) || defined(__aarch64__)) || defined(__RPI__) || defined(__RK3588__)
#ifdef ENABLE_SSE_OPTIMIZATIONS
    // align output writes
    for (; ((reinterpret_cast<size_t>(dst+o) & 15) != 0) && o < size; ++o)
       dst[o] = float2half_noLUT(src[o]);

    // see https://gist.github.com/rygorous/2156668, extended to 2 values/loop-iteration, removed signed/f16max/inf/nan handling
    const __m128 magic = _mm_castsi128_ps(_mm_set1_epi32(15 << 23));

    for (; o+7 < size; o+=8)
    {
       const __m128 srco[2] = { _mm_loadu_ps(src + o), _mm_loadu_ps(src + o + 4) };

       const __m128 scaled[2] = { _mm_mul_ps(srco[0], magic), _mm_mul_ps(srco[1], magic) };
       __m128i result[2] = { _mm_slli_epi32(_mm_castps_si128(scaled[0]), 3), _mm_slli_epi32(_mm_castps_si128(scaled[1]), 3) };

#ifdef __SSE4_1__
       // the fp16 values are the upper halves of the 32 bit lanes (so packus cannot saturate)
       _mm_store_si128((__m128i*)(dst+o), _mm_packus_epi32(_mm_srli_epi32(result[0], 16), _mm_srli_epi32(result[1], 16)));
#else
       result[0] = _mm_shufflelo_epi16(result[0], _MM_SHUFFLE(3, 1, 3, 1));
       result[1] = _mm_shufflelo_epi16(result[1], _MM_SHUFFLE(3, 1, 3, 1));
       result[0] = _mm_shufflehi_epi16(result[0], _MM_SHUFFLE(3, 1, 3, 1));
       result[1] = _mm_shufflehi_epi16(result[1], _MM_SHUFFLE(3, 1, 3, 1));
       const __m128 finalc = _mm_shuffle_ps(_mm_castsi128_ps(result[0]), _mm_castsi128_ps(result[1]), _MM_SHUFFLE(2, 0, 2, 0));
       _mm_store_ps((float*)(dst+o), finalc);
#endif
    }
    // leftover writes below
#else
#pragma message ("Warning: No SSE texture conversion")
#endif
#endif

    for (; o < size; ++o)
       dst[o] = float2half_noLUT(src[o]);
}

// Find minimum and maximum in the fp32 input
inline Vertex2D min_max(const float* const __restrict src, const size_t size)
{
    Vertex2D minmax(FLT_MAX,-FLT_MAX);
    size_t o = 0;

#ifdef ENABLE_SSE_OPTIMIZATIONS
    // align
    for (; ((reinterpret_cast<size_t>(src+o) & 15) != 0) && o < size; ++o)
    {
       const float f = src[o];
       if (f < minmax.x)
          minmax.x = f;
       if (f > minmax.y)
          minmax.y = f;
    }

    __m128 min128 = _mm_set1_ps(minmax.x);
    __m128 max128 = _mm_set1_ps(minmax.y);
    for (; o + 3 < size; o += 4)
    {
       const __m128 f = _mm_load_ps(src+o);
       min128 = _mm_min_ps(min128, f);
       max128 = _mm_max_ps(max128, f);
    }

    minmax.x = _mm_cvtss_f32(sseHorizontalMin(min128));
    minmax.y = _mm_cvtss_f32(sseHorizontalMax(max128));
    // leftovers below
#else
#pragma message ("Warning: No SSE texture conversion")
#endif

    for (; o < size; ++o)
    {
       const float f = src[o];
       if (f < minmax.x)
          minmax.x = f;
       if (f > minmax.y)
          minmax.y = f;
    }

    return minmax;
}
