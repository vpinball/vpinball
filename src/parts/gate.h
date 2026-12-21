// license:GPLv3+

#pragma once

#include "core/resourceid.h"
#include "parts/pintable.h"
#include "physics/hitable.h"
#include "renderer/MeshBuffer.h"
#include "renderer/Renderable.h"
#include "utils/eventproxy.h"

class HitGate;
class LineSeg;

class GateData final : public BaseProperty
{
public:
   Vertex2D m_vCenter;
   // Gate-plane size: the length scales its X axis. The height scale is the real pivot-to-bottom height of its wire/plate in VP units.
   float m_length;
   float m_heightScale;
   // Height in the legacy file format and scripting API: the pivot's Z offset above the surface, not the gate's vertical size.
   float m_zOffset;
   float m_rotation;
   float m_damping;
   float m_gravityfactor;
   string m_szSurface;
   float m_angleMin;
   float m_angleMax;
   GateType m_type = GateWireW;
   bool m_showBracket;
   bool m_twoWay;
};

class Gate :
   public IDispatchImpl<IGate, &IID_IGate, &LIBID_VPinballLib>,
   //public ISupportErrorInfo,
   public CComObjectRoot,
   public CComCoClass<Gate, &CLSID_Gate>,
   public EventProxy<Gate, &DIID_IGateEvents>,
   public IConnectionPointContainerImpl<Gate>,
   public IProvideClassInfo2Impl<&CLSID_Gate, &DIID_IGateEvents, &LIBID_VPinballLib>,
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
   Gate() { }
   virtual ~Gate();

   BEGIN_COM_MAP(Gate)
      COM_INTERFACE_ENTRY(IDispatch)
      COM_INTERFACE_ENTRY(IGate)
      //COM_INTERFACE_ENTRY(ISupportErrorInfo)
      COM_INTERFACE_ENTRY_IMPL(IConnectionPointContainer)
      COM_INTERFACE_ENTRY(IPerPropertyBrowsing)
      COM_INTERFACE_ENTRY(IProvideClassInfo)
      COM_INTERFACE_ENTRY(IProvideClassInfo2)
   END_COM_MAP()
   //DECLARE_NOT_AGGREGATABLE(Light)
   // Remove the comment from the line above if you don't want your object to
   // support aggregation.

   BEGIN_CONNECTION_POINT_MAP(Gate)
      CONNECTION_POINT_ENTRY(DIID_IGateEvents)
   END_CONNECTION_POINT_MAP()

   STANDARD_EDITABLE_DECLARES(Gate, eItemGate, GATE)

   //DECLARE_NOT_AGGREGATABLE(Gate)
   // Remove the comment from the line above if you don't want your object to
   // support aggregation.

   DECLARE_REGISTRY_RESOURCEID(IDR_GATE)
   // ISupportsErrorInfo
   STDMETHOD(InterfaceSupportsErrorInfo)(REFIID riid);

   void Translate(const Vertex2D &offset) final;
   // Multi-object manipulation
   Vertex2D GetCenter() const final;
   void SetDefaultPhysics(const bool fromMouseClick) final;

   void ExportMesh(ObjLoader &loader) final;

   void WriteRegDefaults() final;

   float GetOpenAngle() const;
   void SetOpenAngle(const float angle);
   float GetCloseAngle() const;
   void SetCloseAngle(const float angle);

   GateData m_d;

   // Pivot-to-bottom distance of the normalized wire/plate mesh at unit scale. The height scale is an actual VP-unit
   // height: dividing it by this reference gives the vertical mesh scale for each gate type.
   static float GetReferenceHeight(GateType type);

   // V10_9 bracket side plate colliders (fractions of the bracket scale): height range relative to the axle
   static constexpr float kBracketBelowAxle = 0.050f;
   static constexpr float kBracketAboveAxle = 0.088f;

   // The bracket is the same hardware for every wire/plate type and height: it scales with the length only, as before the
   // height scale existed (mesh, V10_9 colliders and the migration clearance)
   float GetBracketScale() const { return m_d.m_length; }

