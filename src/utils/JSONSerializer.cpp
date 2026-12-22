// license:GPLv3+

#include "core/stdafx.h"

#include "utils/JSONSerializer.h"

#include <miniz/miniz.h>

#include <unordered_set>


///////////////////////////////////////////////////////////////////////////////////////
// Field maps: FID <-> json property name, per node kind

namespace
{

struct FieldDef
{
   int fid;
   const char* name;
};

struct FieldMap
{
   ankerl::unordered_dense::map<int, string> fidToName;
   ankerl::unordered_dense::map<string, int> nameToFid;
   std::vector<string> orderedNames; // Field names in declaration order, used to order the json output
   std::unordered_set<int> repeatable; // Fields made of a repeated list of scalar records
   std::unordered_set<int> ignored; // Fields intentionally unmapped (legacy BIFF-only data), skipped silently
};

// Fields shared by all scene node types (ISelect persisted properties and fields with an identical meaning on every type using them)
static const std::initializer_list<FieldDef> g_sharedPartFields = {
   { FID(PIID), "id" },
   { FID(NAME), "name" },
   { FID(VCEN), "center" },
   { FID(TMON), "timer_enabled" },
   { FID(TMIN), "timer_interval" },
   { FID(LOCK), "ui_locked" },
   { FID(LVIS), "ui_visible" },
   { FID(LAYR), "legacy_layer" },
   { FID(LANR), "named_layer" },
   { FID(GRUP), "part_group" },
   { FID(PNTS), "dragpoints" }, // Legacy empty tag written before drag points (not used anymore but kept for compatibility)
   { FID(DPNT), "dragpoints" },
};

static FieldMap MakePartMap(std::initializer_list<FieldDef> fields, std::initializer_list<int> repeatable = {}, std::initializer_list<int> ignored = {})
{
   FieldMap map;
   const auto add = [&map](const FieldDef& def)
   {
      map.fidToName[def.fid] = def.name;
      map.nameToFid[def.name] = def.fid;
      map.orderedNames.push_back(def.name);
   };
   for (const FieldDef& def : g_sharedPartFields)
      add(def);
   for (const FieldDef& def : fields)
      add(def);
   map.repeatable = repeatable;
   map.ignored = ignored;
   return map;
}

static FieldMap MakeMap(std::initializer_list<FieldDef> fields, std::initializer_list<int> repeatable = {}, std::initializer_list<int> ignored = {})
{
   return MakePartMap(fields, repeatable, ignored); // Same thing, kept for readability of the table below
}

static const ankerl::unordered_dense::map<int, FieldMap>& GetFieldMaps()
{
   static const ankerl::unordered_dense::map<int, FieldMap> maps = []
   {
      ankerl::unordered_dense::map<int, FieldMap> m;

      m[eItemBall] = MakePartMap({
         { FID(BISC), "bulb_intensity_scale" },
         { FID(COLR), "color" },
         { FID(DCMD), "decal_mode" },
         { FID(DIMG), "image_decal" },
         { FID(FREF), "force_reflection" },
         { FID(IMAG), "image" },
         { FID(MASS), "mass" },
         { FID(PFRF), "playfield_reflection_strength" },
         { FID(RADI), "radius" },
         { FID(REEN), "reflection_enabled" },
         { FID(SPHR), "pinball_env_spherical_mapping" },
      });

      m[eItemBumper] = MakePartMap({
         { FID(BAMA), "base_material" },
         { FID(BSCT), "scatter" },
         { FID(BSVS), "base_visible" },
         { FID(BVIS), "all_visible" },
         { FID(CAVI), "cap_visible" },
         { FID(COLI), "collidable" },
         { FID(FORC), "force" },
         { FID(HAHE), "hit_event" },
         { FID(HISC), "height_scale" },
         { FID(MATR), "material" },
         { FID(ORIN), "orientation" },
         { FID(RADI), "radius" },
         { FID(RDLI), "ring_drop_offset" },
         { FID(REEN), "reflection_enabled" },
         { FID(RIMA), "ring_material" },
         { FID(RISP), "ring_speed" },
         { FID(RIVS), "ring_visible" },
         { FID(SKMA), "skirt_material" },
         { FID(SKVS), "skirt_visible" },
         { FID(SURF), "surface" },
         { FID(THRS), "threshold" },
      });

      m[eItemDecal] = MakePartMap({
         { FID(BGLS), "desktop_backdrop" },
         { FID(COLR), "color" },
         { FID(FONT), "font" },
         { FID(HIGH), "height" },
         { FID(IMAG), "image" },
         { FID(MATR), "material" },
         { FID(ROTA), "rotation" },
         { FID(SIZE), "sizing_type" },
         { FID(SURF), "surface" },
         { FID(TEXT), "text" },
         { FID(TYPE), "type" },
         { FID(VERT), "vertical_text" },
         { FID(WDTH), "width" },
      });

      m[eItemDispReel] = MakePartMap({
         { FID(CLRB), "back_color" },
         { FID(FONT), "font" },
         { FID(GIPR), "images_per_grid_row" },
         { FID(HIGH), "height" },
         { FID(IMAG), "image" },
         { FID(MSTP), "motor_steps" },
         { FID(RANG), "digit_range" },
         { FID(RCNT), "reel_count" },
         { FID(RSPC), "reel_spacing" },
         { FID(SOUN), "sound" },
         { FID(TRNS), "transparent" },
         { FID(UGRD), "use_image_grid" },
         { FID(UPTM), "update_interval" },
         { FID(VER1), "v1" },
         { FID(VER2), "v2" },
         { FID(VISI), "visible" },
         { FID(WDTH), "width" },
      });

      m[eItemFlasher] = MakePartMap({
         { FID(ADDB), "add_blend" },
         { FID(ALGN), "alignment" },
         { FID(BGLS), "desktop_backdrop" },
         { FID(COLR), "color" },
         { FID(DSPT), "ui_show_texture" },
         { FID(FALP), "alpha" },
         { FID(FHEI), "height" },
         { FID(FIAM), "filter_amount" },
         { FID(FILT), "filter_type" },
         { FID(FLAX), "flasher_x" },
         { FID(FLAY), "flasher_y" },
         { FID(FLDB), "depth_bias" },
         { FID(FROX), "rotation_x" },
         { FID(FROY), "rotation_y" },
         { FID(FROZ), "rotation_z" },
         { FID(FVIS), "visible" },
         { FID(GAMB), "glass_ambient" },
         { FID(GBOT), "glass_pad_bottom" },
         { FID(GLFT), "glass_pad_left" },
         { FID(GRGH), "glass_roughness" },
         { FID(GRHT), "glass_pad_right" },
         { FID(GTOP), "glass_pad_top" },
         { FID(IDMD), "dmd" },
         { FID(IMAB), "image_b" },
         { FID(IMAG), "image" },
         { FID(LINK), "image_src_link" },
         { FID(LMAP), "lightmap" },
         { FID(MOVA), "modulate_vs_add" },
         { FID(RDMD), "render_mode" },
         { FID(RSTL), "render_style" },
         { FID(SLNK), "state_src_link" },
      });

      m[eItemFlipper] = MakePartMap({
         { FID(ANGE), "end_angle" },
         { FID(ANGS), "start_angle" },
         { FID(BASR), "base_radius" },
         { FID(ELAS), "elasticity" },
         { FID(ELFO), "elasticity_falloff" },
         { FID(ENBL), "enabled" },
         { FID(ENDR), "end_radius" },
         { FID(FHGT), "height" },
         { FID(FLPR), "flipper_radius_max" },
         { FID(FORC), "mass" },
         { FID(FRIC), "friction" },
         { FID(FRMN), "flipper_radius_min" },
         { FID(FRTN), "return" },
         { FID(IMAG), "image" },
         { FID(MATR), "material" },
         { FID(OVRP), "override_physics" },
         { FID(REEN), "reflection_enabled" },
         { FID(RHGF), "rubber_height" },
         { FID(RHGT), "rubber_height_legacy" },
         { FID(RPUP), "ramp_up" },
         { FID(RTHF), "rubber_thickness" },
         { FID(RTHK), "rubber_thickness_legacy" },
         { FID(RUMA), "rubber_material" },
         { FID(RWDF), "rubber_width" },
         { FID(RWDT), "rubber_width_legacy" },
         { FID(SCTR), "scatter" },
         { FID(STRG), "strength" },
         { FID(SURF), "surface" },
         { FID(TDAA), "torque_damping_angle" },
         { FID(TODA), "torque_damping" },
         { FID(VSBL), "visible" },
      });

      m[eItemGate] = MakePartMap({
         { FID(AFRC), "damping" },
         { FID(ELAS), "elasticity" },
         { FID(GAMA), "angle_max" },
         { FID(GAMI), "angle_min" },
         { FID(GATY), "type" },
         { FID(GCOL), "collidable" },
         { FID(GFRC), "friction" },
         { FID(GGFC), "gravity_factor" },
         { FID(GSUP), "show_bracket" },
         { FID(GVSB), "visible" },
         { FID(HGTH), "height" },
         { FID(HISC), "height_scale" },
         { FID(LGTH), "length" },
         { FID(MATR), "material" },
         { FID(REEN), "reflection_enabled" },
         { FID(ROTA), "rotation" },
         { FID(SURF), "surface" },
         { FID(TWWA), "two_way" },
      });

      m[eItemHitTarget] = MakePartMap({
         { FID(CLDR), "collidable" },
         { FID(DILB), "disable_lighting_below" },
         { FID(DILI), "disable_lighting_legacy" },
         { FID(DILT), "disable_lighting_top" },
         { FID(DRSP), "drop_speed" },
         { FID(ELAS), "elasticity" },
         { FID(ELFO), "elasticity_falloff" },
         { FID(HTEV), "hitEvent" },
         { FID(IMAG), "image" },
         { FID(ISDR), "is_dropped" },
         { FID(LEMO), "legacy_mode" },
         { FID(MAPH), "physics_material" },
         { FID(MATR), "material" },
         { FID(OVPH), "overwrite_physics" },
         { FID(PIDB), "depth_bias" },
         { FID(RADE), "raise_delay" },
         { FID(REEN), "reflection_enabled" },
         { FID(RFCT), "friction" },
         { FID(ROTZ), "rot_z" },
         { FID(RSCT), "scatter" },
         { FID(THRS), "threshold" },
         { FID(TRTY), "target_type" },
         { FID(TVIS), "visible" },
         { FID(VPOS), "position" },
         { FID(VSIZ), "size" },
      });

      m[eItemKicker] = MakePartMap({
         { FID(EBLD), "enabled" },
         { FID(FATH), "fall_through" },
         { FID(KHAC), "hit_accuracy" },
         { FID(KHHI), "hit_height" },
         { FID(KORI), "orientation" },
         { FID(KSCT), "scatter" },
         { FID(LEMO), "legacy_mode" },
         { FID(MATR), "material" },
         { FID(RADI), "radius" },
         { FID(SURF), "surface" },
         { FID(TYPE), "type" },
      });

      m[eItemLight] = MakePartMap({
         { FID(BGLS), "desktop_backdrop" },
         { FID(BHHI), "bulb_halo_height" },
         { FID(BINT), "blink_interval" },
         { FID(BMSC), "mesh_radius" },
         { FID(BMVA), "modulate_vs_add" },
         { FID(BPAT), "blink_pattern" },
         { FID(BULT), "bulb_light" },
         { FID(BWTH), "intensity" },
         { FID(COL2), "color2" },
         { FID(COLR), "color" },
         { FID(FADE), "fader" },
         { FID(FAPO), "falloff_power" },
         { FID(FASD), "fade_speed_down" },
         { FID(FASP), "fade_speed_up" },
         { FID(HGHT), "height" },
         { FID(IMG1), "image" },
         { FID(IMMO), "image_mode" },
         { FID(LIDB), "depth_bias" },
         { FID(LINK), "state_src_link" },
         { FID(LTRA), "light_radius" },
         { FID(RADI), "radius" },
         { FID(SHAP), "shape" },
         { FID(SHBM), "show_bulb_mesh" },
         { FID(SHDW), "shadows" },
         { FID(SHRB), "show_reflection_on_ball" },
         { FID(STAT), "state_legacy" },
         { FID(STBM), "static_bulb_mesh" },
         { FID(STTF), "state" },
         { FID(SURF), "surface" },
         { FID(TRMS), "transmission_scale" },
         { FID(VSBL), "visible" },
      });

      m[eItemLightSeq] = MakePartMap({
         { FID(BGLS), "desktop_backdrop" },
         { FID(COLC), "collection" },
         { FID(CTRX), "center_x" },
         { FID(CTRY), "center_y" },
         { FID(UPTM), "update_interval" },
      });

      m[eItemPartGroup] = MakePartMap({
         { FID(PMSK), "player_mode_visibility_mask" },
         { FID(SPRF), "space_reference" },
      });

      m[eItemPlunger] = MakePartMap({
         { FID(ANFR), "anim_frames" },
         { FID(APLG), "auto_plunger" },
         { FID(HIGH), "height" },
         { FID(HPSL), "stroke" },
         { FID(IMAG), "image" },
         { FID(MATR), "material" },
         { FID(MECH), "mech_plunger" },
         { FID(MEST), "mech_strength" },
         { FID(MOMX), "momentum_transfer" },
         { FID(MPRK), "park_position" },
         { FID(PSCV), "scatter_velocity" },
         { FID(REEN), "reflection_enabled" },
         { FID(RNGD), "ring_diam" },
         { FID(RNGG), "ring_gap" },
         { FID(RNGW), "ring_width" },
         { FID(RODD), "rod_diam" },
         { FID(SPDF), "speed_fire" },
         { FID(SPDP), "speed_pull" },
         { FID(SPRD), "spring_diam" },
         { FID(SPRE), "spring_end_loops" },
         { FID(SPRG), "spring_gauge" },
         { FID(SPRL), "spring_loops" },
         { FID(SURF), "surface" },
         { FID(TIPS), "tip_shape" },
         { FID(TYPE), "type" },
         { FID(VSBL), "visible" },
         { FID(WDTH), "width" },
         { FID(ZADJ), "z_adjust" },
      });

      m[eItemPrimitive] = MakePartMap(
         {
            { FID(ADDB), "add_blend" },
            { FID(CLDR), "collidable" },
            { FID(COLR), "color" },
            { FID(CORF), "collision_reduction_factor" },
            { FID(DILB), "disable_lighting_below" },
            { FID(DILI), "disable_lighting_legacy" },
            { FID(DILT), "disable_lighting_top" },
            { FID(DIPT), "display_texture" },
            { FID(DTXI), "draw_textures_inside" },
            { FID(EBFC), "backfaces_enabled" },
            { FID(EFUI), "ui_edge_factor" },
            { FID(ELAS), "elasticity" },
            { FID(ELFO), "elasticity_falloff" },
            { FID(FALP), "alpha" },
            { FID(HTEV), "hitEvent" },
            { FID(IMAG), "image" },
            { FID(ISTO), "toy" },
            { FID(LMAP), "lightmap" },
            { FID(M3DN), "mesh_file" }, // Original mesh file name (informational, the mesh is stored under meshes/)
            { FID(MAPH), "physics_material" },
            { FID(MATR), "material" },
            { FID(NRMA), "normal_map" },
            { FID(OSNM), "object_space_normal_map" },
            { FID(OVPH), "overwrite_physics" },
            { FID(PIDB), "depth_bias" },
            { FID(REEN), "reflection_enabled" },
            { FID(REFL), "reflection_probe" },
            { FID(REFR), "refraction_probe" },
            { FID(RFCT), "friction" },
            { FID(RSCT), "scatter" },
            { FID(RSTR), "reflection_strength" },
            { FID(RTHI), "refraction_thickness" },
            { FID(RTV0), "prim_rot1_x" },
            { FID(RTV1), "prim_rot1_y" },
            { FID(RTV2), "prim_rot1_z" },
            { FID(RTV3), "prim_trans_x" },
            { FID(RTV4), "prim_trans_y" },
            { FID(RTV5), "prim_trans_z" },
            { FID(RTV6), "prim_rot2_x" },
            { FID(RTV7), "prim_rot2_y" },
            { FID(RTV8), "prim_rot2_z" },
            { FID(SCOL), "side_color" },
            { FID(SIDS), "sides" },
            { FID(SIMG), "side_image" },
            { FID(SLNK), "state_src_link" },
            { FID(STRE), "static_rendering" },
            { FID(THRS), "threshold" },
            { FID(TVIS), "visible" },
            { FID(U3DM), "use_mesh" },
            { FID(VPOS), "position" },
            { FID(VSIZ), "size" },
            { FID(ZMSK), "use_depth_mask" },
         },
         {},
         // The mesh binary fields are intentionally unmapped: the mesh is stored as a GLB file under meshes/
         { FID(M3VN), FID(M3FN), FID(M3CX), FID(M3CY), FID(M3CI), FID(M3CJ), FID(M3DX), FID(M3DI), FID(M3AX), FID(M3AY) });

      m[eItemRamp] = MakePartMap({
         { FID(ALGN), "alignment" },
         { FID(CLDR), "collidable" },
         { FID(ELAS), "elasticity" },
         { FID(HTBT), "height_bottom" },
         { FID(HTEV), "hitEvent" },
         { FID(HTTP), "height_top" },
         { FID(IMAG), "image" },
         { FID(IMGW), "image_walls" },
         { FID(MAPH), "physics_material" },
         { FID(MATR), "material" },
         { FID(OVPH), "overwrite_physics" },
         { FID(RADB), "depth_bias" },
         { FID(RADI), "radius" },
         { FID(RADX), "wire_distance_x" },
         { FID(RADY), "wire_distance_y" },
         { FID(REEN), "reflection_enabled" },
         { FID(RFCT), "friction" },
         { FID(RSCT), "scatter" },
         { FID(RVIS), "visible" },
         { FID(THRS), "threshold" },
         { FID(TYPE), "type" },
         { FID(WDBT), "width_bottom" },
         { FID(WDTP), "width_top" },
         { FID(WLHL), "left_wall_height" },
         { FID(WLHR), "right_wall_height" },
         { FID(WVHL), "left_wall_height_visible" },
         { FID(WVHR), "right_wall_height_visible" },
      });

      m[eItemRubber] = MakePartMap({
         { FID(CLDR), "collidable" },
         { FID(ELAS), "elasticity" },
         { FID(ELFO), "elasticity_falloff" },
         { FID(ESIE), "show_in_editor" },
         { FID(ESTR), "static_rendering" },
         { FID(HTEV), "hitEvent" },
         { FID(HTHI), "hit_height" },
         { FID(HTTP), "height_top" },
         { FID(IMAG), "image" },
         { FID(MAPH), "physics_material" },
         { FID(MATR), "material" },
         { FID(OVPH), "overwrite_physics" },
         { FID(REEN), "reflection_enabled" },
         { FID(RFCT), "friction" },
         { FID(ROTX), "rot_x" },
         { FID(ROTY), "rot_y" },
         { FID(ROTZ), "rot_z" },
         { FID(RSCT), "scatter" },
         { FID(RVIS), "visible" },
         { FID(WDTP), "thickness" },
      });

      m[eItemSpinner] = MakePartMap({
         { FID(AFRC), "damping" },
         { FID(HIGH), "height" },
         { FID(IMGF), "image" },
         { FID(LGTH), "length" },
         { FID(MATR), "material" },
         { FID(REEN), "reflection_enabled" },
         { FID(ROTA), "rotation" },
         { FID(SELA), "elasticity" },
         { FID(SMAX), "angle_max" },
         { FID(SMIN), "angle_min" },
         { FID(SSUP), "show_bracket" },
         { FID(SURF), "surface" },
         { FID(SVIS), "visible" },
      });

      m[eItemSurface] = MakePartMap({
         { FID(CLDW), "collidable" },
         { FID(DILB), "disable_lighting_below" },
         { FID(DILI), "disable_lighting_legacy" },
         { FID(DILT), "disable_lighting_top" },
         { FID(DROP), "droppable" },
         { FID(DSPT), "ui_show_texture" },
         { FID(ELAS), "elasticity" },
         { FID(ELFO), "elasticity_falloff" },
         { FID(FLIP), "flipbook" },
         { FID(HTBT), "height_bottom" },
         { FID(HTEV), "hitEvent" },
         { FID(HTTP), "height_top" },
         { FID(IMAG), "image" },
         { FID(INNR), "inner" },
         { FID(ISBS), "is_bottom_solid" },
         { FID(MAPH), "physics_material" },
         { FID(OVPH), "overwrite_physics" },
         { FID(REEN), "reflection_enabled" },
         { FID(SIMA), "side_material" },
         { FID(SIMG), "side_image" },
         { FID(SLGA), "slingshot_animation" },
         { FID(SLGF), "slingshot_force" },
         { FID(SLMA), "sling_shot_material" },
         { FID(SLTH), "slingshot_threshold" },
         { FID(SVBL), "side_visible" },
         { FID(THRS), "threshold" },
         { FID(TOMA), "top_material" },
         { FID(VSBL), "visible" },
         { FID(WFCT), "friction" },
         { FID(WSCT), "scatter" },
      });

      m[eItemTextbox] = MakePartMap({
         { FID(ALGN), "alignment" },
         { FID(CLRB), "back_color" },
         { FID(CLRF), "font_color" },
         { FID(FONT), "font" },
         { FID(IDMD), "dmd" },
         { FID(INSC), "intensity_scale" },
         { FID(TEXT), "text" },
         { FID(TRNS), "transparent" },
         { FID(VER1), "v1" },
         { FID(VER2), "v2" },
      });

      m[eItemTimer] = MakePartMap({
         { FID(BGLS), "desktop_backdrop" },
      });

      m[eItemTrigger] = MakePartMap({
         { FID(ANSP), "anim_speed" },
         { FID(EBLD), "enabled" },
         { FID(LINK), "state_src_link" },
         { FID(MATR), "material" },
         { FID(RADI), "radius" },
         { FID(REEN), "reflection_enabled" },
         { FID(ROTA), "rotation" },
         { FID(SCAX), "scale_x" },
         { FID(SCAY), "scale_y" },
         { FID(SHAP), "shape" },
         { FID(SURF), "surface" },
         { FID(THOT), "hit_height" },
         { FID(VSBL), "visible" },
         { FID(WITI), "wire_thickness" },
      });

      m[eItemCollection] = MakeMap(
         {
            { FID(NAME), "name" },
            { FID(ITEM), "parts" },
            { FID(EVNT), "fire_events" },
            { FID(SSNG), "stop_single_events" },
            { FID(GREL), "group_elements" },
         },
         { FID(ITEM) });

      m[eItemTable] = MakeMap(
         {
            { FID(LEFT), "left" },
            { FID(TOPX), "top" },
            { FID(RGHT), "right" },
            { FID(BOTM), "bottom" },
            { FID(EFSS), "is_fullsinglescreen_view_enabled" },
            { FID(VSM0), "desktop_view.mode" },
            { FID(ROTA), "desktop_view.rotation" },
            { FID(INCL), "desktop_view.inclination" },
            { FID(LAYB), "desktop_view.layback" },
            { FID(FOVX), "desktop_view.fov" },
            { FID(XLTX), "desktop_view.view_x" },
            { FID(XLTY), "desktop_view.view_y" },
            { FID(XLTZ), "desktop_view.view_z" },
            { FID(SCLX), "desktop_view.scale_x" },
            { FID(SCLY), "desktop_view.scale_y" },
            { FID(SCLZ), "desktop_view.scale_z" },
            { FID(HOF0), "desktop_view.horizontal_ofs" },
            { FID(VOF0), "desktop_view.vertical_ofs" },
            { FID(WTZ0), "desktop_view.window_top_z_ofs" },
            { FID(WBZ0), "desktop_view.window_bot_z_ofs" },
            { FID(VSM1), "cabinet_view.mode" },
            { FID(ROTF), "cabinet_view.rotation" },
            { FID(INCF), "cabinet_view.inclination" },
            { FID(LAYF), "cabinet_view.layback" },
            { FID(FOVF), "cabinet_view.fov" },
            { FID(XLFX), "cabinet_view.view_x" },
            { FID(XLFY), "cabinet_view.view_y" },
            { FID(XLFZ), "cabinet_view.view_z" },
            { FID(SCFX), "cabinet_view.scale_x" },
            { FID(SCFY), "cabinet_view.scale_y" },
            { FID(SCFZ), "cabinet_view.scale_z" },
            { FID(HOF1), "cabinet_view.horizontal_ofs" },
            { FID(VOF1), "cabinet_view.vertical_ofs" },
            { FID(WTZ1), "cabinet_view.window_top_z_ofs" },
            { FID(WBZ1), "cabinet_view.window_bot_z_ofs" },
            { FID(VSM2), "fullsinglescreen_view.mode" },
            { FID(ROFS), "fullsinglescreen_view.rotation" },
            { FID(INFS), "fullsinglescreen_view.inclination" },
            { FID(LAFS), "fullsinglescreen_view.layback" },
            { FID(FOFS), "fullsinglescreen_view.fov" },
            { FID(XLXS), "fullsinglescreen_view.view_x" },
            { FID(XLYS), "fullsinglescreen_view.view_y" },
            { FID(XLZS), "fullsinglescreen_view.view_z" },
            { FID(SCXS), "fullsinglescreen_view.scale_x" },
            { FID(SCYS), "fullsinglescreen_view.scale_y" },
            { FID(SCZS), "fullsinglescreen_view.scale_z" },
            { FID(HOF2), "fullsinglescreen_view.horizontal_ofs" },
            { FID(VOF2), "fullsinglescreen_view.vertical_ofs" },
            { FID(WTZ2), "fullsinglescreen_view.window_top_z_ofs" },
            { FID(WBZ2), "fullsinglescreen_view.window_bot_z_ofs" },
            { FID(ORRP), "override_physics" },
            { FID(PHPR), "physic_profile" },
            { FID(ORPF), "override_physics_flipper" },
            { FID(GAVT), "gravity" },
            { FID(FRCT), "friction" },
            { FID(ELAS), "elasticity" },
            { FID(ELFA), "elasticity_falloff" },
            { FID(PFSC), "scatter" },
            { FID(SCAT), "default_scatter" },
            { FID(NDGT), "nudge_time" },
            { FID(PHML), "physics_max_loops" },
            { FID(REEL), "render_EM_reels" },
            { FID(DECL), "render_decals" },
            { FID(OFFX), "win_editor_view_offset_x" },
            { FID(OFFY), "win_editor_view_offset_y" },
            { FID(ZOOM), "win_editor_zoom" },
            { FID(SLPX), "angle_tilt_max" },
            { FID(SLOP), "angle_tilt_min" },
            { FID(BIMG), "backdrop_image_0" },
            { FID(BIMF), "backdrop_image_1" },
            { FID(BIMS), "backdrop_image_2" },
            { FID(BIMN), "image_backdrop_night_day" },
            { FID(IMCG), "image_color_grade" },
            { FID(BLIM), "ball_image" },
            { FID(BLSM), "ball_spherical_mapping" },
            { FID(BLIF), "ball_image_decal" },
            { FID(EIMG), "env_image" },
            { FID(IMAG), "image" }, // Playfield image
            { FID(NOTX), "notes_text" },
            { FID(SSHT), "screenshot" },
            { FID(FBCK), "win_editor_backdrop" },
            { FID(GLAS), "glass_top_height" },
            { FID(GLAB), "glass_bottom_height" },
            { FID(PLMA), "playfield_material" },
            { FID(BCLR), "color_backdrop" },
            { FID(TDFT), "difficulty" },
            { FID(LZAM), "light_ambient" },
            { FID(LZDI), "light_emission" },
            { FID(LZHI), "light_height" },
            { FID(LZRA), "light_range" },
            { FID(LIES), "light_emission_scale" },
            { FID(ENES), "env_emission_scale" },
            { FID(GLES), "global_emission_scale" },
            { FID(AOSC), "AO_scale" },
            { FID(SSSC), "SSR_scale" },
            { FID(CLBH), "ground_to_lockbar_height" },
            { FID(SVOL), "table_sound_volume" },
            { FID(MVOL), "table_music_volume" },
            { FID(PLST), "playfield_reflection_strength" },
            { FID(BDMO), "ball_decal_mode" },
            { FID(BPRS), "ball_playfield_reflection_strength" },
            { FID(DBIS), "default_bulb_intensity_scale_on_ball" },
            { FID(GDAC), "ui_editor_grid" },
            { FID(UAOC), "enable_AO" },
            { FID(USSR), "enable_SSR" },
            { FID(TMAP), "tonemapper" },
            { FID(EXPO), "exposure" },
            { FID(BLST), "bloom_strength" },
            { FID(MATR), "materials" },
            { FID(RPRB), "renderprobes" },
            { FID(NAME), "name" },
            { FID(CODE), "vbs_script" },
            { FID(CCUS), "ui_custom_colors" },
            { FID(TLCK), "tablelocked" },
         },
         {},
         // Stream pre-allocation counts and legacy pre-10.8 material blobs are intentionally unmapped
         { FID(MASI), FID(SEDT), FID(SSND), FID(SIMG), FID(SFNT), FID(SCOL), FID(MATE), FID(PHMA) });

      m[JSONSerializer::kMaterialNode] = MakeMap({
         { FID(TYPE), "type" },
         { FID(NAME), "name" },
         { FID(WLIG), "wrap_lighting" },
         { FID(ROUG), "roughness" },
         { FID(GIML), "glossy_image_lerp" },
         { FID(THCK), "thickness" },
         { FID(EDGE), "edge" },
         { FID(EALP), "edge_alpha" },
         { FID(OPAC), "opacity" },
         { FID(BASE), "base_color" },
         { FID(GLOS), "glossy_color" },
         { FID(COAT), "clearcoat_color" },
         { FID(RTNT), "refraction_tint" },
         { FID(EOPA), "is_opacity_active" },
         { FID(ELAS), "elasticity" },
         { FID(ELFO), "elasticity_falloff" },
         { FID(FRIC), "friction" },
         { FID(SCAT), "scatter_angle" },
      });

      m[JSONSerializer::kRenderProbeNode] = MakeMap({
         { FID(TYPE), "type" },
         { FID(NAME), "name" },
         { FID(RBAS), "roughness" },
         { FID(RPLA), "reflection_plane" },
         { FID(RMOD), "reflection_mode" },
         { FID(RLMP), "disable_light_reflection" },
      });

      m[JSONSerializer::kDragPointNode] = MakeMap({
         { FID(VCEN), "center" },
         { FID(POSZ), "position_z" },
         { FID(SMTH), "smooth" },
         { FID(SLNG), "slingshot" },
         { FID(ATEX), "auto_texture" },
         { FID(TEXC), "texture_coordinate" },
         { FID(LOCK), "ui_locked" },
         { FID(LVIS), "ui_visible" },
         { FID(LAYR), "legacy_layer" },
         { FID(LANR), "named_layer" },
      });

      m[JSONSerializer::kPinBinaryNode] = MakeMap({
         { FID(NAME), "name" }, { FID(PATH), "path" }, { FID(SIZE), "size" }, { FID(DATA), "data" }, // Pack-relative path of the binary file holding the data
      });

      m[JSONSerializer::kTextureNode] = MakeMap({
         { FID(NAME), "name" }, { FID(PATH), "path" }, { FID(WDTH), "width" }, { FID(HGHT), "height" },
         { FID(ALTV), "alpha_test" }, // Alpha test value on a 0..255 scale, negative when disabled
         { FID(MD5H), "md5" }, // Legacy image hash, ignored on load
         { FID(OPAQ), "opaque" }, { FID(JPEG), "image" }, // Sub object holding the binary image data (name is historical)
         { FID(LINK), "link" }, { FID(BITS), "bits" }, // Legacy raw bitmap, pre 10.9.0
         { FID(SIGN), "signed" }, // Legacy, unused
      });

      return m;
   }();
   return maps;
}

static const FieldMap& GetFieldMap(const int nodeKind)
{
   const auto& maps = GetFieldMaps();
   const auto it = maps.find(nodeKind);
   if (it == maps.end())
   {
      static const FieldMap empty;
      return empty;
   }
   return it->second;
}

// Returns the 4 character tag packed in a field id (FIDs pack their tag little-endian, e.g. FID(NAME) -> "NAME")
static string FidTag(const int fieldId)
{
   return { static_cast<char>(fieldId & 0xFF), static_cast<char>((fieldId >> 8) & 0xFF), static_cast<char>((fieldId >> 16) & 0xFF), static_cast<char>((fieldId >> 24) & 0xFF) };
}

// Reports a field without JSON mapping, unless it is documented as intentionally unmapped in the field map
static void LogSkippedField(const int nodeKind, const int fieldId, const bool isRaw = false)
{
   if (!GetFieldMap(nodeKind).ignored.contains(fieldId))
   {
      PLOGD << "JSON writer: skipped unmapped " << (isRaw ? "raw " : "") << "field " << FidTag(fieldId);
   }
}

} // anonymous namespace


