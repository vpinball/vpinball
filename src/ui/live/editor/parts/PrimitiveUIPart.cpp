#include "core/stdafx.h"
#include "PrimitiveUIPart.h"

#include "../BlueprintRenderContext.h"
#include "core/extern.h"
#include "core/player.h"
#include "ui/live/FileDialog.h"
#include "ui/live/ImGuiHelpers.h"
#include "math/matrix.h"
#include "utils/color.h"


namespace VPX::EditorUI
{

PrimitiveUIPart::PrimitiveUIPart(Primitive* primitive)
   : EditableUIPart(primitive, { &Data::m_visible })
{
}

PrimitiveUIPart::TransformMask PrimitiveUIPart::GetTransform(Matrix3D& transform)
{
   const Matrix3D Smatrix = Matrix3D::MatrixScale(m_part->m_d.m_vSize.x, m_part->m_d.m_vSize.y, m_part->m_d.m_vSize.z);
   const Matrix3D Tmatrix = Matrix3D::MatrixTranslate(m_part->m_d.m_vPosition);
   const Matrix3D Rmatrix = (Matrix3D::MatrixRotateZ(ANGTORAD(m_part->m_d.m_aRotAndTra[2])) //
                               * Matrix3D::MatrixRotateY(ANGTORAD(m_part->m_d.m_aRotAndTra[1]))) //
      * Matrix3D::MatrixRotateX(ANGTORAD(m_part->m_d.m_aRotAndTra[0]));
   transform = (Smatrix * Rmatrix) * Tmatrix; // fullMatrix = Scale * Rotate * Translate
   return TM_TRSAny;
}

void PrimitiveUIPart::SetTransform(const vec3& pos, const vec3& scale, const vec3& rot)
{
   m_part->m_d.m_vPosition = pos;
   m_part->m_d.m_aRotAndTra[0] = rot.x;
   m_part->m_d.m_aRotAndTra[1] = rot.y;
   m_part->m_d.m_aRotAndTra[2] = rot.z;
   m_part->m_d.m_vSize = scale;
}

void PrimitiveUIPart::RenderOverlay(const EditorRenderContext& ctx)
{
   ctx.DrawWireframe(m_part);
}

void PrimitiveUIPart::RenderBlueprint(const BlueprintRenderContext& ctx)
{
   if (ctx.GetPass() == BlueprintRenderContext::Pass::Fill)
      return;

   m_part->RecalculateMatrices();
   m_part->TransformVertices();

   ctx.SetLineColor(RGB(0, 0, 0), false, 1);
   ctx.SetObject(this);
   if (!m_part->m_d.m_displayTexture)
   {
      vector<Vertex2D> edges, polyline;
      m_part->GetEditorWireframe(edges, polyline);
      if (!edges.empty())
         ctx.Lines(edges.data(), (int)(edges.size() / 2));
      if (!polyline.empty())
         ctx.Polyline(polyline.data(), (int)polyline.size());
   }

   // draw center marker
   ctx.SetLineColor(RGB(128, 128, 128), false, 1);
   ctx.Line(m_part->m_d.m_vPosition.x - 10.0f, m_part->m_d.m_vPosition.y, m_part->m_d.m_vPosition.x + 10.0f, m_part->m_d.m_vPosition.y);
   ctx.Line(m_part->m_d.m_vPosition.x, m_part->m_d.m_vPosition.y - 10.0f, m_part->m_d.m_vPosition.x, m_part->m_d.m_vPosition.y + 10.0f);

   if (m_part->m_d.m_displayTexture)
   {
      Texture* const ppi = m_part->m_ptable->GetImage(m_part->m_d.m_szImage);
      if (ppi)
      {
         vector<Vertex2D> triangles;
         m_part->GetEditorTriangles(triangles);
         vector<RenderVertex> vvertex;
         vvertex.reserve(triangles.size());
         for (const Vertex2D& v : triangles)
         {
            RenderVertex rv;
            rv.x = v.x;
            rv.y = v.y;
            vvertex.push_back(rv);
         }
         ctx.TrianglesImage(vvertex, ppi, m_part->m_ptable->m_left, m_part->m_ptable->m_top, m_part->m_ptable->m_right, m_part->m_ptable->m_bottom);
      }
   }
}

void PrimitiveUIPart::UpdatePropertyPane(PropertyPane& props)
{
   props.EditableHeader("Primitive"s, m_part);

   // Apply asynchronous mesh file dialog results
   if (m_pendingMeshImport && !m_pendingMeshImport->empty())
   {
      // A file was selected: reset the options to their defaults and show the import option dialog
      m_meshImportFileName = *m_pendingMeshImport;
      m_pendingMeshImport = nullptr;
      m_meshUnitsMeters = false;
      m_meshImportAbsolutePosition = false;
      m_meshImportCenterMesh = false;
      m_meshImportMaterial = false;
      m_meshImportAnimation = false;
      m_meshImportNoForsyth = false;
      m_meshImportFailed = false;
      ImGui::OpenPopup("Wavefront OBJ Importer");
   }
   if (m_pendingMeshExport && !m_pendingMeshExport->empty())
   {
      // A file was selected: reset the options to their defaults and show the export option dialog
      std::filesystem::path file = PathFromUTF8(*m_pendingMeshExport);
      if (lowerCase(PathToUTF8(file.extension())) != ".obj"s)
         file += ".obj";
      m_meshExportFileName = PathToUTF8(file);
      m_pendingMeshExport = nullptr;
      m_meshUnitsMeters = false;
      m_meshExportFailed = false;
      ImGui::OpenPopup("Wavefront OBJ Exporter");
   }

   // Import option dialog (same options as the WinUI 'Wavefront OBJ Importer' dialog)
   if (!m_meshImportFileName.empty())
   {
      if (const MenuPopupPadding menuPad; ImGui::BeginPopupModal("Wavefront OBJ Importer", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
      {
         ImGui::TextWrapped("%s", m_meshImportFileName.c_str());
         ImGui::Spacing();
         UpdateMeshUnitsUI();
         ImGui::SeparatorText("Options");
         ImGui::Columns(2, nullptr, true);
         ImGui::Checkbox("Center mesh to its midpoint", &m_meshImportCenterMesh);
         int position = m_meshImportAbsolutePosition ? 1 : 0;
         ImGui::RadioButton("Place at primitive's position", &position, 0);
         ImGui::RadioButton("Place at mesh's absolute position (use mesh's midpoint)", &position, 1);
         m_meshImportAbsolutePosition = position != 0;
         ImGui::NextColumn();
         ImGui::Checkbox("Import mesh's material", &m_meshImportMaterial);
         ImGui::Checkbox("Import Animation Sequence", &m_meshImportAnimation);
         ImGui::Checkbox("Do not reorder/optimize data", &m_meshImportNoForsyth);
         ImGui::Columns(1);
         if (m_meshImportFailed)
            ImGui::TextColored(ImVec4(1.f, 0.2f, 0.2f, 1.f), "Failed to import file!");
         ImGui::Separator();
         if (ImGui::Button("Import"))
         {
            const std::filesystem::path meshPath = PathFromUTF8(m_meshImportFileName); // The dialog and the table use UTF-8
            m_part->m_d.m_meshFileName = PathToUTF8(meshPath.filename());
            m_meshImportFailed = !m_part->LoadMesh(meshPath, m_meshUnitsMeters ? MeshUnits::Meters : MeshUnits::VPUnits, m_meshImportAbsolutePosition, m_meshImportCenterMesh,
               m_meshImportMaterial, m_meshImportAnimation, !m_meshImportNoForsyth);
            if (!m_meshImportFailed)
            {
               m_meshImportFileName.clear();
               ImGui::CloseCurrentPopup();
            }
         }
         ImGui::SameLine();
         if (ImGui::Button("Cancel"))
         {
            m_meshImportFileName.clear();
            ImGui::CloseCurrentPopup();
         }
         ImGui::EndPopup();
      }
      else
         m_meshImportFileName.clear();
   }

   // Export option dialog (same options as the WinUI 'Wavefront OBJ Exporter' dialog)
   if (!m_meshExportFileName.empty())
   {
      if (const MenuPopupPadding menuPad; ImGui::BeginPopupModal("Wavefront OBJ Exporter", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
      {
         ImGui::TextWrapped("%s", m_meshExportFileName.c_str());
         ImGui::Spacing();
         UpdateMeshUnitsUI();
         if (m_meshExportFailed)
            ImGui::TextColored(ImVec4(1.f, 0.2f, 0.2f, 1.f), "Failed to export file!");
         ImGui::Separator();
         if (ImGui::Button("Export"))
         {
            m_meshExportFailed = !m_part->m_mesh.SaveWavefrontObj(
               PathFromUTF8(m_meshExportFileName), m_part->m_d.m_use3DMesh ? m_part->m_name : "Primitive"s, m_meshUnitsMeters ? MeshUnits::Meters : MeshUnits::VPUnits);
            if (!m_meshExportFailed)
            {
               m_meshExportFileName.clear();
               ImGui::CloseCurrentPopup();
            }
         }
         ImGui::SameLine();
         if (ImGui::Button("Cancel"))
         {
            m_meshExportFileName.clear();
            ImGui::CloseCurrentPopup();
         }
         ImGui::EndPopup();
      }
      else
         m_meshExportFileName.clear();
   }

   if (props.BeginSection("Visuals"s))
   {
      props.Separator("Geometry"s);
      if (ImGui::Button("Import Mesh"))
         ImportMesh();
      ImGui::SameLine();
      ImGui::BeginDisabled(!props.GetEditedPart<Primitive>(m_part)->m_d.m_use3DMesh);
      if (ImGui::Button("Export Mesh"))
         ExportMesh();
      ImGui::EndDisabled();
      if (props.GetEditedPart<Primitive>(m_part)->m_d.m_use3DMesh)
      {
         ImGui::BeginDisabled();
         props.InputString<Primitive>(
            m_part, "Mesh File"s, //
            [](const Primitive* primitive) { return primitive->m_d.m_meshFileName; }, //
            [](Primitive*, const string&) {});
         ImGui::EndDisabled();
      }
      else
      {
         props.InputInt<Primitive>(
            m_part, "Sides"s, //
            [](const Primitive* primitive) { return primitive->m_d.m_Sides; }, //
            [](Primitive* primitive, int v) { primitive->SetSides(v); });
         props.Checkbox<Primitive>(
            m_part, "Draw Textures Inside"s, //
            [](const Primitive* primitive) { return primitive->m_d.m_drawTexturesInside; }, //
            [](Primitive* primitive, bool v) { primitive->m_d.m_drawTexturesInside = v; }, "Render the image on the inside faces of the primitive");
      }
      props.InputFloat<Primitive>(
         m_part, "Editor Detail"s, //
         [](const Primitive* primitive) { return primitive->m_d.m_edgeFactorUI; }, //
         [](Primitive* primitive, float v) { primitive->m_d.m_edgeFactorUI = v; }, PropertyPane::Unit::None, 2,
         "Mesh edge detail drawn in the blueprint view (lower values draw fewer edges)");

      props.Separator("Render Options"s);
      props.Checkbox<Primitive>(
         m_part, "Visible"s, //
         [this](const Primitive* primitive) { return GetVisibility(primitive); }, //
         [this](Primitive* primitive, bool v) { SetVisibility(primitive, v); });
      props.Checkbox<Primitive>(
         m_part, "Static Rendering"s, //
         [](const Primitive* primitive) { return primitive->m_d.m_staticRendering; }, //
         [](Primitive* primitive, bool v) { primitive->m_d.m_staticRendering = v; }, "Bake this part into the static prerender pass (faster, but it cannot move or change at runtime)");
      props.Checkbox<Primitive>(
         m_part, "Reflection Enabled"s, //
         [](const Primitive* primitive) { return primitive->m_d.m_reflectionEnabled; }, //
         [](Primitive* primitive, bool v) { primitive->m_d.m_reflectionEnabled = v; }, "Render this part in the table's reflections");
      props.InputFloat<Primitive>(
         m_part, "Depth Bias"s, //
         [](const Primitive* primitive) { return primitive->m_d.m_depthBias; }, //
         [](Primitive* primitive, float v) { primitive->m_d.m_depthBias = v; }, PropertyPane::Unit::None, 0,
         "Depth offset applied at render time to fix flickering between overlapping parts");
      props.Checkbox<Primitive>(
         m_part, "Depth Mask"s, //
         [](const Primitive* primitive) { return primitive->m_d.m_useDepthMask; }, //
         [](Primitive* primitive, bool v) { primitive->m_d.m_useDepthMask = v; },
         "Write this part to the depth buffer (off lets parts behind it show through, for hollow or transparent meshes)");
      props.Checkbox<Primitive>(
         m_part, "Render Backfaces"s, //
         [](const Primitive* primitive) { return primitive->m_d.m_backfacesEnabled; }, //
         [](Primitive* primitive, bool v) { primitive->m_d.m_backfacesEnabled = v; }, "Draw the back faces of the mesh as well as the front ones");
      props.Checkbox<Primitive>(
         m_part, "Additive Blend"s, //
         [](const Primitive* primitive) { return primitive->m_d.m_addBlend; }, //
         [](Primitive* primitive, bool v) { primitive->m_d.m_addBlend = v; }, "Add this part's light over the scene instead of drawing it opaque");
      props.LightmapCombo<Primitive>(
         m_part, "Lightmap"s, //
         [](const Primitive* primitive) { return primitive->m_d.m_szLightmap; }, //
         [](Primitive* primitive, const string& v) { primitive->m_d.m_szLightmap = v; }, "Use this light's illumination as the part's baked lighting");
      props.InputResURI<Primitive>(
         m_part, "State Link"s, //
         [](const Primitive* primitive) { return primitive->m_d.m_stateSrcLink; }, //
         [](Primitive* primitive, const string& v) { primitive->m_d.m_stateSrcLink = v; }, ResURIKind::State,
         "URI linking this part's state to a shared state source (plugin or external controller)", DisplayFamily::Any, -1, false, -1);

      props.Separator("Material"s);
      if (props.GetEditedPart<Primitive>(m_part)->IsPlayfield())
      {
         // The playfield mesh's material and image are overridden by the table's playfield definition
         props.MaterialCombo<Primitive>(
            m_part, "Material"s, //
            [](const Primitive* primitive) { return primitive->m_ptable->m_playfieldMaterial; }, //
            [](Primitive* primitive, const string& v) { primitive->m_ptable->m_playfieldMaterial = v; });
         props.ImageCombo<Primitive>(
            m_part, "Image"s, //
            [](const Primitive* primitive) { return primitive->m_ptable->m_image; }, //
            [](Primitive* primitive, const string& v) { primitive->m_ptable->m_image = v; });
         ImGui::BeginDisabled(m_part->m_ptable->m_image.empty());
         props.Checkbox<Primitive>(
            m_part, "Show in Editor"s, //
            [](const Primitive* primitive) { return primitive->m_ptable->m_winEditorBackdrop; }, //
            [](Primitive* primitive, bool v) { primitive->m_ptable->m_winEditorBackdrop = v; });
         ImGui::EndDisabled();
         // The implicit playfield mesh does not support normal mapping
         ImGui::BeginDisabled(m_part == g_pplayer->m_implicitPlayfieldMesh);
         props.MaterialVisuals(m_part, {}, nullptr, {}, nullptr, nullptr, &Data::m_szNormalMap, &Data::m_objectSpaceNormalMap);
         ImGui::EndDisabled();
      }
      else
         props.MaterialVisuals(m_part, "Material"s, &Data::m_szMaterial, "Image"s, &Data::m_szImage, &Data::m_displayTexture, &Data::m_szNormalMap, &Data::m_objectSpaceNormalMap);
      props.InputFloat<Primitive>(
         m_part, "Disable Spot Lights"s, //
         [](const Primitive* primitive) { return primitive->m_d.m_disableLightingTop; }, //
         [](Primitive* primitive, float v) { primitive->m_d.m_disableLightingTop = v; }, PropertyPane::Unit::None, 3,
         "Reduce the effect of dynamic light sources on the top of this part (0 = fully lit)");
      props.InputFloat<Primitive>(
         m_part, "Translucency"s, //
         [](const Primitive* primitive) { return primitive->m_d.m_disableLightingBelow; }, //
         [](Primitive* primitive, float v) { primitive->m_d.m_disableLightingBelow = v; }, PropertyPane::Unit::None, 3, "Let light pass through the part from below, faking translucency");
      props.InputFloat<Primitive>(
         m_part, "Modulate Opacity"s, //
         [](const Primitive* primitive) { return primitive->m_d.m_alpha; }, //
         [](Primitive* primitive, float v) { primitive->m_d.m_alpha = v; }, PropertyPane::Unit::None, 3, "Scale the part's opacity on top of the image's alpha");
      props.InputRGB<Primitive>(
         m_part, "Modulate Color"s, //
         [](const Primitive* primitive) { return convertColor(primitive->m_d.m_color); }, //
         [](Primitive* primitive, const vec3& v) { primitive->m_d.m_color = convertColorRGB(v); }, "Color multiplied with the part's image and material");

      props.Separator("Reflections");
      props.RenderProbeCombo<Primitive>(
         m_part, "Reflection Probe"s, //
         [](const Primitive* primitive) { return primitive->m_d.m_szReflectionProbe; }, //
         [](Primitive* primitive, const string& v) { primitive->m_d.m_szReflectionProbe = v; }, RenderProbe::PLANE_REFLECTION, "Render probe providing this part's reflection image");
      props.InputFloat<Primitive>(
         m_part, "Reflection Strength"s, //
         [](const Primitive* primitive) { return primitive->IsPlayfield() ? primitive->m_ptable->m_playfieldReflectionStrength : primitive->m_d.m_reflectionStrength; }, //
         [](Primitive* primitive, float v)
         {
            if (primitive->IsPlayfield())
               primitive->m_ptable->m_playfieldReflectionStrength = v;
            else
               primitive->m_d.m_reflectionStrength = v;
         },
         PropertyPane::Unit::None, 3);

      props.Separator("Refractions"s);
      props.RenderProbeCombo<Primitive>(
         m_part, "Refraction Probe"s, //
         [](const Primitive* primitive) { return primitive->m_d.m_szRefractionProbe; }, //
         [](Primitive* primitive, const string& v) { primitive->m_d.m_szRefractionProbe = v; }, RenderProbe::SCREEN_SPACE_TRANSPARENCY,
         "Render probe providing the image seen through this part");
      props.InputFloat<Primitive>(
         m_part, "Refraction Thickness"s, //
         [](const Primitive* primitive) { return primitive->m_d.m_refractionThickness; }, //
         [](Primitive* primitive, float v) { primitive->m_d.m_refractionThickness = v; }, PropertyPane::Unit::None, 3, "Simulated thickness used to refract light through this part");

      props.EndSection();
   }

   if (props.BeginSection("Position"s))
   {
      props.Separator("Position, Rotation & Size"s);
      props.InputFloat3<Primitive>(
         m_part, "Position"s, //
         [](const Primitive* primitive) { return primitive->m_d.m_vPosition; }, //
         [](Primitive* primitive, const vec3& v) { primitive->m_d.m_vPosition = v; }, PropertyPane::Unit::VPLength, 1);
      props.InputFloat3<Primitive>(
         m_part, "Orientation"s, //
         [](const Primitive* primitive) { return vec3(primitive->m_d.m_aRotAndTra[0], primitive->m_d.m_aRotAndTra[1], primitive->m_d.m_aRotAndTra[2]); }, //
         [](Primitive* primitive, const vec3& v) { 
            primitive->m_d.m_aRotAndTra[0] = v.x; 
            primitive->m_d.m_aRotAndTra[1] = v.y;
            primitive->m_d.m_aRotAndTra[2] = v.z;
         },
         PropertyPane::Unit::Degree, 2);
      props.InputFloat3<Primitive>(
         m_part, "Scale"s, //
         [](const Primitive* primitive) { return primitive->m_d.m_vSize; }, //
         [](Primitive* primitive, const vec3& v) { primitive->m_d.m_vSize = v; }, PropertyPane::Unit::PercentX100, 2);

      props.Separator("Additional Transform"s);
      props.InputFloat3<Primitive>(
         m_part, "Translation"s, //
         [](const Primitive* primitive) { return vec3(primitive->m_d.m_aRotAndTra[3], primitive->m_d.m_aRotAndTra[4], primitive->m_d.m_aRotAndTra[5]); }, //
         [](Primitive* primitive, const vec3& v)
         {
            primitive->m_d.m_aRotAndTra[3] = v.x;
            primitive->m_d.m_aRotAndTra[4] = v.y;
            primitive->m_d.m_aRotAndTra[5] = v.z;
         },
         PropertyPane::Unit::VPLength, 1, "Additional offset applied after the base transform (can be animated by script without changing Position)");
      props.InputFloat3<Primitive>(
         m_part, "Rotation"s, //
         [](const Primitive* primitive) { return vec3(primitive->m_d.m_aRotAndTra[6], primitive->m_d.m_aRotAndTra[7], primitive->m_d.m_aRotAndTra[8]); }, //
         [](Primitive* primitive, const vec3& v)
         {
            primitive->m_d.m_aRotAndTra[6] = v.x;
            primitive->m_d.m_aRotAndTra[7] = v.y;
            primitive->m_d.m_aRotAndTra[8] = v.z;
         },
         PropertyPane::Unit::Degree, 2, "Additional rotation applied on top of the base orientation");
      props.EndSection();
   }

   if (props.BeginSection("Physics"s))
   {
      props.Checkbox<Primitive>(
         m_part, "Has Hit Event"s, //
         [](const Primitive* primitive) { return primitive->m_d.m_hitEvent; }, //
         [](Primitive* primitive, bool v) { primitive->m_d.m_hitEvent = v; }, "Fire a Hit event to the script when the ball hits this part");
      props.InputFloat<Primitive>(
         m_part, "Hit Threshold"s, //
         [](const Primitive* primitive) { return primitive->m_d.m_threshold; }, //
         [](Primitive* primitive, float v) { primitive->m_d.m_threshold = v; }, PropertyPane::Unit::None, 3, "Minimum ball speed needed to trigger this part's hit event");
      props.MaterialCombo<Primitive>(
         m_part, "Physics Material"s, //
         [](const Primitive* primitive) { return primitive->m_d.m_szPhysicsMaterial; }, //
         [](Primitive* primitive, const string& v) { primitive->m_d.m_szPhysicsMaterial = v; }, "Material preset used for this part's physics values");
      props.Checkbox<Primitive>(
         m_part, "Overwrite Material"s, //
         [](const Primitive* surf) { return surf->m_d.m_overwritePhysics; }, //
         [](Primitive* surf, bool v) { surf->m_d.m_overwritePhysics = v; }, "Use the fields below instead of the physics material's values");
      props.InputFloat<Primitive>(
         m_part, "Elasticity"s, //
         [](const Primitive* primitive) { return primitive->m_d.m_elasticity; }, //
         [](Primitive* primitive, float v) { primitive->m_d.m_elasticity = v; }, PropertyPane::Unit::None, 3);
      props.InputFloat<Primitive>(
         m_part, "Elasticity Falloff"s, //
         [](const Primitive* primitive) { return primitive->m_d.m_elasticityFalloff; }, //
         [](Primitive* primitive, float v) { primitive->m_d.m_elasticityFalloff = v; }, PropertyPane::Unit::None, 3, "Reduce elasticity for faster impacts, as real rubber (0 = constant elasticity, 1 = halved at 1 m/s)");
      props.InputFloat<Primitive>(
         m_part, "Friction"s, //
         [](const Primitive* primitive) { return primitive->m_d.m_friction; }, //
         [](Primitive* primitive, float v) { primitive->m_d.m_friction = max(v, 0.f); }, PropertyPane::Unit::None, 3);
      props.InputFloat<Primitive>(
         m_part, "Scatter Angle"s, //
         [](const Primitive* primitive) { return primitive->m_d.m_scatter; }, //
         [](Primitive* primitive, float v) { primitive->m_d.m_scatter = v; }, PropertyPane::Unit::None, 3, "Random angle added to the ball's bounce direction");
      props.Checkbox<Primitive>(
         m_part, "Collidable"s, //
         [](const Primitive* surf) { return surf->m_d.m_collidable; }, //
         [](Primitive* surf, bool v) { surf->m_d.m_collidable = v; });
      props.Checkbox<Primitive>(
         m_part, "Toy (never collidable)"s, //
         [](const Primitive* surf) { return surf->m_d.m_toy; }, //
         [](Primitive* surf, bool v) { surf->m_d.m_toy = v; });
      props.InputFloat<Primitive>(
         m_part, "Reduction Factor"s, //
         [](const Primitive* primitive) { return primitive->m_d.m_collision_reductionFactor; }, //
         [](Primitive* primitive, float v) { primitive->m_d.m_collision_reductionFactor = v; }, PropertyPane::Unit::None, 3,
         "Simplify the physics collision mesh (higher = fewer collision points, faster but less accurate)");
      props.EndSection();
   }

   //props.TimerSection(m_part);
}

void PrimitiveUIPart::UpdateMeshUnitsUI()
{
   ImGui::SeparatorText("Units and axes");
   int units = m_meshUnitsMeters ? 1 : 0;
   ImGui::RadioButton("VPUnits (Up -Z, Visual Pinball default)", &units, 0);
   ImGui::Indent();
   ImGui::TextDisabled("Recommended Blender Import/Export Transformations:\nScale 0.00054, Forward -Y, Up -Z");
   ImGui::Unindent();
   ImGui::RadioButton("Meters (Up Y, Blender default)", &units, 1);
   ImGui::Indent();
   ImGui::TextDisabled("Matches Blender's default Import/Export Transformations:\nScale 1.0, Forward -Z, Up Y. Primitive scale is reset to 1 when replacing a built-in shape, else kept.");
   ImGui::Unindent();
   m_meshUnitsMeters = units != 0;
}

void PrimitiveUIPart::ImportMesh()
{
   if (g_pplayer == nullptr || g_pplayer->m_playfieldWnd == nullptr)
      return;
   m_pendingMeshImport = std::make_shared<string>();
   const SDL_DialogFileFilter filters[] = { { "Wavefront obj file", "obj" } };
   ShowOpenFileDialog(
      [](void* userdata, const char* const* filelist, int filter)
      {
         auto* res = static_cast<std::shared_ptr<string>*>(userdata);
         if (filelist != nullptr && filelist[0] != nullptr)
            **res = filelist[0];
         delete res;
      },
      new std::shared_ptr<string>(m_pendingMeshImport), //
      g_pplayer->m_playfieldWnd->GetCore(), filters, 1, nullptr, false);
}

void PrimitiveUIPart::ExportMesh()
{
   if (g_pplayer == nullptr || g_pplayer->m_playfieldWnd == nullptr)
      return;
   m_pendingMeshExport = std::make_shared<string>();
   const SDL_DialogFileFilter filters[] = { { "Wavefront obj file", "obj" } };
   ShowSaveFileDialog(
      [](void* userdata, const char* const* filelist, int filter)
      {
         auto* res = static_cast<std::shared_ptr<string>*>(userdata);
         if (filelist != nullptr && filelist[0] != nullptr)
            **res = filelist[0];
         delete res;
      },
      new std::shared_ptr<string>(m_pendingMeshExport), //
      g_pplayer->m_playfieldWnd->GetCore(), filters, 1, nullptr);
}
}
