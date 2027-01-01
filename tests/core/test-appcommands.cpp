// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "core/AppCommands.h"

#include <fstream>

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

   SUBCASE("deprecated minimized options are silently ignored")
   {
      // Alone, they do not imply the editor anymore: the default frontend command applies
      CommandLineProcessor cmdLine;
      const char* args[] = { "vpx", "-Minimized" };
      cmdLine.ProcessCommandLine(2, args);
      REQUIRE(cmdLine.m_command != nullptr);
      CHECK(dynamic_cast<FrontendCommand*>(cmdLine.m_command.get()) != nullptr);

      // Combined with a command, they do not interfere with it (legacy launcher command lines)
      CommandLineProcessor cmdLine2;
      const char* args2[] = { "vpx", "-ExtMinimized", "-WinEdit" };
      cmdLine2.ProcessCommandLine(3, args2);
      REQUIRE(cmdLine2.m_command != nullptr);
      CHECK(dynamic_cast<Win32EditCommand*>(cmdLine2.m_command.get()) != nullptr);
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

   SUBCASE("minimized play disables the pause menu")
   {
      const string tablePath = PathToUTF8(GetAssetPath() / "test000-default-table.vpx");
      CommandLineProcessor cmdLine;
      const char* args[] = { "vpx", "-Minimized", "-Play", tablePath.c_str() };
      cmdLine.ProcessCommandLine(4, args);
      const auto* play = dynamic_cast<PlayTableCommand*>(cmdLine.m_command.get());
      REQUIRE(play != nullptr);
      CHECK(play->m_disablePauseMenu);

      CommandLineProcessor cmdLine2;
      const char* args2[] = { "vpx", "-ExtMinimized", "-Play", tablePath.c_str() };
      cmdLine2.ProcessCommandLine(4, args2);
      const auto* play2 = dynamic_cast<PlayTableCommand*>(cmdLine2.m_command.get());
      REQUIRE(play2 != nullptr);
      CHECK_FALSE(play2->m_disablePauseMenu);
   }

   SUBCASE("legacy capture attract command")
   {
      const string tablePath = PathToUTF8(GetAssetPath() / "test000-default-table.vpx");
      CommandLineProcessor cmdLine;
      const char* args[] = { "vpx", "-CaptureAttract", "10", "30", tablePath.c_str(), "noloop" };
      cmdLine.ProcessCommandLine(6, args);
      REQUIRE(cmdLine.m_command != nullptr);
      CHECK(dynamic_cast<CaptureAttractCommand*>(cmdLine.m_command.get()) != nullptr);
   }

   SUBCASE("specification driven capture attract command")
   {
      const std::filesystem::path specPath = GetTestTmpDir() / "capture-attract.json";
      std::filesystem::create_directories(specPath.parent_path());
      std::ofstream output(specPath, std::ios::binary | std::ios::trunc);
      output << "{}";
      output.close();
      const string specFile = PathToUTF8(specPath);
      CommandLineProcessor cmdLine;
      const char* args[] = { "vpx", "-CaptureAttract", specFile.c_str() };
      cmdLine.ProcessCommandLine(3, args);
      REQUIRE(cmdLine.m_command != nullptr);
      CHECK(dynamic_cast<CaptureAttractCommand*>(cmdLine.m_command.get()) != nullptr);
   }

   SUBCASE("headless simulation command")
   {
      const std::filesystem::path dir = GetTestTmpDir() / "appcommands-headlesssim";
      std::filesystem::create_directories(dir);
      const std::filesystem::path specPath = dir / "sim.json";
      {
         std::ofstream output(specPath, std::ios::binary | std::ios::trunc);
         output << R"({ "version": 1, "table": "../../test000-default-table.vpx" })";
      }
      const string specFile = PathToUTF8(specPath);
      CommandLineProcessor cmdLine;
      const char* args[] = { "vpx", "-HeadlessSim", specFile.c_str() };
      cmdLine.ProcessCommandLine(3, args);
      REQUIRE(cmdLine.m_command != nullptr);
      CHECK(dynamic_cast<HeadlessSimCommand*>(cmdLine.m_command.get()) != nullptr);
      CHECK(cmdLine.m_command->IsHeadless());

      // A settings file referenced by the specification is accepted during command line parsing
      const std::filesystem::path withIniPath = dir / "sim-ini.json";
      {
         std::ofstream output(withIniPath, std::ios::binary | std::ios::trunc);
         output << R"({ "version": 1, "table": "../../test000-default-table.vpx", "ini": "settings/VPinballX.ini" })";
      }
      const string withIniFile = PathToUTF8(withIniPath);
      CommandLineProcessor cmdLineWithIni;
      const char* argsWithIni[] = { "vpx", "-HeadlessSim", withIniFile.c_str() };
      cmdLineWithIni.ProcessCommandLine(3, argsWithIni);
      REQUIRE(cmdLineWithIni.m_command != nullptr);
      CHECK(dynamic_cast<HeadlessSimCommand*>(cmdLineWithIni.m_command.get()) != nullptr);
      CHECK(cmdLineWithIni.m_command->IsHeadless());

      // Invalid JSON does not abort command line parsing; execution reports the error with exit code 2
      const std::filesystem::path invalidPath = dir / "invalid.json";
      {
         std::ofstream output(invalidPath, std::ios::binary | std::ios::trunc);
         output << "{ invalid";
      }
      const string invalidFile = PathToUTF8(invalidPath);
      CommandLineProcessor cmdLineInvalid;
      const char* argsInvalid[] = { "vpx", "-HeadlessSim", invalidFile.c_str() };
      cmdLineInvalid.ProcessCommandLine(3, argsInvalid);
      REQUIRE(cmdLineInvalid.m_command != nullptr);
      CHECK(dynamic_cast<HeadlessSimCommand*>(cmdLineInvalid.m_command.get()) != nullptr);
   }
}