// Returns the json slot of a field, creating intermediate objects for dotted names
// which group related fields into a sub object (e.g. "desktop_view.rotation")
static nlohmann::ordered_json& FieldSlot(nlohmann::ordered_json& node, const char* name)
{
   nlohmann::ordered_json* slot = &node;
   while (const char* const dot = strchr(name, '.'))
   {
      slot = &(*slot)[string(name, dot - name)];
      name = dot + 1;
   }
   return (*slot)[name];
}

// Assigns a value to a field of a JSON node, collecting repeatable fields in an array
template <typename T> static void AssignField(nlohmann::ordered_json* node, const int nodeKind, const int fieldId, const char* name, T&& value)
{
   auto& field = FieldSlot(*node, name);
   if (JSONSerializer::IsRepeatableField(nodeKind, fieldId))
   {
      if (!field.is_array())
         field = nlohmann::ordered_json::array();
      field.push_back(std::forward<T>(value));
   }
   else
      field = std::forward<T>(value);
}

// Reorders the fields of a json object (and recursively of its sub objects) following the field
// map declaration order, so that the output does not depend on the order in which the writer was
// called and stays stable across code changes (packs are meant to be versioned in git). Fields
// unknown to the map keep their relative order and are placed after the mapped ones.
static void SortNodeFields(nlohmann::ordered_json& node, const int nodeKind, const string& prefix)
{
   if (!node.is_object())
      return;
   const FieldMap& map = GetFieldMap(nodeKind);
   // Embedded objects are sorted with their own map, grouping objects (dotted field names like
   // "desktop_view.rotation") keep the parent map with the extended path prefix
   for (auto& [key, value] : node.items())
   {
      const string path = prefix.empty() ? key : prefix + '.' + key;
      const int subKind = JSONSerializer::GetSubObjectKind(nodeKind, JSONSerializer::GetFieldId(nodeKind, path));
      const string subPrefix = (subKind == nodeKind) ? path : ""s;
      if (value.is_object())
         SortNodeFields(value, subKind, subPrefix);
      else if (value.is_array())
         for (nlohmann::ordered_json& element : value)
            if (element.is_object())
               SortNodeFields(element, subKind, subPrefix);
   }
   if (map.orderedNames.empty())
      return;
   const auto rank = [&map, &prefix](const string& key)
   {
      const string path = prefix.empty() ? key : prefix + '.' + key;
      const string dotted = path + '.';
      for (size_t i = 0; i < map.orderedNames.size(); ++i)
         if (map.orderedNames[i] == path || map.orderedNames[i].starts_with(dotted))
            return i;
      return map.orderedNames.size();
   };
   vector<string> keys;
   keys.reserve(node.size());
   for (const auto& [key, value] : node.items())
      keys.push_back(key);
   std::ranges::stable_sort(keys, [&](const string& a, const string& b) { return rank(a) < rank(b); });
   nlohmann::ordered_json sorted = nlohmann::ordered_json::object();
   // The document type marker always comes first (it is not part of the field maps)
   const auto typeIt = std::ranges::find(keys, "$type"s);
   if (typeIt != keys.end())
   {
      sorted["$type"] = std::move(node["$type"]);
      keys.erase(typeIt);
   }
   for (const string& key : keys)
      sorted[key] = std::move(node[key]);
   node = std::move(sorted);
}

