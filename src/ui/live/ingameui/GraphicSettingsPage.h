// license:GPLv3+

#pragma once

#include "InGameUIPage.h"

namespace VPX::InGameUI
{

class GraphicSettingsPage final : public InGameUIPage
{
public:
   GraphicSettingsPage();

private:
   void Open(bool isBackwardAnimation) override;
   void Close(bool isBackwardAnimation) override;
   void BuildPage() override;
   void OnStaticRenderDirty();

   unsigned int m_notificationId = 0;
   bool m_staticPrepassDisabled = false;
   float m_pendingAAFactor = 0.f;
   int m_pendingMSAASamples = 0;
   int m_pendingAutoFitMode = 0;
   float m_pendingAutoFitPos = 0.05f;
   int m_pendingRenderingMode = -1;
};

}
