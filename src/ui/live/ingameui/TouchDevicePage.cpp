// license:GPLv3+

#include "core/stdafx.h"
#include "TouchDevicePage.h"

#include "core/player.h"
#include "ui/live/LiveUI.h"

namespace VPX::InGameUI
{

TouchDevicePage::TouchDevicePage()
   : InGameUIPage("Touch"s, ""s, SaveMode::Global)
{
}

void TouchDevicePage::BuildPage()
{
   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propPlayer_TouchLayout, //
      [this]() { return static_cast<int>(m_player->m_pininput.GetTouchLayout()); }, //
      [this](int, int layout) { m_player->m_pininput.SetTouchLayout(static_cast<TouchLayout>(layout)); }));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propPlayer_TouchOverlay, //
      [this]() { return m_player->m_liveUI->IsTouchOverlayEnabled(); }, //
      [this](bool showTouchOverlay) { m_player->m_liveUI->ShowTouchOverlay(showTouchOverlay); }));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propPlayer_TouchOverlayStyle, //
      [this]() { return static_cast<int>(m_player->m_liveUI->GetTouchOverlayStyle()); }, //
      [this](int, int style) { m_player->m_liveUI->SetTouchOverlayStyle(static_cast<TouchOverlayStyle>(style)); }));

   AddItem(std::make_unique<InGameUIItem>( //
      Settings::m_propPlayer_TouchOverlayBrightness, "%3d %%"s, //
      [this]() { return m_player->m_liveUI->GetTouchOverlayBrightness(); }, //
      [this](int, int brightness) { m_player->m_liveUI->SetTouchOverlayBrightness(brightness); }));
}

}
