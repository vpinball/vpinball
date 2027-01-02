// license:GPLv3+

#include "core/stdafx.h"
#include "dispreel.h"

#include "core/VPApp.h"
#include "parts/Collection.h"
#include "physics/collideex.h"
#include "physics/PhysicsEngine.h"
#include "renderer/RenderDevice.h"
#include "renderer/Renderer.h"
#include "renderer/Shader.h"
#include "renderer/trace.h"
#include "utils/color.h"


DispReel::~DispReel()
{
   assert(m_renderer == nullptr);
}

DispReel *DispReel::CopyForPlay() const
{
   STANDARD_EDITABLE_COPY_FOR_PLAY_IMPL(DispReel)
   return dst;
}

// called whenever a new instance of this object is created along with the constructor
HRESULT DispReel::Init(const float x, const float y, const bool fromMouseClick, const bool forPlay)
{
   SetDefaults(fromMouseClick);
   m_d.m_v1.x = x;
   m_d.m_v1.y = y;
   m_d.m_v2.x = x + getBoxWidth();
   m_d.m_v2.y = y + getBoxHeight();
   return S_OK;
}

// set the defaults for the objects persistent data (m_d.*) in case this is a new instance of this object
// or there is a backwards compatibility issue (e.g. old version of object doesn't contain all the needed fields)
void DispReel::SetDefaults(const bool fromMouseClick)
{
#define LinkProp(field, prop) field = fromMouseClick ? g_settingsService.GetAppSettings().GetDefaultPropsDispReel_##prop() : Settings::GetDefaultPropsDispReel_##prop##_Default()
   LinkProp(m_d.m_szImage, Image);
   LinkProp(m_d.m_szSound, Sound);
   LinkProp(m_d.m_useImageGrid, UseImageGrid);
   LinkProp(m_d.m_visible, Visible);
   LinkProp(m_d.m_imagesPerGridRow, ImagesPerRow);
   LinkProp(m_d.m_transparent, Transparent);
   LinkProp(m_d.m_reelcount, ReelCount);
   LinkProp(m_d.m_width, Width);
   LinkProp(m_d.m_height, Height);
   LinkProp(m_d.m_reelspacing, ReelSpacing);
   LinkProp(m_d.m_motorsteps, MotorSteps);
   LinkProp(m_d.m_digitrange, DigitRange);
   LinkProp(m_d.m_updateinterval, UpdateInterval);
   LinkProp(m_d.m_backcolor, BackColor);
   LinkProp(m_timerEnabled, TimerEnabled);
   LinkProp(m_timerInterval, TimerInterval);
#undef LinkProp
}

void DispReel::WriteRegDefaults()
{
#define LinkProp(field, prop) g_settingsService.GetAppSettings().SetDefaultPropsDispReel_##prop(field, false)
   LinkProp(m_d.m_szImage, Image);
   LinkProp(m_d.m_szSound, Sound);
   LinkProp(m_d.m_useImageGrid, UseImageGrid);
   LinkProp(m_d.m_visible, Visible);
   LinkProp(m_d.m_imagesPerGridRow, ImagesPerRow);
   LinkProp(m_d.m_transparent, Transparent);
   LinkProp(m_d.m_reelcount, ReelCount);
   LinkProp(m_d.m_width, Width);
   LinkProp(m_d.m_height, Height);
   LinkProp(m_d.m_reelspacing, ReelSpacing);
   LinkProp(m_d.m_motorsteps, MotorSteps);
   LinkProp(m_d.m_digitrange, DigitRange);
   LinkProp(m_d.m_updateinterval, UpdateInterval);
   LinkProp(m_d.m_backcolor, BackColor);
   LinkProp(m_timerEnabled, TimerEnabled);
   LinkProp(m_timerInterval, TimerInterval);
#undef LinkProp
}

STDMETHODIMP DispReel::InterfaceSupportsErrorInfo(REFIID riid)
{
   static const IID* arr[] =
   {
      &IID_IDispReel,
   };

   for (size_t i = 0; i < std::size(arr); ++i)
      if (InlineIsEqualGUID(*arr[i], riid))
         return S_OK;

   return S_FALSE;
}

