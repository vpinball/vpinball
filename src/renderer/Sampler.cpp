// license:GPLv3+

#include "core/stdafx.h"
#include "Sampler.h"
#include "RenderDevice.h"

#if defined(ENABLE_BGFX)
#include "math/math.h"
#include "TextureCompressor.h"
#include <bit>
#include <bx/allocator.h>
#include <bx/readerwriter.h>
#include <bx/endian.h>
#include <bx/math.h>

namespace
{
// BGRA8 textures take SBGRA bitmaps as they are, when the backend can sample them as sRGB, blit/render into them, and generate their
// mipmaps itself: on Direct3D 12 and WebGPU sRGB mipmaps come from the custom compute shader (see GetCoreTexture), which only takes
// RGBA8, so SBGRA is widened to RGBA8 there as before
bool IsBGRA8Usable()
{
   const bgfx::RendererType::Enum renderer = bgfx::getRendererType();
   return renderer != bgfx::RendererType::Enum::Direct3D12 && renderer != bgfx::RendererType::Enum::WebGPU
       && 0 != (bgfx::getCaps()->formats[bgfx::TextureFormat::Enum::BGRA8] & BGFX_CAPS_FORMAT_TEXTURE_MIP_AUTOGEN)
       && bgfx::isTextureValid(1, false, 1, bgfx::TextureFormat::Enum::BGRA8, BGFX_TEXTURE_SRGB | BGFX_TEXTURE_RT | BGFX_TEXTURE_BLIT_DST)
       && bgfx::isTextureValid(1, false, 1, bgfx::TextureFormat::Enum::BGRA8, BGFX_TEXTURE_NONE | BGFX_TEXTURE_RT | BGFX_TEXTURE_BLIT_DST);
}

bgfx::TextureFormat::Enum UncompressedBgfxFormat(BaseTexture::Format format)
{
   switch (format)
   {
   case BaseTexture::BW: return bgfx::TextureFormat::Enum::R8;
   case BaseTexture::BW_FP32: return bgfx::TextureFormat::Enum::R32F;
   case BaseTexture::RGB: return bgfx::TextureFormat::Enum::RGB8;
   case BaseTexture::SRGB: return bgfx::TextureFormat::Enum::RGBA8;
   case BaseTexture::RGBA: return bgfx::TextureFormat::Enum::RGBA8;
   case BaseTexture::SRGBA: return bgfx::TextureFormat::Enum::RGBA8;
   case BaseTexture::SRGB565: return bgfx::TextureFormat::Enum::RGBA8;
   case BaseTexture::RGB_FP16: return bgfx::TextureFormat::Enum::RGBA16F;
   case BaseTexture::RGBA_FP16: return bgfx::TextureFormat::Enum::RGBA16F;
   case BaseTexture::RGB_FP32: return bgfx::TextureFormat::Enum::RGBA32F;
   case BaseTexture::RGBA_FP32: return bgfx::TextureFormat::Enum::RGBA32F;
   case BaseTexture::SBGRA: return IsBGRA8Usable() ? bgfx::TextureFormat::Enum::BGRA8 : bgfx::TextureFormat::Enum::RGBA8;
   default: assert(false); return bgfx::TextureFormat::Enum::RGBA8; // Unsupported texture format
   }
}
}
#endif

Sampler::Sampler(RenderDevice* rd, string name, std::shared_ptr<const BaseTexture> surf, const bool force_linear_rgb, const bool dynamic)
   : m_type(SurfaceType::RT_DEFAULT)
   , m_name(std::move(name))
   , m_ownTexture(true)
   , m_rd(rd)
   , m_width(surf->width())
   , m_height(surf->height())
   , m_dynamic(dynamic)
{
   // Callers can substitute RenderDevice::m_fallbackTexture, so there is (mostly) something to upload
   assert(surf != nullptr);
   m_isSRGB = !BaseTexture::IsLinearFormat(surf->m_format) && !force_linear_rgb;

#if defined(ENABLE_BGFX)
   m_usePrecompressed = surf->m_compressed && m_rd->m_compressTextures;
   m_bgfx_format = m_usePrecompressed ? surf->m_compressed->format : UncompressedBgfxFormat(surf->m_format);
   UploadTexture(surf, force_linear_rgb);

#elif defined(ENABLE_OPENGL)
   m_rd->m_curTextureUpdates++;
   m_texTarget = GL_TEXTURE_2D;
   // GL has no sRGB565 internal format: GL_RGB5 is decoded as linear, and OpenGL ES has no 5.6.5 internal format
   // at all. So widen to 8 bits per channel here and let GL_SRGB8_ALPHA8 decode, which is matching the BGFX backend.
   // Costs twice the texture memory, the same price BGFX pays, and it is the only way
   // to get the gamma right. Doing it before the dispatch below leaves a single conversion for both upload paths
   if (surf->m_format == BaseTexture::SRGB565)
      surf = surf->Convert(BaseTexture::SRGBA);
   colorFormat format;
   if (surf->m_format == BaseTexture::RGB)
      format = colorFormat::RGB;
   else if (surf->m_format == BaseTexture::RGBA)
      format = colorFormat::RGBA;
   else if (surf->m_format == BaseTexture::SRGB)
      format = force_linear_rgb ? colorFormat::RGB : colorFormat::SRGB;
   else if (surf->m_format == BaseTexture::SRGBA || surf->m_format == BaseTexture::SBGRA) // SBGRA: uploaded as is, R and B swizzled back by CreateTexture
      format = force_linear_rgb ? colorFormat::RGBA : colorFormat::SRGBA;
   else if (surf->m_format == BaseTexture::RGB_FP16)
      format = colorFormat::RGB16F;
   else if (surf->m_format == BaseTexture::RGBA_FP16)
      format = colorFormat::RGBA16F;
   else if (surf->m_format == BaseTexture::RGB_FP32)
      format = colorFormat::RGB32F;
   else if (surf->m_format == BaseTexture::BW_FP32)
      format = colorFormat::RED32F;
   else if (surf->m_format == BaseTexture::BW)
      format = colorFormat::GREY8;
   else
      assert(false); // Unsupported image format
   m_texture = CreateTexture(surf, 0, format, 0);

#elif defined(ENABLE_DX9)
   m_rd->m_curTextureUpdates++;
   colorFormat texformat;
   IDirect3DTexture9* sysTex = CreateSystemTexture(surf, force_linear_rgb, texformat);

   HRESULT hr = m_rd->GetCoreDevice()->CreateTexture(m_width, m_height, (texformat != colorFormat::DXT5 && m_rd->m_autogen_mipmap) ? 0 : sysTex->GetLevelCount(),
      (texformat != colorFormat::DXT5 && m_rd->m_autogen_mipmap) ? textureUsage::AUTOMIPMAP : 0, (D3DFORMAT)texformat, (D3DPOOL)memoryPool::DEFAULT, &m_texture, nullptr);
   if (FAILED(hr))
      ReportError("Fatal Error: out of VRAM!"s, hr, __FILE__, __LINE__);

   hr = m_rd->GetCoreDevice()->UpdateTexture(sysTex, m_texture);
   if (FAILED(hr))
      ReportError("Fatal Error: uploading texture failed!"s, hr, __FILE__, __LINE__);

   SAFE_RELEASE(sysTex);

   if (texformat != colorFormat::DXT5 && m_rd->m_autogen_mipmap)
      m_texture->GenerateMipSubLevels(); // tell driver that now is a good time to generate mipmaps
#endif
}

