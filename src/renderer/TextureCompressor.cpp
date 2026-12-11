// license:GPLv3+

#include "core/stdafx.h"

#if defined(ENABLE_BGFX)

#include "TextureCompressor.h"
#include "Texture.h"
#include "utils/color.h"

#include <bx/allocator.h>
#include <bx/error.h>
#include <bimg/bimg.h>
#include <bimg/encode.h>
#include <bc6h/basisu_bc6h.h>
#include <bc7f/basisu_bc7f.h>
#include <miniz/miniz.h>

#include <atomic>
#include <bit>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <thread>
#include <unordered_set>

namespace
{
   struct CacheHeader
   {
      char magic[4] = { 'V', 'P', 'X', 'T' };
      uint32_t version = 5;
      uint32_t format = 0;
      uint32_t srcFormat = 0;
      uint32_t opaque = 0;
      uint32_t width = 0;
      uint32_t height = 0;
      uint32_t numMips = 0;
      uint64_t dataSize = 0; // Size of the uncompressed texture data
      uint64_t packedSize = 0; // Size of the deflated data stored in the file
   };

   bool IsCacheFormat(uint32_t format)
   {
      switch (static_cast<bgfx::TextureFormat::Enum>(format))
      {
      case bgfx::TextureFormat::BC1:
      case bgfx::TextureFormat::BC3:
      case bgfx::TextureFormat::BC6HU:
      case bgfx::TextureFormat::BC7:
      case bgfx::TextureFormat::ASTC4x4:
      case bgfx::TextureFormat::ASTC6x6:
      case bgfx::TextureFormat::ETC2:
      case bgfx::TextureFormat::ETC2A:
      case bgfx::TextureFormat::RGB9E5F:
      case bgfx::TextureFormat::RG11B10F: return true;
      default: return false;
      }
   }

   std::shared_ptr<const CompressedTexture> ReadCacheFile(const std::filesystem::path& cacheFile, CacheHeader& header)
   {
      std::ifstream in(cacheFile, std::ios::binary);
      if (!in || !in.read(reinterpret_cast<char*>(&header), sizeof(header)) || memcmp(header.magic, CacheHeader().magic, 4) != 0 || header.version != CacheHeader().version)
         return nullptr;
      if (!IsCacheFormat(header.format) || header.width == 0 || header.height == 0 || header.width > 16384 || header.height > 16384
         || header.numMips != static_cast<uint32_t>(1 + static_cast<int>(floor(log2(max(header.width, header.height)))))
         || header.dataSize != bimg::imageGetSize(nullptr, header.width, header.height, 1, false, true, 1, static_cast<bimg::TextureFormat::Enum>(header.format))
         || header.dataSize > std::numeric_limits<mz_ulong>::max() || header.packedSize == 0 || header.packedSize > compressBound(static_cast<mz_ulong>(header.dataSize)))
         return nullptr;
      vector<uint8_t> packed(static_cast<size_t>(header.packedSize));
      if (!in.read(reinterpret_cast<char*>(packed.data()), static_cast<std::streamsize>(header.packedSize)))
         return nullptr;
      auto result = std::make_shared<CompressedTexture>();
      result->format = static_cast<bgfx::TextureFormat::Enum>(header.format);
      result->width = header.width;
      result->height = header.height;
      result->numMips = static_cast<uint8_t>(header.numMips);
      result->data.resize(header.dataSize);
      mz_ulong unpackedSize = static_cast<mz_ulong>(header.dataSize);
      if (uncompress(result->data.data(), &unpackedSize, packed.data(), static_cast<mz_ulong>(header.packedSize)) != Z_OK || unpackedSize != header.dataSize)
         return nullptr;
      return result;
   }

   const bool s_encodersInit = []()
   {
      basist::bc7f::init();
      basist::astc_6x6_hdr::fast_encode_bc6h_init();
      return true;
   }();

   // From an RGB or RGBA image to a RGBA one half-sized (rounded down, at least 1), averaging 2x2 texels
   // (as 2x+1 < sw and 2y+1 < sh, the 4 texels are fixed offsets from the top left one (the same texel twice if sw or sh is 1))
   template <bool isSrgb, unsigned int srcBpp>
   void Downsample(const uint8_t* __restrict const src, unsigned int sw, unsigned int sh, uint8_t* __restrict const dst, unsigned int dw, unsigned int dh)
   {
      assert(dw == max(1u, sw >> 1) && dh == max(1u, sh >> 1));
      const size_t rowStride = static_cast<size_t>(sw) * srcBpp;
      const size_t dy = sh > 1 ? rowStride : 0;
      const unsigned int dx = sw > 1 ? srcBpp : 0;
      uint8_t* __restrict d = dst;
      for (unsigned int y = 0; y < dh; y++)
      {
         const uint8_t* __restrict s = src + static_cast<size_t>(y) * 2 * rowStride;
         for (unsigned int x = 0; x < dw; x++, s += 2 * srcBpp, d += 4)
         {
            const uint8_t* const p0 = s;
            const uint8_t* const p1 = s + dx;
            const uint8_t* const p2 = s + dy;
            const uint8_t* const p3 = s + dy + dx;
            for (int c = 0; c < 3; c++)
            {
               if constexpr (isSrgb)
                  d[c] = sRGB8(0.25f * ((InvsRGB8(p0[c]) + InvsRGB8(p1[c])) + (InvsRGB8(p2[c]) + InvsRGB8(p3[c]))));
               else
                  d[c] = static_cast<uint8_t>((p0[c] + p1[c] + p2[c] + p3[c] + 2) >> 2);
            }
            if constexpr (srcBpp == 4)
               d[3] = static_cast<uint8_t>((p0[3] + p1[3] + p2[3] + p3[3] + 2) >> 2);
            else
               d[3] = 255;
         }
      }
   }

