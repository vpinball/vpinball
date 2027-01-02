// license:GPLv3+

#include "core/stdafx.h"
#include "flasher.h"

#include "core/VPApp.h"
#include "core/VPXPluginAPIImpl.h"
#include "math/matrix.h"
#include "parts/Collection.h"
#include "parts/light.h"
#include "physics/collideex.h"
#include "physics/PhysicsEngine.h"
#include "renderer/IndexBuffer.h"
#include "renderer/Renderer.h"
#include "renderer/Shader.h"
#include "renderer/trace.h"
#include "renderer/VertexBuffer.h"
#include "utils/color.h"


Flasher::~Flasher()
{
   assert(m_renderer == nullptr); // RenderRelease must be explicitly called before deleting this object
}

Flasher *Flasher::CopyForPlay() const
{
   STANDARD_EDITABLE_WITH_DRAGPOINT_COPY_FOR_PLAY_IMPL(Flasher, m_curve)
   return dst;
}

void Flasher::InitShape(const float x, const float y)
{
   if (m_curve.GetPoints().empty())
   {
      // First time shape has been set to custom - set up some points
      constexpr float size = 100.0f;

      m_curve.PushPoint(std::make_unique<DragPoint>(&m_curve, x - size * 0.5f, y - size * 0.5f, 0.f, false));
      m_curve.PushPoint(std::make_unique<DragPoint>(&m_curve, x - size * 0.5f, y + size * 0.5f, 0.f, false));
      m_curve.PushPoint(std::make_unique<DragPoint>(&m_curve, x + size * 0.5f, y + size * 0.5f, 0.f, false));
      m_curve.PushPoint(std::make_unique<DragPoint>(&m_curve, x + size * 0.5f, y - size * 0.5f, 0.f, false));
   }
}

HRESULT Flasher::Init(const float x, const float y, const bool fromMouseClick, const bool forPlay)
{
   SetDefaults(fromMouseClick);
   m_d.m_isVisible = true;
   m_d.m_rotX = 0.0f;
   m_d.m_rotY = 0.0f;
   m_d.m_rotZ = 0.0f;
   InitShape(x , y);
   return S_OK;
}

void Flasher::SetDefaults(const bool fromMouseClick)
{
#define LinkProp(field, prop) field = fromMouseClick ? g_settingsService.GetAppSettings().GetDefaultPropsFlasher_##prop() : Settings::GetDefaultPropsFlasher_##prop##_Default()
   LinkProp(m_d.m_height, Height);
   LinkProp(m_d.m_rotX, RotX);
   LinkProp(m_d.m_rotY, RotY);
   LinkProp(m_d.m_rotZ, RotZ);
   LinkProp(m_d.m_color, Color);
   LinkProp(m_d.m_szImageA, ImageA);
   LinkProp(m_d.m_szImageB, ImageB);
   LinkProp(m_d.m_alpha, Opacity);
   LinkProp(m_d.m_modulate_vs_add, ModulateVsAdd);
   LinkProp(m_d.m_filterAmount, FilterAmount);
   LinkProp(m_d.m_isVisible, Visible);
   LinkProp(m_d.m_addBlend, AddBlend);
   int renderMode;
   LinkProp(renderMode, RenderMode);
   m_d.m_renderMode = (FlasherData::RenderMode)renderMode;
   LinkProp(m_d.m_displayTexture, DisplayTexture);
   LinkProp(m_d.m_imagealignment, ImageMode);
   LinkProp(m_d.m_filter, Filter);
   LinkProp(m_timerEnabled, TimerEnabled);
   LinkProp(m_timerInterval, TimerInterval);
   m_d.m_intensity_scale = 1.0f;
   m_inPlayState = m_d.m_isVisible;
#undef LinkProp
}

void Flasher::WriteRegDefaults()
{
#define LinkProp(field, prop) g_settingsService.GetAppSettings().SetDefaultPropsFlasher_##prop(field, false)
   LinkProp(m_d.m_height, Height);
   LinkProp(m_d.m_rotX, RotX);
   LinkProp(m_d.m_rotY, RotY);
   LinkProp(m_d.m_rotZ, RotZ);
   LinkProp(m_d.m_color, Color);
   LinkProp(m_d.m_szImageA, ImageA);
   LinkProp(m_d.m_szImageB, ImageB);
   LinkProp(m_d.m_alpha, Opacity);
   LinkProp(m_d.m_modulate_vs_add, ModulateVsAdd);
   LinkProp(m_d.m_filterAmount, FilterAmount);
   LinkProp(m_d.m_isVisible, Visible);
   LinkProp(m_d.m_addBlend, AddBlend);
   LinkProp(m_d.m_renderMode, RenderMode);
   LinkProp(m_d.m_displayTexture, DisplayTexture);
   LinkProp(m_d.m_imagealignment, ImageMode);
   LinkProp(m_d.m_filter, Filter);
   LinkProp(m_timerEnabled, TimerEnabled);
   LinkProp(m_timerInterval, TimerInterval);
#undef LinkProp
}

void Flasher::PhysicSetup(PhysicsEngine* physics, const bool isUI)
{
   if (isUI)
   {
      vector<RenderVertex> vvertex;
      m_curve.GetRgVertex(vvertex);
      if (vvertex.empty())
         return;

      const int cvertex = (int)vvertex.size();
      vector<Vertex3Ds> rgv3d(cvertex);

      const float height = m_d.m_height;
      const Vertex2D &center = m_curve.GetCenter();
      // The UI quadtree is a single quadtree in the playfield space: UI colliders bake the part's reference space transform
      const Matrix3D tempMatrix = Matrix3D::MatrixTranslate(-center.x, -center.y, 0.f)
         * (((Matrix3D::MatrixRotateZ(ANGTORAD(m_d.m_rotZ)) * Matrix3D::MatrixRotateY(ANGTORAD(m_d.m_rotY))) * Matrix3D::MatrixRotateX(ANGTORAD(m_d.m_rotX)))
            * Matrix3D::MatrixTranslate(center.x, center.y, height))
         * m_ptable->GetSceneLayout().GetSpaceToPlayfieldTransform(GetReferenceSpace()).m_transform;

      for (int i = 0; i < cvertex; i++)
      {
         Vertex3Ds v = tempMatrix *Vertex3Ds(vvertex[i].x, vvertex[i].y, 0.f);
         rgv3d[i].x = v.x;
         rgv3d[i].y = v.y;
         rgv3d[i].z = v.z;
      }

      // The shape may be arbitrarily tilted (rotX/rotY): use triangles, whose 3D
      // inside test works at any orientation, instead of the XY-only Hit3DPoly
      for (int i = 0; i + 2 < cvertex; ++i)
      {
         const Vertex3Ds rgv[3] = { rgv3d[0], rgv3d[i + 1], rgv3d[i + 2] };
         if (CrossProduct(rgv[2] - rgv[0], rgv[1] - rgv[0]).LengthSquared() < 0.01f)
            continue; // degenerate sliver: nothing to pick (matches HitTriangle's degenerate threshold)
         AddHitObject(physics, new HitTriangle(this, rgv, physics->GetPhysicProfile()), isUI);
      }
   }
}

void Flasher::PhysicRelease(PhysicsEngine *physics, const bool isUI) { ReleaseHitObjects(isUI); }

void Flasher::FlipY(const Vertex2D& pvCenter)
{
   m_curve.FlipPointY(pvCenter);
}

void Flasher::FlipX(const Vertex2D& pvCenter)
{
   m_curve.FlipPointX(pvCenter);
}

void Flasher::Rotate(const float ang, const Vertex2D &center, const bool useElementCenter) { m_curve.RotatePoints(ang, useElementCenter ? m_curve.GetCenter() : center); }

void Flasher::Scale(const float scalex, const float scaley, const Vertex2D &center, const bool useElementCenter)
{
   m_curve.ScalePoints(scalex, scaley, useElementCenter ? m_curve.GetCenter() : center);
}

void Flasher::Translate(const Vertex2D &offset)
{
   m_curve.TranslatePoints(offset);
   for (auto &vert : m_vertices)
   {
      vert.x += offset.x;
      vert.y += offset.y;
   }
   m_dynamicVertexBufferRegenerate = true;
}

void Flasher::AddPoint(const Vertex2D &v, const bool smooth)
{
   vector<RenderVertex> vvertex;
   m_curve.GetRgVertex(vvertex);

   Vertex2D vOut;
   int iSeg;
   ClosestPointOnPolygon(vvertex, v, vOut, iSeg, true);

   // Go through vertices (including iSeg itself) counting control points until iSeg
   int icp = 0;
   for (int i = 0; i < (iSeg + 1); i++)
      if (vvertex[i].controlPoint)
         icp++;

   m_curve.InsertPoint(icp, std::make_unique<DragPoint>(&m_curve, vOut.x, vOut.y, 0.f, smooth)); // push the second point forward, and replace it with this one.  Should work when index2 wraps.
}

