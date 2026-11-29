// license:GPLv3+

#pragma once

#include "InGameUIPage.h"

namespace VPX::InGameUI
{

// The frontend's table navigation settings: which tables the wheel displays (filter) and
// in which order (sort). Applied live while the page is open, persisted in the Frontend
// settings section.
class FrontendNavigationPage final : public InGameUIPage
{
public:
   FrontendNavigationPage();

private:
   void BuildPage() override;
};

}
