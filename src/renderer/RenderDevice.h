// license:GPLv3+

#pragma once

#include "typedefs3D.h"

#include "parts/Material.h"
#include "Texture.h"
#include "Sampler.h"
#include "RenderTarget.h"
#include "RenderState.h"
#include "IndexBuffer.h"
#include "VertexBuffer.h"
#include "MeshBuffer.h"
#include "TextureManager.h"
#include "RenderFrame.h"
#include "RenderPass.h"
#include "Window.h"

#include <deque>

#include <SDL3/SDL.h>

#if defined(ENABLE_BGFX)
#include <thread>
#include <mutex>
#include <semaphore>
#include <atomic>
#endif

#if defined(ENABLE_OPENGL) && !defined(__STANDALONE__)
#include <d3d11.h> // Used to get a VSync source if DWM is not available
#include "DXGIRegistry.h"
#endif

#if defined(ENABLE_DX9)
#define CHECKNVAPI(s) { NvAPI_Status hr = (s); if (hr != NVAPI_OK) { NvAPI_ShortString ss; NvAPI_GetErrorMessage(hr,ss); ShowError(ss); } }
#endif

namespace progschj
{
class ThreadPool;
}

void ReportFatalError(const HRESULT hr, const char *file, const int line);
void ReportError(const string& errorText, const HRESULT hr, const char *file, const int line);

#if defined(ENABLE_BGFX)
#define CHECKD3D(s) { s; } 
#elif defined(ENABLE_OPENGL)
#define CHECKD3D(s) { s; }
#elif defined(ENABLE_DX9)
#define CHECKD3D(s) { const HRESULT hrTmp = (s); if (FAILED(hrTmp)) ReportFatalError(hrTmp, __FILE__, __LINE__); }
#endif

class Shader;
class ModelViewProj;
struct UIListGeometry;

class RenderDeviceState final
{
public:
   RenderDeviceState(RenderDevice* rd);
   ~RenderDeviceState();

   const RenderDevice* m_rd;
   ShaderState* const m_uiShaderState;
   ShaderState* const m_basicShaderState;
   ShaderState* const m_DMDShaderState;
   ShaderState* const m_FBShaderState;
   ShaderState* const m_flasherShaderState;
   ShaderState* const m_lightShaderState;
   ShaderState* const m_ballShaderState;
   ShaderState* const m_stereoShaderState;
   RenderState m_renderState;
};

class RenderDevice final
{
public:
   RenderDevice(VPX::Window* const wnd, const bool isStereo, const bool isAnaglyph, const bool isVR, const bool useNvidiaApi, const bool compressTextures, int nMSAASamples, VideoSyncMode& syncMode);
   ~RenderDevice();

   void AddWindow(VPX::Window* wnd);
   void RemoveWindow(VPX::Window* wnd);
   // Unregister a window and release its backbuffer at the end of the frame, while keeping the OS window alive
   void ReleaseWindow(VPX::Window* wnd);

   #if defined(ENABLE_BGFX)
      enum PrimitiveTypes
      {
         TRIANGLESTRIP,
         TRIANGLELIST,
         POINTLIST,
         LINELIST,
         LINESTRIP
      };

      static std::vector<std::string> GetSelectableBackendNames();
      // The backend BGFX picked when this device was created with the 'Default' backend setting, empty with an explicit one
      string GetDefaultBackendInUse() const;

   #elif defined(ENABLE_OPENGL)
      enum PrimitiveTypes
      {
         TRIANGLESTRIP = GL_TRIANGLE_STRIP,
         TRIANGLELIST = GL_TRIANGLES,
         POINTLIST = GL_POINTS,
         LINELIST = GL_LINES,
         LINESTRIP = GL_LINE_STRIP
      };

   #elif defined(ENABLE_DX9)
      enum PrimitiveTypes
      {
         TRIANGLESTRIP = D3DPT_TRIANGLESTRIP,
         TRIANGLELIST = D3DPT_TRIANGLELIST,
         POINTLIST = D3DPT_POINTLIST,
         LINELIST = D3DPT_LINELIST,
         LINESTRIP = D3DPT_LINESTRIP
      };
   #endif