const char* JSONSerializer::GetFieldName(const int nodeKind, const int fieldId)
{
   const auto& map = GetFieldMap(nodeKind).fidToName;
   const auto it = map.find(fieldId);
   return (it == map.end()) ? nullptr : it->second.c_str();
}

int JSONSerializer::GetFieldId(const int nodeKind, const string& fieldName)
{
   const auto& map = GetFieldMap(nodeKind).nameToFid;
   const auto it = map.find(fieldName);
   return (it == map.end()) ? 0 : it->second;
}

int JSONSerializer::GetSubObjectKind(const int parentKind, const int fieldId)
{
   switch (fieldId)
   {
   case FID(DPNT): return kDragPointNode;
   case FID(MATR): return (parentKind == eItemTable) ? kMaterialNode : parentKind;
   case FID(RPRB): return kRenderProbeNode;
   case FID(JPEG): return kPinBinaryNode;
   default: return parentKind;
   }
}

bool JSONSerializer::IsRepeatableField(const int nodeKind, const int fieldId) { return GetFieldMap(nodeKind).repeatable.contains(fieldId); }

string JSONSerializer::SanitizeFileName(const string& name)
{
   string result;
   result.reserve(name.size());
   for (const char c : name)
   {
      const bool invalid = (c < 0x20) || (c == '/') || (c == '\\') || (c == ':') || (c == '*') || (c == '?') || (c == '"') || (c == '<') || (c == '>') || (c == '|');
      result += invalid ? '_' : c;
   }
   while (!result.empty() && (result.back() == '.' || result.back() == ' '))
      result.pop_back();
   if (result.empty() || result == "."sv || result == ".."sv)
      result = "_"s;
   return result;
}

