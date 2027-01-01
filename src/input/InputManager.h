// license:GPLv3+

#pragma once

#include <SDL3/SDL.h>
#include <bitset>
#include <mutex>
#include <optional>

#include "input/InputAction.h"
#include "input/PhysicsSensor.h"
#include "input/TouchRegions.h"
#include "math/vector.h"

class Settings;
class PlungerSensor;
class PlungerHandler;
namespace VPX::Physics
{
class NudgeSensor;
class NudgeHandler;
};


class InputManager final : public InputAction::EventManager, public SensorMapping::AxisInputEventManager
{
public:
   InputManager(class Player* player, Settings& appSettings, const bool headless = false);
   InputManager(const InputManager&) = delete;
   InputManager& operator=(const InputManager&) = delete;
   ~InputManager() override;

   ///// Game Actions
   const vector<std::unique_ptr<InputAction>>& GetInputActions() const { return m_inputActions; }
   unsigned int GetLeftFlipperActionId() const { return m_leftFlipperActionId; }
   unsigned int GetRightFlipperActionId() const { return m_rightFlipperActionId; }
   unsigned int GetStagedLeftFlipperActionId() const { return m_stagedLeftFlipperActionId; }
   unsigned int GetStagedRightFlipperActionId() const { return m_stagedRightFlipperActionId; }
   unsigned int GetLeftNudgeActionId() const { return m_leftNudgeActionId; }
   unsigned int GetRightNudgeActionId() const { return m_rightNudgeActionId; }
   unsigned int GetCenterNudgeActionId() const { return m_centerNudgeActionId; }
   unsigned int GetLaunchBallActionId() const { return m_launchBallActionId; }
   unsigned int GetStartActionId() const { return m_startActionId; }
   unsigned int GetAddCreditActionId(int idx) const { assert(0 <= idx && idx < 4); return m_addCreditActionId[idx]; }
   unsigned int GetTiltActionId() const { return m_tiltActionId; }
   unsigned int GetLeftMagnaActionId() const { return m_leftMagnaActionId; }
   unsigned int GetRightMagnaActionId() const { return m_rightMagnaActionId; }
   unsigned int GetUIUpActionId() const { return m_uiUpActionId; }
   unsigned int GetUIDownActionId() const { return m_uiDownActionId; }
   unsigned int GetUILeftActionId() const { return m_uiLeftActionId; }
   unsigned int GetUIRightActionId() const { return m_uiRightActionId; }
   unsigned int GetExitGameActionId() const { return m_exitGameActionId; }
   unsigned int GetOpenInGameUIActionId() const { return m_openInGameUIActionId; }
   unsigned int GetLockbarActionId() const { return m_lockbarActionId; }
   unsigned int GetJoyCustomActionId(int idx) const { assert(0 <= idx && idx < 4); return m_joyCustomActionId[idx]; }
   // Headless/automation: set an action's direct state without any SDL device event. A direct-state slot is
   // created lazily on first use and kept for the lifetime of the action. Safe without LiveUI, renderer, window or
   // SDL input devices: the action still fires its script KeyDown/KeyUp event and flipper/nudge behavior.
   void SetActionDirectState(unsigned int actionId, bool pressed);