   ////////////////////////////////////////////////////////////////////////////////////////////////
   // (retained) RenderFrame API: Following calls will enqueue rendercommand to the renderframe.
   // Getters returns the state of the renderframe, not the of the renderdevice.
   RenderPass* GetCurrentPass() { return m_currentPass; }
   const vector<RenderPass*>& GetRenderFramePasses() const
   {
      assert(m_renderFrame != nullptr);
      return m_renderFrame->GetPasses();
   }
   RenderTarget* GetCurrentRenderTarget() const { assert(m_currentPass != nullptr); return m_currentPass->m_rt; }
   void SetRenderTarget(const string& passName, RenderTarget* rt, const bool useRTContent = true, const bool forceNewPass = false);
   bool ResumePass(RenderPass* pass); // Continue submitting to a pass after rendering to other targets, if its render target was not rendered meanwhile
   void AddRenderTargetDependency(RenderTarget* rt, const bool needDepth = false);
   void AddRenderTargetDependencyOnNextRenderCommand(RenderTarget* rt);
   void Clear(const DWORD flags, const DWORD colorARGB);
   void BlitRenderTarget(RenderTarget* source, RenderTarget* destination, const bool copyColor = true, const bool copyDepth = true,  
                         const int x1 = -1, const int y1 = -1, const int w1 = -1, const int h1 = -1,
                         const int x2 = -1, const int y2 = -1, const int w2 = -1, const int h2 = -1,
                         const int srcLayer = -1, const int dstLayer = -1);
   void DrawMesh(Shader* shader, const bool isTranparentPass, const Vertex3Ds& center, const float depthBias, std::shared_ptr<MeshBuffer> mb, const PrimitiveTypes type, const uint32_t startIndex, const uint32_t indexCount);
#if defined(ENABLE_BGFX)
   void DrawTransientMesh(Shader* shader, const bool isTransparentPass, const float depth, std::shared_ptr<UIListGeometry> geo, const PrimitiveTypes type,
      const uint32_t startIndex, const uint32_t indexCount);
#endif
   void DrawTexturedQuad(Shader* shader, const Vertex3D_TexelOnly* vertices, const bool isTransparent = false, const float depth = 0.f);
   void DrawTexturedQuad(Shader* shader, const Vertex3D_NoTex2* vertices, const bool isTransparent = false, const float depth = 0.f);
   void DrawFullscreenTexturedQuad(Shader* shader);
   void DrawGaussianBlur(RenderTarget* source, RenderTarget* tmp, RenderTarget* dest, float kernel_size, int singleLayer = -1);
   void AddBeginOfFrameCmd(const std::function<void()>& cmd) { m_renderFrame->AddBeginOfFrameCmd(cmd); }
   void AddEndOfFrameCmd(const std::function<void()>& cmd) { m_renderFrame->AddEndOfFrameCmd(cmd); }
   void LogNextFrame() { m_logNextFrame = true; }
   bool IsLogNextFrame() const { return m_logNextFrame; }
#if defined(ENABLE_BGFX) // m_frameIndex only exists there
   uint32_t GetFrameIndex() const { return m_frameIndex; }
#endif
   void SubmitRenderFrame();
   void DiscardRenderFrame();

   // RenderState used in submitted render command
   void SetDefaultRenderState() { m_defaultRenderState = m_renderstate; }
   void ResetRenderState() { m_renderstate = m_defaultRenderState; }
   RenderState& GetRenderState() { return m_renderstate; }
   void SetRenderState(const RenderState::RenderStates p1, const RenderState::RenderStateValue p2);
   void SetRenderStateDepthBias(float bias);
   void CopyRenderStates(const bool copyTo, RenderState& state);
   void CopyRenderAndShaderStates(const bool copyTo, RenderDeviceState& state);
   void EnableAlphaBlend(const bool additiveBlending, const bool set_dest_blend = true, const bool set_blend_op = true);

   ////////////////////////////////////////////////////////////////////////////////////////////////
   // (live) RenderDevice state and operation API

