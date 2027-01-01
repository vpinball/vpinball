// license:GPLv3+

#include "core/stdafx.h"
#include "InputManager.h"

#include "core/player.h"
#include "core/TournamentFile.h"
#include "core/VPApp.h"
#include "core/VPXPluginAPIImpl.h"
#include "input/PlungerHandler.h"
#include "math/bbox.h"
#include "physics/PhysicsEngine.h"
#include "physics/cabinet/NudgeHandler.h"
#include "renderer/VRDevice.h"
#include "ui/live/LiveUI.h"

#include "ScanCodes.h"

#ifdef __LIBVPINBALL__
   #include "lib/src/VPinballLib.h"
#endif

#include "input/SDLInputHandler.h"

#ifdef ENABLE_XR
#include "imgui/imgui_internal.h"
#endif

#if !defined(__LIBVPINBALL__) && !defined(__EMSCRIPTEN__)
   #include "input/OpenPinDevHandler.h"
#endif
#ifdef __EMSCRIPTEN__
   #include <emscripten.h>
#endif


bool InputManager::s_suppressAutoLayoutProposal = false;

InputManager::InputManager(Player* player, Settings& appSettings, const bool headless)
   : m_player(player)
   , m_headless(headless)
   , m_appSettings(appSettings)
   , m_onActionEventMsgId(m_player->m_pluginAPI.GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_ACTION_CHANGED))
   , m_keyboardDeviceId(RegisterDevice("Key"s, InputManager::DeviceType::Keyboard, "Keyboards"s)) // Base device: merge inputs from all connected keyboards
   , m_mouseDeviceId(RegisterDevice("Mouse"s, InputManager::DeviceType::Mouse, "Mouse"s)) // Base device: merge inputs from all connected mice
{
   const Settings& settings = m_appSettings;

   m_inputDevices[m_keyboardDeviceId].m_connected = true;
   m_inputDevices[m_mouseDeviceId].m_connected = true;

   CreateInputActions();

   // Touch screen support (skipped in headless simulation: no SDL video/input subsystem)
   m_supportsTouch = false;
   if (!m_headless)
   {
      int nTouchDevices;
      SDL_TouchID* touchDevices = SDL_GetTouchDevices(&nTouchDevices);
      for (int i = 0; i < nTouchDevices; i++)
      {
         PLOGI << "Touch device detected: '" << SDL_GetTouchDeviceName(touchDevices[i]) << '\''
               << ((SDL_GetTouchDeviceType(touchDevices[i]) == SDL_TOUCH_DEVICE_DIRECT) ? " - Enabling touch support" : " - Skipping (not a touch screen)");
         if (SDL_GetTouchDeviceType(touchDevices[i]) == SDL_TOUCH_DEVICE_DIRECT)
            m_supportsTouch = true;
      }
      if (touchDevices)
         SDL_free(touchDevices);
#ifdef _WIN32
      // SDL only reports a Windows touch screen once used (see OnTouchScreenUsed): ask the system for a touch digitizer
      // (Windows 7+ values, hidden by the Vista _WIN32_WINNT target; GetSystemMetrics returns 0 on older systems)
      constexpr int smDigitizer = 94; // SM_DIGITIZER
      constexpr int nidIntegratedTouch = 0x01, nidExternalTouch = 0x02, nidReady = 0x80; // NID_INTEGRATED_TOUCH, NID_EXTERNAL_TOUCH, NID_READY
      if (const int digitizer = GetSystemMetrics(smDigitizer); !m_supportsTouch && (digitizer & nidReady) && (digitizer & (nidIntegratedTouch | nidExternalTouch)))
      {
         PLOGI << "Touch screen reported by the system - Enabling touch support";
         m_supportsTouch = true;
      }
#elif defined(__EMSCRIPTEN__)
      // Same for the browser (SDL adds the touch device on the first touch pointer event)
      if (!m_supportsTouch && EM_ASM_INT({ return navigator.maxTouchPoints > 0 ? 1 : 0; }) != 0)
      {
         PLOGI << "Touch screen reported by the browser - Enabling touch support";
         m_supportsTouch = true;
      }
#endif
      SetTouchLayout(static_cast<TouchLayout>(m_appSettings.GetPlayer_TouchLayout()));
   }
   m_rumbleMode = m_appSettings.GetPlayer_RumbleMode();
   m_rumbleFlipperContact = m_appSettings.GetPlayer_RumbleFlipperContact();
   m_rumbleBumper = m_appSettings.GetPlayer_RumbleBumper();
   m_rumbleSlingshot = m_appSettings.GetPlayer_RumbleSlingshot();
   m_rumblePlunger = m_appSettings.GetPlayer_RumblePlunger();
   m_rumbleFlipperButton = m_appSettings.GetPlayer_RumbleFlipperButton();
   m_rumbleNudge = m_appSettings.GetPlayer_RumbleNudge();
   m_rumbleBallBall = m_appSettings.GetPlayer_RumbleBallBall();

   // Load settings
   LoadDevicesFromSettings();

   for (const auto& action : m_inputActions)
      action->LoadMapping(settings);

   m_nudgeHandler = std::make_unique<VPX::Physics::NudgeHandler>(this, m_appSettings);

   m_plungerHandler = std::make_unique<PlungerHandler>(this, m_appSettings);

   // Initialize device handlers (none in headless simulation: input is injected through the action/direct state path)
   if (!m_headless)
   {
      m_inputHandlers.push_back(std::make_unique<SDLInputHandler>(*this));
      m_sdlHandler = static_cast<SDLInputHandler*>(m_inputHandlers.back().get());
      #if !defined(__LIBVPINBALL__) && !defined(__EMSCRIPTEN__)
         m_inputHandlers.push_back(std::make_unique<OpenPinDevHandler>(*this));
      #endif

      // Apply initial keyboard state (if any key is already in a pressed state when the object is created)
      SDL_ResetKeyboard();
      int nSDLKeys;
      const bool* sdlKeyStates = SDL_GetKeyboardState(&nSDLKeys);
      for (const auto& [deviceAndButtonId, mappings] : m_buttonMappings)
      {
         if (((deviceAndButtonId & 0xFFFF0000u) >> 16) == m_keyboardDeviceId)
         {
            int sdlScancode = deviceAndButtonId & 0x0000FFFFu;
            if (sdlScancode < nSDLKeys && sdlKeyStates[sdlScancode])
            {
               InputAction::ResolveChordPriority(m_inputActions, deviceAndButtonId, [](const ButtonMapping&) { return true; });
               for (auto& mapping : mappings)
                  mapping->SetPressed(true);
            }
         }
      }

      #ifdef _WIN32
         // Save the current sticky/toggle/filter key settings so they can be restored them later
         SystemParametersInfo(SPI_GETSTICKYKEYS, sizeof(STICKYKEYS), &m_StartupStickyKeys, 0);
         SystemParametersInfo(SPI_GETTOGGLEKEYS, sizeof(TOGGLEKEYS), &m_StartupToggleKeys, 0);
         SystemParametersInfo(SPI_GETFILTERKEYS, sizeof(FILTERKEYS), &m_StartupFilterKeys, 0);
         AllowAccessibilityShortcutKeys(false);
         // Disable Windows UI keyboard shortcut through a global hook
         // Do not apply when debugging as this causes massive mouse lags
         #ifndef _DEBUG
         m_hKeyboardHook = SetWindowsHookEx(WH_KEYBOARD_LL, LowLevelKeyboardProc, GetModuleHandle(nullptr), 0);
         #endif
      #endif
   }
}

InputManager::~InputManager()
{
   if (!m_headless)
   {
      try
      {
         SaveDevicesToSettings();
      }
      catch (...)
      {
         PLOGE << "Failed to persist input devices in settings";
      }
   }
   m_inputHandlers.clear();
   m_inputActions.clear();
   m_nudgeHandler = nullptr;
   m_plungerHandler = nullptr;
   m_sdlHandler = nullptr;
   m_player->m_pluginAPI.ReleaseMsgID(m_onActionEventMsgId);

   #ifdef _WIN32
      if (!m_headless)
      {
         if (m_hKeyboardHook)
            UnhookWindowsHookEx(m_hKeyboardHook);
         AllowAccessibilityShortcutKeys(true);
      }
   #endif
}

void InputManager::AddInputHandler(std::unique_ptr<InputHandler> handler)
{
   m_inputHandlers.push_back(std::move(handler));
}

std::unique_ptr<InputManager::InputHandler> InputManager::RemoveInputHandler(InputHandler* handler)
{
   const auto& it = std::ranges::find_if(m_inputHandlers, [handler](const auto& ih) { return ih.get() == handler; });
   assert(it != m_inputHandlers.end());
   std::unique_ptr<InputManager::InputHandler> ownedHandler = std::move(*it);
   m_inputHandlers.erase(it);
   return ownedHandler;
}


#pragma region Device and Element Management
//////////////////////////////////////////////////////////////////
// Device and Element Management

uint16_t InputManager::RegisterDevice(const string& settingsId, InputManager::DeviceType type, const string& name)
{
   PLOGD << "Input device '" << name << "' using settings id '" << settingsId << "' is connected";
   uint16_t deviceId = GetDeviceId(settingsId);
   assert(!m_inputDevices[deviceId].m_connected);
   m_inputDevices[deviceId].m_name = name;
   m_inputDevices[deviceId].m_type = type;
   m_inputDevices[deviceId].m_connected = true;
   Settings::GetRegistry().Register(std::make_unique<VPX::Properties::StringPropertyDef>("Input"s, std::format("Device.{}.Name", settingsId), "Device Name"s, ""s, true, name));
   Settings::GetRegistry().Register(std::make_unique<VPX::Properties::EnumPropertyDef>("Input"s, std::format("Device.{}.Type", settingsId), "Device Type"s, ""s, true, 0, (int)type,
      vector { "Unknown"s, "Keyboard"s, "Joystick"s, "Mouse"s, "VRController"s, "OpenPinDev"s }));
   Settings::GetRegistry().Register(std::make_unique<VPX::Properties::BoolPropertyDef>("Input"s, std::format("Device.{}.NoAutoLayout", settingsId), "Disable Automatic Layout"s,
      "Disable proposing to overwrite settings with the default layout for this device in upcoming sessions."s, true, false));
   return deviceId;
}

void InputManager::UnregisterDevice(uint16_t deviceId)
{
   assert(deviceId < m_inputDevices.size());
   assert(m_inputDevices[deviceId].m_connected);
   m_inputDevices[deviceId].m_connected = false;
   PLOGD << "Input device '" << m_inputDevices[deviceId].m_name << "' using settings id '" << m_inputDevices[deviceId].m_settingsId << "' is disconnected";
}

void InputManager::RegisterElementName(uint16_t deviceId, bool isAxis, uint16_t buttonOrAxisId, const string& name)
{
   assert(deviceId < m_inputDevices.size());
   m_inputDevices[deviceId].m_buttonOrAxisNames[buttonOrAxisId] = { isAxis, name };
}

void InputManager::ClearDeviceMappings(uint16_t deviceId)
{
   for (const auto& action : m_inputActions)
   {
      action->UnmapDevice(deviceId);
      action->SaveMapping(m_appSettings);
   }
   m_plungerHandler->UnmapDevice(deviceId);
   m_nudgeHandler->UnmapDevice(deviceId);
}

void InputManager::SetDeviceDefaultMapping(uint16_t deviceId, const std::function<void(MappingSetupHandler&)>& mapper)
{
   assert(deviceId < m_inputDevices.size());
   m_inputDevices[deviceId].m_defaultMapping = mapper;

   // Evaluate if we have a default layout pending that should be proposed to the user
   class ValidateMapping : public MappingSetupHandler
   {
   public:
      ValidateMapping(InputManager& manager)
         : m_manager(manager)
      {
      }
      bool IsTestingMapping() const override { return true; };
      void MapAction(const vector<ButtonMapping>& input, unsigned int action) override { m_isAlreadyMapped &= m_manager.m_inputActions[action]->HasMapping(input); }
      void MapPlunger(std::unique_ptr<PlungerSensor> sensor) override { m_isAlreadyMapped &= m_manager.m_plungerHandler->HasSensor(sensor); }
      void MapNudge(std::unique_ptr<VPX::Physics::NudgeSensor> sensor) override { m_isAlreadyMapped &= m_manager.m_nudgeHandler->HasSensor(sensor); }
      InputManager& m_manager;
      bool m_isAlreadyMapped = true;
   };
   ValidateMapping validate(*this);
   mapper(validate);
   if (!validate.m_isAlreadyMapped)
   {
      m_inputDevices[deviceId].m_hasPendingLayoutApply = true;
      m_hasPendingLayoutApply = true;
   }
}

bool InputManager::HasDeviceDefaultMapping(uint16_t deviceId) const
{
   assert(deviceId < m_inputDevices.size());
   return static_cast<bool>(m_inputDevices[deviceId].m_defaultMapping);
}