void Flasher::UpdatePoint(int index, float x, float y)
{
     const auto &pdp = m_curve.GetPoints()[index];
     pdp->SetX(x);
     pdp->SetY(y);
     m_curve.OnPointsModified();
}

void Flasher::Save(IObjectWriter& writer, const bool saveForUndo)
{
   writer.WriteFloat(FID(FHEI), m_d.m_height);
   writer.WriteFloat(FID(FROX), m_d.m_rotX);
   writer.WriteFloat(FID(FROY), m_d.m_rotY);
   writer.WriteFloat(FID(FROZ), m_d.m_rotZ);
   writer.WriteInt(FID(COLR), m_d.m_color);
   writer.WriteBool(FID(TMON), m_timerEnabled);
   writer.WriteInt(FID(TMIN), m_timerInterval);
   writer.WriteWideString(FID(NAME), MakeWString(m_name));
   writer.WriteString(FID(IMAG), m_d.m_szImageA);
   writer.WriteString(FID(IMAB), m_d.m_szImageB);
   writer.WriteInt(FID(FALP), m_d.m_alpha);
   writer.WriteFloat(FID(MOVA), m_d.m_modulate_vs_add);
   writer.WriteBool(FID(FVIS), m_d.m_isVisible);
   writer.WriteBool(FID(DSPT), m_d.m_displayTexture);
   writer.WriteInt(FID(ADDB), m_d.m_addBlend); // was a bool, so older versions still load it, but reading AB_ABSORB as AB_ADD
   writer.WriteInt(FID(RDMD), m_d.m_renderMode);
   writer.WriteInt(FID(RSTL), m_d.m_renderStyle);
   writer.WriteFloat(FID(GRGH), m_d.m_glassRoughness);
   writer.WriteInt(FID(GAMB), m_d.m_glassAmbient);
   writer.WriteFloat(FID(GTOP), m_d.m_glassPadTop);
   writer.WriteFloat(FID(GBOT), m_d.m_glassPadBottom);
   writer.WriteFloat(FID(GLFT), m_d.m_glassPadLeft);
   writer.WriteFloat(FID(GRHT), m_d.m_glassPadRight);
   writer.WriteString(FID(LINK), m_d.m_imageSrcLink);
   writer.WriteFloat(FID(FLDB), m_d.m_depthBias);
   writer.WriteInt(FID(ALGN), m_d.m_imagealignment);
   writer.WriteInt(FID(FILT), m_d.m_filter);
   writer.WriteInt(FID(FIAM), m_d.m_filterAmount);
   writer.WriteString(FID(LMAP), m_d.m_szLightmap);
   writer.WriteString(FID(SLNK), m_d.m_stateSrcLink);
   writer.WriteBool(FID(BGLS), m_desktopBackdrop);
   SaveSharedEditableFields(writer);
   m_curve.SavePoints(writer);
   writer.EndObject();
}

void Flasher::ClearForOverwrite()
{
   m_curve.ClearPoints();
}


void Flasher::Load(IObjectReader& reader)
{
   SetDefaults(false);
   reader.AsObject(
      [this](int tag, IObjectReader& reader)
      {
         switch (tag)
         {
         case FID(FHEI): m_d.m_height = reader.AsFloat(); break;
         case FID(FROX): m_d.m_rotX = reader.AsFloat(); break;
         case FID(FROY): m_d.m_rotY = reader.AsFloat(); break;
         case FID(FROZ): m_d.m_rotZ = reader.AsFloat(); break;
         case FID(COLR): m_d.m_color = reader.AsInt(); break;
         case FID(TMON): m_timerEnabled = reader.AsBool(); break;
         case FID(TMIN): m_timerInterval = reader.AsInt(); break;
         case FID(IMAG): m_d.m_szImageA = reader.AsString(); break;
         case FID(IMAB): m_d.m_szImageB = reader.AsString(); break;
         case FID(FALP): m_d.m_alpha = max(0, reader.AsInt()); break;
         case FID(MOVA): m_d.m_modulate_vs_add = reader.AsFloat(); break;
         case FID(NAME): m_name = MakeString(reader.AsWideString()); break;
         case FID(FVIS): m_d.m_isVisible = reader.AsBool(); break;
         case FID(ADDB): m_d.m_addBlend = clamp(reader.AsInt(), (int)FlasherData::AB_NONE, (int)FlasherData::AB_ABSORB); break;
         case FID(IDMD):
         {
            bool m;
            m = reader.AsBool();
            m_d.m_renderMode = m ? FlasherData::DMD : FlasherData::FLASHER;
         }
         break; // Backward compatibility for table 10.8 and before
         case FID(RDMD): m_d.m_renderMode = static_cast<FlasherData::RenderMode>(reader.AsInt()); break;
         case FID(RSTL): m_d.m_renderStyle = reader.AsInt(); break;
         case FID(LINK): m_d.m_imageSrcLink = reader.AsString(); break;
         case FID(GRGH): m_d.m_glassRoughness = reader.AsFloat(); break;
         case FID(GAMB): m_d.m_glassAmbient = reader.AsInt(); break;
         case FID(GTOP): m_d.m_glassPadTop = reader.AsFloat(); break;
         case FID(GBOT): m_d.m_glassPadBottom = reader.AsFloat(); break;
         case FID(GLFT): m_d.m_glassPadLeft = reader.AsFloat(); break;
         case FID(GRHT): m_d.m_glassPadRight = reader.AsFloat(); break;
         case FID(BGLS): m_desktopBackdrop = reader.AsBool(); break;
         case FID(DSPT): m_d.m_displayTexture = reader.AsBool(); break;
         case FID(FLDB): m_d.m_depthBias = reader.AsFloat(); break;
         case FID(ALGN): m_d.m_imagealignment = static_cast<RampImageAlignment>(reader.AsInt()); break;
         case FID(FILT): m_d.m_filter = static_cast<Filters>(reader.AsInt()); break;
         case FID(FIAM): m_d.m_filterAmount = reader.AsInt(); break;
         case FID(LMAP): m_d.m_szLightmap = reader.AsString(); break;
         case FID(SLNK): m_d.m_stateSrcLink = reader.AsString(); break;
         case FID(DPNT): m_curve.LoadPointToken(reader); break;
         case FID(FLAX): reader.AsFloat(); break; // Center X: Removed as it has always been computed from dragpoints
         case FID(FLAY): reader.AsFloat(); break; // Center Y: Removed as it has always been computed from dragpoints
         default: LoadSharedEditableField(tag, reader); break;
         }
         return true;
      });
   m_inPlayState = m_d.m_isVisible;
   if (m_d.m_renderMode == FlasherData::EXT_RENDER)
      m_d.m_renderStyle = clamp(m_d.m_renderStyle, (int)VPXWindowId::VPXWINDOW_Backglass, (int)VPXWindowId::VPXWINDOW_Topper);
}

STDMETHODIMP Flasher::InterfaceSupportsErrorInfo(REFIID riid)
{
   static const IID* arr[] =
   {
      &IID_IFlasher
   };

   for (size_t i = 0; i < std::size(arr); i++)
      if (InlineIsEqualGUID(*arr[i], riid))
         return S_OK;

   return S_FALSE;
}

STDMETHODIMP Flasher::get_X(float *pVal)
{
   *pVal = m_curve.GetCenter().x;
   return S_OK;
}

STDMETHODIMP Flasher::put_X(float newVal)
{
   if (const float center = m_curve.GetCenter().x; center != newVal)
      Translate(Vertex2D(newVal - center, 0.f));

   return S_OK;
}

STDMETHODIMP Flasher::get_Y(float *pVal)
{
   *pVal = m_curve.GetCenter().y;
   return S_OK;
}

STDMETHODIMP Flasher::put_Y(float newVal)
{
   if (const float center = m_curve.GetCenter().y; center != newVal)
      Translate(Vertex2D(0.f, newVal - center));

   return S_OK;
}

STDMETHODIMP Flasher::get_RotX(float *pVal)
{
   *pVal = m_d.m_rotX;
   return S_OK;
}

STDMETHODIMP Flasher::put_RotX(float newVal)
{
   if (m_d.m_rotX != newVal)
   {
      m_d.m_rotX = newVal;
      m_dynamicVertexBufferRegenerate = true;
   }

   return S_OK;
}

STDMETHODIMP Flasher::get_RotY(float *pVal)
{
   *pVal = m_d.m_rotY;
   return S_OK;
}

STDMETHODIMP Flasher::put_RotY(float newVal)
{
   if (m_d.m_rotY != newVal)
   {
      m_d.m_rotY = newVal;
      m_dynamicVertexBufferRegenerate = true;
   }

   return S_OK;
}

