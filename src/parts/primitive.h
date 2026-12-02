// license:GPLv3+

#pragma once

#include "core/resourceid.h"
#include "math/Mesh.h"
#include "math/MeshUtils.h"
#include "math/matrix.h"
#include "parts/pintable.h"
#include "physics/hitable.h"
#include "renderer/Renderable.h"
#include "utils/eventproxy.h"

#include "unordered_dense.h"


class HitObject;
class MeshBuffer;
namespace VPX { struct MeshLevels; }

// Indices for RotAndTra:
//     RotX = 0
//     RotY = 1
//     RotZ = 2
//     TraX = 3
//     TraY = 4
//     TraZ = 5
//  ObjRotX = 6
//  ObjRotY = 7
//  ObjRotZ = 8
class PrimitiveData final : public BaseProperty
{
public:
   int m_Sides = 4;
   Vertex3Ds m_vPosition { 0.f, 0.f, 0.f };
   Vertex3Ds m_vSize { 1.f, 1.f, 1.f };
   float m_aRotAndTra[9] { };
   string m_szNormalMap;
   string m_meshFileName;

   COLORREF m_SideColor = RGB(150, 150, 150);

   float m_elasticityFalloff = 0.43f;
   float m_depthBias = 0.0f; // for determining depth sorting

   float m_edgeFactorUI = 0.25f; // for drawing the mesh in the editorUI
   float m_collision_reductionFactor = 0.f; // 0=none..1=pow(num_vertices,0.75)

   float m_disableLightingTop = 0.f;   // was bool, now 0..1
   float m_disableLightingBelow = 1.f; // 0..1

   bool m_use3DMesh = false;
   bool m_drawTexturesInside = false;
   bool m_staticRendering = false;

   bool m_useDepthMask = true;
   bool m_addBlend = false;
   COLORREF m_color = RGB(255, 255, 255);
   float m_alpha = 1.0f;

   string m_szLightmap;
   string m_stateSrcLink; // Optional controller state source (resuri, see ResURIResolver) modulating opacity, overriding the lightmap

   string m_szReflectionProbe;
   float m_reflectionStrength = 1.0f;

   string m_szRefractionProbe;
   float m_refractionThickness = 10.0f;

   bool m_toy = false;
   bool m_backfacesEnabled = false;
   bool m_displayTexture = false;     // in editor
   bool m_objectSpaceNormalMap = false; // matches the +X,+Y,+Z object space export/baking of Blender
};

