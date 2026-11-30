// license:GPLv3+

#pragma once

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

#if defined(ENABLE_XR)
#include <openxr/openxr.h>
#endif

namespace VPX::XR
{

// Process-wide OpenXR HMD availability monitor.
//
// Probing the runtime is expensive in a way that is invisible to the OpenXR API: when the active
// runtime is installed but not running (typically SteamVR), xrCreateInstance starts it inline and
// may block the caller for seconds. The probe therefore runs on this monitor's worker thread,
// keeping a single probe instance alive while consumers are interested, and only publishing the
// result for non-blocking reads. Keeping the instance alive also avoids the create/destroy cycle
// which would otherwise restart the runtime every few seconds.
//
// The OpenXR loader only supports one instance per process, so a real VR session (VRDevice) takes
// exclusive ownership of the instance slot: the monitor tears its probe instance down first and
// does not probe again until the session is over.
class HMDMonitor final
{
public:
   enum class Availability
   {
      Unknown, // No probe result yet (probe in flight or not running)
      Unavailable, // No runtime, no HMD form factor on the active runtime, or a build without OpenXR support
      Available, // The active runtime reports a head mounted display
   };

   static HMDMonitor& Get();

   // Last published probe result. Non-blocking and safe to call from any thread.
   Availability GetAvailability() const { return m_availability.load(); }

   // A lease expresses interest in HMD availability: while at least one is held, the monitor
   // keeps a probe instance alive and polls the HMD form factor. Release is non-blocking.
   class Lease
   {
   public:
      ~Lease();
      Lease(const Lease&) = delete;
      Lease& operator=(const Lease&) = delete;

   private:
      friend class HMDMonitor;
      Lease() = default;
   };
   [[nodiscard]] std::unique_ptr<Lease> AcquireLease();

   // Exclusive ownership of the process's single OpenXR instance slot, for a real VR session.
   // Acquisition blocks until the monitor's probe instance is fully destroyed (including any
   // in-flight instance creation); while held, the monitor does not probe. Release is
   // non-blocking. A no-op in builds without OpenXR support.
   class ExclusiveInstance
   {
   public:
      ~ExclusiveInstance();
      ExclusiveInstance(const ExclusiveInstance&) = delete;
      ExclusiveInstance& operator=(const ExclusiveInstance&) = delete;

   private:
      friend class HMDMonitor;
      ExclusiveInstance() = default;
   };
   [[nodiscard]] std::unique_ptr<ExclusiveInstance> AcquireExclusiveInstance();

private:
   HMDMonitor() = default;

   void ReleaseLease();
   void ReleaseExclusiveInstance();
   void WorkerMain();

   std::mutex m_mutex;
   std::condition_variable m_cv;
   std::thread m_worker;
   int m_leaseCount = 0;
   int m_exclusiveCount = 0;
#if defined(ENABLE_XR)
   XrInstance m_probeInstance = XR_NULL_HANDLE; // Live probe instance, owned by the worker thread
#endif
   bool m_probeCreating = false; // The worker is inside or committed to an instance creation attempt
   bool m_runtimeLossSuspend = false; // Instance loss observed: no automatic recreation until all leases are released
#if defined(ENABLE_XR)
   std::atomic<Availability> m_availability { Availability::Unknown };
#else
   std::atomic<Availability> m_availability { Availability::Unavailable }; // Never probed without OpenXR support
#endif
};

}