   // Same as Downsample, but RGBA floats.
   // Note: denormal fp32 inputs (only from float images) are slow on x86 without DAZ (see utils/denormals.h), so the texture loading and render threads set it
   void DownsampleFloat(const float* __restrict const src, unsigned int sw, unsigned int sh, float* __restrict const dst, unsigned int dw, unsigned int dh)
   {
      assert(dw == max(1u, sw >> 1) && dh == max(1u, sh >> 1));
      const size_t rowStride = static_cast<size_t>(sw) * 4;
      const size_t dy = sh > 1 ? rowStride : 0;
      const unsigned int dx = sw > 1 ? 4 : 0;
      float* __restrict d = dst;
      for (unsigned int y = 0; y < dh; y++)
      {
         const float* __restrict s = src + static_cast<size_t>(y) * 2 * rowStride;
         for (unsigned int x = 0; x < dw; x++, s += 2 * 4, d += 4)
         {
            const float* const p[4] = { s, s + dx, s + dy, s + dy + dx };
#ifdef ENABLE_SSE_OPTIMIZATIONS
            const __m128 sum = _mm_add_ps(_mm_add_ps(_mm_loadu_ps(p[0]), _mm_loadu_ps(p[1])), _mm_add_ps(_mm_loadu_ps(p[2]), _mm_loadu_ps(p[3])));
            _mm_storeu_ps(d, _mm_mul_ps(sum, _mm_set1_ps(0.25f)));
#else
            for (int c = 0; c < 4; c++)
               d[c] = 0.25f * ((p[0][c] + p[1][c]) + (p[2][c] + p[3][c]));
#endif
         }
      }
   }

   // Same as Downsample, but RGB halfs
   void DownsampleHalf(const uint16_t* __restrict const src, unsigned int sw, unsigned int sh, uint16_t* __restrict const dst, unsigned int dw, unsigned int dh)
   {
      assert(dw == max(1u, sw >> 1) && dh == max(1u, sh >> 1));
      const size_t rowStride = static_cast<size_t>(sw) * 3;
      const size_t dy = sh > 1 ? rowStride : 0;
      const unsigned int dx = sw > 1 ? 3 : 0;
      uint16_t* __restrict d = dst;
      for (unsigned int y = 0; y < dh; y++)
      {
         const uint16_t* __restrict s = src + static_cast<size_t>(y) * 2 * rowStride;
         for (unsigned int x = 0; x < dw; x++, s += 2 * 3, d += 3)
         {
            const uint16_t* const p[4] = { s, s + dx, s + dy, s + dy + dx };
#ifdef ENABLE_SSE_OPTIMIZATIONS
            const __m128 sum = _mm_add_ps(_mm_add_ps(half3_to_float4(p[0]), half3_to_float4(p[1])), _mm_add_ps(half3_to_float4(p[2]), half3_to_float4(p[3])));
#ifdef HALF_SIMD_NATIVE_ARM64
            // Native conversion back, rounding as float2half does on these CPUs
            const uint16x4_t hv = vreinterpret_u16_f16(vcvt_f16_f32(_mm_mul_ps(sum, _mm_set1_ps(0.25f))));
            d[0] = vget_lane_u16(hv, 0);
            d[1] = vget_lane_u16(hv, 1);
            d[2] = vget_lane_u16(hv, 2);
#else
            float f[4];
            _mm_storeu_ps(f, _mm_mul_ps(sum, _mm_set1_ps(0.25f)));
            for (int c = 0; c < 3; c++)
               d[c] = float2half(f[c]);
#endif
#else
            for (int c = 0; c < 3; c++)
               d[c] = float2half(0.25f * ((half2float(p[0][c]) + half2float(p[1][c])) + (half2float(p[2][c]) + half2float(p[3][c]))));
#endif
         }
      }
   }

   // Note: A float denormal channel (only from float images) next to a larger one makes the scaling multiply slow on x86 without DAZ (see utils/denormals.h), so the texture loading and render threads set it
   uint32_t PackRgb9E5(const float* const rgb)
   {
      constexpr float maxValue = 65408.f;
      const float r = clamp(rgb[0], 0.f, maxValue);
      const float g = clamp(rgb[1], 0.f, maxValue);
      const float b = clamp(rgb[2], 0.f, maxValue);
      const float maxc = max(r, max(g, b));
      if (maxc < 1e-10f)
         return 0;
      int exponent = max(-16, static_cast<int>((float_as_uint(maxc) >> 23) & 0xFF) - 127) + 16;
      float invScale = uint_as_float(static_cast<uint32_t>(127 + 24 - exponent) << 23); // 2^(24 - exponent)
      if (static_cast<uint32_t>(maxc * invScale + 0.5f) == 512)
      {
         invScale *= 0.5f;
         exponent++;
      }
      const uint32_t rm = static_cast<uint32_t>(r * invScale + 0.5f);
      const uint32_t gm = static_cast<uint32_t>(g * invScale + 0.5f);
      const uint32_t bm = static_cast<uint32_t>(b * invScale + 0.5f);
      return rm | (gm << 9) | (bm << 18) | (static_cast<uint32_t>(exponent) << 27);
   }

