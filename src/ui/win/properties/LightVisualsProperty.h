// license:GPLv3+

#pragma once

#include "PropertyDialog.h"

#include <wxx_commondlg.h> // Add CColorDialog

class LightVisualsProperty final : public BasePropertyDialog
{
public:
    LightVisualsProperty(const vector<IWinUIPart *> *pvsel);
    ~LightVisualsProperty() override { }

    void UpdateVisuals(const int dispid=-1) override;
    void UpdateProperties(const int dispid) override;

    void UpdateLightType(const int mode);

protected:
    BOOL OnInitDialog() override;
    INT_PTR DialogProc(UINT uMsg, WPARAM wParam, LPARAM lParam) override;

private:
    ComboBox    m_typeCombo;
    ComboBox    m_imageCombo;
    ComboBox    m_surfaceCombo;
    ComboBox    m_faderCombo;
    HWND        m_hPassThroughCheck;
    HWND        m_hShowMeshCheck;
    HWND        m_hStaticMeshCheck;
    HWND        m_hRelectOnBalls;
    HWND        m_hRaytracedBallShadows;
    EditBox     m_falloffEdit;
    EditBox     m_falloffPowerEdit;
    EditBox     m_intensityEdit;
    EditBox     m_fadeSpeedUpEdit;
    EditBox     m_fadeSpeedDownEdit;
    EditBox     m_depthBiasEdit;
    EditBox     m_haloHeightEdit;
    EditBox m_lightRadiusEdit;
    EditBox     m_scaleMeshEdit;
    EditBox     m_modulateEdit;
    EditBox     m_transmitEdit;
    EditBox     m_posXEdit;
    EditBox     m_posYEdit;
    EditBox     m_posZEdit;
    CColorDialog m_colorDialog;
    ColorButton m_colorButton1;
    ColorButton m_colorButton2;
};
