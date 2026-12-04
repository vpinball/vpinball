// license:GPLv3+

#pragma once

#include <atomic>
#include <deque>
#include <functional>
#include <mutex>

#include "unordered_dense.h"

#include "Texture.h"
#include "Sampler.h"
#include "typedefs3D.h"

class RenderDevice;
#if defined(ENABLE_BGFX)
class TextureCompressor;
#endif

class TextureManager final
{
public:
   TextureManager(RenderDevice& rd);
   ~TextureManager();

   // Called by the texture destructors. Entries are keyed by a hash unique to each texture object: a destroyed texture's entry is never used
   // again, but would keep its GPU memory and a dangling 'tex' (e.g. the images of a table released by an in-place table switch, or part
   // textures never unloaded). Thread safe: the entries are dropped by the next LoadTexture or GetUsedTextures
   static void OnTextureDestroyed(uint64_t liveHash);

   void AddPlaceHolder(ITexManCacheable* memtex);
   void AddPendingUpload(ITexManCacheable* memtex, std::shared_ptr<const BaseTexture> bitmap = nullptr);
   // Sampler of a texture, created on first use. markUsed is false for uploads not caused by a draw (see GetUsedTextures)
   std::shared_ptr<Sampler> LoadTexture(ITexManCacheable* const memtex, const bool force_linear_rgb, const bool markUsed = true);
   // For the UI's font texture, never evicted nor degraded. ImGui asks for it only when it changes, so it looks unused to the LRU eviction,
   // and it updates it in place, which a downsized or fallback texture rejects (different size): the text would stay scrambled
   std::shared_ptr<Sampler> LoadPinnedTexture(ITexManCacheable* const memtex);
   void SetDirty(ITexManCacheable* memtex);
   void UnloadTexture(ITexManCacheable* memtex);
   void UnloadAll();

   vector<ITexManCacheable*> GetUsedTextures(); // Textures used since the player started (not only uploaded)

   // Max texture dimension of the loaded images (0 for no limit), applied by all loads (see LoadBitmapCC)
   void SetMaxTexDimension(const unsigned int maxTexDimension) { m_maxTexDimension = maxTexDimension; }

#if defined(ENABLE_BGFX)
   // Enables texture compression, backed by the compressor's disk cache. Set before loading any texture (not synchronized)
   void SetCompressor(std::shared_ptr<TextureCompressor> compressor) { m_compressor = std::move(compressor); }
#endif

   // Bitmap to upload for a texture: the single loader, for the texture manager and the table loading. With compression enabled, a table
   // image comes from the disk cache if cached; otherwise the texture is decoded (within the max dimension), then compressed and cached
   // if allowCompression (slow: for the loading threads, see TextureCompressor::LoadOrCompress). Thread safe (does not use the map)
   std::shared_ptr<const BaseTexture> LoadBitmapCC(ITexManCacheable* memtex, bool resizeOnLowMem = false, bool allowCompression = false, const std::function<bool()>& isCompressionDiscarded = nullptr) const;

   // Ends the table loading: logs the compression statistics, and removes the disk cache files of the images not in tableImages
   void EndLoading(const vector<Texture*>& tableImages) const;
   bool IsLinearRGB(ITexManCacheable* memtex) const;

#if defined(ENABLE_BGFX)
   // Called by the render thread after each bgfx::frame: bgfx::getStats may only be called from the API thread, while textures are loaded from the main thread
   void OnFrameStats(const bgfx::Stats* stats);
#endif

   // Notification sink, wired by the owner (Player routes it to LiveUI::PushNotification):
   // (message, lengthMs, reuseId) -> notification id
   std::function<unsigned int(const string&, int, unsigned int)> m_notify;

private:
   // A texture may be uploaded twice, once decoded as sRGB and once kept linear (see LoadTexture's force_linear_rgb).
   // Per variant state is indexed rather than paired up, so that state added later cannot silently apply to one variant only
   enum SamplerVariant : unsigned int { VARIANT_SRGB = 0, VARIANT_LINEAR = 1, VARIANT_COUNT = 2 };
   static constexpr SamplerVariant SamplerVariantOf(const bool force_linear_rgb) { return force_linear_rgb ? VARIANT_LINEAR : VARIANT_SRGB; }

