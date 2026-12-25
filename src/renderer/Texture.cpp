// license:GPLv3+

#include "core/stdafx.h"
#include "Texture.h"

#define XXH_INLINE_ALL
#include "xxhash.h"

#include "math/math.h"
#include "renderer/Renderer.h"
#include "renderer/TextureCompressor.h"
#include "renderer/TextureManager.h"
#include "utils/BiffReader.h"
#include "utils/lzwreader.h"

#ifdef __STANDALONE__
#define _WINDOWS_
#endif
#include "FreeImage.h"

#ifdef __STANDALONE__
#include <fstream>
#include <iostream>
#endif

#include <atomic>

#define QOI_API static
#define QOI_IMPLEMENTATION
#define QOI_NO_STDIO
#include "qoi/qoi.h"
static inline int GetPixelSize(const BaseTexture::Format format)
{
   switch (format)
   {
   case BaseTexture::BW: return 1;
   case BaseTexture::BW_FP32: return 4;
   case BaseTexture::RGB: return 3;
   case BaseTexture::RGBA: return 4;
   case BaseTexture::SRGB: return 3;
   case BaseTexture::SRGBA: return 4;
   case BaseTexture::SRGB565: return 2;
   case BaseTexture::SBGRA: return 4;
   case BaseTexture::RGB_FP16: return 2 * 3;
   case BaseTexture::RGBA_FP16: return 2 * 4;
   case BaseTexture::RGB_FP32: return 4 * 3;
   case BaseTexture::RGBA_FP32: return 4 * 4;
   default: assert(false); return 0;
   }
}

static inline uint64_t NextLiveHash()
{
   static std::atomic<uint64_t> s_counter { 1 };
   return s_counter.fetch_add(1, std::memory_order_relaxed);
}

BaseTexture::BaseTexture(const unsigned int w, const unsigned int h, const Format format, const bool allocate)
   : m_realWidth(w)
   , m_realHeight(h)
   , m_format(format)
   , m_width(w)
   , m_height(h)
   , m_liveHash(NextLiveHash())
   , m_data(allocate ? reinterpret_cast<uint8_t*>(SDL_aligned_alloc(16, w * h * GetPixelSize(format))) : nullptr)
{
}

BaseTexture::~BaseTexture()
{
   TextureManager::OnTextureDestroyed(m_liveHash);
   SDL_aligned_free(m_data);
}

unsigned int BaseTexture::pitch() const
{
   return m_width * GetPixelSize(m_format);
}

std::shared_ptr<BaseTexture> BaseTexture::Create(const unsigned int w, const unsigned int h, const Format format) noexcept
{
   BaseTexture* tex = nullptr;
   try
   {
      tex = new BaseTexture(w, h, format);
   }
   // failed to get mem?
   catch (...)
   {
      delete tex;
      return nullptr;
   }
   auto result = std::shared_ptr<BaseTexture>(tex);
   tex->m_selfPointer = result;
   return result;
}

#if defined(ENABLE_BGFX)
std::shared_ptr<BaseTexture> BaseTexture::CreateCompressedOnly(std::shared_ptr<const CompressedTexture> compressed, const Format format, const bool isOpaque) noexcept
{
   auto result = std::shared_ptr<BaseTexture>(new BaseTexture(compressed->width, compressed->height, format, false));
   result->m_selfPointer = result;
   result->m_compressed = std::move(compressed);
   result->SetIsOpaque(isOpaque);
   return result;
}
#endif

std::shared_ptr<BaseTexture> BaseTexture::CreateFromFile(const std::filesystem::path& filename, unsigned int maxTexDimension, bool resizeOnLowMem) noexcept
{
   if (filename.empty())
      return nullptr;
   PinBinary ppb;
   ppb.ReadFromFile(filename);
   return CreateFromData(ppb.m_buffer.data(), ppb.m_buffer.size(), true, maxTexDimension, resizeOnLowMem);
}

std::shared_ptr<BaseTexture> BaseTexture::CreateFromData(const void* data, const size_t size, const bool isImageData, unsigned int maxTexDimension, bool resizeOnLowMem) noexcept
{
   if (data == nullptr || size == 0)
      return nullptr;

   FIMEMORY * const dataHandle = FreeImage_OpenMemory((BYTE*)data, (DWORD)size);
   if (!dataHandle)
      return nullptr;
   // Check the file signature and deduce its format then check that the plugin has reading capabilities
   const FREE_IMAGE_FORMAT fif = FreeImage_GetFileTypeFromMemory(dataHandle, (int)size);
   if ((fif == FIF_UNKNOWN) || !FreeImage_FIFSupportsReading(fif))
   {
      FreeImage_CloseMemory(dataHandle);
      return nullptr;
   }
   // Load
   // JPEG_ACCURATE: FreeImage's (libjpeg-turbo) default fast mode uses a less precise IDCT and no chroma interpolation (errors of up to ~50 levels at color edges), for only a few % speed gain
   FIBITMAP * const dib = FreeImage_LoadFromMemory(fif, dataHandle, (fif == FIF_PNG ? PNG_IGNOREGAMMA : 0) | (fif == FIF_EXR ? EXR_ALLOW_FOR_FP16 : 0) | (fif == FIF_JPEG ? JPEG_ACCURATE : 0));
   FreeImage_CloseMemory(dataHandle);
   std::shared_ptr<BaseTexture> tex = dib ? BaseTexture::CreateFromFreeImage(dib, isImageData, maxTexDimension, resizeOnLowMem) : nullptr;

   #ifdef __OPENGLES__
   if (tex && (tex->m_format == SRGB || tex->m_format == RGB_FP16 || tex->m_format == RGB_FP32))
      tex = tex->NewWithAlpha();
   #endif

   return tex;
}