   // Block row 'by' for bc7f: 16 RGBA texels per 4x4 block, row by row, repeating the edge texels past the right and bottom edges.
   // Blocks fully inside the image copy whole texel rows: only a partial last block column clamps per texel
   template <unsigned int srcBpp>
   void GatherBC7BlockRow(const uint8_t* __restrict const src, unsigned int w, unsigned int h, unsigned int by, basist::color_rgba* __restrict bp)
   {
      static_assert(sizeof(basist::color_rgba) == 4, "texels are written as RGBA words");
      static_assert(std::endian::native == std::endian::little, "RGB texels are re-split as little endian words");
      const uint8_t* rows[4];
      for (unsigned int py = 0; py < 4; py++)
         rows[py] = src + static_cast<size_t>(min(by * 4 + py, h - 1)) * w * srcBpp;
      const unsigned int bw = (w + 3) / 4, fullBw = w / 4;
      for (unsigned int bx = 0; bx < fullBw; bx++)
         for (unsigned int py = 0; py < 4; py++)
         {
            // Word accesses: RGB rows are unaligned when the width is not a multiple of 4, which x86 and ARM64 allow
            const uint32_t* __restrict const s = (const uint32_t*)(rows[py] + static_cast<size_t>(bx) * (4 * srcBpp));
            uint32_t* __restrict const d = (uint32_t*)bp;
            if constexpr (srcBpp == 4)
            {
               d[0] = s[0];
               d[1] = s[1];
               d[2] = s[2];
               d[3] = s[3];
            }
            else
            {
               //!! opt.?
               // 4 RGB texels are exactly 12 bytes: 3 words R0G0B0R1 G1B1R2G2 B2R3G3B3, re-split into 4 RGBA words
               d[0] = s[0] | 0xFF000000u;
               d[1] = (s[0] >> 24) | (s[1] << 8) | 0xFF000000u;
               d[2] = (s[1] >> 16) | (s[2] << 16) | 0xFF000000u;
               d[3] = (s[2] >> 8) | 0xFF000000u;
            }
            bp += 4;
         }
      if (fullBw < bw)
         for (unsigned int py = 0; py < 4; py++)
            for (unsigned int px = 0; px < 4; px++, bp++)
            {
               const uint8_t* const s = rows[py] + static_cast<size_t>(min(fullBw * 4 + px, w - 1)) * srcBpp;
               bp->r = s[0];
               bp->g = s[1];
               bp->b = s[2];
               if constexpr (srcBpp == 4)
                  bp->a = s[3];
               else
                  bp->a = 255;
            }
   }

   // Block row 'by' for bc6hf: 16 RGB half texels per 4x4 block, as GatherBC7BlockRow. convert(texel, out) writes the 3 halfs of a texel
   template <unsigned int srcStride, class T, class Convert>
   void GatherBC6HBlockRow(const T* __restrict const src, unsigned int w, unsigned int h, unsigned int by, basist::half_float* __restrict bp, const Convert& convert)
   {
      const T* rows[4];
      for (unsigned int py = 0; py < 4; py++)
         rows[py] = src + static_cast<size_t>(min(by * 4 + py, h - 1)) * w * srcStride;
      const unsigned int bw = (w + 3) / 4, fullBw = w / 4;
      for (unsigned int bx = 0; bx < fullBw; bx++)
         for (unsigned int py = 0; py < 4; py++)
         {
            const T* __restrict const s = rows[py] + static_cast<size_t>(bx) * 4 * srcStride;
            for (unsigned int px = 0; px < 4; px++, bp += 3)
               convert(s + px * srcStride, bp);
         }
      if (fullBw < bw)
         for (unsigned int py = 0; py < 4; py++)
            for (unsigned int px = 0; px < 4; px++, bp += 3)
               convert(rows[py] + static_cast<size_t>(min(fullBw * 4 + px, w - 1)) * srcStride, bp);
   }

   // From RGB halfs. The encoder only accepts unsigned finite halfs: halfs >= 0x7C00 (Inf, NaN and all signed values, -0.0 too) become +0.0
   void GatherBC6HBlockRowHalf(const uint16_t* __restrict const src, unsigned int w, unsigned int h, unsigned int by, basist::half_float* __restrict bp)
   {
      GatherBC6HBlockRow<3>(src, w, h, by, bp,
         [](const uint16_t* __restrict const s, basist::half_float* __restrict const out)
         {
            for (int c = 0; c < 3; c++)
               out[c] = s[c] < 0x7C00u ? s[c] : static_cast<basist::half_float>(0);
         });
   }

   // From RGBA floats (alpha ignored): Inf, NaN and negative values become +0.0, values above the half range its maximum
   void GatherBC6HBlockRowFloat(const float* __restrict const src, unsigned int w, unsigned int h, unsigned int by, basist::half_float* __restrict bp)
   {
      GatherBC6HBlockRow<4>(src, w, h, by, bp,
         [](const float* __restrict const s, basist::half_float* __restrict const out)
         {
            for (int c = 0; c < 3; c++)
            {
               // Bit test for Inf/NaN on purpose: the GNU build uses -ffast-math which makes isfinite() unreliable
               const float v = s[c];
               const float clamped = (float_as_uint(v) & 0x7F800000u) == 0x7F800000u ? 0.f : clamp(v, 0.f, static_cast<float>(basist::MAX_HALF_FLOAT));
               out[c] = float2half(clamped == 0.f ? 0.f : clamped); // normalize -0.0f to +0.0f: half 0x8000 is signed and rejected by the encoder
            }
         });
   }

   bool IsHdr(BaseTexture::Format format) { return format == BaseTexture::RGB_FP16 || format == BaseTexture::RGB_FP32; }

   // Bytes per pixel of the uncompressed GPU upload (LDR goes to RGBA8, RGB_FP16 to RGBA16F, RGB_FP32 to RGBA32F)
   uint64_t UncompressedPixelSize(BaseTexture::Format format) { return format == BaseTexture::RGB_FP32 ? 16 : IsHdr(format) ? 8 : 4; }

   // Renderers that cannot create block-compressed textures whose base dimensions are not multiples of the block size
   bool NeedsBlockAlignedSize()
   {
      switch (bgfx::getRendererType())
      {
      case bgfx::RendererType::Direct3D11:
      case bgfx::RendererType::Direct3D12:
      case bgfx::RendererType::WebGPU: return true;
      default: return false;
      }
   }

