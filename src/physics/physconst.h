// license:GPLv3+

// Ported at: VisualPinball.Engine/Common/Constants.cs

#pragma once


#define PHYSICS_STEPTIME    1000         // usecs to go between each physics update (1000Hz physics)
#define PHYSICS_STEPTIME_S  (PHYSICS_STEPTIME * 1e-6) // step time in seconds

#define DEFAULT_STEPTIME      10000      // VPT in microseconds, custom time unit used for historical reason (1VPT = 10ms)
#define DEFAULT_STEPTIME_S    0.01       // VPT in seconds, custom time unit used for historical reason (1VPT = 10ms)

#define PHYS_FACTOR         (PHYSICS_STEPTIME_S / DEFAULT_STEPTIME_S) // Physics step time expressed in Visual Pinball Time (VPT)

#define DEFAULT_TABLE_GRAVITY            0.97f
#define DEFAULT_TABLE_CONTACTFRICTION    0.075f
#define DEFAULT_TABLE_SCATTERANGLE       0.5f
#define DEFAULT_TABLE_ELASTICITY         0.25f
#define DEFAULT_TABLE_ELASTICITY_FALLOFF 0.f
#define DEFAULT_TABLE_PFSCATTERANGLE     0.f
#define DEFAULT_TABLE_MIN_SLOPE          6.0f
#define DEFAULT_TABLE_MAX_SLOPE          6.0f

#define HIT_SHAPE_DETAIL_LEVEL           7.0f // static detail level to approximate ramps and rubbers for the physics/collision code

//#define PRINT_DEBUG_COLLISION_TREE // print collision acceleration structure info (will slow down debugging startup time if enabled)

/*
 * NOTE ABOUT VP PHYSICAL UNITS:
 *
 * By convention, 50 VP length unit (U) corresponds to 1"1/16 (standard ball size)
 *   1 U = 1.0625 / 50 inches = .53975 mm = 5.3975E-4 m,   or approximately  1 m = 1852.71 U
 *
 * For historical reasons, one VP time unit (T) corresponds to 0.01s
 *   1 T = 10 ms = 0.01 s,            or   1 s = 100 T
 *
 * Therefore, Earth gravity in VP units can be computed as
 *   g  =  9.81 m/s^2  =  1.81751 U/T^2
 *
 * For historical reason, 1 VP mass unit is defined as the mass of a standard ball, that is to say 80g.
 *
 * see def.h for exact helper conversion macros
 */
#define GRAVITYCONST 1.81751f

// Collisions:
//
// test near zero conditions in linear, well behaved, conditions
#define C_PRECISION 0.01f
// tolerance for line segment endpoint and point radii collisions
#define C_TOL_ENDPNTS 0.0f
#define C_TOL_RADIUS 0.005f
// Physical Skin ... postive contact layer. Any contact (collision) in this layer reports zero time.
// layer is used to calculate contact effects ... beyond this and objects pass through each other
// Default 25.0
#define PHYS_SKIN 25.0 //!! seems like this mimics the radius of the ball -> replace with radius where possible?
#define DEFAULT_BALL_SIZE 25.f
// Layer outside object which increases it's size for contact measurements. Used to determine clearances.
// Setting this value during testing to 0.1 will insure clearance. After testing set the value to 0.005
// Default 0.01
#define PHYS_TOUCH 0.05
// Low Normal speed collison is handled as contact process rather than impulse collision
#define C_LOWNORMVEL 0.0001f
#define C_CONTACTVEL 0.099f
// Trigger/kicker volumes (V10_9): a ball whose volume state does not match its side of the edge reports an event only beyond
// this distance, so a ball the last event left on the edge (float rounding of the event position) does not flip back
#define C_VOLUME_EDGE_TOL 0.01f
// V10_9: triangles whose smallest height (VPU) is below this are dropped (normal too imprecise)
#define C_THIN_TRIANGLE_HEIGHT 0.05

// Experimental, on top of the V10_9 profile (constants are uncalibrated guesses, to be fitted against real tables):
// - contacts (flippers included) apply rolling resistance (C_ROLLING_RESISTANCE)
// - spin friction about the contact normal (mu * C_CONTACT_PATCH_RADIUS): a point contact cannot stop a ball spinning in place
// - spin friction between balls acts on their relative spin
//#define NEW_PHYSICS

