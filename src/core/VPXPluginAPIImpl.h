// license:GPLv3+

#pragma once

#include "plugins/VPXPlugin.h"
#include "plugins/ScriptablePlugin.h"
#include "plugins/LoggingPlugin.h"
#include "plugins/MsgPluginManager.h"

#include "core/DynamicScript.h"
#include "core/VPXPluginPagedUI.h"
#include "renderer/Texture.h"

#include "unordered_dense.h"

class BaseTexture;
class Settings;

// VPX serves as a plugin host, using the generic messaging plugin API
// 
// It provides the following features:
// - Plugin host: discover & manage plugin lifecycle, offer core messaging API implementation
// - Shared logging: allow plugins to perform logging usiong a shared log
// - Scripting host: support plugins contributing scriptable objects
// - Expose part of VPX API to plugins
// - Share running table content like a normal controller with plugins
//
class VPXPluginAPIImpl
{
public:
   VPXPluginAPIImpl(MsgPI::MsgPluginManager& pluginManager, Settings* settings = nullptr);
   ~VPXPluginAPIImpl();

   const VPXPluginAPI& getAPI() const { return m_api; }
   uint32_t GetVPXEndPointId() const { return m_vpxPlugin->m_endpointId; }
   void BroadcastVPXMsg(const unsigned int msgId, void* data) const;

   unsigned int GetMsgID(const char* name_space, const char* name);
   void ReleaseMsgID(const unsigned int msgId);

   string ApplyScriptCOMObjectOverrides(const string& script) const;
   IDispatch* CreateCOMPluginObject(const string& classId);

   std::shared_ptr<BaseTexture> GetTexture(VPXTexture texture) const;

   bool IsScriptContributor(const unsigned int endpointId) const;

   // Plugin contributed settings and UI sheets (MsgPlugin settings + PagedUI APIs, see
   // plugins/PagedUIPlugin.h) are implemented by a dedicated component
   VPXPluginPagedUI& PluginUI() { return *m_pluginUI; }

   void OnGameStart();
   void OnDMDUpdated(Flasher* flasher, std::shared_ptr<BaseTexture> frame);
   void OnGameEnd();

private:
   MsgPI::MsgPluginManager& m_pluginManager;
   const MsgPluginAPI& m_msgApi;

   // Single active instance: plugin-facing entry points are C function pointers without context,
   // so they route through this pointer (set/cleared by the ctor/dtor; Player and the design-time
   // editor dialog never coexist).
   static VPXPluginAPIImpl* s_instance;

   // VPX API
   std::shared_ptr<MsgPI::MsgPlugin> m_vpxPlugin;
   static void OnGetVPXPluginAPI(const unsigned int msgId, void* userData, void* msgData);
   VPXPluginAPI m_api;
   const std::thread::id m_apiThread;
   const unsigned int m_getVPXAPIMsgId;
   const unsigned int m_onGameStartMsgId;
   const unsigned int m_onGameEndMsgId;

   static void MSGPIAPI GetVpxInfo(VPXInfo* info);
   static void MSGPIAPI GetTableInfo(VPXTableInfo* info);

   static unsigned int MSGPIAPI PushNotification(const char* msg, const int lengthMs);
   static unsigned int MSGPIAPI UpdateNotification(const unsigned int handle, const char* msg, const int lengthMs);

   static void MSGPIAPI DisableStaticPrerendering(const BOOL disable);
   static void MSGPIAPI GetActiveViewSetup(VPXViewSetupDef* view);
   static void MSGPIAPI SetActiveViewSetup(VPXViewSetupDef* view);

   static void MSGPIAPI GetInputState(VPXInputState* state);
   static void MSGPIAPI SetInputState(VPXInputState* state);
   ankerl::unordered_dense::map<VPXAction, std::pair<unsigned int, int>> m_actionMap;

   static double MSGPIAPI GetGameTime();

   static VPXTexture MSGPIAPI CreateTexture(uint8_t* rawData, int size);
   static void MSGPIAPI UpdateTexture(VPXTexture* texture, int width, int height, VPXTextureFormat format, const void* image);
   static VPXTextureInfo* MSGPIAPI GetTextureInfo(VPXTexture texture);
   static void MSGPIAPI DeleteTexture(VPXTexture texture);

