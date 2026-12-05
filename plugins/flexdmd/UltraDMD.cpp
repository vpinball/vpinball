#include "UltraDMD.h"
#include "scenes/SingleLineScene.h"
#include "scenes/TwoLineScene.h"
#include "scenes/BackgroundScene.h"
#include "scenes/ScrollingCreditsScene.h"
#include "actors/Label.h"
#include "actors/Frame.h"
#include "actors/GIFImage.h"
#include "actors/Video.h"
#include "actors/ImageSequence.h"

#include "resources/ResourceDef.h"

#include <algorithm>
#include <cctype>
#include <sstream>


namespace Flex {

namespace
{

   struct UltraDMDNamedColor
   {
      const char* name;
      ColorRGBA32 color;
   };

   static constexpr UltraDMDNamedColor ultraDMDColors[] = {
      { "aliceblue", RGB(240, 248, 255) },
      { "antiquewhite", RGB(250, 235, 215) },
      { "aqua", RGB(0, 255, 255) },
      { "aquamarine", RGB(127, 255, 212) },
      { "azure", RGB(240, 255, 255) },
      { "beige", RGB(245, 245, 220) },
      { "bisque", RGB(255, 228, 196) },
      { "blanchedalmond", RGB(255, 235, 205) },
      { "blue", RGB(0, 0, 255) },
      { "blueviolet", RGB(138, 43, 226) },
      { "brown", RGB(165, 42, 42) },
      { "burlywood", RGB(222, 184, 135) },
      { "cadetblue", RGB(95, 158, 160) },
      { "chartreuse", RGB(127, 255, 0) },
      { "chocolate", RGB(210, 105, 30) },
      { "coral", RGB(255, 127, 80) },
      { "cornflowerblue", RGB(100, 149, 237) },
      { "cornsilk", RGB(255, 248, 220) },
      { "crimson", RGB(220, 20, 60) },
      { "cyan", RGB(0, 255, 255) },
      { "darkblue", RGB(0, 0, 139) },
      { "darkcyan", RGB(0, 139, 139) },
      { "darkgoldenrod", RGB(184, 134, 11) },
      { "darkgray", RGB(169, 169, 169) },
      { "darkgreen", RGB(0, 100, 0) },
      { "darkkhaki", RGB(189, 183, 107) },
      { "darkmagenta", RGB(139, 0, 139) },
      { "darkolivegreen", RGB(85, 107, 47) },
      { "darkorange", RGB(255, 140, 0) },
      { "darkorchid", RGB(153, 50, 204) },
      { "darkred", RGB(139, 0, 0) },
      { "darksalmon", RGB(233, 150, 122) },
      { "darkseagreen", RGB(143, 188, 139) },
      { "darkslateblue", RGB(72, 61, 139) },
      { "darkslategray", RGB(47, 79, 79) },
      { "darkturquoise", RGB(0, 206, 209) },
      { "darkviolet", RGB(148, 0, 211) },
      { "deeppink", RGB(255, 20, 147) },
      { "deepskyblue", RGB(0, 191, 255) },
      { "dimgray", RGB(105, 105, 105) },
      { "dodgerblue", RGB(30, 144, 255) },
      { "firebrick", RGB(178, 34, 34) },
      { "floralwhite", RGB(255, 250, 240) },
      { "forestgreen", RGB(34, 139, 34) },
      { "fuchsia", RGB(255, 0, 255) },
      { "gainsboro", RGB(220, 220, 220) },
      { "ghostwhite", RGB(248, 248, 255) },
      { "gold", RGB(255, 215, 0) },
      { "goldenrod", RGB(218, 165, 32) },
      { "gray", RGB(128, 128, 128) },
      { "green", RGB(0, 128, 0) },
      { "greenyellow", RGB(173, 255, 47) },
      { "honeydew", RGB(240, 255, 240) },
      { "hotpink", RGB(255, 105, 180) },
      { "indianred", RGB(205, 92, 92) },
      { "indigo", RGB(75, 0, 130) },
      { "ivory", RGB(255, 255, 240) },
      { "khaki", RGB(240, 230, 140) },
      { "lavender", RGB(230, 230, 250) },
      { "lavenderblush", RGB(255, 240, 245) },
      { "lawngreen", RGB(124, 252, 0) },
      { "lemonchiffon", RGB(255, 250, 205) },
      { "lightblue", RGB(173, 216, 230) },
      { "lightcoral", RGB(240, 128, 128) },
      { "lightcyan", RGB(224, 255, 255) },
      { "lightgoldenrodyellow", RGB(250, 250, 210) },
      { "lightgray", RGB(211, 211, 211) },
      { "lightgreen", RGB(144, 238, 144) },
      { "lightpink", RGB(255, 182, 193) },
      { "lightsalmon", RGB(255, 160, 122) },
      { "lightseagreen", RGB(32, 178, 170) },
      { "lightskyblue", RGB(135, 206, 250) },
      { "lightslategray", RGB(119, 136, 153) },
      { "lightsteelblue", RGB(176, 196, 222) },
      { "lightyellow", RGB(255, 255, 224) },
      { "lime", RGB(0, 255, 0) },
      { "limegreen", RGB(50, 205, 50) },
      { "linen", RGB(250, 240, 230) },
      { "magenta", RGB(255, 0, 255) },
      { "maroon", RGB(128, 0, 0) },
      { "mediumaquamarine", RGB(102, 205, 170) },
      { "mediumblue", RGB(0, 0, 205) },
      { "mediumorchid", RGB(186, 85, 211) },
      { "mediumpurple", RGB(147, 112, 219) },
      { "mediumseagreen", RGB(60, 179, 113) },
      { "mediumslateblue", RGB(123, 104, 238) },
      { "mediumspringgreen", RGB(0, 250, 154) },
      { "mediumturquoise", RGB(72, 209, 204) },
      { "mediumvioletred", RGB(199, 21, 133) },
      { "midnightblue", RGB(25, 25, 112) },
      { "mintcream", RGB(245, 255, 250) },
      { "mistyrose", RGB(255, 228, 225) },
      { "moccasin", RGB(255, 228, 181) },
      { "navajowhite", RGB(255, 222, 173) },
      { "navy", RGB(0, 0, 128) },
      { "oldlace", RGB(253, 245, 230) },
      { "olive", RGB(128, 128, 0) },
      { "olivedrab", RGB(107, 142, 35) },
      { "orange", RGB(255, 165, 0) },
      { "orangered", RGB(255, 69, 0) },
      { "orchid", RGB(218, 112, 214) },
      { "palegoldenrod", RGB(238, 232, 170) },
      { "palegreen", RGB(152, 251, 152) },
      { "paleturquoise", RGB(175, 238, 238) },
      { "palevioletred", RGB(219, 112, 147) },
      { "papayawhip", RGB(255, 239, 213) },
      { "peachpuff", RGB(255, 218, 185) },
      { "peru", RGB(205, 133, 63) },
      { "pink", RGB(255, 192, 203) },
      { "plum", RGB(221, 160, 221) },
      { "powderblue", RGB(176, 224, 230) },
      { "purple", RGB(128, 0, 128) },
      { "red", RGB(255, 0, 0) },
      { "rosybrown", RGB(188, 143, 143) },
      { "royalblue", RGB(65, 105, 225) },
      { "saddlebrown", RGB(139, 69, 19) },
      { "salmon", RGB(250, 128, 114) },
      { "sandybrown", RGB(244, 164, 96) },
      { "seagreen", RGB(46, 139, 87) },
      { "seashell", RGB(255, 245, 238) },
      { "sienna", RGB(160, 82, 45) },
      { "silver", RGB(192, 192, 192) },
      { "skyblue", RGB(135, 206, 235) },
      { "slateblue", RGB(106, 90, 205) },
      { "slategray", RGB(112, 128, 144) },
      { "snow", RGB(255, 250, 250) },
      { "springgreen", RGB(0, 255, 127) },
      { "steelblue", RGB(70, 130, 180) },
      { "tan", RGB(210, 180, 140) },
      { "teal", RGB(0, 128, 128) },
      { "thistle", RGB(216, 191, 216) },
      { "tomato", RGB(255, 99, 71) },
      { "transparent", RGB(255, 255, 255) },
      { "turquoise", RGB(64, 224, 208) },
      { "violet", RGB(238, 130, 238) },
      { "wheat", RGB(245, 222, 179) },
      { "white", RGB(255, 255, 255) },
      { "whitesmoke", RGB(245, 245, 245) },
      { "yellow", RGB(255, 255, 0) },
      { "yellowgreen", RGB(154, 205, 50) },
   };

