// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "core/LayeredINIPropertyStore.h"

#include "doctest.h"

using namespace VPX::Properties;

namespace
{
struct TestPropIds
{
   PropertyRegistry::PropId boolProp;
   PropertyRegistry::PropId intProp;
   PropertyRegistry::PropId enumProp;
   PropertyRegistry::PropId numEnumProp;
   PropertyRegistry::PropId minOneEnumProp;
   PropertyRegistry::PropId floatProp;
   PropertyRegistry::PropId stringProp;
   PropertyRegistry::PropId contextualInt;
   PropertyRegistry::PropId tableOptionBool;
   PropertyRegistry::PropId tableOptionInt;
   PropertyRegistry::PropId pluginBool;
};

TestPropIds RegisterTestProps(PropertyRegistry& registry)
{
   TestPropIds ids;
   ids.boolProp = registry.Register(std::make_unique<BoolPropertyDef>("TestGroup"s, "BoolProp"s, "Bool"s, ""s, false, true));
   ids.intProp = registry.Register(std::make_unique<IntPropertyDef>("TestGroup"s, "IntProp"s, "Int"s, ""s, false, 0, 100, 42));
   ids.enumProp = registry.Register(std::make_unique<EnumPropertyDef>("TestGroup"s, "EnumProp"s, "Enum"s, ""s, false, 0, 1, vector<string> { "Zero"s, "One"s, "Two"s }));
   ids.numEnumProp = registry.Register(std::make_unique<EnumPropertyDef>("TestGroup"s, "NumEnum"s, "Num"s, ""s, false, 0, 1, vector<string> { "2"s, "3"s, "4"s, "5"s }));
   ids.minOneEnumProp = registry.Register(std::make_unique<EnumPropertyDef>("TestGroup"s, "MinOneEnum"s, "MinOne"s, ""s, false, 1, 1, vector<string> { "Authentic"s, "Fantasy"s }));
   ids.floatProp = registry.Register(std::make_unique<FloatPropertyDef>("TestGroup"s, "FloatProp"s, "Float"s, ""s, false, 0.f, 10.f, 0.5f, 2.5f));
   ids.stringProp = registry.Register(std::make_unique<StringPropertyDef>("TestGroup"s, "StringProp"s, "String"s, ""s, false, "default"s));
   ids.contextualInt = registry.Register(std::make_unique<IntPropertyDef>("TestGroup"s, "CtxInt"s, "Ctx"s, ""s, true, 0, 100, 5));
   ids.tableOptionBool = registry.Register(std::make_unique<BoolPropertyDef>("TableOption"s, "OptBool"s, "OptBool"s, ""s, true, false));
   ids.tableOptionInt = registry.Register(std::make_unique<IntPropertyDef>("TableOption"s, "OptInt"s, "OptInt"s, ""s, true, 0, 100, 3));
   ids.pluginBool = registry.Register(std::make_unique<BoolPropertyDef>("Plugin.test"s, "PlugBool"s, "PlugBool"s, ""s, true, false));
   return ids;
}
}