Sampler::Sampler(RenderDevice* rd, string name, const vector<std::shared_ptr<const BaseTexture>>& mips)
   : m_type(SurfaceType::RT_DEFAULT)
   , m_name(std::move(name))
   , m_ownTexture(true)
   , m_rd(rd)
   , m_width(mips[0]->width())
   , m_height(mips[0]->height())
{
   const BaseTexture::Format format = mips[0]->m_format;
   assert(format == BaseTexture::RGBA || format == BaseTexture::SRGBA || format == BaseTexture::RGBA_FP16 || format == BaseTexture::RGBA_FP32);
   assert(mips.size() == static_cast<size_t>(std::bit_width(max(m_width, m_height))));
   #ifndef NDEBUG
   for (size_t i = 0; i < mips.size(); ++i)
      assert(mips[i]->m_format == format && mips[i]->width() == max(1u, m_width >> i) && mips[i]->height() == max(1u, m_height >> i) && mips[i]->datac() != nullptr);
   #endif
   m_isSRGB = !BaseTexture::IsLinearFormat(format);
   m_rd->m_curTextureUpdates++;

#if defined(ENABLE_BGFX)
   m_bgfx_format = UncompressedBgfxFormat(format);
   m_isTextureUpdateLinear = !m_isSRGB;
   size_t size = 0;
   for (const auto& mip : mips)
      size += static_cast<size_t>(mip->height()) * mip->pitch();
   const bgfx::Memory* const mem = bgfx::alloc(static_cast<uint32_t>(size));
   uint8_t* dst = mem->data;
   for (const auto& mip : mips)
   {
      const size_t levelSize = static_cast<size_t>(mip->height()) * mip->pitch();
      memcpy(dst, mip->datac(), levelSize);
      dst += levelSize;
   }
   m_mipsTexture = bgfx::createTexture2D(m_width, m_height, true, 1, m_bgfx_format, m_isSRGB ? BGFX_TEXTURE_SRGB : BGFX_TEXTURE_NONE, mem);
   bgfx::setName(m_mipsTexture, m_name.c_str());

#elif defined(ENABLE_OPENGL)
   m_texTarget = GL_TEXTURE_2D;
   const colorFormat texFormat = format == BaseTexture::RGBA_FP32 ? colorFormat::RGBA32F
      : format == BaseTexture::RGBA_FP16                          ? colorFormat::RGBA16F
      : m_isSRGB                                                  ? colorFormat::SRGBA
                                                                  : colorFormat::RGBA;
   const GLuint col_type = format == BaseTexture::RGBA_FP32 ? GL_FLOAT : format == BaseTexture::RGBA_FP16 ? GL_HALF_FLOAT : GL_UNSIGNED_BYTE;

   // Update bind cache
   auto tex_unit = m_rd->m_samplerBindings.back();
   if (tex_unit->sampler != nullptr)
      tex_unit->sampler->m_bindings.erase(tex_unit);
   tex_unit->sampler = nullptr;
   glActiveTexture(GL_TEXTURE0 + tex_unit->unit);

   glGenTextures(1, &m_texture);
   glBindTexture(m_texTarget, m_texture);
#ifndef __OPENGLES__
   if (m_rd->getGLVersion() >= 403)
#endif
      glTexStorage2D(m_texTarget, static_cast<GLsizei>(mips.size()), texFormat, m_width, m_height);
#ifndef __OPENGLES__
   else
      for (size_t i = 0; i < mips.size(); ++i)
         glTexImage2D(m_texTarget, static_cast<GLint>(i), texFormat, mips[i]->width(), mips[i]->height(), 0, GL_RGBA, col_type, nullptr);
   if (GLAD_GL_VERSION_4_3)
      glObjectLabel(GL_TEXTURE, m_texture, (GLsizei)m_name.length(), m_name.c_str());
#endif
   glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
   for (size_t i = 0; i < mips.size(); ++i)
      glTexSubImage2D(m_texTarget, static_cast<GLint>(i), 0, 0, mips[i]->width(), mips[i]->height(), GL_RGBA, col_type, mips[i]->datac());

#elif defined(ENABLE_DX9)
   // sRGB decoding is a sampler state of the effects on DX9, so 8 bit levels are uploaded as they are (A8R8G8B8: B, G, R, A in memory)
   const colorFormat texFormat = format == BaseTexture::RGBA_FP32 ? colorFormat::RGBA32F : format == BaseTexture::RGBA_FP16 ? colorFormat::RGBA16F : colorFormat::RGBA8;
   const UINT levels = static_cast<UINT>(mips.size());
   IDirect3DTexture9* sysTex;
   HRESULT hr = m_rd->GetCoreDevice()->CreateTexture(m_width, m_height, levels, 0, (D3DFORMAT)texFormat, (D3DPOOL)memoryPool::SYSTEM, &sysTex, nullptr);
   if (FAILED(hr))
      ReportError("Fatal Error: unable to create texture!"s, hr, __FILE__, __LINE__);
   for (UINT i = 0; i < levels; ++i)
   {
      const BaseTexture& mip = *mips[i];
      D3DLOCKED_RECT locked;
      CHECKD3D(sysTex->LockRect(i, &locked, nullptr, 0));
      for (unsigned int y = 0; y < mip.height(); ++y)
      {
         uint8_t* const dst = static_cast<uint8_t*>(locked.pBits) + static_cast<size_t>(y) * locked.Pitch;
         const uint8_t* const src = static_cast<const uint8_t*>(mip.datac()) + static_cast<size_t>(y) * mip.pitch();
         if (texFormat == colorFormat::RGBA8)
            copy_bgra_rgba<false>(reinterpret_cast<unsigned int*>(dst), reinterpret_cast<const unsigned int*>(src), mip.width());
         else
            memcpy(dst, src, mip.pitch());
      }
      CHECKD3D(sysTex->UnlockRect(i));
   }
   hr = m_rd->GetCoreDevice()->CreateTexture(m_width, m_height, levels, 0, (D3DFORMAT)texFormat, (D3DPOOL)memoryPool::DEFAULT, &m_texture, nullptr);
   if (FAILED(hr))
      ReportError("Fatal Error: out of VRAM!"s, hr, __FILE__, __LINE__);
   hr = m_rd->GetCoreDevice()->UpdateTexture(sysTex, m_texture);
   if (FAILED(hr))
      ReportError("Fatal Error: uploading texture failed!"s, hr, __FILE__, __LINE__);
   SAFE_RELEASE(sysTex);
#endif
}

#if defined(ENABLE_BGFX)
Sampler::Sampler(RenderDevice* rd, string name, SurfaceType type, bgfx::TextureHandle bgfxTexture, bgfx::TextureFormat::Enum bgfxFormat, unsigned int width, unsigned int height, bool ownTexture)
   : m_type(type)
   , m_name(std::move(name))
   , m_rd(rd)
   , m_ownTexture(ownTexture)
   , m_nomipsTexture(bgfxTexture)
   , m_width(width)
   , m_height(height)
   , m_bgfx_format(bgfxFormat)
{
   assert(bgfx::isValid(bgfxTexture));
   bgfx::setName(bgfxTexture, m_name.c_str());
}

