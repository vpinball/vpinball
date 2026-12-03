// license:GPLv3+

#include "core/stdafx.h"
#include "ball.h"

#include "core/VPApp.h"
#include "core/VPXPluginAPIImpl.h"
#include "math/matrix.h"
#include "meshes/ballMesh.h"
#include "parts/light.h"
#include "physics/PhysicsEngine.h"
#include "plugins/MsgPluginManager.h"
#include "renderer/Renderer.h"
#include "renderer/trace.h"
#include "renderer/RenderCommand.h"
#include "renderer/Shader.h"
#include "ui/live/LiveUI.h"
#include "utils/color.h"


const AntiStretchHelper Ball::m_ash;
unsigned int Ball::m_nextBallID = 0;
unsigned int Ball::GetNextBallID() { unsigned int id = Ball::m_nextBallID; Ball::m_nextBallID++; return id; }

Ball::Ball() : m_id(GetNextBallID())
{
   m_name = std::format("LiveBall{}", m_id); // Default name
   m_hitBall.m_d.m_pos = Vertex3Ds(0.f, 0.f, DEFAULT_BALL_SIZE);
   m_hitBall.m_d.m_radius = DEFAULT_BALL_SIZE;
   m_hitBall.m_d.m_mass = 1.f;
   m_hitBall.m_pBall = this;
   m_hitBall.m_editable = this;
}

Ball::~Ball()
{
   if (m_renderer)
      RenderRelease();
   assert(m_phittimer == nullptr);
}


#pragma region Init

Ball *Ball::CopyForPlay() const
{
   STANDARD_EDITABLE_COPY_FOR_PLAY_IMPL(Ball)
   dst->m_hitBall.m_d.m_pos = m_hitBall.m_d.m_pos;
   dst->m_hitBall.m_d.m_mass = m_hitBall.m_d.m_mass;
   dst->m_hitBall.m_d.m_radius = m_hitBall.m_d.m_radius;
   return dst;
}

HRESULT Ball::Init(const float x, const float y, const bool fromMouseClick, const bool forPlay)
{
   SetDefaults(fromMouseClick);
   m_hitBall.m_d.m_pos.x = x;
   m_hitBall.m_d.m_pos.y = y;
   m_hitBall.m_d.m_pos.z = m_hitBall.m_d.m_radius;
   return S_OK;
}

void Ball::Translate(const Vertex2D &offset)
{
   m_hitBall.m_d.m_pos.x += offset.x;
   m_hitBall.m_d.m_pos.y += offset.y;
}

Vertex2D Ball::GetCenter() const
{
   return {m_hitBall.m_d.m_pos.x, m_hitBall.m_d.m_pos.y};
}

void Ball::SetDefaults(const bool fromMouseClick)
{
#define LinkProp(field, prop) field = fromMouseClick ? g_settingsService.GetAppSettings().GetDefaultPropsBall_##prop() : Settings::GetDefaultPropsBall_##prop##_Default()
   LinkProp(m_hitBall.m_d.m_mass, Mass);
   LinkProp(m_hitBall.m_d.m_radius, Radius);
   LinkProp(m_d.m_forceReflection, ForceReflection);
   LinkProp(m_d.m_decalMode, DecalMode);
   LinkProp(m_d.m_szImage, Image);
   LinkProp(m_d.m_imageDecal, DecalImage);
   LinkProp(m_d.m_bulb_intensity_scale, BulbIntensityScale);
   LinkProp(m_d.m_playfieldReflectionStrength, PFReflStrength);
   LinkProp(m_d.m_color, Color);
   LinkProp(m_d.m_pinballEnvSphericalMapping, SphereMap);
   LinkProp(m_d.m_reflectionEnabled, ReflectionEnabled);
   LinkProp(m_timerEnabled, TimerEnabled);
   LinkProp(m_timerInterval, TimerInterval);
#undef LinkProp
}

void Ball::WriteRegDefaults()
{
#define LinkProp(field, prop) g_settingsService.GetAppSettings().SetDefaultPropsBall_##prop(field, false)
   LinkProp(m_hitBall.m_d.m_mass, Mass);
   LinkProp(m_hitBall.m_d.m_radius, Radius);
   LinkProp(m_d.m_forceReflection, ForceReflection);
   LinkProp(m_d.m_decalMode, DecalMode);
   LinkProp(m_d.m_szImage, Image);
   LinkProp(m_d.m_imageDecal, DecalImage);
   LinkProp(m_d.m_bulb_intensity_scale, BulbIntensityScale);
   LinkProp(m_d.m_playfieldReflectionStrength, PFReflStrength);
   LinkProp(m_d.m_color, Color);
   LinkProp(m_d.m_pinballEnvSphericalMapping, SphereMap);
   LinkProp(m_d.m_reflectionEnabled, ReflectionEnabled);
   LinkProp(m_timerEnabled, TimerEnabled);
   LinkProp(m_timerInterval, TimerInterval);
#undef LinkProp
}

void Ball::Save(IObjectWriter& writer, const bool saveForUndo)
{
   writer.WriteVector3(FID(VCEN), m_hitBall.m_d.m_pos);
   writer.WriteFloat(FID(RADI), m_hitBall.m_d.m_radius);
   writer.WriteFloat(FID(MASS), m_hitBall.m_d.m_mass);
   writer.WriteBool(FID(FREF), m_d.m_forceReflection);
   writer.WriteBool(FID(DCMD), m_d.m_decalMode);
   writer.WriteString(FID(IMAG), m_d.m_szImage);
   writer.WriteString(FID(DIMG), m_d.m_imageDecal);
   writer.WriteFloat(FID(BISC), m_d.m_bulb_intensity_scale);
   writer.WriteFloat(FID(PFRF), m_d.m_playfieldReflectionStrength);
   writer.WriteInt(FID(COLR), m_d.m_color);
   writer.WriteBool(FID(SPHR), m_d.m_pinballEnvSphericalMapping);
   writer.WriteBool(FID(REEN), m_d.m_reflectionEnabled);
   writer.WriteBool(FID(TMON), m_timerEnabled);
   writer.WriteInt(FID(TMIN), m_timerInterval);
   writer.WriteWideString(FID(NAME), MakeWString(m_name));
   SaveSharedEditableFields(writer);
   writer.EndObject();
}

