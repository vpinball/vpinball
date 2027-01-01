// license:GPLv3+

#pragma once

#include "core/resourceid.h"
#include "math/matrix.h"
#include "parts/Collection.h"
#include "parts/timer.h"
#include "physics/hitable.h"
#include "physics/hitball.h"
#include "renderer/Renderable.h"
#include "utils/eventproxy.h"

class HitBall;
class ITexManCacheable;
class MeshBuffer;

// Helper class used for projecting sphere points, which is then used to compensate for projection stretch if anti-ball-stretch is enabled
class AntiStretchHelper final
{
public:
   // The number of points matters: 12 points are not enough, 35 and more seems to give good results
   static constexpr int npts = 35;
   float m_stretchFitPoints[3 * npts];

   AntiStretchHelper()
   {
      constexpr double a = 4.0 * M_PI / npts;
      const double d = sqrt(a);
      const int nTheta = (int)round(M_PI / d);
      const double dTheta = M_PI / nTheta, dPhi = a / dTheta;
      for (int pos = 0, j = 0; j < nTheta; j++)
      {
         const double theta = ((double)j + 0.5) * M_PI / (double)nTheta;
         const int nPhi = (int)round(2.0 * M_PI * sin(theta) / dPhi);
         for (int i = 0; i < nPhi; i++)
         {
            const double phi = (double)i * (2.0 * M_PI) / (double)nPhi;
            m_stretchFitPoints[pos++] = (float)(sin(theta) * cos(phi));
            m_stretchFitPoints[pos++] = (float)(sin(theta) * sin(phi));
            m_stretchFitPoints[pos++] = (float)cos(theta);
         }
         // npts = pos / 3;
      }
   }

   bool computeProjBounds(const Matrix3D &mvp, const float x, const float y, const float z, const float radius, float& xMin, float& xMax, float& yMin, float& yMax) const
   {
      for (int i = 0; i < AntiStretchHelper::npts * 3; i += 3)
      {
         const float px = x + radius * m_stretchFitPoints[i];
         const float py = y + radius * m_stretchFitPoints[i + 1];
         const float pz = z + radius * m_stretchFitPoints[i + 2];
         float xp = mvp._11 * px + mvp._21 * py + mvp._31 * pz + mvp._41;
         float yp = mvp._12 * px + mvp._22 * py + mvp._32 * pz + mvp._42;
         const float wp = mvp._14 * px + mvp._24 * py + mvp._34 * pz + mvp._44;
         if (wp <= 1e-3f)
            return true;
         xp /= wp;
         yp /= wp;
         xMin = min(xMin, xp);
         xMax = max(xMax, xp);
         yMin = min(yMin, yp);
         yMax = max(yMax, yp);
      }
      return false;
   }

   bool computeProjBounds(const std::function<Vertex2D(Vertex3Ds)>& project, const float x, const float y, const float z, const float radius, float &xMin, float &xMax, float &yMin, float &yMax) const
   {
      for (int i = 0; i < AntiStretchHelper::npts * 3; i += 3)
      {
         const float px = x + radius * m_stretchFitPoints[i];
         const float py = y + radius * m_stretchFitPoints[i + 1];
         const float pz = z + radius * m_stretchFitPoints[i + 2];
         Vertex2D v = project(Vertex3Ds(px, py, pz));
         xMin = min(xMin, v.x);
         xMax = max(xMax, v.x);
         yMin = min(yMin, v.y);
         yMax = max(yMax, v.y);
      }
      return false;
   }

};

