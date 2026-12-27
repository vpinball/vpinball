// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "core/VPApp.h"
#include "renderer/Texture.h"
#include "ui/live/frontend/FrontendTheme.h"

#include "doctest.h"


TEST_CASE("FrontendTheme::SelectVariant")
{
   using VPX::Frontend::FrontendTheme;
   const std::filesystem::path theme = GetTestTmpDir() / "themes"sv / "test"sv;
   const auto touch = [](const std::filesystem::path &path)
   {
      std::filesystem::create_directories(path.parent_path());
      std::ofstream file(path, std::ios::binary);
   };
   touch(theme / "underlay.webp"s);
   touch(theme / "underlay-16x9.mp4"s);
   touch(theme / "overlay-16x9.webp"s);
   touch(theme / "overlay-21x9.mkv"s);
   touch(theme / "wheel-empty.webp"s);
   touch(theme / "tie-1x1.webp"s);
   touch(theme / "tie-3x1.webp"s);

   // The nearest variant ratio is preferred, preferring the wider one on ties;
   // unsuffixed files only apply when no ratio variant exists
   CHECK(FrontendTheme::SelectVariant(theme, "underlay"s, 16.f / 9.f).filename() == "underlay.webp"s);
   CHECK(FrontendTheme::SelectVariant(theme, "overlay"s, 16.f / 9.f).filename() == "overlay-16x9.webp"s);
   CHECK(FrontendTheme::SelectVariant(theme, "overlay"s, 4.f).filename() == "overlay-16x9.webp"s);
   CHECK(FrontendTheme::SelectVariant(theme, "missing"s, 1.f).empty());
   // Videos are ignored by default but participate in the aspect ratio selection when allowed
   CHECK(FrontendTheme::SelectVariant(theme, "underlay"s, 16.f / 9.f, true).filename() == "underlay-16x9.mp4"s);
   CHECK(FrontendTheme::SelectVariant(theme, "overlay"s, 2.f, true).filename() == "overlay-16x9.webp"s);
   CHECK(FrontendTheme::SelectVariant(theme, "overlay"s, 2.1f, true).filename() == "overlay-21x9.mkv"s);
   CHECK(FrontendTheme::SelectVariant(theme, "tie"s, 2.f).filename() == "tie-3x1.webp"s); // Tie: prefer the wider variant
}

TEST_CASE("FrontendTheme::SelectLayoutFile")
{
   using VPX::Frontend::FrontendTheme;
   const std::filesystem::path theme = GetTestTmpDir() / "themes"sv / "testlayout"sv;
   const auto touch = [](const std::filesystem::path &path)
   {
      std::filesystem::create_directories(path.parent_path());
      std::ofstream file(path, std::ios::binary);
   };
   touch(theme / "layout.yaml"s);
   touch(theme / "layout-21x9.yaml"s);
   touch(theme / "layout-9x16.yaml"s);
   touch(theme / "layout.webp"s); // Media files are not layouts

   float aspect = 0.f;
   CHECK(FrontendTheme::SelectLayoutFile(theme, 16.f / 9.f, aspect).filename() == "layout-21x9.yaml"s);
   CHECK(aspect == doctest::Approx(21.f / 9.f));
   CHECK(FrontendTheme::SelectLayoutFile(theme, 0.5f, aspect).filename() == "layout-9x16.yaml"s);
   CHECK(aspect == doctest::Approx(9.f / 16.f));
   // Between the two variants: the nearest ratio, even when narrower than the display
   CHECK(FrontendTheme::SelectLayoutFile(theme, 1.f, aspect).filename() == "layout-9x16.yaml"s);
   CHECK(FrontendTheme::SelectLayoutFile(theme, 1.5f, aspect).filename() == "layout-21x9.yaml"s);
   // The unsuffixed file only applies when no ratio variant exists... it never does here
   CHECK(FrontendTheme::SelectLayoutFile(theme, 4.f, aspect).filename() == "layout-21x9.yaml"s);
}