   unsigned int GetVolumeDownActionId() const { return m_volumeDownActionId; }
   unsigned int GetVolumeUpActionId() const { return m_volumeUpActionId; }
   unsigned int GetExtraBallActionId() const { return m_extraBallActionId; }
   unsigned int GetSlamTiltActionId() const { return m_slamTiltActionId; }
   unsigned int GetCoinDoorActionId() const { return m_coinDoorActionId; }
   unsigned int GetResetActionId() const { return m_resetActionId; }
   unsigned int GetServiceActionId(int idx) const { assert(0 <= idx && idx < 8); return m_serviceActionId[idx]; }
   unsigned int GetVRControllerViewCenteringActionId() const { return m_vrControllerViewCenteringActionId; }
   unsigned int GetVRViewCenterActionId() const { return m_vrViewCenterActionId; }
   unsigned int GetVRViewUpActionId() const { return m_vrViewUpActionId; }
   unsigned int GetVRViewDownActionId() const { return m_vrViewDownActionId; }
   unsigned int GetVRViewLeftActionId() const { return m_vrViewLeftActionId; }
   unsigned int GetVRViewRightActionId() const { return m_vrViewRightActionId; }
   unsigned int GetVRViewFrontActionId() const { return m_vrViewFrontActionId; }
   unsigned int GetVRViewBackActionId() const { return m_vrViewBackActionId; }
   unsigned int GetPauseActionId() const { return m_pauseActionId; }
   unsigned int GetPerfOverlayActionId() const { return m_perfOverlayActionId; }
   unsigned int GetRulesActionId() const { return m_rulesActionId; }
   unsigned int GetMouseLeftActionId() const { return m_mouseLeftActionId; }
   unsigned int GetMouseRightActionId() const { return m_mouseRightActionId; }
   bool IsPressed(int actionId) const;
   int GetWindowVirtualKeyForAction(unsigned int actionId) const;

   void SetRumbleMode(int mode) { m_rumbleMode = mode; } // See m_rumbleMode
   int GetRumbleMode() const { return m_rumbleMode; }

   ///// Input devices
   enum class DeviceType
   {
      Unknown,
      Keyboard,
      Joystick,
      Mouse,
      VRController,
      OpenPinDev
   };
   class MappingSetupHandler
   {
   public:
      virtual bool IsTestingMapping() const = 0;
      virtual void MapAction(const vector<ButtonMapping>& input, unsigned int action) = 0;
      virtual void MapPlunger(std::unique_ptr<PlungerSensor> sensor) = 0;
      virtual void MapNudge(std::unique_ptr<VPX::Physics::NudgeSensor> sensor) = 0;
   };
   uint16_t RegisterDevice(const string& settingsId, DeviceType type, const string& name);
   void SetDeviceDefaultMapping(uint16_t deviceId, const std::function<void(MappingSetupHandler&)>& mapper);
   void RegisterElementName(uint16_t deviceId, bool isAxis, uint16_t buttonOrAxisId, const string& name);
   void UnregisterDevice(uint16_t deviceId);
   void ClearDeviceMappings(uint16_t deviceId);
   bool HasDeviceDefaultMapping(uint16_t deviceId) const;
   void ApplyDefaultDeviceMapping(uint16_t deviceId);
   uint16_t GetDeviceId(const string& settingsId) override;
   const string& GetDeviceSettingId(uint16_t deviceId) const override;
   const string& GetDeviceName(uint16_t deviceId) const;
   bool IsDeviceConnected(uint16_t deviceId) const;
   bool IsDeviceMapped(uint16_t deviceId) const;
   string GetDeviceElementName(uint16_t deviceId, uint16_t buttonOrAxisId) const;
   struct DeviceElement
   {
      uint16_t id;
      bool isAxis;
      string name;
   };
   vector<DeviceElement> GetDeviceElements(uint16_t deviceId) const;
   std::optional<float> GetAxisPosition(uint16_t deviceId, uint16_t axisId) const; // Last reported position, if any
   DeviceType GetDeviceType(uint16_t deviceId) const;
   uint16_t GetKeyboardDeviceId() const { return m_keyboardDeviceId; }
   uint16_t GetMouseDeviceId() const { return m_mouseDeviceId; }
   vector<uint16_t> GetAllDevices() const;
   vector<uint32_t> GetAllAxis() const;

   void ProcessInput();

   // Automation support (test harness): when set, the automatic layout proposal is discarded instead of being
   // interactively proposed to the user. This is a process wide switch as it must be set before players are created.
   static void SuppressAutoLayoutProposal(bool suppress) { s_suppressAutoLayoutProposal = suppress; }

