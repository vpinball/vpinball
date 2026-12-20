// license:GPLv3+

#include "core/stdafx.h"
#include "bumper.h"

#include "imgui/imgui.h"

#include "core/VPApp.h"
#include "math/matrix.h"
#include "meshes/bumperBaseMesh.h"
#include "meshes/bumperCapMesh.h"
#include "meshes/bumperRingMesh.h"
#include "meshes/bumperSocketMesh.h"
#include "physics/collideex.h"
#include "physics/PhysicsEngine.h"
#include "renderer/IndexBuffer.h"
#include "renderer/RenderDevice.h"
#include "renderer/Renderer.h"
#include "renderer/Shader.h"
#include "renderer/trace.h"
#include "renderer/VertexBuffer.h"
#include "utils/objloader.h"

namespace
{

class BumperUIHitObject final : public HitObject
{
public:
   struct PartMesh
   {
      bool BumperData::* visibleField;
      vector<Vertex3Ds> vertices;
      vector<WORD> indices;
   };

   BumperUIHitObject(Bumper* const bumper, const Matrix3D& refToPlayfield, const Vertex2D& center, const float radius, const float zlow, const float zhigh, vector<PartMesh>&& parts)
      : HitObject(bumper)
      , m_bumper(bumper)
      , m_refToPlayfield(refToPlayfield)
      , m_playfieldToRef(Matrix3D::MatrixInverse(refToPlayfield))
      , m_center(center)
      , m_radius(radius)
      , m_zlow(zlow)
      , m_zhigh(zhigh)
      , m_parts(std::move(parts))
   {
   }

   float HitTest(const BallS& ball, const float dtime, CollisionEvent& coll) const override
   {
      if (!m_enabled)
         return -1.f;

      const Vertex3Ds rayPos = m_playfieldToRef * ball.m_pos;
      const Vertex3Ds rayDir = m_playfieldToRef.MultiplyVectorNoTranslate(ball.m_vel);
      if (!HasVisibleParts())
         return HitCappedCylinder(rayPos, rayDir, dtime, coll);

      float bestTime = FLT_MAX;
      Vertex3Ds bestNormal;
      for (const PartMesh& part : m_parts)
      {
         if (!(m_bumper->m_d.*part.visibleField))
            continue;
         for (size_t i = 0; i + 2 < part.indices.size(); i += 3)
         {
            const Vertex3Ds& v0 = part.vertices[part.indices[i]];
            const Vertex3Ds& v1 = part.vertices[part.indices[i + 1]];
            const Vertex3Ds& v2 = part.vertices[part.indices[i + 2]];
            float hitTime;
            Vertex3Ds hitNormal;
            if (RayTriangle(rayPos, rayDir, v0, v1, v2, min(dtime, bestTime), hitTime, hitNormal))
            {
               bestTime = hitTime;
               bestNormal = hitNormal;
            }
         }
      }
      if (bestTime == FLT_MAX)
         return -1.f;
      SetHitNormal(coll, bestNormal);
      coll.m_hitdistance = bestTime * rayDir.Length();
      coll.m_isContact = false;
      return bestTime;
   }

   int GetType() const override { return ePrimitive; }
   void Collide(const CollisionEvent&) override { }

   void CalcHitBBox() override
   {
      m_hitBBox.Clear();
      for (const PartMesh& part : m_parts)
         for (const Vertex3Ds& v : part.vertices)
            ExtendBounds(m_refToPlayfield * v);
      for (const float x : { -1.f, 1.f })
         for (const float y : { -1.f, 1.f })
            for (const float z : { m_zlow, m_zhigh })
               ExtendBounds(m_refToPlayfield * Vertex3Ds(m_center.x + x * m_radius, m_center.y + y * m_radius, z));
   }

   void DrawUI(std::function<Vertex2D(Vertex3Ds)> project, ImDrawList* drawList, bool fill) const override
   {
      if (!m_enabled)
         return;
      const ImU32 lineColor = ImGui::GetColorU32(ImGuiCol_PlotLines);
      const ImU32 fillColor = ImGui::GetColorU32(ImGuiCol_PlotHistogram);
      if (!HasVisibleParts())
      {
         DrawCappedCylinder(project, drawList, fill, lineColor, fillColor);
         return;
      }
      for (const PartMesh& part : m_parts)
      {
         if (!(m_bumper->m_d.*part.visibleField))
            continue;
         for (size_t i = 0; i + 2 < part.indices.size(); i += 3)
         {
            const Vertex2D p0 = project(m_refToPlayfield * part.vertices[part.indices[i]]);
            const Vertex2D p1 = project(m_refToPlayfield * part.vertices[part.indices[i + 1]]);
            const Vertex2D p2 = project(m_refToPlayfield * part.vertices[part.indices[i + 2]]);
            if (p0.x == FLT_MAX || p1.x == FLT_MAX || p2.x == FLT_MAX)
               continue;
            if (fill)
               drawList->AddTriangleFilled(ImVec2(p0.x, p0.y), ImVec2(p1.x, p1.y), ImVec2(p2.x, p2.y), fillColor);
            drawList->AddLine(ImVec2(p0.x, p0.y), ImVec2(p1.x, p1.y), lineColor);
            drawList->AddLine(ImVec2(p1.x, p1.y), ImVec2(p2.x, p2.y), lineColor);
            drawList->AddLine(ImVec2(p2.x, p2.y), ImVec2(p0.x, p0.y), lineColor);
         }
      }
   }

private:
   static bool RayTriangle(const Vertex3Ds& pos, const Vertex3Ds& dir, const Vertex3Ds& v0, const Vertex3Ds& v1, const Vertex3Ds& v2, const float maxTime, float& hitTime,
      Vertex3Ds& hitNormal)
   {
      const Vertex3Ds edge1 = v1 - v0;
      const Vertex3Ds edge2 = v2 - v0;
      const Vertex3Ds pvec = CrossProduct(dir, edge2);
      const float det = edge1.Dot(pvec);
      if (fabsf(det) < 1e-10f)
         return false;
      const float invDet = 1.f / det;
      const Vertex3Ds tvec = pos - v0;
      const float u = tvec.Dot(pvec) * invDet;
      if (u < 0.f || u > 1.f)
         return false;
      const Vertex3Ds qvec = CrossProduct(tvec, edge1);
      const float v = dir.Dot(qvec) * invDet;
      if (v < 0.f || u + v > 1.f)
         return false;
      const float t = edge2.Dot(qvec) * invDet;
      if (t < 0.f || t > maxTime)
         return false;
      hitTime = t;
      hitNormal = CrossProduct(edge1, edge2);
      hitNormal.NormalizeSafe();
      if (hitNormal.Dot(dir) > 0.f)
         hitNormal = -hitNormal;
      return true;
   }

   bool HasVisibleParts() const
   {
      for (const PartMesh& part : m_parts)
         if (m_bumper->m_d.*part.visibleField)
            return true;
      return false;
   }