   bool IsFormatUsable(bgfx::TextureFormat::Enum format, unsigned int width, unsigned int height, bool needSrgb, bool checkSize = true)
   {
      if (format == bgfx::TextureFormat::Unknown)
         return false;

      const uint32_t needed = BGFX_CAPS_FORMAT_TEXTURE_2D | (needSrgb ? BGFX_CAPS_FORMAT_TEXTURE_2D_SRGB : 0);
      if ((bgfx::getCaps()->formats[format] & needed) != needed)
         return false;

      if (!checkSize)
         return true;

      if (!NeedsBlockAlignedSize())
         return true;
      const bimg::ImageBlockInfo& block = bimg::getBlockInfo(static_cast<bimg::TextureFormat::Enum>(format));
      return width % block.blockWidth == 0 && height % block.blockHeight == 0;
   }

   // checkSize: false selects the format as if the texture size fitted the block size requirements of the renderer
   bgfx::TextureFormat::Enum SelectFormat(BaseTexture::Format srcFormat, bool opaque, unsigned int width, unsigned int height, bool checkSize)
   {
      // Selection logic:
      // - Desktop: BC7/BC6HU, BC3/BC1 as a fallback.
      // - Mobile: ASTC 4x4 (equiv as BC7), could use ASTC 5x5, ASTC 6x6, ASTC 8x8 or even ASTC 10x10/12x12 as a user selection for highly memory constrained devices
      // - Mobile Legacy: ETC2/ETC2A as a fallback format
      // ASTC 4x4 is tried before BC1/BC3: same size as BC7 and much better quality than BC1/BC3, which only win on GPUs
      // with S3TC but neither BC7 nor ASTC (e.g. old desktop GPUs/drivers)
      // HDR on mobile (no BC6H): RGB9E5F is 32 bpp (half of RGBA16F, but not block compressed). ASTC HDR (8 bpp with 4x4,
      // 3.56 bpp with 6x6) would be much smaller on GPUs supporting the ASTC HDR profile (e.g. most Mali GPUs and recent
      // Apple GPUs), but bgfx does not report the HDR profile separately (GL_KHR_texture_compression_astc_hdr /
      // Metal GPU family; the texture formats are the same as LDR), and an ASTC HDR encoder would be needed
      // (basis_universal has one for ASTC 6x6 HDR, of which our BC6H encoder is a part).
      if (IsHdr(srcFormat))
      {
         for (const auto format : { bgfx::TextureFormat::BC6HU, bgfx::TextureFormat::RGB9E5F, bgfx::TextureFormat::RG11B10F })
            if (IsFormatUsable(format, width, height, false, checkSize))
               return format;
      }
      else if (opaque)
      {
         for (const auto format : { bgfx::TextureFormat::BC7, bgfx::TextureFormat::ASTC4x4, bgfx::TextureFormat::BC1, bgfx::TextureFormat::ETC2 })
            if (IsFormatUsable(format, width, height, !BaseTexture::IsLinearFormat(srcFormat), checkSize))
               return format;
      }
      else
      {
         for (const auto format : { bgfx::TextureFormat::BC7, bgfx::TextureFormat::ASTC4x4, bgfx::TextureFormat::BC3, bgfx::TextureFormat::ETC2A })
            if (IsFormatUsable(format, width, height, !BaseTexture::IsLinearFormat(srcFormat), checkSize))
               return format;
      }
      return bgfx::TextureFormat::Unknown;
   }

   bool IsCompressibleSourceFormat(BaseTexture::Format format)
   {
      switch (format)
      {
      case BaseTexture::RGB:
      case BaseTexture::RGBA:
      case BaseTexture::SRGB:
      case BaseTexture::SRGBA:
      case BaseTexture::SRGB565:
      case BaseTexture::RGB_FP16:
      case BaseTexture::RGB_FP32: return true;
      default: return false;
      }
   }

   }

   bgfx::TextureFormat::Enum TextureCompressor::SelectFormatFor(BaseTexture::Format srcFormat, bool opaque, unsigned int width, unsigned int height)
   {
      return SelectFormat(srcFormat, opaque, width, height, true);
   }

size_t CompressedTexture::GetMipSize(unsigned int mip) const
{
   return static_cast<size_t>(bimg::imageGetSize(nullptr, max(1u, width >> mip), max(1u, height >> mip), 1, false, false, 1, static_cast<bimg::TextureFormat::Enum>(format)));
}

bool TextureCompressor::IsSupported(const BaseTexture& tex)
{
   if (tex.datac() == nullptr) // Compressed-only textures have no pixel data to encode
      return false;
   return IsCompressibleSourceFormat(tex.m_format) && tex.width() >= 64 && tex.height() >= 64
      && SelectFormatFor(tex.m_format, tex.IsOpaque(), tex.width(), tex.height()) != bgfx::TextureFormat::Unknown;
}