void Ball::Load(IObjectReader& reader)
{
   SetDefaults(false);
   reader.AsObject(
      [this](int tag, IObjectReader& reader)
      {
         switch (tag)
         {
         case FID(PIID): reader.AsInt(); break;
         case FID(VCEN): m_hitBall.m_d.m_pos = reader.AsVector3(); break;
         case FID(RADI): m_hitBall.m_d.m_radius = reader.AsFloat(); break;
         case FID(MASS): m_hitBall.m_d.m_mass = reader.AsFloat(); break;
         case FID(FREF): m_d.m_forceReflection = reader.AsBool(); break;
         case FID(DCMD): m_d.m_decalMode = reader.AsBool(); break;
         case FID(IMAG): m_d.m_szImage = reader.AsString(); break;
         case FID(DIMG): m_d.m_imageDecal = reader.AsString(); break;
         case FID(BISC): m_d.m_bulb_intensity_scale = reader.AsFloat(); break;
         case FID(PFRF): m_d.m_playfieldReflectionStrength = reader.AsFloat(); break;
         case FID(COLR): m_d.m_color = reader.AsInt(); break;
         case FID(SPHR): m_d.m_pinballEnvSphericalMapping = reader.AsBool(); break;
         case FID(TMON): m_timerEnabled = reader.AsBool(); break;
         case FID(TMIN): m_timerInterval = reader.AsInt(); break;
         case FID(NAME): m_name = MakeString(reader.AsWideString()); break;
         case FID(REEN): m_d.m_reflectionEnabled = reader.AsBool(); break;
         default: LoadSharedEditableField(tag, reader); break;
         }
         return true;
      });
}

#pragma endregion


#pragma region Physics

bool Ball::PhysicUpdate(class PhysicsEngine *physics, const bool isUI)
{
   return true; // We are always dynamic, so discard any update
}

void Ball::PhysicSetup(PhysicsEngine* physics, const bool isUI)
{
   if (!isUI && GetReferenceSpace() != PartGroupData::SpaceReference::Playfield)
      return;

   if (isUI)
   {
      m_hitBall.SetPhysics(physics);
      m_hitBall.CalcHitBBox();
   }
   else
      physics->AddCollider(&m_hitBall, false); // Register the ball and its HitBall with the dynamic quadtree & movers
   TrackHitObject(&m_hitBall, isUI); // HitBall is a member: tracked as contributed but not owned
}

void Ball::PhysicRelease(PhysicsEngine* physics, const bool isUI)
{
   physics->RemoveCollider(&m_hitBall, isUI);
   UntrackHitObjects(isUI);
}

#pragma endregion



#pragma region Rendering

void Ball::RenderSetup(Renderer *renderer)
{
   assert(m_renderer == nullptr);
   m_renderer = renderer;

   if (m_d.m_useTableRenderSettings)
   {
      m_d.m_bulb_intensity_scale = m_ptable->m_defaultBulbIntensityScaleOnBall;
      m_d.m_decalMode = m_ptable->m_BallDecalMode;
      m_d.m_szImage = m_ptable->m_ballImage;
      m_d.m_imageDecal = m_ptable->m_ballImageDecal;
   }

   ResolveImages();
}

void Ball::ResolveImages()
{
   if (m_renderer == nullptr) // Not set up for rendering yet: RenderSetup resolves them
      return;
   if (m_d.m_useTableRenderSettings) // Before the overwrite image forces it, so that it is restored when the overwrite is turned off
      m_d.m_pinballEnvSphericalMapping = m_ptable->m_ballSphericalMapping;
   if (m_d.m_useTableRenderSettings && m_renderer->m_overwriteBallImages && m_renderer->m_ballImage)
   {
      m_pinballEnv = m_renderer->m_ballImage.get();
      m_d.m_pinballEnvSphericalMapping = true;
   }
   else if (m_d.m_szImage.empty())
   {
      m_pinballEnv = nullptr;
      m_d.m_pinballEnvSphericalMapping = true;
   }
   else
      m_pinballEnv = m_ptable->GetImage(m_d.m_szImage) ? m_ptable->GetImage(m_d.m_szImage) : nullptr;

   if (m_d.m_useTableRenderSettings && m_renderer->m_overwriteBallImages && m_renderer->m_decalImage)
      m_pinballDecal = m_renderer->m_decalImage.get();
   else if (m_d.m_imageDecal.empty())
      m_pinballDecal = nullptr;
   else
      m_pinballDecal = m_ptable->GetImage(m_d.m_imageDecal) ? m_ptable->GetImage(m_d.m_imageDecal) : nullptr;
}

void Ball::RenderRelease()
{
   assert(m_renderer != nullptr);
   m_meshEdgeBuffer = nullptr;
   m_renderer = nullptr;
}

void Ball::UpdateAnimation(const float diff_time_msec)
{
   assert(m_renderer != nullptr);
   // Animation is updated by physics engine through a MoverObject. No additional visual animation here
}

static inline float map_bulblight_to_emission(const Light* const l) // magic mapping of bulblight parameters to "real" lightsource emission
{
   return l->m_currentIntensity * clamp(powf(l->m_d.m_falloff*0.6f, l->m_d.m_falloff_power*0.6f), 0.f, 23000.f); //!! 0.6f,0.6f = magic, also clamp 23000
}

