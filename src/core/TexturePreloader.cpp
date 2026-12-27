// license:GPLv3+

#include "core/stdafx.h"

#include "core/TexturePreloader.h"

#include "ThreadPool.h"
#include "core/VPApp.h"
#include "renderer/Texture.h"
#include "renderer/RenderDevice.h"
#include "renderer/TextureCompressor.h"
#include "renderer/TextureManager.h"
#include "ui/LoadProgress.h"
#include "utils/denormals.h"

#include <fstream>


TexturePreloader::TexturePreloader(RenderDevice &renderDevice, TextureLoadStats &stats, LoadProgress &progress, std::function<void(const string &, int)> notify)
   : m_renderDevice(renderDevice)
   , m_stats(stats)
   , m_progress(progress)
   , m_notify(std::move(notify))
{
}

void TexturePreloader::SetupCompressionCache(RenderDevice &renderDevice, const std::filesystem::path &tableCacheDir)
{
#ifdef ENABLE_BGFX
   if (!renderDevice.m_compressTextures || tableCacheDir.empty())
   {
      // Only called for tables on disk: no cache folder means not writable
      if (renderDevice.m_compressTextures)
      {
         PLOGW << "Texture compression is disabled as the table cache folder is not writable";
      }
      renderDevice.m_texMan.SetCompressor(nullptr);
      return;
   }
   // Texture compression relies on its disk cache, so it is disabled entirely when the cache folder is not writable
   std::filesystem::path texCacheFolder = tableCacheDir / "textures"sv;
   std::error_code ec;
   std::filesystem::create_directories(texCacheFolder, ec);
   if (ec)
   {
      PLOGE << "Failed to create texture cache folder " << texCacheFolder << " (" << ec.message() << "), texture compression is disabled";
      renderDevice.m_texMan.SetCompressor(nullptr);
   }
   else
      renderDevice.m_texMan.SetCompressor(std::make_shared<TextureCompressor>(std::move(texCacheFolder)));
#endif
}

#ifdef __linux__
// Memory which can be allocated without swapping. Unlike the free memory of sysinfo(), it includes the file cache which can be reclaimed
static uint64_t GetAvailableMemory()
{
   std::ifstream memInfo("/proc/meminfo");
   string line;
   while (std::getline(memInfo, line))
      if (unsigned long long kB; sscanf(line.c_str(), "MemAvailable: %llu kB", &kB) == 1)
         return kB * 1024;
   return UINT64_MAX; // Unknown: do not limit
}
#endif

