// license:GPLv3+

#include "core/stdafx.h"
#include "FrontendTheme.h"

#include "core/TableCatalog.h"
#include "core/VPApp.h"


namespace VPX::Frontend
{

namespace
{

   // Theme part files: still images, or animated medias when the part allows them
   bool IsThemeFile(const std::filesystem::path &path, const bool animated) { return TableCatalog::IsImageFile(path) || (animated && TableCatalog::IsAnimatedMediaFile(path)); }

   // The aspect ratio encoded in a '-WxH' filename suffix, -1 when there is none
   float SuffixAspect(const string &name, const string &stem)
   {
      if (!name.starts_with(stem + '-'))
         return -1.f;
      const string suffix = name.substr(stem.size() + 1);
      int w, h;
      if (sscanf_s(suffix.c_str(), "%dx%d", &w, &h) == 2 && w > 0 && h > 0)
         return static_cast<float>(w) / static_cast<float>(h);
      return -1.f;
   }

   // Lists the variants of 'stem' in a theme folder: files named '<stem>.<ext>' (aspect ratio -1,
   // universal fallback) or '<stem>-<W>x<H>.<ext>' (the ratio they target)
   vector<std::pair<std::filesystem::path, float>> ListVariants(const std::filesystem::path &folder, const string &stem, const std::function<bool(const std::filesystem::path &)> &eligible)
   {
      vector<std::pair<std::filesystem::path, float>> variants;
      std::error_code ec;
      for (const auto &entry : std::filesystem::directory_iterator(folder, ec))
      {
         if (!entry.is_regular_file() || !eligible(entry.path()))
            continue;
         const string name = PathToUTF8(entry.path().stem());
         if (name == stem)
            variants.emplace_back(entry.path(), -1.f);
         else if (const float ar = SuffixAspect(name, stem); ar > 0.f)
            variants.emplace_back(entry.path(), ar);
      }
      return variants;
   }

   // Picks the variant best fitting a target aspect ratio: the nearest ratio, preferring the wider
   // one on ties; unsuffixed files only when no ratio variant exists
   std::filesystem::path SelectBestVariant(const vector<std::pair<std::filesystem::path, float>> &variants, const float targetAR, float *aspect)
   {
      std::filesystem::path best, fallback;
      float bestAR = 0.f, bestDistance = 0.f;
      for (const auto &[path, ar] : variants)
      {
         if (ar < 0.f)
         {
            if (fallback.empty()) // Universal file, only used when no ratio variant exists
               fallback = path;
            continue;
         }
         const float distance = fabsf(ar - targetAR);
         if (best.empty() || distance < bestDistance || (distance == bestDistance && ar > bestAR))
         {
            best = path;
            bestAR = ar;
            bestDistance = distance;
         }
      }
      const std::filesystem::path selected = best.empty() ? fallback : best;
      if (aspect != nullptr)
      {
         *aspect = 0.f;
         for (const auto &[path, ar] : variants)
            if (path == selected)
               *aspect = ar;
      }
      return selected;
   }

   string Trimmed(const string &s)
   {
      const size_t first = s.find_first_not_of(" \t");
      if (first == string::npos)
         return {};
      return s.substr(first, s.find_last_not_of(" \t") + 1 - first);
   }

   // Strips the trailing comment of a line (a '#' preceded by whitespace, outside double quotes)
   string StripComment(const string &line)
   {
      bool inDouble = false;
      for (size_t i = 0; i < line.size(); i++)
      {
         if (inDouble && line[i] == '\\')
         {
            i++;
            continue;
         }
         if (line[i] == '"')
            inDouble = !inDouble;
         else if (!inDouble && line[i] == '#' && (i == 0 || line[i - 1] == ' ' || line[i - 1] == '\t'))
            return line.substr(0, i);
      }
      return line;
   }

