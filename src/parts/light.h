// license:GPLv3+

// Definition of the Light class

#pragma once

#include "core/resourceid.h"
#include "math/dragpoint.h"
#include "parts/pintable.h"
#include "physics/hitable.h"
#include "renderer/Renderable.h"
#include "renderer/RenderDevice.h"
#include "utils/eventproxy.h"

class MeshBuffer;

enum ShadowMode : int // has to be int for loading
{
   NONE,
   RAYTRACED_BALL_SHADOWS
};

enum Fader : int
{
   FADER_NONE,
   FADER_LINEAR,
   FADER_INCANDESCENT
};

class LightData final : public BaseProperty
{
public:
   Vertex2D m_vCenter;    // xy table pos
   float m_height = 0.0f; // z pos above surface
   string m_szSurface;

   float m_falloff;
   float m_falloff_power;
   float m_intensity;
   float m_intensity_scale; // FIXME this is a transient state (not persisted, and as such, should not be part of the data block)
   float m_fadeSpeedUp;
   float m_fadeSpeedDown;

   float m_state; // 0..1 is modulated from off to on, 2 is blinking
   string m_rgblinkpattern;
   int m_blinkinterval;
   string m_stateSrcLink; // Optional controller state source (resuri, see ResURIResolver) driving the light state when resolved
   COLORREF m_color;
   COLORREF m_color2; // color full
   Shape m_shape;

   float m_depthBias; // for determining depth sorting

   bool m_showReflectionOnBall;

   bool m_imageMode; // For default render mode: true = pass through/no lighting, false = use surface material

   bool m_BulbLight; // Bulb halo render mode
   float m_bulbHaloHeight; // height of the halo (may be different from light z pos, for example a GI light rendered at playfield level)
   float m_transmissionScale;
   float m_modulate_vs_add;

   bool m_showBulbMesh;
   bool m_staticBulbMesh;
   float m_meshRadius;

   float m_lightRadius; // Radius of the light emitting surface in VP units, used for shadow penumbra and ball reflections

   ShadowMode m_shadows = ShadowMode::NONE;
   Fader m_fader = Fader::FADER_LINEAR;
};

class Light :
   public IDispatchImpl<ILight, &IID_ILight, &LIBID_VPinballLib>,
   //public ISupportErrorInfo,
   public CComObjectRoot,
   public CComCoClass<Light, &CLSID_Light>,
   public EventProxy<Light, &DIID_ILightEvents>,
   public IConnectionPointContainerImpl<Light>,
   public IProvideClassInfo2Impl<&CLSID_Light, &DIID_ILightEvents, &LIBID_VPinballLib>,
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
   Light()
      : m_curve(this, 3)
   {
      m_d.m_depthBias = 0.0f;
      m_d.m_shape = ShapeCustom;
      m_d.m_visible = true;
   }
   virtual ~Light();

   BEGIN_COM_MAP(Light)
      COM_INTERFACE_ENTRY(IDispatch)
      COM_INTERFACE_ENTRY(ILight)
      //COM_INTERFACE_ENTRY(ISupportErrorInfo)
      COM_INTERFACE_ENTRY_IMPL(IConnectionPointContainer)
      COM_INTERFACE_ENTRY(IPerPropertyBrowsing)
      COM_INTERFACE_ENTRY(IProvideClassInfo)
      COM_INTERFACE_ENTRY(IProvideClassInfo2)
   END_COM_MAP()
   //DECLARE_NOT_AGGREGATABLE(Light)
   // Remove the comment from the line above if you don't want your object to
   // support aggregation.

   BEGIN_CONNECTION_POINT_MAP(Light)
      CONNECTION_POINT_ENTRY(DIID_ILightEvents)
   END_CONNECTION_POINT_MAP()

   STANDARD_EDITABLE_DECLARES(Light, eItemLight, LIGHT)

   DECLARE_REGISTRY_RESOURCEID(IDR_LIGHT)
   // ISupportsErrorInfo
   STDMETHOD(InterfaceSupportsErrorInfo)(REFIID riid);

   void ClearForOverwrite() final;

   void FlipY(const Vertex2D& pvCenter) final;
   void FlipX(const Vertex2D& pvCenter) final;
   void Rotate(const float ang, const Vertex2D& pvCenter, const bool useElementCenter) final;
   void Scale(const float scalex, const float scaley, const Vertex2D& pvCenter, const bool useElementCenter) final;
   void Translate(const Vertex2D &offset) final;

   // DragPoints
   Vertex2D GetCenter() const final { return m_d.m_vCenter; }
   float GetCurrentHeight() const { return m_desktopBackdrop ? 0.0f : m_initSurfaceHeight + m_d.m_height; }
   // For the shaders: a point light (0) would give equal smoothstep edges in the ball shadows
   float GetLightRadius() const { return max(m_d.m_lightRadius, 0.01f); }
   // Default of new lights and of tables predating the authored light radius
   // TODO expose the light radius to scripts (LightRadius COM property)
   static float GetDefaultLightRadius(const bool bulb, const float meshRadius) { return bulb ? 0.45f * meshRadius : 10.f; }
   // The light radius follows the bulb settings while it is their default (not authored)
   void SetBulb(const bool bulb, const float meshRadius);

