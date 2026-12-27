// license:GPLv3+

#pragma once

#include <filesystem>
#include <memory>
#include <vector>

class PinTable;

namespace VPX::EditorUI
{

class EditorUIPart;

class BlueprintExporter final
{
public:
   static bool Export(PinTable* table, const std::vector<std::shared_ptr<EditorUIPart>>& parts, const std::filesystem::path& filename, bool solid, bool backdrop);
};

}
