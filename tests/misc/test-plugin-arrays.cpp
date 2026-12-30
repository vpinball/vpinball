// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"
#include "doctest.h"

#include "core/DynamicScript.h"

#include <cstdlib>
#include <cstring>
#include <thread>

// Counts how many string elements have had their ScriptString::Release called, so the
// test can verify the host walks the array and releases each element (not just the block).
static int g_stringElemReleaseCount = 0;

// Helper to build a 2D string ScriptArray from a flat array of C strings.
// Layout: [Release][lengths[0]=rows][lengths[1]=cols][ScriptString values...]
// Each element is a ScriptString carrying its own Release hook (heap-allocated copy),
// matching the scalar string convention so the lifecycle is owned per element.
static ScriptArray* MakeStringArray2D(unsigned int rows, unsigned int cols, const char* const* strings)
{
   const size_t dataSize = rows * cols * sizeof(ScriptString);
   ScriptArray* array = static_cast<ScriptArray*>(malloc(sizeof(ScriptArray) + 2 * sizeof(unsigned int) + dataSize));
   array->Release = [](ScriptArray* me) { free(me); };
   array->lengths[0] = rows;
   array->lengths[1] = cols;
   ScriptString* pData = reinterpret_cast<ScriptString*>(&array->lengths[2]);
   for (unsigned int i = 0; i < rows * cols; i++)
   {
      const size_t n = strlen(strings[i]) + 1;
      char* s = new char[n];
      memcpy(s, strings[i], n);
      pData[i] = { [](ScriptString* str)
         {
            delete[] str->string;
            ++g_stringElemReleaseCount;
         },
         s };
   }
   return array;
}

// Helper to build a 2D bool ScriptArray from a flat array of chars.
// Layout: [Release][lengths[0]=rows][lengths[1]=cols][char values...]
static ScriptArray* MakeBoolArray2D(unsigned int rows, unsigned int cols, const char* values)
{
   const size_t dataSize = rows * cols * sizeof(char);
   ScriptArray* array = static_cast<ScriptArray*>(malloc(sizeof(ScriptArray) + 2 * sizeof(unsigned int) + dataSize));
   array->Release = [](ScriptArray* me) { free(me); };
   array->lengths[0] = rows;
   array->lengths[1] = cols;
   char* pData = reinterpret_cast<char*>(&array->lengths[2]);
   memcpy(pData, values, dataSize);
   return array;
}

// Handlers for the test plugin class
namespace TestPluginArrays
{

static void TestAddRef(void*, int, ScriptVariant*, ScriptVariant*) { }
static void TestRelease(void*, int, ScriptVariant*, ScriptVariant*) { }

static void get_StringArray2D(void*, int, ScriptVariant*, ScriptVariant* pRet)
{
   static const char* strings[] = { "l-1", "on", "coil1", "pulse", "gi1", "off" };
   pRet->vArray = MakeStringArray2D(3, 2, strings);
}

static void get_BoolArray2D(void*, int, ScriptVariant*, ScriptVariant* pRet)
{
   static const char values[] = { 1, 0, 0, 1, 1, 1 };
   pRet->vArray = MakeBoolArray2D(3, 2, values);
}

// Array type definitions
static ScriptArrayDef stringArray2DDef = { { "TestStringArray2D" }, { "string" }, 2, { 0, 0 } };
static ScriptArrayDef boolArray2DDef = { { "TestBoolArray2D" }, { "bool" }, 2, { 0, 0 } };

// Class definition — flexible array member requires static storage
static ScriptClassDef testClass = { { "TestArrayClass" }, []() { return static_cast<void*>(new int(0)); }, 4,
   {
      { { "AddRef" }, { "ulong" }, 0, {}, TestAddRef },
      { { "Release" }, { "ulong" }, 0, {}, TestRelease },
      { { "StringArray2D" }, { "TestStringArray2D" }, 0, {}, get_StringArray2D },
      { { "BoolArray2D" }, { "TestBoolArray2D" }, 0, {}, get_BoolArray2D },
   } };

} // namespace TestPluginArrays