   // Unquotes a double quoted scalar (processing the \, ", \n, \t and \r escapes); other
   // scalars are returned unchanged, quotes are not needed for values without blanks or '#'
   string Unquoted(const string &value)
   {
      if (value.size() < 2 || value.front() != '"')
         return value;
      string result;
      bool closed = false;
      for (size_t i = 1; i < value.size(); i++)
      {
         if (value[i] == '"')
         {
            closed = true;
            break;
         }
         if (value[i] == '\\' && i + 1 < value.size())
         {
            i++;
            switch (value[i])
            {
            case 'n': result += '\n'; break;
            case 't': result += '\t'; break;
            case 'r': result += '\r'; break;
            default: result += value[i]; break;
            }
         }
         else
            result += value[i];
      }
      return closed ? result : value;
   }

   bool TryParseFloat(const string &str, float &value)
   {
      const string trimmed = Trimmed(str);
      if (trimmed.empty())
         return false;
      char *end = nullptr;
      value = strtof(trimmed.c_str(), &end);
      return end != trimmed.c_str();
   }

   // Parses a '[a, b, c]' array of floats, returning false when malformed
   bool ParseFloatArray(const string &value, vector<float> &array)
   {
      array.clear();
      const string trimmed = Trimmed(value);
      if (trimmed.size() < 2 || trimmed.front() != '[' || trimmed.back() != ']')
         return false;
      const string inner = trimmed.substr(1, trimmed.size() - 2);
      if (Trimmed(inner).empty())
         return true;
      size_t start = 0;
      while (start <= inner.size())
      {
         const size_t comma = inner.find(',', start);
         float v;
         if (!TryParseFloat(inner.substr(start, comma == string::npos ? string::npos : comma - start), v))
            return false;
         array.push_back(v);
         if (comma == string::npos)
            break;
         start = comma + 1;
      }
      return true;
   }

   // Parses a string list: either a single plain/quoted scalar or a '[a, b]' array of them
   vector<string> ParseStringList(const string &value)
   {
      vector<string> result;
      const string trimmed = Trimmed(value);
      if (trimmed.size() >= 2 && trimmed.front() == '[' && trimmed.back() == ']')
      {
         const string inner = trimmed.substr(1, trimmed.size() - 2);
         size_t start = 0;
         while (start <= inner.size())
         {
            const size_t comma = inner.find(',', start);
            const string item = Trimmed(inner.substr(start, comma == string::npos ? string::npos : comma - start));
            if (!item.empty())
               result.push_back(Unquoted(item));
            if (comma == string::npos)
               break;
            start = comma + 1;
         }
      }
      else if (!trimmed.empty())
         result.push_back(Unquoted(trimmed));
      return result;
   }

   // Finds the next top-level occurrence of a character in a flow mapping, ignoring double quoted
   // strings and nested arrays/maps. Returns string::npos when absent
   size_t FindFlowChar(const string &text, const size_t start, const char wanted)
   {
      bool inDouble = false;
      int depth = 0;
      for (size_t i = start; i < text.size(); i++)
      {
         const char c = text[i];
         if (inDouble)
         {
            if (c == '\\')
               i++;
            else if (c == '"')
               inDouble = false;
            continue;
         }
         if (c == '"')
            inDouble = true;
         else if (c == '[' || c == '{')
            depth++;
         else if (c == ']' || c == '}')
            depth--;
         else if (c == wanted && depth == 0)
            return i;
      }
      return string::npos;
   }

   // Parses a '{ key: value, ...}' flow mapping into its entries (values plain or double quoted,
   // commas and colons inside nested arrays/maps or double quotes being part of the values)
   vector<std::pair<string, string>> ParseFlowMap(const string &value)
   {
      vector<std::pair<string, string>> entries;
      const string trimmed = Trimmed(value);
      if (trimmed.size() < 2 || trimmed.front() != '{' || trimmed.back() != '}')
         return entries;
      const string inner = trimmed.substr(1, trimmed.size() - 2);
      size_t start = 0;
      while (start <= inner.size())
      {
         const size_t comma = FindFlowChar(inner, start, ',');
         const string item = Trimmed(inner.substr(start, comma == string::npos ? string::npos : comma - start));
         if (!item.empty())
         {
            const size_t colon = FindFlowChar(item, 0, ':');
            if (colon != string::npos)
               entries.emplace_back(Trimmed(item.substr(0, colon)), Unquoted(Trimmed(item.substr(colon + 1))));
         }
         if (comma == string::npos)
            break;
         start = comma + 1;
      }
      return entries;
   }