std::shared_ptr<BaseTexture> BaseTexture::CreateFromFreeImage(FIBITMAP* dib, const bool isImageData, unsigned int maxTexDim, bool resizeOnLowMem) noexcept
{
   // check if Textures exceed the maximum texture dimension
   if (maxTexDim <= 0)
      maxTexDim = 65536;
   const unsigned int initMaxTexDim = maxTexDim;

   const unsigned int pictureWidth  = FreeImage_GetWidth(dib);
   const unsigned int pictureHeight = FreeImage_GetHeight(dib);

   FIBITMAP* dibResized = dib;
   FIBITMAP* dibConv = dib;
   std::shared_ptr<BaseTexture> tex;

   // do loading in a loop, in case memory runs out and we need to scale the texture down due to this
   bool success = false;
   bool needsSignedHalf2Float = false;
   bool palettized8 = false;
   // Rescale images with alpha using FI_RESCALE_PREMULTIPLY_ALPHA: the colors are filtered weighted by their alpha, so the
   // colors of (nearly) transparent pixels do not bleed into the edges of the visible ones (fully transparent areas keep their
   // averaged colors, as they still show through bilinear filtering and mipmaps at alpha edges).
   // Only for images whose alpha ends up in the texture: if the alpha is dropped, the colors must be filtered as they are,
   // as the alpha weighting would darken/shift colors by an alpha that is never used. This excludes:
   // - images without transparency: FreeImage_IsTransparent is false, they are converted to 24-bit below
   //   (e.g. 32-bit images whose alpha is 255 everywhere; then the weighting would not change anything anyway)
   // - FIT_RGBAF: converted to RGBF below (alpha dropped)
   // FIT_RGBA16F keeps its alpha (copied to an RGBA_FP16 texture below), but FreeImage_IsTransparent does not report it.
   const FREE_IMAGE_TYPE dibType = FreeImage_GetImageType(dib);
   const bool keepsAlpha = (FreeImage_IsTransparent(dib) && (dibType != FIT_RGBAF)) || (dibType == FIT_RGBA16F);
   const unsigned int rescaleFlags = FI_RESCALE_OMIT_METADATA | (keepsAlpha ? FI_RESCALE_PREMULTIPLY_ALPHA : 0);
   while (!success)
   {
      // the mem is so low that the texture won't even be able to be rescaled -> return
      if (maxTexDim <= 0)
      {
         FreeImage_Unload(dib);
         return nullptr;
      }

      if ((pictureHeight > maxTexDim) || (pictureWidth > maxTexDim))
      {
         unsigned int newWidth  = max(min(pictureWidth,  maxTexDim), MIN_TEXTURE_SIZE);
         unsigned int newHeight = max(min(pictureHeight, maxTexDim), MIN_TEXTURE_SIZE);
         // The dimension computed from the aspect ratio is rounded to the nearest multiple of 4 (at most 2 pixels off the exact aspect
         // ratio): GPU texture compression uses 4x4 blocks, and Direct3D 11/12 and WebGPU can not compress textures of other sizes
         // (see TextureCompressor), so e.g. 3000x2000 downscaled to 2048x1365 would stay uncompressed, 2048x1364 does not
         const auto roundToBlock = [maxTexDim](unsigned int v) -> unsigned int
         {
            if (v < 4)
               return v;
            const unsigned int r = (v + 2) / 4 * 4;
            return r > maxTexDim ? r - 4 : r;
         };
         /*
          * The following code tries to maintain the aspect ratio while resizing.
          */
         if (pictureWidth - newWidth > pictureHeight - newHeight)
             newHeight = roundToBlock(min(pictureHeight * newWidth / pictureWidth,  maxTexDim));
         else
             newWidth  = roundToBlock(min(pictureWidth * newHeight / pictureHeight, maxTexDim));
         // (FreeImage widens the filter by the scale ratio when downscaling, so it does not alias even for high ratios)
         dibResized = FreeImage_RescaleRect(dib, newWidth, newHeight, 0, 0, pictureWidth, pictureHeight, FILTER_BILINEAR, rescaleFlags);
      }
      else if (pictureWidth < MIN_TEXTURE_SIZE || pictureHeight < MIN_TEXTURE_SIZE)
      {
         // some drivers seem to choke on small (1x1) textures, so be safe by scaling them up
         const unsigned int newWidth  = max(pictureWidth,  MIN_TEXTURE_SIZE);
         const unsigned int newHeight = max(pictureHeight, MIN_TEXTURE_SIZE);
         dibResized = FreeImage_RescaleRect(dib, newWidth, newHeight, 0, 0, pictureWidth, pictureHeight, FILTER_BOX, rescaleFlags);
      }

      // failed to get mem?
      if (dibResized == nullptr)
      {
         if (!resizeOnLowMem)
         {
            FreeImage_Unload(dib);
            return nullptr;
         }

         maxTexDim /= 2;
         while ((maxTexDim > pictureHeight) && (maxTexDim > pictureWidth))
            maxTexDim /= 2;

         continue;
      }

      const FREE_IMAGE_TYPE img_type = FreeImage_GetImageType(dibResized);
      const bool rgbf16 = (img_type == FIT_RGB16F) || (img_type == FIT_RGBA16F);
      const bool rgbf = (img_type == FIT_FLOAT) || (img_type == FIT_DOUBLE) || (img_type == FIT_RGBF) || (img_type == FIT_RGBAF); //(FreeImage_GetBPP(dibResized) > 32); //!! do handle/convert RGBAF better?
      const bool has_alpha = !rgbf && FreeImage_IsTransparent(dibResized);
      // already in correct format (24bits RGB, 32bits RGBA, 96bits RGBF) ?
      // Note that 8bits BW image are converted to 24bits RGB since they are in sRGB color space and there is no sGREY8 GPU format
      // 8bits palettized images (incl. greyscale) without transparency are expanded to RGB directly by the copy below (saves a temporary 24bits copy)
      palettized8 = (img_type == FIT_BITMAP) && !has_alpha && (FreeImage_GetBPP(dibResized) == 8) && (FreeImage_GetPalette(dibResized) != nullptr);
      if(((img_type == FIT_BITMAP) && (FreeImage_GetBPP(dibResized) == (has_alpha ? 32 : 24))) || palettized8 || (img_type == FIT_RGBF) || rgbf16)
         dibConv = dibResized;
      else
      {
         dibConv = rgbf ? FreeImage_ConvertToRGBF(dibResized) : has_alpha ? FreeImage_ConvertTo32Bits(dibResized) : FreeImage_ConvertTo24Bits(dibResized);
         if (dibResized != dib) // did we allocate a rescaled copy?
            FreeImage_Unload(dibResized);

         // failed to get mem?
         if (dibConv == nullptr)
         {
            if (!resizeOnLowMem)
            {
               FreeImage_Unload(dib);
               return nullptr;
            }

            maxTexDim /= 2;
            while ((maxTexDim > pictureHeight) && (maxTexDim > pictureWidth))
               maxTexDim /= 2;

            continue;
         }
      }

      Format format;
      const unsigned int tex_w = FreeImage_GetWidth(dibConv);
      const unsigned int tex_h = FreeImage_GetHeight(dibConv);
      if (rgbf16)
      {
         format = (img_type == FIT_RGB16F) ? RGB_FP16 : RGBA_FP16;
         needsSignedHalf2Float = true; // As we did not evaluate file content
      }
      else if (rgbf)
      {
         float minval = FLT_MAX;
         float maxval = -FLT_MAX;
         const uint8_t* __restrict bits = (uint8_t*)FreeImage_GetBits(dibConv);
         const unsigned int pitch = FreeImage_GetPitch(dibConv);
         for (unsigned int y = 0; y < tex_h; ++y)
         {
            const Vertex2D minmax = min_max((const float*)bits, tex_w * 3);
            minval = min(minval, minmax.x);
            maxval = max(maxval, minmax.y);

            bits += pitch;
         }
         format = (maxval <= 65504.f && minval >= -65504.f) ? RGB_FP16 : RGB_FP32;
         needsSignedHalf2Float = minval < 0.f;
      }
      else
      {
         format = isImageData ? (has_alpha ? SRGBA : SRGB) : (has_alpha ? RGBA : RGB);
      }

      tex = BaseTexture::Create(tex_w, tex_h, format);
      success = tex != nullptr;
      if (!success)
      { // failed to get mem?
         if (dibConv != dibResized) // did we allocate a copy from conversion?
            FreeImage_Unload(dibConv);
         else if (dibResized != dib) // did we allocate a rescaled copy?
            FreeImage_Unload(dibResized);

         if (!resizeOnLowMem)
         {
            FreeImage_Unload(dib);
            return nullptr;
         }

         maxTexDim /= 2;
         while ((maxTexDim > pictureHeight) && (maxTexDim > pictureWidth))
            maxTexDim /= 2;

         continue;
      }
   }

   assert(tex->data());
   tex->m_resizedOnLowMem = maxTexDim != initMaxTexDim;
   tex->m_realWidth = pictureWidth;
   tex->m_realHeight = pictureHeight;

   // Copy, applying channel and data format conversion, as well as flipping upside down
   // Note that free image uses RGB for float image, and the FI_RGBA_xxx for others
   if (tex->m_format == RGB_FP16 || tex->m_format == RGBA_FP16)
   {
      const FREE_IMAGE_TYPE img_type = FreeImage_GetImageType(dibConv);
      const uint8_t* __restrict bits = (uint8_t*)FreeImage_GetBits(dibConv);
      const unsigned pitch = FreeImage_GetPitch(dibConv);
      const unsigned components = tex->m_format == RGB_FP16 ? 3 : 4;
      uint16_t* const __restrict pdst = (uint16_t*)tex->data();
      for (unsigned int y = 0; y < tex->m_height; ++y)
      {
         const size_t offs = (size_t)(tex->m_height - y - 1) * (tex->m_width*components);
         if (img_type == FIT_RGB16F || img_type == FIT_RGBA16F)
            memcpy(pdst+offs, bits, tex->m_width*components*sizeof(uint16_t));
         // we already did a range check above, so use faster float2half code variants
         else if (needsSignedHalf2Float)
            float2half_noF16MaxInfNaN(pdst+offs, (const float*)bits, tex->m_width*components);
         else
            float2half_pos_noF16MaxInfNaN(pdst+offs, (const float*)bits, tex->m_width*components);
         bits += pitch;
      }
      tex->SetIsOpaque(true);
   }
   else if (tex->m_format == RGB_FP32)
   {
      const uint8_t* __restrict bits = (uint8_t*)FreeImage_GetBits(dibConv);
      const unsigned pitch = FreeImage_GetPitch(dibConv);
      float* const __restrict pdst = (float*)tex->data();
      for (unsigned int y = 0; y < tex->m_height; ++y)
      {
         const size_t offs = (size_t)(tex->m_height - y - 1) * (tex->m_width*3);
         memcpy(pdst+offs, bits, tex->m_width*3*sizeof(float));
         bits += pitch;
      }
      tex->SetIsOpaque(true);
   }
   else if (tex->m_format == BW)
   {
      const uint8_t* __restrict bits = (uint8_t*)FreeImage_GetBits(dibConv);
      const unsigned pitch = FreeImage_GetPitch(dibConv);
      uint8_t* const __restrict pdst = static_cast<uint8_t*>(tex->data());
      for (unsigned int y = 0; y < tex->m_height; ++y)
      {
         const size_t offs = (size_t)(tex->m_height - y - 1) * tex->m_width;
         memcpy(pdst+offs, bits, tex->m_width);
         bits += pitch;
      }
      tex->SetIsOpaque(true);
   }
   else if (palettized8)
   {
      // 8bits palettized/greyscale -> RGB, flipping upside down, in one pass
      assert(tex->m_format == RGB || tex->m_format == SRGB);
      const uint8_t* __restrict bits = (uint8_t*)FreeImage_GetBits(dibConv);
      const unsigned pitch = FreeImage_GetPitch(dibConv);
      const RGBQUAD* const __restrict pal = FreeImage_GetPalette(dibConv);
      const unsigned int numColors = FreeImage_GetColorsUsed(dibConv);
      uint8_t lut[256 * 3] = {}; // packed RGB per index (indices beyond the palette size map to black)
      for (unsigned int i = 0; i < min(numColors, 256u); ++i)
      {
         lut[i * 3 + 0] = pal[i].rgbRed;
         lut[i * 3 + 1] = pal[i].rgbGreen;
         lut[i * 3 + 2] = pal[i].rgbBlue;
      }
      uint8_t* const __restrict pdst = static_cast<uint8_t*>(tex->data());
      for (unsigned int y = 0; y < tex->m_height; ++y)
      {
         uint8_t* __restrict dst = pdst + (size_t)(tex->m_height - y - 1) * (tex->m_width * 3);
         for (unsigned int x = 0; x < tex->m_width; ++x, dst += 3)
         {
            const uint8_t* const c = lut + bits[x] * 3;
            dst[0] = c[0];
            dst[1] = c[1];
            dst[2] = c[2];
         }
         bits += pitch;
      }
      tex->SetIsOpaque(true);
   }
   else
   {
      const uint8_t* __restrict bits = (uint8_t*)FreeImage_GetBits(dibConv);
      const unsigned pitch = FreeImage_GetPitch(dibConv);
      uint8_t* const __restrict pdst = static_cast<uint8_t*>(tex->data());
      const bool has_alpha = tex->HasAlpha();
      const unsigned int stride = has_alpha ? 4 : 3;
      #if (!((FI_RGBA_RED == 2) && (FI_RGBA_GREEN == 1) && (FI_RGBA_BLUE == 0) && (FI_RGBA_ALPHA == 3)))
         bool opaque = true;
      #endif
      for (unsigned int y = 0; y < tex->m_height; ++y)
      {
         const uint8_t* __restrict pixel = bits;
         const size_t offs = (size_t)(tex->m_height - y - 1) * (tex->width()*stride);
         #if (FI_RGBA_RED == 2) && (FI_RGBA_GREEN == 1) && (FI_RGBA_BLUE == 0) && (FI_RGBA_ALPHA == 3)
            if (has_alpha)
               copy_bgra_rgba<false>((unsigned int*)(pdst+offs),(const unsigned int*)pixel,tex->width());
            else
               copy_bgr_rgb(pdst+offs,pixel,tex->width());
         #else
            if (!has_alpha)
               memcpy(pdst+offs, pixel, tex->width()*3);
            else
            for (size_t o = offs; o < tex->width()*4+offs; o+=4,pixel+=4)
            {
               const unsigned int p = *(unsigned int*)pixel;
               *(unsigned int*)(pdst+o) = p;
               if ((p&0xFF000000u) != 0xFF000000u)
                  opaque = false;
            }
         #endif
         bits += pitch;
      }
      #if (!((FI_RGBA_RED == 2) && (FI_RGBA_GREEN == 1) && (FI_RGBA_BLUE == 0) && (FI_RGBA_ALPHA == 3)))
         tex->SetIsOpaque(opaque);
      #endif
   }

   if (dibConv != dibResized) // did we allocate a copy from conversion?
      FreeImage_Unload(dibConv);
   else if (dibResized != dib) // did we allocate a rescaled copy?
      FreeImage_Unload(dibResized);
   FreeImage_Unload(dib);

   // Clear the colour of fully transparent texels. Some images (e.g. dot matrix reel font atlases)
   // store transparent areas as opaque-coloured (often white), which bilinear filtering and mip
   // generation then bleed into the visible edges as a halo/seam. Zeroing them makes any filtering
   // blend toward black instead, and is invisible since these texels have zero alpha.
   if (tex && (tex->m_format == RGBA || tex->m_format == SRGBA))
   {
      uint8_t* const d = tex->m_data;
      const size_t numPixels = (size_t)tex->m_width * tex->m_height;
      for (size_t i = 0; i < numPixels; ++i)
         if (d[i * 4 + 3] == 0)
            d[i * 4 + 0] = d[i * 4 + 1] = d[i * 4 + 2] = 0;
   }

   return tex;
}