void Ball::Render(const unsigned int renderMask)
{
   assert(m_renderer != nullptr);
   assert(!m_desktopBackdrop);
   const bool isStaticOnly = renderMask & Renderer::STATIC_ONLY;
   const bool isDynamicOnly = renderMask & Renderer::DYNAMIC_ONLY;
   const bool isReflectionPass = renderMask & Renderer::REFLECTION_PASS;
   const bool isUIPass = renderMask & Renderer::UI_EDGES || renderMask & Renderer::UI_FILL;
   TRACE_FUNCTION();
   
   if (!m_d.m_visible
    || isStaticOnly
    || (isReflectionPass && !m_d.m_reflectionEnabled))
      return;

   // Adapt z position of ball
   const float zheight = m_hitBall.m_d.m_lockedInKicker ? (m_hitBall.m_d.m_pos.z - m_hitBall.m_d.m_radius) : m_hitBall.m_d.m_pos.z;
   Vertex3Ds pos(m_hitBall.m_d.m_pos.x, m_hitBall.m_d.m_pos.y, zheight);

   // Don't draw reflection if the ball is not on the playfield (e.g. on a ramp/kicker), except if explicitly asked too
   if (isReflectionPass && !m_d.m_forceReflection 
      && ((zheight > m_hitBall.m_d.m_radius + 3.0f) || m_hitBall.m_d.m_lockedInKicker || (m_hitBall.m_d.m_pos.z < m_hitBall.m_d.m_radius - 0.1f)))
      return;

   if (isUIPass)
   {
      const Matrix3D ballTrafo = Matrix3D::MatrixScale(m_hitBall.m_d.m_radius) * Matrix3D::MatrixTranslate(pos.x, pos.y, pos.z);
      RenderMeshDesc ball;
      ball.mesh = m_renderer->m_ballMeshBuffer;
      ball.sortCenter = pos;
      ball.transform = &ballTrafo;
      ball.uiEdgeMesh = &m_meshEdgeBuffer;
      ball.edgeMode = UIEdgeMode::TriWire;
      ball.edgeTriIndices = basicBallLoIndices;
      ball.edgeTriCount = basicBallLoNumFaces;
      ball.edgeTriIndices16 = true;
      m_renderer->RenderMesh(renderMask, ball, {});
      return;
   }

   m_renderer->m_renderDevice->ResetRenderState();
   
   // Set the render state to something that will always display for debug mode
   m_renderer->m_renderDevice->SetRenderState(RenderState::ZENABLE, g_pplayer->m_debugBalls ? RenderState::RS_FALSE : RenderState::RS_TRUE);

   m_renderer->m_renderDevice->m_ballShader->SetVector(ShaderUniform::invTableRes_reflection, 
      1.0f / (m_ptable->m_right - m_ptable->m_left),
      1.0f / (m_ptable->m_bottom - m_ptable->m_top), 
      saturate(m_ptable->m_ballPlayfieldReflectionStrength * m_d.m_playfieldReflectionStrength), 0.f);

   // Lights reflected on the ball: the MAX_BALL_LIGHT_SOURCES with the largest estimated contribution (emission over squared distance,
   // the shader falloff without its range window), so lights that are off never take a slot with low/no contribution. Each key is computed once and inserted
   // into the slots: no sort comparator to keep consistency (see #3528).
   const Light* selectedLights[MAX_BALL_LIGHT_SOURCES];
   float selectedKeys[MAX_BALL_LIGHT_SOURCES];
   unsigned int numSelectedLights = 0;
   for (const Light* const light : m_renderer->m_ballReflectedLights)
   {
      const vec4 color = convertColor(light->m_d.m_color, 1.f);
      const float d2 = Vertex3Ds(light->m_d.m_vCenter.x - m_hitBall.m_d.m_pos.x, light->m_d.m_vCenter.y - m_hitBall.m_d.m_pos.y, light->GetCurrentHeight() - m_hitBall.m_d.m_pos.z).LengthSquared();
      const float key = map_bulblight_to_emission(light) * max(max(color.x, color.y), color.z) / (d2 + 1.f);
      if (!(key > 0.f) || (numSelectedLights == MAX_BALL_LIGHT_SOURCES && key <= selectedKeys[MAX_BALL_LIGHT_SOURCES - 1]))
         continue;
      unsigned int slot = min(numSelectedLights, MAX_BALL_LIGHT_SOURCES - 1u);
      numSelectedLights = min(numSelectedLights + 1u, static_cast<unsigned int>(MAX_BALL_LIGHT_SOURCES));
      for (; slot > 0 && selectedKeys[slot - 1] < key; --slot)
      {
         selectedKeys[slot] = selectedKeys[slot - 1];
         selectedLights[slot] = selectedLights[slot - 1];
      }
      selectedKeys[slot] = key;
      selectedLights[slot] = light;
   }
   // Light positions, emissions and radii (lights are spheres, see DoBallLight in the ball shaders)
   #if defined(ENABLE_OPENGL) || defined(ENABLE_BGFX)
   float lightPos[MAX_LIGHT_SOURCES + MAX_BALL_LIGHT_SOURCES][4] = {};
   float lightEmission[MAX_LIGHT_SOURCES + MAX_BALL_LIGHT_SOURCES][4] = {}; // Radius in w
   float *pLightPos = (float *)lightPos, *pLightEm = (float *)lightEmission, *pLightRadius = (float *)lightEmission + 3;
   constexpr int lightStride = 4, lightOfs = 0;
   #elif defined(ENABLE_DX9)
   struct CLight // See CLight in Material.fxh
   {
      float vPos[3];
      float fRadius;
      float vEmission[3];
      float fPad;
   };
   CLight l[MAX_LIGHT_SOURCES + MAX_BALL_LIGHT_SOURCES] = {};
   float *pLightPos = (float *)l, *pLightEm = (float *)l, *pLightRadius = (float *)l + 3;
   constexpr int lightStride = 8, lightOfs = 4;
   #endif
   vec4 emission = convertColor(m_ptable->m_Light[0].emission, 1.f);
   emission.x *= m_ptable->m_lightEmissionScale * m_renderer->m_sceneLighting.GetGlobalEmissionScale();
   emission.y *= m_ptable->m_lightEmissionScale * m_renderer->m_sceneLighting.GetGlobalEmissionScale();
   emission.z *= m_ptable->m_lightEmissionScale * m_renderer->m_sceneLighting.GetGlobalEmissionScale();
   for (unsigned int i2 = 0; i2 < MAX_LIGHT_SOURCES; ++i2) // The table lights are points (radius 0)
   {
      const int pPos = i2 * lightStride, pEm = pPos + lightOfs;
      memcpy(&pLightPos[pPos], &m_ptable->m_Light[i2].pos, sizeof(float) * 3);
      memcpy(&pLightEm[pEm], &emission, sizeof(float) * 3);
   }
   for (unsigned int light_i = 0; light_i < MAX_BALL_LIGHT_SOURCES; ++light_i)
   {
      const int pPos = (light_i + MAX_LIGHT_SOURCES) * lightStride, pEm = pPos + lightOfs;
      if (light_i < numSelectedLights)
      {
         const Light* const light = selectedLights[light_i];
         pLightPos[pPos + 0] = light->m_d.m_vCenter.x;
         pLightPos[pPos + 1] = light->m_d.m_vCenter.y;
         pLightPos[pPos + 2] = light->GetCurrentHeight();
         const float c = map_bulblight_to_emission(light) * m_d.m_bulb_intensity_scale;
         const vec4 color = convertColor(light->m_d.m_color, 1.f);
         pLightEm[pEm + 0] = color.x * c;
         pLightEm[pEm + 1] = color.y * c;
         pLightEm[pEm + 2] = color.z * c;
         // Bulbs: the glass of the bulb mesh (radius 0.44 at scale 1); other lights (inserts,...) define no size: a small one
         pLightRadius[pPos] = light->m_d.m_BulbLight ? 0.45f * light->m_d.m_meshRadius : 10.f;
      }
      else // Unused slot
      {
         pLightPos[pPos + 0] = -100000.0f;
         pLightPos[pPos + 1] = -100000.0f;
         pLightPos[pPos + 2] = -100000.0f;
      }
   }
   #if defined(ENABLE_OPENGL) || defined(ENABLE_BGFX)
   m_renderer->m_renderDevice->m_ballShader->SetFloat4v(ShaderUniform::ballLightPos, (vec4 *)lightPos, MAX_LIGHT_SOURCES + MAX_BALL_LIGHT_SOURCES);
   m_renderer->m_renderDevice->m_ballShader->SetFloat4v(ShaderUniform::ballLightEmission, (vec4 *)lightEmission, MAX_LIGHT_SOURCES + MAX_BALL_LIGHT_SOURCES);
   #elif defined(ENABLE_DX9)
   m_renderer->m_renderDevice->m_ballShader->SetFloat4v(ShaderUniform::ballPackedLights, (vec4 *)l, sizeof(CLight) * (MAX_LIGHT_SOURCES + MAX_BALL_LIGHT_SOURCES) / (4 * sizeof(float)));
   #endif

   // Ball roughness (Blinn-Phong power 512), widened per light by its size in the shader (see DoBallLight)
   const vec4 rwem(exp2f(10.0f * 0.8f + 1.0f), 0.f, 1.f, 0.05f);
   m_renderer->m_renderDevice->m_ballShader->SetVector(ShaderUniform::Roughness_WrapL_Edge_Thickness, &rwem);

   // ************************* draw the ball itself ****************************
   Vertex2D antiStretch(1.f, 1.f);
   if (m_renderer->m_ballAntiStretch)
   {
      // To evaluate projection stretch, we project a few points and compute projected bounds then apply opposite stretching on YZ axis.
      // This is somewhat overkill but the maths to do it directly would be fairly complicated to accomodate for the 3 view setup projections
      // and tests did not show a real performance impact (likely because VPX is mainly GPU bound, not CPU)
      // Note that this will only work if view is screen aligned (x axis is left-right, yz is top-down). If view has some free rotation this will fail.
      const Matrix3D &mvp = m_renderer->GetMVP().GetModelViewProj(0);
      bool invalid = false;
      float xMin = FLT_MAX, yMin = FLT_MAX, xMax = -FLT_MAX, yMax = -FLT_MAX;
      invalid = m_ash.computeProjBounds(mvp, m_hitBall.m_d.m_pos.x, m_hitBall.m_d.m_pos.y, zheight, m_hitBall.m_d.m_radius, xMin, xMax, yMin, yMax);
      if (!invalid)
      {
         // compute size of the rendered ball on viewport, then apply reversed viewport rotation, then compute stretch correction
         const int w = m_renderer->m_renderDevice->GetCurrentRenderTarget()->GetWidth();
         const int h = m_renderer->m_renderDevice->GetCurrentRenderTarget()->GetHeight();
         const float viewportRot = -ANGTORAD(m_ptable->GetViewSetup().GetRotation(m_renderer->m_stereo3D, w, h));
         const float c = cosf(viewportRot), s = sinf(viewportRot);
         const float rx = (xMax - xMin) * (float)w;
         const float ry = (yMax - yMin) * (float)h;
         const float sx = fabsf(c * rx - s * ry);
         const float sy = fabsf(s * rx + c * ry);
         // balance stretching/enlarging to avoid having too much size difference between ball at the top / ball at the bottom
         antiStretch.x = 0.5f * (1.0f + sy / sx);
         antiStretch.y = 0.5f * (1.0f + sx / sy);
      }
   }

   const vec4 diffuse = convertColor(m_d.m_color, 1.0f);
   m_renderer->m_renderDevice->m_ballShader->SetVector(ShaderUniform::cBase_Alpha, &diffuse);
   // Ball glow: an emissive tint of the ball (and of its trail), and a halo drawn after the ball (see below)
   const vec4 ballGlow = m_renderer->GetBallGlow();
   m_renderer->m_renderDevice->m_ballShader->SetVector(ShaderUniform::ballGlow, &ballGlow);
   // Alpha blending is always enabled: the raycast antialiases the silhouette through the alpha.
   // TODO The antialiased rim pixels also write depth, so a part behind the ball that is drawn after it (transparent ramp,
   // flasher) is rejected on that ~1 pixel ring. Avoiding it needs discarding below 50% coverage (halves the antialiasing)
   // or a separate draw for the rim
   m_renderer->m_renderDevice->SetRenderState(RenderState::ALPHABLENDENABLE, RenderState::RS_TRUE);
   m_renderer->m_renderDevice->SetRenderState(RenderState::SRCBLEND, RenderState::SRC_ALPHA);
   m_renderer->m_renderDevice->SetRenderState(RenderState::DESTBLEND, RenderState::INVSRC_ALPHA);
   m_renderer->m_renderDevice->SetRenderState(RenderState::BLENDOP, RenderState::BLENDOP_ADD);

#if defined(ENABLE_OPENGL) || defined(ENABLE_DX9)
   // The fragment shader tests the clip plane at the analytic surface point: feed a null plane when clipping is disabled
   // (clip_plane would otherwise hold a stale one). On DX9 the hardware clip plane would clip the impostor quad, so it is disabled for the draw.
   const bool clipPlaneEnabled = m_renderer->m_renderDevice->GetRenderState().GetRenderState(RenderState::CLIPPLANEENABLE) == RenderState::RS_TRUE;
   if (!clipPlaneEnabled)
   {
      const vec4 nullClipPlane(0.f, 0.f, 0.f, 0.f);
      m_renderer->m_renderDevice->m_ballShader->SetVector(ShaderUniform::clip_plane, &nullClipPlane);
   }
#endif

   Matrix3D rot(m_hitBall.m_orientation.m_d[0][0], m_hitBall.m_orientation.m_d[1][0], m_hitBall.m_orientation.m_d[2][0], 0.0f,
                m_hitBall.m_orientation.m_d[0][1], m_hitBall.m_orientation.m_d[1][1], m_hitBall.m_orientation.m_d[2][1], 0.0f,
                m_hitBall.m_orientation.m_d[0][2], m_hitBall.m_orientation.m_d[1][2], m_hitBall.m_orientation.m_d[2][2], 0.0f,
                0.f, 0.f, 0.f, 1.f);
   const Matrix3D scale = Matrix3D::MatrixScale(m_hitBall.m_d.m_radius * antiStretch.x, m_hitBall.m_d.m_radius * antiStretch.y, m_hitBall.m_d.m_radius * antiStretch.y);

   m_renderer->m_renderDevice->SetRenderState(RenderState::ZWRITEENABLE, RenderState::RS_TRUE);
   bool sphericalMapping;
   if (!m_pinballEnv)
   {
      sphericalMapping = false; // Environment texture is an equirectangular map
      m_renderer->m_renderDevice->m_ballShader->SetTexture(ShaderUniform::tex_ball_color, m_renderer->GetBallEnvironment());
   }
   else
   {
      sphericalMapping = m_d.m_pinballEnvSphericalMapping;
      m_renderer->m_renderDevice->m_ballShader->SetTexture(ShaderUniform::tex_ball_color, m_pinballEnv);
   }
   if (m_pinballDecal)
      m_renderer->m_renderDevice->m_ballShader->SetTexture(ShaderUniform::tex_ball_decal, m_pinballDecal);
   else
      m_renderer->m_renderDevice->m_ballShader->SetTextureNull(ShaderUniform::tex_ball_decal);
   m_renderer->m_renderDevice->m_ballShader->SetTechnique(sphericalMapping ? m_d.m_decalMode ? ShaderTechnique::RenderBall_SphericalMap_DecalMode : ShaderTechnique::RenderBall_SphericalMap
                                                     : m_d.m_decalMode ? ShaderTechnique::RenderBall_DecalMode : ShaderTechnique::RenderBall);

   // The ball is rendered as an analytic raytraced impostor: a quad covering its exact projected bounds in clip space. The
   // fragment shader raytraces the unit sphere in its own space (an ellipsoid once transformed, with anti stretch), giving the
   // exact silhouette, surface point, normal and per pixel depth. The vertex shader maps the clip space corners to the camera
   // rays (unprojected, so any projection works: off center, scaled, sheared, orthographic) in view space and in unit sphere
   // space, which interpolate exactly. Both spaces share the ray parameter, giving the view space hit point.
   const ModelViewProj &mvp = m_renderer->GetMVP();
   const unsigned int nEyes = mvp.m_nEyes;
   Matrix3D proj[2], projInv[2];
   std::array<Matrix3D, 2> worldViewInverse, worldViewProj; // Combined with the ball transform once it is known (see below)
   for (unsigned int eye = 0; eye < nEyes; eye++)
   {
      proj[eye] = mvp.GetFlippedProj(eye);
      projInv[eye] = proj[eye];
      projInv[eye].Invert();
      worldViewInverse[eye] = mvp.GetModelViewInverse(eye);
      worldViewProj[eye] = mvp.GetModelViewProj(eye);
   }
   if (nEyes == 1)
   {
      // Copied whole into the command below
      worldViewInverse[1] = worldViewInverse[0];
      worldViewProj[1] = worldViewProj[0];
   }
   m_renderer->m_renderDevice->m_ballShader->SetMatrix(ShaderUniform::matProj, proj, nEyes);
   m_renderer->m_renderDevice->m_ballShader->SetMatrix(ShaderUniform::matProjInv, projInv, nEyes);
   m_renderer->m_renderDevice->SetRenderState(RenderState::CULLMODE, RenderState::CULL_NONE);
   Vertex3D_NoTex2 quadVertices[4] = {}; // Filled at render frame submission time below
#if defined(ENABLE_DX9)
   m_renderer->m_renderDevice->SetRenderState(RenderState::CLIPPLANEENABLE, RenderState::RS_FALSE); // Clip test is performed in the fragment shader
#endif
   m_renderer->m_renderDevice->DrawTexturedQuad(m_renderer->m_renderDevice->m_ballShader, quadVertices, false, 0.f);
#if defined(ENABLE_DX9)
   if (clipPlaneEnabled)
      m_renderer->m_renderDevice->SetRenderState(RenderState::CLIPPLANEENABLE, RenderState::RS_TRUE);
#endif

   // Update render command with the ball position at the render frame submission time
   // This creates a little asynchronism between ball position and the rest of the frame, but slightly reduce latency and increase 
   // ball movement smoothness by aligning its update to the very last moment before submitting render command to the GPU driver.
   // The command is executed on the render thread, while the game thread is performing continuous physics. therefore the ball object
   // may be modified while the update command is executed.
   // Note that this code must be kept in sync with the ball motion blur code
   ShaderState *ss = m_renderer->m_renderDevice->GetCurrentPass()->m_commands.back()->GetShaderState();
   Vertex3D_NoTex2 *const quadVerts = static_cast<Vertex3D_NoTex2 *>(m_renderer->m_renderDevice->GetCurrentPass()->m_commands.back()->GetQuadVertices());

   // Ball glow halo (except in reflection passes, where the ball only keeps its tint): a second impostor quad, covering the ball
   // scaled by the halo size, blended additively after the opaque parts. It is depth tested, so that parts above the ball hide
   // the halo, but writes no depth. Its command is updated with the ball position like the one of the ball (see below)
   ShaderState *ssGlow = nullptr;
   Vertex3D_NoTex2 *quadVertsGlow = nullptr;
   float glowSize = 1.f;
   if (!isReflectionPass && (ballGlow.x > 0.f || ballGlow.y > 0.f || ballGlow.z > 0.f))
   {
      glowSize = ballGlow.w;
      m_renderer->m_renderDevice->SetRenderState(RenderState::ZWRITEENABLE, RenderState::RS_FALSE);
      m_renderer->m_renderDevice->SetRenderState(RenderState::SRCBLEND, RenderState::ONE);
      m_renderer->m_renderDevice->SetRenderState(RenderState::DESTBLEND, RenderState::ONE);
#if defined(ENABLE_DX9)
      m_renderer->m_renderDevice->SetRenderState(RenderState::CLIPPLANEENABLE, RenderState::RS_FALSE); // As for the ball: the clip test is performed in the fragment shader
#endif
      m_renderer->m_renderDevice->m_ballShader->SetTechnique(ShaderTechnique::RenderBallGlow);
      m_renderer->m_renderDevice->DrawTexturedQuad(m_renderer->m_renderDevice->m_ballShader, quadVertices, true, -zheight); // Sorted like a transparent mesh at the ball position (see RenderDevice::DrawMesh)
#if defined(ENABLE_DX9)
      if (clipPlaneEnabled)
         m_renderer->m_renderDevice->SetRenderState(RenderState::CLIPPLANEENABLE, RenderState::RS_TRUE);
#endif
      ssGlow = m_renderer->m_renderDevice->GetCurrentPass()->m_commands.back()->GetShaderState();
      quadVertsGlow = static_cast<Vertex3D_NoTex2 *>(m_renderer->m_renderDevice->GetCurrentPass()->m_commands.back()->GetQuadVertices());
   }

   AddRef(); // The ball may be destroyed by the script, so we need to hold a ref on it until the end of frame command below releases it
   m_renderer->m_renderDevice->AddBeginOfFrameCmd(
      [this, rotScale = rot * scale, ss, quadVerts, ssGlow, quadVertsGlow, glowSize, worldViewInverse, worldViewProj, nEyes, rd = m_renderer->m_renderDevice, scheduleTimestamp = SDL_GetTicksNS() / 1000]()
      {
         // Adjust ball position to latest physics position
         vec3 posl = m_hitBall.m_d.m_pos;
         // If playing also apply velocity extrapolation to account for:
         // - the time elapsed since last physic,
         // - the time between now and when it will be presented,
         // - the time the display will need to actually show it (1ms is just a magic number here)
         if (g_pplayer->IsPlaying())
         {
            const float delay = (float)(static_cast<double>(SDL_GetTicksNS() / 1000 - g_pplayer->m_timeUpdateTimeStamp) / 1000000.) + rd->GetPredictedDisplayDelay() + 0.001f;
            posl += delay * m_hitBall.m_d.m_vel;
         }
         if (m_hitBall.m_d.m_lockedInKicker)
            posl.z -= m_hitBall.m_d.m_radius;
         const Matrix3D m3D_fulll = rotScale * Matrix3D::MatrixTranslate(posl);
         ss->SetMatrix(ShaderUniform::orientation, &m3D_fulll.m[0][0]);

         // View space to unit sphere space, for the impostor raycast (see the shaders)
         const Matrix3D m3D_fullInv = Matrix3D::MatrixInverse(m3D_fulll);
         Matrix3D viewToObj[2];
         float xMin = FLT_MAX, xMax = -FLT_MAX, yMin = FLT_MAX, yMax = -FLT_MAX, zMin = FLT_MAX;
         bool inFront = true;
         for (unsigned int eye = 0; eye < nEyes; eye++)
         {
            viewToObj[eye] = worldViewInverse[eye] * m3D_fullInv;
            // The impostor quad covers the projected bounds of the ball at its latest position, union of both eyes
            inFront &= AccumulateUnitSphereClipBounds(m3D_fulll * worldViewProj[eye], xMin, xMax, yMin, yMax, zMin);
         }
         ss->SetMatrix(ShaderUniform::ballViewToObj, &viewToObj[0].m[0][0], nEyes);

         float xL = xMin, xR = xMax, yB = yMin, yT = yMax, z = zMin;
         if (!inFront)
         {
            // Ball is behind/partially behind the camera: fall back to a fullscreen quad at near depth, and let the
            // fragment shader raycast sort out the visible part (the sphere is still tested analytically)
            xL = yB = -1.f;
            xR = yT = 1.f;
            z = 0.f;
         }
         else
         {
            // Add about a pixel for the antialiased rim, and move the quad slightly in front of the nearest surface depth
            constexpr float padXY = 0.002f;
            xL -= padXY;
            xR += padXY;
            yB -= padXY;
            yT += padXY;
            z = max(0.f, z - 0.001f);
         }
         quadVerts[0] = { xL, yB, z, 0.f, 0.f, 0.f, 0.f, 0.f };
         quadVerts[1] = { xR, yB, z, 0.f, 0.f, 0.f, 0.f, 0.f };
         quadVerts[2] = { xL, yT, z, 0.f, 0.f, 0.f, 0.f, 0.f };
         quadVerts[3] = { xR, yT, z, 0.f, 0.f, 0.f, 0.f, 0.f };

         // Ball glow halo: same rays (the shader raycasts the halo sphere in the unit sphere space of the ball), on a quad
         // covering the projected bounds of the ball scaled by the halo size
         if (ssGlow)
         {
            ssGlow->SetMatrix(ShaderUniform::orientation, &m3D_fulll.m[0][0]);
            ssGlow->SetMatrix(ShaderUniform::ballViewToObj, &viewToObj[0].m[0][0], nEyes);
            xMin = yMin = zMin = FLT_MAX;
            xMax = yMax = -FLT_MAX;
            inFront = true;
            const Matrix3D glowFull = Matrix3D::MatrixScale(glowSize) * m3D_fulll;
            for (unsigned int eye = 0; eye < nEyes; eye++)
               inFront &= AccumulateUnitSphereClipBounds(glowFull * worldViewProj[eye], xMin, xMax, yMin, yMax, zMin);
            if (inFront)
            {
               constexpr float padXY = 0.002f;
               xL = xMin - padXY;
               xR = xMax + padXY;
               yB = yMin - padXY;
               yT = yMax + padXY;
               z = max(0.f, zMin - 0.001f);
            }
            else
            {
               xL = yB = -1.f;
               xR = yT = 1.f;
               z = 0.f;
            }
            quadVertsGlow[0] = { xL, yB, z, 0.f, 0.f, 0.f, 0.f, 0.f };
            quadVertsGlow[1] = { xR, yB, z, 0.f, 0.f, 0.f, 0.f, 0.f };
            quadVertsGlow[2] = { xL, yT, z, 0.f, 0.f, 0.f, 0.f, 0.f };
            quadVertsGlow[3] = { xR, yT, z, 0.f, 0.f, 0.f, 0.f, 0.f };
         }
      });
   // Release from an end of frame command, as these also run when the frame is discarded (begin of frame commands are then dropped)
   m_renderer->m_renderDevice->AddEndOfFrameCmd(
      [this]()
      {
         // Release on main thread as Ball methods are not multithreaded
         g_pplayer->m_pluginManager.GetMsgAPI().RunOnMainThread(g_pplayer->m_pluginAPI.GetVPXEndPointId(), 0.0, [](void *userData) { static_cast<Ball *>(userData)->Release(); }, this);
      });

   if (m_renderer->m_renderDevice->m_noMovingBalls && m_hitBall.m_d.m_vel.LengthSquared() > 0.1f)
      m_renderer->m_renderDevice->m_noMovingBalls = false;

   // draw debug points for visualizing ball rotation (this uses point rendering which is a deprecated feature, not available in OpenGL ES)
   #if defined(DEBUG_BALL_SPIN) && !defined(__OPENGLES__)
   if (g_pplayer->m_liveUI->IsShowingFPSDetails())
   {
      const float pointSize = 5.f * (float)m_renderer->m_renderDevice->GetCurrentRenderTarget()->GetWidth() / 1920.0f;
      // this is buggy as we set the point size directly while the render command is used later on, but this is the only place where point rendering is used so it's ok for now
      #if defined(ENABLE_BGFX)
      // FIXME BGFX implement point rendering for ball debug
      #elif defined(ENABLE_OPENGL)
      glPointSize(pointSize);
      #elif defined(ENABLE_DX9)
      CHECKD3D(m_renderer->m_renderDevice->GetCoreDevice()->SetRenderState(D3DRS_POINTSIZE, float_as_uint(pointSize)));
      #endif
      m_renderer->m_renderDevice->ResetRenderState();
      m_renderer->m_renderDevice->m_ballShader->SetTechnique(ShaderTechnique::RenderBall_Debug);
      m_renderer->m_renderDevice->DrawMesh(m_renderer->m_renderDevice->m_ballShader, false, pos, 0.f, m_renderer->m_ballDebugPoints, RenderDevice::POINTLIST, 0, m_renderer->m_ballDebugPoints->m_vb->m_count);
   }
   #endif

   // ball trails (except in reflection passes)
   if (m_renderer->m_trailForBalls && m_renderer->m_ballTrailStrength > 0.f && !isReflectionPass)
   {
      Vertex3D_NoTex2 vertices[MAX_BALL_TRAIL_POS * 2];
      unsigned int nVertices = 0;
      for (int i2 = 0; i2 < MAX_BALL_TRAIL_POS - 1; ++i2)
      {
         const Vertex3Ds &pos1 = m_hitBall.GetOldPosition(g_pplayer->m_time_msec - 10 * i2);
         if (pos1.x == FLT_MAX)
            continue;
         const Vertex3Ds &pos2 = m_hitBall.GetOldPosition(g_pplayer->m_time_msec - 10 * (i2 + 1));
         if (pos2.x == FLT_MAX)
            continue;

         Vertex3Ds vec(pos2.x - pos1.x, pos2.y - pos1.y, pos2.z - pos1.z);
         const float ls = vec.LengthSquared();
         if (ls <= 1e-3f)
            continue; // Too small => discard

         const float length = sqrtf(ls);
         const float bc = m_renderer->m_ballTrailStrength * powf(1.f - 1.f / max(length, 1.0f), 64.0f); //!! 64=magic alpha falloff
         const float r = min(m_hitBall.m_d.m_radius*0.9f, 2.0f*m_hitBall.m_d.m_radius / powf((float)(i2 + 2), 0.6f)); //!! consts are for magic radius falloff
         if (bc <= 0.f && r <= 1e-3f)
            continue; // Fully faded out or radius too small => discard

         vec *= 1.0f / sqrtf(ls);
         constexpr Vertex3Ds up{0.f, 0.f, 1.f}; // TODO Should be camera axis instead of fixed vertical
         const Vertex3Ds n = CrossProduct(vec, up) * r;

         Vertex3D_NoTex2 quadVertices[4];
         quadVertices[0].x = pos1.x - n.x;
         quadVertices[0].y = pos1.y - n.y;
         quadVertices[0].z = pos1.z - n.z;
         quadVertices[1].x = pos1.x + n.x;
         quadVertices[1].y = pos1.y + n.y;
         quadVertices[1].z = pos1.z + n.z;
         quadVertices[2].x = pos2.x + n.x;
         quadVertices[2].y = pos2.y + n.y;
         quadVertices[2].z = pos2.z + n.z;
         quadVertices[3].x = pos2.x - n.x;
         quadVertices[3].y = pos2.y - n.y;
         quadVertices[3].z = pos2.z - n.z;

         quadVertices[0].nx = quadVertices[1].nx = quadVertices[2].nx = quadVertices[3].nx = saturate(bc); //!! abuses normal for now for the color/alpha

         quadVertices[0].tu = 0.5f + (float)(i2) * (float)(1.0 / (2.0 * (MAX_BALL_TRAIL_POS - 1)));
         quadVertices[0].tv = 0.f;
         quadVertices[1].tu = quadVertices[0].tu;
         quadVertices[1].tv = 1.f;
         quadVertices[2].tu = 0.5f + (float)(i2 + 1) * (float)(1.0 / (2.0 * (MAX_BALL_TRAIL_POS - 1)));
         quadVertices[2].tv = 1.f;
         quadVertices[3].tu = quadVertices[2].tu;
         quadVertices[3].tv = 0.f;

         if (nVertices == 0)
         { // First quad: just commit it
            vertices[0] = quadVertices[0];
            vertices[1] = quadVertices[1];
            vertices[2] = quadVertices[3];
            vertices[3] = quadVertices[2];
            nVertices += 4;
         }
         else
         { // Following quads: blend with the previous points
            vertices[nVertices - 2].x = (quadVertices[0].x + vertices[nVertices - 2].x) * 0.5f;
            vertices[nVertices - 2].y = (quadVertices[0].y + vertices[nVertices - 2].y) * 0.5f;
            vertices[nVertices - 2].z = (quadVertices[0].z + vertices[nVertices - 2].z) * 0.5f;
            vertices[nVertices - 1].x = (quadVertices[1].x + vertices[nVertices - 1].x) * 0.5f;
            vertices[nVertices - 1].y = (quadVertices[1].y + vertices[nVertices - 1].y) * 0.5f;
            vertices[nVertices - 1].z = (quadVertices[1].z + vertices[nVertices - 1].z) * 0.5f;
            vertices[nVertices    ] =    quadVertices[3];
            vertices[nVertices + 1] =    quadVertices[2];
            nVertices += 2;
         }
      }
      if (nVertices > 0 && m_renderer->m_ballTrailMeshBufferPos + nVertices <= m_renderer->m_ballTrailMeshBuffer->m_vb->m_count)
      {
         Vertex3D_NoTex2 *bufvb;
         m_renderer->m_ballTrailMeshBuffer->m_vb->Lock(bufvb, m_renderer->m_ballTrailMeshBufferPos * sizeof(Vertex3D_NoTex2), nVertices * sizeof(Vertex3D_NoTex2));
         memcpy(bufvb, vertices, nVertices * sizeof(Vertex3D_NoTex2));
         m_renderer->m_ballTrailMeshBuffer->m_vb->Unlock();
         m_renderer->m_renderDevice->ResetRenderState();
         m_renderer->m_renderDevice->SetRenderState(RenderState::CULLMODE, RenderState::CULL_NONE);
         m_renderer->m_renderDevice->SetRenderState(RenderState::ZWRITEENABLE, RenderState::RS_FALSE);
         m_renderer->m_renderDevice->SetRenderState(RenderState::ALPHABLENDENABLE, RenderState::RS_TRUE);
         m_renderer->m_renderDevice->SetRenderState(RenderState::SRCBLEND, RenderState::SRC_ALPHA);
         m_renderer->m_renderDevice->SetRenderState(RenderState::DESTBLEND, RenderState::INVSRC_ALPHA);
         m_renderer->m_renderDevice->SetRenderState(RenderState::BLENDOP, RenderState::BLENDOP_ADD);
         m_renderer->m_renderDevice->m_ballShader->SetTechnique(ShaderTechnique::RenderBallTrail);
         m_renderer->m_renderDevice->DrawMesh(m_renderer->m_renderDevice->m_ballShader, true, pos, 0.f, m_renderer->m_ballTrailMeshBuffer, RenderDevice::TRIANGLESTRIP, m_renderer->m_ballTrailMeshBufferPos, nVertices);
         m_renderer->m_ballTrailMeshBufferPos += nVertices;
      }
   }
}