void TextureCompressor::WarnIfSizeLimitsCompression(const BaseTexture& tex)
{
   // Textures that would be compressed (or HDR ones as BC6H instead of RGB9E5F/RG11B10F), except for their size: on D3D11/D3D12/WebGPU,
   // block-compressed textures need sizes that are multiples of the block size (4x4 for all the formats used here)
   if (!NeedsBlockAlignedSize() || tex.datac() == nullptr || !IsCompressibleSourceFormat(tex.m_format) || tex.width() < 64 || tex.height() < 64)
      return;
   const bgfx::TextureFormat::Enum ideal = SelectFormat(tex.m_format, tex.IsOpaque(), tex.width(), tex.height(), false);
   const bgfx::TextureFormat::Enum selected = SelectFormat(tex.m_format, tex.IsOpaque(), tex.width(), tex.height(), true);
   if (ideal == selected || ideal == bgfx::TextureFormat::Unknown)
      return;
   m_nSizeLimited++;
   const bimg::ImageBlockInfo& block = bimg::getBlockInfo(static_cast<bimg::TextureFormat::Enum>(ideal));
   const uint64_t usedBits = selected == bgfx::TextureFormat::Unknown ? UncompressedPixelSize(tex.m_format) * 8 : bimg::getBitsPerPixel(static_cast<bimg::TextureFormat::Enum>(selected));
   const uint64_t idealBits = bimg::getBitsPerPixel(static_cast<bimg::TextureFormat::Enum>(ideal));
   const auto roundToBlock = [](unsigned int v, unsigned int blockSize) { return max(blockSize, (v + blockSize / 2) / blockSize * blockSize); };
   const bool downscaled = tex.m_realWidth != tex.width() || tex.m_realHeight != tex.height();
   PLOGW << std::format("Texture '{}' ({}x{}{}) is {} instead of {}: {} needs sizes that are multiples of {}x{} for it, so it uses {}x more GPU memory. {}",
      tex.GetName(), tex.width(), tex.height(), downscaled ? std::format(", downscaled from {}x{} to the maximum texture size", tex.m_realWidth, tex.m_realHeight) : std::string(),
      selected == bgfx::TextureFormat::Unknown ? std::string("not compressed") : std::string("stored as ") + GetFormatName(selected), GetFormatName(ideal),
      bgfx::getRendererName(bgfx::getRendererType()), block.blockWidth, block.blockHeight, usedBits / idealBits,
      downscaled ? std::string("Resize the image so that its downscaled size is a multiple of the block size, or raise the maximum texture size.")
                 : std::format("Resize the image (e.g. to {}x{}).", roundToBlock(tex.width(), block.blockWidth), roundToBlock(tex.height(), block.blockHeight)));
}

const char* TextureCompressor::GetFormatName(bgfx::TextureFormat::Enum format)
{
   return bimg::getName(static_cast<bimg::TextureFormat::Enum>(format));
}

// Dedicated RGB16F -> BC6HU path: mip generation and block extraction are done in half-float,
// avoiding the FP16 -> FP32 -> FP16 conversions of the generic HDR compression path.
static std::shared_ptr<const CompressedTexture> CompressRGB16FToBC6H(const BaseTexture& tex, const std::function<bool()>& isCompressionDiscarded)
{
   auto result = std::make_shared<CompressedTexture>();
   result->format = bgfx::TextureFormat::BC6HU;
   result->width = tex.width();
   result->height = tex.height();
   result->numMips = static_cast<uint8_t>(1 + static_cast<int>(floor(log2(max(tex.width(), tex.height())))));
   result->data.resize(static_cast<size_t>(bimg::imageGetSize(nullptr, tex.width(), tex.height(), 1, false, true, 1, static_cast<bimg::TextureFormat::Enum>(bgfx::TextureFormat::BC6HU))));

   vector<uint16_t> mipA, mipB;
   const uint16_t* src = static_cast<const uint16_t*>(tex.datac());
   unsigned int w = tex.width(), h = tex.height();
   size_t offset = 0;
   for (unsigned int mip = 0; mip < result->numMips; mip++)
   {
      if (isCompressionDiscarded && isCompressionDiscarded())
         return nullptr;
      if (mip > 0)
      {
         const unsigned int nw = max(1u, w >> 1), nh = max(1u, h >> 1);
         vector<uint16_t>& dst = (mip & 1) ? mipB : mipA;
         dst.resize(static_cast<size_t>(nw) * nh * 3);
         DownsampleHalf(src, w, h, dst.data(), nw, nh);
         src = dst.data();
         w = nw;
         h = nh;
      }
      // Encode one row of blocks at a time, to be able to abort an ongoing compression, and gather only that row's blocks
      // rather than the whole level (as large as the level itself)
      const unsigned int bw = (w + 3) / 4, bh = (h + 3) / 4;
      vector<basist::half_float> blockPixels(static_cast<size_t>(bw) * 48);
      const basist::astc_6x6_hdr::fast_bc6h_params params;
      basist::bc6h_block* const dst = reinterpret_cast<basist::bc6h_block*>(result->data.data() + offset);
      for (unsigned int by = 0; by < bh; by++)
      {
         if (isCompressionDiscarded && isCompressionDiscarded())
            return nullptr;
         GatherBC6HBlockRowHalf(src, w, h, by, blockPixels.data());
         for (unsigned int bx = 0; bx < bw; bx++)
            basist::astc_6x6_hdr::fast_encode_bc6h(blockPixels.data() + static_cast<size_t>(bx) * 48, dst + static_cast<size_t>(by) * bw + bx, params);
      }
      offset += result->GetMipSize(mip);
   }
   assert(offset == result->data.size());

   return result;
}