void InputManager::ApplyDefaultDeviceMapping(uint16_t deviceId)
{
   assert(deviceId < m_inputDevices.size());
   assert(m_inputDevices[deviceId].m_defaultMapping);
   class ApplyMapping : public MappingSetupHandler
   {
   public:
      ApplyMapping(InputManager& manager)
         : m_manager(manager)
      {
      }
      bool IsTestingMapping() const override { return false; };
      void MapAction(const vector<ButtonMapping>& input, unsigned int action) override
      {
         m_manager.m_inputActions[action]->AddMapping(input);
         m_manager.m_inputActions[action]->SaveMapping(m_manager.m_appSettings);
      }
      void MapPlunger(std::unique_ptr<PlungerSensor> sensor) override { m_manager.m_plungerHandler->AddSensor(sensor); }
      void MapNudge(std::unique_ptr<VPX::Physics::NudgeSensor> sensor) override { m_manager.m_nudgeHandler->AddSensor(sensor); }
      InputManager& m_manager;
   };
   ApplyMapping apply(*this);
   ClearDeviceMappings(deviceId);
   m_inputDevices[deviceId].m_defaultMapping(apply);
   m_appSettings.Save();
}

void InputManager::LoadDevicesFromSettings()
{
   const Settings& settings = m_appSettings;
   std::istringstream deviceStream(settings.GetInput_Devices());
   std::string deviceSettingId;
   while (std::getline(deviceStream, deviceSettingId, ';'))
   {
      // Always prefer live device informations above persisted ones
      if (const auto it = std::ranges::find_if(m_inputDevices, [&deviceSettingId](auto& deviceDef) { return deviceDef.m_settingsId == deviceSettingId; }); it != m_inputDevices.end())
         continue;

      m_inputDevices.emplace_back(static_cast<uint16_t>(m_inputDevices.size()), "Unknown Device"s, deviceSettingId);
      m_inputDevices.back().m_connected = false;
      DeviceDef& device = m_inputDevices.back();
      const auto namePropId
         = Settings::GetRegistry().Register(std::make_unique<VPX::Properties::StringPropertyDef>("Input"s, "Device." + deviceSettingId + ".Name", "Device Name"s, ""s, true, ""s));
      const auto typePropId = Settings::GetRegistry().Register(std::make_unique<VPX::Properties::EnumPropertyDef>(
         "Input"s, "Device." + deviceSettingId + ".Type", "Device Type"s, ""s, true, 0, 0, vector { "Unknown"s, "Keyboard"s, "Joystick"s, "Mouse"s, "VRController"s, "OpenPinDev"s }));
      Settings::GetRegistry().Register(
         std::make_unique<VPX::Properties::BoolPropertyDef>("Input"s, "Device." + deviceSettingId + ".NoAutoLayout", "Disable Automatic Layout"s, ""s, true, false));
      device.m_name = settings.GetString(namePropId);
      device.m_type = static_cast<InputManager::DeviceType>(settings.GetInt(typePropId));

      int index = 0;
      while (true)
      {
         const auto elementPropId = Settings::GetRegistry().Register(
            std::make_unique<VPX::Properties::StringPropertyDef>("Input"s, "Device." + deviceSettingId + ".Element" + std::to_string(index), ""s, ""s, false, ""s));
         string inputName = settings.GetString(elementPropId);
         if (inputName.empty())
            break;
         if (size_t pos = inputName.find(';'); pos != std::string::npos)
            if (int button; try_parse_int(inputName.substr(0, pos), button) && inputName.length() > pos + 3)
            {
               if (inputName[pos + 1] == 'A')
                  device.m_buttonOrAxisNames[button] = { true, trim_string(inputName.substr(pos + 3)) };
               else if (inputName[pos + 1] == 'B')
                  device.m_buttonOrAxisNames[button] = { false, trim_string(inputName.substr(pos + 3)) };
            }
         index++;
      }
   }
}

void InputManager::SaveDevicesToSettings() const
{
   Settings& settings = m_appSettings;
   std::stringstream deviceList;
   bool first = true;
   for (const auto& device : m_inputDevices)
   {
      if (!IsDeviceMapped(device.m_id))
         continue;
      if (!first)
         deviceList << ';';
      first = false;
      deviceList << device.m_settingsId;

      const auto namePropId
         = Settings::GetRegistry().Register(std::make_unique<VPX::Properties::StringPropertyDef>("Input"s, "Device." + device.m_settingsId + ".Name", "Device Name"s, ""s, true, ""s));
      const auto typePropId = Settings::GetRegistry().Register(std::make_unique<VPX::Properties::EnumPropertyDef>(
         "Input"s, "Device." + device.m_settingsId + ".Type", "Device Type"s, ""s, true, 0, 0,
         vector { "Unknown"s, "Keyboard"s, "Joystick"s, "Mouse"s, "VRController"s, "OpenPinDev"s }));
      settings.Set(namePropId, device.m_name, false);
      settings.Set(typePropId, static_cast<int>(device.m_type), false);
      int index = 0;
      for (const auto& [button, def] : device.m_buttonOrAxisNames)
      {
         const auto elementPropId = Settings::GetRegistry().Register(
            std::make_unique<VPX::Properties::StringPropertyDef>("Input"s, "Device." + device.m_settingsId + ".Element" + std::to_string(index), ""s, ""s, false, ""s));
         settings.Set(elementPropId, std::to_string(button) + ';' + (def.isAxis ? 'A' : 'B') + ';' + def.name, false);
         index++;
      }
   }
   settings.SetInput_Devices(deviceList.str(), false);
}

uint16_t InputManager::GetDeviceId(const string& settingsId)
{
   if (const auto it = std::ranges::find_if(m_inputDevices, [&settingsId](auto& deviceDef) { return deviceDef.m_settingsId == settingsId; }); it != m_inputDevices.end())
      return it->m_id;
   m_inputDevices.emplace_back(static_cast<uint16_t>(m_inputDevices.size()), "Unknown Device"s, settingsId);
   m_inputDevices.back().m_connected = false;
   return m_inputDevices.back().m_id;
}

const string& InputManager::GetDeviceSettingId(uint16_t deviceId) const
{
   assert(deviceId < m_inputDevices.size());
   return m_inputDevices[deviceId].m_settingsId;
}

const string& InputManager::GetDeviceName(uint16_t deviceId) const
{
   assert(deviceId < m_inputDevices.size());
   return m_inputDevices[deviceId].m_name;
}

bool InputManager::IsDeviceConnected(uint16_t deviceId) const
{
   assert(deviceId < m_inputDevices.size());
   return m_inputDevices[deviceId].m_connected;
}

bool InputManager::IsDeviceMapped(uint16_t deviceId) const {
   assert(deviceId < m_inputDevices.size());
   for (const auto& action : m_inputActions)
      if (action->IsMappedToDevice(deviceId))
         return true;
   return m_plungerHandler->IsMappedToDevice(deviceId) || m_nudgeHandler->IsMappedToDevice(deviceId);
}

string InputManager::GetDeviceElementName(uint16_t deviceId, uint16_t buttonOrAxisId) const
{
   assert(deviceId < m_inputDevices.size());
   const DeviceDef& device = m_inputDevices[deviceId];
   if (auto it = device.m_buttonOrAxisNames.find(buttonOrAxisId); it != device.m_buttonOrAxisNames.end())
      return it->second.name;
   switch (device.m_type)
   {
   case DeviceType::Keyboard:
   {
      // SDL_GetScancodeName does not apply the active keyboard layout, therefore not corresponding to what the user expects
      const char* const keyName = SDL_GetKeyName(SDL_GetKeyFromScancode(static_cast<SDL_Scancode>(buttonOrAxisId), SDL_KMOD_NONE, false));
      if (keyName != nullptr && keyName[0] != '\0')
         return keyName;
      break;
   }
   case DeviceType::Mouse:
      switch (buttonOrAxisId)
      {
      case SDL_BUTTON_LEFT: return "Left Button"s;
      case SDL_BUTTON_MIDDLE: return "Middle Button"s;
      case SDL_BUTTON_RIGHT: return "Right Button"s;
      case SDL_BUTTON_X1: return "X1 Button"s;
      case SDL_BUTTON_X2: return "X2 Button"s;
      default: break;
      }
      break;
   default: break;
   }
   return "Button #" + std::to_string(buttonOrAxisId);
}

vector<InputManager::DeviceElement> InputManager::GetDeviceElements(uint16_t deviceId) const
{
   assert(deviceId < m_inputDevices.size());
   vector<DeviceElement> elements;
   elements.reserve(m_inputDevices[deviceId].m_buttonOrAxisNames.size());
   for (const auto& [buttonOrAxisId, def] : m_inputDevices[deviceId].m_buttonOrAxisNames)
      elements.push_back({ buttonOrAxisId, def.isAxis, def.name });
   std::ranges::sort(elements, [](const DeviceElement& a, const DeviceElement& b) { return a.id < b.id; });
   return elements;
}

std::optional<float> InputManager::GetAxisPosition(uint16_t deviceId, uint16_t axisId) const
{
   if (const auto it = m_axisPositions.find(static_cast<uint32_t>(deviceId) << 16 | axisId); it != m_axisPositions.end())
      return it->second;
   return std::nullopt;
}

InputManager::DeviceType InputManager::GetDeviceType(uint16_t deviceId) const
{
   assert(deviceId < m_inputDevices.size());
   return m_inputDevices[deviceId].m_type;
}

vector<uint16_t> InputManager::GetAllDevices() const
{
   vector<uint16_t> devices;
   for (const auto& device : m_inputDevices)
      devices.push_back(device.m_id);
   return devices;
}

vector<uint32_t> InputManager::GetAllAxis() const
{
   vector<uint32_t> axis;
   for (const auto& device : m_inputDevices)
      for (const auto& [axisOrButtonId, elementDef] : device.m_buttonOrAxisNames)
         if (elementDef.isAxis)
            axis.push_back(device.m_id << 16 | axisOrButtonId);
   return axis;
}

#pragma endregion


#pragma region Events
////////////////////////////////////////////////////////////////////////////
// Events pushed by the input handlers

void InputManager::ProcessInput()
{
   if (!m_player || !m_player->m_ptable || m_headless)
      return; // only if player is running, and never in headless simulation
   m_player->m_logicProfiler.OnProcessInput();

   // A VR controller pointing at the interactive UI owns controller input: update the mode before polling handlers
   UpdateVRUIInputMode();

   // Gather input from all handlers
   for (const auto& handler : m_inputHandlers)
      handler->Update();

// While a VR controller points at the UI surface, axes bound to UI navigation
// act as a mouse wheel over the pointed pane instead of their usual bindings
#ifdef ENABLE_XR
   if (IsUIPointerScrollingActive())
   {
      // ProcessInput runs at the logic loop rate (many times per rendered frame with the multithreaded loop): scroll by elapsed time
      const uint64_t nowUs = SDL_GetTicksNS() / 1000;
      const float elapsedS = m_lastUIScrollUs == 0 ? 0.f : std::min(0.1f, static_cast<float>(nowUs - m_lastUIScrollUs) * 1e-6f);
      m_lastUIScrollUs = nowUs;
      float wheelX = 0.f, wheelY = 0.f;
      for (const auto& [axisId, position] : m_axisPositions)
      {
         if (!IsVRControllerDevice(static_cast<uint16_t>(axisId >> 16)) || position == 0.f)
            continue;
         bool navBound = false;
         wheelY += UINavWheelForAxis(axisId, position, false, navBound);
         wheelX += UINavWheelForAxis(axisId, position, true, navBound);
      }
      constexpr float scrollSpeed = 4.f; // mouse wheel units per second at full deflection
      if (wheelX != 0.f || wheelY != 0.f)
         ImGui::GetIO().AddMouseWheelEvent(wheelX * scrollSpeed * elapsedS, wheelY * scrollSpeed * elapsedS);
   }
   else
      m_lastUIScrollUs = 0;
#endif

   UpdateRumble();

   // Capture sessions only poll input to honor the exit-game cancellation binding. Gameplay,
   // autostart and UI management inputs must not perturb the scripted attract sequence.
   if (m_player->m_playMode == Player::PlayMode::CaptureAttract)
      return;

   // Handle automatic start
   if (m_player->m_ptable->m_tblAutoStartEnabled)
      Autostart(m_player->m_ptable->m_tblAutoStart, m_player->m_ptable->m_tblAutoStartRetry);
   if (m_autoStartTimestamp == 0) // Check if we've been initialized.
      m_autoStartTimestamp = SDL_GetTicks();

   // Update continuous actions
   for (const auto action : m_onUpdateActions)
      action->OnUpdate();

   // Process axis capture: if we have rested long enough, register the button release and stop capture
   if (m_buttonCaptureState == 1)
   {
      const uint64_t ms = SDL_GetTicks();
      for (ButtonMapping& bm : m_buttonCapture)
      {
         if (bm.m_buttonCapturePos != 0 && ms > bm.m_buttonCaptureStartMs + 200)
         {
            switch (bm.m_buttonCapturePos)
            {
            case -1: // Validate Pressed at -1
               bm.SetAxisReversed(true);
               bm.m_buttonCapturePos = 0;
               break;

            case -3: // Validate Pressed at 1
               bm.SetAxisReversed(false);
               bm.m_buttonCapturePos = 0;
               break;

            case 1: // Validate Released at -1 => Rest = -1, Pressed = 1
               assert(!bm.IsAxisReversed());
               bm.SetAxisThreshold(0.f);
               m_buttonCaptureState = 2;
               break;

            case 2: // Validate Released at 0 => Rest = 0, Pressed = 1 or -1
               bm.SetAxisThreshold(bm.IsAxisReversed() ? -0.5f : 0.5f);
               m_buttonCaptureState = 2;
               break;

            case 3: // Validate Released at 1 => Rest = 1, Pressed = -1
               assert(bm.IsAxisReversed());
               bm.SetAxisThreshold(0.f);
               m_buttonCaptureState = 2;
               break;
            }
         }
      }
   }

   // Perform pending device auto detection (deferred until in game UI is available)
   if (m_hasPendingLayoutApply)
   {
      m_hasPendingLayoutApply = false;
      for (auto& device : m_inputDevices)
      {
         if (!device.m_hasPendingLayoutApply)
            continue;
         const auto noAutoLayoutId = Settings::GetRegistry().GetPropertyId("Input"s, "Device." + device.m_settingsId + ".NoAutoLayout").value();
         if (s_suppressAutoLayoutProposal || m_appSettings.GetBool(noAutoLayoutId))
            device.m_hasPendingLayoutApply = false;
         else if (device.m_type == DeviceType::VRController)
         {
            // The propose-layout dialog isn't reachable in the headset before the VR controller is registered, so auto-apply
            ApplyDefaultDeviceMapping(device.m_id);
            device.m_hasPendingLayoutApply = false;
         }
         else
            m_hasPendingLayoutApply = true;
      }
   }
   if (m_hasPendingLayoutApply && m_player->m_liveUI && !m_player->m_liveUI->IsOpened())
   {
      for (auto& device : m_inputDevices)
      {
         if (device.m_hasPendingLayoutApply)
         {
            const uint16_t deviceId = device.m_id;
            const auto noAutoLayoutId = Settings::GetRegistry().GetPropertyId("Input"s, "Device." + device.m_settingsId + ".NoAutoLayout").value();
            if (m_player->m_liveUI->m_inGameUI.ProposeInputLayout(device.m_name,
                   [this, deviceId, noAutoLayoutId](bool isOk, bool isDontAskAnymore)
                   {
                      if (isOk)
                         ApplyDefaultDeviceMapping(deviceId);
                      if (isDontAskAnymore)
                         m_appSettings.Set(noAutoLayoutId, true, false);
                      m_hasPendingLayoutApply = false;
                      for (auto& device : m_inputDevices)
                      {
                         if (device.m_id != deviceId)
                            m_hasPendingLayoutApply |= device.m_hasPendingLayoutApply;
                         else
                            device.m_hasPendingLayoutApply = false;
                      }
                   }))
            {
               m_hasPendingLayoutApply = false;
            }
            break;
         }
      }
   }
}