// Helper: invoke a property getter by name on a DynamicDispatch and return the VARIANT result.
// The member name must be a real BSTR: GetIDsOfNames takes LPOLESTR which binds to the
// MakeString(BSTR) overload relying on SysStringLen, so a plain literal reads garbage length.
static VARIANT InvokePropertyGet(DynamicDispatch* disp, const wchar_t* name)
{
   DISPID dispId = -1;
   BSTR bstrName = SysAllocString(name);
   LPOLESTR names[] = { bstrName };
   HRESULT hr = disp->GetIDsOfNames(IID_NULL, names, 1, 0, &dispId);
   SysFreeString(bstrName);
   assert(hr == S_OK);
   (void)hr;

   VARIANT result;
   VariantInit(&result);
   DISPPARAMS params = { nullptr, nullptr, 0, 0 };
   UINT argErr = 0;
   disp->Invoke(dispId, IID_NULL, 0, DISPATCH_PROPERTYGET, &params, &result, nullptr, &argErr);
   return result;
}

// Helper: extract a VARIANT element from a 2D SAFEARRAY
static VARIANT SafeArrayGet2D(SAFEARRAY* psa, LONG row, LONG col)
{
   VARIANT val;
   VariantInit(&val);
   LONG ix[2] = { row, col };
   SafeArrayGetElement(psa, ix, &val);
   return val;
}

// Helper: invoke a property setter by name on a DynamicDispatch with a single BSTR argument.
static HRESULT InvokePropertyPut(DynamicDispatch* disp, const wchar_t* name, const wchar_t* value, EXCEPINFO* pExcepInfo = nullptr)
{
   DISPID dispId = -1;
   BSTR bstrName = SysAllocString(name);
   LPOLESTR names[] = { bstrName };
   HRESULT hr = disp->GetIDsOfNames(IID_NULL, names, 1, 0, &dispId);
   SysFreeString(bstrName);
   assert(hr == S_OK);
   (void)hr;

   VARIANT arg;
   VariantInit(&arg);
   V_VT(&arg) = VT_BSTR;
   V_BSTR(&arg) = SysAllocString(value);
   DISPID putId = DISPID_PROPERTYPUT;
   DISPPARAMS params = { &arg, &putId, 1, 1 };
   VARIANT result;
   VariantInit(&result);
   UINT argErr = 0;
   hr = disp->Invoke(dispId, IID_NULL, 0, DISPATCH_PROPERTYPUT, &params, &result, pExcepInfo, &argErr);
   VariantClear(&arg);
   VariantClear(&result);
   return hr;
}