   bool ParseBool(const string &value, bool &result)
   {
      const string trimmed = Trimmed(value);
      if (trimmed == "true")
      {
         result = true;
         return true;
      }
      if (trimmed == "false")
      {
         result = false;
         return true;
      }
      return false;
   }

   // Parses a normalized RGBA color: '[r, g, b]' or '[r, g, b, a]', all components in the 0..1 range
   bool ParseColor(const string &value, FrontendTheme::Color &color)
   {
      vector<float> components;
      if (!ParseFloatArray(value, components) || (components.size() != 3 && components.size() != 4))
         return false;
      for (const float component : components)
         if (!std::isfinite(component) || component < 0.f || component > 1.f)
            return false;
      color = { components[0], components[1], components[2], components.size() == 4 ? components[3] : 1.f };
      return true;
   }

   // Parses padding in canvas height fractions: a scalar, '[x, y]' or '[left, top, right, bottom]',
   // stored as left/top/right/bottom
   bool ParsePadding(const string &value, std::array<float, 4> &padding)
   {
      vector<float> numbers;
      if (ParseFloatArray(value, numbers))
      {
         if (numbers.size() != 1 && numbers.size() != 2 && numbers.size() != 4)
            return false;
      }
      else
      {
         float scalar;
         if (!TryParseFloat(value, scalar))
            return false;
         numbers = { scalar };
      }
      for (const float number : numbers)
         if (!std::isfinite(number) || number < 0.f)
            return false;
      if (numbers.size() == 1)
         padding = { numbers[0], numbers[0], numbers[0], numbers[0] };
      else if (numbers.size() == 2)
         padding = { numbers[0], numbers[1], numbers[0], numbers[1] };
      else
         padding = { numbers[0], numbers[1], numbers[2], numbers[3] };
      return true;
   }

   // Parses a markdown role style flow mapping: '{ file: font.ttf, scale: 1.2, color: [..], separator: true }'
   bool ParseTextStyle(const string &value, FrontendTheme::TextStyle &style)
   {
      const string trimmed = Trimmed(value);
      if (trimmed.size() < 2 || trimmed.front() != '{' || trimmed.back() != '}')
         return false;
      for (const auto &[key, val] : ParseFlowMap(value))
      {
         if (key == "file")
            style.fontFile = val;
         else if (key == "scale")
         {
            float scale;
            if (!TryParseFloat(val, scale) || !std::isfinite(scale) || scale <= 0.f)
               return false;
            style.scale = scale;
         }
         else if (key == "color")
         {
            FrontendTheme::Color color;
            if (!ParseColor(val, color))
               return false;
            style.color = color;
         }
         else if (key == "separator")
         {
            bool separator;
            if (!ParseBool(val, separator))
               return false;
            style.separator = separator;
         }
         else if (key == "underline")
         {
            bool underline;
            if (!ParseBool(val, underline))
               return false;
            style.underline = underline;
         }
         else
            return false;
      }
      return true;
   }
}

vector<std::filesystem::path> FrontendTheme::GetRoots(const string &themeFolders)
{
   vector<std::filesystem::path> roots { g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Assets) / "frontend"s };
   for (std::filesystem::path &folder : g_app->m_fileLocator.GetSettingPaths(themeFolders))
      roots.push_back(std::move(folder));
   return roots;
}