   void HandleSDLEvent(const SDL_Event& e);
   void PushButtonEvent(uint16_t deviceId, uint16_t buttonId, uint64_t timestampNs, bool isPressed);
   // Input events are discarded during the first game frames, except while this is set (to detect all buttons held at startup)
   void SetAcceptStartupEvents(bool accept) { m_acceptStartupEvents = accept; }
   // Reconciles the event-derived button states with the actual hardware state (a missed or spurious event around
   // device opening would otherwise leave buttons stuck in the wrong state, e.g. falsely detected as held at startup)
   void SyncButtonStates();
   void PushAxisEvent(uint16_t deviceId, uint16_t axisId, uint64_t timestampNs, float position);
   void PushTouchEvent(uint64_t touchId, uint64_t fingerId, float relativeX, float relativeY, bool isPressed);

   void AddAxisListener(std::function<void()> listener) { m_axisListeners.push_back(std::move(listener)); }
   void ClearAxisListeners() { m_axisListeners.clear(); }

   // Whether a VR controller aim pointer is currently hovering a scrollable pane
   // of the InGame UI surface: while true, UI navigation axes scroll that pane
   // and pointer gestures (wheel/drag) own its scroll position
   bool IsUIPointerScrollingActive() const;
   bool AreXRControllerMappingsSuspended() const { return IsVRUIInputModeActive(); }

   void RegisterOnUpdate(InputAction* action) override;
   void UnregisterOnUpdate(InputAction* action) override;

   bool HasTouchInput() const { return m_supportsTouch; }
   void OnTouchScreenUsed();
   TouchLayout GetTouchLayout() const { return m_touchLayout; }
   void SetTouchLayout(TouchLayout layout);
   const vector<TouchRegionDef>& GetTouchRegions() const { return m_touchRegions.GetRegions(); }
   bool IsTouchRegionPressed(const TouchRegionDef& region) const { return m_touchRegions.IsActionPressed(region.actionId); }

   void StartButtonCapture();
   void EndButtonCapture();
   const vector<ButtonMapping>& GetButtonCapture() const { return m_buttonCapture; }
   string GetMappingLabel(const vector<ButtonMapping>& mappings) const override;
   bool IsButtonCaptureActive() const { return m_buttonCaptureState != 0; }
   bool IsButtonCaptureDone() const { return m_buttonCaptureState == 2; }

   // ButtonInputEventManager
   void Register(ButtonMapping* mapping) override;
   void Unregister(ButtonMapping* mapping) override;

   // SensorMappingHandler
   void Register(SensorMapping* mapping) override;
   void Unregister(SensorMapping* mapping) override;

   class InputHandler
   {
   public:
      virtual ~InputHandler() = default;
      virtual void Update() = 0;
      virtual void PlayRumble(const float lowFrequencySpeed, const float highFrequencySpeed, const int ms_duration, const bool kickLow, const bool kickHigh) { }
      // Push the current hardware state of all buttons of this handler's devices (used to reconcile event-derived states)
      virtual void SyncButtonStates() { }
   };

   // Used by actions to report state changes and query if local processing should be performed
   bool OnInputActionStateChanged(InputAction* action) override;

   // Speed: 0..1. Pulses are mixed, not replaced: the device plays the strongest active pulse per motor, and
   // falls back to the next one when that runs out. The devices are driven by UpdateRumble.
   void PlayRumble(const float lowFrequencySpeed, const float highFrequencySpeed, const int ms_duration);
   void UpdateRumble(); // Called after each physics update and on input processing: sends the mix to the devices when it changed

   // Rumble on flipper/ball contact, scaled by the relative normal velocity of the impact
   void PlayFlipperContactRumble(const float normalImpactSpeed);
   float GetFlipperContactRumbleStrength() const { return m_rumbleFlipperContact; }
   void SetFlipperContactRumbleStrength(const float strength) { m_rumbleFlipperContact = strength; }

