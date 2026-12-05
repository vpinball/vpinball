// license:GPLv3+

#include "core/stdafx.h"

#include "core/AttractCapture.h"

#include <atomic>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <set>
#include <sstream>

#include "media/H264F4VEncoder.h"
#include "parts/light.h"
#include "physics/PhysicsEngine.h"
#include "renderer/Renderer.h"
#include "ui/CaptureProgressScreen.h"

namespace
{
constexpr int captureRingDepth = 3;
}

class AttractCapture::Impl
{
public:
   explicit Impl(Player *player)
      : m_player(player)
      , m_spec(*player->m_captureSpec)
      , m_lightStates(player->m_nFrameToCapture)
   {
      m_nLights = 0;
      for (const auto &edit : m_player->m_ptable->GetParts())
         if (edit->GetItemType() == eItemLight)
            m_nLights++;

      for (const CaptureSpec::Display &display : m_spec.displays)
      {
         CaptureOutput output;
         output.display = display;
         output.window = nullptr;
         VPX::RenderOutput *renderOutput = nullptr;
         switch (display.id)
         {
         case CaptureSpec::DisplayId::Playfield:
            output.renderTarget = m_player->m_renderer->GetCapturePlayfieldTarget();
            break;
         case CaptureSpec::DisplayId::Backglass: renderOutput = &m_player->m_backglassOutput; break;
         case CaptureSpec::DisplayId::ScoreView: renderOutput = &m_player->m_scoreViewOutput; break;
         case CaptureSpec::DisplayId::Topper: renderOutput = &m_player->m_topperOutput; break;
         }
         const bool legacyOptionalBackglass = display.width == -1 && display.height == -1 && display.id == CaptureSpec::DisplayId::Backglass;
         if (renderOutput != nullptr)
         {
            if (renderOutput->GetMode() == VPX::RenderOutput::OM_WINDOW)
               output.window = renderOutput->GetWindow();
            else if (renderOutput->GetMode() == VPX::RenderOutput::OM_CAPTURE)
               output.renderTarget = m_player->m_renderer->EnableCaptureAncillaryOutput(CaptureSpec::GetWindowId(display.id), renderOutput->GetWidth(), renderOutput->GetHeight());
            else if (!legacyOptionalBackglass)
               m_initializationError = "Capture display '"s + CaptureSpec::GetDisplayId(display.id) + "' is not a dedicated output window"s;
         }
         if (output.window == nullptr && output.renderTarget == nullptr)
         {
            if (!legacyOptionalBackglass && m_initializationError.empty())
               m_initializationError = "Capture display '"s + CaptureSpec::GetDisplayId(display.id) + "' is not available"s;
            if (legacyOptionalBackglass)
               continue;
         }

         output.finalFile = output.display.file;
         output.captureFile = output.display.file;
         if (m_spec.mode == CaptureSpec::Mode::Still)
            output.captureFile = GetTemporaryCaptureFile(output.finalFile);
         if (m_spec.mode == CaptureSpec::Mode::Video && output.display.sequencePrefix.empty())
         {
            std::filesystem::path stem = output.display.file.stem();
            stem += "_";
            const std::filesystem::path frameDir = m_spec.workDir.empty() ? output.display.file.parent_path() : m_spec.workDir;
            output.display.sequencePrefix = frameDir / stem;
         }
         const std::filesystem::path dir = m_spec.mode == CaptureSpec::Mode::Still ? output.display.file.parent_path() : output.display.sequencePrefix.parent_path();
         if (!dir.empty())
         {
            std::error_code ec;
            std::filesystem::create_directories(dir, ec);
         }
         if (output.display.width > 0 && output.display.height > 0 && (output.GetWidth() != output.display.width || output.GetHeight() != output.display.height))
         {
            m_initializationError = "Capture display '"s + CaptureSpec::GetDisplayId(display.id) + "' size is "s + std::to_string(output.GetWidth()) + "x"s
               + std::to_string(output.GetHeight()) + " instead of the requested "s + std::to_string(output.display.width) + "x"s + std::to_string(output.display.height);
         }
         if (output.renderTarget != nullptr && m_player->m_captureProgressScreen != nullptr)
            m_player->m_captureProgressScreen->SetPreview(display.id, output.GetWidth(), output.GetHeight(), output.renderTarget);
         m_outputs.push_back(output);
      }
      if (m_outputs.empty() && m_initializationError.empty())
         m_initializationError = "Capture specification does not resolve to any output window"s;
   }