TEST_CASE("Plugin 2D string and bool array marshalling")
{
   using namespace TestPluginArrays;

   // Set up a type library with string/bool 2D array types and a class
   DynamicTypeLibrary typeLib;
   typeLib.RegisterScriptArray(&stringArray2DDef);
   typeLib.RegisterScriptArray(&boolArray2DDef);
   typeLib.RegisterScriptClass(&testClass);
   typeLib.ResolveAllClasses();

   // Create a DynamicDispatch wrapping a dummy object
   void* obj = testClass.CreateObject();
   DynamicDispatch* disp = new DynamicDispatch(&typeLib, &testClass, obj);

   SUBCASE("2D string array")
   {
      g_stringElemReleaseCount = 0;
      VARIANT result = InvokePropertyGet(disp, L"StringArray2D");
      CHECK(V_VT(&result) == (VT_ARRAY | VT_VARIANT));

      SAFEARRAY* psa = V_ARRAY(&result);
      REQUIRE(psa != nullptr);
      CHECK(SafeArrayGetDim(psa) == 2);

      // Check dimensions: 3 rows x 2 cols
      LONG lBound0, uBound0, lBound1, uBound1;
      SafeArrayGetLBound(psa, 1, &lBound0);
      SafeArrayGetUBound(psa, 1, &uBound0);
      SafeArrayGetLBound(psa, 2, &lBound1);
      SafeArrayGetUBound(psa, 2, &uBound1);
      CHECK(lBound0 == 0);
      CHECK(uBound0 == 2);
      CHECK(lBound1 == 0);
      CHECK(uBound1 == 1);

      // Check element values — each should be VT_BSTR
      auto checkStr = [&](LONG row, LONG col, const char* expected)
      {
         VARIANT val = SafeArrayGet2D(psa, row, col);
         CHECK(V_VT(&val) == VT_BSTR);
         if (V_VT(&val) == VT_BSTR)
         {
            string actual = MakeString(V_BSTR(&val));
            CHECK(actual == expected);
         }
         VariantClear(&val);
      };

      checkStr(0, 0, "l-1");
      checkStr(0, 1, "on");
      checkStr(1, 0, "coil1");
      checkStr(1, 1, "pulse");
      checkStr(2, 0, "gi1");
      checkStr(2, 1, "off");

      VariantClear(&result);

      // The marshaller copies each element to a BSTR owned by the SAFEARRAY, then the host
      // releases the source ScriptArray. Each element's ScriptString::Release must run so
      // plugin-owned strings are freed through the documented per-element lifecycle.
      CHECK(g_stringElemReleaseCount == 6);
   }

   SUBCASE("2D bool array")
   {
      VARIANT result = InvokePropertyGet(disp, L"BoolArray2D");
      CHECK(V_VT(&result) == (VT_ARRAY | VT_VARIANT));

      SAFEARRAY* psa = V_ARRAY(&result);
      REQUIRE(psa != nullptr);
      CHECK(SafeArrayGetDim(psa) == 2);

      // Check dimensions: 3 rows x 2 cols
      LONG lBound0, uBound0, lBound1, uBound1;
      SafeArrayGetLBound(psa, 1, &lBound0);
      SafeArrayGetUBound(psa, 1, &uBound0);
      SafeArrayGetLBound(psa, 2, &lBound1);
      SafeArrayGetUBound(psa, 2, &uBound1);
      CHECK(lBound0 == 0);
      CHECK(uBound0 == 2);
      CHECK(lBound1 == 0);
      CHECK(uBound1 == 1);

      // Check element values — each should be VT_BOOL
      auto checkBool = [&](LONG row, LONG col, bool expected)
      {
         VARIANT val = SafeArrayGet2D(psa, row, col);
         CHECK(V_VT(&val) == VT_BOOL);
         if (V_VT(&val) == VT_BOOL)
            CHECK(V_BOOL(&val) == (expected ? VARIANT_TRUE : VARIANT_FALSE));
         VariantClear(&val);
      };

      checkBool(0, 0, true);
      checkBool(0, 1, false);
      checkBool(1, 0, false);
      checkBool(1, 1, true);
      checkBool(2, 0, true);
      checkBool(2, 1, true);

      VariantClear(&result);
   }

   disp->Release();
   // Free the object allocated by CreateObject (matches new int(0))
   delete static_cast<int*>(obj);

   // Clean up type registrations
   typeLib.UnregisterScriptClass(&testClass);
   typeLib.UnregisterScriptArray(&stringArray2DDef);
   typeLib.UnregisterScriptArray(&boolArray2DDef);
}


