// license:GPLv3+

#pragma once

#include <unordered_map>

#include "utils/fileio.h"

class RenderTarget;
class RenderPass;
class RenderDevice;
class RenderDeviceState;
class RenderView;

// A render probe is a render of the scene to an offscreen render target which is later used for shading scene parts, for example for reflections
class RenderProbe final
{
public:
   enum ProbeType
   {
      PLANE_REFLECTION,
      SCREEN_SPACE_TRANSPARENCY,
   };

   enum ReflectionMode
   {
      REFL_NONE, // No reflections
      REFL_BALLS, // Only ball reflections
      REFL_STATIC, // Only static (prerendered) reflections
      REFL_STATIC_N_BALLS, // Static reflections and balls, without depth sync (static or dynamic reflection may be rendered while they should be occluded)
      REFL_STATIC_N_DYNAMIC, // Static and dynamic reflections, without depth sync (static or dynamic reflection may be rendered while they should be occluded)
      REFL_DYNAMIC // All reflections are dynamic allowing for correct occlusion between them at the cost of performance (static are still prerendered)
   };

   RenderProbe() { }
   ~RenderProbe();

   const string& GetName() const { return m_name; }
   void SetName(const string& name);
   ProbeType GetType() const { return m_type; }
   void SetType(const ProbeType type) { m_type = type; }
   int GetRoughness() const { return m_roughness; }
   void SetRoughness(const int roughness) { m_roughness = roughness; }

   // Reflection plane properties
   void GetReflectionPlane(vec4& plane) const;
   void SetReflectionPlane(const vec4& plane);
   vec3 GetReflectionPlaneNormal() const;
   float GetReflectionPlaneDistance() const;
   void SetReflectionPlaneNormal(const vec3& normal);
   void SetReflectionPlaneDistance(float distance);
   ReflectionMode GetReflectionMode() const { return m_reflection_mode; }
   void SetReflectionMode(ReflectionMode mode);
   bool GetReflectionNoLightmaps() const { return m_disableLightReflection; }
   void SetReflectionNoLightmaps(const bool disableLightmaps) { m_disableLightReflection = disableLightmaps; }
   void ExtendAreaOfInterest(const float xMin, const float xMax, const float yMin, const float yMax);
   void ApplyAreaOfInterest();

   // Load/Save
   void Save(IObjectWriter& writer, bool saveForUndo);
   void Load(IObjectReader& reader);
   void CopySerializedStateFrom(const RenderProbe& probe)
   {
      m_type = probe.m_type;
      m_name = probe.m_name;
      m_roughness = probe.m_roughness;
      m_reflection_plane = probe.m_reflection_plane;
      m_reflection_mode = probe.m_reflection_mode;
      m_disableLightReflection = probe.m_disableLightReflection;
   }

   // Rendering
   bool IsRenderSetup() const { return m_renderer != nullptr; }
   void RenderSetup(class Renderer* renderer);
   void MarkDirty(RenderView* view); // Mark this probe as dirty for the given view, should be called when starting a new frame
   void MarkDirty(); // Mark this probe as dirty for all views
   bool IsRendering() const { return m_rendering; }
   bool IsStaticAccumulationPending() const; // True while this probe still has samples to accumulate for its static parts prerender (for the active view)
   void MarkDirtyStatics(RenderView* view); // Mark the view's prerendered static parts as dirty, they are lazily accumulated again over the next frames
   void ReleaseRenderTargets(RenderView* view); // Release the render targets sized after the given view's render (on resize), recreated on next use
   RenderTarget* Render(const unsigned int renderMask); // Lazily update render probe and returns it
   void RenderRelease();

   static const string PLAYFIELD_REFLECTION_RENDERPROBE_NAME;

private:
   int GetRoughnessDownscale(const int roughness) const;
   float GetBlurKernelSize(const int roughness) const;
   void ApplyRoughness(RenderTarget* probe, const int roughness);

   void RenderScreenSpaceTransparency();

   RenderTarget* RenderReflectionProbe(const unsigned int renderMask);

   // Base properties
   ProbeType m_type = PLANE_REFLECTION;
   string m_name;
   int m_roughness = 0;

   // Properties for reflection probe
   vec4 m_reflection_plane = vec4(0.f, 0.f, 1.f, 0.f); // Plane equation: xyz is the normal, w is the projected distance
   ReflectionMode m_reflection_mode = REFL_DYNAMIC;
   bool m_disableLightReflection = false; // Disable rendering of lightmaps in reflection render probes, needed to avoid having reflections of playfield lightmaps onto the playfield itself

   // Properties used for rendering (not saved)
   Renderer* m_renderer = nullptr;
   RenderDeviceState* m_rdState = nullptr;
   bool m_rendering = false;

   // Render state is kept per view: each RenderView holds its own probe renders since they
   // are view dependent (different camera, different render target sizes and formats)
   struct ViewState
   {
      bool dirty = true;
      bool isSplitRendering = false;
      RenderTarget* blurRT = nullptr;
      RenderTarget* dynamicRT = nullptr;
      RenderTarget* prerenderRT = nullptr; // Prerendered static parts, accumulated over successive frames
      int staticAccumCount = 0; // Number of samples accumulated so far in the static parts prerender
      RenderPass* copyPass = nullptr; // Pass that performs the screen space copy
      vector<RenderPass*> probePasses; // Passes recorded by this probe's renders since the last ApplyAreaOfInterest (which applies the area of interest to them only)
      vec4 reflection_clip_bounds = vec4(FLT_MAX, FLT_MAX, FLT_MAX, FLT_MAX);
   };
   std::unordered_map<const RenderView*, ViewState> m_viewState;
   ViewState& State(const RenderView* view);
   ViewState& State(); // State of the currently active view

   RenderTarget* GetRenderTarget(bool isStaticRT);
};