   ~Impl()
   {
      // A finalization in flight must complete before teardown: it writes the capture state
      // and results this object owns (the session close then proceeds without its outputs).
      // Still running means the capture was cancelled: stop the encode at the next frame
      m_cancelFinalize.store(true, std::memory_order_relaxed);
      if (m_finalizeThread.joinable())
         m_finalizeThread.join();
      std::error_code ec;
      for (const CaptureOutput &output : m_outputs)
      {
         if (m_spec.mode == CaptureSpec::Mode::Still)
            std::filesystem::remove(output.captureFile, ec);
         else
         {
            for (int i = 1; i <= m_player->m_nFrameToCapture; i++)
            {
               std::filesystem::remove(GetFilename(output, i, true), ec);
               if (m_spec.video.output == CaptureSpec::VideoOutput::F4v)
                  std::filesystem::remove(GetFilename(output, i, false), ec);
            }
            if (m_spec.video.output == CaptureSpec::VideoOutput::F4v)
               std::filesystem::remove(GetTemporaryCaptureFile(output.finalFile), ec);
         }
      }
      if (!m_spec.workDir.empty())
         std::filesystem::remove(m_spec.workDir, ec);
   }

   void Update()
   {
      std::lock_guard lock(m_captureMutex);

      if (m_player->m_captureFrameActive.load(std::memory_order_acquire))
         TrackAncillaryRendering();

      if (!m_initializationError.empty())
      {
         PLOGE << m_initializationError;
         Player::CaptureResult result;
         result.error = m_initializationError;
         m_player->m_captureResults.push_back(result);
         m_player->m_captureFailed = true;
         m_player->SetCloseState(Player::CloseState::CS_STOP_PLAY);
         return;
      }

      // Physics timestamps are only initialized when the game starts: skip the update until then
      // (the initial quick render triggers a game logic update before StartPhysics is called)
      if (!m_player->m_physics->IsStarted())
         return;

      // Finalization can be expensive (video encoding): it runs on a worker thread so the game
      // loop keeps rendering the progress UI meanwhile. The session is only closed once the
      // worker is done and its results are adopted back on this thread.
      if (m_captureComplete)
      {
         if (!m_finalizeStarted)
         {
            m_finalizeStarted = true;
            if (m_player->m_captureProgressScreen != nullptr)
               for (const CaptureOutput &output : m_outputs)
                  if (IsEmptyAncillaryOutput(output))
                     m_player->m_captureProgressScreen->ClearPreview(output.display.id);
            m_finalizeThread = std::thread(
               [this]()
               {
                  FinishCapture();
                  m_finalizeDone.store(true, std::memory_order_release);
               });
            return;
         }
         if (!m_finalizeDone.load(std::memory_order_acquire))
            return; // Encode running on its worker: keep the session alive, rendering the progress UI
         if (m_finalizeThread.joinable())
            m_finalizeThread.join();
         for (Player::CaptureResult &result : m_finalizeResults)
            m_player->m_captureResults.push_back(std::move(result));
         m_finalizeResults.clear();
         if (m_finalizeFailed)
            m_player->m_captureFailed = true;
         m_player->SetCloseState(Player::CloseState::CS_STOP_PLAY);
         return;
      }

      m_player->m_physics->UpdatePhysics(max(m_captureTime, m_player->m_physics->GetCurrentTime()));
      m_player->FireTimers(-2);

      const uint64_t startupLength = static_cast<uint64_t>(m_spec.startupWaitSeconds) * 1000000;
      const uint64_t startupEnd = m_player->m_physics->GetStartTime() + startupLength;

      // Fast forward to capture start time
      uint64_t nextInputPoll = 0;
      while (m_player->m_physics->GetCurrentTime() < startupEnd)
      {
         const uint64_t inputNow = SDL_GetTicksNS() / 1000;
         if (inputNow >= nextInputPoll)
         {
            m_player->ProcessOSMessages();
            m_player->m_pininput.ProcessInput();
            if (m_player->GetCloseState() != Player::CS_PLAYING)
               return;
            nextInputPoll = inputNow + 20000;
         }
         m_captureTime = min(m_captureTime + 1000000 / 120, startupEnd + PHYSICS_STEPTIME);
         m_player->m_overall_frames++;
         const float diff_time_msec = (float)(m_player->m_time_msec - m_player->m_last_frame_time_msec);
         m_player->m_last_frame_time_msec = m_player->m_time_msec;
         if (diff_time_msec > 0.f)
            for (IEditable *editable : m_player->m_ptable->GetParts())
               if (auto ph = editable->GetIRenderable(); ph)
                  ph->UpdateAnimation(diff_time_msec);
         m_player->FireTimers(-1);
         m_player->FireTimers(-2);
         m_player->m_physics->UpdatePhysics(m_captureTime);
         m_player->m_pluginManager.ProcessAsyncCallbacks();
         m_captureStartupEndTime = SDL_GetTicksNS() / 1000;
         m_captureStartupEndPhysicsTime = m_player->m_physics->GetCurrentTime();
         m_startupInitialized = true;
      }

      if (!m_startupInitialized)
      {
         m_captureStartupEndTime = SDL_GetTicksNS() / 1000;
         m_captureStartupEndPhysicsTime = m_player->m_physics->GetCurrentTime();
         m_startupInitialized = true;
         EmitProgress("warmup", 0, 1);
      }

      // Run 1s of normal emulation to stabilize
      if (m_player->m_physics->GetCurrentTime() < m_captureStartupEndPhysicsTime + 1000000)
      {
         m_captureTime = m_captureStartupEndPhysicsTime + SDL_GetTicksNS() / 1000 - m_captureStartupEndTime;
      }
   }