// Physics behavior profile, selected per table (PinTable::m_physicProfile): V10_8 reproduces the VPX 10.8 physics, V10_9
// enables the fixes below. Ball/ball contacts did not exist in 10.8 and use the V10_9 contact model under both profiles
// (except the resting ball spin heuristic, see below, which V10_8 also applies to them).
//
// V10_9 fixes (V10_8 keeps the legacy behavior):
// - Slow shallow touches (bnd <= PHYS_TOUCH, |bnv| <= C_CONTACTVEL) of LineSeg/Hit3DPoly reported a fake hittime bnd*10+0.5,
//   nearly always > dtime and dropped: no contact until actual penetration, and the remaining fake times corrupted the event
//   ordering. They report hittime 0 (as HitBall does for its touch layer).
// - Contact friction cone: -m(g.n) was the only normal force estimate (~0 on walls, none on the top glass). The friction
//   impulse is bounded by mu*m*(the normal delta-v the contact applied this step).
// - Sliding contact friction applies the full slip-removing impulse (Coulomb clamped), not dtime times it (step dependent).
// - Contact mass handling: HandleStaticContact mixed impulse and velocity units in its normal impulse, SurfaceAcceleration
//   divided the gravity by the mass (no change for the default mass 1).
// - Ball/ball contacts are resolved before the other contacts (PhysicsEngine), and static contacts also cancel the normal
//   velocity change of the contacts resolved before them in the same pass (m_contactDeltaV: friction part of static contacts,
//   all of ball/ball contacts): the friction stopping the spin of a ball pressed against a ball or wall (spin the playfield
//   friction gives it every step) pushed it up, and the ball climbed off the playfield until it dropped back.
// - Resting ball spin heuristic (C_BALL_SPIN_HACK) off, contact friction bleeds the spin of resting balls:
//   - the PhysicsSimulateCycle quench stopped a pinned ball's spin ~10x faster than friction and kept a spinning ball from
//     rolling off
//   - the ApplyFriction static branch clause "normVel <= 0.025" tested the post-contact residual ~ -m(g.n)dtime, i.e. the
//     normal orientation: walls got static (acceleration-directed) friction despite real slip; they get slip-directed friction
// - Flipper moment of inertia from the real flipper shape instead of a rod (coil torque and ball response included): changes
//   the swing speed and the kick/bounce.
// - HitFlipper::Contact: the static friction response used a negative flipper inertia; the gap acceleration used the ball's
//   contact point acceleration (centripetal term >= 0 along the normal: a spinning ball lost its support) instead of its
//   center's; sliding friction applied dtime times the slip-removing impulse (as static contacts did); the rotating normal
//   term used the contact point velocity (spin included) instead of the center's, and the gap missed the curvature of the
//   rotating normal (-R w^2): a ball on a swinging flipper got too little support and bounced off it as a collision.
// - A slow ball embedded deeper than PHYS_TOUCH in the playfield was ignored (could sink through); it collides.
// - HitLineZ/HitLine3D (wall corners, ramp and primitive edges): a fast ball already overlapping got a negative hit time and
//   no hit; it collides at time 0, as with all other colliders.
// - Ramp side walls were LineSeg rectangles subdivided along the slope; segments from the high to the low end got swapped
//   height windows, so the wall was dead wherever the floor left the window (balls on steep sections escaped, balls below
//   were phantom-blocked). Walls are the exact sloped quads (two single-sided HitTriangle faces and edge joints).
// - Trigger/kicker volume edge events moved the ball forward by STATICTIME*vel (a displacement no velocity integrated) so the
//   edge was not reported again. The hit tests report only the crossing the ball's volume state expects (leaving if inside,
//   entering if not), with C_VOLUME_EDGE_TOL against flipping back on the edge.
// - Non-legacy kicker capture height: (zlow + ball radius) * hit accuracy, on a raised surface far below what the kicker bevel
//   lets the ball reach (slow balls circled forever). It is zlow + ball radius * hit accuracy (same on the playfield, zlow 0).
// - Gate/spinner margins used PHYS_SKIN (25, the default ball radius) whatever the ball size: the axis/blocking segments were
//   extended by it (bigger balls clipped through the ends, smaller ones hit beyond them), the wire/plate contact zone used it
//   as margin with a fixed 0..50 gate height window (big balls passed through the wire). They use the actual ball radius
//   (LineSeg::m_ballRadiusEndTolerance, SwingLamina::IsInsideZone) and the swept wire/plate height, also reached with the
//   actual ball radius (LineSeg::m_ballRadiusHeightTolerance) for the one-way blocking segment, the gate Hit crossing region
//   and the spinner axis segments: balls pass below a high mounted gate or spinner.
// - Gates (wire/plate model): a one-way gate pushed against its open limit let the ball through the wire; a two-way gate
//   bounced it with the default material instead of the gate's, fired extra Hit events and left it inside the wire. Both
//   bounce it once with the gate's elasticity/friction/scatter (Hit events stay the axis crossings) and push it out. The
//   one-way blocking segment follows Gate.Collidable/Gate.Move at runtime, Gate.TwoWay is followed at runtime. The bracket
//   side plates holding the axle are colliders (Gate::AddBracketColliders, visible gates only; 10.8: a thin post per axis end
//   from the surface to the axle). The bounding box covers the wire/plate swinging to both sides (Gate.TwoWay can change at
//   runtime, gates are static colliders).
// - Triangles thinner than C_THIN_TRIANGLE_HEIGHT are dropped (imprecise normal).
// - Wall collisions (Collide3DWall) bound the friction by the whole applied normal impulse (post-restitution, 1+elasticity
//   times the 10.8 one), as flipper and ball/ball collisions: friction acts during the rebound too. Affects the hits whose
//   friction reaches its bound (friction below about (tangential / normal speed) / 3.5: shallow hits, rubbers included);
//   elastic ones lose more speed along the wall.
// - Ball/ball collisions (HitBall::Collide):
//   - resting-scale impact speed (no script event, no restitution, no overlap correction on shallow overlap): at least 1.4
//     steps of gravity instead of a fixed 0.25 (the same at the default gravity), which the per-step gravity impact of a stack
//     exceeds from 1.4x the default gravity on (stack jitter)
//   - overlap correction: the hit ball moved by half the overlap of its own last collision (m_coll) instead of this one;
//     both balls move by this overlap (C_BALL_SEPARATION_GAIN/LIMIT), split by inverse mass (a ball locked in a kicker: none)
//   - restitution C_BALL_BALL_RESTITUTION (0.9) instead of 0.8 (hardened steel): a head-on hit on a resting ball passes on
//     95% of the speed instead of 90%
//   - Coulomb friction (C_BALL_BALL_FRICTION, bounded by mu times the normal impulse), as ball/ball contacts: spin exchange
//
// Not profile gated (new in 10.9):
// - Ball/ball contacts (HitBall::Contact): friction relative to the other ball's motion (was: a static surface), with
//   C_BALL_BALL_FRICTION (was 0.3). A contact cancels at most a contact-scale approach (C_CONTACTVEL plus a step of gravity
//   and nudge), not all of it: an impact received in the same cycle (a ball hit into a resting pair) reaches the other ball
//   through their collision (Newton's cradle).
// - Plunger model (sensor position/velocity, auto-plunger release detection, fire normalization) and cabinet nudge
//   (slope-projected acceleration). The nudge pseudo-force (PhysicsEngine::GetFrameAcceleration, zero without an active
//   nudge) also feeds the static friction slip acceleration, HandleStaticContact's external force anticipation,
//   HitFlipper::Contact's gap criterion and the V10_8 friction cone: a resting ball resists a sustained nudge up to mu*N
//   instead of creeping.
enum class PhysicProfile : int
{
   V10_8 = 0,
   V10_9 = 1,
};