vector<FrontendTheme::Entry> FrontendTheme::Discover(const vector<std::filesystem::path> &roots)
{
   vector<Entry> themes;
   for (const auto &root : roots)
   {
      std::error_code ec;
      if (!std::filesystem::is_directory(root, ec))
         continue;
      for (const auto &entry : std::filesystem::directory_iterator(root, ec))
      {
         if (!entry.is_directory())
            continue;
         float aspect;
         if (SelectLayoutFile(entry.path(), 1.f, aspect).empty())
            continue;
         themes.push_back({ PathToUTF8(entry.path().filename()), entry.path() });
      }
   }
   return themes;
}

const FrontendTheme::Entry *FrontendTheme::Select(const vector<Entry> &themes, const string &name)
{
   const auto byName = [&themes](const string &wanted) { return std::ranges::find_if(themes, [&wanted](const Entry &e) { return e.name == wanted; }); };
   if (const auto it = byName(name); !name.empty() && it != themes.end())
      return &*it;
   if (const auto it = byName("base"s); it != themes.end())
      return &*it;
   return themes.empty() ? nullptr : &themes.front();
}

std::filesystem::path FrontendTheme::SelectLayoutFile(const std::filesystem::path &folder, const float targetAR, float &aspect)
{
   const auto eligible = [](const std::filesystem::path &path) { return path.extension() == ".yaml"; };
   return SelectBestVariant(ListVariants(folder, "layout"s, eligible), targetAR, &aspect);
}

std::filesystem::path FrontendTheme::SelectVariant(const std::filesystem::path &folder, const string &stem, const float targetAR, const bool animated)
{
   const auto eligible = [animated](const std::filesystem::path &path) { return IsThemeFile(path, animated); };
   return SelectBestVariant(ListVariants(folder, stem, eligible), targetAR, nullptr);
}

