#pragma once

#include "../PropertyPane.h"
#include "core/ieditable.h"
#include "math/dragpoint.h"
#include "math/matrix.h"

#include <functional>
#include <initializer_list>
#include <type_traits>
#include <utility>

class DragPointCurve;

namespace VPX::EditorUI
{

class BlueprintRenderContext;

enum class ViewMode
{
   PreviewCam,
   EditorCam,
   DesktopBackdrop
};


class EditorRenderContext
{
public:
   virtual ~EditorRenderContext() { }

   virtual bool NeedsLiveTableSync() const = 0;
   virtual ImU32 GetColor(bool selected) const = 0;
   virtual bool IsSelected() const = 0;
   virtual bool IsShowInvisible() const = 0;
   virtual ViewMode GetViewMode() const = 0;
   virtual ImDrawList* GetDrawList() const = 0;
   virtual ImVec2 Project(const Vertex3Ds& point) const = 0;

   virtual void DrawLine(const Vertex3Ds& a, const Vertex3Ds& b, ImU32 color) const = 0;
   virtual void DrawCircle(const Vertex3Ds& center, const Vertex3Ds& x, const Vertex3Ds& y, float radius, ImU32 color) const = 0;
   virtual void DrawHitObjects(IEditable* editable) const = 0;
   virtual void DrawWireframe(IEditable* editable) const = 0;
   // Records a scene part into the view being rendered (used for parts the scene record skips, like
   // reference images): a no-op for contexts without a view recording in progress
   virtual void DrawScenePart(IEditable* editable) const { }
};


// Editor interface exposed to a UIPart while its drag point curve is being edited (point edit mode).
// It gives access to the current point selection and to the editor-side side effects
// (undo marking, renderable/physics refresh) needed by point editing commands.
class DragPointEditContext
{
public:
   virtual ~DragPointEditContext() = default;

   virtual const vector<DragPoint*>& GetSelectedPoints() const = 0;
   virtual bool IsCenterEditMode() const = 0; // Whether the edited part's center point is being edited instead of its drag point curve
   virtual void BeginPointEdit() = 0; // Mark the edited part for undo, before modifying its curve points
   virtual void EndPointEdit() = 0; // Commit point modifications: refresh curve bounds, rendering & physics
};


class EditorUIPart
{
public:
   EditorUIPart(IEditable* editable)
      : m_editable(editable)
   {
   }
   virtual ~EditorUIPart() { }

   IEditable* GetEditable() const { return m_editable; }

   const string& GetOutlinerPath() const { return m_outlinerPath; }
   void SetOutlinerPath(const string& path) { m_outlinerPath = path; }

   enum TransformMask
   {
      TM_TransX = 0x0001,
      TM_TransY = 0x0002,
      TM_TransZ = 0x0004,
      TM_RotX = 0x0008,
      TM_RotY = 0x0010,
      TM_RotZ = 0x0020,
      TM_ScaleX = 0x0040,
      TM_ScaleY = 0x0080,
      TM_ScaleZ = 0x0100,
      TM_ScaleAll = 0x0200,

      TM_None = 0x0000,
      TM_TransAny = 0x0007,
      TM_RotAny = 0x0038,
      TM_ScaleAny = 0x03c0,
      TM_TRSAny = 0x03ff
   };
   virtual TransformMask GetTransform(Matrix3D& transform) = 0;
   virtual void SetTransform(const vec3& pos, const vec3& scale, const vec3& rot) = 0;
   // Captures what SetTransform writes (part data, drag point positions, curve rotation & scale) and returns a function
   // restoring it, to try a transform without changing the part. Parts deriving more state restore it too (see FlasherUIPart)
   virtual std::function<void()> CaptureTransformState();

   virtual void Render(const EditorRenderContext& ctx) = 0;

   // Win32-style 2D top-down 'blueprint' view drawing. Called once per blueprint render pass
   // (fills below the grid, then outlines above it): check ctx.GetPass() to branch between
   // the fill pass (the win32 UIRenderPass1 equivalent) and the outline pass (UIRenderPass2).
   // The pane filters visibility before calling; the default implementation draws nothing.
   virtual void RenderBlueprint(const BlueprintRenderContext& ctx) { }