const char* JSONSerializer::GetPartTypeName(const int itemType)
{
   switch (static_cast<ItemTypeEnum>(itemType))
   {
   case eItemSurface: return "surface";
   case eItemFlipper: return "flipper";
   case eItemTimer: return "timer";
   case eItemPlunger: return "plunger";
   case eItemTextbox: return "textbox";
   case eItemBumper: return "bumper";
   case eItemTrigger: return "trigger";
   case eItemLight: return "light";
   case eItemKicker: return "kicker";
   case eItemDecal: return "decal";
   case eItemGate: return "gate";
   case eItemSpinner: return "spinner";
   case eItemRamp: return "ramp";
   case eItemTable: return "table";
   case eItemCollection: return "collection";
   case eItemDispReel: return "dispreel";
   case eItemLightSeq: return "lightseq";
   case eItemPrimitive: return "primitive";
   case eItemFlasher: return "flasher";
   case eItemRubber: return "rubber";
   case eItemHitTarget: return "hittarget";
   case eItemBall: return "ball";
   case eItemPartGroup: return "partgroup";
   default: return nullptr;
   }
}

int JSONSerializer::GetPartTypeFromName(const string& name)
{
   for (int type = eItemSurface; type <= eItemPartGroup; type++)
      if (const char* typeName = GetPartTypeName(type); typeName && name == typeName)
         return type;
   return -1;
}


///////////////////////////////////////////////////////////////////////////////////////
// Pack serializers (folder & zip write side)