// Accumulates the exact clip space bounds of the unit sphere through the given object to clip space transform (row vectors),
// that is of the ellipsoid it maps to (anti stretch): the raytraced ball impostor quad. zMin receives the nearest projected
// depth. Returns false when the ellipsoid reaches the camera plane (the bounds are then unusable).
// A clip space plane x = s w is tangent to the ellipsoid when its object space plane c_x - s c_w (c_k: column k of toClip)
// is tangent to the unit sphere, that is when (c_x - s c_w) Q (c_x - s c_w) = 0 with Q = diag(1, 1, 1, -1): a quadratic in
// s, whose two roots are the bounds (likewise for y and z).
inline bool AccumulateUnitSphereClipBounds(const Matrix3D &toClip, float &xMin, float &xMax, float &yMin, float &yMax, float &zMin)
{
   const auto column = [&toClip](const int k) { return std::array<double, 4> { toClip.m[0][k], toClip.m[1][k], toClip.m[2][k], toClip.m[3][k] }; };
   const auto dotQ = [](const std::array<double, 4> &a, const std::array<double, 4> &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2] - a[3] * b[3]; };
   const std::array<double, 4> cw = column(3);
   // Nearest w of the ellipsoid: w of its center minus the length of the w gradient
   if (cw[3] - sqrt(cw[0] * cw[0] + cw[1] * cw[1] + cw[2] * cw[2]) <= 1e-3)
      return false;
   const double a = dotQ(cw, cw); // < 0 as the camera plane misses the ellipsoid
   const auto roots = [&](const int k, double &s0, double &s1)
   {
      const std::array<double, 4> ck = column(k);
      const double b = dotQ(ck, cw);
      const double r = sqrt(max(b * b - a * dotQ(ck, ck), 0.));
      s0 = (b + r) / a; // a < 0: the smaller root
      s1 = (b - r) / a;
   };
   double s0, s1;
   roots(0, s0, s1);
   xMin = min(xMin, static_cast<float>(s0));
   xMax = max(xMax, static_cast<float>(s1));
   roots(1, s0, s1);
   yMin = min(yMin, static_cast<float>(s0));
   yMax = max(yMax, static_cast<float>(s1));
   roots(2, s0, s1);
   zMin = min(zMin, static_cast<float>(s0));
   return true;
}

inline Matrix3D UnitBallToViewTransform(const Vertex3Ds &radii, const Matrix3D &view) { return Matrix3D::MatrixScale(radii.x, radii.y, radii.z) * view.GetRotationPart(); }

class BallData final : public BaseProperty
{
public:
   // Vertex3Ds m_pos; implemented in HitBall to avoid duplication
   // float m_radius; implemented in HitBall to avoid duplication
   // float m_mass; implemented in HitBall to avoid duplication
   bool m_forceReflection = false;

   bool m_useTableRenderSettings = true;
   bool m_decalMode = false;
   string m_imageDecal;
   float m_bulb_intensity_scale = 1.f; // to dampen/increase contribution of the bulb lights (locally/by script)
   float m_playfieldReflectionStrength = 1.f;
   COLORREF m_color = RGB(255, 255, 255);
   bool m_pinballEnvSphericalMapping;
};

