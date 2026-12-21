// license:GPLv3+

#include "core/stdafx.h"
#include "gate.h"

#include "imgui/imgui.h"

#include "core/VPApp.h"
#include "math/matrix.h"
#include "meshes/gateBracketMesh.h"
#include "meshes/gateLongPlateMesh.h"
#include "meshes/gatePlateMesh.h"
#include "meshes/gateWireMesh.h"
#include "meshes/gateWireRectangleMesh.h"
#include "parts/Collection.h"
#include "physics/collideex.h"
#include "physics/PhysicsEngine.h"
#include "renderer/IndexBuffer.h"
#include "renderer/Renderer.h"
#include "renderer/Shader.h"
#include "renderer/trace.h"
#include "renderer/VertexBuffer.h"
#include "utils/objloader.h"

namespace
{
void TransformMesh(const Matrix3D &transform, const Matrix3D &normalTransform, const Vertex3D_NoTex2 *inVerts, Vertex3D_NoTex2 *outVerts, const int count)
{
   transform.TransformPositions(inVerts, outVerts, count);
   normalTransform.TransformNormals(inVerts, outVerts, count);
   for (int i = 0; i < count; ++i)
   {
      outVerts[i].tu = inVerts[i].tu;
      outVerts[i].tv = inVerts[i].tv;
      Vertex3Ds normal(outVerts[i].nx, outVerts[i].ny, outVerts[i].nz);
      normal.NormalizeSafe();
      outVerts[i].nx = normal.x;
      outVerts[i].ny = normal.y;
      outVerts[i].nz = normal.z;
   }
}

class GateUIHitObject final : public HitObject
{
public:
   struct PartMesh
   {
      bool bracket;
      vector<Vertex3Ds> vertices;
      vector<WORD> indices;
   };

   GateUIHitObject(Gate *const gate, const Matrix3D &refToPlayfield, vector<PartMesh> &&parts, vector<Vertex3Ds> &&fallbackVertices)
      : HitObject(gate)
      , m_gate(gate)
      , m_refToPlayfield(refToPlayfield)
      , m_playfieldToRef(Matrix3D::MatrixInverse(refToPlayfield))
      , m_parts(std::move(parts))
      , m_fallbackVertices(std::move(fallbackVertices))
   {
   }

   float HitTest(const BallS &ball, const float dtime, CollisionEvent &coll) const override
   {
      if (!m_enabled)
         return -1.f;

      const Vertex3Ds rayPos = m_playfieldToRef * ball.m_pos;
      const Vertex3Ds rayDir = m_playfieldToRef.MultiplyVectorNoTranslate(ball.m_vel);
      static constexpr WORD fallbackIndices[] = { 0, 1, 2, 0, 2, 3 };
      float bestTime = FLT_MAX;
      Vertex3Ds bestNormal;
      if (!HasVisibleParts())
      {
         HitTriangles(m_fallbackVertices, fallbackIndices, std::size(fallbackIndices), rayPos, rayDir, dtime, bestTime, bestNormal);
      }
      else
      {
         for (const PartMesh &part : m_parts)
            if (IsPartVisible(part))
               HitTriangles(part.vertices, part.indices.data(), part.indices.size(), rayPos, rayDir, dtime, bestTime, bestNormal);
      }
      if (bestTime == FLT_MAX)
         return -1.f;
      Vertex3Ds normal = m_refToPlayfield.MultiplyVectorNoTranslate(bestNormal);
      normal.NormalizeSafe();
      coll.m_hitnormal = normal;
      coll.m_hitdistance = bestTime * rayDir.Length();
      coll.m_isContact = false;
      return bestTime;
   }

   int GetType() const override { return eGate; }
   void Collide(const CollisionEvent &) override { }

   void CalcHitBBox() override
   {
      m_hitBBox.Clear();
      for (const PartMesh &part : m_parts)
         for (const Vertex3Ds &v : part.vertices)
            ExtendBounds(m_refToPlayfield * v);
      for (const Vertex3Ds &v : m_fallbackVertices)
         ExtendBounds(m_refToPlayfield * v);
   }

   void DrawUI(std::function<Vertex2D(Vertex3Ds)> project, ImDrawList *drawList, bool fill) const override
   {
      if (!m_enabled)
         return;
      const ImU32 lineColor = ImGui::GetColorU32(ImGuiCol_PlotLines);
      const ImU32 fillColor = ImGui::GetColorU32(ImGuiCol_PlotHistogram);
      static constexpr WORD fallbackIndices[] = { 0, 1, 2, 0, 2, 3 };
      if (!HasVisibleParts())
      {
         DrawTriangles(project, drawList, fill, m_fallbackVertices, fallbackIndices, std::size(fallbackIndices), lineColor, fillColor);
         return;
      }
      for (const PartMesh &part : m_parts)
         if (IsPartVisible(part))
            DrawTriangles(project, drawList, fill, part.vertices, part.indices.data(), part.indices.size(), lineColor, fillColor);
   }

private:
   bool IsPartVisible(const PartMesh &part) const { return m_gate->m_d.m_visible && (!part.bracket || m_gate->m_d.m_showBracket); }

   bool HasVisibleParts() const
   {
      for (const PartMesh &part : m_parts)
         if (!part.indices.empty() && IsPartVisible(part))
            return true;
      return false;
   }

   static void HitTriangles(const vector<Vertex3Ds> &vertices, const WORD *const indices, const size_t indexCount, const Vertex3Ds &pos, const Vertex3Ds &dir, const float maxTime,
      float &bestTime, Vertex3Ds &bestNormal)
   {
      for (size_t i = 0; i + 2 < indexCount; i += 3)
      {
         const Vertex3Ds &v0 = vertices[indices[i]];
         const Vertex3Ds &v1 = vertices[indices[i + 1]];
         const Vertex3Ds &v2 = vertices[indices[i + 2]];
         float hitTime;
         Vertex3Ds hitNormal;
         if (RayTriangle(pos, dir, v0, v1, v2, min(maxTime, bestTime), hitTime, hitNormal))
         {
            bestTime = hitTime;
            bestNormal = hitNormal;
         }
      }
   }