   float HitCappedCylinder(const Vertex3Ds& pos, const Vertex3Ds& dir, const float dtime, CollisionEvent& coll) const
   {
      float bestTime = FLT_MAX;
      Vertex3Ds bestNormal;
      const float ox = pos.x - m_center.x;
      const float oy = pos.y - m_center.y;
      const float a = dir.x * dir.x + dir.y * dir.y;
      if (a > 1e-10f)
      {
         const float b = 2.f * (ox * dir.x + oy * dir.y);
         const float c = ox * ox + oy * oy - m_radius * m_radius;
         const float discriminant = b * b - 4.f * a * c;
         if (discriminant >= 0.f)
         {
            const float sqrtDiscriminant = sqrtf(discriminant);
            for (const float sign : { -1.f, 1.f })
            {
               const float t = (-b + sign * sqrtDiscriminant) / (2.f * a);
               const float z = pos.z + t * dir.z;
               if (t >= 0.f && t <= dtime && t < bestTime && z >= m_zlow && z <= m_zhigh)
               {
                  bestTime = t;
                  bestNormal = Vertex3Ds((ox + t * dir.x) / m_radius, (oy + t * dir.y) / m_radius, 0.f);
               }
            }
         }
      }
      if (fabsf(dir.z) > 1e-10f)
      {
         for (const float zcap : { m_zlow, m_zhigh })
         {
            const float t = (zcap - pos.z) / dir.z;
            const float x = ox + t * dir.x;
            const float y = oy + t * dir.y;
            if (t >= 0.f && t <= dtime && t < bestTime && x * x + y * y <= m_radius * m_radius)
            {
               bestTime = t;
               bestNormal = Vertex3Ds(0.f, 0.f, zcap == m_zlow ? -1.f : 1.f);
            }
         }
      }
      if (bestTime == FLT_MAX)
         return -1.f;
      SetHitNormal(coll, bestNormal);
      coll.m_hitdistance = bestTime * dir.Length();
      coll.m_isContact = false;
      return bestTime;
   }

   void SetHitNormal(CollisionEvent& coll, Vertex3Ds normal) const
   {
      normal = m_refToPlayfield.MultiplyVectorNoTranslate(normal);
      normal.NormalizeSafe();
      coll.m_hitnormal = normal;
   }

   void ExtendBounds(const Vertex3Ds& v)
   {
      m_hitBBox.left = min(m_hitBBox.left, v.x);
      m_hitBBox.right = max(m_hitBBox.right, v.x);
      m_hitBBox.top = min(m_hitBBox.top, v.y);
      m_hitBBox.bottom = max(m_hitBBox.bottom, v.y);
      m_hitBBox.zlow = min(m_hitBBox.zlow, v.z);
      m_hitBBox.zhigh = max(m_hitBBox.zhigh, v.z);
   }

   Vertex3Ds CylinderPoint(const float angle, const float z) const
   {
      return Vertex3Ds(m_center.x + m_radius * cosf(angle), m_center.y + m_radius * sinf(angle), z);
   }

   void DrawCappedCylinder(std::function<Vertex2D(Vertex3Ds)> project, ImDrawList* drawList, const bool fill, const ImU32 lineColor, const ImU32 fillColor) const
   {
      constexpr int n = 32;
      Vertex2D low[n + 1], high[n + 1];
      for (int i = 0; i <= n; i++)
      {
         const float angle = (float)i * (float)(2. * M_PI / n);
         low[i] = project(m_refToPlayfield * CylinderPoint(angle, m_zlow));
         high[i] = project(m_refToPlayfield * CylinderPoint(angle, m_zhigh));
      }
      const Vertex2D centerLow = project(m_refToPlayfield * Vertex3Ds(m_center.x, m_center.y, m_zlow));
      const Vertex2D centerHigh = project(m_refToPlayfield * Vertex3Ds(m_center.x, m_center.y, m_zhigh));
      for (int i = 1; i <= n; i++)
      {
         if (low[i - 1].x != FLT_MAX && low[i].x != FLT_MAX)
         {
            if (fill && centerLow.x != FLT_MAX)
               drawList->AddTriangleFilled(ImVec2(centerLow.x, centerLow.y), ImVec2(low[i - 1].x, low[i - 1].y), ImVec2(low[i].x, low[i].y), fillColor);
            drawList->AddLine(ImVec2(low[i - 1].x, low[i - 1].y), ImVec2(low[i].x, low[i].y), lineColor);
         }
         if (high[i - 1].x != FLT_MAX && high[i].x != FLT_MAX)
         {
            if (fill && centerHigh.x != FLT_MAX)
               drawList->AddTriangleFilled(ImVec2(centerHigh.x, centerHigh.y), ImVec2(high[i - 1].x, high[i - 1].y), ImVec2(high[i].x, high[i].y), fillColor);
            drawList->AddLine(ImVec2(high[i - 1].x, high[i - 1].y), ImVec2(high[i].x, high[i].y), lineColor);
         }
         if (low[i].x != FLT_MAX && high[i].x != FLT_MAX)
            drawList->AddLine(ImVec2(low[i].x, low[i].y), ImVec2(high[i].x, high[i].y), lineColor);
      }
   }

   Bumper* const m_bumper;
   const Matrix3D m_refToPlayfield;
   const Matrix3D m_playfieldToRef;
   const Vertex2D m_center;
   const float m_radius;
   const float m_zlow;
   const float m_zhigh;
   vector<PartMesh> m_parts;
};

}

Bumper::~Bumper()
{
   assert(m_renderer == nullptr);
}

Bumper *Bumper::CopyForPlay() const
{
   STANDARD_EDITABLE_COPY_FOR_PLAY_IMPL(Bumper)
   return dst;
}

HRESULT Bumper::Init(const float x, const float y, const bool fromMouseClick, const bool forPlay)
{
   SetDefaults(fromMouseClick);
   m_d.m_vCenter.x = x;
   m_d.m_vCenter.y = y;
   return S_OK;
}

#define LinkProp(field, prop) field = fromMouseClick ? g_settingsService.GetAppSettings().GetDefaultPropsBumper_##prop() : Settings::GetDefaultPropsBumper_##prop##_Default()
void Bumper::SetDefaults(const bool fromMouseClick)
{
   LinkProp(m_d.m_radius, Radius);
   LinkProp(m_d.m_heightScale, HeightScale);
   LinkProp(m_d.m_ringSpeed, RingSpeed);
   LinkProp(m_d.m_orientation, Orientation);
   LinkProp(m_d.m_threshold, Threshold);
   LinkProp(m_d.m_capVisible, CapVisible);
   LinkProp(m_d.m_baseVisible, BaseVisible);
   LinkProp(m_d.m_ringVisible, RingVisible);
   LinkProp(m_d.m_skirtVisible, SkirtVisible);
   LinkProp(m_d.m_hitEvent, HasHitEvent);
   LinkProp(m_d.m_collidable, Collidable);
   LinkProp(m_d.m_szSurface, Surface);
   LinkProp(m_d.m_reflectionEnabled, ReflectionEnabled);
   LinkProp(m_timerEnabled, TimerEnabled);
   LinkProp(m_timerInterval, TimerInterval);
   m_ringAnimate = false;
   m_d.m_ringDropOffset = 0.0f;
   SetDefaultPhysics(fromMouseClick);
}