#elif defined(ENABLE_OPENGL)
Sampler::Sampler(RenderDevice* rd, string name, SurfaceType type, GLuint glTexture, bool ownTexture)
   : m_type(type)
   , m_name(std::move(name))
   , m_rd(rd)
   , m_ownTexture(ownTexture)
{
   switch (m_type)
   {
   case SurfaceType::RT_DEFAULT: m_texTarget = GL_TEXTURE_2D; break;
   case SurfaceType::RT_STEREO: m_texTarget = GL_TEXTURE_2D_ARRAY; break;
   case SurfaceType::RT_CUBEMAP: m_texTarget = GL_TEXTURE_CUBE_MAP; break;
   default: assert(false);
   }
#ifndef __OPENGLES__
   glGetTexLevelParameteriv(m_texTarget, 0, GL_TEXTURE_WIDTH, (GLint*)&m_width);
   glGetTexLevelParameteriv(m_texTarget, 0, GL_TEXTURE_HEIGHT, (GLint*)&m_height);
#else
   m_width = 0;
   m_height = 0;
#endif
   int internal_format;
#ifndef __OPENGLES__
   glGetTexLevelParameteriv(m_texTarget, 0, GL_TEXTURE_INTERNAL_FORMAT, &internal_format);
#else
   internal_format = SRGBA;
#endif
   m_texture = glTexture;
#ifndef __OPENGLES__
   if (GLAD_GL_VERSION_4_3)
      glObjectLabel(GL_TEXTURE, m_texture, (GLsizei)m_name.length(), m_name.c_str());
#endif
}

#elif defined(ENABLE_DX9)
Sampler::Sampler(RenderDevice* rd, string name, IDirect3DTexture9* dx9Texture, bool ownTexture)
   : m_name(std::move(name))
   , m_type(SurfaceType::RT_DEFAULT)
   , m_ownTexture(ownTexture)
   , m_rd(rd)
{
   D3DSURFACE_DESC desc;
   dx9Texture->GetLevelDesc(0, &desc);
   m_width = desc.Width;
   m_height = desc.Height;
   m_texture = dx9Texture;
}
#endif

#if defined(ENABLE_BGFX)
// BGFX does not expose the release function in its API so we access it directly somewhat hackily
// The cleaner way would be to declare our own memory allocator and use it to release unused texture update (AllocatorStub in bgfx.cpp)
namespace bgfx { extern void release(const bgfx::Memory* _mem); }
#endif

Sampler::~Sampler()
{
   #if defined(ENABLE_BGFX)
   if (m_textureUpdate)
      bgfx::release(m_textureUpdate);
   if (m_ownTexture)
   {
      DestroyMipResources();
      if (bgfx::isValid(m_nomipsTexture))
         bgfx::destroy(m_nomipsTexture);
      if (bgfx::isValid(m_mipsTexture))
         bgfx::destroy(m_mipsTexture);
   }

   #elif defined(ENABLE_OPENGL)
   if (m_ownTexture)
      glDeleteTextures(1, &m_texture);

   #elif defined(ENABLE_DX9)
   if (m_ownTexture)
      SAFE_RELEASE(m_texture);
   #endif
}

#if defined(ENABLE_BGFX)

#include "shaders/bgfx_mipmap.h"

void Sampler::ReleaseCoreTexture()
{
   assert(!m_ownTexture);
   m_nomipsTexture = BGFX_INVALID_HANDLE;
   m_mipsTexture = BGFX_INVALID_HANDLE;
}

void Sampler::DestroyMipResources()
{
   if (bgfx::isValid(m_mipFramebuffer))
      bgfx::destroy(m_mipFramebuffer);
   m_mipFramebuffer = BGFX_INVALID_HANDLE;
   if (bgfx::isValid(m_mipComputeTexture))
      bgfx::destroy(m_mipComputeTexture);
   m_mipComputeTexture = BGFX_INVALID_HANDLE;
}

void Sampler::ReleaseStaleMipResources()
{
   constexpr uint32_t minVideoUpdateRate = 20;
   constexpr uint32_t maxDisplayRefreshRate = 144;
   constexpr uint32_t keepFrames = (maxDisplayRefreshRate + minVideoUpdateRate - 1) / minVideoUpdateRate;
   if ((bgfx::isValid(m_mipComputeTexture) || bgfx::isValid(m_mipFramebuffer)) && m_rd->GetFrameIndex() - m_mipResourcesFrame > keepFrames)
      DestroyMipResources();
}