void DispReel::PhysicSetup(PhysicsEngine *physics, const bool isUI)
{
   if (isUI)
   {
      // UI picking quad covering the reel frame (reels have no playfield collider)
      const float x1 = min(m_d.m_v1.x, m_d.m_v2.x), x2 = max(m_d.m_v1.x, m_d.m_v2.x);
      const float y1 = min(m_d.m_v1.y, m_d.m_v2.y), y2 = max(m_d.m_v1.y, m_d.m_v2.y);
      // The UI quadtree is a single quadtree in the playfield space: the UI collider bakes the part's reference space transform
      const Matrix3D uiSpace = m_ptable->GetSceneLayout().GetSpaceToPlayfieldTransform(GetReferenceSpace()).m_transform;
      Vertex3Ds *const rgv3d = new Vertex3Ds[4];
      rgv3d[0] = uiSpace * Vertex3Ds(x1, y1, 0.f); // Winding so that the quad faces up and can be picked from the top-down editor views
      rgv3d[1] = uiSpace * Vertex3Ds(x1, y2, 0.f);
      rgv3d[2] = uiSpace * Vertex3Ds(x2, y2, 0.f);
      rgv3d[3] = uiSpace * Vertex3Ds(x2, y1, 0.f);
      AddHitObject(physics, new Hit3DPoly(this, rgv3d, 4), isUI);
   }
}

void DispReel::PhysicRelease(PhysicsEngine *physics, const bool isUI) { ReleaseHitObjects(isUI); }


#pragma region Rendering

void DispReel::RenderSetup(Renderer *renderer)
{
   assert(m_renderer == nullptr);
   m_renderer = renderer;

   // get the render sizes of the objects (reels and frame)
   m_renderwidth = max(0.0f, m_d.m_width / (float)EDITOR_BG_WIDTH);
   m_renderheight = max(0.0f, m_d.m_height / (float)EDITOR_BG_HEIGHT);

   for (int i = 0; i < m_d.m_reelcount; ++i)
   {
      m_reelInfo[i].currentValue = 0;
      m_reelInfo[i].motorPulses = 0;
      m_reelInfo[i].motorStepCount = 0;
      m_reelInfo[i].motorCalcStep = 0;
      m_reelInfo[i].motorOffset = 0;
   }

   // get a pointer to the image specified in the object
   const Texture * const pin = m_ptable->GetImage(m_d.m_szImage); // pointer to image information from the image manager

   if (!pin)
      return;

   int GridCols, GridRows;

   // get the number of images per row of the image
   if (m_d.m_useImageGrid)
   {
      GridCols = m_d.m_imagesPerGridRow;
      if (GridCols != 0) // best to be safe
      {
         GridRows = (m_d.m_digitrange + 1) / GridCols;
         if ((GridRows * GridCols) < (m_d.m_digitrange + 1))
            ++GridRows;
      }
      else
         GridRows = 1;
   }
   else
   {
      GridCols = m_d.m_digitrange + 1;
      GridRows = 1;
   }

   // save the color to use in any transparent blitting
   //!! m_rgbImageTransparent = pin->m_rgbTransparent;
   if (GridCols != 0 && GridRows != 0)
   {
      // get the size of the individual reel digits (if m_digitrange is wrong we can forget the rest)
      m_reeldigitwidth  = (float)pin->m_width  / (float)GridCols;
      m_reeldigitheight = (float)pin->m_height / (float)GridRows;
   }
   else
      ShowError("DispReel: GridCols/GridRows are zero!");

   const float ratiox = m_reeldigitwidth  / (float)pin->m_width;
   const float ratioy = m_reeldigitheight / (float)pin->m_height;

   int gr = 0;
   int gc = 0;

   m_digitTexCoords.resize(m_d.m_digitrange + 1);

   for (int i = 0; i <= m_d.m_digitrange; ++i)
   {
      m_digitTexCoords[i].u_min = (float)gc * ratiox;
      m_digitTexCoords[i].v_min = (float)gr * ratioy;
      m_digitTexCoords[i].u_max = m_digitTexCoords[i].u_min + ratiox;
      m_digitTexCoords[i].v_max = m_digitTexCoords[i].v_min + ratioy;

      ++gc;
      if (gc >= GridCols)
      {
         gc = 0;
         ++gr;
      }

      if (i == m_d.m_digitrange)
      {
         // Go back and draw the first picture at the end of the strip
         gc = 0;
         gr = 0;
      }
   }

   m_timeNextUpdate = g_pplayer->m_time_msec + m_d.m_updateinterval;
}