   // The generic rumbles that used to be fixed-strength calls at their sites; the strength settings scale
   // them, with 0 disabling the effect.
   void PlayBumperRumble();
   void PlaySlingshotRumble();
   void PlayPlungerRumble(const float fireSpeed);
   void PlayPlungerLaunchRumble(const float impact); // 0..1 from the closing speed of the tip and the ball
   void PlayFlipperButtonRumble();
   float GetBumperRumbleStrength() const { return m_rumbleBumper; }
   void SetBumperRumbleStrength(const float strength) { m_rumbleBumper = strength; }
   float GetSlingshotRumbleStrength() const { return m_rumbleSlingshot; }
   void SetSlingshotRumbleStrength(const float strength) { m_rumbleSlingshot = strength; }
   float GetPlungerRumbleStrength() const { return m_rumblePlunger; }
   void SetPlungerRumbleStrength(const float strength) { m_rumblePlunger = strength; }
   float GetFlipperButtonRumbleStrength() const { return m_rumbleFlipperButton; }
   void SetFlipperButtonRumbleStrength(const float strength) { m_rumbleFlipperButton = strength; }
   // Rumble on cabinet nudge, scaled by the cabinet acceleration (m/s^2). Called once per physics millisecond.
   void PlayNudgeRumble(const Vertex2D& cabinetAcceleration);
   // Rumble on ball/ball collision, scaled by the closing speed along the contact normal
   void PlayBallBallRumble(const float impactSpeed);
   float GetBallBallRumbleStrength() const { return m_rumbleBallBall; }
   void SetBallBallRumbleStrength(const float strength) { m_rumbleBallBall = strength; }
   float GetNudgeRumbleStrength() const { return m_rumbleNudge; }
   void SetNudgeRumbleStrength(const float strength) { m_rumbleNudge = strength; }

   int m_leftFlipperLastChangePollDelay = 0;

   // Flipper key to flipper latency log (diagnostics for late flips). A flipper solenoid turning on (Flipper::RotateToEnd) is
   // matched with the last flipper key press, if not older than 500 ms. Late flips are logged as they happen, a summary at exit
   void OnFlipperRotateToEnd(const string& flipperName);
   void LogFlipLatencySummary();

   // Used to add/remove the OpenXR input handler
   void AddInputHandler(std::unique_ptr<InputHandler> handler);
   std::unique_ptr<InputHandler> RemoveInputHandler(InputHandler* handler);

   std::unique_ptr<VPX::Physics::NudgeHandler> m_nudgeHandler;

   std::unique_ptr<PlungerHandler> m_plungerHandler;

private:
   class Player* m_player;
   const bool m_headless = false; // HeadlessSim: no SDL devices, OS hooks or settings persistence
   Settings& m_appSettings; // Input configuration is an application wide setting (not overridable per table)

   // Flip latency log, see OnFlipperRotateToEnd
   uint64_t m_lastButtonEventNs = 0; // SDL timestamp of the input event being processed
   struct FlipPress
   {
      bool valid = false;
      bool left = false;
      uint64_t eventUs = 0;       // When the input device reported the press (us, SDL_GetTicksNS time base)
      uint64_t processedUs = 0;   // When VPX processed it (fired the KeyDown)
      int64_t gameUs = 0;         // Game time matching eventUs
      unsigned int pollGapUs = 0; // Gap between the input processing that saw the press and the previous one
   };
   FlipPress m_flipPress;
   bool m_inFlipperKeyDispatch = false; // Firing a flipper key event: a flipper turning on now is driven by the script, not by the ROM
   unsigned int m_flipCount = 0, m_lateFlipCount = 0;
   int64_t m_flipGameLatencySumUs = 0, m_flipGameLatencyMaxUs = INT64_MIN, m_flipRealLatencyMaxUs = 0;
   void OnFlipperKeyPressed(const bool left);

