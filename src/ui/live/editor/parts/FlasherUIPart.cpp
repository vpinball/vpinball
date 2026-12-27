#include "core/stdafx.h"
#include "FlasherUIPart.h"

#include "../BlueprintRenderContext.h"
#include "../ops/ReferenceImageOp.h"
#include "core/player.h"
#include "math/matrix.h"
#include "plugins/VPXPlugin.h"
#include "ui/live/LiveUI.h"
#include "utils/color.h"


namespace VPX::EditorUI
{

FlasherUIPart::FlasherUIPart(Flasher* flasher)
   : EditableUIPart(flasher, { &Data::m_isVisible })
{
}

FlasherUIPart::TransformMask FlasherUIPart::GetTransform(Matrix3D& transform)
{
   const Vertex2D center = m_part->GetCenter();
   const Matrix3D scaleM = Matrix3D::MatrixScale(m_curveScale.x, m_curveScale.y, 1.f);
   if (m_part->m_desktopBackdrop)
   {
      // Backdrop flashers are flat, in the 2D backdrop XY plane (only in plane rotation applies)
      transform = scaleM * Matrix3D::MatrixRotateZ(ANGTORAD(m_part->m_d.m_rotZ)) * Matrix3D::MatrixTranslate(center.x, center.y, 0.f);
      return static_cast<TransformMask>(TM_TransAny | TM_RotZ | TM_ScaleX | TM_ScaleY | TM_ScaleAll);
   }
   const Matrix3D trans = Matrix3D::MatrixTranslate(center.x, center.y, m_part->m_d.m_height);
   const Matrix3D rotx = Matrix3D::MatrixRotateX(ANGTORAD(m_part->m_d.m_rotX));
   const Matrix3D roty = Matrix3D::MatrixRotateY(ANGTORAD(m_part->m_d.m_rotY));
   const Matrix3D rotz = Matrix3D::MatrixRotateZ(ANGTORAD(m_part->m_d.m_rotZ));
   transform = scaleM * rotz * roty * rotx * trans;
   return static_cast<TransformMask>(TM_TransAny | TM_RotAny | TM_ScaleX | TM_ScaleY | TM_ScaleAll);
}

bool FlasherUIPart::ForcedVisibleInEditor() const
{
   // Reference images are flashers authored as invisible in play, shown in the editor instead.
   // Never on the live copy: the inspected game keeps its own state (and its parts must not be written).
   return m_part->GetPTable()->m_liveBaseTable == nullptr && ReferenceImageOp::IsReferenceImage(this);
}

DragPointCurve* FlasherUIPart::GetDragPointCurve() const { return (GetPointEditContext() == nullptr && ReferenceImageOp::IsReferenceImage(this)) ? nullptr : &m_part->m_curve; }

void FlasherUIPart::SetTransform(const vec3& pos, const vec3& scale, const vec3& rot)
{
   const Vertex2D center = m_part->GetCenter();
   // In plane scaling is applied to the drag points (in the part local frame, before the render rotation)
   vec3 curveScale = scale;
   if (ReferenceImageOp::IsReferenceImage(this))
   {
      // Reference images scale uniformly (gizmo axes, S and its axis constraints alike), so that the image is not stretched
      // (the Size field of the Reference Image section sets the axes apart)
      const Vertex2D uniform = ReferenceImageMath::UniformScale(Vertex2D(scale.x, scale.y), m_curveScale, m_lastScaleRequest);
      curveScale = vec3(uniform.x, uniform.y, scale.z);
      m_lastScaleRequest = Vertex2D(scale.x, scale.y);
   }
   SetCurveScale(curveScale);
   const Vertex2D offset { pos.x - center.x, pos.y - center.y };
   m_part->Translate(offset);
   m_translated.x += offset.x;
   m_translated.y += offset.y;
   if (m_part->m_desktopBackdrop)
   {
      m_part->put_RotZ(rot.z);
      return;
   }
   m_part->put_Height(pos.z);
   m_part->put_RotX(rot.x);
   m_part->put_RotY(rot.y);
   m_part->put_RotZ(rot.z);
}

// Flasher::Translate also moves the render vertices, which the captured data does not hold: they are
// translated back by the offset applied since the capture (the drag points are then restored over it)
std::function<void()> FlasherUIPart::CaptureTransformState()
{
   return [this, restoreBase = EditableUIPart<Flasher>::CaptureTransformState(), translated = m_translated]()
   {
      m_part->Translate(Vertex2D { translated.x - m_translated.x, translated.y - m_translated.y });
      m_translated = translated;
      restoreBase();
   };
}

void FlasherUIPart::RenderOverlay(const EditorRenderContext& ctx)
{
   ctx.DrawWireframe(m_part);
}

void FlasherUIPart::RenderBlueprint(const BlueprintRenderContext& ctx)
{
   if (ctx.GetPass() == BlueprintRenderContext::Pass::Fill)
   {
      if (m_part->m_curve.GetPoints().empty())
         return;

      ctx.SetFillColor(m_part->GetPTable()->RenderSolid() ? g_settingsService.GetAppSettings().GetEditor_FillColor() : -1);
      ctx.SetObject(this);
      // Don't want border color to be over-ridden when selected - that will be drawn later
      ctx.SetBorderColor(-1, false, 0);

      vector<RenderVertex> vvertex;
      m_part->m_curve.GetRgVertex(vvertex);
      if (!m_part->GetPTable()->RenderSolid() || !m_part->m_d.m_displayTexture)
      {
         ctx.Polygon(vvertex);
      }
      else if (Texture* const ppi = m_part->m_ptable->GetImage(m_part->m_d.m_szImageA))
      {
         if (m_part->m_d.m_imagealignment == ImageModeWrap)
         {
            float _minx = FLT_MAX;
            float _miny = FLT_MAX;
            float _maxx = -FLT_MAX;
            float _maxy = -FLT_MAX;
            for (const auto& v : vvertex)
            {
               if (v.x < _minx)
                  _minx = v.x;
               if (v.x > _maxx)
                  _maxx = v.x;
               if (v.y < _miny)
                  _miny = v.y;
               if (v.y > _maxy)
                  _maxy = v.y;
            }

            ctx.PolygonImage(vvertex, ppi, _minx, _miny, _minx + (_maxx - _minx), _miny + (_maxy - _miny));
         }
         else
         {
            ctx.PolygonImage(vvertex, ppi, m_part->m_ptable->m_left, m_part->m_ptable->m_top, m_part->m_ptable->m_right, m_part->m_ptable->m_bottom);
         }
      }
      else
      {
         ctx.Polygon(vvertex);
      }
   }
   else
   {
      ctx.SetFillColor(-1);
      ctx.SetBorderColor(RGB(0, 0, 0), false, 0);
      ctx.SetObject(this); // For selected formatting
      ctx.SetObject(nullptr);

      vector<RenderVertex> vvertex; //!! check/reuse from Fill pass
      m_part->m_curve.GetRgVertex(vvertex);
      ctx.Polygon(vvertex);

      // Except for flasher mode, shape is simplified before rendering into its bounding rectangle
      if (m_part->m_d.m_renderMode != FlasherData::RenderMode::FLASHER)
      {
         float _minx = FLT_MAX;
         float _miny = FLT_MAX;
         float _maxx = -FLT_MAX;
         float _maxy = -FLT_MAX;
         for (const auto& v : vvertex)
         {
            if (v.x < _minx)
               _minx = v.x;
            if (v.x > _maxx)
               _maxx = v.x;
            if (v.y < _miny)
               _miny = v.y;
            if (v.y > _maxy)
               _maxy = v.y;
         }
         ctx.Rectangle(_minx, _miny, _maxx, _maxy);
      }

      // if the item is selected then draw the dragpoints (or if we are always to draw dragpoints); reference images have no point handles
      bool drawDragpoints
         = GetDragPointCurve() != nullptr && (ctx.m_partSelected || (this == ctx.m_pointEditPart) || (!ctx.m_exportMode && g_settingsService.GetAppSettings().GetEditor_ShowDragPoints()));
      if (!drawDragpoints && GetDragPointCurve() != nullptr)
      {
         // if any of the dragpoints of this object are selected then draw all the dragpoints
         for (const auto& pdp : m_part->m_curve.GetPoints())
         {
            if (ctx.IsPointSelected(pdp.get()))
            {
               drawDragpoints = true;
               break;
            }
         }
      }

      if (drawDragpoints)
      {
         ctx.SetFillColor(-1);
         for (const auto& pdp : m_part->m_curve.GetPoints())
         {
            ctx.SetBorderColor((ctx.m_hotPoint == pdp.get()) ? RGB(0, 255, 0) : RGB(255, 0, 0), false, 0);
            ctx.SetObject(this, pdp.get());
            ctx.Ellipse2(pdp->GetX(), pdp->GetY(), 8);
         }
      }

      // Little cross at the object center
      const Vertex2D center = m_part->GetCenter();
      ctx.Line(center.x - 10.0f, center.y, center.x + 10.0f, center.y);
      ctx.Line(center.x, center.y - 10.0f, center.x, center.y + 10.0f);
   }
}

void FlasherUIPart::UpdatePropertyPane(PropertyPane& props)
{
   props.EditableHeader("Flasher"s, m_part);

   if (ReferenceImageOp::IsReferenceImage(this))
   {
      if (props.BeginSection("Reference Image"s))
      {
         props.SliderInt<Flasher>(
            m_part, "Opacity"s, 0, 100, //
            [](const Flasher* flasher) { return flasher->m_d.m_alpha; }, //
            [](Flasher* flasher, int v) { flasher->m_d.m_alpha = v; });
         props.ImageCombo<Flasher>(
            m_part, "Image"s, //
            [](const Flasher* flasher) { return flasher->m_d.m_szImageA; }, //
            [](Flasher* flasher, const string& v)
            {
               if (ReferenceImageOp::IsReferenceImage(flasher, &g_pplayer->m_liveUI->m_editorUI)) // Co-edited flashers of a mixed selection are left alone
                  ReferenceImageOp::ReplaceImage(flasher, v);
            },
            "Replaces the image, keeping the position, rotation and width (fitted to its aspect)");
         props.InputFloat2<Flasher>(
            m_part, "Size"s, //
            [](const Flasher* flasher)
            {
               const ReferenceImageMath::Rect rect = ReferenceImageOp::GetRect(flasher);
               return Vertex2D(rect.width, rect.height);
            }, //
            [](Flasher* flasher, const Vertex2D& v)
            {
               if (ReferenceImageOp::IsReferenceImage(flasher, &g_pplayer->m_liveUI->m_editorUI))
                  ReferenceImageOp::SetSize(flasher, v);
            },
            PropertyPane::Unit::VPLength, 1, "Width and height. The gizmo and S scale both together; set them apart here (Fit to Image restores the image's aspect)");
         props.Button<Flasher>(
            m_part, "Fit to Image"s,
            [](Flasher* flasher)
            {
               if (ReferenceImageOp::IsReferenceImage(flasher, &g_pplayer->m_liveUI->m_editorUI))
                  ReferenceImageOp::FitToImage(flasher);
            },
            "Rebuilds a clean rectangle at the image's aspect, keeping the centre, rotation and width");
         props.EndSection();
      }
   }

   UpdateCurveSection(props);

   if (props.BeginSection("Visuals"s))
   {
      const FlasherData::RenderMode renderMode = props.GetEditedPart<Flasher>(m_part)->m_d.m_renderMode;
      props.Checkbox<Flasher>(
         m_part, "Visible"s, //
         [this](const Flasher* flasher) { return GetVisibility(flasher); }, //
         [this](Flasher* flasher, bool v) { SetVisibility(flasher, v); });
      props.Combo<Flasher>(
         m_part, "Render Mode"s, vector { "Flasher"s, "DMD"s, "Display"s, "Alpha.Seg."s, "Ext.Renderer."s }, //
         [](const Flasher* flasher) { return flasher->m_d.m_renderMode; }, //
         [](Flasher* flasher, int v)
         {
            flasher->m_d.m_renderMode = static_cast<FlasherData::RenderMode>(v);
            // Each render mode uses the render style differently: make sure the stored value matches what the style combo shows
            if (v == FlasherData::EXT_RENDER
               && (flasher->m_d.m_renderStyle < VPXWindowId::VPXWINDOW_Backglass || flasher->m_d.m_renderStyle > VPXWindowId::VPXWINDOW_Topper))
               flasher->m_d.m_renderStyle = VPXWindowId::VPXWINDOW_Backglass;
         },
         "What this part renders: a lit flasher, a DMD, a display, an alpha segment display, or an external renderer");
      if (renderMode != FlasherData::EXT_RENDER)
      {
         props.InputRGB<Flasher>(
            m_part, "Color"s, //
            [](const Flasher* flasher) { return convertColor(flasher->m_d.m_color); }, //
            [](Flasher* flasher, const vec3& v) { flasher->m_d.m_color = convertColorRGB(v); });
      }
      props.InputFloat<Flasher>(
         m_part, "Depth bias"s, //
         [](const Flasher* flasher) { return flasher->m_d.m_depthBias; }, //
         [](Flasher* flasher, float v) { flasher->m_d.m_depthBias = v; }, PropertyPane::Unit::None, 0, "Depth offset applied at render time to fix flickering between overlapping parts");

      if (renderMode == FlasherData::FLASHER)
      {
         props.Combo<Flasher>(
            m_part, "Image Mode"s, vector { "World"s, "Wrap"s }, //
            [](const Flasher* flasher) { return static_cast<int>(flasher->m_d.m_imagealignment); }, //
            [](Flasher* flasher, int v) { flasher->m_d.m_imagealignment = static_cast<RampImageAlignment>(v); },
            "World maps the image in table space; Wrap stretches it along the part's shape");
         props.ImageCombo<Flasher>(
            m_part, "Image A"s, //
            [](const Flasher* flasher) { return flasher->m_d.m_szImageA; }, //
            [](Flasher* flasher, const string& v) { flasher->m_d.m_szImageA = v; });
         props.ImageCombo<Flasher>(
            m_part, "Image B"s, //
            [](const Flasher* flasher) { return flasher->m_d.m_szImageB; }, //
            [](Flasher* flasher, const string& v) { flasher->m_d.m_szImageB = v; }, "Second image blended with Image A using the Mix settings");
         props.MaterialVisuals(m_part, {}, nullptr, {}, nullptr, &Data::m_displayTexture);
         props.Combo<Flasher>(
            m_part, "Mix"s, vector { "None"s, "Additive"s, "Overlay"s, "Multiply"s, "Screen"s }, //
            [](const Flasher* flasher) { return static_cast<int>(flasher->m_d.m_filter); }, //
            [](Flasher* flasher, int v) { flasher->m_d.m_filter = static_cast<Filters>(v); }, "How Image B is blended over Image A");
         props.InputInt<Flasher>(
            m_part, "Mix Factor (%)"s, //
            [](const Flasher* flasher) { return flasher->m_d.m_filterAmount; }, //
            [](Flasher* flasher, int v) { flasher->m_d.m_filterAmount = v; }, "Strength of the blend between Image A and Image B");
      }
      else if (renderMode == FlasherData::EXT_RENDER)
      {
         props.Combo<Flasher>(
            m_part, "Renderer"s, vector { "Backglass"s, "Score View"s, "Topper"s }, //
            [](const Flasher* flasher) { return flasher->m_d.m_renderStyle - VPXWindowId::VPXWINDOW_Backglass; }, //
            [](Flasher* flasher, int v) { flasher->m_d.m_renderStyle = v + VPXWindowId::VPXWINDOW_Backglass; }, "Window whose content is mirrored on this flasher");
      }
      else
      {
         if (renderMode == FlasherData::DMD)
         {
            props.Combo<Flasher>(
               m_part, "Render Style"s, vector { "Legacy VPX"s, "Neon Plasma"s, "Red LED"s, "Green LED"s, "Yellow LED"s, "Generic Plasma"s, "Generic LED"s, "Colorized"s }, //
               [](const Flasher* flasher) { return flasher->m_d.m_renderStyle; }, //
               [](Flasher* flasher, int v) { flasher->m_d.m_renderStyle = v; });
         }
         else if (renderMode == FlasherData::DISPLAY)
         {
            props.Combo<Flasher>(
               m_part, "Render Style"s, vector { "Pixelated"s, "Smoothed"s, "CRT"s }, //
               [](const Flasher* flasher) { return flasher->m_d.m_renderStyle; }, //
               [](Flasher* flasher, int v) { flasher->m_d.m_renderStyle = v; });
         }
         else if (renderMode == FlasherData::ALPHASEG)
         {
            vector<string> styles;
            for (int i2 = 0; i2 < 5; i2++)
            {
               const string family = i2 == 0 ? "Generic: "s : i2 == 1 ? "Gottlieb: "s : i2 == 2 ? "Williams: "s : i2 == 3 ? "Bally: "s : "Atari: "s;
               styles.push_back(family + "Neon Plasma");
               styles.push_back(family + "Blue VFD");
               styles.push_back(family + "Green VFD");
               styles.push_back(family + "Red LED");
               styles.push_back(family + "Green LED");
               styles.push_back(family + "Yellow LED");
               styles.push_back(family + "Generic Plasma");
               styles.push_back(family + "Generic LED");
            }
            props.Combo<Flasher>(
               m_part, "Render Style"s, styles, //
               [](const Flasher* flasher) { return flasher->m_d.m_renderStyle; }, //
               [](Flasher* flasher, int v) { flasher->m_d.m_renderStyle = v; });
         }
         if (renderMode == FlasherData::DMD || renderMode == FlasherData::DISPLAY)
            props.InputResURI<Flasher>(
               m_part, "Source"s, //
               [](const Flasher* flasher) { return flasher->m_d.m_imageSrcLink; }, //
               [](Flasher* flasher, const string& v) { flasher->m_d.m_imageSrcLink = v; }, //
               ResURIKind::Display, "URI of the source feeding the content to display (plugin resource or shared state)",
               renderMode == FlasherData::DMD ? DisplayFamily::Dmd : DisplayFamily::NonDmd);
         else if (renderMode == FlasherData::ALPHASEG)
            props.InputResURI<Flasher>(
               m_part, "Source"s, //
               [](const Flasher* flasher) { return flasher->m_d.m_imageSrcLink; }, //
               [](Flasher* flasher, const string& v) { flasher->m_d.m_imageSrcLink = v; }, //
               ResURIKind::SegDisplay, "URI of the source feeding the content to display (plugin resource or shared state)");
         else
            props.InputString<Flasher>(
               m_part, "Source"s, //
               [](const Flasher* flasher) { return flasher->m_d.m_imageSrcLink; }, //
               [](Flasher* flasher, const string& v) { flasher->m_d.m_imageSrcLink = v; }, "URI of the source feeding the content to display (plugin resource or shared state)");
         props.ImageCombo<Flasher>(
            m_part, "Glass"s, //
            [](const Flasher* flasher) { return flasher->m_d.m_szImageA; }, //
            [](Flasher* flasher, const string& v) { flasher->m_d.m_szImageA = v; }, "Image of the glass covering the display (tint & reflections)");
         props.InputFloat<Flasher>(
            m_part, "Glass Roughness"s, //
            [](const Flasher* flasher) { return flasher->m_d.m_glassRoughness; }, //
            [](Flasher* flasher, float v) { flasher->m_d.m_glassRoughness = v; }, PropertyPane::Unit::None, 0, "Roughness of the glass' reflections (0 = mirror)");
         props.InputRGB<Flasher>(
            m_part, "Glass Ambient", //
            [](const Flasher* flasher) { return convertColor(flasher->m_d.m_glassAmbient); }, //
            [](Flasher* flasher, const vec3& v) { flasher->m_d.m_glassAmbient = convertColorRGB(v); }, "Ambient color tinting the glass");
         props.InputFloat<Flasher>(
            m_part, "Glass Pad Left"s, //
            [](const Flasher* flasher) { return flasher->m_d.m_glassPadLeft; }, //
            [](Flasher* flasher, float v) { flasher->m_d.m_glassPadLeft = v; }, PropertyPane::Unit::Percent, 1, "Margin between the display content and the glass edge");
         props.InputFloat<Flasher>(
            m_part, "Glass Pad Right"s, //
            [](const Flasher* flasher) { return flasher->m_d.m_glassPadRight; }, //
            [](Flasher* flasher, float v) { flasher->m_d.m_glassPadRight = v; }, PropertyPane::Unit::Percent, 1, "Margin between the display content and the glass edge");
         props.InputFloat<Flasher>(
            m_part, "Glass Pad Top"s, //
            [](const Flasher* flasher) { return flasher->m_d.m_glassPadTop; }, //
            [](Flasher* flasher, float v) { flasher->m_d.m_glassPadTop = v; }, PropertyPane::Unit::Percent, 1, "Margin between the display content and the glass edge");
         props.InputFloat<Flasher>(
            m_part, "Glass Pad Bottom"s, //
            [](const Flasher* flasher) { return flasher->m_d.m_glassPadBottom; }, //
            [](Flasher* flasher, float v) { flasher->m_d.m_glassPadBottom = v; }, PropertyPane::Unit::Percent, 1, "Margin between the display content and the glass edge");
      }
      // Show in Editor (Flasher mode has it below its images)
      if (renderMode != FlasherData::FLASHER)
         props.MaterialVisuals(m_part, {}, nullptr, {}, nullptr, &Data::m_displayTexture);
      props.EndSection();
   }

   if (props.BeginSection("Transparency"s))
   {
      props.InputInt<Flasher>(
         m_part, "Opacity (%)"s, //
         [](const Flasher* flasher) { return flasher->m_d.m_alpha; }, //
         [](Flasher* flasher, int v) { flasher->m_d.m_alpha = v; });
      props.LightmapCombo<Flasher>(
         m_part, "Lightmap"s, //
         [](const Flasher* flasher) { return flasher->m_d.m_szLightmap; }, //
         [](Flasher* flasher, const string& v) { flasher->m_d.m_szLightmap = v; }, "Use this light's illumination as the part's baked lighting");
      props.InputResURI<Flasher>(
         m_part, "State Link"s, //
         [](const Flasher* flasher) { return flasher->m_d.m_stateSrcLink; }, //
         [](Flasher* flasher, const string& v) { flasher->m_d.m_stateSrcLink = v; }, ResURIKind::State,
         "URI linking this part's state to a shared state source (plugin or external controller)", DisplayFamily::Any, -1, false, -1);
      // Alpha Segment (which always uses max blending) and external rendering ignore both of these, see Flasher::Render
      const Flasher *const edited = props.GetEditedPart<Flasher>(m_part);
      const FlasherData::RenderMode renderMode = edited->m_d.m_renderMode;
      if (renderMode != FlasherData::ALPHASEG && renderMode != FlasherData::EXT_RENDER)
      {
         // The 2 additive modes add the very same light and only differ in what they do to what is behind the flasher:
         // 'amplify' brightens it (the historical behavior), 'absorb' darkens it, to fake a Fresnel like reflection
         vector<string> addBlendModes { "Off"s, "On, amplify"s };
         if (edited->CanAbsorbBlend())
            addBlendModes.push_back("On, absorb"s);
         // Clamped so that absorb shows as amplify where it is not honored, which is also how it renders there
         const int lastMode = static_cast<int>(addBlendModes.size()) - 1;
         props.Combo<Flasher>(
            m_part, "Additive Blend"s, addBlendModes, //
            [lastMode](const Flasher* flasher) { return clamp(flasher->m_d.m_addBlend, 0, lastMode); }, //
            [](Flasher* flasher, int v) { flasher->m_d.m_addBlend = v; }, "Blend additively: amplify brightens what is behind the flasher, absorb darkens it like a glass reflection");
         props.InputFloat<Flasher>(
            m_part, "Modulate"s, //
            [](const Flasher* flasher) { return flasher->m_d.m_modulate_vs_add; }, //
            [](Flasher* flasher, float v) { flasher->m_d.m_modulate_vs_add = v; }, PropertyPane::Unit::Percent, 1, "Blend between adding light (0%) and modulating the surface color (100%)");
      }
      props.EndSection();
   }

   if (props.BeginSection("Position"s))
   {
      props.InputFloat3<Flasher>(
         m_part, "Position"s, //
         [](const Flasher* flasher)
         {
            const Vertex2D center = flasher->GetCenter();
            return vec3(center.x, center.y, flasher->m_d.m_height);
         }, //
         [](Flasher* flasher, const vec3& v)
         {
            const Vertex2D center = flasher->GetCenter();
            flasher->m_curve.TranslatePoints(Vertex2D { v.x - center.x, v.y - center.y });
            flasher->put_Height(v.z);
         },
         PropertyPane::Unit::VPLength, 1);
      props.InputFloat3<Flasher>(
         m_part, "Rotation"s, //
         [](const Flasher* flasher) { return vec3(flasher->m_d.m_rotX, flasher->m_d.m_rotY, flasher->m_d.m_rotZ); }, //
         [](Flasher* flasher, const vec3& v)
         {
            flasher->m_d.m_rotX = v.x;
            flasher->m_d.m_rotY = v.y;
            flasher->m_d.m_rotZ = v.z;
         },
         PropertyPane::Unit::Degree, 1);
      props.EndSection();
   }

   props.TimerSection(m_part);
}

}