void DispReel::RenderRelease()
{
   assert(m_renderer != nullptr);
   m_renderer = nullptr;
}

// Called each frame. Checks to see if the update interval has expired and if so, handles the rolling
// of the reels according to the number of motor steps queued up for each reel
void DispReel::UpdateAnimation(const float diff_time_msec)
{
   const uint32_t updateInterval = static_cast<uint32_t>(max(1, m_d.m_updateinterval));
   if (m_timeNextUpdate == 0)
      m_timeNextUpdate = g_pplayer->m_time_msec + updateInterval;
   bool animated = false;
   while (g_pplayer->m_time_msec >= m_timeNextUpdate)
   {
      m_timeNextUpdate += updateInterval;

      // work out the roll over values
      const int OverflowValue = m_d.m_digitrange;
      const int AdjustValue = OverflowValue + 1;

      const float step = m_reeldigitheight / (float)m_d.m_motorsteps;

      // start at the last reel and work forwards (right to left)
      for (int i = m_d.m_reelcount - 1; i >= 0; i--)
      {
         // if the motor has stopped, and there are still motor steps then start another one
         if ((m_reelInfo[i].motorPulses != 0) && (m_reelInfo[i].motorStepCount == 0))
         {
            // get the number of steps (or increments) needed to move the reel
            m_reelInfo[i].motorStepCount = m_d.m_motorsteps;
            m_reelInfo[i].motorCalcStep = (m_reelInfo[i].motorPulses > 0) ? step : -step;
            m_reelInfo[i].motorOffset = 0;

            // play the sound (if any) for each click of the reel
            if (!m_d.m_szSound.empty() && (m_d.m_szSound != g_szNoneSelection))
            {
               const BSTR mySoundBSTR = MakeWideBSTR(m_d.m_szSound);
               m_ptable->PlaySound(mySoundBSTR, 0, 1.0f, 0.f, 0.f, 0, VARIANT_FALSE, VARIANT_TRUE, 0.f);
               SysFreeString(mySoundBSTR);
            }

            animated = true;
         }

         // is the reel in the process of moving??
         if (m_reelInfo[i].motorStepCount != 0)
         {
            m_reelInfo[i].motorOffset += m_reelInfo[i].motorCalcStep;
            m_reelInfo[i].motorStepCount--;
            // have we reached the end of the step
            if (m_reelInfo[i].motorStepCount <= 0)
            {
               m_reelInfo[i].motorStepCount = 0;      // best to be safe (paranoid)
               m_reelInfo[i].motorOffset = 0;

               if (m_reelInfo[i].motorPulses < 0)
               {
                  m_reelInfo[i].motorPulses++;
                  m_reelInfo[i].currentValue--;
                  if (m_reelInfo[i].currentValue < 0)
                  {
                     m_reelInfo[i].currentValue += AdjustValue;
                     // if not the first reel then decrement the next reel by 1
                     if (i != 0)
                        m_reelInfo[i - 1].motorPulses--;
                  }
               }
               else
               {
                  m_reelInfo[i].motorPulses--;
                  m_reelInfo[i].currentValue++;
                  if (m_reelInfo[i].currentValue > OverflowValue)
                  {
                     m_reelInfo[i].currentValue -= AdjustValue;
                     // if not the first reel then increment the next reel
                     // along by 1 (just like a car odometer)
                     if (i != 0)
                        m_reelInfo[i - 1].motorPulses++;
                  }
               }
            }

            animated = true;
         }
      }
   }
   if (animated)
      FireGroupEvent(DISPID_AnimateEvents_Animate);
}

