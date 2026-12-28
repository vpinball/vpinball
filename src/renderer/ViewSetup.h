// license:GPLv3+

#pragma once

#include "math/ModelViewProj.h"

enum class ViewSetupID : int
{
   Desktop = 0,
   Cabinet = 1,
   FullSingleScreen = 2,
   Count
};

enum class ViewLayoutMode : int
{
   // All tables before 10.8 used a viewer position relative to a fitting of a set of bounding vertices (not all parts) with a standard perspective projection skewed by a layback angle
   Legacy = 0,
   // Position viewer relative to the bottom center of the table, use a standard camera perspective projection, replace layback by a frustum offset
   Camera,
   // Position viewer relative to the bottom center of the screen, use an oblique surface (re)projection (would need some postprocess to limit distortion)
   Window
};

class ViewSetup final
{
public:
   ViewSetup();

   void ApplyTableOverrideSettings(const Settings& settings, const ViewSetupID id);
   void SaveToSettings(Settings& settings, const ViewSetupID id, const bool asTableOverride) const;
   void SetWindowModeFromSettings(const PinTable* const table);
   void SetViewPosFromPlayerPosition(const PinTable* const table, const vec3& playerPos, const float screenInclination);
   vec3 GetPlayerPositionFromViewPos(const PinTable* const table, const float screenInclination);

   void SetWindowAutofit(const PinTable* const table, const vec3& playerPos, const float aspect, const float flipperPos, const bool allowNonUniformStretch,
      const std::function<void(string)>& glassNotification);

   float GetRealToVirtualScale(const PinTable* const table) const;
   float GetRotation(const StereoMode mode, const int viewportWidth, const int viewportHeight, const bool applyDisplayRotation) const;
   float GetRotation(const int viewportWidth, const int viewportHeight, const bool applyDisplayRotation) const;
   float GetRotation(const float viewportAspect, const bool applyDisplayRotation) const;
   static float NormalizeViewportRotation(float rotation);
   static float GetDisplayRotation(const Settings& appSettings, const ViewSetupID id, const float viewportAspect); // For the UI alone, without a table view

   static int2 GetUnsquashedViewport(const StereoMode mode, const int viewportWidth, const int viewportHeight);

   void ComputeMVP(const PinTable* const table, const float aspect, const bool stereo, const bool applyDisplayRotation, ModelViewProj& mvp) const;

   void DebugLog() const;

private:
   float GetWindowTopZOffset() const;
   float GetWindowBottomZOffset() const;
   static vec3 FitCameraToVertices(
      const vector<Vertex3Ds>& pvvertex3D, const float aspect, const float rotation, const float inclination, const float FOV, const float xlatez, const float layback);

public:
   ViewLayoutMode mMode = ViewLayoutMode::Legacy;

   // Overall scene scale
   float mSceneScaleX = 1.0f;
   float mSceneScaleY = 1.0f;
   float mSceneScaleZ = 1.0f;

   // View position:
   // - relative to table bounds for legacy mode
   // - relative to the bottom center of the table for camera and window mode
   float mViewX = 0.f;
   float mViewY = CMTOVPU(20.f);
   float mViewZ = CMTOVPU(70.f);

   // Look At (Camera & Legacy only):
   // - expressed ad a camera inclination for legacy mode, 
   // - expressed as a look at toward a percent of the table height, starting from bottom (0.25 is around top of slingshots) for camera mode,
   float mLookAt = 0.25f;

   // Viewport rotation in degrees, restricted to quarter turns
   float mViewportRotation = 0.f;

   // View properties
   float mFOV = 45.0f; // Camera & Legacy: Field of view, in degrees
   float mLayback = 0.0f; // Legacy: A skewing angle that deform the table to make it look 'good'
   float mViewHOfs = 0.0f; // Camera & Window: horizontal frustum offset
   float mViewVOfs = 0.0f; // Camera & Window: vertical frustum offset

   // Magic Window mode properties
   float mWindowTopZOfs = CMTOVPU(20.0f); // Upper window border Z coordinate, relative to table playfield Z
   float mWindowBottomZOfs = CMTOVPU(7.5f); // Lower window border Z coordinate, relative to table playfield Z
};