STDMETHODIMP Flasher::get_RotZ(float *pVal)
{
   *pVal = m_d.m_rotZ;
   return S_OK;
}

STDMETHODIMP Flasher::put_RotZ(float newVal)
{
   if (m_d.m_rotZ != newVal)
   {
      m_d.m_rotZ = newVal;
      m_dynamicVertexBufferRegenerate = true;
   }

   return S_OK;
}

STDMETHODIMP Flasher::get_Height(float *pVal)
{
   *pVal = m_d.m_height;
   return S_OK;
}

STDMETHODIMP Flasher::put_Height(float newVal)
{
   if (m_d.m_height != newVal)
   {
      m_d.m_height = newVal;
      m_dynamicVertexBufferRegenerate = true;
   }

   return S_OK;
}

STDMETHODIMP Flasher::get_Color(OLE_COLOR *pVal)
{
   *pVal = m_d.m_color;
   return S_OK;
}

STDMETHODIMP Flasher::put_Color(OLE_COLOR newVal)
{
   m_d.m_color = newVal;
   return S_OK;
}

STDMETHODIMP Flasher::get_ImageA(BSTR *pVal)
{
   *pVal = MakeWideBSTR(m_d.m_szImageA);
   return S_OK;
}

STDMETHODIMP Flasher::put_ImageA(BSTR newVal)
{
   m_d.m_szImageA = MakeString(newVal);
   return S_OK;
}

STDMETHODIMP Flasher::get_ImageB(BSTR *pVal)
{
   *pVal = MakeWideBSTR(m_d.m_szImageB);
   return S_OK;
}

STDMETHODIMP Flasher::put_ImageB(BSTR newVal)
{
   m_d.m_szImageB = MakeString(newVal);
   return S_OK;
}

STDMETHODIMP Flasher::get_Filter(BSTR *pVal)
{
   wstring wz;
   switch (m_d.m_filter)
   {
   case Filter_Additive: wz = L"Additive"sv; break;
   case Filter_Multiply: wz = L"Multiply"sv; break;
   case Filter_Overlay:  wz = L"Overlay"sv; break;
   case Filter_Screen:   wz = L"Screen"sv; break;
   default:
      assert(!"Invalid Flasher Filter");
   case Filter_None:     wz = L"None"sv; break;
   }
   *pVal = SysAllocStringLen(wz.c_str(),static_cast<UINT>(wz.length()));

   return S_OK;
}

STDMETHODIMP Flasher::put_Filter(BSTR newVal)
{
   const string szFilter = lowerCase(MakeString(newVal));

   if (szFilter == "additive" && m_d.m_filter != Filter_Additive)
      m_d.m_filter = Filter_Additive;
   else if (szFilter == "multiply" && m_d.m_filter != Filter_Multiply)
      m_d.m_filter = Filter_Multiply;
   else if (szFilter == "overlay" && m_d.m_filter != Filter_Overlay)
      m_d.m_filter = Filter_Overlay;
   else if (szFilter == "screen" && m_d.m_filter != Filter_Screen)
      m_d.m_filter = Filter_Screen;
   else if (szFilter == "none" && m_d.m_filter != Filter_None)
      m_d.m_filter = Filter_None;

   return S_OK;
}

STDMETHODIMP Flasher::get_Opacity(LONG *pVal)
{
   *pVal = m_d.m_alpha;
   return S_OK;
}

STDMETHODIMP Flasher::put_Opacity(LONG newVal)
{
   SetAlpha(newVal);
   return S_OK;
}

STDMETHODIMP Flasher::get_IntensityScale(float *pVal)
{
   *pVal = m_d.m_intensity_scale;
   return S_OK;
}

STDMETHODIMP Flasher::put_IntensityScale(float newVal)
{
   m_d.m_intensity_scale = newVal;
   return S_OK;
}

STDMETHODIMP Flasher::get_ModulateVsAdd(float *pVal)
{
   *pVal = m_d.m_modulate_vs_add;
   return S_OK;
}

STDMETHODIMP Flasher::put_ModulateVsAdd(float newVal)
{
   m_d.m_modulate_vs_add = newVal;
   return S_OK;
}

STDMETHODIMP Flasher::get_Amount(LONG *pVal)
{
   *pVal = m_d.m_filterAmount;
   return S_OK;
}

STDMETHODIMP Flasher::put_Amount(LONG newVal)
{
   SetFilterAmount(newVal);
   return S_OK;
}

STDMETHODIMP Flasher::get_Visible(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_d.m_isVisible);
   return S_OK;
}

STDMETHODIMP Flasher::put_Visible(VARIANT_BOOL newVal)
{
   m_d.m_isVisible = VBTOb(newVal); // set visibility
   return S_OK;
}

STDMETHODIMP Flasher::get_DisplayTexture(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_d.m_displayTexture);
   return S_OK;
}

STDMETHODIMP Flasher::put_DisplayTexture(VARIANT_BOOL newVal)
{
   m_d.m_displayTexture = VBTOb(newVal); // set visibility
   return S_OK;
}

// Legacy boolean view of AddBlendMode, which can not express AB_ABSORB and hence reports/selects AB_ADD for it
STDMETHODIMP Flasher::get_AddBlend(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_d.m_addBlend != FlasherData::AB_NONE);
   return S_OK;
}

STDMETHODIMP Flasher::put_AddBlend(VARIANT_BOOL newVal)
{
   m_d.m_addBlend = VBTOb(newVal) ? FlasherData::AB_ADD : FlasherData::AB_NONE;
   return S_OK;
}

STDMETHODIMP Flasher::get_AddBlendMode(int *pVal)
{
   *pVal = m_d.m_addBlend;
   return S_OK;
}

STDMETHODIMP Flasher::put_AddBlendMode(int newVal)
{
   m_d.m_addBlend = clamp(newVal, (int)FlasherData::AB_NONE, (int)FlasherData::AB_ABSORB);
   return S_OK;
}

// Absorbing needs the additive blend encoding of the shaders. The Alpha Segment (max blending) and external render modes ignore the blend mode altogether,
// and the legacy DMD renderer falls back to plain additive, so in all of these AB_ABSORB silently renders as AB_ADD does, see Render
bool Flasher::CanAbsorbBlend() const
{
   switch (m_d.m_renderMode)
   {
   case FlasherData::ALPHASEG:
   case FlasherData::EXT_RENDER: return false;
   case FlasherData::DMD:
      #if defined(ENABLE_BGFX)
         return clamp(m_d.m_renderStyle, 0, 7) != 0 || !m_ptable->GetSettings().GetDMD_Profile1Legacy(); // Only the Legacy profile can use the legacy renderer
      #else
         return false; // The legacy renderer is the only one available outside of BGFX, see Renderer::IsLegacyDMDRenderer
      #endif
   default: return true;
   }
}

STDMETHODIMP Flasher::get_DMD(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_d.m_renderMode == FlasherData::DMD);
   return S_OK;
}

STDMETHODIMP Flasher::put_DMD(VARIANT_BOOL newVal)
{
   m_d.m_renderMode = VBTOb(newVal) ? FlasherData::DMD : FlasherData::FLASHER;
   return S_OK;
}

STDMETHODIMP Flasher::put_DMDWidth(int pVal)
{
   m_dmdSize.x = pVal;
   return S_OK;
}

STDMETHODIMP Flasher::put_DMDHeight(int pVal)
{
   m_dmdSize.y = pVal;
   return S_OK;
}

// The setters below take their element count from DMDWidth/DMDHeight, which a script can assign separately from the array, so the two can disagree.
// Counted over every dimension: a script may pass a rectangular array, and the flat read below also accepts one
static bool SafeArrayHasAtLeast(SAFEARRAY* const psa, const int count)
{
   const UINT dims = SafeArrayGetDim(psa);
   if (dims == 0)
      return false;
   int64_t total = 1; // Widened: a bounds check must not be defeated by its own overflow
   for (UINT dim = 1; dim <= dims; ++dim)
   {
      LONG lbound, ubound;
      if (FAILED(SafeArrayGetLBound(psa, dim, &lbound)) || FAILED(SafeArrayGetUBound(psa, dim, &ubound)))
         return false;
      total *= static_cast<int64_t>(ubound) - lbound + 1;
   }
   return total >= count;
}