protected:
   Renderer *m_renderer = nullptr;

public:
   float GetDepth(const Vertex3Ds& viewDir) const final;

   void WriteRegDefaults() final;

   void AddPoint(const Vertex2D &v, const bool smooth);

   void InitShape();
   void setInPlayState(const float newVal);
   void InitRuntimeState(); // Initializes runtime light fields without requiring RenderSetup (HeadlessSim)

   // Light definition
   LightData m_d;

   // Custom shape outline (defines the light shape when m_d.m_shape == ShapeCustom)
   DragPointCurve m_curve;

   // Live data
   float m_inPlayState = 0.f; // 0..1 is modulated from off to on, 2 is blinking
   float m_currentIntensity = 0.f;
   double m_currentFilamentTemperature = 293.0;
   float m_surfaceHeight = 0.f;
   bool  m_lockedByLS = false;

private:
   Material *m_surfaceMaterial;
   Texture  *m_surfaceTexture;

   std::shared_ptr<MeshBuffer> m_lightmapMeshBuffer;
   std::shared_ptr<MeshBuffer> m_lightmapMeshEdgeBuffer;
   std::shared_ptr<MeshBuffer> m_bulbSocketMeshBuffer;
   std::shared_ptr<MeshBuffer> m_bulbLightMeshBuffer;

   vector<RenderVertex> m_vvertex;

   float m_initSurfaceHeight = 0.0f;
   float m_maxDist = 0.0f;
   bool  m_lightmapMeshBufferDirty = false;
   void UpdateMeshBuffer();

   Vertex3Ds m_boundingSphereCenter;
   //float m_boundingSphereRadius = -1.f;
   void UpdateBounds();