class Primitive :
   public CComObjectRootEx<CComSingleThreadModel>,
   public IDispatchImpl<IPrimitive, &IID_IPrimitive, &LIBID_VPinballLib>,
   //public CComObjectRoot,
   public CComCoClass<Primitive, &CLSID_Primitive>,
   public EventProxy<Primitive, &DIID_IPrimitiveEvents>,
   public IConnectionPointContainerImpl<Primitive>,
   public IProvideClassInfo2Impl<&CLSID_Primitive, &DIID_IPrimitiveEvents, &LIBID_VPinballLib>,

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

   static constexpr int Max_Primitive_Sides = 100; //!! 100 works for sleepy, 99 doesn't

   STDMETHOD(get_Sides)(/*[out, retval]*/ int *pVal);
   STDMETHOD(put_Sides)(/*[in]*/ int newVal);
   void SetSides(int sides);
   STDMETHOD(get_Material)(/*[out, retval]*/ BSTR *pVal);
   STDMETHOD(put_Material)(/*[in]*/ BSTR newVal);
   STDMETHOD(get_SideColor)(/*[out, retval]*/ OLE_COLOR *pVal);
   STDMETHOD(put_SideColor)(/*[in]*/ OLE_COLOR newVal);
   STDMETHOD(get_DrawTexturesInside)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_DrawTexturesInside)(/*[in]*/ VARIANT_BOOL newVal);

   STDMETHOD(get_Visible)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_Visible)(/*[in]*/ VARIANT_BOOL newVal);

   STDMETHOD(get_X)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_X)(/*[in]*/ float newVal);
   STDMETHOD(get_Y)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Y)(/*[in]*/ float newVal);
   STDMETHOD(get_Z)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Z)(/*[in]*/ float newVal);
   STDMETHOD(get_Size_X)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Size_X)(/*[in]*/ float newVal);
   STDMETHOD(get_Size_Y)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Size_Y)(/*[in]*/ float newVal);
   STDMETHOD(get_Size_Z)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Size_Z)(/*[in]*/ float newVal);

   STDMETHOD(get_RotAndTra0)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_RotAndTra0)(/*[in]*/ float newVal);
   STDMETHOD(get_RotAndTra1)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_RotAndTra1)(/*[in]*/ float newVal);
   STDMETHOD(get_RotAndTra2)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_RotAndTra2)(/*[in]*/ float newVal);
   STDMETHOD(get_RotAndTra3)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_RotAndTra3)(/*[in]*/ float newVal);
   STDMETHOD(get_RotAndTra4)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_RotAndTra4)(/*[in]*/ float newVal);
   STDMETHOD(get_RotAndTra5)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_RotAndTra5)(/*[in]*/ float newVal);
   STDMETHOD(get_RotAndTra6)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_RotAndTra6)(/*[in]*/ float newVal);
   STDMETHOD(get_RotAndTra7)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_RotAndTra7)(/*[in]*/ float newVal);
   STDMETHOD(get_RotAndTra8)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_RotAndTra8)(/*[in]*/ float newVal);

   STDMETHOD(get_RotX)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_RotX)(/*[in]*/ float newVal);
   STDMETHOD(get_RotY)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_RotY)(/*[in]*/ float newVal);
   STDMETHOD(get_RotZ)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_RotZ)(/*[in]*/ float newVal);
   STDMETHOD(get_TransX)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_TransX)(/*[in]*/ float newVal);
   STDMETHOD(get_TransY)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_TransY)(/*[in]*/ float newVal);
   STDMETHOD(get_TransZ)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_TransZ)(/*[in]*/ float newVal);
   STDMETHOD(get_ObjRotX)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_ObjRotX)(/*[in]*/ float newVal);
   STDMETHOD(get_ObjRotY)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_ObjRotY)(/*[in]*/ float newVal);
   STDMETHOD(get_ObjRotZ)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_ObjRotZ)(/*[in]*/ float newVal);

   STDMETHOD(get_EdgeFactorUI)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_EdgeFactorUI)(/*[in]*/ float newVal);
   STDMETHOD(get_CollisionReductionFactor)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_CollisionReductionFactor)(/*[in]*/ float newVal);

   STDMETHOD(get_Image)(/*[out, retval]*/ BSTR *pVal);
   STDMETHOD(put_Image)(/*[in]*/ BSTR newVal);
   STDMETHOD(get_NormalMap)(/*[out, retval]*/ BSTR *pVal);
   STDMETHOD(put_NormalMap)(/*[in]*/ BSTR newVal);
   STDMETHOD(get_EnableStaticRendering)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_EnableStaticRendering)(/*[in]*/ VARIANT_BOOL newVal);

   STDMETHOD(get_HasHitEvent)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_HasHitEvent)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(get_Threshold)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Threshold)(/*[in]*/ float newVal);
   STDMETHOD(get_Collidable)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_Collidable)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(get_IsToy)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_IsToy)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(get_BackfacesEnabled)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_BackfacesEnabled)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(get_Elasticity)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Elasticity)(/*[in]*/ float newVal);
   STDMETHOD(get_ElasticityFalloff)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_ElasticityFalloff)(/*[in]*/ float newVal);
   STDMETHOD(get_Friction)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Friction)(/*[in]*/ float newVal);
   STDMETHOD(get_Scatter)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Scatter)(/*[in]*/ float newVal);
   STDMETHOD(get_DepthBias)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_DepthBias)(/*[in]*/ float newVal);
   STDMETHOD(get_DisplayTexture)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_DisplayTexture)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(get_DisableLighting)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_DisableLighting)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(get_BlendDisableLighting)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_BlendDisableLighting)(/*[in]*/ float newVal);
   STDMETHOD(get_BlendDisableLightingFromBelow)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_BlendDisableLightingFromBelow)(/*[in]*/ float newVal);
   STDMETHOD(get_ReflectionEnabled)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_ReflectionEnabled)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(get_PhysicsMaterial)(/*[out, retval]*/ BSTR *pVal);
   STDMETHOD(put_PhysicsMaterial)(/*[in]*/ BSTR newVal);
   STDMETHOD(get_OverwritePhysics)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_OverwritePhysics)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(PlayAnim)(float startFrame, float speed);
   STDMETHOD(PlayAnimEndless)(float speed);
   STDMETHOD(StopAnim)();
   STDMETHOD(ContinueAnim)(float speed);
   STDMETHOD(ShowFrame)(float frame);
   STDMETHOD(get_HitThreshold)(/*[out, retval]*/ float *pVal);
   STDMETHOD(get_ObjectSpaceNormalMap)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_ObjectSpaceNormalMap)(/*[in]*/ VARIANT_BOOL newVal);

   STDMETHOD(get_AddBlend)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_AddBlend)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(get_EnableDepthMask)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_EnableDepthMask)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(get_Opacity)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Opacity)(/*[in]*/ float newVal);
   STDMETHOD(get_Color)(/*[out, retval]*/ OLE_COLOR *pVal);
   STDMETHOD(put_Color)(/*[in]*/ OLE_COLOR newVal);

   STDMETHOD(get_ReflectionProbe)(/*[out, retval]*/ BSTR *pVal);
   STDMETHOD(put_ReflectionProbe)(/*[in]*/ BSTR newVal);
   STDMETHOD(get_RefractionProbe)(/*[out, retval]*/ BSTR *pVal);
   STDMETHOD(put_RefractionProbe)(/*[in]*/ BSTR newVal);

   Primitive() { }
   virtual ~Primitive();

   BEGIN_COM_MAP(Primitive)
      COM_INTERFACE_ENTRY(IDispatch)
      COM_INTERFACE_ENTRY(IPrimitive)

      COM_INTERFACE_ENTRY_IMPL(IConnectionPointContainer)

      COM_INTERFACE_ENTRY(IPerPropertyBrowsing)

      COM_INTERFACE_ENTRY(IProvideClassInfo)
      COM_INTERFACE_ENTRY(IProvideClassInfo2)
   END_COM_MAP()

   BEGIN_CONNECTION_POINT_MAP(Primitive)
      CONNECTION_POINT_ENTRY(DIID_IPrimitiveEvents)
   END_CONNECTION_POINT_MAP()


   STANDARD_EDITABLE_DECLARES(Primitive, eItemPrimitive, PRIMITIVE)

   DECLARE_REGISTRY_RESOURCEID(IDR_PRIMITIVE)

   bool PhysicUpdate(class PhysicsEngine *physics, const bool isUI) final;

   void Translate(const Vertex2D &offset) final;
   // Multi-object manipulation
   Vertex2D GetCenter() const final;

   void WriteRegDefaults() final;

   bool LoadMesh(
      const std::filesystem::path &filename, const MeshUnits units, const bool importAbsolutePosition, const bool centerMesh, const bool importMaterial, const bool importAnimation, const bool doForsyth);

   bool IsPlayfield() const { return StrCompareNoCase(m_name, "playfield_mesh"s); }

   float GetAlpha() const { return m_d.m_alpha; }
   void SetAlpha(const float value) { m_d.m_alpha = max(value, 0.f); }

   // The playfield mesh follows the table setting (edited from both the table and the playfield mesh panes)
   bool IsShownInEditor() const final { return (IsPlayfield() && GetPTable()) ? GetPTable()->m_winEditorBackdrop : m_d.m_displayTexture; }

   void GetBoundingVertices(vector<Vertex3Ds> &bounds, vector<Vertex3Ds> *const legacy_bounds) final;