   struct MapEntry
   {
      std::shared_ptr<Sampler> samplers[VARIANT_COUNT];
      bool dirty[VARIANT_COUNT] = { false, false };
      ITexManCacheable* tex = nullptr;
      bool isPlaceHolder = false;
      bool used = false; // Loaded for a draw, not only uploaded (see LoadTexture's markUsed)
      std::shared_ptr<const class BaseTexture> pendingUpload;
      uint32_t lastUsedFrame = 0; // Frame index of the last use, for LRU eviction
      size_t gpuBytes[VARIANT_COUNT] = { 0, 0 }; // Estimated resident bytes of each variant
      size_t fullBytes[VARIANT_COUNT] = { 0, 0 }; // Estimated bytes at full size of a variant uploaded downsized or as fallback, 0 if not degraded
      uint32_t upgradeRetryFrame = 0; // Frame index before which a degraded variant is not retried at full size
      bool pinned = false; // Never evicted nor degraded, see LoadPinnedTexture
   };
   RenderDevice& m_rd;
   std::atomic<unsigned int> m_maxTexDimension = 0;
#if defined(ENABLE_BGFX)
   std::shared_ptr<TextureCompressor> m_compressor;
#endif
   // Guards m_map, as loader threads register and upload textures while the main thread renders the loading UI.
   // Held for whole calls: code run under it (sampler creation, bitmap decode) must not call back into the manager.
   mutable std::mutex m_mapMutex;
   ankerl::unordered_dense::map<uint64_t, MapEntry> m_map;

   // Hashes of the textures destroyed since the last purge. Own lock, as a texture may be destroyed with m_mapMutex held (a pending upload
   // dropped with its entry): lock order m_mapMutex, then m_destroyedMutex
   void PurgeDestroyed(); // m_mapMutex held
   std::mutex m_destroyedMutex;
   vector<uint64_t> m_destroyed;
   std::atomic<bool> m_hasDestroyed = false;
   typedef ankerl::unordered_dense::map<uint64_t, MapEntry>::iterator Iter;
   typedef ankerl::unordered_dense::map<uint64_t, MapEntry>::const_iterator CIter;

#if defined(ENABLE_BGFX)
#pragma region GPU memory budget management (BGFX only)

   // This is only enabled for the Vulkan backend, the only backend without a driver managed
   // fallback to system memory: when device memory is exhausted, resource creation fails and the
   // backend crashes. To address this, the resident texture set is kept inside a safety share of
   // the budget reported through bgfx::Stats (VK_EXT_memory_budget): least recently used samplers
   // are evicted first (they are transparently re-uploaded on next use), then images are
   // downsized, and only then degraded to the fallback texture, instead of crashing.
   // Other backends (D3D11, D3D12, OpenGL, Metal, WebGPU) page GPU memory to system RAM under
   // pressure, which avoids the crash at the cost of framerates: the management is kept off for
   // them (m_gpuMemBudget stays <= 0) and uploads remain unmanaged as before.

   std::shared_ptr<Sampler> CreateSampler(MapEntry& entry, SamplerVariant variant, bool force_linear_rgb, std::shared_ptr<const BaseTexture> bitmap);

   void RefreshBudget(); // Samples the stats published by OnFrameStats, at most once per frame
   int64_t BudgetCap() const { return (m_gpuMemBudget * kBudgetCapPct) / 100; }
   int64_t ProjectedUse(int64_t added) const; // Best effort estimate of the usage once deferred frees have reached the driver
   bool MakeRoom(size_t needed); // Evicts LRU samplers until 'needed' fits the budget cap
   void NotifyPressure();

   static constexpr int kBudgetCapPct = 85; // Headroom left for render targets, buffers and transient growth
   static constexpr int kEvictTargetPct = 70; // Hysteresis: evict down to this share of the budget
   static constexpr uint32_t kEvictGraceFrames = 3; // Do not evict samplers used this recently
   static constexpr uint32_t kFreeLatencyFrames = 4; // Frames for a bgfx::destroy to reach the driver
   static constexpr uint32_t kUpgradeRetryFrames = 60; // Delay between attempts to restore a degraded variant to full size

   int64_t m_gpuMemBudget = -1; // bgfx::Stats::gpuMemoryMax, <= 0 when unmanaged
   int64_t m_gpuMemUsed = -1; // bgfx::Stats::gpuMemoryUsed (whole process, including non texture memory)
   int64_t m_otherBytes = 0; // gpuMemUsed share neither owned by this manager nor pending free (render targets, buffers, staging, ...)
   int64_t m_managedBytes = 0; // Estimated bytes held by the samplers this manager uploaded
   uint32_t m_statsFrame = 0; // Frame index of the last stats sample, also used as the LRU clock
   // Last bgfx::Stats values published by OnFrameStats (each consistent on its own, possibly from 2 successive frames)
   std::atomic<uint32_t> m_statsGpuFrameNum { 0 };
   std::atomic<int64_t> m_statsGpuMemMax { -1 };
   std::atomic<int64_t> m_statsGpuMemUsed { -1 };
   std::deque<std::pair<uint32_t, int64_t>> m_pendingFree; // Evicted bytes not yet freed by the driver (frame, bytes)
   unsigned int m_pressureNotifId = 0;
   unsigned int m_downsizeNotifId = 0;
   uint64_t m_pressureNotifCooldown = 0;

#pragma endregion
#endif
};