   void Flip();
   void WaitForVSync(const bool asynchronous);
   float GetVisualLatency() const; // Average delay between when the frame is prepared and when it will be viewed by the player (including TV/display/headset latency)
   float GetPredictedDisplayDelay() const; // Delay between now (when called) and when the frame will be viewed by the player (including TV/display/headset latency)
   unsigned int GetTargetFrameLength() const; // Target frame length in microseconds

   RenderTarget* GetOutputBackBuffer() const { return m_outputWnd[0]->GetBackBuffer(); } // The screen render target (the only one which is not stereo when doing stereo rendering)

   bool DepthBufferReadBackAvailable() const;
   bool SupportLayeredRendering() const
   {
      #if defined(ENABLE_BGFX)
      constexpr uint64_t caps = BGFX_CAPS_VIEWPORT_LAYER_ARRAY;
      return (bgfx::getCaps()->supported & caps) == caps;
      #elif defined(ENABLE_OPENGL)
      return true;
      #elif defined(ENABLE_DX9)
      return false;
      #endif
   }

   std::shared_ptr<MeshBuffer> GetQuadMeshBuffer() const { return m_quadMeshBuffer; }

   // Clip plane (keeps dot(plane, pos) >= 0) in the space of the parts rendered next, with the model view projection they are rendered
   // with (only used by DX9): use RenderView::SetClipPlane, which keeps it in sync with the reference space and reflection of the view
   void SetClipPlane(const vec4& plane, const Matrix3D& modelViewProj);
#if defined(ENABLE_DX9)
   // DX9 clip planes are fixed function device state, expressed in clip space: SetClipPlane only records the plane, each draw
   // command captures it with its render states and sets it on the device when it is executed (see RenderCommand::Execute)
   const vec4& GetRecordedClipPlane() const { return m_recordedClipPlane; }
#endif

   // Active (live on GPU) render state
   void ApplyRenderStates();
   RenderState& GetActiveRenderState() { return m_current_renderstate; }

   void UploadTexture(ITexManCacheable* texture, const bool linearRGB);
   // Uploads (texture, linearRGB) pairs, without marking them used (see TextureManager::GetUsedTextures)
   void UploadTextures(const vector<std::pair<ITexManCacheable*, bool>>& textures);
   void SetSamplerState(int unit, SamplerFilter filter, SamplerAddressMode clamp_u, SamplerAddressMode clamp_v);

   // Default texture (1x1 Black)
   std::shared_ptr<Sampler> m_nullTexture = nullptr;

   // Stand-in for a texture that could not be created (failed decode, unsupported file, out of memory), so that callers never need to pass a null on (8x8 magenta checker)
   std::shared_ptr<BaseTexture> m_fallbackTexture = nullptr;
   std::shared_ptr<const BaseTexture> OrFallback(std::shared_ptr<const BaseTexture> tex) const { return tex ? std::move(tex) : m_fallbackTexture; }

   TextureManager m_texMan;
   const bool m_compressTextures;

   bool UseLowPrecision() const { return m_useLowPrecision; }

   std::atomic<unsigned int> m_vsyncCount = 0; // Written by the asynchronous WaitForVSync thread, polled by the logic thread
   std::atomic<int> m_pendingVSyncWaits = 0; // Asynchronous WaitForVSync threads still running (they write to this device: the destructor waits for them)

   vector<std::shared_ptr<SharedIndexBuffer>> m_pendingSharedIndexBuffers;
   vector<std::shared_ptr<SharedVertexBuffer>> m_pendingSharedVertexBuffers;

   std::atomic<bool> m_framePending = false; // A frame was submitted by the logic thread and is waiting to be executed by the render thread
   std::atomic<bool> m_frameRequested = true; // The render thread is waiting for a frame with a valid output target bound (XR swapchain acquire window)

   const int m_nEyes;
   Shader* m_uiShader = nullptr;
   Shader* m_basicShader = nullptr;
   Shader *m_DMDShader = nullptr;
   Shader *m_FBShader = nullptr;
   Shader *m_flasherShader = nullptr;
   Shader *m_lightShader = nullptr;
   Shader *m_stereoShader = nullptr;
   Shader *m_ballShader = nullptr;