// Handlers for UTF-8 string marshalling checks
namespace TestPluginStrings
{

static std::string g_receivedString;

static void put_Name(void*, int, ScriptVariant* pArgs, ScriptVariant*) { g_receivedString = pArgs[0].vString.string; }

static void get_Name(void*, int, ScriptVariant*, ScriptVariant* pRet)
{
   // UTF-8 encoding of "STAR FOX – BATTLE FOR LYLAT.vpx" (en-dash)
   static const char* value = "STAR FOX \xE2\x80\x93 BATTLE FOR LYLAT.vpx";
   const size_t n = strlen(value) + 1;
   char* s = new char[n];
   memcpy(s, value, n);
   pRet->vString = { [](ScriptString* str) { delete[] str->string; }, s };
}

// Class definition — "Name" is registered both as a getter (string, 0 args) and a setter (void, 1 arg)
static ScriptClassDef testStringClass = { { "TestStringClass" }, []() { return static_cast<void*>(new int(0)); }, 4,
   {
      { { "AddRef" }, { "ulong" }, 0, {}, TestPluginArrays::TestAddRef },
      { { "Release" }, { "ulong" }, 0, {}, TestPluginArrays::TestRelease },
      { { "Name" }, { "string" }, 0, {}, get_Name },
      { { "Name" }, { "void" }, 1, { { "string" } }, put_Name },
   } };

} // namespace TestPluginStrings


TEST_CASE("Plugin string marshalling uses UTF-8")
{
   using namespace TestPluginStrings;

   // Script strings are marshalled to plugins as UTF-8 (as the rest of the plugin API expects),
   // otherwise non-ASCII strings like a table filename containing a U+2013 en-dash get mangled
   // by the ANSI codepage and fail downstream (e.g. FlexDMD's "bad conversion" from POLE).
   DynamicTypeLibrary typeLib;
   typeLib.RegisterScriptClass(&testStringClass);
   typeLib.ResolveAllClasses();

   void* obj = testStringClass.CreateObject();
   DynamicDispatch* disp = new DynamicDispatch(&typeLib, &testStringClass, obj);

   SUBCASE("script to plugin")
   {
      CHECK(InvokePropertyPut(disp, L"Name", L"STAR FOX \u2013 BATTLE FOR LYLAT.vpx") == S_OK);
      CHECK(g_receivedString == "STAR FOX \xE2\x80\x93 BATTLE FOR LYLAT.vpx");
   }

   SUBCASE("plugin to script")
   {
      VARIANT result = InvokePropertyGet(disp, L"Name");
      CHECK(V_VT(&result) == VT_BSTR);
      if (V_VT(&result) == VT_BSTR)
         CHECK(wstring(V_BSTR(&result)) == L"STAR FOX \u2013 BATTLE FOR LYLAT.vpx");
      VariantClear(&result);
   }

   disp->Release();
   delete static_cast<int*>(obj);
   typeLib.UnregisterScriptClass(&testStringClass);
}


// Handlers for members returning without setting their return value, as happens when a
// proxy (e.g. B2S's PinMAME controller mirror) forwards a call to a plugin that is not loaded
namespace TestPluginNoReturn
{

static void get_Unset(void*, int, ScriptVariant*, ScriptVariant*) { }

static ScriptArrayDef intArrayDef = { { "TestIntArray" }, { "int32" }, 1, { 0 } };

static ScriptClassDef testNoRetClass = { { "TestNoRetClass" }, []() { return static_cast<void*>(new int(0)); }, 5,
   {
      { { "AddRef" }, { "uint32" }, 0, {}, TestPluginArrays::TestAddRef },
      { { "Release" }, { "uint32" }, 0, {}, TestPluginArrays::TestRelease },
      { { "Version" }, { "string" }, 0, {}, get_Unset },
      { { "Count" }, { "int32" }, 0, {}, get_Unset },
      { { "Data" }, { "TestIntArray" }, 0, {}, get_Unset },
   } };

} // namespace TestPluginNoReturn


