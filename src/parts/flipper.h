// license:GPLv3+

#pragma once

#include "core/resourceid.h"
#include "parts/pintable.h"
#include "physics/hitable.h"
#include "physics/hitflipper.h"
#include "renderer/Renderable.h"
#include "utils/eventproxy.h"


class MeshBuffer;

class FlipperData final : public BaseProperty
{
public:
   float m_BaseRadius;
   float m_EndRadius;
   float m_FlipperRadiusMin; // the flipper length reduction at maximum difficulty
   float m_FlipperRadiusMax;
   float m_FlipperRadius;
   float m_StartAngle;
   float m_EndAngle;
   float m_height;
   Vertex2D m_Center;

   string m_szSurface;
   COLORREF m_color;

   COLORREF m_rubbercolor;
   string m_szRubberMaterial;
   float m_rubberthickness;
   float m_rubberheight;
   float m_rubberwidth;

   float m_mass;
   float m_strength;
   float m_elasticityFalloff;
   float m_return;
   float m_rampUp;
   float m_torqueDamping;
   float m_torqueDampingAngle;

   //float m_angleEOS; // angle at which EOS switch opens, as measured from EOS parked position //!! reenable?

   float m_OverrideMass;
   float m_OverrideStrength;
   float m_OverrideElasticity;
   float m_OverrideElasticityFalloff;
   float m_OverrideFriction;
   float m_OverrideReturnStrength;
   float m_OverrideCoilRampUp;
   float m_OverrideTorqueDamping;
   float m_OverrideTorqueDampingAngle;
   float m_OverrideScatterAngle;
   int m_OverridePhysics;

   bool  m_enabled;
};

class Flipper :
   public CComObjectRootEx<CComSingleThreadModel>,
   public CComCoClass<Flipper, &CLSID_Flipper>,
   public IDispatchImpl<IFlipper, &IID_IFlipper, &LIBID_VPinballLib>,
   public IConnectionPointContainerImpl<Flipper>,
   public IProvideClassInfo2Impl<&CLSID_Flipper, &DIID_IFlipperEvents, &LIBID_VPinballLib>,
   public EventProxy<Flipper, &DIID_IFlipperEvents>,
   public IEditable,
   public IHitable,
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
   Flipper() { }
   virtual ~Flipper();

   STANDARD_EDITABLE_DECLARES(Flipper, eItemFlipper, FLIPPER)

   BEGIN_COM_MAP(Flipper)
      COM_INTERFACE_ENTRY(IFlipper)
      COM_INTERFACE_ENTRY(IDispatch)
      COM_INTERFACE_ENTRY_IMPL(IConnectionPointContainer)
      COM_INTERFACE_ENTRY(IPerPropertyBrowsing)
      COM_INTERFACE_ENTRY(IProvideClassInfo)
      COM_INTERFACE_ENTRY(IProvideClassInfo2)
   END_COM_MAP()

   BEGIN_CONNECTION_POINT_MAP(Flipper)
      CONNECTION_POINT_ENTRY(DIID_IFlipperEvents)
   END_CONNECTION_POINT_MAP()

   void Translate(const Vertex2D &offset) final;
   // Multi-object manipulation
   Vertex2D GetCenter() const final;
   void SetDefaultPhysics(const bool fromMouseClick) final;
   void ExportMesh(ObjLoader &loader) final;

   void WriteRegDefaults() final;

   //DECLARE_NOT_AGGREGATABLE(Flipper)
   // Remove the comment from the line above if you don't want your object to
   // support aggregation.

   DECLARE_REGISTRY_RESOURCEID(IDR_FLIPPER)
   // ISupportsErrorInfo
   STDMETHOD(InterfaceSupportsErrorInfo)(REFIID riid);

   float GetElasticityFalloff() const
   {
       return m_phitflipper ? m_phitflipper->m_elasticityFalloff : m_d.m_elasticityFalloff;
   }
   void SetElasticityFalloff(const float newVal)
   {
       if (m_phitflipper)
       {
           if (!(m_d.m_OverridePhysics || (m_ptable->m_overridePhysicsFlipper && m_ptable->m_overridePhysics)))
               m_phitflipper->m_elasticityFalloff = newVal;
       }
       else
       {
           m_d.m_elasticityFalloff = newVal;
       }
   }

   float GetRampUp() const
   {
       return (m_d.m_OverridePhysics || (m_ptable->m_overridePhysicsFlipper && m_ptable->m_overridePhysics)) ? m_d.m_OverrideCoilRampUp : m_d.m_rampUp;
   }
   void SetRampUp(const float value)
   {
      // Discard if return value is overriden
      if (m_phitflipper && (m_d.m_OverridePhysics || (m_ptable->m_overridePhysicsFlipper && m_ptable->m_overridePhysics)))
         return;
      m_d.m_rampUp = value;
   }

   float GetReturn() const { return m_d.m_return; }
   void SetReturn(const float value)
   {
      // Discard if return value is overriden
      if (m_phitflipper && (m_d.m_OverridePhysics || (m_ptable->m_overridePhysicsFlipper && m_ptable->m_overridePhysics)))
         return;
      m_d.m_return = saturate(value);
   }

   float GetFlipperRadiusMin() const { return m_d.m_FlipperRadiusMin; }
   void SetFlipperRadiusMin(const float value)
   {
       m_d.m_FlipperRadiusMin = max(value,0.0f);
   }

   uint64_t GetLastRotateTime() const { return m_lastRotateTime; }
   float GetCurrentAngle() const { return m_phitflipper ? m_phitflipper->m_flipperMover.m_angleCur : 0.f; }
   bool IsSolenoidOn() const { return m_phitflipper && m_phitflipper->m_flipperMover.m_solState; }

   FlipperData m_d;

   // Computes the 4 tangent vertices and end center of the flipper shape (pure geometry helper)
   void GetVertices(const float basex, const float basey, const float angle, const float baseradius, const float endradius, Vertex2D &vEndCenter, Vertex2D (&rgvTangents)[4]) const;

