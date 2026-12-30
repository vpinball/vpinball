// license:GPLv3+

#pragma once

#include <mutex>
#include <string>
using std::string;
#include "unordered_dense.h"
#include "typedefs3D.h"

class RenderDevice;
class BaseTexture;

enum class SamplerFilter : unsigned int
{
   SF_NONE = 0, // No filtering at all. DX: MIPFILTER = NONE; MAGFILTER = POINT; MINFILTER = POINT; / OpenGL Nearest/Nearest
   SF_BILINEAR = 1, // Bilinar texture filtering (linear min/mag, no mipmapping). DX: MIPFILTER = NONE; MAGFILTER = LINEAR; MINFILTER = LINEAR;
   SF_TRILINEAR = 2, // Trilinar texture filtering (linear min/mag, with mipmapping). DX: MIPFILTER = LINEAR; MAGFILTER = LINEAR; MINFILTER = LINEAR;
   SF_ANISOTROPIC = 3, // Anisotropic texture filtering.
   SF_PIXELATED = 4, // Point magnification (crisp texels), but filtered minification (avoids aliasing when downscaled). DX: MIPFILTER = LINEAR; MAGFILTER = POINT; MINFILTER = ANISOTROPIC;
   SF_UNDEFINED = 5, // Used for undefined default values
};

enum class SamplerAddressMode : unsigned int
{
   SA_REPEAT,
   SA_CLAMP,
   SA_MIRROR,
   SA_UNDEFINED, // Used for undefined default values
};

enum class SurfaceType
{
   RT_DEFAULT, // Default single layer surface
   RT_STEREO, // Texture array with 2 layers
   RT_CUBEMAP // Cubemap texture (6 layers)
};

class Sampler final
{
public:
   // dynamic: content updated again and again (displays, videos), so OpenGL and DX9 do not compress it (the TextureManager sets it on
   // the first content update). BGFX never compresses at upload, only uses table images precompressed by the TextureCompressor
   Sampler(RenderDevice* rd, string name, std::shared_ptr<const BaseTexture> surf, const bool force_linear_rgb, const bool dynamic = false);
   // Texture with an explicit mip chain, uploaded as given (never regenerated): level 0 first, then each level half the size of the
   // previous one (rounded down, at least 1) down to 1x1, all in the same format: RGBA, SRGBA, RGBA_FP16 or RGBA_FP32
   Sampler(RenderDevice* rd, string name, const vector<std::shared_ptr<const BaseTexture>>& mips);
   ~Sampler();

#if defined(ENABLE_BGFX)
   Sampler(RenderDevice* rd, string name, SurfaceType type, bgfx::TextureHandle bgfxTexture, bgfx::TextureFormat::Enum bgfxFormat, unsigned int width, unsigned int height, bool ownTexture);
   bgfx::TextureHandle GetCoreTexture(bool withMipmaps);
   void ReleaseCoreTexture();
   // The wrapped texture was destroyed by its owner (e.g. a released render target): keep the handle in sync so
   // binding the sampler falls back to the null texture instead of a stale handle
   void Invalidate() { m_nomipsTexture = m_mipsTexture = BGFX_INVALID_HANDLE; }
   bool IsUploadPending() const { return (m_textureUpdate != nullptr) || m_pendingMipMapGen || m_compressedUploadPending; }

#elif defined(ENABLE_OPENGL)
   Sampler(RenderDevice* rd, string name, SurfaceType type, GLuint glTexture, bool ownTexture);
   GLuint GetCoreTexture() const { return m_texture; }
   GLenum GetCoreTarget() const { return m_texTarget; }
   // The wrapped texture was deleted by its owner (a released render target): stale references (shader state, recorded commands) bind no texture
   void Invalidate() { assert(!m_ownTexture); m_texture = 0; }

#elif defined(ENABLE_DX9)
   Sampler(RenderDevice* rd, string name, IDirect3DTexture9* dx9Texture, bool ownTexture);
   IDirect3DTexture9* GetCoreTexture() const { return m_texture; }
   // The wrapped texture was released by its owner (a released render target): stale references (shader state, recorded commands, e.g. the
   // render probes of the previous session after an in-place table switch) bind no texture, not the released one (crash in the effect framework)
   void Invalidate() { assert(!m_ownTexture); m_texture = nullptr; }

#endif

   void Unbind();
   void UpdateTexture(std::shared_ptr<const BaseTexture> surf, const bool force_linear_rgb);

   int GetWidth() const { return m_width; }
   int GetHeight() const { return m_height; }
   bool IsSRGB() const { return m_isSRGB; } // Sampling decodes sRGB to linear (on DX9, the effect sampler state decides instead)
   bool IsDynamic() const { return m_dynamic; }

   const SurfaceType m_type;
   const string m_name;

private:
   void UploadTexture(std::shared_ptr<const BaseTexture> surf, const bool force_linear_rgb);
   void ReleaseStaleMipResources();
   void DestroyMipResources();

   const bool m_ownTexture;
   RenderDevice* const m_rd;
   unsigned int m_width;
   unsigned int m_height;
   bool m_isSRGB = false;
   bool m_dynamic = false; // See constructor (OpenGL and DX9: excluded from texture compression)

#if defined(ENABLE_BGFX)
   bgfx::TextureFormat::Enum m_bgfx_format = bgfx::TextureFormat::Enum::Count;
   bgfx::TextureHandle m_nomipsTexture = BGFX_INVALID_HANDLE; // The texture without any mipmaps
   bgfx::TextureHandle m_mipsTexture = BGFX_INVALID_HANDLE;
   bgfx::TextureHandle m_mipComputeTexture = BGFX_INVALID_HANDLE;
   bgfx::FrameBufferHandle m_mipFramebuffer = BGFX_INVALID_HANDLE;
   uint32_t m_mipResourcesFrame = 0;
   bool m_useNoMip = false;
   bool m_pendingMipMapGen = false;
   std::mutex m_textureUpdateMutex;
   bool m_isTextureUpdateLinear;
   const bgfx::Memory* m_textureUpdate = nullptr;
   std::shared_ptr<const struct CompressedTexture> m_compressed;
   bool m_compressedUploadPending = false;
   bool m_usePrecompressed = false;
#elif defined(ENABLE_OPENGL)
   GLenum m_texTarget = 0;
   GLuint m_texture = 0;
   GLuint CreateTexture(const std::shared_ptr<const BaseTexture>& surf, unsigned int Levels, colorFormat Format, int stereo);
public:
   struct SamplerBinding
   {
      int unit;
      int use_rank;
      std::shared_ptr<const Sampler> sampler;
      SamplerFilter filter;
      SamplerAddressMode clamp_u;
      SamplerAddressMode clamp_v;
   };
   mutable ankerl::unordered_dense::set<SamplerBinding*> m_bindings;
#elif defined(ENABLE_DX9)
   IDirect3DTexture9* m_texture = nullptr;
   IDirect3DTexture9* CreateSystemTexture(std::shared_ptr<const BaseTexture> surf, const bool force_linear_rgb, colorFormat& texformat);
#endif
};