// contact dissipation (initial guesses, to be calibrated with help of real tables)
#define C_BALL_BALL_FRICTION 0.1f // Coulomb friction between two balls: contacts, and collisions with V10_9. Estimate, see docs/PhysicsConstants.md
#define C_BALL_SEPARATION_GAIN 0.9875f // V10_9 ball/ball collision overlap correction gain (as C_DISP_GAIN: leaves the pair touching)
#define C_BALL_SEPARATION_LIMIT 5.0f   // max correction per collision (VPU)
#define C_BALL_BALL_RESTITUTION 0.9f   // V10_9 ball/ball collision restitution (V10_8: 0.8). Estimate, see docs/PhysicsConstants.md
#ifdef NEW_PHYSICS
 #define C_CONTACT_PATCH_RADIUS 0.3f // ball contact patch radius (VPU, estimate ~0.15 mm): spin friction about the normal = mu * radius * normal force
 #define C_ROLLING_RESISTANCE 0.002f // rolling resistance coefficient C_rr (torque = C_rr * radius * normal force), initial guess
#endif

// embedding corrections: push embedded balls back out
#define C_EMBEDSHOT_PLANE // push pos up if ball embedded in plane
#define C_EMBEDDED 0.0f   // can be undefd
#define C_EMBEDSHOT 0.05f
// Contact displacement corrections, hard ridgid contacts i.e. steel on hard plastic or hard wood
#define C_DISP_GAIN 0.9875f // can be undefd
#ifdef C_DISP_GAIN
 #define C_DISP_LIMIT 5.0f
#endif

// old workarounds
// Have special cases for balls that are determined static? (C_DYNAMIC is kind of a counter for detection) -> does not work stable enough anymore nowadays
//#define C_DYNAMIC 2
// choose only one of these two heuristics:
#define C_BALL_SPIN_HACK // original ball spin reduction code, based on automatic detection/heuristic of resting balls (V10_8 only)
//#define C_BALL_SPIN_HACK2 0.1 // dampens ball spin on collision contacts and at the same time very slow moving balls (smaller = less damp)

// trigger/kicker boundary crossing hysterisis, also slow/static ball<->ball and to some extent general ball<->object interactions
#define STATICTIME 0.02f // smallest time/intersection difference allowed in the simulation, if amount of all intersections found within that smaller timeframe is > STATICCNTS
#define STATICCNTS 10    // 0=always clamp to the minimum STATICTIME difference, no exceptions, will/should lead to more penetration!

// Flippers:
#define C_INTERATIONS 20 // Precision level and cycles for interative calculations // acceptable contact time ... near zero time
