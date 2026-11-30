// license:GPLv3+

#include "core/stdafx.h"
#include "XRHMDMonitor.h"

#if defined(ENABLE_XR)
#include <openxr/openxr.h>
#endif

namespace VPX::XR
{

HMDMonitor& HMDMonitor::Get()
{
   // Intentionally leaked process-lifetime service: the worker thread is never joined, so the
   // monitor must not be torn down by static destruction while it is still running
   static HMDMonitor* const instance = new HMDMonitor();
   return *instance;
}

#if defined(ENABLE_XR)

namespace
{

   // Drains the instance event queue, reporting whether the runtime is shutting down. Events are
   // delivered even without a session; the ones the probe does not use are simply discarded.
   bool PollInstanceLossEvents(XrInstance instance)
   {
      bool lossPending = false;
      XrEventDataBuffer event { XR_TYPE_EVENT_DATA_BUFFER };
      while (xrPollEvent(instance, &event) == XR_SUCCESS)
      {
         if (event.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING)
            lossPending = true;
         event = XrEventDataBuffer { XR_TYPE_EVENT_DATA_BUFFER };
      }
      return lossPending;
   }

}

void HMDMonitor::WorkerMain()
{
   bool instanceLost = false;
   std::unique_lock lock(m_mutex);
   while (true)
   {
      // Tear down the probe instance when it is no longer wanted: no consumer left, a real VR
      // session needs the process's single OpenXR instance slot, or the runtime is exiting
      if (m_probeInstance != XR_NULL_HANDLE && (m_leaseCount == 0 || m_exclusiveCount > 0 || instanceLost))
      {
         XrInstance instance = m_probeInstance;
         lock.unlock();
         xrDestroyInstance(instance);
         lock.lock();
         m_probeInstance = XR_NULL_HANDLE;
         if (instanceLost)
         {
            instanceLost = false;
            m_runtimeLossSuspend = true;
            m_availability = Availability::Unavailable;
            PLOGI << "OpenXR HMD monitor: runtime instance loss, probing suspended until the next session";
         }
         else
            m_availability = Availability::Unknown;
         m_cv.notify_all(); // Releases a waiting exclusive acquirer
         continue;
      }

      if (m_probeInstance != XR_NULL_HANDLE)
      {
         // Poll events and the HMD form factor outside the lock: runtimes may block inside these
         // calls. The form factor query is repeated on the same instance, so a headset connected
         // or a tracking system started after the probe was created is still detected.
         XrInstance instance = m_probeInstance;
         lock.unlock();
         const bool lossPending = PollInstanceLossEvents(instance);
         XrSystemGetInfo systemGetInfo { XR_TYPE_SYSTEM_GET_INFO };
         systemGetInfo.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
         XrSystemId systemId = XR_NULL_SYSTEM_ID;
         const XrResult result = xrGetSystem(instance, &systemGetInfo, &systemId);
         lock.lock();
         if (lossPending)
         {
            instanceLost = true;
            continue;
         }
         const Availability probed = XR_SUCCEEDED(result) && systemId != XR_NULL_SYSTEM_ID ? Availability::Available : Availability::Unavailable;
         if (probed != m_availability.load())
         {
            PLOGI << "OpenXR HMD monitor: headset " << (probed == Availability::Available ? "detected" : "not detected");
         }
         m_availability = probed;
         m_cv.wait_for(lock, std::chrono::milliseconds(1000));
         continue;
      }

      // No probe instance: wait for a lease without an exclusive owner. After an instance loss,
      // recreation is suspended for the rest of this monitoring period as it would immediately
      // restart the runtime (e.g. SteamVR) that the user just closed.
      if (m_leaseCount == 0 || m_exclusiveCount > 0 || m_runtimeLossSuspend)
      {
         m_cv.wait(lock);
         continue;
      }

      // Create the probe instance outside the lock: the runtime startup happens inline in this
      // call and may block for seconds (e.g. SteamVR's vrserver starting). A bare instance is
      // enough to query the HMD form factor; graphics API support is validated when the real VR
      // session is created.
      m_probeCreating = true;
      lock.unlock();
      XrApplicationInfo applicationInfo {};
      strncpy_s(applicationInfo.applicationName, XR_MAX_APPLICATION_NAME_SIZE, "Visual Pinball X");
      applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0);
      XrInstanceCreateInfo createInfo { XR_TYPE_INSTANCE_CREATE_INFO };
      createInfo.applicationInfo = applicationInfo;
      XrInstance created = XR_NULL_HANDLE;
      const XrResult createResult = xrCreateInstance(&createInfo, &created);
      if (XR_SUCCEEDED(createResult) && created != XR_NULL_HANDLE)
      {
         XrInstanceProperties instanceProperties { XR_TYPE_INSTANCE_PROPERTIES };
         if (XR_SUCCEEDED(xrGetInstanceProperties(created, &instanceProperties)))
         {
            PLOGI << "OpenXR HMD monitor: probing runtime " << instanceProperties.runtimeName;
         }
      }
      lock.lock();
      if (XR_SUCCEEDED(createResult) && created != XR_NULL_HANDLE)
      {
         if (m_leaseCount == 0 || m_exclusiveCount > 0 || m_runtimeLossSuspend)
         {
            // Conditions changed while the runtime was starting: destroy the instance. m_probeCreating stays set
            // until then, so a spuriously woken exclusive acquirer keeps waiting
            lock.unlock();
            xrDestroyInstance(created);
            lock.lock();
         }
         else
            m_probeInstance = created;
      }
      else
      {
         m_availability = Availability::Unavailable;
         PLOGD << "OpenXR HMD monitor: instance creation failed (" << static_cast<int>(createResult) << ")";
      }
      m_probeCreating = false;
      m_cv.notify_all(); // m_probeCreating was cleared: releases a waiting exclusive acquirer
      if (m_probeInstance == XR_NULL_HANDLE)
         m_cv.wait_for(lock, std::chrono::milliseconds(10000)); // Creation failure backoff, measured from completion
   }
}