STDMETHODIMP Flasher::put_DMDPixels(VARIANT pVal) // assumes VT_UI1 as input //!! use 64bit instead of 8bit to reduce overhead??
{

   SAFEARRAY *psa = V_ARRAY(&pVal);
   if (psa == nullptr || m_dmdSize.x <= 0 || m_dmdSize.y <= 0)
      return E_FAIL;

   const int size = m_dmdSize.x * m_dmdSize.y;
   if (!SafeArrayHasAtLeast(psa, size))
      return E_FAIL;

   const bool unAdvertise = m_dmdFrame != nullptr && (m_dmdFrame->width() != m_dmdSize.x || m_dmdFrame->height() != m_dmdSize.y || m_dmdFrame->m_format != BaseTexture::BW_FP32);
   if (unAdvertise)
      g_pplayer->m_pluginAPI.OnDMDUpdated(this, nullptr);
   const BaseTexture *const prev = g_pplayer->m_dmdFrame.get();
   BaseTexture::Update(m_dmdFrame, m_dmdSize.x, m_dmdSize.y, BaseTexture::BW_FP32, nullptr);
   assert(unAdvertise || prev == nullptr || prev == g_pplayer->m_dmdFrame.get()); // Update() must not change the pointer as it would break async requests from Pinball Plugin API
   // Convert from VPinMAME's [0..100] legacy brightness percentage, which is gamma encoded: it is
   // built from the same dmd_perc0/33/66 settings that core_dmd_send_vpm turns into the sRGB
   // components of RawDmdColoredPixels and of its own output window, so it decodes the same way
   VARIANT *p;
   SafeArrayAccessData(psa, (void **)&p);
   float *const data = static_cast<float*>(m_dmdFrame->data());
   for (int ofs = 0; ofs < size; ++ofs) // To be lock free, we accept a minor race condition here as we are writing the new frame while it may be read through the plugin API
      data[ofs] = InvsRGBPercent(V_UI1(&p[ofs]));
   SafeArrayUnaccessData(psa);
   m_dmdFrameId++;
   g_pplayer->m_pluginAPI.OnDMDUpdated(this, m_dmdFrame);
   return S_OK;
}

STDMETHODIMP Flasher::put_DMDColoredPixels(VARIANT pVal) //!! assumes VT_UI4 as input //!! use 64bit instead of 32bit to reduce overhead??
{
   SAFEARRAY *psa = V_ARRAY(&pVal);
   if (psa == nullptr || m_dmdSize.x <= 0 || m_dmdSize.y <= 0)
      return E_FAIL;

   const int size = m_dmdSize.x * m_dmdSize.y;
   if (!SafeArrayHasAtLeast(psa, size))
      return E_FAIL;

   const bool unAdvertise = m_dmdFrame != nullptr && (m_dmdFrame->width() != m_dmdSize.x || m_dmdFrame->height() != m_dmdSize.y || m_dmdFrame->m_format != BaseTexture::SRGBA);
   if (unAdvertise)
      g_pplayer->m_pluginAPI.OnDMDUpdated(this, nullptr);
   const BaseTexture *const prev = g_pplayer->m_dmdFrame.get();
   BaseTexture::Update(m_dmdFrame, m_dmdSize.x, m_dmdSize.y, BaseTexture::SRGBA, nullptr);
   assert(unAdvertise || prev == nullptr || prev == g_pplayer->m_dmdFrame.get()); // Update() must not change the pointer as it would break async requests from Pinball Plugin API
   // gamma compressed [0..255] sRGB
   VARIANT *p;
   SafeArrayAccessData(psa, (void **)&p);
   uint32_t *const __restrict data = reinterpret_cast<uint32_t *>(m_dmdFrame->data());
   for (int ofs = 0; ofs < size; ++ofs) // To be lock free, we accept a minor race condition here as we are writing the new frame while it may be read through the plugin API
      data[ofs] = V_UI4(&p[ofs]) | 0xFF000000u;
   SafeArrayUnaccessData(psa);
   m_dmdFrameId++;
   g_pplayer->m_pluginAPI.OnDMDUpdated(this, m_dmdFrame);
   return S_OK;
}

// Deprecated: external window capture is superseded by plugins and may be removed in a future version
STDMETHODIMP Flasher::put_VideoCapWidth(LONG cWidth)
{
    if (m_videoCapWidth != cWidth) ResetVideoCap(); //resets capture
    m_videoCapWidth = cWidth;

    return S_OK;
}

// Deprecated: external window capture is superseded by plugins and may be removed in a future version
STDMETHODIMP Flasher::put_VideoCapHeight(LONG cHeight)
{
    if (m_videoCapHeight != cHeight) ResetVideoCap(); //resets capture
    m_videoCapHeight = cHeight;

    return S_OK;
}

void Flasher::ResetVideoCap()
{
   m_isVideoCap = false;
   if (m_videoCapTex)
   {
      //  m_renderer->m_renderDevice->m_flasherShader->SetTextureNull(ShaderUniform::tex_flasher_A); //!! ??
      if (m_renderer != nullptr)
         m_renderer->m_renderDevice->m_texMan.UnloadTexture(m_videoCapTex.get());
      m_videoCapTex = nullptr;
   }
}

// Deprecated: external window capture is superseded by plugins and may be removed in a future version
// if PASSED a blank title then we treat this as STOP capture and free resources.
STDMETHODIMP Flasher::put_VideoCapUpdate(BSTR cWinTitle)
{
#ifdef VPX_HAS_WIN32_SDK
   static bool warned = false; // one deprecation notice per session is enough
   if (!warned)
   {
      warned = true;
      PLOGW << "Flasher '" << GetName() << "': the VideoCap API is deprecated (superseded by plugins) and may be removed in a future version";
   }

    if (m_videoCapWidth == 0 || m_videoCapHeight == 0) return S_FALSE; //safety.  VideoCapWidth/Height needs to be set prior to this call

    // if PASS blank title then we treat as STOP capture and free resources.  Should be called on table1_exit
    if (SysStringLen(cWinTitle) == 0 || cWinTitle[0] == L'\0')
    {
        ResetVideoCap();
        return S_OK;
    }

    // No renderer to upload captured frames to (headless simulation)
    if (m_renderer == nullptr)
        return S_FALSE;

    if (m_isVideoCap == false) {  // VideoCap has not started because no sourcewin found
        m_videoCapHwnd = ::FindWindowW(nullptr, cWinTitle);
        if (m_videoCapHwnd == nullptr)
            return S_FALSE;

        // source videocap found.  lets start!
        GetClientRect(m_videoCapHwnd, &m_videoSourceRect);
        ResetVideoCap();
        try
        {
           m_videoCapTex = BaseTexture::Create(m_videoCapWidth, m_videoCapHeight, BaseTexture::SRGBA);
        }
        catch (...)
        {
           m_videoCapTex = nullptr;
           return E_FAIL;
        }
    }

    // Retrieve the handle to a display device context for the client area of the window.
    const HDC hdcWindow = GetDC(m_videoCapHwnd);

    // Create a compatible DC, which is used in a BitBlt from the window DC.
    const HDC hdcMemDC = CreateCompatibleDC(hdcWindow);

    // Get the client area for size calculation.
    const int pWidth = m_videoCapWidth;
    const int pHeight = m_videoCapHeight;

    // Create a compatible bitmap from the Window DC.
    const HBITMAP hbmScreen = CreateCompatibleBitmap(hdcWindow, pWidth, pHeight);

    // Select the compatible bitmap into the compatible memory DC.
    SelectObject(hdcMemDC, hbmScreen);
    SetStretchBltMode(hdcMemDC, HALFTONE);
    // Bit block transfer into our compatible memory DC.
    m_isVideoCap = StretchBlt(hdcMemDC, 0, 0, pWidth, pHeight, hdcWindow, 0, 0, m_videoSourceRect.right - m_videoSourceRect.left, m_videoSourceRect.bottom - m_videoSourceRect.top, SRCCOPY);
    if (m_isVideoCap)
    {
        // Get the BITMAP from the HBITMAP.
        BITMAP bmpScreen;
        GetObject(hbmScreen, sizeof(BITMAP), &bmpScreen);

        BITMAPINFOHEADER bi;
        bi.biSize = sizeof(BITMAPINFOHEADER);
        bi.biWidth = bmpScreen.bmWidth;
        bi.biHeight = -bmpScreen.bmHeight;
        bi.biPlanes = 1;
        bi.biBitCount = 32;
        bi.biCompression = BI_RGB;
        bi.biSizeImage = 0;
        bi.biXPelsPerMeter = 0;
        bi.biYPelsPerMeter = 0;
        bi.biClrUsed = 0;
        bi.biClrImportant = 0;

        const size_t dwBmpSize = ((bmpScreen.bmWidth * bi.biBitCount + 31) / 32) * 4 * bmpScreen.bmHeight;

        const HANDLE hDIB = GlobalAlloc(GHND, dwBmpSize);
        char* lpbitmap = (char*)GlobalLock(hDIB);

        // Gets the "bits" from the bitmap, and copies them into a buffer 
        // that's pointed to by lpbitmap.
        GetDIBits(hdcWindow, hbmScreen, 0, (UINT)bmpScreen.bmHeight, lpbitmap, (BITMAPINFO*)&bi, DIB_RGB_COLORS);

        // copy bitmap pixels to texture, reversing BGR to RGB and adding an opaque alpha channel
        copy_bgra_rgba<true>((unsigned int*)(m_videoCapTex->data()), (const unsigned int*)lpbitmap, pWidth * pHeight);

        GlobalUnlock(hDIB);
        GlobalFree(hDIB);

        m_renderer->m_renderDevice->m_texMan.SetDirty(m_videoCapTex.get());
    }

    ReleaseDC(m_videoCapHwnd, hdcWindow);
    DeleteObject(hbmScreen);
    DeleteObject(hdcMemDC);
#endif

    return S_OK;
}

