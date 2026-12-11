// license:GPLv3+

#pragma once

namespace VPX::TournamentFile
{
   // Save a tournament file from the global Player instance, in the background (the result is notified)
   // The file is generated along the table file, with '.txt' extension
   extern void GenerateTournamentFile();

   // Wait for a tournament file being generated (on a worker thread, see GenerateTournamentFile), before the player releases its UI
   extern void WaitForGeneration();

   // Checksum of a table file, or of the content of a folder pack, as stored in a tournament file
   extern bool TableChecksum(const std::filesystem::path& table, unsigned int& checksum);

   // A game loaded a script file (ScriptGlobalTable::GetTextFile): a locked table records it with its checksum, so the tournament file
   // covers what the game ran (core.vbs, scripts along the table, user scripts like GlobalPlugIn.vbs,...)
   extern void OnScriptLoaded(PinTable* table, const std::filesystem::path& path);

   // Generate an image from a tournament file
   // The image is generated along the tournament txt file, adding a '.png' extension
   extern void GenerateImageFromTournamentFile(PinTable* table, const std::filesystem::path& txtfile);
};
