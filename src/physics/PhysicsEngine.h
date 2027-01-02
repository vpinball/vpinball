// license:GPLv3+

#pragma once

#include <functional>

#include "physics/kdtree.h"
#include "physics/quadtree.h"
#include "physics/AsyncDynamicQuadTree.h"
#include "physics/collideex.h"
#include "physics/cabinet/PlumbHandler.h"
#include "physics/physconst.h"

class BallControl;
class InputAction;
class PlungerHandler;

class PhysicsEngine final
{
public:
   PhysicsEngine(PinTable *const table);
   ~PhysicsEngine();

   void SetGravity(float slopeDeg, float strength);
   const Vertex3Ds& GetGravity() const { return m_gravity; } // Gravity expressed in VP units. Earth gravity 9.81 m.s^-2 is approximately 1.81751 VPU.VPT^-2 (see physconst.h)

   // Only supported for UI for the time being. With reuseColliders, the parts' existing colliders are
   // kept instead of being released/rebuilt (valid when the parts were not modified, e.g. selection changes)
   void SetDynamic(IEditable *editable) { GetUIQuadTree()->SetDynamic(editable); }
   void SetDynamic(const vector<IEditable *> &editables, bool reuseColliders) { GetUIQuadTree()->SetDynamic(editables, reuseColliders); }
   void SetStatic(IEditable *editable) { GetUIQuadTree()->SetStatic(editable); }
   bool IsStatic(IEditable *editable) { return GetUIQuadTree()->IsStatic(editable); }

   // Allow to update/add/remove parts after initial setup (live edit). Editing suspends the simulation,
   // immediately updates the colliders (they may be displayed in the editor), and defers the static
   // quadtree rebuild to the next physics update (see FlushStaticQuadTree)
   void Update(IEditable *editable);
   void Add(IEditable *editable);
   void Remove(IEditable *editable);

   // Add or remove a ball collider, as a consequence of PhysicSetup/Release
   // Balls are the only parts which do not own their collider: their HitBall is a member,
   // registered through here (all the other parts own their colliders, see IHitable)
   void AddCollider(HitObject * collider, const bool isUI);
   void RemoveCollider(HitObject * collider, const bool isUI);
   void CollectColliders(IEditable *editable, vector<HitObject *> *hitObjects, bool isUI);

   void OnFinishFrame();

   void StartPhysics();
   // Starts the simulation at an explicit timestamp using a virtual clock (no wall-clock/input/anti-hang logic).
   // Used by HeadlessSim so the simulation is deterministic and independent of SDL timers.
   void StartPhysicsAt(uint64_t startTimeUs);
   void UpdatePhysics(uint64_t targetTimeUs);
   void SkipTime(uint64_t durationUs); // Shifts the whole game forward in time, as after a pause: the duration is not simulated

   bool IsBallCollisionHandlingSwapped() const { return m_swap_ball_collision_handling; }
   bool RecordContact(const CollisionEvent& newColl);

   // Optional collision/contact observation hooks (called on the game logic thread from PhysicsSimulateCycle,
   // never from rendering/UI threads and without requiring a Player or renderer). Passing an empty callback
   // removes the hook and leaves physics behavior unchanged.
   //
   // CollisionObserver is invoked for each non-contact ball/hit-object collision at the point where
   // HitObject::Collide is processed (ball/ball pairs are reported once; contacts are not mixed in here).
   // ContactObserver is invoked for each recorded contact record as Contact is processed. This is the raw
   // contact stream: resting contacts are reported on every physics step where they remain active, and a
   // free ball/ball pair emits one record per ball, so callers that only want significant impacts should
   // filter/coalesce on their side.
   //
   // The event provides m_ball (HitBall*, model ball at m_ball->m_pBall, Ball*), m_obj (HitObject*, editable at
   // m_obj->m_editable, whose name is m_obj->m_editable->GetName()), m_hitdistance, m_hitnormal, m_hitvel,
   // m_hittime and m_isContact. Engine::GetCurrentTime()/GetTimeMsec() give the current simulated timestamp.
   using CollisionObserver = std::function<void(const CollisionEvent&)>;
   void SetCollisionObserver(CollisionObserver observer);
   void SetContactObserver(CollisionObserver observer);

   void RayCast(const Vertex3Ds &source, const Vertex3Ds &target, const bool uiCast, vector<HitTestResult> &vhoHit);

