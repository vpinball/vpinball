// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "core/SceneLayout.h"
#include "renderer/VRDevice.h"

#if defined(ENABLE_XR)
#include "bx/math.h"
#include <limits>
#endif

#include "doctest.h"

namespace
{

// Generic WPC-like cabinet geometry, in VPU
SceneLayout::TableGeometry TestTable()
{
   SceneLayout::TableGeometry table;
   table.playfieldWidth = 950.f;
   table.playfieldDepth = 1900.f;
   table.groundToLockbarHeight = 1690.f;
   table.glassBottomHeight = 1560.f;
   return table;
}

// Asserts that 'm' is a pure translation matrix (linear part is identity)
void CheckPureTranslation(const Matrix3D& m)
{
   for (int r = 0; r < 3; r++)
      for (int c = 0; c < 4; c++)
         CHECK(m.m[r][c] == doctest::Approx(r == c ? 1.f : 0.f).epsilon(1e-5));
   CHECK(m.m[3][3] == doctest::Approx(1.f).epsilon(1e-5));
}

void CheckSameMatrix(const Matrix3D& a, const Matrix3D& b, float epsilon)
{
   for (int r = 0; r < 4; r++)
      for (int c = 0; c < 4; c++)
         CHECK(a.m[r][c] == doctest::Approx(b.m[r][c]).epsilon(epsilon));
}

// Asserts that the linear part of 'm' is orthonormal (shading requires it from a view matrix)
void CheckOrthonormal(const Matrix3D& m)
{
   for (int r = 0; r < 3; r++)
   {
      const Vertex3Ds row = m.MultiplyVectorNoTranslate(Vertex3Ds(r == 0 ? 1.f : 0.f, r == 1 ? 1.f : 0.f, r == 2 ? 1.f : 0.f));
      CHECK(row.Length() == doctest::Approx(1.f).epsilon(1e-5));
   }
}

#if defined(ENABLE_XR)
bx::Quaternion HeadOrientation(float yawDeg, float pitchDeg, float rollDeg)
{
   return bx::mul(bx::mul(bx::rotateY(bx::toRad(yawDeg)), bx::rotateX(bx::toRad(pitchDeg))), bx::rotateZ(bx::toRad(rollDeg)));
}

XrPosef UIPanelPoseForHeadOrientation(float yawDeg, float pitchDeg, float rollDeg)
{
   const bx::Quaternion headRot = HeadOrientation(yawDeg, pitchDeg, rollDeg);
   XrPosef headPose {};
   headPose.position = { 0.3f, 1.6f, -0.2f };
   headPose.orientation = { headRot.x, headRot.y, headRot.z, headRot.w };
   return VRDevice::ComputeUILayerPose(headPose);
}
#endif
}