#pragma endregion


#pragma region ScriptProxy

STDMETHODIMP Ball::get_X(float *pVal)
{
   *pVal = m_hitBall.m_d.m_pos.x;
   return S_OK;
}

STDMETHODIMP Ball::put_X(float newVal)
{
   m_hitBall.m_d.m_pos.x = newVal;
   return S_OK;
}

STDMETHODIMP Ball::get_Y(float *pVal)
{
   *pVal = m_hitBall.m_d.m_pos.y;
   return S_OK;
}

STDMETHODIMP Ball::put_Y(float newVal)
{
   m_hitBall.m_d.m_pos.y = newVal;
   return S_OK;
}

STDMETHODIMP Ball::get_Z(float *pVal)
{
   *pVal = m_hitBall.m_d.m_pos.z;
   return S_OK;
}

STDMETHODIMP Ball::put_Z(float newVal)
{
   m_hitBall.m_d.m_pos.z = newVal;
   return S_OK;
}

STDMETHODIMP Ball::get_VelX(float *pVal)
{
   *pVal = m_hitBall.m_d.m_vel.x;
   return S_OK;
}

STDMETHODIMP Ball::put_VelX(float newVal)
{
   m_hitBall.m_d.m_vel.x = newVal;
   return S_OK;
}

STDMETHODIMP Ball::get_VelY(float *pVal)
{
   *pVal = m_hitBall.m_d.m_vel.y;
   return S_OK;
}