void DispReel::Render(const unsigned int renderMask)
{
   assert(m_renderer != nullptr);
   assert(m_desktopBackdrop);
   const bool isStaticOnly = renderMask & Renderer::STATIC_ONLY;
   const bool isDynamicOnly = renderMask & Renderer::DYNAMIC_ONLY;
   TRACE_FUNCTION();

   if (isStaticOnly
   || !m_d.m_visible
   || !GetPTable()->GetEMReelsEnabled())
      return;

   Texture * const pin = m_ptable->GetImage(m_d.m_szImage);
   if (!pin)
      return;

   // Default depth state: like all desktop backdrop parts, reels write depth 0 (see vs_dmd.sc), limited to their pixels by the alpha test
   m_renderer->m_renderDevice->ResetRenderState();
   m_renderer->m_renderDevice->SetRenderState(RenderState::CULLMODE, RenderState::CULL_NONE);

   m_renderer->m_renderDevice->m_DMDShader->SetFloat(ShaderUniform::alphaTestValue, (float)(128.0 / 255.0));
   m_renderer->m_renderDevice->EnableAlphaBlend(false);

   m_renderer->m_renderDevice->m_DMDShader->SetTechnique(ShaderTechnique::basic_noDMD);

   const vec4 c = convertColor(0xFFFFFFFF, 1.f);
   m_renderer->m_renderDevice->m_DMDShader->SetVector(ShaderUniform::vColor_Intensity, &c);

   m_renderer->m_renderDevice->m_DMDShader->SetVector(ShaderUniform::glassArea, 0.f, 0.f, 1.f, 1.f);

   m_renderer->m_renderDevice->m_DMDShader->SetTexture(ShaderUniform::tex_sprite, pin, false, SamplerFilter::SF_TRILINEAR, SamplerAddressMode::SA_REPEAT, SamplerAddressMode::SA_REPEAT);

   // set up all the reel positions within the object frame
   const float renderspacingx = max(0.0f, m_d.m_reelspacing / (float)EDITOR_BG_WIDTH);
   const float renderspacingy = max(0.0f, m_d.m_reelspacing / (float)EDITOR_BG_HEIGHT);
         float x1 = m_d.m_v1.x / (float)EDITOR_BG_WIDTH  + renderspacingx;
   const float y1 = m_d.m_v1.y / (float)EDITOR_BG_HEIGHT + renderspacingy;

   for (int r = 0; r < m_d.m_reelcount; ++r) //!! optimize by doing all draws in a single one
   {
      const float u0 = m_digitTexCoords[m_reelInfo[r].currentValue].u_min;
      const float v0 = m_digitTexCoords[m_reelInfo[r].currentValue].v_min;
      const float u1 = m_digitTexCoords[m_reelInfo[r].currentValue].u_max;
      const float v1 = m_digitTexCoords[m_reelInfo[r].currentValue].v_max;

      Vertex3D_NoTex2 vertices[4] =
      {
         { 1.f, 1.f, 0.f, 0.f, 0.f, 1.f, u1, v1 },
         { 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, u0, v1 },
         { 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, u1, v0 },
         { 0.f, 0.f, 0.f, 0.f, 0.f, 1.f, u0, v0 }
      };

      for (unsigned int i = 0; i < 4; ++i)
      {
         const Vertex2D clip
            = m_renderer->BackdropToClip(Vertex2D((vertices[i].x * m_renderwidth + x1) * (float)EDITOR_BG_WIDTH, (vertices[i].y * m_renderheight + y1) * (float)EDITOR_BG_HEIGHT));
         vertices[i].x = clip.x;
         vertices[i].y = clip.y;
      }

      m_renderer->m_renderDevice->DrawTexturedQuad(m_renderer->m_renderDevice->m_DMDShader, vertices);

      // move to the next reel
      x1 += renderspacingx + m_renderwidth;
   }

   m_renderer->m_renderDevice->m_DMDShader->SetFloat(ShaderUniform::alphaTestValue, 1.0f);
}

#pragma endregion