   void TrackAncillaryRendering()
   {
      for (int window = VPXWindowId::VPXWINDOW_Backglass; window <= VPXWindowId::VPXWINDOW_Topper; window++)
         m_ancillaryRendered[window] = m_ancillaryRendered[window] || m_player->m_renderer->IsAncillaryWindowRendered(static_cast<VPXWindowId>(window));
   }

   void PrepareFrame()
   {
      if (m_captureComplete || !m_startupInitialized || m_player->m_physics->GetCurrentTime() < m_captureStartupEndPhysicsTime + 1000000)
         return;

      m_player->m_captureFrameActive.store(true, std::memory_order_release);
      TrackAncillaryRendering();

#ifdef ENABLE_BGFX
      if (m_waitingScreenshotBatchId != 0 && m_player->m_renderer->m_renderDevice->GetLastIssuedScreenshotBatchId() >= m_waitingScreenshotBatchId)
         m_waitingScreenshotBatchId = 0;
#endif

      // Stepped emulation & rendering at the capture frequency. A bounded number of captures may
      // be in flight, but a new one is issued only after the previous batch was attached to a
      // submitted render frame, so each filename maps to a distinct simulation frame.
      if (m_captureOutstanding < (m_player->IsVR() ? 1 : captureRingDepth) && m_captureFrameNumber <= m_player->m_nFrameToCapture && m_player->GetCloseState() == Player::CS_PLAYING
         && (m_captureFrameNumber == 1 || m_player->m_overall_frames != m_captureIssuedAtFrame) && m_waitingScreenshotBatchId == 0)
      {
         const int captureFrame = m_captureFrameNumber;
         RecordLightState(captureFrame);
         vector<VPX::Window *> windows;
         vector<RenderTarget *> renderTargets;
         vector<std::filesystem::path> filenames;
         for (const CaptureOutput &output : m_outputs)
         {
            windows.push_back(output.window);
            renderTargets.push_back(output.renderTarget);
            filenames.push_back(GetFilename(output, captureFrame, true));
         }
         // Screenshot completion is asynchronous in multithreaded rendering. Do not keep this capture
         // alive through the callback: if the session is closed before completion, the player and its
         // output windows may already be gone when the render thread answers.
         std::weak_ptr<AttractCapture> weakCapture = m_player->m_attractCapture;
         m_captureOutstanding++;
         m_captureIssuedAtFrame = m_player->m_overall_frames;
         m_captureFrameNumber++;
         m_captureTime += 1000000 / max(1, m_player->m_frameCaptureFPS);
         const uint32_t screenshotBatchId = m_player->m_renderer->m_renderDevice->CaptureScreenshot(
            windows, renderTargets, filenames,
            [weakCapture, captureFrame](bool success)
            {
               if (const std::shared_ptr<AttractCapture> capture = weakCapture.lock())
                  capture->OnCapture(success, captureFrame);
            },
            1);
#ifdef ENABLE_BGFX
         m_waitingScreenshotBatchId = screenshotBatchId;
#endif
      }
   }