namespace
{

std::filesystem::path NormalizePackFolderPath(const std::filesystem::path& path)
{
   std::filesystem::path normalized = path.lexically_normal();
   while (normalized.filename().empty())
   {
      const std::filesystem::path parent = normalized.parent_path();
      if (parent == normalized)
         break;
      normalized = parent;
   }
   return normalized;
}

// Finds an unused sibling path (e.g. "table.vpz.tmp", "table.vpz.tmp1"), or an empty path. Bounded: on an inaccessible parent folder (e.g. an offline share), every existence check fails
std::filesystem::path FindUnusedSiblingPath(const std::filesystem::path& basePath, const string& suffix)
{
   for (int index = 0; index < 100; index++)
   {
      std::filesystem::path filename = basePath.filename();
      filename += index == 0 ? suffix : suffix + std::to_string(index);
      const std::filesystem::path candidate = basePath.parent_path() / filename;
      std::error_code ec;
      // A dangling symlink passes the existence check but would redirect everything written into it: links are never used
      if (!std::filesystem::exists(candidate, ec) && !ec && !IsReparsePoint(candidate))
         return candidate;
   }
   return {};
}

// Whether a folder holds a pack (its manifest identifies the pack format)
bool IsPackFolder(const std::filesystem::path& path)
{
   std::ifstream manifest(path / "manifest.json", std::ios::binary);
   std::stringstream content;
   if (!manifest || !(content << manifest.rdbuf()))
      return false;
   const nlohmann::json doc = nlohmann::json::parse(content.str(), nullptr, false);
   return doc.is_object() && doc.value("file_format", ""s) == "vpinball-pack"s;
}

class FilesystemSerializer final : public JSONSerializer::Serializer
{
public:
   // A full save back to the pack the table was loaded from (an inventory snapshot matching the target) is written to a temporary
   // sibling folder, then reconciled into the live pack file by file: the pack folder itself is never renamed, moved or deleted.
   // Any other save (new folder, foreign folder) is written directly without deleting anything.
   FilesystemSerializer(const std::filesystem::path& basePath, const bool replacePack, const PackInventory::Snapshot* snapshot, PackSaveReport* report)
      : m_basePath(basePath)
      , m_writePath(basePath)
      , m_snapshot(snapshot)
      , m_report(report)
   {
      m_isExistingPack = IsPackFolder(basePath);
      if (!replacePack || snapshot == nullptr || !m_isExistingPack || !SameFolder(snapshot->packRoot, basePath))
         return;

      // Reconcile mode: write to a visible sibling temp folder, a complete recovery artifact on partial failure
      const std::filesystem::path tmpPath = FindUnusedSiblingPath(basePath, ".tmp"s);
      if (tmpPath.empty())
      {
         PLOGE << "No temporary folder available to save pack " << PathToUTF8(basePath);
         m_hasError = true;
         return;
      }
      m_reconcile = true;
      m_writePath = tmpPath;
      if (m_report)
         m_report->tempPath = tmpPath;
   }

   // An unfinalized save (abortive destruction) never deletes anything: a used temp folder is the partial save, preserved for recovery
   ~FilesystemSerializer() override
   {
      if (m_reconcile && !m_finalized)
      {
         PLOGW << "Pack save of " << PathToUTF8(m_basePath) << " was not finalized: the partial saved pack is kept in " << PathToUTF8(m_writePath);
         if (m_report)
            m_report->tempPreserved = true;
      }
   }

   void AddTextFile(const std::filesystem::path& path, const std::string& content) override
   {
      std::ofstream out = Create(path);
      out << content;
      out.close();
      if (out.fail())
         Fail(path);
   }

   void AddBinaryFile(const std::filesystem::path& path, const std::vector<uint8_t>& data) override
   {
      std::ofstream out = Create(path);
      out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
      out.close();
      if (out.fail())
         Fail(path);
   }

   void KeepExisting(const std::filesystem::path& path) override
   {
      if (PackInventory::IsPackRelative(path))
         m_keepExisting.push_back(path.lexically_normal());
   }

   // A reconciled save completes the temp folder with the kept files, then updates the live pack file by file
   // (see Reconcile). Other saves are written directly and never delete anything.
   bool Finalize() override
   {
      m_finalized = true;
      // The format files written so far are the new deletion authority of the pack (the sidecar and the kept copies added below are not).
      // A live file the save keeps as it is (see KeepExisting) stays part of the format: it is deleted once the table stops referencing it
      if (m_report)
      {
         for (const std::filesystem::path& file : m_written)
            m_report->writtenFiles.push_back(file.lexically_relative(m_writePath));
         if (m_reconcile)
            for (const std::filesystem::path& rel : m_keepExisting)
               if (std::error_code ec; std::filesystem::is_regular_file(m_basePath / rel, ec) && !HasLinkBelow(rel))
                  m_report->writtenFiles.push_back(rel);
      }
      if (m_hasError)
      {
         // The write itself failed: nothing was reconciled, the temp folder is the (partial) saved pack
         if (m_reconcile && m_report)
            m_report->tempPreserved = true;
         return false;
      }
      CopyKeptFiles();
      WriteSidecar();
      if (!m_reconcile)
         return true;
      return Reconcile();
   }

   bool HasError() const override { return m_hasError; }

private:
   // Whether any component of the pack relative path exists as a reparse point (symlink, junction, mount point, ...)
   bool HasLinkBelow(const std::filesystem::path& relPath) const
   {
      std::filesystem::path current = m_basePath;
      for (const std::filesystem::path& component : relPath)
      {
         current /= component;
         std::error_code ec;
         if (IsReparsePoint(current))
            return true;
      }
      return false;
   }

   // Kept files are part of every saved pack: copied into the written folder. In reconcile mode they join the temp (hardlinked when
   // possible, the live file is never overwritten), making it a complete recovery artifact. Any other save gets an independent copy:
   // a hardlink would share the file between two packs, an in place edit of one changing the other
   void CopyKeptFiles()
   {
      if (m_snapshot == nullptr)
         return;
      for (const auto& [rel, source] : m_snapshot->keptFiles)
      {
         std::error_code ec;
         if (!std::filesystem::is_regular_file(source, ec))
            continue;
         const std::filesystem::path target = m_writePath / rel;
         bool copied;
         if (m_reconcile)
            copied = LinkOrCopyFile(target, source);
         else
         {
            std::filesystem::create_directories(target.parent_path(), ec);
            copied = std::filesystem::copy_file(source, target, ec);
            if (!copied)
            {
               PLOGW << "Failed to copy " << PathToUTF8(source) << " to " << PathToUTF8(target) << " (" << ec.message() << ')';
            }
         }
         if (copied)
            m_keptCopies.push_back(target.lexically_normal());
      }
   }

   // The classification sidecar is part of the pack: written with it so the temp folder and save-as copies carry the user marks
   void WriteSidecar()
   {
      if (m_snapshot == nullptr || (m_snapshot->keptFiles.empty() && m_snapshot->deletableFiles.empty()))
         return;
      nlohmann::json doc;
      doc["file_format"] = "vpinball-pack-annotations";
      doc["file_version"] = 1;
      nlohmann::json kept = nlohmann::json::array();
      for (const auto& [rel, source] : m_snapshot->keptFiles)
         kept.push_back(PackInventory::PathString(rel));
      doc["kept"] = kept;
      nlohmann::json deletable = nlohmann::json::array();
      for (const auto& [key, rel] : m_snapshot->deletableFiles)
         deletable.push_back(PackInventory::PathString(rel));
      doc["deletable"] = deletable;
      const std::filesystem::path rel = std::filesystem::path(PackInventory::kSidecarFileName);
      std::ofstream out = Create(rel);
      out << doc.dump(2);
      out.close();
      if (out.fail())
         Fail(rel);
   }

   // Updates the live pack in place, file by file, following the golden rules: deletions only ever target single files of the
   // deletion authority (inventory format files and user-marked deletable files), never unknown, kept or hidden content.
   // Best effort: a file failure is recorded and the reconcile continues; any failure makes it a partial failure
   // (the temp folder, a complete copy, is preserved for recovery)
   bool Reconcile()
   {
      vector<std::pair<std::filesystem::path, std::filesystem::path>> written; // (pack relative, temp absolute), deepest first
      for (const std::filesystem::path& file : m_written)
         written.emplace_back(file.lexically_relative(m_writePath), file);
      for (const std::filesystem::path& file : m_keptCopies)
         written.emplace_back(file.lexically_relative(m_writePath), file);
      std::ranges::sort(written, [](const auto& a, const auto& b) { return a.first.generic_string().length() > b.first.generic_string().length(); });

      std::set<std::string> keptKeys;
      for (const auto& [rel, source] : m_snapshot->keptFiles)
         keptKeys.insert(PackInventory::CanonicalKey(rel));
      std::set<std::string> writtenFormatKeys;
      for (const std::filesystem::path& file : m_written)
         if (const std::filesystem::path rel = file.lexically_relative(m_writePath); !PackInventory::IsHiddenPath(rel))
            writtenFormatKeys.insert(PackInventory::CanonicalKey(rel));

      // Copy phase: add or update the written files. Identical content is skipped, so a file held open by another
      // application without having changed never causes a lock conflict. Kept files are only ever added, never overwritten
      bool copyFailed = false;
      auto recordFailure = [this, &copyFailed](const std::filesystem::path& rel, const std::string& message)
      {
         PLOGE << "Failed to update pack file " << PathToUTF8(m_basePath / rel) << " (" << message << ')';
         copyFailed = true;
         if (m_report)
            m_report->fileFailures.emplace_back(rel, message);
      };
      for (const auto& [rel, src] : written)
      {
         if (rel.empty())
            continue;
         const std::filesystem::path dst = m_basePath / rel;
         std::error_code ec;
         if (HasLinkBelow(rel))
         {
            // A symlink/junction/reparse point along the destination path leads outside of the pack: writing would
            // land in foreign territory, so the file is not written (the complete copy is in the temp folder)
            recordFailure(rel, "the path is obstructed by a link or reparse point"s);
            continue;
         }
         if (!std::filesystem::exists(dst, ec))
         {
            std::filesystem::create_directories(dst.parent_path(), ec);
            if (!CopyFileReplacing(dst, src))
               recordFailure(rel, "copy failed"s);
            continue;
         }
         if (!std::filesystem::is_regular_file(dst, ec))
            continue; // a foreign folder or reparse point sits at a format path: never touched, the written file is only in the temp
         if (keptKeys.contains(PackInventory::CanonicalKey(rel)))
            continue;
         if (FilesContentEqual(src, dst))
         {
            if (m_report)
               m_report->identicalSkipped++;
            continue;
         }
         if (!CopyFileReplacing(dst, src))
            recordFailure(rel, "replace failed"s);
      }

      // Delete phase: single file removals of the deletion authority only, rebuilt from the snapshot rather than scanned. Skipped
      // after any copy failure: the file a failed update was meant to replace (e.g. the old name of a renamed image) must survive
      std::set<std::string> keepKeys;
      for (const std::filesystem::path& rel : m_keepExisting)
         keepKeys.insert(PackInventory::CanonicalKey(rel));
      if (!copyFailed)
      {
         // Keys only fold ASCII case: a non ASCII case change (or a NFC/NFD spelling on macOS) gives a different key for the
         // very file the copy phase just updated in place, so such a candidate is checked against the written files on disk
         vector<std::filesystem::path> nonAsciiWritten;
         for (const auto& [rel, src] : written)
            if (const std::string key = PackInventory::CanonicalKey(rel); std::ranges::any_of(key, [](const char c) { return static_cast<unsigned char>(c) >= 0x80; }))
               nonAsciiWritten.push_back(rel);
         const auto isWrittenFile = [this, &nonAsciiWritten](const std::string& key, const std::filesystem::path& rel)
         {
            if (std::ranges::none_of(key, [](const char c) { return static_cast<unsigned char>(c) >= 0x80; }))
               return false;
            return std::ranges::any_of(nonAsciiWritten, [this, &rel](const std::filesystem::path& writtenRel)
               {
                  std::error_code ec;
                  return std::filesystem::equivalent(m_basePath / rel, m_basePath / writtenRel, ec) && !ec;
               });
         };
         for (const PackInventory::PathMap* const authority : { &m_snapshot->formatFiles, &m_snapshot->deletableFiles })
            for (const auto& [key, rel] : *authority)
            {
               if (writtenFormatKeys.contains(key) || keptKeys.contains(key) || keepKeys.contains(key) || isWrittenFile(key, rel))
                  continue;
               RemoveAuthorityFile(rel);
            }

         // Empty format folders may go away: a non recursive removal only succeeds on an empty folder, so foreign content inside is
         // safe. A link at a format folder path is not ours (removing it would drop the link itself)
         for (const char* const folder : { "parts", "collections", "materials", "renderprobes", "images", "sounds", "fonts", "meshes" })
         {
            const std::filesystem::path path = m_basePath / folder;
            std::error_code ec;
            if (!IsReparsePoint(path))
               std::filesystem::remove(path, ec);
         }
      }

      // Spurious scan: files which appeared during the save are reported for classification, never touched
      if (m_report)
      {
         std::set<std::string> classified;
         for (const PackInventory::PathMap* const authority : { &m_snapshot->formatFiles, &m_snapshot->deletableFiles })
            for (const auto& [key, rel] : *authority)
               classified.insert(key);
         classified.insert(keptKeys.begin(), keptKeys.end());
         classified.insert(writtenFormatKeys.begin(), writtenFormatKeys.end());
         classified.insert(keepKeys.begin(), keepKeys.end());
         for (const std::filesystem::path& rel : PackInventory::ListVisibleFiles(m_basePath))
            if (!classified.contains(PackInventory::CanonicalKey(rel)))
               m_report->spuriousFiles.push_back(rel);
      }

      const bool failed = m_report && !m_report->fileFailures.empty();
      if (failed)
      {
         // Partial failure: the temp folder is a complete copy of the saved pack, preserved for recovery
         if (m_report)
            m_report->tempPreserved = true;
         PLOGE << "The save of pack " << PathToUTF8(m_basePath) << " partly failed, the complete saved pack is kept in " << PathToUTF8(m_writePath);
         return false;
      }

      CleanupTemp();
      return true;
   }