   void DrawTriangles(std::function<Vertex2D(Vertex3Ds)> project, ImDrawList *drawList, const bool fill, const vector<Vertex3Ds> &vertices, const WORD *const indices,
      const size_t indexCount, const ImU32 lineColor, const ImU32 fillColor) const
   {
      for (size_t i = 0; i + 2 < indexCount; i += 3)
      {
         const Vertex2D p0 = project(m_refToPlayfield * vertices[indices[i]]);
         const Vertex2D p1 = project(m_refToPlayfield * vertices[indices[i + 1]]);
         const Vertex2D p2 = project(m_refToPlayfield * vertices[indices[i + 2]]);
         if (p0.x == FLT_MAX || p1.x == FLT_MAX || p2.x == FLT_MAX)
            continue;
         if (fill)
            drawList->AddTriangleFilled(ImVec2(p0.x, p0.y), ImVec2(p1.x, p1.y), ImVec2(p2.x, p2.y), fillColor);
         drawList->AddLine(ImVec2(p0.x, p0.y), ImVec2(p1.x, p1.y), lineColor);
         drawList->AddLine(ImVec2(p1.x, p1.y), ImVec2(p2.x, p2.y), lineColor);
         drawList->AddLine(ImVec2(p2.x, p2.y), ImVec2(p0.x, p0.y), lineColor);
      }
   }

   static bool RayTriangle(
      const Vertex3Ds &pos, const Vertex3Ds &dir, const Vertex3Ds &v0, const Vertex3Ds &v1, const Vertex3Ds &v2, const float maxTime, float &hitTime, Vertex3Ds &hitNormal)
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

   void ExtendBounds(const Vertex3Ds &v)
   {
      m_hitBBox.left = min(m_hitBBox.left, v.x);
      m_hitBBox.right = max(m_hitBBox.right, v.x);
      m_hitBBox.top = min(m_hitBBox.top, v.y);
      m_hitBBox.bottom = max(m_hitBBox.bottom, v.y);
      m_hitBBox.zlow = min(m_hitBBox.zlow, v.z);
      m_hitBBox.zhigh = max(m_hitBBox.zhigh, v.z);
   }

   Gate *const m_gate;
   const Matrix3D m_refToPlayfield;
   const Matrix3D m_playfieldToRef;
   const vector<PartMesh> m_parts;
   const vector<Vertex3Ds> m_fallbackVertices;
};
}

Gate::~Gate()
{
   assert(m_renderer == nullptr);
}

Gate *Gate::CopyForPlay() const
{
   STANDARD_EDITABLE_COPY_FOR_PLAY_IMPL(Gate)
   return dst;
}

Gate::WireMesh Gate::GetWireMesh(const GateType type)
{
   switch (type)
   {
   case GateWireRectangle: return { gateWireRectangleMesh, gateWireRectangleIndices, gateWireRectangleNumVertices, gateWireRectangleNumIndices, GateWireRectangle };
   case GateLongPlate: return { gateLongPlateMesh, gateLongPlateIndices, gateLongPlateVertices, gateLongPlateNumIndices, GateLongPlate };
   case GatePlate: return { gatePlateMesh, gatePlateIndices, gatePlateNumVertices, gatePlateNumIndices, GatePlate };
   case GateWireW: break;
   default: PLOGE << "Unknown gate type " << static_cast<int>(type) << ", using the wire mesh"; break;
   }
   return { gateWire, gateWireIndices, gateWireNumVertices, gateWireNumIndices, GateWireW };
}

float Gate::GetReferenceHeight(const GateType type)
{
   float halfSpan, depth, halfThick;
   HitGate::GetLaminaShape(type, halfSpan, depth, halfThick);
   return depth;
}

HRESULT Gate::Init(const float x, const float y, const bool fromMouseClick, const bool forPlay)
{
   SetDefaults(fromMouseClick);
   m_d.m_vCenter.x = x;
   m_d.m_vCenter.y = y;
   return S_OK;
}

#define LinkProp(field, prop) field = fromMouseClick ? g_settingsService.GetAppSettings().GetDefaultPropsGate_##prop() : Settings::GetDefaultPropsGate_##prop##_Default()
void Gate::SetDefaults(const bool fromMouseClick)
{
   LinkProp(m_d.m_length, Length);
   LinkProp(m_d.m_type, GateType);
   // Gates used to be uniformly scaled by their length: keep the same wire/plate height for new gates.
   m_d.m_heightScale = m_d.m_length * GetReferenceHeight(m_d.m_type);
   LinkProp(m_d.m_zOffset, Height);
   LinkProp(m_d.m_rotation, Rotation);
   LinkProp(m_d.m_showBracket, ShowBracket);
   LinkProp(m_d.m_collidable, Collidable);
   LinkProp(m_d.m_angleMin, AngleMin);
   LinkProp(m_d.m_angleMax, AngleMax);
   LinkProp(m_d.m_visible, Visible);
   LinkProp(m_d.m_szSurface, Surface);
   LinkProp(m_d.m_twoWay, TwoWay);
   LinkProp(m_d.m_reflectionEnabled, ReflectionEnabled);
   LinkProp(m_timerEnabled, TimerEnabled);
   LinkProp(m_timerInterval, TimerInterval);
   SetDefaultPhysics(fromMouseClick);
}

void Gate::SetDefaultPhysics(const bool fromMouseClick)
{
   LinkProp(m_d.m_elasticity, Elasticity);
   LinkProp(m_d.m_friction, Friction);
   LinkProp(m_d.m_scatter, Scatter);
   if (fromMouseClick)
   {
      LinkProp(m_d.m_damping, AntiFriction);
      LinkProp(m_d.m_gravityfactor, GravityFactor);
   }
   else
   {
      // Loading: the values of the fields an older file lacks, not the defaults of new gates (which swing as a real
      // gate, period ~0.35 s): these tables keep loading as before
      m_d.m_damping = 0.985f;
      m_d.m_gravityfactor = 0.25f;
   }
}
#undef LinkProp

void Gate::WriteRegDefaults()
{
#define LinkProp(field, prop) g_settingsService.GetAppSettings().SetDefaultPropsGate_##prop(field, false)
   LinkProp(m_d.m_length, Length);
   LinkProp(m_d.m_zOffset, Height);
   LinkProp(m_d.m_rotation, Rotation);
   LinkProp(m_d.m_showBracket, ShowBracket);
   LinkProp(m_d.m_collidable, Collidable);
   LinkProp(m_d.m_angleMin, AngleMin);
   LinkProp(m_d.m_angleMax, AngleMax);
   LinkProp(m_d.m_visible, Visible);
   LinkProp(m_d.m_szSurface, Surface);
   LinkProp(m_d.m_twoWay, TwoWay);
   LinkProp(m_d.m_type, GateType);
   LinkProp(m_d.m_elasticity, Elasticity);
   LinkProp(m_d.m_friction, Friction);
   LinkProp(m_d.m_damping, AntiFriction);
   LinkProp(m_d.m_scatter, Scatter);
   LinkProp(m_d.m_gravityfactor, GravityFactor);
   LinkProp(m_d.m_reflectionEnabled, ReflectionEnabled);
   LinkProp(m_timerEnabled, TimerEnabled);
   LinkProp(m_timerInterval, TimerInterval);
#undef LinkProp
}

