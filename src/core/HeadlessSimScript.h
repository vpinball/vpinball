// license:GPLv3+

#pragma once

#include "core/HeadlessSimRuntime.h"
#include "core/Scriptable.h"

// COM/IScriptable bridge exposed to table scripts as the named global `VPXSim` while running a HeadlessSim
// session. It forwards script observations to the HeadlessSimRuntime owned by the runner:
//   VPXSim.SetState key, value
//   VPXSim.Emit name, value
//   VPXSim.Abort reason
// Usage (by a session/runner integration):
//   CComObject<HeadlessSimScriptBridge> *bridge = nullptr;
//   CComObject<HeadlessSimScriptBridge>::CreateInstance(&bridge);
//   bridge->SetRuntime(&runtime);
//   bridge->AddRef(); // CComObject::CreateInstance returns an object with a zero reference count
//   scriptInterpreter->AddItem(L"VPXSim", bridge->GetIDispatch(), false);
//   ...
//   scriptInterpreter->RemoveItem(L"VPXSim"); // ScriptInterpreter releases its reference
//   bridge->Release(); // Release the caller's reference
class HeadlessSimScriptBridge :
   public CComObjectRootEx<CComSingleThreadModel>,
   public IDispatch,
   public IScriptable
{
public:
   HeadlessSimScriptBridge(HeadlessSimRuntime *runtime = nullptr) : m_runtime(runtime) { m_name = "VPXSim"; }

   // The runtime must outlive the bridge while it is registered with a ScriptInterpreter.
   void SetRuntime(HeadlessSimRuntime *const runtime) noexcept { m_runtime = runtime; }
   HeadlessSimRuntime *GetRuntime() const noexcept { return m_runtime; }

   // IDispatch
   STDMETHOD(GetTypeInfoCount)(UINT *pctinfo) override;
   STDMETHOD(GetTypeInfo)(UINT itinfo, LCID lcid, ITypeInfo **pptinfo) override;
   STDMETHOD(GetIDsOfNames)(REFIID riid, LPOLESTR *rgszNames, UINT cNames, LCID lcid, DISPID *rgDispId) override;
   STDMETHOD(Invoke)(DISPID dispIdMember, REFIID riid, LCID lcid, WORD wFlags, DISPPARAMS *pDispParams, VARIANT *pVarResult, EXCEPINFO *pExcepInfo, UINT *puArgErr) override;

   // IScriptable
   IDispatch *GetIDispatch() final { return static_cast<IDispatch *>(this); }
   const IDispatch *GetIDispatch() const final { return static_cast<const IDispatch *>(this); }
   STDMETHOD(get_Name)(BSTR *pVal) override
   {
      if (pVal == nullptr)
         return E_POINTER;
      *pVal = MakeWideBSTR(m_name);
      return S_OK;
   }

   BEGIN_COM_MAP(HeadlessSimScriptBridge)
   COM_INTERFACE_ENTRY(IDispatch)
   END_COM_MAP()

private:
   HeadlessSimRuntime *m_runtime = nullptr;
};