void Bumper::SetDefaultPhysics(const bool fromMouseClick)
{
   LinkProp(m_d.m_force, Force);
   LinkProp(m_d.m_scatter, Scatter);
}
#undef LinkProp

void Bumper::WriteRegDefaults()
{
#define LinkProp(field, prop) g_settingsService.GetAppSettings().SetDefaultPropsBumper_##prop(field, false)
   LinkProp(m_d.m_radius, Radius);
   LinkProp(m_d.m_heightScale, HeightScale);
   LinkProp(m_d.m_ringSpeed, RingSpeed);
   LinkProp(m_d.m_orientation, Orientation);
   LinkProp(m_d.m_threshold, Threshold);
   LinkProp(m_d.m_capVisible, CapVisible);
   LinkProp(m_d.m_baseVisible, BaseVisible);
   LinkProp(m_d.m_ringVisible, RingVisible);
   LinkProp(m_d.m_skirtVisible, SkirtVisible);
   LinkProp(m_d.m_hitEvent, HasHitEvent);
   LinkProp(m_d.m_collidable, Collidable);
   LinkProp(m_d.m_szSurface, Surface);
   LinkProp(m_d.m_force, Force);
   LinkProp(m_d.m_scatter, Scatter);
   LinkProp(m_d.m_reflectionEnabled, ReflectionEnabled);
   LinkProp(m_timerEnabled, TimerEnabled);
   LinkProp(m_timerInterval, TimerInterval);
#undef LinkProp
}

STDMETHODIMP Bumper::InterfaceSupportsErrorInfo(REFIID riid)
{
   static const IID* arr[] =
   {
      &IID_IBumper,
   };

   for (size_t i = 0; i < std::size(arr); i++)
      if (InlineIsEqualGUID(*arr[i], riid))
         return S_OK;

   return S_FALSE;
}

#pragma region Physics

void Bumper::PhysicSetup(PhysicsEngine* physics, const bool isUI)
{
   if (!isUI && GetReferenceSpace() != PartGroupData::SpaceReference::Playfield)
      return;

   const float height = m_ptable->GetSurfaceHeight(m_d.m_szSurface, m_d.m_vCenter.x, m_d.m_vCenter.y);
   if (isUI)
   {
      // The UI quadtree is a single quadtree in the playfield space: the UI collider bakes the part's reference space transform
      const Matrix3D uiSpace = m_ptable->GetSceneLayout().GetSpaceToPlayfieldTransform(GetReferenceSpace()).m_transform;
      m_baseHeight = height;
      m_fullMatrix = Matrix3D::MatrixRotateZ(ANGTORAD(m_d.m_orientation));
      const auto createMesh = [this](bool BumperData::* visibleField, const unsigned int vertexCount, const WORD* indices, const unsigned int indexCount,
         void (Bumper::*generate)(Vertex3D_NoTex2*) const)
      {
         vector<Vertex3D_NoTex2> generated(vertexCount);
         (this->*generate)(generated.data());
         BumperUIHitObject::PartMesh mesh;
         mesh.visibleField = visibleField;
         mesh.vertices.reserve(vertexCount);
         for (const Vertex3D_NoTex2& vertex : generated)
            mesh.vertices.emplace_back(vertex.x, vertex.y, vertex.z);
         mesh.indices.assign(indices, indices + indexCount);
         return mesh;
      };
      vector<BumperUIHitObject::PartMesh> parts;
      parts.push_back(createMesh(&BumperData::m_baseVisible, bumperBaseNumVertices, bumperBaseIndices, bumperBaseNumIndices, &Bumper::GenerateBaseMesh));
      parts.push_back(createMesh(&BumperData::m_capVisible, bumperCapNumVertices, bumperCapIndices, bumperCapNumIndices, &Bumper::GenerateCapMesh));
      parts.push_back(createMesh(&BumperData::m_ringVisible, bumperRingNumVertices, bumperRingIndices, bumperRingNumIndices, &Bumper::GenerateRingMesh));
      parts.push_back(createMesh(&BumperData::m_skirtVisible, bumperSocketNumVertices, bumperSocketIndices, bumperSocketNumIndices, &Bumper::GenerateSocketMesh));
      HitObject *const picker = new BumperUIHitObject(this, uiSpace, m_d.m_vCenter, m_d.m_radius, height, height + m_d.m_heightScale, std::move(parts));
      AddHitObject(physics, picker, isUI);
   }
   else
   {
      BumperHitCircle *const phitcircle = new BumperHitCircle(this, m_d.m_vCenter, m_d.m_radius, height, height + m_d.m_heightScale);
      phitcircle->m_bumperanim_hitEvent = m_d.m_hitEvent;
      phitcircle->m_enabled = m_d.m_collidable;
      phitcircle->m_scatter = ANGTORAD(m_d.m_scatter);
      m_pbumperhitcircle = phitcircle;
      AddHitObject(physics, phitcircle, isUI);
   }
}

void Bumper::PhysicRelease(PhysicsEngine* physics, const bool isUI)
{
   ReleaseHitObjects(isUI);
   if (!isUI)
      m_pbumperhitcircle = nullptr;
}

#pragma endregion


#pragma region Rendering