public:
   float GetDepth(const Vertex3Ds &viewDir) const final;
   
   bool IsConstCollidable() const final { return false; }
   bool IsCollidable() const final { return m_d.m_collidable; }

   void SetDefaultPhysics(const bool fromMouseClick) final;
   void ExportMesh(ObjLoader &loader) final;

   const Matrix3D &RecalculateMatrices();
   void OnMeshVerticesChanged(); // Mesh vertices were edited in place: refresh the cached bounds
   void TransformVertices();

   // Fills 'triangles' with 3 consecutive 2D vertices per mesh triangle, in reversed winding order
   // (for top-down editor display). TransformVertices() must have been called beforehand.
   void GetEditorTriangles(vector<Vertex2D> &triangles) const;

   // Fills 'edges' with pairs of 2D vertices forming the editor wireframe (all edges, or only the
   // feature edges selected by m_edgeFactorUI), or 'polyline' with a simplified outline used for
   // large meshes. TransformVertices() must have been called beforehand.
   void GetEditorWireframe(vector<Vertex2D> &edges, vector<Vertex2D> &polyline) const;

   void setInPlayState(const bool newVal);

   Mesh m_mesh;

   PrimitiveData m_d;

   bool m_lockedByLS = false;
   bool m_inPlayState = false;

   std::shared_ptr<VPX::MeshLevels> m_meshLevels; // Simplified levels of the render mesh, made while the table loads (see renderer/MeshSimplifier.h)
   int m_meshLevel = -1; // Level drawn in the main view at the last frame (-1: the full mesh)