HMDMonitor::Lease::~Lease() { HMDMonitor::Get().ReleaseLease(); }

std::unique_ptr<HMDMonitor::Lease> HMDMonitor::AcquireLease()
{
   {
      std::lock_guard lock(m_mutex);
      m_leaseCount++;
      if (!m_worker.joinable())
         m_worker = std::thread(&HMDMonitor::WorkerMain, this);
   }
   m_cv.notify_all();
   return std::unique_ptr<Lease>(new Lease());
}

void HMDMonitor::ReleaseLease()
{
   {
      std::lock_guard lock(m_mutex);
      m_leaseCount--;
      if (m_leaseCount == 0)
         m_runtimeLossSuspend = false; // The next monitoring period probes afresh
   }
   m_cv.notify_all();
}

HMDMonitor::ExclusiveInstance::~ExclusiveInstance() { HMDMonitor::Get().ReleaseExclusiveInstance(); }

std::unique_ptr<HMDMonitor::ExclusiveInstance> HMDMonitor::AcquireExclusiveInstance()
{
   std::unique_lock lock(m_mutex);
   m_exclusiveCount++; // Immediately blocks probe instance (re)creation in the worker
   m_cv.notify_all(); // Wakes the worker so it tears down its probe instance
   m_cv.wait(lock, [this] { return m_probeInstance == XR_NULL_HANDLE && !m_probeCreating; });
   return std::unique_ptr<ExclusiveInstance>(new ExclusiveInstance());
}

void HMDMonitor::ReleaseExclusiveInstance()
{
   {
      std::lock_guard lock(m_mutex);
      m_exclusiveCount--;
   }
   m_cv.notify_all();
}

#else

HMDMonitor::Lease::~Lease() = default;
std::unique_ptr<HMDMonitor::Lease> HMDMonitor::AcquireLease() { return std::unique_ptr<Lease>(new Lease()); }
void HMDMonitor::ReleaseLease() { }
HMDMonitor::ExclusiveInstance::~ExclusiveInstance() = default;
std::unique_ptr<HMDMonitor::ExclusiveInstance> HMDMonitor::AcquireExclusiveInstance() { return std::unique_ptr<ExclusiveInstance>(new ExclusiveInstance()); }
void HMDMonitor::ReleaseExclusiveInstance() { }

#endif

}