STDMETHODIMP Flasher::get_DepthBias(float *pVal)
{
   *pVal = m_d.m_depthBias;
   return S_OK;
}

STDMETHODIMP Flasher::put_DepthBias(float newVal)
{
   m_d.m_depthBias = newVal;
   return S_OK;
}

STDMETHODIMP Flasher::get_ImageAlignment(RampImageAlignment *pVal)
{
   *pVal = m_d.m_imagealignment;
   return S_OK;
}

STDMETHODIMP Flasher::put_ImageAlignment(RampImageAlignment newVal)
{
   m_d.m_imagealignment = newVal;
   return S_OK;
}

//Sets the in play state for light sequencing rendering
void Flasher::setInPlayState(const bool newVal)
{
   m_inPlayState = newVal;
}

#pragma region Rendering

void Flasher::RenderSetup(Renderer *renderer)
{
   assert(m_renderer == nullptr);
   m_renderer = renderer;

   m_lightmap = m_ptable->GetLight(m_d.m_szLightmap);

   vector<RenderVertex> vvertex;
   m_curve.GetRgVertex(vvertex);

   m_numVertices = (unsigned int)vvertex.size();
   if (m_numVertices == 0)
   {
       // no polys to render leave vertex buffer undefined 
       m_numPolys = 0;
       return;
   }

   m_vertices.resize(m_numVertices);
   m_transformedVertices.resize(m_numVertices);

   for (unsigned int i = 0; i < m_numVertices; i++)
   {
      const RenderVertex * const pv0 = &vvertex[i];

      m_vertices[i].x = pv0->x;
      m_vertices[i].y = pv0->y;
      m_vertices[i].z = 0.f;

      m_vertices[i].nx = 0.f;
      m_vertices[i].ny = 0.f;
      m_vertices[i].nz = 1.f;
   }

   // A degenerate curve scaled flat on an axis has a zero extent: 1/0 would make
   // the texture coordinates Inf, and (x-min)*Inf produces NaN vertices
   const float boundWidth = m_curve.GetMaxBound().x - m_curve.GetMinBound().x;
   const float boundHeight = m_curve.GetMaxBound().y - m_curve.GetMinBound().y;
   const float inv_width = (boundWidth != 0.f) ? 1.0f / boundWidth : 0.f;
   const float inv_height = (boundHeight != 0.f) ? 1.0f / boundHeight : 0.f;
   const float inv_tablewidth = 1.0f / (m_ptable->m_right - m_ptable->m_left);
   const float inv_tableheight = 1.0f / (m_ptable->m_bottom - m_ptable->m_top);
   for (auto& v : m_vertices)
   {
      if (m_d.m_imagealignment == ImageModeWrap)
      {
         v.tu = (v.x - m_curve.GetMinBound().x) * inv_width;
         v.tv = (v.y - m_curve.GetMinBound().y) * inv_height;
      }
      else
      {
         v.tu = v.x * inv_tablewidth;
         v.tv = v.y * inv_tableheight;
      }
   }

   if (m_d.m_renderMode != FlasherData::RenderMode::FLASHER)
   {
      m_numVertices = 4;
      m_vertices.resize(m_numVertices);
      m_transformedVertices.resize(m_numVertices);
      m_vertices[0] = { m_curve.GetMinBound().x, m_curve.GetMinBound().y, 0.f, 0.f, 0.f, 1.0f, 0.f, 0.f };
      m_vertices[1] = { m_curve.GetMinBound().x, m_curve.GetMaxBound().y, 0.f, 0.f, 0.f, 1.0f, 0.f, 1.f };
      m_vertices[2] = { m_curve.GetMaxBound().x, m_curve.GetMaxBound().y, 0.f, 0.f, 0.f, 1.0f, 1.f, 1.f };
      m_vertices[3] = { m_curve.GetMaxBound().x, m_curve.GetMinBound().y, 0.f, 0.f, 0.f, 1.0f, 1.f, 0.f };
   }

   vector<WORD> vtri;
   {
      vector<unsigned int> vpoly(m_numVertices);
      for (unsigned int i = 0; i < m_numVertices; i++)
         vpoly[i] = i;
      PolygonToTriangles(vvertex, vpoly, vtri, false);
   }
   m_numPolys = static_cast<int>(vtri.size() / 3);
   if (m_numPolys == 0)
   {
      // no polys to render leave vertex buffer undefined 
      return;
   }

   m_dynamicVertexBufferRegenerate = true;

   std::shared_ptr<IndexBuffer> dynamicIndexBuffer = std::make_shared<IndexBuffer>(m_renderer->m_renderDevice, vtri, true);
   std::shared_ptr<VertexBuffer> dynamicVertexBuffer = std::make_shared<VertexBuffer>(m_renderer->m_renderDevice, m_numVertices, nullptr, true);
   m_meshBuffer = std::make_shared<MeshBuffer>(GetName(), dynamicVertexBuffer, dynamicIndexBuffer, true);
}

void Flasher::RenderRelease()
{
   assert(m_renderer != nullptr);
   ResetVideoCap();
   m_meshBuffer = nullptr;
   m_meshEdgeBuffer = nullptr;
   m_vertices.clear();
   m_transformedVertices.clear();
   m_meshBuffer = nullptr;
   m_renderFrame = nullptr;
   m_dmdFrame = nullptr;
   m_dmdSize = int2(0, 0);
   m_lightmap = nullptr;
   m_renderer = nullptr;
}

void Flasher::UpdateAnimation(const float diff_time_msec)
{
}

// Tables showing the DMD on a textbox or an unlinked DMD flasher were made for VPinMAME, whose script interface (Controller.RawDmdPixels, see
// core.vbs) lifts the unlit dots of 4 shade DMDs to its dmd_perc0 setting (20% by default, see core_dmd_send_vpm in PinMAME). libpinmame
// frames have them at 0, so with the legacy renderer, which has no unlit dots of its own, they are lifted like that (the dot renderer draws
// its own, which a lift would add to). 4 shade DMDs have 2 bitplane identify frames (16 shade ones were never lifted), and sources overriding
// something else (e.g. AlphaDMD) are not PinMAME DMDs (same test as HasLegacyUnlitLift in the PinMAME plugin, which does this for scripts).
// The test applies to the origin of the shown source, so that a monochrome override of the PinMAME DMD (e.g. UpscaleDMD) is lifted too, while
// a colorized one (e.g. Serum) is not. The frame is a linear luminance: it is raised from the lift at 0 to unchanged at the 1/3 shade,
// brighter shades are kept
void Flasher::AddLegacyUnlitDots(const PinballPlugin::ResURIResolver::DisplayState& display, BaseTexture* const frame)
{
   const DisplaySrcId* const origin = display.origin;
   if (display.source == nullptr || display.source->frameFormat != CTLPI_DISPLAY_FORMAT_LUM32F || origin == nullptr || origin->frameFormat != CTLPI_DISPLAY_FORMAT_LUM32F
      || origin->identifyFormat != CTLPI_DISPLAY_ID_FORMAT_BITPLANE2 || origin->overrideId.id != 0 || frame == nullptr || frame->m_format != BaseTexture::BW_FP32)
      return;
   const float lift = InvsRGBPercent(20); // VPinMAME default dmd_perc0
   float *const __restrict data = static_cast<float *>(frame->data());
   const size_t size = static_cast<size_t>(frame->width()) * frame->height();
   for (size_t i = 0; i < size; ++i)
      if (data[i] < (float)(1.0 / 3.0))
         data[i] = lift + data[i] * (1.f - 3.f * lift);
}