TEST_CASE("FrontendTheme::Discover")
{
   using VPX::Frontend::FrontendTheme;
   const std::filesystem::path root = GetTestTmpDir() / "themeRoots"sv;
   const auto touch = [](const std::filesystem::path &path)
   {
      std::filesystem::create_directories(path.parent_path());
      std::ofstream file(path, std::ios::binary);
   };
   touch(root / "Alpha"s / "layout-16x9.yaml"s);
   touch(root / "Alpha"s / "overlay.webp"s);
   touch(root / "Beta"s / "underlay.webp"s); // No layout: not a theme
   touch(root / "not-a-folder.txt"s);


   const auto themes = FrontendTheme::Discover({ root });
   REQUIRE(themes.size() == 1);
   CHECK(themes[0].name == "Alpha"s);
   CHECK(themes[0].folder == root / "Alpha"s);
}

TEST_CASE("FrontendTheme::Select")
{
   using VPX::Frontend::FrontendTheme;
   const vector<FrontendTheme::Entry> themes { { "arcade"s, "a"s }, { "base"s, "b"s }, { "vertical-carousel"s, "c"s } };
   CHECK(FrontendTheme::Select(themes, "vertical-carousel"s)->name == "vertical-carousel"s);
   CHECK(FrontendTheme::Select(themes, ""s)->name == "base"s);
   CHECK(FrontendTheme::Select(themes, "missing"s)->name == "base"s);
   const vector<FrontendTheme::Entry> noBase { { "arcade"s, "a"s }, { "vertical-carousel"s, "c"s } };
   CHECK(FrontendTheme::Select(noBase, ""s)->name == "arcade"s);
   CHECK(FrontendTheme::Select({}, ""s) == nullptr);
}

TEST_CASE("FrontendTheme::ParseLayout bundled vertical carousel theme")
{
   using VPX::Frontend::FrontendTheme;
   for (const string &file : { "layout-9x16.yaml"s, "layout-16x9.yaml"s })
   {
      const std::filesystem::path path = g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Assets, "frontend/vertical-carousel/"s + file);
      REQUIRE(FileExists(path));
      std::ifstream stream(path);
      std::stringstream buffer;
      buffer << stream.rdbuf();
      FrontendTheme::Layout layout;
      CHECK(FrontendTheme::ParseLayout(buffer.str(), layout));
      bool hasVerticalWheel = false, hasPlayfield = false, hasDescription = false, allMediaShownInAttract = true, allTextHiddenInAttract = true;
      for (const auto &element : layout.elements)
      {
         hasVerticalWheel |= element.type == FrontendTheme::Element::Type::Wheel && element.wheel.vertical && !element.showInAttract;
         hasPlayfield
            |= element.type == FrontendTheme::Element::Type::Media && !element.media.themeFile && element.media.source == TableCatalog::MediaType::Playfield && element.showInAttract;
         hasDescription |= element.type == FrontendTheme::Element::Type::Text && element.text.markdown.find("{description}"s) != string::npos && !element.showInAttract;
         allMediaShownInAttract &= element.type != FrontendTheme::Element::Type::Media || element.showInAttract;
         allTextHiddenInAttract &= element.type != FrontendTheme::Element::Type::Text || !element.showInAttract;
      }
      CHECK(hasVerticalWheel);
      CHECK(hasPlayfield);
      CHECK(hasDescription);
      CHECK(allMediaShownInAttract);
      CHECK(allTextHiddenInAttract);
   }
}

TEST_CASE("FrontendTheme::ParseLayout bundled themes end with the hint bar")
{
   using VPX::Frontend::FrontendTheme;
   const vector<string> files { "frontend/base/layout-21x9.yaml"s, "frontend/base/layout-9x16.yaml"s, "frontend/vertical-carousel/layout-16x9.yaml"s,
      "frontend/vertical-carousel/layout-9x16.yaml"s };
   for (const string &file : files)
   {
      const std::filesystem::path path = g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Assets, file);
      REQUIRE(FileExists(path));
      std::ifstream stream(path);
      std::stringstream buffer;
      buffer << stream.rdbuf();
      FrontendTheme::Layout layout;
      CHECK(FrontendTheme::ParseLayout(buffer.str(), layout));
      REQUIRE(!layout.elements.empty());
      CHECK(layout.elements.back().type == FrontendTheme::Element::Type::HintBar);
      CHECK(layout.elements.back().showInAttract);
   }
}

