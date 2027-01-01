// license:GPLv3+

#pragma once


class AppCommand
{
public:
   virtual ~AppCommand() = default;
   virtual void Execute() = 0;
   virtual int GetExitCode() const { return 0; } // Process exit code, once executed
   virtual bool IsHeadless() const { return false; } // True for commands that must not initialize SDL video, UI or dialogs
};

class ShowInfoAndExitCommand : public AppCommand
{
public:
   ShowInfoAndExitCommand(const string& title, const string& message, int exitCode);
   ~ShowInfoAndExitCommand() override = default;
   void Execute() override;

private:
   const string m_title;
   const string m_message;
   const int m_exitCode;
};

class TableBasedCommand : public AppCommand
{
public:
   void SetTableIniFileName(const std::filesystem::path& tableIniFileName) { m_tableIniFileName = tableIniFileName; }

protected:
   explicit TableBasedCommand(const std::filesystem::path& tableFilename);
   CComObject<PinTable>* LoadTable();

   std::filesystem::path m_tableIniFileName;
   std::filesystem::path m_tableFilename;
};

class ExportVBSCommand : public TableBasedCommand
{
public:
   explicit ExportVBSCommand(const std::filesystem::path& tableFilename);
   ~ExportVBSCommand() override = default;
   void Execute() override;
};

class ExportPOVCommand : public TableBasedCommand
{
public:
   explicit ExportPOVCommand(const std::filesystem::path& tableFilename);
   ~ExportPOVCommand() override = default;
   void Execute() override;
};

class PlayTableCommand : public TableBasedCommand
{
public:
   explicit PlayTableCommand(const std::filesystem::path& tableFilename);
   ~PlayTableCommand() override = default;
   void Execute() override;

   bool m_disablePauseMenu = false; // Legacy -Minimized: disables the debugger (escape always exits)
};

class AuditTableCommand : public TableBasedCommand
{
public:
   explicit AuditTableCommand(const std::filesystem::path& tableFilename);
   ~AuditTableCommand() override = default;
   void Execute() override;
};

class PovEditCommand : public TableBasedCommand
{
public:
   explicit PovEditCommand(const std::filesystem::path& tableFilename);
   ~PovEditCommand() override = default;
   void Execute() override;
};

#ifdef VPX_ENABLE_WIN32_EDITOR
class Win32EditCommand : public TableBasedCommand
{
public:
   explicit Win32EditCommand(const std::filesystem::path& tableFilename);
   ~Win32EditCommand() override = default;
   void Execute() override;
   int GetExitCode() const override { return m_exitCode; }

private:
   int m_exitCode = 0;
};
#endif

class LiveEditCommand : public TableBasedCommand
{
public:
   explicit LiveEditCommand(const std::filesystem::path& tableFilename);
   ~LiveEditCommand() override = default;
   void Execute() override;
};

class FrontendCommand : public AppCommand
{
public:
   FrontendCommand() = default;
   ~FrontendCommand() override = default;
   void Execute() override;
};

class CaptureAttractCommand : public TableBasedCommand
{
public:
   CaptureAttractCommand(const std::filesystem::path& tableFilename, int nFrames, int framesPerSecond, bool cutToLoop);
   explicit CaptureAttractCommand(const std::filesystem::path& specFilename);
   ~CaptureAttractCommand() override = default;
   void Execute() override;
   int GetExitCode() const override { return m_exitCode; }

private:
   int m_nFrames = 0; // Number of frames to capture for attract mode capture, 0 = disabled
   int m_framesPerSecond = 0;
   bool m_cutToLoop = true;
   std::filesystem::path m_specFilename;
   int m_exitCode = 0;
};

class HeadlessSimCommand : public TableBasedCommand
{
public:
   explicit HeadlessSimCommand(const std::filesystem::path& specFilename);
   ~HeadlessSimCommand() override = default;
   void Execute() override;
   int GetExitCode() const override { return m_exitCode; }
   bool IsHeadless() const override { return true; }

private:
   std::filesystem::path m_specFilename;
   int m_exitCode = 0;
};

class ValidateTournamentCommand : public TableBasedCommand
{
public:
   ValidateTournamentCommand(const std::filesystem::path& tableFilename, const std::filesystem::path& tournamentFilename);
   ~ValidateTournamentCommand() override = default;
   void Execute() override;

   const std::filesystem::path m_tournamentFilename;
};

class ConvertTableCommand : public TableBasedCommand
{
public:
   ConvertTableCommand(const std::filesystem::path& tableFilename, const std::filesystem::path& targetFilename);
   ~ConvertTableCommand() override = default;
   void Execute() override;
   int GetExitCode() const override { return m_exitCode; }

private:
   const std::filesystem::path m_targetFilename;
   int m_exitCode = 0;
};


class CommandLineProcessor
{
public:
   CommandLineProcessor() = default;

   // Apply command line parameters to the app, and prepare the command to execute (if any)
   void ProcessCommandLine();
   void ProcessCommandLine(int nArgs, const char* szArglist[]);

   std::unique_ptr<AppCommand> m_command;

private:
#ifndef __STANDALONE__
   static const char** CommandLineToArgvA(const char* const CmdLine, int* const _argc);
#endif
   static std::filesystem::path GetPathFromArg(const string& arg);
   static string GetCommandLineHelp();
   static void OnCommandLineError(const string& title, const string& message);
};
