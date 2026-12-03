// license:GPLv3+

#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "unordered_dense.h"

class Texture;
class RenderDevice;
class LoadProgress;

// Stats shared between the texture loading worker threads and the loading UI
struct TextureLoadStats
{
   void Reset()
   {
      nImagesTotal = 0;
      nImagesDone = 0;
      nPixelsTotal = 0;
      nPixelsDone = 0;
      nCompressed = 0;
      skipCompression = false;
      inFlight.clear();
   }
   std::atomic<int> nImagesTotal { 0 }; // Total number of images in the table
   std::atomic<int> nImagesDone { 0 }; // Images processed so far (loaded, cached, or failed)
   std::atomic<uint64_t> nPixelsTotal { 0 }; // Sum of image sizes (width*height) in the table, used as the progress denominator
   std::atomic<uint64_t> nPixelsDone { 0 }; // Sum of the image sizes processed so far
   std::atomic<int> nCompressed { 0 }; // Images that went through the compression path
   std::atomic<bool> skipCompression { false }; // Set by the user to discard all pending texture compressions
   std::mutex inFlightMutex;
   std::vector<std::pair<const Texture *, bool>> inFlight; // Images being processed by the worker threads (flagged once in the compression phase)
};

// Parallel preload of the table images at session start: decode (and compress) the images on a thread pool,
// bounded by the available memory, then upload right away the ones listed in the used textures cache (drawn
// in previous plays). The others are kept in memory by the texture manager and uploaded on first draw.
//
// The caller owns the render frame threading: the render frame mutex must be released before Run and is
// taken back after (uploading a preloaded texture acquires the frame mutex). While the worker threads load,
// Run invokes the pumpWait callback repeatedly: the host uses it to process OS/input messages and render
// the loading UI frames.
class TexturePreloader final
{
public:
   // Used textures cache (used_textures.xml in the table cache folder): the textures drawn in the previous plays, with their sampler
   // variant and the number of saves since they were last drawn
   struct UsedTexture
   {
      bool linear = false;
      int age = 0;
   };
   using UsedTextureMap = ankerl::unordered_dense::map<std::string, UsedTexture>;

   TexturePreloader(RenderDevice &renderDevice, TextureLoadStats &stats, LoadProgress &progress, std::function<void(const std::string &, int)> notify);

   // Enables texture compression against the table cache folder (disabled when empty or not writable)
   static void SetupCompressionCache(RenderDevice &renderDevice, const std::filesystem::path &tableCacheDir);

   // Preloads the given images, reporting progress from progressBase over progressLength percent.
   // Must be called with the render frame mutex released. pumpWait is called while the parallel loads are in flight.
   void Run(const std::vector<Texture *> &preloadImages, const UsedTextureMap &usedTextures, unsigned int maxTexDimension, float progressBase, float progressLength,
      const std::function<void()> &pumpWait);

private:
   RenderDevice &m_renderDevice;
   TextureLoadStats &m_stats;
   LoadProgress &m_progress;
   const std::function<void(const std::string &, int)> m_notify;
};