STDMETHODIMP Ball::put_VelY(float newVal)
{
   m_hitBall.m_d.m_vel.y = newVal;
   return S_OK;
}

STDMETHODIMP Ball::get_VelZ(float *pVal)
{
   *pVal = m_hitBall.m_d.m_vel.z;
   return S_OK;
}

STDMETHODIMP Ball::put_VelZ(float newVal)
{
   m_hitBall.m_d.m_vel.z = newVal;
   return S_OK;
}

STDMETHODIMP Ball::get_AngVelX(float *pVal)
{
   *pVal = m_hitBall.m_angularmomentum.x / m_hitBall.Inertia();
   return S_OK;
}

STDMETHODIMP Ball::get_AngVelY(float *pVal)
{
   *pVal = m_hitBall.m_angularmomentum.y / m_hitBall.Inertia();
   return S_OK;
}

STDMETHODIMP Ball::get_AngVelZ(float *pVal)
{
   *pVal = m_hitBall.m_angularmomentum.z / m_hitBall.Inertia();
   return S_OK;
}

STDMETHODIMP Ball::get_AngMomX(float *pVal)
{
   *pVal = m_hitBall.m_angularmomentum.x;
   return S_OK;
}

STDMETHODIMP Ball::put_AngMomX(float newVal)
{
   m_hitBall.m_angularmomentum.x = newVal;
   return S_OK;
}