   // performance counters
   unsigned int Perf_GetNumDrawCalls() const        { return m_frameDrawCalls; }
   unsigned int Perf_GetNumStateChanges() const     { return m_frameStateChanges; }
   unsigned int Perf_GetNumTextureChanges() const   { return m_frameTextureChanges; }
   unsigned int Perf_GetNumParameterChanges() const { return m_frameParameterChanges; }
   unsigned int Perf_GetNumTechniqueChanges() const { return m_frameTechniqueChanges; }
   unsigned int Perf_GetNumTextureUploads() const   { return m_frameTextureUpdates; }
   unsigned int Perf_GetNumLockCalls() const        { return m_frameLockCalls; }
   unsigned int m_curDrawCalls = 0, m_frameDrawCalls = 0;
   unsigned int m_curStateChanges = 0, m_frameStateChanges = 0;
   unsigned int m_curTextureChanges = 0, m_frameTextureChanges = 0;
   unsigned int m_curParameterChanges = 0, m_frameParameterChanges = 0;
   unsigned int m_curTechniqueChanges = 0, m_frameTechniqueChanges = 0;
   unsigned int m_curTextureUpdates = 0, m_frameTextureUpdates = 0;
   unsigned int m_curLockCalls = 0, m_frameLockCalls = 0;
   unsigned int m_curDrawnTriangles = 0, m_frameDrawnTriangles = 0;

   uint64_t m_lastPresentFrameTick = 0;

   // Swap chain always has at least one output window (OpenGL & DX9 only supports one, DX10+/Metal/Vulkan support multiple)
   vector<VPX::Window*> m_outputWnd;

   // Color output settings, read once when the device is created (BGFX only). All swapchains are created with them, including the ones created
   // later for ancillary windows, which must match the main one: changing them needs a new render device (see Player::CanSwitchTableInPlace)
   int m_hdrOutputMode = 0; // Player.HDROutputColorSpace: 0 = HDR10 first then scRGB, 1 = scRGB first then HDR10
   bool m_colorManagedSDR = false; // Player.ColorManagedSDR: request sRGB explicitly for SDR swapchains instead of the platform default
   bool m_hdrAncillaryWindows = false; // Player.HDRAncillaryWindows: ancillary windows on a display in HDR mode use the main window HDR colorspace
   // Evaluated at init (BGFX only): whether HDR output is allowed (playfield display in HDR mode, no VR, anaglyph stereo or video capture),
   // and whether the backend supports scRGB output for the main window (used to only offer the color output settings that change something)
   bool m_hdrOutputAllowed = false;
   bool m_scRGBOutputSupported = false;

   // Capture a mix of window backbuffers (non-null entries in wnd) and offscreen render targets (non-null entries in renderTargets)
   uint32_t CaptureScreenshot(const vector<VPX::Window*>& wnd, const vector<RenderTarget*>& renderTargets, const vector<std::filesystem::path>& filename,
      const std::function<void(bool)>& callback, int frameDelay = 3);
   uint32_t GetLastIssuedScreenshotBatchId() const { return m_lastIssuedScreenshotBatchId.load(std::memory_order_acquire); }
   // Drops the pending screenshot requests (without callback) and waits for the captured outputs being written and a callback being fired:
   // afterwards, no screenshot file is written and no callback runs. For a requester's teardown (e.g. a cancelled media capture)
   void AbortScreenshots();

   string m_GPU_name;
   string m_driver_name;

   bool m_noMovingBalls = false;

   int m_singleLayerRendering = -1; // if positive, newly created passes will only render to the corresponding layer of their stereo render target

private:
   const bool m_isAnaglyph;
   const bool m_isVR;

   bool m_useLowPrecision = false; // OpenGL ES use low precision float and needs some clamping to avoid artifacts, but the clamping causes artefacts if applied with VR scene scaling on other backends.