   // Restores the part's authored visibility values in its m_d fields, reverting the visibility overrides
   // applied for editor display (before the part is saved, copied, removed from the table or left by the editor).
   // Only valid while the part is alive: a UI part may outlive it (e.g. referenced by an undo selection state)
   virtual void RestorePartVisibility() { }

   // Surround direct reads/writes of the part's m_d (multi-edit, undo snapshots), may nest: Begin puts the authored visibility in m_d
   // instead of the editor display override, End takes the m_d values as authored (if 'modified') and puts the override back
   virtual void BeginDirectEdit() { }
   virtual void EndDirectEdit(bool modified) { }

   // Takes the part's m_d visibility values as the authored ones (after an undo/redo step reloaded them)
   virtual void SyncPartVisibility() { }

   // The authored value of the part's primary render-visibility field: the shadowed editor value
   // for parts driven by the editor, unaffected by the per-frame display overrides written to m_d
   virtual bool IsAuthoredVisible() const { return true; }

   // Returns the editable drag point curve of this part, nullptr if it does not have one
   virtual DragPointCurve* GetDragPointCurve() const { return nullptr; }

   // Editable center point support (e.g. light bulb center, light sequencer animation center). When the
   // part exposes one, Tab switches the point edit mode between the drag point curve and the center.
   virtual bool HasEditCenter() const { return false; }
   virtual Vertex3Ds GetEditCenter() const { return Vertex3Ds(0.f, 0.f, 0.f); } // Center position in table coordinates
   virtual void SetEditCenter(const Vertex2D& pos) { }

   // Returns the Z coordinate at which a point of this part's drag point curve should be displayed
   // (drag point curves are 2D in the table XY plane, the display height is part specific)
   virtual float GetDragPointZ(const DragPoint* point) const { return point->GetZ(); }

   // Drag point edit mode: the editor sets the context while this part's curve is being edited
   void SetPointEditContext(DragPointEditContext* ctx) { m_pointEditCtx = ctx; }

   // Adds a drag point on the curve segment nearest to pos (in table XY coordinates), returning it (nullptr on failure)
   DragPoint* AddPointOnCurve(const Vertex2D& pos);

   // Whether the curve points can be flagged as slingshot segments (exposed for the blueprint context menu)
   bool SupportsSlingshotSegments() const { return HasSlingshotSegments(); }

   virtual void UpdatePropertyPane(PropertyPane& props) = 0;

protected:
   // The active point edit context, set while this part's curve or center is being edited
   DragPointEditContext* GetPointEditContext() const { return m_pointEditCtx; }

   // Renders the 'Curve' section of the property pane (only shown while in drag point edit mode)
   void UpdateCurveSection(PropertyPane& props);

   // Inserts a new drag point on the curve segment nearest to pos (default implementation for closed 2D curves)
   virtual void InsertPointOnCurve(const Vertex2D& pos);
   // Whether points added to the curve are smooth by default
   virtual bool IsNewPointSmooth() const { return false; }
   // Whether the curve points can be flagged as slingshot segments (surfaces only)
   virtual bool HasSlingshotSegments() const { return false; }
   // Whether the curve points support the auto texture coordinate flag
   virtual bool HasPointAutoTexture() const { return false; }
   // Whether the curve points have an editable texture coordinate
   virtual bool HasPointTextureCoord() const { return false; }
   // Renders the read only Z coordinate field of a single selected drag point in the curve section
   virtual void UpdatePointZField(PropertyPane& props, DragPoint* point);

   // Gizmo transform support for parts defined by a drag point curve: the pivot is the centroid of the
   // curve points, which stays fixed when the points are rotated or scaled around it (the bounding box
   // center would drift for asymmetric shapes). The in plane rotation & scale are baked into the curve
   // points. The gizmo transform is absolute, so the rotation & scale applied to the points are tracked
   // in m_curveRot/m_curveScale and reported in the transform, keeping the applied deltas consistent
   // across the frames of a drag (the points have no persistent transform of their own).
   TransformMask GetCurveTransform(Matrix3D& transform, float z) const;
   void SetCurveTransform(const vec3& pos, const vec3& scale, const vec3& rot);
   void SetCurveScale(const vec3& scale);
   Vertex2D GetCurvePivot() const;
   Vertex2D m_curveScale { 1.f, 1.f };
   float m_curveRot = 0.f;

private:
   void SetSelectedPointsSmooth(bool smooth);
   void FlipSelectedPoints(bool flipX);
   void AlignSelectedPoints(bool onX, bool toMax);
   void ToggleSelectedPointsSlingshot();

