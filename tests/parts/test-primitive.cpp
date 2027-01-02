// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "parts/pintable.h"
#include "parts/primitive.h"
#include "math/Mesh.h"
#include "utils/BiffWriter.h"
#include "utils/BiffReader.h"
#include "miniz/miniz.h"

#include "doctest.h"

TEST_CASE("Primitive part")
{
   PinTable* const table = CreateTestTable();

   SUBCASE("BIFF save/load round-trip")
   {
      Primitive* const prim = Primitive::COMCreate();
      prim->Init(100.f, 200.f, false);
      prim->SetName("Prim1");
      prim->m_d.m_Sides = 6;
      prim->m_d.m_vPosition.z = 10.f;
      prim->m_d.m_vSize = Vertex3Ds(120.f, 130.f, 140.f);
      for (int i = 0; i < 9; i++)
         prim->m_d.m_aRotAndTra[i] = static_cast<float>(i) * 0.5f;
      prim->m_d.m_szNormalMap = "normal.png";
      prim->m_d.m_SideColor = RGB(1, 2, 3);
      prim->m_d.m_elasticityFalloff = 0.11f;
      prim->m_d.m_depthBias = 7.f;
      prim->m_d.m_edgeFactorUI = 0.3f;
      prim->m_d.m_collision_reductionFactor = 0.5f;
      prim->m_d.m_disableLightingTop = 0.2f;
      prim->m_d.m_disableLightingBelow = 0.8f;
      prim->m_d.m_drawTexturesInside = true;
      prim->m_d.m_staticRendering = true;
      prim->m_d.m_useDepthMask = false;
      prim->m_d.m_addBlend = true;
      prim->m_d.m_color = RGB(9, 8, 7);
      prim->m_d.m_alpha = 0.5f;
      prim->m_d.m_szLightmap = "lm";
      prim->m_d.m_stateSrcLink = "ctrl://vpx/state?group=1&name=lm";
      prim->m_d.m_szReflectionProbe = "reflProbe";
      prim->m_d.m_reflectionStrength = 0.6f;
      prim->m_d.m_szRefractionProbe = "refrProbe";
      prim->m_d.m_refractionThickness = 15.f;
      prim->m_d.m_toy = true;
      prim->m_d.m_backfacesEnabled = true;
      prim->m_d.m_displayTexture = true;
      prim->m_d.m_objectSpaceNormalMap = true;
      prim->m_d.m_szImage = "prim.png";
      prim->m_d.m_szMaterial = "primMat";
      prim->m_d.m_szPhysicsMaterial = "physMat";
      prim->m_d.m_visible = false;
      prim->m_d.m_collidable = false;
      prim->m_d.m_hitEvent = true;
      prim->m_d.m_reflectionEnabled = false;
      table->AddPart(prim);
      prim->Release();

      const InMemStream saved = SavePartToStream(prim);

      Primitive* const copy = Primitive::COMCreate();
      LoadPartFromStream(copy, saved);

      CHECK(copy->GetName() == "Prim1");
      CHECK(copy->m_d.m_Sides == 6);
      CHECK(copy->m_d.m_vPosition.x == 100.f);
      CHECK(copy->m_d.m_vPosition.y == 200.f);
      CHECK(copy->m_d.m_vPosition.z == 10.f);
      CHECK(copy->m_d.m_vSize.x == 120.f);
      CHECK(copy->m_d.m_vSize.y == 130.f);
      CHECK(copy->m_d.m_vSize.z == 140.f);
      for (int i = 0; i < 9; i++)
         CHECK(copy->m_d.m_aRotAndTra[i] == static_cast<float>(i) * 0.5f);
      CHECK(copy->m_d.m_szNormalMap == "normal.png");
      CHECK(copy->m_d.m_SideColor == RGB(1, 2, 3));
      CHECK(copy->m_d.m_elasticityFalloff == 0.11f);
      CHECK(copy->m_d.m_depthBias == 7.f);
      CHECK(copy->m_d.m_edgeFactorUI == 0.3f);
      CHECK(copy->m_d.m_collision_reductionFactor == 0.5f);
      CHECK(copy->m_d.m_disableLightingTop == 0.2f);
      CHECK(copy->m_d.m_disableLightingBelow == 0.8f);
      CHECK(copy->m_d.m_drawTexturesInside == true);
      CHECK(copy->m_d.m_staticRendering == true);
      CHECK(copy->m_d.m_useDepthMask == false);
      CHECK(copy->m_d.m_addBlend == true);
      CHECK(copy->m_d.m_color == RGB(9, 8, 7));
      CHECK(copy->m_d.m_alpha == 0.5f);
      CHECK(copy->m_d.m_szLightmap == "lm");
      CHECK(copy->m_d.m_stateSrcLink == "ctrl://vpx/state?group=1&name=lm");
      CHECK(copy->m_d.m_szReflectionProbe == "reflProbe");
      CHECK(copy->m_d.m_reflectionStrength == 0.6f);
      CHECK(copy->m_d.m_szRefractionProbe == "refrProbe");
      CHECK(copy->m_d.m_refractionThickness == 15.f);
      CHECK(copy->m_d.m_toy == true);
      CHECK(copy->m_d.m_backfacesEnabled == true);
      CHECK(copy->m_d.m_displayTexture == true);
      CHECK(copy->m_d.m_objectSpaceNormalMap == true);
      CHECK(copy->m_d.m_szImage == "prim.png");
      CHECK(copy->m_d.m_szMaterial == "primMat");
      CHECK(copy->m_d.m_szPhysicsMaterial == "physMat");
      CHECK(copy->m_d.m_visible == false);
      CHECK(copy->m_d.m_collidable == false);
      CHECK(copy->m_d.m_hitEvent == true);
      CHECK(copy->m_d.m_reflectionEnabled == false);

      CHECK(StreamsEqual(saved, SavePartToStream(copy)));

      copy->Release();
   }

   SUBCASE("CopyForPlay preserves the serialized state")
   {
      Primitive* const prim = Primitive::COMCreate();
      prim->Init(50.f, 60.f, false);
      prim->SetName("Prim2");
      prim->put_Sides(8);
      table->AddPart(prim);
      prim->Release();

      Primitive* const liveCopy = prim->CopyForPlay();
      CHECK(StreamsEqual(SavePartToStream(prim), SavePartToStream(liveCopy)));
      liveCopy->Release();
   }

   SUBCASE("builtin mesh generation")
   {
      Primitive* const prim = Primitive::COMCreate();
      prim->Init(0.f, 0.f, false);
      prim->SetName("Prim3");
      table->AddPart(prim);
      prim->Release();

      // Init builds the built-in mesh: an N-sided cylinder made of 4*N+2 vertices
      // (2 face centers + N top rim + N bottom rim + 2N side ring)
      const int sides = prim->m_d.m_Sides;
      REQUIRE(prim->m_mesh.m_vertices.size() == static_cast<size_t>(4 * sides + 2));
      // First vertex is the top face center
      CHECK(prim->m_mesh.m_vertices[0].x == 0.f);
      CHECK(prim->m_mesh.m_vertices[0].y == 0.f);
      CHECK(prim->m_mesh.m_vertices[0].z == 0.5f);
      CHECK(prim->m_mesh.m_vertices[0].nz == 1.f);
      // Second center vertex is the bottom face center
      CHECK(prim->m_mesh.m_vertices[sides + 1].z == -0.5f);
      CHECK(prim->m_mesh.m_vertices[sides + 1].nz == -1.f);
      // All top rim vertices sit at z=+0.5
      for (int i = 1; i <= sides; i++)
         CHECK(prim->m_mesh.m_vertices[i].z == 0.5f);

      // Changing the side count regenerates the built-in mesh through the COM property
      int newSides = 0;
      CHECK(prim->put_Sides(sides == 4 ? 8 : 4) == S_OK);
      CHECK(prim->get_Sides(&newSides) == S_OK);
      CHECK(newSides == (sides == 4 ? 8 : 4));
   }

   SUBCASE("OBJ export/import with a non-ASCII file name")
   {
      Primitive* const prim = Primitive::COMCreate();
      prim->Init(0.f, 0.f, false);
      prim->SetName("Prim5");
      table->AddPart(prim);
      prim->Release();

      // Characters outside Windows-1252 check that no legacy ANSI API is used on the way
      const std::filesystem::path objPath = GetTestTmpDir() / PathFromUTF8("Mesh \xD0\x96\xE2\x98\x85.obj"s);
      prim->m_mesh.SaveWavefrontObj(objPath, "Prim5"s, MeshUnits::VPUnits);
      CHECK(FileExists(objPath));
      CHECK(FileExists(std::filesystem::path(objPath).replace_extension(".mtl")));

      Mesh loaded;
      REQUIRE(loaded.LoadWavefrontObj(objPath, MeshUnits::VPUnits));
      CHECK(loaded.NumVertices() > 0); // Vertices are merged on import, so only the triangle count is kept exactly
      CHECK(loaded.NumIndices() == prim->m_mesh.NumIndices());

      std::error_code ec;
      std::filesystem::remove(objPath, ec);
      std::filesystem::remove(std::filesystem::path(objPath).replace_extension(".mtl"), ec);

      // A file that can not be written fails the export (it used to write through a null file handle)
      CHECK_FALSE(prim->m_mesh.SaveWavefrontObj(GetTestTmpDir() / "missing_folder" / "mesh.obj", "Prim5"s, MeshUnits::VPUnits));
   }

   SUBCASE("meter OBJ import resets the scale of a built-in shape, and preserves the scale of an imported mesh")
   {
      Primitive* const prim = Primitive::COMCreate();
      prim->Init(0.f, 0.f, false);
      prim->SetName("Prim6");
      table->AddPart(prim);
      prim->Release();

      // Replacing the built-in shape: the real size mesh must not be scaled by the default primitive scale
      const std::filesystem::path objPath = GetTestTmpDir() / "scaled-mesh.obj";
      REQUIRE(prim->m_mesh.SaveWavefrontObj(objPath, "Prim6"s, MeshUnits::Meters));
      CHECK(prim->m_d.m_vSize.x != 1.f);
      REQUIRE(prim->LoadMesh(objPath, MeshUnits::Meters, false, false, false, false, false));
      CHECK(prim->m_d.m_use3DMesh);
      CHECK(prim->m_d.m_vSize.x == 1.f);
      CHECK(prim->m_d.m_vSize.y == 1.f);
      CHECK(prim->m_d.m_vSize.z == 1.f);

      // Replacing an imported mesh: export/import round-trip keeps the scale
      prim->m_d.m_vSize = Vertex3Ds(100.f, 80.f, 60.f);
      REQUIRE(prim->m_mesh.SaveWavefrontObj(objPath, "Prim6"s, MeshUnits::Meters));
      REQUIRE(prim->LoadMesh(objPath, MeshUnits::Meters, false, false, false, false, false));
      CHECK(prim->m_d.m_vSize.x == 100.f);
      CHECK(prim->m_d.m_vSize.y == 80.f);
      CHECK(prim->m_d.m_vSize.z == 60.f);

      std::error_code ec;
      std::filesystem::remove(objPath, ec);
      std::filesystem::remove(std::filesystem::path(objPath).replace_extension(".mtl"), ec);
   }

   SUBCASE("load bounds embedded mesh counts")
   {
      // Crafted stream: the vertex count shrinks after the vertex blob was loaded,
      // so the M3AX decompression buffer must follow the claimed count and not the
      // already loaded mesh size (pre-fix: uncompress() overflowed the frame buffer)
      InMemStream stream;
      {
         const ItemTypeEnum type = eItemPrimitive;
         stream.Write(&type, sizeof(int));
         BiffWriter writer(&stream, nullptr);
         writer.WriteInt(FID(M3VN), 64);
         vector<Vertex3D_NoTex2> verts(64);
         writer.WriteRaw(FID(M3DX), verts.data(), (int)(sizeof(Vertex3D_NoTex2) * verts.size()));
         writer.WriteInt(FID(M3VN), 1);
         vector<Mesh::VertData> frame(64);
         mz_ulong clen = compressBound((mz_ulong)(sizeof(Mesh::VertData) * frame.size()));
         vector<mz_uint8> compressed(clen);
         REQUIRE(compress2(compressed.data(), &clen, (const unsigned char*)frame.data(), (mz_ulong)(sizeof(Mesh::VertData) * frame.size()), MZ_BEST_COMPRESSION) == Z_OK);
         writer.WriteInt(FID(M3AY), (int)clen);
         writer.WriteRaw(FID(M3AX), compressed.data(), (int)clen);
         writer.EndObject();
      }

      Primitive* const prim = Primitive::COMCreate();
      LoadPartFromStream(prim, stream);
      REQUIRE(prim->m_mesh.m_animationFrames.size() == 1);
      CHECK(prim->m_mesh.m_animationFrames[0].m_frameVerts.size() == 1);
      prim->Release();
   }

   SUBCASE("editor transforms")
   {
      Primitive* const prim = Primitive::COMCreate();
      prim->Init(10.f, 20.f, false);
      prim->SetName("Prim4");
      table->AddPart(prim);
      prim->Release();

      CHECK(prim->GetCenter().x == 10.f);
      CHECK(prim->GetCenter().y == 20.f);
      prim->Translate(Vertex2D(2.f, -4.f));
      CHECK(prim->GetCenter().x == 12.f);
      CHECK(prim->GetCenter().y == 16.f);
   }

   table->Release();
}