void Bumper::RenderSetup(Renderer *renderer)
{
   assert(m_renderer == nullptr);
   m_renderer = renderer;

   m_baseHeight = m_ptable->GetSurfaceHeight(m_d.m_szSurface, m_d.m_vCenter.x, m_d.m_vCenter.y);

   m_fullMatrix = Matrix3D::MatrixRotateZ(ANGTORAD(m_d.m_orientation));
   // We always create all render data to support live editor
   //if (m_d.m_baseVisible)
   {
      m_baseTexture.reset(Texture::CreateFromFile(g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Assets, "BumperBase.webp")));
      std::shared_ptr<IndexBuffer> baseIndexBuffer = std::make_shared<IndexBuffer>(m_renderer->m_renderDevice, bumperBaseNumIndices, bumperBaseIndices);
      std::shared_ptr<VertexBuffer> baseVertexBuffer = std::make_shared<VertexBuffer>(m_renderer->m_renderDevice, bumperBaseNumVertices);
      Vertex3D_NoTex2 *buf;
      baseVertexBuffer->Lock(buf);
      GenerateBaseMesh(buf);
      baseVertexBuffer->Unlock();
      m_baseMeshBuffer = std::make_shared<MeshBuffer>(GetName() + ".Base", baseVertexBuffer, baseIndexBuffer, true);
   }

   //if (m_d.m_skirtVisible)
   {
      m_skirtTexture.reset(Texture::CreateFromFile(g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Assets, "BumperSkirt.webp")));
      // The skirt animation is applied through the object transform, so the vertex buffer holds the mesh in object space and is static
      std::shared_ptr<IndexBuffer> socketIndexBuffer = std::make_shared<IndexBuffer>(m_renderer->m_renderDevice, bumperSocketNumIndices, bumperSocketIndices);
      std::shared_ptr<VertexBuffer> socketVertexBuffer = std::make_shared<VertexBuffer>(m_renderer->m_renderDevice, bumperSocketNumVertices, (float *)bumperSocket);
      m_socketMeshBuffer = std::make_shared<MeshBuffer>(GetName() + ".Socket"s, socketVertexBuffer, socketIndexBuffer, true);
   }

   //if (m_d.m_ringVisible)
   {
      m_ringTexture.reset(Texture::CreateFromFile(g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Assets, "BumperRing.webp")));
      std::shared_ptr<IndexBuffer> ringIndexBuffer = std::make_shared<IndexBuffer>(m_renderer->m_renderDevice, bumperRingNumIndices, bumperRingIndices);
      // The ring animation is applied through the object transform, so the vertex buffer is static
      std::shared_ptr<VertexBuffer> ringVertexBuffer = std::make_shared<VertexBuffer>(m_renderer->m_renderDevice, bumperRingNumVertices, nullptr);
      m_ringVertices = new Vertex3D_NoTex2[bumperRingNumVertices];
      GenerateRingMesh(m_ringVertices);
      Vertex3D_NoTex2 *buf;
      ringVertexBuffer->Lock(buf);
      memcpy(buf, m_ringVertices, bumperRingNumVertices * sizeof(Vertex3D_NoTex2));
      ringVertexBuffer->Unlock();
      m_ringMeshBuffer = std::make_shared<MeshBuffer>(GetName() + ".Ring"s, ringVertexBuffer, ringIndexBuffer, true);
   }

   //if (m_d.m_capVisible)
   {
      m_capTexture.reset(Texture::CreateFromFile(g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Assets, "BumperCap.webp")));
      std::shared_ptr<IndexBuffer> capIndexBuffer = std::make_shared<IndexBuffer>(m_renderer->m_renderDevice, bumperCapNumIndices, bumperCapIndices);
      std::shared_ptr<VertexBuffer> capVertexBuffer = std::make_shared<VertexBuffer>(m_renderer->m_renderDevice, bumperCapNumVertices);
      Vertex3D_NoTex2 *buf;
      capVertexBuffer->Lock(buf);
      GenerateCapMesh(buf);
      capVertexBuffer->Unlock();
      m_capMeshBuffer = std::make_shared<MeshBuffer>(GetName() + ".Cap"s, capVertexBuffer, capIndexBuffer, true);
   }
}

void Bumper::RenderRelease()
{
   assert(m_renderer != nullptr);
   m_baseMeshBuffer = nullptr;
   m_ringMeshBuffer = nullptr;
   m_capMeshBuffer = nullptr;
   m_socketMeshBuffer = nullptr;
   m_baseEdgeBuffer = nullptr;
   m_ringEdgeBuffer = nullptr;
   m_capEdgeBuffer = nullptr;
   m_socketEdgeBuffer = nullptr;
   delete[] m_ringVertices;
   m_ringVertices = nullptr;
   if (m_baseTexture)
      m_renderer->m_renderDevice->m_texMan.UnloadTexture(m_baseTexture.get());
   m_baseTexture = nullptr;
   if (m_ringTexture)
      m_renderer->m_renderDevice->m_texMan.UnloadTexture(m_ringTexture.get());
   m_ringTexture = nullptr;
   if (m_capTexture)
      m_renderer->m_renderDevice->m_texMan.UnloadTexture(m_capTexture.get());
   m_capTexture = nullptr;
   if (m_skirtTexture)
      m_renderer->m_renderDevice->m_texMan.UnloadTexture(m_skirtTexture.get());
   m_skirtTexture = nullptr;

   m_renderer = nullptr;
}