static std::shared_ptr<const CompressedTexture> CompressHDR(const BaseTexture& tex, bgfx::TextureFormat::Enum format, const std::function<bool()>& isCompressionDiscarded)
{
   if (tex.m_format == BaseTexture::RGB_FP16 && format == bgfx::TextureFormat::BC6HU)
      return CompressRGB16FToBC6H(tex, isCompressionDiscarded);

   auto result = std::make_shared<CompressedTexture>();
   result->format = format;
   result->width = tex.width();
   result->height = tex.height();
   result->numMips = static_cast<uint8_t>(1 + static_cast<int>(floor(log2(max(tex.width(), tex.height())))));
   result->data.resize(static_cast<size_t>(bimg::imageGetSize(nullptr, tex.width(), tex.height(), 1, false, true, 1, static_cast<bimg::TextureFormat::Enum>(format))));

   const size_t nPixels = static_cast<size_t>(tex.width()) * tex.height();
   vector<float> mipA(nPixels * 4), mipB;
   if (tex.m_format == BaseTexture::RGB_FP16)
   {
      half2float_rgb_rgba(mipA.data(), static_cast<const uint16_t*>(tex.datac()), nPixels);
   }
   else
   {
      copy_rgb_rgba(mipA.data(), static_cast<const float*>(tex.datac()), nPixels);
   }

   bx::DefaultAllocator allocator;
   const float* src = mipA.data();
   unsigned int w = tex.width(), h = tex.height();
   size_t offset = 0;
   for (unsigned int mip = 0; mip < result->numMips; mip++)
   {
      if (isCompressionDiscarded && isCompressionDiscarded())
         return nullptr;
      if (mip > 0)
      {
         const unsigned int nw = max(1u, w >> 1), nh = max(1u, h >> 1);
         vector<float>& dst = (mip & 1) ? mipB : mipA;
         dst.resize(static_cast<size_t>(nw) * nh * 4);
         DownsampleFloat(src, w, h, dst.data(), nw, nh);
         src = dst.data();
         w = nw;
         h = nh;
      }
      bool ok;
      if (format == bgfx::TextureFormat::RGB9E5F)
      {
         uint32_t* const __restrict dst = reinterpret_cast<uint32_t*>(result->data.data() + offset);
         for (size_t i = 0; i < static_cast<size_t>(w) * h; i++)
         {
            if ((i & 0xFFFF) == 0 && isCompressionDiscarded && isCompressionDiscarded())
               return nullptr;
            dst[i] = PackRgb9E5(&src[i * 4]);
         }
         ok = true;
      }
      else if (format == bgfx::TextureFormat::BC6HU)
      {
         // Encode one row of blocks at a time, to be able to abort an ongoing compression, and gather only that row's blocks
         const unsigned int bw = (w + 3) / 4, bh = (h + 3) / 4;
         vector<basist::half_float> blockPixels(static_cast<size_t>(bw) * 48);
         const basist::astc_6x6_hdr::fast_bc6h_params params;
         basist::bc6h_block* const dst = reinterpret_cast<basist::bc6h_block*>(result->data.data() + offset);
         for (unsigned int by = 0; by < bh; by++)
         {
            if (isCompressionDiscarded && isCompressionDiscarded())
               return nullptr;
            GatherBC6HBlockRowFloat(src, w, h, by, blockPixels.data());
            for (unsigned int bx = 0; bx < bw; bx++)
               basist::astc_6x6_hdr::fast_encode_bc6h(blockPixels.data() + static_cast<size_t>(bx) * 48, dst + static_cast<size_t>(by) * bw + bx, params);
         }
         ok = true;
      }
      else
         ok = bimg::imageConvert(&allocator, result->data.data() + offset, static_cast<bimg::TextureFormat::Enum>(format), src, bimg::TextureFormat::RGBA32F, w, h, 1);
      if (!ok)
      {
         PLOGE << "Failed to compress HDR texture '" << tex.GetName() << "' to " << bimg::getName(static_cast<bimg::TextureFormat::Enum>(format));
         return nullptr;
      }
      offset += result->GetMipSize(mip);
   }
   assert(offset == result->data.size());

   return result;
}

std::shared_ptr<const CompressedTexture> TextureCompressor::Compress(const BaseTexture& tex, bgfx::TextureFormat::Enum format, const std::function<bool()>& isCompressionDiscarded)
{
   if (!IsFormatUsable(format, tex.width(), tex.height(), !BaseTexture::IsLinearFormat(tex.m_format)))
      return nullptr;

   if (isCompressionDiscarded && isCompressionDiscarded())
      return nullptr;

   if (IsHdr(tex.m_format))
      return CompressHDR(tex, format, isCompressionDiscarded);

   const bool isSrgb = !BaseTexture::IsLinearFormat(tex.m_format);
   std::shared_ptr<const BaseTexture> converted;
   // The BC7 encoding below reads RGB directly, so it needs no RGBA copy of an RGB image (as large as the image)
   const bool readRgb = format == bgfx::TextureFormat::BC7 && (tex.m_format == BaseTexture::RGB || tex.m_format == BaseTexture::SRGB);
   if (!readRgb && tex.m_format != BaseTexture::RGBA && tex.m_format != BaseTexture::SRGBA)
   {
      converted = tex.Convert(isSrgb ? BaseTexture::SRGBA : BaseTexture::RGBA);
      if (converted == nullptr)
         return nullptr;
   }

   auto result = std::make_shared<CompressedTexture>();
   result->format = format;
   result->width = tex.width();
   result->height = tex.height();
   result->numMips = static_cast<uint8_t>(1 + static_cast<int>(floor(log2(max(tex.width(), tex.height())))));
   result->data.resize(static_cast<size_t>(bimg::imageGetSize(nullptr, tex.width(), tex.height(), 1, false, true, 1, static_cast<bimg::TextureFormat::Enum>(format))));

   bx::DefaultAllocator allocator;
   bx::Error err;
   vector<uint8_t> mipA, mipB;
   const uint8_t* src = static_cast<const uint8_t*>(converted ? converted->datac() : tex.datac());
   unsigned int w = tex.width(), h = tex.height();
   unsigned int bpp = readRgb ? 3 : 4; // Bytes a texel of src: mip levels after the first are RGBA
   size_t offset = 0;
   for (unsigned int mip = 0; mip < result->numMips; mip++)
   {
      if (isCompressionDiscarded && isCompressionDiscarded())
         return nullptr;
      if (mip > 0)
      {
         const unsigned int nw = max(1u, w >> 1), nh = max(1u, h >> 1);
         vector<uint8_t>& dst = (mip & 1) ? mipA : mipB;
         dst.resize(static_cast<size_t>(nw) * nh * 4);
         if (isSrgb)
            (bpp == 3 ? Downsample<true, 3> : Downsample<true, 4>)(src, w, h, dst.data(), nw, nh);
         else
            (bpp == 3 ? Downsample<false, 3> : Downsample<false, 4>)(src, w, h, dst.data(), nw, nh);
         src = dst.data();
         bpp = 4;
         w = nw;
         h = nh;
      }
      if (format == bgfx::TextureFormat::BC7)
      {
         // bc7f encodes 4x4 RGBA blocks, gathered with clamped edge texels (NVTT's encoder is far slower and reads out of
         // bounds on partial edge tiles).
         // Encode one row of blocks at a time, to be able to abort an ongoing compression, and gather only that row's
         // blocks, rather than a copy of the whole level (as large as the level itself)
         const unsigned int bw = (w + 3) / 4, bh = (h + 3) / 4;
         vector<basist::color_rgba> blockPixels(static_cast<size_t>(bw) * 16);
         uint8_t* const dst = result->data.data() + offset;
         for (unsigned int by = 0; by < bh; by++)
         {
            if (isCompressionDiscarded && isCompressionDiscarded())
               return nullptr;
            (bpp == 3 ? GatherBC7BlockRow<3> : GatherBC7BlockRow<4>)(src, w, h, by, blockPixels.data());
            for (unsigned int bx = 0; bx < bw; bx++)
               basist::bc7f::fast_pack_bc7_auto_rgba(dst + (static_cast<size_t>(by) * bw + bx) * 16, blockPixels.data() + static_cast<size_t>(bx) * 16,
                  basist::bc7f::cPackBC7FlagDefault & ~basist::bc7f::cPackBC7FlagPBitOptMode6);
         }
      }
      else
         bimg::imageEncodeFromRgba8(&allocator, result->data.data() + offset, src, w, h, 1, static_cast<bimg::TextureFormat::Enum>(format), bimg::Quality::Fastest, &err);
      if (!err.isOk())
      {
         PLOGE << "Failed to compress texture '" << tex.GetName() << "' to " << bimg::getName(static_cast<bimg::TextureFormat::Enum>(format));
         return nullptr;
      }
      offset += result->GetMipSize(mip);
   }
   assert(offset == result->data.size());

   return result;
}