   struct CaptureOutput
   {
      CaptureSpec::Display display;
      VPX::Window *window = nullptr;
      RenderTarget *renderTarget = nullptr;
      std::filesystem::path finalFile;
      std::filesystem::path captureFile;

      int GetWidth() const { return window != nullptr ? window->GetPixelWidth() : renderTarget->GetWidth(); }
      int GetHeight() const { return window != nullptr ? window->GetPixelHeight() : renderTarget->GetHeight(); }
   };

   bool IsEmptyAncillaryOutput(const CaptureOutput &output) const
   {
      return m_spec.skipEmptyAncillaryDisplays && output.display.id != CaptureSpec::DisplayId::Playfield && !m_ancillaryRendered[CaptureSpec::GetWindowId(output.display.id)];
   }

   static std::filesystem::path GetTemporaryCaptureFile(const std::filesystem::path &target)
   {
      return target.parent_path() / PathFromUTF8(PathToUTF8(target.stem()) + ".capturetmp"s + PathToUTF8(target.extension()));
   }

   static bool InstallCaptureFile(const std::filesystem::path &temporary, const std::filesystem::path &target, string &error)
   {
#ifdef _WIN32
      if (MoveFileExW(temporary.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0)
         return true;
      error = "Failed to install capture output '"s + PathToUTF8(target) + "' (error #"s + std::to_string(GetLastError()) + ")"s;
      return false;
#else
      std::error_code ec;
      std::filesystem::rename(temporary, target, ec);
      if (!ec)
         return true;
      error = "Failed to install capture output '"s + PathToUTF8(target) + "': "s + ec.message();
      return false;
#endif
   }

   void EmitProgress(const string &phase, int frame, int total)
   {
      const float progress = total <= 0 ? 0.f : std::clamp(static_cast<float>(frame) / static_cast<float>(total), 0.f, 1.f);
      m_player->m_captureProgressScreen->SetProgress(phase, progress);
      if (!m_spec.progressEvents)
         return;
      std::cout << "VPXCAPTURE {\"event\":\"progress\",\"phase\":\"" << phase << "\",\"frame\":" << frame << ",\"total\":" << total << '}' << std::endl;
   }

   void RecordLightState(int frameNumber)
   {
      for (const auto &edit : m_player->m_ptable->GetParts())
      {
         if (edit->GetItemType() == eItemLight)
         {
            Light *const light = static_cast<Light *>(edit);
            const float state
               = (light->m_d.m_intensity * light->m_d.m_intensity_scale) == 0.f ? 0.f : saturate(light->m_currentIntensity / (light->m_d.m_intensity * light->m_d.m_intensity_scale));
            m_lightStates[frameNumber - 1].push_back(state);
         }
      }
   }

   void ProcessCapturedFrame(int frameNumber)
   {
      std::stringstream ss;
      for (const float state : m_lightStates[frameNumber - 1])
         ss << (static_cast<int>(state * 9.f) == 0 ? ' ' : static_cast<char>('0' + static_cast<int>(state * 9.f)));

      // Evaluate best loop against previous frames
      const bool detectLoop = m_spec.mode == CaptureSpec::Mode::Video && m_spec.video.trimToLoop && m_nLights > 0;
      if (int minLoopLength = max(5, m_player->m_nFrameToCapture / 4); detectLoop && frameNumber > minLoopLength)
      {
         float lowestDistance = FLT_MAX;
         int bestStart = -1;
         for (int j = 0; j < frameNumber - minLoopLength; j++)
         {
            // distance favor longer loops with lowest difference between light states
            float distance = 1.f;
            for (int k = 0; k < m_nLights; k++)
               distance += sqrf(m_lightStates[frameNumber - 1][k] - m_lightStates[j][k]);
            distance = distance * 100.f / static_cast<float>(m_nLights); // Normalize against a 'standard' number of lights
            distance = distance / static_cast<float>(frameNumber - j); // Take loop length in account
            if (distance < lowestDistance)
            {
               lowestDistance = distance;
               bestStart = j;
            }
         }
         ss << " Best loop: #" << std::setw(2) << (bestStart + 1) << ", length: " << std::setw(2) << (frameNumber - bestStart) << " (error: " << lowestDistance << ')';
         if (lowestDistance < m_bestLoopDistance)
         {
            m_bestLoopDistance = lowestDistance;
            m_bestLoopStart = bestStart;
            m_bestLoopEnd = frameNumber - 1;
         }
      }

      PLOGI << "Captured frame #" << std::setw(2) << frameNumber << ", State of " << m_nLights << " lights : " << ss.str();
      EmitProgress("capture", frameNumber, m_player->m_nFrameToCapture);
   }

   void OnCapture(bool success, int frameNumber)
   {
#ifdef ENABLE_BGFX
      // OpenGL & DirectX are single threaded and this lock would fail
      std::lock_guard lock(m_captureMutex);
#endif

      if (!success)
      {
         PLOGE << "Screenshot capture failed. Capture cancelled.";
         m_player->m_captureFailed = true;
         m_player->SetCloseState(Player::CloseState::CS_STOP_PLAY);
         return;
      }

      m_captureOutstanding--;
      m_completedCaptures.insert(frameNumber);
      while (!m_completedCaptures.empty() && *m_completedCaptures.begin() == m_captureCompletionFrame)
      {
         ProcessCapturedFrame(m_captureCompletionFrame);
         m_completedCaptures.erase(m_completedCaptures.begin());
         m_captureCompletionFrame++;
      }

      // Capture is finished once every issued frame has completed and been processed in order.
      if (m_captureFrameNumber > m_player->m_nFrameToCapture && m_captureOutstanding == 0 && m_completedCaptures.empty())
      {
         m_captureComplete = true;
         m_player->m_captureFrameActive.store(false, std::memory_order_release);
      }
   }

   void FinishCapture()
   {
      if (m_spec.mode == CaptureSpec::Mode::Still)
      {
         for (const CaptureOutput &output : m_outputs)
         {
            Player::CaptureResult result;
            result.display = output.display.id;
            result.width = output.GetWidth();
            result.height = output.GetHeight();
            if (IsEmptyAncillaryOutput(output))
            {
               result.skipped = true;
               std::error_code ec;
               std::filesystem::remove(output.captureFile, ec);
            }
            else
            {
               result.outputFile = output.finalFile;
               string installError;
               if (!InstallCaptureFile(output.captureFile, output.finalFile, installError))
               {
                  result.error = installError;
                  m_finalizeFailed = true;
                  PLOGE << installError;
                  std::error_code ec;
                  std::filesystem::remove(output.captureFile, ec);
               }
            }
            m_finalizeResults.push_back(result);
         }
         return;
      }

      bool useDetectedLoop = m_spec.video.trimToLoop && m_bestLoopStart >= 0 && m_bestLoopEnd > m_bestLoopStart;
      int minLightFrameIndex = -1;
      if (useDetectedLoop)
      {
         // Evaluate the less lit frame to use it as the first of our loop since playback loop stutters are a bit less obvious on dark frames
         float minLightFrame = FLT_MAX;
         for (int i = m_bestLoopStart; i < m_bestLoopEnd; i++)
         {
            float totalLight = 0.f;
            for (int k = 0; k < m_nLights; k++)
               totalLight += m_lightStates[i][k];
            if (totalLight < minLightFrame)
            {
               minLightFrame = totalLight;
               minLightFrameIndex = i - m_bestLoopStart;
            }
         }
         useDetectedLoop = minLightFrameIndex >= 0;
      }
      if (m_spec.video.trimToLoop && !useDetectedLoop)
      {
         PLOGW << "No valid attract loop could be detected from light states. Keeping the full capture sequence.";
      }

      // The encode progress accumulates over all the captured outputs (same frame count each,
      // the loop trimming being output independent), so the bar does not restart per output
      int encodeOutputCount = 0;
      for (const CaptureOutput &output : m_outputs)
         if (m_spec.video.output == CaptureSpec::VideoOutput::F4v && !IsEmptyAncillaryOutput(output))
            encodeOutputCount++;
      const int framesPerOutput = useDetectedLoop ? m_bestLoopEnd - m_bestLoopStart : m_player->m_nFrameToCapture;
      const int encodeTotalFrames = framesPerOutput * encodeOutputCount;
      int encodeOutputIndex = 0;

      for (const CaptureOutput &output : m_outputs)
      {
         if (m_cancelFinalize.load(std::memory_order_relaxed))
            break; // Cancelled (see ~Impl): the remaining frames are removed by its cleanup
         Player::CaptureResult result;
         result.display = output.display.id;
         result.width = output.GetWidth();
         result.height = output.GetHeight();
         result.frameRate = m_spec.video.fps;
         if (IsEmptyAncillaryOutput(output))
         {
            result.skipped = true;
            for (int i = 1; i <= m_player->m_nFrameToCapture; i++)
            {
               std::error_code ec;
               std::filesystem::remove(GetFilename(output, i, true), ec);
            }
            m_finalizeResults.push_back(result);
            continue;
         }
         result.outputFile = output.finalFile;
         result.framesEncoded = m_spec.video.output == CaptureSpec::VideoOutput::F4v;
         bool framesReady = true;
         const auto renameFile = [this, &framesReady](const std::filesystem::path &from, const std::filesystem::path &to)
         {
            string renameError;
            if (!InstallCaptureFile(from, to, renameError))
            {
               PLOGE << renameError;
               m_finalizeFailed = true;
               framesReady = false;
               return false;
            }
            return true;
         };

         int finalFrameCount = m_player->m_nFrameToCapture;
         if (!useDetectedLoop)
         {
            for (int i = 1; i <= m_player->m_nFrameToCapture; i++)
               renameFile(GetFilename(output, i, true), GetFilename(output, i, false));
         }
         else
         {
            finalFrameCount = m_bestLoopEnd - m_bestLoopStart;
            PLOGI << "Truncating captured sequence to the best loop found from #" << (m_bestLoopStart + 1) << " to #" << m_bestLoopEnd; // Exclude last frame to actually get a loop
            for (int i = 0; i < m_bestLoopStart; i++)
               std::filesystem::remove(GetFilename(output, i + 1, true));
            for (int i = m_bestLoopStart; i < m_bestLoopEnd; i++)
               renameFile(GetFilename(output, i + 1, true), GetFilename(output, i - m_bestLoopStart + 1, true));
            for (int i = m_bestLoopEnd; i <= m_player->m_nFrameToCapture; i++)
               std::filesystem::remove(GetFilename(output, i + 1, true));
            for (int i = 0; i < finalFrameCount; i++)
               if (i < minLightFrameIndex)
                  renameFile(GetFilename(output, i + 1, true), GetFilename(output, i - minLightFrameIndex + 1 + finalFrameCount, false));
               else
                  renameFile(GetFilename(output, i + 1, true), GetFilename(output, i - minLightFrameIndex + 1, false));
         }

         vector<std::filesystem::path> frames;
         if (framesReady)
            for (int i = 1; i <= finalFrameCount; i++)
               frames.push_back(GetFilename(output, i, false));

         if (framesReady && m_spec.video.output == CaptureSpec::VideoOutput::F4v)
         {
            const std::filesystem::path temporaryVideo = GetTemporaryCaptureFile(output.finalFile);
            string encodeError;
            const int outputFrameBase = encodeOutputIndex * framesPerOutput;
            const bool encoded = H264F4VEncoder::EncodeF4V(
               frames, result.width, result.height, m_spec.video.fps, m_spec.video.crf, m_spec.video.preset, temporaryVideo,
               [this, outputFrameBase, encodeTotalFrames](int frame, int total)
               {
                  EmitProgress("encode", outputFrameBase + frame, encodeTotalFrames);
                  return !m_cancelFinalize.load(std::memory_order_relaxed);
               },
               encodeError);
            encodeOutputIndex++;
            if (encoded)
            {
               string installError;
               if (!InstallCaptureFile(temporaryVideo, output.finalFile, installError))
               {
                  result.error = installError;
                  PLOGE << installError;
                  std::error_code ec;
                  std::filesystem::remove(temporaryVideo, ec);
               }
            }
            else
            {
               result.error = encodeError;
               PLOGE << "Failed to encode capture video: " << encodeError;
               std::error_code ec;
               std::filesystem::remove(temporaryVideo, ec);
            }
            if (!result.error.empty())
            {
               m_finalizeFailed = true;
               framesReady = false;
            }
         }

         if (m_spec.video.output == CaptureSpec::VideoOutput::F4v)
            for (const std::filesystem::path &frame : frames)
            {
               std::error_code ec;
               std::filesystem::remove(frame, ec);
            }
         else
            result.frames = frames;

         if (!framesReady && result.error.empty())
            result.error = "Failed to finalize the captured frame sequence"s;
         m_finalizeResults.push_back(result);
      }
      if (!m_spec.workDir.empty())
      {
         std::error_code ec;
         std::filesystem::remove(m_spec.workDir, ec); // Remove the transient frame folder when it is empty
      }
   }

   std::filesystem::path GetFilename(const CaptureOutput &output, int index, bool isTmp) const
   {
      if (m_spec.mode == CaptureSpec::Mode::Still)
         return output.captureFile;

      // The critical path is disk access and memory management:
      // - png is well compressed but far too slow
      // - bmp is fast to save but huge on disk (multiple times faster than png, but huge)
      // - qoi is both faster to save and small enough on disk (twice faster than bmp)
      // So we use qoi as it offers a good balance and is lossless and supported by all major video tools (ffmpeg, vlc,...)
      std::filesystem::path filename = output.display.sequencePrefix.filename();
      filename += std::format("{:05}{}.qoi", index, isTmp ? "_tmp" : "");
      return output.display.sequencePrefix.parent_path() / filename;
   };

   Player *const m_player;
   const CaptureSpec m_spec;

   std::mutex m_captureMutex;
   vector<CaptureOutput> m_outputs;
   bool m_ancillaryRendered[VPXWindowId::VPXWINDOW_Topper + 1] = {};
   string m_initializationError;
   std::atomic_int m_captureFrameNumber { 1 }; // Next frame to issue
   int m_captureCompletionFrame = 1; // Next frame to process in capture order
   std::atomic_int m_captureOutstanding { 0 };
   unsigned int m_captureIssuedAtFrame = 0;
   std::set<int> m_completedCaptures;
   uint32_t m_waitingScreenshotBatchId = 0;
   std::atomic_bool m_captureComplete { false };
   // Finalization (file installation, video encoding) runs on a worker thread once the capture
   // completes, so the game loop keeps rendering the progress UI; its results are adopted back
   // on the main thread when it is done
   std::thread m_finalizeThread;
   std::atomic<bool> m_finalizeDone { false };
   std::atomic<bool> m_cancelFinalize { false }; // Set by the teardown (see ~Impl)
   bool m_finalizeStarted = false;
   vector<Player::CaptureResult> m_finalizeResults;
   bool m_finalizeFailed = false;

   uint64_t m_captureTime = SDL_GetTicksNS() / 1000;
   uint64_t m_captureStartupEndTime = SDL_GetTicksNS() / 1000;
   uint64_t m_captureStartupEndPhysicsTime = SDL_GetTicksNS() / 1000;
   bool m_startupInitialized = false;

   int m_nLights;
   vector<vector<float>> m_lightStates;

   int m_bestLoopStart = -1;
   int m_bestLoopEnd = -1;
   double m_bestLoopDistance = FLT_MAX;
};

AttractCapture::AttractCapture(Player *player)
   : m_impl(std::make_unique<Impl>(player))
{
}

AttractCapture::~AttractCapture() = default;

void AttractCapture::Update() { m_impl->Update(); }

void AttractCapture::PrepareFrame() { m_impl->PrepareFrame(); }

void AttractCapture::OnCapture(bool success, int frameNumber) { m_impl->OnCapture(success, frameNumber); }
