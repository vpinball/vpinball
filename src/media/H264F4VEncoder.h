// license:GPLv3+

#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace H264F4VEncoder
{

bool EncodeF4V(const std::vector<std::filesystem::path>& qoiFrames, int width, int height, int fps, int crf, const std::string& preset, const std::filesystem::path& output,
   const std::function<bool(int frame, int total)>& progress, std::string& error); // progress returns false to cancel (fails, output removed)

}