void DispReel::Translate(const Vertex2D &offset)
{
   m_d.m_v1.x += offset.x;
   m_d.m_v1.y += offset.y;

   m_d.m_v2.x += offset.x;
   m_d.m_v2.y += offset.y;
}

Vertex2D DispReel::GetCenter() const
{
   return m_d.m_v1;
}

void DispReel::Save(IObjectWriter& writer, const bool saveForUndo)
{
   writer.WriteVector2(FID(VER1), m_d.m_v1);
   writer.WriteVector2(FID(VER2), m_d.m_v2);
   writer.WriteInt(FID(CLRB), m_d.m_backcolor);
   writer.WriteBool(FID(TMON), m_timerEnabled);
   writer.WriteInt(FID(TMIN), m_timerInterval);
   writer.WriteBool(FID(TRNS), m_d.m_transparent);
   writer.WriteString(FID(IMAG), m_d.m_szImage);
   writer.WriteString(FID(SOUN), m_d.m_szSound);
   writer.WriteWideString(FID(NAME), MakeWString(m_name));
   writer.WriteFloat(FID(WDTH), m_d.m_width);
   writer.WriteFloat(FID(HIGH), m_d.m_height);
   writer.WriteFloat(FID(RCNT), (float)m_d.m_reelcount);
   writer.WriteFloat(FID(RSPC), m_d.m_reelspacing);
   writer.WriteFloat(FID(MSTP), (float)m_d.m_motorsteps);
   writer.WriteFloat(FID(RANG), (float)m_d.m_digitrange);
   writer.WriteInt(FID(UPTM), m_d.m_updateinterval);
   writer.WriteBool(FID(UGRD), m_d.m_useImageGrid);
   writer.WriteBool(FID(VISI), m_d.m_visible);
   writer.WriteInt(FID(GIPR), m_d.m_imagesPerGridRow);
   SaveSharedEditableFields(writer);
   writer.EndObject();
}

void DispReel::Load(IObjectReader& reader)
{
   SetDefaults(false);
   reader.AsObject(
      [this](int tag, IObjectReader& reader)
      {
         switch (tag)
         {
         case FID(PIID): reader.AsInt(); break;
         case FID(VER1): m_d.m_v1 = reader.AsVector2(); break;
         case FID(VER2): m_d.m_v2 = reader.AsVector2(); break;
         case FID(WDTH): m_d.m_width = reader.AsFloat(); break;
         case FID(HIGH): m_d.m_height = reader.AsFloat(); break;
         case FID(CLRB): m_d.m_backcolor = reader.AsInt(); break;
         case FID(TMON): m_timerEnabled = reader.AsBool(); break;
         case FID(TMIN): m_timerInterval = reader.AsInt(); break;
         case FID(NAME): m_name = MakeString(reader.AsWideString()); break;
         case FID(TRNS): m_d.m_transparent = reader.AsBool(); break;
         case FID(IMAG): m_d.m_szImage = reader.AsString(); break;
         case FID(RCNT):
         {
            float reel;
            reel = reader.AsFloat();
            m_d.m_reelcount = (int)reel;
            break;
         }
         case FID(RSPC): m_d.m_reelspacing = reader.AsFloat(); break;
         case FID(MSTP):
         {
            float motorsteps;
            motorsteps = reader.AsFloat();
            m_d.m_motorsteps = (int)motorsteps;
            break;
         }
         case FID(SOUN): m_d.m_szSound = reader.AsString(); break;
         case FID(UGRD): m_d.m_useImageGrid = reader.AsBool(); break;
         case FID(VISI): m_d.m_visible = reader.AsBool(); break;
         case FID(GIPR): m_d.m_imagesPerGridRow = reader.AsInt(); break;
         case FID(RANG):
         {
            float dig;
            dig = reader.AsFloat();
            m_d.m_digitrange = (int)dig;
            break;
         }
         case FID(UPTM): m_d.m_updateinterval = reader.AsInt(); break;
         case FID(FONT): reader.AsFontDescriptor(); break; //!! deprecated, only here to support loading of old tables
         default: LoadSharedEditableField(tag, reader); break;
         }
         return true;
      });
}

// The following methods provide the interface to the object through both the editor
// and the script for all of the object properties

