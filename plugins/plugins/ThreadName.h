// license:GPLv3+

#pragma once

// Thread naming on Windows, shared by VPX and the plugins. SetThreadDescription only exists since Windows 10 1607: it is looked up at runtime,
// as importing it would keep the binary from loading on older Windows. Without it, the name only reaches an attached debugger, through the
// exception documented by Visual Studio for that (0x406D1388 with a THREADNAME_INFO)

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <string>

namespace PinballPlugin
{

namespace detail
{
#ifdef _MSC_VER
   // On its own, as __try can not be used in a function with objects to unwind
   inline void RaiseThreadNameException(const char* const name)
   {
#pragma pack(push, 8)
      struct ThreadNameInfo
      {
         DWORD type; // Must be 0x1000
         LPCSTR name;
         DWORD threadId; // -1 for the calling thread
         DWORD flags;
      };
#pragma pack(pop)
      const ThreadNameInfo info { 0x1000, name, static_cast<DWORD>(-1), 0 };
      __try
      {
         RaiseException(0x406D1388, 0, sizeof(info) / sizeof(ULONG_PTR), reinterpret_cast<const ULONG_PTR*>(&info));
      }
      __except (EXCEPTION_EXECUTE_HANDLER)
      {
      }
   }
#endif
}

// Names the calling thread (UTF-8 name)
inline void SetCurrentThreadName(const std::string& name)
{
   const int size = MultiByteToWideChar(CP_UTF8, 0, name.c_str(), -1, nullptr, 0);
   if (size <= 1)
      return;
   std::wstring wname(size - 1, L'\0');
   if (MultiByteToWideChar(CP_UTF8, 0, name.c_str(), -1, wname.data(), size) == 0)
      return;
   using SetThreadDescriptionFn = HRESULT(WINAPI*)(HANDLE, PCWSTR);
   static const auto setThreadDescription
      = reinterpret_cast<SetThreadDescriptionFn>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetThreadDescription")));
   if (setThreadDescription != nullptr)
      setThreadDescription(GetCurrentThread(), wname.c_str());
#ifdef _MSC_VER
   else if (IsDebuggerPresent())
      detail::RaiseThreadNameException(name.c_str());
#endif
}

}

#endif