bgfx::TextureHandle Sampler::GetCoreTexture(bool withMipmaps)
{
   // If this is an external render target texture, just return it (no update or mipmap generation allowed)
   if (!m_ownTexture)
      return m_nomipsTexture;

   ReleaseStaleMipResources();

   if (m_usePrecompressed)
   {
      const std::lock_guard lock(m_textureUpdateMutex);
      const uint64_t flags = m_isTextureUpdateLinear ? BGFX_TEXTURE_NONE : BGFX_TEXTURE_SRGB;
      if (m_compressedUploadPending)
      {
         DestroyMipResources();
         if (bgfx::isValid(m_mipsTexture))
            bgfx::destroy(m_mipsTexture);
         if (bgfx::isValid(m_nomipsTexture))
            bgfx::destroy(m_nomipsTexture);
         m_nomipsTexture = BGFX_INVALID_HANDLE;
         const bgfx::Memory* mem = bgfx::makeRef(m_compressed->data.data(), static_cast<uint32_t>(m_compressed->data.size()),
            [](void*, void* userData) { delete static_cast<std::shared_ptr<const CompressedTexture>*>(userData); }, new std::shared_ptr<const CompressedTexture>(m_compressed));
         m_mipsTexture = bgfx::createTexture2D(m_width, m_height, m_compressed->numMips > 1, 1, m_bgfx_format, flags, mem);
         bgfx::setName(m_mipsTexture, m_name.c_str());
         m_compressed = nullptr;
         m_compressedUploadPending = false;
      }
      if (withMipmaps)
         return m_mipsTexture;
      if (!bgfx::isValid(m_nomipsTexture))
      {
         m_nomipsTexture = bgfx::createTexture2D(m_width, m_height, false, 1, m_bgfx_format, flags | BGFX_TEXTURE_BLIT_DST);
         bgfx::setName(m_nomipsTexture, (m_name + ".NoMipMap").c_str());
         bgfx::TextureRegion src;
         src.init(m_mipsTexture);
         bgfx::TextureRegion dst;
         dst.init(m_nomipsTexture);
         bgfx::blit(m_rd->m_activeViewId, dst, src);
      }
      return m_nomipsTexture;
   }

   // Flag to keep a variant without mipmaps (discarded otherwise when a texture is both used with and without mipmap sampling)
   m_useNoMip |= !withMipmaps;

   // Handle texture initial creation as well as later updates on BGFX API thread
   if (m_textureUpdate)
   {
      const std::lock_guard lock(m_textureUpdateMutex);
      bgfx::TextureHandle updatedTexture = m_nomipsTexture;
      if (!bgfx::isValid(updatedTexture) && bgfx::isValid(m_mipsTexture))
         updatedTexture = m_mipsTexture;
      if (!bgfx::isValid(updatedTexture))
      {
         m_nomipsTexture = bgfx::createTexture2D(m_width, m_height, false, 1, m_bgfx_format, m_isTextureUpdateLinear ? BGFX_TEXTURE_NONE : BGFX_TEXTURE_SRGB);
         bgfx::setName(m_nomipsTexture, (m_name + ".NoMipMap").c_str());
         updatedTexture = m_nomipsTexture;
      }
      bgfx::updateTexture2D(updatedTexture, 0, 0, 0, 0, m_width, m_height, m_textureUpdate);
      m_textureUpdate = nullptr;
      m_pendingMipMapGen = true;
   }

   if (withMipmaps && m_pendingMipMapGen)
   {
      // BGFX does not implement mipmap generation for sRGB textures on Direct3D12 nor WebGPU (sRGB formats can
      // not be bound as compute storage views on these backends, and BGFX's mipgen does not re-encode its output),
      // and its WebGPU mipgen only supports 8 bit formats, leaving float textures without mipmaps. In both cases
      // a custom compute implementation is used (with an explicit sRGB round trip for sRGB formats).
      // It only needs image write support: its source is declared IMAGE2D_RO, which is a plain texture load in
      // HLSL and WGSL. IMAGE_READ means typed UAV loads on D3D12 and read-write storage on WebGPU (optional
      // 'texture-formats-tier2' feature for these formats), so requiring it would disable this path for no reason
      const bgfx::RendererType::Enum renderer = bgfx::getRendererType();
      const bool hasAutoMipGen = 0 != (bgfx::getCaps()->formats[m_bgfx_format] & BGFX_CAPS_FORMAT_TEXTURE_MIP_AUTOGEN);
      const bool useCustomMipGen = (renderer == bgfx::RendererType::Enum::Direct3D12 || renderer == bgfx::RendererType::Enum::WebGPU) && (!m_isTextureUpdateLinear || !hasAutoMipGen)
         && (m_bgfx_format == bgfx::TextureFormat::Enum::RGBA8 || m_bgfx_format == bgfx::TextureFormat::Enum::RGBA16F || m_bgfx_format == bgfx::TextureFormat::Enum::RGBA32F)
         && 0 != (bgfx::getCaps()->formats[m_bgfx_format] & BGFX_CAPS_FORMAT_TEXTURE_IMAGE_WRITE);

      // Hardware or BGFX internal implementation support ?
      if (!hasAutoMipGen && !useCustomMipGen)
      {
         m_pendingMipMapGen = false; // Mipmaps will never be generated for this format, so don't keep the request pending
         return bgfx::isValid(m_nomipsTexture) ? m_nomipsTexture : m_mipsTexture;
      }

      // Defer mipmap generation if we are approaching BGFX limits or it is not supported
      if (m_rd->m_activeViewId < 2 // Check that we have enough views available to perform the resolution mipmapping
         || m_rd->m_activeViewId >= static_cast<int>(bgfx::getCaps()->limits.maxFrameBuffers) - 16 // We approximate the number of framebuffer used by the view index
         || m_rd->m_activeViewId >= static_cast<int>(bgfx::getCaps()->limits.maxViews) - 32)
         // TODO without a no-mip variant, the update went to mip 0 of m_mipsTexture, whose lower mips stay stale until the generation runs
         // (possibly several frames near the view limits): recreate the no-mip variant from mip 0 (as at the end of this function) and return it
         return bgfx::isValid(m_nomipsTexture) ? m_nomipsTexture : m_mipsTexture;

      const bool keepMipResources = m_dynamic;
      if (useCustomMipGen)
      {
         // Select the cs_mipmap shader variant matching the texture format
         const int variant = !m_isTextureUpdateLinear ? 0 : m_bgfx_format == bgfx::TextureFormat::Enum::RGBA16F ? 2 : m_bgfx_format == bgfx::TextureFormat::Enum::RGBA32F ? 3 : 1;
         if (!bgfx::isValid(m_rd->m_mipmapPrograms[variant]))
         {
            static const bgfx::EmbeddedShader shaders[] = { BGFX_EMBEDDED_SHADER(cs_mipmap_srgba8), BGFX_EMBEDDED_SHADER(cs_mipmap_rgba8), BGFX_EMBEDDED_SHADER(cs_mipmap_rgba16f),
               BGFX_EMBEDDED_SHADER(cs_mipmap_rgba32f), BGFX_EMBEDDED_SHADER_END() };
            static const char* const names[] = { "cs_mipmap_srgba8", "cs_mipmap_rgba8", "cs_mipmap_rgba16f", "cs_mipmap_rgba32f" };
            m_rd->m_mipmapPrograms[variant] = bgfx::createProgram(bgfx::createEmbeddedShader(shaders, renderer, names[variant]), true);
         }
         const bgfx::ProgramHandle program = m_rd->m_mipmapPrograms[variant];

         if (!bgfx::isValid(m_mipsTexture))
         {
            m_mipsTexture = bgfx::createTexture2D(m_width, m_height, true, 1, m_bgfx_format, (m_isTextureUpdateLinear ? BGFX_TEXTURE_NONE : BGFX_TEXTURE_SRGB) | BGFX_TEXTURE_BLIT_DST);
            bgfx::setName(m_mipsTexture, m_name.c_str());
         }

         // Generate mipmap
         const int numMipLevels = static_cast<int>(floor(log2(max(m_width, m_height)))) + 1;
         bgfx::TextureHandle csTexture;
         if (keepMipResources)
         {
            if (!bgfx::isValid(m_mipComputeTexture))
            {
               m_mipComputeTexture = bgfx::createTexture2D(m_width, m_height, true, 1, m_bgfx_format, BGFX_TEXTURE_COMPUTE_WRITE | BGFX_TEXTURE_BLIT_DST);
               bgfx::setName(m_mipComputeTexture, (m_name + ".RGB").c_str());
            }
            csTexture = m_mipComputeTexture;
            m_mipResourcesFrame = m_rd->GetFrameIndex();
         }
         else
         {
            csTexture = bgfx::createTexture2D(m_width, m_height, true, 1, m_bgfx_format, BGFX_TEXTURE_COMPUTE_WRITE | BGFX_TEXTURE_BLIT_DST);
            bgfx::setName(csTexture, (m_name + ".RGB").c_str());
         }
         {
            bgfx::TextureRegion src;
            src.init(bgfx::isValid(m_nomipsTexture) ? m_nomipsTexture : m_mipsTexture);
            bgfx::TextureRegion dst;
            dst.init(csTexture);
            bgfx::blit(m_rd->m_activeViewId, dst, src);
         }
         for (uint8_t mip = 1; mip < numMipLevels; ++mip)
         {
            bgfx::setImage(0, csTexture, mip - 1, bgfx::Access::Read, m_bgfx_format);
            bgfx::setImage(1, csTexture, mip, bgfx::Access::Write, m_bgfx_format);
            bgfx::dispatch(m_rd->m_activeViewId, program, (std::max(1u, m_width >> mip) + 7) / 8, (std::max(1u, m_height >> mip) + 7) / 8);
         }

         // Blit to the final texture (require a new view as BGFX order is blit -> compute -> draw)
         m_rd->NextView();
         for (uint8_t mip = 0; mip < numMipLevels; ++mip)
         {
            {
               bgfx::TextureRegion src;
               src.init(csTexture);
               src.mip = mip;
               bgfx::TextureRegion dst;
               dst.init(m_mipsTexture);
               dst.mip = mip;
               bgfx::blit(m_rd->m_activeViewId, dst, src);
            }
         }

         // Get back to the rendering view
         RenderTarget* activeRT = RenderTarget::GetCurrentRenderTarget();
         RenderTarget::OnFrameFlushed();
         if (activeRT)
            activeRT->Activate();

         if (!keepMipResources)
            bgfx::destroy(csTexture);
      }
      else
      {
         // Create the mipmapped texture and blit first mip level
         if (!bgfx::isValid(m_mipsTexture))
         {
            m_mipsTexture = bgfx::createTexture2D(m_width, m_height, true, 1, m_bgfx_format, (m_isTextureUpdateLinear ? BGFX_TEXTURE_NONE : BGFX_TEXTURE_SRGB) | BGFX_TEXTURE_RT | BGFX_TEXTURE_BLIT_DST);
            bgfx::setName(m_mipsTexture, m_name.c_str());
         }
         if (bgfx::isValid(m_nomipsTexture))
         {
            bgfx::TextureRegion src;
            src.init(m_nomipsTexture);
            bgfx::TextureRegion dst;
            dst.init(m_mipsTexture);
            bgfx::blit(m_rd->m_activeViewId, dst, src);
         }

         // Create a frame buffer with the mipmap texture and force its resolution, in turns causing mipmap generation
         m_rd->NextView();
         bgfx::FrameBufferHandle mipsFramebuffer;
         if (keepMipResources)
         {
            if (!bgfx::isValid(m_mipFramebuffer))
               m_mipFramebuffer = bgfx::createFrameBuffer(1, &m_mipsTexture);
            mipsFramebuffer = m_mipFramebuffer;
            m_mipResourcesFrame = m_rd->GetFrameIndex();
         }
         else
            mipsFramebuffer = bgfx::createFrameBuffer(1, &m_mipsTexture);
         bgfx::setViewFrameBuffer(m_rd->m_activeViewId, mipsFramebuffer);

         // Get back to the rendering view
         RenderTarget* activeRT = RenderTarget::GetCurrentRenderTarget();
         RenderTarget::OnFrameFlushed();
         if (activeRT)
            activeRT->Activate();

         // Mipmaps have been generated, we can release the framebuffer and base version of the texture (on a view processed after the one actually generating the mipmaps, to ensure correct command execution order)
         if (!keepMipResources)
            bgfx::destroy(mipsFramebuffer);
      }

      m_pendingMipMapGen = false;
      if (!m_useNoMip && bgfx::isValid(m_nomipsTexture))
      {
         bgfx::destroy(m_nomipsTexture);
         m_nomipsTexture = BGFX_INVALID_HANDLE;
      }
      assert(m_rd->m_activeViewId >= 1);
   }

   if (withMipmaps && !m_pendingMipMapGen && bgfx::isValid(m_mipsTexture))
      return m_mipsTexture;

   if (bgfx::isValid(m_nomipsTexture))
      return m_nomipsTexture;

   // The no mip variant may have been discarded, so recreate it (simple blit)
   m_nomipsTexture
      = bgfx::createTexture2D(m_width, m_height, false, 1, m_bgfx_format, (m_isTextureUpdateLinear ? BGFX_TEXTURE_NONE : BGFX_TEXTURE_SRGB) | BGFX_TEXTURE_RT | BGFX_TEXTURE_BLIT_DST);
   bgfx::setName(m_nomipsTexture, (m_name + ".NoMipMap").c_str());
   {
      bgfx::TextureRegion src;
      src.init(m_mipsTexture);
      bgfx::TextureRegion dst;
      dst.init(m_nomipsTexture);
      bgfx::blit(m_rd->m_activeViewId, dst, src);
   }
   return m_nomipsTexture;
}
#endif