TEST_CASE("FrontendTheme::ParseLayout elements")
{
   using VPX::Frontend::FrontendTheme;
   FrontendTheme::Layout layout;
   const bool ok = FrontendTheme::ParseLayout("# A comment\n"
                                              "elements:\n"
                                              "  - type: media # trailing comment\n"
                                              "    rect: [0, 0, 1, 1]\n"
                                              "    attract: true\n"
                                              "    source: theme-file:underlay-21x9.webp\n"
                                              "    fit: stretch\n"
                                              "  - type: media\n"
                                              "    rect: [0.01, 0.17, 0.98, 0.61]\n"
                                              "    display: ScoreView\n"
                                              "    source: table-type:Playfield\n"
                                              "    fit: cover\n"
                                              "    blur: true\n"
                                              "    rotation: auto\n"
                                              "    start-trigger: [nav-left, nav-right]\n"
                                              "    stop-trigger: none\n"
                                              "  - type: text\n"
                                              "    rect: [0.55, 0.06, 0.44, 0.12]\n"
                                              "    font: { file: myfont.ttf, size: 0.04 }\n"
                                              "    color: [0.667, 0.667, 0.745, 0.902]\n"
                                              "    background: [0, 0, 0, 0.45]\n"
                                              "    padding: [0.01, 0.02]\n"
                                              "    emphasis: { scale: 0.9, color: [0.5, 0.5, 0.5, 1] }\n"
                                              "    strong: { file: builtin:bold, scale: 1.1, color: [1, 1, 1, 1] }\n"
                                              "    h1: { file: builtin:bold, scale: 1.6, color: [1, 1, 1, 1], separator: true }\n"
                                              "    link: { scale: 1.0, color: [0.4, 0.7, 1, 1], underline: false }\n"
                                              "    markdown: \"**{title}**\\n{manufacturer}\"\n"
                                              "  - type: wheel\n"
                                              "    rect: [0, 0.8, 1, 0.15]\n"
                                              "    band:\n"
                                              "      - [0, 0.1, 0.9]\n"
                                              "      - [0.5, 0, 1]\n"
                                              "      - [1, 0.1, 0.9]\n"
                                              "  - type: list\n"
                                              "    rect: [0.3, 0.2, 0.4, 0.5]\n"
                                              "    font: 0.03\n"
                                              "  - type: hint-bar\n"
                                              "    attract: true\n",
      layout);
   CHECK(ok);
   REQUIRE(layout.elements.size() == 6);

   REQUIRE(layout.elements[0].type == FrontendTheme::Element::Type::Media);
   CHECK(layout.elements[0].media.themeFile);
   CHECK(layout.elements[0].media.source == "underlay-21x9.webp"s);
   CHECK(layout.elements[0].media.rect.w == doctest::Approx(1.f));
   CHECK(layout.elements[0].media.fit == FrontendTheme::MediaElement::Fit::Stretch);
   CHECK(layout.elements[0].showInAttract);
   CHECK(layout.elements[0].media.startTriggers == FrontendTheme::TriggerShow);
   CHECK(layout.elements[0].media.stopTriggers == FrontendTheme::TriggerNone);

   CHECK(layout.elements[0].display == FrontendTheme::Element::Display::Playfield); // Output assignment is optional and defaults to the playfield
   CHECK(layout.elements[1].display == FrontendTheme::Element::Display::ScoreView);
   CHECK(!layout.elements[1].showInAttract); // Attract-mode visibility is opt-in
   const auto &pf = layout.elements[1].media;
   CHECK(!pf.themeFile);
   CHECK(pf.source == TableCatalog::MediaType::Playfield);
   CHECK(pf.autoRotate);
   CHECK(pf.fit == FrontendTheme::MediaElement::Fit::Cover);
   CHECK(pf.blur);
   CHECK(pf.rect.x == doctest::Approx(0.01f));
   CHECK((pf.startTriggers & FrontendTheme::TriggerNavLeft) != 0);
   CHECK((pf.startTriggers & FrontendTheme::TriggerNavRight) != 0);
   CHECK((pf.startTriggers & FrontendTheme::TriggerShow) == 0);

   REQUIRE(layout.elements[2].type == FrontendTheme::Element::Type::Text);
   CHECK(layout.elements[2].text.fontFile == "myfont.ttf"s);
   CHECK(layout.elements[2].text.fontSize == doctest::Approx(0.04f));
   CHECK(layout.elements[2].text.markdown == "**{title}**\n{manufacturer}"s);
   REQUIRE(layout.elements[2].text.color.has_value());
   CHECK((*layout.elements[2].text.color)[0] == doctest::Approx(0.667f));
   CHECK((*layout.elements[2].text.color)[3] == doctest::Approx(0.902f));
   REQUIRE(layout.elements[2].text.background.has_value());
   CHECK((*layout.elements[2].text.background)[3] == doctest::Approx(0.45f));
   CHECK(layout.elements[2].text.padding[0] == doctest::Approx(0.01f));
   CHECK(layout.elements[2].text.padding[1] == doctest::Approx(0.02f));
   CHECK(layout.elements[2].text.padding[2] == doctest::Approx(0.01f));
   CHECK(layout.elements[2].text.padding[3] == doctest::Approx(0.02f));
   REQUIRE(layout.elements[2].text.emphasis.scale.has_value());
   CHECK(*layout.elements[2].text.emphasis.scale == doctest::Approx(0.9f));
   CHECK(layout.elements[2].text.strong.fontFile == "builtin:bold"s);
   REQUIRE(layout.elements[2].text.strong.scale.has_value());
   CHECK(*layout.elements[2].text.strong.scale == doctest::Approx(1.1f));
   REQUIRE(layout.elements[2].text.headings[0].separator.has_value());
   CHECK(*layout.elements[2].text.headings[0].separator);
   REQUIRE(layout.elements[2].text.headings[0].scale.has_value());
   CHECK(*layout.elements[2].text.headings[0].scale == doctest::Approx(1.6f));
   REQUIRE(layout.elements[2].text.link.underline.has_value());
   CHECK(!*layout.elements[2].text.link.underline);

   REQUIRE(layout.elements[3].type == FrontendTheme::Element::Type::Wheel);
   REQUIRE(layout.elements[3].wheel.band.size() == 3);
   CHECK(layout.elements[3].wheel.band[1][0] == doctest::Approx(0.5f));
   CHECK(layout.elements[3].wheel.band[1][2] == doctest::Approx(1.f));

   REQUIRE(layout.elements[4].type == FrontendTheme::Element::Type::List);
   CHECK(layout.elements[4].list.fontFile.empty());
   CHECK(layout.elements[4].list.fontSize == doctest::Approx(0.03f));

   REQUIRE(layout.elements[5].type == FrontendTheme::Element::Type::HintBar);
   CHECK(layout.elements[5].showInAttract);
}