// Uploads a display frame into m_renderFrame, unless it already holds it (BaseTexture::Update copies the
// whole frame and marks the texture dirty, which forces a GPU re-upload)
void Flasher::UploadRenderFrame(const PinballPlugin::ResURIResolver::DisplayState& display, const bool legacyUnlitDots)
{
   if (m_hasUploadedFrame && (m_renderFrame != nullptr) && (display.state.frameId == m_uploadedFrameId) && (*display.source == m_uploadedSrc)
      && (legacyUnlitDots == m_uploadedLegacyUnlitDots))
      return;

   BaseTexture::Update(m_renderFrame, display.source->width, display.source->height,
        display.source->frameFormat == CTLPI_DISPLAY_FORMAT_LUM32F    ? BaseTexture::BW_FP32
      : display.source->frameFormat == CTLPI_DISPLAY_FORMAT_SRGB565   ? BaseTexture::SRGB565
      : display.source->frameFormat == CTLPI_DISPLAY_FORMAT_SBGRA8888 ? BaseTexture::SBGRA
                                                                      : BaseTexture::SRGB,
      display.state.frame);
   if (legacyUnlitDots)
      AddLegacyUnlitDots(display, m_renderFrame.get());

   m_uploadedSrc = *display.source;
   m_uploadedFrameId = display.state.frameId;
   m_uploadedLegacyUnlitDots = legacyUnlitDots;
   m_hasUploadedFrame = true;
}