// Parses a layout document into its draw sequence. The document is a simple line oriented
// format, parsed like the Nixie plugin layout files: an 'elements:' list, each item starting
// with '- type: <media|text|wheel|list|hint-bar>' followed by more indented fields. Strings holding
// blanks or '#' are double quoted (with \, ", \n escapes); arrays are '[a, b, c]' inline;
// the wheel band is either an inline array of [x, y1, y2] triplets or a block of '- [x, y1, y2]'
// lines. Elements missing mandatory properties are dropped with a log.
bool FrontendTheme::ParseLayout(const string &yaml, Layout &layout)
{
   layout = {};

   // The element being read, validated and moved into the layout when the next one starts
   Element current;
   bool hasType = false;
   bool hasRect = false;
   bool hasSource = false;
   bool hasMarkdown = false;
   bool invalidDisplay = false;
   int lineIndex = 0;

   const auto fail = [&](const string &what) { PLOGE << "Frontend theme layout, line " << lineIndex << ": " << what; };

   const auto endElement = [&]()
   {
      if (!hasType)
         return;
      const bool audioMedia = current.type == Element::Type::Media && hasSource
         && (current.media.themeFile ? TableCatalog::IsAudioFile(PathFromUTF8(current.media.source)) : lowerCase(current.media.source).starts_with("audio"sv));
      const bool valid = !invalidDisplay
         && (current.type == Element::Type::HintBar
            || ((hasRect || audioMedia) && (current.type != Element::Type::Media || hasSource) && (current.type != Element::Type::Text || hasMarkdown)
               && (current.type != Element::Type::Wheel || current.wheel.band.size() >= 2)));
      if (!valid)
      {
         fail("incomplete element, skipped");
         return;
      }
      if (current.type == Element::Type::Wheel)
         std::ranges::sort(current.wheel.band, {}, [](const std::array<float, 3> &point) { return point[0]; });
      layout.elements.push_back(std::move(current));
   };
   const auto startElement = [&]()
   {
      if (hasType)
         endElement();
      current = {};
      hasType = hasRect = hasSource = hasMarkdown = false;
      invalidDisplay = false;
   };

   const auto parseRect = [](const string &value, Rect &rect)
   {
      vector<float> numbers;
      if (!ParseFloatArray(value, numbers) || numbers.size() != 4)
         return false;
      rect = { numbers[0], numbers[1], numbers[2], numbers[3] };
      return rect.w > 0.f && rect.h > 0.f;
   };
   const auto parseBandPoint = [](const string &value, std::array<float, 3> &point)
   {
      vector<float> numbers;
      if (!ParseFloatArray(value, numbers) || numbers.size() != 3)
         return false;
      point = { numbers[0], numbers[1], numbers[2] };
      return true;
   };
   const auto parseFont = [](const string &value, string &fontFile, float &fontSize)
   {
      if (Trimmed(value).starts_with('{'))
         for (const auto &[key, val] : ParseFlowMap(value))
         {
            if (key == "file")
               fontFile = val;
            else if (key == "size")
               fontSize = TryParseFloat(val, fontSize) ? fontSize : fontSize;
         }
      else if (Trimmed(value).ends_with(".ttf") || Trimmed(value).ends_with(".otf"))
         fontFile = Unquoted(Trimmed(value));
      else
         TryParseFloat(value, fontSize);
   };

   std::istringstream lines(yaml);
   string line;
   bool inBand = false;
   int bandKeyIndent = -1;
   bool anyElement = false;
   while (std::getline(lines, line))
   {
      lineIndex++;
      if (!line.empty() && line.back() == '\r')
         line.pop_back();
      line = StripComment(line);
      const size_t afterIndent = line.find_first_not_of(" \t");
      if (afterIndent == string::npos)
         continue;
      const int indent = static_cast<int>(afterIndent);
      const string content = line.substr(afterIndent);

      // Band control points: '- [x, y1, y2]' items inside a block 'band:' field. They are more
      // indented than the band key; anything less indented ends the block
      if (inBand)
      {
         if ((content == "-" || content.starts_with("- ")) && indent > bandKeyIndent)
         {
            std::array<float, 3> point;
            if (!parseBandPoint(Trimmed(content.substr(1)), point))
               fail("band control points must be '[x, y1, y2]' triplets");
            else
               current.wheel.band.push_back(point);
            continue;
         }
         inBand = false;
      }

      // '- ...' starts a new element of the draw sequence. The rest of the line is processed
      // as its first field (usually its type)
      if (content == "-" || content.starts_with("- "))
      {
         startElement();
         anyElement = true;
         const string rest = Trimmed(content.substr(1));
         if (rest.empty())
            continue;
         const size_t colon = rest.find(':');
         if (colon == string::npos)
         {
            fail("expected a 'key: value' field after '-'");
            continue;
         }
         const string key = Trimmed(rest.substr(0, colon));
         const string value = Trimmed(rest.substr(colon + 1));
         if (key == "type")
         {
            hasType = true;
            if (value == "media")
               current.type = Element::Type::Media;
            else if (value == "text")
               current.type = Element::Type::Text;
            else if (value == "wheel")
               current.type = Element::Type::Wheel;
            else if (value == "list")
               current.type = Element::Type::List;
            else if (value == "hint-bar")
               current.type = Element::Type::HintBar;
            else
               fail("unknown element type '" + value + "' (media, text, wheel, list or hint-bar)");
         }
         else
            fail("the first field of an element must be its type");
         continue;
      }

      const size_t colon = content.find(':');
      if (colon == string::npos)
      {
         fail("expected a 'key: value' field");
         continue;
      }
      const string key = Trimmed(content.substr(0, colon));
      const string value = Trimmed(content.substr(colon + 1));

      if (!hasType)
      {
         if (indent == 0 && key == "elements")
            continue; // Structural root key introducing the draw sequence
         if (indent == 0)
            continue; // Unknown root keys are ignored, keeping room for future metadata
         fail("a field outside of any element");
         continue;
      }

      if (key == "rect")
      {
         if (current.type == Element::Type::HintBar)
            fail("hint-bar does not use a rectangle");
         else
         {
            Rect &rect = current.type == Element::Type::Media ? current.media.rect
               : current.type == Element::Type::Text          ? current.text.rect
               : current.type == Element::Type::Wheel         ? current.wheel.rect
                                                              : current.list.rect;
            hasRect = parseRect(value, rect);
            if (!hasRect)
               fail("rect must be '[x, y, width, height]' with a positive size");
         }
      }
      else if (key == "type")
         fail("the type of an element must be its first field");
      else if (key == "attract")
      {
         if (!ParseBool(value, current.showInAttract))
            fail("attract must be true or false");
      }
      else if (key == "display")
      {
         const string display = lowerCase(Unquoted(value));
         if (display == "playfield")
            current.display = Element::Display::Playfield;
         else if (display == "backglass")
            current.display = Element::Display::Backglass;
         else if (display == "scoreview")
            current.display = Element::Display::ScoreView;
         else if (display == "topper")
            current.display = Element::Display::Topper;
         else
         {
            invalidDisplay = true;
            fail("display must be Playfield, Backglass, ScoreView or Topper");
         }
      }
      else if (current.type == Element::Type::Media && key == "source")
      {
         const string src = Unquoted(value);
         if (src.starts_with("theme-file:"))
         {
            current.media.themeFile = true;
            current.media.source = src.substr(std::size("theme-file:") - 1);
            hasSource = !current.media.source.empty();
         }
         else if (src.starts_with("table-type:"))
         {
            current.media.themeFile = false;
            current.media.source = src.substr(std::size("table-type:") - 1);
            hasSource = !current.media.source.empty();
            if (!hasSource)
               fail("table media type must not be empty");
         }
         else
            fail("media source must be 'theme-file:<name>' or 'table-type:<type>'");
      }
      else if (current.type == Element::Type::Media && key == "rotation")
      {
         if (value == "auto")
            current.media.autoRotate = true;
         else if (!TryParseFloat(value, current.media.rotation))
            fail("rotation must be an angle in degrees or 'auto'");
      }
      else if (current.type == Element::Type::Media && key == "fit")
      {
         if (value == "contain")
            current.media.fit = MediaElement::Fit::Contain;
         else if (value == "cover")
            current.media.fit = MediaElement::Fit::Cover;
         else if (value == "stretch")
            current.media.fit = MediaElement::Fit::Stretch;
         else
            fail("fit must be 'contain', 'cover' or 'stretch'");
      }
      else if (current.type == Element::Type::Media && key == "blur")
      {
         if (!ParseBool(value, current.media.blur))
            fail("blur must be true or false");
      }
      else if (current.type == Element::Type::Media && (key == "start-trigger" || key == "stop-trigger"))
      {
         uint8_t triggers = TriggerNone;
         for (const string &trigger : ParseStringList(value))
         {
            if (trigger == "show")
               triggers |= TriggerShow;
            else if (trigger == "nav-left")
               triggers |= TriggerNavLeft;
            else if (trigger == "nav-right")
               triggers |= TriggerNavRight;
            else if (trigger == "nav-cat-left")
               triggers |= TriggerNavCatLeft;
            else if (trigger == "nav-cat-right")
               triggers |= TriggerNavCatRight;
            else if (trigger != "none")
               fail("unknown trigger '" + trigger + "' (show, none, nav-left, nav-right, nav-cat-left, nav-cat-right)");
         }
         (key == "start-trigger" ? current.media.startTriggers : current.media.stopTriggers) = triggers;
      }
      else if (current.type == Element::Type::Text && key == "markdown")
      {
         current.text.markdown = Unquoted(value);
         hasMarkdown = !current.text.markdown.empty();
      }
      else if ((current.type == Element::Type::Text || current.type == Element::Type::List) && key == "font")
      {
         if (current.type == Element::Type::Text)
            parseFont(value, current.text.fontFile, current.text.fontSize);
         else
            parseFont(value, current.list.fontFile, current.list.fontSize);
      }
      else if (current.type == Element::Type::Text && (key == "color" || key == "background"))
      {
         Color color;
         if (!ParseColor(value, color))
            fail(key + " must be a normalized '[r, g, b]' or '[r, g, b, a]' color");
         else if (key == "color")
            current.text.color = color;
         else
            current.text.background = color;
      }
      else if (current.type == Element::Type::Text && key == "padding")
      {
         if (!ParsePadding(value, current.text.padding))
            fail("padding must be a number, '[x, y]' or '[left, top, right, bottom]' in canvas height fractions");
      }
      else if (current.type == Element::Type::Text && (key == "emphasis" || key == "strong" || key == "link" || key == "h1" || key == "h2" || key == "h3"))
      {
         TextStyle *style = nullptr;
         if (key == "emphasis")
            style = &current.text.emphasis;
         else if (key == "strong")
            style = &current.text.strong;
         else if (key == "link")
            style = &current.text.link;
         else
            style = &current.text.headings[key == "h1" ? 0 : key == "h2" ? 1 : 2];
         TextStyle parsedStyle;
         if (!ParseTextStyle(value, parsedStyle))
            fail(key + " must be a '{ file: font.ttf, scale: 1.0, color: [r, g, b, a] }' style mapping");
         else
            *style = parsedStyle;
      }
      else if (current.type == Element::Type::Wheel && key == "orientation")
      {
         if (value == "vertical")
            current.wheel.vertical = true;
         else if (value == "horizontal")
            current.wheel.vertical = false;
         else
            fail("orientation must be 'horizontal' or 'vertical'");
      }
      else if (current.type == Element::Type::Wheel && key == "cells")
      {
         float cells;
         if (TryParseFloat(value, cells) && cells >= 1.f && cells <= 31.f)
            current.wheel.cells = static_cast<int>(cells);
         else
            fail("cells must be a number between 1 and 31");
      }
      else if (current.type == Element::Type::Wheel && key == "unselected-alpha")
      {
         float alpha;
         if (TryParseFloat(value, alpha) && alpha >= 0.f && alpha <= 1.f)
            current.wheel.unselectedAlpha = alpha;
         else
            fail("unselected-alpha must be a number between 0 and 1");
      }
      else if (current.type == Element::Type::Wheel && key == "rotation")
      {
         if (!TryParseFloat(value, current.wheel.rotation))
            fail("rotation must be an angle in degrees per cell");
      }
      else if (current.type == Element::Type::Wheel && key == "pivot")
      {
         if (!TryParseFloat(value, current.wheel.pivot))
            fail("pivot must be a horizontal position relative to the element rectangle");
      }
      else if (current.type == Element::Type::Wheel && key == "band")
      {
         if (value.empty())
         {
            inBand = true; // Block form: the '- [x, y1, y2]' lines more indented than this key
            bandKeyIndent = indent;
         }
         else
         {
            // Inline form: '[[x, y1, y2], ...]' — split the outer array at the inner brackets
            string rest = Trimmed(value);
            if (rest.size() >= 2 && rest.front() == '[' && rest.back() == ']')
               rest = Trimmed(rest.substr(1, rest.size() - 2));
            bool valid = !rest.empty();
            while (valid && !rest.empty())
            {
               if (rest.front() != '[')
               {
                  valid = false;
                  break;
               }
               const size_t close = rest.find(']');
               if (close == string::npos)
               {
                  valid = false;
                  break;
               }
               std::array<float, 3> point;
               valid = parseBandPoint(rest.substr(0, close + 1), point);
               if (valid)
                  current.wheel.band.push_back(point);
               rest = Trimmed(rest.substr(close + 1));
               if (!rest.empty())
               {
                  valid = rest.front() == ',';
                  rest = Trimmed(rest.substr(1));
               }
            }
            if (!valid)
               fail("band must be '[[x, y1, y2], ...]' or a block of '- [x, y1, y2]' lines");
         }
      }
      else
         fail("unknown or misplaced field '" + key + '\'');
   }

   if (hasType)
      endElement();
   if (!anyElement)
   {
      PLOGE << "Frontend theme layout: no element in the draw sequence";
      return false;
   }
   return true;
}

