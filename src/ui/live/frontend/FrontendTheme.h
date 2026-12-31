// license:GPLv3+

#pragma once

#include "core/TableCatalog.h"

#include <functional>
#include <optional>

namespace VPX::Frontend
{

// A frontend theme: a folder holding a layout description ('layout.yaml', with per aspect ratio
// variants 'layout-WxH.yaml') plus the media and font files it references. The layout is a simple
// YAML document listing the elements to draw, in order, in a normalized design canvas (fractions
// of the canvas, top-left origin). Besides the placed media/text/wheel/list elements, a 'hint-bar'
// item draws the standard bottom input hint bar at its point of the draw sequence. The canvas
// aspect is the one of the variant suffix (the exact display aspect for the unsuffixed fallback);
// it is fit on the display height and center cropped on width, like the former color keyed layout maps.
class FrontendTheme final
{
public:
   // A discovered theme: each direct subfolder of the scanned roots holding a layout file is a theme
   struct Entry
   {
      string name;
      std::filesystem::path folder;
   };
   static vector<Entry> Discover(const vector<std::filesystem::path> &roots);
   static vector<std::filesystem::path> GetRoots(const string &themeFolders); // The bundled themes, then the Frontend.ThemeFolders ones
   // The theme to use for a Frontend.Theme value: the named one, else the 'base' theme, else the
   // first one found (nullptr when there is none)
   static const Entry *Select(const vector<Entry> &themes, const string &name);

   // Normalized rectangle of the design canvas (top-left origin, fractions of the canvas size)
   struct Rect
   {
      float x = 0.f, y = 0.f, w = 0.f, h = 0.f;
   };

   // Events driving the visibility and playback of media elements, as a bitmask. 'Show' fires
   // when the theme starts being displayed, the navigation ones on wheel/category navigation steps
   enum Trigger : uint8_t
   {
      TriggerNone = 0,
      TriggerShow = 1,
      TriggerNavLeft = 2,
      TriggerNavRight = 4,
      TriggerNavCatLeft = 8,
      TriggerNavCatRight = 16
   };

   // A media element: a still image, animated image or video drawn in its rectangle, or a sound
   // played without visual representation. The source is either a file of the theme folder
   // ('theme-file:filename') or a media of the selected table ('table-type:typename', any table
   // media type name like 'Playfield' or 'Backglass'). Hidden until one of its start triggers fires,
   // hidden again on its stop triggers; animated medias restart playing from the beginning when a
   // start trigger fires and freeze while hidden, sounds restarting and pausing likewise.
   struct MediaElement
   {
      enum class Fit
      {
         Contain, // Keeps the media aspect, letterboxed and centered in its rectangle
         Cover, // Keeps the media aspect, filling its rectangle and cropping the overflow
         Stretch // Fills its rectangle without preserving the media aspect
      };
      Rect rect;
      bool themeFile = false; // false: media of the selected table
      string source; // Theme file name, or the table media type name as written in the layout
      Fit fit = Fit::Contain;
      bool blur = false; // GPU blurred variant of the media (for backgrounds)
      float rotation = 0.f; // Clockwise rotation in degrees; autoRotate applies the portrait/landscape rule instead
      bool autoRotate = false;
      uint8_t startTriggers = TriggerShow;
      uint8_t stopTriggers = TriggerNone;
   };

   using Color = std::array<float, 4>;

   // Style override of one markdown role. Empty/unset properties inherit the role defaults
   // (themselves derived from the element's normal text style)
   struct TextStyle
   {
      string fontFile; // Theme font file, or the reserved 'builtin:regular'/'builtin:bold' fonts
      std::optional<float> scale; // Relative to the element's base font size
      std::optional<Color> color;
      std::optional<bool> separator; // Headings only
      std::optional<bool> underline; // Links only
   };

   // A text element: markdown text drawn in its rectangle, with '{placeholder}' substitution of
   // table informations ({title}, {playcount}, {table-filename}, ...) and conditional blocks
   // ('{#year}...{/year}'). The font is a ttf/otf file of the theme folder (the built-in UI font
   // when empty), sized as a fraction of the canvas height. The pane is transparent unless a
   // background color is authored; padding is in fractions of the canvas height (left, top,
   // right, bottom)
   struct TextElement
   {
      Rect rect;
      string fontFile;
      float fontSize = 0.03f;
      string markdown;
      std::optional<Color> color;
      std::optional<Color> background;
      std::array<float, 4> padding {};
      TextStyle emphasis, strong, link;
      std::array<TextStyle, 3> headings;
   };