   void CreateInputActions();
   InputAction* AddAction(std::unique_ptr<InputAction>&& action);
   vector<std::unique_ptr<InputAction>> m_inputActions;
   unsigned int m_leftFlipperActionId;
   unsigned int m_rightFlipperActionId;
   unsigned int m_stagedLeftFlipperActionId;
   unsigned int m_stagedRightFlipperActionId;
   unsigned int m_leftNudgeActionId;
   unsigned int m_rightNudgeActionId;
   unsigned int m_centerNudgeActionId;
   unsigned int m_launchBallActionId;
   unsigned int m_startActionId;
   unsigned int m_addCreditActionId[4];
   unsigned int m_tiltActionId;
   unsigned int m_leftMagnaActionId;
   unsigned int m_rightMagnaActionId;
   unsigned int m_uiUpActionId;
   unsigned int m_uiDownActionId;
   unsigned int m_uiLeftActionId;
   unsigned int m_uiRightActionId;
   unsigned int m_exitGameActionId;
   unsigned int m_openInGameUIActionId;
   unsigned int m_lockbarActionId;
   unsigned int m_joyCustomActionId[4];
   unsigned int m_volumeDownActionId;
   unsigned int m_volumeUpActionId;
   unsigned int m_extraBallActionId;
   unsigned int m_slamTiltActionId;
   unsigned int m_coinDoorActionId;
   unsigned int m_resetActionId;
   unsigned int m_serviceActionId[8];
   unsigned int m_vrViewCenterActionId;
   unsigned int m_vrViewUpActionId;
   unsigned int m_vrViewDownActionId;
   unsigned int m_vrViewLeftActionId;
   unsigned int m_vrViewRightActionId;
   unsigned int m_vrViewFrontActionId;
   unsigned int m_vrViewBackActionId;
   unsigned int m_vrControllerViewCenteringActionId;
   unsigned int m_pauseActionId;
   unsigned int m_perfOverlayActionId;
   unsigned int m_rulesActionId;
   unsigned int m_mouseLeftActionId;
   unsigned int m_mouseRightActionId;
   ankerl::unordered_dense::map<uint32_t, vector<ButtonMapping*>> m_buttonMappings;
   vector<InputAction*> m_onUpdateActions;
   const unsigned int m_onActionEventMsgId;

   bool m_vrUIInputModeActive = false;
   bool IsVRControllerDevice(uint16_t deviceId) const;
   bool IsVRUIInputModeActive() const;
   bool IsXRMappingInputSuspended(uint16_t deviceId) const { return m_vrUIInputModeActive && IsVRControllerDevice(deviceId); }
   void UpdateVRUIInputMode();
   void ReleaseXRControllerMappings(uint64_t timestampNs);

   ankerl::unordered_dense::map<uint32_t, vector<SensorMapping*>> m_sensorMappings;
   vector<std::function<void()>> m_axisListeners;

   // Latest reported position per axis: while the InGame UI is open and a VR
   // controller points at its surface, axes bound to UI navigation actions are
   // repurposed as mouse-wheel scroll of the pointed pane (see ProcessInput)
   ankerl::unordered_dense::map<uint32_t, float> m_axisPositions;
   uint64_t m_lastUIScrollUs = 0; // Last VR pointer stick scroll, for a frame rate independent scroll speed
   float UINavWheelForAxis(uint32_t deviceAndAxisId, float position, bool horizontal, bool& navBound) const;

   class DeviceDef final
   {
   public:
      DeviceDef(uint16_t id, const string& name, const string& settingsId)
         : m_id(id)
         , m_settingsId(settingsId)
         , m_name(name)
      {
      }
      const uint16_t m_id;
      const string m_settingsId;
      string m_name;
      DeviceType m_type = DeviceType::Unknown;
      bool m_connected = false;
      struct ElementDef
      {
         bool isAxis;
         string name;
      };
      ankerl::unordered_dense::map<uint16_t, ElementDef> m_buttonOrAxisNames;

      bool m_hasPendingLayoutApply = false;
      std::function<void(MappingSetupHandler&)> m_defaultMapping;
   };
   vector<DeviceDef> m_inputDevices;
   const uint16_t m_keyboardDeviceId;
   std::bitset<256> m_scriptKeysDown; // DirectInput keys for which a KeyDown was sent to the script, and no KeyUp yet
   const uint16_t m_mouseDeviceId;
   bool m_hasPendingLayoutApply = false;
   void LoadDevicesFromSettings();
   void SaveDevicesToSettings() const;

   int m_buttonCaptureState = 0;
   vector<ButtonMapping> m_buttonCapture;

   unsigned int m_volumeNotificationId = 0;

   bool m_supportsTouch;
   void OnTouchActionChanged(unsigned int actionId, bool isPressed);
   TouchLayout m_touchLayout = TouchLayout::Classic;
   TouchRegions m_touchRegions { [this](unsigned int actionId, bool isPressed) { OnTouchActionChanged(actionId, isPressed); } };
   ankerl::unordered_dense::map<unsigned int, int> m_touchActionSlots;
   ankerl::unordered_dense::map<unsigned int, int> m_directStateSlots;