namespace
{
   // Finds the conditional block close matching the opening token at contentStart - 1, accounting
   // for nested conditional blocks. On success, contentEnd is the opening brace of the matching
   // close token and afterClose the position following it
   bool FindConditionalClose(const string &text, const size_t contentStart, const string &key, size_t &contentEnd, size_t &afterClose)
   {
      vector<string> stack { key };
      size_t pos = contentStart;
      while (pos < text.size())
      {
         const size_t open = text.find('{', pos);
         if (open == string::npos)
            return false;
         const size_t close = text.find('}', open + 1);
         if (close == string::npos)
            return false;
         const string token = text.substr(open + 1, close - open - 1);
         if (token.starts_with('#') && token.size() > 1)
            stack.push_back(token.substr(1));
         else if (token.starts_with('/') && token.size() > 1)
         {
            if (stack.back() != token.substr(1))
               return false;
            stack.pop_back();
            if (stack.empty())
            {
               contentEnd = open;
               afterClose = close + 1;
               return true;
            }
         }
         pos = close + 1;
      }
      return false;
   }
}

string FrontendTheme::ExpandTextTemplate(const string &text, const std::function<bool(const string &key, string &value)> &resolve)
{
   string result;
   size_t pos = 0;
   while (pos < text.size())
   {
      const size_t open = text.find('{', pos);
      if (open == string::npos)
      {
         result += text.substr(pos);
         break;
      }
      const size_t close = text.find('}', open + 1);
      if (close == string::npos)
      {
         result += text.substr(pos);
         break;
      }
      result += text.substr(pos, open - pos);
      const string token = text.substr(open + 1, close - open - 1);
      if (token.starts_with('#') && token.size() > 1)
      {
         const string key = token.substr(1);
         size_t contentEnd, afterClose;
         if (!FindConditionalClose(text, close + 1, key, contentEnd, afterClose))
         {
            // Malformed conditional opening: preserve the token itself, then keep expanding what follows
            result += text.substr(open, close - open + 1);
            pos = close + 1;
            continue;
         }
         string value;
         if (resolve(key, value) && !value.empty())
            result += ExpandTextTemplate(text.substr(close + 1, contentEnd - close - 1), resolve);
         pos = afterClose;
      }
      else if (token.starts_with('/') && token.size() > 1)
      {
         // Unmatched conditional close: preserve it literally
         result += text.substr(open, close - open + 1);
         pos = close + 1;
      }
      else
      {
         string value;
         if (resolve(token, value))
            result += value;
         else
            result += text.substr(open, close - open + 1);
         pos = close + 1;
      }
   }
   return result;
}

