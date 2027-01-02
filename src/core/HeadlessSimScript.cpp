// license:GPLv3+

#include "core/stdafx.h"
#include "HeadlessSimScript.h"

#include <charconv>
#include <system_error>

namespace
{

constexpr DISPID kDispidSetState = 1;
constexpr DISPID kDispidEmit = 2;
constexpr DISPID kDispidAbort = 3;

template <typename T>
bool NumberToString(const T value, string &out)
{
   char buffer[64];
   const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
   if (result.ec != std::errc {})
      return false;
   out.assign(buffer, result.ptr);
   return true;
}

// Convert a VARIANT script argument to the UTF-8 string stored by HeadlessSimRuntime. Strings are
// converted from UTF-16, numbers use a locale-independent representation, booleans become
// "true"/"false", Null becomes "null" and Empty becomes an empty string.
bool VariantToString(const VARIANT &value, string &out)
{
   VARIANT copy;
   VariantInit(&copy);
   if (FAILED(VariantCopyInd(&copy, &value)))
      return false;

   bool ok = true;
   switch (V_VT(&copy))
   {
   case VT_EMPTY:
      out.clear();
      break;
   case VT_NULL:
      out = "null";
      break;
   case VT_BSTR:
      out = MakeString(V_BSTR(&copy));
      break;
   case VT_BOOL:
      out = (V_BOOL(&copy) == VARIANT_FALSE) ? "false" : "true";
      break;
   case VT_I1:
      ok = NumberToString(static_cast<int>(V_I1(&copy)), out);
      break;
   case VT_I2:
      ok = NumberToString(static_cast<int>(V_I2(&copy)), out);
      break;
   case VT_I4:
      ok = NumberToString(static_cast<long long>(V_I4(&copy)), out);
      break;
   case VT_I8:
      ok = NumberToString(static_cast<long long>(V_I8(&copy)), out);
      break;
   case VT_INT:
      ok = NumberToString(static_cast<long long>(V_INT(&copy)), out);
      break;
   case VT_UI1:
      ok = NumberToString(static_cast<unsigned int>(V_UI1(&copy)), out);
      break;
   case VT_UI2:
      ok = NumberToString(static_cast<unsigned int>(V_UI2(&copy)), out);
      break;
   case VT_UI4:
      ok = NumberToString(static_cast<unsigned long long>(V_UI4(&copy)), out);
      break;
   case VT_UI8:
      ok = NumberToString(static_cast<unsigned long long>(V_UI8(&copy)), out);
      break;
   case VT_UINT:
      ok = NumberToString(static_cast<unsigned long long>(V_UINT(&copy)), out);
      break;
   case VT_R4:
      ok = NumberToString(V_R4(&copy), out);
      break;
   case VT_R8:
      ok = NumberToString(V_R8(&copy), out);
      break;
   default:
   {
      // Other COM scalar types (e.g. DATE, CY, DECIMAL) fall back to the platform conversion.
      VARIANT bstr;
      VariantInit(&bstr);
      if (SUCCEEDED(VariantChangeType(&bstr, &copy, 0, VT_BSTR)))
      {
         out = MakeString(V_BSTR(&bstr));
         VariantClear(&bstr);
      }
      else
      {
         VariantClear(&bstr);
         ok = false;
      }
      break;
   }
   }

   VariantClear(&copy);
   return ok;
}

} // namespace

STDMETHODIMP HeadlessSimScriptBridge::GetTypeInfoCount(UINT *pctinfo)
{
   if (pctinfo == nullptr)
      return E_POINTER;
   *pctinfo = 0;
   return S_OK;
}

STDMETHODIMP HeadlessSimScriptBridge::GetTypeInfo(UINT /*itinfo*/, LCID /*lcid*/, ITypeInfo **pptinfo)
{
   if (pptinfo != nullptr)
      *pptinfo = nullptr;
   return E_NOTIMPL;
}