void BaseTexture::Update(std::shared_ptr<BaseTexture>& tex, const unsigned int width, const unsigned int height, const Format texFormat, const void* image)
{
   const int pixelSize = GetPixelSize(texFormat);
   string name;
   if (tex != nullptr)
   {
      name = tex->GetName();
      if ((tex->m_width == width) && (tex->m_height == height) && (tex->m_format == texFormat))
      {
         assert(tex->pitch() * tex->height() == width * height * pixelSize);
         if (tex->data() != image && image)
            memcpy(tex->data(), image, width * height * pixelSize);
         // TODO the opacity of the previous content is kept (m_isOpaqueDirty not set again): an image turning transparent is still drawn
         // without blending (DrawImage). Marking it dirty costs a full scan per update, only worth it for queried images with alpha
         {
            std::lock_guard lock(tex->m_aliasMutex);
            tex->m_aliases.clear();
         }
         if (g_pplayer)
            g_pplayer->m_renderer->m_renderDevice->m_texMan.SetDirty(tex.get());
         return;
      }
      if (g_pplayer)
         g_pplayer->m_renderer->m_renderDevice->m_texMan.UnloadTexture(tex.get());
   }
   tex = BaseTexture::Create(width, height, texFormat);
   if (tex)
   {
      tex->SetName(name);
      if (image)
         memcpy(tex->data(), image, (size_t)width * height * pixelSize);
   }
}