void Flasher::Render(const unsigned int renderMask)
{
   assert(m_renderer != nullptr);
   const bool isStaticOnly = renderMask & Renderer::STATIC_ONLY;
   const bool isReflectionPass = renderMask & Renderer::REFLECTION_PASS;
   const bool isUIPass = renderMask & Renderer::UI_EDGES || renderMask & Renderer::UI_FILL;
   TRACE_FUNCTION();

   // Flashers are always dynamic parts
   if (isStaticOnly)
      return;

   // Don't render if invisible, degenerated or in reflection pass
   // TODO shouldn't we handle flashers like lights and therefore process them according to disable lightmap flag ?
   if (!m_d.m_isVisible || m_meshBuffer == nullptr || isReflectionPass)
      return;

   // Don't render if LightSequence in play and state is off
   if (m_lockedByLS && !m_inPlayState)
      return;

   // Update lightmap before checking anything that uses alpha
   float alpha = (float) m_d.m_alpha;
   float linkState;
   if (!m_d.m_stateSrcLink.empty() && g_pplayer->m_resURIResolver.TryGetFloatState(m_d.m_stateSrcLink, linkState))
      alpha *= linkState;
   else if (m_lightmap)
   {
      if (m_lightmap->m_d.m_intensity != 0.f && m_lightmap->m_d.m_intensity_scale != 0.f)
         alpha *= m_lightmap->m_currentIntensity / (m_lightmap->m_d.m_intensity * m_lightmap->m_d.m_intensity_scale);
      else
         alpha = 0.f;
   }

   if (!isUIPass && (m_d.m_color == 0 || alpha == 0.0f || m_d.m_intensity_scale == 0.0f))
      return;

   const Vertex2D &center = m_curve.GetCenter();

   if (m_dynamicVertexBufferRegenerate)
   {
      m_dynamicVertexBufferRegenerate = false;
      const float height = m_d.m_height;
      const Matrix3D tempMatrix = Matrix3D::MatrixTranslate(-center.x, -center.y, 0.f)
                             * (((Matrix3D::MatrixRotateZ(ANGTORAD(m_d.m_rotZ))
                                * Matrix3D::MatrixRotateY(ANGTORAD(m_d.m_rotY)))
                                * Matrix3D::MatrixRotateX(ANGTORAD(m_d.m_rotX)))
                                * Matrix3D::MatrixTranslate(center.x, center.y, height));

      Vertex3D_NoTex2 *buf;
      m_meshBuffer->m_vb->Lock(buf);
      for (unsigned int i = 0; i < m_numVertices; i++)
      {
         Vertex3D_NoTex2 vert = m_vertices[i];
         tempMatrix.MultiplyVector(vert);
         if (m_desktopBackdrop)
         {
            vert.x = vert.x * m_renderer->m_renderDevice->GetCurrentRenderTarget()->GetWidth() / EDITOR_BG_WIDTH;
            vert.y = vert.y * m_renderer->m_renderDevice->GetCurrentRenderTarget()->GetHeight() / EDITOR_BG_HEIGHT;
            vert.z = 1.f;
         }
         m_transformedVertices[i] = vert;
         buf[i] = vert;
      }
      m_meshBuffer->m_vb->Unlock();
   }

   const Vertex3Ds pos(center.x, center.y, m_d.m_height);

   if (m_desktopBackdrop)
      m_renderer->UpdateDesktopBackdropShaderMatrix(m_d.m_renderMode == FlasherData::EXT_RENDER, false, true);

   if (isUIPass)
   {
      RenderMeshDesc body;
      body.mesh = m_meshBuffer;
      body.indexCount = m_numPolys * 3;
      body.sortCenter = pos;
      body.uiEdgeMesh = &m_meshEdgeBuffer;
      body.edgeMode = UIEdgeMode::VertexRing;
      m_renderer->RenderMesh(renderMask, body, {});
      if (m_desktopBackdrop)
         m_renderer->UpdateBasicShaderMatrix();
      return;
   }

   m_renderer->m_renderDevice->ResetRenderState();
   m_renderer->m_renderDevice->SetRenderState(RenderState::CULLMODE, RenderState::CULL_NONE);

   // Flashers do not write depth, except on the desktop backdrop where, like all backdrop parts, they write depth 0 (see
   // RenderView::UpdateDesktopBackdropShaderMatrix) for the postprocessing to skip them (backdrop displays are tonemapped by their shader)
   const RenderState::RenderStateValue depthWrite = m_desktopBackdrop ? RenderState::RS_TRUE : RenderState::RS_FALSE;

   const vec4 color = convertColor(m_d.m_color, alpha * m_d.m_intensity_scale / 100.0f);
   const float clampedModulateVsAdd = min(max(m_d.m_modulate_vs_add, 0.0001f), 0.9999f); // avoid 0, as it disables the blend and avoid 1 as it looks not good with day->night changes

   // Signed 'modulate vs add' factor the shaders encode their output with: negative absorbs the background instead of amplifying it, 0 asks for a plain opaque output (see fs_flasher.sc / fs_display.sc)
   const float signedModulateVsAdd = m_d.m_addBlend == FlasherData::AB_ABSORB ? -clampedModulateVsAdd : clampedModulateVsAdd;

   // Blend state matching the encoding the shaders then use. The 2 additive modes add the very same light but differ
   // in what they do to the background, which no single blend setup can express, hence one each:
   //   AB_ADD    reverse subtract, so that dst' = dst * (1 - src) - src * srcAlpha, amplifying it
   //   AB_ABSORB premultiplied alpha 'over', so that dst' = src + dst * (1 - srcAlpha), absorbing it
   auto SetupAddBlendState = [this]()
   {
      RenderDevice *const rd = m_renderer->m_renderDevice;
      const bool absorb = m_d.m_addBlend == FlasherData::AB_ABSORB;
      rd->SetRenderState(RenderState::ALPHABLENDENABLE, RenderState::RS_TRUE);
      rd->SetRenderState(RenderState::SRCBLEND, absorb ? RenderState::ONE : RenderState::SRC_ALPHA);
      rd->SetRenderState(RenderState::DESTBLEND, absorb ? RenderState::INVSRC_ALPHA : RenderState::INVSRC_COLOR);
      rd->SetRenderState(RenderState::BLENDOP, absorb ? RenderState::BLENDOP_ADD : RenderState::BLENDOP_REVSUBTRACT);
   };

   // Blend state of the DMD and Display render modes (Alpha Segment uses max blending instead, see below). Takes
   // whether the selected shader implements the additive blend encoding, returns the factor it has to encode with
   auto SetupDisplayBlend = [this, signedModulateVsAdd, &SetupAddBlendState](const bool canAddModulate) -> float
   {
      RenderDevice *const rd = m_renderer->m_renderDevice;
      // A 'modulate vs add' of 1 (or above) is a fully opaque display (which allows to skip blending)
      if (m_d.m_modulate_vs_add >= 1.f)
      {
         rd->SetRenderState(RenderState::ALPHABLENDENABLE, RenderState::RS_FALSE);
         return 0.f;
      }
      if (m_d.m_addBlend != FlasherData::AB_NONE && canAddModulate)
      {
         // Additive blending which also modulates the background, using the same scheme as the 'normal' Flasher render
         // mode above: the shader encodes the 2 terms into its single output, see fs_display.sc
         SetupAddBlendState();
         return signedModulateVsAdd;
      }
      rd->EnableAlphaBlend(m_d.m_addBlend != FlasherData::AB_NONE);
      return 0.f;
   };

   switch (m_d.m_renderMode)
   {
      case FlasherData::FLASHER:
      {
         Texture *const pinA = m_ptable->GetImage(m_d.m_szImageA);
         Texture *const pinB = m_ptable->GetImage(m_d.m_szImageB);

         m_renderer->m_renderDevice->m_flasherShader->SetVector(ShaderUniform::staticColor_Alpha, &color);

         vec4 flasherData(-1.f, -1.f, (float)m_d.m_filter, m_d.m_addBlend != FlasherData::AB_NONE ? 1.f : 0.f);
         m_renderer->m_renderDevice->m_flasherShader->SetTechnique(ShaderTechnique::basic_noLight);

         float flasherMode;
         if ((pinA || m_isVideoCap) && !pinB)
         {
            flasherMode = 0.f;
            if (m_isVideoCap)
               m_renderer->m_renderDevice->m_flasherShader->SetTexture(ShaderUniform::tex_flasher_A, m_videoCapTex.get());
            else
               m_renderer->m_renderDevice->m_flasherShader->SetTexture(ShaderUniform::tex_flasher_A, pinA);

            if (m_d.m_addBlend == FlasherData::AB_NONE)
               flasherData.x = !m_isVideoCap ? pinA->m_alphaTestValue : 0.f;
         }
         else if (!(pinA || m_isVideoCap) && pinB)
         {
            flasherMode = 0.f;
            m_renderer->m_renderDevice->m_flasherShader->SetTexture(ShaderUniform::tex_flasher_A, pinB);

            if (m_d.m_addBlend == FlasherData::AB_NONE)
               flasherData.x = pinB->m_alphaTestValue;
         }
         else if ((pinA || m_isVideoCap) && pinB)
         {
            flasherMode = 1.f;
            if (m_isVideoCap)
               m_renderer->m_renderDevice->m_flasherShader->SetTexture(ShaderUniform::tex_flasher_A, m_videoCapTex.get());
            else
               m_renderer->m_renderDevice->m_flasherShader->SetTexture(ShaderUniform::tex_flasher_A, pinA);
            m_renderer->m_renderDevice->m_flasherShader->SetTexture(ShaderUniform::tex_flasher_B, pinB);

            if (m_d.m_addBlend == FlasherData::AB_NONE)
            {
               flasherData.x = !m_isVideoCap ? pinA->m_alphaTestValue : 0.f;
               flasherData.y = pinB->m_alphaTestValue;
            }
         }
         else
            flasherMode = 2.f;

         m_renderer->m_renderDevice->m_flasherShader->SetVector(ShaderUniform::alphaTestValueAB_filterMode_addBlend, &flasherData);
         m_renderer->m_renderDevice->m_flasherShader->SetVector(ShaderUniform::amount_blend_modulate_vs_add_flasherMode, static_cast<float>(m_d.m_filterAmount) / 100.0f, signedModulateVsAdd, flasherMode, 0.f);

         // Check if this flasher is used as a lightmap and should be convoluted with the light shadows
         if (m_lightmap != nullptr && m_lightmap->m_d.m_shadows == ShadowMode::RAYTRACED_BALL_SHADOWS)
         {
            m_renderer->m_renderDevice->m_flasherShader->SetVector(ShaderUniform::lightCenter_doShadow, m_lightmap->m_d.m_vCenter.x, m_lightmap->m_d.m_vCenter.y, m_lightmap->GetCurrentHeight(), 1.0f);
            m_renderer->m_renderDevice->m_flasherShader->SetFloat(ShaderUniform::lightRadius, m_lightmap->GetLightRadius());
         }

         m_renderer->m_renderDevice->SetRenderState(RenderState::ZWRITEENABLE, depthWrite);
         if (m_d.m_addBlend != FlasherData::AB_NONE)
            SetupAddBlendState();
         else
            m_renderer->m_renderDevice->EnableAlphaBlend(false);

         m_renderer->m_renderDevice->DrawMesh(m_renderer->m_renderDevice->m_flasherShader, true, pos, m_d.m_depthBias, m_meshBuffer, RenderDevice::TRIANGLELIST, 0, m_numPolys * 3);

         m_renderer->m_renderDevice->m_flasherShader->SetVector(ShaderUniform::lightCenter_doShadow, 0.0f, 0.0f, 0.0f, 0.0f);
         break;
      }

      case FlasherData::DMD:
         if (m_dmdFrame)
         {
            m_renderFrame = m_dmdFrame; // Script provided frame, so whatever was uploaded from a display source no longer applies
            m_hasUploadedFrame = false;
         }
         else
         {
            // DMD rendering, so reject video screens even when the link names one explicitly -
            // Display mode below is the intended way to show these
            PinballPlugin::ResURIResolver::DisplayState dmd { nullptr };
            const bool isLinked = !m_d.m_imageSrcLink.empty(); // Linking a display is newer: only unlinked flashers can be from VPinMAME tables
            if (isLinked)
               dmd = g_pplayer->m_resURIResolver.GetDisplayState(m_d.m_imageSrcLink);
            if (dmd.state.frame == nullptr)
               dmd = g_pplayer->m_resURIResolver.GetDisplayState(PinballPlugin::ResURIResolver::DefaultDmdUri);
            if (dmd.state.frame != nullptr)
               UploadRenderFrame(dmd, !isLinked && m_renderer->IsLegacyDMDRenderer(clamp(m_d.m_renderStyle, 0, 7))); // See AddLegacyUnlitDots
         }
         if (m_renderFrame != nullptr)
         {
            Texture *const glass = m_ptable->GetImage(m_d.m_szImageA);
            // 8 DMD profiles (see Renderer::m_dmdDotColor & co), the Colorized one for colorizations from a display source
            const int dmdProfile = m_renderer->GetDMDProfile(clamp(m_d.m_renderStyle, 0, 7), m_hasUploadedFrame ? &m_uploadedSrc : nullptr);
            // The legacy renderer has no additive blend encoding, it outputs a plain alpha blended color
            const float addModulate = SetupDisplayBlend(!m_renderer->IsLegacyDMDRenderer(dmdProfile));
            m_renderer->m_renderDevice->SetRenderState(RenderState::ZWRITEENABLE, depthWrite);
            const vec3 dotTint = m_renderFrame->m_format == BaseTexture::BW_FP32 ? vec3(color.x, color.y, color.z) : vec3(1.f, 1.f, 1.f);
            m_renderer->SetupDMDRender(dmdProfile, m_desktopBackdrop, dotTint, color.w, m_renderFrame, m_d.m_modulate_vs_add, addModulate, m_desktopBackdrop ? m_renderer->GetBackdropDisplayOutput() : Renderer::kSceneDisplayOutput,
               m_transformedVertices.data(), vec4(m_d.m_glassPadLeft, m_d.m_glassPadTop, m_d.m_glassPadRight, m_d.m_glassPadBottom), vec3(1.f, 1.f, 1.f), m_d.m_glassRoughness,
               glass ? glass : nullptr, vec4(0.f, 0.f, 1.f, 1.f), vec3(GetRValue(m_d.m_glassAmbient) / 255.f, GetGValue(m_d.m_glassAmbient) / 255.f, GetBValue(m_d.m_glassAmbient) / 255.f), true /* unmirror */);
            // DMD flashers are rendered transparent, their depth bias shifted by kOverlayDepthShift to sort them after the other transparent parts
            m_renderer->m_renderDevice->DrawMesh(m_renderer->m_renderDevice->m_DMDShader, true, pos, m_d.m_depthBias - kOverlayDepthShift, m_meshBuffer, RenderDevice::TRIANGLELIST, 0, m_numPolys * 3);
         }
         break;

      case FlasherData::DISPLAY:
#if defined(ENABLE_BGFX) // just to avoid a crash
         if (const PinballPlugin::ResURIResolver::DisplayState display = g_pplayer->m_resURIResolver.GetDisplayState(m_d.m_imageSrcLink); display.state.frame != nullptr)
         {
            UploadRenderFrame(display, false);
            Texture *const glass = m_ptable->GetImage(m_d.m_szImageA);
            const float addModulate = SetupDisplayBlend(true);
            m_renderer->m_renderDevice->SetRenderState(RenderState::ZWRITEENABLE, depthWrite);
            const vec3 crtTint = vec3(color.x, color.y, color.z);
            const int crtProfile = clamp(m_d.m_renderStyle, 0, 2);
            m_renderer->SetupCRTRender(crtProfile, m_desktopBackdrop, crtTint, color.w, m_renderFrame, m_d.m_modulate_vs_add, addModulate, m_desktopBackdrop ? m_renderer->GetBackdropDisplayOutput() : Renderer::kSceneDisplayOutput,
               m_transformedVertices.data(), vec4(m_d.m_glassPadLeft, m_d.m_glassPadTop, m_d.m_glassPadRight, m_d.m_glassPadBottom), vec3(1.f, 1.f, 1.f), m_d.m_glassRoughness,
               glass ? glass : nullptr, vec4(0.f, 0.f, 1.f, 1.f), vec3(GetRValue(m_d.m_glassAmbient) / 255.f, GetGValue(m_d.m_glassAmbient) / 255.f, GetBValue(m_d.m_glassAmbient) / 255.f), true /* unmirror */);
            // We also apply the depth bias shift, not for backward compatibility (as display did not exist before 10.9.0) but for consistency between DMD and Display mode
            m_renderer->m_renderDevice->DrawMesh(m_renderer->m_renderDevice->m_DMDShader, true, pos, m_d.m_depthBias - kOverlayDepthShift, m_meshBuffer, RenderDevice::TRIANGLELIST, 0, m_numPolys * 3);
         }
#endif
         break;

      case FlasherData::ALPHASEG:
#if defined(ENABLE_BGFX) // Segment displays are only implemented by the BGFX shaders
         if (const PinballPlugin::ResURIResolver::SegDisplayState segs = g_pplayer->m_resURIResolver.GetSegDisplayState(m_d.m_imageSrcLink);
            segs.state.frame != nullptr && segs.source->nElements != 0)
         {
            Texture *const glass = m_ptable->GetImage(m_d.m_szImageA);
            // We always use max blending as segment may overlap in the glass diffuse: we retain the most lighted one which is wrong but looks ok (otherwise we would have to deal with colorspace conversions and layering between glass and emitter)
            m_renderer->m_renderDevice->SetRenderState(RenderState::BLENDOP, RenderState::BLENDOP_MAX);
            m_renderer->m_renderDevice->SetRenderState(RenderState::ALPHABLENDENABLE, RenderState::RS_TRUE);
            m_renderer->m_renderDevice->SetRenderState(RenderState::SRCBLEND, RenderState::SRC_ALPHA);
            m_renderer->m_renderDevice->SetRenderState(RenderState::DESTBLEND, RenderState::ONE);
            m_renderer->m_renderDevice->SetRenderState(RenderState::ZWRITEENABLE, depthWrite);
            const int renderStyle = clamp(m_d.m_renderStyle % 8, 0, 7); // Shading settings
            const Renderer::SegmentFamily segFamily = static_cast<Renderer::SegmentFamily>(clamp(m_d.m_renderStyle / 8, 0, 4)); // Segments shape
            m_renderer->SetupSegmentRenderer(renderStyle, m_desktopBackdrop, vec3(color.x, color.y, color.z), color.w, segFamily, segs.source->elementType[0], segs.state.frame,
               m_desktopBackdrop ? m_renderer->GetBackdropDisplayOutput() : Renderer::kSceneDisplayOutput, m_transformedVertices.data(),
               vec4(m_d.m_glassPadLeft, m_d.m_glassPadTop, m_d.m_glassPadRight, m_d.m_glassPadBottom),
               vec3(1.f, 1.f, 1.f), m_d.m_glassRoughness, glass ? glass : nullptr, vec4(0.f, 0.f, 1.f, 1.f),
               vec3(GetRValue(m_d.m_glassAmbient) / 255.f, GetGValue(m_d.m_glassAmbient) / 255.f, GetBValue(m_d.m_glassAmbient) / 255.f), true /* unmirror */);
            // We also apply the depth bias shift, not for backward compatibility (as alphaseg display did not exist before 10.9.0) but for consistency between DMD and Display mode
            m_renderer->m_renderDevice->DrawMesh(m_renderer->m_renderDevice->m_DMDShader, true, pos, m_d.m_depthBias - kOverlayDepthShift, m_meshBuffer, RenderDevice::TRIANGLELIST, 0, m_numPolys * 3);
         }
#endif
         break;

      case FlasherData::EXT_RENDER:
      {
         // Render style is the window to embed (Playfield can not be embedded), which we repair as needed as it
         // can end up out of range when the render mode is changed without touching the render style
         const int wndId = clamp(m_d.m_renderStyle, (int)VPXWindowId::VPXWINDOW_Backglass, (int)VPXWindowId::VPXWINDOW_Topper);
         const float width = m_curve.GetMaxBound().x - m_curve.GetMinBound().x;
         const float height = m_curve.GetMaxBound().y - m_curve.GetMinBound().y;
         // A desktop backdrop is drawn without depth test, so only the sorting places it: shift it after the transparent parts like the
         // DMD and Display modes. In 3D (e.g. the implicit VR backglass), the depth test and the regular sorting apply
         const float depthBias = m_desktopBackdrop ? m_d.m_depthBias - kOverlayDepthShift : m_d.m_depthBias;
         m_renderer->m_renderDevice->SetRenderState(RenderState::ALPHABLENDENABLE, RenderState::RS_FALSE);
         // Draw a solid black background using the common flasher mesh and transform
         m_renderer->m_renderDevice->SetRenderState(RenderState::ZWRITEENABLE, depthWrite);
         m_renderer->m_renderDevice->m_basicShader->SetTechnique(ShaderTechnique::unshaded_without_texture);
         m_renderer->m_renderDevice->m_basicShader->SetVector(ShaderUniform::staticColor_Alpha, 0.f, 0.f, 0.f, 1.f);
         m_renderer->m_renderDevice->DrawMesh(
            m_renderer->m_renderDevice->m_basicShader, true, pos, depthBias, m_meshBuffer, RenderDevice::TRIANGLELIST, 0, m_numPolys * 3);
         m_renderer->m_renderDevice->m_basicShader->SetVector(ShaderUniform::staticColor_Alpha, 1.f, 1.f, 1.f, 1.f);
         // Vertices are emitted in (0,0) -> (1,1). We must scale & rotate around center then translate to fit flasher's position
         Matrix3D transform;
         VPXRenderContext2D *context;
         // Displays of the embedded window are output like the DMD/Display/AlphaSeg modes: linear in the scene, as backdrop displays on the desktop backdrop
         const Renderer::DisplayOutput displayOutput = m_desktopBackdrop ? m_renderer->GetBackdropDisplayOutput() : Renderer::kSceneDisplayOutput;
         if (m_desktopBackdrop)
         {
            const float sx = static_cast<float>(m_renderer->m_renderDevice->GetCurrentRenderTarget()->GetWidth()) / static_cast<float>(EDITOR_BG_WIDTH);
            const float sy = static_cast<float>(m_renderer->m_renderDevice->GetCurrentRenderTarget()->GetHeight()) / static_cast<float>(EDITOR_BG_HEIGHT);
            const float w = width * sx;
            const float h = height * sy;
            transform = Matrix3D::MatrixTranslate(-0.5f, -0.5f, 0.f) * Matrix3D::MatrixScale(w, h, 0.f) //
               * Matrix3D::MatrixRotateZ(ANGTORAD(m_d.m_rotZ)) // Desktop backdrop must be rendered with z=0, so no X and y rotation nor height, and a z scale at 0
               * Matrix3D::MatrixTranslate(m_curve.GetMinBound().x * sx + 0.5f * w, m_curve.GetMinBound().y * sy + 0.5f * h, 0.f); //
            context = &m_renderer->GetAncillaryRenderContext(static_cast<VPXWindowId>(wndId), width, height, m_desktopBackdrop, true, displayOutput, depthBias - pos.z, transform);
            context->outWidth = w;
            context->outHeight = h;
         }
         else
         {
            const Matrix3D rotation = (Matrix3D::MatrixRotateZ(ANGTORAD(m_d.m_rotZ)) * Matrix3D::MatrixRotateY(ANGTORAD(m_d.m_rotY))) * Matrix3D::MatrixRotateX(ANGTORAD(m_d.m_rotX));
            // Mirror mode: flip the whole layout back along its axis closest to the table x axis so that it stays readable
            // (its displays are therefore not unmirrored on their own, see Renderer::SetupDisplayRenderer)
            float flipX = 1.f, flipY = 1.f;
            if (g_pplayer->m_tblMirrorEnabled)
            {
               if (fabsf(rotation.MultiplyVectorNoTranslate(Vertex3Ds(1.f, 0.f, 0.f)).x) >= fabsf(rotation.MultiplyVectorNoTranslate(Vertex3Ds(0.f, 1.f, 0.f)).x))
                  flipX = -1.f;
               else
                  flipY = -1.f;
            }
            transform = Matrix3D::MatrixTranslate(-0.5f, -0.5f, 0.f) * Matrix3D::MatrixScale(flipX * width, flipY * height, 0.f) * rotation //
               * Matrix3D::MatrixTranslate(m_curve.GetMinBound().x + 0.5f * width, m_curve.GetMinBound().y + 0.5f * height, m_d.m_height);
            context = &m_renderer->GetAncillaryRenderContext(static_cast<VPXWindowId>(wndId), width, height, m_desktopBackdrop, true, displayOutput, depthBias - pos.z, transform);
            context->outWidth = width;
            context->outHeight = height;
         }
         for (auto &renderer : g_pplayer->m_ancillaryWndRenderers[wndId])
            if (renderer.Render(context, renderer.context))
               break;
         break;
      }
      }


   if (m_desktopBackdrop)
      m_renderer->UpdateBasicShaderMatrix();
}

#pragma endregion
