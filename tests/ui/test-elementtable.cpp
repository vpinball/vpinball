// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "parts/pintable.h"
#include "parts/bumper.h"
#include "parts/Collection.h"
#include "parts/Material.h"
#include "parts/PartGroup.h"
#include "parts/ramp.h"
#include "parts/surface.h"
#include "ui/live/editor/ElementTableModel.h"

#include "doctest.h"

using VPX::EditorUI::ElementTableColumn;
using VPX::EditorUI::ElementTableFilter;
using VPX::EditorUI::ElementTableRow;
using VPX::EditorUI::TriState;

static int Col(const ElementTableColumn column) { return static_cast<int>(column); }

TEST_CASE("Element table model")
{
   PinTable *const table = CreateTestTable();

   SUBCASE("row extraction: collections first, then the scriptable parts, part groups included")
   {
      CComObject<Collection> *col;
      CComObject<Collection>::CreateInstance(&col);
      col->AddRef();
      col->m_name = "Col1";
      table->AddCollection(col);
      col->Release();

      PartGroup *const group = PartGroup::COMCreate();
      group->Init(0.f, 0.f, false);
      group->SetName("Group1");
      table->AddPart(group);
      group->Release();

      Surface *const surf = Surface::COMCreate();
      surf->Init(0.f, 0.f, false);
      surf->SetName("Wall1");
      table->AddPart(surf);
      surf->Release();

      const vector<ElementTableRow> rows = VPX::EditorUI::ExtractTableRows(table);
      REQUIRE(rows.size() == 3);
      CHECK(rows[0].collection == col);
      CHECK(rows[0].cells[Col(ElementTableColumn::Name)] == "Col1");
      CHECK(rows[0].cells[Col(ElementTableColumn::Type)] == "Collection");
      CHECK(rows[1].part == static_cast<IEditable *>(group));
      CHECK(rows[1].cells[Col(ElementTableColumn::Type)] == "Part Group");
      CHECK(rows[2].part == static_cast<IEditable *>(surf));
      CHECK(rows[2].cells[Col(ElementTableColumn::Type)] == "Wall");
   }

   SUBCASE("surface image/material concatenation and composite visibility")
   {
      Surface *const surf = Surface::COMCreate();
      surf->Init(0.f, 0.f, false);
      surf->SetName("Wall1");
      surf->m_d.m_szImage = "img";
      surf->m_d.m_szSideImage = "side";
      surf->m_d.m_szTopMaterial = "top";
      surf->m_d.m_szSlingShotMaterial = "sling";
      surf->m_d.m_szPhysicsMaterial = "phys";
      table->AddPart(surf);
      surf->Release();

      const vector<ElementTableRow> rows = VPX::EditorUI::ExtractTableRows(table);
      REQUIRE(rows.size() == 1);
      const ElementTableRow &row = rows[0];
      CHECK(row.cells[Col(ElementTableColumn::Image)] == "img--side");
      CHECK(row.cells[Col(ElementTableColumn::Material)] == "top--sling"); // Empty side material slot is skipped
      CHECK(row.cells[Col(ElementTableColumn::PhysicsMaterial)] == "phys");
      CHECK(row.tri[Col(ElementTableColumn::Collidable)] == TriState::Yes); // Walls are collidable by default

      const auto visibleCell = [&table](const bool side, const bool topBottom)
      {
         Surface *const probe = static_cast<Surface *>(table->GetParts().front());
         probe->m_d.m_sideVisible = side;
         probe->m_d.m_topBottomVisible = topBottom;
         return VPX::EditorUI::ExtractTableRows(table)[0].cells[Col(ElementTableColumn::Visible)];
      };
      CHECK(visibleCell(true, true) == "X");
      CHECK(visibleCell(true, false) == "S");
      CHECK(visibleCell(false, true) == "T");
      CHECK(visibleCell(false, false) == "");
   }

   SUBCASE("bumper material concatenation skips the empty slots")
   {
      Bumper *const bumper = Bumper::COMCreate();
      bumper->Init(0.f, 0.f, false);
      bumper->SetName("Bump1");
      bumper->m_d.m_szBaseMaterial = "base";
      bumper->m_d.m_szCapMaterial = "";
      bumper->m_d.m_szSkirtMaterial = "skirt";
      bumper->m_d.m_szRingMaterial = "ring";
      table->AddPart(bumper);
      bumper->Release();

      const vector<ElementTableRow> rows = VPX::EditorUI::ExtractTableRows(table);
      REQUIRE(rows.size() == 1);
      CHECK(rows[0].cells[Col(ElementTableColumn::Material)] == "base--skirt--ring");
   }

   SUBCASE("ramp static rendering follows the material opacity, depth bias is numeric")
   {
      Ramp *const ramp = Ramp::COMCreate();
      ramp->Init(0.f, 0.f, false);
      ramp->SetName("Ramp1");
      ramp->m_d.m_szMaterial = "RampMat";
      ramp->m_d.m_depthBias = 1.5f;
      table->AddPart(ramp);
      ramp->Release();

      // Unknown material: static (the material lookup fails, opacity can not be active)
      vector<ElementTableRow> rows = VPX::EditorUI::ExtractTableRows(table);
      REQUIRE(rows.size() == 1);
      CHECK(rows[0].tri[Col(ElementTableColumn::StaticRendering)] == TriState::Yes);
      CHECK(rows[0].hasDepthBias);
      CHECK(rows[0].depthBias == doctest::Approx(1.5f));

      Material *const mat = new Material();
      mat->m_name = "RampMat";
      mat->m_bOpacityActive = true;
      table->AddMaterial(mat);

      rows = VPX::EditorUI::ExtractTableRows(table);
      CHECK(rows[0].tri[Col(ElementTableColumn::StaticRendering)] == TriState::No);

      mat->m_bOpacityActive = false;
      rows = VPX::EditorUI::ExtractTableRows(table);
      CHECK(rows[0].tri[Col(ElementTableColumn::StaticRendering)] == TriState::Yes);
   }

   SUBCASE("collection membership column and layer path")
   {
      CComObject<Collection> *col;
      CComObject<Collection>::CreateInstance(&col);
      col->AddRef();
      col->m_name = "Flippers";
      table->AddCollection(col);
      col->Release();

      PartGroup *const outer = PartGroup::COMCreate();
      outer->Init(0.f, 0.f, false);
      outer->SetName("Outer");
      table->AddPart(outer);
      outer->Release();

      PartGroup *const inner = PartGroup::COMCreate();
      inner->Init(0.f, 0.f, false);
      inner->SetName("Inner");
      table->AddPart(inner);
      inner->SetPartGroup(outer);
      inner->Release();

      Surface *const surf = Surface::COMCreate();
      surf->Init(0.f, 0.f, false);
      surf->SetName("Wall1");
      table->AddPart(surf);
      surf->SetPartGroup(inner);
      surf->Release();

      table->AddPartToCollection(col, surf);

      const vector<ElementTableRow> rows = VPX::EditorUI::ExtractTableRows(table);
      REQUIRE(rows.size() == 4);
      CHECK(rows[3].cells[Col(ElementTableColumn::Collection)] == "Flippers");
      CHECK(rows[3].cells[Col(ElementTableColumn::Layer)] == "Outer/Inner");
      CHECK(rows[2].cells[Col(ElementTableColumn::Layer)] == "Outer"); // The inner group itself
      CHECK(rows[1].cells[Col(ElementTableColumn::Layer)].empty()); // Root level group
      // Parts without membership have an empty collection cell
      CHECK(rows[1].cells[Col(ElementTableColumn::Collection)].empty());
   }

   SUBCASE("timer column reflects the shared editable property")
   {
      Surface *const surf = Surface::COMCreate();
      surf->Init(0.f, 0.f, false);
      surf->SetName("Wall1");
      surf->m_timerEnabled = true;
      table->AddPart(surf);
      surf->Release();

      const vector<ElementTableRow> rows = VPX::EditorUI::ExtractTableRows(table);
      REQUIRE(rows.size() == 1);
      CHECK(rows[0].tri[Col(ElementTableColumn::Timer)] == TriState::Yes);
      CHECK(rows[0].cells[Col(ElementTableColumn::Timer)] == "X");
   }

   SUBCASE("text filtering is a case insensitive substring match")
   {
      ElementTableRow row;
      row.cells[Col(ElementTableColumn::Name)] = "LeftFlipper";
      row.lowerCells[Col(ElementTableColumn::Name)] = "leftflipper";

      ElementTableFilter filter;
      CHECK(VPX::EditorUI::RowMatchesFilter(row, filter)); // Empty filter matches everything
      filter.text[Col(ElementTableColumn::Name)] = "flip";
      CHECK(VPX::EditorUI::RowMatchesFilter(row, filter));
      filter.text[Col(ElementTableColumn::Name)] = "right";
      CHECK_FALSE(VPX::EditorUI::RowMatchesFilter(row, filter));
   }

   SUBCASE("boolean filtering is tri-state")
   {
      ElementTableRow row;
      row.tri[Col(ElementTableColumn::Collidable)] = TriState::Yes;
      row.cells[Col(ElementTableColumn::Collidable)] = "X";

      ElementTableFilter filter;
      filter.tri[Col(ElementTableColumn::Collidable)] = TriState::Yes;
      CHECK(VPX::EditorUI::RowMatchesFilter(row, filter));
      filter.tri[Col(ElementTableColumn::Collidable)] = TriState::No;
      CHECK_FALSE(VPX::EditorUI::RowMatchesFilter(row, filter));

      // NA rows only match the unfiltered (NA) state
      row.tri[Col(ElementTableColumn::Collidable)] = TriState::NA;
      filter.tri[Col(ElementTableColumn::Collidable)] = TriState::Yes;
      CHECK_FALSE(VPX::EditorUI::RowMatchesFilter(row, filter));
      filter.tri[Col(ElementTableColumn::Collidable)] = TriState::NA;
      CHECK(VPX::EditorUI::RowMatchesFilter(row, filter));
   }

   SUBCASE("sorting: case insensitive text, numeric depth bias, boolean rank")
   {
      const auto makeRow = [](const string &name, const float depthBias, const bool hasDepth, const TriState collidable)
      {
         ElementTableRow row;
         row.cells[Col(ElementTableColumn::Name)] = name;
         for (int i = 0; i < VPX::EditorUI::ElementTableColumnCount; ++i)
            row.lowerCells[i] = lowerCase(row.cells[i]);
         row.depthBias = depthBias;
         row.hasDepthBias = hasDepth;
         row.tri[Col(ElementTableColumn::Collidable)] = collidable;
         return row;
      };

      vector<ElementTableRow> rows = { makeRow("beta", 2.f, true, TriState::Yes), makeRow("Alpha", 10.f, true, TriState::No), makeRow("gamma", 0.f, false, TriState::NA) };

      VPX::EditorUI::SortTableRows(rows, ElementTableColumn::Name, true);
      CHECK(rows[0].cells[Col(ElementTableColumn::Name)] == "Alpha");
      CHECK(rows[1].cells[Col(ElementTableColumn::Name)] == "beta");
      CHECK(rows[2].cells[Col(ElementTableColumn::Name)] == "gamma");

      // Numeric ordering (10 > 2 as numbers, not as text), non numeric last in both directions
      VPX::EditorUI::SortTableRows(rows, ElementTableColumn::DepthBias, true);
      CHECK(rows[0].cells[Col(ElementTableColumn::Name)] == "beta");
      CHECK(rows[1].cells[Col(ElementTableColumn::Name)] == "Alpha");
      CHECK(rows[2].cells[Col(ElementTableColumn::Name)] == "gamma");
      VPX::EditorUI::SortTableRows(rows, ElementTableColumn::DepthBias, false);
      CHECK(rows[0].cells[Col(ElementTableColumn::Name)] == "Alpha");
      CHECK(rows[1].cells[Col(ElementTableColumn::Name)] == "beta");
      CHECK(rows[2].cells[Col(ElementTableColumn::Name)] == "gamma");

      // Booleans ascending: no < yes < n/a
      VPX::EditorUI::SortTableRows(rows, ElementTableColumn::Collidable, true);
      CHECK(rows[0].tri[Col(ElementTableColumn::Collidable)] == TriState::No);
      CHECK(rows[1].tri[Col(ElementTableColumn::Collidable)] == TriState::Yes);
      CHECK(rows[2].tri[Col(ElementTableColumn::Collidable)] == TriState::NA);
   }

   table->Release();
}