float Gate::GetOpenAngle() const
{
   return RADTOANG(m_phitgate ? m_phitgate->m_gateMover.m_angleMax : m_d.m_angleMax); // player active value
}

void Gate::SetOpenAngle(const float angle)
{
   float newVal = ANGTORAD(angle);
   if (m_phitgate)
   {
      if (newVal > m_d.m_angleMax)
         newVal = m_d.m_angleMax;
      else if (newVal < m_d.m_angleMin)
         newVal = m_d.m_angleMin;

      if (m_phitgate->m_gateMover.m_angleMin < newVal) // min is smaller
         m_phitgate->m_gateMover.m_angleMax = newVal; // then set new maximum
      else
         m_phitgate->m_gateMover.m_angleMin = newVal; // else set new min
      m_phitgate->m_gateMover.UpdateZoneExtents();
   }
   else
      m_d.m_angleMax = newVal;
}

float Gate::GetCloseAngle() const
{ return RADTOANG(m_phitgate ? m_phitgate->m_gateMover.m_angleMin : m_d.m_angleMin); }

void Gate::SetCloseAngle(const float angle)
{
   float newVal = ANGTORAD(angle);
   if (m_phitgate)
   {
      if (newVal > m_d.m_angleMax)
         newVal = m_d.m_angleMax;
      else if (newVal < m_d.m_angleMin)
         newVal = m_d.m_angleMin;

      if (m_phitgate->m_gateMover.m_angleMax > newVal) // max is bigger
         m_phitgate->m_gateMover.m_angleMin = newVal; // then set new minumum
      else
         m_phitgate->m_gateMover.m_angleMax = newVal; // else set new max
      m_phitgate->m_gateMover.UpdateZoneExtents();
   }
   else
      m_d.m_angleMin = newVal;
}


#pragma region Physics

// Ported at: VisualPinball.Engine/VPT/Gate/GateHitGenerator.cs

void Gate::PhysicSetup(PhysicsEngine* physics, const bool isUI)
{
   if (!isUI && GetReferenceSpace() != PartGroupData::SpaceReference::Playfield)
      return;

   if (isUI)
   {
      // Editor picking proxy: use the visible meshes when there are any. Otherwise use a flat quad covering the axis
      // and the brackets at its ends, placed at the pivot height. The physics colliders are not suited for picking as
      // they span a full ball height, which would wrongly occlude parts behind the gate.
      const float height = m_ptable->GetSurfaceHeight(m_d.m_szSurface, m_d.m_vCenter.x, m_d.m_vCenter.y);
      // The UI quadtree is a single quadtree in the playfield space: the UI collider bakes the part's reference space transform
      const Matrix3D uiSpace = m_ptable->GetSceneLayout().GetSpaceToPlayfieldTransform(GetReferenceSpace()).m_transform;
      // Built from the current type and surface, leaving the render setup state alone (its buffers hold its own mesh)
      const WireMesh wireMesh = GetWireMesh(m_d.m_type);
      const auto createMesh = [](const Vertex3D_NoTex2 *meshVertices, const unsigned int vertexCount, const WORD *meshIndices, const unsigned int indexCount, const bool bracket)
      {
         GateUIHitObject::PartMesh mesh;
         mesh.bracket = bracket;
         mesh.vertices.reserve(vertexCount);
         for (unsigned int i = 0; i < vertexCount; ++i)
            mesh.vertices.emplace_back(meshVertices[i].x, meshVertices[i].y, meshVertices[i].z);
         mesh.indices.assign(meshIndices, meshIndices + indexCount);
         return mesh;
      };
      vector<Vertex3D_NoTex2> generatedWire(wireMesh.numVertices);
      const float restAngle = m_phitgate ? (m_d.m_twoWay ? m_phitgate->m_gateMover.m_angle : -m_phitgate->m_gateMover.m_angle) : 0.f;
      GenerateWireMesh(generatedWire.data(), wireMesh, height, restAngle);
      vector<Vertex3D_NoTex2> generatedBracket(gateBracketNumVertices);
      GenerateBracketMesh(generatedBracket.data(), height);
      vector<GateUIHitObject::PartMesh> parts;
      parts.push_back(createMesh(generatedWire.data(), wireMesh.numVertices, wireMesh.indices, wireMesh.numIndices, false));
      parts.push_back(createMesh(generatedBracket.data(), gateBracketNumVertices, gateBracketIndices, gateBracketNumIndices, true));

      const float radangle = ANGTORAD(m_d.m_rotation);
      const Vertex2D tangent(cosf(radangle), sinf(radangle));
      const Vertex2D normal(-tangent.y, tangent.x);
      const float halfLength = m_d.m_length * 0.55f; // extend a bit over the axis ends to include the brackets
      const float halfWidth = m_d.m_length * 0.1f;
      vector<Vertex3Ds> fallbackVertices;
      fallbackVertices.reserve(4);
      for (int i = 0; i < 4; i++) // CCW winding for upward facing normal
      {
         const Vertex2D p = m_d.m_vCenter + tangent * ((i >= 2) ? halfLength : -halfLength) + normal * ((i == 1 || i == 2) ? halfWidth : -halfWidth);
         fallbackVertices.emplace_back(p.x, p.y, height + m_d.m_zOffset);
      }
      HitObject *const picker = new GateUIHitObject(this, uiSpace, std::move(parts), std::move(fallbackVertices));
      AddHitObject(physics, picker, isUI);
   }
   else
   {
      const float height = m_ptable->GetSurfaceHeight(m_d.m_szSurface, m_d.m_vCenter.x, m_d.m_vCenter.y);
      const float h = m_d.m_zOffset; // relative height of the gate

      const float halflength = m_d.m_length * 0.5f;

      const float angleMin = min(m_d.m_angleMin, m_d.m_angleMax); // correct angle inversions
      const float angleMax = max(m_d.m_angleMin, m_d.m_angleMax);

      m_d.m_angleMin = angleMin;
      m_d.m_angleMax = angleMax;

      const float radangle = ANGTORAD(m_d.m_rotation);
      const Vertex2D tangent(cosf(radangle), sinf(radangle));

      // The 10.9 physics profile uses a custom precise ball-to-wire/plate model for the wire/plate animation
      const bool profile109 = physics->GetPhysicProfile() == PhysicProfile::V10_9;

      m_phitgate = new HitGate(this, height, physics->GetPhysicProfile());
      m_phitgate->m_twoWay = m_d.m_twoWay;
      m_phitgate->m_obj = (IFireEvents *)this;
      m_phitgate->m_fe = true;
      m_phitgate->m_enabled = m_d.m_collidable;
      AddHitObject(physics, m_phitgate, isUI);

      // V10_9: also for two-way gates, Gate.TwoWay can change at runtime (the mover enables it for one-way gates only)
      if (!m_d.m_twoWay || profile109)
      {
         Vertex2D rgv[2];
         float zlow = height, zhigh = height + (float)(2.0 * PHYS_SKIN); //!! = ball diameter
         if (profile109)
         {
            // The blocked side is a one-sided rigid segment standing for the
            // wire/plate resting on its stop: shifted by the rest tip offset when
            // the min angle is not 0, sized from the colliding wire span. The
            // mover enables it only while the wire is near its min angle.
            const SwingLamina &lm = m_phitgate->m_gateMover.m_lamina;
            const Vertex2D normal(-tangent.y, tangent.x);
            const Vertex2D c = m_d.m_vCenter - normal * (lm.m_alongMax * sinf(m_d.m_angleMin));
            // The hit test accepts the ball radius past the ends (m_ballRadiusEndTolerance), to prevent clipping through
            rgv[0] = c + lm.m_halfSpan * tangent;
            rgv[1] = c - lm.m_halfSpan * tangent;
            // Height range of the resting wire/plate, reached with the actual ball radius (m_ballRadiusHeightTolerance):
            // balls pass below a high mounted gate
            zlow = lm.m_pivotZ - lm.m_alongMax * cosf(m_d.m_angleMin) - lm.m_halfThick;
            zhigh = lm.m_pivotZ + lm.m_halfThick;
         }
         else
         {
            rgv[0] = m_d.m_vCenter + (halflength + (float)PHYS_SKIN) * tangent; // oversize by the ball's radius to prevent the ball from clipping through
            rgv[1] = m_d.m_vCenter - (halflength + (float)PHYS_SKIN) * tangent;
         }
         m_plineseg = new LineSeg(this, rgv[0], rgv[1], zlow, zhigh);
         m_plineseg->m_ballRadiusEndTolerance = profile109;
         m_plineseg->m_ballRadiusHeightTolerance = profile109;
         if (profile109)
            m_plineseg->m_enabled = m_d.m_collidable && !m_d.m_twoWay;
         m_plineseg->m_elasticity = m_d.m_elasticity;
         m_plineseg->SetFriction(m_d.m_friction);
         m_plineseg->m_scatter = ANGTORAD(m_d.m_scatter);
         if (profile109)
            m_phitgate->m_pblockseg = m_plineseg;
         AddHitObject(physics, m_plineseg, isUI);
      }

      if (m_d.m_showBracket)
      {
         if (profile109)
         {
            if (m_d.m_visible) // invisible gates (often used as one-way logic) have no visible bracket
               AddBracketColliders(physics, height);
         }
         else
         {
            HitCircle *phitcircle;
            phitcircle = new HitCircle(this, m_d.m_vCenter + halflength * tangent, 0.01f, height, height + h);
            AddHitObject(physics, phitcircle, isUI);

            phitcircle = new HitCircle(this, m_d.m_vCenter - halflength * tangent, 0.01f, height, height + h);
            AddHitObject(physics, phitcircle, isUI);
         }
      }
   }
}

