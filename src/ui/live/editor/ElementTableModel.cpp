// license:GPLv3+

#include "core/stdafx.h"
#include "ElementTableModel.h"

#include "core/def.h"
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
#include "parts/lightseq.h"
#include "parts/Material.h"
#include "parts/PartGroup.h"
#include "parts/pintable.h"
#include "parts/plunger.h"
#include "parts/primitive.h"
#include "parts/ramp.h"
#include "parts/rubber.h"
#include "parts/spinner.h"
#include "parts/surface.h"
#include "parts/textbox.h"
#include "parts/timer.h"
#include "parts/trigger.h"

namespace VPX::EditorUI
{

static constexpr int Col(const ElementTableColumn column) { return static_cast<int>(column); }

const char *ElementTablePartTypeName(const ItemTypeEnum type)
{
   switch (type)
   {
   case eItemSurface: return "Wall";
   case eItemFlipper: return "Flipper";
   case eItemTimer: return "Timer";
   case eItemPlunger: return "Plunger";
   case eItemTextbox: return "TextBox";
   case eItemBumper: return "Bumper";
   case eItemTrigger: return "Trigger";
   case eItemLight: return "Light";
   case eItemKicker: return "Kicker";
   case eItemDecal: return "Decal";
   case eItemGate: return "Gate";
   case eItemSpinner: return "Spinner";
   case eItemRamp: return "Ramp";
   case eItemDispReel: return "EMReel";
   case eItemLightSeq: return "LightSeq";
   case eItemPrimitive: return "Primitive";
   case eItemFlasher: return "Flasher";
   case eItemRubber: return "Rubber";
   case eItemHitTarget: return "Target";
   case eItemBall: return "Ball";
   case eItemPartGroup: return "Part Group";
   default: return "Part";
   }
}

// Concatenation of the non empty slots with "--" (the win32 dialog's multi image/material separator)
static string JoinSlots(std::initializer_list<string> slots)
{
   string result;
   for (const string &slot : slots)
      if (!slot.empty())
      {
         if (!result.empty())
            result += "--";
         result += slot;
      }
   return result;
}

// The part group path of a part, top level first, without trailing slash (empty at the root of the tree)
static string LayerPath(const IEditable *part)
{
   string path;
   vector<const PartGroup *> groups;
   for (const PartGroup *group = part->GetPartGroup(); group != nullptr; group = group->GetPartGroup())
      groups.insert(groups.begin(), group);
   for (const PartGroup *group : groups)
   {
      if (!path.empty())
         path += '/';
      path += group->GetName();
   }
   return path;
}

static void SetBool(ElementTableRow &row, const ElementTableColumn column, const bool value)
{
   row.tri[Col(column)] = value ? TriState::Yes : TriState::No;
   row.cells[Col(column)] = value ? "X" : "";
}

static void SetNA(ElementTableRow &row, const ElementTableColumn column)
{
   row.tri[Col(column)] = TriState::NA;
   row.cells[Col(column)] = "N/A";
}

static void SetDepthBias(ElementTableRow &row, const float depthBias)
{
   row.cells[Col(ElementTableColumn::DepthBias)] = f2sz(depthBias);
   row.depthBias = depthBias;
   row.hasDepthBias = true;
}

// Per-type extraction of the property columns, ported from the win32 SearchSelectDialog::AddSearchItemToList:
// same texts, including the composite visibility letters and the type dependent "N/A" cells
static void ExtractPartCells(ElementTableRow &row, const PinTable *table)
{
   const IEditable *const part = row.part;
   // Timer enabled is a shared editable property, shown for every part type
   SetBool(row, ElementTableColumn::Timer, part->m_timerEnabled);
   switch (part->GetItemType())
   {
   case eItemSurface:
   {
      const Surface *const sur = static_cast<const Surface *>(part);
      row.cells[Col(ElementTableColumn::Image)] = JoinSlots({ sur->m_d.m_szImage, sur->m_d.m_szSideImage });
      row.cells[Col(ElementTableColumn::Material)] = JoinSlots({ sur->m_d.m_szTopMaterial, sur->m_d.m_szSideMaterial, sur->m_d.m_szSlingShotMaterial });
      row.cells[Col(ElementTableColumn::PhysicsMaterial)] = sur->m_d.m_szPhysicsMaterial;
      SetBool(row, ElementTableColumn::Collidable, sur->m_d.m_collidable);
      row.cells[Col(ElementTableColumn::Visible)] = sur->m_d.m_sideVisible ? (sur->m_d.m_topBottomVisible ? "X" : "S") : (sur->m_d.m_topBottomVisible ? "T" : "");
      SetNA(row, ElementTableColumn::DepthBias);
      SetBool(row, ElementTableColumn::StaticRendering, sur->StaticRendering());
      SetNA(row, ElementTableColumn::Reflections);
      SetNA(row, ElementTableColumn::Surface);
      break;
   }
   case eItemRamp:
   {
      const Ramp *const ramp = static_cast<const Ramp *>(part);
      row.cells[Col(ElementTableColumn::Image)] = ramp->m_d.m_szImage;
      row.cells[Col(ElementTableColumn::Material)] = ramp->m_d.m_szMaterial;
      row.cells[Col(ElementTableColumn::PhysicsMaterial)] = ramp->m_d.m_szPhysicsMaterial;
      SetBool(row, ElementTableColumn::Collidable, ramp->m_d.m_collidable);
      SetBool(row, ElementTableColumn::Visible, ramp->m_d.m_visible);
      SetDepthBias(row, ramp->m_d.m_depthBias);
      const Material *const mat = table->GetMaterial(ramp->m_d.m_szMaterial);
      SetBool(row, ElementTableColumn::StaticRendering, mat == nullptr || !mat->m_bOpacityActive);
      SetBool(row, ElementTableColumn::Reflections, ramp->m_d.m_reflectionEnabled);
      SetNA(row, ElementTableColumn::Surface);
      break;
   }
   case eItemFlasher:
   {
      const Flasher *const flasher = static_cast<const Flasher *>(part);
      row.cells[Col(ElementTableColumn::Image)] = JoinSlots({ flasher->m_d.m_szImageA, flasher->m_d.m_szImageB });
      SetNA(row, ElementTableColumn::Collidable);
      SetBool(row, ElementTableColumn::Visible, flasher->m_d.m_isVisible);
      SetDepthBias(row, flasher->m_d.m_depthBias);
      SetNA(row, ElementTableColumn::StaticRendering);
      SetNA(row, ElementTableColumn::Reflections);
      SetNA(row, ElementTableColumn::Surface);
      break;
   }
   case eItemRubber:
   {
      const Rubber *const rubber = static_cast<const Rubber *>(part);
      row.cells[Col(ElementTableColumn::Image)] = rubber->m_d.m_szImage;
      row.cells[Col(ElementTableColumn::Material)] = rubber->m_d.m_szMaterial;
      row.cells[Col(ElementTableColumn::PhysicsMaterial)] = rubber->m_d.m_szPhysicsMaterial;
      SetBool(row, ElementTableColumn::Collidable, rubber->m_d.m_collidable);
      SetBool(row, ElementTableColumn::Visible, rubber->m_d.m_visible);
      SetNA(row, ElementTableColumn::DepthBias);
      SetBool(row, ElementTableColumn::StaticRendering, rubber->m_d.m_staticRendering);
      SetBool(row, ElementTableColumn::Reflections, rubber->m_d.m_reflectionEnabled);
      SetNA(row, ElementTableColumn::Surface);
      break;
   }
   case eItemSpinner:
   {
      const Spinner *const spinner = static_cast<const Spinner *>(part);
      row.cells[Col(ElementTableColumn::Image)] = spinner->m_d.m_szImage;
      row.cells[Col(ElementTableColumn::Material)] = spinner->m_d.m_szMaterial;
      row.cells[Col(ElementTableColumn::PhysicsMaterial)] = spinner->m_d.m_szPhysicsMaterial;
      SetBool(row, ElementTableColumn::Collidable, spinner->m_d.m_collidable);
      row.cells[Col(ElementTableColumn::Visible)] = spinner->m_d.m_visible ? (spinner->m_d.m_showBracket ? "X" : "S") : (spinner->m_d.m_showBracket ? "B" : "");
      SetNA(row, ElementTableColumn::DepthBias);
      SetNA(row, ElementTableColumn::StaticRendering);
      SetBool(row, ElementTableColumn::Reflections, spinner->m_d.m_reflectionEnabled);
      row.cells[Col(ElementTableColumn::Surface)] = spinner->m_d.m_szSurface;
      break;
   }
   case eItemKicker:
   {
      const Kicker *const kicker = static_cast<const Kicker *>(part);
      row.cells[Col(ElementTableColumn::Material)] = kicker->m_d.m_szMaterial;
      row.cells[Col(ElementTableColumn::PhysicsMaterial)] = kicker->m_d.m_szPhysicsMaterial;
      SetBool(row, ElementTableColumn::Collidable, kicker->m_d.m_collidable);
      SetBool(row, ElementTableColumn::Visible, kicker->m_d.m_kickertype != KickerInvisible);
      SetNA(row, ElementTableColumn::DepthBias);
      SetNA(row, ElementTableColumn::StaticRendering);
      SetBool(row, ElementTableColumn::Reflections, kicker->m_d.m_reflectionEnabled);
      row.cells[Col(ElementTableColumn::Surface)] = kicker->m_d.m_szSurface;
      break;
   }
   case eItemLight:
   {
      const Light *const light = static_cast<const Light *>(part);
      row.cells[Col(ElementTableColumn::Image)] = light->m_d.m_szImage;
      SetBool(row, ElementTableColumn::Collidable, light->m_d.m_collidable);
      SetBool(row, ElementTableColumn::Visible, light->m_d.m_visible);
      SetDepthBias(row, light->m_d.m_depthBias);
      SetNA(row, ElementTableColumn::StaticRendering);
      SetBool(row, ElementTableColumn::Reflections, light->m_d.m_reflectionEnabled);
      row.cells[Col(ElementTableColumn::Surface)] = light->m_d.m_szSurface;
      break;
   }
   case eItemBumper:
   {
      const Bumper *const bumper = static_cast<const Bumper *>(part);
      row.cells[Col(ElementTableColumn::Material)] = JoinSlots({ bumper->m_d.m_szBaseMaterial, bumper->m_d.m_szCapMaterial, bumper->m_d.m_szSkirtMaterial, bumper->m_d.m_szRingMaterial });
      row.cells[Col(ElementTableColumn::PhysicsMaterial)] = bumper->m_d.m_szPhysicsMaterial;
      SetBool(row, ElementTableColumn::Collidable, bumper->m_d.m_collidable);
      const bool fullyVisible = bumper->m_d.m_capVisible && bumper->m_d.m_baseVisible && bumper->m_d.m_ringVisible && bumper->m_d.m_skirtVisible;
      const bool partlyVisible = bumper->m_d.m_capVisible || bumper->m_d.m_baseVisible || bumper->m_d.m_ringVisible || bumper->m_d.m_skirtVisible;
      row.cells[Col(ElementTableColumn::Visible)] = fullyVisible ? "X" : (partlyVisible ? "/" : "");
      SetNA(row, ElementTableColumn::DepthBias);
      SetNA(row, ElementTableColumn::StaticRendering);
      SetBool(row, ElementTableColumn::Reflections, bumper->m_d.m_reflectionEnabled);
      row.cells[Col(ElementTableColumn::Surface)] = bumper->m_d.m_szSurface;
      break;
   }
   case eItemFlipper:
   {
      const Flipper *const flipper = static_cast<const Flipper *>(part);
      row.cells[Col(ElementTableColumn::Image)] = flipper->m_d.m_szImage;
      row.cells[Col(ElementTableColumn::Material)] = JoinSlots({ flipper->m_d.m_szMaterial, flipper->m_d.m_szRubberMaterial });
      row.cells[Col(ElementTableColumn::PhysicsMaterial)] = flipper->m_d.m_szPhysicsMaterial;
      SetBool(row, ElementTableColumn::Collidable, flipper->m_d.m_collidable);
      SetBool(row, ElementTableColumn::Visible, flipper->m_d.m_visible);
      SetNA(row, ElementTableColumn::DepthBias);
      SetNA(row, ElementTableColumn::StaticRendering);
      SetBool(row, ElementTableColumn::Reflections, flipper->m_d.m_reflectionEnabled);
      row.cells[Col(ElementTableColumn::Surface)] = flipper->m_d.m_szSurface;
      break;
   }
   case eItemGate:
   {
      const Gate *const gate = static_cast<const Gate *>(part);
      row.cells[Col(ElementTableColumn::Material)] = gate->m_d.m_szMaterial;
      row.cells[Col(ElementTableColumn::PhysicsMaterial)] = gate->m_d.m_szPhysicsMaterial;
      SetBool(row, ElementTableColumn::Collidable, gate->m_d.m_collidable);
      row.cells[Col(ElementTableColumn::Visible)] = gate->m_d.m_visible ? (gate->m_d.m_showBracket ? "X" : "W") : (gate->m_d.m_showBracket ? "B" : "");
      SetNA(row, ElementTableColumn::DepthBias);
      SetNA(row, ElementTableColumn::StaticRendering);
      SetBool(row, ElementTableColumn::Reflections, gate->m_d.m_reflectionEnabled);
      row.cells[Col(ElementTableColumn::Surface)] = gate->m_d.m_szSurface;
      break;
   }
   case eItemTrigger:
   {
      const Trigger *const trigger = static_cast<const Trigger *>(part);
      row.cells[Col(ElementTableColumn::Material)] = trigger->m_d.m_szMaterial;
      row.cells[Col(ElementTableColumn::PhysicsMaterial)] = trigger->m_d.m_szPhysicsMaterial;
      SetBool(row, ElementTableColumn::Collidable, trigger->m_d.m_collidable);
      SetBool(row, ElementTableColumn::Visible, trigger->m_d.m_visible && trigger->m_d.m_shape != TriggerNone);
      SetNA(row, ElementTableColumn::DepthBias);
      SetNA(row, ElementTableColumn::StaticRendering);
      SetBool(row, ElementTableColumn::Reflections, trigger->m_d.m_reflectionEnabled);
      row.cells[Col(ElementTableColumn::Surface)] = trigger->m_d.m_szSurface;
      break;
   }
   case eItemPlunger:
   {
      const Plunger *const plunger = static_cast<const Plunger *>(part);
      row.cells[Col(ElementTableColumn::Image)] = plunger->m_d.m_szImage;
      row.cells[Col(ElementTableColumn::Material)] = plunger->m_d.m_szMaterial;
      row.cells[Col(ElementTableColumn::PhysicsMaterial)] = plunger->m_d.m_szPhysicsMaterial;
      SetBool(row, ElementTableColumn::Collidable, plunger->m_d.m_collidable);
      SetBool(row, ElementTableColumn::Visible, plunger->m_d.m_visible);
      SetNA(row, ElementTableColumn::DepthBias);
      SetNA(row, ElementTableColumn::StaticRendering);
      SetBool(row, ElementTableColumn::Reflections, plunger->m_d.m_reflectionEnabled);
      row.cells[Col(ElementTableColumn::Surface)] = plunger->m_d.m_szSurface;
      break;
   }
   case eItemDispReel:
   {
      const DispReel *const dispReel = static_cast<const DispReel *>(part);
      row.cells[Col(ElementTableColumn::Image)] = dispReel->m_d.m_szImage;
      break;
   }
   case eItemPrimitive:
   {
      const Primitive *const primitive = static_cast<const Primitive *>(part);
      row.cells[Col(ElementTableColumn::Image)] = primitive->m_d.m_szImage;
      row.cells[Col(ElementTableColumn::Material)] = primitive->m_d.m_szMaterial;
      row.cells[Col(ElementTableColumn::PhysicsMaterial)] = primitive->m_d.m_szPhysicsMaterial;
      SetBool(row, ElementTableColumn::Collidable, primitive->m_d.m_collidable && (!primitive->m_d.m_toy || primitive->IsPlayfield()));
      SetBool(row, ElementTableColumn::Visible, primitive->m_d.m_visible);
      SetDepthBias(row, primitive->m_d.m_depthBias);
      SetBool(row, ElementTableColumn::StaticRendering, primitive->m_d.m_staticRendering);
      SetBool(row, ElementTableColumn::Reflections, primitive->m_d.m_reflectionEnabled);
      SetNA(row, ElementTableColumn::Surface);
      break;
   }
   case eItemHitTarget:
   {
      const HitTarget *const hitTarget = static_cast<const HitTarget *>(part);
      row.cells[Col(ElementTableColumn::Image)] = hitTarget->m_d.m_szImage;
      row.cells[Col(ElementTableColumn::Material)] = hitTarget->m_d.m_szMaterial;
      row.cells[Col(ElementTableColumn::PhysicsMaterial)] = hitTarget->m_d.m_szPhysicsMaterial;
      SetBool(row, ElementTableColumn::Collidable, hitTarget->m_d.m_collidable);
      SetBool(row, ElementTableColumn::Visible, hitTarget->m_d.m_visible);
      SetDepthBias(row, hitTarget->m_d.m_depthBias);
      SetNA(row, ElementTableColumn::StaticRendering);
      SetBool(row, ElementTableColumn::Reflections, hitTarget->m_d.m_reflectionEnabled);
      SetNA(row, ElementTableColumn::Surface);
      break;
   }
   case eItemDecal:
   {
      const Decal *const decal = static_cast<const Decal *>(part);
      row.cells[Col(ElementTableColumn::Image)] = decal->m_d.m_szImage;
      row.cells[Col(ElementTableColumn::Material)] = decal->m_d.m_szMaterial;
      row.cells[Col(ElementTableColumn::PhysicsMaterial)] = decal->m_d.m_szPhysicsMaterial;
      row.cells[Col(ElementTableColumn::Surface)] = decal->m_d.m_szSurface;
      break;
   }
   case eItemTimer:
   case eItemTextbox:
   case eItemLightSeq:
   case eItemPartGroup:
   default: break; // Type, name, layer, collections and timer only (or nothing for the remaining types)
   }
}

vector<ElementTableRow> ExtractTableRows(const PinTable *table)
{
   vector<ElementTableRow> rows;
   const auto finalize = [&rows](ElementTableRow &row)
   {
      for (int i = 0; i < ElementTableColumnCount; ++i)
         row.lowerCells[i] = lowerCase(row.cells[i]);
      rows.push_back(std::move(row));
   };
   for (const Collection *const collection : table->GetCollections())
   {
      ElementTableRow row;
      row.collection = const_cast<Collection *>(collection);
      row.cells[Col(ElementTableColumn::Name)] = collection->m_name;
      row.cells[Col(ElementTableColumn::Type)] = "Collection";
      finalize(row);
   }
   for (IEditable *const part : table->GetParts())
   {
      if (part->GetIScriptable() == nullptr)
         continue;
      ElementTableRow row;
      row.part = part;
      row.cells[Col(ElementTableColumn::Name)] = part->GetName();
      row.cells[Col(ElementTableColumn::Type)] = ElementTablePartTypeName(part->GetItemType());
      row.cells[Col(ElementTableColumn::Layer)] = LayerPath(part);
      string collections;
      for (const Collection *const collection : part->m_vCollection)
         if (collection != nullptr)
         {
            if (!collections.empty())
               collections += ", ";
            collections += collection->m_name;
         }
      row.cells[Col(ElementTableColumn::Collection)] = collections;
      ExtractPartCells(row, table);
      finalize(row);
   }
   return rows;
}

bool ElementTableFilter::Empty() const
{
   for (int i = 0; i < ElementTableColumnCount; ++i)
      if (!text[i].empty() || tri[i] != TriState::NA)
         return false;
   return true;
}

bool RowMatchesFilter(const ElementTableRow &row, const ElementTableFilter &filter)
{
   for (int i = 0; i < ElementTableColumnCount; ++i)
   {
      if (!filter.text[i].empty() && row.lowerCells[i].find(filter.text[i]) == string::npos)
         return false;
      // Tri-state filter on the boolean columns: NA in the filter means no filtering, NA in the row only matches 'any'
      if (filter.tri[i] != TriState::NA && row.tri[i] != filter.tri[i])
         return false;
   }
   return true;
}

// Canonical ascending less-than of two rows on one column (empty depth bias sorts after the numeric values)
static bool CompareRows(const ElementTableRow &a, const ElementTableRow &b, const ElementTableColumn column)
{
   const int col = Col(column);
   if (column == ElementTableColumn::DepthBias)
   {
      if (a.hasDepthBias != b.hasDepthBias)
         return a.hasDepthBias;
      if (a.hasDepthBias && a.depthBias != b.depthBias)
         return a.depthBias < b.depthBias;
   }
   else if (ElementTableIsBooleanColumn(column) && a.tri[col] != b.tri[col])
   {
      // Ascending: no < yes < n/a (TriState's enum order is NA, No, Yes)
      const auto rank = [](const TriState tri) { return tri == TriState::No ? 0 : tri == TriState::Yes ? 1 : 2; };
      return rank(a.tri[col]) < rank(b.tri[col]);
   }
   if (a.lowerCells[col] != b.lowerCells[col])
      return a.lowerCells[col] < b.lowerCells[col];
   return false;
}

void SortTableRows(vector<ElementTableRow> &rows, const ElementTableColumn column, const bool ascending)
{
   std::ranges::stable_sort(rows,
      [column, ascending](const ElementTableRow &a, const ElementTableRow &b)
      {
         // The depth bias empty-is-greater rule is kept in both directions: the ascending compare is
         // only flipped for the cell content, keeping non numeric cells after the numeric ones
         if (column == ElementTableColumn::DepthBias && a.hasDepthBias != b.hasDepthBias)
            return a.hasDepthBias;
         return ascending ? CompareRows(a, b, column) : CompareRows(b, a, column);
      });
}

}
