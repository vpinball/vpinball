// license:GPLv3+

#pragma once

#include "MsgPlugin.h"
#include "MediaPlugin.h"
#include "ControllerPlugin.h"

///////////////////////////////////////////////////////////////////////////////
// VPX plugins
//
// WARNING WARNING WARNING WARNING WARNING WARNING WARNING WARNING WARNING WARNING
// This interface is part of a work in progress and will evolve likely a lot
// before being considered stable. Do not use it, or if you do, use it knowing
// that you're plugin will be broken by the upcoming updates.
// WARNING WARNING WARNING WARNING WARNING WARNING WARNING WARNING WARNING WARNING
//
// Plugins are a simple way to extend VPX core features. VPinballX application
// will scan for plugins in its 'plugin' folder, searching for subfolders
// containing a 'plugin.cfg' file. When found, the file will be read to find
// the needed metadata to present to the user as well as path for the native
// builds of the plugins for each supported platform. Then, the plugin will be
// available for the end user to enable it from the application settings.
// Another option is to statically build plugins into the application.
//
// This API takes for granted that at any time, only one game can be played. 
// All calls related to a running game may only be called between the 'OnGameStart' 
// and 'OnGameEnd' events.


#define VPXPI_NAMESPACE "VPX" // Namespace used for all VPX message definition

// Core VPX messages
#define VPXPI_MSG_GET_API               "GetAPI:1"              // Get the main VPX plugin API

// Core VPX events
#define VPXPI_EVT_ON_GAME_START         "OnGameStart:1"         // Broadcasted during player creation, before script initialization
#define VPXPI_EVT_ON_GAME_END           "OnGameEnd:1"           // Broadcasted during player shutdown
#define VPXPI_EVT_ON_PREPARE_FRAME      "OnPrepareFrame:1"      // Broadcasted when player starts preparing a new frame
#define VPXPI_EVT_ON_UPDATE_PHYSICS     "OnUpdatePhysics:1"     // Broadcasted when player update physics (happens often, so must be used with care)
#define VPXPI_EVT_ON_ACTION_CHANGED     "OnActionChanged:1"     // Broadcasted when an action state change, event data is an VPXActionEvent whose isPressed field can be modified by plugins

// Ancillary window rendering
#define VPXPI_MSG_GET_AUX_RENDERER      "GetAuxRenderer:1"      // Broadcasted with a GetAncillaryRendererMsg to discover ancillary window renderer implemented in plugins
#define VPXPI_EVT_AUX_RENDERER_CHG      "AuxRendererChanged:1"  // Broadcasted when an ancillary renderer is added or removed

typedef void* VPXTexture;

typedef enum
{
   VPXTEXFMT_BW32F,
   VPXTEXFMT_sRGB8,
   VPXTEXFMT_sRGBA8,
   VPXTEXFMT_sRGB565,
   VPXTEXFMT_sBGRA8, // b,g,r,a bytes (a little endian 0xAARRGGBB)
} VPXTextureFormat;

typedef struct VPXTextureInfo
{
   unsigned int width;
   unsigned int height;
   VPXTextureFormat format;
   void* data;
} VPXTextureInfo;

typedef enum
{
   VPXWINDOW_Playfield,
   VPXWINDOW_Backglass,
   VPXWINDOW_ScoreView,
   VPXWINDOW_Topper,
} VPXWindowId;

typedef enum
{
   VPXDMDStyle_Legacy,
   VPXDMDStyle_Plasma,
   VPXDMDStyle_RedLED,
   VPXDMDStyle_GreenLED,
   VPXDMDStyle_YellowLED,
   VPXDMDStyle_GenPlasma,
   VPXDMDStyle_GenLED,
   VPXDMDStyle_Pixelated,
   VPXDMDStyle_Smoothed,
   VPXDMDStyle_CRT,
   VPXDMDStyle_Colorized,
} VPXDisplayRenderStyle;

typedef enum
{
   VPXSegStyle_Plasma,
   VPXSegStyle_BlueVFD,
   VPXSegStyle_GreenVFD,
   VPXSegStyle_RedLED,
   VPXSegStyle_GreenLED,
   VPXSegStyle_YellowLED,
   VPXSegStyle_GenPlasma,
   VPXSegStyle_GenLED,
} VPXSegDisplayRenderStyle;