TEST_CASE("Plugin member that does not set its return value yields a safe default")
{
   using namespace TestPluginNoReturn;

   DynamicTypeLibrary typeLib;
   typeLib.RegisterScriptArray(&intArrayDef);
   typeLib.RegisterScriptClass(&testNoRetClass);
   typeLib.ResolveAllClasses();

   void* obj = testNoRetClass.CreateObject();
   DynamicDispatch* disp = new DynamicDispatch(&typeLib, &testNoRetClass, obj);

   SUBCASE("string")
   {
      VARIANT result = InvokePropertyGet(disp, L"Version");
      CHECK(V_VT(&result) == VT_BSTR);
      if (V_VT(&result) == VT_BSTR)
         CHECK(SysStringLen(V_BSTR(&result)) == 0);
      VariantClear(&result);
   }

   SUBCASE("int")
   {
      VARIANT result = InvokePropertyGet(disp, L"Count");
      CHECK(V_VT(&result) == VT_I4);
      if (V_VT(&result) == VT_I4)
         CHECK(V_I4(&result) == 0);
      VariantClear(&result);
   }

   SUBCASE("array")
   {
      VARIANT result = InvokePropertyGet(disp, L"Data");
      CHECK(V_VT(&result) == (VT_ARRAY | VT_VARIANT));
      if (V_VT(&result) == (VT_ARRAY | VT_VARIANT))
      {
         LONG lBound, uBound;
         SafeArrayGetLBound(V_ARRAY(&result), 1, &lBound);
         SafeArrayGetUBound(V_ARRAY(&result), 1, &uBound);
         CHECK(uBound - lBound + 1 == 0);
      }
      VariantClear(&result);
   }

   disp->Release();
   delete static_cast<int*>(obj);
   typeLib.UnregisterScriptClass(&testNoRetClass);
   typeLib.UnregisterScriptArray(&intArrayDef);
}


// Handlers for call error reporting checks: an error reported through the plugin OnError
// callback while a member call is processed must surface as a script error
// (DISP_E_EXCEPTION with a populated EXCEPINFO) instead of being only logged, as happens
// when a proxy (e.g. B2S's PinMAME controller mirror) forwards to a plugin that is not loaded.
namespace TestPluginCallError
{

static DynamicTypeLibrary* g_typeLib = nullptr;

static void ok_Method(void*, int, ScriptVariant*, ScriptVariant*) { }

static void fail_Method(void*, int, ScriptVariant*, ScriptVariant*) { g_typeLib->ReportCallError("the plugin providing class 'Test_Missing' is not loaded"); }

// A report from another thread while a call is in flight (e.g. a plugin timer polling a
// missing provider on the render thread) must not fail the running call.
static void offThread_Method(void*, int, ScriptVariant*, ScriptVariant*)
{
   std::thread([]() { g_typeLib->ReportCallError("error reported from another thread"); }).join();
}

static void put_Prop(void*, int, ScriptVariant*, ScriptVariant*) { g_typeLib->ReportCallError("the plugin providing class 'Test_Missing' is not loaded"); }

static ScriptClassDef testErrClass = { { "TestErrClass" }, []() { return static_cast<void*>(new int(0)); }, 6,
   {
      { { "AddRef" }, { "ulong" }, 0, {}, TestPluginArrays::TestAddRef },
      { { "Release" }, { "ulong" }, 0, {}, TestPluginArrays::TestRelease },
      { { "OkMethod" }, { "void" }, 0, {}, ok_Method },
      { { "FailMethod" }, { "void" }, 0, {}, fail_Method },
      { { "OffThreadMethod" }, { "void" }, 0, {}, offThread_Method },
      { { "Prop" }, { "void" }, 1, { { "string" } }, put_Prop },
   } };

} // namespace TestPluginCallError


// Helper: invoke a method by name on a DynamicDispatch, returning the HRESULT.
static HRESULT InvokeMethod(DynamicDispatch* disp, const wchar_t* name, EXCEPINFO* pExcepInfo)
{
   DISPID dispId = -1;
   BSTR bstrName = SysAllocString(name);
   LPOLESTR names[] = { bstrName };
   HRESULT hr = disp->GetIDsOfNames(IID_NULL, names, 1, 0, &dispId);
   SysFreeString(bstrName);
   if (hr != S_OK)
      return hr;

   VARIANT result;
   VariantInit(&result);
   DISPPARAMS params = { nullptr, nullptr, 0, 0 };
   UINT argErr = 0;
   hr = disp->Invoke(dispId, IID_NULL, 0, DISPATCH_METHOD, &params, &result, pExcepInfo, &argErr);
   VariantClear(&result);
   return hr;
}