// V10_9: the bracket side plates holding the axle: vertical plates across the axis at 0.335..0.349 length on each side,
// from 0.069 length before (-normal) to 0.111 behind the axis, from 0.050 length below to 0.088 above the axle.
// Each plate is its two faces, edges and corners (a ball passing below usually touches it with its upper half). Not modeled:
// the feet bending outward to the mounting tabs, and the tabs. V10_8: a post on each axis end, from the surface to the axle height
void Gate::AddBracketColliders(PhysicsEngine* physics, const float height)
{
   const float L = m_d.m_length;
   const float H = GetBracketScale();
   const float radangle = ANGTORAD(m_d.m_rotation);
   const Vertex2D tangent(cosf(radangle), sinf(radangle));
   const Vertex2D normal(-tangent.y, tangent.x);
   const float axleZ = height + m_d.m_zOffset;
   const float s0 = -0.069f * L, s1 = 0.111f * L;
   const float z0 = axleZ - kBracketBelowAxle * H, z1 = axleZ + kBracketAboveAxle * H;
   const auto setup = [this, physics](HitObject *const ho)
   {
      ho->m_elasticity = m_d.m_elasticity;
      ho->SetFriction(m_d.m_friction);
      ho->m_scatter = ANGTORAD(m_d.m_scatter);
      AddHitObject(physics, ho, false);
   };
   for (const float side : { -1.f, 1.f })
      for (const float face : { 0.335f, 0.349f }) // inner and outer face, each with its edges and corners
      {
         const Vertex2D c = m_d.m_vCenter + tangent * (side * face * L);
         const auto at = [&](const float sl, const float z) { const Vertex2D p = c + normal * sl; return Vertex3Ds(p.x, p.y, z); };
         const Vertex3Ds q[4] = { at(s0, z0), at(s1, z0), at(s1, z1), at(s0, z1) };
         const float faceDir = face < 0.34f ? -side : side; // the inner face looks toward the gate center
         for (int t = 0; t < 2; ++t)
         {
            Vertex3Ds tri[3] = { q[0], q[1 + t], q[2 + t] };
            const Vertex3Ds n = CrossProduct(tri[2] - tri[0], tri[1] - tri[0]); // HitTriangle normal
            if ((n.x * tangent.x + n.y * tangent.y < 0.f) != (faceDir < 0.f))
               std::swap(tri[1], tri[2]);
            setup(new HitTriangle(this, tri, physics->GetPhysicProfile()));
         }
         for (int i = 0; i < 4; ++i)
         {
            setup(new HitPoint(this, q[i]));
            if (i == 0 || i == 2) // bottom and top edges
               setup(new HitLine3D(this, q[i], q[i + 1]));
         }
         setup(new HitLineZ(this, Vertex2D(q[0].x, q[0].y), z0, z1)); // front and back edges
         setup(new HitLineZ(this, Vertex2D(q[1].x, q[1].y), z0, z1));
      }
}

void Gate::PhysicRelease(PhysicsEngine* physics, const bool isUI)
{
   ReleaseHitObjects(isUI);
   if (!isUI)
   {
      // HitObjects were deleted by ReleaseHitObjects, just clear the references
      m_phitgate = nullptr;
      m_plineseg = nullptr;
   }
}

#pragma endregion


#pragma region Rendering