typedef enum
{
   Generic,
   Gottlieb,
   Williams,
   Bally,
   Atari,
} VPXSegDisplayHint;

typedef struct VPXRenderContext2D
{
   VPXWindowId window;        // Target window
   float srcWidth;            // Source surface width, used in DrawImage call, default to target surface width
   float srcHeight;           // Source surface height, used in DrawImage call, default to target surface height
   int is2D;                  // If true, the rendering is done in 2D mode, otherwise in 3D mode
   float outWidth;            // Target surface width for 2D render, otherwise hint to be used for aspect ratio computation, LOD and layout
   float outHeight;           // Target surface height for 2D render, otherwise hint to be used for apsect ratio computation, LOD and layout
   void(MSGPIAPI* DrawImage)(VPXRenderContext2D* ctx, VPXTexture texture,
      const float tintR, const float tintG, const float tintB, const float alpha, // tint color and alpha (0..1)
      const float texX, const float texY, const float texW, const float texH,  // coordinates in texture surface (0..tex.width, 0..tex.height)
      const float pivotX, const float pivotY, const float rotation, // pivot point in texture surface & rotation in degrees
      const float srcX, const float srcY, const float srcW, const float srcH); // coordinates in source surface (0..srcWidth, 0..srcHeight)
   void(MSGPIAPI* DrawDisplay)(VPXRenderContext2D* ctx, VPXDisplayRenderStyle style,
      // First layer is an optional tinted glass
      VPXTexture glassTex, const float glassTintR, const float glassTintG, const float glassTintB, const float glassRoughness,
      const float glassAreaX, const float glassAreaY, const float glassAreaW, const float glassAreaH,
      const float glassAmbientR, const float glassAmbientG, const float glassAmbientB,
      // Second layer is the emitter
      VPXTexture dispTex, const float dispTintR, const float dispTintG, const float dispTintB, const float brightness, const float alpha, // Emitter texture, tint, brightness and alpha
      const float dispPadL, const float dispPadT, const float dispPadR, const float dispPadB, // Display padding from glass bounds
      //
      const float srcX, const float srcY, const float srcW, const float srcH); // coordinates in source surface (0..srcWidth, 0..srcHeight)
   void(MSGPIAPI* DrawSegDisplay)(VPXRenderContext2D* ctx, VPXSegDisplayRenderStyle style, VPXSegDisplayHint shapeHint,
      // First layer is an optional tinted glass
      VPXTexture glassTex, const float glassTintR, const float glassTintG, const float glassTintB, const float glassRoughness, const float glassAreaX, const float glassAreaY,
      const float glassAreaW, const float glassAreaH, const float glassAmbientR, const float glassAmbientG, const float glassAmbientB,
      // Second layer is the emitter
      SegElementType type, const float* state, const float dispTintR, const float dispTintG, const float dispTintB, const float brightness, const float alpha, // Emitter, tint, brightness and alpha
      const float dispPadL, const float dispPadT, const float dispPadR, const float dispPadB, // Display padding from glass bounds
      //
      const float srcX, const float srcY, const float srcW, const float srcH); // coordinates in source surface (0..srcWidth, 0..srcHeight)
   void* rendererData;  // Custom renderer data pointer to be used by the rendering functions
   int canKeepPrevious; // Nonzero: the output is a separate window still showing the renderer's last render, which may return 2 (see AncillaryRendererDef::Render)
} VPXRenderContext2D;

typedef struct AncillaryRendererDef
{
   const char* id;            // Unique id of the renderer (only alphanumeric characters, dots and underscore. Can be used for storing settings)
   const char* name;          // Human readable name of the renderer
   const char* description;   // Human readable description of the renderer
   void* context;             // Custom context to be passed when requesting rendering
   // Render the content of the window into the provided context, returning nonzero when content was rendered.
   // The frame is cleared before rendering, so a renderer having content must draw it on every frame. When no
   // renderer renders content anymore, one cleared frame is presented: a window without content is black, it
   // does not retain its last rendered frame.
   // If renderCtx->canKeepPrevious is nonzero, a renderer whose content did not change since its last render may return 2
   // without drawing: the window keeps showing its last frame (nothing is drawn nor presented).
   int(MSGPIAPI* Render)(VPXRenderContext2D* renderCtx, void* context);
} AncillaryRendererDef;