TEST_CASE("Scene layout space transforms")
{
   const SceneLayout::TableGeometry table = TestTable();
   SceneLayout layout; // No table: the layout is driven through Update calls (as tests and VR do)

   SUBCASE("lockbar dimensions: authored vs custom override")
   {
      SceneLayout::Setup setup;
      layout.Update(table, setup);

      // Table authored dimensions are used at native scale
      CHECK(layout.GetCabinetScale() == doctest::Approx(1.f));
      CHECK(layout.GetTargetLockbarHeight() == doctest::Approx(VPUTOCM(table.groundToLockbarHeight)));

      // Playfield bottom sits at lockbar height minus glass distance above ground (world y is up)
      const Vertex3Ds pfOrigin = layout.GetSpaceTransform(VPX::SpaceReference::Playfield).m_transform * Vertex3Ds(0.f, 0.f, 0.f);
      CHECK(pfOrigin.y == doctest::Approx(table.groundToLockbarHeight - table.glassBottomHeight).epsilon(1e-4));

      setup.overrideLockbarWidth = true;
      setup.overrideLockbarHeight = true;
      setup.customLockbarWidth = 57.f;
      setup.customLockbarHeight = 85.f;
      layout.Update(table, setup);

      const float tableWidth = VPUTOCM(table.playfieldWidth) + 2.25f * 2.54f;
      CHECK(layout.GetCabinetScale() == doctest::Approx(clamp(57.f / tableWidth, 0.1f, 2.0f)));
      CHECK(layout.GetTargetLockbarHeight() == doctest::Approx(85.f));
   }

   SUBCASE("a standard table has its real size with the default settings")
   {
      const Settings settings;
      SceneLayout::Setup setup;
      setup.overrideLockbarWidth = settings.GetPlayerVR_OverrideLockbarWidth();
      setup.customLockbarWidth = settings.GetPlayer_LockbarWidth();
      SceneLayout::TableGeometry standardTable = table;
      standardTable.playfieldWidth = INCHESTOVPU(20.25f);
      layout.Update(standardTable, setup);
      CHECK(layout.GetCabinetScale() == doctest::Approx(1.f).epsilon(0.01));
   }

   SUBCASE("lockbar width clamping")
   {
      SceneLayout::Setup setup;
      setup.overrideLockbarWidth = true;
      setup.customLockbarWidth = 10000.f;
      layout.Update(table, setup);
      CHECK(layout.GetCabinetScale() == doctest::Approx(2.0f));
      setup.customLockbarWidth = 1.f;
      layout.Update(table, setup);
      CHECK(layout.GetCabinetScale() == doctest::Approx(0.1f));
   }

   SUBCASE("room offset shifts the whole anchored assembly rigidly")
   {
      layout.Update(table, SceneLayout::Setup {});
      const Matrix3D aPlayfield = layout.GetSpaceTransform(VPX::SpaceReference::Playfield).m_transform;
      const Matrix3D aRoom = layout.GetSpaceTransform(VPX::SpaceReference::Room).m_transform;

      SceneLayout::Setup setup;
      setup.roomOffset = Vertex3Ds(3.f, -7.f, 12.f);
      layout.Update(table, setup);

      // Same world translation applied on top of every space: inv(a) * b is a pure translation
      // table oriented frame offset (x: lateral, y: front/back, z: up) -> world (x, z, -y)
      const Matrix3D spaces[2][2]
         = { { aPlayfield, layout.GetSpaceTransform(VPX::SpaceReference::Playfield).m_transform }, { aRoom, layout.GetSpaceTransform(VPX::SpaceReference::Room).m_transform } };
      for (const auto& s : spaces)
      {
         const Matrix3D delta = Matrix3D::MatrixInverse(s[0]) * s[1];
         CheckPureTranslation(delta);
         CHECK(delta.m[3][0] == doctest::Approx(-CMTOVPU(3.f)).epsilon(1e-4));
         CHECK(delta.m[3][1] == doctest::Approx(CMTOVPU(12.f)).epsilon(1e-4));
         CHECK(delta.m[3][2] == doctest::Approx(-CMTOVPU(-7.f)).epsilon(1e-4));
      }
   }

   SUBCASE("room z offset lands on the corrected ground plane")
   {
      // Room-space origin (z = 0 plane) maps to the corrected ground height
      SceneLayout::Setup setup;
      setup.tableOffset.z = 8.f;
      setup.roomOffset.z = 15.f;
      layout.Update(table, setup);
      const Vertex3Ds roomOrigin = layout.GetSpaceTransform(VPX::SpaceReference::Room).m_transform * Vertex3Ds(0.f, 0.f, 0.f);
      CHECK(roomOrigin.y == doctest::Approx(CMTOVPU(setup.tableOffset.z + setup.roomOffset.z)).epsilon(1e-4));
   }

   SUBCASE("room yaw rotates the room space around the vertical axis")
   {
      SceneLayout::Setup setup;
      setup.roomYaw = 30.f;
      layout.Update(table, setup);

      // Room-space +x axis maps to the yawed direction in the world horizontal (x/z) plane
      const Vertex3Ds xAxis = layout.GetSpaceTransform(VPX::SpaceReference::Room).m_transform.MultiplyVectorNoTranslate(Vertex3Ds(1.f, 0.f, 0.f));
      CHECK(xAxis.x == doctest::Approx(cosf(ANGTORAD(30.f))).epsilon(1e-5));
      CHECK(xAxis.y == doctest::Approx(0.f).epsilon(1e-5));
      CHECK(xAxis.z == doctest::Approx(-sinf(ANGTORAD(30.f))).epsilon(1e-5));
   }

   SUBCASE("seated play tilt does not move the room")
   {
      layout.Update(table, SceneLayout::Setup {});
      const Matrix3D upright = layout.GetSpaceTransform(VPX::SpaceReference::Room).m_transform;
      SceneLayout::Setup setup;
      setup.seatedTilt = 20.f;
      layout.Update(table, setup);
      CheckSameMatrix(upright, layout.GetSpaceTransform(VPX::SpaceReference::Room).m_transform, 1e-2f); // slope cancels analytically, small residual comes from matrix inversions
   }

   SUBCASE("space to playfield transforms derive from the space transforms")
   {
      SceneLayout::Setup setup;
      setup.overrideLockbarWidth = true;
      setup.customLockbarWidth = 57.f;
      setup.liveSlope = 6.f;
      layout.Update(table, setup);

      // The playfield space maps to itself
      CheckSameMatrix(layout.GetSpaceToPlayfieldTransform(VPX::SpaceReference::Playfield).m_transform, Matrix3D::MatrixIdentity(), 1e-5f);

      // The other spaces map through the scene root: space -> scene -> playfield
      const Matrix3D roomToPf
         = layout.GetSpaceTransform(VPX::SpaceReference::Room).m_transform * Matrix3D::MatrixInverse(layout.GetSpaceTransform(VPX::SpaceReference::Playfield).m_transform);
      CheckSameMatrix(layout.GetSpaceToPlayfieldTransform(VPX::SpaceReference::Room).m_transform, roomToPf, 1e-3f);
   }

   SUBCASE("composed view stays orthonormal, scale compensated into the projection")
   {
      SceneLayout::Setup setup;
      setup.overrideLockbarWidth = true;
      setup.customLockbarWidth = 57.f;
      layout.Update(table, setup);
      const SceneLayout::SpaceTransform& space = layout.GetSpaceTransform(VPX::SpaceReference::Playfield);
      CHECK(space.m_scale == doctest::Approx(layout.GetCabinetScale()));
      REQUIRE(space.m_scale != doctest::Approx(1.f)); // The playfield transform really is scaled

      const Matrix3D camView = Matrix3D::MatrixRotateX(ANGTORAD(10.f)) * Matrix3D::MatrixTranslate(-30.f, -100.f, 40.f);
      float projScale = 0.f;
      const Matrix3D view = SceneLayout::ComposeView(space, camView, projScale);
      CHECK(projScale == doctest::Approx(space.m_scale));
      CheckOrthonormal(view);

      // view = transform * camView * inv(scale): the net transform is preserved, the scale being
      // folded back through the projection (proj = scale * camProj)
      CheckSameMatrix(view, space.m_transform * camView * Matrix3D::MatrixScale(1.f / space.m_scale), 1e-3f);
   }
}