   // Removes a single file of the deletion authority, addressed by its path as spelled on disk (keys are lowercase, which names
   // another file or none on a case sensitive filesystem)
   void RemoveAuthorityFile(const std::filesystem::path& rel)
   {
      // The authority comes from pack content (JSON references, the sidecar): a path leading outside the pack is never followed
      if (!PackInventory::IsPackRelative(rel) || PackInventory::IsHiddenPath(rel))
         return;
      // A link anywhere along the path (a junction at 'images', a symlink to a shared library, ...) leads to foreign content: never touched
      if (HasLinkBelow(rel))
         return;
      const std::filesystem::path target = m_basePath / rel;
      std::error_code ec;
      if (!std::filesystem::is_regular_file(target, ec))
         return;
      std::filesystem::remove(target, ec);
      if (ec)
      {
         PLOGW << "Failed to remove pack file " << PathToUTF8(target) << " (" << ec.message() << "), it is kept";
         if (m_report)
            m_report->fileFailures.emplace_back(rel, ec.message());
      }
   }

   // File by file over the exact list of what the save wrote (never a folder scan), then the directories they emptied.
   // Foreign content inside the temp is left untouched; a non empty temp root is preserved and logged
   void CleanupTemp()
   {
      std::error_code ec;
      for (const std::filesystem::path& file : m_written)
         std::filesystem::remove(file, ec);
      for (const std::filesystem::path& file : m_keptCopies)
         std::filesystem::remove(file, ec);
      vector<std::filesystem::path> dirs;
      for (auto it = std::filesystem::recursive_directory_iterator(m_writePath, ec); !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec))
      {
         // Reparse points (junctions target foreign folders) are never recursed into nor removed
         if (IsReparsePoint(it->path()))
         {
            it.disable_recursion_pending();
            continue;
         }
         if (it->is_directory(ec) && !it->is_symlink(ec))
            dirs.push_back(it->path());
      }
      std::ranges::sort(dirs, [](const std::filesystem::path& a, const std::filesystem::path& b) { return a.generic_string().length() > b.generic_string().length(); });
      for (const std::filesystem::path& dir : dirs)
         std::filesystem::remove(dir, ec);
      std::filesystem::remove(m_writePath, ec);
      if (std::filesystem::exists(m_writePath, ec))
      {
         PLOGW << "Foreign content appeared in the save temporary folder " << PathToUTF8(m_writePath) << ": it is kept in place";
      }
   }

   std::ofstream Create(const std::filesystem::path& path)
   {
      const std::filesystem::path fullPath = m_writePath / path;
      std::error_code ec;
      std::filesystem::create_directories(fullPath.parent_path(), ec);
      m_written.push_back(fullPath.lexically_normal());
      return std::ofstream(fullPath, std::ios::binary | std::ios::trunc);
   }

   void Fail(const std::filesystem::path& path)
   {
      PLOGE << "Failed to write pack file: " << PathToUTF8(m_writePath / path);
      m_hasError = true;
   }

   const std::filesystem::path m_basePath;
   bool m_reconcile = false; // Written to a temporary folder then reconciled into the live pack (see the constructor)
   std::filesystem::path m_writePath;
   vector<std::filesystem::path> m_written; // format files written through this serializer
   vector<std::filesystem::path> m_keptCopies; // copies of the user-marked kept files
   vector<std::filesystem::path> m_keepExisting; // pack relative live files the save could not rewrite, never removed (see KeepExisting)
   bool m_isExistingPack = false;
   bool m_finalized = false;
   bool m_hasError = false;
   const PackInventory::Snapshot* const m_snapshot;
   PackSaveReport* const m_report;
};

class ZipSerializer final : public JSONSerializer::Serializer
{
public:
   // Writes to a temporary file that replaces the target only once complete, so a failed save keeps the existing pack
   explicit ZipSerializer(const std::filesystem::path& zipPath)
      : m_zipPath(zipPath)
      , m_tmpPath(std::filesystem::path(zipPath) += ".tmp")
   {
      memset(&m_zipArchive, 0, sizeof(m_zipArchive));
   }

   // Not finalized (failed or aborted save): discards the partial archive
   ~ZipSerializer() override
   {
      if (m_zipArchive.m_pState)
         mz_zip_writer_end(&m_zipArchive);
      std::error_code ec;
      if (!m_keepTmp)
         std::filesystem::remove(m_tmpPath, ec);
   }

   bool Finalize() override
   {
      if (m_zipArchive.m_pState)
      {
         if (!m_hasError && !mz_zip_writer_finalize_archive(&m_zipArchive))
            m_hasError = true;
         if (!mz_zip_writer_end(&m_zipArchive))
            m_hasError = true;
         if (!m_hasError && !ReplaceFileWith(m_zipPath, m_tmpPath))
         {
            m_hasError = true;
            m_keepTmp = true; // See ReplaceFileWith
         }
      }
      return !m_hasError;
   }

   void AddTextFile(const std::filesystem::path& path, const std::string& content) override { AddMem(path, content.data(), content.size()); }

   void AddBinaryFile(const std::filesystem::path& path, const std::vector<uint8_t>& data) override { AddMem(path, data.data(), data.size()); }

private:
   void AddMem(const std::filesystem::path& path, const void* data, const size_t size)
   {
      if (m_hasError)
         return;
      if (!m_zipArchive.m_pState && !mz_zip_writer_init_file(&m_zipArchive, PathToUTF8(m_tmpPath).c_str(), 0))
      {
         PLOGE << "Failed to initialize zip writer for: " << PathToUTF8(m_tmpPath);
         m_hasError = true;
         return;
      }
      // Zip entries use '/' separators and UTF-8 names
      const string entryName = MakeString(path.generic_wstring());
      if (!mz_zip_writer_add_mem(&m_zipArchive, entryName.c_str(), data, size, MZ_DEFAULT_COMPRESSION))
      {
         PLOGE << "Failed to add file to zip pack: " << entryName;
         m_hasError = true;
      }
   }

   bool HasError() const override { return m_hasError; }

   const std::filesystem::path m_zipPath;
   const std::filesystem::path m_tmpPath;
   mz_zip_archive m_zipArchive;
   bool m_keepTmp = false;
   bool m_hasError = false;
};

class FolderDeserializer final : public JSONSerializer::Deserializer
{
public:
   explicit FolderDeserializer(const std::filesystem::path& basePath)
      : m_basePath(basePath)
   {
   }

   bool Exists(const std::filesystem::path& path) const override
   {
      std::error_code ec;
      return std::filesystem::is_regular_file(m_basePath / path, ec);
   }

   std::vector<std::filesystem::path> ListFiles() const override
   {
      std::vector<std::filesystem::path> files;
      std::error_code ec;
      for (const auto& entry : std::filesystem::recursive_directory_iterator(m_basePath, ec))
         if (entry.is_regular_file())
            files.push_back(entry.path().lexically_relative(m_basePath));
      std::ranges::sort(files);
      return files;
   }

   bool ReadBinaryFile(const std::filesystem::path& path, std::vector<uint8_t>& data) const override
   {
      std::ifstream in(m_basePath / path, std::ios::binary | std::ios::ate);
      if (!in)
         return false;
      const auto size = in.tellg();
      in.seekg(0, std::ios::beg);
      data.resize(static_cast<size_t>(size));
      return static_cast<bool>(in.read(reinterpret_cast<char*>(data.data()), size));
   }

private:
   const std::filesystem::path m_basePath;
};

