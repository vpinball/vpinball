#pragma once

#include "common.h"
#include "FlexDMD.h"
#include "scenes/Sequence.h"
#include "actors/ScoreBoard.h"
#include "actors/Image.h"
#include "resources/ResourceDef.h"
#include "plugins/VPXPlugin.h"

#include <unordered_dense.h>

namespace Flex {

class UltraDMD final
{
public:
   UltraDMD(FlexDMD* pFlexDMD);
   ~UltraDMD();

   PSC_IMPLEMENT_REFCOUNT()

   void LoadSetup();
   void Init();
   // Init applies the UltraDMD registry setup (LoadSetup) only for a replacement of the UltraDMD COM object, not for one created
   // by FlexDMD.NewUltraDMD, whose table already set its FlexDMD render mode and color
   void SetLoadSetupOnInit(bool loadSetup) { m_loadSetupOnInit = loadSetup; }
   void Uninit() { m_pFlexDMD->SetRun(false); }
   static int GetMajorVersion() { return 1; }
   static int GetMinorVersion() { return 9999; }
   static int GetBuildNumber() { return 9999; }
   bool SetVisibleVirtualDMD(bool visible) { /* Unimplemented */ return false; }
   bool SetFlipY(bool flipY) { /* Unimplemented */ return false; }
   bool IsRendering() const
   {
      std::lock_guard renderLock(m_pFlexDMD->GetRenderMutex());
      return !m_pQueue->IsFinished();
   }
   void CancelRendering()
   {
      std::lock_guard renderLock(m_pFlexDMD->GetRenderMutex());
      m_pQueue->RemoveAllScenes();
   }
   void CancelRenderingWithId(const string& sceneId)
   {
      std::lock_guard renderLock(m_pFlexDMD->GetRenderMutex());
      m_pQueue->RemoveScene(sceneId);
   }
   void Clear();
   void SetProjectFolder(const string& basePath) { m_pFlexDMD->SetProjectFolder(basePath); }
   void SetVideoStretchMode(int mode) { m_stretchMode = mode; }
   void SetScoreboardBackgroundImage(const string& filename, int selectedBrightness, int unselectedBrightness);
   int CreateAnimationFromImages(int fps, bool loop, const string& imageList);
   int RegisterVideo(int videoStretchMode, bool loop, const string& videoFilename);
   int RegisterFont(const string& file) { /* Unimplemented */ return 0; }
   void UnregisterFont(int registeredFont) { /* Unimplemented */ }
   void DisplayVersionInfo();
   void DisplayScoreboard(int cPlayers, int highlightedPlayer, int score1, int score2, int score3, int score4, const string& lowerLeft, const string& lowerRight);
   void DisplayScoreboard00(int cPlayers, int highlightedPlayer, int score1, int score2, int score3, int score4, const string& lowerLeft, const string& lowerRight);
   void DisplayScene00(const string& background, const string& toptext, int topBrightness, const string& bottomtext, int bottomBrightness, int animateIn, int pauseTime, int animateOut);
   void DisplayScene00Ex(const string& background, const string& toptext, int topBrightness, int topOutlineBrightness, const string& bottomtext, int bottomBrightness, int bottomOutlineBrightness, int animateIn, int pauseTime, int animateOut);
   void DisplayScene00ExWithId(const string& sceneId, bool cancelPrevious, const string& background, const string& toptext, int topBrightness, int topOutlineBrightness, const string& bottomtext, int bottomBrightness, int bottomOutlineBrightness, int animateIn, int pauseTime, int animateOut);
   void ModifyScene00(const string& id, const string& toptext, const string& bottomtext);
   void ModifyScene00Ex(const string& id, const string& toptext, const string& bottomtext, int pauseTime);
   void DisplayScene01(const string& sceneId, const string& background, const string& text, int textBrightness, int textOutlineBrightness, int animateIn, int pauseTime, int animateOut);
   void DisplayText(const string& text, int textBrightness, int textOutlineBrightness);
   void ScrollingCredits(const string& background, const string& text, int textBrightness, int animateIn, int pauseTime, int animateOut);

private:
   Actor* ResolveImage(const string& filename, bool useFrame);
   Font* GetFont(const string& path, float brightness, float outlineBrightness) const;
   Label* GetFittedLabel(const string& text, float fillBrightness, float outlineBrightness) const;

   FlexDMD* m_pFlexDMD;
   Sequence* m_pQueue;
   ScoreBoard* m_pScoreBoard;
   FontDef* m_pScoreFontText;
   FontDef* m_pScoreFontNormal;
   FontDef* m_pScoreFontHighlight;
   FontDef* m_pTwoLinesFontTop;
   FontDef* m_pTwoLinesFontBottom;
   vector<FontDef*> m_singleLineFonts;
   //bool m_visible = true;
   int m_stretchMode = 0;
   bool m_loadSetupOnInit = false;
   int m_nextId = 1;
   ankerl::unordered_dense::map<int, BaseDef*> m_preloads;
};

}
