// license:GPLv3+

#include "core/stdafx.h"
#include "pintable.h"

#ifdef VPX_HAS_CRYPTOAPI
#include <wincrypt.h> // legacy VP8/VP9 script decryption
#endif

#include "audio/AudioPlayer.h"
#include "core/editablereg.h"
#include "core/resourceid.h"
#include "core/ScriptGlobalTable.h"
#include "core/TableAudit.h"
#include "core/TournamentFile.h"
#include "core/VPApp.h"
#include "core/vpversion.h"
#include "math/matrix.h"
#include "parts/ball.h"
#include "parts/bumper.h"
#include "parts/Collection.h"
#include "parts/decal.h"
#include "parts/dispreel.h"
#include "parts/flasher.h"
#include "parts/flipper.h"
#include "parts/gate.h"
#include "parts/hittarget.h"
#include "parts/kicker.h"
#include "parts/light.h"
#include "parts/PartGroup.h"
#include "parts/plunger.h"
#include "parts/primitive.h"
#include "parts/ramp.h"
#include "parts/rubber.h"
#include "parts/Sound.h"
#include "parts/spinner.h"
#include "parts/surface.h"
#include "parts/textbox.h"
#include "parts/timer.h"
#include "parts/trigger.h"
#include "physics/PhysicsEngine.h"
#include "renderer/Renderer.h"
#include "ThreadPool.h"
#include "tinyxml2/tinyxml2.h"
#include "ui/VPXFileFeedback.h"
#include "ui/live/LiveUI.h"
#include "ui/live/editor/ops/ReferenceImageOp.h"
#include "utils/BiffReader.h"
#include "utils/BiffWriter.h"
#include "utils/hash.h"
#include "utils/JSONSerializer.h"
#include "utils/objloader.h"
#include "utils/ushock_output.h"

#include <algorithm>
#include <fstream>
#include <sstream>


#define HASHLENGTH 16

constexpr unsigned char TABLE_KEY[] = "Visual Pinball";
//constexpr unsigned char PARAPHRASE_KEY[] = { 0xB4, 0x0B, 0xBE, 0x37, 0xC3, 0x0C, 0x8E, 0xA1, 0x5A, 0x05, 0xDF, 0x1B, 0x2D, 0x02, 0xEF, 0x8D };

#if defined(__clang__)
static inline std::from_chars_result my_from_chars(const char* first, const char* last, float &value)
{
   char* e;
   const float c = std::strtof(first, &e);
   if(first != e)
      value = c;

   std::from_chars_result result;
   result.ptr = nullptr; //!!
   result.ec = (first == e) ? std::errc::invalid_argument : std::errc{}; //!!
   return result;
}
static inline std::from_chars_result my_from_chars(const char* first, const char* last, int &value)
{
   return std::from_chars(first,last,value);
}
#else
#define my_from_chars std::from_chars
#endif

// The rendered camera derives from the table's view setups lazily: notify the renderer's
// views (if a game is running) that their layout is stale after a view setup / mode change
static void InvalidatePlayerViewLayout()
{
   if (g_pplayer != nullptr && g_pplayer->m_renderer != nullptr)
      g_pplayer->m_renderer->InvalidateLayout();
}

PinTable::PinTable()
   : m_settings(&(g_settingsService.GetAppSettings()))
{
   m_renderSolid = m_settings.GetEditor_RenderSolid();

   SetDefaultPhysics(false);

   m_PhysicsMaxLoops = m_settings.GetPlayer_PhysicsMaxLoops();

   UpdateCurrentBGSet();

   CComObject<ScriptGlobalTable>::CreateInstance(&m_psgt);
   m_psgt->AddRef();
   m_psgt->Init(this);
   m_scriptableNames.insert("debug"s); // Debug global object (for Debug.Print)
   for (const wstring &methodName : m_psgt->GetMethodNames()) // Add all global methods as reserved keywords
      m_scriptableNames.insert(lowerCase(MakeString(methodName)));

   UpdateGlobalDifficulty();

   m_tblAutoStart = m_settings.GetPlayer_Autostart() * 10;
   m_tblAutoStartRetry = m_settings.GetPlayer_AutostartRetry() * 10;
   m_tblAutoStartEnabled = m_settings.GetPlayer_asenable();

   m_tblNudgeRead = Vertex2D(0.f,0.f);
   m_tblNudgePlumb = Vertex2D(0.f,0.f);

   m_dummyMaterial = std::make_unique<Material>();
   m_dummyMaterial->m_cBase = g_settingsService.GetAppSettings().GetEditor_DefaultMaterialColor();
}

PinTable::~PinTable()
{
   m_textureMap.clear();
   m_materialMap.clear();
   m_lightMap.clear();
   m_renderprobeMap.clear();

   for (IEditable* edit : m_vedit)
      edit->Release();

   if (m_liveBaseTable == nullptr)
   { // Sounds, Fonts and images are owned by the editor's table, live table instances just use shallow copy, so don't release them
      for (size_t i = 0; i < m_vsound.size(); i++)
         delete m_vsound[i];

      for (size_t i = 0; i < m_vimage.size(); i++)
         delete m_vimage[i];

      for (size_t i = 0; i < m_vfont.size(); i++)
         delete m_vfont[i];
   }

   for (size_t i = 0; i < m_vliveimage.size(); i++)
      delete m_vliveimage[i];

   for (size_t i = 0; i < m_materials.size(); ++i)
      delete m_materials[i];

   for (size_t i = 0; i < m_vrenderprobe.size(); ++i)
      delete m_vrenderprobe[i];

   for (auto pcol : m_vcollection)
      pcol->Release();
   for (auto pcol : m_vremovedCollection)
      pcol->Release();

   m_psgt->Release();
   m_psgt = nullptr;

   if (m_liveBaseTable)
      m_liveBaseTable->Release();
}

void PinTable::ClearForOverwrite()
{
   for (size_t i = 0; i < m_materials.size(); ++i)
      delete m_materials[i];
   m_materials.clear();

   for (size_t i = 0; i < m_vrenderprobe.size(); i++)
      delete m_vrenderprobe[i];
   m_vrenderprobe.clear();
}

#define CLEAN_MATERIAL(pEditMaterial) \
{const ankerl::unordered_dense::map<string, Material*, StringHashFunctor, StringComparator>::const_iterator \
   it = m_materialMap.find(pEditMaterial); \
if (it == m_materialMap.end()) \
   pEditMaterial.clear();}

#define CLEAN_IMAGE(pEditImage) \
{const ankerl::unordered_dense::map<string, Texture*, StringHashFunctor, StringComparator>::const_iterator \
   it = m_textureMap.find(pEditImage); \
if (it == m_textureMap.end()) \
   pEditImage.clear();}

#define CLEAN_SURFACE(pEditSurface) \
{if (!pEditSurface.empty()) \
{ \
bool found = false; \
for (const auto item : m_vedit) \
{ \
    if (item->GetItemType() == eItemSurface || item->GetItemType() == eItemRamp) \
    { \
        if (StrCompareNoCase(item->GetIScriptable()->m_name, pEditSurface)) \
        { \
            found = true; \
            break; \
        } \
    } \
} \
if(!found) \
    pEditSurface.clear(); \
}}


// cleanup old bugs, i.e. currently buggy/non-existing material, image & surface names
// (also does the same for the <None> entries of droplists)
void PinTable::RemoveInvalidReferences()
{
   // set up the texture & material hashtables for faster access
   m_textureMap.clear();
   for (size_t i = 0; i < m_vimage.size(); i++)
       m_textureMap[m_vimage[i]->m_name] = m_vimage[i];
   m_materialMap.clear();
   for (size_t i = 0; i < m_materials.size(); i++)
       m_materialMap[m_materials[i]->m_name] = m_materials[i];

   for (auto pEdit : m_vedit)
   {
        if (pEdit == nullptr)
            continue;

        switch (pEdit->GetItemType())
        {
        case eItemPrimitive:
        {
            CLEAN_MATERIAL(((Primitive*)pEdit)->m_d.m_szMaterial);
            CLEAN_MATERIAL(((Primitive*)pEdit)->m_d.m_szPhysicsMaterial);
            CLEAN_IMAGE(((Primitive*)pEdit)->m_d.m_szImage);
            CLEAN_IMAGE(((Primitive*)pEdit)->m_d.m_szNormalMap);
            break;
        }
        case eItemRamp:
        {
            CLEAN_MATERIAL(((Ramp*)pEdit)->m_d.m_szMaterial);
            CLEAN_MATERIAL(((Ramp*)pEdit)->m_d.m_szPhysicsMaterial);
            CLEAN_IMAGE(((Ramp*)pEdit)->m_d.m_szImage);
            break;
        }
        case eItemSurface:
        {
            //CLEAN_MATERIAL(((Surface*)pEdit)->m_d.m_szMaterial);
            CLEAN_MATERIAL(((Surface*)pEdit)->m_d.m_szPhysicsMaterial);
            CLEAN_MATERIAL(((Surface*)pEdit)->m_d.m_szSideMaterial);
            CLEAN_MATERIAL(((Surface*)pEdit)->m_d.m_szTopMaterial);
            CLEAN_MATERIAL(((Surface*)pEdit)->m_d.m_szSlingShotMaterial);
            CLEAN_IMAGE(((Surface*)pEdit)->m_d.m_szImage);
            CLEAN_IMAGE(((Surface*)pEdit)->m_d.m_szSideImage);
            break;
        }
        case eItemDecal:
        {
            CLEAN_MATERIAL(((Decal*)pEdit)->m_d.m_szMaterial);
            //CLEAN_MATERIAL(((Decal*)pEdit)->m_d.m_szPhysicsMaterial);
            CLEAN_IMAGE(((Decal*)pEdit)->m_d.m_szImage);
            CLEAN_SURFACE(((Decal*)pEdit)->m_d.m_szSurface);
            break;
        }
        case eItemFlipper:
        {
            CLEAN_MATERIAL(((Flipper*)pEdit)->m_d.m_szMaterial);
            //CLEAN_MATERIAL(((Flipper*)pEdit)->m_d.m_szPhysicsMaterial);
            CLEAN_MATERIAL(((Flipper*)pEdit)->m_d.m_szRubberMaterial);
            CLEAN_IMAGE(((Flipper*)pEdit)->m_d.m_szImage);
            CLEAN_SURFACE(((Flipper*)pEdit)->m_d.m_szSurface);
            break;
        }
        case eItemHitTarget:
        {
            CLEAN_MATERIAL(((HitTarget*)pEdit)->m_d.m_szMaterial);
            CLEAN_MATERIAL(((HitTarget*)pEdit)->m_d.m_szPhysicsMaterial);
            CLEAN_IMAGE(((HitTarget*)pEdit)->m_d.m_szImage);
            break;
        }
        case eItemPlunger:
        {
            CLEAN_MATERIAL(((Plunger*)pEdit)->m_d.m_szMaterial);
            //CLEAN_MATERIAL(((Plunger*)pEdit)->m_d.m_szPhysicsMaterial);
            CLEAN_IMAGE(((Plunger*)pEdit)->m_d.m_szImage);
            CLEAN_SURFACE(((Plunger*)pEdit)->m_d.m_szSurface);
            break;
        }
        case eItemSpinner:
        {
            CLEAN_MATERIAL(((Spinner*)pEdit)->m_d.m_szMaterial);
            //CLEAN_MATERIAL(((Spinner*)pEdit)->m_d.m_szPhysicsMaterial);
            CLEAN_IMAGE(((Spinner*)pEdit)->m_d.m_szImage);
            CLEAN_SURFACE(((Spinner*)pEdit)->m_d.m_szSurface);
            break;
        }
        case eItemRubber:
        {
            CLEAN_MATERIAL(((Rubber*)pEdit)->m_d.m_szMaterial);
            CLEAN_MATERIAL(((Rubber*)pEdit)->m_d.m_szPhysicsMaterial);
            CLEAN_IMAGE(((Rubber*)pEdit)->m_d.m_szImage);
            break;
        }
        case eItemBumper:
        {
            //CLEAN_MATERIAL(((Bumper*)pEdit)->m_d.m_szMaterial);
            //CLEAN_MATERIAL(((Bumper*)pEdit)->m_d.m_szPhysicsMaterial);
            CLEAN_MATERIAL(((Bumper*)pEdit)->m_d.m_szCapMaterial);
            CLEAN_MATERIAL(((Bumper*)pEdit)->m_d.m_szBaseMaterial);
            CLEAN_MATERIAL(((Bumper*)pEdit)->m_d.m_szSkirtMaterial);
            CLEAN_MATERIAL(((Bumper*)pEdit)->m_d.m_szRingMaterial);
            CLEAN_SURFACE(((Bumper*)pEdit)->m_d.m_szSurface);
            break;
        }
        case eItemKicker:
        {
            CLEAN_MATERIAL(((Kicker*)pEdit)->m_d.m_szMaterial);
            //CLEAN_MATERIAL(((Kicker*)pEdit)->m_d.m_szPhysicsMaterial);
            CLEAN_SURFACE(((Kicker*)pEdit)->m_d.m_szSurface);
            break;
        }
        case eItemTrigger:
        {
            CLEAN_MATERIAL(((Trigger*)pEdit)->m_d.m_szMaterial);
            //CLEAN_MATERIAL(((Trigger*)pEdit)->m_d.m_szPhysicsMaterial);
            CLEAN_SURFACE(((Trigger*)pEdit)->m_d.m_szSurface);
            break;
        }
        case eItemDispReel:
        {
            CLEAN_IMAGE(((DispReel*)pEdit)->m_d.m_szImage);
            break;
        }
        case eItemFlasher:
        {
            CLEAN_IMAGE(((Flasher*)pEdit)->m_d.m_szImageA);
            CLEAN_IMAGE(((Flasher*)pEdit)->m_d.m_szImageB);
            break;
        }
        case eItemLight:
        {
            CLEAN_IMAGE(((Light*)pEdit)->m_d.m_szImage);
            CLEAN_SURFACE(((Light*)pEdit)->m_d.m_szSurface);
            break;
        }
        case eItemGate:
        {
            CLEAN_SURFACE(((Gate*)pEdit)->m_d.m_szSurface);
            break;
        }
        default:
        {
            break;
        }
        }
   }

   m_textureMap.clear();
   m_materialMap.clear();
}

void PinTable::AddPart(IEditable *const part)
{
   assert(std::ranges::find(m_vedit, part) == m_vedit.end());
   assert(part->m_ptable == nullptr);
   part->AddRef();
   part->m_ptable = this;
   m_vedit.push_back(part);
   if (m_tableEditor)
      m_tableEditor->OnPartAdded(part);
   if (auto scriptable = part->GetIScriptable(); scriptable)
   {
      assert(!scriptable->m_name.empty());
      const auto id = lowerCase(scriptable->m_name);
      assert(m_scriptableNames.find(id) == m_scriptableNames.end());
      m_scriptableNames.insert(id);
      if (m_tableEditor)
         m_tableEditor->OnScriptableAdded(scriptable, false);
   }
}

void PinTable::RemovePart(IEditable *const part)
{
   auto it2 = std::ranges::find(m_vedit, part);
   assert(it2 != m_vedit.end());
   assert(part->m_ptable == this);
   m_vedit.erase(it2);
   if (m_tableEditor)
      m_tableEditor->OnPartRemoved(part);
   if (auto scriptable = part->GetIScriptable(); scriptable)
   {
      assert(!scriptable->m_name.empty());
      auto it = m_scriptableNames.find(lowerCase(scriptable->m_name));
      assert(it != m_scriptableNames.end());
      m_scriptableNames.erase(it);
      if (m_tableEditor)
         m_tableEditor->OnScriptableRemoved(scriptable);
   }
   part->m_ptable = nullptr;
   part->Release();
}

void PinTable::RenamePart(IEditable *const part, const string& newName)
{
   auto scriptable = part->GetIScriptable();
   assert(scriptable);
   assert(!scriptable->m_name.empty());
   assert(HasRegisteredName(part));
   auto it = m_scriptableNames.find(lowerCase(scriptable->m_name));
   assert(it != m_scriptableNames.end());
   m_scriptableNames.erase(it);
   const auto id = lowerCase(newName);
   assert(m_scriptableNames.find(id) == m_scriptableNames.end());
   m_scriptableNames.insert(id);
   if (m_tableEditor)
      m_tableEditor->OnScriptableRenamed(scriptable, newName); // Before the rename, as the code view finds the item by its current name
   scriptable->m_name = newName;
}

void PinTable::MovePartToFront(IEditable* part)
{
   RemoveFromVectorSingle(m_vedit, part);
   m_vedit.push_back(part);
   SetDirtyDraw();
}

void PinTable::MovePartToBack(IEditable* part)
{
   RemoveFromVectorSingle(m_vedit, part);
   m_vedit.insert(m_vedit.begin(), part);
   SetDirtyDraw();
}

void PinTable::ReorderParts(const vector<IEditable *> &orderedParts)
{
   if (!orderedParts.empty())
   {
      SetNonUndoableDirty(SaveDirtyState::Dirty);
      for (int i = (int)orderedParts.size() - 1; i >= 0; i--)
         RemoveFromVectorSingle(m_vedit, orderedParts[i]);

      for (int i = (int)orderedParts.size() - 1; i >= 0; i--)
      {
         if (FindIndexOf(m_vedit, orderedParts[i]) != -1)
            continue; // Already re-added: the list may contain multiple selects of a part (part and sub parts)
         m_vedit.push_back(orderedParts[i]);
      }
   }
}

void PinTable::AddCollection(CComObject<Collection> *collection)
{
   const auto id = lowerCase(collection->m_name);
   assert(m_scriptableNames.find(id) == m_scriptableNames.end());
   collection->AddRef();
   m_vcollection.push_back(collection);
   m_scriptableNames.insert(id);
   if (m_tableEditor)
      m_tableEditor->OnScriptableAdded((IScriptable *)collection, false);
}

void PinTable::RemoveCollection(CComObject<Collection> *collection)
{
   auto it = m_scriptableNames.find(lowerCase(collection->m_name));
   assert(it != m_scriptableNames.end());
   m_scriptableNames.erase(it);
   if (m_tableEditor)
      m_tableEditor->OnScriptableRemoved((IScriptable *)collection);
   const int idx = FindIndexOf(m_vcollection, collection);
   assert(idx != -1);
   if (idx != -1)
      m_vcollection.erase(m_vcollection.begin() + idx);
   SetCollectionContent(collection, {}); // Drop the members' cross references to the removed collection
   // Deleted parts held by undo records may still refer to it (see Undelete): keep it alive until the table is released
   m_vremovedCollection.push_back(collection);
}

void PinTable::RenameCollection(Collection *collection, const string &newName)
{
   assert(!collection->m_name.empty());
   auto it = m_scriptableNames.find(lowerCase(collection->m_name));
   assert(it != m_scriptableNames.end());
   m_scriptableNames.erase(it);
   const auto id = lowerCase(newName);
   assert(m_scriptableNames.find(id) == m_scriptableNames.end());
   m_scriptableNames.insert(id);
   if (m_tableEditor)
      m_tableEditor->OnScriptableRenamed(collection, newName); // Before the rename, as the code view finds the item by its current name
   collection->m_name = newName;
}

bool PinTable::IsNameUnique(const string &name) const
{return m_scriptableNames.find(lowerCase(name)) == m_scriptableNames.end(); }

void PinTable::GetUniqueName(const ItemTypeEnum type, string &uniqueName) const
{
   UINT strID;
   switch (type)
   {
   case eItemTable: strID = IDS_TABLE; break;
   case eItemLightCenter: strID = IDS_TB_LIGHT; break;
   case eItemDragPoint: strID = IDS_CONTROLPOINT; break;
   default: strID = EditableRegistry::GetTypeNameStringID(type); break;
   }
   uniqueName = GetUniqueName(MakeString(LocalStringW(strID).m_buffer));
}

string PinTable::GetUniqueName(const string &root) const
{
   // Root and 3 digit suffix must fit the name limit (MAXNAMEBUFFER - 1 UTF-16 units)
   const string base = TruncateToUTF16Length(root, MAXNAMEBUFFER - 4);
   int suffix = 1;
   string name;
   do
   {
      name = base + std::format("{:03d}", suffix);
      suffix++;
   } while (!IsNameUnique(name) && suffix < 1000);
   return name;
}

void PinTable::SetDirtyDraw()
{
   if (g_pplayer == nullptr && m_tableEditor != nullptr)
      m_tableEditor->Redraw();
}

bool PinTable::IsPlayerSessionObject(const IEditable *part) const
{
   if (g_pplayer == nullptr || g_pplayer->m_ptable != this)
      return false;
   return part == g_pplayer->m_implicitPlayfieldMesh || part == g_pplayer->m_implicitVRBackglass || (part->GetItemType() == eItemBall && static_cast<const Ball *>(part)->m_runtimeBall);
}

string PinTable::GetFileDisplayName() const
{
   if (m_filename.empty())
      return m_title;
   const std::filesystem::path filename = m_filename.has_filename() ? m_filename.filename() : m_filename.parent_path().filename();
   string displayName = PathToUTF8(filename);
   if (m_title.ends_with(" [READ ONLY]"sv))
      displayName += " [READ ONLY]";
   return displayName;
}

const string &PinTable::GetScript() const
{
   if (m_pendingScriptEdits != nullptr)
      m_pendingScriptEdits->WritePendingScriptEdits();
   return m_script;
}

bool PinTable::SetScript(string script)
{
   static std::atomic<uint64_t> s_lastRevision = 0;
   if (script == m_script)
      return false;
   m_script = std::move(script);
   m_scriptRevision = ++s_lastRevision;
   return true;
}

PinTable* PinTable::CopyForPlay() const
{
   const PinTable * const src = this;
   CComObject<PinTable> *live_table;
   CComObject<PinTable>::CreateInstance(&live_table);
   live_table->AddRef();
   live_table->m_liveBaseTable = const_cast<PinTable*>(this);
   const_cast<PinTable *>(this)->AddRef(); // as the live table holds a reference on this

   CComObject<PinTable> *dst = live_table;

   dst->m_original_table_script = src->m_original_table_script;
   dst->m_external_script_name = src->m_external_script_name;
   dst->m_external_script_bom = src->m_external_script_bom;
   dst->m_external_script_cp1252 = src->m_external_script_cp1252;
   dst->SetScript(src->GetScript());

   dst->GetSettings().SetIniPath(src->GetSettings().GetIniPath());
   dst->GetSettings().Load(src->GetSettings());

   dst->m_title = src->m_title;
   dst->m_filename = src->m_filename;
   dst->m_tableName = src->m_tableName;
   dst->m_author = src->m_author;
   dst->m_version = src->m_version;
   dst->m_releaseDate = src->m_releaseDate;
   dst->m_authorEMail = src->m_authorEMail;
   dst->m_webSite = src->m_webSite;
   dst->m_blurb = src->m_blurb;
   dst->m_description = src->m_description;
   dst->m_rules = src->m_rules;
   dst->m_screenShot = src->m_screenShot;
   dst->m_dateSaved = src->m_dateSaved;
   dst->m_numTimesSaved = src->m_numTimesSaved;
   dst->m_customInfo = src->m_customInfo;
   dst->m_tablelocked = src->m_tablelocked; // Played locked tables stay locked (no edition, no debugger, tournament mode)

   dst->m_left = src->m_left;
   dst->m_top = src->m_top;
   dst->m_right = src->m_right;
   dst->m_bottom = src->m_bottom;
   dst->m_overridePhysics = src->m_overridePhysics;
   dst->m_physicProfile = src->m_physicProfile;
   dst->m_overridePhysicsFlipper = src->m_overridePhysicsFlipper;
   dst->m_Gravity = src->m_Gravity;
   dst->m_friction = src->m_friction;
   dst->m_elasticity = src->m_elasticity;
   dst->m_elasticityFalloff = src->m_elasticityFalloff;
   dst->m_scatter = src->m_scatter;
   dst->m_defaultScatter = src->m_defaultScatter;
   dst->m_nudgeTime = src->m_nudgeTime;
   dst->m_PhysicsMaxLoops = src->m_PhysicsMaxLoops;
   dst->m_renderEMReels = src->m_renderEMReels;
   dst->m_renderDecals = src->m_renderDecals;
   dst->m_angletiltMax = src->m_angletiltMax;
   dst->m_angletiltMin = src->m_angletiltMin;
   dst->m_image = src->m_image;
   dst->m_ImageBackdropNightDay = src->m_ImageBackdropNightDay;
   dst->m_imageColorGrade = src->m_imageColorGrade;
   dst->m_ballImage = src->m_ballImage;
   dst->m_ballSphericalMapping = src->m_ballSphericalMapping;
   dst->m_ballImageDecal = src->m_ballImageDecal;
   dst->m_envImage = src->m_envImage;
   dst->m_notesText = src->m_notesText;
   dst->m_screenShot = src->m_screenShot;
   dst->m_glassBottomHeight = src->m_glassBottomHeight;
   dst->m_glassTopHeight = src->m_glassTopHeight;
   dst->m_sceneLayout = src->m_sceneLayout;
   dst->m_sceneLayout.SetTable(dst); // The layout keeps its setup but must point at the copy
   dst->m_playfieldMaterial = src->m_playfieldMaterial;
   dst->m_colorbackdrop = src->m_colorbackdrop;
   dst->m_difficulty = src->m_difficulty;
   dst->UpdateGlobalDifficulty(); // Its settings and lock are copied above
   dst->m_loadedFileChecksum = src->m_loadedFileChecksum;
   dst->m_lightAmbient = src->m_lightAmbient;
   dst->m_lightHeight = src->m_lightHeight;
   dst->m_lightRange = src->m_lightRange;
   dst->m_lightEmissionScale = src->m_lightEmissionScale;
   dst->m_envEmissionScale = src->m_envEmissionScale;
   dst->m_globalEmissionScale = src->m_globalEmissionScale;
   dst->m_AOScale = src->m_AOScale;
   dst->m_SSRScale = src->m_SSRScale;
   dst->m_TableSoundVolume = src->m_TableSoundVolume;
   dst->m_TableMusicVolume = src->m_TableMusicVolume;
   dst->m_playfieldReflectionStrength = src->m_playfieldReflectionStrength;
   dst->m_BallDecalMode = src->m_BallDecalMode;
   dst->m_ballPlayfieldReflectionStrength = src->m_ballPlayfieldReflectionStrength;
   dst->m_defaultBulbIntensityScaleOnBall = src->m_defaultBulbIntensityScaleOnBall;
   dst->m_enableAO = src->m_enableAO;
   dst->m_enableSSR = src->m_enableSSR;
   dst->m_toneMapper = src->m_toneMapper;
   dst->m_exposure = src->m_exposure;
   dst->m_bloom_strength = src->m_bloom_strength;
   dst->m_name = src->m_name;

   dst->m_Light[0].emission = src->m_Light[0].emission;

   dst->m_isFSSViewModeEnabled = src->m_isFSSViewModeEnabled;
   dst->m_viewModeOverride = src->m_viewModeOverride;
   dst->UpdateCurrentBGSet();
   for (int i = 0; i < static_cast<int>(ViewSetupID::Count); i++)
   {
      dst->mViewSetups[i] = src->mViewSetups[i];
      dst->m_BG_image[i] = src->m_BG_image[i];
   }
   dst->m_materials.reserve(src->m_materials.size() + dst->m_materials.size());
   for (Material* srcMat : src->m_materials)
   {
      Material *mat = new Material(srcMat);
      dst->m_materials.push_back(mat);
      dst->m_startupToLive[srcMat] = mat;
      dst->m_liveToStartup[mat] = srcMat;
   }

   // Don't perform deep copy for these parts that can't be modified by the script
   dst->m_vimage.reserve(src->m_vimage.size() + dst->m_vimage.size());
   for (Texture* texture : src->m_vimage)
      dst->m_vimage.push_back(texture);
   dst->m_vsound.reserve(src->m_vsound.size() + dst->m_vsound.size());
   for (VPX::Sound* sound : src->m_vsound)
      dst->m_vsound.push_back(sound);
   dst->m_vfont.reserve(src->m_vfont.size() + dst->m_vfont.size());
   for (PinFont* font : src->m_vfont)
      dst->m_vfont.push_back(font);

   PLOGI << "Duplicating parts for live instance"; // For profiling
   // All the parts are copied before attaching each copy to the copy of its group: a part may come before its group in m_vedit
   // (groups are only moved first on load and save, a new group is appended, and nested groups are not ordered by depth)
   vector<std::pair<IEditable *, IEditable *>> copies; // Startup part, live copy, in the startup order
   copies.reserve(src->m_vedit.size());
   for (IEditable* const editable : src->m_vedit)
   {
      // Player session objects are recreated by the live session (copying the implicit playfield mesh would hide the real playfield)
      if (src->IsPlayerSessionObject(editable))
         continue;
      IEditable* const edit_dst = editable->CopyForPlay();
      copies.emplace_back(editable, edit_dst);
      dst->m_startupToLive[editable] = edit_dst;
      dst->m_liveToStartup[edit_dst] = editable;
   }
   for (const auto& [editable, edit_dst] : copies)
   {
      if (editable->GetPartGroup())
      {
         PartGroup *dstParent = static_cast<PartGroup *>(dst->GetLiveFromStartup<IEditable>(editable->GetPartGroup()));
         assert(dstParent != nullptr);
         edit_dst->SetPartGroup(dstParent);
      }
      live_table->AddPart(edit_dst);
   }

   PLOGI << "Duplicating collections"; // For profiling
   live_table->m_vcollection.reserve(m_vcollection.size() + live_table->m_vcollection.size());
   for (auto srccol : m_vcollection)
   {
      CComObject<Collection> *pcol;
      CComObject<Collection>::CreateInstance(&pcol);
      pcol->AddRef();
      pcol->m_name = srccol->m_name;
      pcol->m_fireEvents = srccol->m_fireEvents;
      pcol->m_stopSingleEvents = srccol->m_stopSingleEvents;
      pcol->m_groupElements = srccol->m_groupElements;
      for (IEditable *const ed : srccol->GetParts())
      {
         if (dst->m_startupToLive.find(ed) != dst->m_startupToLive.end())
         {
            auto edit_item = (IEditable *)dst->m_startupToLive[ed];
            edit_item->m_vCollection.push_back(pcol);
            edit_item->m_viCollection.push_back(static_cast<int>(pcol->GetParts().size()));
            pcol->AddPart(edit_item);
         }
      }
      live_table->AddCollection(pcol);
      dst->m_startupToLive[srccol] = pcol;
      dst->m_liveToStartup[pcol] = srccol;
   }

   if (live_table->m_tableEditor)
   {
      live_table->m_tableEditor->OnScriptableAdded(live_table, false);
      live_table->m_tableEditor->OnScriptableAdded(live_table->m_psgt, true);
   }

   live_table->m_vrenderprobe.reserve(m_vrenderprobe.size() + live_table->m_vrenderprobe.size());
   for (size_t i = 0; i < m_vrenderprobe.size(); i++)
   {
      RenderProbe *rp = new RenderProbe();
      rp->SetRoughness(m_vrenderprobe[i]->GetRoughness());
      rp->SetType(m_vrenderprobe[i]->GetType());
      rp->SetName(m_vrenderprobe[i]->GetName());
      rp->SetReflectionMode(m_vrenderprobe[i]->GetReflectionMode());
      vec4 plane;
      m_vrenderprobe[i]->GetReflectionPlane(plane);
      rp->SetReflectionPlane(plane);
      rp->SetReflectionNoLightmaps(m_vrenderprobe[i]->GetReflectionNoLightmaps());
      live_table->m_vrenderprobe.push_back(rp);
      dst->m_startupToLive[m_vrenderprobe[i]] = rp;
      dst->m_liveToStartup[rp] = m_vrenderprobe[i];
   }

   return live_table;
}

void PinTable::SetupLookUpTables(bool isPlaying)
{
   m_textureMap.clear();
   m_materialMap.clear();
   m_lightMap.clear();
   m_renderprobeMap.clear();
   if (isPlaying)
   {
      // set up the texture & material hashtables for faster access
      for (size_t i = 0; i < m_vimage.size(); i++)
         m_textureMap[m_vimage[i]->m_name] = m_vimage[i];
      for (size_t i = 0; i < m_materials.size(); i++)
         m_materialMap[m_materials[i]->m_name] = m_materials[i];
      for (auto pe : m_vedit)
         if (pe->GetItemType() == ItemTypeEnum::eItemLight)
            m_lightMap[pe->GetName()] = (Light *)pe;
      for (size_t i = 0; i < m_vrenderprobe.size(); i++)
         m_renderprobeMap[m_vrenderprobe[i]->GetName()] = m_vrenderprobe[i];
   }
}

namespace
{
// Sets PinTable::m_savingActive for its scope, cleared on every return path
class SavingScope final
{
public:
   explicit SavingScope(std::atomic<bool> &flag) : m_flag(flag) { m_flag = true; }
   ~SavingScope() { m_flag = false; }
   SavingScope(const SavingScope &) = delete;
   SavingScope &operator=(const SavingScope &) = delete;

private:
   std::atomic<bool> &m_flag;
};
}

HRESULT PinTable::SaveAs(const std::filesystem::path &target, VPXFileFeedback &feedback)
{
   PrepareSave();
   std::filesystem::path savedPath;
   const HRESULT hr = WriteTableFile(target, feedback, savedPath);
   if (SUCCEEDED(hr))
      OnSaved(savedPath);
   return hr;
}

void PinTable::PrepareSave()
{
   // Snapshot the pack inventory now (UI thread): the save itself may run on a worker thread
   if (m_packInventory)
      m_packSaveSnapshot = m_packInventory->TakeSnapshot();
   else
      m_packSaveSnapshot.reset();
   RemoveInvalidReferences();
   // Match the in-memory order to the saved one (part groups first, see SaveToStorage)
   std::ranges::stable_partition(m_vedit.begin(), m_vedit.end(), [](IEditable *p) { return p->GetItemType() == ItemTypeEnum::eItemPartGroup; });
   m_numTimesSaved++;
}

HRESULT PinTable::WriteTableFile(const std::filesystem::path &target, VPXFileFeedback &feedback, std::filesystem::path &savedPath)
{
   // VPZ packs (zip archive or folder) are saved through the JSON serializer instead of the VPX writer
   if (JSONSerializer::IsPack(target))
   {
      // A trailing separator only marks a folder pack: the table file is named without it
      savedPath = target.has_filename() ? target : target.parent_path();
      const HRESULT hr = SaveToJSON(target, feedback);
      if (FAILED(hr))
         ShowError(LocalString(IDS_SAVEERROR).m_szbuffer);
      return hr;
   }

   // Tables are saved in the VPX format, so a legacy .vpt table is saved to a .vpx file, and any other name gets the .vpx extension appended,
   // keeping a dotted name like 'table 1.5' whole (keeping the case of an existing .vpx extension, as changing it would write another file
   // on case sensitive file systems)
   std::filesystem::path vpxPath = target;
   if (const string extension = lowerCase(PathToUTF8(vpxPath.extension())); extension == ".vpt")
      vpxPath.replace_extension(".vpx");
   else if (extension != ".vpx")
      vpxPath += ".vpx";

   InMemStructuredStorage storage;
   HRESULT hr = SaveToStorage(&storage, feedback);
   if (SUCCEEDED(hr))
   {
      // Write to a temporary file first, so that a failed save (disk full,...) does not destroy the existing table file
      std::filesystem::path tmpPath = vpxPath;
      tmpPath += ".tmp";
      bool written = false;
      {
         POLE::Storage fileStorage(POLE::PathToFilename(tmpPath).c_str());
         if (fileStorage.open(true, true, true) && fileStorage.result() == POLE::Storage::Ok)
         {
            written = storage.WriteToStorage(fileStorage);
            fileStorage.close();
            written &= !fileStorage.hasWriteError();
         }
      }
      if (!written)
      {
         PLOGE << "Failed to save table to " << vpxPath;
         std::error_code ec;
         std::filesystem::remove(tmpPath, ec);
      }
      else
         written = ReplaceFileWith(vpxPath, tmpPath);
      if (!written)
      {
         ShowError(LocalString(IDS_SAVEERROR).m_szbuffer);
         hr = E_FAIL;
      }
   }

   if (SUCCEEDED(hr))
      savedPath = vpxPath;
   return hr;
}

void PinTable::OnSaved(const std::filesystem::path &savedPath)
{
   if (m_tableEditor)
      m_tableEditor->SetCleanPoint(SaveDirtyState::Clean);
   SetDirtyScript(SaveDirtyState::Clean); // The Win32 code view does this too, other frontends edit the script directly
   SetNonUndoableDirty(SaveDirtyState::Clean);

   // A legacy .vpt table, or a name without the .vpx extension, was saved as .vpx: from now on, the table is this file
   if (savedPath != m_filename)
   {
      m_filename = savedPath;
      m_title = TitleFromFilename(m_filename);
   }

   // A table saved locked may be played in tournament mode (see LoadGameFromFilename)
   m_loadedFileChecksum.reset();
   if (IsLocked())
      if (unsigned int checksum; VPX::TournamentFile::TableChecksum(m_filename, checksum))
         m_loadedFileChecksum = checksum;

   // The written files are the new deletion authority of the pack. On 'Save As' to another folder, the inventory follows
   // the table (the classifications traveled with the saved sidecar); a zip save ends the folder pack session
   if (!m_packSaveReport.writtenFiles.empty() && JSONSerializer::IsPack(savedPath) && std::filesystem::is_directory(savedPath))
   {
      const bool samePack = m_packInventory && SameFolder(m_packInventory->Root(), savedPath);
      if (!samePack)
      {
         m_packInventory = std::make_unique<PackInventory>(savedPath);
         m_packInventory->LoadSidecar();
      }
      m_packInventory->SetFormatFiles(m_packSaveReport.writtenFiles);
      m_packInventory->SaveSidecar();
   }
   else if (m_packInventory && !std::filesystem::is_directory(savedPath) && JSONSerializer::IsPack(savedPath))
      m_packInventory.reset();

   // Save user custom settings file (if any) along the table file, only once saved (a failed 'Save As' must not leave an orphan settings file)
   // Force saving as we may have upgraded the table version (from pre 10.8 to 10.8) or changed the file path
   m_settings.SetModified(true);
   m_settings.SetIniPath(GetSettingsFileName());
   m_settings.Save();
}

HRESULT PinTable::SaveToStorage(InMemStructuredStorage *pstgRoot, VPXFileFeedback &feedback)
{
   const SavingScope savingScope(m_savingActive);

   // Hashing (to ensure file integrity)
   TableHash hash;
   hash.Update(TABLE_KEY, 14);

   const int ctotalitems = (int)(m_vedit.size() + m_vsound.size() + m_vimage.size() + m_vfont.size() + m_vcollection.size());
   int csaveditems = 0;

   feedback.SetLength(ctotalitems);

   HRESULT hr = S_OK;

   //first save our own data
   InMemStream *const pstmGame = pstgRoot->CreateStream("GameStg/GameData"s);

   InMemStream *pstmItem = pstgRoot->CreateStream("GameStg/Version"s);
   int version = CURRENT_FILE_FORMAT_VERSION;
   hash.Update(&version, sizeof(version));
   pstmItem->Write(&version, sizeof(version));

   SaveInfo(pstgRoot, &hash);

   pstmItem = pstgRoot->CreateStream("GameStg/CustomInfoTags"s);
   SaveCustomInfo(pstgRoot, pstmItem, &hash);

   BiffWriter writer(pstmGame, &hash);
   Save(writer, false);
   if (!writer.HasError())
   {
      // PartGroups are saved ahead of the objects they contain (on a copy: the save may run on a worker thread and must not change the table)
      vector<IEditable *> parts = m_vedit;
      std::ranges::stable_partition(parts.begin(), parts.end(), [](IEditable *p) { return p->GetItemType() == ItemTypeEnum::eItemPartGroup; });
      int itemIndex = 0;
      for (IEditable *const piedit : parts)
      {
         if (IsPlayerSessionObject(piedit)) // Saving from a live session: session objects are not part of the table
            continue;
         pstmItem = pstgRoot->CreateStream(std::format("GameStg/GameItem{}", itemIndex++));

         const ItemTypeEnum type = piedit->GetItemType();
         pstmItem->Write(&type, sizeof(int));
         BiffWriter writer(pstmItem, nullptr);
         piedit->Save(writer, false);

         csaveditems++;
         feedback.SetProgress(csaveditems);
      }

      for (size_t i = 0; i < m_vsound.size(); i++)
      {
         pstmItem = pstgRoot->CreateStream(std::format("GameStg/Sound{}", i));
         m_vsound[i]->SaveToStream(pstmItem);

         csaveditems++;
         feedback.SetProgress(csaveditems);
      }

      for (size_t i = 0; i < m_vimage.size(); i++)
      {
         pstmItem = pstgRoot->CreateStream(std::format("GameStg/Image{}", i));
         BiffWriter imageWriter(pstmItem, nullptr);
         m_vimage[i]->Save(imageWriter, this);

         csaveditems++;
         feedback.SetProgress(csaveditems);
      }

      for (size_t i = 0; i < m_vfont.size(); i++)
      {
         pstmItem = pstgRoot->CreateStream(std::format("GameStg/Font{}", i));
         BiffWriter writer(pstmItem, nullptr);
         m_vfont[i]->Save(writer);

         csaveditems++;
         feedback.SetProgress(csaveditems);
      }

      int i = 0;
      for (auto pcol : m_vcollection)
      {
         pstmItem = pstgRoot->CreateStream(std::format("GameStg/Collection{}", i++));
         BiffWriter writer(pstmItem, &hash);
         pcol->Save(writer, false);

         csaveditems++;
         feedback.SetProgress(csaveditems);
      }
   }
   else
   {
      hr = E_FAIL;
      ShowError(LocalString(IDS_SAVEERROR).m_szbuffer);
   }

   // Authentication block
   uint8_t hashval[MD2::DIGEST_SIZE];
   if (!hash.Finish(hashval))
   {
      // Finish() has already reported this. Refuse to write a table we cannot vouch for.
      return E_FAIL;
   }

   pstmItem = pstgRoot->CreateStream("GameStg/MAC"s);
   pstmItem->Write(hashval, sizeof(hashval));
   // End Authentication block

   return hr;
}

HRESULT PinTable::WriteInfoValue(InMemStructuredStorage *pstg, const string &name, const string &szValue, TableHash *const hash)
{
   if (szValue.empty())
      return S_OK;

   InMemStream *const pstm = pstg->CreateStream("TableInfo/" + name);

   BiffWriter writer(pstm, hash);
   const wstring wzT = MakeWString(szValue);

#if (WCHAR_T_SIZE == 4) // Linux, macOS
   const std::u16string wzT_utf16 = utf32_to_utf16(wzT);
   writer.WriteBytes(wzT_utf16.c_str(), wzT_utf16.length() * 2);
#else // Windows
   writer.WriteBytes(wzT.c_str(), wzT.length() * sizeof(WCHAR));
#endif

   return S_OK;
}


HRESULT PinTable::SaveInfo(InMemStructuredStorage *pstg, TableHash *const hash)
{
   WriteInfoValue(pstg, "TableName"s, m_tableName, hash);
   WriteInfoValue(pstg, "AuthorName"s, m_author, hash);
   WriteInfoValue(pstg, "TableVersion"s, m_version, hash);
   WriteInfoValue(pstg, "ReleaseDate"s, m_releaseDate, hash);
   WriteInfoValue(pstg, "AuthorEmail"s, m_authorEMail, hash);
   WriteInfoValue(pstg, "AuthorWebSite"s, m_webSite, hash);
   WriteInfoValue(pstg, "TableBlurb"s, m_blurb, hash);
   WriteInfoValue(pstg, "TableDescription"s, m_description, hash);
   WriteInfoValue(pstg, "TableRules"s, m_rules, hash);
   time_t hour_machine;
   time(&hour_machine);
   tm local_hour;
   localtime_s(&local_hour, &hour_machine);
   char buffer[256];
   asctime_s(buffer, std::size(buffer), &local_hour);
   buffer[strnlen_s(buffer,std::size(buffer))-1] = '\0'; // remove line break
   WriteInfoValue(pstg, "TableSaveDate"s, buffer, nullptr);
   WriteInfoValue(pstg, "TableSaveRev"s, std::to_string(m_numTimesSaved), nullptr); // Incremented by PrepareSave (or the Win32 AutoSave)

   Texture * const pin = GetImage(m_screenShot);
   if (pin)
   {
      InMemStream *const pstm = pstg->CreateStream("TableInfo/Screenshot"s);
      BiffWriter writer(pstm, hash);
      writer.WriteBytes(pin->GetFileRaw(), pin->GetFileSize());
   }

   return S_OK;
}


HRESULT PinTable::SaveCustomInfo(InMemStructuredStorage *pstg, InMemStream *pstmTags, TableHash *const hash)
{
   BiffWriter writer(pstmTags, hash);
   for (const auto &info : m_customInfo)
      writer.WriteString(FID(CUST), info.first);
   writer.EndObject();

   for (const auto &[tag, content] : m_customInfo)
      WriteInfoValue(pstg, tag, content, hash);

   return S_OK;
}


void PinTable::ReadInfoValue(POLE::Storage &storage, const std::string &name, string &output, TableHash *const hash)
{
   if (!storage.exists(name))
      return;

   POLE::Stream versionStream(&storage, name);
   const unsigned int size = static_cast<unsigned int>(versionStream.size());
   BiffReader br(&versionStream, 0, hash, 0);

#if (WCHAR_T_SIZE == 4)
   const int len = size / 2;
   char16_t *const wzT_u16 = new char16_t[len + 1];
   memset(wzT_u16, 0, sizeof(char16_t) * (len + 1));
   br.ReadBytes(wzT_u16, size);
   wzT_u16[len] = u'\0';
   output = MakeString(utf16_to_utf32(wzT_u16));
   delete[] wzT_u16;
#else
   const int len = size / (DWORD)sizeof(WCHAR);
   WCHAR *const wzT = new WCHAR[len + 1];
   memset(wzT, 0, sizeof(WCHAR) * (len + 1));
   br.ReadBytes(wzT, size);
   wzT[len] = L'\0';
   output = MakeString(wzT);
   delete[] wzT;
#endif
}


void PinTable::LoadInfo(POLE::Storage& storage, TableHash *const hash, int version)
{
   ReadInfoValue(storage, "TableInfo/TableName"s, m_tableName, hash);
   ReadInfoValue(storage, "TableInfo/AuthorName"s, m_author, hash);
   ReadInfoValue(storage, "TableInfo/TableVersion"s, m_version, hash);
   ReadInfoValue(storage, "TableInfo/ReleaseDate"s, m_releaseDate, hash);
   ReadInfoValue(storage, "TableInfo/AuthorEmail"s, m_authorEMail, hash);
   ReadInfoValue(storage, "TableInfo/AuthorWebSite"s, m_webSite, hash);
   ReadInfoValue(storage, "TableInfo/TableBlurb"s, m_blurb, hash);
   ReadInfoValue(storage, "TableInfo/TableDescription"s, m_description, hash);
   ReadInfoValue(storage, "TableInfo/TableRules"s, m_rules, hash);
   ReadInfoValue(storage, "TableInfo/TableSaveDate"s, m_dateSaved, nullptr);

   string numTimesSaved;
   ReadInfoValue(storage, "TableInfo/TableSaveRev"s, numTimesSaved, nullptr);
   m_numTimesSaved = 0;
   if (!numTimesSaved.empty())
      std::from_chars(numTimesSaved.c_str(), numTimesSaved.c_str() + numTimesSaved.length(), m_numTimesSaved);

   if (storage.exists("TableInfo/Screenshot"))
   {
      POLE::Stream screenshotStream(&storage, "TableInfo/Screenshot");
      m_pbTempScreenshot = new PinBinary();
      m_pbTempScreenshot->m_buffer.resize(screenshotStream.size());
      BiffReader br(&screenshotStream, 0, hash, 0);
      br.ReadBytes(m_pbTempScreenshot->m_buffer.data(), static_cast<uint32_t>(m_pbTempScreenshot->m_buffer.size()));
   }
}

std::filesystem::path PinTable::GetCompanionFileName(const string &extension, const string &profile) const
{
   // File not yet saved => No companion file available
   if (!IsOnDisk())
      return std::filesystem::path();

   // Build the '<name><profile><extension>' variant of a companion file path
   const auto withProfile = [&profile, &extension](const std::filesystem::path &path) -> std::filesystem::path
   {
      std::filesystem::path result = path;
      std::filesystem::path fn = path.stem();
      fn += profile;
      fn += extension;
      result.replace_filename(fn);
      return result;
   };

   // File alongside table file, name matching table filename
   std::filesystem::path tableFile = m_filename;
   tableFile.replace_extension(extension);

   // Profile table-name file takes priority over the default one when a profile is specified
   if (!profile.empty())
   {
      const std::filesystem::path profileTableFile = find_case_insensitive_file_path(withProfile(tableFile));
      if (!profileTableFile.empty())
         return profileTableFile;
   }

   if (FileExists(tableFile))
      return tableFile;

   // File alongside table file, name matching folder name
   const auto folder = m_filename.parent_path();
   auto fn = folder.filename();
   fn += extension;
   std::filesystem::path folderFile = folder / fn;

   // Profile folder-name file takes priority over the default one when a profile is specified
   if (!profile.empty())
   {
      const std::filesystem::path profileFolderFile = find_case_insensitive_file_path(withProfile(folderFile));
      if (!profileFolderFile.empty())
         return profileFolderFile;
   }

   folderFile = find_case_insensitive_file_path(folderFile);
   if (!folderFile.empty())
      return folderFile;

   // No existing file: defaults to file alongside table file, name matching table filename.
   // When a profile is specified, default to the profile file so we never clobber the default one.
   return profile.empty() ? tableFile : withProfile(tableFile);
}

// Reads, updates then writes back the '.info' companion file of the given table (see docs/FileLayout.md
// for its file layout). Only the 'VPX' section is modified, all the other fields belong to frontends
static void UpdateTableInfoFile(const PinTable *const table, const std::function<void(nlohmann::ordered_json &)> &update)
{
   const std::filesystem::path infoPath = table->GetCompanionFileName(".info"s);
   if (!FileExists(infoPath))
      return;

   // The file belongs to frontends: it is only updated, never created, and left untouched if it can not be read or parsed
   nlohmann::ordered_json doc = nlohmann::ordered_json::object();
   std::error_code ec;
   if (!std::filesystem::exists(infoPath, ec))
   {
      // The file was removed since GetInfoFileName located it: leave it be
      if (ec)
      {
         PLOGE << "Failed to access table info file " << infoPath << " (" << ec.message() << "), leaving it unmodified";
      }
      return;
   }
   if (std::filesystem::file_size(infoPath, ec) > 0)
   {
      try
      {
         std::ifstream file(infoPath, std::ios::binary);
         std::stringstream buffer;
         if (!file || !(buffer << file.rdbuf()))
         {
            PLOGE << "Failed to read table info file " << infoPath << ", leaving it unmodified";
            return;
         }
         doc = nlohmann::ordered_json::parse(buffer.str(), nullptr, false);
      }
      catch (...)
      {
         doc = nlohmann::ordered_json(nlohmann::ordered_json::value_t::discarded);
      }
      if (!doc.is_object())
      {
         PLOGE << "Invalid table info file " << infoPath << ", leaving it unmodified";
         return;
      }
   }
   else if (ec)
   {
      PLOGE << "Failed to access table info file " << infoPath << " (" << ec.message() << "), leaving it unmodified";
      return;
   }

   nlohmann::ordered_json &vpx = doc["VPX"];
   if (!vpx.is_object())
      vpx = nlohmann::ordered_json::object();

   // Write to a temporary file then replace, so that a failed write does not destroy the frontend data
   std::filesystem::path tmpPath = infoPath;
   tmpPath += ".tmp";
   bool written = false;
   try
   {
      update(vpx);
      const string content = doc.dump(1, '\t');
      std::ofstream file(tmpPath, std::ios::binary | std::ios::trunc);
      file << content;
      file.close();
      written = !file.fail();
   }
   catch (...)
   {
   }
   if (!written)
   {
      PLOGE << "Failed to write table info file " << infoPath;
      std::filesystem::remove(tmpPath, ec);
   }
   else
      ReplaceFileWith(infoPath, tmpPath);
}

void PinTable::UpdateInfoFileOnGameStart()
{
   UpdateTableInfoFile(this,
      [this](nlohmann::ordered_json &vpx)
      {
         if (!m_version.empty())
            vpx["Version"] = m_version;
         vpx["RunCount"] = (vpx["RunCount"].is_number() ? vpx["RunCount"].get<int64_t>() : 0) + 1;
         std::tm tm;
         const std::time_t now = std::time(nullptr);
         gmtime_s(&tm, &now);
         char lastRun[32];
         std::strftime(lastRun, sizeof(lastRun), "%Y-%m-%dT%H:%M:%SZ", &tm);
         vpx["LastRun"] = lastRun;
      });
}

void PinTable::UpdateInfoFileOnGameEnd(const uint32_t playTimeSec)
{
   if (playTimeSec == 0)
      return;
   UpdateTableInfoFile(this,
      [playTimeSec](nlohmann::ordered_json &vpx)
      {
         vpx["RunTime"] = (vpx["RunTime"].is_number() ? vpx["RunTime"].get<int64_t>() : 0) + playTimeSec;
      });
}

void PinTable::LoadCustomInfo(POLE::Storage &storage, TableHash *const hash, int version)
{
   if (!storage.exists("GameStg/CustomInfoTags"))
      return;

   m_customInfo.clear();
   POLE::Stream customTagsStream(&storage, "GameStg/CustomInfoTags");
   BiffReader reader(&customTagsStream, version, hash, 0);
   reader.AsObject(
      [this](int tag, IObjectReader& reader)
      {
         if (tag == FID(CUST))
            m_customInfo.emplace_back(reader.AsString(), ""s);
         return true;
      });
   for (auto &[tag, content] : m_customInfo)
      ReadInfoValue(storage, "TableInfo/" + tag, content, hash);
}

void PinTable::Save(IObjectWriter& writer, const bool saveForUndo)
{
   writer.WriteFloat(FID(LEFT), m_left);
   writer.WriteFloat(FID(TOPX), m_top);
   writer.WriteFloat(FID(RGHT), m_right);
   writer.WriteFloat(FID(BOTM), m_bottom);

   writer.WriteBool(FID(EFSS), m_isFSSViewModeEnabled);
   static constexpr int vsFields[static_cast<int>(ViewSetupID::Count)][19] = {
      { FID(VSM0), FID(ROTA), FID(INCL), FID(LAYB), FID(FOVX), FID(XLTX), FID(XLTY), FID(XLTZ), FID(SCLX), FID(SCLY), FID(SCLZ), FID(HOF0), FID(VOF0), FID(WTX0), FID(WTY0), FID(WTZ0),
         FID(WBX0), FID(WBY0), FID(WBZ0) },
      { FID(VSM1), FID(ROTF), FID(INCF), FID(LAYF), FID(FOVF), FID(XLFX), FID(XLFY), FID(XLFZ), FID(SCFX), FID(SCFY), FID(SCFZ), FID(HOF1), FID(VOF1), FID(WTX1), FID(WTY1), FID(WTZ1),
         FID(WBX1), FID(WBY1), FID(WBZ1) },
      { FID(VSM2), FID(ROFS), FID(INFS), FID(LAFS), FID(FOFS), FID(XLXS), FID(XLYS), FID(XLZS), FID(SCXS), FID(SCYS), FID(SCZS), FID(HOF2), FID(VOF2), FID(WTX2), FID(WTY2), FID(WTZ2),
         FID(WBX2), FID(WBY2), FID(WBZ2) },
   };
   for (int i = 0; i < static_cast<int>(ViewSetupID::Count); i++)
   {
      writer.WriteInt(vsFields[i][0], static_cast<int>(mViewSetups[i].mMode));
      writer.WriteFloat(vsFields[i][1], mViewSetups[i].mViewportRotation);
      writer.WriteFloat(vsFields[i][2], mViewSetups[i].mLookAt);
      writer.WriteFloat(vsFields[i][3], mViewSetups[i].mLayback);
      writer.WriteFloat(vsFields[i][4], mViewSetups[i].mFOV);
      writer.WriteFloat(vsFields[i][5], mViewSetups[i].mViewX);
      writer.WriteFloat(vsFields[i][6], mViewSetups[i].mViewY);
      writer.WriteFloat(vsFields[i][7], mViewSetups[i].mViewZ);
      writer.WriteFloat(vsFields[i][8], mViewSetups[i].mSceneScaleX);
      writer.WriteFloat(vsFields[i][9], mViewSetups[i].mSceneScaleY);
      writer.WriteFloat(vsFields[i][10], mViewSetups[i].mSceneScaleZ);
      writer.WriteFloat(vsFields[i][11], mViewSetups[i].mViewHOfs);
      writer.WriteFloat(vsFields[i][12], mViewSetups[i].mViewVOfs);
      writer.WriteFloat(vsFields[i][15], mViewSetups[i].mWindowTopZOfs);
      writer.WriteFloat(vsFields[i][18], mViewSetups[i].mWindowBottomZOfs);
   }

   writer.WriteInt(FID(ORRP), m_overridePhysics);
   writer.WriteInt(FID(PHPR), (int)m_physicProfile);
   writer.WriteBool(FID(ORPF), m_overridePhysicsFlipper);
   writer.WriteFloat(FID(GAVT), m_Gravity);
   writer.WriteFloat(FID(FRCT), m_friction);
   writer.WriteFloat(FID(ELAS), m_elasticity);
   writer.WriteFloat(FID(ELFA), m_elasticityFalloff);
   writer.WriteFloat(FID(PFSC), m_scatter);
   writer.WriteFloat(FID(SCAT), m_defaultScatter);
   writer.WriteFloat(FID(NDGT), m_nudgeTime);
   writer.WriteInt(FID(PHML), m_PhysicsMaxLoops);

   writer.WriteBool(FID(REEL), m_renderEMReels);
   writer.WriteBool(FID(DECL), m_renderDecals);

   writer.WriteFloat(FID(OFFX), m_winEditorViewOffset.x);
   writer.WriteFloat(FID(OFFY), m_winEditorViewOffset.y);

   writer.WriteFloat(FID(ZOOM), m_winEditorZoom);

   writer.WriteFloat(FID(SLPX), m_angletiltMax);
   writer.WriteFloat(FID(SLOP), m_angletiltMin);

   writer.WriteString(FID(IMAG), m_image);
   writer.WriteString(FID(BIMG), GetBackdropImage(ViewSetupID::Desktop));
   writer.WriteString(FID(BIMF), GetBackdropImage(ViewSetupID::Cabinet));
   writer.WriteString(FID(BIMS), GetBackdropImage(ViewSetupID::FullSingleScreen));
   writer.WriteBool(FID(BIMN), m_ImageBackdropNightDay);
   writer.WriteString(FID(IMCG), m_imageColorGrade);
   writer.WriteString(FID(BLIM), m_ballImage);
   writer.WriteBool(FID(BLSM), m_ballSphericalMapping);
   writer.WriteString(FID(BLIF), m_ballImageDecal);
   writer.WriteString(FID(EIMG), m_envImage);
   writer.WriteString(FID(NOTX), m_notesText);

   writer.WriteString(FID(SSHT), m_screenShot);

   writer.WriteBool(FID(FBCK), m_winEditorBackdrop);

   writer.WriteFloat(FID(GLAS), m_glassTopHeight);
   writer.WriteFloat(FID(GLAB), m_glassBottomHeight);

   writer.WriteString(FID(PLMA), m_playfieldMaterial);
   writer.WriteInt(FID(BCLR), m_colorbackdrop);

   writer.WriteFloat(FID(TDFT), m_difficulty);

   writer.WriteInt(FID(LZAM), m_lightAmbient);
   writer.WriteInt(FID(LZDI), m_Light[0].emission);
   writer.WriteFloat(FID(LZHI), m_lightHeight);
   writer.WriteFloat(FID(LZRA), m_lightRange);
   writer.WriteFloat(FID(LIES), m_lightEmissionScale);
   writer.WriteFloat(FID(ENES), m_envEmissionScale);
   writer.WriteFloat(FID(GLES), m_globalEmissionScale);
   writer.WriteFloat(FID(AOSC), m_AOScale);
   writer.WriteFloat(FID(SSSC), m_SSRScale);
   writer.WriteFloat(FID(CLBH), m_groundToLockbarHeight);

   writer.WriteFloat(FID(SVOL), m_TableSoundVolume);
   writer.WriteFloat(FID(MVOL), m_TableMusicVolume);

   writer.WriteInt(FID(PLST), quantizeUnsigned<8>(m_playfieldReflectionStrength));
   writer.WriteBool(FID(BDMO), m_BallDecalMode);
   writer.WriteFloat(FID(BPRS), m_ballPlayfieldReflectionStrength);
   writer.WriteFloat(FID(DBIS), m_defaultBulbIntensityScaleOnBall);
   writer.WriteBool(FID(GDAC), m_winEditorGrid);

   writer.WriteInt(FID(UAOC), m_enableAO);
   writer.WriteInt(FID(USSR), m_enableSSR);
   writer.WriteInt(FID(TMAP), m_toneMapper);
   writer.WriteFloat(FID(EXPO), m_exposure);
   writer.WriteFloat(FID(BLST), m_bloom_strength);

   // Legacy material saving for backward compatibility
   writer.WriteInt(FID(MASI), (int)m_materials.size());
   if (!m_materials.empty())
   {
      vector<SaveMaterial> mats(m_materials.size());
      for (size_t i = 0; i < m_materials.size(); i++)
      {
         const Material* const m = m_materials[i];
         mats[i].cBase = m->m_cBase;
         mats[i].cGlossy = m->m_cGlossy;
         mats[i].cClearcoat = m->m_cClearcoat;
         mats[i].fWrapLighting = m->m_fWrapLighting;
         mats[i].fRoughness = m->m_fRoughness;
         mats[i].fGlossyImageLerp = 255 - quantizeUnsigned<8>(saturate(m->m_fGlossyImageLerp)); // '255 -' to be compatible with previous table versions
         mats[i].fThickness = quantizeUnsigned<8>(clamp(m->m_fThickness, 0.05f, 1.f)); // clamp with 0.05f to be compatible with previous table versions
         mats[i].fEdge = m->m_fEdge;
         mats[i].fOpacity = m->m_fOpacity;
         mats[i].bIsMetal = m->m_type == Material::MaterialType::METAL;
         mats[i].bOpacityActive_fEdgeAlpha = m->m_bOpacityActive ? 1 : 0;
         mats[i].bOpacityActive_fEdgeAlpha |= quantizeUnsigned<7>(saturate(m->m_fEdgeAlpha)) << 1;
         strncpy_s(mats[i].szName, std::size(mats[i].szName), m->m_name.c_str());
         for (size_t c = strnlen_s(mats[i].szName, std::size(mats[i].szName)); c < std::size(mats[i].szName); ++c) // to avoid garbage after 0
             mats[i].szName[c] = '\0';
      }
      writer.WriteRaw(FID(MATE), mats.data(), (int)(sizeof(SaveMaterial)*m_materials.size()));

      vector<SavePhysicsMaterial> phymats(m_materials.size());
      for (size_t i = 0; i < m_materials.size(); i++)
      {
          const Material* const m = m_materials[i];
          strncpy_s(phymats[i].szName, std::size(phymats[i].szName), m->m_name.c_str());
          for (size_t c = strnlen_s(phymats[i].szName, std::size(phymats[i].szName)); c < std::size(phymats[i].szName); ++c) // to avoid garbage after 0
              phymats[i].szName[c] = '\0';
          phymats[i].fElasticity = m->m_fElasticity;
          phymats[i].fElasticityFallOff = m->m_fElasticityFalloff;
          phymats[i].fFriction = m->m_fFriction;
          phymats[i].fScatterAngle = m->m_fScatterAngle;
      }
      writer.WriteRaw(FID(PHMA), phymats.data(), (int)(sizeof(SavePhysicsMaterial)*m_materials.size()));
   }
   // 10.8+ material saving (this format supports new properties, can be extended in future versions, and does not perform quantization)
   for (size_t i = 0; i < m_materials.size(); i++)
      m_materials[i]->Save(writer, saveForUndo);

   for (size_t i = 0; i < m_vrenderprobe.size(); i++)
      m_vrenderprobe[i]->Save(writer, saveForUndo);

   // Don't save special values when copying for undo. For instance, don't reset the code.
   if (!saveForUndo)
   {
      writer.WriteInt(FID(SEDT), (int)std::ranges::count_if(m_vedit, [this](const IEditable *p) { return !IsPlayerSessionObject(p); }));
      writer.WriteInt(FID(SSND), (int)m_vsound.size());
      writer.WriteInt(FID(SIMG), (int)m_vimage.size());
      writer.WriteInt(FID(SFNT), (int)m_vfont.size());
      writer.WriteInt(FID(SCOL), (int)m_vcollection.size());

      writer.WriteWideString(FID(NAME), MakeWString(m_name));

      writer.WriteRaw(FID(CCUS), m_rgcolorcustom, sizeof(COLORREF) * 16);

      string script = GetScript();
      if (!m_external_script_name.empty())
      {
         // Saved in the encoding it was loaded with (Windows-1252 only while all characters fit)
         string bytes;
         if (m_external_script_cp1252 && !utf8_to_cp1252(script, bytes))
         {
            PLOGW << "Script file " << PathToUTF8(m_external_script_name) << " is now saved as UTF-8, as Windows-1252 can not represent all its characters";
            m_external_script_cp1252 = false;
         }
         if (!m_external_script_cp1252)
            bytes = (m_external_script_bom ? "\xEF\xBB\xBF"s : string()) + script;
         std::ofstream file(m_external_script_name, std::ios::binary);
         file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
         file.close();
         if (file.fail())
            ShowError("The script file \"" + PathToUTF8(m_external_script_name) + "\" could not be written.");
         script = m_original_table_script;
      }
      writer.WriteScript(FID(CODE), script);
   }

   writer.WriteInt(FID(TLCK), m_tablelocked);
   writer.EndObject();
}

HRESULT PinTable::LoadGameFromFilename(const std::filesystem::path &filename, VPXFileFeedback &feedback)
{
   if (filename.empty())
   {
      ShowError("Empty File Name String!");
      return S_FALSE;
   }

   PLOGI << "LoadGameFromFilename " + PathToUTF8(filename); // For profiling

   m_filename = filename;
   m_packInventory.reset(); // Rebuilt by the load when it is a folder pack (see LoadGameFromJSONPack)

   // Load user custom settings before actually loading the table for settings applying during load
   if (const std::filesystem::path iniPath = GetSettingsFileName(); !iniPath.empty())
   {
      m_settings.SetIniPath(iniPath);
      if (FileExists(iniPath))
         m_settings.Load(false);
   }

   const HRESULT hr = JSONSerializer::IsPack(filename) ? LoadGameFromJSONPack(feedback) : LoadGameFromVPXStorage(feedback);

   if (m_pbTempScreenshot) // For some reason, no image picked up the screenshot.  Not good; but we'll dump it to make sure it gets cleaned up
   {
      delete m_pbTempScreenshot;
      m_pbTempScreenshot = nullptr;
   }

   SetDirty(SaveDirtyState::Clean);

   m_title = TitleFromFilename(filename);
   // A read only table cannot be saved over, so say so in the title. On Windows this
   // mirrors FILE_ATTRIBUTE_READONLY, which is what the standard library reports there;
   // elsewhere it is the owner write bit. Ignore any error: an unreadable status just
   // means we leave the title alone
   std::error_code ec;
   const std::filesystem::perms perms = std::filesystem::status(filename, ec).permissions();
   if (!ec && (perms & std::filesystem::perms::owner_write) == std::filesystem::perms::none)
      m_title += " [READ ONLY]"sv;

   // Not registered if a part already uses it (it would then be removed with that part's name on rename)
   m_nameRegistered = !m_name.empty() && m_scriptableNames.insert(lowerCase(m_name)).second;

   for (int i = 1; i < static_cast<int>(ViewSetupID::Count); ++i)
      if (mViewSetups[i].mFOV == FLT_MAX) // old table, copy FS and/or FSS settings over from old DT setting
      {
         mViewSetups[i] = GetViewSetup(ViewSetupID::Desktop);
         if (m_BG_image[i].empty() && static_cast<ViewSetupID>(i) == ViewSetupID::FullSingleScreen) // copy image over for FSS mode
            m_BG_image[i] = GetBackdropImage(ViewSetupID::Desktop);
      }

   // Warn if the backdrop used by the active view mode references an image that is not in the
   // table: it would render black. An empty name or the "<None>" sentinel means no backdrop is set.
   if (const string &bg = GetBackdropImage(GetViewMode()); !bg.empty() && !StrCompareNoCase(bg, g_szNoneSelection) && GetImage(bg) == nullptr)
   {
      PLOGW << "Backdrop image '" << bg << "' set for the active view mode was not found in the table (renders black)";
   }

   UpdateGlobalDifficulty();

   // A locked table may be played in tournament mode: the tournament file is only generated if the file is unchanged since now
   m_loadedFileChecksum.reset();
   if (SUCCEEDED(hr) && IsLocked())
      if (unsigned int checksum; VPX::TournamentFile::TableChecksum(filename, checksum))
         m_loadedFileChecksum = checksum;

   RemoveInvalidReferences();

   std::filesystem::path tablePath = std::filesystem::path(filename).parent_path();
   std::filesystem::path tableFile = std::filesystem::path(filename).filename();

   // Auto-import POV settings, if it exists. This is kept for backward compatibility as POV settings
   // are now normal settings stored with others in app/table ini file. It will be only imported if there is no table ini file
   if (const std::filesystem::path filenameAuto = tablePath / tableFile.replace_extension(".pov"); !FileExists(GetSettingsFileName()) && FileExists(filenameAuto))
      ImportBackdropPOV(filenameAuto, true);
   else if (const std::filesystem::path filenameAuto2 = tablePath / "autopov.pov"sv; FileExists(filenameAuto2))
      ImportBackdropPOV(filenameAuto2, true);

   // auto-import VBS table script, if it exists...
   if (std::filesystem::path filenameAuto = g_app->m_fileLocator.SearchScript(this, tableFile.replace_extension(".vbs")); !filenameAuto.empty())
      LoadScriptOverride(filenameAuto);
   else
   {
      auto fn = tablePath.filename();
      fn += ".vbs"sv;
      std::filesystem::path folderVbs = tablePath / fn;
      folderVbs = find_case_insensitive_file_path(folderVbs);
      if (!folderVbs.empty())
         LoadScriptOverride(folderVbs);
   }

   // auto-import VPP settings, if it exists...
   if (const std::filesystem::path filenameAuto = tablePath / tableFile.replace_extension(".vpp"); FileExists(filenameAuto)) // We check if there is a matching table vpp settings file first
      ImportVPP(filenameAuto);
   else if (const std::filesystem::path filenameAuto2 = tablePath / "autovpp.vpp"sv; FileExists(filenameAuto2)) // Otherwise, we seek for autovpp settings
      ImportVPP(filenameAuto2);

   if (m_tableEditor)
   {
      m_tableEditor->SetScript(GetScript());
      m_tableEditor->OnScriptableAdded(this, false);
      m_tableEditor->OnScriptableAdded(m_psgt, true);
   }

   // Loading (including an overriding .vbs) is not a user edit, but filling the code viewer raised the script dirty flag
   SetDirtyScript(SaveDirtyState::Clean);

   PLOGI << "Table loaded"; // For profiling

   return hr;
}

HRESULT PinTable::LoadGameFromVPXStorage(VPXFileFeedback &feedback)
{
   const std::filesystem::path &filename = m_filename;

   const string loadedFile = POLE::PathToFilename(m_filename);
   POLE::Storage rootStorage(loadedFile.c_str());
   rootStorage.open();
   if (rootStorage.result() != POLE::Storage::Ok)
   {
      const string msg = std::format("Error #{} loading \"{}\"", rootStorage.result(), PathToUTF8(m_filename));
      ShowError(msg);
      return STG_E_FILENOTFOUND;
   }

   //

   HRESULT hr = S_OK;

   // Hashing (to ensure file integrity), can be disabled for slightly faster loading. Not constructed at all when disabled
   const std::unique_ptr<TableHash> tableHash = g_settingsService.GetAppSettings().GetEditor_DisableHash() ? nullptr : std::make_unique<TableHash>();
   TableHash *const hch = tableHash.get();
   TableHash::Update(hch, TABLE_KEY, 14);

   #ifdef VPX_HAS_CRYPTOAPI
   // Decryption, for unlocking old VP8/VP9 tables that featured password protection (and that had script encryption set);
   // Create a key hash (we have to use a second hash as deriving a key from the
   // integrity hash actually modifies it, and thus it calculates the wrong hash)
   HCRYPTPROV hcp = NULL;    // crypt context, only still needed for the legacy decryption
   HCRYPTHASH hchkey = NULL; // hash for decryption key derivation
   int foo = CryptAcquireContext(&hcp, nullptr, nullptr, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT | CRYPT_NEWKEYSET /* | CRYPT_SILENT*/);
   foo = GetLastError();
   foo = CryptCreateHash(hcp, CALG_MD5, NULL, 0, &hchkey);
   foo = GetLastError();
   // Hash the password
   foo = CryptHashData(hchkey, (BYTE *)TABLE_KEY, 14, 0);
   foo = GetLastError();
   // Create a block cipher session key based on the hash of the password.
   // We need to figure out the file version before we can create the key
   #endif

   //load our stuff first

   int loadfileversion = CURRENT_FILE_FORMAT_VERSION;
   if (rootStorage.exists("GameStg/GameData"))
   {
      HCRYPTKEY hkey = 0; // legacy VP8/VP9 script decryption key, 0 without CryptoAPI
      if (rootStorage.exists("GameStg/Version"))
      {
         POLE::Stream versionStream(&rootStorage, "GameStg/Version");
         versionStream.read(reinterpret_cast<unsigned char *>(&loadfileversion), sizeof(int));
         TableHash::Update(hch, &loadfileversion, sizeof(int));
         if (loadfileversion < 100) // Tech Beta 3 and below
         {
            rootStorage.close();
            ShowError("Tables from Tech Beta 3 and below are not supported in this version.");
            return E_FAIL;
         }
         if (loadfileversion > CURRENT_FILE_FORMAT_VERSION)
         {
            const string errorMsg = std::format("This table was saved with file version {}.{:02d} and is newer than the supported file version {}.{:02d}!\nYou might get problems loading/playing it, so please update to the latest VPX at https://github.com/vpinball/vpinball/releases!", loadfileversion / 100, loadfileversion % 100, CURRENT_FILE_FORMAT_VERSION / 100, CURRENT_FILE_FORMAT_VERSION % 100);
            ShowError(errorMsg);
         }

         #ifdef VPX_HAS_CRYPTOAPI
            // Create a block cipher session key based on the hash of the password.
            if (hchkey)
               CryptDeriveKey(hcp, CALG_RC2, hchkey, (loadfileversion == 600) ? CRYPT_EXPORTABLE : (CRYPT_EXPORTABLE | 0x00280000), &hkey);
         #endif
      }
      LoadInfo(rootStorage, hch, loadfileversion);
      LoadCustomInfo(rootStorage, hch, loadfileversion);

      POLE::Stream gameStream(&rootStorage, "GameStg/GameData");
      BiffReader tableReader(&gameStream, loadfileversion, hch, (loadfileversion < NO_ENCRYPTION_FORMAT_VERSION) ? hkey : 0);
      Load(tableReader);
      if (!tableReader.HasError())
      {
         const int csubobj = m_loadTemp[0];
         const int csounds = m_loadTemp[1];
         const int ctextures = m_loadTemp[2];
         const int cfonts = m_loadTemp[3];
         const int ccollection = m_loadTemp[4];

         PLOGI << "PinTable Data loaded"; // For profiling

         std::atomic_int nLoadedItems = 0;

         // Legacy: Up to file version 1000 the game items and the collections are part of the table
         // hash, in the order they were written: every game item, then every collection.
         // Neither can be digested where it is read any more - collections are now read
         // ahead of the items to resolve name conflicts, and the items are read
         // concurrently in storage order - so record their bytes here and replay them into
         // the hash in the original order once everything is in (see below)
         const bool itemsFeedTheHash = (hch != nullptr) && (loadfileversion < 1000);
         vector<std::unique_ptr<TableHash>> itemHashRec(itemsFeedTheHash ? csubobj : 0);
         vector<std::unique_ptr<TableHash>> colHashRec(itemsFeedTheHash ? ccollection : 0);

         // Load collection before resolving part names to handle name conflicts
         for (int i = 0; i < ccollection; i++)
         {
            const string streamName = std::format("GameStg/Collection{}", i);
            if (!rootStorage.exists(streamName))
               continue;
            CComObject<Collection> *pcol;
            CComObject<Collection>::CreateInstance(&pcol);
            pcol->AddRef();
            POLE::Stream gameStream(&rootStorage, streamName);

            // Recorded, not for threading reasons like the items below, but because
            // collections are read ahead of them yet belong behind them in the digest
            TableHash *colHash = hch;
            if (itemsFeedTheHash)
            {
               colHashRec[i] = std::make_unique<TableHash>(TableHash::RecordOnly {});
               colHash = colHashRec[i].get();
            }

            BiffReader reader(&gameStream, loadfileversion, colHash, (loadfileversion < NO_ENCRYPTION_FORMAT_VERSION) ? hkey : 0);
            pcol->Load(reader);
            if (pcol->m_name.empty() || !IsNameUnique(pcol->m_name))
            {
               const string oldName = pcol->m_name;
               pcol->m_name = GetUniqueName(oldName.empty() ? "Collection"s : oldName);
               PLOGW << "Duplicate collection name found: " << oldName << " renamed it to " << pcol->m_name;
            }
            AddCollection(pcol);
            pcol->Release();
         }

         // Load all parts concurrently, ordered by container stream position to optimize load time
         struct LoadTask
         {
            string name;
            std::function<void()> task;
         };
         vector<LoadTask> loadQueue;

         vector<IEditable *> parts;
         parts.resize(csubobj);
         for (int i = 0; i < csubobj; i++)
         {
            const string streamName = std::format("GameStg/GameItem{}", i);
            if (!rootStorage.exists(streamName))
               continue;

            loadQueue.emplace_back(streamName,
               [this, i, loadfileversion, &rootStorage, streamName, &nLoadedItems, &hkey, &parts, itemsFeedTheHash, &itemHashRec]
               {
                  POLE::Stream stream(&rootStorage, streamName);

                  ItemTypeEnum type = ItemTypeEnum::eItemInvalid;
                  stream.read(reinterpret_cast<unsigned char *>(&type), sizeof(int));

                  IEditable *const piedit = EditableRegistry::Create(type);
                  if (piedit == nullptr)
                     return;

                  piedit->m_onLoadExpectedPartGroup.clear();

                  // Recorded rather than digested: this runs on a worker thread and out
                  // of index order. A stream that fails to open, or whose type is not
                  // known, leaves its slot null and so contributes nothing, as before
                  TableHash *itemHash = nullptr;
                  if (itemsFeedTheHash)
                  {
                     itemHashRec[i] = std::make_unique<TableHash>(TableHash::RecordOnly {});
                     itemHash = itemHashRec[i].get();
                  }

                  BiffReader reader(&stream, loadfileversion, itemHash, (loadfileversion < 1000) ? hkey : 0); // 1000 (VP10 beta) removed the encryption //!! NO_ENCRYPTION_FORMAT_VERSION?
                  piedit->Load(reader);
                  if (reader.HasError())
                     return;

                  parts[i] = piedit;
                  ++nLoadedItems;
               });
         }

         assert(m_vsound.empty());
         m_vsound.resize(csounds);
         for (int i = 0; i < csounds; i++)
         {
            const string streamName = std::format("GameStg/Sound{}", i);
            if (!rootStorage.exists(streamName))
               continue;

            loadQueue.emplace_back(streamName,
               [this, i, loadfileversion, &rootStorage, streamName, &nLoadedItems]
               {
                  POLE::Stream stream(&rootStorage, streamName);
                  VPX::Sound *pps = VPX::Sound::CreateFromStream(stream, loadfileversion);
                  m_vsound[i] = pps;
                  ++nLoadedItems;
               });
         }

         assert(m_vimage.empty());
         m_vimage.resize(ctextures);
         for (int i = 0; i < ctextures; i++)
         {
            const string streamName = std::format("GameStg/Image{}", i);
            if (!rootStorage.exists(streamName))
               continue;

            loadQueue.emplace_back(streamName,
               [this, i, loadfileversion, &rootStorage, streamName, &nLoadedItems]
               {
                  POLE::Stream stream(&rootStorage, streamName);
                  BiffReader reader(&stream, loadfileversion, nullptr, 0);
                  m_vimage[i] = Texture::CreateFromObjectReader(reader, this);
                  ++nLoadedItems;
               });
         }

         assert(m_vfont.empty());
         m_vfont.resize(cfonts);
         for (int i = 0; i < cfonts; i++)
         {
            const string streamName = std::format("GameStg/Font{}", i);
            if (!rootStorage.exists(streamName))
               continue;

            loadQueue.emplace_back(streamName,
               [this, i, loadfileversion, &rootStorage, streamName, &nLoadedItems]
               {
                  POLE::Stream stream(&rootStorage, streamName);
                  BiffReader reader(&stream, loadfileversion, nullptr, 0);
                  m_vfont[i] = new PinFont();
                  m_vfont[i]->Load(reader);
                  ++nLoadedItems;
               });
         }

         // Sort tasks by storage offset to limit read back and get better reading performance
         std::ranges::sort(loadQueue, [&rootStorage](const LoadTask &a, const LoadTask &b) { return rootStorage.streamOffset(a.name) < rootStorage.streamOffset(b.name); });
 
         progschj::ThreadPool pool(IsNetworkPath(m_filename) ? 1 : g_app->GetLogicalNumberOfProcessors());

         // Dispatch all load tasks & wait, updating the progress bar on UI thread
         feedback.SetLength(static_cast<unsigned int>(loadQueue.size()));
         for (const LoadTask &task : loadQueue)
            pool.enqueue_block(task.task);
         while (pool.has_work_in_flight())
         {
            SDL_Delay(10);
            feedback.SetProgress(nLoadedItems);
         };

         // Legacy: Everything is loaded, so replay the recordings into the hash in the order the file
         // was written: game items by index, then collections; as MD2 checksumming is order dependent
         if (itemsFeedTheHash)
         {
            for (const auto &rec : itemHashRec)
               if (rec)
                  rec->ReplayInto(*hch);
            for (const auto &rec : colHashRec)
               if (rec)
                  rec->ReplayInto(*hch);
         }

         FinalizeLoadedParts(parts);
      }

      // Authentication block
      if (hch && loadfileversion > 40)
      {
         if (rootStorage.exists("GameStg/MAC"))
         {
            uint8_t hashvalOld[HASHLENGTH];
            POLE::Stream stream(&rootStorage, "GameStg/MAC");
            stream.read(hashvalOld, HASHLENGTH);

            uint8_t hashval[MD2::DIGEST_SIZE];
            static_assert(HASHLENGTH == static_cast<int>(MD2::DIGEST_SIZE));
            // Finish() reports an implementation mismatch itself. Either way we cannot
            // vouch for the file, so refuse it rather than load it and hope
            const bool ok = hch->Finish(hashval);
            if (!ok || memcmp(hashval, hashvalOld, HASHLENGTH) != 0)
            {
               // Log both digests: a mismatch is either a damaged file or a reader that
               // no longer feeds the hash what it was built from, and the two are only
               // told apart by comparing against the file itself
               const auto hex = [](const uint8_t (&d)[MD2::DIGEST_SIZE])
               {
                  string s;
                  for (const uint8_t b : d) s += std::format("{:02x}", b);
                  return s;
               };
               PLOGE << "Table hash mismatch over " << hch->BytesHashed() << " bytes: got " << hex(hashval)
                     << ", file says " << hex(hashvalOld) << " (file version " << loadfileversion << ')';
               hr = APPX_E_BLOCK_HASH_INVALID;
            }
         }
         else
            hr = APPX_E_CORRUPT_CONTENT; // Error
      }

      #ifdef VPX_HAS_CRYPTOAPI
         // Legacy decryption resources, done with once every stream has been read
         if (hkey)
            CryptDestroyKey(hkey);
         if (hchkey)
            CryptDestroyHash(hchkey);
         if (hcp)
            CryptReleaseContext(hcp, 0);
      #endif

      ApplyLoadedVersionFixups(loadfileversion);
   }

   rootStorage.close();

   return hr;
}

void PinTable::FinalizeLoadedParts(vector<IEditable *> &parts)
{
   // Handle failed loading & duplicates
   if (!parts.empty())
   {
      // Process unnamed parts after named parts
      std::ranges::stable_partition(parts.begin(), parts.end(), [](IEditable *p) { return p && !p->GetIScriptable()->m_name.empty(); });
      for (size_t i = 0; i < parts.size(); )
      {
         IEditable * const part = parts[i];
         if (part == nullptr)
         {
            PLOGE << "Failed to load one of the table parts";
            parts.erase(parts.begin() + i);
         }
         else
         {
            // Decals used to not have a name, so we may have to provide an autogenerated one (still, some old files do have a name for decals somehow)
            string &name = part->GetIScriptable()->m_name;
            if (name.empty())
               GetUniqueName(part->GetItemType(), name);
            if (!IsNameUnique(name))
            {
               const string oldName = name;
               name = GetUniqueName(oldName);
               PLOGW << "Duplicate part name found: " << oldName << " renamed it to " << name;
            }
            AddPart(part);
            part->InitPostLoad(); // m_ptable is set now
            part->Release();
            i++;
         }
      }

      // We used to have a hack taken from VPVR to display backglass in VR: an external window would be captured, then rendered on a primitive with an
      // image named backglassimage. We now have support for external renderer on flasher, so we replace these primitives by flashers.
      // As this may cause script error if the original table would expect a primitive object and tweak properties not supported by flasher object,
      // we keep the original object. This is not perfect as the table script will not tweak this one, but at least, it makes updating table easy.
      parts = GetParts();
      for (IEditable* part : parts)
      {
         if (part->GetItemType() == eItemPrimitive && StrCompareNoCase(((Primitive *)part)->m_d.m_szImage, "backglassimage"s))
         {
            bool hasBackglassFlasher = false;
            for (const auto existing : parts)
            {
               if (existing->GetItemType() == ItemTypeEnum::eItemFlasher)
               {
                  if (const Flasher *const exBackglass = (const Flasher *)existing;
                     exBackglass->m_d.m_renderMode == FlasherData::EXT_RENDER && exBackglass->m_d.m_renderStyle == VPXWindowId::VPXWINDOW_Backglass)
                  {
                     hasBackglassFlasher = true;
                     break;
                  }
               }
            }
            if (hasBackglassFlasher)
               continue;
            Primitive *const primitive = (Primitive *)part;
            if (primitive->m_d.m_use3DMesh)
               continue;

            // We need to reduce the primitive to a flasher rectangle. The algorithm is:
            // - to find the flasher plane using mesh's faces normals, favoring faces looking toward the player (a backfacing backglass is unlikely)
            // - to find the plane position by considering the vertices nearest to the player (to discard back of the primitive if using a box instead of a rect)
            // - to evaluate an axis align square in this plane and define a flasher accordingly (a rotated backglass is unlikely)
            const Matrix3D &transform = primitive->RecalculateMatrices();
            vector<vec3> vertices(primitive->m_mesh.m_vertices.size());
            for (size_t i2 = 0; i2 < primitive->m_mesh.m_vertices.size(); i2++)
               vertices[i2] = transform * primitive->m_mesh.m_vertices[i2];
            vec3 planeNormal(0.f, 0.f, 0.f);
            float planeNormalWeight = 0.f;
            for (size_t i2 = 0; i2 < primitive->m_mesh.m_indices.size(); i2 += 3)
            {
               vec3 &a = vertices[primitive->m_mesh.m_indices[i2]];
               vec3 &b = vertices[primitive->m_mesh.m_indices[i2 + 1]];
               vec3 &c = vertices[primitive->m_mesh.m_indices[i2 + 2]];
               vec3 ab(b.x - a.x, b.y - a.y, b.z - a.z);
               vec3 ac(c.x - a.x, c.y - a.y, c.z - a.z);
               vec3 n = CrossProduct(ac, ab);
               n.Normalize();
               const float weight = -n.z; //= n.Dot(vec3(0.f, 0.f, -1.f));
               if (weight > 0.f)
               {
                  planeNormal += weight * n;
                  planeNormalWeight += weight;
               }
            }

            planeNormal.x = 0.f; // to simplify, we align the backglass X axis with the table (after all, backglasses should be facing the player)
            if (const float normalLength = planeNormal.Length(); normalLength > 1e-5f)
            {
               planeNormal /= normalLength;

               float planeDist = FLT_MAX;
               for (const unsigned int idx : primitive->m_mesh.m_indices)
                  planeDist = min(planeDist, planeNormal.Dot(vertices[idx]));

               float minx = FLT_MAX; // min/max along the x axis
               float miny = FLT_MAX; // min/max along planeYAxis
               float maxx = -FLT_MAX;
               float maxy = -FLT_MAX;
               const vec3 planeYAxis(0.f, planeNormal.z, -planeNormal.y); //= CrossProduct(planeNormal, vec3(1.f, 0.f, 0.f));
               for (const unsigned int idx : primitive->m_mesh.m_indices)
                  if (const float proj = planeNormal.Dot(vertices[idx]); proj < planeDist + 1.f)
                  {
                     const float px = vertices[idx].x; // since we aligned the x axis, planeXAxis is (1, 0, 0)
                     const float py = vertices[idx].Dot(planeYAxis);
                     minx = min(minx, px);
                     maxx = max(maxx, px);
                     miny = min(miny, py);
                     maxy = max(maxy, py);
                  }
               const float backglassWidth = maxx - minx;
               const float backglassHeight = maxy - miny;
               if (backglassWidth > 0.f && backglassHeight > 0.f)
               {
                  Flasher *const backglass = (Flasher *)EditableRegistry::CreateAndInit(ItemTypeEnum::eItemFlasher, this, 0.f, 0.f);
                  if (backglass)
                  {
                     backglass->m_name = GetUniqueName(primitive->GetName());
                     backglass->m_onLoadExpectedPartGroup = primitive->m_onLoadExpectedPartGroup;
                     backglass->Scale(backglassWidth / 100.f, backglassHeight / 100.f, Vertex2D { },
                        true); // We should gather the base flasher size from the object instead of guessing its default value
                     vec3 center = planeDist * planeNormal;
                     center += (miny + 0.5f * backglassHeight) * planeYAxis;
                     center.x += (minx + 0.5f * backglassWidth); // since planeXAxis is (1, 0, 0)
                     backglass->Translate(Vertex2D(center.x, center.y));
                     backglass->m_d.m_height = center.z;
                     backglass->m_d.m_rotX = -180.f - RADTOANG(atan2(planeNormal.y, planeNormal.z)); // since planeXAxis is (1, 0, 0)
                     backglass->m_d.m_renderMode = FlasherData::EXT_RENDER;
                     backglass->m_d.m_renderStyle = VPXWindowId::VPXWINDOW_Backglass;
                     backglass->m_d.m_depthBias = primitive->m_d.m_depthBias;
                     backglass->m_d.m_isVisible = primitive->m_d.m_visible;
                     primitive->m_d.m_visible = false;
                     PLOGW << "Primitive '" << primitive->GetName() << "' used as a deprecated VR backglass was hidden and an external renderer flasher named '"
                           << backglass->GetName() << "' was added. This may cause script issues.";
                     AddPart(backglass);
                     backglass->Release();
                  }
               }
            }
         }
      }
   }
   // Drop failed loads before searching for duplicates (the name is stored in the stream, so identify them by stream)
   for (size_t i = 0; i < m_vsound.size(); i++)
      if (m_vsound[i] == nullptr)
      {
         PLOGE << "Failed to load table sound at index" << i;
      }
   std::erase(m_vsound, nullptr);
   for (size_t i = 0; i < m_vimage.size(); i++)
      if (m_vimage[i] == nullptr)
      {
         PLOGE << "Failed to load table image at index" << i;
      }
   std::erase(m_vimage, nullptr);
   if (!m_vsound.empty())
      for (size_t i = 0; i < m_vsound.size(); ++i)
      {
         const VPX::Sound *sound = m_vsound[i];
         if (i < m_vsound.size() - 1)
         {
            for (size_t i2 = i + 1; i2 < m_vsound.size(); ++i2)
               if (StrCompareNoCase(sound->GetName(), m_vsound[i2]->GetName()))
               {
                  PLOGW << "Duplicate sound name found: " << sound->GetName() << ", dropping it!";
                  delete m_vsound[i2];
                  m_vsound.erase(m_vsound.begin() + i2);
                  --i2;
               }
         }
      }
   if (!m_vimage.empty())
      for (size_t i = 0; i < m_vimage.size(); ++i)
      {
         const Texture *image = m_vimage[i];
         if (i < m_vimage.size() - 1)
         {
            for (size_t i2 = i + 1; i2 < m_vimage.size(); ++i2)
               if (StrCompareNoCase(image->m_name, m_vimage[i2]->m_name))
               {
                  PLOGW << "Duplicate image name found: " << image->GetName() << ", dropping it!";
                  delete m_vimage[i2];
                  m_vimage.erase(m_vimage.begin() + i2);
                  --i2;
               }
         }
      }
   if (!m_vfont.empty())
      for (size_t i = 0; i < m_vfont.size(); ++i)
      {
         if (PinFont *font = m_vfont[i]; font == nullptr)
         {
            PLOGE << "Failed to load one of the table fonts";
            m_vfont.erase(m_vfont.begin() + i);
            --i;
         }
         else if (m_tableEditor)
            m_tableEditor->OnFontAdded(font);
      }

   PLOGI << "Images, Sounds, Fonts and Parts loaded"; // For profiling

   // Resolve layer names once all part & collection names are known as they must be unique but this constraint was added in 10.9.0 when adding hierarchical PartGroup
   parts = GetParts();
   vector<string> functions;
   vector<string> identifiers;
   ParseScript(GetScript(), functions, identifiers, [](const string&, int) {});
   for (auto part : parts)
   {
      if (const string& requestedLayerName = part->m_onLoadExpectedPartGroup; !requestedLayerName.empty())
      {
         string layerName = requestedLayerName;
         auto partGroupF = std::ranges::find_if(m_vedit,
            [&layerName](const IEditable *editable) { return (editable->GetItemType() == ItemTypeEnum::eItemPartGroup) && StrCompareNoCase(editable->GetIScriptable()->m_name, layerName); });
         // If part group was not already added, we need to check if the name is conflicting with other editables, collections or script declarations
         int renameIndex = 1;
         bool layerPostpend = false;
         while (partGroupF == m_vedit.end())
         {
            const string tmp = lowerCase(layerName);
            const bool nameIsUnique =
                  IsNameUnique(layerName)
               && std::ranges::find(functions, tmp) == functions.end()
               && std::ranges::find(identifiers, tmp) == identifiers.end();
            if (nameIsUnique)
               break;

            // Postpend "layer" to keep alphabetic order of layer
            if (!layerPostpend && !layerName.ends_with("_Layer"sv))
            {
               layerPostpend = true;
               layerName += "_Layer"sv;
            }
            else
            {
               size_t lastNonDigit = layerName.length();
               while (lastNonDigit > 0 && layerName[lastNonDigit - 1] >= '0' && layerName[lastNonDigit - 1] <= '9')
                  lastNonDigit--;
               if (lastNonDigit < layerName.length() && layerName.length() - lastNonDigit <= 9)
               {
                  // If it ends by a number, then inc the number (bounded digit count to keep stoi in range)
                  const string numberStr = layerName.substr(lastNonDigit);
                  const int number = std::stoi(numberStr);
                  layerName.resize(lastNonDigit); // base
                  renameIndex = max(renameIndex, number + 1);
               }
               else
               {
                  // If not, add it
                  layerName += '_';
               }
               layerName += std::format("{:03d}", renameIndex);
               renameIndex += 1;
            }

            partGroupF = std::ranges::find_if(m_vedit,
               [&layerName](const IEditable *editable) { return (editable->GetItemType() == ItemTypeEnum::eItemPartGroup) && StrCompareNoCase(editable->GetIScriptable()->m_name, layerName); });
         }
         // Set or create implicit PartGroups (that is to say, PartGroups corresponding to legacy layers)
         if (partGroupF != m_vedit.end())
         {
            part->SetPartGroup(static_cast<PartGroup *>(*partGroupF));
         }
         else if (PartGroup *const newGroup = static_cast<PartGroup *>(EditableRegistry::CreateAndInit(eItemPartGroup, this, 0, 0)); newGroup)
         {
            if (requestedLayerName != layerName)
            {
               PLOGI << "Layer name '" << requestedLayerName << "' was replaced by '" << layerName
                     << "' as this name is already used by another table element";
            }
            newGroup->m_name = layerName;
            AddPart(newGroup);
            newGroup->Release();
            part->SetPartGroup(newGroup);
         }
      }
   }

   // Since 10.9.0, layers have been replaced by groups with properties, keep partgroups at the beginning of the editable list.
   std::ranges::stable_partition(m_vedit.begin(), m_vedit.end(), [](IEditable *p) { return p->GetItemType() == ItemTypeEnum::eItemPartGroup; });

   // Resolve collection parts
   for (auto pcol : m_vcollection)
      pcol->InitPostLoad(this);

   SanitizePhysicsData();
}

void PinTable::ApplyLoadedVersionFixups(const int loadfileversion)
{
   if (loadfileversion < 1030) // the m_fGlossyImageLerp part was included first with 10.3, so set all previously saved materials to the old default
      for (size_t i = 0; i < m_materials.size(); ++i)
         m_materials[i]->m_fGlossyImageLerp = 1.f;

   if (loadfileversion < 1040) // the m_fThickness part was included first with 10.4, so set all previously saved materials to the old default
      for (size_t i = 0; i < m_materials.size(); ++i)
         m_materials[i]->m_fThickness = 0.05f;

   if (loadfileversion < 1072) // playfield meshes were always forced as collidable until 10.7.1
      for (auto pEdit : m_vedit)
         if (pEdit->GetItemType() == ItemTypeEnum::eItemPrimitive && (((Primitive *)pEdit)->IsPlayfield()))
         {
            Primitive* const prim = (Primitive *)pEdit;
            prim->put_IsToy(FTOVB(false));
            prim->put_Collidable(FTOVB(true));
         }

   // reflections were hardcoded without render probe before 10.8.0
   RenderProbe *pf_reflection_probe = GetRenderProbe(RenderProbe::PLAYFIELD_REFLECTION_RENDERPROBE_NAME);
   if (pf_reflection_probe == nullptr)
   {
      pf_reflection_probe = new RenderProbe();
      pf_reflection_probe->SetName(RenderProbe::PLAYFIELD_REFLECTION_RENDERPROBE_NAME);
      pf_reflection_probe->SetReflectionMode(RenderProbe::ReflectionMode::REFL_DYNAMIC);
      m_vrenderprobe.push_back(pf_reflection_probe);
   }
   constexpr vec4 plane{0.f, 0.f, 1.f, 0.f};
   pf_reflection_probe->SetType(RenderProbe::PLANE_REFLECTION);
   pf_reflection_probe->SetReflectionPlane(plane);
   pf_reflection_probe->SetReflectionNoLightmaps(true);

   if (loadfileversion < 1080)
   {
      // Glass was horizontal before 10.8
      m_glassBottomHeight = m_glassTopHeight;

      // Detect lights with scripted ball shadows implementation attached (i.e. VPW dynamic ball shadow template: 'DynamicSources' collection), see the ball shadows snippet below
      const bool legacyBallShadows = m_settings.GetPlayer_LegacyTableBallShadows();
      ankerl::unordered_dense::set<const IEditable *> scriptedShadowSources;
      if (legacyBallShadows)
         for (const Collection *const collection : m_vcollection)
            if (StrCompareNoCase(collection->m_name, "DynamicSources"))
               scriptedShadowSources.insert(collection->GetParts().begin(), collection->GetParts().end());

      for (size_t i = 0; i < m_vedit.size(); ++i)
      {
         if (m_vedit[i]->GetItemType() == ItemTypeEnum::eItemPrimitive && (((Primitive *)m_vedit[i])->m_d.m_disableLightingBelow != 1.0f))
         {
            Primitive *const prim = (Primitive *)m_vedit[i];
            // Before 10.8 alpha channel of texture was discarded if material transparency was 1, in turn leading to disabling lighting from below.
            Material* mat = GetMaterial(prim->m_d.m_szMaterial);
            if (mat && (!mat->m_bOpacityActive || mat->m_fOpacity == 1.0f))
               prim->m_d.m_disableLightingBelow = 1.0f;
         }
         if (m_vedit[i]->GetItemType() == ItemTypeEnum::eItemPrimitive && (((Primitive *)m_vedit[i])->IsPlayfield()))
         {
            Primitive* const prim = (Primitive *)m_vedit[i];
            // playfield meshes were always processed as static until 10.8.0 (more precisely, directly rendered before everything else even in camera mode, then skipped when rendering all parts)
            prim->m_d.m_staticRendering = true;
            // since playfield were always rendered before bulb light buffer until 10.8, they would never have transmitted light
            prim->m_d.m_disableLightingBelow = 1.0f;
            // playfield meshes were always forced as visible until 10.8.0
            prim->put_Visible(FTOVB(true));
            // playfield meshes were always drawn before other transparent parts until 10.8.0
            prim->m_d.m_depthBias = 100000.0f;
            // playfield meshes did not handle backfaces until 10.8.0
            prim->m_d.m_backfacesEnabled = false;
         }
         if (m_vedit[i]->GetItemType() == ItemTypeEnum::eItemLight)
         {
            Light* const light = (Light *)m_vedit[i];
            // Before 10.8, lights would never be reflected
            light->m_d.m_reflectionEnabled = false;
            // Before 10.8, lights did not have a z coordinate for the light emission point: classic lights where renderer at surface+0.1, bulb light at surface+halo height+0.1
            // This needs to be preserved to avoid changing the light falloff curve, so we set up with the same definition (the 0.1 offset on z axis being applied when rendering to avoid z fighting)
            light->m_d.m_height = light->m_d.m_BulbLight ? light->m_d.m_bulbHaloHeight : 0.0f;
            if (!light->m_d.m_BulbLight)
            {
               // Before 10.8, classic light could not have a bulb mesh so force it off
               light->m_d.m_showBulbMesh = false;
               // Before 10.8, classic light could not have ball reflection so force it off
               light->m_d.m_showReflectionOnBall = false;
            }
            // Before 10.8, bulb mesh visibility was combined with lightmap visibility (i.e. a hidden light could be reflecting but not have a bulb mesh). Note that light visible property was only accessible through script
            if (!light->m_d.m_visible)
               light->m_d.m_showBulbMesh = false;
            // Optional (LegacyTableBallShadows): ray traced ball shadows from bulb lights as in 10.7.X, before 10.8 made them a per-light option.
            // Not from large lights (falloff 500+, about half the table: e.g. GI hacks), backdrop lights (backdrop space, not table space like the balls)
            // or lights with scripted ball shadows
            if (legacyBallShadows && light->m_d.m_BulbLight && light->m_d.m_falloff < 500.f && !light->m_desktopBackdrop && !scriptedShadowSources.contains(light))
               light->m_d.m_shadows = ShadowMode::RAYTRACED_BALL_SHADOWS;
         }
      }
   }

   if (loadfileversion < 1081)
   {
      // Rename layers that have been automatically converted to group if there aren't any name conflict (checking for collection objects, as well as script variable names)
      const string script = lowerCase(GetScript());
      std::ranges::for_each(m_vedit,
         [&](IEditable *editable)
         {
            if (editable->GetItemType() != eItemPartGroup)
               return;
            const string& name = editable->GetName();
            if (!name.starts_with("Layer_"sv))
               return;
            const string shortName = name.substr(6);
            if (shortName.empty() || !IsNameUnique(shortName) || StrCompareNoCase(shortName, m_name))
               return; // Conflict with a part, collection, global or the table name (not registered yet)
            if ((shortName.find_first_not_of("0123456789") != string::npos) && script.find(lowerCase(shortName)) != string::npos) //!!
               return; // (Potential) conflict with a script variable
            RenamePart(editable, shortName);
         });
   }

   // Since 10.9.0, Flashers are allowed on a 2D backdrop, with advanced rendering capabilities.
   /* This code would replace a DMD textbox by a flasher. It is deactivated since it would break scripting (but does anyone script this ?)
   for (size_t i = 0; i < m_vedit.size(); ++i)
   {
      if (m_vedit[i]->GetItemType() == ItemTypeEnum::eItemTextbox)
      {
         Textbox *const textbox = (Textbox *)m_vedit[i];
         if (textbox->m_d.m_isDMD || StrFindNoCase(textbox->m_d.m_text, "DMD"s) != string::npos)
         {
            RemovePart(textbox);
            Flasher* const dmd = (Flasher *)EditableRegistry::CreateAndInit(ItemTypeEnum::eItemFlasher, this, 0, 0);
            RemovePart(dmd);
            dmd->m_name = textbox->m_name;
            dmd->UpdatePoint(0, textbox->m_d.m_v1.x, textbox->m_d.m_v1.y);
            dmd->UpdatePoint(1, textbox->m_d.m_v1.x, textbox->m_d.m_v2.y);
            dmd->UpdatePoint(2, textbox->m_d.m_v2.x, textbox->m_d.m_v2.y);
            dmd->UpdatePoint(3, textbox->m_d.m_v2.x, textbox->m_d.m_v1.y);
            dmd->m_desktopBackdrop = true;
            dmd->m_d.m_isVisible = textbox->m_d.m_visible;
            dmd->m_d.m_renderMode = FlasherData::DMD;
            dmd->m_d.m_renderStyle = 0; // Legacy rendering style
            dmd->m_d.m_imagealignment = ImageModeWrap;
            dmd->m_d.m_color = textbox->m_d.m_fontcolor;
            dmd->m_d.m_addBlend = FlasherData::AB_NONE;
            dmd->m_d.m_modulate_vs_add = 1.f; // Actually alpha
            dmd->m_d.m_alpha = static_cast<int>(100.f * textbox->m_d.m_intensity_scale); // Actually brightness
            dmd->m_d.m_intensity_scale = 1.f; // Actually brightness scale
            dmd->m_vCollection.insert(dmd->m_vCollection.begin(), textbox->m_vCollection.begin(), textbox->m_vCollection.end());
            for (Collection *const pcollection : textbox->m_vCollection)
            {
               pcollection->RemovePart(textbox);
               pcollection->AddPart(dmd);
            }
            m_vedit[i] = dmd;
            AddPart(dmd);
            PLOGI << "Textbox used as DMD replaced by a flasher (name=" << dmd->m_name << ')';
            break;
         }
      }
   }*/

   // Do not consider properties converted to settings as changes to avoid creating an ini for each opened old table (they will be imported again as they are part of the VPX file)
   m_settings.SetModified(false);
}

static vector<std::filesystem::path> ListPackFolder(const JSONSerializer::Deserializer &pack, const std::filesystem::path &folder)
{
   vector<std::filesystem::path> entries;
   for (const std::filesystem::path &entry : pack.ListFiles())
   {
      const std::filesystem::path rel = entry.lexically_relative(folder);
      if (!rel.empty() && *rel.begin() != "..")
         entries.push_back(entry);
   }
   std::ranges::sort(entries);
   return entries;
}

// Lists the JSON files of a pack folder, sorted for deterministic processing order
static vector<std::filesystem::path> ListPackJSONFolder(const JSONSerializer::Deserializer &pack, const std::filesystem::path &folder)
{
   vector<std::filesystem::path> entries = ListPackFolder(pack, folder);
   entries.erase(std::remove_if(entries.begin(), entries.end(), [](const std::filesystem::path &entry) { return entry.extension() != ".json"; }), entries.end());
   return entries;
}

// Pack-relative path as stored inside JSON documents: UTF-8 with '/' separators (portable across platforms)
static string PackPathToJSON(const std::filesystem::path &path)
{
   string s = PathToUTF8(path);
   std::ranges::replace(s, '\\', '/');
   return s;
}

// Compares two pack documents for content equality: numbers are compared by value across the
// integer/unsigned/float storage types (serializing the same value may produce different types)
static bool PackDocContentsEqual(const nlohmann::json &a, const nlohmann::json &b)
{
   if (a.is_object() && b.is_object())
   {
      if (a.size() != b.size())
         return false;
      for (const auto &[key, value] : a.items())
      {
         const auto it = b.find(key);
         if (it == b.end() || !PackDocContentsEqual(value, it.value()))
            return false;
      }
      return true;
   }
   if (a.is_array() && b.is_array())
   {
      if (a.size() != b.size())
         return false;
      for (size_t i = 0; i < a.size(); i++)
         if (!PackDocContentsEqual(a[i], b[i]))
            return false;
      return true;
   }
   if (a.is_number() && b.is_number())
      return a.get<double>() == b.get<double>();
   return a == b;
}

// Finds the binary file a sidecar document refers to, as the sibling file sharing the sidecar's file stem
static std::filesystem::path PackSidecarDataFile(const std::filesystem::path &sidecarPath, const vector<std::filesystem::path> &folderEntries)
{
   for (const std::filesystem::path &entry : folderEntries)
      if (entry.extension() != ".json" && entry.parent_path() == sidecarPath.parent_path() && entry.stem() == sidecarPath.stem())
         return entry;
   return {};
}

// Tracks the file names already written to a pack, to resolve collisions including on case insensitive filesystems
struct PackFilePool
{
   std::filesystem::path Unique(const std::filesystem::path &folder, const string &baseName, const string &ext)
   {
      return folder / (UniqueStem(folder, baseName, { ext }) + ext);
   }
   // Reserves a file stem free for all the given extensions (a data file and its sidecar must share their stem)
   string UniqueStem(const std::filesystem::path &folder, const string &baseName, std::initializer_list<string> exts)
   {
      const auto isUsed = [this, &folder, &exts](const string &stem)
      {
         return std::ranges::any_of(exts, [this, &folder, &stem](const string &ext)
            { return std::ranges::find(used, lowerCase(PathToUTF8(folder / (stem + ext)))) != used.end(); });
      };
      string stem = baseName;
      for (int index = 2; isUsed(stem); ++index)
         stem = baseName + '_' + std::to_string(index);
      for (const string &ext : exts)
         used.push_back(lowerCase(PathToUTF8(folder / (stem + ext))));
      return stem;
   }
   vector<string> used; // Lower case, as packs may be saved to case insensitive file systems
};

// An item's name is its pack file stem: the document only stores it when they differ (sanitized or made unique)
static void SetPackDocName(nlohmann::ordered_json &doc, const string &name, const std::filesystem::path &file)
{
   if (PathToUTF8(file.stem()) != name)
      doc["name"] = name;
}

// Builds the JSON document of a table asset (material, render probe), which saves itself as an element of a table array
static nlohmann::ordered_json BuildPackTableAssetDoc(JSONSerializer::Serializer *const pack, const char *const arrayField, const char *const typeName, const std::function<void(JSONObjectWriter &)> &save)
{
   JSONObjectWriter writer(eItemTable, pack);
   save(writer);
   if (writer.HasError())
      return nullptr;
   const nlohmann::ordered_json &fields = writer.Json();
   nlohmann::ordered_json doc;
   doc["$type"] = typeName;
   if (fields.contains(arrayField) && fields[arrayField].is_array() && !fields[arrayField].empty())
      doc.update(fields[arrayField][0]);
   else if (fields.is_object())
      doc.update(fields); // The root object declared itself as the document
   doc.erase("name"); // The name is the file name
   return doc;
}

// Builds the JSON document of a pack entity: "$type" first, then the serialized fields, the name being the file name
static nlohmann::ordered_json BuildPackDoc(JSONSerializer::Serializer *const pack, int nodeKind, const char *const typeName, const std::function<void(JSONObjectWriter &)> &save)
{
   JSONObjectWriter writer(nodeKind, pack);
   save(writer);
   if (writer.HasError())
      return nullptr;
   nlohmann::ordered_json doc;
   doc["$type"] = typeName;
   if (const nlohmann::ordered_json &fields = writer.Json(); fields.is_object())
      doc.update(fields);
   doc.erase("name"); // The name is the file name
   return doc;
}

// Writes the GLB mesh file of a primitive part to the pack, referenced from its JSON document
static void WritePackMesh(JSONSerializer::Serializer &pack, PackFilePool &pool, IEditable *const part, nlohmann::ordered_json &doc)
{
   Primitive *const prim = static_cast<Primitive *>(part);
   if (!prim->m_d.m_use3DMesh)
      return;
   const std::filesystem::path meshFile = pool.Unique("meshes", JSONSerializer::SanitizeFileName(part->GetName()), ".glb"s);
   vector<uint8_t> meshData;
   if (prim->m_mesh.SaveGLB(meshData))
   {
      pack.AddBinaryFile(meshFile, std::move(meshData));
      doc["mesh"] = PackPathToJSON(meshFile);
   }
   else
   {
      // E.g. a mesh which failed to load: the pack's mesh file is kept as it is (the reload looks for it by the part name)
      PLOGE << "Failed to save the mesh of \"" << part->GetName() << '"';
      pack.KeepExisting(meshFile);
   }
}

// Writes an image to the pack: the original file bytes alongside a JSON sidecar holding the import metadata
static void WritePackImage(JSONSerializer::Serializer &pack, PackFilePool &pool, const Texture *const tex)
{
   string ext = lowerCase(PathToUTF8(tex->GetFilePath().extension()));
   if (ext.empty() || ext == ".json")
      ext = ".png";
   const string stem = pool.UniqueStem("images", JSONSerializer::SanitizeFileName(tex->m_name), { ext, ".json"s });
   const std::filesystem::path dataFile = std::filesystem::path("images") / (stem + ext);
   pack.AddBinaryFile(dataFile, vector<uint8_t>(tex->GetFileRaw(), tex->GetFileRaw() + tex->GetFileSize()));
   nlohmann::ordered_json sidecar;
   sidecar["$type"] = "image";
   SetPackDocName(sidecar, tex->m_name, dataFile);
   sidecar["import_path"] = PathToUTF8(tex->GetFilePath());
   sidecar["width"] = tex->m_width.load();
   sidecar["height"] = tex->m_height.load();
   sidecar["alpha_test"] = tex->m_alphaTestValue * 255.f; // 0..255 scale, negative when disabled
   sidecar["opaque"] = tex->IsOpaque();
   pack.AddTextFile(std::filesystem::path("images") / (stem + ".json"), sidecar.dump(2));
}

// Writes a sound to the pack: the original file bytes alongside a JSON sidecar holding the import properties
static void WritePackSound(JSONSerializer::Serializer &pack, PackFilePool &pool, const VPX::Sound *const pps)
{
   string ext = lowerCase(PathToUTF8(pps->GetImportPath().extension()));
   if (ext.empty() || ext == ".json")
      ext = ".wav";
   const string stem = pool.UniqueStem("sounds", JSONSerializer::SanitizeFileName(pps->GetName()), { ext, ".json"s });
   const std::filesystem::path dataFile = std::filesystem::path("sounds") / (stem + ext);
   pack.AddBinaryFile(dataFile, vector<uint8_t>(pps->GetFileRaw(), pps->GetFileRaw() + pps->GetFileSize()));
   nlohmann::ordered_json sidecar;
   sidecar["$type"] = "sound";
   SetPackDocName(sidecar, pps->GetName(), dataFile);
   sidecar["import_path"] = PathToUTF8(pps->GetImportPath());
   sidecar["output_target"] = pps->GetOutputTarget() == VPX::SNDOUT_BACKGLASS ? "backglass" : "playfield";
   sidecar["volume_offset"] = pps->GetVolume();
   sidecar["left_right_offset"] = pps->GetPan();
   sidecar["rear_front_offset"] = pps->GetFrontRearFade(); // -100 is full rear, +100 is full front
   pack.AddTextFile(std::filesystem::path("sounds") / (stem + ".json"), sidecar.dump(2));
}

// Writes a font to the pack: the raw file bytes alongside a JSON sidecar holding the import properties
static void WritePackFont(JSONSerializer::Serializer &pack, PackFilePool &pool, const PinFont *const font)
{
   string ext = lowerCase(PathToUTF8(font->m_path.extension()));
   if (ext.empty() || ext == ".json")
      ext = ".ttf";
   const string stem = pool.UniqueStem("fonts", JSONSerializer::SanitizeFileName(font->m_name), { ext, ".json"s });
   const std::filesystem::path dataFile = std::filesystem::path("fonts") / (stem + ext);
   pack.AddBinaryFile(dataFile, font->m_buffer);
   nlohmann::ordered_json sidecar;
   sidecar["$type"] = "font";
   SetPackDocName(sidecar, font->m_name, dataFile);
   sidecar["import_path"] = PathToUTF8(font->m_path);
   pack.AddTextFile(std::filesystem::path("fonts") / (stem + ".json"), sidecar.dump(2));
}

// Writes the manifest identifying the pack format and its version
static void WritePackManifest(JSONSerializer::Serializer &pack, const string &name, const string &author, const string &version, const string &description)
{
   nlohmann::ordered_json manifest;
   manifest["$type"] = "manifest";
   manifest["file_format"] = "vpinball-pack";
   manifest["file_version"] = JSONSerializer::kFormatVersion;
   manifest["name"] = name;
   manifest["author"] = author;
   manifest["version"] = version;
   manifest["description"] = description;
   time_t hourMachine;
   time(&hourMachine);
   tm local_hour;
   localtime_s(&local_hour, &hourMachine);
   char buffer[256];
   asctime_s(buffer, std::size(buffer), &local_hour);
   string saveDate(buffer);
   while (!saveDate.empty() && (saveDate.back() == '\n' || saveDate.back() == '\r'))
      saveDate.pop_back();
   manifest["save_date"] = saveDate;
   pack.AddTextFile("manifest.json"s, manifest.dump(2));
}

// Loads the TableInfo and custom tags of a VPZ pack from its table.json document
static void LoadJSONTableInfo(PinTable *const table, const nlohmann::ordered_json &doc)
{
   table->m_tableName = doc.value("table_name", ""s);
   table->m_author = doc.value("author", ""s);
   table->m_version = doc.value("table_version", ""s);
   table->m_releaseDate = doc.value("release_date", ""s);
   table->m_authorEMail = doc.value("author_email", ""s);
   table->m_webSite = doc.value("web_site", ""s);
   table->m_blurb = doc.value("blurb", ""s);
   table->m_description = doc.value("description", ""s);
   table->m_rules = doc.value("rules", ""s);
   table->m_numTimesSaved = doc.value("save_rev", 0u);
   table->m_customInfo.clear();
   if (const nlohmann::json tags = doc.value("custom_tags", nlohmann::json::object()); tags.is_object())
      for (const auto &[tag, tagContent] : tags.items())
         if (tagContent.is_string())
            table->m_customInfo.emplace_back(tag, tagContent.get<string>());
}

HRESULT PinTable::LoadGameFromJSONPack(VPXFileFeedback &feedback)
{
   const auto pack = JSONSerializer::CreateReader(m_filename);
   if (pack == nullptr)
      return E_FAIL;
   JSONSerializer::RecordingDeserializer recording(*pack);
   const HRESULT hr = LoadGameFromJSONPack(recording, feedback);

   // Folder packs track the files they hold: the files consumed by the load are the format files of
   // the session (the deletion authority of a save), classified files come from the sidecar, anything
   // else is unclassified and reported to the user (it would otherwise be at risk on save)
   std::error_code ec;
   if (std::filesystem::is_directory(m_filename, ec) && !ec)
   {
      m_packInventory = std::make_unique<PackInventory>(m_filename);
      m_packInventory->LoadSidecar();
      m_packInventory->MarkFormatFiles(recording.ReadFiles());
      m_packInventory->ReportUnclassified(PackInventory::ListVisibleFiles(m_filename), true);
   }
   return hr;
}

// Loads a pack through the given deserializer (a decorated one may be used, e.g. to remap asset names on import)
HRESULT PinTable::LoadGameFromJSONPack(JSONSerializer::Deserializer &packRef, VPXFileFeedback &feedback)
{
   JSONSerializer::Deserializer *const pack = &packRef;

   // The manifest identifies the pack format and its version
   string content;
   if (!pack->ReadTextFile("manifest.json"s, content))
   {
      ShowError(std::format("\"{}\" is not a valid VPZ table (missing manifest.json)", PathToUTF8(m_filename)));
      return STG_E_FILENOTFOUND;
   }
   try
   {
      const nlohmann::json manifest = nlohmann::json::parse(content);
      const string format = manifest.value("file_format", ""s);
      const int formatVersion = manifest.value("file_version", 0);
      if (format != "vpinball-pack")
      {
         ShowError(std::format("Unsupported file format \"{}\" in \"{}\"", format, PathToUTF8(m_filename)));
         return E_FAIL;
      }
      if (formatVersion > JSONSerializer::kFormatVersion)
      {
         ShowError(std::format("This table uses a newer VPZ file format (version {}). Please update Visual Pinball.", formatVersion));
         return E_FAIL;
      }
   }
   catch (const nlohmann::json::exception &e)
   {
      ShowError(std::format("Invalid manifest.json in \"{}\": {}", PathToUTF8(m_filename), e.what()));
      return E_FAIL;
   }

   // Table definition (a partial pack may omit it, in which case its content is loaded into a default table)
   nlohmann::ordered_json tableDoc;
   nlohmann::json materialList;
   nlohmann::json probeList;
   if (pack->ReadTextFile("table.json"s, content))
   {
      try
      {
         tableDoc = nlohmann::ordered_json::parse(content);
      }
      catch (const nlohmann::json::exception &e)
      {
         ShowError(std::format("Invalid table.json in \"{}\": {}", PathToUTF8(m_filename), e.what()));
         return E_FAIL;
      }
      LoadJSONTableInfo(this, tableDoc);
      // Materials are saved as asset files of the pack (in materials/): table.json only keeps the ordered name list
      materialList = tableDoc.value("materials", nlohmann::json::array());
      tableDoc.erase("materials");
      // Render probes are saved as asset files of the pack (in renderprobes/): table.json only keeps the ordered name list
      probeList = tableDoc.value("renderprobes", nlohmann::json::array());
      tableDoc.erase("renderprobes");
      JSONObjectReader tableReader(tableDoc, eItemTable, pack, CURRENT_FILE_FORMAT_VERSION);
      Load(tableReader);
      if (tableReader.HasError())
      {
         PLOGE << "Errors while loading the table definition of \"" << PathToUTF8(m_filename) << '"';
      }
   }
   else
   {
      PLOGW << "\"" << PathToUTF8(m_filename) << "\" is a partial VPZ pack without a table definition";
      SetLoadDefaults();
      memset(m_loadTemp, 0, sizeof(m_loadTemp));
   }

   // Ordered name lists, persisted in table.json to preserve item order, completed by any
   // additional file of the pack folder (to support externally authored packs). Entries are
   // resolved to their file which is the sanitized name (file resolution is a loader concern)
   const auto namedList = [&pack](const nlohmann::json &list, const std::filesystem::path &folder)
   {
      vector<std::pair<std::filesystem::path, string>> items; // (pack file, unique name)
      vector<std::filesystem::path> claimed;
      if (list.is_array())
         for (const nlohmann::json &item : list)
         {
            if (!item.is_string())
               continue;
            const string name = item.get<string>();
            const std::filesystem::path file = folder / (JSONSerializer::SanitizeFileName(name) + ".json");
            if (!pack->Exists(file))
            {
               PLOGW << "No file found for " << folder << " entry \"" << name << '"';
            }
            else if (std::ranges::find(claimed, file) == claimed.end())
            {
               items.emplace_back(file, name);
               claimed.push_back(file);
            }
         }
      for (const std::filesystem::path &entry : ListPackJSONFolder(*pack, folder))
         if (std::ranges::find(claimed, entry) == claimed.end())
            items.emplace_back(entry, PathToUTF8(entry.stem()));
      return items;
   };

   const auto collectionItems = namedList(tableDoc.is_object() ? tableDoc.value("collections", nlohmann::json::array()) : nlohmann::json::array(), "collections");
   const auto partItems = namedList(tableDoc.is_object() ? tableDoc.value("parts", nlohmann::json::array()) : nlohmann::json::array(), "parts");
   const vector<std::filesystem::path> soundEntries = ListPackFolder(*pack, "sounds");
   const vector<std::filesystem::path> imageEntries = ListPackFolder(*pack, "images");
   const vector<std::filesystem::path> fontEntries = ListPackFolder(*pack, "fonts");

   feedback.SetLength(static_cast<unsigned int>(collectionItems.size() + partItems.size() + soundEntries.size() + imageEntries.size() + fontEntries.size()));
   std::atomic_int nLoadedItems = 0;

   // Materials, saved as asset files of the pack (in materials/)
   for (const auto &[file, name] : namedList(materialList, "materials"))
   {
      try
      {
         string matContent;
         if (!pack->ReadTextFile(file, matContent))
            throw std::runtime_error("File not found in pack");
         nlohmann::ordered_json matDoc = nlohmann::ordered_json::parse(matContent);
         matDoc["name"] = matDoc.value("name", name); // The name is the file name
         Material *const mat = new Material();
         JSONObjectReader reader(matDoc, JSONSerializer::kMaterialNode, pack, CURRENT_FILE_FORMAT_VERSION);
         mat->Load(reader);
         if (reader.HasError())
         {
            PLOGE << "Errors while loading material \"" << PathToUTF8(file) << '"';
            pack->MarkUnconsumed(file);
            delete mat;
         }
         else
            m_materials.push_back(mat);
      }
      catch (const std::exception &e)
      {
         PLOGE << "Failed to load material \"" << PathToUTF8(file) << "\": " << e.what();
         pack->MarkUnconsumed(file);
      }
   }

   // Render probes, saved as asset files of the pack (in renderprobes/)
   for (const auto &[file, name] : namedList(probeList, "renderprobes"))
   {
      try
      {
         string probeContent;
         if (!pack->ReadTextFile(file, probeContent))
            throw std::runtime_error("File not found in pack");
         nlohmann::ordered_json probeDoc = nlohmann::ordered_json::parse(probeContent);
         probeDoc["name"] = probeDoc.value("name", name); // The name is the file name
         RenderProbe *const probe = new RenderProbe();
         JSONObjectReader reader(probeDoc, JSONSerializer::kRenderProbeNode, pack, CURRENT_FILE_FORMAT_VERSION);
         probe->Load(reader);
         if (reader.HasError())
         {
            PLOGE << "Errors while loading render probe \"" << PathToUTF8(file) << '"';
            pack->MarkUnconsumed(file);
            delete probe;
         }
         else
            m_vrenderprobe.push_back(probe);
      }
      catch (const std::exception &e)
      {
         PLOGE << "Failed to load render probe \"" << PathToUTF8(file) << "\": " << e.what();
         pack->MarkUnconsumed(file);
      }
   }

   // Load collections before the parts as parts need them to resolve their membership
   for (const auto &[collectionFile, collectionName] : collectionItems)
   {
      try
      {
         if (!pack->ReadTextFile(collectionFile, content))
            throw std::runtime_error("File not found in pack");
         nlohmann::ordered_json doc = nlohmann::ordered_json::parse(content);
         doc["name"] = doc.value("name", collectionName); // The name is the file name
         CComObject<Collection> *pcol;
         CComObject<Collection>::CreateInstance(&pcol);
         pcol->AddRef();
         JSONObjectReader reader(doc, eItemCollection, pack, CURRENT_FILE_FORMAT_VERSION);
         pcol->Load(reader);
         if (reader.HasError())
	 {
            PLOGE << "Errors while loading collection \"" << PathToUTF8(collectionFile) << '"';
	 }
         if (pcol->m_name.empty() || !IsNameUnique(pcol->m_name))
         {
            const string oldName = pcol->m_name;
            pcol->m_name = GetUniqueName(oldName.empty() ? "Collection"s : oldName);
            PLOGW << "Duplicate collection name found: " << oldName << " renamed it to " << pcol->m_name;
         }
         AddCollection(pcol);
         pcol->Release();
      }
      catch (const std::exception &e)
      {
         PLOGE << "Failed to load collection \"" << PathToUTF8(collectionFile) << "\": " << e.what();
         pack->MarkUnconsumed(collectionFile);
      }
      feedback.SetProgress(++nLoadedItems);
   }

   // Load all parts concurrently
   vector<IEditable *> parts(partItems.size());
   {
      progschj::ThreadPool pool(IsNetworkPath(m_filename) ? 1 : g_app->GetLogicalNumberOfProcessors());
      for (size_t i = 0; i < partItems.size(); ++i)
      {
         pool.enqueue_block(
            [this, i, &partItems, &parts, &nLoadedItems, pack]
            {
               ++nLoadedItems;
               const std::filesystem::path &partFile = partItems[i].first;
               try
               {
                  string partContent;
                  if (!pack->ReadTextFile(partFile, partContent))
                     return;
                  nlohmann::ordered_json doc = nlohmann::ordered_json::parse(partContent);
                  doc["name"] = doc.value("name", partItems[i].second); // The name is the file name
                  const int type = JSONSerializer::GetPartTypeFromName(doc.value("$type", ""s));
                  IEditable *const piedit = EditableRegistry::Create(static_cast<ItemTypeEnum>(type));
                  if (piedit == nullptr)
                  {
                     PLOGE << "Unsupported part type \"" << doc.value("$type", ""s) << "\" in \"" << PathToUTF8(partFile) << '"';
                     pack->MarkUnconsumed(partFile);
                     return;
                  }
                  piedit->m_onLoadExpectedPartGroup.clear();
                  JSONObjectReader reader(doc, type, pack, CURRENT_FILE_FORMAT_VERSION);
                  piedit->Load(reader);
                  if (reader.HasError())
                  {
                     PLOGE << "Errors while loading part \"" << PathToUTF8(partFile) << '"';
                     pack->MarkUnconsumed(partFile);
                     delete piedit;
                     return;
                  }
                  // Primitive meshes are stored as external GLTF binary files
                  if (piedit->GetItemType() == eItemPrimitive)
                  {
                     Primitive *const prim = static_cast<Primitive *>(piedit);
                     if (prim->m_d.m_use3DMesh && prim->m_mesh.m_vertices.empty())
                     {
                        const string partName = doc.value("name", ""s);
                        std::filesystem::path meshFile = PathFromUTF8(doc.value("mesh", ""s));
                        if (meshFile.empty() && !partName.empty())
                           meshFile = std::filesystem::path("meshes") / (JSONSerializer::SanitizeFileName(partName) + ".glb");
                        vector<uint8_t> meshData;
                        if (meshFile.empty() || !pack->ReadBinaryFile(meshFile, meshData) || !prim->m_mesh.LoadGLB(meshData.data(), meshData.size()))
			{
                           PLOGE << "Failed to load the mesh of \"" << partName << "\" from \"" << PathToUTF8(meshFile) << '"';
                           if (!meshFile.empty())
                              pack->MarkUnconsumed(meshFile);
			}
                     }
                  }
                  parts[i] = piedit;
               }
               catch (const std::exception &e)
               {
                  PLOGE << "Failed to load part \"" << PathToUTF8(partFile) << "\": " << e.what();
                  pack->MarkUnconsumed(partFile);
               }
            });
      }
      // Wait, updating the progress bar on the UI thread
      while (pool.has_work_in_flight())
      {
         SDL_Delay(10);
         feedback.SetProgress(nLoadedItems);
      }
   }

   // Images: original binary files plus their JSON sidecar holding the import metadata
   {
      vector<std::filesystem::path> consumedFiles;
      const auto loadImage = [this, &pack, &consumedFiles](const nlohmann::json &sidecar, const std::filesystem::path &dataFile, const string &defaultName)
      {
         vector<uint8_t> data;
         if (!pack->ReadBinaryFile(dataFile, data))
         {
            PLOGE << "Missing image data file \"" << PathToUTF8(dataFile) << '"';
            return;
         }
         consumedFiles.push_back(dataFile);
         const string name = sidecar.value("name", defaultName);
         nlohmann::ordered_json texDoc;
         texDoc["name"] = name;
         texDoc["path"] = sidecar.value("import_path", PackPathToJSON(dataFile));
         if (sidecar.contains("width"sv) && sidecar.contains("height"sv))
         {
            texDoc["width"] = sidecar["width"];
            texDoc["height"] = sidecar["height"];
         }
         else
         {
            // Missing size: decode the image data to get it
            const auto imageBuffer = BaseTexture::CreateFromData(data.data(), data.size());
            if (imageBuffer == nullptr)
            {
               PLOGE << "Failed to load image \"" << name << "\": invalid image data";
               pack->MarkUnconsumed(dataFile);
               return;
            }
            texDoc["width"] = imageBuffer->m_realWidth;
            texDoc["height"] = imageBuffer->m_realHeight;
         }
         for (const char *key : { "alpha_test", "opaque", "link" })
            if (sidecar.contains(key))
               texDoc[key] = sidecar[key];
         // Image data block, using the PinBinary serialization field ordering (size before data)
         nlohmann::ordered_json binDoc;
         binDoc["name"] = name;
         binDoc["path"] = sidecar.value("import_path", PackPathToJSON(dataFile));
         binDoc["size"] = static_cast<int>(data.size());
         binDoc["data"] = PackPathToJSON(dataFile);
         texDoc["image"] = binDoc;
         JSONObjectReader reader(texDoc, JSONSerializer::kTextureNode, pack, CURRENT_FILE_FORMAT_VERSION);
         Texture *const tex = Texture::CreateFromObjectReader(reader, this);
         if (reader.HasError())
	 {
            PLOGE << "Errors while loading image \"" << name << '"';
	 }
         if (tex != nullptr)
            m_vimage.push_back(tex);
         else
            pack->MarkUnconsumed(dataFile);
      };
      for (const std::filesystem::path &entry : imageEntries)
      {
         if (entry.extension() != ".json")
            continue;
         try
         {
            string sidecarContent;
            const nlohmann::json sidecar = pack->ReadTextFile(entry, sidecarContent) ? nlohmann::json::parse(sidecarContent) : nlohmann::json::object();
            const std::filesystem::path dataFile = PackSidecarDataFile(entry, imageEntries);
            if (dataFile.empty())
            {
               PLOGE << "Missing data file for image sidecar \"" << PathToUTF8(entry) << '"';
               pack->MarkUnconsumed(entry);
            }
            else
               loadImage(sidecar, dataFile, PathToUTF8(entry.stem()));
         }
         catch (const std::exception &e)
         {
            PLOGE << "Failed to load image \"" << PathToUTF8(entry) << "\": " << e.what();
            pack->MarkUnconsumed(entry);
         }
         feedback.SetProgress(++nLoadedItems);
      }
      // Plain binary files without a sidecar are loaded with default properties
      for (const std::filesystem::path &entry : imageEntries)
      {
         if (entry.extension() == ".json" || std::ranges::find(consumedFiles, entry) != consumedFiles.end())
            continue;
         loadImage(nlohmann::json::object(), entry, PathToUTF8(entry.stem()));
         feedback.SetProgress(++nLoadedItems);
      }
   }

   // Sounds: original binary files plus their JSON sidecar holding the import properties
   {
      vector<std::filesystem::path> consumedFiles;
      const auto loadSound = [this, &pack, &consumedFiles](const nlohmann::json &sidecar, const std::filesystem::path &dataFile, const string &defaultName)
      {
         vector<uint8_t> data;
         if (!pack->ReadBinaryFile(dataFile, data))
         {
            PLOGE << "Missing sound data file \"" << PathToUTF8(dataFile) << '"';
            return;
         }
         consumedFiles.push_back(dataFile);
         const string name = sidecar.value("name", defaultName);
         VPX::Sound *const pps = new VPX::Sound(name, PathFromUTF8(sidecar.value("import_path", PackPathToJSON(dataFile))), data);
         const string outputTarget = sidecar.value("output_target", "playfield"s);
         pps->SetOutputTarget(outputTarget == "backglass" ? VPX::SNDOUT_BACKGLASS : VPX::SNDOUT_TABLE);
         pps->SetVolume(sidecar.value("volume_offset", 0));
         pps->SetPan(sidecar.value("left_right_offset", 0));
         pps->SetFrontRearFade(sidecar.value("rear_front_offset", 0));
         m_vsound.push_back(pps);
      };
      for (const std::filesystem::path &entry : soundEntries)
      {
         if (entry.extension() != ".json")
            continue;
         try
         {
            string sidecarContent;
            const nlohmann::json sidecar = pack->ReadTextFile(entry, sidecarContent) ? nlohmann::json::parse(sidecarContent) : nlohmann::json::object();
            const std::filesystem::path dataFile = PackSidecarDataFile(entry, soundEntries);
            if (dataFile.empty())
            {
               PLOGE << "Missing data file for sound sidecar \"" << PathToUTF8(entry) << '"';
               pack->MarkUnconsumed(entry);
            }
            else
               loadSound(sidecar, dataFile, PathToUTF8(entry.stem()));
         }
         catch (const std::exception &e)
         {
            PLOGE << "Failed to load sound \"" << PathToUTF8(entry) << "\": " << e.what();
            pack->MarkUnconsumed(entry);
         }
         feedback.SetProgress(++nLoadedItems);
      }
      // Plain binary files without a sidecar are loaded with default properties
      for (const std::filesystem::path &entry : soundEntries)
      {
         if (entry.extension() == ".json" || std::ranges::find(consumedFiles, entry) != consumedFiles.end())
            continue;
         loadSound(nlohmann::json::object(), entry, PathToUTF8(entry.stem()));
         feedback.SetProgress(++nLoadedItems);
      }
   }

   // Fonts: raw binary files plus their optional JSON sidecar
   {
      vector<std::filesystem::path> consumedFiles;
      const auto loadFont = [this, &pack, &consumedFiles](const nlohmann::json &sidecar, const std::filesystem::path &dataFile, const string &defaultName)
      {
         vector<uint8_t> data;
         if (!pack->ReadBinaryFile(dataFile, data))
         {
            PLOGE << "Missing font data file \"" << PathToUTF8(dataFile) << '"';
            return;
         }
         consumedFiles.push_back(dataFile);
         PinFont *const font = new PinFont();
         font->m_name = sidecar.value("name", defaultName);
         font->m_path = PathFromUTF8(sidecar.value("import_path", PackPathToJSON(dataFile)));
         font->m_buffer = std::move(data);
         m_vfont.push_back(font);
      };
      for (const std::filesystem::path &entry : fontEntries)
      {
         if (entry.extension() != ".json")
            continue;
         try
         {
            string sidecarContent;
            const nlohmann::json sidecar = pack->ReadTextFile(entry, sidecarContent) ? nlohmann::json::parse(sidecarContent) : nlohmann::json::object();
            const std::filesystem::path dataFile = PackSidecarDataFile(entry, fontEntries);
            if (dataFile.empty())
            {
               PLOGE << "Missing data file for font sidecar \"" << PathToUTF8(entry) << '"';
               pack->MarkUnconsumed(entry);
            }
            else
               loadFont(sidecar, dataFile, PathToUTF8(entry.stem()));
         }
         catch (const std::exception &e)
         {
            PLOGE << "Failed to load font \"" << PathToUTF8(entry) << "\": " << e.what();
            pack->MarkUnconsumed(entry);
         }
         feedback.SetProgress(++nLoadedItems);
      }
      // Plain binary files without a sidecar are loaded with default properties
      for (const std::filesystem::path &entry : fontEntries)
      {
         if (entry.extension() == ".json" || std::ranges::find(consumedFiles, entry) != consumedFiles.end())
            continue;
         loadFont(nlohmann::json::object(), entry, PathToUTF8(entry.stem()));
         feedback.SetProgress(++nLoadedItems);
      }
   }

   FinalizeLoadedParts(parts);
   ApplyLoadedVersionFixups(CURRENT_FILE_FORMAT_VERSION);
   return S_OK;
}

HRESULT PinTable::SaveToJSON(const std::filesystem::path &path, VPXFileFeedback &feedback)
{
   const SavingScope savingScope(m_savingActive);

   m_packSaveReport = PackSaveReport();
   // The inventory snapshot is taken by PrepareSave when the save runs on a worker thread; direct callers (synchronous saves) take it here
   std::optional<PackInventory::Snapshot> snapshot;
   if (m_packSaveSnapshot)
      snapshot = std::move(m_packSaveSnapshot);
   else if (m_packInventory)
      snapshot = m_packInventory->TakeSnapshot();
   m_packSaveSnapshot.reset();
   const PackInventory::Snapshot *packSnapshot = snapshot ? &*snapshot : nullptr;
   const auto pack = JSONSerializer::CreateWriter(path, true, packSnapshot, &m_packSaveReport);
   int csaveditems = 0;
   feedback.SetLength(static_cast<unsigned int>(m_vedit.size() + m_vsound.size() + m_vimage.size() + m_vfont.size() + m_vcollection.size()));

   PackFilePool pool;

   // Parts, saved in z-order, with PartGroups first (see the VPX saving path for why)
   vector<string> partNames;
   partNames.reserve(m_vedit.size());
   vector<IEditable *> parts = m_vedit; // On a copy: the save may run on a worker thread and must not change the table
   std::ranges::stable_partition(parts.begin(), parts.end(), [](IEditable *piedit) { return piedit->GetItemType() == eItemPartGroup; });
   for (IEditable *const piedit : parts)
   {
      const ItemTypeEnum type = piedit->GetItemType();
      if (type == eItemDragPoint || IsPlayerSessionObject(piedit)) // Dragpoints are saved inside their owning part, session objects are not part of the table
         continue;
      nlohmann::ordered_json doc = BuildPackDoc(pack.get(), (int)type, JSONSerializer::GetPartTypeName(type), [piedit](JSONObjectWriter &w) { piedit->Save(w, false); });
      if (doc.is_null())
         return E_FAIL;
      // Primitive meshes are stored as external GLTF binary files
      if (type == eItemPrimitive)
         WritePackMesh(*pack, pool, piedit, doc);
      const std::filesystem::path file = pool.Unique("parts", JSONSerializer::SanitizeFileName(piedit->GetName().empty() ? "part"s : piedit->GetName()), ".json"s);
      SetPackDocName(doc, piedit->GetName(), file);
      partNames.push_back(PathToUTF8(file.stem())); // The ordered lists of table.json refer to the pack files
      pack->AddTextFile(file, doc.dump(2));
      feedback.SetProgress(++csaveditems);
   }

   // Collections
   vector<string> collectionNames;
   collectionNames.reserve(m_vcollection.size());
   for (Collection *const pcol : m_vcollection)
   {
      nlohmann::ordered_json doc = BuildPackDoc(pack.get(), eItemCollection, "collection", [pcol](JSONObjectWriter &w) { pcol->Save(w, false); });
      if (doc.is_null())
         return E_FAIL;
      const std::filesystem::path file = pool.Unique("collections", JSONSerializer::SanitizeFileName(pcol->m_name), ".json"s);
      SetPackDocName(doc, pcol->m_name, file);
      collectionNames.push_back(PathToUTF8(file.stem()));
      pack->AddTextFile(file, doc.dump(2));
      feedback.SetProgress(++csaveditems);
   }

   // Table definition with all its persisted properties, the table infos and the custom tags
   {
      JSONObjectWriter writer(eItemTable, pack.get());
      Save(writer, false);
      if (writer.HasError())
         return E_FAIL;
      nlohmann::ordered_json doc;
      doc["$type"] = "table";
      doc.update(writer.Json());
      // Table information, stored in a dedicated TableInfo storage in the VPX file format
      doc["table_name"] = m_tableName;
      doc["author"] = m_author;
      doc["table_version"] = m_version;
      doc["release_date"] = m_releaseDate;
      doc["author_email"] = m_authorEMail;
      doc["web_site"] = m_webSite;
      doc["blurb"] = m_blurb;
      doc["description"] = m_description;
      doc["rules"] = m_rules;
      time_t hourMachine;
      time(&hourMachine);
      tm local_hour;
      localtime_s(&local_hour, &hourMachine);
      char buffer[256];
      asctime_s(buffer, std::size(buffer), &local_hour);
      string dateSaved(buffer);
      while (!dateSaved.empty() && (dateSaved.back() == '\n' || dateSaved.back() == '\r'))
         dateSaved.pop_back();
      doc["date_saved"] = dateSaved;
      doc["save_rev"] = m_numTimesSaved; // Incremented by PrepareSave (or the Win32 AutoSave)
      // Materials are saved as asset files of the pack (in materials/), table.json keeps the ordered name list
      if (doc.contains("materials"))
      {
         nlohmann::ordered_json materialNames = nlohmann::ordered_json::array();
         for (nlohmann::ordered_json &matDoc : doc["materials"])
         {
            const string matName = matDoc.value("name", ""s);
            matDoc.erase("name"); // The name is the file name
            nlohmann::ordered_json fileDoc;
            fileDoc["$type"] = "material";
            fileDoc.update(matDoc);
            const std::filesystem::path file = pool.Unique("materials", JSONSerializer::SanitizeFileName(matName), ".json"s);
            SetPackDocName(fileDoc, matName, file);
            pack->AddTextFile(file, fileDoc.dump(2));
            materialNames.push_back(PathToUTF8(file.stem()));
         }
         doc["materials"] = materialNames;
      }
      // Render probes are saved as asset files of the pack (in renderprobes/), table.json keeps the ordered name list
      if (doc.contains("renderprobes"))
      {
         nlohmann::ordered_json probeNames = nlohmann::ordered_json::array();
         for (nlohmann::ordered_json &probeDoc : doc["renderprobes"])
         {
            const string probeName = probeDoc.value("name", ""s);
            probeDoc.erase("name"); // The name is the file name
            nlohmann::ordered_json fileDoc;
            fileDoc["$type"] = "renderprobe";
            fileDoc.update(probeDoc);
            const std::filesystem::path file = pool.Unique("renderprobes", JSONSerializer::SanitizeFileName(probeName), ".json"s);
            SetPackDocName(fileDoc, probeName, file);
            pack->AddTextFile(file, fileDoc.dump(2));
            probeNames.push_back(PathToUTF8(file.stem()));
         }
         doc["renderprobes"] = probeNames;
      }
      doc["parts"] = partNames;
      doc["collections"] = collectionNames;
      nlohmann::ordered_json tags = nlohmann::ordered_json::object();
      for (const auto &[tag, tagContent] : m_customInfo)
         tags[tag] = tagContent;
      doc["custom_tags"] = tags;
      pack->AddTextFile("table.json"s, doc.dump(2));
   }

   // Images, with the original file bytes and a JSON sidecar holding the import metadata
   for (const Texture *const tex : m_vimage)
   {
      WritePackImage(*pack, pool, tex);
      feedback.SetProgress(++csaveditems);
   }

   // Sounds, with the original file bytes and a JSON sidecar holding the import properties
   for (const VPX::Sound *const pps : m_vsound)
   {
      WritePackSound(*pack, pool, pps);
      feedback.SetProgress(++csaveditems);
   }

   // Fonts, with the raw file bytes and a JSON sidecar holding the import properties
   for (const PinFont *const font : m_vfont)
   {
      WritePackFont(*pack, pool, font);
      feedback.SetProgress(++csaveditems);
   }

   WritePackManifest(*pack, m_tableName, m_author, m_version, m_blurb);

   return pack->Finalize() ? S_OK : E_FAIL;
}

// Saves a partial pack holding only the given parts, completed by their part group ancestors, the members of
// the selected part groups, and the assets they reference by name (materials, render probes, collections, images, sounds, fonts)
HRESULT PinTable::SavePartsToJSONPack(const std::filesystem::path &path, const vector<IEditable *> &selection, VPXFileFeedback &feedback)
{
   const SavingScope savingScope(m_savingActive);

   const auto pack = JSONSerializer::CreateWriter(path, false); // Merges into an existing folder pack, keeping its other items
   PackFilePool pool;

   // The exported set is the selection completed by the members of the selected part groups and the group ancestors of the selected parts
   ankerl::unordered_dense::set<IEditable *> exported(selection.begin(), selection.end());
   for (IEditable *const part : m_vedit)
      for (PartGroup *group = part->GetPartGroup(); group != nullptr && !exported.contains(part); group = group->GetPartGroup())
         if (exported.contains(group))
            exported.insert(part);
   for (IEditable *const part : selection)
      for (PartGroup *group = part->GetPartGroup(); group != nullptr; group = group->GetPartGroup())
         exported.insert(group);

   feedback.SetLength(static_cast<unsigned int>(exported.size() + m_vsound.size() + m_vimage.size() + m_vfont.size() + m_vcollection.size()));
   int csaveditems = 0;

   // Parts, in z-order, with PartGroups first (see the VPX saving path for why)
   vector<IEditable *> parts;
   std::ranges::copy_if(m_vedit, std::back_inserter(parts), [&exported](IEditable *const part) { return exported.contains(part); });
   std::ranges::stable_partition(parts, [](IEditable *const part) { return part->GetItemType() == eItemPartGroup; });
   vector<nlohmann::ordered_json> partDocs;
   ankerl::unordered_dense::set<string> partNames;
   for (IEditable *const part : parts)
   {
      const ItemTypeEnum type = part->GetItemType();
      if (type == eItemDragPoint) // Dragpoints are saved inside their owning part
         continue;
      nlohmann::ordered_json doc = BuildPackDoc(pack.get(), (int)type, JSONSerializer::GetPartTypeName(type), [part](JSONObjectWriter &w) { part->Save(w, false); });
      if (doc.is_null())
         return E_FAIL;
      // Primitive meshes are stored as external GLTF binary files
      if (type == eItemPrimitive)
         WritePackMesh(*pack, pool, part, doc);
      const std::filesystem::path file = pool.Unique("parts", JSONSerializer::SanitizeFileName(part->GetName().empty() ? "part"s : part->GetName()), ".json"s);
      SetPackDocName(doc, part->GetName(), file);
      partNames.insert(part->GetName());
      pack->AddTextFile(file, doc.dump(2));
      partDocs.push_back(std::move(doc));
      feedback.SetProgress(++csaveditems);
   }

   // Collections of the table keep only their exported members, and are dropped when none is exported
   for (Collection *const pcol : m_vcollection)
   {
      nlohmann::ordered_json doc = BuildPackDoc(pack.get(), eItemCollection, "collection", [pcol](JSONObjectWriter &w) { pcol->Save(w, false); });
      if (doc.is_null())
         return E_FAIL;
      nlohmann::ordered_json members = nlohmann::ordered_json::array();
      for (const nlohmann::ordered_json &name : doc["parts"])
         if (partNames.contains(name.get<string>()))
            members.push_back(name);
      if (members.empty())
         continue;
      doc["parts"] = members;
      const std::filesystem::path file = pool.Unique("collections", JSONSerializer::SanitizeFileName(pcol->m_name), ".json"s);
      SetPackDocName(doc, pcol->m_name, file);
      pack->AddTextFile(file, doc.dump(2));
      feedback.SetProgress(++csaveditems);
   }

   // Asset references are resolved by name: every asset whose name appears in an exported part is included in the pack
   ankerl::unordered_dense::set<string> referenced;
   const std::function<void(const nlohmann::ordered_json &)> collectStrings = [&referenced, &collectStrings](const nlohmann::ordered_json &node)
   {
      for (const auto &item : node)
         if (item.is_string())
            referenced.insert(item.get<string>());
         else if (item.is_object() || item.is_array())
            collectStrings(item);
   };
   for (const nlohmann::ordered_json &doc : partDocs)
      collectStrings(doc);
   for (Material *const mat : m_materials)
      if (referenced.contains(mat->m_name))
      {
         nlohmann::ordered_json doc = BuildPackTableAssetDoc(pack.get(), "materials", "material", [mat](JSONObjectWriter &w) { mat->Save(w, false); });
         if (doc.is_null())
            return E_FAIL;
         const std::filesystem::path file = pool.Unique("materials", JSONSerializer::SanitizeFileName(mat->m_name), ".json"s);
         SetPackDocName(doc, mat->m_name, file);
         pack->AddTextFile(file, doc.dump(2));
         feedback.SetProgress(++csaveditems);
      }
   for (RenderProbe *const probe : m_vrenderprobe)
      if (referenced.contains(probe->GetName()))
      {
         nlohmann::ordered_json doc = BuildPackTableAssetDoc(pack.get(), "renderprobes", "renderprobe", [probe](JSONObjectWriter &w) { probe->Save(w, false); });
         if (doc.is_null())
            return E_FAIL;
         const std::filesystem::path file = pool.Unique("renderprobes", JSONSerializer::SanitizeFileName(probe->GetName()), ".json"s);
         SetPackDocName(doc, probe->GetName(), file);
         pack->AddTextFile(file, doc.dump(2));
      }
   for (const Texture *const tex : m_vimage)
      if (referenced.contains(tex->m_name))
      {
         WritePackImage(*pack, pool, tex);
         feedback.SetProgress(++csaveditems);
      }
   for (const VPX::Sound *const pps : m_vsound)
      if (referenced.contains(pps->GetName()))
      {
         WritePackSound(*pack, pool, pps);
         feedback.SetProgress(++csaveditems);
      }
   for (const PinFont *const font : m_vfont)
      if (referenced.contains(font->m_name))
      {
         WritePackFont(*pack, pool, font);
         feedback.SetProgress(++csaveditems);
      }

   WritePackManifest(*pack, PathToUTF8(path.stem()), ""s, ""s, ""s);

   return pack->Finalize() ? S_OK : E_FAIL;
}

// Imports the parts of another table (typically a partial VPZ pack) into this table:
// assets are merged by name, part and collection names are made unique, authored part groups are kept
vector<IEditable *> PinTable::ImportParts(PinTable *const source, PartGroup *const targetGroup)
{
   // Move all the parts of the source table, keeping their authored part groups
   const vector<IEditable *> imported = source->m_vedit;
   for (IEditable *const part : imported)
   {
      part->AddRef();
      source->RemovePart(part);
      // If the original name is not yet used, use that one, otherwise add/increase the suffix until we find a name that's not used yet
      if (!IsNameUnique(part->GetName()))
      {
         const string input = part->GetName();
         size_t lastNonDigit = input.length();
         while (lastNonDigit > 0 && input[lastNonDigit - 1] >= '0' && input[lastNonDigit - 1] <= '9')
            --lastNonDigit;
         part->SetName(GetUniqueName(input.substr(0, lastNonDigit)));
      }
      if (part->GetPartGroup() == nullptr)
         part->SetPartGroup(targetGroup);
      AddPart(part);
      part->Release();
   }

   // Merge the collections: same named collections get their members merged into the existing one
   const vector<CComObject<Collection> *> collections = source->m_vcollection;
   for (CComObject<Collection> *const pcol : collections)
   {
      Collection *existing = nullptr;
      for (Collection *const col : m_vcollection)
         if (StrCompareNoCase(col->m_name, pcol->m_name))
            existing = col;
      if (existing == nullptr)
      {
         if (!IsNameUnique(pcol->m_name))
            pcol->m_name = GetUniqueName(pcol->m_name);
         pcol->AddRef();
         AddCollection(pcol);
         std::erase(source->m_vcollection, pcol);
         pcol->Release(); // Release the source table ownership, kept by this table
      }
      else
      {
         for (IEditable *const member : pcol->GetParts())
            if (std::ranges::find(existing->GetParts(), member) == existing->GetParts().end())
            {
               member->m_vCollection.push_back(existing);
               member->m_viCollection.push_back(static_cast<int>(existing->GetParts().size()));
               existing->AddPart(member);
            }
         // Detach the skipped collection from its members as it is released with the source table
         for (IEditable *const member : pcol->GetParts())
         {
            const auto it = std::ranges::find(member->m_vCollection, static_cast<Collection *>(pcol));
            if (it != member->m_vCollection.end())
            {
               member->m_viCollection.erase(member->m_viCollection.begin() + (it - member->m_vCollection.begin()));
               member->m_vCollection.erase(it);
            }
         }
      }
   }

   // Merge the assets shared by name: this table's asset wins on name conflicts
   const auto mergeAssets = [](auto &src, auto &dst, const auto &exists)
   {
      for (auto it = src.begin(); it != src.end();)
      {
         if (exists(*it))
            ++it;
         else
         {
            dst.push_back(*it);
            it = src.erase(it);
         }
      }
   };
   mergeAssets(source->m_vimage, m_vimage, [this](const Texture *const tex) { return GetImage(tex->m_name) != nullptr; });
   mergeAssets(source->m_vsound, m_vsound, [this](const VPX::Sound *const sound) { return GetSound(sound->GetName()) != nullptr; });
   mergeAssets(source->m_vfont, m_vfont,
      [this](const PinFont *const font) { return std::ranges::find_if(m_vfont, [font](const PinFont *const f) { return StrCompareNoCase(f->m_name, font->m_name); }) != m_vfont.end(); });
   mergeAssets(source->m_materials, m_materials, [this](const Material *const mat)
      { return std::ranges::find_if(m_materials, [mat](const Material *const m) { return StrCompareNoCase(m->m_name, mat->m_name); }) != m_materials.end(); });
   mergeAssets(source->m_vrenderprobe, m_vrenderprobe, [this](const RenderProbe *const probe) { return GetRenderProbe(probe->GetName()) != nullptr; });

   // A running session looks assets up through hash maps built at its start: add the merged ones
   if (g_pplayer && g_pplayer->m_ptable == this)
      SetupLookUpTables(true);

   return imported;
}

namespace
{

// JSON fields of part documents holding a reference to each type of asset (asset references are name based)
const std::map<std::filesystem::path, ankerl::unordered_dense::set<string>> &AssetRefFieldNames()
{
   static const std::map<std::filesystem::path, ankerl::unordered_dense::set<string>> fields = {
      { "images"s, { "image"s, "side_image"s, "image_b"s, "normal_map"s, "env_image"s, "ball_image"s, "backdrop_image_0"s, "backdrop_image_1"s, "backdrop_image_2"s } },
      { "sounds"s, { "sound"s } },
      { "fonts"s, { "font"s } },
      { "materials"s,
         { "material"s, "base_material"s, "side_material"s, "top_material"s, "ring_material"s, "rubber_material"s, "skirt_material"s, "sling_shot_material"s, "physics_material"s,
            "playfield_material"s } },
   };
   return fields;
}

// Pack deserializer decorator renaming assets: their files are renamed to unique names and the
// references to them in the part documents are rewritten to the new names
class RenamingDeserializer final : public JSONSerializer::Deserializer
{
public:
   RenamingDeserializer(std::unique_ptr<JSONSerializer::Deserializer> inner, const std::map<std::filesystem::path, std::map<string, string>> &renames)
      : m_inner(std::move(inner))
   {
      for (const auto &[folder, names] : renames)
         for (const auto &[oldName, newName] : names)
            m_renames[folder][lowerCase(oldName)] = newName;
      for (const std::filesystem::path &file : m_inner->ListFiles())
      {
         const auto folder = m_renames.find(file.parent_path());
         if (folder != m_renames.end())
         {
            const auto name = folder->second.find(lowerCase(PathToUTF8(file.stem())));
            if (name != folder->second.end())
            {
               m_files.emplace(file.parent_path() / PathFromUTF8(name->second + PathToUTF8(file.extension())), file);
               continue;
            }
         }
         m_files.emplace(file, file);
      }
      for (const auto &[renamed, original] : m_files)
         if (renamed != original)
            m_oldToNew[original] = renamed;
   }

   bool Exists(const std::filesystem::path &path) const override { return m_files.contains(path); }

   std::vector<std::filesystem::path> ListFiles() const override
   {
      std::vector<std::filesystem::path> files;
      files.reserve(m_files.size());
      for (const auto &[renamed, original] : m_files)
         files.push_back(renamed);
      return files;
   }

   bool ReadBinaryFile(const std::filesystem::path &path, std::vector<uint8_t> &data) const override
   {
      const auto it = m_files.find(path);
      if (it == m_files.end() || !m_inner->ReadBinaryFile(it->second, data))
         return false;
      // Documents referencing the renamed assets must have their references updated to the new names:
      // - asset reference fields in every document (part documents, but also table settings and render probes)
      // - the "name" field of renamed asset documents (saved when the name differs from the file stem)
      // - the asset name lists of the table document (file stems ordered by asset type)
      if (StrCompareNoCase(PathToUTF8(it->first.extension()), ".json"))
      {
         try
         {
            nlohmann::ordered_json doc = nlohmann::ordered_json::parse(data.begin(), data.end());
            bool rewritten = false;
            RewriteAssetRefs(doc);
            rewritten = true;
            if (it->first != it->second && it->first.parent_path() != "parts" && doc.contains("name"))
            {
               doc["name"] = PathToUTF8(it->first.stem());
               rewritten = true;
            }
            if (doc.is_object())
               for (nlohmann::ordered_json::iterator field = doc.begin(); field != doc.end(); ++field)
                  if (field.value().is_array())
                     for (nlohmann::ordered_json &entry : field.value())
                        if (entry.is_string())
                           if (const auto renamed = m_oldToNew.find(PathFromUTF8(field.key()) / (entry.get<string>() + ".json")); renamed != m_oldToNew.end())
                           {
                              entry = PathToUTF8(renamed->second.stem());
                              rewritten = true;
                           }
            if (rewritten)
            {
               const string content = doc.dump(2);
               data.assign(content.begin(), content.end());
            }
         }
         catch (const nlohmann::json::exception &)
         {
         }
      }
      return true;
   }

private:
   void RewriteAssetRefs(nlohmann::ordered_json &node) const
   {
      if (node.is_array())
      {
         for (nlohmann::ordered_json &item : node)
            RewriteAssetRefs(item);
         return;
      }
      if (!node.is_object())
         return;
      for (auto it = node.begin(); it != node.end(); ++it)
         if (it.value().is_string())
         {
            for (const auto &[folder, fieldNames] : AssetRefFieldNames())
               if (fieldNames.contains(it.key()))
               {
                  const auto folderIt = m_renames.find(folder);
                  if (folderIt != m_renames.end())
                     if (const auto nameIt = folderIt->second.find(lowerCase(it.value().get<string>())); nameIt != folderIt->second.end())
                        it.value() = nameIt->second;
                  break;
               }
         }
         else
            RewriteAssetRefs(it.value());
   }

   std::unique_ptr<JSONSerializer::Deserializer> m_inner;
   std::map<std::filesystem::path, std::map<string, string>> m_renames; // asset folder -> lowercased old name -> new name
   std::map<std::filesystem::path, std::filesystem::path> m_files; // renamed pack file -> original pack file
   std::map<std::filesystem::path, std::filesystem::path> m_oldToNew; // original pack file -> renamed pack file
};

}

std::unique_ptr<JSONSerializer::Deserializer> PinTable::CreateImportDeserializer(const std::filesystem::path &filename, const PartImportMergeStrategy strategy)
{
   auto pack = JSONSerializer::CreateReader(filename);
   if (pack == nullptr || strategy == PartImportMergeStrategy::ExistingWins)
      return pack;

   // Detect the incoming assets that conflict on import: a same named asset exists with a different content
   const vector<std::filesystem::path> files = pack->ListFiles();
   const auto readJSON = [&pack](const std::filesystem::path &file)
   {
      string content;
      try
      {
         return pack->ReadTextFile(file, content) ? nlohmann::json::parse(content) : nlohmann::json();
      }
      catch (const nlohmann::json::exception &)
      {
         return nlohmann::json();
      }
   };
   const auto sameData = [&pack, &files](const std::filesystem::path &sidecarFile, const uint8_t *const data, const size_t size)
   {
      const std::filesystem::path dataFile = PackSidecarDataFile(sidecarFile, files);
      vector<uint8_t> packData;
      return !dataFile.empty() && pack->ReadBinaryFile(dataFile, packData) && packData.size() == size && memcmp(packData.data(), data, size) == 0;
   };
   const auto sidecars = [&files](const std::filesystem::path &folder)
   {
      vector<std::filesystem::path> entries;
      for (const std::filesystem::path &file : files)
         if (file.parent_path() == folder && StrCompareNoCase(PathToUTF8(file.extension()), ".json"))
            entries.push_back(file);
      return entries;
   };
   const auto fileStems = [&files](const std::filesystem::path &folder)
   {
      ankerl::unordered_dense::set<string> names;
      for (const std::filesystem::path &file : files)
         if (file.parent_path() == folder)
            names.insert(lowerCase(PathToUTF8(file.stem())));
      return names;
   };

   std::map<std::filesystem::path, std::map<string, string>> renames;
   ankerl::unordered_dense::set<string> used; // New names already assigned, across all the asset types
   const auto uniqueName = [this, &used](const string &name, const ankerl::unordered_dense::set<string> &packNames, const std::function<bool(const string &)> &exists)
   {
      for (int index = 2;; ++index)
      {
         const string candidate = name + '_' + std::to_string(index);
         if (!exists(candidate) && !packNames.contains(lowerCase(candidate)) && !used.contains(lowerCase(candidate)) && IsNameUnique(candidate))
            return candidate;
      }
   };
   const auto addRename = [&renames, &used](const std::filesystem::path &folder, const string &name, const string &newName)
   {
      renames[folder][name] = newName;
      used.insert(lowerCase(newName));
   };

   // Images: same name but different content (or different import properties)
   {
      const ankerl::unordered_dense::set<string> packNames = fileStems("images"s);
      for (const std::filesystem::path &sidecarFile : sidecars("images"s))
      {
         const string name = PathToUTF8(sidecarFile.stem());
         const Texture *const tex = GetImage(name);
         if (tex == nullptr)
            continue;
         const nlohmann::json sidecar = readJSON(sidecarFile);
         // Compares the data itself (older packs' 'md5' is ignored: it may be stale after an edit of the image file)
         bool equal = sidecar.is_object() && sameData(sidecarFile, tex->GetFileRaw(), tex->GetFileSize());
         if (equal)
            if (const nlohmann::json v = sidecar.value("alpha_test", nlohmann::json()); !v.is_number() || fabsf(v.get<float>() - tex->m_alphaTestValue * 255.f) > 0.5f)
               equal = false;
         if (equal)
            if (const nlohmann::json v = sidecar.value("opaque", nlohmann::json()); !v.is_boolean() || v.get<bool>() != tex->IsOpaque())
               equal = false;
         if (!equal)
            addRename("images"s, name, uniqueName(name, packNames, [this](const string &n) { return GetImage(n) != nullptr; }));
      }
   }

   // Sounds: same name but different data or playback properties
   {
      const ankerl::unordered_dense::set<string> packNames = fileStems("sounds"s);
      for (const std::filesystem::path &sidecarFile : sidecars("sounds"s))
      {
         const string name = PathToUTF8(sidecarFile.stem());
         const VPX::Sound *const sound = GetSound(name);
         if (sound == nullptr)
            continue;
         const nlohmann::json sidecar = readJSON(sidecarFile);
         if (!sidecar.is_object() || !sameData(sidecarFile, sound->GetFileRaw(), sound->GetFileSize())
            || sidecar.value("output_target", ""s) != (sound->GetOutputTarget() == VPX::SNDOUT_BACKGLASS ? "backglass"s : "playfield"s)
            || sidecar.value("volume_offset", INT_MIN) != sound->GetVolume() || sidecar.value("left_right_offset", INT_MIN) != sound->GetPan()
            || sidecar.value("rear_front_offset", INT_MIN) != sound->GetFrontRearFade())
            addRename("sounds"s, name, uniqueName(name, packNames, [this](const string &n) { return GetSound(n) != nullptr; }));
      }
   }

   // Fonts: same name but different file content
   {
      const ankerl::unordered_dense::set<string> packNames = fileStems("fonts"s);
      for (const std::filesystem::path &sidecarFile : sidecars("fonts"s))
      {
         const string name = PathToUTF8(sidecarFile.stem());
         const auto it = std::ranges::find_if(m_vfont, [&name](const PinFont *const font) { return StrCompareNoCase(font->m_name, name); });
         if (it == m_vfont.end())
            continue;
         const nlohmann::json sidecar = readJSON(sidecarFile);
         if (!sidecar.is_object() || !sameData(sidecarFile, (*it)->m_buffer.data(), (*it)->m_buffer.size()))
            addRename("fonts"s, name,
               uniqueName(name, packNames,
                  [this](const string &n) { return std::ranges::find_if(m_vfont, [&n](const PinFont *const font) { return StrCompareNoCase(font->m_name, n); }) != m_vfont.end(); }));
      }
   }

   // Materials: same name but different definition
   for (const std::filesystem::path &docFile : sidecars("materials"s))
   {
      const string name = PathToUTF8(docFile.stem());
      const auto it = std::ranges::find_if(m_materials, [&name](const Material *const mat) { return StrCompareNoCase(mat->m_name, name); });
      if (it == m_materials.end())
         continue;
      Material *const mat = *it;
      nlohmann::json packDoc = readJSON(docFile);
      const nlohmann::json tableDoc = BuildPackDoc(nullptr, JSONSerializer::kMaterialNode, "material", [mat](JSONObjectWriter &w) { mat->Save(w, false); });
      packDoc.erase("name"); // The name is the file name, not part of the compared content
      if (!packDoc.is_object() || !PackDocContentsEqual(packDoc, tableDoc))
         addRename("materials"s, name,
            uniqueName(name, fileStems("materials"s),
               [this](const string &n) { return std::ranges::find_if(m_materials, [&n](const Material *const m) { return StrCompareNoCase(m->m_name, n); }) != m_materials.end(); }));
   }

   // Render probes: same name but different definition
   for (const std::filesystem::path &docFile : sidecars("renderprobes"s))
   {
      const string name = PathToUTF8(docFile.stem());
      RenderProbe *const probe = GetRenderProbe(name);
      if (probe == nullptr)
         continue;
      nlohmann::json packDoc = readJSON(docFile);
      const nlohmann::json tableDoc = BuildPackDoc(nullptr, JSONSerializer::kRenderProbeNode, "renderprobe", [probe](JSONObjectWriter &w) { probe->Save(w, false); });
      packDoc.erase("name"); // The name is the file name, not part of the compared content
      if (!packDoc.is_object() || !PackDocContentsEqual(packDoc, tableDoc))
         addRename("renderprobes"s, name, uniqueName(name, fileStems("renderprobes"s), [this](const string &n) { return GetRenderProbe(n) != nullptr; }));
   }

   return renames.empty() ? std::move(pack) : std::make_unique<RenamingDeserializer>(std::move(pack), renames);
}

void PinTable::LoadScriptOverride(const std::filesystem::path& scriptPath)
{
   std::ifstream file(scriptPath, std::ios::binary | std::ios::ate);
   if (!file) {
      PLOGE << "Failed to open script file";
      return;
   }
   PLOGI << "Loading script: " << PathToUTF8(scriptPath);

   std::streamsize size = file.tellg();
   file.seekg(0, std::ios::beg);
   std::vector<char> buffer((size_t)size);
   if (!file.read(buffer.data(), size)) {
      PLOGE << "Failed to read script file";
      return;
   }

   const size_t bom = (buffer.size() >= 3 && memcmp(buffer.data(), "\xEF\xBB\xBF", 3) == 0) ? 3 : 0; // UTF-8 BOM
   SetScript(string_from_utf8_or_cp1252(buffer.data() + bom, buffer.size() - bom));
   m_external_script_bom = bom != 0;
   m_external_script_cp1252 = m_script.size() != buffer.size() - bom; // Only converted (and so longer) if it was not UTF-8
   if (m_tableEditor)
      m_tableEditor->SetScript(GetScript());

   m_external_script_name = scriptPath;
}

void PinTable::SetLoadDefaults()
{
   for (int i = 0; i < static_cast<int>(ViewSetupID::Count); ++i)
   {
      mViewSetups[i] = ViewSetup();
      m_BG_image[i].clear();
   }
   // Missing cabinet and FSS setups are inherited from the desktop setup after loading.
   for (int i = 1; i < static_cast<int>(ViewSetupID::Count); ++i)
      mViewSetups[i].mFOV = FLT_MAX;
   m_imageColorGrade.clear();
   m_ballImage.clear();
   m_ballSphericalMapping = true;
   m_ballImageDecal.clear();
   m_ImageBackdropNightDay = false;
   m_envImage.clear();

   m_screenShot.clear();

   m_colorbackdrop = RGB(0x62, 0x6E, 0x8E);

   m_lightAmbient = RGB((int)(0.1 * 255), (int)(0.1 * 255), (int)(0.1 * 255));
   for (unsigned int i = 0; i < MAX_LIGHT_SOURCES; ++i)
   {
      m_Light[i].emission = RGB((int)(0.4 * 255), (int)(0.4 * 255), (int)(0.4 * 255));
      m_Light[i].pos = Vertex3Ds(0.f, 0.f, 400.0f);
   }

   m_lightHeight = 1000.0f;
   m_lightRange = 3000.0f;
   m_lightEmissionScale = 1000000.0f;
   m_globalEmissionScale = 1.0f;
   m_envEmissionScale = 10.0f;
   m_AOScale = 1.75f;
   m_SSRScale = 0.5f;

   m_angletiltMax = 6.0f;
   m_angletiltMin = 4.5f;

   m_playfieldReflectionStrength = 0.2f;

   m_ballPlayfieldReflectionStrength = 1.f;

   m_enableAO = true;
   m_enableSSR = true;
   m_toneMapper = ToneMapper::TM_REINHARD; // pre-10.8, this was the default

   m_bloom_strength = 1.0f;

   m_TableSoundVolume = 1.0f;
   m_TableMusicVolume = 1.0f;

   m_BallDecalMode = false;

   m_physicProfile = PhysicProfile::V10_8; // pre-10.9 tables run the physics they were tuned for
   m_overridePhysicsFlipper = false;
}

void PinTable::Load(IObjectReader& reader)
{
   SetLoadDefaults();
   memset(m_loadTemp, 0, sizeof(m_loadTemp));
   const std::filesystem::path INIFilename = GetSettingsFileName();
   const bool hasIni = !INIFilename.empty() && FileExists(INIFilename);
   reader.AsObject(
      [this, hasIni](int tag, IObjectReader &reader)
      {
         switch (tag)
         {
         case FID(PIID): reader.AsInt(); break;
         case FID(LEFT): m_left = reader.AsFloat(); break;
         case FID(TOPX): m_top = reader.AsFloat(); break;
         case FID(RGHT): m_right = reader.AsFloat(); break;
         case FID(BOTM): m_bottom = reader.AsFloat(); break;
         case FID(VSM0): GetViewSetup(ViewSetupID::Desktop).mMode = static_cast<ViewLayoutMode>(reader.AsInt()); break;
         case FID(ROTA): GetViewSetup(ViewSetupID::Desktop).mViewportRotation = ViewSetup::NormalizeViewportRotation(reader.AsFloat()); break;
         case FID(LAYB): GetViewSetup(ViewSetupID::Desktop).mLayback = reader.AsFloat(); break;
         case FID(INCL): GetViewSetup(ViewSetupID::Desktop).mLookAt = reader.AsFloat(); break;
         case FID(FOVX): GetViewSetup(ViewSetupID::Desktop).mFOV = reader.AsFloat(); break;
         case FID(SCLX): GetViewSetup(ViewSetupID::Desktop).mSceneScaleX = reader.AsFloat(); break;
         case FID(SCLY): GetViewSetup(ViewSetupID::Desktop).mSceneScaleY = reader.AsFloat(); break;
         case FID(SCLZ): GetViewSetup(ViewSetupID::Desktop).mSceneScaleZ = reader.AsFloat(); break;
         case FID(XLTX): GetViewSetup(ViewSetupID::Desktop).mViewX = reader.AsFloat(); break;
         case FID(XLTY): GetViewSetup(ViewSetupID::Desktop).mViewY = reader.AsFloat(); break;
         case FID(XLTZ): GetViewSetup(ViewSetupID::Desktop).mViewZ = reader.AsFloat(); break;
         case FID(HOF0): GetViewSetup(ViewSetupID::Desktop).mViewHOfs = reader.AsFloat(); break;
         case FID(VOF0): GetViewSetup(ViewSetupID::Desktop).mViewVOfs = reader.AsFloat(); break;
         case FID(WTZ0): GetViewSetup(ViewSetupID::Desktop).mWindowTopZOfs = reader.AsFloat(); break;
         case FID(WBZ0): GetViewSetup(ViewSetupID::Desktop).mWindowBottomZOfs = reader.AsFloat(); break;
         case FID(VSM1): GetViewSetup(ViewSetupID::Cabinet).mMode = static_cast<ViewLayoutMode>(reader.AsInt()); break;
         case FID(ROTF): GetViewSetup(ViewSetupID::Cabinet).mViewportRotation = ViewSetup::NormalizeViewportRotation(reader.AsFloat()); break;
         case FID(LAYF): GetViewSetup(ViewSetupID::Cabinet).mLayback = reader.AsFloat(); break;
         case FID(INCF): GetViewSetup(ViewSetupID::Cabinet).mLookAt = reader.AsFloat(); break;
         case FID(FOVF): GetViewSetup(ViewSetupID::Cabinet).mFOV = reader.AsFloat(); break;
         case FID(SCFX): GetViewSetup(ViewSetupID::Cabinet).mSceneScaleX = reader.AsFloat(); break;
         case FID(SCFY): GetViewSetup(ViewSetupID::Cabinet).mSceneScaleY = reader.AsFloat(); break;
         case FID(SCFZ): GetViewSetup(ViewSetupID::Cabinet).mSceneScaleZ = reader.AsFloat(); break;
         case FID(XLFX): GetViewSetup(ViewSetupID::Cabinet).mViewX = reader.AsFloat(); break;
         case FID(XLFY): GetViewSetup(ViewSetupID::Cabinet).mViewY = reader.AsFloat(); break;
         case FID(XLFZ): GetViewSetup(ViewSetupID::Cabinet).mViewZ = reader.AsFloat(); break;
         case FID(HOF1): GetViewSetup(ViewSetupID::Cabinet).mViewHOfs = reader.AsFloat(); break;
         case FID(VOF1): GetViewSetup(ViewSetupID::Cabinet).mViewVOfs = reader.AsFloat(); break;
         case FID(WTZ1): GetViewSetup(ViewSetupID::Cabinet).mWindowTopZOfs = reader.AsFloat(); break;
         case FID(WBZ1): GetViewSetup(ViewSetupID::Cabinet).mWindowBottomZOfs = reader.AsFloat(); break;
         case FID(VSM2): GetViewSetup(ViewSetupID::FullSingleScreen).mMode = static_cast<ViewLayoutMode>(reader.AsInt()); break;
         case FID(ROFS): GetViewSetup(ViewSetupID::FullSingleScreen).mViewportRotation = ViewSetup::NormalizeViewportRotation(reader.AsFloat()); break;
         case FID(LAFS): GetViewSetup(ViewSetupID::FullSingleScreen).mLayback = reader.AsFloat(); break;
         case FID(INFS): GetViewSetup(ViewSetupID::FullSingleScreen).mLookAt = reader.AsFloat(); break;
         case FID(FOFS): GetViewSetup(ViewSetupID::FullSingleScreen).mFOV = reader.AsFloat(); break;
         case FID(SCXS): GetViewSetup(ViewSetupID::FullSingleScreen).mSceneScaleX = reader.AsFloat(); break;
         case FID(SCYS): GetViewSetup(ViewSetupID::FullSingleScreen).mSceneScaleY = reader.AsFloat(); break;
         case FID(SCZS): GetViewSetup(ViewSetupID::FullSingleScreen).mSceneScaleZ = reader.AsFloat(); break;
         case FID(XLXS): GetViewSetup(ViewSetupID::FullSingleScreen).mViewX = reader.AsFloat(); break;
         case FID(XLYS): GetViewSetup(ViewSetupID::FullSingleScreen).mViewY = reader.AsFloat(); break;
         case FID(XLZS): GetViewSetup(ViewSetupID::FullSingleScreen).mViewZ = reader.AsFloat(); break;
         case FID(HOF2): GetViewSetup(ViewSetupID::FullSingleScreen).mViewHOfs = reader.AsFloat(); break;
         case FID(VOF2): GetViewSetup(ViewSetupID::FullSingleScreen).mViewVOfs = reader.AsFloat(); break;
         case FID(WTZ2): GetViewSetup(ViewSetupID::FullSingleScreen).mWindowTopZOfs = reader.AsFloat(); break;
         case FID(WBZ2): GetViewSetup(ViewSetupID::FullSingleScreen).mWindowBottomZOfs = reader.AsFloat(); break;
         case FID(EFSS):
         {
            m_isFSSViewModeEnabled = reader.AsBool();
            UpdateCurrentBGSet();
            break;
         }
         //case FID(VERS): szVersion = reader.AsString(); break;
         case FID(ORRP): m_overridePhysics = reader.AsInt(); break;
         case FID(PHPR):
         {
            const int profile = reader.AsInt();
            m_physicProfile = (profile >= (int)PhysicProfile::V10_8 && profile <= (int)PhysicProfile::V10_9) ? (PhysicProfile)profile : PhysicProfile::V10_8;
            break;
         }
         case FID(ORPF): m_overridePhysicsFlipper = reader.AsBool(); break;
         case FID(GAVT): m_Gravity = reader.AsFloat(); break;
         case FID(FRCT): m_friction = reader.AsFloat(); break;
         case FID(ELAS): m_elasticity = reader.AsFloat(); break;
         case FID(ELFA): m_elasticityFalloff = reader.AsFloat(); break;
         case FID(PFSC): m_scatter = reader.AsFloat(); break;
         case FID(SCAT): m_defaultScatter = reader.AsFloat(); break;
         case FID(NDGT): m_nudgeTime = reader.AsFloat(); break;
         case FID(PHML):
         {
            m_PhysicsMaxLoops = reader.AsInt();
            if (m_PhysicsMaxLoops == 0xFFFFFFFF)
               m_PhysicsMaxLoops = m_settings.GetPlayer_PhysicsMaxLoops();
            break;
         }
         case FID(DECL): m_renderDecals = reader.AsBool(); break;
         case FID(REEL): m_renderEMReels = reader.AsBool(); break;
         case FID(OFFX): m_winEditorViewOffset.x = reader.AsFloat(); break;
         case FID(OFFY): m_winEditorViewOffset.y = reader.AsFloat(); break;
         case FID(ZOOM): m_winEditorZoom = reader.AsFloat(); break;
         case FID(SLPX): m_angletiltMax = reader.AsFloat(); break;
         case FID(SLOP): m_angletiltMin = reader.AsFloat(); break;
         case FID(GLAS): m_glassTopHeight = reader.AsFloat(); break;
         case FID(GLAB): m_glassBottomHeight = reader.AsFloat(); break;
         case FID(IMAG): m_image = reader.AsString(); break;
         case FID(BLIM): m_ballImage = reader.AsString(); break;
         case FID(BLSM): m_ballSphericalMapping = reader.AsBool(); break;
         case FID(BLIF): m_ballImageDecal = reader.AsString(); break;
         case FID(SSHT): m_screenShot = reader.AsString(); break;
         case FID(FBCK): m_winEditorBackdrop = reader.AsBool(); break;
         case FID(SEDT): m_loadTemp[0] = reader.AsInt(); break;
         case FID(SSND): m_loadTemp[1] = reader.AsInt(); break;
         case FID(SIMG): m_loadTemp[2] = reader.AsInt(); break;
         case FID(SFNT): m_loadTemp[3] = reader.AsInt(); break;
         case FID(SCOL): m_loadTemp[4] = reader.AsInt(); break;
         case FID(NAME): m_name = MakeString(reader.AsWideString()); break;
         case FID(BIMG): GetBackdropImage(ViewSetupID::Desktop) = reader.AsString(); break;
         case FID(BIMF): GetBackdropImage(ViewSetupID::Cabinet) = reader.AsString(); break;
         case FID(BIMS): GetBackdropImage(ViewSetupID::FullSingleScreen) = reader.AsString(); break;
         case FID(BIMN): m_ImageBackdropNightDay = reader.AsBool(); break;
         case FID(IMCG): m_imageColorGrade = reader.AsString(); break;
         case FID(EIMG): m_envImage = reader.AsString(); break;
         case FID(PLMA): m_playfieldMaterial = reader.AsString(); break;
         case FID(NOTX): m_notesText = reader.AsString(); break;
         case FID(LZAM): m_lightAmbient = reader.AsInt(); break;
         case FID(LZDI): m_Light[0].emission = reader.AsInt(); break;
         case FID(LZHI): m_lightHeight = reader.AsFloat(); break;
         case FID(LZRA): m_lightRange = reader.AsFloat(); break;
         case FID(LIES): m_lightEmissionScale = reader.AsFloat(); break;
         case FID(ENES): m_envEmissionScale = reader.AsFloat(); break;
         case FID(GLES): m_globalEmissionScale = reader.AsFloat(); break;
         case FID(AOSC): m_AOScale = reader.AsFloat(); break;
         case FID(SSSC): m_SSRScale = reader.AsFloat(); break;
         case FID(CLBH): m_groundToLockbarHeight = reader.AsFloat(); break;
         case FID(PLST): m_playfieldReflectionStrength = dequantizeUnsigned<8>(reader.AsInt()); break;
         case FID(BTRA):
            // FIXME Before 10.8, user tweaks were stored in the table file (now moved to a user ini file), we import the legacy settings if there is no user ini file
            if (const int useTrailForBalls = reader.AsInt(); useTrailForBalls != -1 && !hasIni)
               m_settings.SetPlayer_BallTrail(useTrailForBalls == 1, true);
            break;
         case FID(BTST):
            // FIXME Before 10.8, user tweaks were stored in the table file (now moved to a user ini file), we import the legacy settings if there is no user ini file
            if (const int ballTrailStrength = reader.AsInt(); !hasIni)
               m_settings.SetPlayer_BallTrailStrength(dequantizeUnsigned<8>(ballTrailStrength), true);
            break;
         case FID(UAOC): m_enableAO = reader.AsInt() != 0; break; // Before 10.8, 1 would force AO
         case FID(USSR): m_enableSSR = reader.AsInt() != 0; break; // Before 10.8, 1 would force SSR
         case FID(BPRS): m_ballPlayfieldReflectionStrength = reader.AsFloat(); break;
         case FID(DBIS): m_defaultBulbIntensityScaleOnBall = reader.AsFloat(); break;
         case FID(TMAP): m_toneMapper = GetValidToneMapper(reader.AsInt()); break;
         case FID(EXPO): m_exposure = reader.AsFloat(); break;
         case FID(BLST): m_bloom_strength = reader.AsFloat(); break;
         case FID(BCLR): m_colorbackdrop = reader.AsInt(); break;
         case FID(SECB): // old protection/encryption data
         {
            struct ProtectionData
            {
               int32_t fileversion;
               int32_t size;
               uint8_t paraphrase[16 + 8];
               uint32_t flags;
               int32_t keyversion;
               int32_t spare1;
               int32_t spare2;
            } protectionData;
            reader.AsRaw(&protectionData, sizeof(ProtectionData));
            m_script_protected = ((protectionData.flags & DISABLE_EVERYTHING) == DISABLE_EVERYTHING) || ((protectionData.flags & DISABLE_SCRIPT_EDITING) == DISABLE_SCRIPT_EDITING);
            break;
         }
         case FID(CODE):
            m_original_table_script = reader.AsScript(m_script_protected); // save original script, in case an external vbs is loaded
            SetScript(string_from_utf8_or_cp1252(m_original_table_script.c_str(), m_original_table_script.length()));
            break;
         case FID(CCUS): reader.AsRaw(m_rgcolorcustom, sizeof(COLORREF) * 16); break;
         case FID(TDFT): m_difficulty = reader.AsFloat(); break;
         case FID(SVOL): m_TableSoundVolume = reader.AsFloat(); break;
         case FID(BDMO): m_BallDecalMode = reader.AsBool(); break;
         case FID(MVOL): m_TableMusicVolume = reader.AsFloat(); break;
         case FID(GDAC): m_winEditorGrid = reader.AsBool(); break;
         case FID(MASI): m_numMaterials = reader.AsInt(); break;
         case FID(MATE):
         {
            vector<SaveMaterial> mats(m_numMaterials);
            reader.AsRaw(mats.data(), (int)sizeof(SaveMaterial) * m_numMaterials);
            // Also loads materials for 10.8+ tables if these were saved before the new material format was added.
            // This is hacky and should be removed when 10.9 is out (added to avoid loosing tables edited while 10.8 was in alpha)
            if (reader.GetVersion() < 1080 || m_materials.empty())
            {
               m_materials.reserve(m_numMaterials + m_materials.size());
               for (int i = 0; i < m_numMaterials; i++)
               {
                  Material *const pmat = new Material();
                  pmat->m_cBase = mats[i].cBase;
                  pmat->m_cGlossy = mats[i].cGlossy;
                  pmat->m_cClearcoat = mats[i].cClearcoat;
                  pmat->m_fWrapLighting = mats[i].fWrapLighting;
                  pmat->m_fRoughness = mats[i].fRoughness;
                  pmat->m_fGlossyImageLerp = 1.0f - dequantizeUnsigned<8>(mats[i].fGlossyImageLerp); //!! '1.0f -' to be compatible with previous table versions
                  pmat->m_fThickness = (mats[i].fThickness == 0) ? 0.05f : dequantizeUnsigned<8>(mats[i].fThickness); //!! 0 -> 0.05f to be compatible with previous table versions
                  pmat->m_fEdge = mats[i].fEdge;
                  pmat->m_fOpacity = mats[i].fOpacity;
                  pmat->m_type = mats[i].bIsMetal ? Material::MaterialType::METAL : Material::MaterialType::BASIC;
                  pmat->m_bOpacityActive = !!(mats[i].bOpacityActive_fEdgeAlpha & 1);
                  pmat->m_fEdgeAlpha = dequantizeUnsigned<7>(mats[i].bOpacityActive_fEdgeAlpha >> 1);
                  pmat->m_name = string_from_utf8_or_cp1252(mats[i].szName, strnlen(mats[i].szName, std::size(mats[i].szName)));
                  m_materials.push_back(pmat);
               }
            }
            break;
         }
         case FID(PHMA):
         {
            vector<SavePhysicsMaterial> mats(m_numMaterials);
            reader.AsRaw(mats.data(), (int)sizeof(SavePhysicsMaterial) * m_numMaterials);
            // Also loads materials for 10.8+ tables if these were saved before the new material format was added.
            // This is hacky and should be removed when 10.9 is out (added to avoid loosing tables edited while 10.8 was in alpha)
            if (reader.GetVersion() < 1080 || m_materials.size() == m_numMaterials)
            {
               // MATE and PHMA records are saved as parallel arrays, so physics properties can be applied by index.
               // The name based fallback must use an exact match as old tables may contain material names that only differ by their case.
               const bool applyByIndex = m_materials.size() == m_numMaterials;
               for (int i = 0; i < m_numMaterials; i++)
               {
                  const string name = string_from_utf8_or_cp1252(mats[i].szName, strnlen(mats[i].szName, std::size(mats[i].szName)));
                  Material *pmat = nullptr;
                  if (applyByIndex)
                     pmat = m_materials[i];
                  else
                     for (Material *mat : m_materials)
                        if (mat->m_name == name)
                        {
                           pmat = mat;
                           break;
                        }
                  if (pmat == nullptr)
                  {
                     assert(!"SaveMaterial not found");
                     pmat = new Material();
                     pmat->m_name = name;
                     m_materials.push_back(pmat);
                  }
                  pmat->m_fElasticity = mats[i].fElasticity;
                  pmat->m_fElasticityFalloff = mats[i].fElasticityFallOff;
                  pmat->m_fFriction = mats[i].fFriction;
                  pmat->m_fScatterAngle = mats[i].fScatterAngle;
               }
            }
            break;
         }
         case FID(MATR):
         {
            // Replace legacy materials with the new ones.
            // This is hacky and should be removed when 10.9 is out (added to avoid loosing tables edited while 10.8 was in alpha)
            if (reader.GetVersion() >= 1080 && m_materials.size() == m_numMaterials)
            {
               for (int i = 0; i < m_numMaterials; i++)
                  delete m_materials[i];
               m_materials.clear();
            }

            Material *mat = new Material();
            mat->Load(reader);
            if (reader.HasError())
            {
               assert(!"Invalid binary image file");
               delete mat;
               return false;
            }
            m_materials.push_back(mat);
            break;
         }
         case FID(RPRB):
         {
            RenderProbe *rpb = new RenderProbe();
            rpb->Load(reader);
            if (reader.HasError())
            {
               assert(!"Invalid binary image file");
               delete rpb;
               return false;
            }
            m_vrenderprobe.push_back(rpb);
            break;
         }
         case FID(TLCK): m_tablelocked = reader.AsInt(); break;

         // Deprecated fields (kept for reference and to avoid reusing the same FID in future evolutions)
         case FID(UAAL): reader.AsInt(); break; // Override AA factor
         case FID(UFXA): reader.AsInt(); break; // Override postprocess AA mode
         case FID(AVSY): reader.AsInt(); break; // Override video sync mode
         case FID(OGDN): reader.AsBool(); break; // Override Global Day/Night
         case FID(OGAC): reader.AsBool(); break; // Override Global Detail Level enable/disable
         case FID(ARAC): reader.AsInt(); break; // Override Global Detail Level value
         case FID(REOP): reader.AsBool(); break; // Reflection on playfield (RenderProbes since 10.8)
         case FID(BREF): reader.AsInt(); break; // Enable ball reflection
         case FID(OGST): reader.AsBool(); break; // Overwrite global stereo
         case FID(MAXS): reader.AsFloat(); break; // Fake stereo max eye separation
         case FID(ZPD): reader.AsFloat(); break; // Fake stereo convergence distance
         case FID(STO): reader.AsFloat(); break; // Fake stereo 3D offset
         case FID(MPGC): reader.AsInt(); break; // Plunger Normalize
         case FID(MPDF): reader.AsFloat(); break; // Plunger Filter
         case FID(TBLH): reader.AsFloat(); break; // Table Height
         }
         return true;
      });

   // Detect & remove duplicate material names (differing only by case), keeping the last loaded
   // one as it is the one the player resolves to (the material lookup map keeps the last entry)
   for (size_t i = 0; i < m_materials.size(); ++i)
      for (size_t i2 = i + 1; i2 < m_materials.size(); ++i2)
         if (StrCompareNoCase(m_materials[i]->m_name, m_materials[i2]->m_name))
         {
            PLOGW << "Duplicate material name found: " << m_materials[i]->m_name << ", dropping it!";
            delete m_materials[i];
            m_materials.erase(m_materials.begin() + i);
            --i;
            break;
         }
}

bool PinTable::ExportSound(VPX::Sound *const pps, const std::filesystem::path &filename)
{
   if (StrCompareNoCase(PathToUTF8(pps->GetImportPath().extension()), PathToUTF8(filename.extension())))
   {
      if (pps->SaveToFile(filename))
         return true;
      ShowError("Can not Open/Create Sound file!");
   }
   else
      ShowError("File extension does not match, will not convert sound to other format!");

   return false;
}

void PinTable::ReImportSound(VPX::Sound *const pps, const std::filesystem::path &filename)
{
   vector<uint8_t> data = read_file(filename);
   if (!data.empty())
      pps->SetFromFileData(filename, data);
}

VPX::Sound *PinTable::ImportSound(const std::filesystem::path &filename)
{
   VPX::Sound *const pps = VPX::Sound::CreateFromFile(filename);
   if (pps == nullptr)
      return nullptr;
   m_vsound.push_back(pps);
   return pps;
}

VPX::Sound *PinTable::DetachSound(VPX::Sound *const pps)
{
   RemoveFromVectorSingle(m_vsound, pps);

   // A running player (live editor) may be playing the sound, decoding its data
   if (g_pplayer && g_pplayer->m_audioPlayer)
      g_pplayer->m_audioPlayer->ReleaseSound(pps);

   return pps;
}

void PinTable::AttachSound(VPX::Sound *const pps)
{
   assert(FindIndexOf(m_vsound, pps) == -1);
   m_vsound.push_back(pps);
}

void PinTable::RemoveSound(VPX::Sound *const pps) { delete DetachSound(pps); }

void PinTable::AddFont(PinFont *const ppf)
{
   m_vfont.push_back(ppf);
   if (m_tableEditor)
      m_tableEditor->OnFontAdded(ppf);
}

void PinTable::RemoveFont(PinFont * const ppf)
{
   RemoveFromVectorSingle(m_vfont, ppf);

   if (m_tableEditor)
      m_tableEditor->OnFontRemoved(ppf);
   delete ppf;
}

void PinTable::MoveCollectionUp(CComObject<Collection> *pcol)
{
   const int idx = FindIndexOf(m_vcollection, pcol);
   assert(idx >= 0);
   m_vcollection.erase(m_vcollection.begin() + idx);
   if (idx - 1 < 0)
      m_vcollection.push_back(pcol);
   else
      m_vcollection.insert(m_vcollection.begin() + idx - 1, pcol);
}

FRect3D PinTable::GetBoundingBox() const
{
   FRect3D bbox;
   bbox.left = m_left;
   bbox.right = m_right;
   bbox.top = m_top;
   bbox.bottom = m_bottom;
   bbox.zlow = 0.f;
   bbox.zhigh = m_glassTopHeight;
   return bbox;
}

void PinTable::ComputeNearFarPlane(const vector<Vertex3Ds> &bounds, const Matrix3D &matWorldView, const float scale, float &zNear, float &zFar)
{
   zNear = FLT_MAX;
   zFar = -FLT_MAX;
   for (const Vertex3Ds &v : bounds)
   {
      const Vertex3Ds p = matWorldView.MultiplyVectorNoPerspective(v);
      if (p.z > 0.0f)
      {
         // Clip points behind the viewer (VR room have a lot of these)
         zNear = min(zNear, p.z);
         zFar = max(zFar, p.z);
      }
   }

   // Add a bit of margin
   zNear *= 0.9f;
   zFar *= 1.1f;
   // Clip to sensible value to fix tables with parts far far away breaking depth buffer precision
   zNear = max(zNear, scale * CMTOVPU(5.f)); // Avoid wasting depth buffer precision for parts too near to be useful
   zFar = clamp(zFar, zNear + 1.f, max(zNear + 1.f, scale * CMTOVPU(100000.f))); // 1 km (yes some VR room do really need this...), but always beyond zNear
   // Could not reproduce, so I disabled it for the sake of avoiding to pass inc to the method which is not really meaningful here (we would have to compute it from the matWorldView)
   //!! magic threshold, otherwise kicker holes are missing for inclination ~0
   //if (fabsf(inc) < 0.0075f)
   //   zFar += 10.f;
   //PLOGD << "Near/Far plane: " << zNear << " to " << zFar;
}

void PinTable::ComputeNearFarPlane(const Matrix3D &matWorldView, const float scale, float &zNear, float &zFar) const
{
   // Adjust near/far plane for each projected bounding box
   vector<Vertex3Ds> bounds;
   bounds.reserve(m_vedit.size() * 8); // upper bound estimate
   for (IEditable *editable : m_vedit)
      editable->GetBoundingVertices(bounds, nullptr);

   ComputeNearFarPlane(bounds, matWorldView, scale, zNear, zFar);
}

void PinTable::MoveCollectionDown(CComObject<Collection> *pcol)
{
   const int idx = FindIndexOf(m_vcollection, pcol);
   assert(idx >= 0);
   m_vcollection.erase(m_vcollection.begin() + idx);
   if (idx + 1 >= (int)m_vcollection.size())
      m_vcollection.insert(m_vcollection.begin(), pcol);
   else
      m_vcollection.insert(m_vcollection.begin() + idx + 1, pcol);
}

void PinTable::FireOptionEvent(OptionEventType eventType)
{
   int event;
   switch (eventType)
   {
   case OptionEventType::Initialized: event = 0; break;
   case OptionEventType::Changed: event = 1; break;
   case OptionEventType::Reseted: event = 2; break; // Legacy, unused (reset is now dispatched as a change)
   case OptionEventType::EndOfEdit: event = 3; break;
   }
   CComVariant rgvar[1] = { CComVariant(event) };
   DISPPARAMS dispparams = { rgvar, nullptr, 1, 0 };
   FireDispID(DISPID_GameEvents_OptionEvent, &dispparams);

   // In addition to the table-scoped '<TableName>_OptionEvent' event fired above,
   // also invoke a global script function owned by shared core scripts (e.g. to
   // synchronize VPM dip switch options with PinMAME). This allows the shared
   // scripts to be notified even when the table defines its own OptionEvent.
   if (g_pplayer && g_pplayer->m_scriptInterpreter)
   {
      CComPtr<IDispatch> disp;
      g_pplayer->m_scriptInterpreter->GetScriptDispatch(&disp);

      static wchar_t FnName[] = L"vpmOptionEvent";
      LPOLESTR fnNames = FnName;

      DISPID dispid;
      if (disp && SUCCEEDED(disp->GetIDsOfNames(IID_NULL, &fnNames, 1, 0, &dispid)))
         disp->Invoke(dispid, IID_NULL, 0, DISPATCH_METHOD, &dispparams, nullptr, nullptr, nullptr);
   }
}

IEditable *PinTable::GetElementByName(const char * const name) const
{
   for (const auto pedit : m_vedit)
      if (StrCompareNoCase(pedit->GetIScriptable()->m_name, name))
         return pedit;
   return nullptr;
}

void PinTable::ToggleCollectionMembership(const int colIndex, const vector<IEditable *> &selection)
{
   if (colIndex < 0 || (size_t)colIndex >= m_vcollection.size() || selection.empty())
      return;

   // if the selection is part of the selected collection remove only these elements
   bool removeOnly = false;
   for (IEditable *const part : selection)
   {
      for (IEditable *const collectionPart : m_vcollection[colIndex]->GetParts())
      {
         if (part == collectionPart)
         {
            RemovePartFromCollection(m_vcollection[colIndex], part);
            removeOnly = true;
            break;
         }
      }
   }

   if (removeOnly)
      return;

   // selected elements are not part of the selected collection and can be added
   for (IEditable *const part : selection)
      AddPartToCollection(m_vcollection[colIndex], part);
}

void PinTable::AddPartToCollection(Collection *collection, IEditable *part)
{
   // Multi-select may contain a part together with its sub parts (drag points, light centers): add each part only once
   if (FindIndexOf(collection->GetParts(), part) != -1)
      return;
   part->m_vCollection.push_back(collection);
   part->m_viCollection.push_back(static_cast<int>(collection->GetParts().size()));
   collection->AddPart(part);
}

void PinTable::RemovePartFromCollection(Collection *collection, IEditable *part)
{
   const int partIndex = FindIndexOf(collection->GetParts(), part);
   if (partIndex == -1)
      return;
   collection->RemovePart(part);
   const int colIndex = FindIndexOf(part->m_vCollection, collection);
   if (colIndex != -1)
   {
      part->m_vCollection.erase(part->m_vCollection.begin() + colIndex);
      part->m_viCollection.erase(part->m_viCollection.begin() + colIndex);
   }
   // Fix the member index of the parts that were after the removed one
   for (int i = partIndex; i < static_cast<int>(collection->GetParts().size()); i++)
   {
      IEditable *const member = collection->GetParts()[i];
      const int memberColIndex = FindIndexOf(member->m_vCollection, collection);
      if (memberColIndex != -1)
         member->m_viCollection[memberColIndex] = i;
   }
}

void PinTable::SetCollectionContent(Collection *collection, const vector<IEditable *> &parts)
{
   // Two sided rebuild of the collection content (same sequence as the Win32 collection dialog's OnOK)
   for (IEditable *const part : collection->GetParts())
   {
      const int index = FindIndexOf(part->m_vCollection, collection);
      if (index != -1)
      {
         part->m_vCollection.erase(part->m_vCollection.begin() + index);
         part->m_viCollection.erase(part->m_viCollection.begin() + index);
      }
   }
   collection->ClearParts();
   for (IEditable *const part : parts)
   {
      if (FindIndexOf(collection->GetParts(), part) != -1)
         continue;
      collection->AddPart(part);
      part->m_vCollection.push_back(collection);
      part->m_viCollection.push_back(static_cast<int>(collection->GetParts().size()) - 1);
   }
}

bool PinTable::GetCollectionIndex(const IEditable * const element, int &collectionIndex, int &elementIndex)
{
   int i = 0;
   for (auto pcol : m_vcollection)
   {
      for (int t = 0; t < static_cast<int>(pcol->GetParts().size()); t++)
      {
         if (element == pcol->GetParts()[t])
         {
            collectionIndex = i;
            elementIndex = t;
            return true;
         }
      }
      i++;
   }
   return false;
}

const string& PinTable::GetCollectionNameByElement(const IEditable * const element) const
{
   for (auto pcol : m_vcollection)
      for (const IEditable *const part : pcol->GetParts())
         if (element == part)
            return pcol->m_name;
   static const string emptyString;
   return emptyString;
}

Vertex2D PinTable::EvaluateGlassHeight() const
{
   Vertex2D result(0.f, 0.f);
   constexpr float marginX = INCHESTOVPU(1.0f);
   constexpr float marginY = INCHESTOVPU(0.1f);
   constexpr float marginZ = INCHESTOVPU(0.1f);
   auto submitVertex = [this, &result](const Vertex3Ds &v)
   {
      // Reject vertices below, or outside left and right limits
      if (v.z < -marginZ || v.x < m_left - marginX || v.x > m_right + marginX)
         return;
      // Bottom area (y around 2100)
      if (v.y >= m_bottom - marginY && v.y <= m_bottom + marginY && v.z <= INCHESTOVPU(4.f))
         result.x = max(result.x, v.z);
      // Top area (y = 0)
      if (v.y >= m_top - marginY && v.y <= m_top + marginY && v.z <= INCHESTOVPU(12.f))
         result.y = max(result.y, v.z);
   };
   auto intersect2D = [](const RenderVertex &v1, const RenderVertex &v2, float y)
   {
      if ((v1.y < y - marginY && v2.y < y - marginY) || (v1.y > y + marginY && v2.y > y + marginY))
         return Vertex2D{FLT_MAX, FLT_MAX};
      if (fabs(v2.y - v1.y) < 0.01f)
         return Vertex2D{v1.x, v1.y};
      const float alpha = (y - v1.y) / (v2.y - v1.y);
      return Vertex2D{lerp(v1.x, v2.x, alpha), lerp(v1.y, v2.y, alpha)};
   };
   auto submitEdge2D = [this, &intersect2D, &submitVertex](const RenderVertex &v1, const RenderVertex &v2, float y, float z)
   {
      if (Vertex2D pt = intersect2D(v1, v2, y); pt.x != FLT_MAX)
         submitVertex(Vertex3Ds{pt.x, pt.y, z});
   };
   auto intersect3D = [](const Vertex3Ds &v1, const Vertex3Ds &v2, float y)
   {
      if ((v1.y < y - marginY && v2.y < y - marginY) || (v1.y > y + marginY && v2.y > y + marginY))
         return Vertex3Ds{FLT_MAX, FLT_MAX, FLT_MAX};
      if (fabs(v2.y - v1.y) < 0.01f)
         return Vertex3Ds{v1.x, v1.y, max(v1.z, v2.z)};
      const float alpha = (y - v1.y) / (v2.y - v1.y);
      return Vertex3Ds{lerp(v1.x, v2.x, alpha), lerp(v1.y, v2.y, alpha), lerp(v1.z, v2.z, alpha)};
   };
   auto submitEdge3D = [this, &intersect3D, &submitVertex](const Vertex3Ds &v1, const Vertex3Ds &v2, float y)
   {
      if (Vertex3Ds pt = intersect3D(v1, v2, y); pt.x != FLT_MAX)
         submitVertex(pt);
   };

   IEditable *upperEditableX = nullptr;
   IEditable *upperEditableY = nullptr;
   for (const auto edit : m_vedit)
   {
      if (edit->GetPartGroup() != nullptr && edit->GetPartGroup()->GetReferenceSpace() != PartGroupData::SpaceReference::Playfield)
         continue;
      Vertex2D prevResult = result;
      switch (edit->GetItemType())
      {
      case eItemPrimitive:
         if (Primitive *const prim = static_cast<Primitive *>(edit); prim->m_d.m_use3DMesh && prim->m_d.m_visible)
         {
            const Matrix3D& modelMat = prim->RecalculateMatrices();
            for (size_t i = 0; i < prim->m_mesh.m_indices.size(); i+=3)
            {
               const Vertex3D_NoTex2 &va = prim->m_mesh.m_vertices[prim->m_mesh.m_indices[i + 0]];
               const Vertex3D_NoTex2 &vb = prim->m_mesh.m_vertices[prim->m_mesh.m_indices[i + 1]];
               const Vertex3D_NoTex2 &vc = prim->m_mesh.m_vertices[prim->m_mesh.m_indices[i + 2]];
               const Vertex3Ds a = modelMat * Vertex3Ds { va.x, va.y, va.z };
               const Vertex3Ds b = modelMat * Vertex3Ds { vb.x, vb.y, vb.z };
               const Vertex3Ds c = modelMat * Vertex3Ds { vc.x, vc.y, vc.z };
               submitEdge3D(a, b, m_top);
               submitEdge3D(b, c, m_top);
               submitEdge3D(c, a, m_top);
               submitEdge3D(a, b, m_bottom);
               submitEdge3D(b, c, m_bottom);
               submitEdge3D(c, a, m_bottom);
               // This would be easier, but this miss most of the inersection points
               //for (const Vertex3D_NoTex2 &v : prim->m_mesh.m_vertices)
               //   submitVertex(modelMat * Vertex3Ds { v.x, v.y, v.z });
            }
         }
         break;

      case eItemSurface:
         if (const Surface *const surf = static_cast<Surface *>(edit); surf->m_d.m_visible)
         {
            vector<RenderVertex> vertices;
            surf->m_curve.GetRgVertex(vertices, true);
            const float h = max(surf->m_d.m_heightbottom, surf->m_d.m_heighttop);
            RenderVertex prev = vertices.back();
            for (const auto &v : vertices)
            {
               submitEdge2D(prev, v, m_bottom, h);
               submitEdge2D(prev, v, m_top, h);
               prev = v;
            }
         }
         break;

      case eItemRamp:
         if (const Ramp *const ramp = static_cast<Ramp *>(edit); ramp->m_d.m_visible)
         {
            vector<RenderVertex> vertices;
            ramp->m_curve.GetRgVertex(vertices, false);
            RenderVertex prev = vertices.back();
            bool first = true; // Skip first as we do not loop
            for (const auto &v : vertices)
            {
               if (!first)
               {
                  if (Vertex2D pt = intersect2D(prev, v, m_bottom); pt.x != FLT_MAX)
                     submitVertex(Vertex3Ds(pt.x, pt.y, ramp->GetSurfaceHeight(pt.x, pt.y)));
                  if (Vertex2D pt = intersect2D(prev, v, m_top); pt.x != FLT_MAX)
                     submitVertex(Vertex3Ds(pt.x, pt.y, ramp->GetSurfaceHeight(pt.x, pt.y)));
               }
               first = false;
               prev = v;
            }
         }
         break;

      default:
         // Other parts are not considered
         continue;
      }
      if (prevResult.x != result.x)
         upperEditableX = edit;
      if (prevResult.y != result.y)
         upperEditableY = edit;
   }
   if (upperEditableX && upperEditableY)
   {
      PLOGI << "Evaluated glass height to " << VPUTOINCHES(result.x) << "\" (" << upperEditableX->GetName() << ") - " << VPUTOINCHES(result.y) << "\" (" << upperEditableY->GetName() << ')';
   }
   return result;
}

bool PinTable::ExportTableMesh(const std::filesystem::path &filename, const bool desktopBackdrop)
{
   ObjLoader loader;
   if (!loader.ExportStart(filename))
      return false;
   ExportMesh(loader);
   for (const auto part : GetParts())
      if (part->IsUIVisible(false) && part->m_desktopBackdrop == desktopBackdrop)
         part->ExportMesh(loader);
   loader.ExportEnd();
   return true;
}

void PinTable::ExportMesh(ObjLoader& loader)
{
   const string& name = m_name;

   Vertex3D_NoTex2 rgv[7];
   rgv[0].x = m_left;     rgv[0].y = m_top;      rgv[0].z = 0.f;
   rgv[1].x = m_right;    rgv[1].y = m_top;      rgv[1].z = 0.f;
   rgv[2].x = m_right;    rgv[2].y = m_bottom;   rgv[2].z = 0.f;
   rgv[3].x = m_left;     rgv[3].y = m_bottom;   rgv[3].z = 0.f;

   // These next 4 vertices are used just to set the extents
   rgv[4].x = m_left;     rgv[4].y = m_top;      rgv[4].z = 50.0f;
   rgv[5].x = m_left;     rgv[5].y = m_bottom;   rgv[5].z = 50.0f;
   rgv[6].x = m_right;    rgv[6].y = m_bottom;   rgv[6].z = 50.0f;
   //rgv[7].x = m_right;    rgv[7].y = m_top;      rgv[7].z = 50.0f;

   for (int i = 0; i < 4; ++i)
   {
      rgv[i].nx = 0;
      rgv[i].ny = 0;
      rgv[i].nz = 1.0f;

      rgv[i].tv = (i & 2) ? 1.0f : 0.f;
      rgv[i].tu = (i == 1 || i == 2) ? 1.0f : 0.f;
   }

   static constexpr WORD playfieldPolyIndices[10] = { 0, 1, 3, 0, 3, 2, 2, 3, 5, 6 };

   Vertex3D_NoTex2 buffer[4 + 7];
   unsigned int offs = 0;
   for (unsigned int y = 0; y <= 1; ++y)
      for (unsigned int x = 0; x <= 1; ++x, ++offs)
      {
         buffer[offs].x = (x & 1) ? rgv[1].x : rgv[0].x;
         buffer[offs].y = (y & 1) ? rgv[2].y : rgv[0].y;
         buffer[offs].z = rgv[0].z;

         buffer[offs].tu = (x & 1) ? rgv[1].tu : rgv[0].tu;
         buffer[offs].tv = (y & 1) ? rgv[2].tv : rgv[0].tv;

         buffer[offs].nx = rgv[0].nx;
         buffer[offs].ny = rgv[0].ny;
         buffer[offs].nz = rgv[0].nz;
      }

   SetNormal(rgv, playfieldPolyIndices + 6, 4);

   loader.WriteObjectName(name);
   loader.WriteVertexInfo(buffer, 4);
   const Material * const mat = GetMaterial(m_playfieldMaterial);
   loader.WriteMaterial(m_playfieldMaterial, string(), mat);
   loader.UseTexture(m_playfieldMaterial);
   loader.WriteFaceInfoList(playfieldPolyIndices, 6);
   loader.UpdateFaceOffset(4);
}

// Import Point of View file. This can be either:
// - a UI interaction from table author, loading to table **properties** after file selection,
// - without UI interaction, triggered to load user settings preference to table **settings**.
void PinTable::ImportBackdropPOV(const std::filesystem::path &filename, const bool toUserSettings)
{
   if (filename.empty())
      return;

   const bool wasModified = m_settings.IsModified();

   const string ext = lowerCase(PathToUTF8(filename.extension()));

   static const string vsPrefix[static_cast<int>(ViewSetupID::Count)] = { "ViewDT"s, "ViewCab"s, "ViewFSS"s };
   static const char *vsFields[15] = { "Mode", "ScaleX", "ScaleY", "ScaleZ", "PlayerX", "PlayerY", "PlayerZ", "LookAt", "Rotation", "FOV", "Layback", "HOfs", "VOfs", "WindowTop", "WindowBot" };
   if (ext == ".ini")
   {
      Settings settings;
      settings.SetIniPath(filename);
      settings.Load(false);
      for (int id = 0; id < static_cast<int>(ViewSetupID::Count); id++)
      {
         const string &keyPrefix = vsPrefix[id];
         if (toUserSettings)
         {
            ViewSetup vs;
            vs.ApplyTableOverrideSettings(settings, static_cast<ViewSetupID>(id));
            vs.SaveToSettings(settings, static_cast<ViewSetupID>(id), false);
         }
         else
            mViewSetups[id].ApplyTableOverrideSettings(settings, static_cast<ViewSetupID>(id));
      }
   }
   else if (ext == ".pov" || ext == ".xml")
   {
      tinyxml2::XMLDocument xmlDoc;
      try
      {
         std::stringstream buffer;
         std::ifstream myFile(filename);
         buffer << myFile.rdbuf();
         myFile.close();
         const string& xml = buffer.str();
         if (xmlDoc.Parse(xml.c_str()))
         {
            ShowError("Error parsing POV XML file");
            return;
         }
         auto root = xmlDoc.FirstChildElement("POV");
         if (root == nullptr)
         {
            ShowError("Error parsing POV XML file: root 'POV' element is missing");
            xmlDoc.Clear();
            return;
         }
#define POV_FIELD(name, type, settingField, fieldtype, field)                                                                                                                                \
   {                                                                                                                                                                                         \
      const auto node = section->FirstChildElement(name);                                                                                                                                    \
      if (node != nullptr)                                                                                                                                                                   \
      {                                                                                                                                                                                      \
         const char *const t = node->GetText();                                                                                                                                              \
         if (t)                                                                                                                                                                              \
         {                                                                                                                                                                                   \
            type value;                                                                                                                                                                      \
            if (my_from_chars(t, t + strlen(t), value).ec == std::errc {})                                                                                                                   \
            {                                                                                                                                                                                \
               if (toUserSettings)                                                                                                                                                           \
                  m_settings.Set(Settings::GetRegistry().GetPropertyId("TableOverride"s, keyPrefix + (settingField)).value(), value, true);                                                  \
               else                                                                                                                                                                          \
                  field = static_cast<fieldtype>(value);                                                                                                                                     \
            }                                                                                                                                                                                \
         }                                                                                                                                                                                   \
      }                                                                                                                                                                                      \
   }
         static const string sections[] = { "desktop"s, "fullscreen"s, "fullsinglescreen"s };
         for (int i = 0; i < static_cast<int>(ViewSetupID::Count); i++)
         {
            const auto section = root->FirstChildElement(sections[i].c_str());
            if (section)
            {
               const string &keyPrefix = vsPrefix[i];
               POV_FIELD("inclination", float, "LookAt", float, mViewSetups[i].mLookAt);
               POV_FIELD("fov", float, "FOV", float, mViewSetups[i].mFOV);
               POV_FIELD("layback", float, "Layback", float, mViewSetups[i].mLayback);
               POV_FIELD("lookat", float, "LookAt", float, mViewSetups[i].mLookAt);
               POV_FIELD("rotation", float, "Rotation", float, mViewSetups[i].mViewportRotation);
               POV_FIELD("xscale", float, "ScaleX", float, mViewSetups[i].mSceneScaleX);
               POV_FIELD("yscale", float, "ScaleY", float, mViewSetups[i].mSceneScaleY);
               POV_FIELD("zscale", float, "ScaleZ", float, mViewSetups[i].mSceneScaleZ);
               POV_FIELD("xoffset", float, "PlayerX", float, mViewSetups[i].mViewX);
               POV_FIELD("yoffset", float, "PlayerY", float, mViewSetups[i].mViewY);
               POV_FIELD("zoffset", float, "PlayerZ", float, mViewSetups[i].mViewZ);
               POV_FIELD("ViewHOfs", float, "HOfs", float, mViewSetups[i].mViewHOfs);
               POV_FIELD("ViewVOfs", float, "VOfs", float, mViewSetups[i].mViewVOfs);
               POV_FIELD("WindowTopZOfs", float, "WindowTop", float, mViewSetups[i].mWindowTopZOfs);
               POV_FIELD("WindowBottomZOfs", float, "WindowBot", float, mViewSetups[i].mWindowBottomZOfs);
               POV_FIELD("LayoutMode", int, "Mode", ViewLayoutMode, mViewSetups[i].mMode);
            }
         }
         for (int i = 0; i < static_cast<int>(ViewSetupID::Count); i++)
            mViewSetups[i].mViewportRotation = ViewSetup::NormalizeViewportRotation(mViewSetups[i].mViewportRotation);
#undef POV_FIELD
         if (toUserSettings)
         {
            const auto section = root->FirstChildElement("customsettings");
            if (section)
            {
               #define POV_FIELD(name, type, savecondition) \
               { \
                  const auto node = section->FirstChildElement(name); \
                  if (node != nullptr) \
                  { \
                     const char * const t = node->GetText(); \
                     if (t) \
                     { \
                     type value; \
                     if(my_from_chars(t,t+strlen(t),value).ec == std::errc{}) \
                     { \
                     savecondition; \
                     } \
                     } \
                  } \
               }

               POV_FIELD("postprocAA", int, if (value > -1) m_settings.SetPlayer_AAFactor(value == 0 ? 1.f : 2.f, true)); // remap to new AA
               POV_FIELD("postprocAA", int, if(value > -1) m_settings.SetPlayer_FXAA(value == 1 ? Standard_FXAA : Disabled, true));
               POV_FIELD("ingameAO", int, if(value != -1) m_settings.SetPlayer_DisableAO(value == 0, true));
               POV_FIELD("ScSpReflect", int, if(value != -1) m_settings.SetPlayer_SSRefl(value != 0, true));
               //POV_FIELD("FPSLimiter", int, tableAdaptiveVSync, );
               {
               const auto node = section->FirstChildElement("FPSLimiter");
               if (node)
               {
                  int tableAdaptiveVSync;
                  sscanf_s(node->GetText(), "%i", &tableAdaptiveVSync);
                  if (tableAdaptiveVSync != -1)
                  {
                     switch (tableAdaptiveVSync)
                     {
                     case 0:
                        m_settings.SetPlayer_MaxFramerate(0, true);
                        m_settings.SetPlayer_SyncMode(VideoSyncMode::VSM_NONE, true);
                        break;
                     case 1:
                        m_settings.SetPlayer_MaxFramerate(-1, true);
                        m_settings.SetPlayer_SyncMode(VideoSyncMode::VSM_VSYNC, true);
                        break;
                     case 2:
                        m_settings.SetPlayer_MaxFramerate(-1, true);
                        m_settings.SetPlayer_SyncMode(VideoSyncMode::VSM_ADAPTIVE_VSYNC, true);
                        break;
                     default:
                        m_settings.SetPlayer_MaxFramerate(static_cast<float>(tableAdaptiveVSync), true);
                        m_settings.SetPlayer_SyncMode(VideoSyncMode::VSM_ADAPTIVE_VSYNC, true);
                        break;
                     }
                  }
               }
               }
               POV_FIELD("BallTrail", int, if(value != -1) m_settings.SetPlayer_BallTrail(value == 1, true));
               POV_FIELD("BallTrailStrength", float, m_settings.SetPlayer_BallTrailStrength(value, true));
               //int overwriteGlobalDetailLevel = (int)m_overwriteGlobalDetailLevel;
               //POV_FIELD("OverwriteDetailsLevel", "%i", overwriteGlobalDetailLevel);
               {
               const auto node = section->FirstChildElement("OverwriteDetailsLevel");
               if (node)
               {
                  int val;
                  sscanf_s(node->GetText(), "%i", &val);
                  if (val == 1)
                     POV_FIELD("DetailsLevel", int, m_settings.SetPlayer_AlphaRampAccuracy(value, true));
               }
               }
               {
               const auto node2 = section->FirstChildElement("OverwriteNightDay");
               if (node2)
               {
                  int val;
                  sscanf_s(node2->GetText(), "%i", &val);
                  //m_overwriteGlobalDayNight = (val == 1);
                  if (val == 1)
                  {
                     m_settings.SetPlayer_OverrideTableEmissionScale(true, true);
                     POV_FIELD("NightDayLevel", float, m_settings.SetPlayer_EmissionScale(value / 100.f, true));
                  }
               }
               }
               POV_FIELD("GameplayDifficulty", float, m_settings.SetTableOverride_Difficulty(value / 100.f, true));
               POV_FIELD("SoundVolume", int, m_settings.SetPlayer_SoundVolume(value, true));
               POV_FIELD("MusicVolume", int, m_settings.SetPlayer_MusicVolume(value, true));
               // FIXME these are the last 3 settings which were not ported to the setting API
               // - for physics set, since they can be applied at the part level, for each flipper
               // - for ball reflection, since I don't think that matters and there is no obvious way
               //POV_FIELD("BallReflection", "%i", m_useReflectionForBalls); // removed in 10.8
               /* node = section->FirstChildElement("PhysicsSet");
               if (node)
                  sscanf_s(node->GetText(), "%i", &m_overridePhysics);
               node = section->FirstChildElement("IncludeFlipperPhysics");
               if (node)
               {
                  int value;
                  sscanf_s(node->GetText(), "%i", &value);
                  m_overridePhysicsFlipper = (value == 1);
               } */
               #undef POV_FIELD
            }
         }
      }
      catch (...)
      {
         ShowError("Error parsing POV XML file");
      }
      xmlDoc.Clear();
   }

   // If loaded without UI interaction, do not mark settings as modified
   if (toUserSettings)
      m_settings.SetModified(wasModified);

   // update properties UI
   if (!toUserSettings)
   {
      SetNonUndoableDirty(SaveDirtyState::Dirty);
      InvalidatePlayerViewLayout();
   }
   if (m_tableEditor)
      m_tableEditor->RefreshProperties();
}

// Select file and export the point of view definition
void PinTable::ExportBackdropPOV(const std::filesystem::path &filename)
{
   // The table's settings file holds its other overrides too: write the views through the table's settings layer, which keeps them
   // (a separate settings document would replace the whole file). Views are contextual properties, so they are always written
   const std::filesystem::path tableSettingsFile = GetSettingsFileName();
   std::error_code ec;
   const bool toTableSettings
      = !filename.empty() && !tableSettingsFile.empty() && (filename == tableSettingsFile || std::filesystem::equivalent(filename, tableSettingsFile, ec));
   Settings exportSettings;
   Settings &settings = toTableSettings ? m_settings : exportSettings;
   for (int i = 0; i < static_cast<int>(ViewSetupID::Count); i++)
      mViewSetups[i].SaveToSettings(settings, static_cast<ViewSetupID>(i), toTableSettings);
   if (settings.IsModified())
   {
      if (!toTableSettings)
         settings.SetIniPath(filename);
      settings.Save();
      if (g_pplayer && g_pplayer->m_liveUI)
         g_pplayer->m_liveUI->PushNotification("POV exported to " + PathToUTF8(filename), 5000);
   }
   else if (g_pplayer && g_pplayer->m_liveUI)
   {
      g_pplayer->m_liveUI->PushNotification("POV was not exported to " + PathToUTF8(filename) + " (nothing to save)", 5000);
   }

   PLOGI << "View setup exported to '" << filename << '\'';
}

void PinTable::SetDirtyScript(SaveDirtyState sds)
{
   const SaveDirtyState prevDirtyState = GetDirtyState();
   m_sdsDirtyScript = sds;
   CheckDirty(prevDirtyState);
}

void PinTable::SetDirty(SaveDirtyState sds)
{
   const SaveDirtyState prevDirtyState = GetDirtyState();
   m_sdsDirtyProp = sds;
   CheckDirty(prevDirtyState);
}

void PinTable::SetNonUndoableDirty(SaveDirtyState sds)
{
   const SaveDirtyState prevDirtyState = GetDirtyState();
   m_sdsNonUndoableDirty = sds;
   CheckDirty(prevDirtyState);
}

SaveDirtyState PinTable::GetDirtyState() const { return (SaveDirtyState)max(max((int)m_sdsDirtyProp, (int)m_sdsDirtyScript), (int)m_sdsNonUndoableDirty); }

void PinTable::CheckDirty(const SaveDirtyState prevDirtyState)
{
   const SaveDirtyState dirtyState = GetDirtyState();
   if (m_tableEditor && dirtyState != prevDirtyState)
      m_tableEditor->OnDirtyStateChanged(dirtyState);
}

void PinTable::Uncreate(IEditable *pie)
{
   // Collections may have been edited since the creation (not undoable): drop the part from them
   const vector<Collection *> collections = pie->m_vCollection;
   for (Collection *const pcollection : collections)
      RemovePartFromCollection(pcollection, pie);

   RemovePart(pie);

   pie->Release();
}

void PinTable::Undelete(IEditable *pie)
{
   AddPart(pie);
   // Restore the collection memberships kept on delete, skipping the collections removed meanwhile (not undoable)
   const vector<Collection *> collections = std::move(pie->m_vCollection);
   pie->m_vCollection.clear();
   pie->m_viCollection.clear();
   for (Collection *const pcollection : collections)
      if (std::ranges::any_of(m_vcollection, [pcollection](const Collection *col) { return col == pcollection; }))
         AddPartToCollection(pcollection, pie);
   SetDirtyDraw();
}

void PinTable::SetDefaultPhysics(const bool fromMouseClick)
{
   m_Gravity = 0.97f*GRAVITYCONST;

   m_friction = DEFAULT_TABLE_CONTACTFRICTION;
   m_elasticity = DEFAULT_TABLE_ELASTICITY;
   m_elasticityFalloff = DEFAULT_TABLE_ELASTICITY_FALLOFF;
   m_scatter = DEFAULT_TABLE_PFSCATTERANGLE;
}

STDMETHODIMP PinTable::get_FileName(BSTR *pVal)
{
   *pVal = MakeWideBSTR(m_title);
   return S_OK;
}

STDMETHODIMP PinTable::get_Name(BSTR *pVal)
{
   *pVal = MakeWideBSTR(m_name);
   return S_OK;
}

STDMETHODIMP PinTable::put_Name(BSTR newVal)
{
   SetName(MakeString(newVal));
   return S_OK;
}

VPX::Sound *PinTable::GetSound(const string &name) const
{
   auto sound = std::ranges::find_if(m_vsound, [&](const VPX::Sound *const ps) { return StrCompareNoCase(ps->GetName(), name); });
   if (sound != m_vsound.end())
      return *sound;
   return nullptr;
}

STDMETHODIMP PinTable::PlaySound(BSTR soundName, int loopcount, float volume, float pan, float randompitch, int pitch, VARIANT_BOOL usesame, VARIANT_BOOL restart, float front_rear_fade)
{
   if (g_pplayer == nullptr || g_pplayer->m_audioPlayer == nullptr)
      return S_OK;
   const string name = MakeString(soundName);
   if (StrCompareNoCase("knock"s, name) || StrCompareNoCase("knocker"s, name)) // FIXME remove or port to plugin
      ushock_output_knock();
   VPX::Sound *const sound = GetSound(name);
   if (sound)
   {
      g_pplayer->m_audioPlayer->PlaySound(sound, volume, randompitch, pitch, pan, front_rear_fade, loopcount, VBTOb(usesame), VBTOb(restart), m_TableSoundVolume);
   }
   else if (!name.empty() && !m_loggedSoundErrors.contains(name))
   {
      m_loggedSoundErrors.insert(name);
      PLOGW << "Request to play \"" << name << "\", but sound was not found.";
   }
   return S_OK;
}

STDMETHODIMP PinTable::PlaySoundAt(BSTR soundName, float x, float y, float z, int loopcount, float volume, float randompitch, int pitch, VARIANT_BOOL usesame, VARIANT_BOOL restart)
{
   if (g_pplayer == nullptr || g_pplayer->m_audioPlayer == nullptr)
      return S_OK;
   const string name = MakeString(soundName);
   if (StrCompareNoCase("knock"s, name) || StrCompareNoCase("knocker"s, name)) // FIXME remove or port to plugin
      ushock_output_knock();
   VPX::Sound *const sound = GetSound(name);
   if (sound)
   {
      g_pplayer->m_audioPlayer->PlaySoundAt(sound, x, y, z, volume, randompitch, pitch, loopcount, VBTOb(usesame), VBTOb(restart), m_TableSoundVolume);
   }
   else if (!name.empty() && !m_loggedSoundErrors.contains(name))
   {
      m_loggedSoundErrors.insert(name);
      PLOGW << "Request to play \"" << name << "\", but sound was not found.";
   }
   return S_OK;
}

STDMETHODIMP PinTable::StopSound(BSTR soundName)
{
   if (g_pplayer == nullptr || g_pplayer->m_audioPlayer == nullptr)
      return S_OK;
   const string name = MakeString(soundName);
   VPX::Sound *sound = GetSound(name);
   if (sound)
   {
      g_pplayer->m_audioPlayer->StopSound(sound);
   }
   else if (!name.empty() && !m_loggedSoundErrors.contains(name))
   {
      m_loggedSoundErrors.insert(name);
      PLOGW << "Request to stop \"" << name << "\", but sound was not found.";
   }

   return S_OK;
}

void PinTable::SyncRenderProbeLookup()
{
   // The lookup is only built for a running session: an empty one means lookup falls back to the vector scan
   if (m_renderprobeMap.empty())
      return;
   m_renderprobeMap.clear();
   for (RenderProbe *const probe : m_vrenderprobe)
      m_renderprobeMap[probe->GetName()] = probe;
}

RenderProbe *PinTable::NewRenderProbe()
{
   RenderProbe *const probe = new RenderProbe();
   m_vrenderprobe.push_back(probe);
   SyncRenderProbeLookup();
   return probe;
}

bool PinTable::RenameRenderProbe(RenderProbe *const probe, const string &name)
{
   // Membership first: the probe is only dereferenced once known to be one of the table's
   if (probe == nullptr || std::ranges::find(m_vrenderprobe, probe) == m_vrenderprobe.end())
      return false;
   // The built-in probe is essential to playfield reflections and looked up by its well-known name
   if (StrCompareNoCase(probe->GetName(), RenderProbe::PLAYFIELD_REFLECTION_RENDERPROBE_NAME) || StrCompareNoCase(name, RenderProbe::PLAYFIELD_REFLECTION_RENDERPROBE_NAME))
      return false;
   if (std::ranges::any_of(m_vrenderprobe, [probe, &name](const RenderProbe *other) { return other != probe && StrCompareNoCase(other->GetName(), name); }))
      return false;
   probe->SetName(name);
   SyncRenderProbeLookup();
   return true;
}

string PinTable::GetUniqueRenderProbeName(const string &baseName) const
{
   const auto isUsed = [this](const string &name) { return std::ranges::any_of(m_vrenderprobe, [&name](const RenderProbe *probe) { return StrCompareNoCase(probe->GetName(), name); }); };
   if (!isUsed(baseName))
      return baseName;
   for (int suffix = 2;; suffix++)
      if (string name = baseName + ' ' + std::to_string(suffix); !isUsed(name))
         return name;
}

void PinTable::RemoveRenderProbe(RenderProbe *const probe)
{
   // Membership first: the probe is only dereferenced once known to be one of the table's
   if (probe == nullptr || std::ranges::find(m_vrenderprobe, probe) == m_vrenderprobe.end() || StrCompareNoCase(probe->GetName(), RenderProbe::PLAYFIELD_REFLECTION_RENDERPROBE_NAME))
      return;
   RemoveFromVectorSingle(m_vrenderprobe, probe);
   SyncRenderProbeLookup();
   if (g_pplayer != nullptr)
      g_pplayer->m_infoProbeIndex = m_vrenderprobe.empty() ? 0 : min(g_pplayer->m_infoProbeIndex, static_cast<unsigned int>(m_vrenderprobe.size() - 1));

   // The render thread may still be executing a frame referencing the probe's render targets:
   // release and destroy them at the end of the frame, like renderable parts
   if (probe->IsRenderSetup())
   {
      if (g_pplayer != nullptr && g_pplayer->m_renderer != nullptr)
      {
         g_pplayer->m_renderer->m_renderDevice->AddEndOfFrameCmd(
            [probe]()
            {
               probe->RenderRelease();
               delete probe;
            });
         return;
      }
      probe->RenderRelease();
   }
   delete probe;
}

RenderProbe *PinTable::GetRenderProbe(const string &szName) const
{
   if (szName.empty())
      return nullptr;

   // during playback, we use the hashtable for lookup
   if (!m_renderprobeMap.empty())
   {
      const ankerl::unordered_dense::map<string, RenderProbe *, StringHashFunctor, StringComparator>::const_iterator it = m_renderprobeMap.find(szName);
      if (it != m_renderprobeMap.end())
         return it->second;
      else
         return nullptr;
   }

   for (size_t i = 0; i < m_vrenderprobe.size(); i++)
      if (StrCompareNoCase(m_vrenderprobe[i]->GetName(), szName))
         return m_vrenderprobe[i];

   return nullptr;
}

Light *PinTable::GetLight(const string &szName) const
{
   if (szName.empty())
      return nullptr;

   // during playback, we use the hashtable for lookup
   if (!m_lightMap.empty())
   {
      const ankerl::unordered_dense::map<string, Light *, StringHashFunctor, StringComparator>::const_iterator it = m_lightMap.find(szName);
      if (it != m_lightMap.end())
         return it->second;
      else
         return nullptr;
   }

   for (const auto pedit : m_vedit)
      if (pedit->GetItemType() == ItemTypeEnum::eItemLight && StrCompareNoCase(pedit->GetName(), szName))
         return (Light *)pedit;

   return nullptr;
}

Texture* PinTable::GetImage(const string &szName) const
{
   if (szName.empty())
      return nullptr;

   // during playback, we use the hashtable for lookup
   if (!m_textureMap.empty())
   {
      const ankerl::unordered_dense::map<string, Texture*, StringHashFunctor, StringComparator>::const_iterator
         it = m_textureMap.find(szName);
      if (it != m_textureMap.end())
         return it->second;
      else
         return nullptr;
   }

   for (auto image : m_vimage)
      if (StrCompareNoCase(image->m_name, szName))
         return image;

   return nullptr;
}

Texture *PinTable::ImportImage(const std::filesystem::path &filename, const string &imagename)
{
   Texture *existing = nullptr;
   if (!imagename.empty())
      existing = GetImage(imagename);

   Texture *image = Texture::CreateFromFile(filename);
   if (image == nullptr)
   {
      delete image;
      return nullptr;
   }

   if (!imagename.empty())
      image->m_name = imagename;

   if (existing)
      return ReImportImage(existing, image);

   m_vimage.push_back(image);
   // GetImage looks images up in the texture map once it is set up (play, live editor): keep it in sync so that the parts can use the image right
   // away. An image added under a name already used keeps the existing entry.
   if ((m_liveBaseTable || !m_textureMap.empty()) && m_textureMap.find(image->m_name) == m_textureMap.end())
      m_textureMap[image->m_name] = image;
   if (m_liveBaseTable)
      m_vliveimage.push_back(image);
   return image;
}

Texture *PinTable::ImportImage(Texture *const image)
{
   // A file identical to an image the table already holds is not imported again: the existing image is used instead
   if (Texture *const dup = FindImageByContent(image))
   {
      delete image;
      return dup;
   }

   m_vimage.push_back(image);
   // GetImage looks images up in the texture map once it is set up (play, live editor): keep it in sync so that the parts can use the image right
   // away. An image added under a name already used keeps the existing entry.
   if ((m_liveBaseTable || !m_textureMap.empty()) && m_textureMap.find(image->m_name) == m_textureMap.end())
      m_textureMap[image->m_name] = image;
   if (m_liveBaseTable)
      m_vliveimage.push_back(image);
   return image;
}

Texture *PinTable::ReImportImage(Texture *const oldImage, Texture *const image)
{
   if (image->HasSameContent(*oldImage))
   {
      // The content is unchanged: keep the existing image
      delete image;
      return oldImage;
   }

   image->m_alphaTestValue = oldImage->m_alphaTestValue;
   RemoveFromVectorSingle(m_vimage, oldImage);
   if (m_liveBaseTable)
      RemoveFromVectorSingle(m_vliveimage, oldImage);
   // As in RemoveImage: a running player would keep the old image's texture data, with a dangling pointer to it
   if (g_pplayer && g_pplayer->m_renderer)
      g_pplayer->m_renderer->m_renderDevice->m_texMan.UnloadTexture(oldImage);
   delete oldImage;

   m_vimage.push_back(image);
   // GetImage looks images up in the texture map once it is set up (play, live editor): a reimported image takes over the lookup entry
   if (m_liveBaseTable || !m_textureMap.empty())
      m_textureMap[image->m_name] = image;
   if (m_liveBaseTable)
      m_vliveimage.push_back(image);
   return image;
}

Texture *PinTable::FindImageByContent(const Texture *const image) const
{
   const auto it = std::ranges::find_if(m_vimage, [image](const Texture *other) { return other != image && other->HasSameContent(*image); });
   return it != m_vimage.end() ? *it : nullptr;
}

Texture *PinTable::DetachImage(Texture *const ppi)
{
   RemoveFromVectorSingle(m_vimage, ppi);
   if (m_liveBaseTable)
      RemoveFromVectorSingle(m_vliveimage, ppi); // Images imported into a live copy are owned through this list

   // The lookup table must not keep pointing at the detached image: drop its entry, or hand it to another image of the same name
   if (const auto it = m_textureMap.find(ppi->m_name); it != m_textureMap.end() && it->second == ppi)
   {
      const auto other = std::ranges::find_if(m_vimage, [ppi](const Texture *image) { return StrCompareNoCase(image->m_name, ppi->m_name); });
      if (other != m_vimage.end())
         it->second = *other;
      else
         m_textureMap.erase(it);
   }

   // A running player (live editor) would keep the image's texture data, with a dangling pointer to it
   if (g_pplayer && g_pplayer->m_renderer)
      g_pplayer->m_renderer->m_renderDevice->m_texMan.UnloadTexture(ppi);

   return ppi;
}

void PinTable::AttachImage(Texture *const ppi)
{
   assert(FindIndexOf(m_vimage, ppi) == -1);
   m_vimage.push_back(ppi);
   // As in ImportImage: GetImage looks images up in the texture map once it is set up (play, live editor)
   if ((m_liveBaseTable || !m_textureMap.empty()) && m_textureMap.find(ppi->m_name) == m_textureMap.end())
      m_textureMap[ppi->m_name] = ppi;
   if (m_liveBaseTable)
      m_vliveimage.push_back(ppi);
}

void PinTable::RemoveImage(Texture *const ppi) { delete DetachImage(ppi); }

bool PinTable::IsMaterialNameUnique(const string &name) const
{
   for (size_t i = 0; i < m_materials.size(); i++)
      if (StrCompareNoCase(m_materials[i]->m_name, name))
         return false;

   return true;
}


Material* PinTable::GetMaterial(const string &name) const
{
   if (name.empty())
      return m_dummyMaterial.get();

   // during playback, we use the hashtable for lookup
   if (!m_materialMap.empty())
   {
      const ankerl::unordered_dense::map<string, Material*, StringHashFunctor, StringComparator>::const_iterator
         it = m_materialMap.find(name);
      if (it != m_materialMap.end())
         return it->second;
      else
         return m_dummyMaterial.get();
   }

   for (size_t i = 0; i < m_materials.size(); i++)
      if (StrCompareNoCase(m_materials[i]->m_name, name))
         return m_materials[i];

   return m_dummyMaterial.get();
}

void PinTable::AddMaterial(Material * const pmat)
{
   if (pmat->m_name.empty() || pmat->m_name == "dummyMaterial")
      pmat->m_name = "Material"sv;

   if (!IsMaterialNameUnique(pmat->m_name) || pmat->m_name == "Material")
   {
      int suffix = 1;
      string textBuf;
      do
      {
         textBuf = pmat->m_name + std::to_string(suffix);
         suffix++;
      } while (!IsMaterialNameUnique(textBuf));
      pmat->m_name = textBuf;
   }

   m_materials.push_back(pmat);
}

Material *PinTable::DetachMaterial(Material *const pmat)
{
   RemoveFromVectorSingle(m_materials, pmat);

   // As for images, the playback lookup table must not keep pointing at the detached material
   if (const auto it = m_materialMap.find(pmat->m_name); it != m_materialMap.end() && it->second == pmat)
   {
      const auto other = std::ranges::find_if(m_materials, [pmat](const Material *material) { return StrCompareNoCase(material->m_name, pmat->m_name); });
      if (other != m_materials.end())
         it->second = *other;
      else
         m_materialMap.erase(it);
   }

   return pmat;
}

void PinTable::AttachMaterial(Material *const pmat)
{
   assert(FindIndexOf(m_materials, pmat) == -1);
   m_materials.push_back(pmat);
   if (!m_materialMap.empty() && m_materialMap.find(pmat->m_name) == m_materialMap.end())
      m_materialMap[pmat->m_name] = pmat;
}

void PinTable::RemoveMaterial(Material *const pmat) { delete DetachMaterial(pmat); }

bool PinTable::GetImageLink(const Texture * const ppi) const
{
   return StrCompareNoCase(ppi->m_name, m_screenShot);
}

PinBinary *PinTable::GetImageLinkBinary(const int id)
{
   switch (id)
   {
   case 1: //Screenshot
      // Transfer ownership of the screenshot pinbinary blob to the image
      PinBinary * const pbT = m_pbTempScreenshot;
      m_pbTempScreenshot = nullptr;
      return pbT;
      break;
   }

   return nullptr;
}

void PinTable::ParseScript(const string& script, vector<string>& functions, vector<string>& identifiers, const std::function<void(const string&, int)>& onDuplicate) const
{
   // Ultra basic parser to get a (somewhat) valid list of referenced parts
   const char *const szText = script.c_str();
   const char *wordStart = nullptr;
   const char *wordPos = szText;
   string inClass;
   bool nextIsFunc = false, nextIsEnd = false, nextIsClass = false, isInString = false, isInComment = false;
   int line = 0;
   while (wordPos[0] != '\0')
   {
      if (isInComment)
      {
         // skip
      }
      else if (wordPos[0] == '"')
         isInString = !isInString;
      else if (!isInString)
      {
         // Detect comments
         if (wordPos[0] == '\'')
            isInComment = true;
         // Split identifiers (eventually class/function identifier)
         else if (wordPos[0] == ' ' || wordPos[0] == '\r' || wordPos[0] == '\t' || wordPos[0] == '\n' || wordPos[0] == '.' || wordPos[0] == ':' || wordPos[0] == '(' || wordPos[0] == ')'
            || wordPos[0] == '[' || wordPos[0] == ']')
         {
            if (wordStart)
            {
               string word(wordStart, (int)(wordPos - wordStart));
               StrToLower(word);
               if (word == "end" || word == "exit")
               {
                  nextIsFunc = false;
                  nextIsEnd = true;
               }
               else if (word == "class")
               {
                  if (nextIsEnd)
                     inClass.clear();
                  nextIsClass = !nextIsEnd;
                  nextIsEnd = false;
               }
               else if (word == "function" || word == "sub")
               {
                  nextIsFunc = !nextIsEnd;
                  nextIsEnd = false;
               }
               else
               {
                  if (word[0] >= 'a' && word[0] <= 'z')
                  {
                     if (nextIsClass)
                        inClass = word;
                     else if (nextIsFunc)
                     {
                        //ss << "- " << word << ", line=" << (line + 1) << ", class=" << inClass << "\r\n";
                        if (FindIndexOf(functions, inClass + '.' + word) != -1)
                           onDuplicate(word, line);
                        else
                           functions.push_back(inClass + '.' + word);
                     }
                     else if (FindIndexOf(identifiers, word) == -1)
                        identifiers.push_back(word);
                  }
                  nextIsFunc = false;
                  nextIsEnd = false;
                  nextIsClass = false;
               }
            }
            wordStart = nullptr;
         }
         else if (wordStart == nullptr)
            wordStart = wordPos;
      }
      // Next line
      if (wordPos[0] == '\n')
      {
         isInComment = false;
         line++;
      }

      wordPos++;
   }
}

void PinTable::SanitizePhysicsData()
{
   // Friction coefficients can not be negative: earlier versions did not check them, and the physics then produced anti-friction.
   // There is no upper limit, as coefficients above 1 are valid (e.g. rubber)
   m_loadFixes.clear();
   const auto fixFriction = [this](float &friction, const string &owner)
   {
      if (friction >= 0.f) // NaN is fixed too
         return;
      m_loadFixes.push_back(std::format("{} had an invalid friction ({}), it was set to 0 (save the table to keep the fix)", owner, friction));
      PLOGW << m_loadFixes.back();
      friction = 0.f;
   };
   fixFriction(m_friction, "Playfield"s);
   for (IEditable *const part : m_vedit)
   {
      float *friction = nullptr;
      switch (part->GetItemType())
      {
      case eItemFlipper: friction = &static_cast<Flipper *>(part)->m_d.m_friction; break;
      case eItemGate: friction = &static_cast<Gate *>(part)->m_d.m_friction; break;
      case eItemHitTarget: friction = &static_cast<HitTarget *>(part)->m_d.m_friction; break;
      case eItemPrimitive: friction = &static_cast<Primitive *>(part)->m_d.m_friction; break;
      case eItemRamp: friction = &static_cast<Ramp *>(part)->m_d.m_friction; break;
      case eItemRubber: friction = &static_cast<Rubber *>(part)->m_d.m_friction; break;
      case eItemSurface: friction = &static_cast<Surface *>(part)->m_d.m_friction; break;
      default: break; // Other parts do not use their friction
      }
      if (friction)
         fixFriction(*friction, "Part '" + part->GetName() + '\'');
   }
   for (Material *const material : m_materials)
      fixFriction(material->m_fFriction, "Material '" + material->m_name + '\'');
}

string PinTable::AuditTable(bool log) const
{
   // The audit checks live in TableAudit (items carry subjects and optional fixes for the
   // live editor's Audit & Fix dialog); this is the legacy textual report of its findings.
   const string msg = "Table audit:\r\n" + TableAudit::Run(const_cast<PinTable &>(*this)).Format();
   if (log)
   {
      string msg2 = msg;
      std::erase(msg2, '\r');
      PLOGI << trim_string(msg2);
   }
   return msg;
}

STDMETHODIMP PinTable::get_Image(BSTR *pVal)
{
   *pVal = MakeWideBSTR(m_image);
   return S_OK;
}

STDMETHODIMP PinTable::put_Image(BSTR newVal)
{
   const string szImage = MakeString(newVal);
   const Texture * const tex = GetImage(szImage);
   if (tex && tex->IsHDR())
   {
       ShowError("Cannot use a HDR image (.exr/.hdr) here");
       return E_FAIL;
   }

   m_image = szImage;

   return S_OK;
}

STDMETHODIMP PinTable::GetPredefinedStrings(DISPID dispID, CALPOLESTR *pcaStringsOut, CADWORD *pcaCookiesOut)
{
   return GetPredefinedStrings(dispID, pcaStringsOut, pcaCookiesOut, nullptr);
}

STDMETHODIMP PinTable::GetPredefinedValue(DISPID dispID, DWORD dwCookie, VARIANT *pVarOut)
{
   return GetPredefinedValue(dispID, dwCookie, pVarOut, nullptr);
}

STDMETHODIMP PinTable::GetPredefinedStrings(DISPID dispID, CALPOLESTR *pcaStringsOut, CADWORD *pcaCookiesOut, IEditable *piedit)
{
   if (pcaStringsOut == nullptr || pcaCookiesOut == nullptr)
      return E_POINTER;

   size_t cvar;
   WCHAR **rgstr;
   uint32_t *rgdw;

   switch (dispID)
   {
   case DISPID_Image:
   case DISPID_Image2:
   case DISPID_Image3:
   case DISPID_Image4:
   case DISPID_Image5:
   case DISPID_Image6:
   case DISPID_Image7:
   case DISPID_Image8:
   {
      cvar = m_vimage.size();

      rgstr = (WCHAR **)CoTaskMemAlloc((cvar + 1) * sizeof(WCHAR *));
      rgdw = (uint32_t *)CoTaskMemAlloc((cvar + 1) * sizeof(uint32_t));

      const wstring tmp = LocalStringW(IDS_NONE).m_buffer;
      rgstr[0] = (WCHAR *)CoTaskMemAlloc((tmp.length()+1) * sizeof(WCHAR));
      wcsncpy_s(rgstr[0], tmp.length()+1, tmp.c_str());
      rgdw[0] = ~0u;

      for (size_t ivar = 0; ivar < cvar; ivar++)
      {
         const int cwch = (int)m_vimage[ivar]->m_name.length() + 1;
         WCHAR* const wzDst = (WCHAR *)CoTaskMemAlloc(cwch*sizeof(WCHAR));
         if (wzDst == nullptr)
            ShowError("DISPID_Image alloc failed");
         else
            MultiByteToWideCharNull(CP_UTF8, 0, m_vimage[ivar]->m_name.c_str(), -1, wzDst, cwch);

         //MsoWzCopy(szSrc,szDst);
         rgstr[ivar + 1] = wzDst;
         rgdw[ivar + 1] = (uint32_t)ivar;
      }
      cvar++;
   }
   break;
   case IDC_MATERIAL_COMBO:
   case IDC_MATERIAL_COMBO2:
   case IDC_MATERIAL_COMBO3:
   case IDC_MATERIAL_COMBO4:
   {
      cvar = m_materials.size();

      rgstr = (WCHAR **)CoTaskMemAlloc((cvar + 1) * sizeof(WCHAR *));
      rgdw = (uint32_t *)CoTaskMemAlloc((cvar + 1) * sizeof(uint32_t));

      const wstring tmp = LocalStringW(IDS_NONE).m_buffer;
      rgstr[0] = (WCHAR *)CoTaskMemAlloc((tmp.length()+1) * sizeof(WCHAR));
      wcsncpy_s(rgstr[0], tmp.length()+1, tmp.c_str());
      rgdw[0] = ~0u;

      for (size_t ivar = 0; ivar < cvar; ivar++)
      {
         const int cwch = (int)m_materials[ivar]->m_name.length() + 1;
         WCHAR* const wzDst = (WCHAR *)CoTaskMemAlloc(cwch*sizeof(WCHAR));
         if (wzDst == nullptr)
            ShowError("IDC_MATERIAL_COMBO alloc failed");
         else
            MultiByteToWideCharNull(CP_UTF8, 0, m_materials[ivar]->m_name.c_str(), -1, wzDst, cwch);

         //MsoWzCopy(szSrc,szDst);
         rgstr[ivar + 1] = wzDst;
         rgdw[ivar + 1] = (uint32_t)ivar;
      }
      cvar++;
      break;
   }
   case DISPID_Sound:
   {
      cvar = m_vsound.size();

      rgstr = (WCHAR **)CoTaskMemAlloc((cvar + 1) * sizeof(WCHAR *));
      rgdw = (uint32_t *)CoTaskMemAlloc((cvar + 1) * sizeof(uint32_t));

      rgstr[0] = (WCHAR *)CoTaskMemAlloc(7 * sizeof(WCHAR));
      wcsncpy_s(rgstr[0], 7, L"<None>");
      rgdw[0] = ~0u;

      for (size_t ivar = 0; ivar < cvar; ivar++)
      {
         const int cwch = (int)m_vsound[ivar]->GetName().length() + 1;
         rgstr[ivar + 1] = (WCHAR *)CoTaskMemAlloc(cwch * sizeof(WCHAR));
         if (rgstr[ivar + 1] == nullptr)
            ShowError("DISPID_Sound alloc failed");
         else
            MultiByteToWideCharNull(CP_UTF8, 0, m_vsound[ivar]->GetName().c_str(), -1, rgstr[ivar + 1], cwch);

         //MsoWzCopy(szSrc,szDst);
         rgdw[ivar + 1] = (uint32_t)ivar;
      }
      cvar++;
   }
   break;

   case DISPID_Collection:
   {
      cvar = m_vcollection.size();

      rgstr = (WCHAR **)CoTaskMemAlloc((cvar + 1) * sizeof(WCHAR *));
      rgdw = (uint32_t *)CoTaskMemAlloc((cvar + 1) * sizeof(uint32_t));

      rgstr[0] = (WCHAR *)CoTaskMemAlloc(7 * sizeof(WCHAR));
      wcsncpy_s(rgstr[0], 7, L"<None>");
      rgdw[0] = ~0u;

      size_t ivar = 0;
      for (auto pcol : m_vcollection)
      {
         const wstring wzName = MakeWString(pcol->m_name);
         const size_t len = wzName.length();
         rgstr[ivar + 1] = (WCHAR *)CoTaskMemAlloc((len + 1) * sizeof(WCHAR));
         if (rgstr[ivar + 1] == nullptr)
            ShowError("DISPID_Collection alloc failed (1)");
         else
         {
            memcpy(rgstr[ivar + 1], wzName.c_str(), len * sizeof(WCHAR));
            rgstr[ivar + 1][len] = L'\0';
         }
         rgdw[ivar + 1] = (uint32_t)ivar;
         ivar++;
      }
      cvar++;
   }
   break;

   case DISPID_Surface:
   {
      cvar = 0;

      constexpr bool ramps = true;
      constexpr bool flashers = true;

      for (const auto edit : m_vedit)
         if (edit->GetItemType() == eItemSurface ||
            (ramps && edit->GetItemType() == eItemRamp) ||
            //!! **************** warning **********************
            // added to render to surface of DMD style lights and emreels
            // but no checks are being performed at moment:
            (flashers && edit->GetItemType() == eItemFlasher))
            cvar++;

      rgstr = (WCHAR **)CoTaskMemAlloc((cvar + 1) * sizeof(WCHAR *));
      rgdw = (uint32_t *)CoTaskMemAlloc((cvar + 1) * sizeof(uint32_t));

      cvar = 0;

      WCHAR *wzDst = (WCHAR *)CoTaskMemAlloc(7 * sizeof(WCHAR));
      if (wzDst == nullptr)
         ShowError("DISPID_Surface alloc failed (0)");
      else
         wcsncpy_s(wzDst, 7, L"<None>");
      rgstr[cvar] = wzDst;
      rgdw[cvar] = ~0u;
      cvar++;

      for (size_t ivar = 0; ivar < m_vedit.size(); ivar++)
      {
         if (m_vedit[ivar]->GetItemType() == eItemSurface ||
            (ramps && m_vedit[ivar]->GetItemType() == eItemRamp) ||
            //!! **************** warning **********************
            // added to render to surface of DMD style lights and emreels
            // but no checks are being performed at the moment:
            (flashers && m_vedit[ivar]->GetItemType() == eItemFlasher))
         {
            const wstring sname = MakeWString(m_vedit[ivar]->GetIScriptable()->m_name);

            const size_t len = sname.length();
            //wzDst = ::SysAllocString(bstr);

            wzDst = (WCHAR *)CoTaskMemAlloc((len+1) * sizeof(WCHAR));
            if (wzDst == nullptr)
               ShowError("DISPID_Surface alloc failed (1)");
            else
            {
               memcpy(wzDst, sname.c_str(), len * sizeof(WCHAR));
               wzDst[len] = L'\0';
            }
            rgstr[cvar] = wzDst;
            rgdw[cvar] = (uint32_t)ivar;
            cvar++;
         }
      }
   }
   break;
   case IDC_EFFECT_COMBO:
   {
      cvar = 5;

      rgstr = (WCHAR **)CoTaskMemAlloc(cvar* sizeof(WCHAR *));
      rgdw = (uint32_t *)CoTaskMemAlloc(cvar * sizeof(uint32_t));

      rgstr[0] = (WCHAR *)CoTaskMemAlloc(5 * sizeof(WCHAR));
      wcsncpy_s(rgstr[0], 5, L"None");
      rgdw[0] = ~0u;
      rgstr[1] = (WCHAR *)CoTaskMemAlloc(9 * sizeof(WCHAR));
      wcsncpy_s(rgstr[1], 9, L"Additive");
      rgdw[1] = 1;
      rgstr[2] = (WCHAR *)CoTaskMemAlloc(9 * sizeof(WCHAR));
      wcsncpy_s(rgstr[2], 9, L"Multiply");
      rgdw[2] = 2;
      rgstr[3] = (WCHAR *)CoTaskMemAlloc(8 * sizeof(WCHAR));
      wcsncpy_s(rgstr[3], 8, L"Overlay");
      rgdw[3] = 3;
      rgstr[4] = (WCHAR *)CoTaskMemAlloc(7 * sizeof(WCHAR));
      wcsncpy_s(rgstr[4], 7, L"Screen");
      rgdw[4] = 4;

      break;
   }
   default:
      return E_NOTIMPL;
   }

   pcaStringsOut->cElems = (int)cvar;
   pcaStringsOut->pElems = rgstr;

   pcaCookiesOut->cElems = (int)cvar;
   pcaCookiesOut->pElems = (DWORD*)rgdw;

   return S_OK;
}

STDMETHODIMP PinTable::GetPredefinedValue(DISPID dispID, DWORD dwCookie, VARIANT *pVarOut, IEditable *piedit)
{
   WCHAR *wzDst;

   switch (dispID)
   {
   default: return E_NOTIMPL;

   case DISPID_Image:
   case DISPID_Image2:
   case DISPID_Image3:
   case DISPID_Image4:
   case DISPID_Image5:
   case DISPID_Image6:
   case DISPID_Image7:
   case DISPID_Image8:
   {
      if (dwCookie == -1)
      {
         wzDst = new WCHAR[1];
         wzDst[0] = L'\0';
      }
      else
         wzDst = MakeWide(m_vimage[dwCookie]->m_name);
   }
   break;
   case IDC_MATERIAL_COMBO:
   case IDC_MATERIAL_COMBO2:
   case IDC_MATERIAL_COMBO3:
   case IDC_MATERIAL_COMBO4:
   {
      if (dwCookie == -1)
      {
         wzDst = new WCHAR[1];
         wzDst[0] = L'\0';
      }
      else
         wzDst = MakeWide(m_materials[dwCookie]->m_name);
      break;
   }
   case DISPID_Sound:
   {
      if (dwCookie == -1)
      {
         wzDst = new WCHAR[1];
         wzDst[0] = L'\0';
      }
      else
         wzDst = MakeWide(m_vsound[dwCookie]->GetName());
   }
   break;
   case DISPID_Collection:
   {
      if (dwCookie == -1)
      {
         wzDst = new WCHAR[1];
         wzDst[0] = L'\0';
      }
      else
      {
         const wstring wzName = MakeWString(m_vcollection[dwCookie]->m_name);
         const size_t len = wzName.length();
         wzDst = new WCHAR[len+1];
         memcpy(wzDst, wzName.c_str(), len * sizeof(WCHAR));
         wzDst[len] = L'\0';
      }
   }
   break;
   case IDC_EFFECT_COMBO:
   {
      const int idx = (dwCookie == -1) ? 0 : dwCookie;
      static const wstring filterNames[5] = { L"None"s, L"Additive"s, L"Multiply"s, L"Overlay"s, L"Screen"s };
      const size_t cwch = filterNames[idx].length() + 1;
      wzDst = new WCHAR[cwch];
      wcsncpy_s(wzDst, cwch, filterNames[idx].c_str());
      break;
   }
   case DISPID_Surface:
   {
      if (dwCookie == -1)
      {
         wzDst = new WCHAR[1];
         wzDst[0] = L'\0';
      }
      else
      {
         const wstring sname = MakeWString(m_vedit[dwCookie]->GetIScriptable()->m_name);
         const size_t len = sname.length();
         wzDst = new WCHAR[len+1];
         memcpy(wzDst, sname.c_str(), len * sizeof(WCHAR));
         wzDst[len] = L'\0';
      }
   }
   break;
   }

   CComVariant var(wzDst);

   delete [] wzDst;

   return var.Detach(pVarOut);
}

float PinTable::GetSurfaceHeight(const string& name, float x, float y) const
{
   if (name.empty())
      return 0.f;

   for (const auto item : m_vedit)
   {
      const ItemTypeEnum type = item->GetItemType();
      if ((type == eItemSurface || type == eItemRamp) && StrCompareNoCase(item->GetIScriptable()->m_name, name))
         return type == eItemSurface ? static_cast<const Surface *>(item)->m_d.m_heighttop : static_cast<const Ramp *>(item)->GetSurfaceHeight(x, y);
   }

   PLOGE << "Failed to find part '" << name << "' to set other part height";
   return 0.f;
}

void PinTable::UpdateSurfaceReferences(const IEditable *surface, const string &oldName, const std::function<void(IEditable *)> &beforeChange)
{
   if (surface->GetItemType() != eItemSurface && surface->GetItemType() != eItemRamp)
      return;
   const string& newName = surface->GetIScriptable()->m_name;
   if (newName == oldName)
      return;
   const auto surfaceRef = [](IEditable *const pedit) -> string *
   {
      switch (pedit->GetItemType())
      {
      case eItemBumper: return &static_cast<Bumper *>(pedit)->m_d.m_szSurface;
      case eItemDecal: return &static_cast<Decal *>(pedit)->m_d.m_szSurface;
      case eItemFlipper: return &static_cast<Flipper *>(pedit)->m_d.m_szSurface;
      case eItemGate: return &static_cast<Gate *>(pedit)->m_d.m_szSurface;
      case eItemKicker: return &static_cast<Kicker *>(pedit)->m_d.m_szSurface;
      case eItemLight: return &static_cast<Light *>(pedit)->m_d.m_szSurface;
      case eItemPlunger: return &static_cast<Plunger *>(pedit)->m_d.m_szSurface;
      case eItemSpinner: return &static_cast<Spinner *>(pedit)->m_d.m_szSurface;
      case eItemTrigger: return &static_cast<Trigger *>(pedit)->m_d.m_szSurface;
      default: return nullptr;
      }
   };
   for (IEditable *const pedit : m_vedit)
   {
      if (string *const ref = surfaceRef(pedit); ref && StrCompareNoCase(*ref, oldName))
      {
         if (beforeChange)
            beforeChange(pedit);
         *ref = newName;
      }
   }
}

Material* PinTable::GetSurfaceMaterial(const string& name) const
{
   if (name.empty())
      return GetMaterial(m_playfieldMaterial);

   for (const auto item : m_vedit)
   {
      const ItemTypeEnum type = item->GetItemType();
      if ((type == eItemSurface || type == eItemRamp) && StrCompareNoCase(item->GetIScriptable()->m_name, name))
         return GetMaterial(type == eItemSurface ? static_cast<const Surface *>(item)->m_d.m_szTopMaterial : static_cast<const Ramp *>(item)->m_d.m_szMaterial);
   }

   PLOGE << "Failed to find part '" << name << "' to set other part material";
   return GetMaterial(m_playfieldMaterial);
}

Texture* PinTable::GetSurfaceImage(const string& name) const
{
   if (name.empty())
      return GetImage(m_image);

   for (const auto item : m_vedit)
   {
      const ItemTypeEnum type = item->GetItemType();
      if ((type == eItemSurface || type == eItemRamp) && StrCompareNoCase(item->GetIScriptable()->m_name, name))
         return GetImage(type == eItemSurface ? static_cast<const Surface *>(item)->m_d.m_szImage : static_cast<const Ramp *>(item)->m_d.m_szImage);
   }

   PLOGE << "Failed to find part '" << name << "' to set other part image";
   return GetImage(m_image);
}

/////////////////////////////////////////////////////////////////////////////////////////////////

STDMETHODIMP PinTable::get_GlassHeight(float *pVal)
{
   *pVal = m_glassTopHeight;
   return S_OK;
}

STDMETHODIMP PinTable::put_GlassHeight(float newVal)
{
   m_glassTopHeight = newVal;

   return S_OK;
}

float PinTable::GetTableWidth() const
{
   return m_right - m_left;
}

void PinTable::SetTableWidth(const float value)
{
   m_right = value;
}

STDMETHODIMP PinTable::get_Width(float *pVal)
{
   *pVal = GetTableWidth();
   return S_OK;
}

STDMETHODIMP PinTable::put_Width(float newVal)
{
   SetTableWidth(newVal);

   if (m_tableEditor) // Scripts may set this without the Win32 editor, where there is no view to rescale
      m_tableEditor->OnTableBoundsChanged();
   return S_OK;
}

float PinTable::GetHeight() const
{
   return m_bottom - m_top;
}

void PinTable::SetHeight(const float value)
{
   m_bottom = value;
}

float PinTable::GetPlayfieldSlope() const
{
   return lerp(m_angletiltMin, m_angletiltMax, m_globalDifficulty);
}

float PinTable::GetPlayfieldOverridenSlope() const
{
   return lerp(m_fOverrideMinSlope, m_fOverrideMaxSlope, m_globalDifficulty);
}

STDMETHODIMP PinTable::get_Height(float *pVal)
{
   *pVal = GetHeight();
   return S_OK;
}

STDMETHODIMP PinTable::put_Height(float newVal)
{
   SetHeight(newVal);

   if (m_tableEditor) // Scripts may set this without the Win32 editor, where there is no view to rescale
      m_tableEditor->OnTableBoundsChanged();
   return S_OK;
}

STDMETHODIMP PinTable::get_PlayfieldMaterial(BSTR *pVal)
{
   *pVal = MakeWideBSTR(m_playfieldMaterial);
   return S_OK;
}

STDMETHODIMP PinTable::put_PlayfieldMaterial(BSTR newVal)
{
   m_playfieldMaterial = MakeString(newVal);

   return S_OK;
}

STDMETHODIMP PinTable::get_LightAmbient(OLE_COLOR *pVal)
{
   *pVal = m_lightAmbient;
   return S_OK;
}

STDMETHODIMP PinTable::put_LightAmbient(OLE_COLOR newVal)
{
   m_lightAmbient = newVal;

   return S_OK;
}

STDMETHODIMP PinTable::get_Light0Emission(OLE_COLOR *pVal)
{
   *pVal = m_Light[0].emission;
   return S_OK;
}

STDMETHODIMP PinTable::put_Light0Emission(OLE_COLOR newVal)
{
   m_Light[0].emission = newVal;

   return S_OK;
}

STDMETHODIMP PinTable::get_LightHeight(float *pVal)
{
   *pVal = m_lightHeight;
   return S_OK;
}

STDMETHODIMP PinTable::put_LightHeight(float newVal)
{
   m_lightHeight = newVal;

   return S_OK;
}

STDMETHODIMP PinTable::get_LightRange(float *pVal)
{
   *pVal = m_lightRange;
   return S_OK;
}

STDMETHODIMP PinTable::put_LightRange(float newVal)
{
   m_lightRange = newVal;

   return S_OK;
}

STDMETHODIMP PinTable::get_LightEmissionScale(float *pVal)
{
   *pVal = m_lightEmissionScale;
   return S_OK;
}

STDMETHODIMP PinTable::put_LightEmissionScale(float newVal)
{
   m_lightEmissionScale = newVal;

   return S_OK;
}

int PinTable::GetGlobalEmissionScale() const
{
   return quantizeUnsignedPercent(m_globalEmissionScale);
}

void PinTable::SetGlobalEmissionScale(const int value)
{
   m_globalEmissionScale = dequantizeUnsignedPercent(value);
}

STDMETHODIMP PinTable::get_NightDay(int *pVal)
{
   *pVal = GetGlobalEmissionScale();
   return S_OK;
}

STDMETHODIMP PinTable::put_NightDay(int newVal)
{
   SetGlobalEmissionScale(newVal);

   return S_OK;
}

STDMETHODIMP PinTable::get_AOScale(float *pVal)
{
   *pVal = m_AOScale;
   return S_OK;
}

STDMETHODIMP PinTable::put_AOScale(float newVal)
{
   m_AOScale = newVal;

   return S_OK;
}

STDMETHODIMP PinTable::get_SSRScale(float *pVal)
{
   *pVal = m_SSRScale;
   return S_OK;
}

STDMETHODIMP PinTable::put_SSRScale(float newVal)
{
   m_SSRScale = newVal;

   return S_OK;
}

STDMETHODIMP PinTable::get_EnvironmentEmissionScale(float *pVal)
{
   *pVal = m_envEmissionScale;
   return S_OK;
}

STDMETHODIMP PinTable::put_EnvironmentEmissionScale(float newVal)
{
   m_envEmissionScale = newVal;

   return S_OK;
}

STDMETHODIMP PinTable::get_BallReflection(UserDefaultOnOff *pVal)
{
   // FIXME Deprecated
   *pVal = UserDefaultOnOff::On; //(UserDefaultOnOff) m_useReflectionForBalls;
   return S_OK;
}

STDMETHODIMP PinTable::put_BallReflection(UserDefaultOnOff newVal)
{
   // FIXME Deprecated
   //m_useReflectionForBalls = (int)newVal;
   return S_OK;
}

int PinTable::GetPlayfieldReflectionStrength() const
{
   return quantizeUnsignedPercent(m_playfieldReflectionStrength);
}

void PinTable::SetPlayfieldReflectionStrength(const int value)
{
   m_playfieldReflectionStrength = dequantizeUnsignedPercent(value);
}

STDMETHODIMP PinTable::get_PlayfieldReflectionStrength(int *pVal)
{
   *pVal = GetPlayfieldReflectionStrength();
   return S_OK;
}

STDMETHODIMP PinTable::put_PlayfieldReflectionStrength(int newVal)
{
   SetPlayfieldReflectionStrength(newVal);

   return S_OK;
}

STDMETHODIMP PinTable::get_BallTrail(UserDefaultOnOff *pVal)
{
   *pVal = (g_pplayer && g_pplayer->m_renderer && g_pplayer->m_renderer->m_trailForBalls) ? UserDefaultOnOff::On : UserDefaultOnOff::Off;
   return S_OK;
}

STDMETHODIMP PinTable::put_BallTrail(UserDefaultOnOff newVal)
{
   if (g_pplayer && g_pplayer->m_renderer)
      g_pplayer->m_renderer->m_trailForBalls = (newVal == UserDefaultOnOff::On) || ((newVal == UserDefaultOnOff::Default) && m_settings.GetPlayer_BallTrail());
   return S_OK;
}

STDMETHODIMP PinTable::get_TrailStrength(int *pVal)
{
   *pVal = static_cast<int>(100.f * ((g_pplayer && g_pplayer->m_renderer) ? g_pplayer->m_renderer->m_ballTrailStrength : m_settings.GetPlayer_BallTrailStrength()));
   return S_OK;
}

STDMETHODIMP PinTable::put_TrailStrength(int newVal)
{
   if (g_pplayer && g_pplayer->m_renderer)
      g_pplayer->m_renderer->m_ballTrailStrength = static_cast<float>(newVal) / 100.f;
   return S_OK;
}

STDMETHODIMP PinTable::get_BallPlayfieldReflectionScale(float *pVal)
{
   *pVal = m_ballPlayfieldReflectionStrength;
   return S_OK;
}

STDMETHODIMP PinTable::put_BallPlayfieldReflectionScale(float newVal)
{
   m_ballPlayfieldReflectionStrength = newVal;

   return S_OK;
}

STDMETHODIMP PinTable::get_DefaultBulbIntensityScale(float *pVal)
{
   *pVal = m_defaultBulbIntensityScaleOnBall;
   return S_OK;
}

STDMETHODIMP PinTable::put_DefaultBulbIntensityScale(float newVal)
{
   m_defaultBulbIntensityScaleOnBall = newVal;

   return S_OK;
}

STDMETHODIMP PinTable::get_BloomStrength(float *pVal)
{
   *pVal = m_bloom_strength;
   return S_OK;
}

STDMETHODIMP PinTable::put_BloomStrength(float newVal)
{
   m_bloom_strength = newVal;

   return S_OK;
}

int PinTable::GetTableSoundVolume() const
{
   return quantizeUnsignedPercent(m_TableSoundVolume);
}

void PinTable::SetTableSoundVolume(const int value)
{
   m_TableSoundVolume = dequantizeUnsignedPercent(value);
}

STDMETHODIMP PinTable::get_TableSoundVolume(int *pVal)
{
   *pVal = GetTableSoundVolume();
   return S_OK;
}

STDMETHODIMP PinTable::put_TableSoundVolume(int newVal)
{
   SetTableSoundVolume(newVal);

   return S_OK;
}

STDMETHODIMP PinTable::get_DetailLevel(int *pVal)
{
   *pVal = m_settings.GetPlayer_AlphaRampAccuracy();
   return S_OK;
}

STDMETHODIMP PinTable::put_DetailLevel(int newVal)
{
   m_settings.SetPlayer_AlphaRampAccuracy(newVal, true);
   return S_OK;
}

STDMETHODIMP PinTable::get_BallDecalMode(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_BallDecalMode);
   return S_OK;
}

STDMETHODIMP PinTable::put_BallDecalMode(VARIANT_BOOL newVal)
{
   m_BallDecalMode = VBTOb(newVal);

   return S_OK;
}

int PinTable::GetTableMusicVolume() const
{
   return quantizeUnsignedPercent(m_TableMusicVolume);
}

void PinTable::SetTableMusicVolume(const int value)
{
   m_TableMusicVolume = dequantizeUnsignedPercent(value);
}

STDMETHODIMP PinTable::get_TableMusicVolume(int *pVal)
{
   *pVal = GetTableMusicVolume();
   return S_OK;
}

STDMETHODIMP PinTable::put_TableMusicVolume(int newVal)
{
   SetTableMusicVolume(newVal);

   return S_OK;
}

STDMETHODIMP PinTable::get_BackdropColor(OLE_COLOR *pVal)
{
   *pVal = m_colorbackdrop;
   return S_OK;
}

STDMETHODIMP PinTable::put_BackdropColor(OLE_COLOR newVal)
{
   m_colorbackdrop = newVal;

   return S_OK;
}

STDMETHODIMP PinTable::get_BackdropImageApplyNightDay(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_ImageBackdropNightDay);
   return S_OK;
}

STDMETHODIMP PinTable::put_BackdropImageApplyNightDay(VARIANT_BOOL newVal)
{
   m_ImageBackdropNightDay = VBTOb(newVal);

   return S_OK;
}

bool PinTable::IsFSSEnabled() const
{
   return m_isFSSViewModeEnabled;
}

void PinTable::EnableFSS(const bool enable)
{
   m_isFSSViewModeEnabled = enable;
   UpdateCurrentBGSet();
}

void PinTable::UpdateCurrentBGSet()
{
   if (m_viewModeOverride != ViewSetupID::Count)
      m_viewMode = m_viewModeOverride;
   else
   {
      switch (m_settings.GetPlayer_BGSet())
      {
      case 0: m_viewMode = m_isFSSViewModeEnabled ? ViewSetupID::FullSingleScreen : ViewSetupID::Desktop; break; // Desktop mode (FSS if table supports it, usual dekstop otherwise)
      case 1: m_viewMode = ViewSetupID::Cabinet; break; // Cabinet mode
      case 2: m_viewMode = ViewSetupID::Desktop; break; // Desktop mode with FSS disabled (forced desktop)
      }
   }
   InvalidatePlayerViewLayout();
}

STDMETHODIMP PinTable::get_ShowFSS(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(IsFSSEnabled());
   return S_OK;
}

STDMETHODIMP PinTable::get_BackdropImage_DT(BSTR *pVal)
{
   *pVal = MakeWideBSTR(GetBackdropImage(ViewSetupID::Desktop));
   return S_OK;
}

STDMETHODIMP PinTable::put_BackdropImage_DT(BSTR newVal) //!! HDR??
{
   GetBackdropImage(ViewSetupID::Desktop) = MakeString(newVal);

   return S_OK;
}

STDMETHODIMP PinTable::get_BackdropImage_FS(BSTR *pVal)
{
   *pVal = MakeWideBSTR(GetBackdropImage(ViewSetupID::Cabinet));
   return S_OK;
}

STDMETHODIMP PinTable::put_BackdropImage_FS(BSTR newVal) //!! HDR??
{
   GetBackdropImage(ViewSetupID::Cabinet) = MakeString(newVal);

   return S_OK;
}

STDMETHODIMP PinTable::get_BackdropImage_FSS(BSTR *pVal)
{
   *pVal = MakeWideBSTR(GetBackdropImage(ViewSetupID::FullSingleScreen));
   return S_OK;
}

STDMETHODIMP PinTable::put_BackdropImage_FSS(BSTR newVal) //!! HDR??
{
   GetBackdropImage(ViewSetupID::FullSingleScreen) = MakeString(newVal);

   return S_OK;
}

STDMETHODIMP PinTable::get_ColorGradeImage(BSTR *pVal)
{
   *pVal = MakeWideBSTR(m_imageColorGrade);
   return S_OK;
}

STDMETHODIMP PinTable::put_ColorGradeImage(BSTR newVal)
{
   const string szImage = MakeString(newVal);
   const Texture * const tex = GetImage(szImage);
   if (tex && (tex->m_width != 256 || tex->m_height != 16))
   {
      ShowError("Wrong image size, needs to be 256x16 resolution");
      return E_FAIL;
   }

   m_imageColorGrade = szImage;

   return S_OK;
}

float PinTable::GetGravity() const
{
   return m_Gravity * (float)(1.0 / GRAVITYCONST);
}

void PinTable::SetGravity(const float value)
{
   m_Gravity = value * GRAVITYCONST;
}

STDMETHODIMP PinTable::get_Gravity(float *pVal)
{
   *pVal = GetGravity();

   return S_OK;
}

STDMETHODIMP PinTable::put_Gravity(float newVal)
{
   if (newVal < 0.f) newVal = 0.f;

   SetGravity(newVal);

   if (g_pplayer)
   {
      const float slope = (m_overridePhysics ? GetPlayfieldOverridenSlope() : GetPlayfieldSlope());
      const float strength = (m_overridePhysics ? m_fOverrideGravityConstant : m_Gravity);
      g_pplayer->m_physics->SetGravity(slope, strength);
   }

   return S_OK;
}

STDMETHODIMP PinTable::get_Friction(float *pVal)
{
   *pVal = m_friction;
   return S_OK;
}

void PinTable::SetFriction(const float value)
{
   m_friction = max(value, 0.f); // Friction can not be negative, but may exceed 1
}

STDMETHODIMP PinTable::put_Friction(float newVal)
{
   SetFriction(newVal);

   return S_OK;
}

STDMETHODIMP PinTable::get_Elasticity(float *pVal)
{
   *pVal = m_elasticity;
   return S_OK;
}

STDMETHODIMP PinTable::put_Elasticity(float newVal)
{
   m_elasticity = newVal;

   return S_OK;
}

STDMETHODIMP PinTable::get_ElasticityFalloff(float *pVal)
{
   *pVal = m_elasticityFalloff;
   return S_OK;
}

STDMETHODIMP PinTable::put_ElasticityFalloff(float newVal)
{
   m_elasticityFalloff = newVal;

   return S_OK;
}

STDMETHODIMP PinTable::get_Scatter(float *pVal)
{
   *pVal = m_scatter;
   return S_OK;
}

STDMETHODIMP PinTable::put_Scatter(float newVal)
{
   m_scatter = newVal;

   return S_OK;
}

STDMETHODIMP PinTable::get_DefaultScatter(float *pVal)
{
   *pVal = m_defaultScatter;
   return S_OK;
}

STDMETHODIMP PinTable::put_DefaultScatter(float newVal)
{
   m_defaultScatter = newVal;

   return S_OK;
}

STDMETHODIMP PinTable::get_NudgeTime(float *pVal)
{
   *pVal = m_nudgeTime;
   return S_OK;
}

STDMETHODIMP PinTable::put_NudgeTime(float newVal)
{
   m_nudgeTime = newVal;

   return S_OK;
}

STDMETHODIMP PinTable::get_PhysicsLoopTime(int *pVal)
{
   *pVal = m_PhysicsMaxLoops;
   return S_OK;
}

STDMETHODIMP PinTable::put_PhysicsLoopTime(int newVal)
{
   m_PhysicsMaxLoops = newVal;

   return S_OK;
}



STDMETHODIMP PinTable::get_SlopeMax(float *pVal)
{
   *pVal = m_angletiltMax;
   return S_OK;
}

STDMETHODIMP PinTable::put_SlopeMax(float newVal)
{
   m_angletiltMax = newVal;
   if (g_pplayer)
      g_pplayer->m_physics->SetGravity(GetPlayfieldSlope(), m_overridePhysics ? m_fOverrideGravityConstant : m_Gravity);

   return S_OK;
}

STDMETHODIMP PinTable::get_SlopeMin(float *pVal)
{
   *pVal = m_angletiltMin;
   return S_OK;
}

STDMETHODIMP PinTable::put_SlopeMin(float newVal)
{
   m_angletiltMin = newVal;
   if (g_pplayer)
      g_pplayer->m_physics->SetGravity(GetPlayfieldSlope(), m_overridePhysics ? m_fOverrideGravityConstant : m_Gravity);

   return S_OK;
}

STDMETHODIMP PinTable::get_BallImage(BSTR *pVal)
{
   *pVal = MakeWideBSTR(m_ballImage);
   return S_OK;
}

STDMETHODIMP PinTable::put_BallImage(BSTR newVal)
{
   m_ballImage = MakeString(newVal);

   return S_OK;
}

STDMETHODIMP PinTable::get_EnvironmentImage(BSTR *pVal)
{
   *pVal = MakeWideBSTR(m_envImage);
   return S_OK;
}

STDMETHODIMP PinTable::put_EnvironmentImage(BSTR newVal)
{
   const string szImage = MakeString(newVal);
   const Texture * const tex = GetImage(szImage);
   if (tex && (tex->m_width != tex->m_height*2))
   {
      ShowError("Wrong image size, needs to be 2x width in comparison to height");
      return E_FAIL;
   }

   m_envImage = szImage;

   return S_OK;
}

STDMETHODIMP PinTable::get_EnableSSR(UserDefaultOnOff *pVal)
{
   *pVal = m_enableSSR ? UserDefaultOnOff::On : UserDefaultOnOff::Off;
   return S_OK;
}

STDMETHODIMP PinTable::put_EnableSSR(UserDefaultOnOff newVal)
{
   if (newVal == UserDefaultOnOff::Default)
      return E_FAIL;
   m_enableSSR = (int)newVal;
   return S_OK;
}

STDMETHODIMP PinTable::get_EnableAO(UserDefaultOnOff *pVal)
{
   *pVal = m_enableAO ? UserDefaultOnOff::On : UserDefaultOnOff::Off;
   return S_OK;
}

STDMETHODIMP PinTable::put_EnableAO(UserDefaultOnOff newVal)
{
   if (newVal == UserDefaultOnOff::Default)
      return E_FAIL;
   m_enableAO = (int)newVal;
   return S_OK;
}

STDMETHODIMP PinTable::get_OverridePhysics(PhysicsSet *pVal)
{
   *pVal = (PhysicsSet)m_overridePhysics;
   return S_OK;
}

STDMETHODIMP PinTable::put_OverridePhysics(PhysicsSet newVal)
{
   m_overridePhysics = (int)newVal;

   return S_OK;
}

STDMETHODIMP PinTable::get_OverridePhysicsFlippers(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_overridePhysicsFlipper);
   return S_OK;
}

STDMETHODIMP PinTable::put_OverridePhysicsFlippers(VARIANT_BOOL newVal)
{
   m_overridePhysicsFlipper = VBTOb(newVal);

   return S_OK;
}

//

std::array<string,18> PinTable::VPPelementNames{"gravityConstant"s, "contactFriction"s, "elasticity"s, "elasticityFalloff"s, "playfieldScatter"s, "defaultElementScatter"s, "playfieldminslope"s, "playfieldmaxslope"s,
                               /*flippers:*/    "speed"s, "strength"s, "elasticity"s, "scatter"s, "eosTorque"s, "eosTorqueAngle"s, "returnStrength"s, "elasticityFalloff"s, "friction"s, "coilRampUp"s};

void PinTable::ImportVPP(const std::filesystem::path &filename)
{
   tinyxml2::XMLDocument xmlDoc;
   try
   {
      std::stringstream buffer;
      std::ifstream myFile(filename);
      buffer << myFile.rdbuf();
      myFile.close();
      const string& xml = buffer.str();

      if (xmlDoc.Parse(xml.c_str()))
      {
         ShowError("Error parsing VPP XML file");
         return;
      }
      const auto root = xmlDoc.FirstChildElement("physics");
      const auto physTab = root->FirstChildElement("table");
      const auto physFlip = root->FirstChildElement("flipper");

      float FlipperPhysicsMass, FlipperPhysicsStrength, FlipperPhysicsElasticity, FlipperPhysicsScatter, FlipperPhysicsTorqueDamping, FlipperPhysicsTorqueDampingAngle, FlipperPhysicsReturnStrength, FlipperPhysicsElasticityFalloff, FlipperPhysicsFriction, FlipperPhysicsCoilRampUp;
      for(size_t i = 0; i < std::size(VPPelementNames); ++i)
      {
         const tinyxml2::XMLElement* el = ((i <= 7) ? physTab : physFlip)->FirstChildElement(VPPelementNames[i].c_str());
         if(el != nullptr)
         {
            const char * const t = el->GetText();
            if (t)
            {
               const float val = sz2f(t);
               switch(i)
               {
               case 0:  put_Gravity(val); break;
               case 1:  put_Friction(val); break;
               case 2:  put_Elasticity(val); break;
               case 3:  put_ElasticityFalloff(val); break;
               case 4:  put_Scatter(val); break;
               case 5:  put_DefaultScatter(val); break;
               case 6:  put_SlopeMin(val); break;
               case 7:  put_SlopeMax(val); break;
               case 8:  FlipperPhysicsMass = val; break;
               case 9:  FlipperPhysicsStrength = val; break;
               case 10: FlipperPhysicsElasticity = val; break;
               case 11: FlipperPhysicsScatter = val; break;
               case 12: FlipperPhysicsTorqueDamping = val; break;
               case 13: FlipperPhysicsTorqueDampingAngle = val; break;
               case 14: FlipperPhysicsReturnStrength = val; break;
               case 15: FlipperPhysicsElasticityFalloff = val; break;
               case 16: FlipperPhysicsFriction = val; break;
               case 17: FlipperPhysicsCoilRampUp = val; break;
               }
            }
         }
         else
         {
            if(i <= 5) //until "defaultElementScatter"
               ShowError(VPPelementNames[i] + " is missing");
            else if(i == 6) //"playfieldminslope"
               put_SlopeMin(DEFAULT_TABLE_MIN_SLOPE); //was added lateron, so don't error
            else if(i == 7) //"playfieldmaxslope"
               put_SlopeMax(DEFAULT_TABLE_MAX_SLOPE); //was added lateron, so don't error
            else //flipper fields
               ShowError("flipper " + VPPelementNames[i] + " is missing");

            //flipper fields need defaults
            switch(i)
            {
            case 8:  FlipperPhysicsMass = 0.0f; break;
            case 9:  FlipperPhysicsStrength = 0.0f; break;
            case 10: FlipperPhysicsElasticity = 0.0f; break;
            case 11: FlipperPhysicsScatter = 0.0f; break;
            case 12: FlipperPhysicsTorqueDamping = 0.0f; break;
            case 13: FlipperPhysicsTorqueDampingAngle = 0.0f; break;
            case 14: FlipperPhysicsReturnStrength = 0.0f; break;
            case 15: FlipperPhysicsElasticityFalloff = 0.0f; break;
            case 16: FlipperPhysicsFriction = 0.0f; break;
            case 17: FlipperPhysicsCoilRampUp = 0.0f; break;
            default: break;
            }
         }
      }

      //assign flipper fields to all flipper elements
      for (size_t i = 0; i < m_vedit.size(); i++)
      if (m_vedit[i]->GetItemType() == eItemFlipper)
      {
         Flipper * const flipper = (Flipper *)m_vedit[i];
         flipper->put_Mass(FlipperPhysicsMass); // was speed previously
         flipper->put_Strength(FlipperPhysicsStrength);
         flipper->put_Elasticity(FlipperPhysicsElasticity);
         flipper->put_Return(FlipperPhysicsReturnStrength);
         flipper->put_ElasticityFalloff(FlipperPhysicsElasticityFalloff);
         flipper->put_Friction(FlipperPhysicsFriction);
         flipper->put_RampUp(FlipperPhysicsCoilRampUp);
         flipper->put_Scatter(FlipperPhysicsScatter);
         flipper->put_EOSTorque(FlipperPhysicsTorqueDamping);
         flipper->put_EOSTorqueAngle(FlipperPhysicsTorqueDampingAngle);
      }
   }
   catch (...)
   {
      ShowError("Error parsing physics settings file");
   }
   xmlDoc.Clear();
}

#define EXPORT_VPP_ELEMENT(getter, idx, tab) \
   { \
   float value; \
   getter(&value); \
   const auto node = xmlDoc.NewElement(VPPelementNames[idx].c_str()); \
   node->SetText(f2sz(value, false).c_str()); \
   tab->InsertEndChild(node); \
}

void PinTable::ExportVPP(const std::filesystem::path &filename, Flipper *const flipper)
{
   tinyxml2::XMLDocument xmlDoc;

   auto root = xmlDoc.NewElement("physics");
   auto physFlip = xmlDoc.NewElement("flipper");
   auto physTab = xmlDoc.NewElement("table");

   EXPORT_VPP_ELEMENT(get_Gravity, 0, physTab);
   EXPORT_VPP_ELEMENT(get_Friction, 1, physTab);
   EXPORT_VPP_ELEMENT(get_Elasticity, 2, physTab);
   EXPORT_VPP_ELEMENT(get_ElasticityFalloff, 3, physTab);
   EXPORT_VPP_ELEMENT(get_Scatter, 4, physTab);
   EXPORT_VPP_ELEMENT(get_DefaultScatter, 5, physTab);
   EXPORT_VPP_ELEMENT(get_SlopeMin, 6, physTab);
   EXPORT_VPP_ELEMENT(get_SlopeMax, 7, physTab);

   // flippers
   EXPORT_VPP_ELEMENT(flipper->get_Mass, 8, physFlip); // was speed
   EXPORT_VPP_ELEMENT(flipper->get_Strength, 9, physFlip);
   EXPORT_VPP_ELEMENT(flipper->get_Elasticity, 10, physFlip);
   EXPORT_VPP_ELEMENT(flipper->get_Scatter, 11, physFlip);
   EXPORT_VPP_ELEMENT(flipper->get_EOSTorque, 12, physFlip);
   EXPORT_VPP_ELEMENT(flipper->get_EOSTorqueAngle, 13, physFlip);
   EXPORT_VPP_ELEMENT(flipper->get_Return, 14, physFlip);
   EXPORT_VPP_ELEMENT(flipper->get_ElasticityFalloff, 15, physFlip);
   EXPORT_VPP_ELEMENT(flipper->get_Friction, 16, physFlip);
   EXPORT_VPP_ELEMENT(flipper->get_RampUp, 17, physFlip);

   const auto settingName = xmlDoc.NewElement("name");
   settingName->SetText(m_title.c_str());
   root->InsertEndChild(settingName);
   root->InsertEndChild(physTab);
   root->InsertEndChild(physFlip);
   xmlDoc.InsertEndChild(xmlDoc.NewDeclaration());
   xmlDoc.InsertEndChild(root);

   tinyxml2::XMLPrinter prn;
   xmlDoc.Print(&prn);

   std::ofstream myfile(filename);
   myfile << prn.CStr();
   myfile.close();
}

//

STDMETHODIMP PinTable::get_EnableDecals(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_renderDecals);
   return S_OK;
}

STDMETHODIMP PinTable::put_EnableDecals(VARIANT_BOOL newVal)
{
   m_renderDecals = VBTOb(newVal);

   return S_OK;
}

STDMETHODIMP PinTable::get_ShowDT(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_viewMode == ViewSetupID::Desktop || m_viewMode == ViewSetupID::FullSingleScreen); // DT & FSS
   return S_OK;
}

STDMETHODIMP PinTable::get_EnableEMReels(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(m_renderEMReels);
   return S_OK;
}

STDMETHODIMP PinTable::put_EnableEMReels(VARIANT_BOOL newVal)
{
   m_renderEMReels = VBTOb(newVal);

   return S_OK;
}

float PinTable::GetGlobalDifficulty() const
{
   return m_globalDifficulty * 100.f;
}

void PinTable::SetGlobalDifficulty(const float value)
{
   m_difficulty = value;
   UpdateGlobalDifficulty();
}

void PinTable::UpdateGlobalDifficulty()
{
   // A locked table plays at its own difficulty: the user override (table settings, in-game menu) would change the slope, the flipper
   // sizes and the scatter of a tournament game without changing its file
   if (IsLocked())
   {
      m_globalDifficulty = m_difficulty;
      return;
   }
   // The default is a global, only registered again if changed (the frontend loads and copies tables on its loader thread)
   if (Settings::GetTableOverride_Difficulty_Default() != m_difficulty)
      Settings::SetTableOverride_Difficulty_Default(m_difficulty);
   m_globalDifficulty = m_settings.GetTableOverride_Difficulty();
}

bool PinTable::TournamentModePossible() const
{
   // A played copy is never dirty: the startup table tells whether the file matches (its checksum is in the tournament file)
   const PinTable *const startup = m_liveBaseTable ? m_liveBaseTable : this;
   if (!IsLocked() || startup->GetDirtyState() != SaveDirtyState::Clean || !m_external_script_name.empty() || !m_loadedFileChecksum.has_value())
      return false;
   // The user physics sets (application settings) would replace the physics of the table without changing its file
   if (m_overridePhysics != 0)
      return false;
   for (const IEditable *const part : m_vedit)
      if (part->GetItemType() == eItemFlipper && static_cast<const Flipper *>(part)->m_d.m_OverridePhysics != 0)
         return false;
   return true;
}

STDMETHODIMP PinTable::get_GlobalDifficulty(float *pVal)
{
   *pVal = GetGlobalDifficulty();
   return S_OK;
}

STDMETHODIMP PinTable::put_GlobalDifficulty(float newVal)
{
   if (!g_pplayer) // VP Editor
      SetGlobalDifficulty(newVal);

   return S_OK;
}

// FIXME deprecated
STDMETHODIMP PinTable::get_Accelerometer(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(false); // Used to be setting Player/PBWEnabled
   return S_OK;
}

// FIXME deprecated
STDMETHODIMP PinTable::put_Accelerometer(VARIANT_BOOL newVal)
{
   return S_OK;
}

// FIXME deprecated
STDMETHODIMP PinTable::get_AccelNormalMount(VARIANT_BOOL *pVal)
{
   *pVal = FTOVB(true); // Used to be setting Player/PBWNormalMount
   return S_OK;
}

// FIXME deprecated
STDMETHODIMP PinTable::put_AccelNormalMount(VARIANT_BOOL newVal)
{
   return S_OK;
}

// FIXME deprecated
STDMETHODIMP PinTable::get_AccelerometerAngle(float *pVal)
{
   *pVal = 0.f; // Used to be setting Player/PBWRotationValue
   return S_OK;
}

// FIXME deprecated
STDMETHODIMP PinTable::put_AccelerometerAngle(float newVal)
{
   return S_OK;
}

// FIXME deprecated
STDMETHODIMP PinTable::get_DeadZone(int *pVal)
{
   *pVal = 0; // Used to be setting Player/DeadZone
   return S_OK;
}

STDMETHODIMP PinTable::put_DeadZone(int newVal)
{
   return S_OK;
}

STDMETHODIMP PinTable::get_BallFrontDecal(BSTR *pVal)
{
   *pVal = MakeWideBSTR(m_ballImageDecal);
   return S_OK;
}

STDMETHODIMP PinTable::put_BallFrontDecal(BSTR newVal)
{
   const string szImage = MakeString(newVal);
   const Texture * const tex = GetImage(szImage);
   if (tex && tex->IsHDR())
   {
      ShowError("Cannot use a HDR image (.exr/.hdr) here");
      return E_FAIL;
   }

   m_ballImageDecal = szImage;

   return S_OK;
}

STDMETHODIMP PinTable::FireKnocker(int Count)
{
   if (g_pplayer)
      ushock_output_knock(Count);

   return S_OK;
}

STDMETHODIMP PinTable::QuitPlayer(int CloseType)
{
   if (g_pplayer)
      g_pplayer->SetCloseState((Player::CloseState)CloseType);
   return S_OK;
}

STDMETHODIMP PinTable::get_Version(int *pVal)
{
   *pVal = VP_VERSION_MAJOR * 1000 + VP_VERSION_MINOR * 100 + VP_VERSION_REV;
   return S_OK;
}

STDMETHODIMP PinTable::get_VPBuildVersion(double *pVal)
{
   *pVal = VP_VERSION_MAJOR * 1000 + VP_VERSION_MINOR * 100 + VP_VERSION_REV + GIT_REVISION / 10000.0;
   return S_OK;
}

STDMETHODIMP PinTable::get_VersionMajor(int *pVal)
{
   *pVal = VP_VERSION_MAJOR;
   return S_OK;
}

STDMETHODIMP PinTable::get_VersionMinor(int *pVal)
{
   *pVal = VP_VERSION_MINOR;
   return S_OK;
}

STDMETHODIMP PinTable::get_VersionRevision(int *pVal)
{
   *pVal = VP_VERSION_REV;
   return S_OK;
}

namespace
{
// A recognized 2-entry toggle (on/off, hide/show, true/false, in either order) is
// stored as a logical bool: true is on, false is off, independent of the array order.
// Storage, the registered default and the UI checkbox use that logical value directly;
// these helpers are the single place that maps it to and from the value the script
// declared and branches on (one of minValue/maxValue).
//
// 'reversed' (array on-entry first, e.g. Array("On","Off"); registered displayScale < 0)
// means the on state is minValue; otherwise ("Off","On") the on state is maxValue.

float ToggleLogicalToScript(bool reversed, float minValue, float maxValue, bool on)
{
   return on ? (reversed ? minValue : maxValue) : (reversed ? maxValue : minValue);
}

// Any value other than the on endpoint is treated as off.
bool ToggleScriptToLogical(bool reversed, float minValue, float maxValue, float val)
{
   return val == (reversed ? minValue : maxValue);
}
}

std::optional<VPX::Properties::PropertyRegistry::PropId> PinTable::RegisterOption(
   BSTR optionName, float minValue, float maxValue, float step, float defaultValue, int unit, /*[optional][in]*/ VARIANT values)
{
   const string name = MakeString(optionName);

   // Scripts may pass the values array through a reference (e.g. an array stored
   // in a variable or in an array element), so dereference it before use
   CComVariant valuesVar;
   VariantCopyInd(&valuesVar, &values);

   if (V_VT(&valuesVar) != VT_ERROR && V_VT(&valuesVar) != VT_EMPTY && V_VT(&valuesVar) != (VT_ARRAY | VT_VARIANT))
   {
      PLOGE << "Table.Option(\"" << name << "\"): the values argument must be omitted or an Array";
      return std::nullopt;
   }
   if (minValue >= maxValue || step <= 0.f || defaultValue < minValue || defaultValue > maxValue)
   {
      PLOGE << "Table.Option(\"" << name << "\"): invalid arguments (minValue=" << minValue << ", maxValue=" << maxValue << ", step=" << step << ", defaultValue=" << defaultValue
            << "); require minValue < maxValue, step > 0, and minValue <= defaultValue <= maxValue";
      return std::nullopt;
   }

   // Prevent invalid characters in the option id
   string optId = trim_string(name);
   std::replace_if(optId.begin(), optId.end(), [](char c) { return !IsASCIIAlnum(c); }, '_');

   for (const auto& option : m_tableOptions)
   {
      const VPX::Properties::PropertyDef *prop = Settings::GetRegistry().GetProperty(option.id);
      if (prop->m_propId == optId)
      {
         // Update or validate item (re)definition ?
         return option.id;
      }
   }

   vector<string> literals;
   if (V_VT(&valuesVar) == (VT_ARRAY | VT_VARIANT))
   {
      if (step != 1.f || (minValue - (float)(int)minValue) != 0.f || (maxValue - (float)(int)maxValue) != 0.f)
      {
         PLOGE << "Table.Option(\"" << name << "\"): with a values Array, step must be 1 and minValue/maxValue must be integers (minValue=" << minValue << ", maxValue=" << maxValue << ", step=" << step << ")";
         return std::nullopt;
      }
      const int nValues = 1 + (int)maxValue - (int)minValue;
      SAFEARRAY *psa = V_ARRAY(&valuesVar);
      LONG lbound, ubound;
      if (SafeArrayGetLBound(psa, 1, &lbound) != S_OK || SafeArrayGetUBound(psa, 1, &ubound) != S_OK || ubound != lbound + nValues - 1)
      {
         PLOGE << "Table.Option(\"" << name << "\"): the values Array must have exactly " << nValues << " entries to cover the minValue..maxValue range";
         return std::nullopt;
      }
      VARIANT *p;
      SafeArrayAccessData(psa, (void **)&p);
      literals.reserve(nValues);
      for (int i = 0; i < nValues; i++)
      {
         CComVariant literal; // Entries may be any type (e.g. numbers), not only strings
         literals.push_back(SUCCEEDED(VariantChangeType(&literal, &p[i], 0, VT_BSTR)) ? MakeString(V_BSTR(&literal)) : string());
      }
      SafeArrayUnaccessData(psa);
   }

   // unit: 0 = none, 1 = percent (stored value displayed x 100), 2 = degrees (unscaled value, degree sign suffix)
   const float displayScale = (unit == 1) ? 100.f : 1.f;
   const string unitSuffix = (unit == 1) ? " %%"s : (unit == 2) ? "\xC2\xB0"s : ""s; // \xC2\xB0 is UTF-8 for U+00B0 degree sign
   if (!literals.empty())
   {
      // Detect & implement On/Off, True/False, Hide/Show as a toggle
      if (literals.size() == 2)
      {
         string first = lowerCase(trim_string(literals[0]));
         string second = lowerCase(trim_string(literals[1]));
         if ((first == "off" && second == "on") || (first == "hide" && second == "show") || (first == "false" && second == "true"))
         {
            const bool boolDefault = ToggleScriptToLogical(false, minValue, maxValue, defaultValue);
            const auto propId = Settings::GetRegistry().Register(std::make_unique<VPX::Properties::BoolPropertyDef>("TableOption"s, optId, name, ""s, true, boolDefault));
            m_tableOptions.emplace_back(propId, 1.f, ""s, m_settings.GetBool(propId) ? 1.f : 0.f);
            return propId;
         }
         else if ((first == "on" && second == "off") || (first == "show" && second == "hide") || (first == "true" && second == "false"))
         {
            const bool boolDefault = ToggleScriptToLogical(true, minValue, maxValue, defaultValue);
            const auto propId = Settings::GetRegistry().Register(std::make_unique<VPX::Properties::BoolPropertyDef>("TableOption"s, optId, name, ""s, true, boolDefault));
            m_tableOptions.emplace_back(propId, -1.f, ""s, m_settings.GetBool(propId) ? 1.f : 0.f);
            return propId;
         }
      }
      auto prop = std::make_unique<VPX::Properties::EnumPropertyDef>("TableOption"s, optId, name, ""s, true, static_cast<int>(minValue), static_cast<int>(defaultValue), literals);
      const auto propId = Settings::GetRegistry().Register(std::move(prop));
      m_tableOptions.emplace_back(propId, 1.f, ""s, static_cast<float>(m_settings.GetInt(propId)));
      return propId;
   }
   else if (round(step) == 1.f && round(minValue) == minValue)
   {
      auto prop
         = std::make_unique<VPX::Properties::IntPropertyDef>("TableOption"s, optId, name, ""s, true, static_cast<int>(minValue), static_cast<int>(maxValue), static_cast<int>(defaultValue));
      const auto propId = Settings::GetRegistry().Register(std::move(prop));
      m_tableOptions.emplace_back(propId, displayScale, (unit == 1 ? "%3d" : "%d") + unitSuffix, static_cast<float>(m_settings.GetInt(propId)));
      return propId;
   }
   else
   {
      auto prop = std::make_unique<VPX::Properties::FloatPropertyDef>("TableOption"s, optId, name, ""s, true, minValue, maxValue, step, defaultValue);
      const auto propId = Settings::GetRegistry().Register(std::move(prop));
      m_tableOptions.emplace_back(propId, displayScale, "%4.1f" + unitSuffix, m_settings.GetFloat(propId));
      return propId;
   }

   PLOGE << "Table.Option(\"" << name << "\"): internal error, could not register option";
   return std::nullopt;
}

const vector<PinTable::TableOption>& PinTable::GetOptions() const
{
   return m_tableOptions;
}

void PinTable::SetOptionLiveValue(VPX::Properties::PropertyRegistry::PropId prop, float value)
{
   for (auto &option : m_tableOptions)
   {
      if ((option.id.type == prop.type) && (option.id.index == prop.index))
      {
         option.value = value;
         FireOptionEvent(OptionEventType::Changed);
         return;
      }
   }
}

STDMETHODIMP PinTable::get_Option(BSTR optionName, float minValue, float maxValue, float step, float defaultValue, int unit, /*[optional][in]*/ VARIANT values, /*[out, retval]*/ float* param)
{
   auto prop = RegisterOption(optionName, minValue, maxValue, step, defaultValue, unit, values);
   if (!prop.has_value())
      return E_FAIL;
   for (const auto& option : m_tableOptions)
   {
      if ((option.id.type == prop.value().type) && (option.id.index == prop.value().index))
      {
         if (Settings::GetRegistry().GetProperty(option.id)->m_type == VPX::Properties::PropertyDef::Type::Bool)
         {
            const bool reversed = option.displayScale < 0.f;
            *param = ToggleLogicalToScript(reversed, minValue, maxValue, option.value != 0.f);
         }
         else
            *param = option.value;
         return S_OK;
      }
   }
   PLOGE << "Table.Option(\"" << MakeString(optionName) << "\"): internal error, registered option not found";
   return E_FAIL;
}

STDMETHODIMP PinTable::put_Option(BSTR optionName, float minValue, float maxValue, float step, float defaultValue, int unit, /*[optional][in]*/ VARIANT values, /*[in]*/ float val)
{
   auto prop = RegisterOption(optionName, minValue, maxValue, step, defaultValue, unit, values);
   if (!prop.has_value())
      return E_FAIL;
   if (Settings::GetRegistry().GetProperty(prop.value())->m_type == VPX::Properties::PropertyDef::Type::Bool)
   {
      bool reversed = false;
      for (const auto& option : m_tableOptions)
         if ((option.id.type == prop.value().type) && (option.id.index == prop.value().index))
         {
            reversed = option.displayScale < 0.f;
            break;
         }
      m_settings.Set(prop.value(), ToggleScriptToLogical(reversed, minValue, maxValue, val), true);
   }
   else
      m_settings.Set(prop.value(), val, true);
   return S_OK;
}

void PinTable::InvokeBallBallCollisionCallback(const HitBall *b1, const HitBall *b2, float hitVelocity)
{
   if (g_pplayer && g_pplayer->m_scriptInterpreter)
   {
      CComPtr<IDispatch> disp;
      g_pplayer->m_scriptInterpreter->GetScriptDispatch(&disp);

      static wchar_t FnName[] = L"OnBallBallCollision";
      LPOLESTR fnNames = FnName;

      DISPID dispid;
      const HRESULT hr = disp->GetIDsOfNames(IID_NULL, &fnNames, 1, 0, &dispid);

      if (SUCCEEDED(hr))  // did we find the collision callback function?
      {
         // note: arguments are passed in reverse order
         CComVariant rgvar[3] = {
            CComVariant(hitVelocity),
            CComVariant(static_cast<IDispatch*>(b2->m_pBall)),
            CComVariant(static_cast<IDispatch*>(b1->m_pBall))
         };
         DISPPARAMS dispparams = { rgvar, nullptr, 3, 0 };

         disp->Invoke(dispid, IID_NULL, 0, DISPATCH_METHOD, &dispparams, nullptr, nullptr, nullptr);
      }
   }
}

void PinTable::ShowWhereImagesUsed(vector<WhereUsedInfo> &vWhereUsed)
{
   for (size_t i = 0; i < m_vimage.size(); i++)
      ShowWhereImageUsed(vWhereUsed, m_vimage[i]);
}

void PinTable::ShowWhereImageUsed(vector<WhereUsedInfo> &vWhereUsed, Texture *const ppi)
{
   const string &searchObjectName = ppi->m_name; //searchObjectName will be an image or material that we want to find table objects that are using it.

   for (const auto pEdit : m_vedit)
   {
      if (pEdit == nullptr)
         continue;

      WhereUsedInfo whereUsed;

      auto insertUser = [&](const string &field, const string &propertyName)
      {
         if (StrCompareNoCase(field, searchObjectName))
         {
            whereUsed.searchObjectName = searchObjectName;
            whereUsed.whereUsedObjectname = pEdit->GetName();
            whereUsed.whereUsedPropertyName = propertyName;
            vWhereUsed.push_back(whereUsed);
         }
      };

      switch (pEdit->GetItemType())
      {
      case eItemDispReel:
      {
         const DispReel *const pReel = (const DispReel *)pEdit;
         insertUser(pReel->m_d.m_szImage, "Image"s);
         break;
      }
      case eItemPrimitive:
      {
         const Primitive *const pPrim = (const Primitive *)pEdit;
         insertUser(pPrim->m_d.m_szImage, "Image"s);
         insertUser(pPrim->m_d.m_szNormalMap, "Normal Map"s);
         break;
      }
      case eItemRamp:
      {
         const Ramp *const pRamp = (const Ramp *)pEdit;
         insertUser(pRamp->m_d.m_szImage, "Image"s);
         break;
      }
      case eItemSurface:
      {
         const Surface *const pSurf = (const Surface *)pEdit;
         insertUser(pSurf->m_d.m_szImage, "Top Image"s);
         insertUser(pSurf->m_d.m_szSideImage, "Side Image"s);
         break;
      }
      case eItemDecal:
      {
         const Decal *const pDecal = (const Decal *)pEdit;
         insertUser(pDecal->m_d.m_szImage, "Image"s);
         break;
      }
      case eItemFlasher:
      {
         const Flasher *const pFlash = (const Flasher *)pEdit;
         insertUser(pFlash->m_d.m_szImageA, "Image A"s);
         insertUser(pFlash->m_d.m_szImageB, "Image B"s);
         break;
      }
      case eItemFlipper:
      {
         const Flipper *const pFlip = (const Flipper *)pEdit;
         insertUser(pFlip->m_d.m_szImage, "Image"s);
         break;
      }
      case eItemHitTarget:
      {
         const HitTarget *const pHit = (const HitTarget *)pEdit;
         insertUser(pHit->m_d.m_szImage, "Image"s);
         break;
      }
      case eItemLight:
      {
         const Light *const pLight = (const Light *)pEdit;
         insertUser(pLight->m_d.m_szImage, "Image"s);
         break;
      }
      case eItemPlunger:
      {
         const Plunger *const pPlung = (const Plunger *)pEdit;
         insertUser(pPlung->m_d.m_szImage, "Image"s);
         break;
      }
      case eItemRubber:
      {
         const Rubber *const pRub = (const Rubber *)pEdit;
         insertUser(pRub->m_d.m_szImage, "Image"s);
         break;
      }
      case eItemSpinner:
      {
         const Spinner *const pSpin = (const Spinner *)pEdit;
         insertUser(pSpin->m_d.m_szImage, "Image"s);
         break;
      }
      default:
      {
         break;
      }
      }
   }

   // The table itself also references images
   {
      WhereUsedInfo whereUsed;
      const string& tableName = m_name;

      auto insertUser = [&](const string &propertyName)
      {
         whereUsed.searchObjectName = searchObjectName;
         whereUsed.whereUsedObjectname = tableName;
         whereUsed.whereUsedPropertyName = propertyName;
         vWhereUsed.push_back(whereUsed);
      };

      if (StrCompareNoCase(m_image, searchObjectName))
         insertUser("Playfield Image"s);
      if (StrCompareNoCase(m_ballImage, searchObjectName))
         insertUser("Ball Image"s);
      if (StrCompareNoCase(m_ballImageDecal, searchObjectName))
         insertUser("Ball Decal"s);
      if (StrCompareNoCase(m_envImage, searchObjectName))
         insertUser("Environment Image"s);
   }
}

void PinTable::CollectPlayImages(ankerl::unordered_dense::set<const Texture *> &shown) const
{
   const auto add = [this, &shown](const string &name)
   {
      if (const Texture *const image = GetImage(name); image != nullptr)
         shown.insert(image);
   };
   // Not the environment image: the renderer decodes it itself (for its sampler and the radiance precomputation)
   for (const string *name : { &m_image, &m_ballImage, &m_ballImageDecal, &m_imageColorGrade })
      add(*name);
   for (const string &name : m_BG_image)
      add(name);
   for (const IEditable *const part : m_vedit)
   {
      if (part == nullptr || (part->GetPartGroup() != nullptr && part->GetPartGroup()->GetPlayerModeVisibilityMask() == 0)
         || VPX::EditorUI::ReferenceImageOp::IsReferenceImage(part)) // At table load, m_d holds the authored visibility
         continue;
      switch (part->GetItemType())
      {
      case eItemBall: add(static_cast<const Ball *>(part)->m_d.m_szImage); add(static_cast<const Ball *>(part)->m_d.m_imageDecal); break;
      case eItemDecal: add(static_cast<const Decal *>(part)->m_d.m_szImage); break;
      case eItemDispReel: add(static_cast<const DispReel *>(part)->m_d.m_szImage); break;
      case eItemFlasher: add(static_cast<const Flasher *>(part)->m_d.m_szImageA); add(static_cast<const Flasher *>(part)->m_d.m_szImageB); break;
      case eItemFlipper: add(static_cast<const Flipper *>(part)->m_d.m_szImage); break;
      case eItemHitTarget: add(static_cast<const HitTarget *>(part)->m_d.m_szImage); break;
      case eItemLight: add(static_cast<const Light *>(part)->m_d.m_szImage); break;
      case eItemPlunger: add(static_cast<const Plunger *>(part)->m_d.m_szImage); break;
      case eItemPrimitive: add(static_cast<const Primitive *>(part)->m_d.m_szImage); add(static_cast<const Primitive *>(part)->m_d.m_szNormalMap); break;
      case eItemRamp: add(static_cast<const Ramp *>(part)->m_d.m_szImage); break;
      case eItemRubber: add(static_cast<const Rubber *>(part)->m_d.m_szImage); break;
      case eItemSpinner: add(static_cast<const Spinner *>(part)->m_d.m_szImage); break;
      case eItemSurface: add(static_cast<const Surface *>(part)->m_d.m_szImage); add(static_cast<const Surface *>(part)->m_d.m_szSideImage); break;
      default: break;
      }
   }
}

void PinTable::ShowWhereMaterialsUsed(vector<WhereUsedInfo> &vWhereUsed)
{
   for (size_t i = 0; i < m_materials.size(); i++)
      ShowWhereMaterialUsed(vWhereUsed, m_materials[i]);
}

void PinTable::ShowWhereMaterialUsed(vector<WhereUsedInfo> &vWhereUsed, Material *const ppi)
{
   const string &searchObjectName = ppi->m_name; //searchObjectName will be an image or material that we want to find table objects that are using it.

   for (const auto pEdit : m_vedit)
   {
      if (pEdit == nullptr)
         continue;

      WhereUsedInfo whereUsed;

      auto insertUser = [&](const string& field, const string &propertyName)
      {
         if (StrCompareNoCase(field, searchObjectName))
         {
            whereUsed.searchObjectName = searchObjectName;
            whereUsed.whereUsedObjectname = pEdit->GetName();
            whereUsed.whereUsedPropertyName = propertyName;
            vWhereUsed.push_back(whereUsed);
         }
      };

      switch (pEdit->GetItemType())
      {
      case eItemBumper:
      {
         const Bumper *const pBumper = (const Bumper *)pEdit;
         insertUser(pBumper->m_d.m_szCapMaterial, "Cap Material"s);
         insertUser(pBumper->m_d.m_szBaseMaterial, "Base Material"s);
         insertUser(pBumper->m_d.m_szSkirtMaterial, "Skirt Material"s);
         insertUser(pBumper->m_d.m_szRingMaterial, "Ring Material"s);
         break;
      }
      case eItemPrimitive:
      {
         const Primitive *const pPrim = (const Primitive *)pEdit;
         insertUser(pPrim->m_d.m_szMaterial, "Material"s);
         insertUser(pPrim->m_d.m_szPhysicsMaterial, "Physics Material"s);
         break;
      }
      case eItemRamp:
      {
         const Ramp *const pRamp = (const Ramp *)pEdit;
         insertUser(pRamp->m_d.m_szMaterial, "Material"s);
         insertUser(pRamp->m_d.m_szPhysicsMaterial, "Physics Material"s);
         break;
      }
      case eItemSurface: //'Wall' table objects are surfaces
      {
         const Surface *const pSurf = (const Surface *)pEdit;
         insertUser(pSurf->m_d.m_szTopMaterial, "Top Material"s);
         insertUser(pSurf->m_d.m_szSideMaterial, "Side Material"s);
         insertUser(pSurf->m_d.m_szSlingShotMaterial, "Slingshot Material"s);
         insertUser(pSurf->m_d.m_szPhysicsMaterial, "Physics Material"s);
         break;
      }
      case eItemDecal:
      {
         const Decal *const pDecal = (const Decal *)pEdit;
         insertUser(pDecal->m_d.m_szMaterial, "Material"s);
         break;
      }
      case eItemFlipper:
      {
         const Flipper *const pFlip = (const Flipper *)pEdit;
         insertUser(pFlip->m_d.m_szMaterial, "Bat Material"s);
         insertUser(pFlip->m_d.m_szRubberMaterial, "Rubber Material"s);
         break;
      }
      case eItemHitTarget:
      {
         const HitTarget *const pHit = (const HitTarget *)pEdit;
         insertUser(pHit->m_d.m_szMaterial, "Material"s);
         insertUser(pHit->m_d.m_szPhysicsMaterial, "Physics Material"s);
         break;
      }
      case eItemPlunger:
      {
         const Plunger *const pPlung = (const Plunger *)pEdit;
         insertUser(pPlung->m_d.m_szMaterial, "Material"s);
         break;
      }
      case eItemRubber:
      {
         const Rubber *const pRub = (const Rubber *)pEdit;
         insertUser(pRub->m_d.m_szMaterial, "Material"s);
         insertUser(pRub->m_d.m_szPhysicsMaterial, "Physics Material"s);
         break;
      }
      case eItemSpinner:
      {
         const Spinner *const pSpin = (const Spinner *)pEdit;
         insertUser(pSpin->m_d.m_szMaterial, "Material"s);
         insertUser(pSpin->m_d.m_szPhysicsMaterial, "Physics Material"s);
         break;
      }
      case eItemKicker:
      {
         const Kicker *const pKicker = (const Kicker *)pEdit;
         insertUser(pKicker->m_d.m_szMaterial, "Material"s);
         break;
      }
      case eItemTrigger:
      {
         const Trigger *const pTrigger = (const Trigger *)pEdit;
         insertUser(pTrigger->m_d.m_szMaterial, "Material"s);
         break;
      }
      default:
      {
         break;
      }
      }
   }

   // The table itself also references a material for the playfield
   {
      WhereUsedInfo whereUsed;
      const string& tableName = m_name;

      auto insertUser = [&](const string &propertyName)
      {
         whereUsed.searchObjectName = searchObjectName;
         whereUsed.whereUsedObjectname = tableName;
         whereUsed.whereUsedPropertyName = propertyName;
         vWhereUsed.push_back(whereUsed);
      };

      if (StrCompareNoCase(m_playfieldMaterial, searchObjectName))
         insertUser("Playfield Material"s);
   }
}



////////////////////////////////////////////////////////////////////////////////////////////////
// From here on, only deprecated properties exposed to scripting API

STDMETHODIMP PinTable::get_ReflectElementsOnPlayfield(VARIANT_BOOL *pVal)
{
   PLOGW << "ReflectElementsOnPlayfield is deprecated";
   *pVal = FTOVB(true);
   return S_OK;
}

STDMETHODIMP PinTable::put_ReflectElementsOnPlayfield(VARIANT_BOOL newVal)
{
   PLOGW << "ReflectElementsOnPlayfield is deprecated";
   return S_OK;
}

STDMETHODIMP PinTable::get_YieldTime(LONG *pVal)
{
   PLOGW << "YieldTime is deprecated";
   *pVal = 0;
   return S_OK;
}

STDMETHODIMP PinTable::put_YieldTime(LONG newVal)
{
   PLOGW << "YieldTime is deprecated";
   return S_OK;
}

STDMETHODIMP PinTable::get_TableHeight(float *pVal)
{
   PLOGW << "TableHeight is deprecated";
   *pVal = 0.f;
   return S_OK;
}

STDMETHODIMP PinTable::put_TableHeight(float newVal)
{
   PLOGW << "TableHeight is deprecated";
   return S_OK;
}

STDMETHODIMP PinTable::get_TableAdaptiveVSync(int *pVal)
{
   PLOGW << "TableAdaptiveVSync is deprecated";
   *pVal = -1;
   return S_OK;
}

STDMETHODIMP PinTable::put_TableAdaptiveVSync(int newVal)
{
   PLOGW << "TableAdaptiveVSync is deprecated";
   return S_OK;
}

STDMETHODIMP PinTable::get_GlobalAlphaAcc(VARIANT_BOOL *pVal)
{
   PLOGW << "GlobalAlphaAcc is deprecated";
   *pVal = (VARIANT_BOOL)-1;
   return S_OK;
}

STDMETHODIMP PinTable::put_GlobalAlphaAcc(VARIANT_BOOL newVal)
{
   PLOGW << "GlobalAlphaAcc is deprecated";
   return S_OK;
}

STDMETHODIMP PinTable::get_GlobalDayNight(VARIANT_BOOL *pVal)
{
   PLOGW << "GlobalDayNight is deprecated";
   *pVal = (VARIANT_BOOL)0;
   return S_OK;
}

STDMETHODIMP PinTable::put_GlobalDayNight(VARIANT_BOOL newVal)
{
   PLOGW << "GlobalDayNight is deprecated";
   return S_OK;
}

STDMETHODIMP PinTable::get_GlobalStereo3D(VARIANT_BOOL *pVal)
{
   PLOGW << "GlobalStereo3D is deprecated";
   *pVal = (VARIANT_BOOL)0;
   return S_OK;
}

STDMETHODIMP PinTable::put_GlobalStereo3D(VARIANT_BOOL newVal)
{
   PLOGW << "GlobalStereo3D is deprecated";
   return S_OK;
}

STDMETHODIMP PinTable::get_MaxSeparation(float *pVal)
{
   PLOGW << "MaxSeparation is deprecated";
   *pVal = 0.f;
   return S_OK;
}

STDMETHODIMP PinTable::put_MaxSeparation(float newVal)
{
   PLOGW << "MaxSeparation is deprecated";
   return S_OK;
}

STDMETHODIMP PinTable::get_ZPD(float *pVal)
{
   PLOGW << "ZPD is deprecated";
   *pVal = 0.f;
   return S_OK;
}

STDMETHODIMP PinTable::put_ZPD(float newVal)
{
   PLOGW << "ZPD is deprecated";
   return S_OK;
}

STDMETHODIMP PinTable::get_Offset(float *pVal)
{
   PLOGW << "3D Offset is deprecated";
   *pVal = 0.f;
   return S_OK;
}

STDMETHODIMP PinTable::put_Offset(float newVal)
{
   PLOGW << "3D Offset is deprecated";
   return S_OK;
}

STDMETHODIMP PinTable::get_PlungerFilter(VARIANT_BOOL *pVal)
{
   PLOGW << "PlungerFilter is deprecated";
   *pVal = (VARIANT_BOOL)0;
   return S_OK;
}

STDMETHODIMP PinTable::put_PlungerFilter(VARIANT_BOOL newVal)
{
   PLOGW << "PlungerFilter is deprecated";
   return S_OK;
}

STDMETHODIMP PinTable::get_PlungerNormalize(int *pVal)
{
   PLOGW << "PlungerNormalize is deprecated";
   *pVal = 100;
   return S_OK;
}

STDMETHODIMP PinTable::put_PlungerNormalize(int newVal)
{
   PLOGW << "PlungerNormalize is deprecated";
   return S_OK;
}

// Changing AA & FXAA is somewhat wrong as it changes the setting for all time, and is not implemented while playing, so this is just a No-Op
STDMETHODIMP PinTable::get_EnableAntialiasing(UserDefaultOnOff *pVal)
{
   PLOGW << "EnableAntialiasing is deprecated";
   *pVal = UserDefaultOnOff::Default;
   return S_OK;
}

// Changing AA & FXAA is somewhat wrong as it changes the setting for all time, and is not implemented while playing, so this is just a No-Op
STDMETHODIMP PinTable::put_EnableAntialiasing(UserDefaultOnOff newVal)
{
   PLOGW << "EnableAntialiasing is deprecated";
   return S_OK;
}

// Changing AA & FXAA is somewhat wrong as it changes the setting for all time, and is not implemented while playing, so this is just a No-Op
STDMETHODIMP PinTable::get_EnableFXAA(FXAASettings *pVal)
{
   PLOGW << "EnableFXAA is deprecated";
   *pVal = FXAASettings::Defaults;
   return S_OK;
}

// Changing AA & FXAA is somewhat wrong as it changes the setting for all time, and is not implemented while playing, so this is just a No-Op
STDMETHODIMP PinTable::put_EnableFXAA(FXAASettings newVal)
{
   PLOGW << "EnableFXAA is deprecated";
   return S_OK;
}

// All the following will not work as expected as they never took into account static rendering (and meanwhile camera setup has changed)

STDMETHODIMP PinTable::get_BackglassMode(BackglassIndex *pVal)
{
   PLOGW << "BackglassMode is deprecated";
   *pVal = static_cast<BackglassIndex>(static_cast<int>(m_viewMode) + static_cast<int>(DESKTOP));
   return S_OK;
}

STDMETHODIMP PinTable::put_BackglassMode(BackglassIndex pVal)
{
   PLOGW << "BackglassMode is deprecated and ignored, this call has no effect";
   return S_OK;
}

STDMETHODIMP PinTable::get_FieldOfView(float *pVal)
{
   PLOGW << "FieldOfView is deprecated";
   *pVal = GetViewSetup().mFOV;
   return S_OK;
}

STDMETHODIMP PinTable::put_FieldOfView(float newVal)
{
   PLOGW << "FieldOfView is deprecated";
   GetViewSetup().mFOV = newVal;
   InvalidatePlayerViewLayout();
   return S_OK;
}

STDMETHODIMP PinTable::get_Inclination(float *pVal)
{
   PLOGW << "Inclination is deprecated";
   *pVal = GetViewSetup().mLookAt;
   return S_OK;
}

STDMETHODIMP PinTable::put_Inclination(float newVal)
{
   PLOGW << "Inclination is deprecated";
   GetViewSetup().mLookAt = newVal;
   InvalidatePlayerViewLayout();
   return S_OK;
}

STDMETHODIMP PinTable::get_Layback(float *pVal)
{
   PLOGW << "Layback is deprecated";
   *pVal = GetViewSetup().mLayback;
   return S_OK;
}

STDMETHODIMP PinTable::put_Layback(float newVal)
{
   PLOGW << "Layback is deprecated";
   GetViewSetup().mLayback = newVal;
   InvalidatePlayerViewLayout();
   return S_OK;
}

STDMETHODIMP PinTable::get_Rotation(float *pVal)
{
   PLOGW << "Rotation is deprecated";
   *pVal = GetViewSetup().mViewportRotation;
   return S_OK;
}

STDMETHODIMP PinTable::put_Rotation(float newVal)
{
   PLOGW << "Rotation is deprecated";
   GetViewSetup().mViewportRotation = ViewSetup::NormalizeViewportRotation(newVal);
   InvalidatePlayerViewLayout();
   return S_OK;
}

STDMETHODIMP PinTable::get_Scalex(float *pVal)
{
   PLOGW << "Scalex is deprecated";
   *pVal = GetViewSetup().mSceneScaleX;
   return S_OK;
}

STDMETHODIMP PinTable::put_Scalex(float newVal)
{
   PLOGW << "Scalex is deprecated";
   GetViewSetup().mSceneScaleX = newVal;
   InvalidatePlayerViewLayout();
   return S_OK;
}

STDMETHODIMP PinTable::get_Scaley(float *pVal)
{
   PLOGW << "Scaley is deprecated";
   *pVal = GetViewSetup().mSceneScaleY;
   return S_OK;
}

STDMETHODIMP PinTable::put_Scaley(float newVal)
{
   PLOGW << "Scaley is deprecated";
   GetViewSetup().mSceneScaleY = newVal;
   InvalidatePlayerViewLayout();
   return S_OK;
}

STDMETHODIMP PinTable::get_Scalez(float *pVal)
{
   PLOGW << "Scalez is deprecated";
   *pVal = GetViewSetup().mSceneScaleZ;
   return S_OK;
}

STDMETHODIMP PinTable::put_Scalez(float newVal)
{
   PLOGW << "Scalez is deprecated";
   GetViewSetup().mSceneScaleZ = newVal;
   InvalidatePlayerViewLayout();
   return S_OK;
}

STDMETHODIMP PinTable::get_Xlatex(float *pVal)
{
   PLOGW << "Xlatex is deprecated";
   *pVal = GetViewSetup().mViewX;
   return S_OK;
}

STDMETHODIMP PinTable::put_Xlatex(float newVal)
{
   PLOGW << "Xlatex is deprecated";
   GetViewSetup().mViewX = newVal;
   InvalidatePlayerViewLayout();
   return S_OK;
}

STDMETHODIMP PinTable::get_Xlatey(float *pVal)
{
   PLOGW << "Xlatey is deprecated";
   *pVal = GetViewSetup().mViewY;
   return S_OK;
}

STDMETHODIMP PinTable::put_Xlatey(float newVal)
{
   PLOGW << "Xlatey is deprecated";
   GetViewSetup().mViewY = newVal;
   InvalidatePlayerViewLayout();
   return S_OK;
}

STDMETHODIMP PinTable::get_Xlatez(float *pVal)
{
   PLOGW << "Xlatez is deprecated";
   *pVal = GetViewSetup().mViewZ;
   return S_OK;
}

STDMETHODIMP PinTable::put_Xlatez(float newVal)
{
   PLOGW << "Xlatez is deprecated";
   GetViewSetup().mViewZ = newVal;
   InvalidatePlayerViewLayout();
   return S_OK;
}