class Ball :
   public CComObjectRootEx<CComSingleThreadModel>,
   public IDispatchImpl<IBall, &IID_IBall, &LIBID_VPinballLib>,
   //public CComObjectRoot,
   public CComCoClass<Ball, &CLSID_Ball>,
   public EventProxy<Ball, &DIID_IBallEvents>,
   public IConnectionPointContainerImpl<Ball>,
   public IProvideClassInfo2Impl<&IID_IBall, &DIID_IBallEvents, &LIBID_VPinballLib>,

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
   Ball();
   ~Ball() override;

   DECLARE_PROTECT_FINAL_CONSTRUCT()

   BEGIN_COM_MAP(Ball)
      COM_INTERFACE_ENTRY(IDispatch)
      COM_INTERFACE_ENTRY(IBall)

      COM_INTERFACE_ENTRY_IMPL(IConnectionPointContainer)

      COM_INTERFACE_ENTRY(IPerPropertyBrowsing)

      COM_INTERFACE_ENTRY(IProvideClassInfo)
      COM_INTERFACE_ENTRY(IProvideClassInfo2)
   END_COM_MAP()

   STANDARD_EDITABLE_DECLARES(Ball, eItemBall, BALL)

   BEGIN_CONNECTION_POINT_MAP(Ball)
      CONNECTION_POINT_ENTRY(DIID_IBallEvents)
   END_CONNECTION_POINT_MAP()

   DECLARE_REGISTRY_RESOURCEID(IDR_BALL)

   // IHitable implementation
   bool PhysicUpdate(class PhysicsEngine *physics, const bool isUI) final;

   void Translate(const Vertex2D &offset) final;
   Vertex2D GetCenter() const final;

   // Resolves the environment and decal textures: the ball/table images or the renderer's overwrite images (see Renderer::SetBallImageOverride)
   void ResolveImages();

   // IEditable implementation
   void WriteRegDefaults() final;

   // IBall implementation
   STDMETHOD(get_FrontDecal)(/*[out, retval]*/ BSTR *pVal);
   STDMETHOD(put_FrontDecal)(/*[in]*/ BSTR newVal);
   STDMETHOD(get_DecalMode)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_DecalMode)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(get_Image)(/*[out, retval]*/ BSTR *pVal);
   STDMETHOD(put_Image)(/*[in]*/ BSTR newVal);
   STDMETHOD(get_Color)(/*[out, retval]*/ OLE_COLOR *pVal);
   STDMETHOD(put_Color)(/*[in]*/ OLE_COLOR newVal);
   STDMETHOD(get_VelZ)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_VelZ)(/*[in]*/ float newVal);
   STDMETHOD(get_Z)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Z)(/*[in]*/ float newVal);
   STDMETHOD(get_VelY)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_VelY)(/*[in]*/ float newVal);
   STDMETHOD(get_VelX)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_VelX)(/*[in]*/ float newVal);
   STDMETHOD(get_AngVelZ)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_AngVelZ)(/*[out, retval]*/ float newVal) override { return S_OK; } // No-op to not break tables.
   STDMETHOD(get_AngVelY)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_AngVelY)(/*[out, retval]*/ float newVal) override { return S_OK; } // No-op to not break tables.
   STDMETHOD(get_AngVelX)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_AngVelX)(/*[out, retval]*/ float newVal) override { return S_OK; } // No-op to not break tables.
   STDMETHOD(get_AngMomZ)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_AngMomZ)(/*[in]*/ float newVal);
   STDMETHOD(get_AngMomY)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_AngMomY)(/*[in]*/ float newVal);
   STDMETHOD(get_AngMomX)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_AngMomX)(/*[in]*/ float newVal);
   STDMETHOD(get_Y)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Y)(/*[in]*/ float newVal);
   STDMETHOD(get_X)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_X)(/*[in]*/ float newVal);
   STDMETHOD(get_Radius)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Radius)(/*[in]*/ float newVal);
   STDMETHOD(get_Mass)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_Mass)(/*[in]*/ float newVal);
   STDMETHOD(get_ID)(/*[out, retval]*/ int *pVal);
   STDMETHOD(put_ID)(/*[in]*/ int newVal);
   STDMETHOD(DestroyBall)(/*[out, retval]*/ int *pVal);
   STDMETHOD(get_BulbIntensityScale)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_BulbIntensityScale)(/*[in]*/ float newVal);
   STDMETHOD(get_ReflectionEnabled)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_ReflectionEnabled)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(get_PlayfieldReflectionScale)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_PlayfieldReflectionScale)(/*[in]*/ float newVal);
   STDMETHOD(get_ForceReflection)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_ForceReflection)(/*[in]*/ VARIANT_BOOL newVal);
   STDMETHOD(get_Visible)(/*[out, retval]*/ VARIANT_BOOL *pVal);
   STDMETHOD(put_Visible)(/*[in]*/ VARIANT_BOOL newVal);

   static void ResetBallIDCounter() { m_nextBallID = 0; }

   float GetRadius() const { return m_hitBall.m_d.m_radius; }
   unsigned int GetID() const { return m_id; }
   const vec3 &GetPosition() const { return m_hitBall.m_d.m_pos; }
   const vec3 &GetVelocity() const { return m_hitBall.m_d.m_vel; }
   void SetPosition(const vec3& pos) { m_hitBall.m_d.m_pos = pos; }
   void SetVelocity(const vec3& vel) { m_hitBall.m_d.m_vel = vel; }

   BallData m_d;
   HitBall m_hitBall;

   static const AntiStretchHelper m_ash;

   Vertex3Ds m_lastRenderedPos; // position where last render occured
   Vertex3Ds m_lastRenderedScale { 1.f, 1.f, 1.f }; // radii of the rendered anti-stretched ellipsoid

   bool m_runtimeBall = false; // Created by the player during a play session (script or automation), not part of the authored table

private:
   static unsigned int m_nextBallID; // increased for each ball created to have an unique ID for scripts for each ball
   static unsigned int GetNextBallID();

   const unsigned int m_id; // unique ID for each ball
   Renderer *m_renderer = nullptr;
   ITexManCacheable *m_pinballEnv = nullptr;
   ITexManCacheable *m_pinballDecal = nullptr;
   std::shared_ptr<MeshBuffer> m_meshEdgeBuffer; // Editor wireframe, built on demand
};