STDMETHODIMP DispReel::get_BackColor(OLE_COLOR *pVal)
{
   *pVal = m_d.m_backcolor;
   return S_OK;
}

STDMETHODIMP DispReel::put_BackColor(OLE_COLOR newVal)
{
   m_d.m_backcolor = newVal;
   return S_OK;
}

STDMETHODIMP DispReel::get_Reels(float *pVal)
{
   *pVal = (float)GetReels();
   return S_OK;
}

STDMETHODIMP DispReel::put_Reels(float newVal)
{
   SetReels((int)newVal);
   return S_OK;
}

STDMETHODIMP DispReel::get_Width(float *pVal)
{
   *pVal = GetWidth();
   return S_OK;
}

STDMETHODIMP DispReel::put_Width(float newVal)
{
   SetWidth(newVal);
   return S_OK;
}

STDMETHODIMP DispReel::get_Height(float *pVal)
{
   *pVal = GetHeight();
   return S_OK;
}

STDMETHODIMP DispReel::put_Height(float newVal)
{
   SetHeight(newVal);
   return S_OK;
}

STDMETHODIMP DispReel::get_X(float *pVal)
{
   *pVal = GetX();
   return S_OK;
}

STDMETHODIMP DispReel::put_X(float newVal)
{
   SetX(newVal);
   return S_OK;
}

STDMETHODIMP DispReel::get_Y(float *pVal)
{
   *pVal = GetY();
   return S_OK;
}

STDMETHODIMP DispReel::put_Y(float newVal)
{
   SetY(newVal);
   return S_OK;
}

STDMETHODIMP DispReel::get_IsTransparent(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_d.m_transparent);
   return S_OK;
}

STDMETHODIMP DispReel::put_IsTransparent(VARIANT_BOOL newVal)
{
   m_d.m_transparent = VBTOb(newVal);
   return S_OK;
}

STDMETHODIMP DispReel::get_Image(BSTR *pVal)
{
   *pVal = MakeWideBSTR(m_d.m_szImage);
   return S_OK;
}

STDMETHODIMP DispReel::put_Image(BSTR newVal)
{
   const string szImage = MakeString(newVal);
   const Texture * const tex = m_ptable->GetImage(szImage);
   if (tex && tex->IsHDR())
   {
      ShowError("Cannot use a HDR image (.exr/.hdr) here");
      return E_FAIL;
   }
   m_d.m_szImage = szImage;

   return S_OK;
}

STDMETHODIMP DispReel::get_Spacing(float *pVal)
{
   *pVal = GetSpacing();
   return S_OK;
}

STDMETHODIMP DispReel::put_Spacing(float newVal)
{
   SetSpacing(newVal);
   return S_OK;
}

STDMETHODIMP DispReel::get_Sound(BSTR *pVal)
{
   *pVal = MakeWideBSTR(m_d.m_szSound);
   return S_OK;
}

STDMETHODIMP DispReel::put_Sound(BSTR newVal)
{
   m_d.m_szSound = MakeString(newVal);
   return S_OK;
}

STDMETHODIMP DispReel::get_Steps(float *pVal)
{
   *pVal = (float)GetMotorSteps();
   return S_OK;
}

STDMETHODIMP DispReel::put_Steps(float newVal)
{
   SetMotorSteps((int)newVal);
   return S_OK;
}

STDMETHODIMP DispReel::get_Range(float *pVal)
{
   *pVal = (float)GetRange();
   return S_OK;
}

STDMETHODIMP DispReel::put_Range(float newVal)
{
   SetRange((int)newVal);
   return S_OK;
}

STDMETHODIMP DispReel::get_UpdateInterval(LONG *pVal)
{
   *pVal = GetUpdateInterval();
   return S_OK;
}

STDMETHODIMP DispReel::put_UpdateInterval(LONG newVal)
{
   SetUpdateInterval((int)newVal);
   if (g_pplayer)
      m_timeNextUpdate = g_pplayer->m_time_msec + m_d.m_updateinterval;

   return S_OK;
}