void Bumper::Render(const unsigned int renderMask)
{
   assert(m_renderer != nullptr);
   assert(!m_desktopBackdrop);
   const bool isStaticOnly = renderMask & Renderer::STATIC_ONLY;
   const bool isDynamicOnly = renderMask & Renderer::DYNAMIC_ONLY;
   const bool isReflectionPass = renderMask & Renderer::REFLECTION_PASS;
   const bool isUIPass = renderMask & Renderer::UI_EDGES || renderMask & Renderer::UI_FILL;
   TRACE_FUNCTION();

   if (isReflectionPass && !m_d.m_reflectionEnabled)
      return;

   const Vertex3Ds pos(m_d.m_vCenter.x, m_d.m_vCenter.y, m_baseHeight);

   if (m_d.m_baseVisible)
   {
      RenderMeshDesc base;
      base.mesh = m_baseMeshBuffer;
      base.indexCount = bumperBaseNumIndices;
      base.sortCenter = pos;
      base.uiEdgeMesh = &m_baseEdgeBuffer;
      base.edgeMode = UIEdgeMode::TriWire;
      base.edgeTriIndices = bumperBaseIndices;
      base.edgeTriCount = bumperBaseNumIndices;
      base.edgeTriIndices16 = true;

      VisualMaterial material;
      const Material *const mat = isUIPass ? nullptr : m_ptable->GetMaterial(m_d.m_szBaseMaterial);
      if (isUIPass || (!mat->m_bOpacityActive && !isDynamicOnly) || (mat->m_bOpacityActive && !isStaticOnly))
      {
         if (!isUIPass)
         {
            m_renderer->m_renderDevice->ResetRenderState();
            if (mat->m_bOpacityActive)
               m_renderer->m_renderDevice->SetRenderState(RenderState::CULLMODE, RenderState::CULL_NONE);
            material.material = mat;
            material.image = m_baseTexture.get();
            material.hasTextureAlpha = material.image != nullptr && !material.image->IsOpaque();
         }
         m_renderer->RenderMesh(renderMask, base, material);
      }
   }

   if (m_d.m_capVisible)
   {
      RenderMeshDesc cap;
      cap.mesh = m_capMeshBuffer;
      cap.indexCount = bumperCapNumIndices;
      cap.sortCenter = pos;
      cap.uiEdgeMesh = &m_capEdgeBuffer;
      cap.edgeMode = UIEdgeMode::TriWire;
      cap.edgeTriIndices = bumperCapIndices;
      cap.edgeTriCount = bumperCapNumIndices;
      cap.edgeTriIndices16 = true;

      VisualMaterial material;
      const Material *const mat = isUIPass ? nullptr : m_ptable->GetMaterial(m_d.m_szCapMaterial);
      if (isUIPass || (!mat->m_bOpacityActive && !isDynamicOnly) || (mat->m_bOpacityActive && !isStaticOnly))
      {
         if (!isUIPass)
         {
            m_renderer->m_renderDevice->ResetRenderState();
            if (mat->m_bOpacityActive)
               m_renderer->m_renderDevice->SetRenderState(RenderState::CULLMODE, RenderState::CULL_NONE);
            material.material = mat;
            material.image = m_capTexture.get();
            material.hasTextureAlpha = material.image != nullptr && !material.image->IsOpaque();
         }
         m_renderer->RenderMesh(renderMask, cap, material);
      }
   }

   if (m_d.m_ringVisible && !isStaticOnly)
   {
      const float ringAnimOffset = m_pbumperhitcircle->m_bumperanim_ringAnimOffset;
      const Matrix3D ringMatrix = Matrix3D::MatrixTranslate(0.f, 0.f, ringAnimOffset);

      RenderMeshDesc ring;
      ring.mesh = m_ringMeshBuffer;
      ring.indexCount = bumperRingNumIndices;
      ring.sortCenter.Set(m_d.m_vCenter.x, m_d.m_vCenter.y, m_baseHeight + ringAnimOffset);
      ring.transform = &ringMatrix;
      ring.uiEdgeMesh = &m_ringEdgeBuffer;
      ring.edgeMode = UIEdgeMode::TriWire;
      ring.edgeTriIndices = bumperRingIndices;
      ring.edgeTriCount = bumperRingNumIndices;
      ring.edgeTriIndices16 = true;

      Material ringMaterial;
      VisualMaterial material;
      if (!isUIPass)
      {
         if (m_d.m_szRingMaterial[0] != '\0')
         {
            ringMaterial = *(m_ptable->GetMaterial(m_d.m_szRingMaterial));
         }
         else
         {
            ringMaterial.m_cBase = 0xFFFFFFFF; //!! set properly
            ringMaterial.m_cGlossy = 0;
            ringMaterial.m_type = Material::MaterialType::METAL;
         }
         m_renderer->m_renderDevice->ResetRenderState();
         material.material = &ringMaterial;
         material.image = m_ringTexture.get();
         material.hasTextureAlpha = material.image != nullptr && !material.image->IsOpaque();
      }
      m_renderer->RenderMesh(renderMask, ring, material);
   }

   if (m_d.m_skirtVisible && !isStaticOnly)
   {
      // Skirt tilt from the last hit is applied through the object transform (see UpdateSkirt)
      const Matrix3D socketMatrix = ((Matrix3D::MatrixRotateZ(ANGTORAD(m_d.m_orientation)) * Matrix3D::MatrixRotateY(ANGTORAD(m_roty))) * Matrix3D::MatrixRotateX(ANGTORAD(m_rotx)))
         * Matrix3D::MatrixScale(m_d.m_radius, m_d.m_radius, m_d.m_heightScale) * Matrix3D::MatrixTranslate(m_d.m_vCenter.x, m_d.m_vCenter.y, m_baseHeight + 5.0f);

      RenderMeshDesc socket;
      socket.mesh = m_socketMeshBuffer;
      socket.indexCount = bumperSocketNumIndices;
      socket.sortCenter.Set(m_d.m_vCenter.x, m_d.m_vCenter.y, m_baseHeight + 5.0f);
      socket.transform = &socketMatrix;
      socket.uiEdgeMesh = &m_socketEdgeBuffer;
      socket.edgeMode = UIEdgeMode::TriWire;
      socket.edgeTriIndices = bumperSocketIndices;
      socket.edgeTriCount = bumperSocketNumIndices;
      socket.edgeTriIndices16 = true;

      VisualMaterial material;
      if (!isUIPass)
      {
         const Material *const mat = m_ptable->GetMaterial(m_d.m_szSkirtMaterial);
         m_renderer->m_renderDevice->ResetRenderState();
         if (mat->m_bOpacityActive)
            m_renderer->m_renderDevice->SetRenderState(RenderState::CULLMODE, RenderState::CULL_NONE);
         material.material = mat;
         material.image = m_skirtTexture.get();
         material.hasTextureAlpha = material.image != nullptr && !material.image->IsOpaque();
      }
      m_renderer->RenderMesh(renderMask, socket, material);
   }
}

void Bumper::UpdateSkirt(const bool doCalculation)
{
   if (m_socketMeshBuffer == nullptr)
      return;

   constexpr float SKIRT_TILT = 5.0f;

   m_rotx = 0.0f;
   m_roty = 0.0f;

   if (doCalculation)
   {
      const float hitx = m_pbumperhitcircle->m_bumperanim_hitBallPosition.x;
      const float hity = m_pbumperhitcircle->m_bumperanim_hitBallPosition.y;
      float dy = fabsf(hity - m_d.m_vCenter.y);
      if (dy == 0.0f)
         dy = 0.000001f;
      const float dx = fabsf(hitx - m_d.m_vCenter.x);
      const float skirtA = atanf(dx / dy);
      m_rotx = cosf(skirtA)*SKIRT_TILT;
      m_roty = sinf(skirtA)*SKIRT_TILT;
      if (m_d.m_vCenter.y < hity)
         m_rotx = -m_rotx;
      if (m_d.m_vCenter.x > hitx)
         m_roty = -m_roty;
   }
}

void Bumper::ExportMesh(ObjLoader& loader)
{
   const string& name = m_name;

   m_baseHeight = m_ptable->GetSurfaceHeight(m_d.m_szSurface, m_d.m_vCenter.x, m_d.m_vCenter.y);
   m_fullMatrix = Matrix3D::MatrixRotateZ(ANGTORAD(m_d.m_orientation));

   if (m_d.m_baseVisible)
   {
      const string subObjName = name + "Base";
      loader.WriteObjectName(subObjName);

      Vertex3D_NoTex2* base = new Vertex3D_NoTex2[bumperBaseNumVertices];
      GenerateBaseMesh(base);
      loader.WriteVertexInfo(base, bumperBaseNumVertices);
      const Material * const mat = m_ptable->GetMaterial(m_d.m_szBaseMaterial);
      loader.WriteMaterial(m_d.m_szBaseMaterial, string(), mat);
      loader.UseTexture(m_d.m_szBaseMaterial);
      loader.WriteFaceInfoList(bumperBaseIndices, bumperBaseNumIndices);
      loader.UpdateFaceOffset(bumperBaseNumVertices);
      delete[] base;
   }
   if (m_d.m_ringVisible)
   {
      const string subObjName = name + "Ring";
      loader.WriteObjectName(subObjName);

      Vertex3D_NoTex2* const ring = new Vertex3D_NoTex2[bumperRingNumVertices];
      GenerateRingMesh(ring);
      loader.WriteVertexInfo(ring, bumperRingNumVertices);
      loader.WriteFaceInfoList(bumperRingIndices, bumperRingNumIndices);
      loader.UpdateFaceOffset(bumperRingNumVertices);
      delete[] ring;
   }
   if (m_d.m_skirtVisible)
   {
      const string subObjName = name + "Skirt";
      loader.WriteObjectName(subObjName);

      Vertex3D_NoTex2* const socket = new Vertex3D_NoTex2[bumperSocketNumVertices];
      GenerateSocketMesh(socket);
      loader.WriteVertexInfo(socket, bumperSocketNumVertices);
      const Material * const mat = m_ptable->GetMaterial(m_d.m_szSkirtMaterial);
      loader.WriteMaterial(m_d.m_szSkirtMaterial, string(), mat);
      loader.UseTexture(m_d.m_szSkirtMaterial);
      loader.WriteFaceInfoList(bumperSocketIndices, bumperSocketNumIndices);
      loader.UpdateFaceOffset(bumperSocketNumVertices);
      delete[] socket;
   }
   if (m_d.m_capVisible)
   {
      const string subObjName = name + "Cap";
      loader.WriteObjectName(subObjName);

      Vertex3D_NoTex2* const cap = new Vertex3D_NoTex2[bumperCapNumVertices];
      GenerateCapMesh(cap);
      loader.WriteVertexInfo(cap, bumperCapNumVertices);
      const Material * const mat = m_ptable->GetMaterial(m_d.m_szCapMaterial);
      loader.WriteMaterial(m_d.m_szCapMaterial, string(), mat);
      loader.UseTexture(m_d.m_szCapMaterial);
      loader.WriteFaceInfoList(bumperCapIndices, bumperCapNumIndices);
      loader.UpdateFaceOffset(bumperCapNumVertices);
      delete[] cap;
   }
}