STDMETHODIMP Ball::get_AngMomY(float *pVal)
{
   *pVal = m_hitBall.m_angularmomentum.y;
   return S_OK;
}

STDMETHODIMP Ball::put_AngMomY(float newVal)
{
   m_hitBall.m_angularmomentum.y = newVal;
   return S_OK;
}

STDMETHODIMP Ball::get_AngMomZ(float *pVal)
{
   *pVal = m_hitBall.m_angularmomentum.z;
   return S_OK;
}

STDMETHODIMP Ball::put_AngMomZ(float newVal)
{
   m_hitBall.m_angularmomentum.z = newVal;
   return S_OK;
}

STDMETHODIMP Ball::get_Color(OLE_COLOR *pVal)
{
   *pVal = m_d.m_color;
   return S_OK;
}

STDMETHODIMP Ball::put_Color(OLE_COLOR newVal)
{
   m_d.m_color = newVal;
   return S_OK;
}

STDMETHODIMP Ball::get_Image(BSTR *pVal)
{
   *pVal = MakeWideBSTR(m_d.m_szImage);
   return S_OK;
}

STDMETHODIMP Ball::put_Image(BSTR newVal)
{
   m_d.m_szImage = MakeString(newVal);
   Texture *const tex = m_ptable->GetImage(m_d.m_szImage);
   if (tex)
      m_pinballEnv = tex;
   else
      m_pinballEnv = nullptr;
   return S_OK;
}