TEST_CASE("OpenXR swapchain image size selection")
{
   SUBCASE("neutral, supersampled and downsampled scales")
   {
      const VRDevice::SwapchainImageSize neutral = VRDevice::SelectSwapchainImageSize(1600, 1800, 4096, 4096, 1.f);
      CHECK(neutral.width == 1600);
      CHECK(neutral.height == 1800);
      CHECK(neutral.isScaleApplied);

      const VRDevice::SwapchainImageSize supersampled = VRDevice::SelectSwapchainImageSize(1600, 1800, 4096, 4096, 1.25f);
      CHECK(supersampled.width == 2000);
      CHECK(supersampled.height == 2250);
      CHECK(supersampled.isScaleApplied);

      const VRDevice::SwapchainImageSize downsampled = VRDevice::SelectSwapchainImageSize(1600, 1800, 4096, 4096, 0.5f);
      CHECK(downsampled.width == 800);
      CHECK(downsampled.height == 900);
      CHECK(downsampled.isScaleApplied);
   }

   SUBCASE("out of range scale falls back to the runtime recommendation")
   {
      const VRDevice::SwapchainImageSize tooWide = VRDevice::SelectSwapchainImageSize(1600, 1800, 3000, 4096, 2.f);
      CHECK(tooWide.width == 1600);
      CHECK(tooWide.height == 1800);
      CHECK(!tooWide.isScaleApplied);

      const VRDevice::SwapchainImageSize empty = VRDevice::SelectSwapchainImageSize(1, 1800, 4096, 4096, 0.5f);
      CHECK(empty.width == 1);
      CHECK(empty.height == 1800);
      CHECK(!empty.isScaleApplied);
   }
}