void TexturePreloader::Run(const vector<Texture *> &preloadImages, const UsedTextureMap &usedTextures, const unsigned int maxTexDimension, const float progressBase,
   const float progressLength, const std::function<void()> &pumpWait)
{
   std::mutex mutex;
   int nLoadPerformed = 0;
   int nLoadInProgress = 0;
   vector<Texture *> failedPreloads;
   m_renderDevice.m_texMan.SetMaxTexDimension(maxTexDimension);
   m_stats.Reset();
   m_stats.nImagesTotal = static_cast<int>(preloadImages.size());
   for (const Texture *image : preloadImages)
      m_stats.nPixelsTotal += static_cast<uint64_t>(image->m_width) * image->m_height;

   // Uploads of the textures of the used textures cache, batched once all images are loaded
   vector<std::pair<ITexManCacheable *, bool>> deferredUploads;
   auto loadImage = [this, &deferredUploads, &mutex, &nLoadInProgress, &nLoadPerformed, &usedTextures, &failedPreloads, progressBase, progressLength,
                       nPreload = std::max(static_cast<float>(preloadImages.size()) - 1.f, 1.f)](Texture *image, bool resizeOnLowMem)
   {
      set_denormals_flush_to_zero_once(); // Runs on the pool's threads below: HDR image conversion and texture compression are much slower on denormals
      bool readyToLoad = false;
      while (!readyToLoad)
      {
         {
            const std::lock_guard<std::mutex> lock(mutex);
            if (nLoadInProgress == 0)
               readyToLoad = true;
            else
            {
               size_t neededMem = image->GetEstimatedGPUSize() * 3; // 3x the estimated size is one for the image loader, one for the BaseTexture instance and one for the rendering API copy
#ifdef _MSC_VER
               MEMORYSTATUSEX statex;
               statex.dwLength = sizeof(statex);
               GlobalMemoryStatusEx(&statex);
               readyToLoad = statex.ullAvailPhys > neededMem;
#elif defined(__linux__) // Also Android
               readyToLoad = GetAvailableMemory() > neededMem;
#else
               // TODO implement for other platforms
               readyToLoad = true;
#endif
            }
            if (readyToLoad)
               nLoadInProgress++;
         }
         if (!readyToLoad)
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
         else
         {
            {
               const std::lock_guard<std::mutex> statsLock(m_stats.inFlightMutex);
               m_stats.inFlight.emplace_back(image, false);
            }
            const std::shared_ptr<const BaseTexture> buffer = m_renderDevice.m_texMan.LoadBitmapCC(image, resizeOnLowMem, true,
               [this, image, compressionStarted = false]() mutable
               {
                  if (m_stats.skipCompression.load(std::memory_order_relaxed))
                     return true;
                  if (!compressionStarted)
                  {
                     compressionStarted = true;
                     {
                        const std::lock_guard<std::mutex> statsLock(m_stats.inFlightMutex);
                        for (auto &[tex, compressing] : m_stats.inFlight)
                           if (tex == image)
                              compressing = true;
                     }
                     m_stats.nCompressed.fetch_add(1, std::memory_order_relaxed);
                  }
                  return false;
               });
            const std::lock_guard<std::mutex> lock(mutex);
            if (buffer)
            {
               image->IsOpaque();
               // We could upload all images, but this would need support for dynamic change of 'force linear' and would lead to load all VR textures on lower end systems
               // Instead we register it to the texture manager that will hold a strong reference and upload when needed
               m_renderDevice.m_texMan.AddPendingUpload(image, buffer);
               if (const auto listed = usedTextures.find(image->m_name); listed != usedTextures.end())
                  deferredUploads.emplace_back(image, listed->second.linear);
               if ((image->m_width > buffer->width()) || (image->m_height > buffer->height()))
               {
                  PLOG(buffer->m_resizedOnLowMem ? plog::Severity::error : plog::Severity::info)
                     << "Image '" << image->m_name << "' was downsized from " << image->m_width << 'x' << image->m_height << " to " << buffer->width() << 'x' << buffer->height()
                     << (buffer->m_resizedOnLowMem ? " due to low memory " : " due to user settings");
                  if (buffer->m_resizedOnLowMem)
                     m_notify("Image '" + image->m_name + "' was downsized due to low memory", 5000);
               }
               //PLOGD << "Image '" << image->m_name << "' loaded to " << (uploaded ? "GPU" : "RAM");
            }
            else if (resizeOnLowMem)
            {
               PLOGE << "Image '" << image->m_name << "' could not be loaded, skipping it";
               m_notify("Image '" + image->m_name + "' could not be loaded", 5000);
               m_renderDevice.m_texMan.AddPlaceHolder(image);
            }
            else
            {
               failedPreloads.push_back(image);
            }
            nLoadPerformed++;
            m_stats.nImagesDone.fetch_add(1, std::memory_order_relaxed);
            m_stats.nPixelsDone.fetch_add(static_cast<uint64_t>(image->m_width) * image->m_height, std::memory_order_relaxed);
            {
               const std::lock_guard<std::mutex> statsLock(m_stats.inFlightMutex);
               std::erase_if(m_stats.inFlight, [image](const std::pair<const Texture *, bool> &e) { return e.first == image; });
            }
            m_progress.SetProgress("Loading Textures..."s, progressBase + progressLength * static_cast<float>(nLoadPerformed) / nPreload);
         }
      }
      {
         const std::lock_guard<std::mutex> lock(mutex);
         nLoadInProgress--;
      }
   };

   // Try to load all image concurrently. Note that this dramatically increases the amount of temporary memory needed, especially if Max Texture Dimension is set (as then all the additional conversion/rescale mem is also needed 'in parallel')
   progschj::ThreadPool pool(g_app->GetLogicalNumberOfProcessors());
   for (auto image : preloadImages)
      pool.enqueue_block(loadImage, image, false);

   while (pool.has_work_in_flight())
      pumpWait();

   pool.wait_until_empty();
   pool.wait_until_nothing_in_flight();

   // Due to multithreaded loading and pre-allocation, check if some images could not be loaded, and perform a retry since more memory is available now
   // (before locking the render thread, like the parallel load, as uploading a preloaded texture acquires the frame mutex)
   for (auto image : failedPreloads)
      loadImage(image, true);

   m_renderDevice.UploadTextures(deferredUploads);
}