STDMETHODIMP Ball::get_FrontDecal(BSTR *pVal)
{
   *pVal = MakeWideBSTR(m_d.m_imageDecal);
   return S_OK;
}

STDMETHODIMP Ball::put_FrontDecal(BSTR newVal)
{
   m_d.m_imageDecal = MakeString(newVal);
   Texture *const tex = m_ptable->GetImage(m_d.m_imageDecal);
   if (tex)
   {
      if (tex->IsHDR())
      {
         ShowError("Cannot use a HDR image (.exr/.hdr) here");
         return E_FAIL;
      }
      m_pinballDecal = tex;
   }
   else
      m_pinballDecal = nullptr;
   return S_OK;
}

STDMETHODIMP Ball::get_DecalMode(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_d.m_decalMode);
   return S_OK;
}

STDMETHODIMP Ball::put_DecalMode(VARIANT_BOOL newVal)
{
   m_d.m_decalMode = VBTOb(newVal);
   return S_OK;
}

STDMETHODIMP Ball::get_Mass(float *pVal)
{
   *pVal = m_hitBall.m_d.m_mass;
   return S_OK;
}

STDMETHODIMP Ball::put_Mass(float newVal)
{
   m_hitBall.m_d.m_mass = newVal;
   return S_OK;
}

STDMETHODIMP Ball::get_ID(int *pVal)
{
   *pVal = m_id;
   return S_OK;
}

