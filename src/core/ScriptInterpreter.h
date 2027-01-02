#pragma once

#include <atomic>
#include <functional>
#include <thread>

#include <activscp.h>
#include <activdbg.h>
#include <atlcom.h>

#include "core/Scriptable.h"
class PinTable;

enum SecurityLevelEnum
{
   eSecurityNone = 0,
   eSecurityWarnOnUnsafeType = 1,
   eSecurityWarnOnType = 2,
   eSecurityWarnOnAll = 3,
   eSecurityNoControls = 4
};

class ScriptInterpreter : public CComObjectRoot,
                          public IActiveScriptSite,
                          public IActiveScriptSiteDebug,
                          public IActiveScriptSiteWindow,
                          public IInternetHostSecurityManager,
                          public IServiceProvider
{
public:
   ScriptInterpreter();
   virtual ~ScriptInterpreter();

   void Start(PinTable *table);
   void Stop(PinTable *table);

   // Script hang watchdog: while armed, a background thread interrupts the script when a script call
   // does not return within the hang timeout (tracked through OnEnterScript/OnLeaveScript). The gate
   // predicate tells whether a stalled script may be interrupted (e.g. only while actually playing).
   void StartHangWatch(const std::function<bool()> &mayInterrupt, const uint64_t timeoutUs = 1000 * 1000);
   void StopHangWatch();
   void EnterScriptModal() { m_scriptModalCount++; } // Script entered a modal state (e.g. modal dialog), suppressing hang detection
   void ExitScriptModal();
   void AddItem(IScriptable *scriptable, const bool global)
   {
#ifdef VPX_MANUAL_SCRIPT_DISPATCH
      scriptable->m_scriptInterpreter = this;
#endif
      AddItem(MakeWString(scriptable->get_Name()), scriptable->GetIDispatch(), global);
   }
   void AddItem(const wstring& name, IDispatch *dispatch, const bool global);
   void RemoveItem(IScriptable *const piscript);
   void RemoveItem(const wstring& name);
   void Evaluate(const string &script, bool isDebugStatement);
   void Parse(const string &script); // Compiles without running anything (syntax check): errors go to the error handler
   bool HasError() const { return m_hasError || (m_pScript == nullptr); }
   void GetScriptDispatch(IDispatch **ppdisp) const;

   enum class ErrorType
   {
      Compile,
      Runtime,
      DebugConsole
   };
   void SetScriptErrorHandler(const std::function<void(ErrorType, int, int, const string &, const vector<string> &)> &errorHandler) { m_errorHandler = errorHandler; }
   // HeadlessSim: no modal script dialogs/window parent; errors are still reported through the error handler
   void SetHeadlessMode(const bool headless) { m_headless = headless; }
   bool WasHangInterrupted() const { return m_hangInterrupted.load(); }
   bool ConsumeHangTimeout() { return m_hangTimeoutPending.exchange(false); }

   // IActiveScriptSite interface
   STDMETHOD(GetLCID)(LCID *plcid) override;
   STDMETHOD(GetItemInfo)(LPCOLESTR pstrName, DWORD dwReturnMask, IUnknown **ppiunkItem, ITypeInfo **ppti) override;
   STDMETHOD(GetDocVersionString)(BSTR *pbstrVersion) override;
   STDMETHOD(OnScriptTerminate)(const VARIANT *pvr, const EXCEPINFO *pei) override;
   STDMETHOD(OnStateChange)(SCRIPTSTATE ssScriptState) override;
   STDMETHOD(OnScriptError)(IActiveScriptError *pscripterror) override;
   STDMETHOD(OnEnterScript)() override;
   STDMETHOD(OnLeaveScript)() override;

   // IActiveScriptSiteWindow interface
   STDMETHOD(GetWindow)(HWND *phwnd) override;
   STDMETHOD(EnableModeless)(BOOL) override;

   // IActiveScriptSiteDebug interface
   STDMETHOD(GetDocumentContextFromPosition)(DWORD_PTR dwSourceContext, ULONG uCharacterOffset, ULONG uNumChars, IDebugDocumentContext **ppsc) override;
   STDMETHOD(GetApplication)(IDebugApplication **ppda) override;
   STDMETHOD(GetRootApplicationNode)(IDebugApplicationNode **ppdanRoot) override;
   STDMETHOD(OnScriptErrorDebug)(IActiveScriptErrorDebug *pscripterror, BOOL *pfEnterDebugger, BOOL *pfCallOnScriptErrorWhenContinuing) override;

   // Internet Security interface
   STDMETHOD(GetSecurityId)(BYTE *pbSecurityId, DWORD *pcbSecurityId, DWORD_PTR dwReserved) override;
   STDMETHOD(ProcessUrlAction)(DWORD dwAction, BYTE __RPC_FAR *pPolicy, DWORD cbPolicy, BYTE __RPC_FAR *pContext, DWORD cbContext, DWORD dwFlags, DWORD dwReserved) override;
   STDMETHOD(QueryCustomPolicy)(REFGUID guidKey, BYTE __RPC_FAR *__RPC_FAR *ppPolicy, DWORD __RPC_FAR *pcbPolicy, BYTE __RPC_FAR *pContext, DWORD cbContext, DWORD dwReserved) override;

   // IServiceProvider interface
   STDMETHOD(QueryService)(REFGUID guidService, REFIID riid, void **ppv) override;

   // Use CComObject to implement AddRef/Release/QueryInterface
   BEGIN_COM_MAP(ScriptInterpreter)
   //COM_INTERFACE_ENTRY(IDispatch)
   COM_INTERFACE_ENTRY(IActiveScriptSite)
   COM_INTERFACE_ENTRY(IActiveScriptSiteDebug)
   COM_INTERFACE_ENTRY(IActiveScriptSiteWindow)
   COM_INTERFACE_ENTRY(IInternetHostSecurityManager)
   COM_INTERFACE_ENTRY(IServiceProvider)
   END_COM_MAP()

private:
   void HangWatchLoop();
   uint64_t m_hangWatchTimeoutUsec = 1000 * 1000;
   std::function<bool()> m_hangWatchGate; // Assigned before the watchdog thread starts, cleared after it joins
   std::thread m_hangWatchThread;
   std::atomic<bool> m_hangWatchStop { false };
   std::atomic<bool> m_hangInterrupted { false }; // The watchdog interrupted the script: the engine is to be resumed before the next script call
   std::atomic<bool> m_hangTimeoutPending { false }; // A watchdog timeout was issued and not yet consumed by the headless runner
   std::atomic<int> m_scriptCallDepth { 0 };
   std::atomic<uint64_t> m_scriptEnterUsec { 0 };
   std::atomic<int> m_scriptModalCount { 0 };

   bool IsControlAlreadyOkayed(const CONFIRMSAFETY *pcs) const;
   void AddControlToOkayedList(const CONFIRMSAFETY *pcs) const;
   static bool IsControlMarkedSafe(const CONFIRMSAFETY *pcs);
   bool IsUserManuallyOkaysControl(const CONFIRMSAFETY *pcs) const;

   struct ScriptItem final
   {
      wstring m_wName;
      IUnknown *m_punk = nullptr;
      IDispatch *m_pdisp = nullptr;
      bool m_global = false;
   };
   ankerl::unordered_dense::map<std::wstring, std::unique_ptr<ScriptItem>> m_scriptItemMap;

   bool m_hasError = false;
   void HandleScriptError(IActiveScriptError *pScriptError, IActiveScriptErrorDebug *pScriptDebugError);
   std::function<void(ErrorType, int, int, const string &, const vector<string> &)> m_errorHandler;
   bool m_headless = false;

   IActiveScript *m_pScript = nullptr;
   IActiveScriptParse *m_pScriptParse = nullptr;
   IActiveScriptDebug *m_pScriptDebug = nullptr;

   /**
    * Will be nullptr on systems that don't support debugging.
    *
    * For example, wine 6.9 says ...
    * > no class object {78a51822-51f4-11d0-8f20-00805f2cd064} could be created for context 0x17
    * ... if I try to create CLSID_ProcessDebugManager
    */
#ifdef VPX_HAS_SCRIPT_DEBUGGER
   IProcessDebugManager *m_pProcessDebugManager = nullptr;
#endif

   const DWORD m_compileContextCookie = 1000;
   const DWORD m_debugContextCookie = 1001;

   class DebuggerModule :
      public CComObjectRootEx<CComSingleThreadModel>,
      public IDispatchImpl<IVPDebug, &IID_IVPDebug, &LIBID_VPinballLib>,
      public IScriptable
   {
#ifdef VPX_MANUAL_SCRIPT_DISPATCH
   public:
      STDMETHOD(GetIDsOfNames)(REFIID /*riid*/, LPOLESTR *rgszNames, UINT cNames, LCID lcid, DISPID *rgDispId);
      STDMETHOD(Invoke)(DISPID dispIdMember, REFIID /*riid*/, LCID lcid, WORD wFlags, DISPPARAMS *pDispParams, VARIANT *pVarResult, EXCEPINFO *pExcepInfo, UINT *puArgErr);
      STDMETHOD(GetDocumentation)(MEMBERID index, BSTR *pBstrName, BSTR *pBstrDocString, DWORD *pdwHelpContext, BSTR *pBstrHelpFile);
#endif
      BEGIN_COM_MAP(DebuggerModule)
      COM_INTERFACE_ENTRY(IVPDebug)
      COM_INTERFACE_ENTRY(IDispatch)
      END_COM_MAP()

      STDMETHOD(Print)(VARIANT *pvar) override;

   public:
      DebuggerModule() { m_name = "Debug"; }
      IDispatch *GetIDispatch() final { return (IDispatch *)this; }
      const IDispatch *GetIDispatch() const final { return (const IDispatch *)this; }

      STDMETHOD(get_Name)(BSTR *pVal) override
      {
         *pVal = MakeWideBSTR(m_name);
         return S_OK;
      }
   };
   CComObject<DebuggerModule> *m_pdm; // Object to expose to script for global Debug.xxx functions
};