TEST_CASE("Plugin errors reported during a call are raised as script errors")
{
   using namespace TestPluginCallError;

   DynamicTypeLibrary typeLib;
   typeLib.RegisterScriptClass(&testErrClass);
   typeLib.ResolveAllClasses();
   g_typeLib = &typeLib;

   void* obj = testErrClass.CreateObject();
   DynamicDispatch* disp = new DynamicDispatch(&typeLib, &testErrClass, obj);

   SUBCASE("error during a method call fails the invoke")
   {
      EXCEPINFO excepInfo = {};
      CHECK(InvokeMethod(disp, L"FailMethod", &excepInfo) == DISP_E_EXCEPTION);
      REQUIRE(excepInfo.bstrDescription != nullptr);
      CHECK(MakeString(excepInfo.bstrDescription) == "the plugin providing class 'Test_Missing' is not loaded");
      SysFreeString(excepInfo.bstrDescription);
      SysFreeString(excepInfo.bstrSource);
   }

   SUBCASE("error during a property setter fails the invoke")
   {
      EXCEPINFO excepInfo = {};
      CHECK(InvokePropertyPut(disp, L"Prop", L"value", &excepInfo) == DISP_E_EXCEPTION);
      SysFreeString(excepInfo.bstrDescription);
      SysFreeString(excepInfo.bstrSource);
   }

   SUBCASE("report outside of a call does not poison the next invoke")
   {
      typeLib.ReportCallError("stray error report");
      EXCEPINFO excepInfo = {};
      CHECK(InvokeMethod(disp, L"OkMethod", &excepInfo) == S_OK);
   }

   SUBCASE("report from another thread does not fail the call")
   {
      EXCEPINFO excepInfo = {};
      CHECK(InvokeMethod(disp, L"OffThreadMethod", &excepInfo) == S_OK);
   }

   g_typeLib = nullptr;
   disp->Release();
   delete static_cast<int*>(obj);
   typeLib.UnregisterScriptClass(&testErrClass);
}


// Handlers for byref argument checks: VBScript passes variables by reference, the plugin must receive the
// converted value while the script variable is left unchanged
namespace TestPluginByRef
{

static int g_receivedInt = 0;
static std::string g_receivedString;

static void take_Int(void*, int, ScriptVariant* pArgs, ScriptVariant*) { g_receivedInt = pArgs[0].vInt; }
static void take_String(void*, int, ScriptVariant* pArgs, ScriptVariant*) { g_receivedString = pArgs[0].vString.string; }

// 2 rows x 3 cols, row major: the reverse orientation of the string/bool checks, through the numeric copy path
static void get_IntArray2D(void*, int, ScriptVariant*, ScriptVariant* pRet)
{
   ScriptArray* array = static_cast<ScriptArray*>(malloc(sizeof(ScriptArray) + 2 * sizeof(unsigned int) + 6 * sizeof(int)));
   array->Release = [](ScriptArray* me) { free(me); };
   array->lengths[0] = 2;
   array->lengths[1] = 3;
   int* pData = reinterpret_cast<int*>(&array->lengths[2]);
   for (int i = 0; i < 6; i++)
      pData[i] = 10 * (i / 3) + (i % 3); // value = 10 * row + col
   pRet->vArray = array;
}

static ScriptArrayDef intArray2DDef = { { "TestIntArray2D" }, { "int" }, 2, { 0, 0 } };

static ScriptClassDef testByRefClass = { { "TestByRefClass" }, []() { return static_cast<void*>(new int(0)); }, 5,
   {
      { { "AddRef" }, { "ulong" }, 0, {}, TestPluginArrays::TestAddRef },
      { { "Release" }, { "ulong" }, 0, {}, TestPluginArrays::TestRelease },
      { { "TakeInt" }, { "void" }, 1, { { "int" } }, take_Int },
      { { "TakeString" }, { "void" }, 1, { { "string" } }, take_String },
      { { "IntArray2D" }, { "TestIntArray2D" }, 0, {}, get_IntArray2D },
   } };

} // namespace TestPluginByRef