void InputManager::HandleSDLEvent(const SDL_Event& e)
{
   if (m_sdlHandler)
      m_sdlHandler->HandleSDLEvent(e);
}

// TODO timestamp aware input: keyboard, joystick and OpenPinDev button events are applied when they are processed, so with BGFX (input
// processed outside of the physics loop, which then catches up to the current time in 1 ms steps) a press lands anywhere within the last
// poll period relative to the physics: up to a frame of timing jitter (flipper timing). Queue the events with their timestamp instead, and
// dispatch each one (script KeyDown/KeyUp, flipper actions) inside the physics loop at the step matching it, events older than the current
// physics time being applied right away. This needs precise timestamps: OpenPinDev reports and SDL joystick events have them, and Windows
// keyboard and mouse events are stamped at their reception, falling back to the ~15.6 ms system tick only during main thread stalls (see
// SDLInputHandler::MessageEventTimestamp). The flipper latency measurement (OnFlipperKeyPressed) must stay consistent with it
void InputManager::PushButtonEvent(uint16_t deviceId, uint16_t buttonId, uint64_t timestampNs, bool isPressed)
{
   m_lastButtonEventNs = timestampNs;
   if (m_player->m_playMode == Player::PlayMode::Frontend && m_player->m_liveUI != nullptr && m_player->m_liveUI->m_frontendUI.ConsumeJukeboxButtonInput(deviceId, buttonId, isPressed))
      return;
   // Discard input events until the player has been running for a few frames to avoid triggering actions during table startup
   // (during initial table load, the loading UI is displayed and interactive, so events must flow)
   if (m_player->m_overall_frames < 5 && !m_player->m_isLoading && !m_acceptStartupEvents)
      return;

   // Discard keyboard events when the UI is capturing the keyboard (e.g. for control input)
   if (deviceId == m_keyboardDeviceId && ImGui::GetCurrentContext() != nullptr && ImGui::GetIO().WantCaptureKeyboard)
      return;

   const bool captureInputOnly = m_player->m_playMode == Player::PlayMode::CaptureAttract;
   const InputAction* captureCancelAction = captureInputOnly && m_exitGameActionId < m_inputActions.size() ? m_inputActions[m_exitGameActionId].get() : nullptr;

   uint32_t id = deviceId << 16 | buttonId;

   // Discard keyboard and mouse presses while editing the table (releases still flow so that no action stays pressed),
   // except for the performance overlay which remains available as it is an application-level diagnostic display
   InputAction* const perfOverlayAction = m_inputActions[m_perfOverlayActionId].get();
   const bool filterEditorPress
      = isPressed && (deviceId == m_keyboardDeviceId || deviceId == m_mouseDeviceId) && m_player->m_liveUI != nullptr && m_player->m_liveUI->IsEditorUIOpened() && m_player->m_ptable->m_liveBaseTable == nullptr;
   if (filterEditorPress)
   {
      const auto it = m_buttonMappings.find(id);
      if (it == m_buttonMappings.end() || std::ranges::none_of(it->second, [perfOverlayAction](const ButtonMapping* mapping) { return mapping->GetMappingHandler() == perfOverlayAction; }))
         return;
   }

   if (!IsXRMappingInputSuspended(deviceId))
   {
      if (auto it = m_buttonMappings.find(id); it != m_buttonMappings.end())
      {
         const auto isAllowedMapping
            = [filterEditorPress, perfOverlayAction](const ButtonMapping* mapping) { return !filterEditorPress || mapping->GetMappingHandler() == perfOverlayAction; };
         // A press completing a chord wins over shorter bindings it also completes (longest binding wins)
         if (!captureInputOnly && isPressed && std::ranges::any_of(it->second, [&isAllowedMapping](const ButtonMapping* m) { return isAllowedMapping(m) && !m->IsPressed(); }))
         {
            if (filterEditorPress)
            {
               InputAction* editorActions[] = { perfOverlayAction };
               InputAction::ResolveChordPriority(editorActions, id, [](const ButtonMapping&) { return true; });
            }
            else
               InputAction::ResolveChordPriority(m_inputActions, id, [](const ButtonMapping&) { return true; });
         }
         for (ButtonMapping* mapping : it->second)
            if ((!captureInputOnly || mapping->GetMappingHandler() == captureCancelAction) && isAllowedMapping(mapping))
               mapping->SetPressed(isPressed);
      }
   }

   // Special handling for keyboard events to trigger custom KeyDown/KeyUp events in the script based on Windows DirectInput key codes
   if (!captureInputOnly && deviceId == m_keyboardDeviceId && !filterEditorPress)
   {
      const unsigned char dik = GetDirectInputKeyFromSDLScancode(static_cast<SDL_Scancode>(buttonId));
      if (dik != 0 && (isPressed ? (m_player->m_liveUI == nullptr || !m_player->m_liveUI->IsInGameUIOpened()) : m_scriptKeysDown.test(dik)))
      {
         m_scriptKeysDown.set(dik, isPressed);
         CComVariant rgvar[1] = { CComVariant(dik) };
         DISPPARAMS dispparams = { rgvar, nullptr, 1, 0 };
         m_player->m_ptable->FireDispID(isPressed ? DISPID_GameEvents_KeyDown : DISPID_GameEvents_KeyUp, &dispparams);
      }
   }

   if (m_buttonCaptureState == 1)
   {
      const bool wasCaptured = std::ranges::find_if(m_buttonCapture,
                                  [deviceId, buttonId](const ButtonMapping& bm) { return bm.GetDeviceId() == deviceId && bm.GetAxisOrButtonId() == buttonId; })
         != m_buttonCapture.end();
      if (!wasCaptured && isPressed)
      {
         m_buttonCapture.emplace_back(nullptr, nullptr, deviceId, buttonId);
      }
      else if (wasCaptured)
      {
         m_buttonCaptureState = 2;
      }
   }
}

// Whether an InGame UI pointer (VR controller aim) is currently hovering a
// scrollable pane of the UI surface: while active, axes bound to UI navigation
// scroll that pane instead of triggering their usual bindings
bool InputManager::IsUIPointerScrollingActive() const
{
#ifdef ENABLE_XR
   if (m_player == nullptr || m_player->m_liveUI == nullptr || !m_player->m_liveUI->IsInGameUIOpened() || m_player->m_vrDevice == nullptr || !m_player->m_vrDevice->GetUIPointer().onQuad
      || ImGui::GetCurrentContext() == nullptr)
      return false;
   // One frame stale (input runs before the UI frame update), which is fine
   const ImGuiWindow* hovered = ImGui::GetCurrentContext()->HoveredWindow;
   return hovered != nullptr && hovered->ScrollMax.y > 0.f;
#else
   return false;
#endif
}

bool InputManager::IsVRControllerDevice(const uint16_t deviceId) const { return deviceId < m_inputDevices.size() && m_inputDevices[deviceId].m_type == DeviceType::VRController; }

bool InputManager::IsVRUIInputModeActive() const
{
#ifdef ENABLE_XR
   return m_player != nullptr && m_player->m_vrDevice != nullptr && m_player->m_vrDevice->IsUILayerInteractive() && m_player->m_vrDevice->GetUIPointer().onQuad;
#else
   return false;
#endif
}

void InputManager::UpdateVRUIInputMode()
{
   const bool active = IsVRUIInputModeActive();
   if (active == m_vrUIInputModeActive)
      return;
   m_vrUIInputModeActive = active;
   if (active)
      ReleaseXRControllerMappings(SDL_GetTicksNS());
}

void InputManager::ReleaseXRControllerMappings(const uint64_t timestampNs)
{
   for (const DeviceDef& device : m_inputDevices)
   {
      if (device.m_type != DeviceType::VRController)
         continue;
      for (const auto& [deviceAndButtonId, mappings] : m_buttonMappings)
         if ((deviceAndButtonId >> 16) == device.m_id)
            for (ButtonMapping* mapping : mappings)
               mapping->SetPressed(false);
      for (const auto& [deviceAndAxisId, mappings] : m_sensorMappings)
         if ((deviceAndAxisId >> 16) == device.m_id)
            for (SensorMapping* mapping : mappings)
               mapping->SetAxisPosition(timestampNs, 0.f);
   }
}

// Signed wheel delta contributed by an axis position toward the given direction
// (positive = up for vertical, right for horizontal), honoring the binding's
// polarity. navBound reports whether the axis feeds the corresponding actions.
float InputManager::UINavWheelForAxis(uint32_t deviceAndAxisId, float position, bool horizontal, bool& navBound) const
{
   navBound = false;
   float wheel = 0.f;
   if (auto it = m_buttonMappings.find(deviceAndAxisId); it != m_buttonMappings.end())
      for (const ButtonMapping* mapping : it->second)
         if (const InputAction* action = static_cast<const InputAction*>(mapping->GetMappingHandler()))
         {
            const unsigned int actionId = action->GetActionId();
            const unsigned int posAction = horizontal ? m_uiRightActionId : m_uiUpActionId;
            const unsigned int negAction = horizontal ? m_uiLeftActionId : m_uiDownActionId;
            if (actionId == posAction || actionId == negAction)
            {
               navBound = true;
               const float signedPos = mapping->IsAxisReversed() ? -position : position;
               wheel = actionId == posAction ? signedPos : -signedPos;
            }
         }
   return wheel;
}

void InputManager::SyncButtonStates()
{
   for (const auto& handler : m_inputHandlers)
      handler->SyncButtonStates();
}