TEST_CASE("FrontendTheme::ParseLayout score view media type")
{
   using VPX::Frontend::FrontendTheme;
   FrontendTheme::Layout layout;
   CHECK(FrontendTheme::ParseLayout("elements:\n"
                                    "  - type: media\n"
                                    "    rect: [0, 0, 1, 1]\n"
                                    "    source: table-type:ScoreView\n",
      layout));
   REQUIRE(layout.elements.size() == 1);
   CHECK(layout.elements[0].media.source == TableCatalog::MediaType::ScoreView);
}

TEST_CASE("FrontendTheme::ParseLayout display outputs")
{
   using VPX::Frontend::FrontendTheme;
   FrontendTheme::Layout layout;
   CHECK(FrontendTheme::ParseLayout("elements:\n"
                                    "  - type: hint-bar\n"
                                    "  - type: hint-bar\n"
                                    "    display: Backglass\n"
                                    "  - type: hint-bar\n"
                                    "    display: scoreview\n"
                                    "  - type: hint-bar\n"
                                    "    display: Topper\n",
      layout));
   REQUIRE(layout.elements.size() == 4);
   CHECK(layout.elements[0].display == FrontendTheme::Element::Display::Playfield);
   CHECK(layout.elements[1].display == FrontendTheme::Element::Display::Backglass);
   CHECK(layout.elements[2].display == FrontendTheme::Element::Display::ScoreView);
   CHECK(layout.elements[3].display == FrontendTheme::Element::Display::Topper);
}

TEST_CASE("FrontendTheme::ParseLayout custom media type")
{
   using VPX::Frontend::FrontendTheme;
   FrontendTheme::Layout layout;
   CHECK(FrontendTheme::ParseLayout("elements:\n"
                                    "  - type: media\n"
                                    "    rect: [0, 0, 1, 1]\n"
                                    "    source: table-type:CustomDisplay\n",
      layout));
   REQUIRE(layout.elements.size() == 1);
   CHECK(layout.elements[0].media.source == "CustomDisplay"s);
}