private:
   // The legacy wire/plate mesh of a gate type (an unknown type falls back to the default wire)
   struct WireMesh
   {
      const Vertex3D_NoTex2 *vertices;
      const WORD *indices;
      unsigned int numVertices;
      unsigned int numIndices;
      GateType type;
   };
   static WireMesh GetWireMesh(GateType type);

   // The height scale is an actual height: the reference height of the mesh's type turns it into a mesh scale
   float GetWireVerticalScale(GateType meshType) const { return m_d.m_heightScale / GetReferenceHeight(meshType); }
   Matrix3D GetMeshTransform(const float swingAngle, const float verticalScale, const float baseHeight) const;
   Matrix3D GetMeshNormalTransform(const float swingAngle, const float verticalScale) const;
   void GenerateBracketMesh(Vertex3D_NoTex2 *buf, const float baseHeight) const;
   void AddBracketColliders(PhysicsEngine* physics, const float height); // V10_9 physics profile only
   void GenerateWireMesh(Vertex3D_NoTex2 *buf, const WireMesh &mesh, const float baseHeight, const float swingAngle = 0.f) const;

   Renderer *m_renderer = nullptr;

   LineSeg *m_plineseg = nullptr;
   HitGate *m_phitgate = nullptr;
   float m_lastAngle = FLT_MAX;

   std::shared_ptr<MeshBuffer> m_wireMeshBuffer;
   std::shared_ptr<MeshBuffer> m_bracketMeshBuffer;
   std::shared_ptr<MeshBuffer> m_wireEdgeMeshBuffer;
   std::shared_ptr<MeshBuffer> m_bracketEdgeMeshBuffer;

   // The wire/plate mesh and surface height of the render setup: the render keeps the mesh its buffers hold, even if a
   // script changes the type afterward (the physics also keeps the type of its own setup)
   WireMesh m_renderWire = GetWireMesh(GateWireW);
   float m_baseHeight = 0.f;

   // IGate
public:
   STDMETHOD(get_Elasticity)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Elasticity)(/*[in]*/ float newVal);
   STDMETHOD(get_Open)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_Open)(/*[in]*/ VARIANT_BOOL newVal);

   STDMETHOD(get_Surface)(/*[out, retval]*/ BSTR *pVal);
   STDMETHOD(put_Surface)(/*[in]*/ BSTR newVal);
   STDMETHOD(get_Y)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Y)(/*[in]*/ float newVal);
   STDMETHOD(get_X)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_X)(/*[in]*/ float newVal);
   STDMETHOD(get_Rotation)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Rotation)(/*[in]*/ float newVal);
   STDMETHOD(get_Length)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Length)(/*[in]*/ float newVal);
   STDMETHOD(get_Material)(/*[out, retval]*/ BSTR *pVal);
   STDMETHOD(put_Material)(/*[in]*/ BSTR newVal);
   STDMETHOD(get_Height)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Height)(/*[in]*/ float newVal);
   STDMETHOD(get_ShowBracket)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_ShowBracket)(/*[in]*/ VARIANT_BOOL newVal);

   STDMETHOD(get_CloseAngle)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_CloseAngle)(/*[in]*/ float newVal);
   STDMETHOD(get_OpenAngle)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_OpenAngle)(/*[in]*/ float newVal);
   STDMETHOD(get_Collidable)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_Collidable)(/*[in]*/ VARIANT_BOOL newVal);

   STDMETHOD(Move)(int dir, float speed, float angle);

   STDMETHOD(get_Friction)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Friction)(/*[in]*/ float newVal);
   STDMETHOD(get_Damping)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Damping)(/*[in]*/ float newVal);
   STDMETHOD(get_GravityFactor)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_GravityFactor)(/*[in]*/ float newVal);
   STDMETHOD(get_Visible)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_Visible)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(get_TwoWay)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_TwoWay)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(get_CurrentAngle)(/*[out, retval]*/ float *pVal);
   STDMETHOD(get_ReflectionEnabled)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_ReflectionEnabled)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(get_DrawStyle)(/*[out, retval]*/ GateType *pVal);
   STDMETHOD(put_DrawStyle)(/*[in]*/ GateType newVal);
};