   std::unique_ptr<RenderFrame> m_renderFrame = nullptr;
   RenderPass* m_currentPass = nullptr;
   RenderPass* m_nextRenderCommandDependency = nullptr;

   RenderState m_current_renderstate, m_renderstate, m_defaultRenderState;
#if defined(ENABLE_DX9)
   vec4 m_recordedClipPlane { 0.f, 0.f, 0.f, 0.f }; // Clip space plane of the last SetClipPlane call (see GetRecordedClipPlane)
#endif
   bool m_logNextFrame = false; // Output a log of next frame to main application log

#if !defined(__STANDALONE__) && !defined(ENABLE_BGFX)
   bool m_dwm_enabled;
#endif

   std::shared_ptr<MeshBuffer> m_quadMeshBuffer; // internal mesh buffer for rendering quads

   void UploadAndSetSMAATextures();
   std::shared_ptr<Sampler> m_SMAAsearchTexture = nullptr;
   std::shared_ptr<Sampler> m_SMAAareaTexture = nullptr;

   std::atomic_uint m_lastIssuedScreenshotBatchId { 0 };
   std::mutex m_screenshotMutex; // Guards the screenshot state below, shared between the logic thread (CaptureScreenshot) and the render thread (request loop & BGFX screenShot callback)
#if !defined(ENABLE_BGFX)
   int m_screenshotFrameDelay = 0;
   bool m_screenshotSuccess = true;
   vector<VPX::Window*> m_screenshotWindow;
   vector<RenderTarget*> m_screenshotRenderTarget;
   vector<std::filesystem::path> m_screenshotFilename;
   std::function<void(bool)> m_screenshotCallback = [](bool) { };
#endif
#if defined(ENABLE_BGFX)
   struct ScreenshotProcessJob
   {
      std::filesystem::path filename;
      std::shared_ptr<const vector<uint8_t>> data;
      uint32_t batchId = 0;
      uint32_t width = 0, height = 0, pitch = 0;
      bgfx::TextureFormat::Enum format = bgfx::TextureFormat::RGBA8;
      bool yflip = false;
      VPX::BackBufferColorSpace colorSpace = VPX::BackBufferColorSpace::SRGB; // Colorspace of the captured window backbuffer (SRGB for render targets)
      float sdrWhiteNits = 80.f;
   };
   struct ScreenshotProcessResult
   {
      std::filesystem::path filename;
      uint32_t batchId = 0;
      bool success = false;
   };
   struct RenderTargetReadbackResource
   {
      RenderTarget* target = nullptr;
      bgfx::TextureHandle texture = BGFX_INVALID_HANDLE;
      vector<uint8_t> data;
      int width = 0;
      int height = 0;
      bool inUse = false;
   };
   struct RenderTargetScreenshot
   {
      std::filesystem::path filename;
      RenderTargetReadbackResource* resource = nullptr;
      uint32_t readyFrame = 0;
      bool pending = false;
   };
   struct ScreenshotBatch
   {
      uint32_t id = 0;
      int outputsPending = 0;
      int jobsPending = 0;
      bool success = true;
      std::function<void(bool)> callback;
   };

   // Capture ring: each output is an entry in the parallel vectors below, tagged with its batch.
   // Batches complete independently once all of their outputs have been read back and processed.
   uint32_t m_nextScreenshotBatchId = 1;
   std::deque<ScreenshotBatch> m_screenshotBatches;
   vector<uint32_t> m_screenshotBatchId;
   vector<int> m_screenshotFrameDelay;
   vector<VPX::Window*> m_screenshotWindow;
   vector<RenderTarget*> m_screenshotRenderTarget;
   vector<std::filesystem::path> m_screenshotFilename;
   vector<RenderTargetScreenshot> m_screenshotTargetReadback;