private:
   Renderer *m_renderer = nullptr;

   Light * m_lightmap = nullptr;

   bool m_useAsPlayfield = false;

   Matrix3D m_fullMatrix;
   Matrix3D m_physicMatrix;
   bool m_skipRendering = false;
   bool m_groupdRendering = false;
   int m_numGroupVertices = 0;
   int m_numGroupIndices = 0;
   float m_currentFrame = -1.f;
   float m_speed = 0.f;
   bool m_doAnimation = false;
   bool m_endless = false;

   void DropInvalidMesh();
   bool m_meshLoadFailed = false; // only used during loading

   int m_numIndices = 0;         // only used during loading
   int m_numVertices = 0;        // only used during loading
#ifdef COMPRESS_MESHES
   int m_compressedIndices = 0;  // only used during loading
   int m_compressedVertices = 0; // only used during loading
   int m_compressedAnimationVertices = 0; // only used during loading
#endif

   void SetupHitObject(class PhysicsEngine *physics, HitObject *obj, const bool isUI);
   void AddHitEdge(class PhysicsEngine *physics, ankerl::unordered_dense::set<std::pair<unsigned, unsigned>> &addedEdges, const unsigned i, const unsigned j, const Vertex3Ds &vi,
      const Vertex3Ds &vj, const bool isUI);

   void CalculateBuiltinOriginal();

   vector<HitObject*> m_vhoCollidable; // Objects to that may be collide selectable

   //!! outdated(?) information (along with the variable decls) for the old builtin primitive code, kept for reference:

   // Vertices for 3d Display
   //	Vertex3D_NoTex2 rgv3DTopOriginal[Max_Primitive_Sides+1]; // without transformation at index=0 is the middle point
   //	Vertex3D_NoTex2 rgv3DBottomOriginal[Max_Primitive_Sides+1];

   // these will be deleted:
   //	Vertex3D_NoTex2 rgv3DTop[Max_Primitive_Sides]; // with transformation
   //	WORD wTopIndices[Max_Primitive_Sides*6]; // *6 because of each point could be a triangle (*3) and for both sides because of culling (*2)
   //	Vertex3D_NoTex2 rgv3DBottom[Max_Primitive_Sides];
   //	WORD wBottomIndices[Max_Primitive_Sides*6];

   // OK here are our vertices that should be drawn:
   // Index				: Length		: Description
   // 0					: 1				: Middle Point Top
   // 1					: m_sides		: Top Vertices (no special order, will be sorted via Indices)
   // m_sides+1			: 1				: Middle Point Bottom
   // m_sides+2			: m_sides		: Bottom Vertices
   // m_sides*2 + 2		: m_sides+1		: Top Sides (with normals to the side) the first/last pioint is doubled, for textures
   // m_sides*3 + 3		: m_sides+1		: bottom Sides (With Normals to the side)
   //Example: 4 sides
   // Index				: Length		: Description
   // 0					: 1				: Middle Point Top
   // 1 to 4				: 4				: Top Vertices (no special order, will be sorted via Indices)
   // 5					: 1				: Middle Point Bottom
   // 6 to 9				: 4				: Bottom Vertices
   // 10 to 13				: 4				: Top Sides (with normals to the side)
   // 14 to 17				: 4				: bottom Sides (With Normals to the side)
   // These Vertices will always be complete. even if the user does not want to draw them (sides disabled or top/bottom disabled).
   // maybe they are not updated anymore, but they will be there.

   // per side i will use the following mem:
   // 13 * float * sides * 3 (vertices) = 13 * 4 * sides * 3 = 156 * sides bytes
   // word * 24 (indices) * sides = 4 * 24 * sides = 104 * sides bytes
   // float * 4 * sides = 16 * sidesm
   // so we will have: 276 bytes per side.
   // at 100 sides: 27.6 kb... per primitive That's OK
   // additional mem:
   // 13 * float * 2 (additional middle points at top and bottom)
   // = nothing...

   // Vertices for editor display & hit shape
   vector<Vertex3Ds> m_vertices;
   vector<float> m_normals; // only z component actually

   std::shared_ptr<MeshBuffer> m_meshBuffer;
   std::shared_ptr<MeshBuffer> m_meshEdgeBuffer;
   bool m_vertexBufferRegenerate = true;
};