STDMETHODIMP Ball::put_ID(int newVal)
{
   // ID is not mutable (to guarantee a unique id)
   if (m_id != newVal)
      return E_FAIL;
   return S_OK;
}

STDMETHODIMP Ball::get_Radius(float *pVal)
{
   *pVal = m_hitBall.m_d.m_radius;
   return S_OK;
}

STDMETHODIMP Ball::put_Radius(float newVal)
{
   m_hitBall.m_d.m_radius = newVal;
   return S_OK;
}

STDMETHODIMP Ball::get_BulbIntensityScale(float *pVal)
{
   *pVal = m_d.m_bulb_intensity_scale;
   return S_OK;
}

STDMETHODIMP Ball::put_BulbIntensityScale(float newVal)
{
   m_d.m_bulb_intensity_scale = newVal;
   return S_OK;
}

STDMETHODIMP Ball::get_ReflectionEnabled(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_d.m_reflectionEnabled);
   return S_OK;
}

STDMETHODIMP Ball::put_ReflectionEnabled(VARIANT_BOOL newVal)
{
   m_d.m_reflectionEnabled = VBTOb(newVal);
   return S_OK;
}

STDMETHODIMP Ball::get_PlayfieldReflectionScale(float *pVal)
{
   *pVal = m_d.m_playfieldReflectionStrength;
   return S_OK;
}

STDMETHODIMP Ball::put_PlayfieldReflectionScale(float newVal)
{
   m_d.m_playfieldReflectionStrength = newVal;
   return S_OK;
}

STDMETHODIMP Ball::get_ForceReflection(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_d.m_forceReflection);
   return S_OK;
}

STDMETHODIMP Ball::put_ForceReflection(VARIANT_BOOL newVal)
{
   m_d.m_forceReflection = VBTOb(newVal);
   return S_OK;
}

STDMETHODIMP Ball::get_Visible(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_d.m_visible);
   return S_OK;
}

STDMETHODIMP Ball::put_Visible(VARIANT_BOOL newVal)
{
   m_d.m_visible = VBTOb(newVal);
   return S_OK;
}

STDMETHODIMP Ball::DestroyBall(int *pVal)
{
   int cnt = 0;
   if (g_pplayer)
   {
      ++cnt;
      Ball *const b = g_pplayer->m_pactiveball;
      g_pplayer->m_pactiveball = nullptr;
      g_pplayer->DestroyBall(b);
   }
   if (pVal) *pVal = cnt;
   return S_OK;
}

#pragma endregion