   std::unique_ptr<progschj::ThreadPool> m_screenshotProcessPool;
   std::mutex m_screenshotCompletionMutex;
   vector<ScreenshotProcessResult> m_screenshotProcessCompletions;
   void QueueScreenshotProcessing(ScreenshotProcessJob&& job);
   bool ProcessScreenshotJob(const ScreenshotProcessJob& job) const;
   void ProcessScreenshotCompletions();
   void OnScreenshotCaptured(const char* filePath, uint32_t width, uint32_t height, uint32_t pitch, bgfx::TextureFormat::Enum format, const void* data, uint32_t size, bool yflip);
   std::deque<RenderTargetReadbackResource> m_renderTargetReadbackResources; // deque keeps resource pointers stable while new outputs are added
   void ProcessScreenshotRequests(RenderTarget* vrRenderTarget = nullptr);
   enum class ReadbackRequest { Issued, Retry, Failed };
   ReadbackRequest RequestRenderTargetScreenshot(size_t index);
   void FailScreenshotOutput(size_t index); // m_screenshotMutex held
   // Held by the render thread while it queues captured pixels or fires batch callbacks, and by AbortScreenshots (recursive: a callback may capture again)
   std::recursive_mutex m_screenshotHandoffMutex;
   void ProcessRenderTargetScreenshots();
   void DestroyRenderTargetScreenshotTextures();
#if defined(ENABLE_XR)
   void RequestVRScreenshot(RenderTarget* vrRenderTarget, const std::filesystem::path& filename);
   void ProcessVRScreenshot();
   bgfx::TextureHandle m_vrScreenshotTex = BGFX_INVALID_HANDLE;
   vector<uint8_t> m_vrScreenshotData;
   uint32_t m_vrScreenshotReadyFrame = 0;
   uint16_t m_vrScreenshotWidth = 0;
   uint16_t m_vrScreenshotHeight = 0;
   std::filesystem::path m_vrScreenshotFilename;
#endif
#endif

   std::atomic<uint64_t> m_presentTimestampReference = 0; // Also written by the asynchronous WaitForVSync thread

#if defined(ENABLE_BGFX)
public:
   void NextView();
   void ResetActiveView();

   enum class BGFXUniformCacheMode
   {
      Disabled,
      PerFrameConservative,
      MetalAlwaysCommit,
   };

   bool IsUniformCacheEnabled() const { return m_uniformCacheMode != BGFXUniformCacheMode::Disabled; }
   bool TrySkipUniformUpload(bgfx::UniformHandle handle, uint64_t revision, const uint8_t* data, size_t size);
   void CommitUniformUpload(bgfx::UniformHandle handle, uint64_t revision, const uint8_t* data, size_t size);
   void InvalidateUniformCache();
   void ConfigureUniformCacheBackend();

   unsigned int Perf_GetUniformCacheFastHits() const { return m_frameUniformCacheFastHits; }
   unsigned int Perf_GetUniformCacheShadowHits() const { return m_frameUniformCacheShadowHits; }
   unsigned int Perf_GetUniformCacheUploads() const { return m_frameUniformCacheUploads; }
   unsigned int Perf_GetUniformCacheSkippedBytes() const { return m_frameUniformCacheSkippedBytes; }

   bgfx::ProgramHandle m_program = BGFX_INVALID_HANDLE; // Bound program for next draw submission
   bgfx::VertexLayout* m_pVertexTexelDeclaration = nullptr;
   bgfx::VertexLayout* m_pVertexNormalTexelDeclaration = nullptr;
   bgfx::VertexLayout* m_pVertexImGuiDeclaration = nullptr;
   bgfx::ViewId m_activeViewId = 0;
   uint16_t m_activeViewClearFlags = BGFX_CLEAR_NONE; // Accumulated clear flags of the active view (BGFX applies a single clear per view, using the last defined state)
   uint32_t m_activeViewClearColor = 0;
   uint64_t m_bgfxState = 0;
   uint16_t m_scissorCache = UINT16_MAX;
   void ApplyScissor() const { if (m_scissorCache != UINT16_MAX) bgfx::setScissor(m_scissorCache); }

   bool m_frameNoPresent = false; // Flag set when the next frame should be submitted without VBlank sync disabled
   std::binary_semaphore m_rendererInitialized { 0 }; // Semaphore to signal when the renderer is initialized
   std::binary_semaphore m_renderThreadStopped { 0 }; // Semaphore signaled by the render thread when it has left its render loop, so the destructor can free render resources without racing in-flight rendering
   std::binary_semaphore m_frameReadySem { 0 }; // Semaphore to signal when a frame is ready to be submitted
   std::mutex m_frameMutex; // Mutex to lock acces to retained render frame between logic thread and render thread