   static void MSGPIAPI RunScript(const char* script);

   // Media decoding API
   static void MSGPIAPI OnGetMediaAPI(const unsigned int msgId, void* userData, void* msgData);
   static Media MSGPIAPI MediaOpen(const char* path, unsigned int flags);
   static void MSGPIAPI MediaGetInfo(Media media, MediaInfo* info);
   static int MSGPIAPI MediaRead(Media media, MediaOutput* output);
   static int MSGPIAPI MediaSeek(Media media, double position);
   static void MSGPIAPI MediaSetVideoFrameSize(Media media, unsigned int width, unsigned int height);
   static void MSGPIAPI MediaReleaseFrame(Media media, MediaFrame frame);
   static void MSGPIAPI MediaUpdateTextureFromFrame(Media media, MediaFrame frame, VPXTexture* texture);
   static int MSGPIAPI MediaGetFramePixels(Media media, MediaFrame frame, const uint8_t** data, unsigned int* width, unsigned int* height);
   static void MSGPIAPI MediaClose(Media media);
   MediaAPI m_mediaApi;
   const unsigned int m_getMediaAPIMsgId;

   // Plugin settings & UI sheets implementation (MsgPlugin settings + PagedUI APIs)
   std::unique_ptr<VPXPluginPagedUI> m_pluginUI;

   // Plugin logging API
   static void MSGPIAPI OnGetLoggingPluginAPI(const unsigned int msgId, void* userData, void* msgData);
   static void MSGPIAPI PluginLog(const char* source, const char* func, int line, unsigned int level, const char* message);

   LoggingPluginAPI m_loggingApi;
   const unsigned int m_getLoggingAPIMsgId;

   // Scriptable plugin API
   static void MSGPIAPI OnGetScriptablePluginAPI(const unsigned int msgId, void* userData, void* msgData);
   static void MSGPIAPI RegisterScriptClass(ScriptClassDef* classDef);
   static void MSGPIAPI RegisterScriptTypeAlias(const char* name, const char* aliasedType);
   static void MSGPIAPI RegisterScriptArray(ScriptArrayDef* arrayDef);
   static void MSGPIAPI SubmitTypeLibrary(const unsigned int endpointId);
   static void MSGPIAPI OnScriptError(unsigned int type, const char* message);
   static void MSGPIAPI SetCOMObjectOverride(const char* className, const ScriptClassDef* classDef);
   static ScriptClassDef* MSGPIAPI GetClassDef(const char* typeName);
   static void MSGPIAPI UnregisterScriptClass(ScriptClassDef* classDef);
   static void MSGPIAPI UnregisterScriptTypeAlias(const char* name);
   static void MSGPIAPI UnregisterScriptArray(ScriptArrayDef* arrayDef);
   vector<unsigned int> m_scriptContributors;

   ankerl::unordered_dense::map<string, const ScriptClassDef*> m_scriptCOMObjectOverrides;
   DynamicTypeLibrary m_dynamicTypeLibrary;
   ScriptablePluginAPI m_scriptableApi;
   const unsigned int m_getScriptingAPIMsgId;

   // Contribute VPX script controlled DMD through controller plugin API
   struct DmdSource
   {
      Flasher* flasher;
      unsigned int width;
      unsigned int height;
      BaseTexture::Format format;
   };
   vector<DmdSource> m_dmdSources;
   std::unique_ptr<PinballPlugin::Controller::CtrlItemProvider<DisplaySrcId>> m_displaySources;
   static DisplayFrame ControllerOnGetRenderDMD(void* callContext);

   // Answers controllers asking which render frame formats are shown (CTLPI_DISPLAY_GET_FORMATS_MSG)
   static void MSGPIAPI OnGetDisplayFormats(const unsigned int msgId, void* userData, void* msgData);
   unsigned int m_getDisplayFormatsMsgId = 0;

   // Contribute VPX table light states through controller plugin API
   vector<StateDef> m_lightStateDefs;
   std::unique_ptr<PinballPlugin::Controller::CtrlItemProvider<StateSrcId>> m_stateSources;
   static void MSGPIAPI GetLightState(void* callContext, void* pResult);
   static void MSGPIAPI SetLightState(void* callContext, const void* pValue);
};