void BaseTexture::FlipY()
{
   const int pitch = this->pitch();
   vector<uint8_t> buf(pitch);
   uint8_t* __restrict bits = buf.data();
   for (unsigned int i = 0; i < m_height / 2; i++)
   {
      memcpy(bits, m_data + i * pitch, pitch);
      memcpy(m_data + i * pitch, m_data + (m_height - 1 - i) * pitch, pitch);
      memcpy(m_data + (m_height - 1 - i) * pitch, bits, pitch);
   }
   m_aliases.clear();
}

bool BaseTexture::Save(const std::filesystem::path& filepath) const
{
   if ((m_format != SRGBA) && (m_format != SRGB))
      return false;

   const string ext = lowerCase(PathToUTF8(filepath.extension()));
   bool success = false;

   // Create parent directory if needed
   std::filesystem::create_directories(filepath.parent_path());

   if (ext == ".bmp")
   {
      if (SDL_Surface* pSurface = ToSDLSurface(); pSurface)
      {
         success = SDL_SaveBMP(pSurface, PathToUTF8(filepath).c_str()); // SDL expects UTF-8
         SDL_DestroySurface(pSurface);
      }
   }
   else if (ext == ".qoi")
   {
      qoi_desc desc { .width = m_width, .height = m_height, .channels = static_cast<unsigned char>(m_format == SRGB ? 3 :4), .colorspace = QOI_SRGB };
      int size;
      void* encoded = qoi_encode(m_data, &desc, &size);
      if (encoded)
      {
         try
         {
            if (std::ofstream file(filepath, std::ios::binary | std::ios::trunc); file)
            {
                  file.write(reinterpret_cast<const char*>(encoded), size);
                  file.close();
                  success = true;
            }
         }
         catch (const std::filesystem::filesystem_error& e)
         {
            PLOGE << "Failed to save file " << PathToUTF8(filepath) << ": " << e.what();
         }
         QOI_FREE(encoded);
      }
   }
   else
   {
      FIBITMAP* bitmap = FreeImage_Allocate(m_width, m_height, m_format == SRGB ? 24 : 32);
      if (bitmap)
      {
         uint8_t* const __restrict bits = (uint8_t*)FreeImage_GetBits(bitmap);
         const unsigned int dstPitch = FreeImage_GetPitch(bitmap);
         const unsigned int srcPitch = pitch();
         for (unsigned int y = 0; y < m_height; y++)
         {
            // FreeImage bitmaps are stored bottom-up: write the rows flipped (instead of a FreeImage_FlipVertical pass afterwards)
            uint8_t* const __restrict dst = bits + (size_t)(m_height - 1 - y) * dstPitch;
            if (m_format == SRGB)
               copy_bgr_rgb(dst, static_cast<const uint8_t*>(m_data) + (size_t)y * srcPitch, m_width);
            else
               copy_bgra_rgba<false>((unsigned int*)dst, (const unsigned int*)(static_cast<const uint8_t*>(m_data) + (size_t)y * srcPitch), m_width);
         }
         #ifdef _WIN32
         const auto save = [&](FREE_IMAGE_FORMAT fif, int flags) { return FreeImage_SaveU(fif, bitmap, filepath.c_str(), flags); }; // Wide path
         #else
         const auto save = [&](FREE_IMAGE_FORMAT fif, int flags) { return FreeImage_Save(fif, bitmap, filepath.c_str(), flags); };
         #endif
         if (ext == ".png")
            success = save(FIF_PNG, PNG_Z_DEFAULT_COMPRESSION);
         else if (ext == ".jpg" || ext == ".jpeg")
         {
            if (FIBITMAP* const bitmap24 = (m_format == SRGB) ? bitmap : FreeImage_ConvertTo24Bits(bitmap); bitmap24)
            {
               #ifdef _WIN32
               success = FreeImage_SaveU(FIF_JPEG, bitmap24, filepath.c_str(), JPEG_QUALITYGOOD | JPEG_OPTIMIZE); // JPEG_OPTIMIZE: optimal Huffman tables, lossless and a few % smaller
               #else
               success = FreeImage_Save(FIF_JPEG, bitmap24, filepath.c_str(), JPEG_QUALITYGOOD | JPEG_OPTIMIZE);
               #endif
               if (bitmap24 != bitmap)
                  FreeImage_Unload(bitmap24);
            }
         }
         else if (ext == ".webp")
            //success = save(FIF_WEBP, WEBP_LOSSLESS); // Very slow and very large files (but would be better for our regression tests)
            success = save(FIF_WEBP, WEBP_DEFAULT);
         FreeImage_Unload(bitmap);
      }
   }

   if (!success)
   {
      std::error_code ec;
      std::filesystem::remove(filepath, ec);
   }

   return success;
}

std::shared_ptr<BaseTexture> BaseTexture::GetAlias(Format format) const
{
   std::lock_guard lock(m_aliasMutex);
   if (auto it = m_aliases.find(format); it == m_aliases.end())
   {
      std::shared_ptr<BaseTexture> alias = Convert(format);
      if (!m_isOpaqueDirty)
         alias->SetIsOpaque(IsOpaque());
      m_aliases[format] = alias;
      return alias;
   }
   else
   {
      return it->second;
   }
}

