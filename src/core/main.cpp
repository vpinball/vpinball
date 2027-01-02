// license:GPLv3+

// Implementation of WinMain (Windows with UI) or main (Standalone)

#include "core/stdafx.h"

#include "vpversion.h"

#include "plugins/VPXPlugin.h"
#include "core/VPXPluginAPIImpl.h"

#include "core/AppCommands.h"
#include "core/VPApp.h"

#ifndef __STANDALONE__
#include "ui/win/Win32DialogSink.h"
#endif

#include <initguid.h>

#define SET_CRT_DEBUG_FIELD(a) _CrtSetDbgFlag((a) | _CrtSetDbgFlag(_CRTDBG_REPORT_FLAG))

#include <locale>
#include <codecvt>

#ifdef __STANDALONE__
#include <filesystem>
#endif

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#ifdef __EMSCRIPTEN__
extern "C" EMSCRIPTEN_KEEPALIVE const char* VPinballGetVersionStringFull()
{
   return VP_VERSION_STRING_FULL_LITERAL;
}
#endif

#if defined(__STANDALONE__) && ((defined(__linux__) && !defined(__ANDROID__)) || defined(_WIN32) || defined(__EMSCRIPTEN__) || (defined(__APPLE__) && defined(TARGET_OS_OSX) && TARGET_OS_OSX))
#include <csignal>
#ifndef _MSC_VER
#include <unistd.h>
#endif

void OnSignalHandler(int signum)
{
   // A signal handler runs on whichever thread receives the signal, while the game loop, the emulation and
   // the render threads keep running. exit() from here would run the atexit handlers and the static
   // destructors of the executable and of every loaded plugin library under those running threads. So the
   // handler only asks the player to close: the game loop then unloads the plugins and stops the emulation,
   // and the process leaves through the normal exit.
   // A signal repeated after a few seconds means that shutdown is stuck. Then the process ends with _exit(),
   // which returns to the kernel at once and runs none of the above, the only way out that is safe here.
   static volatile time_t closeRequestedAt = 0;
   const time_t now = time(nullptr);
   if (g_pplayer != nullptr && (closeRequestedAt == 0 || now - closeRequestedAt < 3))
   {
      if (closeRequestedAt == 0)
      {
         closeRequestedAt = now;
         PLOGI.printf("Closing from signal: %d", signum);
      }
      g_pplayer->SetCloseState(Player::CloseState::CS_CLOSE_APP);
      return;
   }
   PLOGI.printf("Exiting from signal: %d", signum);
   _exit(-9999);
}

#ifdef _WIN32
#include <io.h>
#include <iostream>

// The Windows standalone is build as GUI program (no console window when started from the Explorer): started from a terminal, its
// output (help, conversion results, log) goes there. Streams redirected to a file, a pipe (frontends, capture events) or NUL are kept
static void AttachParentConsole()
{
   const auto isRedirected = [](const DWORD stdHandle)
   {
      const HANDLE handle = GetStdHandle(stdHandle);
      return handle != nullptr && handle != INVALID_HANDLE_VALUE && GetFileType(handle) != FILE_TYPE_UNKNOWN;
   };
   const bool outRedirected = isRedirected(STD_OUTPUT_HANDLE);
   const bool errRedirected = isRedirected(STD_ERROR_HANDLE);
   if ((outRedirected && errRedirected) || !AttachConsole(ATTACH_PARENT_PROCESS))
      return;
   const auto reopen = [](FILE *const stream, const DWORD stdHandle)
   {
      FILE *reopened;
      if (freopen_s(&reopened, "CONOUT$", "w", stream) != 0)
         return;
      setvbuf(stream, nullptr, _IONBF, 0); // In order with the log
      // plog::ColorConsoleAppender writes to the Win32 handle, and reads the console colors to restore after each message:
      // that needs read access, which the CRT's write only stream handle lacks (its colors would otherwise be e.g. black on black)
      const HANDLE console = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
      SetStdHandle(stdHandle, console != INVALID_HANDLE_VALUE ? console : reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(stream))));
   };
   if (!outRedirected)
   {
      reopen(stdout, STD_OUTPUT_HANDLE);
      std::cout.clear();
   }
   if (!errRedirected)
   {
      reopen(stderr, STD_ERROR_HANDLE);
      std::cerr.clear();
   }
}
#endif
#endif


#if defined(ENABLE_OPENGL) && !defined(__STANDALONE__)
// The OpenGL implementation will fail on NVIDIA drivers when Threaded Optimization is enabled so we disable it for this app
// Note: There are quite a lot of applications doing this, but I think this may hide an incorrect OpenGL call somewhere
// that the threaded optimization of NVIDIA drivers ends up to crash. This would be good to find the root cause, if any.

#include "nvapi/nvapi.h"
#include "nvapi/NvApiDriverSettings.h"
#pragma warning(push)
#pragma warning(disable : 4838)
#include "nvapi/NvApiDriverSettings.c"
#pragma warning(pop)