   void ResetStats() { m_phys_max = 0; m_phys_max_iterations = 0; m_count = 0; m_phys_total_iterations = 0; }
   void ResetPerFrameStats();
   int GetPerfNIterations() const { return m_phys_iterations; }
   int GetPerfLengthMax() const { return m_phys_max; }
   string GetPerfInfo(bool resetMax);

   const vector<HitObject *>& GetHitObjects() const { return m_hitoctree.GetHitObjects(); }
   const vector<HitObject *> &GetUIHitObjects(IEditable *editable);

   bool IsStarted() const { return m_physicsStarted; }
   uint64_t GetStartTime() const { return m_startTime_usec; }
   uint64_t GetCurrentTime() const { return m_curPhysicsFrameTime; }

   // Table being simulated
   PinTable *GetTable() const { return m_table; }

   // Physics behavior profile (see physconst.h), fixed when the engine is created as the colliders and movers are built for it:
   // a change of the table's profile applies the next time the table is played
   PhysicProfile GetPhysicProfile() const { return m_physicProfile; }
   bool IsPhysicProfile(PhysicProfile profile) const { return m_physicProfile == profile; }
   // Profile of an engine created for the table: the table's, or V10_9 in NEW_PHYSICS builds (which build on it)
   static PhysicProfile ResolvePhysicProfile(const PinTable *table);

   // Simulated time, updated by UpdatePhysics
   uint32_t GetTimeMsec() const { return m_time_msec; }
   double GetTimeSec() const { return m_time_sec; }

   // Balls registered in the simulation
   const vector<HitBall *> &GetBalls() const { return m_vballs; }

   // True when the player added an implicit (non collidable) playfield mesh, meaning the ground HitPlane must be simulated
   void SetImplicitPlayfieldMesh(const bool hasImplicitMesh) { m_implicitPlayfieldMesh = hasImplicitMesh; }

   // Last simulated time at which a ball hit the plunger vicinity (feedback for UI and toys)
   uint32_t GetLastPlungerHit() const { return m_lastPlungerHit; }
   void NotifyPlungerBallContact() { m_lastPlungerHit = m_time_msec; }

   // Access to the player services used by the physics objects. These are no-ops / null
   // when there is no active player (e.g. headless simulation).
   BallControl *GetBallControl() const;
   PlungerHandler *GetPlungerHandler() const;
   InputAction *GetLaunchBallAction() const;
   Vertex2D GetCabinetAcceleration() const;
   // Source of the cabinet acceleration when there is no player nudge handler (tests, headless runs), in m/s^2
   void SetCabinetAcceleration(const Vertex2D &acceleration) { m_cabinetAcceleration = acceleration; }
   // Fictitious acceleration experienced by the balls in the non-inertial cabinet frame (the nudge
   // pseudo-force HitBall::UpdateVelocities injects as a delta-v each step): -a_cabinet with its
   // front/back component slope-projected onto the playfield, in VPU/VPT^2. Zero without a nudge.
   Vertex3Ds GetFrameAcceleration() const;
   void PlayBallBallRumble(float impactSpeed) const;
   void PlaySlingshotRumble() const;
   void PlayFlipperContactRumble(float impactSpeed) const;
   void PlayPlungerRumble(float fireSpeed) const;
   void PlayPlungerLaunchRumble(float impact) const;

   VPX::Physics::PlumbHandler m_plumbHandler;

private:
   void AddCabinetBoundingHitShapes(PinTable *const table);
   void PhysicsSimulateCycle(float dtime); // Perform continuous collision detection for the given amount of delta time

   void ReleaseVHO(const vector<HitObject *> &vho, bool isUI);

   void AddStaticColliders(IEditable *editable); // Create the gameplay colliders of an editable and add them to the static quadtree's hit object list
   void ReleaseStaticColliders(IEditable *editable); // Release the gameplay colliders of an editable and remove them from the static quadtree's hit object list
   void RegisterHitObject(HitObject *hitObject); // Register a collider with the simulation (flippers, plungers, movers)
   void UnregisterHitObject(HitObject *hitObject); // Unregister a collider from the simulation (flippers, plungers, movers)
   void FlushStaticQuadTree(); // Rebuild the static quadtree structure after its hit object list was modified (colliders are kept up to date)