// Helper: invoke a method by name with a single argument passed by reference (as VBScript does for variables)
static HRESULT InvokeMethodByRef(DynamicDispatch* disp, const wchar_t* name, VARIANT* var)
{
   DISPID dispId = -1;
   BSTR bstrName = SysAllocString(name);
   LPOLESTR names[] = { bstrName };
   HRESULT hr = disp->GetIDsOfNames(IID_NULL, names, 1, 0, &dispId);
   SysFreeString(bstrName);
   if (hr != S_OK)
      return hr;

   VARIANT arg;
   VariantInit(&arg);
   V_VT(&arg) = VT_BYREF | VT_VARIANT;
   V_VARIANTREF(&arg) = var;
   DISPPARAMS params = { &arg, nullptr, 1, 0 };
   VARIANT result;
   VariantInit(&result);
   UINT argErr = 0;
   hr = disp->Invoke(dispId, IID_NULL, 0, DISPATCH_METHOD, &params, &result, nullptr, &argErr);
   VariantClear(&result);
   return hr;
}


TEST_CASE("Plugin byref arguments are converted but not written back, 2D int arrays keep their layout")
{
   using namespace TestPluginByRef;

   DynamicTypeLibrary typeLib;
   typeLib.RegisterScriptArray(&intArray2DDef);
   typeLib.RegisterScriptClass(&testByRefClass);
   typeLib.ResolveAllClasses();

   void* obj = testByRefClass.CreateObject();
   DynamicDispatch* disp = new DynamicDispatch(&typeLib, &testByRefClass, obj);

   SUBCASE("double variable passed to an int parameter")
   {
      VARIANT var;
      VariantInit(&var);
      V_VT(&var) = VT_R8;
      V_R8(&var) = 1.6;
      g_receivedInt = 0;
      CHECK(InvokeMethodByRef(disp, L"TakeInt", &var) == S_OK);
      CHECK(g_receivedInt == 2);
      CHECK(V_VT(&var) == VT_R8);
      CHECK(V_R8(&var) == 1.6);
   }

   SUBCASE("number variable passed to a string parameter")
   {
      VARIANT var;
      VariantInit(&var);
      V_VT(&var) = VT_I2;
      V_I2(&var) = 42;
      g_receivedString.clear();
      CHECK(InvokeMethodByRef(disp, L"TakeString", &var) == S_OK);
      CHECK(g_receivedString == "42");
      CHECK(V_VT(&var) == VT_I2);
      CHECK(V_I2(&var) == 42);
   }

   SUBCASE("2D int array")
   {
      VARIANT result = InvokePropertyGet(disp, L"IntArray2D");
      CHECK(V_VT(&result) == (VT_ARRAY | VT_VARIANT));
      SAFEARRAY* psa = V_ARRAY(&result);
      REQUIRE(psa != nullptr);
      LONG uBound0, uBound1;
      SafeArrayGetUBound(psa, 1, &uBound0);
      SafeArrayGetUBound(psa, 2, &uBound1);
      CHECK(uBound0 == 1);
      CHECK(uBound1 == 2);
      for (LONG row = 0; row < 2; row++)
         for (LONG col = 0; col < 3; col++)
         {
            VARIANT val = SafeArrayGet2D(psa, row, col);
            CHECK(V_VT(&val) == VT_INT);
            if (V_VT(&val) == VT_INT)
               CHECK(V_INT(&val) == 10 * row + col);
            VariantClear(&val);
         }
      VariantClear(&result);
   }

   disp->Release();
   delete static_cast<int*>(obj);
   typeLib.UnregisterScriptClass(&testByRefClass);
   typeLib.UnregisterScriptArray(&intArray2DDef);
}