   // Compute mipmap generation programs, one per cs_mipmap variant (srgba8, rgba8, rgba16f, rgba32f)
   bgfx::ProgramHandle m_mipmapPrograms[4] = { BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE };

   uint64_t m_lastGPUFrameLength = 0;

#if BX_PLATFORM_WINDOWS
   void OnInputSampled();
   struct PresentMonProvider* m_presentMonProvider = nullptr;
#endif

private:
   void SubmitAndFlipFrame(bool present);

   struct UniformCacheEntry
   {
      uint64_t revision = 0;
      uint32_t generation = 0;
      vector<uint8_t> bytes;
   };
   vector<UniformCacheEntry> m_uniformCache;
   uint32_t m_uniformCacheGeneration = 1;
   BGFXUniformCacheMode m_uniformCacheMode = BGFXUniformCacheMode::Disabled;
   unsigned int m_curUniformCacheFastHits = 0, m_frameUniformCacheFastHits = 0;
   unsigned int m_curUniformCacheShadowHits = 0, m_frameUniformCacheShadowHits = 0;
   unsigned int m_curUniformCacheUploads = 0, m_frameUniformCacheUploads = 0;
   unsigned int m_curUniformCacheSkippedBytes = 0, m_frameUniformCacheSkippedBytes = 0;

   // hdrFormat is the backbuffer format to favor for HDR output (RGB10A2 for HDR10, RGBA16F for scRGB), or Count for SDR output
   bgfx::TextureFormat::Enum SelectBackBufferFormat(const VPX::Window* wnd, bgfx::TextureFormat::Enum defaultFormat, bgfx::TextureFormat::Enum hdrFormat) const;
   static colorFormat BGFXtoVPXTextureFormat(bgfx::TextureFormat::Enum format);
   static void RenderThread(RenderDevice* rd, bgfx::Init init);
public:
   // BGFX is kept initialized between the render devices of a same process (see RenderThread): shut it down, before the windows it renders to are destroyed
   static void ShutdownSharedBackend();
private:
   void BGFXDesktopRenderLoop(const bgfx::Init& init);
#ifdef ENABLE_XR
   void BGFXOpenXRRenderLoop(const bgfx::Init& init);
#endif

   uint32_t m_frameIndex = 0;

   uint32_t m_lastPresentFrameIdx = 0;
   float m_renderLatency = 0.f;
   float m_measuredDisplayDelay = 0.f; // Median delay from frame submission to display over the last 3 displayed frames, 0 if not measured

   std::atomic<bool> m_renderDeviceAlive;
   // Pending uploads are written by the logic thread (e.g. during table load) and consumed by the render thread
   vector<std::shared_ptr<Sampler>> m_pendingTextureUploads;
   std::mutex m_pendingTextureUploadsMutex;


   class tBGFXCallback : public bgfx::CallbackI
   {
   public:
      tBGFXCallback() : bgfx::CallbackI() { }
      void SetRenderDevice(RenderDevice* rd) { m_rd = rd; }
      ~tBGFXCallback() override { }
      void fatal(const char* _filePath, uint16_t _line, bgfx::Fatal::Enum _code, const char* _str) override;
      void traceVargs(const char* _filePath, uint16_t _line, const char* _format, va_list _argList) override;
      void profilerBegin(const char* /*_name*/, uint32_t /*_abgr*/, const char* /*_filePath*/, uint16_t /*_line*/) override { }
      void profilerBeginLiteral(const char* /*_name*/, uint32_t /*_abgr*/, const char* /*_filePath*/, uint16_t /*_line*/) override { }
      void profilerEnd() override { }
      uint32_t cacheReadSize(uint64_t /*_id*/) override { return 0; }
      bool cacheRead(uint64_t /*_id*/, void* /*_data*/, uint32_t /*_size*/) override { return false; }
      void cacheWrite(uint64_t /*_id*/, const void* /*_data*/, uint32_t /*_size*/) override { }
      void screenShot(const char* _filePath, uint32_t _width, uint32_t _height, uint32_t _pitch, bgfx::TextureFormat::Enum _format, const void* _data, uint32_t _size, bool _yflip) override;
      void captureBegin(uint32_t /*_width*/, uint32_t /*_height*/, uint32_t /*_pitch*/, bgfx::TextureFormat::Enum /*_format*/, bool /*_yflip*/) override { }
      void captureEnd() override { }
      void captureFrame(const void* /*_data*/, uint32_t /*_size*/) override { }