   // The table wheel: unframed media cells sliding along a band. The band is a sequence of
   // (x, y1, y2) control points relative to the element's rectangle (bottom-left origin, y up):
   // for a cell at horizontal position x, y1/y2 are the lower/upper bounds its height is scaled
   // to fit, linearly interpolated between the control points. A vertical wheel slides its cells
   // top to bottom instead: the control points are (y, x1, x2) with a top-left origin, x1/x2
   // being the left/right bounds the cell width is scaled to fit. With a rotation, a vertical
   // wheel lays its cells out like the spokes of a wheel: each cell is turned by 'rotation'
   // degrees per step away from the selection around a hub located at the horizontal position
   // 'pivot' (relative to the rectangle) and at the height of the band center
   struct WheelElement
   {
      Rect rect;
      vector<std::array<float, 3>> band;
      bool vertical = false;
      int cells = 7;
      float unselectedAlpha = 1.f;
      float rotation = 0.f;
      float pivot = 0.f;
   };

   // The table list: a vertical scrolling list of the filtered table titles, the selection
   // highlighted and kept visible, rows clickable for selection
   struct ListElement
   {
      Rect rect;
      string fontFile;
      float fontSize = 0.03f;
   };

   struct Element
   {
      enum class Type
      {
         Media,
         Text,
         Wheel,
         List,
         HintBar
      };
      // Frontend output the element is drawn on. Playfield is the main frontend window; the others
      // are the ancillary outputs. Each output lays its elements out independently in its own canvas.
      enum class Display
      {
         Playfield,
         Backglass,
         ScoreView,
         Topper
      };
      Type type;
      Display display = Display::Playfield;
      bool showInAttract = false; // Opt-in visibility of the element while jukebox attract mode is active
      MediaElement media;
      TextElement text;
      WheelElement wheel;
      ListElement list;
   };

   struct Layout
   {
      vector<Element> elements; // In draw order: later elements draw on top
      float aspect = 0.f; // Design canvas aspect (width/height) of the parsed variant, 0 when unknown
   };

   // Parses a layout yaml document into its draw sequence. Elements missing mandatory properties
   // (rect, source, ...) are dropped with a log; a document with no valid element yields an empty
   // sequence. Returns false only when the document is not parseable at all.
   static bool ParseLayout(const string &yaml, Layout &layout);

   // Expands the '{placeholder}' tokens of a text template through 'resolve' (returning whether
   // the placeholder is known and writing its value), together with '{#placeholder}...{/placeholder}'
   // conditional blocks emitted only when the placeholder has a non-empty value. Unknown normal
   // placeholders and malformed blocks are preserved literally.
   static string ExpandTextTemplate(const string &text, const std::function<bool(const string &key, string &value)> &resolve);

   // Selects the layout file of a theme folder best fitting a target aspect ratio (width/height),
   // and extracts the design aspect of the selected variant (0 for the unsuffixed universal one).
   // Returns an empty path when the theme has no layout file.
   static std::filesystem::path SelectLayoutFile(const std::filesystem::path &folder, float targetAR, float &aspect);

   // Selects the variant of a 'stem' media (e.g. "underlay", "overlay") best fitting a target
   // aspect ratio: the nearest variant ratio, preferring the wider one on ties; unsuffixed
   // files are only used when no aspect ratio variant exists. When 'animated' is set, video and
   // animated image files are eligible alongside still images. Returns an empty path when absent.
   static std::filesystem::path SelectVariant(const std::filesystem::path &folder, const string &stem, float targetAR, bool animated = false);

   // Computes the 'fit on height, center crop on width' transform used to map the design canvas
   // inside a window: window pixel = canvas coordinate * scale + offset
   static void ComputeFit(float canvasW, float canvasH, int wndW, int wndH, float &scale, float &offsetX, float &offsetY);

   // Evaluates a wheel band at a position along its sliding axis: interpolates the two bounds
   // between the control points (clamped to the end points outside their range), relative to the
   // wheel element rectangle
   static std::pair<float, float> EvalWheelBand(const WheelElement &wheel, float x);
};

}