// Ported at: VisualPinball.Engine/VPT/Bumper/BumperMeshGenerator.cs

void Bumper::GenerateBaseMesh(Vertex3D_NoTex2 *buf) const
{
   const float scalexy = m_d.m_radius;
   for (unsigned int i = 0; i < bumperBaseNumVertices; i++)
   {
      Vertex3Ds vert = m_fullMatrix * Vertex3Ds{bumperBase[i].x, bumperBase[i].y, bumperBase[i].z};
      buf[i].x = vert.x*scalexy + m_d.m_vCenter.x;
      buf[i].y = vert.y*scalexy + m_d.m_vCenter.y;
      buf[i].z = vert.z*m_d.m_heightScale + m_baseHeight;

      vert = Vertex3Ds(bumperBase[i].nx, bumperBase[i].ny, bumperBase[i].nz);
      vert = m_fullMatrix.MultiplyVectorNoTranslate(vert);
      buf[i].nx = vert.x;
      buf[i].ny = vert.y;
      buf[i].nz = vert.z;
      buf[i].tu = bumperBase[i].tu;
      buf[i].tv = bumperBase[i].tv;
   }
}

void Bumper::GenerateSocketMesh(Vertex3D_NoTex2 *buf) const
{
   const float scalexy = m_d.m_radius;

   for (unsigned int i = 0; i < bumperSocketNumVertices; i++)
   {
      Vertex3Ds vert = m_fullMatrix * Vertex3Ds{bumperSocket[i].x, bumperSocket[i].y, bumperSocket[i].z};
      buf[i].x = vert.x*scalexy + m_d.m_vCenter.x;
      buf[i].y = vert.y*scalexy + m_d.m_vCenter.y;
      buf[i].z = vert.z*m_d.m_heightScale + (m_baseHeight+5.0f);

      vert = Vertex3Ds(bumperSocket[i].nx, bumperSocket[i].ny, bumperSocket[i].nz);
      vert = m_fullMatrix.MultiplyVectorNoTranslate(vert);
      buf[i].nx = vert.x;
      buf[i].ny = vert.y;
      buf[i].nz = vert.z;
      buf[i].tu = bumperSocket[i].tu;
      buf[i].tv = bumperSocket[i].tv;
   }
}

void Bumper::GenerateRingMesh(Vertex3D_NoTex2 *buf) const
{
   const float scalexy = m_d.m_radius;

   for (unsigned int i = 0; i < bumperRingNumVertices; i++)
   {
      Vertex3Ds vert = m_fullMatrix * Vertex3Ds{bumperRing[i].x, bumperRing[i].y, bumperRing[i].z};
      buf[i].x = vert.x*scalexy + m_d.m_vCenter.x;
      buf[i].y = vert.y*scalexy + m_d.m_vCenter.y;
      buf[i].z = vert.z*m_d.m_heightScale + m_baseHeight;

      vert = Vertex3Ds(bumperRing[i].nx, bumperRing[i].ny, bumperRing[i].nz);
      vert = m_fullMatrix.MultiplyVectorNoTranslate(vert);
      buf[i].nx = vert.x;
      buf[i].ny = vert.y;
      buf[i].nz = vert.z;
      buf[i].tu = bumperRing[i].tu;
      buf[i].tv = bumperRing[i].tv;
   }
}

void Bumper::GenerateCapMesh(Vertex3D_NoTex2 *buf) const
{
   const float scalexy = m_d.m_radius*2.0f;

   for (unsigned int i = 0; i < bumperCapNumVertices; i++)
   {
      Vertex3Ds vert = m_fullMatrix * Vertex3Ds{bumperCap[i].x, bumperCap[i].y, bumperCap[i].z};
      buf[i].x = vert.x*scalexy + m_d.m_vCenter.x;
      buf[i].y = vert.y*scalexy + m_d.m_vCenter.y;
      buf[i].z = vert.z*m_d.m_heightScale + (m_d.m_heightScale + m_baseHeight);

      vert = Vertex3Ds(bumperCap[i].nx, bumperCap[i].ny, bumperCap[i].nz);
      vert = m_fullMatrix.MultiplyVectorNoTranslate(vert);
      buf[i].nx = vert.x;
      buf[i].ny = vert.y;
      buf[i].nz = vert.z;
      buf[i].tu = bumperCap[i].tu;
      buf[i].tv = bumperCap[i].tv;
   }
}

void Bumper::UpdateAnimation(const float diff_time_msec)
{
   if (m_pbumperhitcircle->m_bumperanim_hitEvent)
      g_pplayer->m_pininput.PlayBumperRumble();

   const int state = m_pbumperhitcircle->m_bumperanim_hitEvent ? 1 : 0; // 0 = not hit, 1 = hit
   m_pbumperhitcircle->m_bumperanim_hitEvent = false;

   // Ring animation
   {
      const float limit = m_d.m_ringDropOffset + (m_d.m_heightScale * 0.5f);

      if (state == 1)
      {
         m_ringAnimate = true;
         m_ringDown = true;
      }

      if (m_ringAnimate)
      {
         float step = m_d.m_ringSpeed;
         if (m_ringDown)
            step = -step;
         m_pbumperhitcircle->m_bumperanim_ringAnimOffset += step * diff_time_msec;
         if (m_ringDown)
         {
            if (m_pbumperhitcircle->m_bumperanim_ringAnimOffset <= -limit)
            {
               m_pbumperhitcircle->m_bumperanim_ringAnimOffset = -limit;
               m_ringDown = false;
            }
         }
         else
         {
            if (m_pbumperhitcircle->m_bumperanim_ringAnimOffset >= 0.0f)
            {
               m_pbumperhitcircle->m_bumperanim_ringAnimOffset = 0.0f;
               m_ringAnimate = false;
            }
         }

         FireGroupEvent(DISPID_AnimateEvents_Animate);
      }
   }

   // Skirt animation
   {
      if (m_enableSkirtAnimation)
      {
         if (state == 1)
         {
              m_doSkirtAnimation = true;
              UpdateSkirt(true);
              m_skirtCounter = 0.0f;
         }
         if (m_doSkirtAnimation)
         {
              m_skirtCounter += /*1.0f**/ diff_time_msec;
              if (m_skirtCounter > 160.0f)
              {
                  m_doSkirtAnimation = false;
                  UpdateSkirt(false);
              }
              FireGroupEvent(DISPID_AnimateEvents_Animate);
         }
      }
      else if (m_updateSkirt) // do a single update if the animation was turned off via script
      {
         m_updateSkirt = false;
         UpdateSkirt(false);
         FireGroupEvent(DISPID_AnimateEvents_Animate);
      }
   }
}