void InputManager::PushAxisEvent(uint16_t deviceId, uint16_t axisId, uint64_t timestampNs, float position)
{
   m_lastButtonEventNs = timestampNs;
   assert(-1.f <= position && position <= 1.f);

   const uint32_t id = deviceId << 16 | axisId;
   bool mappedPressed = false;
   if (const auto it = m_buttonMappings.find(id); it != m_buttonMappings.end())
      mappedPressed = std::ranges::any_of(it->second, [position](const ButtonMapping* mapping) { return mapping->ComputeAxisPressed(position); });
   if (m_player->m_playMode == Player::PlayMode::Frontend && m_player->m_liveUI != nullptr && m_player->m_liveUI->m_frontendUI.ConsumeJukeboxAxisInput(deviceId, axisId, mappedPressed))
      return;

   // Discard input events until the player has been running for a few frames to avoid triggering actions during table startup
   // (during initial table load, the loading UI is displayed and interactive, so events must flow)
   if (m_player->m_overall_frames < 5 && !m_player->m_isLoading && !m_acceptStartupEvents)
      return;

   m_axisPositions[id] = position;

   // While pointing at the UI surface, axes bound to UI navigation are fully
   // repurposed as pane scroll: none of their bindings (nav actions, sensors,
   // capture) receive them (capture is exempted to stay usable)
   if (m_buttonCaptureState == 0 && IsVRControllerDevice(deviceId) && IsUIPointerScrollingActive())
   {
      bool navBoundV = false, navBoundH = false;
      UINavWheelForAxis(id, position, false, navBoundV);
      UINavWheelForAxis(id, position, true, navBoundH);
      if (navBoundV || navBoundH)
         return;
   }

   const bool captureInputOnly = m_player->m_playMode == Player::PlayMode::CaptureAttract;
   const InputAction* captureCancelAction = captureInputOnly && m_exitGameActionId < m_inputActions.size() ? m_inputActions[m_exitGameActionId].get() : nullptr;

   if (!IsXRMappingInputSuspended(deviceId))
   {
      if (!captureInputOnly)
         if (auto it = m_sensorMappings.find(id); it != m_sensorMappings.end())
            for (auto mapping : it->second)
               mapping->SetAxisPosition(timestampNs, position);

      if (auto it = m_buttonMappings.find(id); it != m_buttonMappings.end())
      {
         // Same longest-binding-wins priority as PushButtonEvent, with the per-mapping threshold state
         if (!captureInputOnly && std::ranges::any_of(it->second, [position](const ButtonMapping* m) { return !m->IsPressed() && m->ComputeAxisPressed(position); }))
            InputAction::ResolveChordPriority(m_inputActions, id, [position](const ButtonMapping& m) { return m.ComputeAxisPressed(position); });
         for (ButtonMapping* mapping : it->second)
            if (!captureInputOnly || mapping->GetMappingHandler() == captureCancelAction)
               mapping->SetAxisPosition(position);
      }
   }

   if (!captureInputOnly)
      for (const auto& listener : m_axisListeners)
         listener();

   if (m_buttonCaptureState == 1)
   {
      // Capture is somewhat complex since we can't know beforehand if the range will be 1..-1, or -1..1, or 0..1, or 0..-1
      // Therefore:
      // . we identify the 3 possible positions (-1 / 0 / 1)
      // . when a pressed position (-1 / 1) is reached we register the axis in the capture with its pressed position and validate it against a given duration to avoid capturing the move away from the initial released position
      // . when a release one (-1 / 0 / 1) is reached for a lengthy enough rest time, we capture it as the released position (and end up the capture)
      auto it
         = std::ranges::find_if(m_buttonCapture, [deviceId, axisId](const ButtonMapping& bm) { return bm.GetDeviceId() == deviceId && bm.GetAxisOrButtonId() == axisId; });
      const bool wasCaptured = it != m_buttonCapture.end();
      const int posId = (position < -0.8f) ? 1 : (-0.2f < position && position < 0.2f) ? 2 : (position > 0.8f) ? 3 : 0;
      if (!wasCaptured && (posId == 1 || posId == 3)) // We have a pressed position (either -1 or 1), but we need to keep it long enough to validate it
      {
         m_buttonCapture.emplace_back(nullptr, nullptr, deviceId, axisId);
         m_buttonCapture.back().m_buttonCaptureStartMs = SDL_GetTicks();
         m_buttonCapture.back().m_buttonCapturePos = -posId;
      }
      else if (wasCaptured)
      {
         if (it->m_buttonCapturePos == -posId)
         {
            // We are still waiting for the validation of the pressed position (player has slightly moved). Just wait a bit more
         }
         else if (it->m_buttonCapturePos < 0)
         {
            // We have moved away from the pressed position before validating it. Discard this button from the capture
            m_buttonCapture.erase(it);
         }
         else if ((posId == 1 && !it->IsAxisReversed()) || (posId == 2) || (posId == 3 && it->IsAxisReversed()))
         {
            // We have reached a sensible rest position (either -1, 0 or 1), but we need to keep it long enough to validate it
            it->m_buttonCaptureStartMs = SDL_GetTicks();
            it->m_buttonCapturePos = posId;
         }
         else
         {
            // We have moved away from the released position before validating it. Wait for another rest position
            it->m_buttonCapturePos = 0;
         }
      }
   }
}

// Fallback for touch screens not detected at startup
void InputManager::OnTouchScreenUsed()
{
   if (m_supportsTouch || m_headless)
      return;
   PLOGI << "Touch screen used - Enabling touch support";
   m_supportsTouch = true;
   m_player->ShowTouchControlsHint();
}

void InputManager::PushTouchEvent(uint64_t touchId, uint64_t fingerId, float relativeX, float relativeY, bool isPressed)
{
   if (!isPressed)
   {
      m_touchRegions.Release(touchId, fingerId);
      return;
   }

   // Discard input events until the player has been running for a few frames to avoid triggering actions during table startup
   // (during initial table load, the loading UI is displayed and interactive, so events must flow)
   if (m_player->m_overall_frames < 5 && !m_player->m_isLoading && !m_acceptStartupEvents)
      return;

   if (m_player->IsVR())
      return;

   // The frontend is not a playfield: the gameplay touch regions (menu strip, nudges, flippers,...)
   // would fire their actions on top of its own UI. Captures do not accept gameplay input either.
   if (m_player->m_playMode == Player::PlayMode::Frontend || m_player->m_playMode == Player::PlayMode::CaptureAttract)
      return;

   // While a menu is open, touches go to the UI (the overlay hides the regions): only releases apply
   if (m_player->m_liveUI && m_player->m_liveUI->IsOpened())
      return;

   // Regions are in the UI (playfield view) orientation: rotate the window-relative position like the UI mouse position
   // (see LiveUI::AddMousePosEvent), so touches match the overlay for any view rotation, including the implicit window mode one
   float u, v;
   switch (m_player->m_liveUI ? m_player->m_liveUI->GetUIOrientation() : 0)
   {
   case 1: u = relativeY; v = 1.f - relativeX; break;
   case 2: u = 1.f - relativeX; v = 1.f - relativeY; break;
   case 3: u = 1.f - relativeY; v = relativeX; break;
   default: u = relativeX; v = relativeY; break;
   }
   m_touchRegions.Press(touchId, fingerId, u * 100.f, v * 100.f);
}

void InputManager::SetTouchLayout(TouchLayout layout)
{
   m_touchLayout = layout;
   vector<TouchRegionDef> regions;
   switch (layout)
   {
   case TouchLayout::Extended:
      regions = {
         { RECT { 0, 0, 25, 10 }, GetAddCreditActionId(0), "Credit"s },
         { RECT { 25, 0, 50, 10 }, GetExtraBallActionId(), "Extra Ball"s },
         { RECT { 50, 0, 100, 10 }, GetOpenInGameUIActionId(), "Menu"s },
         { RECT { 0, 10, 50, 50 }, GetLeftNudgeActionId(), "Left Nudge"s },
         { RECT { 50, 10, 100, 50 }, GetRightNudgeActionId(), "Right Nudge"s },
         { RECT { 0, 50, 30, 80 }, GetLeftFlipperActionId(), "Left Flipper"s },
         { RECT { 0, 50, 30, 80 }, GetStagedLeftFlipperActionId(), ""s },
         { RECT { 30, 50, 70, 80 }, GetCenterNudgeActionId(), "Center Nudge"s },
         { RECT { 70, 50, 100, 80 }, GetRightFlipperActionId(), "Right Flipper"s },
         { RECT { 70, 50, 100, 80 }, GetStagedRightFlipperActionId(), ""s },
         { RECT { 0, 80, 30, 90 }, GetLeftMagnaActionId(), "Left Magna"s },
         { RECT { 30, 80, 70, 100 }, GetLockbarActionId(), "Lockbar"s },
         { RECT { 70, 80, 100, 90 }, GetRightMagnaActionId(), "Right Magna"s },
         { RECT { 0, 90, 30, 100 }, GetStartActionId(), "Start"s },
         { RECT { 70, 90, 100, 100 }, GetLaunchBallActionId(), "Plunger"s },
      };
      break;
   case TouchLayout::Classic:
   default:
      regions = {
         { RECT { 0, 0, 50, 10 }, GetAddCreditActionId(0), "Credit"s },
         { RECT { 50, 0, 100, 10 }, GetOpenInGameUIActionId(), "Menu"s },
         { RECT { 0, 10, 50, 30 }, GetLeftMagnaActionId(), "Left Magna"s },
         { RECT { 50, 10, 100, 30 }, GetRightMagnaActionId(), "Right Magna"s },
         { RECT { 0, 30, 50, 60 }, GetLeftNudgeActionId(), "Left Nudge"s },
         { RECT { 50, 30, 100, 60 }, GetRightNudgeActionId(), "Right Nudge"s },
         { RECT { 0, 60, 30, 90 }, GetLeftFlipperActionId(), "Left Flipper"s },
         { RECT { 0, 60, 30, 90 }, GetStagedLeftFlipperActionId(), ""s },
         { RECT { 30, 60, 70, 100 }, GetCenterNudgeActionId(), "Center Nudge"s },
         { RECT { 70, 60, 100, 90 }, GetRightFlipperActionId(), "Right Flipper"s },
         { RECT { 70, 60, 100, 90 }, GetStagedRightFlipperActionId(), ""s },
         { RECT { 0, 90, 30, 100 }, GetStartActionId(), "Start"s },
         { RECT { 70, 90, 100, 100 }, GetLaunchBallActionId(), "Plunger"s },
      };
      break;
   }
   m_touchRegions.SetRegions(std::move(regions));
}

void InputManager::OnTouchActionChanged(unsigned int actionId, bool isPressed)
{
   const auto [it, isNew] = m_touchActionSlots.try_emplace(actionId, -1);
   if (isNew)
      it->second = m_inputActions[actionId]->NewDirectStateSlot();
   m_inputActions[actionId]->SetDirectState(it->second, isPressed);
}

void InputManager::SetActionDirectState(const unsigned int actionId, const bool pressed)
{
   if (actionId >= m_inputActions.size())
      return;
   const auto [it, isNew] = m_directStateSlots.try_emplace(actionId, -1);
   if (isNew)
      it->second = m_inputActions[actionId]->NewDirectStateSlot();
   m_inputActions[actionId]->SetDirectState(it->second, pressed);
}


#pragma endregion


#pragma region Action Management