std::pair<float, float> FrontendTheme::EvalWheelBand(const WheelElement &wheel, const float x)
{
   if (wheel.band.empty())
      return { 0.f, 0.f };
   if (x <= wheel.band.front()[0])
      return { wheel.band.front()[1], wheel.band.front()[2] };
   if (x >= wheel.band.back()[0])
      return { wheel.band.back()[1], wheel.band.back()[2] };
   for (size_t i = 1; i < wheel.band.size(); i++)
      if (x <= wheel.band[i][0])
      {
         const auto &[x0, y10, y20] = wheel.band[i - 1];
         const auto &[x1, y11, y21] = wheel.band[i];
         const float t = (x - x0) / (x1 - x0);
         return { std::lerp(y10, y11, t), std::lerp(y20, y21, t) };
      }
   return { wheel.band.back()[1], wheel.band.back()[2] };
}

void FrontendTheme::ComputeFit(const float canvasW, const float canvasH, const int wndW, const int wndH, float &scale, float &offsetX, float &offsetY)
{
   scale = canvasH > 0.f ? static_cast<float>(wndH) / canvasH : 1.f;
   offsetX = (static_cast<float>(wndW) - canvasW * scale) * 0.5f; // Negative: center cropped on width
   offsetY = 0.f;
}

}