#pragma endregion


void Bumper::Translate(const Vertex2D &offset)
{
   m_d.m_vCenter.x += offset.x;
   m_d.m_vCenter.y += offset.y;
}

Vertex2D Bumper::GetCenter() const
{
   return m_d.m_vCenter;
}

void Bumper::Save(IObjectWriter& writer, const bool saveForUndo)
{
   writer.WriteVector2(FID(VCEN), m_d.m_vCenter);
   writer.WriteFloat(FID(RADI), m_d.m_radius);
   writer.WriteBool(FID(TMON), m_timerEnabled);
   writer.WriteInt(FID(TMIN), m_timerInterval);
   writer.WriteFloat(FID(THRS), m_d.m_threshold);
   writer.WriteFloat(FID(FORC), m_d.m_force);
   writer.WriteFloat(FID(BSCT), m_d.m_scatter);
   writer.WriteFloat(FID(HISC), m_d.m_heightScale);
   writer.WriteFloat(FID(RISP), m_d.m_ringSpeed);
   writer.WriteFloat(FID(ORIN), m_d.m_orientation);
   writer.WriteFloat(FID(RDLI), m_d.m_ringDropOffset);
   writer.WriteString(FID(MATR), m_d.m_szCapMaterial);
   writer.WriteString(FID(BAMA), m_d.m_szBaseMaterial);
   writer.WriteString(FID(SKMA), m_d.m_szSkirtMaterial);
   writer.WriteString(FID(RIMA), m_d.m_szRingMaterial);
   writer.WriteString(FID(SURF), m_d.m_szSurface);
   writer.WriteWideString(FID(NAME), MakeWString(m_name));

   writer.WriteBool(FID(CAVI), m_d.m_capVisible);
   writer.WriteBool(FID(BSVS), m_d.m_baseVisible);
   writer.WriteBool(FID(RIVS), m_d.m_ringVisible);
   writer.WriteBool(FID(SKVS), m_d.m_skirtVisible);
   writer.WriteBool(FID(HAHE), m_d.m_hitEvent);
   writer.WriteBool(FID(COLI), m_d.m_collidable);
   writer.WriteBool(FID(REEN), m_d.m_reflectionEnabled);

   SaveSharedEditableFields(writer);

   writer.EndObject();
}


void Bumper::Load(IObjectReader& reader)
{
   SetDefaults(false);
   reader.AsObject(
      [this](int tag, IObjectReader& reader)
      {
         switch (tag)
         {
         case FID(PIID): reader.AsInt(); break;
         case FID(VCEN): m_d.m_vCenter = reader.AsVector2(); break;
         case FID(RADI): m_d.m_radius = reader.AsFloat(); break;
         case FID(MATR): m_d.m_szCapMaterial = reader.AsString(); break;
         case FID(RIMA): m_d.m_szRingMaterial = reader.AsString(); break;
         case FID(BAMA): m_d.m_szBaseMaterial = reader.AsString(); break;
         case FID(SKMA): m_d.m_szSkirtMaterial = reader.AsString(); break;
         case FID(TMON): m_timerEnabled = reader.AsBool(); break;
         case FID(TMIN): m_timerInterval = reader.AsInt(); break;
         case FID(THRS): m_d.m_threshold = reader.AsFloat(); break;
         case FID(FORC): m_d.m_force = reader.AsFloat(); break;
         case FID(BSCT): m_d.m_scatter = reader.AsFloat(); break;
         case FID(HISC): m_d.m_heightScale = reader.AsFloat(); break;
         case FID(RISP): m_d.m_ringSpeed = reader.AsFloat(); break;
         case FID(ORIN): m_d.m_orientation = reader.AsFloat(); break;
         case FID(RDLI): m_d.m_ringDropOffset = reader.AsFloat(); break;
         case FID(SURF): m_d.m_szSurface = reader.AsString(); break;
         case FID(NAME): m_name = MakeString(reader.AsWideString()); break;
         case FID(BVIS):
         {
            // backwards compatibility when loading old VP9 tables
            bool value;
            value = reader.AsBool();
            m_d.m_capVisible = value;
            m_d.m_baseVisible = value;
            m_d.m_ringVisible = value;
            m_d.m_skirtVisible = value;
            break;
         }
         case FID(CAVI): m_d.m_capVisible = reader.AsBool(); break;
         case FID(HAHE): m_d.m_hitEvent = reader.AsBool(); break;
         case FID(COLI): m_d.m_collidable = reader.AsBool(); break;
         case FID(BSVS):
         {
            m_d.m_baseVisible = reader.AsBool();
            // backwards compatibilty with pre 10.2 tables
            m_d.m_ringVisible = m_d.m_baseVisible;
            m_d.m_skirtVisible = m_d.m_baseVisible;
            break;
         }
         case FID(RIVS): m_d.m_ringVisible = reader.AsBool(); break;
         case FID(SKVS): m_d.m_skirtVisible = reader.AsBool(); break;
         case FID(REEN): m_d.m_reflectionEnabled = reader.AsBool(); break;
         default: LoadSharedEditableField(tag, reader); break;
         }
         return true;
      });
}

STDMETHODIMP Bumper::get_Radius(float *pVal)
{
   *pVal = m_d.m_radius;
   return S_OK;
}

STDMETHODIMP Bumper::put_Radius(float newVal)
{
   m_d.m_radius = newVal;
   return S_OK;
}

STDMETHODIMP Bumper::get_Force(float *pVal)
{
   *pVal = m_d.m_force;
   return S_OK;
}

STDMETHODIMP Bumper::put_Force(float newVal)
{
   m_d.m_force = newVal;
   return S_OK;
}

STDMETHODIMP Bumper::get_Scatter(float *pVal)
{
   *pVal = m_d.m_scatter;
   return S_OK;
}

STDMETHODIMP Bumper::put_Scatter(float newVal)
{
   /*if (m_pbumperhitcircle)
     m_pbumperhitcircle->m_scatter = ANGTORAD(m_d.m_scatter);
   else*/
     m_d.m_scatter = newVal;

   return S_OK;
}

STDMETHODIMP Bumper::get_HeightScale(float *pVal)
{
   *pVal = m_d.m_heightScale;
   return S_OK;
}