std::shared_ptr<BaseTexture> TextureCompressor::LoadCacheFile(const std::filesystem::path& cacheFile)
{
   const uint64_t start = SDL_GetTicksNS();
   CacheHeader header;
   std::shared_ptr<const CompressedTexture> compressed = ReadCacheFile(cacheFile, header);
   if (compressed == nullptr || header.format != static_cast<uint32_t>(SelectFormatFor(static_cast<BaseTexture::Format>(header.srcFormat), header.opaque != 0, header.width, header.height)))
      return nullptr;
   m_nLoaded++;
   m_loadUs += (SDL_GetTicksNS() - start) / 1000;
   m_rawBytes += (static_cast<uint64_t>(header.width) * header.height * UncompressedPixelSize(static_cast<BaseTexture::Format>(header.srcFormat)) * 4) / 3;
   m_compressedBytes += compressed->data.size();
   return BaseTexture::CreateCompressedOnly(std::move(compressed), static_cast<BaseTexture::Format>(header.srcFormat), header.opaque != 0);
}

std::shared_ptr<const CompressedTexture> TextureCompressor::CompressToCache(const BaseTexture& tex, const std::filesystem::path& cacheFile, const std::function<bool()>& isCompressionDiscarded)
{
   if (!IsSupported(tex))
      return nullptr;

   const bgfx::TextureFormat::Enum format = SelectFormatFor(tex.m_format, tex.IsOpaque(), tex.width(), tex.height());
   if (format == bgfx::TextureFormat::Unknown)
      return nullptr;
   const uint64_t rawBytes = (static_cast<uint64_t>(tex.width()) * tex.height() * UncompressedPixelSize(tex.m_format) * 4) / 3;

   const uint64_t start = SDL_GetTicksNS();
   auto result = Compress(tex, format, isCompressionDiscarded);
   if (result == nullptr)
      return nullptr;
   m_nCompressed++;
   m_compressUs += (SDL_GetTicksNS() - start) / 1000;
   m_rawBytes += rawBytes;
   m_compressedBytes += result->data.size();
   PLOGI << std::format("Texture '{}' was compressed ({}x{} {})", tex.GetName(), tex.width(), tex.height(), GetFormatName(format));

   if (!cacheFile.empty())
   {
      // The payload is stored deflated to limit disk space (f.e. VPW Jurassic Park goes from 1.89Go to 0.92Go)
      if (result->data.size() <= std::numeric_limits<mz_ulong>::max())
      {
         const mz_ulong dataSize = static_cast<mz_ulong>(result->data.size());
         mz_ulong packedSize = compressBound(dataSize);
         vector<uint8_t> packed(packedSize);
         if (compress2(packed.data(), &packedSize, result->data.data(), dataSize, MZ_BEST_COMPRESSION) == Z_OK)
         {
            CacheHeader header;
            header.format = static_cast<uint32_t>(result->format);
            header.srcFormat = static_cast<uint32_t>(tex.m_format);
            header.opaque = tex.IsOpaque() ? 1 : 0;
            header.width = result->width;
            header.height = result->height;
            header.numMips = result->numMips;
            header.dataSize = result->data.size();
            header.packedSize = packedSize;
            static std::atomic<uint32_t> s_tmpCounter { 0 };
            const std::filesystem::path tmpFile = std::filesystem::path(cacheFile).concat(
               '.' + std::to_string(std::hash<std::thread::id> {}(std::this_thread::get_id())) + '_' + std::to_string(s_tmpCounter++) + ".tmp");
            {
               std::ofstream out(tmpFile, std::ios::binary | std::ios::trunc);
               out.write(reinterpret_cast<const char*>(&header), sizeof(header));
               out.write(reinterpret_cast<const char*>(packed.data()), static_cast<std::streamsize>(packedSize));
            }
            std::error_code ec;
            std::filesystem::rename(tmpFile, cacheFile, ec);
            if (ec)
            {
               std::error_code ec2;
               std::filesystem::remove(tmpFile, ec2);
               if (!std::filesystem::exists(cacheFile, ec2))
               {
                  PLOGE << "Failed to write compressed texture cache " << cacheFile << ": " << ec.message();
               }
            }
         }
         else
         {
            PLOGE << "Failed to deflate compressed texture cache data for '" << tex.GetName() << '\'';
         }
      }
      else
      {
         PLOGW << "Compressed texture '" << tex.GetName() << "' is too large to be cached";
      }
   }
   return result;
}