TEST_CASE("FrontendTheme::ParseLayout audio media")
{
   using VPX::Frontend::FrontendTheme;
   FrontendTheme::Layout layout;
   CHECK(FrontendTheme::ParseLayout("elements:\n"
                                    "  - type: media\n"
                                    "    source: theme-file:nav-left.ogg\n"
                                    "    start-trigger: nav-left\n"
                                    "  - type: media\n"
                                    "    source: table-type:AudioEffect\n"
                                    "    start-trigger: nav-right\n",
      layout));
   REQUIRE(layout.elements.size() == 2);
   CHECK(layout.elements[0].media.themeFile);
   CHECK(layout.elements[0].media.source == "nav-left.ogg"s);
   CHECK(layout.elements[0].media.rect.w == doctest::Approx(0.f));
   CHECK((layout.elements[0].media.startTriggers & FrontendTheme::TriggerNavLeft) != 0);
   CHECK(!layout.elements[1].media.themeFile);
   CHECK(layout.elements[1].media.source == "AudioEffect"s);
   CHECK(layout.elements[1].media.rect.w == doctest::Approx(0.f));
   CHECK((layout.elements[1].media.startTriggers & FrontendTheme::TriggerNavRight) != 0);
}

TEST_CASE("FrontendTheme::ParseLayout invalid elements are dropped")
{
   using VPX::Frontend::FrontendTheme;
   FrontendTheme::Layout layout;
   const bool ok = FrontendTheme::ParseLayout("elements:\n"
                                              "  - type: media\n"
                                              "    rect: [0, 0, 1, 1]\n" // No source: dropped
                                              "  - type: media\n"
                                              "    rect: [0, 0, 1, 1]\n"
                                              "    source: table-type:\n" // Empty media type: dropped
                                              "  - type: media\n"
                                              "    source: table-type:Backglass\n" // No rectangle on a visual media: dropped
                                              "  - type: hint-bar\n"
                                              "    display: DMD\n" // Unknown output: dropped
                                              "  - type: wheel\n"
                                              "    rect: [0, 0.8, 1, 0.15]\n"
                                              "    band: [[0, 0.1, 0.9]]\n" // A single control point: dropped
                                              "  - type: media\n"
                                              "    rect: [0.1, 0.1, 0.5, 0.5]\n"
                                              "    source: table-type:Backglass\n",
      layout);
   CHECK(ok);
   REQUIRE(layout.elements.size() == 1);
   CHECK(layout.elements[0].media.source == TableCatalog::MediaType::Backglass);
}

TEST_CASE("FrontendTheme::ParseLayout invalid optional text style is ignored")
{
   using VPX::Frontend::FrontendTheme;
   FrontendTheme::Layout layout;
   CHECK(FrontendTheme::ParseLayout("elements:\n"
                                    "  - type: text\n"
                                    "    rect: [0, 0, 1, 1]\n"
                                    "    h1: { scale: -1 }\n"
                                    "    markdown: \"**{title}**\"\n",
      layout));
   REQUIRE(layout.elements.size() == 1);
   CHECK(!layout.elements[0].text.headings[0].scale.has_value());
}

TEST_CASE("FrontendTheme::ParseLayout inline band")
{
   using VPX::Frontend::FrontendTheme;
   FrontendTheme::Layout layout;
   CHECK(FrontendTheme::ParseLayout("elements:\n"
                                    "  - type: wheel\n"
                                    "    rect: [0, 0.8, 1, 0.15]\n"
                                    "    band: [[0, 0.1, 0.9], [0.5, 0, 1], [1, 0.1, 0.9]]\n",
      layout));
   REQUIRE(layout.elements.size() == 1);
   REQUIRE(layout.elements[0].wheel.band.size() == 3);
   CHECK(layout.elements[0].wheel.band[2][1] == doctest::Approx(0.1f));
}