std::shared_ptr<BaseTexture> BaseTexture::Convert(Format format) const
{
   std::shared_ptr<BaseTexture> tex = nullptr;

   switch (m_format)
   {
   case RGB:
      switch (format)
      {
      case RGBA:
         tex = BaseTexture::Create(m_width, m_height, RGBA);
         if (tex == nullptr)
            return nullptr;
         copy_rgb_rgba<false>((unsigned int*)tex->data(), static_cast<const uint8_t*>(datac()), (size_t)width() * height());
         break;
      default: break;
      }
      break;

   case SRGB:
      switch (format)
      {
      case SRGBA:
         tex = BaseTexture::Create(m_width, m_height, SRGBA);
         if (tex == nullptr)
            return nullptr;
         copy_rgb_rgba<false>((unsigned int*)tex->data(), static_cast<const uint8_t*>(datac()), (size_t)width() * height());
         break;
      default: break;
      }
      break;

   case SRGBA:
      switch (format)
      {
      case SRGB:
         tex = BaseTexture::Create(m_width, m_height, SRGB);
         if (tex == nullptr)
            return nullptr;
         {
            const uint32_t* const __restrict src_data = reinterpret_cast<const uint32_t*>(datac());
            uint8_t* const __restrict dest_data = static_cast<uint8_t*>(tex->data());
            copy_rgba_rgb<false>(dest_data, src_data, (size_t)width() * height());
         }
         break;
      default: break;
      }
      break;

   case SRGB565:
      switch (format)
      {
      case SRGBA:
         {
            tex = BaseTexture::Create(m_width, m_height, SRGBA);
            if (tex == nullptr)
               return nullptr;
            copy_rgb565_rgba(reinterpret_cast<unsigned int*>(tex->data()), reinterpret_cast<const uint16_t*>(datac()), (size_t)width() * height());
            tex->SetIsOpaque(true);
         }
         break;
      default: break;
      }
      break;

   case SBGRA:
      switch (format)
      {
      case SRGBA:
         tex = BaseTexture::Create(m_width, m_height, SRGBA);
         if (tex == nullptr)
            return nullptr;
         copy_bgra_rgba<false>(reinterpret_cast<unsigned int*>(tex->data()), reinterpret_cast<const unsigned int*>(datac()), (size_t)width() * height());
         break;
      default: break;
      }
      break;

   case RGB_FP16:
      switch (format)
      {
         case RGBA_FP16:
         {
            tex = BaseTexture::Create(m_width, m_height, RGBA_FP16);
            if (tex == nullptr)
               return nullptr;
            copy_rgb_rgba(reinterpret_cast<uint16_t*>(tex->data()), reinterpret_cast<const uint16_t*>(datac()), (size_t)width() * height());
         }
         break;
         case RGBA_FP32:
         {
            tex = BaseTexture::Create(m_width, m_height, RGBA_FP32);
            if (tex == nullptr)
               return nullptr;
            half2float_rgb_rgba(reinterpret_cast<float*>(tex->data()), reinterpret_cast<const uint16_t*>(datac()), (size_t)width() * height());
         }
         break;
         default: break;
      }
      break;

   case RGB_FP32:
      switch (format)
      {
      case RGB_FP16:
      {
         tex = BaseTexture::Create(m_width, m_height, RGB_FP16);
         if (tex == nullptr)
            return nullptr;
         const float* const __restrict src = static_cast<const float*>(datac());
         uint16_t* const __restrict dst = static_cast<uint16_t*>(tex->data());
         const size_t e = (size_t)width() * height() * 3;
         for (size_t i = 0; i < e; ++i)
            dst[i] = float2half_noLUT(clamp(src[i], -65504.f, 65504.f));
      }
      break;
      case RGBA_FP32:
      {
         tex = BaseTexture::Create(m_width, m_height, RGBA_FP32);
         if (tex == nullptr)
            return nullptr;
         copy_rgb_rgba(reinterpret_cast<float*>(tex->data()), reinterpret_cast<const float*>(datac()), (size_t)width() * height());
      }
         break;
         default: break;
      }
      break;

   case RGBA_FP32:
      switch (format)
      {
      case RGBA_FP16:
      {
         tex = BaseTexture::Create(m_width, m_height, RGBA_FP16);
         if (tex == nullptr)
            return nullptr;
         const float* const __restrict src = static_cast<const float*>(datac());
         uint16_t* const __restrict dst = static_cast<uint16_t*>(tex->data());
         const size_t e = (size_t)width() * height() * 4;
         for (size_t i = 0; i < e; ++i)
            dst[i] = float2half_noLUT(clamp(src[i], -65504.f, 65504.f));
      }
      break;
      default: break;
      }
      break;

   default: break;

   }

   // Copy without conversion
   if (m_format == format)
   {
      assert(tex == nullptr);
      tex = BaseTexture::Create(m_width, m_height, m_format);
      memcpy(tex->data(), datac(), (size_t)m_width * m_height * GetPixelSize(m_format));
   }

   if (tex)
   {
      if (!m_isOpaqueDirty)
         tex->SetIsOpaque(IsOpaque());
   }

   return tex;
}