class ZipDeserializer final : public JSONSerializer::Deserializer
{
public:
   explicit ZipDeserializer(const std::filesystem::path& zipPath)
   {
      memset(&m_zipArchive, 0, sizeof(m_zipArchive));
      if (!mz_zip_reader_init_file(&m_zipArchive, PathToUTF8(zipPath).c_str(), 0))
      {
         PLOGE << "Failed to open zip pack: " << PathToUTF8(zipPath);
         return;
      }
      const mz_uint count = mz_zip_reader_get_num_files(&m_zipArchive);
      for (mz_uint i = 0; i < count; i++)
      {
         mz_zip_archive_file_stat stat;
         if (!mz_zip_reader_file_stat(&m_zipArchive, i, &stat) || mz_zip_reader_is_file_a_directory(&m_zipArchive, i))
            continue;
         // The full name (stat.m_filename truncates longer names, see MZ_ZIP_MAX_ARCHIVE_FILENAME_SIZE), as UTF-8 with '/' separators: packs zipped
         // again by other tools may not flag UTF-8 names, or use backslash separators
         string name(mz_zip_reader_get_filename(&m_zipArchive, i, nullptr, 0), '\0');
         name.resize(name.empty() ? 0 : mz_zip_reader_get_filename(&m_zipArchive, i, name.data(), static_cast<mz_uint>(name.size())) - 1);
         name = ZipEntryNameToUTF8(name.data(), name.size(), (stat.m_bit_flag & (1 << 11)) != 0); // Bit 11: MZ_ZIP_GENERAL_PURPOSE_BIT_FLAG_UTF8, only declared in miniz.c
         size_t size = 0;
         if (void* const data = mz_zip_reader_extract_to_heap(&m_zipArchive, i, &size, 0); data != nullptr)
         {
            auto& content = m_files[PathFromUTF8(name)];
            content.resize(size);
            memcpy(content.data(), data, size);
            mz_free(data);
         }
      }
      mz_zip_reader_end(&m_zipArchive);
   }

   bool Exists(const std::filesystem::path& path) const override { return m_files.contains(path); }

   std::vector<std::filesystem::path> ListFiles() const override
   {
      std::vector<std::filesystem::path> files;
      files.reserve(m_files.size());
      for (const auto& [name, content] : m_files)
         files.push_back(name);
      std::ranges::sort(files);
      return files;
   }

   bool ReadBinaryFile(const std::filesystem::path& path, std::vector<uint8_t>& data) const override
   {
      const auto it = m_files.find(path);
      if (it == m_files.end())
         return false;
      data = it->second;
      return true;
   }

private:
   mz_zip_archive m_zipArchive;
   std::map<std::filesystem::path, std::vector<uint8_t>> m_files;
};

} // anonymous namespace


std::unique_ptr<JSONSerializer::Serializer> JSONSerializer::CreateWriter(
   const std::filesystem::path& path, const bool replacePack, const PackInventory::Snapshot* snapshot, PackSaveReport* report)
{
   std::error_code ec;
   if (std::filesystem::is_directory(path, ec) || (!std::filesystem::exists(path, ec) && !path.has_extension()))
      return std::make_unique<FilesystemSerializer>(NormalizePackFolderPath(path), replacePack, snapshot, report);
   return std::make_unique<ZipSerializer>(path);
}

std::unique_ptr<JSONSerializer::Deserializer> JSONSerializer::CreateReader(const std::filesystem::path& path)
{
   std::error_code ec;
   if (std::filesystem::is_directory(path, ec))
      return std::make_unique<FolderDeserializer>(path);
   return std::make_unique<ZipDeserializer>(path);
}

bool JSONSerializer::IsPack(const std::filesystem::path& path)
{
   std::error_code ec;
   if (std::filesystem::is_directory(path, ec) || (!path.empty() && !path.has_filename())) // A path ending with a separator names a folder
      return true;
   return lowerCase(PathToUTF8(path.extension())) == ".vpz"s;
}


///////////////////////////////////////////////////////////////////////////////////////
// JSONObjectWriter

JSONObjectWriter::JSONObjectWriter(const int nodeKind, JSONSerializer::Serializer* pack)
   : m_nodeKind(nodeKind)
   , m_pack(pack)
{
   m_stack.push_back({ &m_root, nodeKind });
}

void JSONObjectWriter::BeginObject(const int objectId, const bool isArray, const bool isSkippable)
{
   // An object declaring itself at the root of its own writer (materials, render probes: BeginObject(FID(MATR))) is the document itself.
   // If the id is a field of the writer's kind (e.g. a table writer collecting materials), it is a regular sub object
   if (m_stack.size() == 1 && m_root.is_null() && JSONSerializer::GetFieldName(m_nodeKind, objectId) == nullptr)
   {
      m_root = nlohmann::ordered_json::object();
      m_stack.push_back({ &m_root, JSONSerializer::GetSubObjectKind(m_nodeKind, objectId) });
      return;
   }
   const Scope& top = m_stack.back();
   const char* const name = top.node ? JSONSerializer::GetFieldName(top.nodeKind, objectId) : nullptr;
   if (name == nullptr)
   {
      if (top.node)
      {
         LogSkippedField(top.nodeKind, objectId);
      }
      m_stack.push_back({ nullptr, -1 });
      return;
   }
   nlohmann::ordered_json* sub;
   if (isArray)
   {
      auto& arr = FieldSlot(*top.node, name);
      if (!arr.is_array())
         arr = nlohmann::ordered_json::array();
      arr.push_back(nlohmann::ordered_json::object());
      sub = &arr.back();
   }
   else
   {
      FieldSlot(*top.node, name) = nlohmann::ordered_json::object();
      sub = &FieldSlot(*top.node, name);
   }
   m_stack.push_back({ sub, JSONSerializer::GetSubObjectKind(top.nodeKind, objectId) });
}

void JSONObjectWriter::WriteBool(const int fieldId, const bool value)
{
   const Scope& top = m_stack.back();
   if (const char* const name = top.node ? JSONSerializer::GetFieldName(top.nodeKind, fieldId) : nullptr)
      AssignField(top.node, top.nodeKind, fieldId, name, value);
   else if (top.node)
   {
      LogSkippedField(top.nodeKind, fieldId);
   }
}

void JSONObjectWriter::WriteInt(const int fieldId, const int value)
{
   const Scope& top = m_stack.back();
   if (const char* const name = top.node ? JSONSerializer::GetFieldName(top.nodeKind, fieldId) : nullptr)
      AssignField(top.node, top.nodeKind, fieldId, name, value);
   else if (top.node)
   {
      LogSkippedField(top.nodeKind, fieldId);
   }
}

void JSONObjectWriter::WriteUInt(const int fieldId, const unsigned int value)
{
   const Scope& top = m_stack.back();
   if (const char* const name = top.node ? JSONSerializer::GetFieldName(top.nodeKind, fieldId) : nullptr)
      AssignField(top.node, top.nodeKind, fieldId, name, value);
   else if (top.node)
   {
      LogSkippedField(top.nodeKind, fieldId);
   }
}

void JSONObjectWriter::WriteFloat(const int fieldId, const float value)
{
   const Scope& top = m_stack.back();
   if (const char* const name = top.node ? JSONSerializer::GetFieldName(top.nodeKind, fieldId) : nullptr)
      AssignField(top.node, top.nodeKind, fieldId, name, value);
   else if (top.node)
   {
      LogSkippedField(top.nodeKind, fieldId);
   }
}

void JSONObjectWriter::WriteString(const int fieldId, const string& value)
{
   const Scope& top = m_stack.back();
   if (const char* const name = top.node ? JSONSerializer::GetFieldName(top.nodeKind, fieldId) : nullptr)
      AssignField(top.node, top.nodeKind, fieldId, name, value);
   else if (top.node)
   {
      LogSkippedField(top.nodeKind, fieldId);
   }
}

void JSONObjectWriter::WriteWideString(const int fieldId, const wstring& value)
{
   const Scope& top = m_stack.back();
   if (const char* const name = top.node ? JSONSerializer::GetFieldName(top.nodeKind, fieldId) : nullptr)
      AssignField(top.node, top.nodeKind, fieldId, name, MakeString(value));
   else if (top.node)
   {
      LogSkippedField(top.nodeKind, fieldId);
   }
}

void JSONObjectWriter::WriteVector2(const int fieldId, const Vertex2D& vec)
{
   const Scope& top = m_stack.back();
   if (const char* const name = top.node ? JSONSerializer::GetFieldName(top.nodeKind, fieldId) : nullptr)
   {
      auto& obj = FieldSlot(*top.node, name);
      obj["x"] = vec.x;
      obj["y"] = vec.y;
   }
   else if (top.node)
   {
      LogSkippedField(top.nodeKind, fieldId);
   }
}

void JSONObjectWriter::WriteVector3(const int fieldId, const vec3& vec)
{
   const Scope& top = m_stack.back();
   if (const char* const name = top.node ? JSONSerializer::GetFieldName(top.nodeKind, fieldId) : nullptr)
   {
      auto& obj = FieldSlot(*top.node, name);
      obj["x"] = vec.x;
      obj["y"] = vec.y;
      obj["z"] = vec.z;
   }
   else if (top.node)
   {
      LogSkippedField(top.nodeKind, fieldId);
   }
}

void JSONObjectWriter::WriteVector4(const int fieldId, const vec4& vec)
{
   const Scope& top = m_stack.back();
   if (const char* const name = top.node ? JSONSerializer::GetFieldName(top.nodeKind, fieldId) : nullptr)
   {
      auto& obj = FieldSlot(*top.node, name);
      obj["x"] = vec.x;
      obj["y"] = vec.y;
      obj["z"] = vec.z;
      obj["w"] = vec.w;
   }
   else if (top.node)
   {
      LogSkippedField(top.nodeKind, fieldId);
   }
}