STDMETHODIMP DispReel::get_UseImageGrid(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_d.m_useImageGrid);
   return S_OK;
}

STDMETHODIMP DispReel::put_UseImageGrid(VARIANT_BOOL newVal)
{
   m_d.m_useImageGrid = VBTOb(newVal);
   return S_OK;
}

STDMETHODIMP DispReel::get_Visible(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_d.m_visible);
   return S_OK;
}

STDMETHODIMP DispReel::put_Visible(VARIANT_BOOL newVal)
{
   m_d.m_visible = VBTOb(newVal);
   return S_OK;
}

STDMETHODIMP DispReel::get_ImagesPerGridRow(LONG *pVal)
{
   *pVal = GetImagesPerGridRow();
   return S_OK;
}

STDMETHODIMP DispReel::put_ImagesPerGridRow(LONG newVal)
{
   SetImagesPerGridRow((int)newVal);
   return S_OK;
}

STDMETHODIMP DispReel::AddValue(LONG Value)
{
   const bool bNegative = (Value < 0);

   // ensure a positive number
   int val = labs(Value);

   // get the base of this reel
   const int valbase = m_d.m_digitrange + 1;

   // start at the right most reel and move left
   int i = m_d.m_reelcount - 1;
   while ((val != 0) && (i >= 0))
   {
      const int digitValue = val % valbase;
      // remove the value for this reel from the overall number
      val /= valbase;

      if (bNegative)
         m_reelInfo[i].motorPulses -= digitValue;
      else
         m_reelInfo[i].motorPulses += digitValue;

      // move to next reel
      i--;
   }

   return S_OK;
}

STDMETHODIMP DispReel::SetValue(LONG Value)
{
   // ensure a positive number
   int val = labs(Value);

   // get the base of this reel
   const int valbase = m_d.m_digitrange + 1;

   // reset the motor
   for (int l = 0; l < m_d.m_reelcount; ++l)
   {
      m_reelInfo[l].currentValue = 0;
      m_reelInfo[l].motorPulses = 0;
      m_reelInfo[l].motorStepCount = 0;
      m_reelInfo[l].motorCalcStep = 0;
      m_reelInfo[l].motorOffset = 0;
   }

   // set the reel values (startint at the right most reel and move left)
   int i = m_d.m_reelcount - 1;
   while ((val != 0) && (i >= 0))
   {
      const int digitValue = val % valbase;
      // remove the value for this reel from the overall number
      val /= valbase;
      m_reelInfo[i].currentValue = digitValue;
      // move to next reel
      i--;
   }

   // force an immediate screen update
   if (g_pplayer)
      m_timeNextUpdate = g_pplayer->m_time_msec;

   return S_OK;
}

STDMETHODIMP DispReel::ResetToZero()
{
   int carry = 0;
   const int overflowValue = m_d.m_digitrange + 1;

   // work for the last reel to the first one
   for (int i = m_d.m_reelcount - 1; i >= 0; i--)
   {
      const int adjust = overflowValue - carry - m_reelInfo[i].currentValue;
      carry = 0;

      if (adjust != overflowValue)
      {
         // overwrite the pulse count with the adjust value
         m_reelInfo[i].motorPulses = adjust;
         // as this reel returns to zero it will roll over the next reel along
         carry = 1;
      }
   }

   return S_OK;
}

STDMETHODIMP DispReel::SpinReel(LONG ReelNumber, LONG PulseCount)
{
   if ((ReelNumber >= 1) && (ReelNumber <= m_d.m_reelcount))
   {
      const int reel = ReelNumber - 1;
      m_reelInfo[reel].motorPulses += PulseCount;
      return S_OK;
   }
   else
      return E_FAIL;
}


float DispReel::getBoxWidth() const
{
   const float width = (float)m_d.m_reelcount * m_d.m_width
      + (float)m_d.m_reelcount * m_d.m_reelspacing
      + m_d.m_reelspacing; // spacing also includes edges
   return width;
}

float DispReel::getBoxHeight() const
{
   const float height = m_d.m_height + m_d.m_reelspacing + m_d.m_reelspacing; // spacing also includes edges
   return height;
}