   PinTable *const m_table;
   const PhysicProfile m_physicProfile; // See GetPhysicProfile

   Vertex3Ds m_gravity;

   Vertex2D m_cabinetAcceleration = Vertex2D(0.f, 0.f); // Cabinet acceleration without a player nudge handler (see SetCabinetAcceleration), m/s^2 in the horizontal cabinet plane

   vector<HitBall *> m_vballs; // Balls registered in the simulation (add/remove through AddCollider/RemoveCollider)

   bool m_cycleGuardReported = false; // The progress guard of PhysicsSimulateCycle was hit (logged once)
   bool m_implicitPlayfieldMesh = false; // An implicit playfield mesh was created, the ground HitPlane must be hit tested

   uint32_t m_time_msec = 0; // Simulated time in milliseconds, published to the player when present
   double m_time_sec = 0.0; // Simulated time in seconds, published to the player when present

   uint32_t m_lastPlungerHit = 0;

   unsigned int m_physicsMaxLoops;

   bool m_swap_ball_collision_handling = false; // Swaps the order of ball-ball collision handling around each physics cycle (in regard to the RLC comment block in quadtree.cpp (hopefully ;)))

   bool m_recordContacts = false; // flag for DoHitTest()
   vector<CollisionEvent> m_contacts;
   CollisionObserver m_collisionObserver;
   CollisionObserver m_contactObserver;

   bool m_physicsStarted = false; // True once StartPhysics initialized the simulation timestamps
   bool m_virtualClock = false; // True when started through StartPhysicsAt (HeadlessSim): skip wall-clock/real-time branches
   uint64_t m_startTime_usec = 0; // Time when the simulation started (creation of this object)
   uint64_t m_curPhysicsFrameTime = 0; // Time where the last machine simulation (physics, timers, scripts,...) stopped
   uint64_t m_nextPhysicsFrameTime = 0; // Time at which the next physics update should be
   uint64_t m_lastFlipTime = 0;

   unsigned int m_onUpdatePhysicsMsgId;

   vector<class HitFlipper *> m_vFlippers;
   vector<class HitPlunger *> m_vPlungers;

public:
   void OnBallWallHit(const class HitBall& ball, const Vertex3Ds& hitNormal, const float impactSpeed); // a ball hitting static geometry, offered to the plungers (shooter lane end)

private:
   HitPlane m_hitPlayfield; // HitPlanes cannot be part of octree (infinite size)
   HitPlane m_hitTopGlass;

   vector<MoverObject *> m_vmover; // moving objects for physics simulation

   vector<HitObject *> m_cabinetHitObjects; // Colliders bounding the playfield, owned by this engine as they are not contributed by a part (see AddCabinetBoundingHitShapes)

   /*HitKD*/ HitQuadtree m_hitoctree;
   bool m_staticQuadTreeDirty = false; // Hit object list of m_hitoctree was modified without rebuilding its structure (rebuilt lazily, see FlushStaticQuadTree)
#ifdef USE_EMBREE
   HitQuadtree m_hitoctree_dynamic; // should be generated from scratch each time something changes
#else
   HitKD m_hitoctree_dynamic; // should be generated from scratch each time something changes
#endif

   // The UI quadtree is a single quadtree with all the hit objects expressed in the playfield space: parts in a
   // non playfield reference space bake their space to playfield transform into their UI colliders (see SceneLayout)
   AsyncDynamicQuadTree *GetUIQuadTree(); // Trigger UI quadtree creation/update
   AsyncDynamicQuadTree* m_UIQuadTtree = nullptr;

   // Physics stats
   uint32_t m_phys_iterations = 0;
   uint32_t m_phys_max_iterations = 0;
   uint32_t m_phys_max = 0;
   uint64_t m_phys_total_iterations = 0;
   uint64_t m_count = 0; // Number of frames included in the total variant of the counters

#ifdef DEBUGPHYSICS
public:
   uint32_t c_hitcnts;
   uint32_t c_collisioncnt;
   uint32_t c_contactcnt;
   #ifdef C_DYNAMIC
   uint32_t c_staticcnt;
   #endif
   uint32_t c_embedcnts;
   uint32_t c_timesearch;

   uint32_t c_traversed;
   uint32_t c_tested;
   uint32_t c_deepTested;
#endif
};