#if defined(ENABLE_XR)
TEST_CASE("OpenXR UI quad stays upright at eye height")
{
   CHECK(VRDevice::kUILayerExtraTiltDeg == 0.f);
   CHECK(VRDevice::kUILayerHeight - VRDevice::kUILayerBottomDrop > 0.f);
   CHECK(VRDevice::kUILayerHeight - VRDevice::kUILayerBottomDrop < 0.2f);

   const float orientations[][3] = {
      { 0.f, 0.f, 0.f },
      { 0.f, 0.f, 30.f },
      { 0.f, 0.f, -45.f },
      { 20.f, 15.f, 35.f },
      { -80.f, -30.f, 60.f },
      { 170.f, 45.f, -80.f },
      { 0.f, 90.f, 35.f },
      { 0.f, -90.f, -70.f },
   };
   for (const auto& orientation : orientations)
   {
      CAPTURE(orientation[0]);
      CAPTURE(orientation[1]);
      CAPTURE(orientation[2]);
      const bx::Quaternion headRot = HeadOrientation(orientation[0], orientation[1], orientation[2]);
      const bx::Vec3 headForward = bx::normalize(bx::mul(bx::Vec3 { 0.f, 0.f, -1.f }, headRot));
      const float headHorizontalLength = sqrtf(headForward.x * headForward.x + headForward.z * headForward.z);
      const bx::Vec3 headPos { 0.3f, 1.6f, -0.2f };

      const XrPosef panelPose = UIPanelPoseForHeadOrientation(orientation[0], orientation[1], orientation[2]);
      const bx::Quaternion panelRot { panelPose.orientation.x, panelPose.orientation.y, panelPose.orientation.z, panelPose.orientation.w };
      const bx::Vec3 xAxis = bx::mul(bx::Vec3 { 1.f, 0.f, 0.f }, panelRot);
      const bx::Vec3 yAxis = bx::mul(bx::Vec3 { 0.f, 1.f, 0.f }, panelRot);
      const bx::Vec3 normal = bx::mul(bx::Vec3 { 0.f, 0.f, 1.f }, panelRot);
      const bx::Vec3 center { panelPose.position.x, panelPose.position.y, panelPose.position.z };
      const bx::Vec3 bottomCenter = bx::mad(yAxis, -0.5f * VRDevice::kUILayerHeight, center);
      const bx::Vec3 topCenter = bx::mad(yAxis, 0.5f * VRDevice::kUILayerHeight, center);
      const bx::Vec3 bottomLeft = bx::mad(xAxis, -0.5f * VRDevice::kUILayerWidth, bottomCenter);
      const bx::Vec3 bottomRight = bx::mad(xAxis, 0.5f * VRDevice::kUILayerWidth, bottomCenter);
      const bx::Vec3 bottomOffset = bx::sub(bottomCenter, headPos);
      const float horizontalDistance = sqrtf(bottomOffset.x * bottomOffset.x + bottomOffset.z * bottomOffset.z);

      CHECK(yAxis.x == doctest::Approx(0.f).epsilon(1e-5));
      CHECK(yAxis.y == doctest::Approx(1.f).epsilon(1e-5));
      CHECK(yAxis.z == doctest::Approx(0.f).epsilon(1e-5));
      CHECK(normal.y == doctest::Approx(0.f).epsilon(1e-5));
      CHECK(fabsf(bottomRight.y - bottomLeft.y) < 1e-5f);
      CHECK(bottomOffset.y == doctest::Approx(-VRDevice::kUILayerBottomDrop).epsilon(1e-5));
      CHECK(horizontalDistance == doctest::Approx(VRDevice::kUILayerBottomDistance).epsilon(1e-5));
      CHECK(topCenter.y - headPos.y == doctest::Approx(VRDevice::kUILayerHeight - VRDevice::kUILayerBottomDrop).epsilon(1e-5));
      CHECK(topCenter.y > headPos.y);
      if (headHorizontalLength > 1e-3f)
      {
         CHECK(bottomOffset.x / horizontalDistance == doctest::Approx(headForward.x / headHorizontalLength).epsilon(1e-4));
         CHECK(bottomOffset.z / horizontalDistance == doctest::Approx(headForward.z / headHorizontalLength).epsilon(1e-4));
      }
      CHECK(std::isfinite(panelPose.position.x));
      CHECK(std::isfinite(panelPose.position.y));
      CHECK(std::isfinite(panelPose.position.z));
   }

   const XrPosef levelPose = UIPanelPoseForHeadOrientation(35.f, 0.f, -20.f);
   const XrPosef downwardPose = UIPanelPoseForHeadOrientation(35.f, -70.f, 55.f);
   CHECK(downwardPose.position.x == doctest::Approx(levelPose.position.x).epsilon(1e-4));
   CHECK(downwardPose.position.y == doctest::Approx(levelPose.position.y).epsilon(1e-4));
   CHECK(downwardPose.position.z == doctest::Approx(levelPose.position.z).epsilon(1e-4));
   CHECK(downwardPose.orientation.x == doctest::Approx(levelPose.orientation.x).epsilon(1e-4));
   CHECK(downwardPose.orientation.y == doctest::Approx(levelPose.orientation.y).epsilon(1e-4));
   CHECK(downwardPose.orientation.z == doctest::Approx(levelPose.orientation.z).epsilon(1e-4));
   CHECK(downwardPose.orientation.w == doctest::Approx(levelPose.orientation.w).epsilon(1e-4));
}