void Gate::RenderSetup(Renderer *renderer)
{
   assert(m_renderer == nullptr);
   m_renderer = renderer;

   m_renderWire = GetWireMesh(m_d.m_type);
   m_baseHeight = m_ptable->GetSurfaceHeight(m_d.m_szSurface, m_d.m_vCenter.x, m_d.m_vCenter.y);

   std::shared_ptr<IndexBuffer> bracketIndexBuffer = std::make_shared<IndexBuffer>(m_renderer->m_renderDevice, gateBracketNumIndices, gateBracketIndices);
   std::shared_ptr<VertexBuffer> bracketVertexBuffer = std::make_shared<VertexBuffer>(m_renderer->m_renderDevice, gateBracketNumVertices);
   Vertex3D_NoTex2 *buf;
   bracketVertexBuffer->Lock(buf);
   GenerateBracketMesh(buf, m_baseHeight);
   bracketVertexBuffer->Unlock();
   m_bracketMeshBuffer = std::make_shared<MeshBuffer>(GetName() + ".Bracket"s, bracketVertexBuffer, bracketIndexBuffer, true);

   // The wire animation is applied through the object transform, so the vertex buffer holds the mesh in object space and is static
   std::shared_ptr<IndexBuffer> wireIndexBuffer = std::make_shared<IndexBuffer>(m_renderer->m_renderDevice, m_renderWire.numIndices, m_renderWire.indices);
   std::shared_ptr<VertexBuffer> wireVertexBuffer = std::make_shared<VertexBuffer>(m_renderer->m_renderDevice, m_renderWire.numVertices, (float *)m_renderWire.vertices);
   m_wireMeshBuffer = std::make_shared<MeshBuffer>(GetName() + ".Wire"s, wireVertexBuffer, wireIndexBuffer, true);
}

void Gate::RenderRelease()
{
   assert(m_renderer != nullptr);
   m_wireMeshBuffer = nullptr;
   m_bracketMeshBuffer = nullptr;
   m_wireEdgeMeshBuffer = nullptr;
   m_bracketEdgeMeshBuffer = nullptr;
   m_renderer = nullptr;
}

void Gate::UpdateAnimation(const float diff_time_msec)
{
   assert(m_renderer != nullptr);
   // Animation is updated by physics engine through a MoverObject. No additional visual animation here
   // Still monitor angle updates in order to fire animate event at most once per frame (physics engine perform far more cycle per frame)
   if (m_phitgate && m_lastAngle != m_phitgate->m_gateMover.m_angle)
   {
      m_lastAngle = m_phitgate->m_gateMover.m_angle;
      FireGroupEvent(DISPID_AnimateEvents_Animate);
   }
}

Matrix3D Gate::GetMeshTransform(const float swingAngle, const float verticalScale, const float baseHeight) const
{
   // The legacy meshes use X for their span, Y for their thickness and negative Z for their hanging depth. Remap them
   // to gate space, where X and Z (thickness) are scaled by the length and Y (hanging depth) by verticalScale (see
   // GetWireVerticalScale and GetBracketScale)
   const float rightAngle = (float)(M_PI * 0.5);
   const Matrix3D meshToGateSpace = Matrix3D::MatrixRotateX(rightAngle);
   const Matrix3D scale = Matrix3D::MatrixScale(m_d.m_length, verticalScale, m_d.m_length);
   const Matrix3D orientation = Matrix3D::MatrixRotateX(swingAngle - rightAngle) * Matrix3D::MatrixRotateZ(ANGTORAD(m_d.m_rotation));
   return meshToGateSpace * scale * orientation * Matrix3D::MatrixTranslate(m_d.m_vCenter.x, m_d.m_vCenter.y, m_d.m_zOffset + baseHeight);
}

Matrix3D Gate::GetMeshNormalTransform(const float swingAngle, const float verticalScale) const
{
   const auto inverseScale = [](const float scale) { return fabsf(scale) > 1e-6f ? 1.f / scale : 0.f; };
   const float rightAngle = (float)(M_PI * 0.5);
   const Matrix3D meshToGateSpace = Matrix3D::MatrixRotateX(rightAngle);
   const Matrix3D scale = Matrix3D::MatrixScale(inverseScale(m_d.m_length), inverseScale(verticalScale), inverseScale(m_d.m_length));
   const Matrix3D orientation = Matrix3D::MatrixRotateX(swingAngle - rightAngle) * Matrix3D::MatrixRotateZ(ANGTORAD(m_d.m_rotation));
   return meshToGateSpace * scale * orientation;
}

void Gate::Render(const unsigned int renderMask)
{
   assert(m_renderer != nullptr);
   assert(!m_desktopBackdrop);
   const bool isStaticOnly = renderMask & Renderer::STATIC_ONLY;
   const bool isDynamicOnly = renderMask & Renderer::DYNAMIC_ONLY;
   const bool isReflectionPass = renderMask & Renderer::REFLECTION_PASS;
   const bool isUIPass = renderMask & Renderer::UI_EDGES || renderMask & Renderer::UI_FILL;
   TRACE_FUNCTION();

   if (isStaticOnly 
   || !m_d.m_visible 
   || (isReflectionPass && !m_d.m_reflectionEnabled))
      return;

   const float angle = m_phitgate ? m_phitgate->m_gateMover.m_angle : 0.f;
   const Matrix3D vertMatrix = GetMeshTransform(m_d.m_twoWay ? angle : -angle, GetWireVerticalScale(m_renderWire.type), m_baseHeight);

   const Vertex3Ds pos(m_d.m_vCenter.x, m_d.m_vCenter.y, m_baseHeight);

   RenderMeshDesc wire;
   wire.mesh = m_wireMeshBuffer;
   wire.indexCount = m_renderWire.numIndices;
   wire.sortCenter = pos;
   wire.transform = &vertMatrix;
   wire.uiEdgeMesh = &m_wireEdgeMeshBuffer;
   wire.edgeMode = UIEdgeMode::Outline;
   wire.edgeTriIndices = m_renderWire.indices;
   wire.edgeTriCount = m_renderWire.numIndices;
   wire.edgeTriIndices16 = true;
   wire.edgeVertices = m_renderWire.vertices;

   RenderMeshDesc bracket;
   bracket.mesh = m_bracketMeshBuffer;
   bracket.indexCount = gateBracketNumIndices;
   bracket.sortCenter = pos;
   bracket.uiEdgeMesh = &m_bracketEdgeMeshBuffer;
   bracket.edgeMode = UIEdgeMode::Outline;
   bracket.edgeTriIndices = gateBracketIndices;
   bracket.edgeTriCount = gateBracketNumIndices;
   bracket.edgeTriIndices16 = true;
   bracket.edgeVertices = gateBracket;

   VisualMaterial material;
   if (!isUIPass)
   {
      m_renderer->m_renderDevice->ResetRenderState();
      material.material = m_ptable->GetMaterial(m_d.m_szMaterial);
   }

   if (m_d.m_showBracket)
      m_renderer->RenderMesh(renderMask, bracket, material);
   m_renderer->RenderMesh(renderMask, wire, material);
}