   DragPointEditContext* m_pointEditCtx = nullptr;
   IEditable* const m_editable;
   string m_outlinerPath;
};


// Base implementation for UI part attached to a scene part.
// 
// The UI Part needs to control the part's visibility in the rendered view, so it shadows the part's visibility
// fields in its m_d member (there may be more than one, for example for top & side of walls), eventually syncing
// it from a live table state.
template <class T> class EditableUIPart : public EditorUIPart
{
public:
   using Data = std::remove_cv_t<std::remove_reference_t<decltype(std::declval<T&>().m_d)>>;

   EditableUIPart(T* part, std::initializer_list<bool Data::*> visibilityFields = {})
      : EditorUIPart(part)
      , m_part(part)
   {
      for (bool Data::* field : visibilityFields)
         m_visibilityFields.emplace_back(field, part->m_d.*field);
   }

   std::function<void()> CaptureTransformState() override
   {
      return [restoreBase = EditorUIPart::CaptureTransformState(), part = m_part, data = m_part->m_d]()
      {
         restoreBase();
         part->m_d = data;
      };
   }

   void RestorePartVisibility() override
   {
      for (auto& visibilityField : m_visibilityFields)
         m_part->m_d.*visibilityField.field = visibilityField.visible;
   }

   bool IsAuthoredVisible() const override { return m_visibilityFields.empty() || m_visibilityFields[0].visible; }

   void SyncPartVisibility() override
   {
      for (auto& visibilityField : m_visibilityFields)
         visibilityField.visible = m_part->m_d.*visibilityField.field;
   }

   void BeginDirectEdit() override
   {
      // UI-hidden and editor-forced parts need no special case: Render recomputes the display value every frame
      if (m_directEditDepth++ > 0)
         return;
      m_directEditModified = false;
      for (auto& visibilityField : m_visibilityFields)
      {
         visibilityField.displayed = m_part->m_d.*visibilityField.field;
         m_part->m_d.*visibilityField.field = visibilityField.visible;
      }
   }

   void EndDirectEdit(bool modified) override
   {
      assert(m_directEditDepth > 0);
      m_directEditModified |= modified;
      if (--m_directEditDepth > 0)
         return;
      for (auto& visibilityField : m_visibilityFields)
      {
         if (m_directEditModified)
            visibilityField.visible = m_part->m_d.*visibilityField.field;
         m_part->m_d.*visibilityField.field = visibilityField.displayed;
      }
   }

   void Render(const EditorRenderContext& ctx) override
   {
      const bool isUIVisible = m_part->IsUIVisible(true);
      const bool forced = ForcedVisibleInEditor();

      // If running against a playing live table, we need to update visibility from it as the script may have changed it.
      // A UI-hidden part carries display-state in m_d, not live data: syncing it would corrupt the authored value.
      // Same for an editor-forced part: its authored value is owned by the editor, not the live table
      if (ctx.NeedsLiveTableSync() && isUIVisible && !forced)
         for (size_t i = 0; i < m_visibilityFields.size(); i++)
            m_visibilityFields[i].visible = m_part->m_d.*(m_visibilityFields[i].field);

      // Render the overlay wireframe for selection or if the part would be invisible and the user turned on forced overlay for invisible parts (not rendered by the main renderer)
      if (isUIVisible && (ctx.IsSelected() || (ctx.IsShowInvisible() && IsShadowHidden() && !forced)))
      {
         for (auto& visibilityField : m_visibilityFields)
            m_part->m_d.*visibilityField.field = true;
         RenderOverlay(ctx);
      }

      // Enable the main renderer rendering: a render preview shows the parts with the visibility the
      // game will have at play startup (the authored value, the layer visibility masks being applied
      // by the view's record), the other views with the editor's UI visibility
      const bool extraHidden = IsExtraHidden();
      const bool viewVisible = isUIVisible || ctx.GetViewMode() == ViewMode::PreviewCam;
      for (size_t i = 0; i < m_visibilityFields.size(); i++)
         m_part->m_d.*(m_visibilityFields[i].field) = viewVisible && m_visibilityFields[i].visible && !extraHidden;

      // An editor-forced part stays authored-hidden, so the scene record skips it in every view (the
      // preview camera included): record it into this pane's view instead, transiently forcing the
      // fields so the forced value cannot leak to another view, a save or play
      if (forced && isUIVisible && !extraHidden)
      {
         for (auto& visibilityField : m_visibilityFields)
            m_part->m_d.*visibilityField.field = true;
         ctx.DrawScenePart(m_part);
         for (auto& visibilityField : m_visibilityFields)
            m_part->m_d.*visibilityField.field = visibilityField.visible;
      }
   }

protected:
   T* const m_part;

   // Renders the 'Center' section of the property pane (only shown while the part's center point is
   // being edited); the field edits go through the pane's live/startup instance resolution like the
   // other properties.
   void UpdateCenterSection(PropertyPane& props, Vertex2D Data::* field)
   {
      if (GetPointEditContext() == nullptr || !GetPointEditContext()->IsCenterEditMode())
         return;
      if (!props.BeginSection("Center"s))
         return;
      props.InputFloat2<T>(
         m_part, "Center"s, //
         [field](const T* part) { return part->m_d.*field; }, //
         [field](T* part, const Vertex2D& v) { part->m_d.*field = v; }, PropertyPane::Unit::VPLength, 1);
      props.EndSection();
   }

   virtual void RenderOverlay(const EditorRenderContext& ctx) = 0;

   // Additional non-shadowed condition hiding the part (e.g. Trigger shape 'None')
   virtual bool IsExtraHidden() const { return false; }

   // The part is authored-hidden but recorded into editor views anyway (reference images):
   // the context's DrawScenePart decides which views actually draw it (editor views, not the preview camera)
   virtual bool ForcedVisibleInEditor() const { return false; }

   // Editor-side value of a render-visibility field: the editor value for this part, or the model value for the other (startup/live) instance or for unshadowed fields.
   // The single-field overloads are only valid for parts that registered at least one visibility field (Kicker and LightSeq have none).
   bool GetVisibility(const T* part) const
   {
      assert(!m_visibilityFields.empty());
      return !m_visibilityFields.empty() && GetVisibility(part, m_visibilityFields[0].field);
   }
   bool GetVisibility(const T* part, bool Data::* field) const
   {
      const size_t i = FieldIndex(field);
      return (part == m_part && i != m_visibilityFields.size()) ? m_visibilityFields[i].visible : part->m_d.*field;
   }
   void SetVisibility(T* part, const bool v)
   {
      assert(!m_visibilityFields.empty());
      if (!m_visibilityFields.empty())
         SetVisibility(part, v, m_visibilityFields[0].field);
   }
   void SetVisibility(T* part, const bool v, bool Data::* field)
   {
      const size_t i = FieldIndex(field);
      if (part == m_part && i != m_visibilityFields.size())
         m_visibilityFields[i].visible = v;
      else
         part->m_d.*field = v;
   }

private:
   size_t FieldIndex(bool Data::* field) const
   {
      for (size_t i = 0; i < m_visibilityFields.size(); i++)
         if (m_visibilityFields[i].field == field)
            return i;
      return m_visibilityFields.size();
   }

   bool IsShadowHidden() const
   {
      return IsExtraHidden() || std::ranges::all_of(m_visibilityFields, [](const auto& v) { return !v.visible; });
   }

   struct VisibilityField
   {
      bool Data::* field;     // the m_d.xxxx field in the scene part
      bool visible;           // the authored value (m_d holds the editor display override)
      bool displayed = false; // the display override, saved by BeginDirectEdit
   };
   vector<VisibilityField> m_visibilityFields;
   int m_directEditDepth = 0; // Nested Begin/EndDirectEdit (an undo snapshot inside a multi-edit): only the outermost pair acts
   bool m_directEditModified = false; // Any pair of the nesting modified the part
};


// Fallback UI part for editables without a dedicated implementation
class BaseUIPart final : public EditorUIPart
{
public:
   BaseUIPart(IEditable* editable)
      : EditorUIPart(editable)
   {
   }

   TransformMask GetTransform(Matrix3D& transform) override { return TM_None; }
   void SetTransform(const vec3& pos, const vec3& scale, const vec3& rot) override { }

   void Render(const EditorRenderContext& ctx) override { }

   void UpdatePropertyPane(PropertyPane& props) override { }
};
}