enum NvThreadOptimization
{
   NV_THREAD_OPTIMIZATION_AUTO = 0,
   NV_THREAD_OPTIMIZATION_ENABLE = 1,
   NV_THREAD_OPTIMIZATION_DISABLE = 2,
   NV_THREAD_OPTIMIZATION_NO_SUPPORT = 3
};

static bool NvAPI_OK_Verify(NvAPI_Status status)
{
   if (status == NVAPI_OK)
      return true;

   NvAPI_ShortString szDesc = {};
   NvAPI_GetErrorMessage(status, szDesc);

   PLOGI << "NVAPI error: " << szDesc;

   return false;
}

static NvThreadOptimization GetNVIDIAThreadOptimization()
{
   NvThreadOptimization threadOptimization = NV_THREAD_OPTIMIZATION_NO_SUPPORT;

   NvAPI_Status status;
   status = NvAPI_Initialize();
   if (!NvAPI_OK_Verify(status))
      return threadOptimization;

   NvDRSSessionHandle hSession;
   status = NvAPI_DRS_CreateSession(&hSession);
   if (!NvAPI_OK_Verify(status))
      return threadOptimization;

   status = NvAPI_DRS_LoadSettings(hSession);
   if (!NvAPI_OK_Verify(status))
   {
      NvAPI_DRS_DestroySession(hSession);
      return threadOptimization;
   }

   NvDRSProfileHandle hProfile;
   status = NvAPI_DRS_GetBaseProfile(hSession, &hProfile);
   if (!NvAPI_OK_Verify(status))
   {
      NvAPI_DRS_DestroySession(hSession);
      return threadOptimization;
   }

   NVDRS_SETTING originalSetting = {};
   originalSetting.version = NVDRS_SETTING_VER;
   status = NvAPI_DRS_GetSetting(hSession, hProfile, OGL_THREAD_CONTROL_ID, &originalSetting);
   if (NvAPI_OK_Verify(status))
   {
      threadOptimization = (NvThreadOptimization)originalSetting.u32CurrentValue;
   }

   NvAPI_DRS_DestroySession(hSession);

   return threadOptimization;
}

static void SetNVIDIAThreadOptimization(NvThreadOptimization threadedOptimization)
{
   if (threadedOptimization == NV_THREAD_OPTIMIZATION_NO_SUPPORT)
      return;

   NvAPI_Status status;
   status = NvAPI_Initialize();
   if (!NvAPI_OK_Verify(status))
      return;

   NvDRSSessionHandle hSession;
   status = NvAPI_DRS_CreateSession(&hSession);
   if (!NvAPI_OK_Verify(status))
      return;

   status = NvAPI_DRS_LoadSettings(hSession);
   if (!NvAPI_OK_Verify(status))
   {
      NvAPI_DRS_DestroySession(hSession);
      return;
   }

   NvDRSProfileHandle hProfile;
   status = NvAPI_DRS_GetBaseProfile(hSession, &hProfile);
   if (!NvAPI_OK_Verify(status))
   {
      NvAPI_DRS_DestroySession(hSession);
      return;
   }

   NVDRS_SETTING setting = {};
   setting.version = NVDRS_SETTING_VER;
   setting.settingId = OGL_THREAD_CONTROL_ID;
   setting.settingType = NVDRS_DWORD_TYPE;
   setting.u32CurrentValue = (EValues_OGL_THREAD_CONTROL)threadedOptimization;

   status = NvAPI_DRS_SetSetting(hSession, hProfile, &setting);
   if (!NvAPI_OK_Verify(status))
   {
      NvAPI_DRS_DestroySession(hSession);
      return;
   }

   status = NvAPI_DRS_SaveSettings(hSession);
   NvAPI_OK_Verify(status);

   NvAPI_DRS_DestroySession(hSession);
}
#endif

// Windows GameInput (inbox since Windows 10 19H1, newer versions through Microsoft's redistributable): readings with microsecond timestamps
// for the keyboard, the mouse (relative mode only) and gamepads (SDL leaves other controllers, like pinball boards, to its other backends).
// Off by default: SDL reads the keyboard through it in its raw keyboard mode, which breaks its workaround for lost Shift releases (sticky
// flippers, see Player::Player), and it brings no latency gain (the readings are pulled with the other events)
#ifndef VPX_WINDOWS_GAMEINPUT
#define VPX_WINDOWS_GAMEINPUT 0
#endif