void InputManager::CreateInputActions()
{

   auto keyMapping = [](const SDL_Scancode sdlScancode) { return sdlScancode == SDL_SCANCODE_UNKNOWN ? ""s : ("Key;" + std::to_string(static_cast<int>(sdlScancode))); };

   auto addKeyAction = [this, keyMapping](const string& settingId, const string& label, const SDL_Scancode sdlScancode)
   {
      auto newAction = AddAction(std::make_unique<InputAction>(this, settingId, label, sdlScancode == SDL_SCANCODE_UNKNOWN ? ""s : keyMapping(sdlScancode),
         [this](const InputAction& action, bool, bool isPressed)
         {
            if (m_player->m_liveUI && m_player->m_liveUI->IsInGameUIOpened())
            {
               if (m_buttonCaptureState != 0)
                  return;
               if (isPressed)
               {
                  const unsigned int actionId = action.GetActionId();
                  if (actionId == m_uiUpActionId || actionId == m_leftMagnaActionId)
                     m_player->m_liveUI->m_inGameUI.OnUIUpAction();
                  else if (actionId == m_uiDownActionId || actionId == m_rightMagnaActionId)
                     m_player->m_liveUI->m_inGameUI.OnUIDownAction();
                  else if (actionId == m_uiLeftActionId)
                     m_player->m_liveUI->m_inGameUI.OnUILeftAction();
                  else if (actionId == m_uiRightActionId)
                     m_player->m_liveUI->m_inGameUI.OnUIRightAction();
                  else if (actionId == m_launchBallActionId)
                     m_player->m_liveUI->m_inGameUI.OnUIResetToDefaults();
                  else if (std::ranges::find(m_addCreditActionId, actionId) != std::end(m_addCreditActionId))
                     m_player->m_liveUI->m_inGameUI.OnUICancelChanges();
                  else if (actionId == m_startActionId)
                     m_player->m_liveUI->m_inGameUI.OnUISaveChanges();
               }
               return;
            }
            CComVariant rgvar[1] = { CComVariant(0x10000 | static_cast<int>(action.GetActionId())) };
            DISPPARAMS dispparams = { rgvar, nullptr, 1, 0 };
            m_player->m_ptable->FireDispID(isPressed ? DISPID_GameEvents_KeyDown : DISPID_GameEvents_KeyUp, &dispparams);
         }));
      return newAction->GetActionId();
   };

   auto addFlipperKeyAction = [this, keyMapping](const string& settingId, const string& label, const SDL_Scancode sdlScancode)
   {
      auto newAction = AddAction(std::make_unique<InputAction>(this, settingId, label, keyMapping(sdlScancode),
         [this](const InputAction& action, bool prev, bool isPressed)
         {
            if (m_player->m_liveUI && m_player->m_liveUI->IsInGameUIOpened())
            {
               if (m_buttonCaptureState != 0)
                  return;
               if (isPressed)
               {
                  if (action.GetActionId() == m_leftFlipperActionId)
                     m_player->m_liveUI->m_inGameUI.OnUILeftAction();
                  else if (action.GetActionId() == m_rightFlipperActionId)
                     m_player->m_liveUI->m_inGameUI.OnUIRightAction();
               }
               return;
            }
            if (!m_headless && m_player->m_playfieldWnd && isPressed && m_player->IsPlaying() && m_player->ShouldHideDesktopCursor())
               SDL_HideCursor();
         
            if (action.GetActionId() == m_leftFlipperActionId)
               m_leftFlipperLastChangePollDelay = m_player->m_logicProfiler.GetPrev(FrameProfiler::ProfileSection::PROFILE_INPUT_POLL_PERIOD);

            CComVariant rgvar[1] = { CComVariant(0x10000 | static_cast<int>(action.GetActionId())) };
            DISPPARAMS dispparams = { rgvar, nullptr, 1, 0 };
            m_inFlipperKeyDispatch = isPressed;
            m_player->m_ptable->FireDispID(isPressed ? DISPID_GameEvents_KeyDown : DISPID_GameEvents_KeyUp, &dispparams);
            m_inFlipperKeyDispatch = false;
         }));
      return newAction->GetActionId();
   };

   auto addNudgeKeyAction = [this, keyMapping](const string& settingId, const string& label, const SDL_Scancode sdlScancode)
   {
      auto newAction = AddAction(std::make_unique<InputAction>(this, settingId, label, keyMapping(sdlScancode),
         [this](const InputAction& action, bool prev, bool isPressed)
         {
            if (m_player->m_liveUI && m_player->m_liveUI->IsInGameUIOpened())
               return;
            const int prevIndex = m_nudgeHandler->GetKeyboardNudgeIndex();
            CComVariant rgvar[1] = { CComVariant(0x10000 | static_cast<int>(action.GetActionId())) };
            DISPPARAMS dispparams = { rgvar, nullptr, 1, 0 };
            m_player->m_ptable->FireDispID(isPressed ? DISPID_GameEvents_KeyDown : DISPID_GameEvents_KeyUp, &dispparams);
            // Nudge used to be performed through script (digital only), then sensor support was added and later integrated into the core physics engine.
            // To support legacy tables we check if a script nudge was performed and if so, discard default nudge handling
            if (isPressed && (prevIndex == m_nudgeHandler->GetKeyboardNudgeIndex()))
            {
               constexpr float baseForce = 2.f;
               const float angle = (rand_mt_01() - 0.5f) * 15.f * baseForce;
               const float force = (0.6f + rand_mt_01() * 0.8f) * baseForce;
               // On a mirrored table, the physical left side is the table's right side
               const bool mirrored = m_player->m_tblMirrorEnabled;
               if (action.GetActionId() == (mirrored ? m_rightNudgeActionId : m_leftNudgeActionId))
                  m_nudgeHandler->ApplyKeyboardImpulse(75.f + angle, force);
               else if (action.GetActionId() == (mirrored ? m_leftNudgeActionId : m_rightNudgeActionId))
                  m_nudgeHandler->ApplyKeyboardImpulse(285.f + angle, force);
               else if (action.GetActionId() == m_centerNudgeActionId)
                  m_nudgeHandler->ApplyKeyboardImpulse(angle, force);
            }
         }));
      return newAction->GetActionId();
   };

   m_leftFlipperActionId = addFlipperKeyAction("LeftFlipper"s, "Left Flipper"s, SDL_SCANCODE_LSHIFT);
   m_rightFlipperActionId = addFlipperKeyAction("RightFlipper"s, "Right Flipper"s, SDL_SCANCODE_RSHIFT);
   m_stagedLeftFlipperActionId = addFlipperKeyAction("LeftStagedFlipper"s, "Left Staged Flipper"s, SDL_SCANCODE_LSHIFT); // SDL_SCANCODE_LGUI
   m_stagedRightFlipperActionId = addFlipperKeyAction("RightStagedFlipper"s, "Right Staged Flipper"s, SDL_SCANCODE_RSHIFT); // SDL_SCANCODE_RALT
   m_leftMagnaActionId = addKeyAction("LeftMagna"s, "Left Magna"s, SDL_SCANCODE_LCTRL);
   m_rightMagnaActionId = addKeyAction("RightMagna"s, "Right Magna"s, SDL_SCANCODE_RCTRL);
   m_uiUpActionId = addKeyAction("UIPrev"s, "UI: Navigate Previous"s, SDL_SCANCODE_UNKNOWN); // Additional UI input (cabinet input through flipper/magna/... is always mapped)
   m_uiDownActionId = addKeyAction("UINext"s, "UI: Navigate Next"s, SDL_SCANCODE_UNKNOWN);
   m_uiLeftActionId = addKeyAction("UIDecrease"s, "UI: Adjust Decrease"s, SDL_SCANCODE_UNKNOWN);
   m_uiRightActionId = addKeyAction("UIIncrease"s, "UI: Adjust Increase"s, SDL_SCANCODE_UNKNOWN);
   m_launchBallActionId = addKeyAction("LaunchBall"s, "Launch Ball"s, SDL_SCANCODE_RETURN);
   m_leftNudgeActionId = addNudgeKeyAction("LeftNudge"s, "Left Nudge"s, SDL_SCANCODE_Z);
   m_rightNudgeActionId = addNudgeKeyAction("RightNudge"s, "Right Nudge"s, SDL_SCANCODE_SLASH);
   m_centerNudgeActionId = addNudgeKeyAction("CenterNudge"s, "Center Nudge"s, SDL_SCANCODE_SPACE);
   m_tiltActionId = addKeyAction("Tilt"s, "Tilt"s, SDL_SCANCODE_T);
   m_addCreditActionId[0] = addKeyAction("Credit1"s, "Credit (1)"s, SDL_SCANCODE_5);
   m_addCreditActionId[1] = addKeyAction("Credit2"s, "Credit (2)"s, SDL_SCANCODE_4);
   m_addCreditActionId[2] = addKeyAction("Credit3"s, "Credit (3)"s, SDL_SCANCODE_3);
   m_addCreditActionId[3] = addKeyAction("Credit4"s, "Credit (4)"s, SDL_SCANCODE_6);
   m_startActionId = addKeyAction("Start"s, "Start"s, SDL_SCANCODE_1);
   // Buy-in button of modern machines (keyFront in VPMKeys.vbs, the '2' key in 10.8), not VPinMAME's debug add ball key (keyAddBall, B)
   m_extraBallActionId = addKeyAction("ExtraBall"s, "Extra Ball / Buy-In"s, SDL_SCANCODE_2);
   m_lockbarActionId = addKeyAction("Lockbar"s, "Lockbar"s, SDL_SCANCODE_LALT);

   m_pauseActionId = AddAction(
      std::make_unique<InputAction>(this, "Pause"s, "Pause Game"s, keyMapping(SDL_SCANCODE_P),
         [this](const InputAction&, bool, bool isPressed)
         {
            if (isPressed)
               m_player->SetPlayState(!m_player->IsPlaying());
         }))->GetActionId();

   m_perfOverlayActionId = AddAction(
#ifdef __APPLE__
      // macOS reserves F11 ('Show Desktop')
      std::make_unique<InputAction>(this, "PerfOverlay"s, "Toggle Perf. Overlay"s, keyMapping(SDL_SCANCODE_F1),
#else
      std::make_unique<InputAction>(this, "PerfOverlay"s, "Toggle Perf. Overlay"s, keyMapping(SDL_SCANCODE_F11),
#endif
         [this](const InputAction&, bool, bool isPressed)
         {
            if (isPressed && m_player->m_liveUI)
               m_player->m_liveUI->ToggleFPS();
         }))->GetActionId();

   m_exitGameActionId = AddAction(
      std::make_unique<InputAction>(this, "ExitGame"s, "Exit Game"s, keyMapping(SDL_SCANCODE_ESCAPE),
         [this](const InputAction& action, bool, bool isPressed)
         {
            if (isPressed && m_buttonCaptureState != 0)
               return;
            if (isPressed && m_player->m_playMode == Player::PlayMode::CaptureAttract)
            {
               if (m_player->m_captureSpec != nullptr && m_player->m_captureSpec->batchState != nullptr)
                  m_player->m_captureSpec->batchState->cancelRequested.store(true, std::memory_order_release);
               m_player->SetCloseState(Player::CS_STOP_PLAY);
            }
            else if (isPressed && m_player->m_liveUI && m_player->m_liveUI->IsInGameUIOpened())
            {
               m_player->m_liveUI->m_inGameUI.OnUINavigateBack();
            }
            else if (isPressed && m_player->m_playMode == Player::PlayMode::Frontend)
            {
               if (m_player->m_liveUI == nullptr)
                  return;
               // The frontend gets its back requests first (to close its modals); when it does
               // not consume them the exit button quits the application like the chrome's QUIT tab
               if (!m_player->m_liveUI->m_frontendUI.OnNavigateBack())
                  m_player->SetCloseState(Player::CS_CLOSE_APP);
            }
            else if (isPressed && (m_player->m_liveUI == nullptr || !m_player->m_liveUI->IsOpened()))
            {
               CComVariant rgvar[1] = { CComVariant(0x10000 | static_cast<int>(action.GetActionId())) };
               DISPPARAMS dispparams = { rgvar, nullptr, 1, 0 };
               m_player->m_ptable->FireDispID(isPressed ? DISPID_GameEvents_KeyDown : DISPID_GameEvents_KeyUp, &dispparams);
               // A play test stacked over an editor session gets back to the editor, like the Win32 editor does
               m_player->SetCloseState(m_player->HasStackedTableSession() ? Player::CS_STOP_PLAY : g_isMobile ? Player::CS_CLOSE_CAPTURE_SCREENSHOT : g_isStandalone ? Player::CS_CLOSE_APP : Player::CS_STOP_PLAY);
            }
         }))->GetActionId();

   m_openInGameUIActionId = AddAction(
      std::make_unique<InputAction>(this, "InGameUI"s, "Toggle InGame UI"s, keyMapping(SDL_SCANCODE_F12),
         [this](const InputAction&, bool, bool isPressed)
         {
            if (isPressed && (m_buttonCaptureState != 0 || m_player->m_playMode == Player::PlayMode::CaptureAttract))
               return;
            if (m_player->m_liveUI == nullptr)
               return;
            if (isPressed && !m_player->m_liveUI->IsOpened())
            {
               m_player->m_liveUI->OpenInGameUI();
            }
            else if (isPressed && m_player->m_liveUI->IsInGameUIOpened())
            {
               m_player->m_liveUI->m_inGameUI.OnUINavigateBack();
            }
         }))->GetActionId();

   auto volumeDown = AddAction(std::make_unique<InputAction>(this, "VolumeDown"s, "Volume Down"s, keyMapping(SDL_SCANCODE_MINUS),
      [this](const InputAction&, bool, bool isPressed)
      {
         if (!isPressed)
            return;
         m_player->m_backglassVolume = clamp(m_player->m_backglassVolume - 0.01f, 0.f, 1.f);
         m_player->m_playfieldVolume = clamp(m_player->m_playfieldVolume - 0.01f, 0.f, 1.f);
         m_player->UpdateVolume();
         if (m_player->m_liveUI)
            m_volumeNotificationId = m_player->m_liveUI->PushNotification(std::format("Volume: {:3.0f}%", m_player->m_backglassVolume * 100.f), 500, m_volumeNotificationId);
      }));
   volumeDown->SetRepeatPeriod(75);
   m_volumeDownActionId = volumeDown->GetActionId();

   auto volumeUp = AddAction(std::make_unique<InputAction>(this, "VolumeUp"s, "Volume Up"s, keyMapping(SDL_SCANCODE_EQUALS),
      [this](const InputAction&, bool, bool isPressed)
      {
         if (!isPressed)
            return;
         m_player->m_backglassVolume = clamp(m_player->m_backglassVolume + 0.01f, 0.f, 1.f);
         m_player->m_playfieldVolume = clamp(m_player->m_playfieldVolume + 0.01f, 0.f, 1.f);
         m_player->UpdateVolume();
         if (m_player->m_liveUI)
            m_volumeNotificationId = m_player->m_liveUI->PushNotification(std::format("Volume: {:3.0f}%", m_player->m_backglassVolume * 100.f), 500, m_volumeNotificationId);
      }));
   volumeUp->SetRepeatPeriod(75);
   m_volumeUpActionId = volumeUp->GetActionId();

   m_rulesActionId = AddAction(
      std::make_unique<InputAction>(this, "ShowRules"s, "Show Rules"s, ""s,
         [this](const InputAction&, bool, bool isPressed)
         {
            if (!isPressed || m_player->m_liveUI == nullptr)
               return;
            if (m_player->m_liveUI->m_inGameUI.IsOpened("table/rules"s))
               m_player->m_liveUI->HideUI();
            else
            {
               m_player->m_liveUI->HideUI();
               m_player->m_liveUI->OpenInGameUI("table/rules"s);
            }
         }))->GetActionId();

   m_slamTiltActionId = addKeyAction("SlamTilt"s, "Slam Tilt"s, SDL_SCANCODE_HOME);
   m_coinDoorActionId = addKeyAction("CoinDoor"s, "Coin Door"s, SDL_SCANCODE_END);
   m_resetActionId = addKeyAction("Reset"s, "Reset"s, SDL_SCANCODE_F3);
   static constexpr SDL_Scancode serviceKeys[8]
      = { SDL_SCANCODE_7, SDL_SCANCODE_8, SDL_SCANCODE_9, SDL_SCANCODE_0, SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_PAGEUP, SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN };
   for (int i = 0; i < 8; ++i)
      m_serviceActionId[i] = addKeyAction("Service" + std::to_string(i + 1), "Service Button #" + std::to_string(i + 1), serviceKeys[i]);

   auto vrCenter = AddAction(std::make_unique<InputAction>(this, "VRCenter"s, "Align VR view"s, keyMapping(SDL_SCANCODE_KP_5),
      [this](InputAction& action, bool wasPressed, bool isPressed)
      {
         if (!isPressed || !m_player->IsVR())
            action.SetRepeatPeriod(-1);
         else
         {
            if (m_player->m_vrDevice->IsUILayerInteractive())
               m_player->m_vrDevice->RecenterUILayer();
            else
               m_player->m_vrDevice->RecenterRoom();
            action.SetRepeatPeriod(wasPressed ? 5 : 250); // Single recenter then continuous if kept pressed
         }
      }));
   auto addVRPositionAction = [this, keyMapping](const string& settingId, const string& label, const SDL_Scancode sdlScancode, vec3 direction)
   {
      auto newAction = AddAction(std::make_unique<InputAction>(this, settingId, label, keyMapping(sdlScancode),
         [this, direction](InputAction& action, bool wasPressed, bool isPressed)
         {
            if (!isPressed || !m_player->IsVR() || m_player->m_vrDevice == nullptr)
               action.SetRepeatPeriod(-1);
            else
            {
               const float scale = wasPressed ? 0.1f : 1.f;
               if (m_player->m_vrDevice->IsUILayerInteractive())
                  m_player->m_vrDevice->OffsetUILayer(scale * direction.x, scale * direction.y, scale * direction.z);
               else
                  m_player->m_vrDevice->OffsetRoom(scale * direction.x, scale * direction.y, scale * direction.z);
               action.SetRepeatPeriod(wasPressed ? 5 : 250); // Single step then continuous slow move if kept pressed
            }
         }));
      return newAction->GetActionId();
   };
   auto vrUp = addVRPositionAction("VRUp"s, "Move VR view up"s, SDL_SCANCODE_KP_8, vec3(0.f, 0.f, 1.f));
   auto vrDown = addVRPositionAction("VRDown"s, "Move VR view down"s, SDL_SCANCODE_KP_2, vec3(0.f, 0.f, -1.f));
   auto vrFront = addVRPositionAction("VRFront"s, "Move VR view to the front"s, SDL_SCANCODE_UNKNOWN, vec3(0.f, 1.f, 0.f));
   auto vrBack = addVRPositionAction("VRBack"s, "Move VR view to the back"s, SDL_SCANCODE_UNKNOWN, vec3(0.f, -1.f, 0.f));
   auto vrLeft = addVRPositionAction("VRLeft"s, "Move VR view to the left"s, SDL_SCANCODE_UNKNOWN, vec3(-1.f, 0.f, 0.f));
   auto vrRight = addVRPositionAction("VRRight"s, "Move VR view to the right"s, SDL_SCANCODE_UNKNOWN, vec3(1.f, 0.f, 0.f));
   m_vrViewCenterActionId = vrCenter->GetActionId();
   m_vrViewUpActionId = vrUp;
   m_vrViewDownActionId = vrDown;
   m_vrViewLeftActionId = vrLeft;
   m_vrViewRightActionId = vrRight;
   m_vrViewFrontActionId = vrFront;
   m_vrViewBackActionId = vrBack;
#ifdef ENABLE_XR
   auto vrControllerCalibration = AddAction(std::make_unique<InputAction>(this, "VRControllerCalibration"s, "Align VR view using controllers"s, ""s,
      [this](InputAction& action, bool wasPressed, bool isPressed)
      {
         if (isPressed && m_player->IsVR())
         {
            m_player->m_vrDevice->EnableControllerRecenter(!m_player->m_vrDevice->IsControllerRecenterEnabled());
            if (m_player->m_liveUI)
               m_player->m_liveUI->m_inGameUI.RequestRebuildAll(); // The VR settings page shows whether the lockbar width is measured
         }
      }));
   m_vrControllerViewCenteringActionId = vrControllerCalibration->GetActionId();
   #endif

   AddAction(std::make_unique<InputAction>(this, "GenTournament"s, "Create Tournament File"s, keyMapping(SDL_SCANCODE_LALT) + " & " + keyMapping(SDL_SCANCODE_1),
      [this](const InputAction&, bool, bool isPressed)
      {
         if ((m_player->m_liveUI && m_player->m_liveUI->IsInGameUIOpened()) || !isPressed)
            return;
         if (m_player->m_ptable->TournamentModePossible())
            VPX::TournamentFile::GenerateTournamentFile();
      }));

   AddAction(std::make_unique<InputAction>(this, "DebugBalls"s, "Debug Balls"s, keyMapping(SDL_SCANCODE_O),
      [this](const InputAction&, bool, bool isPressed)
      {
         if ((m_player->m_liveUI && m_player->m_liveUI->IsInGameUIOpened()) || !isPressed || m_player->m_playMode == Player::PlayMode::CaptureAttract)
            return;
         m_player->m_debugBalls = !m_player->m_debugBalls;
      }));

   AddAction(std::make_unique<InputAction>(this, "Debugger"s, "Open Debugger"s, keyMapping(SDL_SCANCODE_D),
      [this](const InputAction&, bool, bool isPressed)
      {
         m_gameStartedOnce = true; // disable autostart as player as requested debugger instead
         if ((m_player->m_liveUI && m_player->m_liveUI->IsInGameUIOpened()) || !isPressed || m_player->m_playMode == Player::PlayMode::CaptureAttract)
            return;
         m_player->m_showDebugger = true;
      }));

   AddAction(std::make_unique<InputAction>(this, "ToggleStereo"s, "Select Stereo Mode"s, keyMapping(SDL_SCANCODE_F10),
      [this](const InputAction&, bool, bool isPressed)
      {
         if ((m_player->m_liveUI && m_player->m_liveUI->IsEditorUIOpened()) || !isPressed)
            return;
         if (m_player->m_playMode == Player::PlayMode::Frontend)
         {
            if (m_player->m_liveUI == nullptr)
               return;
            // A frontend session has no stereo display to toggle: the action switches the
            // session between VR and the desktop instead (when a VR session can run)
            VPX::Frontend::FrontendUI& frontend = m_player->m_liveUI->m_frontendUI;
            if (frontend.IsVRAvailable())
               frontend.RestartFrontendSession(m_player->IsVR() ? Player::VROverride::ForceOff : Player::VROverride::ForceOn);
            return;
         }
         if (m_player->m_renderer == nullptr)
            return;
         if (Is3DTVStereoMode(m_player->m_renderer->m_stereo3D) || IsAnaglyphStereoMode(m_player->m_renderer->m_stereo3D))
         { // Toggle stereo on/off
            m_player->m_renderer->m_stereo3Denabled = !m_player->m_renderer->m_stereo3Denabled;
         }
         else if (m_player->m_renderer->m_stereo3D == STEREO_VR)
         { // Toggle desktop display mode
            m_player->m_renderer->m_vrDesktop = static_cast<VRDesktopMode>((static_cast<int>(m_player->m_renderer->m_vrDesktop) + 1) % (static_cast<int>(VRDesktopMode::Both) + 1));
            if (m_player->m_liveUI)
               m_player->m_liveUI->PushNotification(m_player->m_renderer->m_vrDesktop == VRDesktopMode::Disabled ? "Desktop display disabled"s // Will only display in headset
                  : m_player->m_renderer->m_vrDesktop == VRDesktopMode::All                                   ? "Desktop display switched to all displays"s
                  : m_player->m_renderer->m_vrDesktop == VRDesktopMode::Playfield                             ? "Desktop display switched to playfield only"s
                  : m_player->m_renderer->m_vrDesktop == VRDesktopMode::Left                                  ? "Desktop display switched to left eye"s
                  : m_player->m_renderer->m_vrDesktop == VRDesktopMode::Right                                 ? "Desktop display switched to right eye"s
                                                                                                              : "Desktop display switched to both eyes"s,
               2000);
         }
         if (m_player->IsVR())
         {
            // The OS cursor is only hidden when the desktop display presents a game surface (scene render modes)
            if (!m_headless && m_player->m_playfieldWnd && m_player->ShouldHideDesktopCursor())
               SDL_HideCursor();
            else
               SDL_ShowCursor();
         }
         m_player->m_renderer->InvalidateLayout();
         m_player->m_renderer->UpdateStereoShaderState();
         if (m_player->m_renderer->IsUsingStaticPrepass())
         {
            m_player->m_renderer->DisableStaticPrePass(true);
            m_player->m_renderer->DisableStaticPrePass(false);
         }
      }));

   auto addJoyCustomAction = [this](const string& settingId, const string& label)
   {
      auto newAction = AddAction(std::make_unique<InputAction>(this, settingId, label, ""s,
         [this](const InputAction& action, bool, bool isPressed)
         {
            if (m_player->m_liveUI && m_player->m_liveUI->IsInGameUIOpened())
               return;
            CComVariant rgvar[1] = { CComVariant(0x10000 | static_cast<int>(action.GetActionId())) };
            DISPPARAMS dispparams = { rgvar, nullptr, 1, 0 };
            m_player->m_ptable->FireDispID(isPressed ? DISPID_GameEvents_KeyDown : DISPID_GameEvents_KeyUp, &dispparams);
         }));
      return newAction->GetActionId();
   };
   m_joyCustomActionId[0] = addJoyCustomAction("Custom1"s, "Custom Button #1"s);
   m_joyCustomActionId[1] = addJoyCustomAction("Custom2"s, "Custom Button #2"s);
   m_joyCustomActionId[2] = addJoyCustomAction("Custom3"s, "Custom Button #3"s);
   m_joyCustomActionId[3] = addJoyCustomAction("Custom4"s, "Custom Button #4"s);

   auto addMouseClickAction = [this](const string& settingId, const string& label, const uint8_t sdlButton)
   {
      auto newAction = AddAction(std::make_unique<InputAction>(this, settingId, label, ""s,
         [this, sdlButton](const InputAction&, bool, bool isPressed)
         {
            if (m_headless)
               return;
            // Without an enumerated mouse (e.g. a cabinet or VR setup), the click is sent as coming from the global mouse (id 0)
            int nMice = 0;
            SDL_MouseID* mice = SDL_GetMice(&nMice);
            const SDL_MouseID mouseId = (mice != nullptr && nMice > 0) ? mice[0] : 0;
            if (mice)
               SDL_free(mice);
            SDL_Event event;
            SDL_zero(event);
            event.type = isPressed ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
            event.common.timestamp = SDL_GetTicksNS();
            event.button.which = mouseId;
            event.button.button = sdlButton;
            event.button.down = isPressed;
            event.button.clicks = 1;
            SDL_Window* const core = m_player->m_playfieldWnd ? m_player->m_playfieldWnd->GetCore() : nullptr;
            event.button.windowID = core ? SDL_GetWindowID(core) : 0;
            SDL_GetMouseState(&event.button.x, &event.button.y);
            SDL_PushEvent(&event);
         }));
      return newAction->GetActionId();
   };
   m_mouseLeftActionId = addMouseClickAction("MouseLeft"s, "Left Mouse Click"s, SDL_BUTTON_LEFT);
   m_mouseRightActionId = addMouseClickAction("MouseRight"s, "Right Mouse Click"s, SDL_BUTTON_RIGHT);
}

InputAction* InputManager::AddAction(std::unique_ptr<InputAction>&& action)
{
   action->SetActionId(static_cast<int>(m_inputActions.size()));
   m_inputActions.push_back(std::move(action));
   return m_inputActions.back().get();
}


bool InputManager::IsPressed(int actionId) const
{
   assert(0 <= actionId && actionId < static_cast<int>(m_inputActions.size()));
   return m_inputActions[actionId]->IsPressed();
}

int InputManager::GetWindowVirtualKeyForAction(unsigned int actionId) const
{
   #ifdef VPX_HAS_WIN32_SDK
      // Very basic and inefficient way of searching for a keyboard mapping, but this is only used once to detect table mirroring
      assert(0 <= (int)actionId && actionId < static_cast<unsigned int>(m_inputActions.size()));
      vector<ButtonMapping> mapping;
      for (unsigned char vk = VK_ESCAPE; vk <= VK_OEM_3; vk++)
      {
         SDL_Scancode scancode = GetSDLScancodeFromWin32VirtualKey(vk);
         if (scancode == SDL_SCANCODE_UNKNOWN)
            continue;
         mapping.clear();
         mapping.emplace_back(nullptr, nullptr, m_keyboardDeviceId, static_cast<uint16_t>(scancode));
         if (m_inputActions[actionId]->HasMapping(mapping))
            return vk;
      }
   #endif
   return 0;
}

void InputManager::Register(ButtonMapping* mapping)
{
   const uint32_t deviceAndButtonId = mapping->GetDeviceId() << 16 | mapping->GetAxisOrButtonId();
   if (auto it = m_buttonMappings.find(deviceAndButtonId); it != m_buttonMappings.end())
   {
      assert(std::ranges::find(it->second, mapping) == it->second.end());
      it->second.push_back(mapping);
   }
   else
      m_buttonMappings.emplace(deviceAndButtonId, vector { mapping });
}

void InputManager::Unregister(ButtonMapping* mapping)
{
   const uint32_t deviceAndButtonId = mapping->GetDeviceId() << 16 | mapping->GetAxisOrButtonId();
   if (auto it = m_buttonMappings.find(deviceAndButtonId); it != m_buttonMappings.end())
      std::erase(it->second, mapping);
}

// Allow plugins to react to action event, eventually disabling local processing
bool InputManager::OnInputActionStateChanged(InputAction* action)
{
   // Before the plugins, which may handle the flipper keys themselves (e.g. sent to the ROM)
   if (action->IsPressed())
   {
      const unsigned int id = action->GetActionId();
      if (id == m_leftFlipperActionId || id == m_stagedLeftFlipperActionId)
         OnFlipperKeyPressed(true);
      else if (id == m_rightFlipperActionId || id == m_stagedRightFlipperActionId)
         OnFlipperKeyPressed(false);
   }
   VPXActionEvent event { static_cast<VPXAction>(action->GetActionId()), action->IsPressed(), 1 };
   m_player->m_pluginAPI.BroadcastVPXMsg(m_onActionEventMsgId, &event);
   return event.enableVPXProcessing != 0;
}

void InputManager::Register(SensorMapping* mapping)
{
   const uint32_t deviceAndAxisId = mapping->GetDeviceId() << 16 | mapping->GetAxisId();
   auto it = m_sensorMappings.find(deviceAndAxisId);
   if (it != m_sensorMappings.end())
   {
      assert(std::ranges::find(it->second, mapping) == it->second.end());
      it->second.push_back(mapping);
   }
   else
      m_sensorMappings.emplace(deviceAndAxisId, vector { mapping });
}

void InputManager::Unregister(SensorMapping* mapping)
{
   const uint32_t deviceAndAxisId = mapping->GetDeviceId() << 16 | mapping->GetAxisId();
   auto it = m_sensorMappings.find(deviceAndAxisId);
   if (it != m_sensorMappings.end())
      std::erase(it->second, mapping);
}

string InputManager::GetMappingLabel(const vector<ButtonMapping>& mappings) const
{
   std::stringstream result;
   bool firstAnd = true;
   for (const ButtonMapping& mapping : mappings)
   {
      if (!firstAnd)
         result << " and ";
      switch (GetDeviceType(mapping.GetDeviceId()))
      {
      case DeviceType::Keyboard:
         result << '\'';
         // SDL_GetScancodeName does not apply the active keyboard layout, therefore not corresponding to what the user expects
         //result << SDL_GetScancodeName(static_cast<SDL_Scancode>(mapping.m_buttonId));
         result << SDL_GetKeyName(SDL_GetKeyFromScancode(static_cast<SDL_Scancode>(mapping.GetAxisOrButtonId()), SDL_KMOD_NONE, false));
         result << '\'';
         break;

      default:
         result << GetDeviceName(mapping.GetDeviceId());
         result << " - ";
         result << GetDeviceElementName(mapping.GetDeviceId(), mapping.GetAxisOrButtonId());
         break;
      }
      firstAnd = false;
   }
   return result.str();
}

void InputManager::RegisterOnUpdate(InputAction* action)
{
   m_onUpdateActions.push_back(action);
}

void InputManager::UnregisterOnUpdate(InputAction* action)
{
   std::erase(m_onUpdateActions, action);
}

void InputManager::StartButtonCapture()
{
   assert(m_buttonCaptureState != 1);
   m_buttonCaptureState = 1;
   m_buttonCapture.clear();
}

void InputManager::EndButtonCapture()
{
   m_buttonCaptureState = 0;
   m_buttonCapture.clear();
}

#pragma endregion



void InputManager::PlayRumble(const float lowFrequencySpeed, const float highFrequencySpeed, const int ms_duration)
{
   if (m_headless || m_rumbleMode == 0)
      return;

   // SDL_RumbleJoystick cancels whatever is playing on every call, so forwarding calls as they come lets the last
   // caller win, however weak (a plunger release calls every 2 ms while its spring rings down). Pulses are
   // therefore collected here and mixed per motor.
   // A slider that did not quite reach zero must not leave a faint pulse behind once the motor curve lifts it
   float low = saturate(lowFrequencySpeed);
   float high = saturate(highFrequencySpeed);
   if (low < RUMBLE_OFF_LEVEL)
      low = 0.f;
   if (high < RUMBLE_OFF_LEVEL)
      high = 0.f;
   if (low <= 0.f && high <= 0.f)
      return;
   const uint64_t now = SDL_GetTicks();

   std::lock_guard<std::mutex> lock(m_rumbleMutex);
   // Take a free slot. With all slots busy, a pulse that would not change the mix - no stronger on either motor
   // and not outlasting it - is not needed; anything else replaces the weakest.
   const uint64_t endMs = now + static_cast<uint64_t>(max(ms_duration, 1));
   int slot = -1;
   float weakest = 2.f;
   float mixLow = 0.f;
   float mixHigh = 0.f;
   uint64_t mixEndMs = 0;
   for (int i = 0; i < RUMBLE_PULSE_SLOTS; i++)
   {
      const RumblePulse& p = m_rumblePulses[i];
      if (p.endMs <= now)
      {
         slot = i;
         break;
      }
      mixLow = max(mixLow, p.low);
      mixHigh = max(mixHigh, p.high);
      mixEndMs = max(mixEndMs, p.endMs);
      if (max(p.low, p.high) < weakest)
      {
         weakest = max(p.low, p.high);
         slot = i;
      }
   }
   if (m_rumblePulses[slot].endMs > now && low <= mixLow && high <= mixHigh && endMs <= mixEndMs)
      return;
   m_rumblePulses[slot] = { low, high, endMs };
   // Start kick: a new pulse at hit level gets it when it raises the mix or when no kick is running any more. It
   // is decided here, per event, and not from the size of a step of the mix: the physics delivers one hit as a
   // ramp of contacts a few milliseconds apart, whose single steps never exceed any threshold on their own, and a
   // second hit of the same strength as a running one must be felt as its own hit.
   if (low >= RUMBLE_KICK_MIN_LEVEL && (low > m_rumbleMixLow || now >= m_rumbleKickLowEndMs))
      m_rumbleKickLowEndMs = now + RUMBLE_KICK_MS;
   if (high >= RUMBLE_KICK_MIN_LEVEL && (high > m_rumbleMixHigh || now >= m_rumbleKickHighEndMs))
      m_rumbleKickHighEndMs = now + RUMBLE_KICK_MS;
   // A pulse that the new one covers on both motors is over: its event has been superseded, and letting it
   // resurface once the new pulse ends would play a vibration for something long past
   for (int i = 0; i < RUMBLE_PULSE_SLOTS; i++)
      if (i != slot && m_rumblePulses[i].endMs > now && m_rumblePulses[i].low <= low && m_rumblePulses[i].high <= high)
         m_rumblePulses[i].endMs = now;
   // The output is sent by UpdateRumble (after each physics update and on input processing), not from here: most pulses come from
   // the physics steps, which must not wait on the synchronous device call (HID report, possibly over Bluetooth)
}

void InputManager::UpdateRumble()
{
   if (m_headless)
      return;
   std::lock_guard<std::mutex> lock(m_rumbleMutex);
   if (m_rumbleMode == 0)
   {
      // Switched off while something was playing: silence the device and forget the pulses
      if (m_rumbleSentLow != 0.f || m_rumbleSentHigh != 0.f)
      {
         for (RumblePulse& p : m_rumblePulses)
            p.endMs = 0;
         UpdateRumbleOutput(SDL_GetTicks());
      }
      return;
   }
   UpdateRumbleOutput(SDL_GetTicks());
}

void InputManager::UpdateRumbleOutput(const uint64_t now)
{
   // Strongest active pulse per motor; the output lasts until the last active pulse ends and is re-evaluated
   // every frame, so it steps down to the next pulse once the strongest has run out.
   float low = 0.f;
   float high = 0.f;
   uint64_t endMs = 0;
   for (const RumblePulse& p : m_rumblePulses)
   {
      if (p.endMs <= now)
         continue;
      low = max(low, p.low);
      high = max(high, p.high);
      endMs = max(endMs, p.endMs);
   }
   // The kick (see PlayRumble) is flagged for RUMBLE_KICK_MS, for handlers driving motors that need it to spin up. It ends
   // early when the mix falls: the pulse that earned it is over and a weaker remainder must not be kicked.
   if (low < m_rumbleMixLow)
      m_rumbleKickLowEndMs = 0;
   if (high < m_rumbleMixHigh)
      m_rumbleKickHighEndMs = 0;
   m_rumbleMixLow = low;
   m_rumbleMixHigh = high;
   const bool kickLow = low > 0.f && now < m_rumbleKickLowEndMs;
   const bool kickHigh = high > 0.f && now < m_rumbleKickHighEndMs;
   if (low == m_rumbleSentLow && high == m_rumbleSentHigh && endMs == m_rumbleSentEndMs && kickLow == m_rumbleSentKickLow && kickHigh == m_rumbleSentKickHigh)
      return;
   m_rumbleSentLow = low;
   m_rumbleSentHigh = high;
   m_rumbleSentEndMs = endMs;
   m_rumbleSentKickLow = kickLow;
   m_rumbleSentKickHigh = kickHigh;
   //!! TODO synchronous on the logic thread with m_rumbleMutex held: a slow device (e.g. Bluetooth gamepad) stalls the game loop, send from a rumble thread
   SendRumble(low, high, (endMs > now) ? static_cast<int>(endMs - now) : 0, kickLow, kickHigh);
}

void InputManager::SendRumble(const float low, const float high, const int ms_duration, const bool kickLow, const bool kickHigh)
{
   for (const auto& handler : m_inputHandlers)
      handler->PlayRumble(low, high, ms_duration, kickLow, kickHigh);

   #if defined(__LIBVPINBALL__) && defined(__APPLE__)
      VPinballLib::VPinballLib::PlayRumble(low, high, (unsigned int)ms_duration);
   #endif
}

void InputManager::PlayFlipperContactRumble(const float normalImpactSpeed)
{
   if (m_rumbleFlipperContact < RUMBLE_OFF_LEVEL)
      return;

   // Impact speed summed over the contacts of a hit (see HitFlipper::Collide). Up to two units it is a light touch,
   // a held ball rolling on the flipper, and stays a faint pulse. From 2 to 5 the scale is steeper so that a ball
   // dropping back onto the flipper reaches the kick level at 5. Above that the level rises slowly up to 30, where
   // only a ball arriving at full speed gets, so an ordinary contact stays below a slingshot and only those stand
   // out. Both motors are driven,
   // since short pulses on the high frequency motor alone are barely noticeable; the small one at 0.7 of the
   // impact, like the plunger, so the click does not get sharper than the thump.
   const float s = fabsf(normalImpactSpeed);
   const float impact = clamp(s < 2.f ? s * 0.06f : s < 5.f ? 0.12f + (s - 2.f) * 0.14f : 0.54f + (s - 5.f) * (0.46f / 25.f), 0.05f, 1.f);
   // The level saturates early, so above it the length carries the strength: the motors need longer than the
   // short touch pulse to reach full amplitude, so that pulse is cut off before they get there. A touch stays
   // short, a hit runs long enough for the motors to arrive, and the hardest ones run as long as the plunger
   // strike.
   const int ms = s < 5.f ? 120 : 150 + static_cast<int>(100.f * clamp((s - 5.f) * (1.f / 25.f), 0.f, 1.f));
   PlayRumble(impact * 0.8f * m_rumbleFlipperContact, impact * 0.7f * m_rumbleFlipperContact, ms);
}

void InputManager::PlayBumperRumble()
{
   if (m_rumbleBumper < RUMBLE_OFF_LEVEL)
      return;
   // The former fixed 0.10/0.05 for 100 ms is below what the motors render
   PlayRumble(0.6f * m_rumbleBumper, 0.35f * m_rumbleBumper, 150);
}

void InputManager::PlaySlingshotRumble()
{
   if (m_rumbleSlingshot < RUMBLE_OFF_LEVEL)
      return;
   // 0.5 was still missed now and then, twice that always comes through
   PlayRumble(0.8f * m_rumbleSlingshot, 0.5f * m_rumbleSlingshot, 150);
}

void InputManager::PlayPlungerRumble(const float fireSpeed)
{
   if (m_rumblePlunger < RUMBLE_OFF_LEVEL)
      return;
   // fireSpeed is signed (negative on the forward stroke) and PlayRumble saturates to 0..1, so the strongest
   // bounce, the one that strikes the ball, used to be clamped to silence: only the magnitude matters. 0.15
   // rather than the former 0.05 so the spring rebounds are felt as the rattle after the strike.
   const float speed = fabsf(fireSpeed) * 0.15f;
   PlayRumble(speed * m_rumblePlunger, speed * m_rumblePlunger, 60);
}

void InputManager::PlayPlungerLaunchRumble(const float impact)
{
   if (m_rumblePlunger < RUMBLE_OFF_LEVEL)
      return;
   // A launch shakes the whole cabinet, so at full impact this is the longest and strongest pulse; a ball
   // rolling back onto the tip is a short light clack.
   const float i = clamp(impact, 0.f, 1.f);
   if (i <= 0.f)
      return;
   // A short pulse is only felt with the start kick, so a light contact is told apart from the strike by its
   // length (the kick alone, 80 ms) rather than by a lower level; the full strike runs 250 ms
   const float s = (0.45f + 0.55f * i) * m_rumblePlunger;
   PlayRumble(s, 0.6f * s, 80 + static_cast<int>(170.f * i));
}

void InputManager::PlayFlipperButtonRumble()
{
   if (m_rumbleFlipperButton < RUMBLE_OFF_LEVEL)
      return;
   // A solenoid is a thump, not a buzz, so both motors carry it. Kept below the kick level on purpose: the
   // ball hit that follows a few tens of milliseconds later is the bigger event and must stand out.
   PlayRumble(0.35f * m_rumbleFlipperButton, 0.2f * m_rumbleFlipperButton, 150);
}

void InputManager::PlayBallBallRumble(const float impactSpeed)
{
   if (m_rumbleBallBall < RUMBLE_OFF_LEVEL)
      return;
   // Same scale as the flipper contact (roughly 17 units for a hard hit). Steel on steel is a short, sharp clack,
   // so the high frequency motor carries most of it.
   const float impact = clamp(fabsf(impactSpeed) * 0.06f, 0.08f, 1.f);
   PlayRumble(impact * 0.35f * m_rumbleBallBall, impact * 0.9f * m_rumbleBallBall, 70);
}

void InputManager::PlayNudgeRumble(const Vertex2D& cabinetAcceleration)
{
   if (m_nudgeRumbleCooldownMs > 0)
   {
      m_nudgeRumbleCooldownMs--;
      return;
   }
   if (m_rumbleNudge < RUMBLE_OFF_LEVEL)
      return;

   // Full rumble at the peak acceleration of a strong nudge, and nothing below 1 m/s^2 which the intent handler ignores.
   // The cooldown keeps the decaying cabinet oscillation from retriggering
   constexpr float thresholdAcceleration = 1.f; // m/s^2
   constexpr float fullAcceleration = VPX::Physics::NudgeSensor::StrongNudgeAcceleration; // m/s^2
   const float acceleration = cabinetAcceleration.Length();
   if (acceleration < thresholdAcceleration)
      return;

   const float impact = clamp(acceleration / fullAcceleration, 0.1f, 1.f);
   PlayRumble(impact * m_rumbleNudge, impact * 0.5f * m_rumbleNudge, 80);
   m_nudgeRumbleCooldownMs = 200;
}

void InputManager::Autostart(const uint32_t initialDelayMs, const uint32_t retryDelayMs)
{
   // Don't perform autostart if a game has been started once.
   // Note that this is hacky/buggy as it rely on the table to create ball only on game start
   // while lots of tables do create balls on startup instead.
   if (m_gameStartedOnce)
      return;
   if (!m_player->m_vball.empty())
   {
      m_gameStartedOnce = true;
      return;
   }

   const uint64_t now = SDL_GetTicks();
   if (m_autoStartTimestamp == 0)
   {
      m_autoStartTimestamp = now;
      return;
   }

   const uint64_t elapsed = now - m_autoStartTimestamp;
   if (m_autoStartPressed // Start button is down.
      && (elapsed > 100)) // Start button has been down for at least 0.10 seconds.
   {
      // Release start.
      m_autoStartTimestamp = now;
      m_autoStartPressed = false;
      if (m_autoStartDirectStateSlot != -1)
         m_inputActions[m_startActionId]->SetDirectState(m_autoStartDirectStateSlot, false);
      PLOGD << "Autostart: Release";
   }
   else if (!m_autoStartPressed                                       // Start button is up.
       && (    ( m_autoStartDoneOnce && (elapsed > retryDelayMs))     // Not started and last attempt was at least AutoStartRetry seconds ago.
            || (!m_autoStartDoneOnce && (elapsed > initialDelayMs)))) // Never attempted and autostart time has elapsed.
   {
      // Press start.
      m_autoStartTimestamp = now;
      m_autoStartPressed = true;
      m_autoStartDoneOnce = true;
      if (m_autoStartDirectStateSlot == -1)
         m_autoStartDirectStateSlot = m_inputActions[m_startActionId]->NewDirectStateSlot();
      m_inputActions[m_startActionId]->SetDirectState(m_autoStartDirectStateSlot, true);
      PLOGD << "Autostart: Press";
   }
}


#ifdef _WIN32
// Somewhat hacky code to handle accessibility features and OS levels shortcuts but done as per Microsoft recommendations
// See: https://learn.microsoft.com/en-us/windows/win32/dxtecharts/disabling-shortcut-keys-in-games

LRESULT CALLBACK InputManager::LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam)
{
   if (auto p = reinterpret_cast<KBDLLHOOKSTRUCT*>(lParam); //
      nCode == HC_ACTION //
      && (wParam == WM_KEYDOWN || wParam == WM_KEYUP) //
      && (p->vkCode == VK_LWIN || p->vkCode == VK_RWIN) //
      && g_pplayer //
      && !g_pplayer->IsVR() // Not yet implemented in VR
      && g_pplayer->m_playfieldWnd != nullptr
      && g_pplayer->m_playfieldWnd->IsFocused())
   {
      // Block further processing and directly send event to SDL for internal processing
      // Note that this will not block hotkeys (for example Xbox Game Bar: Win+G, Win+Alt+R, etc.)
      // Also requesting keyboard list on each press is somewhat overkill, but kept for the sake of simplicity
      int nKeyboards;
      if (SDL_KeyboardID* keyboards = SDL_GetKeyboards(&nKeyboards); keyboards != nullptr && nKeyboards > 0)
      {
         SDL_Event event;
         event.type = wParam == WM_KEYDOWN ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
         event.common.timestamp = SDL_GetTicksNS();
         event.key.scancode = p->vkCode == VK_LWIN ? SDL_SCANCODE_LGUI : SDL_SCANCODE_RGUI;
         event.key.key = p->vkCode == VK_LWIN ? SDLK_LGUI : SDLK_RGUI;
         event.key.mod = SDL_GetModState();
         event.key.raw = (Uint16)p->vkCode;
         event.key.down = wParam == WM_KEYDOWN;
         event.key.repeat = false;
         event.key.windowID = SDL_GetWindowID(g_pplayer->m_playfieldWnd->GetCore());
         event.key.which = keyboards[0];
         SDL_PushEvent(&event);
         SDL_free(keyboards);
      }
      return 1;
   }
   return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

void InputManager::AllowAccessibilityShortcutKeys(bool bAllowKeys)
{
   if (bAllowKeys)
   {
      // Restore StickyKeys/etc to original state and enable Windows key
      SystemParametersInfo(SPI_SETSTICKYKEYS, sizeof(STICKYKEYS), &m_StartupStickyKeys, 0);
      SystemParametersInfo(SPI_SETTOGGLEKEYS, sizeof(TOGGLEKEYS), &m_StartupToggleKeys, 0);
      SystemParametersInfo(SPI_SETFILTERKEYS, sizeof(FILTERKEYS), &m_StartupFilterKeys, 0);
   }
   else
   {
      // Disable StickyKeys/etc shortcuts, even if the accessibility feature has been turned on by the user

      STICKYKEYS skOff = m_StartupStickyKeys;
      //if ((skOff.dwFlags & SKF_STICKYKEYSON) == 0)
      {
         // Disable the hotkey and the confirmation
         skOff.dwFlags &= ~SKF_HOTKEYACTIVE;
         skOff.dwFlags &= ~SKF_CONFIRMHOTKEY;

         SystemParametersInfo(SPI_SETSTICKYKEYS, sizeof(STICKYKEYS), &skOff, 0);
      }

      TOGGLEKEYS tkOff = m_StartupToggleKeys;
      //if ((tkOff.dwFlags & TKF_TOGGLEKEYSON) == 0)
      {
         // Disable the hotkey and the confirmation
         tkOff.dwFlags &= ~TKF_HOTKEYACTIVE;
         tkOff.dwFlags &= ~TKF_CONFIRMHOTKEY;

         SystemParametersInfo(SPI_SETTOGGLEKEYS, sizeof(TOGGLEKEYS), &tkOff, 0);
      }

      FILTERKEYS fkOff = m_StartupFilterKeys;
      //if ((fkOff.dwFlags & FKF_FILTERKEYSON) == 0)
      {
         // Disable the hotkey and the confirmation
         fkOff.dwFlags &= ~FKF_HOTKEYACTIVE;
         fkOff.dwFlags &= ~FKF_CONFIRMHOTKEY;

         SystemParametersInfo(SPI_SETFILTERKEYS, sizeof(FILTERKEYS), &fkOff, 0);
      }
   }
}
#endif

void InputManager::OnFlipperKeyPressed(const bool left)
{
   if (!m_player->IsPlaying() || m_player->m_physics == nullptr)
      return;
   const uint64_t now = SDL_GetTicksNS() / 1000;
   // Age of the input event (SDL event timestamps share the SDL_GetTicksNS time base)
   const uint64_t nowNs = SDL_GetTicksNS();
   const uint64_t ageUs = (m_lastButtonEventNs != 0 && m_lastButtonEventNs <= nowNs) ? min((nowNs - m_lastButtonEventNs) / 1000, (uint64_t)1000000) : 0;
   m_flipPress.valid = true;
   m_flipPress.left = left;
   m_flipPress.processedUs = now;
   m_flipPress.eventUs = now - ageUs;
   // Game time runs as real time minus the physics start time (shifted by pauses and skipped stalls)
   m_flipPress.gameUs = static_cast<int64_t>(m_flipPress.eventUs) - static_cast<int64_t>(m_player->m_physics->GetStartTime());
   m_flipPress.pollGapUs = m_player->m_logicProfiler.GetPrev(FrameProfiler::ProfileSection::PROFILE_INPUT_POLL_PERIOD);
}

void InputManager::OnFlipperRotateToEnd(const string& flipperName)
{
   if (!m_flipPress.valid || m_player->m_physics == nullptr)
      return;
   const uint64_t now = SDL_GetTicksNS() / 1000;
   if (now > m_flipPress.eventUs + 500000)
   {
      m_flipPress.valid = false; // Too old: not the press that turned this flipper on (e.g. a flip by the ROM alone)
      return;
   }
   // The flipper starts moving from the current physics step
   const int64_t flipGameUs = static_cast<int64_t>(m_player->m_physics->GetCurrentTime()) - static_cast<int64_t>(m_player->m_physics->GetStartTime());
   // Negative: applied before the press in game time (the physics was behind real time and catches up after)
   const int64_t gameLatencyUs = flipGameUs - m_flipPress.gameUs;
   const int64_t realLatencyUs = static_cast<int64_t>(now - m_flipPress.eventUs);
   m_flipCount++;
   m_flipGameLatencySumUs += gameLatencyUs;
   m_flipGameLatencyMaxUs = max(m_flipGameLatencyMaxUs, gameLatencyUs);
   m_flipRealLatencyMaxUs = max(m_flipRealLatencyMaxUs, realLatencyUs);
   constexpr int64_t lateThresholdUs = 10000;
   if (gameLatencyUs > lateThresholdUs)
   {
      m_lateFlipCount++;
      PLOGW << "Late flip: " << (m_flipPress.left ? "left" : "right") << " key -> flipper '" << flipperName << "' ("
            << (m_inFlipperKeyDispatch ? "by the key event script" : "deferred, e.g. ROM solenoid") << ") at game time " << std::fixed << std::setprecision(3)
            << (1e-6 * static_cast<double>(flipGameUs)) << "s: latency game time " << std::setprecision(1) << (1e-3 * static_cast<double>(gameLatencyUs))
            << "ms, real time " << (1e-3 * static_cast<double>(realLatencyUs)) << "ms (input event to processing "
            << (1e-3 * static_cast<double>(m_flipPress.processedUs - m_flipPress.eventUs)) << "ms, input poll gap " << (1e-3 * m_flipPress.pollGapUs)
            << "ms, processing to flip " << (1e-3 * static_cast<double>(now - m_flipPress.processedUs)) << "ms)";
   }
   // A press may turn on several flippers (e.g. upper and lower): it stays valid for them until the 500 ms limit
}

void InputManager::LogFlipLatencySummary()
{
   if (m_flipCount == 0)
      return;
   PLOGI << "Flip latency (flipper key to flipper on, game time): " << m_flipCount << " flips, average " << std::fixed << std::setprecision(1)
         << (1e-3 * static_cast<double>(m_flipGameLatencySumUs) / static_cast<double>(m_flipCount)) << "ms, max "
         << (1e-3 * static_cast<double>(m_flipGameLatencyMaxUs)) << "ms (real time max " << (1e-3 * static_cast<double>(m_flipRealLatencyMaxUs)) << "ms), "
         << m_lateFlipCount << " late (over 10ms, logged above)";
   m_flipCount = m_lateFlipCount = 0;
   m_flipGameLatencySumUs = m_flipRealLatencyMaxUs = 0;
   m_flipGameLatencyMaxUs = INT64_MIN;
}