#pragma endregion

void Gate::ExportMesh(ObjLoader &loader)
{
   const string &name = m_name;
   const float baseHeight = m_ptable->GetSurfaceHeight(m_d.m_szSurface, m_d.m_vCenter.x, m_d.m_vCenter.y);

   if (m_d.m_showBracket)
   {
      const string subName = name + "Bracket";
      loader.WriteObjectName(subName);
      Vertex3D_NoTex2* const buf = new Vertex3D_NoTex2[gateBracketNumVertices];
      GenerateBracketMesh(buf, baseHeight);
      loader.WriteVertexInfo(buf, gateBracketNumVertices);
      const Material * const mat = m_ptable->GetMaterial(m_d.m_szMaterial);
      loader.WriteMaterial(m_d.m_szMaterial, string(), mat);
      loader.UseTexture(m_d.m_szMaterial);
      loader.WriteFaceInfoList(gateBracketIndices, gateBracketNumIndices);
      loader.UpdateFaceOffset(gateBracketNumVertices);
      delete[] buf;
   }

   const WireMesh wireMesh = GetWireMesh(m_d.m_type);
   const string subName = name + "Wire";
   loader.WriteObjectName(subName);
   Vertex3D_NoTex2* const buf = new Vertex3D_NoTex2[wireMesh.numVertices];
   GenerateWireMesh(buf, wireMesh, baseHeight);
   loader.WriteVertexInfo(buf, wireMesh.numVertices);
   const Material * const mat = m_ptable->GetMaterial(m_d.m_szMaterial);
   loader.WriteMaterial(m_d.m_szMaterial, string(), mat);
   loader.UseTexture(m_d.m_szMaterial);
   loader.WriteFaceInfoList(wireMesh.indices, wireMesh.numIndices);
   loader.UpdateFaceOffset(wireMesh.numVertices);
   delete[] buf;
}

void Gate::GenerateBracketMesh(Vertex3D_NoTex2 *buf, const float baseHeight) const
{
   const float scale = GetBracketScale();
   TransformMesh(GetMeshTransform(0.f, scale, baseHeight), GetMeshNormalTransform(0.f, scale), gateBracket, buf, gateBracketNumVertices);
}

void Gate::GenerateWireMesh(Vertex3D_NoTex2 *buf, const WireMesh &mesh, const float baseHeight, const float swingAngle) const
{
   const float scale = GetWireVerticalScale(mesh.type);
   TransformMesh(GetMeshTransform(swingAngle, scale, baseHeight), GetMeshNormalTransform(swingAngle, scale), mesh.vertices, buf, mesh.numVertices);
}

void Gate::Translate(const Vertex2D &offset)
{
   m_d.m_vCenter.x += offset.x;
   m_d.m_vCenter.y += offset.y;
}

Vertex2D Gate::GetCenter() const
{
   return m_d.m_vCenter;
}

void Gate::Save(IObjectWriter& writer, const bool saveForUndo)
{
   writer.WriteVector2(FID(VCEN), m_d.m_vCenter);
   writer.WriteFloat(FID(LGTH), m_d.m_length);
   writer.WriteFloat(FID(HISC), m_d.m_heightScale);
   // HGTH is the legacy Height field. It keeps its name for file compatibility but stores the pivot Z offset above the surface.
   writer.WriteFloat(FID(HGTH), m_d.m_zOffset);
   writer.WriteFloat(FID(ROTA), m_d.m_rotation);
   writer.WriteString(FID(MATR), m_d.m_szMaterial);
   writer.WriteBool(FID(TMON), m_timerEnabled);
   writer.WriteBool(FID(GSUP), m_d.m_showBracket);
   writer.WriteBool(FID(GCOL), m_d.m_collidable);
   writer.WriteInt(FID(TMIN), m_timerInterval);
   writer.WriteString(FID(SURF), m_d.m_szSurface);
   writer.WriteFloat(FID(ELAS), m_d.m_elasticity);
   writer.WriteFloat(FID(GAMA), m_d.m_angleMax);
   writer.WriteFloat(FID(GAMI), m_d.m_angleMin);
   writer.WriteFloat(FID(GFRC), m_d.m_friction);
   writer.WriteFloat(FID(AFRC), m_d.m_damping);
   writer.WriteFloat(FID(GGFC), m_d.m_gravityfactor);
   writer.WriteBool(FID(GVSB), m_d.m_visible);
   writer.WriteWideString(FID(NAME), MakeWString(m_name));
   writer.WriteBool(FID(TWWA), m_d.m_twoWay);
   writer.WriteBool(FID(REEN), m_d.m_reflectionEnabled);
   writer.WriteInt(FID(GATY), m_d.m_type);
   SaveSharedEditableFields(writer);
   writer.EndObject();
}

void Gate::Load(IObjectReader& reader)
{
   SetDefaults(false);
   m_d.m_twoWay = false; // to keep old VP8/9 behavior when loading .vpt files
   bool hasHeightScale = false;
   reader.AsObject(
      [this, &hasHeightScale](int tag, IObjectReader &reader)
      {
         switch (tag)
         {
         case FID(PIID): reader.AsInt(); break;
         case FID(GATY):
         {
            m_d.m_type = static_cast<GateType>(reader.AsInt());
            if (m_d.m_type < GateWireW || m_d.m_type > GateLongPlate) // for tables that were saved in the phase where m_type could've been undefined
               m_d.m_type = GateWireW;
            break;
         }
         case FID(VCEN): m_d.m_vCenter = reader.AsVector2(); break;
         case FID(LGTH): m_d.m_length = reader.AsFloat(); break;
         case FID(HISC):
            m_d.m_heightScale = reader.AsFloat();
            hasHeightScale = true;
            break;
         case FID(HGTH): m_d.m_zOffset = reader.AsFloat(); break;
         case FID(ROTA): m_d.m_rotation = reader.AsFloat(); break;
         case FID(MATR): m_d.m_szMaterial = reader.AsString(); break;
         case FID(TMON): m_timerEnabled = reader.AsBool(); break;
         case FID(TMIN): m_timerInterval = reader.AsInt(); break;
         case FID(GSUP): m_d.m_showBracket = reader.AsBool(); break;
         case FID(GCOL): m_d.m_collidable = reader.AsBool(); break;
         case FID(TWWA): m_d.m_twoWay = reader.AsBool(); break;
         case FID(GVSB): m_d.m_visible = reader.AsBool(); break;
         case FID(REEN): m_d.m_reflectionEnabled = reader.AsBool(); break;
         case FID(SURF): m_d.m_szSurface = reader.AsString(); break;
         case FID(NAME): m_name = MakeString(reader.AsWideString()); break;
         case FID(ELAS): m_d.m_elasticity = reader.AsFloat(); break;
         case FID(GAMA): m_d.m_angleMax = reader.AsFloat(); break;
         case FID(GAMI): m_d.m_angleMin = reader.AsFloat(); break;
         case FID(GFRC): m_d.m_friction = reader.AsFloat(); break;
         case FID(AFRC): m_d.m_damping = reader.AsFloat(); break;
         case FID(GGFC): m_d.m_gravityfactor = reader.AsFloat(); break;
         default: LoadSharedEditableField(tag, reader); break;
         }
         return true;
      });
   // Tables saved before HISC used the length as a uniform scale: migrate it to the real wire/plate height it produced.
   if (!hasHeightScale)
      m_d.m_heightScale = m_d.m_length * GetReferenceHeight(m_d.m_type);
}

