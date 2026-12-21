// license:GPLv3+

#pragma once

#include <nlohmann/json.hpp>

#include "core/ieditable.h"
#include "utils/fileio.h"
#include "utils/PackInventory.h"

#include <algorithm>
#include <iterator>
#include <mutex>
#include <set>

// Support for the VPZ file format: a JSON based pack stored either as a folder or as a zip archive.
// The pack contains a manifest.json file, a table.json file, one json file per scene node in parts/,
// and assets (images, sounds, fonts, meshes) in their native (DCC) format, each with a sibling json
// file holding the asset metadata.
//
// Serialization reuses the IObjectReader/IObjectWriter based Save/Load code of PinTable and its parts.
// The FID (4 chars field id) to json property name mapping is context dependent: the same FID may have
// a different meaning (and therefore a different name) depending on the type of object being processed,
// so each object type has its own field map.
class JSONSerializer
{
public:
   // Node kinds are used to select the FID <-> property name map. Scene node kinds are the
   // ItemTypeEnum value of the part. Objects that do not correspond to an ItemTypeEnum use the
   // constants below.
   static constexpr int kDragPointNode = 0x100;
   static constexpr int kMaterialNode = 0x101;
   static constexpr int kRenderProbeNode = 0x102;
   static constexpr int kPinBinaryNode = 0x103;
   static constexpr int kTextureNode = 0x104;

   // Version of the VPZ pack file format (preliminary, no backward compatibility across versions)
   static constexpr int kFormatVersion = 1;

   // Write side of a pack (a folder or a zip archive). All paths are relative to the pack root
   // and use '/' separators.
   class Serializer
   {
   public:
      virtual ~Serializer() = default;
      virtual void AddTextFile(const std::filesystem::path& path, const std::string& content) = 0;
      virtual void AddBinaryFile(const std::filesystem::path& path, const std::vector<uint8_t>& data) = 0;
      // Flushes pending writes (zip footer,...); false when the pack could not be fully written
      virtual bool Finalize() { return !HasError(); }
      // True when a file could not be written
      virtual bool HasError() const { return false; }
      // Declares that the pack's existing file at path stays as it is: it could not be rewritten (e.g. a mesh failing to
      // export), so a save replacing the pack must not remove it
      virtual void KeepExisting(const std::filesystem::path&) { }
   };

   // Read side of a pack (a folder or a zip archive).
   class Deserializer
   {
   public:
      virtual ~Deserializer() = default;
      virtual bool Exists(const std::filesystem::path& path) const = 0;
      // All files of the pack, as paths relative to the pack root
      virtual std::vector<std::filesystem::path> ListFiles() const = 0;
      virtual bool ReadBinaryFile(const std::filesystem::path& path, std::vector<uint8_t>& data) const = 0;
      // Declares that a file which was read could not be used (invalid content): it is not consumed by the load
      virtual void MarkUnconsumed(const std::filesystem::path&) const { }
      bool ReadTextFile(const std::filesystem::path& path, std::string& content) const
      {
         std::vector<uint8_t> data;
         if (!ReadBinaryFile(path, data))
            return false;
         content.assign(reinterpret_cast<const char*>(data.data()), data.size());
         return true;
      }
   };

   // Decorates a deserializer, recording every file it successfully reads and the load does not reject: the files
   // a load actually consumes, which are the pack format files known to the session (see PackInventory). A rejected
   // file is not part of what the table will write back, so it must not become a deletion candidate of the next save
   class RecordingDeserializer final : public Deserializer
   {
   public:
      explicit RecordingDeserializer(const Deserializer& decorated)
         : m_decorated(decorated)
      {
      }
      bool Exists(const std::filesystem::path& path) const override { return m_decorated.Exists(path); }
      std::vector<std::filesystem::path> ListFiles() const override { return m_decorated.ListFiles(); }
      bool ReadBinaryFile(const std::filesystem::path& path, std::vector<uint8_t>& data) const override
      {
         if (!m_decorated.ReadBinaryFile(path, data))
            return false;
         // Parts of a pack load in parallel on a thread pool: the recording must be synchronized
         std::lock_guard lock(m_mutex);
         m_readFiles.insert(path.lexically_normal());
         return true;
      }
      void MarkUnconsumed(const std::filesystem::path& path) const override
      {
         std::lock_guard lock(m_mutex);
         m_rejectedFiles.insert(path.lexically_normal());
      }
      std::vector<std::filesystem::path> ReadFiles() const
      {
         std::lock_guard lock(m_mutex);
         std::vector<std::filesystem::path> files;
         std::ranges::copy_if(m_readFiles, std::back_inserter(files), [this](const std::filesystem::path& file) { return !m_rejectedFiles.contains(file); });
         return files;
      }