void Sampler::Unbind()
{
#ifdef ENABLE_OPENGL
   for (auto binding : m_bindings)
   {
      binding->sampler = nullptr;
      glActiveTexture(GL_TEXTURE0 + binding->unit);
      glBindTexture(m_texTarget, 0);
   }
   m_bindings.clear();
#endif
}

void Sampler::UpdateTexture(std::shared_ptr<const BaseTexture> surf, const bool force_linear_rgb)
{
   m_dynamic = true;
   UploadTexture(surf, force_linear_rgb);
}

void Sampler::UploadTexture(std::shared_ptr<const BaseTexture> surf, const bool force_linear_rgb)
{
   assert(m_ownTexture);
   assert(surf != nullptr); // Same invariant as the constructor: callers can substitute the fallback texture
   // The native texture was allocated with m_width/m_height and all backends re-upload
   // inside that allocation (BGFX update region, glTexSubImage2D, DX9 UpdateTexture), so
   // a differently sized bitmap would corrupt it: reject the update, keeping previous content
   if (surf->width() != m_width || surf->height() != m_height)
   {
      assert(false);
      PLOGE << "Texture '" << m_name << "' update has a different size (" << surf->width() << 'x' << surf->height() << " vs " << m_width << 'x' << m_height << "), keeping previous content";
      return;
   }
   m_rd->m_curTextureUpdates++;

#if defined(ENABLE_BGFX)
   const std::lock_guard lock(m_textureUpdateMutex);
   if (m_textureUpdate)
   {
      bgfx::release(m_textureUpdate);
      m_textureUpdate = nullptr;
   }

   // Instead of copying the data, we hold a strong reference on them until they are uploaded to the GPU (that's the reason we want a shared_ptr)
   struct SurfRef
   {
      Sampler* me;
      std::shared_ptr<const BaseTexture> surf;
   };
   auto ref = new SurfRef();
   ref->me = this;
   ref->surf = surf;
   auto releaseFn = [](void* _ptr, void* _userData)
   {
      SurfRef* ref = static_cast<SurfRef*>(_userData);
      delete ref;
   };

   m_isTextureUpdateLinear = BaseTexture::IsLinearFormat(surf->m_format) || force_linear_rgb;
   if (m_usePrecompressed)
   {
      std::shared_ptr<const CompressedTexture> compressed = surf->m_compressed;
      if (compressed == nullptr || compressed->format != m_bgfx_format || compressed->width != m_width || compressed->height != m_height)
         compressed = TextureCompressor::Compress(*surf, m_bgfx_format);
      if (compressed != nullptr)
      {
         delete ref;
         m_compressed = compressed;
         m_compressedUploadPending = true;
         return;
      }
      if (surf->datac() == nullptr)
      {
         // Compressed-only texture we can neither reuse nor recompress: nothing uploadable, keep previous content
         delete ref;
         PLOGE << "Failed to update compressed texture '" << m_name << '\'';
         return;
      }
      // Compression is unsupported for this texture: permanently fall back to plain uncompressed uploads
      PLOGW << "Texture '" << m_name << "' cannot be compressed, falling back to uncompressed upload";
      m_usePrecompressed = false;
      m_compressed = nullptr;
      m_compressedUploadPending = false;
      m_bgfx_format = UncompressedBgfxFormat(surf->m_format);
      // Previous GPU textures were created with the compressed format, they must be recreated
      DestroyMipResources();
      if (bgfx::isValid(m_mipsTexture))
         bgfx::destroy(m_mipsTexture);
      m_mipsTexture = BGFX_INVALID_HANDLE;
      if (bgfx::isValid(m_nomipsTexture))
         bgfx::destroy(m_nomipsTexture);
      m_nomipsTexture = BGFX_INVALID_HANDLE;
   }
   switch (surf->m_format)
   {
   case BaseTexture::BW: assert(m_bgfx_format == bgfx::TextureFormat::Enum::R8); break;
   case BaseTexture::BW_FP32: assert(m_bgfx_format == bgfx::TextureFormat::Enum::R32F); break;
   case BaseTexture::RGB: assert(m_bgfx_format == bgfx::TextureFormat::Enum::RGB8); break;
   case BaseTexture::RGBA: assert(m_bgfx_format == bgfx::TextureFormat::Enum::RGBA8); break;
   case BaseTexture::SRGB:
      if (m_bgfx_format == bgfx::TextureFormat::Enum::RGBA8)
         ref->surf = surf->Convert(BaseTexture::SRGBA);
      else
         assert(m_bgfx_format == bgfx::TextureFormat::Enum::RGB8);
      break;
   case BaseTexture::SRGBA: assert(m_bgfx_format == bgfx::TextureFormat::Enum::RGBA8); break;
   case BaseTexture::SRGB565:
      if (m_bgfx_format == bgfx::TextureFormat::Enum::RGBA8)
         ref->surf = surf->Convert(BaseTexture::SRGBA);
      else
         assert(m_bgfx_format == bgfx::TextureFormat::Enum::R5G6B5);
      break;
   case BaseTexture::RGB_FP16:
      assert(m_bgfx_format == bgfx::TextureFormat::Enum::RGBA16F);
      ref->surf = surf->Convert(BaseTexture::RGBA_FP16);
      break;
   case BaseTexture::RGBA_FP16: assert(m_bgfx_format == bgfx::TextureFormat::Enum::RGBA16F); break;
   case BaseTexture::RGB_FP32:
      assert(m_bgfx_format == bgfx::TextureFormat::Enum::RGBA32F);
      ref->surf = surf->Convert(BaseTexture::RGBA_FP32);
      break;
   case BaseTexture::RGBA_FP32: assert(m_bgfx_format == bgfx::TextureFormat::Enum::RGBA32F); break;
   case BaseTexture::SBGRA:
      if (m_bgfx_format == bgfx::TextureFormat::Enum::RGBA8)
         ref->surf = surf->Convert(BaseTexture::SRGBA);
      else
         assert(m_bgfx_format == bgfx::TextureFormat::Enum::BGRA8);
      break;
   default: assert(false); break;
   }

   assert(bgfx::isTextureValid(1, false, 1, m_bgfx_format, m_isTextureUpdateLinear ? BGFX_TEXTURE_NONE : BGFX_TEXTURE_SRGB));
   assert(bgfx::isTextureValid(1, false, 1, m_bgfx_format, (m_isTextureUpdateLinear ? BGFX_TEXTURE_NONE : BGFX_TEXTURE_SRGB) | BGFX_TEXTURE_RT | BGFX_TEXTURE_BLIT_DST));

   m_textureUpdate = bgfx::makeRef(ref->surf->datac(), ref->surf->height() * ref->surf->pitch(), releaseFn, ref);

#elif defined(ENABLE_OPENGL)
   // Widened to 8 bits per channel for the reason given in the constructor (GL cannot decode a 5.6.5 texture as sRGB)
   if (surf->m_format == BaseTexture::SRGB565)
      surf = surf->Convert(BaseTexture::SRGBA);
   colorFormat format;
   if (surf->m_format == BaseTexture::RGB)
      format = colorFormat::RGB;
   else if (surf->m_format == BaseTexture::RGBA)
      format = colorFormat::RGBA;
   else if (surf->m_format == BaseTexture::SRGB)
      format = colorFormat::SRGB;
   else if (surf->m_format == BaseTexture::SRGBA || surf->m_format == BaseTexture::SBGRA) // SBGRA: R and B swizzled back by the texture (see CreateTexture)
      format = colorFormat::SRGBA;
   else if (surf->m_format == BaseTexture::RGB_FP16)
      format = colorFormat::RGB16F;
   else if (surf->m_format == BaseTexture::RGBA_FP16)
      format = colorFormat::RGBA16F;
   else if (surf->m_format == BaseTexture::RGB_FP32)
      format = colorFormat::RGB32F;
   else if (surf->m_format == BaseTexture::BW_FP32)
      format = colorFormat::RED32F;
   else if (surf->m_format == BaseTexture::BW)
      format = colorFormat::GREY8;
   else
      assert(false); // Unsupported image format
   if (force_linear_rgb)
   {
      if (format == colorFormat::SRGB)
         format = colorFormat::RGB;
      else if (format == colorFormat::SRGBA)
         format = colorFormat::RGBA;
   }
   const GLuint col_type = ((format == RGBA32F) || (format == RGB32F)) ? GL_FLOAT : ((format == RGB16F) || (format == RGBA16F)) ? GL_HALF_FLOAT : (format == RGB5) ? GL_UNSIGNED_SHORT_5_6_5 : GL_UNSIGNED_BYTE;
   const GLuint col_format = ((format == GREY8) || (format == RED16F))                                                                                                      ? GL_RED
      : ((format == GREY_ALPHA) || (format == RG16F))                                                                                                                       ? GL_RG
      : ((format == RGB) || (format == RGB8) || (format == SRGB) || (format == SRGB8) || (format == RGB5) || (format == RGB10) || (format == RGB16F) || (format == RGB32F)) ? GL_RGB
                                                                                                                                                                            : GL_RGBA;
   // Update bind cache
   auto tex_unit = m_rd->m_samplerBindings.back();
   if (tex_unit->sampler != nullptr)
      tex_unit->sampler->m_bindings.erase(tex_unit);
   tex_unit->sampler = nullptr;
   glActiveTexture(GL_TEXTURE0 + tex_unit->unit);

   glBindTexture(m_texTarget, m_texture);
   glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
   glTexSubImage2D(m_texTarget, 0, 0, 0, surf->width(), surf->height(), col_format, col_type, surf->datac());
   glGenerateMipmap(m_texTarget);
   glBindTexture(m_texTarget, 0);

#elif defined(ENABLE_DX9)
   colorFormat texformat;
   IDirect3DTexture9* sysTex = CreateSystemTexture(surf, force_linear_rgb, texformat);
   CHECKD3D(m_rd->GetCoreDevice()->UpdateTexture(sysTex, m_texture));
   SAFE_RELEASE(sysTex);

#endif
}

