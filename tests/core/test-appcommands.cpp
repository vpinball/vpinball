// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "core/AppCommands.h"

#include "doctest.h"

// Command line parsing tests. Only successful parse paths can be tested in-process: command
// line errors exit the process, and info commands (-h, -v) only exit when executed.
TEST_CASE("AppCommands")
{
   SUBCASE("no command starts the frontend")
   {
      CommandLineProcessor cmdLine;
      const char* args[] = { "vpx" };
      cmdLine.ProcessCommandLine(1, args);
      REQUIRE(cmdLine.m_command != nullptr);
      CHECK(dynamic_cast<FrontendCommand*>(cmdLine.m_command.get()) != nullptr);
   }

   SUBCASE("edit command without a filename")
   {
      CommandLineProcessor cmdLine;
      const char* args[] = { "vpx", "-Edit" };
      cmdLine.ProcessCommandLine(2, args);
      REQUIRE(cmdLine.m_command != nullptr);
#ifdef VPX_ENABLE_WIN32_EDITOR
      CHECK(dynamic_cast<Win32EditCommand*>(cmdLine.m_command.get()) != nullptr);
#else
      CHECK(dynamic_cast<LiveEditCommand*>(cmdLine.m_command.get()) != nullptr);
#endif
   }

   SUBCASE("edit command with a missing file does not fail")
   {
      CommandLineProcessor cmdLine;
      const char* args[] = { "vpx", "-Edit", "no-such-table-file-xyz.vpx" };
      cmdLine.ProcessCommandLine(3, args);
      REQUIRE(cmdLine.m_command != nullptr);
#ifdef VPX_ENABLE_WIN32_EDITOR
      CHECK(dynamic_cast<Win32EditCommand*>(cmdLine.m_command.get()) != nullptr);
#else
      CHECK(dynamic_cast<LiveEditCommand*>(cmdLine.m_command.get()) != nullptr);
#endif
   }

   SUBCASE("live edit command")
   {
      CommandLineProcessor cmdLine;
      const char* args[] = { "vpx", "-LiveEdit" };
      cmdLine.ProcessCommandLine(2, args);
      REQUIRE(cmdLine.m_command != nullptr);
      CHECK(dynamic_cast<LiveEditCommand*>(cmdLine.m_command.get()) != nullptr);
   }

#ifdef VPX_ENABLE_WIN32_EDITOR
   SUBCASE("win edit command without a filename")
   {
      CommandLineProcessor cmdLine;
      const char* args[] = { "vpx", "-WinEdit" };
      cmdLine.ProcessCommandLine(2, args);
      REQUIRE(cmdLine.m_command != nullptr);
      CHECK(dynamic_cast<Win32EditCommand*>(cmdLine.m_command.get()) != nullptr);
   }

   SUBCASE("win edit command with a missing file does not fail")
   {
      CommandLineProcessor cmdLine;
      const char* args[] = { "vpx", "-WinEdit", "no-such-table-file-xyz.vpx" };
      cmdLine.ProcessCommandLine(3, args);
      REQUIRE(cmdLine.m_command != nullptr);
      CHECK(dynamic_cast<Win32EditCommand*>(cmdLine.m_command.get()) != nullptr);
   }

   SUBCASE("minimized option alone implies the win32 editor")
   {
      CommandLineProcessor cmdLine;
      const char* args[] = { "vpx", "-Minimized" };
      cmdLine.ProcessCommandLine(2, args);
      REQUIRE(cmdLine.m_command != nullptr);
      const Win32EditCommand* editCmd = dynamic_cast<Win32EditCommand*>(cmdLine.m_command.get());
      REQUIRE(editCmd != nullptr);
      CHECK(editCmd->m_minimized);
      CHECK(editCmd->m_disablePauseMenu);
   }
#endif

   SUBCASE("play command with a valid table")
   {
      const string tablePath = PathToUTF8(GetAssetPath() / "test000-default-table.vpx");
      CommandLineProcessor cmdLine;
      const char* args[] = { "vpx", "-Play", tablePath.c_str() };
      cmdLine.ProcessCommandLine(3, args);
      REQUIRE(cmdLine.m_command != nullptr);
      CHECK(dynamic_cast<PlayTableCommand*>(cmdLine.m_command.get()) != nullptr);
   }
}