STDMETHODIMP Gate::InterfaceSupportsErrorInfo(REFIID riid)
{
   static const IID* arr[] =
   {
      &IID_IGate,
   };

   for (size_t i = 0; i < std::size(arr); i++)
      if (InlineIsEqualGUID(*arr[i], riid))
         return S_OK;

   return S_FALSE;
}

STDMETHODIMP Gate::get_Length(float *pVal)
{
   *pVal = m_d.m_length;
   return S_OK;
}

STDMETHODIMP Gate::put_Length(float newVal)
{
   m_d.m_length = newVal;
   return S_OK;
}

STDMETHODIMP Gate::get_Height(float *pVal)
{
   *pVal = m_d.m_zOffset;
   return S_OK;
}

STDMETHODIMP Gate::put_Height(float newVal)
{
   m_d.m_zOffset = newVal;
   return S_OK;
}

STDMETHODIMP Gate::get_Rotation(float *pVal)
{
   *pVal = m_d.m_rotation;
   return S_OK;
}

STDMETHODIMP Gate::put_Rotation(float newVal)
{
   m_d.m_rotation = newVal;
   return S_OK;
}

STDMETHODIMP Gate::get_X(float *pVal)
{
   *pVal = m_d.m_vCenter.x;
   return S_OK;
}

STDMETHODIMP Gate::put_X(float newVal)
{
   m_d.m_vCenter.x = newVal;
   return S_OK;
}

STDMETHODIMP Gate::get_Y(float *pVal)
{
   *pVal = m_d.m_vCenter.y;
   return S_OK;
}

STDMETHODIMP Gate::put_Y(float newVal)
{
   m_d.m_vCenter.y = newVal;
   return S_OK;
}

STDMETHODIMP Gate::get_Surface(BSTR *pVal)
{
   *pVal = MakeWideBSTR(m_d.m_szSurface);
   return S_OK;
}

STDMETHODIMP Gate::put_Surface(BSTR newVal)
{
   m_d.m_szSurface = MakeString(newVal);
   return S_OK;
}

STDMETHODIMP Gate::get_Material(BSTR *pVal)
{
   *pVal = MakeWideBSTR(m_d.m_szMaterial);
   return S_OK;
}

STDMETHODIMP Gate::put_Material(BSTR newVal)
{
   m_d.m_szMaterial = MakeString(newVal);
   return S_OK;
}

STDMETHODIMP Gate::get_Open(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_phitgate ? m_phitgate->m_gateMover.m_open : false);
   return S_OK;
}

STDMETHODIMP Gate::put_Open(VARIANT_BOOL newVal)
{
   if (m_phitgate)
   {
      m_phitgate->m_gateMover.m_hitDirection = false;

      m_phitgate->m_gateMover.m_angleMax = m_d.m_angleMax;
      m_phitgate->m_gateMover.m_angleMin = m_d.m_angleMin;
      m_phitgate->m_gateMover.m_forcedMove = true;

      m_phitgate->m_gateMover.m_open = VBTOb(newVal);

      if (m_phitgate->m_gateMover.m_open)
      {
         m_phitgate->m_enabled = false;
         if (m_plineseg)
            m_plineseg->m_enabled = false;

         if (m_phitgate->m_gateMover.m_angle < m_phitgate->m_gateMover.m_angleMax)
            m_phitgate->m_gateMover.m_anglespeed = 0.2f;
      }
      else
      {
         m_phitgate->m_enabled = m_d.m_collidable;
         if (m_plineseg)
            m_plineseg->m_enabled = m_d.m_collidable;

         if (m_phitgate->m_gateMover.m_angle > m_phitgate->m_gateMover.m_angleMin)
            m_phitgate->m_gateMover.m_anglespeed = -0.2f;
      }
   }

   return S_OK;
}

STDMETHODIMP Gate::get_Elasticity(float *pVal)
{
   *pVal = m_d.m_elasticity;
   return S_OK;
}

STDMETHODIMP Gate::put_Elasticity(float newVal)
{
   m_d.m_elasticity = newVal;
   return S_OK;
}

STDMETHODIMP Gate::get_ShowBracket(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_d.m_showBracket);
   return S_OK;
}

STDMETHODIMP Gate::put_ShowBracket(VARIANT_BOOL newVal)
{
   m_d.m_showBracket = VBTOb(newVal);
   return S_OK;
}

STDMETHODIMP Gate::get_CloseAngle(float *pVal)
{
   *pVal = GetCloseAngle();
   return S_OK;
}

STDMETHODIMP Gate::put_CloseAngle(float newVal)
{
   if (m_d.m_collidable)
   {
      newVal = 0.f;
      ShowError("Gate is collidable! closing angles other than 0 aren't possible!");
   }

   SetCloseAngle(newVal);
   return S_OK;
}


STDMETHODIMP Gate::get_OpenAngle(float *pVal)
{
   *pVal = GetOpenAngle();
   return S_OK;
}

STDMETHODIMP Gate::put_OpenAngle(float newVal)
{
   if (m_d.m_collidable)
   {
       newVal = (float)(M_PI / 2.0);
       ShowError("Gate is collidable! open angles other than 90 aren't possible!");
   }
   SetOpenAngle(newVal);

   return S_OK;
}