extern "C" int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE /*hPrevInstance*/, LPSTR /*lpCmdLine*/, int /*nShowCmd*/)
{
   #if defined(ENABLE_OPENGL) && !defined(__STANDALONE__)
   static NvThreadOptimization s_OriginalNVidiaThreadOptimization = NV_THREAD_OPTIMIZATION_NO_SUPPORT;
   #endif

   Logger::Init();

#if defined(_WIN32) && VPX_WINDOWS_GAMEINPUT
   // Before any SDL initialization (the settings initialize the video subsystem)
   SDL_SetHint(SDL_HINT_WINDOWS_GAMEINPUT, "1"); // Keyboard and mouse, used by SDL's raw input modes
   SDL_SetHint(SDL_HINT_WINDOWS_RAW_KEYBOARD, "1");
   SDL_SetHint(SDL_HINT_JOYSTICK_GAMEINPUT, "1"); // Gamepads
   SDL_SetHint(SDL_HINT_JOYSTICK_GAMEINPUT_RAW, "1"); // Xbox controllers through their own protocol (GIP, GameInput 3 and newer)
   PLOGI << "Windows GameInput input enabled";
#endif

#ifndef __STANDALONE__
   // Default message sink for the whole application lifetime: report user messages through
   // plain Win32 message boxes. UI contexts (Win32 editor, player) install their own sinks.
   Win32DialogSink win32DialogSink;
   ScopedUserMessageSink scopedMessageSink(&win32DialogSink);
#endif

   const auto run = []() -> int
   {
      #if defined(ENABLE_OPENGL) && !defined(__STANDALONE__)
      s_OriginalNVidiaThreadOptimization = GetNVIDIAThreadOptimization();
      if (s_OriginalNVidiaThreadOptimization != NV_THREAD_OPTIMIZATION_NO_SUPPORT && s_OriginalNVidiaThreadOptimization != NV_THREAD_OPTIMIZATION_DISABLE)
      {
         PLOGI << "Disabling NVIDIA Threaded Optimization";
         SetNVIDIAThreadOptimization(NV_THREAD_OPTIMIZATION_DISABLE);
      }
      #endif

      VPApp theApp;
      CommandLineProcessor cmdLine;
      cmdLine.ProcessCommandLine();
      const bool isHeadless = cmdLine.m_command && cmdLine.m_command->IsHeadless();
      if (isHeadless)
         SetUserMessageSink(nullptr); // Headless commands never open modal dialogs
      theApp.InitInstance(dynamic_cast<PlayTableCommand*>(cmdLine.m_command.get()) != nullptr || dynamic_cast<FrontendCommand*>(cmdLine.m_command.get()) != nullptr, isHeadless);

      // The video subsystem is initialized lazily when a window is created (see VPX::Window), so
      // headless commands (info, script/POV export, audit, tournament validation) run without a
      // display or a working video driver.

      // Run the application
      if (!cmdLine.m_command)
         return 0;
      cmdLine.m_command->Execute();
      return cmdLine.m_command->GetExitCode();
   };

   int retval = 0;
#ifdef __STANDALONE__
   try
   {
      retval = run();
   }
   catch (const std::exception &e)
   {
      ShowMessage(MsgSeverity::Fatal, e.what(), "Unhandled exception");
      retval = -1;
   }
#else
   // Unexpected exceptions are not caught, so that they can reach the crash handler (stack trace, minidump).
   // win32xx exceptions (of the editor) are reported by Win32EditCommand
   retval = run();
#endif

   #if defined(ENABLE_OPENGL) && !defined(__STANDALONE__) 
   if (s_OriginalNVidiaThreadOptimization != NV_THREAD_OPTIMIZATION_NO_SUPPORT && s_OriginalNVidiaThreadOptimization != NV_THREAD_OPTIMIZATION_DISABLE)
   {
      PLOGI << "Restoring NVIDIA Threaded Optimization";
      SetNVIDIAThreadOptimization(s_OriginalNVidiaThreadOptimization);
   }
   #endif

   SDL_Quit();

   PLOGI << "Closing VPX...\n\n";
   return retval;
}

#if defined(__STANDALONE__) && ((defined(__linux__) && !defined(__ANDROID__)) || defined(_WIN32) || defined(__EMSCRIPTEN__) || (defined(__APPLE__) && defined(TARGET_OS_OSX) && TARGET_OS_OSX))
extern int g_argc;
extern const char **g_argv;
int main(int argc, const char** argv) {
#ifdef _WIN32
   AttachParentConsole();
   signal(SIGINT, OnSignalHandler);
#else
   struct sigaction sigIntHandler;
   sigIntHandler.sa_handler = OnSignalHandler;
   sigemptyset(&sigIntHandler.sa_mask);
   sigIntHandler.sa_flags = 0;
   sigaction(SIGINT, &sigIntHandler, nullptr);
#endif

   g_argc = argc;
   g_argv = argv;

#if defined(__APPLE__)
   static string openedFile;
   static const char* openedArgs[2];
   if (argc == 1 && SDL_InitSubSystem(SDL_INIT_VIDEO))
   {
      SDL_PumpEvents();
      SDL_Event e;
      if (SDL_PeepEvents(&e, 1, SDL_GETEVENT, SDL_EVENT_DROP_FILE, SDL_EVENT_DROP_FILE) > 0 && e.drop.data != nullptr)
      {
         openedFile = e.drop.data;
         openedArgs[0] = argv[0];
         openedArgs[1] = openedFile.c_str();
         g_argc = 2;
         g_argv = openedArgs;
      }
      SDL_QuitSubSystem(SDL_INIT_VIDEO);
   }
#endif

   return WinMain(NULL, NULL, NULL, 0);
}
#endif