std::shared_ptr<BaseTexture> BaseTexture::ToBGRA() const
{
   std::shared_ptr<BaseTexture> tex = BaseTexture::Create(m_width, m_height, RGBA);
   if (tex == nullptr)
      return nullptr;

   tex->m_realWidth = m_realWidth;
   tex->m_realHeight = m_realHeight;
   if (IsOpaqueComputed())
      tex->SetIsOpaque(IsOpaque());
   uint8_t* const __restrict tmp = static_cast<uint8_t*>(tex->data());

   if (m_format == BaseTexture::RGB_FP32) // Tonemap for 8bpc-Display
   {
      const float* const __restrict src = (const float*)datac();
      const size_t e = (size_t)width() * height();
      for (size_t o = 0; o < e; ++o)
      {
         const float r = src[o * 3 + 0];
         const float g = src[o * 3 + 1];
         const float b = src[o * 3 + 2];
         const float l = r * 0.176204f + g * 0.812985f + b * 0.0108109f;
         const float n = (l * (float)(255. * 0.25) + 255.0f) / (l + 1.0f); // simple tonemap and scale by 255, overflow is handled by clamp below
         tmp[o * 4 + 0] = (uint8_t)clamp(b * n, 0.f, 255.f);
         tmp[o * 4 + 1] = (uint8_t)clamp(g * n, 0.f, 255.f);
         tmp[o * 4 + 2] = (uint8_t)clamp(r * n, 0.f, 255.f);
         tmp[o * 4 + 3] = 255;
      }
   }
   else if (m_format == BaseTexture::RGB_FP16) // Tonemap for 8bpc-Display
   {
      const uint16_t* const __restrict src = (const uint16_t*)datac();
      const size_t e = (size_t)width() * height();
      for (size_t o = 0; o < e; ++o)
      {
         const float r = half2float(src[o * 3 + 0]);
         const float g = half2float(src[o * 3 + 1]);
         const float b = half2float(src[o * 3 + 2]);
         const float l = r * 0.176204f + g * 0.812985f + b * 0.0108109f;
         const float n = (l * (float)(255. * 0.25) + 255.0f) / (l + 1.0f); // simple tonemap and scale by 255, overflow is handled by clamp below
         tmp[o * 4 + 0] = (uint8_t)clamp(b * n, 0.f, 255.f);
         tmp[o * 4 + 1] = (uint8_t)clamp(g * n, 0.f, 255.f);
         tmp[o * 4 + 2] = (uint8_t)clamp(r * n, 0.f, 255.f);
         tmp[o * 4 + 3] = 255;
      }
   }
   else if (m_format == BaseTexture::RGBA_FP16) // Tonemap for 8bpc-Display
   {
      const uint16_t* const __restrict src = (const uint16_t*)datac();
      size_t o = 0;
      for (unsigned int j = 0; j < height(); ++j)
         for (unsigned int i = 0; i < width(); ++i, ++o)
         {
            const float rf = half2float(src[o * 4 + 0]);
            const float gf = half2float(src[o * 4 + 1]);
            const float bf = half2float(src[o * 4 + 2]);
            const int alpha = (int)clamp(half2float(src[o * 4 + 3]) * 255.f, 0.f, 255.f);
            const float l = rf * 0.176204f + gf * 0.812985f + bf * 0.0108109f;
            const float n = (l * (float)(255. * 0.25) + 255.0f) / (l + 1.0f); // simple tonemap and scale by 255, overflow is handled by clamp below
            int r = (int)clamp(bf * n, 0.f, 255.f);
            int g = (int)clamp(gf * n, 0.f, 255.f);
            int b = (int)clamp(rf * n, 0.f, 255.f);
            // use the alpha in the bitmap, thus RGB needs to be premultiplied with alpha, due to how AlphaBlend() works
            if (alpha == 0) // adds a checkerboard where completely transparent (for the image manager display)
            {
               r = g = b = ((((i >> 4) ^ (j >> 4)) & 1) << 7) + 127;
            }
            else if (alpha != 255) // premultiply alpha for win32 AlphaBlend()
            {
               r = r * alpha >> 8;
               g = g * alpha >> 8;
               b = b * alpha >> 8;
            }
            tmp[o * 4 + 0] = r;
            tmp[o * 4 + 1] = g;
            tmp[o * 4 + 2] = b;
            tmp[o * 4 + 3] = alpha;
         }
   }
   else if (m_format == BaseTexture::BW)
   {
      const uint8_t* const __restrict src = static_cast<const uint8_t*>(datac());
      const size_t e = (size_t)width() * height();
      for (size_t o = 0; o < e; ++o)
      {
         tmp[o * 4 + 0] =
         tmp[o * 4 + 1] =
         tmp[o * 4 + 2] = src[o];
         tmp[o * 4 + 3] = 255; // A
      }
   }
   else if (m_format == BaseTexture::RGB || m_format == BaseTexture::SRGB)
   {
      copy_rgb_rgba<true>((unsigned int*)tmp, static_cast<const uint8_t*>(datac()), (size_t)width() * height());
   }
   else if (m_format == BaseTexture::RGBA || m_format == BaseTexture::SRGBA)
   {
      const uint8_t* const __restrict psrc = static_cast<const uint8_t*>(datac());
      size_t o = 0;
      for (unsigned int j = 0; j < height(); ++j)
      {
         for (unsigned int i = 0; i < width(); ++i, ++o)
         {
            int r = psrc[o * 4 + 0];
            int g = psrc[o * 4 + 1];
            int b = psrc[o * 4 + 2];
            const int alpha = psrc[o * 4 + 3];
            // use the alpha in the bitmap, thus RGB needs to be premultiplied with alpha, due to how AlphaBlend() works
            if (alpha == 0) // adds a checkerboard where completely transparent (for the image manager display)
            {
               r = g = b = ((((i >> 4) ^ (j >> 4)) & 1) << 7) + 127;
            }
            else if (alpha != 255) // premultiply alpha for win32 AlphaBlend()
            {
               r = r * alpha >> 8;
               g = g * alpha >> 8;
               b = b * alpha >> 8;
            }
            tmp[o * 4 + 0] = b;
            tmp[o * 4 + 1] = g;
            tmp[o * 4 + 2] = r;
            tmp[o * 4 + 3] = alpha;
         }
      }
   }
   else
      assert(!"unknown format");

   return tex;
}

SDL_Surface* BaseTexture::ToSDLSurface() const
{
   SDL_PixelFormat format;
   switch (m_format)
   {
   case BW: format = SDL_PIXELFORMAT_INDEX8; break;
   case RGB: format = SDL_PIXELFORMAT_RGB24; break;
   case RGBA: format = SDL_PIXELFORMAT_RGBA32; break;
   case SRGB: format = SDL_PIXELFORMAT_RGB24; break;
   case SRGBA: format = SDL_PIXELFORMAT_RGBA32; break;
   case SRGB565: format = SDL_PIXELFORMAT_RGB565; break;
   case SBGRA: format = SDL_PIXELFORMAT_BGRA32; break;
   case RGB_FP16: format = SDL_PIXELFORMAT_RGB48_FLOAT; break;
   case RGBA_FP16: format = SDL_PIXELFORMAT_RGBA64_FLOAT; break;
   case RGB_FP32: format = SDL_PIXELFORMAT_RGB96_FLOAT; break;
   case RGBA_FP32: format = SDL_PIXELFORMAT_RGBA128_FLOAT; break;
   default: format = SDL_PIXELFORMAT_UNKNOWN; break;
   }
   return format == SDL_PIXELFORMAT_UNKNOWN ? nullptr : SDL_CreateSurfaceFrom(m_width, m_height, format, const_cast<uint8_t*>(static_cast<const uint8_t*>(datac())), pitch());
}

void BaseTexture::UpdateOpaque() const
{
   if (!m_isOpaqueDirty)
      return;
   const std::lock_guard<std::mutex> lock(m_lazyMutex);
   if (!m_isOpaqueDirty) // Computed meanwhile by another thread
      return;
   bool opaque = true;
   if (m_format == RGBA || m_format == SRGBA || m_format == SBGRA) // alpha is the 4th byte in all of them
   {
      // RGBA_FP16/RGBA_FP32 could be transparent but for the time being, the alpha channel is always opaque, only added for driver's texture format support
      // Opaque if all alpha bytes are 255: branchless AND reduction by blocks (auto-vectorized), with an early exit per block
      const uint32_t* const __restrict pixels = reinterpret_cast<const uint32_t*>(m_data);
      const size_t nPixels = static_cast<size_t>(m_width) * m_height;
      constexpr size_t blockSize = 1024;
      for (size_t o = 0; o < nPixels && opaque; o += blockSize)
      {
         const size_t e = min(o + blockSize, nPixels);
         uint32_t acc = 0xFFFFFFFFu;
         for (size_t i = o; i < e; ++i)
            acc &= pixels[i];
         opaque = (acc & 0xFF000000u) == 0xFF000000u;
      }
   }
   m_isOpaque = opaque;
   m_isOpaqueDirty = false;
}


///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

Texture::Texture(string name, PinBinary* ppb, unsigned int width, unsigned int height)
   : m_name(std::move(name))
   , m_width(width)
   , m_height(height)
   , m_ppb(ppb)
   , m_liveHash(NextLiveHash())
{
   assert(m_ppb != nullptr);
   assert(m_width > 0);
   assert(m_height > 0);
}