TEST_CASE("LayeredINIPropertyStore")
{
   SUBCASE("undefined properties return their default value")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      LayeredINIPropertyStore store(registry);

      CHECK(store.GetInt(ids.boolProp) == 1);
      CHECK(store.GetInt(ids.intProp) == 42);
      CHECK(store.GetInt(ids.enumProp) == 1);
      CHECK(store.GetFloat(ids.floatProp) == 2.5f);
      CHECK(store.GetString(ids.stringProp) == "default");
      CHECK(store.GetDefaultInt(ids.intProp) == 42);
      CHECK(store.GetDefaultFloat(ids.floatProp) == 2.5f);
      CHECK(store.GetDefaultString(ids.stringProp) == "default");
      CHECK_FALSE(store.IsModified());
   }

   SUBCASE("set, get and reset")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      LayeredINIPropertyStore store(registry);

      store.Set(ids.intProp, 7);
      CHECK(store.GetInt(ids.intProp) == 7);
      CHECK(store.GetDefaultInt(ids.intProp) == 42);
      CHECK(store.IsModified());

      store.Reset(ids.intProp);
      CHECK(store.GetInt(ids.intProp) == 42);

      store.Reset();
      CHECK_FALSE(store.IsModified());
      CHECK(store.GetInt(ids.intProp) == 42);
   }

   SUBCASE("explicitly set values are reported in the store and its children")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      LayeredINIPropertyStore parent(registry);
      LayeredINIPropertyStore child(parent);

      // A value equal to the default is still explicitly set
      CHECK_FALSE(child.IsDefined(ids.boolProp));
      parent.Set(ids.boolProp, 1);
      CHECK(parent.IsDefined(ids.boolProp));
      CHECK(child.IsDefined(ids.boolProp));
      parent.Reset(ids.boolProp);
      CHECK_FALSE(child.IsDefined(ids.boolProp));

      child.Set(ids.floatProp, 3.f);
      CHECK(child.IsDefined(ids.floatProp));
      CHECK_FALSE(parent.IsDefined(ids.floatProp));
      child.Set(ids.stringProp, "x"s);
      CHECK(child.IsDefined(ids.stringProp));
      CHECK_FALSE(child.IsDefined(ids.intProp));
   }

   SUBCASE("set only marks modified on change")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      LayeredINIPropertyStore store(registry);

      store.Set(ids.intProp, 7);
      store.SetModified(false);
      store.Set(ids.intProp, 7); // same defined value: not a change
      CHECK_FALSE(store.IsModified());
      store.Set(ids.intProp, 8);
      CHECK(store.IsModified());
   }

   SUBCASE("ini file save/load round-trip")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      const std::filesystem::path iniPath = GetTestTmpDir() / "layered-store.ini";

      {
         LayeredINIPropertyStore store(registry);
         store.SetIniPath(iniPath);
         store.Set(ids.intProp, 7);
         store.Set(ids.floatProp, 4.5f);
         store.Set(ids.stringProp, "hello"s);
         store.Set(ids.boolProp, 0);
         store.Save();
         CHECK_FALSE(store.IsModified());
      }
      REQUIRE(FileExists(iniPath));

      LayeredINIPropertyStore loaded(registry);
      loaded.SetIniPath(iniPath);
      CHECK(loaded.Load());
      CHECK(loaded.GetInt(ids.intProp) == 7);
      CHECK(loaded.GetFloat(ids.floatProp) == 4.5f);
      CHECK(loaded.GetString(ids.stringProp) == "hello");
      CHECK(loaded.GetInt(ids.boolProp) == 0);
      CHECK(loaded.GetInt(ids.enumProp) == 1); // untouched stays at default
      CHECK(!loaded.IsModified());
   }

   SUBCASE("string with leading and trailing whitespace round-trips")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      const std::filesystem::path iniPath = GetTestTmpDir() / "layered-store-spaced-string.ini";
      const string value = "  C:\\Tables\\32\" [2560, 0]  "s;

      {
         LayeredINIPropertyStore store(registry);
         store.SetIniPath(iniPath);
         store.Set(ids.stringProp, value);
         store.Save();
      }
      REQUIRE(FileExists(iniPath));

      mINI::INIStructure ini;
      REQUIRE(mINI::INIFile(iniPath).read(ini));
      const string serialized = ini["TestGroup"s]["StringProp"s];
      CHECK(serialized == "\""s + value + "\"");

      LayeredINIPropertyStore loaded(registry);
      loaded.SetIniPath(iniPath);
      CHECK(loaded.Load());
      CHECK(loaded.GetString(ids.stringProp) == value);
   }

   SUBCASE("hand-quoted Windows paths keep their backslashes")
   {
      for (const string path : { "E:\\vPinball\\tables"s, "C:\\new\\roms\\"s, "\\\\server\\share\\tables"s })
      {
         PropertyRegistry registry;
         const auto ids = RegisterTestProps(registry);
         const std::filesystem::path iniPath = GetTestTmpDir() / "layered-store-quoted-path.ini";
         {
            std::ofstream ini(iniPath);
            ini << "[TestGroup]\nStringProp = \"" << path << "\"\n";
         }
         LayeredINIPropertyStore loaded(registry);
         loaded.SetIniPath(iniPath);
         CHECK(loaded.Load());
         CHECK(loaded.GetString(ids.stringProp) == path);
      }
   }

   SUBCASE("hand-quoted strings keep escape-like sequences literal")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      const std::filesystem::path iniPath = GetTestTmpDir() / "layered-store-quoted-literals.ini";
      const string value = "name\\tvalue\\vend"s;
      {
         std::ofstream ini(iniPath);
         ini << "[TestGroup]\nStringProp = \"" << value << "\"\n";
      }
      LayeredINIPropertyStore loaded(registry);
      loaded.SetIniPath(iniPath);
      CHECK(loaded.Load());
      CHECK(loaded.GetString(ids.stringProp) == value);
   }

   SUBCASE("raw values with inner quotes from older versions are kept as written")
   {
      for (const string value : { "\"C:\\Program Files\\Notepad++\\notepad++.exe\" \"{file}\""s, "\"a\" \"b\""s })
      {
         PropertyRegistry registry;
         const auto ids = RegisterTestProps(registry);
         const std::filesystem::path iniPath = GetTestTmpDir() / "layered-store-raw-quotes.ini";
         {
            std::ofstream ini(iniPath);
            ini << "[TestGroup]\nStringProp = " << value << "\n";
         }
         LayeredINIPropertyStore loaded(registry);
         loaded.SetIniPath(iniPath);
         CHECK(loaded.Load());
         CHECK(loaded.GetString(ids.stringProp) == value);

         // And they round-trip through a save
         loaded.Save();
         LayeredINIPropertyStore reloaded(registry);
         reloaded.SetIniPath(iniPath);
         CHECK(reloaded.Load());
         CHECK(reloaded.GetString(ids.stringProp) == value);
      }
   }

   SUBCASE("line breaks are saved as spaces")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      const std::filesystem::path iniPath = GetTestTmpDir() / "layered-store-line-breaks.ini";
      LayeredINIPropertyStore store(registry);
      store.SetIniPath(iniPath);
      store.Set(ids.stringProp, "first\r\nsecond\n"s);
      store.Save();

      LayeredINIPropertyStore loaded(registry);
      loaded.SetIniPath(iniPath);
      CHECK(loaded.Load());
      CHECK(loaded.GetString(ids.stringProp) == "first  second "s);
   }

   SUBCASE("string looking like an encoded value round-trips")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      const std::filesystem::path iniPath = GetTestTmpDir() / "layered-store-quoted-string.ini";
      const string value = "\"already quoted\""s;

      {
         LayeredINIPropertyStore store(registry);
         store.SetIniPath(iniPath);
         store.Set(ids.stringProp, value);
         store.Save();
      }

      LayeredINIPropertyStore loaded(registry);
      loaded.SetIniPath(iniPath);
      CHECK(loaded.Load());
      CHECK(loaded.GetString(ids.stringProp) == value);
   }

   SUBCASE("enum with numeric labels round-trips as its index")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      const std::filesystem::path iniPath = GetTestTmpDir() / "layered-store-numenum.ini";

      {
         LayeredINIPropertyStore store(registry);
         store.SetIniPath(iniPath);
         store.Set(ids.numEnumProp, 3); // the "5" entry
         store.Save();
      }
      REQUIRE(FileExists(iniPath));

      // On disk the enum is written as its integer index, not the label. The label of
      // index 3 is "5", so a label-first parse would misread the index as a label.
      mINI::INIStructure ini;
      REQUIRE(mINI::INIFile(iniPath).read(ini));
      CHECK(ini["TestGroup"s]["NumEnum"s] == "3");

      // A fresh store reads the index back to the same value (index is parsed first)
      LayeredINIPropertyStore loaded(registry);
      loaded.SetIniPath(iniPath);
      CHECK(loaded.Load());
      CHECK(loaded.GetInt(ids.numEnumProp) == 3);
   }

   SUBCASE("enum with range starting at 1 round-trips through save and load")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      const std::filesystem::path iniPath = GetTestTmpDir() / "layered-store-minone.ini";

      for (const int value : { 1, 2 }) // Authentic, Fantasy
      {
         {
            LayeredINIPropertyStore store(registry);
            store.SetIniPath(iniPath);
            store.Set(ids.minOneEnumProp, value);
            store.Save();
         }
         mINI::INIStructure ini;
         REQUIRE(mINI::INIFile(iniPath).read(ini));
         CHECK(ini["TestGroup"s]["MinOneEnum"s] == std::to_string(value)); // stored as the index, offset included

         LayeredINIPropertyStore loaded(registry);
         loaded.SetIniPath(iniPath);
         CHECK(loaded.Load());
         CHECK(loaded.GetInt(ids.minOneEnumProp) == value);
      }

      // A label read must apply the m_min offset: "Fantasy" is index 2, not 1
      LayeredINIPropertyStore byLabel(registry);
      mINI::INIStructure labelIni;
      labelIni["TestGroup"s]["MinOneEnum"s] = "Fantasy";
      byLabel.Load(labelIni);
      CHECK(byLabel.GetInt(ids.minOneEnumProp) == 2);
   }

   SUBCASE("enum parses an integer index before a numeric label")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      LayeredINIPropertyStore store(registry);

      // NumEnum labels are { "2", "3", "4", "5" }. A stored "3" must be read as index 3
      // (the "5" entry), not as the label "3" (index 1).
      mINI::INIStructure ini;
      ini["TestGroup"s]["NumEnum"s] = "3";
      store.Load(ini);
      CHECK(store.GetInt(ids.numEnumProp) == 3);
   }

   SUBCASE("enum label value loads, and is rewritten as an index on the next real save")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      const std::filesystem::path iniPath = GetTestTmpDir() / "layered-store-labelheal.ini";

      // A file written by a transient earlier build holds the label text, not the index.
      {
         mINI::INIStructure ini;
         ini["TestGroup"s]["NumEnum"s] = "5"; // label for index 3
         REQUIRE(mINI::INIFile(iniPath).write(ini));
      }

      LayeredINIPropertyStore store(registry);
      store.SetIniPath(iniPath);
      REQUIRE(store.Load());
      CHECK(store.GetInt(ids.numEnumProp) == 3); // the label is read via the fallback

      // Load leaves the store unmodified, so a save would be a no-op and the label stays.
      // Only once the user changes a setting does a real save rewrite the enum as its index.
      store.Set(ids.intProp, 7);
      store.Save();
      mINI::INIStructure after;
      REQUIRE(mINI::INIFile(iniPath).read(after));
      CHECK(after["TestGroup"s]["NumEnum"s] == "3");
   }

   SUBCASE("undefined properties are persisted as empty values")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      const std::filesystem::path iniPath = GetTestTmpDir() / "layered-store-undef.ini";

      LayeredINIPropertyStore store(registry);
      store.SetIniPath(iniPath);
      store.Set(ids.intProp, 7);
      store.Save();

      mINI::INIStructure ini;
      REQUIRE(mINI::INIFile(iniPath).read(ini));
      REQUIRE(ini.has("TestGroup"s));
      CHECK(ini["TestGroup"s]["IntProp"s] == "7");
      CHECK(ini["TestGroup"s].has("BoolProp"s)); // defined key, but no value
      CHECK(ini["TestGroup"s]["BoolProp"s].empty());
   }

   SUBCASE("save removes the ini file when no property is defined")
   {
      PropertyRegistry registry; // no registered property at all
      const std::filesystem::path iniPath = GetTestTmpDir() / "layered-store-empty.ini";
      write_file(iniPath.string(), vector<uint8_t> { 'x' });
      REQUIRE(FileExists(iniPath));

      LayeredINIPropertyStore store(registry);
      store.SetIniPath(iniPath);
      store.Save();
      CHECK_FALSE(FileExists(iniPath));
   }

   SUBCASE("load parses ini values by property type")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      LayeredINIPropertyStore store(registry);

      mINI::INIStructure ini;
      ini["TestGroup"s]["BoolProp"s] = "off";
      ini["TestGroup"s]["IntProp"s] = "55";
      ini["TestGroup"s]["EnumProp"s] = "Two";
      ini["TestGroup"s]["FloatProp"s] = "3.25";
      ini["TestGroup"s]["StringProp"s] = "abc";
      ini["TestGroup"s]["CtxInt"s] = "9";
      store.Load(ini);

      CHECK(store.GetInt(ids.boolProp) == 0);
      CHECK(store.GetInt(ids.intProp) == 55);
      CHECK(store.GetInt(ids.enumProp) == 2);
      CHECK(store.GetFloat(ids.floatProp) == 3.25f);
      CHECK(store.GetString(ids.stringProp) == "abc");
      CHECK(store.GetInt(ids.contextualInt) == 9);
   }

   SUBCASE("load accepts bool literals and enum indices")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      LayeredINIPropertyStore store(registry);

      for (const char* literal : { "1", "true", "TRUE", "on", "enable" })
      {
         mINI::INIStructure ini;
         ini["TestGroup"s]["BoolProp"s] = literal;
         store.Load(ini);
         CHECK(store.GetInt(ids.boolProp) == 1);
      }
      for (const char* literal : { "0", "false", "off", "disable" })
      {
         mINI::INIStructure ini;
         ini["TestGroup"s]["BoolProp"s] = literal;
         store.Load(ini);
         CHECK(store.GetInt(ids.boolProp) == 0);
      }
      for (const char* literal : { "0", "Zero" })
      {
         mINI::INIStructure ini;
         ini["TestGroup"s]["EnumProp"s] = literal;
         store.Load(ini);
         CHECK(store.GetInt(ids.enumProp) == 0);
      }
   }

   SUBCASE("load ignores invalid values")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      LayeredINIPropertyStore store(registry);

      mINI::INIStructure ini;
      ini["TestGroup"s]["BoolProp"s] = "maybe";
      ini["TestGroup"s]["IntProp"s] = "abc";
      ini["TestGroup"s]["EnumProp"s] = "Three";
      ini["TestGroup"s]["FloatProp"s] = "fast";
      store.Load(ini);

      CHECK(store.GetInt(ids.boolProp) == 1); // all invalid values stay undefined
      CHECK(store.GetInt(ids.intProp) == 42);
      CHECK(store.GetInt(ids.enumProp) == 1);
      CHECK(store.GetFloat(ids.floatProp) == 2.5f);
   }

   SUBCASE("empty string ini value means undefined")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      LayeredINIPropertyStore store(registry);

      mINI::INIStructure ini;
      ini["TestGroup"s]["StringProp"s] = "";
      store.Load(ini);
      CHECK(store.GetString(ids.stringProp) == "default");
   }

   SUBCASE("child store inherits and overrides its parent")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      LayeredINIPropertyStore parent(registry);
      LayeredINIPropertyStore child(parent);

      parent.Set(ids.intProp, 7);
      CHECK(child.GetInt(ids.intProp) == 7); // parent's live value is the child's default

      child.Set(ids.intProp, 9);
      CHECK(child.GetInt(ids.intProp) == 9);
      CHECK(parent.GetInt(ids.intProp) == 7);

      child.Reset(ids.intProp);
      CHECK(child.GetInt(ids.intProp) == 7); // reset falls back to parent, parent is not affected
      CHECK(parent.GetInt(ids.intProp) == 7);
   }

   SUBCASE("child store only persists overrides")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      const std::filesystem::path parentPath = GetTestTmpDir() / "layered-parent.ini";
      const std::filesystem::path childPath = GetTestTmpDir() / "layered-child.ini";

      LayeredINIPropertyStore parent(registry);
      parent.SetIniPath(parentPath);
      LayeredINIPropertyStore child(parent);
      child.SetIniPath(childPath);

      parent.Set(ids.intProp, 7);
      child.Set(ids.intProp, 7); // same as parent: not persisted in the child file
      child.Set(ids.floatProp, 4.5f); // different from parent: persisted
      child.Set(ids.contextualInt, 5); // same as parent but contextual: always persisted
      child.Save(); // also saves the parent

      mINI::INIStructure parentIni;
      REQUIRE(mINI::INIFile(parentPath).read(parentIni));
      CHECK(parentIni["TestGroup"s]["IntProp"s] == "7");

      mINI::INIStructure childIni;
      REQUIRE(mINI::INIFile(childPath).read(childIni));
      CHECK_FALSE(childIni["TestGroup"s].has("IntProp"s));
      float f = 0.f;
      REQUIRE(try_parse_float(childIni["TestGroup"s]["FloatProp"s], f));
      CHECK(f == 4.5f);
      CHECK(childIni["TestGroup"s]["CtxInt"s] == "5");
   }

   SUBCASE("disabled save preserves the store file while parent save still cascades")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      const std::filesystem::path parentPath = GetTestTmpDir() / "layered-disabled-parent.ini";
      const std::filesystem::path childPath = GetTestTmpDir() / "layered-disabled-child.ini";
      const std::filesystem::path unsavedPath = GetTestTmpDir() / "layered-disabled-unsaved.ini";
      std::error_code ec;
      std::filesystem::remove(parentPath, ec);
      std::filesystem::remove(childPath, ec);
      std::filesystem::remove(unsavedPath, ec);

      {
         LayeredINIPropertyStore initial(registry);
         initial.SetIniPath(childPath);
         initial.Set(ids.intProp, 5);
         initial.Save();
      }
      REQUIRE(FileExists(childPath));

      LayeredINIPropertyStore parent(registry);
      parent.SetIniPath(parentPath);
      parent.Set(ids.stringProp, "parent"s);
      LayeredINIPropertyStore child(parent);
      child.SetIniPath(childPath);
      REQUIRE(child.Load());
      child.SetSaveEnabled(false);
      child.Set(ids.intProp, 9);
      child.Set(ids.floatProp, 4.5f);
      child.Save();

      CHECK(FileExists(parentPath));
      mINI::INIStructure childIni;
      REQUIRE(mINI::INIFile(childPath).read(childIni));
      CHECK(childIni["TestGroup"s]["IntProp"s] == "5");
      CHECK(childIni["TestGroup"s]["FloatProp"s] != "4.5");

      LayeredINIPropertyStore unsaved(parent);
      unsaved.SetIniPath(unsavedPath);
      unsaved.SetSaveEnabled(false);
      unsaved.Set(ids.intProp, 9);
      unsaved.Save();
      CHECK_FALSE(FileExists(unsavedPath));
   }

   SUBCASE("root store persists all groups when no exclusion is defined")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      const std::filesystem::path iniPath = GetTestTmpDir() / "layered-store-noexcl.ini";

      // The store has no hardcoded group exclusion: without AddSaveExcludedGroup, everything persists
      LayeredINIPropertyStore store(registry);
      store.SetIniPath(iniPath);
      store.Set(ids.tableOptionBool, 1);
      store.Save();

      mINI::INIStructure ini;
      REQUIRE(mINI::INIFile(iniPath).read(ini));
      REQUIRE(ini.has("TableOption"s));
      CHECK(ini["TableOption"s]["OptBool"s] == "1");
   }

   SUBCASE("excluded groups never write undefined keys")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      const std::filesystem::path iniPath = GetTestTmpDir() / "layered-store-tableopt-root.ini";

      LayeredINIPropertyStore store(registry);
      store.AddSaveExcludedGroup("TableOption"s);
      store.SetIniPath(iniPath);
      store.Set(ids.intProp, 7); // non-excluded change so the store saves; leave options undefined
      store.Save();

      mINI::INIStructure ini;
      REQUIRE(mINI::INIFile(iniPath).read(ini));
      CHECK_FALSE(ini.has("TableOption"s)); // neither empty keys nor the section itself
      CHECK(ini["TestGroup"s].has("BoolProp"s)); // a normal undefined prop still gets its empty key
   }

   SUBCASE("excluded groups never write defined values")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      const std::filesystem::path iniPath = GetTestTmpDir() / "layered-store-tableopt-defined.ini";

      LayeredINIPropertyStore store(registry);
      store.AddSaveExcludedGroup("TableOption"s);
      store.SetIniPath(iniPath);
      store.Set(ids.tableOptionBool, 1);
      store.Set(ids.tableOptionInt, 9);
      store.Save();

      mINI::INIStructure ini;
      REQUIRE(mINI::INIFile(iniPath).read(ini));
      CHECK_FALSE(ini.has("TableOption"s));
   }

   SUBCASE("excluded groups are discarded on load")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      const std::filesystem::path iniPath = GetTestTmpDir() / "layered-store-excl-load.ini";

      {
         mINI::INIStructure ini;
         ini["TableOption"s]["OptInt"s] = "9";
         ini["TestGroup"s]["IntProp"s] = "7";
         REQUIRE(mINI::INIFile(iniPath).write(ini));
      }

      LayeredINIPropertyStore store(registry);
      store.AddSaveExcludedGroup("TableOption"s);
      store.SetIniPath(iniPath);
      REQUIRE(store.Load());

      CHECK(store.GetInt(ids.tableOptionInt) == 3); // falls back to its default: never loaded
      CHECK(store.GetInt(ids.intProp) == 7);
   }

   SUBCASE("excluded groups are dropped from the ini on save")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      const std::filesystem::path iniPath = GetTestTmpDir() / "layered-store-excl-discard.ini";

      {
         mINI::INIStructure ini;
         ini["TableOption"s]["OptInt"s] = "9";
         ini["TestGroup"s]["IntProp"s] = "7";
         REQUIRE(mINI::INIFile(iniPath).write(ini));
      }

      LayeredINIPropertyStore store(registry);
      store.AddSaveExcludedGroup("TableOption"s);
      store.SetIniPath(iniPath);
      REQUIRE(store.Load());

      store.Set(ids.intProp, 8); // force a save
      store.Save();

      mINI::INIStructure ini;
      REQUIRE(mINI::INIFile(iniPath).read(ini));
      CHECK_FALSE(ini.has("TableOption"s)); // the stale section was discarded, not carried over
      CHECK(ini["TestGroup"s]["IntProp"s] == "8");
   }

   SUBCASE("other contextual (plugin) props still persist at root")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      const std::filesystem::path iniPath = GetTestTmpDir() / "layered-store-plugin-root.ini";

      LayeredINIPropertyStore store(registry);
      store.AddSaveExcludedGroup("TableOption"s);
      store.SetIniPath(iniPath);
      store.Set(ids.pluginBool, 1);
      store.Save();

      mINI::INIStructure ini;
      REQUIRE(mINI::INIFile(iniPath).read(ini));
      REQUIRE(ini.has("Plugin.test"s)); // contextual, but not excluded: keeps saving globally
      CHECK(ini["Plugin.test"s]["PlugBool"s] == "1");
   }

   SUBCASE("child store still persists groups excluded by its parent")
   {
      PropertyRegistry registry;
      const auto ids = RegisterTestProps(registry);
      const std::filesystem::path parentPath = GetTestTmpDir() / "layered-tableopt-parent.ini";
      const std::filesystem::path childPath = GetTestTmpDir() / "layered-tableopt-child.ini";

      LayeredINIPropertyStore parent(registry);
      parent.AddSaveExcludedGroup("TableOption"s);
      parent.SetIniPath(parentPath);
      LayeredINIPropertyStore child(parent);
      child.SetIniPath(childPath);

      child.Set(ids.tableOptionInt, 9); // the per-table override path must still write
      child.Save(); // also saves the parent (root)

      mINI::INIStructure childIni;
      REQUIRE(mINI::INIFile(childPath).read(childIni));
      CHECK(childIni["TableOption"s]["OptInt"s] == "9");

      // Parent file may be absent entirely (nothing to save), or present without the section.
      mINI::INIStructure parentIni;
      if (mINI::INIFile(parentPath).read(parentIni))
         CHECK_FALSE(parentIni.has("TableOption"s));
   }
}