   vector<std::unique_ptr<InputHandler>> m_inputHandlers;
   class SDLInputHandler* m_sdlHandler = nullptr;

   void Autostart(const uint32_t initialDelayMs, const uint32_t retryDelayMs);
   uint64_t m_autoStartTimestamp = 0;
   bool m_gameStartedOnce = false;
   bool m_acceptStartupEvents = false;
   bool m_autoStartPressed = false;
   bool m_autoStartDoneOnce = false;
   int m_autoStartDirectStateSlot = -1;

   int m_rumbleMode = 0; // 0=Off, 1=Table only, 2=Generic only, 3=Table with generic as fallback

   // Active rumble pulses. Called from the physics thread (collisions, solenoids) and the OS thread (UpdateRumble
   // once per frame), hence the mutex. Eight slots are plenty: pulses last 60..250 ms and rarely more than three overlap.
   struct RumblePulse
   {
      float low = 0.f;
      float high = 0.f;
      uint64_t endMs = 0;
   };
   static constexpr int RUMBLE_PULSE_SLOTS = 8;
   RumblePulse m_rumblePulses[RUMBLE_PULSE_SLOTS];
   std::mutex m_rumbleMutex;
   float m_rumbleSentLow = 0.f; // What the device is currently playing
   float m_rumbleSentHigh = 0.f;
   uint64_t m_rumbleSentEndMs = 0;
   bool m_rumbleSentKickLow = false;
   bool m_rumbleSentKickHigh = false;
   // A new pulse at RUMBLE_KICK_MIN_LEVEL or above is flagged as a kick for RUMBLE_KICK_MS (see PlayRumble).
   // Levels are the mix before any device mapping (see SDLInputHandler for the gamepad motor model).
   static constexpr float RUMBLE_OFF_LEVEL = 0.01f; // below this a strength setting or a pulse level counts as off
   static constexpr uint32_t RUMBLE_KICK_MS = 80;
   static constexpr float RUMBLE_KICK_MIN_LEVEL = (0.6f - 0.3f) / 0.7f; // level from which a pulse gets the kick; pulses meant as a light touch stay below it
   float m_rumbleMixLow = 0.f; // The mix before the kick, to tell a new hit from a kick ending
   float m_rumbleMixHigh = 0.f;
   uint64_t m_rumbleKickLowEndMs = 0;
   uint64_t m_rumbleKickHighEndMs = 0;
   void UpdateRumbleOutput(const uint64_t now); // m_rumbleMutex must be held
   void SendRumble(const float low, const float high, const int ms_duration, const bool kickLow, const bool kickHigh);
   float m_rumbleFlipperContact = 1.f; // Strength of the rumble played on flipper/ball contact, 0 disables it
   float m_rumbleBumper = 1.f; // Strength of the bumper rumble, 0 disables it
   float m_rumbleSlingshot = 1.f; // Strength of the slingshot rumble, 0 disables it
   float m_rumblePlunger = 1.f; // Strength of the plunger rumble, 0 disables it
   float m_rumbleFlipperButton = 0.5f; // Strength of the flipper solenoid pulse, 0 disables it
   float m_rumbleNudge = 1.f; // Strength of the rumble played on cabinet nudge, 0 disables it
   float m_rumbleBallBall = 1.f; // Strength of the rumble played when two balls collide, 0 disables it
   int m_nudgeRumbleCooldownMs = 0; // Physics milliseconds left before another nudge rumble may be played

   static bool s_suppressAutoLayoutProposal;

#ifdef _WIN32
   HHOOK m_hKeyboardHook = nullptr;

   static LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam);
   STICKYKEYS m_StartupStickyKeys = { };
   TOGGLEKEYS m_StartupToggleKeys = { };
   FILTERKEYS m_StartupFilterKeys = { };
   void AllowAccessibilityShortcutKeys(bool allowKeys);
#endif
};