#if defined(ENABLE_BGFX)

#elif defined(ENABLE_OPENGL)
GLuint Sampler::CreateTexture(const std::shared_ptr<const BaseTexture>& surf, unsigned int Levels, colorFormat Format, int stereo)
{
   const unsigned int Width = surf->width();
   const unsigned int Height = surf->height();

   const GLuint col_type = ((Format == RGBA32F) || (Format == RGB32F)) ? GL_FLOAT : ((Format == RGB16F) || (Format == RGBA16F)) ? GL_HALF_FLOAT : GL_UNSIGNED_BYTE;
   const GLuint col_format = ((Format == GREY8) || (Format == RED16F))                                                                                                      ? GL_RED
      : ((Format == GREY_ALPHA) || (Format == RG16F))                                                                                                                       ? GL_RG
      : ((Format == RGB) || (Format == RGB8) || (Format == SRGB) || (Format == SRGB8) || (Format == RGB5) || (Format == RGB10) || (Format == RGB16F) || (Format == RGB32F)) ? GL_RGB
                                                                                                                                                                            : GL_RGBA;
   const bool col_is_linear = (Format == GREY8) || (Format == RED16F) || (Format == GREY_ALPHA) || (Format == RG16F) || (Format == RGB5) || (Format == RGB) || (Format == RGB8)
      || (Format == RGB10) || (Format == RGB16F) || (Format == RGB32F) || (Format == RGBA16F) || (Format == RGBA32F) || (Format == RGBA) || (Format == RGBA8) || (Format == RGBA10)
      || (Format == DXT5) || (Format == BC6U) || (Format == BC6S) || (Format == BC7);

   // Update bind cache
   auto tex_unit = m_rd->m_samplerBindings.back();
   if (tex_unit->sampler != nullptr)
      tex_unit->sampler->m_bindings.erase(tex_unit);
   tex_unit->sampler = nullptr;
   glActiveTexture(GL_TEXTURE0 + tex_unit->unit);

   GLuint texture;
   glGenTextures(1, &texture);
   glBindTexture(m_texTarget, texture);

   if (Format == GREY8)
   { //Hack so that GL_RED behaves as GL_GREY
      glTexParameteri(m_texTarget, GL_TEXTURE_SWIZZLE_R, GL_RED);
      glTexParameteri(m_texTarget, GL_TEXTURE_SWIZZLE_G, GL_RED);
      glTexParameteri(m_texTarget, GL_TEXTURE_SWIZZLE_B, GL_RED);
      glTexParameteri(m_texTarget, GL_TEXTURE_SWIZZLE_A, GL_ALPHA);
      Format = RGB8;
   }
   else if (Format == GREY_ALPHA)
   { //Hack so that GL_RG behaves as GL_GREY_ALPHA
      glTexParameteri(m_texTarget, GL_TEXTURE_SWIZZLE_R, GL_RED);
      glTexParameteri(m_texTarget, GL_TEXTURE_SWIZZLE_G, GL_RED);
      glTexParameteri(m_texTarget, GL_TEXTURE_SWIZZLE_B, GL_RED);
      glTexParameteri(m_texTarget, GL_TEXTURE_SWIZZLE_A, GL_GREEN);
      Format = RGB8;
   }
   else if (surf->m_format == BaseTexture::SBGRA)
   { // b,g,r,a bytes uploaded as GL_RGBA: the swizzle swaps R and B back, so neither GL nor GL ES needs a BGRA upload format
      glTexParameteri(m_texTarget, GL_TEXTURE_SWIZZLE_R, GL_BLUE);
      glTexParameteri(m_texTarget, GL_TEXTURE_SWIZZLE_G, GL_GREEN);
      glTexParameteri(m_texTarget, GL_TEXTURE_SWIZZLE_B, GL_RED);
      glTexParameteri(m_texTarget, GL_TEXTURE_SWIZZLE_A, GL_ALPHA);
   }
   else
   { //Default
      glTexParameteri(m_texTarget, GL_TEXTURE_SWIZZLE_R, GL_RED);
      glTexParameteri(m_texTarget, GL_TEXTURE_SWIZZLE_G, GL_GREEN);
      glTexParameteri(m_texTarget, GL_TEXTURE_SWIZZLE_B, GL_BLUE);
      glTexParameteri(m_texTarget, GL_TEXTURE_SWIZZLE_A, GL_ALPHA);
   }

   colorFormat comp_format = Format;
   if (!m_dynamic && m_rd->m_compressTextures && ((Width & 3) == 0) && ((Height & 3) == 0) && (Width > 256) && (Height > 256))
   {
      if (col_type == GL_FLOAT || col_type == GL_HALF_FLOAT)
      {
#ifndef __OPENGLES__
         if (GLAD_GL_ARB_texture_compression_bptc)
            comp_format = colorFormat::BC6S;
#endif
      }
#ifndef __OPENGLES__
      else if (GLAD_GL_ARB_texture_compression_bptc)
         comp_format = col_is_linear ? colorFormat::BC7 : colorFormat::SBC7;
#endif
      else
         comp_format = col_is_linear ? colorFormat::DXT5 : colorFormat::SDXT5;
   }

   const int num_mips = (int)std::log2(float(max(Width, Height))) + 1;
#ifndef __OPENGLES__
   if (m_rd->getGLVersion() >= 403)
#endif
      glTexStorage2D(m_texTarget, num_mips, comp_format, Width, Height);
#ifndef __OPENGLES__
   else
   { // should never be triggered nowadays
      GLsizei w = Width;
      GLsizei h = Height;
      for (int i = 0; i < num_mips; i++)
      {
         glTexImage2D(m_texTarget, i, comp_format, w, h, 0, col_format, col_type, nullptr);
         w = max(1, (w / 2));
         h = max(1, (h / 2));
      }
   }
#else
   PLOGD.printf("col_is_linear=%d, comp_format: %s (0x%04x), col_format=%s (0x%04x), col_type=%s (0x%04x)",
          col_is_linear, 
          gl_to_string(comp_format), comp_format,
          gl_to_string(col_format), col_format,
          gl_to_string(col_type), col_type);
#endif

#ifndef __OPENGLES__
   if (GLAD_GL_VERSION_4_3)
      glObjectLabel(GL_TEXTURE, texture, (GLsizei)m_name.length(), m_name.c_str());
#endif

   if (surf->datac())
   {
      glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
      // This line causes a false GLIntercept error log on OpenGL >= 403 since the image is initialized through TexStorage and not TexImage (expected by GLIntercept)
      // InterceptImage::SetImageDirtyPost - Flagging an image as dirty when it is not ready/init?
      glTexSubImage2D(m_texTarget, 0, 0, 0, Width, Height, col_format, col_type, surf->datac());
      glGenerateMipmap(m_texTarget); // Generate mip-maps, when using TexStorage will generate same amount as specified in TexStorage, otherwise good idea to limit by GL_TEXTURE_MAX_LEVEL
   }
   return texture;
}

