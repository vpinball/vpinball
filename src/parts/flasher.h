// license:GPLv3+

#pragma once

#include "core/resourceid.h"
#include "math/dragpoint.h"
#include "parts/pintable.h"
#include "physics/hitable.h"
#include "plugins/ResURIResolver.h"
#include "renderer/Renderable.h"
#include "utils/eventproxy.h"


class MeshBuffer;

class FlasherData final
{
public:
   COLORREF m_color;
   float m_depthBias = 0.f; // for determining depth sorting

   enum RenderMode
   {
      FLASHER,    // Custom blended images
      DMD,        // Dot matrix display (Plasma, LED, ...)
      DISPLAY,    // Screen (CRT, LCD, ...)
      ALPHASEG,   // Alphanumeric segment display (VFD, Plasma, LED, ...)
      EXT_RENDER  // Render of one of the ancillary windows (backglass, topper, scoreview)
   };
   RenderMode m_renderMode = RenderMode::FLASHER;

   // For DMD, Alphanum, Display and external rendering mode
   int m_renderStyle = 0;                 // application defined style profile reference for displays, window for external render
   string m_imageSrcLink;                 // image source (default is script)

   // DMD, Alphanum and Display have a glass above the display
   // string m_szImageA;                  // glass image is store as image A
   float m_glassRoughness = 0.f;
   COLORREF m_glassAmbient = 0x000000;
   float m_glassPadTop = 0.f;
   float m_glassPadBottom = 0.f;
   float m_glassPadLeft = 0.f;
   float m_glassPadRight = 0.f;

   // 'Flasher' rendering mode
   int m_filterAmount;
   Filters m_filter;
   RampImageAlignment m_imagealignment;
   string m_szImageA;
   string m_szImageB;
   bool m_displayTexture;
   bool m_isVisible = true;

   // How the flasher is blended over the scene. Honored by the Flasher, DMD and Display render modes only: Alpha Segment
   // always uses max blending and external rendering is opaque (see Render and CanAbsorbBlend).
   // The 2 additive modes add the very same light and only differ in what they then do to the background, the
   // 'modulate vs add' factor steering how much in both cases (its sign is what selects between them in the shaders)
   enum AddBlendMode
   {
      AB_NONE = 0,  // Plain alpha blending
      AB_ADD = 1,   // Additive, also amplifying the background, the more so the brighter the flasher is
      AB_ABSORB = 2 // Additive, absorbing the background instead, like a reflection on glass does (fake Fresnel)
   };
   int m_addBlend; // AddBlendMode

   int m_alpha;
   float m_intensity_scale;
   float m_modulate_vs_add;
   string m_szLightmap;
   string m_stateSrcLink; // Optional controller state source (resuri, see ResURIResolver) modulating opacity, overriding the lightmap

   float m_height;
   float m_rotX, m_rotY, m_rotZ;
};