typedef struct GetAncillaryRendererMsg
{
   // Request
   VPXWindowId window; // Target window
   unsigned int maxEntryCount; // see below
   // Response
   unsigned int count; // Number of entries, also position to put next entry
   AncillaryRendererDef* entries; // Pointer to an array of maxEntryCount entries to be filled
} GetAncillaryRendererMsg;


// Helper defines

// Conversions to/from VP units (50 VPU = 1.0625 inches which is 1"1/16, the default size of a ball, 1 inch is 2.54cm)
// These value are very slightly off from original values which used a VPU to MM of 0.540425 instead of 0.53975 (result of the following formula)
// So it used to be 0.125% larger which is not noticeable but makes it difficult to have perfect matches when playing between apps
#ifndef MMTOVPU
#define MMTOVPU(x) ((x) * (float)(50. / (25.4 * 1.0625)))
#define CMTOVPU(x) ((x) * (float)(50. / (2.54 * 1.0625)))
#define VPUTOMM(x) ((x) * (float)(25.4 * 1.0625 / 50.))
#define VPUTOCM(x) ((x) * (float)(2.54 * 1.0625 / 50.))
#define INCHESTOVPU(x) ((x) * (float)(50. / 1.0625))
#define VPUTOINCHES(x) ((x) * (float)(1.0625 / 50.))
#endif

// VPXInfo and VPXTableInfo paths are native narrow, unlike the other API strings (UTF-8): with MSVC the process code page (legacy
// ANSI, or UTF-8 since Windows 10 1903) with '_' for characters it lacks, UTF-8 elsewhere. Convert them with PluginStrings::PathFromNative,
// which also accepts nullptr (VPXTableInfo::path outside of play). VPX owns them until the next call: copy them
typedef struct VPXInfo
{
   const char* path;              // [R_] Application folder (native narrow path)
   const char* prefPath;          // [R_] Preferences folder (native narrow path)
} VPXInfo;

typedef struct VPXTableInfo
{
   const char* path;              // [R_] Table file (native narrow path), or nullptr
   float tableWidth, tableHeight; // [R_]
} VPXTableInfo;

typedef struct VPXViewSetupDef
{
   // See ViewSetup class for member description
   int viewMode;                                       // [R_]
   float sceneScaleX, sceneScaleY, sceneScaleZ;        // [R_]
   float viewX, viewY, viewZ;                          // [RW]
   float lookAt;                                       // [R_]
   float viewportRotation;                             // [R_] As applied to the playfield output (a cabinet view at 0 follows the display orientation)
   float FOV;                                          // [R_]
   float layback;                                      // [R_]
   float viewHOfs, viewVOfs;                           // [R_]
   float windowTopZOfs, windowBottomZOfs;              // [R_]
   // Following fields are defined in user settings
   float screenWidth, screenHeight, screenInclination; // [R_]
   float realToVirtualScale;                           // [R_]
   float interpupillaryDistance;                       // [R_] TODO upgrade to RW to allow head tracking to measure and adjust accordingly
} VPXViewSetupDef;

typedef enum
{
   VPXACTION_LeftFlipper,
   VPXACTION_RightFlipper,
   VPXACTION_StagedLeftFlipper,
   VPXACTION_StagedRightFlipper,
   VPXACTION_LeftMagnaSave,
   VPXACTION_RightMagnaSave,
   VPXACTION_LaunchBall,
   VPXACTION_LeftNudge,
   VPXACTION_CenterNudge,
   VPXACTION_RightNudge,
   VPXACTION_Tilt,
   VPXACTION_AddCredit,
   VPXACTION_AddCredit2,
   VPXACTION_StartGame,
   VPXACTION_Lockbar,
   VPXACTION_Pause,
   VPXACTION_PerfOverlay,
   VPXACTION_OpenInGameUI,
   VPXACTION_ExitGame,
   VPXACTION_InGameUI,
   VPXACTION_VolumeDown,
   VPXACTION_VolumeUp,
   VPXACTION_VRRecenter,
   VPXACTION_VRUp,
   VPXACTION_VRDown,
} VPXAction;