#elif defined(ENABLE_DX9)

IDirect3DTexture9* Sampler::CreateSystemTexture(std::shared_ptr<const BaseTexture> surf, const bool force_linear_rgb, colorFormat& texformat)
{
   const unsigned int texwidth = surf->width();
   const unsigned int texheight = surf->height();
   const BaseTexture::Format basetexformat = surf->m_format;

   switch (basetexformat)
   {
   case BaseTexture::RGB_FP16: texformat = colorFormat::RGBA16F; break;
   case BaseTexture::RGBA_FP16: texformat = colorFormat::RGBA16F; break;
   case BaseTexture::RGB_FP32: texformat = colorFormat::RGBA32F; break;
   case BaseTexture::SRGB565: texformat = colorFormat::RGB5; break;
   case BaseTexture::BW_FP32: texformat = colorFormat::RED32F; break;
   default:
      texformat = colorFormat::RGBA8;
      if (!m_dynamic && m_rd->m_compressTextures && ((texwidth & 3) == 0) && ((texheight & 3) == 0) && (texwidth > 256) && (texheight > 256))
         texformat = colorFormat::DXT5;
   }

   IDirect3DTexture9* sysTex;
   HRESULT hr = m_rd->GetCoreDevice()->CreateTexture(
      texwidth, texheight, (texformat != colorFormat::DXT5 && m_rd->m_autogen_mipmap) ? 1 : 0, 0, (D3DFORMAT)texformat, (D3DPOOL)memoryPool::SYSTEM, &sysTex, nullptr);
   if (FAILED(hr))
   {
      ReportError("Fatal Error: unable to create texture!"s, hr, __FILE__, __LINE__);
   }

   // 8 bit data is written as A8R8G8B8 (B, G, R, A bytes): directly into the texture, or for DXT5 into a staging buffer that D3DX
   // compresses into it (a DXT5 texture can not be written texel per texel)
   const bool isDXT5 = texformat == colorFormat::DXT5;
   const bool is8bit = texformat == colorFormat::RGBA8 || isDXT5;
   vector<uint32_t> staging;
   D3DLOCKED_RECT locked;
   if (isDXT5)
   {
      staging.resize((size_t)texwidth * texheight);
      locked.pBits = staging.data();
      locked.Pitch = (INT)(texwidth * sizeof(uint32_t));
   }
   else
      CHECKD3D(sysTex->LockRect(0, &locked, nullptr, 0));

   // copy data into system memory texture
   if (basetexformat == BaseTexture::RGB_FP32 && texformat == colorFormat::RGBA32F)
   {
      float* const __restrict pdest = (float*)locked.pBits;
      const float* const __restrict psrc = (const float*)(surf->datac());
      for (size_t i = 0; i < (size_t)texwidth * texheight; ++i)
      {
         pdest[i * 4 + 0] = psrc[i * 3 + 0];
         pdest[i * 4 + 1] = psrc[i * 3 + 1];
         pdest[i * 4 + 2] = psrc[i * 3 + 2];
         pdest[i * 4 + 3] = 1.f;
      }
   }
   else if (basetexformat == BaseTexture::RGB_FP16 && texformat == colorFormat::RGBA16F)
   {
      uint16_t* const __restrict pdest = (uint16_t*)locked.pBits;
      const uint16_t* const __restrict psrc = (const uint16_t*)(surf->datac());
      constexpr uint16_t one16 = float2half_noLUT(1.f);
      for (size_t i = 0; i < (size_t)texwidth * texheight; ++i)
      {
         pdest[i * 4 + 0] = psrc[i * 3 + 0];
         pdest[i * 4 + 1] = psrc[i * 3 + 1];
         pdest[i * 4 + 2] = psrc[i * 3 + 2];
         pdest[i * 4 + 3] = one16;
      }
   }
   else if (basetexformat == BaseTexture::RGBA_FP16 && texformat == colorFormat::RGBA16F)
   {
      uint16_t* const __restrict pdest = (uint16_t*)locked.pBits;
      const uint16_t* const __restrict psrc = (const uint16_t*)(surf->datac());
      memcpy(pdest, psrc, (size_t)texwidth * texheight*4*sizeof(uint16_t));
   }
   else if ((basetexformat == BaseTexture::BW) && is8bit)
   {
      uint8_t* const __restrict pdest = (uint8_t*)locked.pBits;
      const uint8_t* const __restrict psrc = (const uint8_t*)surf->datac();
      for (size_t i = 0; i < (size_t)texwidth * texheight; ++i)
      {
         pdest[i * 4 + 0] =
         pdest[i * 4 + 1] =
         pdest[i * 4 + 2] = psrc[i];
         pdest[i * 4 + 3] = 255u;
      }
   }
   else if ((basetexformat == BaseTexture::RGB || basetexformat == BaseTexture::SRGB) && is8bit)
   {
      copy_rgb_rgba<true>((unsigned int*)locked.pBits, (const uint8_t*)surf->datac(), (size_t)texwidth * texheight);
   }
   else if ((basetexformat == BaseTexture::RGBA || basetexformat == BaseTexture::SRGBA) && is8bit)
   {
      copy_bgra_rgba<false>((unsigned int*)locked.pBits, (const unsigned int*)(surf->datac()), (size_t)texwidth * texheight);
   }
   else if (basetexformat == BaseTexture::SBGRA && is8bit)
   {
      memcpy(locked.pBits, surf->datac(), (size_t)texwidth * texheight * 4); // A8R8G8B8 is b,g,r,a in memory
   }
   else if (basetexformat == BaseTexture::SRGB565 && texformat == colorFormat::RGB5)
   {
      uint16_t* const __restrict pdest = (uint16_t*)locked.pBits;
      const uint16_t* const __restrict psrc = (const uint16_t*)(surf->datac());
      memcpy(pdest, psrc, (size_t)texwidth * texheight * 2);
   }
   else if (basetexformat == BaseTexture::BW_FP32 && texformat == colorFormat::RED32F)
   {
      float* const __restrict pdest = (float*)locked.pBits;
      const float* const __restrict psrc = (const float*)(surf->datac());
      memcpy(pdest, psrc, (size_t)texwidth * texheight * 4);
   }
   else
      assert(false); // Unsupported image format

   if (isDXT5)
   {
      // Compress the staging data into the top level (the lower ones are filtered from it below)
      IDirect3DSurface9* sysSurf;
      CHECKD3D(sysTex->GetSurfaceLevel(0, &sysSurf));
      const RECT srcRect { 0, 0, (LONG)texwidth, (LONG)texheight };
      CHECKD3D(D3DXLoadSurfaceFromMemory(sysSurf, nullptr, nullptr, staging.data(), (D3DFORMAT)colorFormat::RGBA8, locked.Pitch, nullptr, &srcRect, D3DX_FILTER_NONE, 0));
      SAFE_RELEASE_NO_RCC(sysSurf);
   }
   else
      CHECKD3D(sysTex->UnlockRect(0));

   if (!(texformat != colorFormat::DXT5 && m_rd->m_autogen_mipmap))
      // normal maps or float textures are already in linear space!
      CHECKD3D(D3DXFilterTexture(sysTex, nullptr, D3DX_DEFAULT,
         (texformat == colorFormat::RGBA16F || texformat == colorFormat::RGBA32F || force_linear_rgb) ? D3DX_FILTER_TRIANGLE : (D3DX_FILTER_TRIANGLE | D3DX_FILTER_SRGB)));

   return sysTex;
}
#endif