TEST_CASE("FrontendTheme::ParseLayout vertical wheel")
{
   using VPX::Frontend::FrontendTheme;
   FrontendTheme::Layout layout;
   CHECK(FrontendTheme::ParseLayout("elements:\n"
                                    "  - type: wheel\n"
                                    "    rect: [0, 0, 0.3, 1]\n"
                                    "    orientation: vertical\n"
                                    "    cells: 9\n"
                                    "    unselected-alpha: 0.5\n"
                                    "    rotation: 7.5\n"
                                    "    pivot: -1.5\n"
                                    "    band: [[0, 0.2, 0.8], [0.5, 0, 1], [1, 0.2, 0.8]]\n"
                                    "  - type: wheel\n"
                                    "    rect: [0, 0.8, 1, 0.15]\n"
                                    "    band: [[0, 0.1, 0.9], [1, 0.1, 0.9]]\n",
      layout));
   REQUIRE(layout.elements.size() == 2);
   CHECK(layout.elements[0].wheel.vertical);
   CHECK(layout.elements[0].wheel.cells == 9);
   CHECK(layout.elements[0].wheel.unselectedAlpha == doctest::Approx(0.5f));
   CHECK(layout.elements[0].wheel.rotation == doctest::Approx(7.5f));
   CHECK(layout.elements[0].wheel.pivot == doctest::Approx(-1.5f));
   CHECK_FALSE(layout.elements[1].wheel.vertical);
   CHECK(layout.elements[1].wheel.rotation == doctest::Approx(0.f));
   CHECK(layout.elements[1].wheel.cells == 7);
   CHECK(layout.elements[1].wheel.unselectedAlpha == doctest::Approx(1.f));
}

TEST_CASE("FrontendTheme::ExpandTextTemplate")
{
   using VPX::Frontend::FrontendTheme;
   const auto resolve = [](const string &key, string &value)
   {
      if (key == "present"s)
      {
         value = "yes"s;
         return true;
      }
      if (key == "empty"s)
      {
         value.clear();
         return true;
      }
      return false;
   };

   CHECK(FrontendTheme::ExpandTextTemplate("{#present}({present}){/present}"s, resolve) == "(yes)"s);
   CHECK(FrontendTheme::ExpandTextTemplate("{#empty}({empty}){/empty}"s, resolve) == ""s);
   CHECK(FrontendTheme::ExpandTextTemplate("a{empty}b"s, resolve) == "ab"s);
   CHECK(FrontendTheme::ExpandTextTemplate("{#present}A{#empty}B{/empty}{#present}C{/present}{/present}"s, resolve) == "AC"s);
   CHECK(FrontendTheme::ExpandTextTemplate("{unknown}"s, resolve) == "{unknown}"s);
   CHECK(FrontendTheme::ExpandTextTemplate("{#present}abc"s, resolve) == "{#present}abc"s);
   CHECK(FrontendTheme::ExpandTextTemplate("{/present}"s, resolve) == "{/present}"s);
   CHECK(FrontendTheme::ExpandTextTemplate("one\n{#present}two\n{/present}{#empty}three\n{/empty}four"s, resolve) == "one\ntwo\nfour"s);
}

TEST_CASE("FrontendTheme::EvalWheelBand")
{
   using VPX::Frontend::FrontendTheme;
   FrontendTheme::WheelElement wheel;
   wheel.band = { { 0.f, 0.1f, 0.9f }, { 0.5f, 0.f, 1.f }, { 1.f, 0.1f, 0.9f } };
   // Control points evaluate exactly
   CHECK(FrontendTheme::EvalWheelBand(wheel, 0.f).first == doctest::Approx(0.1f));
   CHECK(FrontendTheme::EvalWheelBand(wheel, 0.5f).second == doctest::Approx(1.f));
   // Linear interpolation between the control points
   CHECK(FrontendTheme::EvalWheelBand(wheel, 0.25f).first == doctest::Approx(0.05f));
   CHECK(FrontendTheme::EvalWheelBand(wheel, 0.25f).second == doctest::Approx(0.95f));
   // Clamped to the end points outside their range
   CHECK(FrontendTheme::EvalWheelBand(wheel, -1.f).first == doctest::Approx(0.1f));
   CHECK(FrontendTheme::EvalWheelBand(wheel, 2.f).second == doctest::Approx(0.9f));
}

TEST_CASE("FrontendTheme::ComputeFit")
{
   float scale, offsetX, offsetY;
   VPX::Frontend::FrontendTheme::ComputeFit(21.f / 9.f, 1.f, 1600, 900, scale, offsetX, offsetY); // 21:9 canvas on 16:9 window
   CHECK(scale == doctest::Approx(900.f));
   CHECK(offsetX == doctest::Approx((1600.f - 21.f / 9.f * 900.f) * 0.5f)); // Canvas overflows on width: center cropped
   CHECK(offsetY == doctest::Approx(0.f));
}