Texture* Texture::CreateFromObjectReader(IObjectReader& reader, PinTable* const pt)
{
   string name;
   string path;
   unsigned int width = 0;
   unsigned int height = 0;
   float alphaTestValue = static_cast<float>(-1.0 / 255.0);
   PinBinary* ppb = nullptr;
   bool isOpaqueDirty = true;
   bool isOpaque = true;
   reader.AsObject(
      [&](const int id, IObjectReader& reader)
      {
         switch (id)
         {
         case FID(NAME): name = reader.AsString(); break;
         case FID(PATH): path = reader.AsString(); break;
         // Deprecated: old files stored the image's internal name (a length prefixed string)
         // next to the display name (NAME) and file path (PATH). Read and discard it so the
         // field is consumed and does not get reported as unread/skipped.
         case FID(INME): reader.AsString(); break;
         case FID(WDTH): width = reader.AsInt(); break;
         case FID(HGHT): height = reader.AsInt(); break;
         case FID(ALTV): alphaTestValue = reader.AsFloat() * (float)(1.0 / 255.0); break;
         // Deprecated: MD5 of the image, written by older versions. Read and discarded, as INME above
         case FID(MD5H):
         {
            uint8_t md5Hash[16];
            reader.AsRaw(md5Hash, 16);
            break;
         }
         case FID(OPAQ):
            isOpaque = reader.AsBool();
            isOpaqueDirty = false;
            break;
         case FID(BITS):
         {
            // The 'BITS' field is deprecated and only used in pre 10.9.0 files which were all BIFF streams so we can safely cast here
            BiffReader& br = (BiffReader&)reader;

            // This is a legacy deprecated and largely unused feature, moreover bmp are not supposed to enter this codeblock (no undo or copy/paste)
            // so the reader is expected to always be backed by a POLE storage stream
            assert(br.m_stream != nullptr);

            // Old files used to store some bitmaps as a 32-bit SBGRA picture, we now (10.9.0+) always use a compressed file format. Convert here to simplify the code
            const size_t size = (size_t)height * width;
            assert(ppb == nullptr && size != 0);
            if (width == 0 || height == 0 || width > 16384 || height > 16384 || size * 4 < size) // Bound on-disk fields before sizing the decode buffer
               return false;

            // Uncompress to RGBA image
            uint8_t* const __restrict tmp = new uint8_t[size * 4];
            const LZWReader lzwreader(br.m_stream, tmp, static_cast<unsigned int>(size * 4), width * 4);

            // Find out if all alpha values are 0x00 or 0xFF
            bool has_alpha = false;
            for (size_t o = 3; o < size * 4; o += 4)
               if (tmp[o] != 0 && tmp[o] != 255)
               {
                  has_alpha = true;
                  break;
               }

            // Create a FreeImage from LZW data, optionally dropping a constant (0 or 255) alpha channel
            FIBITMAP* dib = FreeImage_Allocate(width, height, has_alpha ? 32 : 24);
            uint8_t* const pdst = (uint8_t*)FreeImage_GetBits(dib);
            const unsigned int pitch = width * 4;
            const unsigned int pitch_dst = FreeImage_GetPitch(dib);
            const uint8_t* spch = tmp + (height * pitch);
            for (unsigned int i = 0; i < height; i++)
            {
               const uint32_t* const __restrict src = (const uint32_t*)(spch -= pitch); // start on previous previous line
               uint8_t* __restrict dst = pdst + i * pitch_dst;
               if (has_alpha)
                  memcpy(dst, src, pitch);
               else
                  copy_rgba_rgb<false>(dst, src, width); // copy without alpha channel
            }
            delete[] tmp;

            // Convert to a lossless webp
            auto memStream = FreeImage_OpenMemory();
            FreeImage_SaveToMemory(FREE_IMAGE_FORMAT::FIF_WEBP, dib, memStream, WEBP_LOSSLESS);
            ppb = new PinBinary();
            ppb->m_buffer.resize(FreeImage_TellMemory(memStream));
            ppb->m_name = name;
            const string ext = extension_from_path(path);
            if (!ext.empty())
            {
               path.erase(path.length() - ext.length());
               path += "webp"sv;
            }
            ppb->m_path = PathFromUTF8(path);
            FreeImage_SeekMemory(memStream, 0, SEEK_SET);
            FreeImage_ReadMemory(ppb->m_buffer.data(), 1, static_cast<unsigned int>(ppb->m_buffer.size()), memStream);
            FreeImage_CloseMemory(memStream);
            FreeImage_Unload(dib);
            break;
         }
         case FID(JPEG): // JPEG may be misleading as this chunk contains original binary image data (in whatever format JPEG, PNG, EXR,...)
         {
            assert(ppb == nullptr);
            ppb = new PinBinary();
            ppb->Load(reader);
            if (reader.HasError())
            {
               assert(!"Invalid binary image file");
               delete ppb; // Partially loaded, do not create a texture from it
               ppb = nullptr;
               return false;
            }
            break;
         }
         case FID(LINK):
         {
            int linkid = reader.AsInt();
            if (pt == nullptr)
            {
               assert(!"Invalid Texture load with link and no table to resolve links");
               return false;
            }
            ppb = pt->GetImageLinkBinary(linkid);
            if (!ppb)
            {
               assert(!"Invalid PinBinary");
               return false;
            }
            break;
         }
         // Legacy field, now unused
         case FID(SIGN): reader.AsBool(); break; // Signed image
         }
         return true;
      });

   if (ppb == nullptr)
   {
      PLOGE << "Failed to load image '" << name << "': no image data";
      return nullptr;
   }

   Texture* const tex = new Texture(name, ppb, width, height);
   tex->m_alphaTestValue = alphaTestValue;
   if (!isOpaqueDirty)
      tex->SetIsOpaque(isOpaque);
   return tex;
}

Texture* Texture::CreateFromFile(const std::filesystem::path& filename, const bool isImageData)
{
   PinBinary* const ppb = new PinBinary();
   ppb->ReadFromFile(filename);

   std::shared_ptr<BaseTexture> const imageBuffer = BaseTexture::CreateFromData(ppb->m_buffer.data(), ppb->m_buffer.size(), isImageData);
   if (imageBuffer == nullptr)
   {
      delete ppb;
      return nullptr;
   }

   Texture* tex = new Texture(TitleFromFilename(filename), ppb, imageBuffer->m_realWidth, imageBuffer->m_realHeight);
   tex->m_imageBuffer = imageBuffer;
   tex->UpdateOpaque(); // Cheap while the decoded image is alive
   return tex;
}

Texture::~Texture()
{
   TextureManager::OnTextureDestroyed(m_liveHash);
   delete m_ppb;
}

void Texture::Save(IObjectWriter& writer, PinTable* pt) const
{
   writer.WriteString(FID(NAME), m_name);
   writer.WriteString(FID(PATH), PathToUTF8(m_ppb->m_path));
   writer.WriteInt(FID(WDTH), m_width);
   writer.WriteInt(FID(HGHT), m_height);
   if (pt && pt->GetImageLink(this))
      writer.WriteInt(FID(LINK), 1);
   else
   {
      writer.BeginObject(FID(JPEG), false, false);
      m_ppb->Save(writer);
   }
   writer.WriteFloat(FID(ALTV), m_alphaTestValue * 255.0f);
   writer.WriteBool(FID(OPAQ), IsOpaque());
   writer.EndObject();
}