STDMETHODIMP Bumper::put_HeightScale(float newVal)
{
   m_d.m_heightScale = newVal;
   return S_OK;
}

STDMETHODIMP Bumper::get_RingSpeed(float *pVal)
{
   *pVal = m_d.m_ringSpeed;
   return S_OK;
}

STDMETHODIMP Bumper::put_RingSpeed(float newVal)
{
   m_d.m_ringSpeed = newVal;
   return S_OK;
}

STDMETHODIMP Bumper::get_RingDropOffset(float *pVal)
{
   *pVal = m_d.m_ringDropOffset;
   return S_OK;
}

STDMETHODIMP Bumper::put_RingDropOffset(float newVal)
{
   m_d.m_ringDropOffset = newVal;
   return S_OK;
}

STDMETHODIMP Bumper::get_CurrentRingOffset(float *pVal)
{
   *pVal = m_pbumperhitcircle->m_bumperanim_ringAnimOffset;
   return S_OK;
}

STDMETHODIMP Bumper::get_Orientation(float *pVal)
{
   *pVal = m_d.m_orientation;
   return S_OK;
}

STDMETHODIMP Bumper::put_Orientation(float newVal)
{
   m_d.m_orientation = newVal;
   return S_OK;
}

STDMETHODIMP Bumper::get_Threshold(float *pVal)
{
   *pVal = m_d.m_threshold;
   return S_OK;
}

STDMETHODIMP Bumper::put_Threshold(float newVal)
{
   m_d.m_threshold = newVal;
   return S_OK;
}

STDMETHODIMP Bumper::get_CapMaterial(BSTR *pVal)
{
   *pVal = MakeWideBSTR(m_d.m_szCapMaterial);
   return S_OK;
}

STDMETHODIMP Bumper::put_CapMaterial(BSTR newVal)
{
   m_d.m_szCapMaterial = MakeString(newVal);
   return S_OK;
}

STDMETHODIMP Bumper::get_RingMaterial(BSTR *pVal)
{
   *pVal = MakeWideBSTR(m_d.m_szRingMaterial);
   return S_OK;
}

STDMETHODIMP Bumper::put_RingMaterial(BSTR newVal)
{
   m_d.m_szRingMaterial = MakeString(newVal);
   return S_OK;
}

STDMETHODIMP Bumper::get_BaseMaterial(BSTR *pVal)
{
   *pVal = MakeWideBSTR(m_d.m_szBaseMaterial);
   return S_OK;
}

STDMETHODIMP Bumper::put_BaseMaterial(BSTR newVal)
{
   m_d.m_szBaseMaterial = MakeString(newVal);
   return S_OK;
}

STDMETHODIMP Bumper::get_SkirtMaterial(BSTR *pVal)
{
   *pVal = MakeWideBSTR(m_d.m_szSkirtMaterial);
   return S_OK;
}

STDMETHODIMP Bumper::put_SkirtMaterial(BSTR newVal)
{
   m_d.m_szSkirtMaterial = MakeString(newVal);
   return S_OK;
}

STDMETHODIMP Bumper::get_X(float *pVal)
{
   *pVal = m_d.m_vCenter.x;
   return S_OK;
}

STDMETHODIMP Bumper::put_X(float newVal)
{
   m_d.m_vCenter.x = newVal;
   return S_OK;
}

STDMETHODIMP Bumper::get_Y(float *pVal)
{
   *pVal = m_d.m_vCenter.y;
   return S_OK;
}

STDMETHODIMP Bumper::put_Y(float newVal)
{
   m_d.m_vCenter.y = newVal;
   return S_OK;
}

STDMETHODIMP Bumper::get_Surface(BSTR *pVal)
{
   *pVal = MakeWideBSTR(m_d.m_szSurface);
   return S_OK;
}

STDMETHODIMP Bumper::put_Surface(BSTR newVal)
{
   m_d.m_szSurface = MakeString(newVal);
   return S_OK;
}

STDMETHODIMP Bumper::get_HasHitEvent(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_d.m_hitEvent);
   return S_OK;
}

STDMETHODIMP Bumper::put_HasHitEvent(VARIANT_BOOL newVal)
{
   m_d.m_hitEvent = VBTOb(newVal);
   return S_OK;
}

STDMETHODIMP Bumper::get_Collidable(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_d.m_collidable);
   return S_OK;
}

STDMETHODIMP Bumper::put_Collidable(VARIANT_BOOL newVal)
{
   m_d.m_collidable = VBTOb(newVal);
   if (m_pbumperhitcircle)
      m_pbumperhitcircle->m_enabled = m_d.m_collidable;

   return S_OK;
}

STDMETHODIMP Bumper::get_CapVisible(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_d.m_capVisible);
   return S_OK;
}

STDMETHODIMP Bumper::put_CapVisible(VARIANT_BOOL newVal)
{
   m_d.m_capVisible = VBTOb(newVal);
   return S_OK;
}

STDMETHODIMP Bumper::get_BaseVisible(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_d.m_baseVisible);
   return S_OK;
}

STDMETHODIMP Bumper::put_BaseVisible(VARIANT_BOOL newVal)
{
   m_d.m_baseVisible = VBTOb(newVal);
   return S_OK;
}

STDMETHODIMP Bumper::get_RingVisible(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_d.m_ringVisible);
   return S_OK;
}

STDMETHODIMP Bumper::put_RingVisible(VARIANT_BOOL newVal)
{
   m_d.m_ringVisible = VBTOb(newVal);
   return S_OK;
}

STDMETHODIMP Bumper::get_SkirtVisible(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_d.m_skirtVisible);
   return S_OK;
}

STDMETHODIMP Bumper::put_SkirtVisible(VARIANT_BOOL newVal)
{
   m_d.m_skirtVisible = VBTOb(newVal);
   return S_OK;
}

STDMETHODIMP Bumper::get_ReflectionEnabled(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_d.m_reflectionEnabled);
   return S_OK;
}

STDMETHODIMP Bumper::put_ReflectionEnabled(VARIANT_BOOL newVal)
{
   m_d.m_reflectionEnabled = VBTOb(newVal);
   return S_OK;
}

STDMETHODIMP Bumper::get_EnableSkirtAnimation(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_enableSkirtAnimation);
   return S_OK;
}

STDMETHODIMP Bumper::put_EnableSkirtAnimation(VARIANT_BOOL newVal)
{
   const bool val = VBTOb(newVal);
   if(m_enableSkirtAnimation != val)
   {
      if (!val)
         m_updateSkirt = true;
      m_enableSkirtAnimation = val;
   }

   return S_OK;
}

STDMETHODIMP Bumper::PlayHit()
{
   if ( m_pbumperhitcircle )
      m_pbumperhitcircle->m_bumperanim_hitEvent = true;

   return S_OK;
}

STDMETHODIMP Bumper::get_RotX(float *pVal)
{
   *pVal = m_rotx;
   return S_OK;
}

STDMETHODIMP Bumper::get_RotY(float *pVal)
{
   *pVal = m_roty;
   return S_OK;
}