   private:
      const Deserializer& m_decorated;
      mutable std::mutex m_mutex;
      mutable std::set<std::filesystem::path> m_readFiles;
      mutable std::set<std::filesystem::path> m_rejectedFiles;
   };

   // Creates a pack writer: a folder serializer when path is an existing directory or has no
   // extension, a zip serializer otherwise (".vpz" extension expected). With replacePack and an inventory snapshot of the target
   // pack, the save is written to a sibling temporary folder then reconciled into the live pack file by file (never touching
   // unknown, kept or hidden content), report being filled with the outcome. Otherwise the saved items are written directly
   // into the folder, without deleting anything
   static std::unique_ptr<Serializer> CreateWriter(
      const std::filesystem::path& path, const bool replacePack, const PackInventory::Snapshot* snapshot = nullptr, PackSaveReport* report = nullptr);
   // Creates a pack reader: a folder deserializer for a directory, a zip deserializer for a file.
   static std::unique_ptr<Deserializer> CreateReader(const std::filesystem::path& path);

   // True when the path may be a VPZ pack (a directory, a path ending with a separator, or a ".vpz" file)
   static bool IsPack(const std::filesystem::path& path);

   // Scene node type name <-> ItemTypeEnum ("$type" property of the json files in parts/)
   static const char* GetPartTypeName(int itemType); // nullptr if not a scene node type
   static int GetPartTypeFromName(const string& name); // -1 if unknown

   // Makes a name usable as a (portable, case insensitive) file name
   static string SanitizeFileName(const string& name);

   // FID <-> json property name translation for a given node kind (nullptr / 0 when unmapped)
   static const char* GetFieldName(int nodeKind, int fieldId);
   static int GetFieldId(int nodeKind, const string& fieldName);
   // Node kind of the sub objects for a field (defaults to the parent kind)
   static int GetSubObjectKind(int parentKind, int fieldId);
   // True when the field is a list of repeated scalar records (e.g. collection item names)
   static bool IsRepeatableField(int nodeKind, int fieldId);
};

class JSONObjectWriter final : public IObjectWriter
{
public:
   explicit JSONObjectWriter(int nodeKind, JSONSerializer::Serializer* pack = nullptr);

   // The generated json document, with its fields canonically ordered (valid once the object has been fully written)
   const nlohmann::ordered_json& Json();

   bool HasError() const override { return m_hasError; }

   void BeginObject(int objectId, bool isArray, bool isSkippable) override;
   void WriteBool(int fieldId, bool value) override;
   void WriteInt(int fieldId, int value) override;
   void WriteUInt(int fieldId, unsigned int value) override;
   void WriteFloat(int fieldId, float value) override;
   void WriteString(int fieldId, const string& value) override;
   void WriteWideString(int fieldId, const wstring& value) override;
   void WriteVector2(int fieldId, const Vertex2D& value) override;
   void WriteVector3(int fieldId, const vec3& value) override;
   void WriteVector4(int fieldId, const vec4& value) override;
   void WriteScript(int fieldId, const string& value) override;
   void WriteFontDescriptor(int fieldId, const FontDesc& value) override;
   void WriteRaw(int fieldId, const void* pvalue, int size) override;
   void EndObject() override;

private:
   struct Scope
   {
      nlohmann::ordered_json* node;
      int nodeKind;
   };

   nlohmann::ordered_json m_root;
   std::vector<Scope> m_stack;
   const int m_nodeKind;
   JSONSerializer::Serializer* const m_pack;
   bool m_hasError = false;
};

class JSONObjectReader final : public IObjectReader
{
public:
   JSONObjectReader(const nlohmann::ordered_json& node, int nodeKind, const JSONSerializer::Deserializer* pack = nullptr, int fileVersion = 1090);

   bool HasError() const override { return m_hasError; }
   int GetVersion() const override { return m_fileVersion; }

   bool AsBool() override;
   int AsInt() override;
   unsigned int AsUInt() override;
   float AsFloat() override;
   string AsString() override;
   wstring AsWideString() override;
   Vertex2D AsVector2() override;
   vec3 AsVector3() override;
   vec4 AsVector4() override;
   string AsScript(bool isScriptProtected) override;
   FontDesc AsFontDescriptor() override;
   void AsRaw(void* pvalue, int size) override;
   void AsObject(const std::function<bool(int fieldTag, IObjectReader& fieldReader)>& processField, bool isSkippable = false) override;

private:
   const nlohmann::ordered_json& m_node;
   const int m_nodeKind;
   const JSONSerializer::Deserializer* const m_pack;
   const int m_fileVersion;
   mutable bool m_hasError = false;
};
