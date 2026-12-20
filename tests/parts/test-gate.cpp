// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "parts/pintable.h"
#include "parts/gate.h"

#include "doctest.h"

// Removes a float field from a part BIFF stream, emulating a table written before the field existed
static InMemStream WithoutFloatField(const InMemStream& stream, const int fieldId)
{
   InMemStream result;
   result.Write(stream.Data(), sizeof(int)); // raw item type
   size_t pos = sizeof(int);
   while (pos < stream.Size())
   {
      REQUIRE(pos + sizeof(int32_t) <= stream.Size());
      int32_t recordSize;
      memcpy(&recordSize, stream.Data() + pos, sizeof(recordSize));
      REQUIRE(recordSize >= static_cast<int32_t>(sizeof(int32_t)));
      REQUIRE(pos + sizeof(int32_t) + recordSize <= stream.Size());
      int32_t id;
      memcpy(&id, stream.Data() + pos + sizeof(int32_t), sizeof(id));
      const size_t recordBytes = sizeof(int32_t) + static_cast<size_t>(recordSize);
      if (!(recordSize == 2 * static_cast<int32_t>(sizeof(float)) && id == fieldId))
         result.Write(stream.Data() + pos, recordBytes);
      pos += recordBytes;
   }
   REQUIRE(pos == stream.Size());
   return result;
}

TEST_CASE("Gate part")
{
   PinTable* const table = CreateTestTable();

   SUBCASE("BIFF save/load round-trip")
   {
      Gate* const gate = Gate::COMCreate();
      gate->Init(100.f, 200.f, false);
      gate->SetName("Gate1");
      gate->m_d.m_length = 110.f;
      gate->m_d.m_heightScale = 75.f;
      gate->m_d.m_zOffset = 60.f;
      gate->m_d.m_rotation = 90.f;
      gate->m_d.m_damping = 0.985f;
      gate->m_d.m_gravityfactor = 0.25f;
      gate->m_d.m_szSurface = "surface1";
      gate->m_d.m_angleMin = 0.1f;
      gate->m_d.m_angleMax = 1.5f;
      gate->m_d.m_type = GatePlate;
      gate->m_d.m_showBracket = false;
      gate->m_d.m_twoWay = false;
      gate->m_d.m_collidable = false;
      gate->m_d.m_visible = false;
      gate->m_d.m_szMaterial = "gateMat";
      gate->m_d.m_elasticity = 0.4f;
      gate->m_d.m_friction = 0.05f;
      // gate->m_d.m_scatter = ...; // TODO refactor unused property
      table->AddPart(gate);
      gate->Release();

      const InMemStream saved = SavePartToStream(gate);

      Gate* const copy = Gate::COMCreate();
      LoadPartFromStream(copy, saved);

      CHECK(copy->GetName() == "Gate1");
      CHECK(copy->m_d.m_vCenter.x == 100.f);
      CHECK(copy->m_d.m_vCenter.y == 200.f);
      CHECK(copy->m_d.m_length == 110.f);
      CHECK(copy->m_d.m_heightScale == 75.f);
      CHECK(copy->m_d.m_zOffset == 60.f);
      CHECK(copy->m_d.m_rotation == 90.f);
      CHECK(copy->m_d.m_damping == 0.985f);
      CHECK(copy->m_d.m_gravityfactor == 0.25f);
      CHECK(copy->m_d.m_szSurface == "surface1");
      CHECK(copy->m_d.m_angleMin == 0.1f);
      CHECK(copy->m_d.m_angleMax == 1.5f);
      CHECK(copy->m_d.m_type == GatePlate);
      CHECK(copy->m_d.m_showBracket == false);
      CHECK(copy->m_d.m_twoWay == false);
      CHECK(copy->m_d.m_collidable == false);
      CHECK(copy->m_d.m_visible == false);
      CHECK(copy->m_d.m_szMaterial == "gateMat");
      CHECK(copy->m_d.m_elasticity == 0.4f);
      CHECK(copy->m_d.m_friction == 0.05f);

      CHECK(StreamsEqual(saved, SavePartToStream(copy)));

      copy->Release();
   }

   SUBCASE("BIFF without a height scale migrates the legacy uniform length to the real height it produced")
   {
      Gate* const gate = Gate::COMCreate();
      gate->Init(100.f, 200.f, false);
      gate->SetName("LegacyGate");
      gate->m_d.m_length = 110.f;
      gate->m_d.m_heightScale = 75.f;
      gate->m_d.m_zOffset = 60.f;
      gate->m_d.m_type = GateWireW;

      const InMemStream legacy = WithoutFloatField(SavePartToStream(gate), FID(HISC));
      Gate* const copy = Gate::COMCreate();
      LoadPartFromStream(copy, legacy);

      CHECK(copy->m_d.m_length == 110.f);
      CHECK(copy->m_d.m_heightScale == doctest::Approx(110.f * Gate::GetReferenceHeight(GateWireW)));
      CHECK(copy->m_d.m_zOffset == 60.f);

      copy->Release();
      gate->Release();
   }

   SUBCASE("CopyForPlay preserves the serialized state")
   {
      Gate* const gate = Gate::COMCreate();
      gate->Init(50.f, 60.f, false);
      gate->SetName("Gate2");
      gate->m_d.m_twoWay = true;
      table->AddPart(gate);
      gate->Release();

      Gate* const liveCopy = gate->CopyForPlay();
      CHECK(StreamsEqual(SavePartToStream(gate), SavePartToStream(liveCopy)));
      liveCopy->Release();
   }

   SUBCASE("editor transforms")
   {
      Gate* const gate = Gate::COMCreate();
      gate->Init(10.f, 20.f, false);
      gate->SetName("Gate3");
      table->AddPart(gate);
      gate->Release();

      CHECK(gate->GetCenter().x == 10.f);
      CHECK(gate->GetCenter().y == 20.f);
      gate->Translate(Vertex2D(2.f, 4.f));
      CHECK(gate->GetCenter().x == 12.f);
      CHECK(gate->GetCenter().y == 24.f);
   }

   table->Release();
}