TEST_CASE("FrontendTheme::ParseLayout bundled theme")
{
   using VPX::Frontend::FrontendTheme;
   // The bundled base theme must stay valid: it is the layout users get out of the box
   const std::filesystem::path path = g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Assets, "frontend/base/layout-21x9.yaml");
   REQUIRE(FileExists(path));
   std::ifstream stream(path);
   std::stringstream buffer;
   buffer << stream.rdbuf();
   FrontendTheme::Layout layout;
   CHECK(FrontendTheme::ParseLayout(buffer.str(), layout));
   REQUIRE(layout.elements.size() >= 3);
   REQUIRE(layout.elements[0].type == FrontendTheme::Element::Type::Media);
   CHECK(layout.elements[0].media.source == TableCatalog::MediaType::Backglass);
   CHECK(layout.elements[0].media.fit == FrontendTheme::MediaElement::Fit::Cover);
   CHECK(layout.elements[0].media.blur);
   bool hasWheel = false, hasPlayfield = false, hasStyledInfo = false, hasBlurredBackdrop = false, hasLogoTitle = false, hasTitleFallback = false, hasFilenameAfterWheel = false;
   bool hasBackglassOutput = false, hasScoreViewOutput = false, hasTopperOutput = false;
   bool seenWheel = false;
   int attractMedia = 0, attractText = 0, attractWheels = 0;
   for (const auto &element : layout.elements)
   {
      const bool playfieldOutput = element.display == FrontendTheme::Element::Display::Playfield;
      attractMedia += playfieldOutput && element.type == FrontendTheme::Element::Type::Media && element.showInAttract ? 1 : 0;
      attractText += playfieldOutput && element.type == FrontendTheme::Element::Type::Text && element.showInAttract ? 1 : 0;
      attractWheels += playfieldOutput && element.type == FrontendTheme::Element::Type::Wheel && element.showInAttract ? 1 : 0;
      const bool outputMedia = element.type == FrontendTheme::Element::Type::Media && !element.media.themeFile && element.media.fit == FrontendTheme::MediaElement::Fit::Stretch
         && element.media.rect.x == doctest::Approx(0.f) && element.media.rect.y == doctest::Approx(0.f) && element.media.rect.w == doctest::Approx(1.f)
         && element.media.rect.h == doctest::Approx(1.f);
      hasBackglassOutput |= outputMedia && element.display == FrontendTheme::Element::Display::Backglass && element.media.source == TableCatalog::MediaType::Backglass;
      hasScoreViewOutput |= outputMedia && element.display == FrontendTheme::Element::Display::ScoreView && element.media.source == TableCatalog::MediaType::ScoreView;
      hasTopperOutput |= outputMedia && element.display == FrontendTheme::Element::Display::Topper && element.media.source == TableCatalog::MediaType::Topper;
      hasWheel |= element.type == FrontendTheme::Element::Type::Wheel && !element.showInAttract;
      seenWheel |= element.type == FrontendTheme::Element::Type::Wheel;
      hasPlayfield |= element.type == FrontendTheme::Element::Type::Media && !element.media.themeFile && element.media.source == TableCatalog::MediaType::Playfield && element.showInAttract;
      hasBlurredBackdrop |= element.type == FrontendTheme::Element::Type::Media && !element.media.themeFile && element.media.source == TableCatalog::MediaType::Backglass
         && element.media.fit == FrontendTheme::MediaElement::Fit::Cover && element.media.blur;
      if (element.type == FrontendTheme::Element::Type::Text)
      {
         hasStyledInfo |= element.text.markdown.find("{#year}"s) != string::npos && element.text.color.has_value() && element.text.headings[0].scale.has_value()
            && !element.text.background.has_value() && !element.showInAttract;
         hasTitleFallback |= element.text.markdown.find("{#no-media:Logo}# {title}\n{/no-media:Logo}"s) != string::npos;
         hasLogoTitle |= element.text.markdown.find("{#media:Logo}![Logo](table-type:Logo)\n{/media:Logo}"s) != string::npos;
         hasFilenameAfterWheel |= seenWheel && element.text.markdown == "{table-filename}"s && element.text.rect.y == doctest::Approx(0.94f) && !element.showInAttract;
      }
   }
   CHECK(hasWheel);
   CHECK(hasPlayfield);
   CHECK(hasStyledInfo);
   CHECK(hasBlurredBackdrop);
   CHECK(hasLogoTitle);
   CHECK(hasTitleFallback);
   CHECK(hasFilenameAfterWheel);
   CHECK(hasBackglassOutput);
   CHECK(hasScoreViewOutput);
   CHECK(hasTopperOutput);
   CHECK(attractMedia == 4); // Backdrop and three table medias on the playfield output
   CHECK(attractText == 0); // Informations and filename stay interactive-only
   CHECK(attractWheels == 0);
}