void JSONObjectWriter::WriteScript(const int fieldId, const string& value)
{
   const Scope& top = m_stack.back();
   const char* const name = top.node ? JSONSerializer::GetFieldName(top.nodeKind, fieldId) : nullptr;
   if (name == nullptr)
   {
      if (top.node)
      {
         LogSkippedField(top.nodeKind, fieldId);
      }
      return;
   }
   if (m_pack == nullptr)
   {
      // No pack: embed the script (should not happen when saving a pack)
      FieldSlot(*top.node, name) = value;
      return;
   }
   const char* const scriptPath = "script.vbs";
   m_pack->AddTextFile(scriptPath, value);
   FieldSlot(*top.node, name) = scriptPath;
}

void JSONObjectWriter::WriteFontDescriptor(const int fieldId, const FontDesc& value)
{
   const Scope& top = m_stack.back();
   if (const char* const name = top.node ? JSONSerializer::GetFieldName(top.nodeKind, fieldId) : nullptr)
   {
      auto& obj = FieldSlot(*top.node, name);
      obj["name"] = value.name;
      obj["size"] = value.size;
      obj["weight"] = value.weight;
      obj["charset"] = value.charset;
      obj["italic"] = (value.attributes & 0x02) != 0;
      obj["underline"] = (value.attributes & 0x04) != 0;
      obj["strikethrough"] = (value.attributes & 0x08) != 0;
   }
   else if (top.node)
   {
      LogSkippedField(top.nodeKind, fieldId);
   }
}

void JSONObjectWriter::WriteRaw(const int fieldId, const void* pvalue, const int size)
{
   const Scope& top = m_stack.back();
   const char* const name = top.node ? JSONSerializer::GetFieldName(top.nodeKind, fieldId) : nullptr;
   if (name == nullptr)
   {
      if (top.node)
      {
         LogSkippedField(top.nodeKind, fieldId, true);
      }
      return;
   }
   auto& value = FieldSlot(*top.node, name);
   if (top.nodeKind == JSONSerializer::kRenderProbeNode && fieldId == FID(RPLA) && size == sizeof(vec4))
   {
      const vec4& vec = *static_cast<const vec4*>(pvalue);
      value["x"] = vec.x;
      value["y"] = vec.y;
      value["z"] = vec.z;
      value["w"] = vec.w;
   }
   else if (size % 4 == 0)
   {
      // Raw blocks are written as an array of 32 bit integers (little endian), e.g. ui_custom_colors
      value = nlohmann::ordered_json::array();
      const uint32_t* const data = static_cast<const uint32_t*>(pvalue);
      for (int i = 0; i < size / 4; i++)
         value.push_back(data[i]);
   }
   else
   {
      value = nlohmann::ordered_json::array();
      const uint8_t* const data = static_cast<const uint8_t*>(pvalue);
      for (int i = 0; i < size; i++)
         value.push_back(data[i]);
   }
}

void JSONObjectWriter::EndObject()
{
   if (m_stack.size() > 1)
      m_stack.pop_back();
   // The last EndObject closes the root object: nothing to do, the document is complete
}

const nlohmann::ordered_json& JSONObjectWriter::Json()
{
   SortNodeFields(m_root, m_nodeKind, ""s);
   return m_root;
}


///////////////////////////////////////////////////////////////////////////////////////
// JSONObjectReader

JSONObjectReader::JSONObjectReader(const nlohmann::ordered_json& node, const int nodeKind, const JSONSerializer::Deserializer* pack, const int fileVersion)
   : m_node(node)
   , m_nodeKind(nodeKind)
   , m_pack(pack)
   , m_fileVersion(fileVersion)
{
}

bool JSONObjectReader::AsBool()
{
   if (m_node.is_boolean())
      return m_node.get<bool>();
   if (m_node.is_number_integer())
      return m_node.get<int64_t>() != 0;
   m_hasError = true;
   return false;
}

int JSONObjectReader::AsInt()
{
   if (m_node.is_number_integer())
      return m_node.get<int>();
   if (m_node.is_number())
      return static_cast<int>(m_node.get<double>());
   if (m_node.is_boolean())
      return m_node.get<bool>() ? 1 : 0;
   m_hasError = true;
   return 0;
}

unsigned int JSONObjectReader::AsUInt()
{
   if (m_node.is_number_unsigned())
      return m_node.get<unsigned int>();
   if (m_node.is_number())
      return static_cast<unsigned int>(m_node.get<double>());
   m_hasError = true;
   return 0;
}

float JSONObjectReader::AsFloat()
{
   if (m_node.is_number())
      return static_cast<float>(m_node.get<double>());
   if (m_node.is_boolean())
      return m_node.get<bool>() ? 1.f : 0.f;
   m_hasError = true;
   return 0.f;
}

string JSONObjectReader::AsString()
{
   if (m_node.is_string())
      return m_node.get<string>();
   if (m_node.is_number_integer())
      return std::to_string(m_node.get<int64_t>());
   m_hasError = true;
   return {};
}

wstring JSONObjectReader::AsWideString()
{
   if (m_node.is_string())
      return MakeWString(m_node.get<string>());
   m_hasError = true;
   return {};
}

Vertex2D JSONObjectReader::AsVector2()
{
   Vertex2D vec;
   if (m_node.is_object())
   {
      vec.x = m_node.value("x", 0.f);
      vec.y = m_node.value("y", 0.f);
   }
   else
      m_hasError = true;
   return vec;
}

vec3 JSONObjectReader::AsVector3()
{
   vec3 vec;
   if (m_node.is_object())
   {
      vec.x = m_node.value("x", 0.f);
      vec.y = m_node.value("y", 0.f);
      vec.z = m_node.value("z", 0.f);
   }
   else
      m_hasError = true;
   return vec;
}

vec4 JSONObjectReader::AsVector4()
{
   vec4 vec;
   if (m_node.is_object())
   {
      vec.x = m_node.value("x", 0.f);
      vec.y = m_node.value("y", 0.f);
      vec.z = m_node.value("z", 0.f);
      vec.w = m_node.value("w", 0.f);
   }
   else
      m_hasError = true;
   return vec;
}

string JSONObjectReader::AsScript(const bool isScriptProtected)
{
   if (!m_node.is_string())
   {
      m_hasError = true;
      return {};
   }
   const string value = m_node.get<string>();
   // The script is stored as a separate file of the pack, referenced by its path
   if (m_pack != nullptr && m_pack->Exists(value))
   {
      string script;
      if (m_pack->ReadTextFile(value, script))
         return script;
      m_hasError = true;
      return {};
   }
   return value; // Fallback: inline script
}

FontDesc JSONObjectReader::AsFontDescriptor()
{
   FontDesc fd;
   if (!m_node.is_object())
   {
      m_hasError = true;
      return fd;
   }
   fd.name = m_node.value("name", ""s);
   fd.size = m_node.value("size", 0u);
   fd.weight = m_node.value("weight", static_cast<uint16_t>(0));
   fd.charset = m_node.value("charset", static_cast<uint16_t>(0));
   fd.attributes = (m_node.value("italic", false) ? 0x02 : 0x00) | (m_node.value("underline", false) ? 0x04 : 0x00) | (m_node.value("strikethrough", false) ? 0x08 : 0x00);
   return fd;
}

void JSONObjectReader::AsRaw(void* pvalue, const int size)
{
   if (m_node.is_string() && m_pack != nullptr)
   {
      // Binary data stored as a file of the pack
      std::vector<uint8_t> data;
      if (!m_pack->ReadBinaryFile(m_node.get<string>(), data) || static_cast<int>(data.size()) != size)
      {
         PLOGE << "JSON reader: missing or size mismatched binary file '" << m_node.get<string>() << '\'';
         m_hasError = true;
         return;
      }
      memcpy(pvalue, data.data(), size);
      return;
   }
   if (m_node.is_object() && size == sizeof(vec4) && m_node.contains("x"))
   {
      // vec4 serialized as an object (e.g. render probe reflection plane)
      const vec4 vec(m_node.value("x", 0.f), m_node.value("y", 0.f), m_node.value("z", 0.f), m_node.value("w", 0.f));
      memcpy(pvalue, &vec, sizeof(vec4));
      return;
   }
   if (m_node.is_array())
   {
      if (size == static_cast<int>(m_node.size() * 4))
      {
         uint32_t* const data = static_cast<uint32_t*>(pvalue);
         for (size_t i = 0; i < m_node.size(); i++)
            data[i] = m_node[i].get<uint32_t>();
         return;
      }
      if (size == static_cast<int>(m_node.size()))
      {
         uint8_t* const data = static_cast<uint8_t*>(pvalue);
         for (size_t i = 0; i < m_node.size(); i++)
            data[i] = m_node[i].get<uint8_t>();
         return;
      }
   }
   m_hasError = true;
}

void JSONObjectReader::AsObject(const std::function<bool(const int fieldTag, IObjectReader& fieldReader)>& processField, const bool isSkippable)
{
   if (!m_node.is_object())
   {
      m_hasError = true;
      return;
   }
   const std::function<bool(const nlohmann::ordered_json& node, const string& prefix)> dispatchFields
      = [this, &processField, &dispatchFields](const nlohmann::ordered_json& node, const string& prefix) -> bool
   {
      for (const auto& [key, value] : node.items())
      {
         const string path = prefix.empty() ? key : prefix + '.' + key;
         const int fid = JSONSerializer::GetFieldId(m_nodeKind, path);
         if (fid == 0)
         {
            // Unmapped object: it may be a grouping object holding mapped sub fields
            // (e.g. "desktop_view.rotation"), otherwise it is skipped (forward compatibility)
            if (value.is_object() && !dispatchFields(value, path))
               return false;
            continue;
         }
         const int subKind = JSONSerializer::GetSubObjectKind(m_nodeKind, fid);
         if (value.is_array() && (JSONSerializer::IsRepeatableField(m_nodeKind, fid) || (!value.empty() && value[0].is_object())))
         {
            // Repeated records: one callback per element
            for (const auto& element : value)
            {
               JSONObjectReader elementReader(element, subKind, m_pack, m_fileVersion);
               if (!processField(fid, elementReader))
                  return false;
            }
         }
         else
         {
            JSONObjectReader fieldReader(value, subKind, m_pack, m_fileVersion);
            if (!processField(fid, fieldReader))
               return false;
         }
      }
      return true;
   };
   dispatchFields(m_node, ""s);
}