STDMETHODIMP HeadlessSimScriptBridge::GetIDsOfNames(REFIID /*riid*/, LPOLESTR *rgszNames, UINT cNames, LCID /*lcid*/, DISPID *rgDispId)
{
   if (rgszNames == nullptr || rgDispId == nullptr)
      return E_POINTER;

   for (UINT i = 0; i < cNames; ++i)
   {
      const string name = (rgszNames[i] != nullptr) ? lowerCase(MakeString(rgszNames[i])) : string();
      if (name == "setstate")
         rgDispId[i] = kDispidSetState;
      else if (name == "emit")
         rgDispId[i] = kDispidEmit;
      else if (name == "abort")
         rgDispId[i] = kDispidAbort;
      else
      {
         rgDispId[i] = DISPID_UNKNOWN;
         return DISP_E_UNKNOWNNAME;
      }
   }
   return S_OK;
}

STDMETHODIMP HeadlessSimScriptBridge::Invoke(DISPID dispIdMember, REFIID /*riid*/, LCID /*lcid*/, WORD wFlags, DISPPARAMS *pDispParams, VARIANT *pVarResult,
   EXCEPINFO * /*pExcepInfo*/, UINT *puArgErr)
{
   if (puArgErr != nullptr)
      *puArgErr = 0;

   if (dispIdMember != kDispidSetState && dispIdMember != kDispidEmit && dispIdMember != kDispidAbort)
      return DISP_E_UNKNOWNNAME;

   if ((wFlags & (DISPATCH_METHOD | DISPATCH_PROPERTYGET)) == 0)
      return DISP_E_MEMBERNOTFOUND;

   const UINT argCount = (pDispParams != nullptr) ? pDispParams->cArgs : 0;
   const UINT namedCount = (pDispParams != nullptr) ? pDispParams->cNamedArgs : 0;
   if (namedCount != 0)
      return DISP_E_BADPARAMCOUNT;
   if (argCount > 0 && pDispParams->rgvarg == nullptr)
      return DISP_E_BADPARAMCOUNT;

   auto argFromLeft = [&](const UINT index) -> const VARIANT & { return pDispParams->rgvarg[argCount - 1 - index]; };
   auto readArg = [&](const UINT index, string &out) -> HRESULT
   {
      if (!VariantToString(argFromLeft(index), out))
      {
         if (puArgErr != nullptr)
            *puArgErr = argCount - 1 - index; // Index into DISPPARAMS::rgvarg
         return DISP_E_TYPEMISMATCH;
      }
      return S_OK;
   };

   HRESULT hr = S_OK;
   switch (dispIdMember)
   {
   case kDispidSetState:
   {
      if (argCount < 1 || argCount > 2)
         return DISP_E_BADPARAMCOUNT;
      string key;
      string value;
      if (FAILED(hr = readArg(0, key)))
         return hr;
      if (argCount == 2 && FAILED(hr = readArg(1, value)))
         return hr;
      if (m_runtime == nullptr)
         return E_UNEXPECTED;
      m_runtime->SetState(key, value);
      break;
   }

   case kDispidEmit:
   {
      if (argCount < 1 || argCount > 2)
         return DISP_E_BADPARAMCOUNT;
      string name;
      string value;
      if (FAILED(hr = readArg(0, name)))
         return hr;
      if (argCount == 2 && FAILED(hr = readArg(1, value)))
         return hr;
      if (m_runtime == nullptr)
         return E_UNEXPECTED;
      m_runtime->Emit(name, value);
      break;
   }

   case kDispidAbort:
   {
      if (argCount > 1)
         return DISP_E_BADPARAMCOUNT;
      string reason;
      if (argCount == 1 && FAILED(hr = readArg(0, reason)))
         return hr;
      if (m_runtime == nullptr)
         return E_UNEXPECTED;
      m_runtime->Abort(reason);
      break;
   }

   default:
      return DISP_E_UNKNOWNNAME;
   }

   if (pVarResult != nullptr)
      VariantInit(pVarResult);
   return S_OK;
}