TEST_CASE("OpenXR UI quad geometry from controllers")
{
   const auto axes = [](const XrPosef& pose, bx::Vec3& xAxis, bx::Vec3& yAxis, bx::Vec3& normal)
   {
      const bx::Quaternion rotation { pose.orientation.x, pose.orientation.y, pose.orientation.z, pose.orientation.w };
      xAxis = bx::mul(bx::Vec3 { 1.f, 0.f, 0.f }, rotation);
      yAxis = bx::mul(bx::Vec3 { 0.f, 1.f, 0.f }, rotation);
      normal = bx::mul(bx::Vec3 { 0.f, 0.f, 1.f }, rotation);
   };

   SUBCASE("upright geometry uses exact horizontal span and offsets the bottom edge from the controllers")
   {
      VRDevice::UILayerGeometry geometry;
      const XrVector3f left { -0.4f, 1.0f, -0.3f };
      const XrVector3f right { 0.4f, 1.2f, -0.3f };
      REQUIRE(VRDevice::ComputeUILayerGeometryFromControllers(left, right, geometry));

      CHECK(geometry.width == doctest::Approx(0.8f).epsilon(1e-5));
      CHECK(geometry.height == doctest::Approx(0.45f).epsilon(1e-5));

      bx::Vec3 xAxis { 0.f, 0.f, 0.f };
      bx::Vec3 yAxis { 0.f, 0.f, 0.f };
      bx::Vec3 normal { 0.f, 0.f, 0.f };
      axes(geometry.pose, xAxis, yAxis, normal);
      CHECK(xAxis.x == doctest::Approx(1.f).epsilon(1e-5));
      CHECK(xAxis.y == doctest::Approx(0.f).epsilon(1e-5));
      CHECK(xAxis.z == doctest::Approx(0.f).epsilon(1e-5));
      CHECK(yAxis.x == doctest::Approx(0.f).epsilon(1e-5));
      CHECK(yAxis.y == doctest::Approx(1.f).epsilon(1e-5));
      CHECK(yAxis.z == doctest::Approx(0.f).epsilon(1e-5));
      CHECK(normal.y == doctest::Approx(0.f).epsilon(1e-5));

      CHECK(normal.x == doctest::Approx(0.f).epsilon(1e-5));
      CHECK(normal.z == doctest::Approx(1.f).epsilon(1e-5));

      const bx::Vec3 center { geometry.pose.position.x, geometry.pose.position.y, geometry.pose.position.z };
      CHECK(center.x == doctest::Approx(0.f).epsilon(1e-5));
      CHECK(center.y == doctest::Approx(1.1f + 0.05f + 0.225f).epsilon(1e-5));
      CHECK(center.z == doctest::Approx(-0.3f - 0.30f).epsilon(1e-5));

      const bx::Vec3 bottomCenter = bx::mad(yAxis, -0.5f * geometry.height, center);
      const bx::Vec3 bottomLeft = bx::mad(xAxis, -0.5f * geometry.width, bottomCenter);
      const bx::Vec3 bottomRight = bx::mad(xAxis, 0.5f * geometry.width, bottomCenter);
      CHECK(bottomLeft.x == doctest::Approx(left.x).epsilon(1e-5));
      CHECK(bottomLeft.z == doctest::Approx(left.z - 0.30f).epsilon(1e-5));
      CHECK(bottomRight.x == doctest::Approx(right.x).epsilon(1e-5));
      CHECK(bottomRight.z == doctest::Approx(right.z - 0.30f).epsilon(1e-5));
      CHECK(bottomLeft.y == doctest::Approx(1.1f + 0.05f).epsilon(1e-5));
      CHECK(bottomRight.y == doctest::Approx(1.1f + 0.05f).epsilon(1e-5));
   }

   SUBCASE("rotated controller span defines the horizontal panel axis")
   {
      VRDevice::UILayerGeometry geometry;
      const XrVector3f left { 0.2f, 1.1f, 0.5f };
      const XrVector3f right { -0.4f, 1.3f, -0.1f };
      REQUIRE(VRDevice::ComputeUILayerGeometryFromControllers(left, right, geometry));

      const float expectedWidth = sqrtf(0.6f * 0.6f + 0.6f * 0.6f);
      CHECK(geometry.width == doctest::Approx(expectedWidth).epsilon(1e-5));
      CHECK(geometry.height == doctest::Approx(expectedWidth * 9.f / 16.f).epsilon(1e-5));

      bx::Vec3 xAxis { 0.f, 0.f, 0.f };
      bx::Vec3 yAxis { 0.f, 0.f, 0.f };
      bx::Vec3 normal { 0.f, 0.f, 0.f };
      axes(geometry.pose, xAxis, yAxis, normal);
      CHECK(xAxis.x == doctest::Approx(-sqrtf(0.5f)).epsilon(1e-4));
      CHECK(xAxis.y == doctest::Approx(0.f).epsilon(1e-5));
      CHECK(xAxis.z == doctest::Approx(-sqrtf(0.5f)).epsilon(1e-4));
      CHECK(yAxis.x == doctest::Approx(0.f).epsilon(1e-5));
      CHECK(yAxis.y == doctest::Approx(1.f).epsilon(1e-5));
      CHECK(yAxis.z == doctest::Approx(0.f).epsilon(1e-5));
      CHECK(normal.x == doctest::Approx(sqrtf(0.5f)).epsilon(1e-4));
      CHECK(normal.y == doctest::Approx(0.f).epsilon(1e-5));
      CHECK(normal.z == doctest::Approx(-sqrtf(0.5f)).epsilon(1e-4));

      const float awayOffset = 0.30f * sqrtf(0.5f);
      const bx::Vec3 center { geometry.pose.position.x, geometry.pose.position.y, geometry.pose.position.z };
      const bx::Vec3 bottomCenter = bx::mad(yAxis, -0.5f * geometry.height, center);
      const bx::Vec3 bottomLeft = bx::mad(xAxis, -0.5f * geometry.width, bottomCenter);
      const bx::Vec3 bottomRight = bx::mad(xAxis, 0.5f * geometry.width, bottomCenter);
      CHECK(bottomLeft.x == doctest::Approx(left.x - awayOffset).epsilon(1e-4));
      CHECK(bottomLeft.z == doctest::Approx(left.z + awayOffset).epsilon(1e-4));
      CHECK(bottomRight.x == doctest::Approx(right.x - awayOffset).epsilon(1e-4));
      CHECK(bottomRight.z == doctest::Approx(right.z + awayOffset).epsilon(1e-4));
      CHECK(bottomLeft.y == doctest::Approx(1.2f + 0.05f).epsilon(1e-4));
      CHECK(bottomRight.y == doctest::Approx(1.2f + 0.05f).epsilon(1e-4));
   }

   SUBCASE("degenerate or non finite input is rejected without touching the output")
   {
      VRDevice::UILayerGeometry geometry;
      geometry.width = 2.f;
      geometry.height = 3.f;
      geometry.pose.position = { 9.f, 8.f, 7.f };
      geometry.pose.orientation = { 0.f, 0.f, 0.f, 1.f };

      const XrVector3f left { 0.2f, 1.0f, 0.3f };
      const XrVector3f nearlySame { 0.2f, 1.4f, 0.3f };
      CHECK(!VRDevice::ComputeUILayerGeometryFromControllers(left, nearlySame, geometry));
      CHECK(geometry.width == doctest::Approx(2.f));
      CHECK(geometry.height == doctest::Approx(3.f));
      CHECK(geometry.pose.position.x == doctest::Approx(9.f));
      CHECK(geometry.pose.position.y == doctest::Approx(8.f));
      CHECK(geometry.pose.position.z == doctest::Approx(7.f));

      const XrVector3f invalid { std::numeric_limits<float>::quiet_NaN(), 1.f, 0.f };
      CHECK(!VRDevice::ComputeUILayerGeometryFromControllers(left, invalid, geometry));
   }
}