TEST_CASE("Primitive animation import takes the numbered files in frame order")
{
   const std::filesystem::path folder = GetTestTmpDir() / "obj-frames";
   std::filesystem::create_directories(folder);
   const auto addObj = [&folder](const string& name, const int x)
   {
      std::ofstream obj(folder / name);
      obj << "v " << x << " 0 0\nv 0 1 0\nv 0 0 1\nvt 0 0\nvn 0 0 1\nf 1/1/1 2/1/1 3/1/1\n";
   };
   addObj("bar_1.obj", 1);
   addObj("bar_2.obj", 2);
   addObj("bar_10.obj", 10);
   addObj("bar_top.obj", 99); // Not a frame

   Mesh mesh;
   REQUIRE(mesh.LoadWavefrontObj(folder / "bar_1.obj", MeshUnits::VPUnits));
   CHECK(mesh.LoadAnimation(folder / "bar_1.obj", MeshUnits::VPUnits));
   REQUIRE(mesh.m_animationFrames.size() == 3);
   constexpr float expected[] = { 1.f, 2.f, 10.f };
   for (int i = 0; i < 3; i++)
   {
      float maxX = 0.f;
      for (const auto& v : mesh.m_animationFrames[i].m_frameVerts)
         maxX = max(maxX, fabsf(v.x));
      CHECK(maxX == doctest::Approx(expected[i]));
   }

   // A name without a frame number is not a sequence
   Mesh top;
   REQUIRE(top.LoadWavefrontObj(folder / "bar_top.obj", MeshUnits::VPUnits));
   CHECK_FALSE(top.LoadAnimation(folder / "bar_top.obj", MeshUnits::VPUnits));

   std::filesystem::remove_all(folder);
}