typedef struct VPXActionEvent
{
   VPXAction action;
   int isPressed;
   int enableVPXProcessing;
} VPXActionEvent;

typedef struct VPXInputState
{
   uint64_t actionMask;
   uint64_t actionState;
   uint16_t stateMask; // Bit 0 for plunger position, bit 1 for plunger velocity, bit 2 for nudge (both acceleration & displacement)
   float plungerPosition;
   float plungerVelocity;
   float nudgeAccelerationX;
   float nudgeAccelerationY;
   float nudgeDisplacementX;
   float nudgeDisplacementY;
} VPXInputState;

typedef struct VPXPluginAPI
{
   int version; // Must be 1. Included to allow extending the API with new functions at a later point in time

   // --- General information API
   void (MSGPIAPI *GetVpxInfo)(VPXInfo* info);
   void (MSGPIAPI *GetTableInfo)(VPXTableInfo* info);

   // --- User Interface
   unsigned int (MSGPIAPI *PushNotification)(const char* msg, const int lengthMs);
   unsigned int(MSGPIAPI* UpdateNotification)(const unsigned int handle, const char* msg, const int lengthMs);

   // --- View management
   void (MSGPIAPI *DisableStaticPrerendering)(const int /* bool */ disable);
   void (MSGPIAPI *GetActiveViewSetup)(VPXViewSetupDef* view);
   void (MSGPIAPI *SetActiveViewSetup)(VPXViewSetupDef* view);

   // --- Input management
   // GetInputState: actionMask and stateMask are request masks selecting which fields are filled in (unsupported action bits are cleared)
   // SetInputState: actionMask and stateMask select which inputs are driven by the plugin. Action bits in actionMask are applied
   //                from actionState as direct states. Plunger (bits 0 & 1) and nudge (bit 2) overrides are enabled while the
   //                corresponding bit is set, and released back to local sensors when cleared. Plunger position/velocity are
   //                expressed relative to the full plunger range (0 = rest position, 1 = fully retracted), nudge acceleration
   //                in m/s^2 and nudge displacement in m.
   void(MSGPIAPI* GetInputState)(VPXInputState* state);
   void(MSGPIAPI* SetInputState)(VPXInputState* state);

   // --- Game state
   double(MSGPIAPI* GetGameTime)(); // Game time in seconds

   // --- Rendering
   
   // Create a texture from encoded data (Webp, Exr, ...).
   // Texture must be destroyed by the caller using DeleteTexture.
   // Thread safe
   VPXTexture(MSGPIAPI* CreateTexture)(uint8_t* rawData, int size);
   // Create or update a texture from 'flat' data in the specified format
   // - if texture object already exists, it is either updated or destroyed/recreated. texture pointer is 
   //   updated with the new/updated texture object, this object should be provided for later updates
   //   to allow reuse of texture objects.
   // Texture must be destroyed by the caller using DeleteTexture.
   // NOT Thread safe
   void(MSGPIAPI* UpdateTexture)(VPXTexture* texture, int width, int height, VPXTextureFormat format, const void* image);
   // Give access to texture informations.
   // NOT Thread safe
   VPXTextureInfo*(MSGPIAPI* GetTextureInfo)(VPXTexture texture);
   // Destroy a texture created through this API.
   // Thread safe
   void(MSGPIAPI* DeleteTexture)(VPXTexture texture);

   // --- Scripting
   void(MSGPIAPI* RunScript)(const char* script);

   // --- Media decoding (see the host independent MediaAPI in MediaPlugin.h)
   // Create or update a VPXTexture (sRGBA8) from a decoded media frame, for use
   // e.g. with VPXRenderContext2D::DrawImage. The texture must be destroyed by
   // the caller using DeleteTexture.
   // NOT Thread safe: must be called on the API thread, like UpdateTexture.
   void(MSGPIAPI* UpdateTextureFromFrame)(Media media, MediaFrame frame, VPXTexture* texture);

} VPXPluginAPI;