   static bool GetUltraDMDColor(const string& name, ColorRGBA32& color)
   {
      string key = name;
      std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      // HTML colors, #RRGGBB or #RGB, as also accepted by .Net ColorTranslator.FromHtml used by UltraDMD
      if (!key.empty() && key[0] == '#' && (key.size() == 7 || key.size() == 4)
         && std::all_of(key.begin() + 1, key.end(), [](unsigned char c) { return std::isxdigit(c) != 0; }))
      {
         const unsigned int v = static_cast<unsigned int>(std::stoul(key.substr(1), nullptr, 16));
         if (key.size() == 7)
            color = RGB((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF);
         else
            color = RGB(((v >> 8) & 0xF) * 17, ((v >> 4) & 0xF) * 17, (v & 0xF) * 17);
         return true;
      }
      for (const UltraDMDNamedColor& namedColor : ultraDMDColors)
      {
         if (key == namedColor.name)
         {
            color = namedColor.color;
            return true;
         }
      }
      return false;
   }

#ifdef _WIN32
   static bool ReadUltraDMDRegistryString(HKEY rootKey, const char* valueName, string& value)
   {
      char buffer[256];
      DWORD type = 0;
      DWORD size = sizeof(buffer);
      if ((RegQueryValueExA(rootKey, valueName, nullptr, &type, reinterpret_cast<LPBYTE>(buffer), &size) != ERROR_SUCCESS) || (type != REG_SZ) || (size == 0))
         return false;
      buffer[min(size, static_cast<DWORD>(sizeof(buffer) - 1))] = '\0';
      value = buffer;
      return true;
   }
#endif

}

UltraDMD::UltraDMD(FlexDMD* pFlexDMD)
   : m_pFlexDMD(pFlexDMD)
   , m_pScoreFontText(new FontDef("FlexDMD.Resources.udmd-f4by5.fnt"s, RGB(168, 168, 168), RGB(255, 255, 255)))
   , m_pScoreFontNormal(new FontDef("FlexDMD.Resources.udmd-f5by7.fnt"s, RGB(168, 168, 168), RGB(255, 255, 255)))
   , m_pScoreFontHighlight(new FontDef("FlexDMD.Resources.udmd-f6by12.fnt"s, RGB(255, 255, 255), RGB(255, 255, 255)))
   , m_pTwoLinesFontTop(new FontDef("FlexDMD.Resources.udmd-f5by7.fnt"s, RGB(255, 255, 255), RGB(255, 255, 255)))
   , m_pTwoLinesFontBottom( new FontDef("FlexDMD.Resources.udmd-f6by12.fnt"s, RGB(255, 255, 255), RGB(255, 255, 255)))
{
   m_pFlexDMD->AddRef();
   m_pFlexDMD->SetRenderMode(RenderMode_DMD_RGB);

   m_pQueue = new Sequence(m_pFlexDMD, string());
   m_pQueue->SetFillParent(true);

   m_singleLineFonts.push_back(new FontDef("FlexDMD.Resources.udmd-f14by26.fnt"s, RGB(255, 255, 255), RGB(255, 255, 255)));
   m_singleLineFonts.push_back(new FontDef("FlexDMD.Resources.udmd-f12by24.fnt"s, RGB(255, 255, 255), RGB(255, 255, 255)));
   m_singleLineFonts.push_back(new FontDef("FlexDMD.Resources.udmd-f7by13.fnt"s, RGB(255, 255, 255), RGB(255, 255, 255)));

   m_pScoreBoard = new ScoreBoard(m_pFlexDMD,
      m_pFlexDMD->NewFont(m_pScoreFontText->GetPath(), m_pScoreFontText->GetTint(), m_pScoreFontText->GetBorderTint(), m_pScoreFontText->GetBorderSize()),
      m_pFlexDMD->NewFont(m_pScoreFontNormal->GetPath(), m_pScoreFontNormal->GetTint(), m_pScoreFontNormal->GetBorderTint(), m_pScoreFontNormal->GetBorderSize()),
      m_pFlexDMD->NewFont(m_pScoreFontHighlight->GetPath(), m_pScoreFontHighlight->GetTint(), m_pScoreFontHighlight->GetBorderTint(), m_pScoreFontHighlight->GetBorderSize()));
   m_pScoreBoard->SetVisible(false);

   Group* stage = m_pFlexDMD->GetStage();
   stage->AddActor(m_pScoreBoard);
   stage->AddActor(m_pQueue);
   stage->Release();
}

UltraDMD::~UltraDMD()
{
   m_pFlexDMD->Release();

   delete m_pScoreFontText;
   delete m_pScoreFontNormal;
   delete m_pScoreFontHighlight;

   for (const auto& pFontDef : m_singleLineFonts)
      delete pFontDef;

   delete m_pTwoLinesFontTop;
   delete m_pTwoLinesFontBottom;
}

void UltraDMD::LoadSetup()
{
#ifdef _WIN32
   HKEY key;
   if (RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\UltraDMD", 0, KEY_READ, &key) != ERROR_SUCCESS)
      return;

   string value;
   if (ReadUltraDMDRegistryString(key, "fullcolor", value))
   {
      std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      m_pFlexDMD->SetRenderMode((value == "true" || value == "1") ? RenderMode_DMD_RGB : RenderMode_DMD_GRAY_4);
   }

   if (ReadUltraDMDRegistryString(key, "color", value))
   {
      ColorRGBA32 color;
      if (GetUltraDMDColor(value, color))
         m_pFlexDMD->SetColor(color);
   }

   // Window visibility, size and position keys are deliberately not applied here:
   // the plugin contributes a display source and the host owns where and how it
   // is presented.
   RegCloseKey(key);
#endif
}

void UltraDMD::Init()
{
   if (m_loadSetupOnInit)
      LoadSetup();
   m_pFlexDMD->SetRun(true);
}

/*STDMETHODIMP UltraDMD::SetVisibleVirtualDMD(VARIANT_BOOL bHide, VARIANT_BOOL *pRetVal)
{
   bool wasVisible = m_visible;

   m_visible = (bHide == VARIANT_TRUE);

   *pRetVal = wasVisible ? VARIANT_TRUE : VARIANT_FALSE;

   return S_OK;
}*/

void UltraDMD::Clear()
{
   std::lock_guard renderLock(m_pFlexDMD->GetRenderMutex());
   Flex::SurfaceGraphics* pGraphics = m_pFlexDMD->GetGraphics();
   if (pGraphics) {
      pGraphics->SetColor(RGB(0, 0, 0));
      pGraphics->Clear();
   }
   m_pScoreBoard->SetVisible(false);
   if (m_pQueue->IsFinished())
      m_pQueue->SetVisible(false);
}

Label* UltraDMD::GetFittedLabel(const string& text, float fillBrightness, float outlineBrightness) const
{
   Font* selectedFont = nullptr;
   for (const auto& pFontDef : m_singleLineFonts)
   {
      selectedFont = GetFont(pFontDef->GetPath(), fillBrightness, outlineBrightness);
      if (selectedFont->MeasureFont(text).w <= m_pFlexDMD->GetWidth())
         break;
   }
   if (selectedFont == nullptr)
      return nullptr;
   Label* pLabel = new Label(m_pFlexDMD, selectedFont, text, string());
   pLabel->SetPosition((float)(m_pFlexDMD->GetWidth() - pLabel->GetWidth()) / 2.f, (float)(m_pFlexDMD->GetHeight() - pLabel->GetHeight()) / 2.f);
   return pLabel;
}

Font* UltraDMD::GetFont(const string& path, float brightness, float outlineBrightness) const
{
   brightness = brightness > 1.f ? 1.f : brightness;
   outlineBrightness = outlineBrightness > 1.f ? 1.f : outlineBrightness;
   ColorRGBA32 baseColor = m_pFlexDMD->GetRenderMode() == RenderMode_DMD_RGB ? m_pFlexDMD->GetColor() : RGB(255, 255, 255);

   ColorRGBA32 tint = brightness >= 0.0f ? RGB(
      min(GetRValue(baseColor) * brightness, 255.f),
      min(GetGValue(baseColor) * brightness, 255.f),
      min(GetBValue(baseColor) * brightness, 255.f)) : RGB(0, 0, 0);

   if (outlineBrightness >= 0.0f) {
      ColorRGBA32 borderTint = RGB(
         min(GetRValue(baseColor) * outlineBrightness, 255.f),
         min(GetGValue(baseColor) * outlineBrightness, 255.f),
         min(GetBValue(baseColor) * outlineBrightness, 255.f));

      return m_pFlexDMD->NewFont(path, tint, borderTint, 1);
   }

   return m_pFlexDMD->NewFont(path, tint, RGB(255, 255, 255), 0);
}

void UltraDMD::SetScoreboardBackgroundImage(const string& filename, int selectedBrightness, int unselectedBrightness)
{
   std::lock_guard renderLock(m_pFlexDMD->GetRenderMutex());
   m_pScoreBoard->SetBackground(ResolveImage(filename, false));
   m_pScoreBoard->SetFonts(
      GetFont(m_pScoreFontNormal->GetPath(), (float)unselectedBrightness / 15.0f, -1),
      GetFont(m_pScoreFontHighlight->GetPath(), (float)selectedBrightness / 15.0f, -1),
      GetFont(m_pScoreFontText->GetPath(), (float)unselectedBrightness / 15.0f, -1));
}

Actor* UltraDMD::ResolveImage(const string& filename, bool useFrame)
{
   std::lock_guard renderLock(m_pFlexDMD->GetRenderMutex());
   int key;
   ankerl::unordered_dense::map<int, BaseDef*>::const_iterator k;
   if (try_parse_int(filename, key) && ((k = m_preloads.find(key)) != m_preloads.end())) {
      const VideoDef* const pVideoDef = dynamic_cast<const VideoDef*>(k->second);
      if (pVideoDef) {
         Video* const pActor = Video::Create(m_pFlexDMD, m_pFlexDMD->GetAssetManager(), pVideoDef->GetVideoFilename(), string(), pVideoDef->GetLoop());
         if (pActor) {
            pActor->SetLoop(pVideoDef->GetLoop());
            pActor->SetScaling(pVideoDef->GetScaling());
            pActor->SetAlignment(pVideoDef->GetAlignment());
         }
         return pActor;
      }
      else {
         const ImageSequenceDef* const pImageSequenceDef = dynamic_cast<const ImageSequenceDef*>(k->second);
         if (pImageSequenceDef) {
            ImageSequence* const pVideo = ImageSequence::Create(m_pFlexDMD, m_pFlexDMD->GetAssetManager(), pImageSequenceDef->GetImages(), string(), pImageSequenceDef->GetFPS(), pImageSequenceDef->GetLoop());
            if (pVideo) {
               pVideo->SetFPS(pImageSequenceDef->GetFPS());
               pVideo->SetLoop(pImageSequenceDef->GetLoop());
               pVideo->SetScaling(pImageSequenceDef->GetScaling());
               pVideo->SetAlignment(pImageSequenceDef->GetAlignment());
            }
            return pVideo;
         }
      }
   }
   else {
       string path = filename;
       std::ranges::replace(path.begin(), path.end(), ',', '|');
       if (path.find('|') != string::npos)
          return ImageSequence::Create(m_pFlexDMD, m_pFlexDMD->GetAssetManager(), path, string(), 30, true);
       else {
          AssetSrc* pAssetSrc = m_pFlexDMD->GetAssetManager()->ResolveSrc(path, nullptr);
          if (pAssetSrc == nullptr)
             return nullptr;
          AssetType assetType = pAssetSrc->GetAssetType();
          pAssetSrc->Release();

          if (assetType == AssetType_Image)
             return Image::Create(m_pFlexDMD, m_pFlexDMD->GetAssetManager(), path, string());
          else if (assetType == AssetType_Video || assetType == AssetType_GIF) {
             AnimatedActor* pActor = m_pFlexDMD->NewVideo(string(), path);
             if (pActor != nullptr) {
                switch (m_stretchMode) {
                   case 0:
                      pActor->SetScaling(Scaling_Stretch);
                      pActor->SetAlignment(Alignment_Center);
                      break;
                   case 1:
                      pActor->SetScaling(Scaling_FillX);
                      pActor->SetAlignment(Alignment_Top);
                      break;
                   case 2:
                      pActor->SetScaling(Scaling_FillX);
                      pActor->SetAlignment(Alignment_Center);
                      break;
                   case 3:
                      pActor->SetScaling(Scaling_FillX);
                      pActor->SetAlignment(Alignment_Bottom);
                      break;
                }
                return pActor;
             }
          }
       }
   }

   return useFrame ? new Frame(m_pFlexDMD, string()) : new Actor(m_pFlexDMD, string());
}

int UltraDMD::CreateAnimationFromImages(int fps, bool loop, const string& imageList)
{
   int id = m_nextId;
   string szImagelist = imageList;
   std::ranges::replace(szImagelist.begin(), szImagelist.end(), ',', '|');
   m_preloads[id] = new ImageSequenceDef(szImagelist, fps, loop);
   m_nextId++;
   return id;
}

int UltraDMD::RegisterVideo(int videoStretchMode, bool loop, const string& videoFilename)
{
   VideoDef* const pVideoDef = new VideoDef(videoFilename, loop);

   switch (videoStretchMode) {
      case 0:
         pVideoDef->SetScaling(Scaling_Stretch);
         pVideoDef->SetAlignment(Alignment_Center);
         break;
      case 1:
         pVideoDef->SetScaling(Scaling_FillX);
         pVideoDef->SetAlignment(Alignment_Top);
         break;
      case 2:
         pVideoDef->SetScaling(Scaling_FillX);
         pVideoDef->SetAlignment(Alignment_Center);
         break;
      case 3:
         pVideoDef->SetScaling(Scaling_FillX);
         pVideoDef->SetAlignment(Alignment_Bottom);
         break;
   }

   for (const auto& kv : m_preloads) {
      VideoDef* const pObject = dynamic_cast<VideoDef*>(kv.second);
      if (pObject) {
         if (*pObject == *pVideoDef) {
            return kv.first;
         }
      }
   }

   int id = m_nextId;
   m_preloads[id] = pVideoDef;
   m_nextId++;
   return id;
}

void UltraDMD::DisplayVersionInfo()
{
   std::lock_guard renderLock(m_pFlexDMD->GetRenderMutex());
   m_pScoreBoard->SetVisible(false);
   m_pQueue->SetVisible(false);
}

void UltraDMD::DisplayScoreboard(int cPlayers, int highlightedPlayer, int score1, int score2, int score3, int score4, const string& lowerLeft, const string& lowerRight)
{
   std::lock_guard renderLock(m_pFlexDMD->GetRenderMutex());
   m_pScoreBoard->SetNPlayers(cPlayers);
   m_pScoreBoard->SetHighlightedPlayer(highlightedPlayer);
   m_pScoreBoard->SetScore(score1, score2, score3, score4);
   m_pScoreBoard->GetLowerLeft()->SetText(lowerLeft);
   m_pScoreBoard->GetLowerRight()->SetText(lowerRight);
   if (m_pQueue->IsFinished()) {
      m_pQueue->SetVisible(false);
      m_pScoreBoard->SetVisible(true);
   }
}

void UltraDMD::DisplayScoreboard00(int cPlayers, int highlightedPlayer, int score1, int score2, int score3, int score4, const string& lowerLeft, const string& lowerRight)
{
   DisplayScoreboard(cPlayers, highlightedPlayer, score1, score2, score3, score4, lowerLeft, lowerRight);
}

void UltraDMD::DisplayScene00(const string& background, const string& toptext, int topBrightness, const string& bottomtext, int bottomBrightness, int animateIn, int pauseTime, int animateOut)
{
   DisplayScene00ExWithId(string(), false, background, toptext, topBrightness, -15, bottomtext, bottomBrightness, -15, animateIn, pauseTime, animateOut);
}

void UltraDMD::DisplayScene00Ex(const string& background, const string& toptext, int topBrightness, int topOutlineBrightness, const string& bottomtext, int bottomBrightness, int bottomOutlineBrightness,
   int animateIn, int pauseTime, int animateOut)
{
   DisplayScene00ExWithId(string(), false, background, toptext, topBrightness, topOutlineBrightness, bottomtext, bottomBrightness, bottomOutlineBrightness, animateIn, pauseTime, animateOut);
}

void UltraDMD::DisplayScene00ExWithId(const string& sceneId, bool cancelPrevious, const string& background, const string& toptext, int topBrightness, int topOutlineBrightness, const string& bottomtext,
   int bottomBrightness, int bottomOutlineBrightness, int animateIn, int pauseTime, int animateOut)
{
   std::lock_guard renderLock(m_pFlexDMD->GetRenderMutex());
   if (cancelPrevious && !sceneId.empty()) {
      Scene* const pScene = m_pQueue->GetActiveScene();
      if (pScene != nullptr && pScene->GetName() == sceneId)
         m_pQueue->RemoveScene(sceneId);
   }
   m_pScoreBoard->SetVisible(false);
   m_pQueue->SetVisible(true);

   if (!toptext.empty() && !bottomtext.empty()) {
      Font* const pFontTop = GetFont(m_pTwoLinesFontTop->GetPath(), (float)topBrightness / 15.0f, (float)topOutlineBrightness / 15.0f);
      Font* const pFontBottom = GetFont(m_pTwoLinesFontBottom->GetPath(), (float)bottomBrightness / 15.0f, (float)bottomOutlineBrightness / 15.0f);
      TwoLineScene* pScene = new TwoLineScene(m_pFlexDMD, ResolveImage(background, true), toptext, pFontTop, bottomtext, pFontBottom, (AnimationType)animateIn, (float)pauseTime / 1000.0f, (AnimationType)animateOut, sceneId);
      m_pQueue->Enqueue(pScene);
   }
   else if (!toptext.empty()) {
      Label* const pLabel = GetFittedLabel(toptext, (float)topBrightness / 15.0f, (float)topOutlineBrightness / 15.0f);
      SingleLineScene* pScene = new SingleLineScene(m_pFlexDMD, ResolveImage(background, true), toptext, pLabel->GetFont(), (AnimationType)animateIn, (float)pauseTime / 1000.0f, (AnimationType)animateOut, false, sceneId);
      pLabel->Release();
      m_pQueue->Enqueue(pScene);
   }
   else if (!bottomtext.empty()) {
      Label* const pLabel = GetFittedLabel(bottomtext, (float)bottomBrightness / 15.0f, (float)bottomOutlineBrightness / 15.0f);
      SingleLineScene* pScene = new SingleLineScene(m_pFlexDMD, ResolveImage(background, true), bottomtext, pLabel->GetFont(), (AnimationType)animateIn, (float)pauseTime / 1000.0f, (AnimationType)animateOut, false, sceneId);
      pLabel->Release();
      m_pQueue->Enqueue(pScene);
   }
   else {
      BackgroundScene* const pScene = new BackgroundScene(m_pFlexDMD, ResolveImage(background, true), (AnimationType)animateIn, (float)pauseTime / 1000.0f, (AnimationType)animateOut, sceneId);
      m_pQueue->Enqueue(pScene);
   }
}

void UltraDMD::ModifyScene00(const string& id, const string& toptext, const string& bottomtext)
{
   std::lock_guard renderLock(m_pFlexDMD->GetRenderMutex());
   Scene* const pScene = m_pQueue->GetActiveScene();
   if (pScene != nullptr && !id.empty() && pScene->GetName() == id) {
      TwoLineScene* const pScene2 = dynamic_cast<TwoLineScene*>(pScene);
      if (pScene2 != nullptr)
         pScene2->SetText(toptext, bottomtext);
      SingleLineScene* const pScene1 = dynamic_cast<SingleLineScene*>(pScene);
      if (pScene1 != nullptr)
         pScene1->SetText(toptext);
   }
}

void UltraDMD::ModifyScene00Ex(const string& id, const string& toptext, const string& bottomtext, int pauseTime)
{
   std::lock_guard renderLock(m_pFlexDMD->GetRenderMutex());
   Scene* const pScene = m_pQueue->GetActiveScene();
   if (pScene != nullptr && !id.empty() && pScene->GetName() == id) {
      TwoLineScene* const pScene2 = dynamic_cast<TwoLineScene*>(pScene);
      if (pScene2 != nullptr)
         pScene2->SetText(toptext, bottomtext);
      SingleLineScene* const pScene1 = dynamic_cast<SingleLineScene*>(pScene);
      if (pScene1 != nullptr)
         pScene1->SetText(toptext);
      pScene->SetPause(pScene->GetTime() + (float)pauseTime / 1000.f);
   }
}

void UltraDMD::DisplayScene01(const string& sceneId, const string& background, const string& text, int textBrightness, int textOutlineBrightness, int animateIn, int pauseTime, int animateOut)
{
   std::lock_guard renderLock(m_pFlexDMD->GetRenderMutex());
   Font* const pFont = GetFont(m_singleLineFonts[0]->GetPath(), (float)textBrightness / 15.0f, (float)textOutlineBrightness / 15.0f);
   SingleLineScene* const pScene = new SingleLineScene(m_pFlexDMD, ResolveImage(background, false), text, pFont, (AnimationType)animateIn, (float)pauseTime / 1000.0f, (AnimationType)animateOut, true, sceneId);
   m_pScoreBoard->SetVisible(false);
   m_pQueue->SetVisible(true);
   m_pQueue->Enqueue(pScene);
}

void UltraDMD::DisplayText(const string& text, int textBrightness, int textOutlineBrightness)
{
   std::lock_guard renderLock(m_pFlexDMD->GetRenderMutex());
   m_pScoreBoard->SetVisible(false);
   if (m_pQueue->IsFinished()) {
      m_pQueue->SetVisible(false);
      Label* const pLabel = GetFittedLabel(text, (float)textBrightness / 15.0f, (float)textOutlineBrightness / 15.0f);
      if (Flex::SurfaceGraphics* pGraphics = m_pFlexDMD->GetGraphics())
         pLabel->Draw(pGraphics);
      pLabel->Release();
   }
}

void UltraDMD::ScrollingCredits(const string& background, const string& text, int textBrightness, int animateIn, int pauseTime, int animateOut)
{
   std::lock_guard renderLock(m_pFlexDMD->GetRenderMutex());
   m_pScoreBoard->SetVisible(false);

   vector<string> lines;
   string szText = text;
   std::ranges::replace(szText.begin(), szText.end(), '|', '\n');
   std::stringstream ss(szText);
   string line;
   while (std::getline(ss, line, '\n'))
      lines.push_back(line);

   Font* pFont = GetFont(m_pScoreFontText->GetPath(), (float)textBrightness / 15.0f, -1);
   ScrollingCreditsScene* pScene = new ScrollingCreditsScene(m_pFlexDMD, ResolveImage(background, false), lines, pFont, (AnimationType)animateIn, (float)pauseTime / 1000.0f, (AnimationType)animateOut, ""s);
   m_pQueue->SetVisible(true);
   m_pQueue->Enqueue(pScene);
}

}