STDMETHODIMP Gate::get_Collidable(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_phitgate ? m_phitgate->m_enabled : m_d.m_collidable);
   return S_OK;
}


STDMETHODIMP Gate::put_Collidable(VARIANT_BOOL newVal)
{
   if (m_phitgate)
   {
      m_phitgate->m_enabled = VBTOb(newVal);
      if (m_plineseg)
         m_plineseg->m_enabled = VBTOb(newVal) && !m_d.m_twoWay; // V10_9 also creates it for two-way gates (disabled)
      m_phitgate->m_gateMover.m_angleMax = m_d.m_angleMax;
      m_phitgate->m_gateMover.m_angleMin = m_d.m_angleMin;

      if (m_phitgate->m_enabled) m_phitgate->m_gateMover.m_angleMin = 0;
      m_phitgate->m_gateMover.UpdateZoneExtents();
   }
   else
   {
      m_d.m_collidable = VBTOb(newVal);
      if (m_d.m_collidable) m_d.m_angleMin = 0;
   }

   return S_OK;
}

// Animate gate toward a givendirection or angle at the given speed, disabling physics, for graphic effects only
// dir: 0 => use angle for direction, -1 => close, +1 => open. Note that dir is not used if angle is not 0
// speed: <0 => default speed, otherwise speed in degrees/sec
// angle: 0 => use dir for angle, otherwise angle in degrees
STDMETHODIMP Gate::Move(int dir, float speed, float angle)
{
   if (m_phitgate == nullptr)
      return S_OK;

   m_phitgate->m_gateMover.m_hitDirection = false;

   m_phitgate->m_gateMover.m_forcedMove = true;
   m_phitgate->m_gateMover.m_open = true; // move always turns off natural swing
   m_phitgate->m_enabled = false;         // and collidable off
   if (m_plineseg)
      m_plineseg->m_enabled = false;

   if (speed <= 0.0f)
      speed = 0.2f;                   // default gate angle speed
   else
      speed *= (float)(M_PI / 180.0); // convert to radians

   if (dir == 0 || angle != 0) // if no direction or non-zero angle
   {
      angle = clamp(angle * (float)(M_PI / 180.0), m_d.m_angleMin, m_d.m_angleMax);
      const float da = angle - m_phitgate->m_gateMover.m_angle; // calc true direction
      if (da > 1.0e-5f)
         dir = +1;
      else if (da < -1.0e-5f)
         dir = -1;
      else
      {
         dir = 0;                                  // do nothing
         m_phitgate->m_gateMover.m_anglespeed = 0; // stop
      }
   }
   else
   { // dir selected and angle not specified
      angle = (dir < 0) ? m_d.m_angleMin : m_d.m_angleMax;
   }

   if (dir > 0)
   {
      m_phitgate->m_gateMover.m_angleMax = angle;

      if (m_phitgate->m_gateMover.m_angle < m_phitgate->m_gateMover.m_angleMax)
         m_phitgate->m_gateMover.m_anglespeed = speed;
   }
   else if (dir < 0)
   {
      m_phitgate->m_gateMover.m_angleMin = angle;

      if (m_phitgate->m_gateMover.m_angle > m_phitgate->m_gateMover.m_angleMin)
         m_phitgate->m_gateMover.m_anglespeed = -speed;
   }

   return S_OK;
}

STDMETHODIMP Gate::get_Friction(float *pVal)
{
   *pVal = m_d.m_friction;
   return S_OK;
}

STDMETHODIMP Gate::put_Friction(float newVal)
{
   m_d.m_friction = max(newVal, 0.f); // Friction can not be negative, but may exceed 1
   return S_OK;
}

STDMETHODIMP Gate::get_Damping(float *pVal)
{
   *pVal = m_phitgate ? powf(m_phitgate->m_gateMover.m_damping, (float)(1.0 / PHYS_FACTOR)) : m_d.m_damping;
   return S_OK;
}

STDMETHODIMP Gate::put_Damping(float newVal)
{
   const float tmp = saturate(newVal);
   if (m_phitgate)
      m_phitgate->m_gateMover.m_damping = powf(tmp, (float)PHYS_FACTOR); //0.996f;
   else
      m_d.m_damping = tmp;

   return S_OK;
}

STDMETHODIMP Gate::get_GravityFactor(float *pVal)
{
   *pVal = m_phitgate ? m_phitgate->m_gateMover.m_gravityfactor : m_d.m_gravityfactor;
   return S_OK;
}

STDMETHODIMP Gate::put_GravityFactor(float newVal)
{
   const float tmp = clamp(newVal, 0.0f, 100.0f);

   if (m_phitgate)
      m_phitgate->m_gateMover.m_gravityfactor = tmp;
   else
      m_d.m_gravityfactor = tmp;

   return S_OK;
}

STDMETHODIMP Gate::get_Visible(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_d.m_visible);
   return S_OK;
}

STDMETHODIMP Gate::put_Visible(VARIANT_BOOL newVal)
{
   m_d.m_visible = VBTOb(newVal);
   return S_OK;
}

STDMETHODIMP Gate::get_TwoWay(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_d.m_twoWay);
   return S_OK;
}

STDMETHODIMP Gate::put_TwoWay(VARIANT_BOOL newVal)
{
   if (m_phitgate)
   {
      m_phitgate->m_twoWay = VBTOb(newVal);
      if (m_phitgate->GetPhysicProfile() == PhysicProfile::V10_9)
      {
         // V10_9: the wire/plate model, its limits and the one-way blocking segment follow it (V10_8: only the Hit event side)
         m_d.m_twoWay = VBTOb(newVal);
         m_phitgate->m_gateMover.UpdateZoneExtents();
      }
   }
   else
      m_d.m_twoWay = VBTOb(newVal);

   return S_OK;
}

STDMETHODIMP Gate::get_ReflectionEnabled(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_d.m_reflectionEnabled);
   return S_OK;
}

STDMETHODIMP Gate::put_ReflectionEnabled(VARIANT_BOOL newVal)
{
   m_d.m_reflectionEnabled = VBTOb(newVal);
   return S_OK;
}

STDMETHODIMP Gate::get_CurrentAngle(float *pVal)
{
   if (m_phitgate)
   {
      *pVal = RADTOANG(m_phitgate->m_gateMover.m_angle);
      return S_OK;
   }
   else
      return E_FAIL;
}

STDMETHODIMP Gate::get_DrawStyle(GateType *pVal)
{
   *pVal = m_d.m_type;
   return S_OK;
}

STDMETHODIMP Gate::put_DrawStyle(GateType newVal)
{
   m_d.m_type = newVal;
   return S_OK;
}