public:
   STDMETHOD(get_Surface)(/*[out, retval]*/ BSTR *pVal);
   STDMETHOD(put_Surface)(/*[in]*/ BSTR newVal);
   STDMETHOD(get_Intensity)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Intensity)(/*[in]*/ float newVal);
   STDMETHOD(get_TransmissionScale)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_TransmissionScale)(/*[in]*/ float newVal);
   STDMETHOD(get_IntensityScale)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_IntensityScale)(/*[in]*/ float newVal);
   STDMETHOD(get_BlinkInterval)(/*[out, retval]*/ LONG *pVal);
   STDMETHOD(put_BlinkInterval)(/*[in]*/ LONG newVal);
   STDMETHOD(get_BlinkPattern)(/*[out, retval]*/ BSTR *pVal);
   STDMETHOD(put_BlinkPattern)(/*[in]*/ BSTR newVal);
   STDMETHOD(get_Y)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Y)(/*[in]*/ float newVal);
   STDMETHOD(get_X)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_X)(/*[in]*/ float newVal);
   STDMETHOD(get_Color)(/*[out, retval]*/ OLE_COLOR *pVal);
   STDMETHOD(put_Color)(/*[in]*/ OLE_COLOR newVal);
   STDMETHOD(get_ColorFull)(/*[out, retval]*/ OLE_COLOR *pVal);
   STDMETHOD(put_ColorFull)(/*[in]*/ OLE_COLOR newVal);
   STDMETHOD(get_State)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_State)(/*[in]*/ float newVal);
   STDMETHOD(get_Falloff)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Falloff)(/*[in]*/ float newVal);
   STDMETHOD(get_FalloffPower)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_FalloffPower)(/*[in]*/ float newVal);
   STDMETHOD(get_Image)(/*[out, retval]*/ BSTR *pVal);
   STDMETHOD(put_Image)(/*[in]*/ BSTR newVal);
   STDMETHOD(get_ImageMode)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_ImageMode)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(get_DepthBias)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_DepthBias)(/*[in]*/ float newVal);
   STDMETHOD(get_FadeSpeedUp)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_FadeSpeedUp)(/*[in]*/ float newVal);
   STDMETHOD(get_FadeSpeedDown)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_FadeSpeedDown)(/*[in]*/ float newVal);
   STDMETHOD(get_Bulb)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_Bulb)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(get_ShowBulbMesh)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_ShowBulbMesh)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(get_StaticBulbMesh)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_StaticBulbMesh)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(get_ScaleBulbMesh)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_ScaleBulbMesh)(/*[in]*/ float newVal);
   STDMETHOD(get_BulbModulateVsAdd)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_BulbModulateVsAdd)(/*[in]*/ float newVal);
   STDMETHOD(get_BulbHaloHeight)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_BulbHaloHeight)(/*[in]*/ float newVal);
   STDMETHOD(get_ShowReflectionOnBall)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_ShowReflectionOnBall)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(get_Shadows)(/*[out, retval]*/ LONG *pVal);
   STDMETHOD(put_Shadows)(/*[in]*/ LONG newVal);
   STDMETHOD(get_Fader)(/*[out, retval]*/ LONG *pVal);
   STDMETHOD(put_Fader)(/*[in]*/ LONG newVal);
   STDMETHOD(get_Visible)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_Visible)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(Duration)(/*[in]*/float startState, /*[in]*/LONG newVal, /*[in]*/float endState);
   STDMETHOD(get_FilamentTemperature)(/*[out, retval]*/ float *pVal);
   STDMETHOD(GetInPlayState)(/*[out, retval]*/ float* pVal);
   STDMETHOD(GetInPlayStateBool)(/*[out, retval]*/ VARIANT_BOOL* pVal);
   STDMETHOD(GetInPlayIntensity)(/*[out, retval]*/ float *pVal);


   // was: class IBlink
private:
   int m_duration = 0;
   float m_finalLightState = 0.f; // 0..1=Off..On, 2=Blinking

   uint32_t m_timenextblink = 0;
   uint32_t m_timerDurationEndTime = 0;
   uint32_t m_iblinkframe = 0;

   void UpdateBlinker(const uint32_t time_msec)
   {
      if (m_timenextblink <= time_msec)
      {
         m_iblinkframe++;
         if (m_iblinkframe >= (uint32_t)m_d.m_rgblinkpattern.length() || m_d.m_rgblinkpattern[m_iblinkframe] == '\0')
            m_iblinkframe = 0;

         m_timenextblink += m_d.m_blinkinterval;
      }
   }

   void RestartBlinker(const uint32_t cur_time_msec)
   {
      m_iblinkframe = 0;
      m_timenextblink = cur_time_msec + m_d.m_blinkinterval;
      m_timerDurationEndTime = cur_time_msec + m_duration;
   }
};