private:
   Renderer *m_renderer = nullptr;
   std::shared_ptr<MeshBuffer> m_meshBuffer;
   std::shared_ptr<MeshBuffer> m_meshEdgeBuffer;
   std::shared_ptr<MeshBuffer> m_meshEdgeRubberBuffer;
   vector<unsigned int> m_rubberEdgeTriIndices; // flipperBaseIndices shifted by flipperBaseVertices (rubber half of the combined mesh)
   vector<Vertex3D_NoTex2> m_rubberEdgeVertices;
   Vertex3Ds m_boundingSphereCenter;
   //float m_boundingSphereRadius = -1.f;

   void GenerateBaseMesh(Vertex3D_NoTex2 *buf);

   void UpdatePhysicsSettings();

   HitFlipper *m_phitflipper = nullptr;
   float m_lastAngle = 0.f;

   uint64_t m_lastRotateTime = 0;

   // IFlipper
public:
   STDMETHOD(get_Elasticity)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Elasticity)(/*[in]*/ float newVal);
   STDMETHOD(get_Scatter)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Scatter)(/*[in]*/ float newVal);
   STDMETHOD(get_ElasticityFalloff)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_ElasticityFalloff)(/*[in]*/ float newVal);
   STDMETHOD(get_Friction)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Friction)(/*[in]*/ float newVal);
   STDMETHOD(get_RampUp)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_RampUp)(/*[in]*/ float newVal);
   STDMETHOD(get_Visible)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_Visible)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(get_Enabled)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_Enabled)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(get_Strength)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Strength)(/*[in]*/ float newVal);
   STDMETHOD(get_RubberThickness)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_RubberThickness)(/*[in]*/ float newVal);
   STDMETHOD(get_RubberWidth)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_RubberWidth)(/*[in]*/ float newVal);
   STDMETHOD(get_RubberHeight)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_RubberHeight)(/*[in]*/ float newVal);
   STDMETHOD(get_RubberMaterial)(/*[out, retval]*/ BSTR *pVal);
   STDMETHOD(put_RubberMaterial)(/*[in]*/ BSTR newVal);
   STDMETHOD(get_Mass)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Mass)(/*[in]*/ float newVal);
   STDMETHOD(get_OverridePhysics)(/*[out, retval]*/ PhysicsSet *pVal);
   STDMETHOD(put_OverridePhysics)(/*[in]*/ PhysicsSet newVal);
   STDMETHOD(get_Material)(/*[out, retval]*/ BSTR *pVal);
   STDMETHOD(put_Material)(/*[in]*/ BSTR newVal);
   STDMETHOD(get_Surface)(/*[out, retval]*/ BSTR *pVal);
   STDMETHOD(put_Surface)(/*[in]*/ BSTR newVal);
   STDMETHOD(get_Y)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Y)(/*[in]*/ float newVal);
   STDMETHOD(get_X)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_X)(/*[in]*/ float newVal);
   STDMETHOD(get_CurrentAngle)(/*[out, retval]*/ float *pVal);
   STDMETHOD(get_EndAngle)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_EndAngle)(/*[in]*/ float newVal);
   STDMETHOD(RotateToStart)();
   STDMETHOD(RotateToEnd)();
   STDMETHOD(get_StartAngle)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_StartAngle)(/*[in]*/ float newVal);
   STDMETHOD(get_Length)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Length)(/*[in]*/ float newVal);
   STDMETHOD(get_EndRadius)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_EndRadius)(/*[in]*/ float newVal);
   STDMETHOD(get_BaseRadius)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_BaseRadius)(/*[in]*/ float newVal);
   STDMETHOD(get_Height)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Height)(/*[in]*/ float newVal);
   STDMETHOD(get_Return)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Return)(/*[in]*/ float newVal);
   //STDMETHOD(get_AngleEOS)(/*[out, retval]*/ float *pVal);
   //STDMETHOD(put_AngleEOS)(/*[in]*/ float newVal);
   STDMETHOD(get_FlipperRadiusMin)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_FlipperRadiusMin)(/*[in]*/ float newVal);
   STDMETHOD(get_Image)(/*[out, retval]*/ BSTR *pVal);
   STDMETHOD(put_Image)(/*[in]*/ BSTR newVal);
   STDMETHOD(get_ReflectionEnabled)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_ReflectionEnabled)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(get_EOSTorque)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_EOSTorque)(/*[in]*/ float newVal);
   STDMETHOD(get_EOSTorqueAngle)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_EOSTorqueAngle)(/*[in]*/ float newVal);
};