TEST_CASE("OpenXR UI quad translation is panel relative")
{
   XrPosef pose {};
   pose.position = { 1.f, 2.f, 3.f };
   pose.orientation = { 0.f, 0.f, 0.f, 1.f };

   const XrPosef identityTranslated = VRDevice::TranslateUILayerPose(pose, 0.1f, 0.2f, 0.3f);
   CHECK(identityTranslated.position.x == doctest::Approx(1.1f).epsilon(1e-5));
   CHECK(identityTranslated.position.y == doctest::Approx(2.3f).epsilon(1e-5));
   CHECK(identityTranslated.position.z == doctest::Approx(3.2f).epsilon(1e-5));
   CHECK(identityTranslated.orientation.x == doctest::Approx(pose.orientation.x).epsilon(1e-5));
   CHECK(identityTranslated.orientation.y == doctest::Approx(pose.orientation.y).epsilon(1e-5));
   CHECK(identityTranslated.orientation.z == doctest::Approx(pose.orientation.z).epsilon(1e-5));
   CHECK(identityTranslated.orientation.w == doctest::Approx(pose.orientation.w).epsilon(1e-5));

   const bx::Quaternion yaw = bx::rotateY(bx::toRad(90.f));
   pose.orientation = { yaw.x, yaw.y, yaw.z, yaw.w };
   const XrPosef yawTranslated = VRDevice::TranslateUILayerPose(pose, 0.4f, 0.f, 0.f);
   CHECK(yawTranslated.position.x == doctest::Approx(pose.position.x).epsilon(1e-5));
   CHECK(fabsf(yawTranslated.position.z - pose.position.z) == doctest::Approx(0.4f).epsilon(1e-5));
   CHECK(yawTranslated.orientation.x == doctest::Approx(pose.orientation.x).epsilon(1e-5));
   CHECK(yawTranslated.orientation.y == doctest::Approx(pose.orientation.y).epsilon(1e-5));
   CHECK(yawTranslated.orientation.z == doctest::Approx(pose.orientation.z).epsilon(1e-5));
   CHECK(yawTranslated.orientation.w == doctest::Approx(pose.orientation.w).epsilon(1e-5));
}
#endif