TextureCompressor::TextureCompressor(std::filesystem::path cacheFolder)
   : m_cacheFolder(std::move(cacheFolder))
{
}

std::filesystem::path TextureCompressor::GetCacheFile(const Texture* image, const unsigned int maxTexDim) const
{
   std::filesystem::path path;
   if (!m_cacheFolder.empty())
   {
      std::stringstream key;
      key << std::hex << std::setfill('0') << std::setw(16) << image->GetContentHash() << std::dec;
      // Only downscaled textures have their compressed content depend on the maxTexDim setting
      if (maxTexDim > 0 && (image->m_width > maxTexDim || image->m_height > maxTexDim))
         key << "_MaxTex" << maxTexDim;
      key << ".vpxtex";
      path = m_cacheFolder / key.str();
   }
   return path;
}

std::shared_ptr<BaseTexture> TextureCompressor::LoadCached(const Texture* image, const unsigned int maxTexDim)
{
   const std::filesystem::path cacheFile = GetCacheFile(image, maxTexDim);
   if (cacheFile.empty())
      return nullptr;
   std::shared_ptr<BaseTexture> cached = LoadCacheFile(cacheFile);
   if (cached && bgfx::getRendererType() == bgfx::RendererType::WebGPU && ((cached->width() | cached->height()) & 3) != 0) // Cache may come from a platform accepting unaligned block sizes
      return nullptr;
   if (cached)
   {
      cached->SetName(image->m_name);
      image->SetIsOpaque(cached->IsOpaque());
   }
   return cached;
}

std::shared_ptr<const BaseTexture> TextureCompressor::LoadOrCompress(Texture* image, const unsigned int maxTexDim, bool resizeOnLowMem, const std::function<bool()>& isCompressionDiscarded)
{
   std::shared_ptr<const BaseTexture> buffer = LoadCached(image, maxTexDim);
   if (buffer == nullptr)
      buffer = image->GetRawBitmap(resizeOnLowMem, maxTexDim);
   if (buffer && buffer->m_compressed == nullptr)
      WarnIfSizeLimitsCompression(*buffer);
   if (buffer && buffer->m_compressed == nullptr && IsSupported(*buffer) && (!isCompressionDiscarded || !isCompressionDiscarded()))
      buffer->m_compressed = CompressToCache(*buffer, buffer->m_resizedOnLowMem ? std::filesystem::path() : GetCacheFile(image, maxTexDim), isCompressionDiscarded);
   // The texture manager holds a loaded texture until it is first drawn, which can be much later or never: once
   // compressed, keep the compressed data alone, as for a texture read from the cache, so the decoded pixels are
   // freed now (the image decodes them again if something needs them)
   if (buffer && buffer->m_compressed && buffer->datac() != nullptr)
   {
      std::shared_ptr<BaseTexture> compressedOnly = BaseTexture::CreateCompressedOnly(buffer->m_compressed, buffer->m_format, buffer->IsOpaque());
      compressedOnly->SetName(buffer->GetName());
      compressedOnly->m_resizedOnLowMem = buffer->m_resizedOnLowMem;
      buffer = std::move(compressedOnly);
   }
   return buffer;
}

void TextureCompressor::LogStats() const
{
   PLOGI << "Texture compression: " << m_nCompressed << " compressed (" << m_compressUs / 1000 << "ms cumulated), " << m_nLoaded << " loaded from cache (" << m_loadUs / 1000
         << "ms cumulated), GPU memory " << (m_rawBytes / (1024 * 1024)) << "MB uncompressed -> " << (m_compressedBytes / (1024 * 1024)) << "MB compressed"
         << (m_nSizeLimited ? ", " + std::to_string(m_nSizeLimited) + " not (fully) compressed as their size is not a multiple of the block size (see the warnings)" : std::string());
}

void TextureCompressor::CleanCache(const vector<Texture*>& images, const unsigned int maxTexDim) const
{
   if (m_cacheFolder.empty())
      return;
   std::unordered_set<std::filesystem::path> expected;
   for (const Texture* image : images)
      expected.insert(GetCacheFile(image, maxTexDim).filename());
   uint64_t nRemoved = 0;
   uint64_t freedBytes = 0;
   std::error_code ec;
   for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(m_cacheFolder, ec))
   {
      const std::filesystem::path& path = entry.path();
      if (!entry.is_regular_file(ec) || (path.extension() != ".tmp" && (path.extension() != ".vpxtex" || expected.contains(path.filename()))))
         continue;
      const uint64_t size = entry.file_size(ec);
      if (std::filesystem::remove(path, ec))
      {
         ++nRemoved;
         freedBytes += size;
      }
   }
   if (nRemoved > 0)
   {
      PLOGI << "Texture cache: removed " << nRemoved << " stale file(s), freeing " << (freedBytes / (1024 * 1024)) << "MB in " << m_cacheFolder;
   }
}

#endif