class Flasher :
   public CComObjectRootEx<CComSingleThreadModel>,
   public CComCoClass<Flasher, &CLSID_Flasher>,
   public IDispatchImpl<IFlasher, &IID_IFlasher, &LIBID_VPinballLib>,
   public EventProxy<Flasher, &DIID_IFlasherEvents>,
   public IConnectionPointContainerImpl<Flasher>,
   public IProvideClassInfo2Impl<&CLSID_Flasher, &DIID_IFlasherEvents, &LIBID_VPinballLib>,
   public IEditable,
   public IHitable, // only used for UI picking
   public IRenderable,
   public IScriptable,
   public IFireEvents,
   public IPerPropertyBrowsing // Ability to fill in dropdown in property browser
{
public:
#ifdef VPX_MANUAL_SCRIPT_DISPATCH
   STDMETHOD(GetIDsOfNames)(REFIID /*riid*/, LPOLESTR* rgszNames, UINT cNames, LCID lcid,DISPID* rgDispId);
   STDMETHOD(Invoke)(DISPID dispIdMember, REFIID /*riid*/, LCID lcid, WORD wFlags, DISPPARAMS* pDispParams, VARIANT* pVarResult, EXCEPINFO* pExcepInfo, UINT* puArgErr);
   STDMETHOD(GetDocumentation)(MEMBERID index, BSTR *pBstrName, BSTR *pBstrDocString, DWORD *pdwHelpContext, BSTR *pBstrHelpFile);
   HRESULT FireDispID(const DISPID dispid, DISPPARAMS * const pdispparams) final;
#endif
   Flasher()
      : m_curve(this, 2)
   {
   }
   virtual ~Flasher();

   STANDARD_EDITABLE_DECLARES(Flasher, eItemFlasher, FLASHER)

   BEGIN_COM_MAP(Flasher)
      COM_INTERFACE_ENTRY(IFlasher)
      COM_INTERFACE_ENTRY(IDispatch)
      COM_INTERFACE_ENTRY_IMPL(IConnectionPointContainer)
      COM_INTERFACE_ENTRY(IPerPropertyBrowsing)
      COM_INTERFACE_ENTRY(IProvideClassInfo)
      COM_INTERFACE_ENTRY(IProvideClassInfo2)
   END_COM_MAP()

   DECLARE_REGISTRY_RESOURCEID(IDR_Flasher)

   DECLARE_PROTECT_FINAL_CONSTRUCT()

   BEGIN_CONNECTION_POINT_MAP(Flasher)
      CONNECTION_POINT_ENTRY(DIID_IFlasherEvents)
   END_CONNECTION_POINT_MAP()


   // ISupportsErrorInfo
   STDMETHOD(InterfaceSupportsErrorInfo)(REFIID riid);

   void ClearForOverwrite() final;

   void FlipY(const Vertex2D& pvCenter) final;
   void FlipX(const Vertex2D& pvCenter) final;
   void Rotate(const float ang, const Vertex2D &pvCenter, const bool useElementCenter) final;
   void Scale(const float scalex, const float scaley, const Vertex2D &pvCenter, const bool useElementCenter) final;
   void Translate(const Vertex2D &offset) final;

   Vertex2D GetCenter() const final { return m_curve.GetCenter(); }

   bool IsShownInEditor() const final { return m_d.m_displayTexture; }

   void AddPoint(const Vertex2D &v, const bool smooth);

protected:
   Renderer *m_renderer = nullptr;

public:
   void UpdatePoint(int index, float x, float y);

   float GetDepth(const Vertex3Ds& viewDir) const final
   {
      const Vertex2D center = GetCenter();
      return m_d.m_depthBias + viewDir.x * center.x + viewDir.y * center.y + viewDir.z * m_d.m_height;
   }

   void WriteRegDefaults() final;

   int GetAlpha() const
   {
      return m_d.m_alpha;
   }
   void SetAlpha(const int value)
   {
      m_d.m_alpha = max(value,0);
   }
   int GetFilterAmount() const
   {
      return m_d.m_filterAmount;
   }
   void SetFilterAmount(const int value)
   {
      m_d.m_filterAmount = max(value,0);
   }

   void setInPlayState(const bool newVal);

   FlasherData m_d;

   // The flasher outline curve (drag points defining the flasher shape)
   DragPointCurve m_curve;

   bool m_lockedByLS = false;
   bool m_inPlayState = false;

   std::shared_ptr<BaseTexture> m_dmdFrame = nullptr; // DMD defined through script API
   std::atomic_uint m_dmdFrameId = 0;

public:
   void InitShape(const float x, const float y);

   // Lifts the unlit dots of a 4 shade PinMAME DMD frame like VPinMAME (for the legacy DMD renderer), see flasher.cpp
   static void AddLegacyUnlitDots(const PinballPlugin::ResURIResolver::DisplayState& display, BaseTexture* const frame);

private:
   void UploadRenderFrame(const PinballPlugin::ResURIResolver::DisplayState& display, const bool legacyUnlitDots);

   unsigned int m_numVertices = 0;
   int m_numPolys = 0;
   vector<Vertex3D_NoTex2> m_vertices;
   vector<Vertex3D_NoTex2> m_transformedVertices;

   bool m_dynamicVertexBufferRegenerate = true;
   std::shared_ptr<MeshBuffer> m_meshBuffer;
   std::shared_ptr<MeshBuffer> m_meshEdgeBuffer;

   void ResetVideoCap();
   bool m_isVideoCap = false;
   int m_videoCapWidth = 0;
   int m_videoCapHeight = 0;
   RECT m_videoSourceRect {};
   HWND m_videoCapHwnd = nullptr;
   std::shared_ptr<BaseTexture> m_videoCapTex = nullptr;

   int2 m_dmdSize = int2(0,0); // dmd size is actually commited when pixels are commited

   std::shared_ptr<BaseTexture> m_renderFrame = nullptr;

   // Identity of the frame last uploaded to m_renderFrame, avoid a full copy plus a GPU re-upload per flasher per frame
   DisplaySrcId m_uploadedSrc {};
   unsigned int m_uploadedFrameId = 0;
   bool m_uploadedLegacyUnlitDots = false; // If m_renderFrame was uploaded with AddLegacyUnlitDots
   bool m_hasUploadedFrame = false;

   Light *m_lightmap = nullptr;

   // IFlasher
public:
   STDMETHOD(get_ImageA)(/*[out, retval]*/ BSTR *pVal);
   STDMETHOD(put_ImageA)(/*[in]*/ BSTR newVal);
   STDMETHOD(get_ImageB)(/*[out, retval]*/ BSTR *pVal);
   STDMETHOD(put_ImageB)(/*[in]*/ BSTR newVal);
   STDMETHOD(get_Color)(/*[out, retval]*/ OLE_COLOR *pVal);
   STDMETHOD(put_Color)(/*[in]*/ OLE_COLOR newVal);
   STDMETHOD(get_Height)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Height)(/*[in]*/ float newVal);
   STDMETHOD(get_X)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_X)(/*[in]*/ float newVal);
   STDMETHOD(get_Y)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Y)(/*[in]*/ float newVal);
   STDMETHOD(get_RotX)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_RotX)(/*[in]*/ float newVal);
   STDMETHOD(get_RotY)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_RotY)(/*[in]*/ float newVal);
   STDMETHOD(get_RotZ)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_RotZ)(/*[in]*/ float newVal);
   STDMETHOD(get_Opacity)(/*[out, retval]*/ LONG *pVal);
   STDMETHOD(put_Opacity)(/*[in]*/ LONG newVal);
   STDMETHOD(get_IntensityScale)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_IntensityScale)(/*[in]*/ float newVal);
   STDMETHOD(get_ModulateVsAdd)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_ModulateVsAdd)(/*[in]*/ float newVal);
   STDMETHOD(get_Visible)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_Visible)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(get_DisplayTexture)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_DisplayTexture)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(get_AddBlend)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_AddBlend)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(get_AddBlendMode)(/*[out, retval]*/ int *pVal);
   STDMETHOD(put_AddBlendMode)(/*[in]*/ int newVal);
   bool CanAbsorbBlend() const; // Whether the current render mode & style honor AB_ABSORB, so that the editors only offer it there

   STDMETHOD(get_DMD)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_DMD)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(put_DMDWidth)(/*[in]*/ int pVal);
   STDMETHOD(put_DMDHeight)(/*[in]*/ int pVal);
   STDMETHOD(put_DMDPixels)(/*[in]*/ VARIANT pVal);
   STDMETHOD(put_DMDColoredPixels)(/*[in]*/ VARIANT pVal);

   // Deprecated: external window capture is superseded by plugins and may be removed in a future version
   STDMETHOD(put_VideoCapWidth)(/*[in]*/ LONG cWidth);
   STDMETHOD(put_VideoCapHeight)(/*[in]*/ LONG cHeight);
   STDMETHOD(put_VideoCapUpdate)(/*[in]*/ BSTR cWinTitle);

   STDMETHOD(get_DepthBias)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_DepthBias)(/*[in]*/ float newVal);
   STDMETHOD(get_ImageAlignment)(/*[out, retval]*/ RampImageAlignment *pVal);
   STDMETHOD(put_ImageAlignment)(/*[in]*/ RampImageAlignment newVal);
   STDMETHOD(get_Filter)(/*[out, retval]*/ BSTR *pVal);
   STDMETHOD(put_Filter)(/*[in]*/ BSTR newVal);
   STDMETHOD(get_Amount)(/*[out, retval]*/ LONG *pVal);
   STDMETHOD(put_Amount)(/*[in]*/ LONG newVal);
};