TEST_CASE("FrontendTheme::ParseLayout bundled cabinet theme")
{
   using VPX::Frontend::FrontendTheme;
   // The portrait cabinet layout is covered by its fullscreen playfield media: it must not pay
   // for (nor depend on) the blurred backglass backdrop of the ultrawide layout
   const std::filesystem::path path = g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Assets, "frontend/base/layout-9x16.yaml");
   REQUIRE(FileExists(path));
   std::ifstream stream(path);
   std::stringstream buffer;
   buffer << stream.rdbuf();
   FrontendTheme::Layout layout;
   CHECK(FrontendTheme::ParseLayout(buffer.str(), layout));
   REQUIRE(!layout.elements.empty());
   REQUIRE(layout.elements[0].type == FrontendTheme::Element::Type::Media);
   CHECK(layout.elements[0].media.source == TableCatalog::MediaType::Playfield);
   CHECK(layout.elements[0].media.fit == FrontendTheme::MediaElement::Fit::Cover);
   bool hasBlurredBackdrop = false, hasLogoTitle = false, hasTitleFallback = false, hasFilename = false;
   bool hasBackglassOutput = false, hasScoreViewOutput = false, hasTopperOutput = false;
   int attractMedia = 0, attractText = 0, attractWheels = 0;
   for (const auto &element : layout.elements)
   {
      const bool playfieldOutput = element.display == FrontendTheme::Element::Display::Playfield;
      attractMedia += playfieldOutput && element.type == FrontendTheme::Element::Type::Media && element.showInAttract ? 1 : 0;
      attractText += playfieldOutput && element.type == FrontendTheme::Element::Type::Text && element.showInAttract ? 1 : 0;
      attractWheels += playfieldOutput && element.type == FrontendTheme::Element::Type::Wheel && element.showInAttract ? 1 : 0;
      hasBlurredBackdrop |= element.type == FrontendTheme::Element::Type::Media && element.media.blur;
      hasBackglassOutput |= element.type == FrontendTheme::Element::Type::Media && element.display == FrontendTheme::Element::Display::Backglass
         && element.media.source == TableCatalog::MediaType::Backglass && element.media.fit == FrontendTheme::MediaElement::Fit::Stretch;
      hasScoreViewOutput |= element.type == FrontendTheme::Element::Type::Media && element.display == FrontendTheme::Element::Display::ScoreView
         && element.media.source == TableCatalog::MediaType::ScoreView && element.media.fit == FrontendTheme::MediaElement::Fit::Stretch;
      hasTopperOutput |= element.type == FrontendTheme::Element::Type::Media && element.display == FrontendTheme::Element::Display::Topper
         && element.media.source == TableCatalog::MediaType::Topper && element.media.fit == FrontendTheme::MediaElement::Fit::Stretch;
      if (element.type == FrontendTheme::Element::Type::Text)
      {
         hasTitleFallback |= element.text.markdown.find("{#no-media:Logo}# {title}\n{/no-media:Logo}"s) != string::npos;
         hasLogoTitle |= element.text.markdown.find("{#media:Logo}![Logo](table-type:Logo)\n{/media:Logo}"s) != string::npos && element.text.rect.h == doctest::Approx(0.66f);
         hasFilename |= element.text.markdown == "{table-filename}"s && !element.showInAttract;
      }
   }
   CHECK(!hasBlurredBackdrop);
   CHECK(hasLogoTitle);
   CHECK(hasTitleFallback);
   CHECK(hasFilename);
   CHECK(hasBackglassOutput);
   CHECK(hasScoreViewOutput);
   CHECK(hasTopperOutput);
   CHECK(attractMedia == 1); // Only the playfield remains on its output; the overlay stays interactive-only
   CHECK(attractText == 0); // Title and filename stay interactive-only
   CHECK(attractWheels == 0);
}