   private:
      std::atomic<RenderDevice*> m_rd { nullptr };
   };
   static tBGFXCallback s_bgfxCallback; // Shared as BGFX outlives the render devices
   bool m_defaultBackendRequested = false; // Created with the 'Default' backend setting (see GetDefaultBackendInUse)

#elif defined(ENABLE_OPENGL)
public:
   int getGLVersion() const { return m_GLversion; }
   vector<MeshBuffer::SharedVAO*> m_sharedVAOs;
   vector<Sampler::SamplerBinding*> m_samplerBindings;
   GLuint m_curVAO = 0;
   SDL_GLContext m_sdl_context = nullptr;
   #ifndef __STANDALONE__
      IDXGIOutput* m_DXGIOutput = nullptr;
   #endif
   std::shared_ptr<MeshBuffer> m_quadPNTDynMeshBuffer; // internal vb for rendering dynamic quads (position/normal/texture)
   std::shared_ptr<MeshBuffer> m_quadPTDynMeshBuffer; // internal vb for rendering dynamic quads (position/texture)

   // Basic shader matrix block for screen space rendering (desktop backdrop, ancillary outputs). World and view are identity so that shaders see the
   // vertex position as table position (e.g. classic light halos), like on DX9. Layout depends on the shader eye count (see BasicShader.glfx)
   void SetBasicShaderScreenSpaceMatrices(const Matrix3D& matWorldViewProj);

private:
   GLfloat m_maxaniso;
   int m_GLversion;
   static GLuint m_samplerStateCache[3 * 3 * 6];

   void CaptureGLScreenshot();

   #if !defined(__STANDALONE__)
   DXGIRegistry m_DXGIRegistry;
   #endif
#elif defined(ENABLE_DX9)
public:
   IDirect3DDevice9* GetCoreDevice() const { return m_pD3DDevice; }
   IDirect3DDevice9Ex* GetCoreDeviceEx() const { return m_pD3DDeviceEx; }

   IDirect3DVertexBuffer9* m_curVertexBuffer = nullptr;
   IDirect3DIndexBuffer9* m_curIndexBuffer = nullptr;
   IDirect3DVertexDeclaration9* m_currentVertexDeclaration = nullptr;
   IDirect3DVertexDeclaration9* m_pVertexTexelDeclaration = nullptr;
   IDirect3DVertexDeclaration9* m_pVertexNormalTexelDeclaration = nullptr;
   IDirect3DVertexDeclaration9* m_pVertexImGuiDeclaration = nullptr;

   bool m_autogen_mipmap;
   bool m_useNvidiaApi;
   bool m_INTZ_support;
   bool NVAPIinit;

private:
   IDirect3D9Ex* m_pD3DEx;
   IDirect3DDevice9Ex* m_pD3DDeviceEx;
   IDirect3D9* m_pD3D;
   IDirect3DDevice9* m_pD3DDevice;

   void CaptureDX9Screenshot();

   DWORD m_maxaniso;
   bool m_mag_aniso;
   static constexpr uint32_t TEXTURESET_STATE_CACHE_SIZE = 32;
   SamplerFilter m_bound_filter[TEXTURESET_STATE_CACHE_SIZE];
   SamplerAddressMode m_bound_clampu[TEXTURESET_STATE_CACHE_SIZE];
   SamplerAddressMode m_bound_clampv[TEXTURESET_STATE_CACHE_SIZE];
#endif
};