bool Texture::IsHDR() const
{
   const std::lock_guard<std::mutex> lock(m_imageBufferMutex);
   auto buffer = m_imageBuffer.lock();
   if (buffer)
      return buffer->m_format == BaseTexture::RGB_FP16 || buffer->m_format == BaseTexture::RGBA_FP16
          || buffer->m_format == BaseTexture::RGB_FP32 || buffer->m_format == BaseTexture::RGBA_FP32;
   const string ext = lowerCase(PathToUTF8(m_ppb->m_path.extension()));
   return (ext == ".exr") || (ext == ".hdr");
}

size_t BaseTexture::EstimateGPUSize(const Format format, const unsigned int width, const unsigned int height)
{
   // Bytes per texel of the GPU format (UncompressedBgfxFormat in Sampler.cpp), not of the bitmap: SRGB and SRGB565
   // upload as RGBA8, RGB float as RGBA float, and RGB8 is padded to 4 bytes by most drivers
   size_t texelBytes;
   switch (format)
   {
   case BW: texelBytes = 1; break;
   case RGB_FP16:
   case RGBA_FP16: texelBytes = 8; break;
   case RGB_FP32:
   case RGBA_FP32: texelBytes = 16; break;
   default: texelBytes = 4; break; // BW_FP32, RGB, SRGB, RGBA, SRGBA, SRGB565, SBGRA
   }
   // Base level plus ~1/3 for the mip chain, in 64 bits and clamped: a large float image overflows a 32-bit size_t
   const uint64_t bytes = (static_cast<uint64_t>(texelBytes) * width * height * 4) / 3;
   return static_cast<size_t>(std::min<uint64_t>(bytes, std::numeric_limits<size_t>::max()));
}

size_t BaseTexture::GetEstimatedGPUSize() const
{
#if defined(ENABLE_BGFX)
   // Compressed data only exists with texture compression enabled, and is then what the sampler uploads
   if (m_compressed)
      return m_compressed->data.size() + m_compressed->GetMipSize(0); // Mip chain plus the no-mips alias
#endif
   return EstimateGPUSize(m_format, m_width, m_height);
}

size_t Texture::GetEstimatedGPUSize() const
{
   std::shared_ptr<BaseTexture> buffer;
   {
      const std::lock_guard<std::mutex> lock(m_imageBufferMutex);
      buffer = m_imageBuffer.lock();
   }
   if (buffer)
      return buffer->GetEstimatedGPUSize();
   // Not decoded: HDR images decode to RGB halfs, the others to 8 bits per channel
   return BaseTexture::EstimateGPUSize(IsHDR() ? BaseTexture::RGB_FP16 : BaseTexture::SRGBA, m_width, m_height);
}

std::shared_ptr<const BaseTexture> Texture::GetRawBitmap(bool resizeOnLowMem, unsigned int maxTexDimension) const
{
   // The decoded image is shared while alive, with the requests it fits: within the requested max dimension, and not smaller than
   // needed (unless downsized on low memory, for a request allowing it). Otherwise a smaller request (f.e. on GPU memory pressure)
   // would get the full size image back, and a full size request a downsized one
   const auto isMatching = [resizeOnLowMem, maxTexDimension](const BaseTexture &buffer)
   {
      const unsigned int size = max(buffer.width(), buffer.height());
      if (maxTexDimension > 0 && size > maxTexDimension)
         return false;
      if (buffer.m_resizedOnLowMem)
         return resizeOnLowMem;
      return (buffer.width() >= buffer.m_realWidth && buffer.height() >= buffer.m_realHeight) // Full size (upscaled if tiny)
         || size == maxTexDimension; // Downsized to the requested max dimension (applied to the largest side)
   };
   {
      const std::lock_guard<std::mutex> lock(m_imageBufferMutex);
      if (auto buffer = m_imageBuffer.lock(); buffer && isMatching(*buffer))
         return buffer;
   }
   // Decode without holding m_imageBufferMutex, so that the other accessors do not wait for it
   const std::lock_guard<std::mutex> decodeLock(m_decodeMutex);
   {
      const std::lock_guard<std::mutex> lock(m_imageBufferMutex);
      if (auto buffer = m_imageBuffer.lock(); buffer && isMatching(*buffer)) // Decoded meanwhile by another thread
         return buffer;
   }
   //PLOGD << "Decoding image " << m_name;
   auto buffer = std::shared_ptr<BaseTexture>(BaseTexture::CreateFromData(m_ppb->m_buffer.data(), m_ppb->m_buffer.size(), true, maxTexDimension, resizeOnLowMem));
   if (buffer == nullptr)
      return nullptr;
   if (m_width != buffer->m_realWidth)
   {
      PLOGE << "Corrupted file: image '" << m_name << "' width (" << buffer->m_realWidth << ") does not match the width (" << m_width.load() << ") of the image datablock.";
      m_width = buffer->m_realWidth;
   }
   if (m_height != buffer->m_realHeight)
   {
      PLOGE << "Corrupted file: image '" << m_name << "' height (" << buffer->m_realHeight << ") does not match the height (" << m_height.load() << ") of the image datablock.";
      m_height = buffer->m_realHeight;
   }
   buffer->SetName(GetName());
   const bool opaque = m_isOpaqueDirty && buffer->IsOpaque(); // Scans the pixels, so done before locking
   const std::lock_guard<std::mutex> lock(m_imageBufferMutex);
   m_imageBuffer = buffer;
   if (m_isOpaqueDirty)
   {
      m_isOpaque = opaque;
      m_isOpaqueDirty = false;
   }
   return buffer;
}

uint64_t Texture::GetContentHash() const
{
   if (!m_isContentHashDirty)
      return m_contentHash;
   const uint64_t hash = XXH3_64bits(m_ppb->m_buffer.data(), m_ppb->m_buffer.size()); // Outside the lock, not to block the other accessors
   const std::lock_guard<std::mutex> lock(m_imageBufferMutex);
   if (m_isContentHashDirty) // Otherwise computed meanwhile by another thread, and maybe already read without locking
   {
      m_contentHash = hash;
      m_isContentHashDirty = false;
   }
   return m_contentHash;
}

bool Texture::HasSameContent(const Texture &other) const
{
   return GetFileSize() == other.GetFileSize() && GetContentHash() == other.GetContentHash() && memcmp(GetFileRaw(), other.GetFileRaw(), GetFileSize()) == 0;
}

void Texture::UpdateOpaque() const
{
   if (!m_isOpaqueDirty)
      return;
   const auto bitmap = GetRawBitmap(false, 0); // Also computes the opacity if it decodes the image
   if (!m_isOpaqueDirty)
      return;
   const bool opaque = bitmap ? bitmap->IsOpaque() : false; // Scans the pixels, so done before locking
   const std::lock_guard<std::mutex> lock(m_imageBufferMutex);
   if (m_isOpaqueDirty)
   {
      m_isOpaque = opaque;
      m_isOpaqueDirty = false;
   }
}

void Texture::SetIsOpaque(const bool v) const
{
   const std::lock_guard<std::mutex> lock(m_imageBufferMutex);
   m_isOpaque = v;
   m_isOpaqueDirty = false;
   auto buffer = m_imageBuffer.lock();
   if (buffer)
      buffer->SetIsOpaque(v);
}
