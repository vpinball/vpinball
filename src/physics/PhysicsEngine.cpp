// license:GPLv3+

#include "core/stdafx.h"

#include <iomanip>

#include "PhysicsEngine.h"

#include "hitflipper.h"
#include "hitplunger.h"

#include "input/PlungerHandler.h"
#include "physics/cabinet/NudgeHandler.h"
#include "plugins/MsgPlugin.h"
#include "plugins/VPXPlugin.h"
#include "core/VPXPluginAPIImpl.h"
#include "ui/live/LiveUI.h"

#include "utils/ushock_output.h"

#include "parts/ball.h"

PhysicsEngine::PhysicsEngine(PinTable *const table)
   : m_plumbHandler(table->GetSettings())
   , m_table(table)
   , m_physicProfile(ResolvePhysicProfile(table)) // Before the colliders are created (below), which are built for it
   , m_hitPlayfield(table)
   , m_hitTopGlass(table)
   , m_hitoctree(this)
   , m_hitoctree_dynamic(this)
{
   m_physicsMaxLoops = table->m_PhysicsMaxLoops == 0xFFFFFFFFu ? 0 : table->m_PhysicsMaxLoops * (10000 / PHYSICS_STEPTIME) /*2*/;
   m_contacts.reserve(8);

   // Collect all hit objects
   const FRect3D tableBounds = table->GetBoundingBox();
   m_hitoctree.SetBounds(FRect(tableBounds.left, tableBounds.right, tableBounds.top, tableBounds.bottom)); // Limit to table bounds as we don't expect to play outside of it
   vector<HitObject *> &hitObjects = m_hitoctree.BeginReset();
   hitObjects.clear();
   for (IEditable *const pe : table->GetParts())
      CollectColliders(pe, &hitObjects, false);

   AddCabinetBoundingHitShapes(table);
   hitObjects.insert(hitObjects.end(), m_cabinetHitObjects.begin(), m_cabinetHitObjects.end());
   for (HitObject *const pho : hitObjects)
      RegisterHitObject(pho);

   PLOGI << "Initializing octree"; // For profiling
   m_hitoctree.EndReset();
   m_hitoctree.Finalize();
   #if !defined(NDEBUG) && defined(PRINT_DEBUG_COLLISION_TREE)
      m_hitoctree.DumpTree(0);
   #endif

   m_onUpdatePhysicsMsgId = g_pplayer ? g_pplayer->m_pluginAPI.GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_UPDATE_PHYSICS) : 0;

#ifdef DEBUGPHYSICS
   c_hitcnts = 0;
   c_collisioncnt = 0;
   c_contactcnt = 0;
   #ifdef C_DYNAMIC
   c_staticcnt = 0;
   #endif
   c_embedcnts = 0;
   c_timesearch = 0;

   c_traversed = 0;
   c_tested = 0;
   c_deepTested = 0;
#endif
}

PhysicProfile PhysicsEngine::ResolvePhysicProfile(const PinTable *const table)
{
#ifdef NEW_PHYSICS
   return PhysicProfile::V10_9; // NEW_PHYSICS is experimental, on top of the V10_9 fixes (see physconst.h)
#else
   return table->m_physicProfile;
#endif
}

PhysicsEngine::~PhysicsEngine()
{
   delete m_UIQuadTtree;

   // The contributed hit objects are released by their parts' PhysicRelease (balls untrack their member-owned HitBall)
   ReleaseVHO(m_hitoctree_dynamic.GetHitObjects(), false);
   ReleaseVHO(m_hitoctree.GetHitObjects(), false);
   for (HitObject *const ho : m_cabinetHitObjects)
      delete ho;

   if (g_pplayer)
      g_pplayer->m_pluginAPI.ReleaseMsgID(m_onUpdatePhysicsMsgId);
}

void PhysicsEngine::ReleaseVHO(const vector<HitObject *> &vho, bool isUI)
{
   // Collect the contributing editables first: PhysicRelease deletes their hit objects, so the
   // references in vho can not be dereferenced anymore once an editable has been released
   vector<IEditable *> editables;
   for (HitObject *const ho : vho)
      if (ho != nullptr && FindIndexOf(editables, ho->m_editable) == -1)
         editables.push_back(ho->m_editable);
   for (IEditable *const editable : editables)
      if (auto ph = editable->GetIHitable(); ph)
         ph->PhysicRelease(this, isUI);
}

void PhysicsEngine::SetGravity(float slopeDeg, float strength)
{
   m_gravity.x = 0;
   m_gravity.y = sinf(ANGTORAD(slopeDeg)) * strength;
   m_gravity.z = -cosf(ANGTORAD(slopeDeg)) * strength;
}

void PhysicsEngine::Update(IEditable *editable)
{
   // Editable parts without physics (timers, light sequencers, part groups,...)
   if (editable->GetIHitable() == nullptr)
      return;

   // Modifying physics suspends the simulation, allowing for interactive edit with a deferred quadtree rebuild
   if (g_pplayer)
      g_pplayer->SetPlayState(false);

   // The UI quadtree is updated immediately as it supports interactive picking
   GetUIQuadTree()->Update(editable);

   // The gameplay colliders are also updated immediately (they may be displayed in the editor)
   // but the static quadtree rebuild is deferred as it is a lengthy operation (see FlushStaticQuadTree)
   if (editable->GetItemType() != eItemBall) // Balls manage their own HitBall in the dynamic quadtree
   {
      ReleaseStaticColliders(editable);
      AddStaticColliders(editable);
      m_staticQuadTreeDirty = true;
   }
}

void PhysicsEngine::Add(IEditable *editable)
{
   assert(editable->GetIHitable() != nullptr);

   // Modifying physics suspends the simulation, allowing for interactive edit with a deferred quadtree rebuild
   if (g_pplayer)
      g_pplayer->SetPlayState(false);

   AddStaticColliders(editable);
   m_staticQuadTreeDirty = true;

   if (m_UIQuadTtree)
      m_UIQuadTtree->AddEditable(editable);
}

void PhysicsEngine::Remove(IEditable* editable)
{
   assert(editable->GetIHitable() != nullptr);

   // Modifying physics suspends the simulation, allowing for interactive edit with a deferred quadtree rebuild
   if (g_pplayer)
      g_pplayer->SetPlayState(false);

   ReleaseStaticColliders(editable);
   m_staticQuadTreeDirty = true;

   if (m_UIQuadTtree)
      m_UIQuadTtree->Remove(editable);
}

void PhysicsEngine::AddStaticColliders(IEditable *editable)
{
   // Collect the editable's colliders and add them to the gameplay quadtree (balls insert and own their HitBall through AddCollider)
   vector<HitObject *> hitObjects;
   CollectColliders(editable, &hitObjects, false);
   for (HitObject *const pho : hitObjects)
      RegisterHitObject(pho);
   vector<HitObject *> &vho = m_hitoctree.BeginReset();
   vho.insert(vho.end(), hitObjects.begin(), hitObjects.end());
}

void PhysicsEngine::ReleaseStaticColliders(IEditable *editable)
{
   IHitable *const ph = editable->GetIHitable();
   // Unregister the part's colliders (flippers, plungers, movers) while they are still alive
   for (HitObject *const ho : ph->GetHitObjects(false))
      UnregisterHitObject(ho);
   vector<HitObject *> &vho = m_hitoctree.BeginReset();
   std::erase_if(vho, [editable](HitObject *ho) { return ho->m_editable == editable; });
   ph->PhysicRelease(this, false); // Deletes the colliders contributed by the part (balls remove their HitBall from the dynamic quadtree through RemoveCollider)
}

void PhysicsEngine::RegisterHitObject(HitObject *hitObject)
{
   if (hitObject->GetType() == eFlipper)
      m_vFlippers.push_back(static_cast<HitFlipper *>(hitObject));
   else if (hitObject->GetType() == ePlunger)
      m_vPlungers.push_back(static_cast<HitPlunger *>(hitObject));
   if (MoverObject *const pmo = hitObject->GetMoverObject(); pmo && pmo->AddToList()) // Spinner, Gate, Flipper, Plunger (ball is added separately on each create ball)
      m_vmover.push_back(pmo);
}

void PhysicsEngine::UnregisterHitObject(HitObject *hitObject)
{
   if (hitObject->GetType() == eFlipper)
      RemoveFromVectorSingle(m_vFlippers, static_cast<HitFlipper *>(hitObject));
   else if (hitObject->GetType() == ePlunger)
      RemoveFromVectorSingle(m_vPlungers, static_cast<HitPlunger *>(hitObject));
   if (MoverObject *const pmo = hitObject->GetMoverObject(); pmo && pmo->AddToList())
      RemoveFromVectorSingle(m_vmover, pmo);
}

void PhysicsEngine::FlushStaticQuadTree()
{
   if (m_staticQuadTreeDirty)
   {
      m_staticQuadTreeDirty = false;
      m_hitoctree.EndReset();
   }
}

void PhysicsEngine::AddCollider(HitObject *collider, const bool isUI)
{
   assert(collider->m_editable != nullptr);
   // Only balls route through here: all the other colliders are owned by their contributing part (see IHitable::AddHitObject)
   assert(!isUI && (collider->GetType() == eBall));
   collider->SetPhysics(this); // Also its mover
   collider->CalcHitBBox();
   HitBall *const hitBall = static_cast<HitBall *>(collider);
   m_vmover.push_back(&hitBall->m_mover); // balls are always added separately to this list!
   m_vballs.push_back(hitBall);
   m_hitoctree_dynamic.Insert(collider);
   //assert(collider->m_hitBBox.left >= -100000); // Invalid bound
}

void PhysicsEngine::RemoveCollider(HitObject * collider, const bool isUI)
{
   assert(collider->GetType() == eBall); // Ball are the only object owning its HitObject, therefore the only one allowed to call here
   if (!isUI)
   {
      RemoveFromVectorSingle<MoverObject *>(m_vmover, &static_cast<HitBall *>(collider)->m_mover);
      RemoveFromVectorSingle(m_vballs, static_cast<HitBall *>(collider));
      m_hitoctree_dynamic.Remove(collider);
   }
}

void PhysicsEngine::CollectColliders(IEditable *editable, vector<HitObject *> *hitObjects, bool isUI)
{
   if (auto ph = editable->GetIHitable(); ph)
   {
      ph->PhysicSetup(this, isUI);
      for (HitObject *const ho : ph->GetHitObjects(isUI))
         // Balls register their HitBall with the dynamic quadtree & movers themselves (see PhysicsEngine::AddCollider):
         // only UI picking collects it as a static collider
         if (isUI || (ho->GetType() != eBall))
            hitObjects->push_back(ho);
   }
}

void PhysicsEngine::AddCabinetBoundingHitShapes(PinTable *const table)
{
   // TODO these are the only colliders that are added without an associated editable. We could enforce one here to guarantee m_editable != nullptr and simplify the code

   // simple outer borders: the side walls must follow the (possibly sloped) glass, so each is a
   // rectangular segment up to the lowest glass height, completed by a triangle wedge sealing the
   // gap up to the glass on its high end when the glass is sloped
   const auto addBound = [this](HitObject *const ho)
   {
      ho->SetPhysics(this);
      ho->CalcHitBBox();
      m_cabinetHitObjects.push_back(ho);
   };
   const float lowGlass = min(table->m_glassTopHeight, table->m_glassBottomHeight);
   addBound(new LineSeg(table, Vertex2D(table->m_right, table->m_top), Vertex2D(table->m_right, table->m_bottom), 0.f, lowGlass));
   addBound(new LineSeg(table, Vertex2D(table->m_left, table->m_bottom), Vertex2D(table->m_left, table->m_top), 0.f, lowGlass));
   addBound(new LineSeg(table, Vertex2D(table->m_right, table->m_bottom), Vertex2D(table->m_left, table->m_bottom), 0.f, table->m_glassBottomHeight));
   addBound(new LineSeg(table, Vertex2D(table->m_left, table->m_top), Vertex2D(table->m_right, table->m_top), 0.f, table->m_glassTopHeight));
   if (table->m_glassTopHeight != table->m_glassBottomHeight)
   {
      const float hiEndY = (table->m_glassTopHeight > table->m_glassBottomHeight) ? table->m_top : table->m_bottom;
      const float hiGlass = max(table->m_glassTopHeight, table->m_glassBottomHeight);
      for (const float x : { table->m_left, table->m_right })
      {
         const Vertex3Ds lowTop(x, table->m_top, lowGlass), lowBottom(x, table->m_bottom, lowGlass), high(x, hiEndY, hiGlass);
         Vertex3Ds rgv3D[3] = { lowTop, lowBottom, high };
         if (x == table->m_left)
            std::swap(rgv3D[1], rgv3D[2]); // HitTriangle is single-sided: face the playfield like the segments do
         HitTriangle *const wedge = new HitTriangle(table, rgv3D, m_physicProfile);
         if (wedge->IsDegenerate())
            delete wedge;
         else
            addBound(wedge);
      }
   }

   /*
   // playfield:
   Vertex3Ds * const rgv3D = new Vertex3Ds[4];
   rgv3D[3] = Vertex3Ds(table->m_left, table->m_top, 0.f);
   rgv3D[2] = Vertex3Ds(table->m_right, table->m_top, 0.f);
   rgv3D[1] = Vertex3Ds(table->m_right, table->m_bottom, 0.f);
   rgv3D[0] = Vertex3Ds(table->m_left, table->m_bottom, 0.f);
   Hit3DPoly * const ph3dpoly = new Hit3DPoly(table, rgv3D, 4); //!!
   ph3dpoly->SetFriction(table->m_overridePhysics ? table->m_fOverrideContactFriction : table->m_friction);
   ph3dpoly->m_elasticity = table->m_overridePhysics ? table->m_fOverrideElasticity : table->m_elasticity;
   ph3dpoly->m_elasticityFalloff = table->m_overridePhysics ? table->m_fOverrideElasticityFalloff : table->m_elasticityFalloff;
   ph3dpoly->m_scatter = ANGTORAD(table->m_overridePhysics ? table->m_fOverrideScatterAngle : table->m_scatter);
   addBound(ph3dpoly);
   */

   // playfield:
   m_hitPlayfield = HitPlane(table, Vertex3Ds(0, 0, 1), 0.f);
   m_hitPlayfield.SetPhysics(this); // copy assignment above does not preserve it
   m_hitPlayfield.SetFriction(table->m_overridePhysics ? table->m_fOverrideContactFriction : table->m_friction);
   m_hitPlayfield.m_elasticity = table->m_overridePhysics ? table->m_fOverrideElasticity : table->m_elasticity;
   m_hitPlayfield.m_elasticityFalloff = table->m_overridePhysics ? table->m_fOverrideElasticityFalloff : table->m_elasticityFalloff;
   m_hitPlayfield.m_scatter = ANGTORAD(table->m_overridePhysics ? table->m_fOverrideScatterAngle : table->m_scatter);

   // glass:
   Vertex3Ds glassNormal(0, table->m_bottom - table->m_top, table->m_glassBottomHeight - table->m_glassTopHeight);
   glassNormal.Normalize();
   const Vertex3Ds glassN(0, glassNormal.z, -glassNormal.y);
   m_hitTopGlass = HitPlane(table, glassN, glassN.Dot(Vertex3Ds(0, table->m_top, table->m_glassTopHeight)));
   m_hitTopGlass.SetPhysics(this); // copy assignment above does not preserve it
   m_hitTopGlass.m_elasticity = 0.2f;
}

bool PhysicsEngine::RecordContact(const CollisionEvent& newColl)
{
   if (m_recordContacts) // remember all contacts?
   {
      #ifdef USE_EMBREE
      const std::lock_guard<std::mutex> lg(mtx); // multiple threads may end up here and call push_back
      #endif
      m_contacts.push_back(newColl);
      return true;
   }
   return false;
}

void PhysicsEngine::SetCollisionObserver(CollisionObserver observer) { m_collisionObserver = std::move(observer); }
void PhysicsEngine::SetContactObserver(CollisionObserver observer) { m_contactObserver = std::move(observer); }

AsyncDynamicQuadTree *PhysicsEngine::GetUIQuadTree()
{
   if (m_UIQuadTtree == nullptr)
      m_UIQuadTtree = new AsyncDynamicQuadTree(this, m_table, true);
   return m_UIQuadTtree;
}

const vector<HitObject *> &PhysicsEngine::GetUIHitObjects(IEditable *editable) { return GetUIQuadTree()->GetHitObjects(editable); }

void PhysicsEngine::RayCast(const Vertex3Ds &source, const Vertex3Ds &target, const bool uiCast, vector<HitTestResult> &vhoHit)
{
   // Create a ray (ball) that travels in 3D space along the given ray, and find what it intersects with.
   HitBall ballT;
   ballT.m_d.m_pos = source;
   ballT.m_d.m_vel = target - source;
   ballT.m_d.m_radius = 0.01f;
   ballT.m_coll.m_hittime = 1.0f;
   ballT.CalcHitBBox(); // need to update here, as only done lazily

   if (uiCast)
   {
      GetUIQuadTree()->HitTestXRay(&ballT, vhoHit, ballT.m_coll);
   }
   else
   {
      FlushStaticQuadTree();
      m_hitoctree_dynamic.HitTestXRay(&ballT, vhoHit, ballT.m_coll);
      m_hitoctree.HitTestXRay(&ballT, vhoHit, ballT.m_coll);
   }

   // Sort result by distance from viewer
   std::ranges::sort(vhoHit.begin(), vhoHit.end(), [](const HitTestResult& a, const HitTestResult& b) { return a.m_time < b.m_time; });
}


void PhysicsEngine::ResetPerFrameStats()
{
   // Reset per frame debug counters
   m_phys_iterations = 0;

#ifdef DEBUGPHYSICS
   c_hitcnts = 0;
   c_collisioncnt = 0;
   c_contactcnt = 0;
   #ifdef C_DYNAMIC
   c_staticcnt = 0;
   #endif
   c_embedcnts = 0;
   c_timesearch = 0;

   c_traversed = 0;
   c_tested = 0;
   c_deepTested = 0;
#endif
}

void PhysicsEngine::OnFinishFrame()
{
   if (!m_virtualClock)
      m_lastFlipTime = SDL_GetTicksNS() / 1000;
}

void PhysicsEngine::StartPhysics()
{
   m_virtualClock = false;
   m_startTime_usec = SDL_GetTicksNS() / 1000;
   m_curPhysicsFrameTime = m_startTime_usec;
   m_nextPhysicsFrameTime = m_curPhysicsFrameTime + PHYSICS_STEPTIME;
   m_physicsStarted = true;

#ifdef PLAYBACK
   if (m_playback)
   {
      float physicsStepTime;
      ParseLog((LARGE_INTEGER*)&physicsStepTime, (LARGE_INTEGER*)&m_startTime_usec);
   }
#endif

#ifdef LOG
   PLOGD.printf("Step Time %llu", m_startTime_usec);
   PLOGD.printf("End Frame");
#endif
}

void PhysicsEngine::StartPhysicsAt(uint64_t startTimeUs)
{
   m_virtualClock = true;
   m_startTime_usec = startTimeUs;
   m_curPhysicsFrameTime = m_startTime_usec;
   m_nextPhysicsFrameTime = m_curPhysicsFrameTime + PHYSICS_STEPTIME;
   m_physicsStarted = true;
}

void PhysicsEngine::SkipTime(uint64_t durationUs)
{
   m_startTime_usec += durationUs;
   m_nextPhysicsFrameTime += durationUs;
   m_curPhysicsFrameTime += durationUs;
}

void PhysicsEngine::UpdatePhysics(uint64_t targetTimeUs)
{
   // Simulation can only run once it has been started (timestamps are set by StartPhysics)
   if (!m_physicsStarted)
      return;

   if (g_pplayer)
      g_pplayer->m_logicProfiler.EnterProfileSection(FrameProfiler::PROFILE_PHYSICS);
   uint64_t initial_time_usec = targetTimeUs;

   // DJRobX's crazy latency-reduction code
   uint64_t delta_frame = 0;
   #if !defined(ENABLE_BGFX)
   const bool virtualTime = m_virtualClock || (g_pplayer && g_pplayer->IsHeadlessSim());
   if (g_pplayer && !virtualTime && g_pplayer->m_minphyslooptime > 0 && m_lastFlipTime > 0)
   {
      // We want the physics loops to sync up to the frames, not
      // the post-render period, as that can cause some judder.
      delta_frame = initial_time_usec - m_lastFlipTime;
      initial_time_usec -= delta_frame;
   }
   #else
   const bool virtualTime = m_virtualClock || (g_pplayer && g_pplayer->IsHeadlessSim());
   #endif

   // When paused or after debugging, shift whole game forward in time
   // TODO not sure why we would need noTimeCorrect, as pause should already have shifted the timings
   if (g_pplayer && !virtualTime && (!g_pplayer->IsPlaying() || g_pplayer->m_noTimeCorrect))
   {
      const uint64_t curPhysicsFrameTime = m_startTime_usec + (uint64_t)(m_time_sec * 1000000.0);
      if (initial_time_usec > curPhysicsFrameTime)
      {
         // m_time_sec can lag m_curPhysicsFrameTime by up to one step: cap the shift so the frame boundary never overshoots the target
         const uint64_t timeShift = min(initial_time_usec - curPhysicsFrameTime, initial_time_usec > m_curPhysicsFrameTime ? initial_time_usec - m_curPhysicsFrameTime : (uint64_t)0);
         m_startTime_usec += timeShift;
         m_nextPhysicsFrameTime += timeShift;
         m_curPhysicsFrameTime += timeShift;
         g_pplayer->m_noTimeCorrect = false;
      }
   }

   // Walk a single physics step forward
   if (g_pplayer && g_pplayer->m_step)
   {
      m_curPhysicsFrameTime -= PHYSICS_STEPTIME;
      g_pplayer->m_step = false;
   }

#ifdef LOG
   const double timepassed = (double)(initial_time_usec - m_curPhysicsFrameTime) / 1000000.0;
   const float frametime =
   #ifdef PLAYBACK
      (!m_playback) ? (float)(timepassed * 100.0) : ParseLog((LARGE_INTEGER*)&initial_time_usec, (LARGE_INTEGER*)&m_nextPhysicsFrameTime);
   #else
      #define TIMECORRECT 1
      #ifdef TIMECORRECT
         (float)(timepassed * 100.0);
         // 1.456927f;
      #else
         0.45f;
      #endif
   #endif //PLAYBACK
   PLOGD.printf("Frame Time %.20f %u %u %u %u", frametime, initial_time_usec >> 32, initial_time_usec, m_nextPhysicsFrameTime >> 32, m_nextPhysicsFrameTime);
   PLOGD.printf("End Frame");
#endif

   if (g_pplayer && m_nextPhysicsFrameTime < initial_time_usec)
      g_pplayer->m_pluginAPI.BroadcastVPXMsg(m_onUpdatePhysicsMsgId, nullptr);

   // Rebuild the static quadtree if physics was edited while the simulation was suspended (live edit)
   FlushStaticQuadTree();

   while (m_nextPhysicsFrameTime < initial_time_usec) // loop here until physics (=simulated) time catches up to current real time, still staying behind real time by up to one physics emulation step
   {
      m_time_sec = max(m_time_sec, (double)(m_curPhysicsFrameTime - m_startTime_usec) / 1000000.0); // First iteration is done before precise time
      m_time_msec = (uint32_t)((m_curPhysicsFrameTime - m_startTime_usec) / 1000); // Get time in milliseconds for timers
      if (g_pplayer)
      {
         if (!virtualTime)
            g_pplayer->m_timeUpdateTimeStamp = SDL_GetTicksNS() / 1000;
         g_pplayer->m_time_sec = m_time_sec;
         g_pplayer->m_time_msec = m_time_msec;
      }

      m_phys_iterations++;

      // Get the time until the next physics tick is done, and get the time
      // until the next frame is done
      // If the frame is the next thing to happen, update physics to that
      // point next update acceleration, and continue loop

      const float physics_diff_time = (float)((double)(m_nextPhysicsFrameTime - m_curPhysicsFrameTime)*(1.0 / DEFAULT_STEPTIME));
      //const float physics_to_graphic_diff_time = (float)((double)(initial_time_usec - m_curPhysicsFrameTime)*(1.0 / DEFAULT_STEPTIME));

      //if (physics_to_graphic_diff_time < physics_diff_time)          // is graphic frame time next???
      //{
      //      PhysicsSimulateCycle(physics_to_graphic_diff_time);      // advance physics to this time
      //      m_curPhysicsFrameTime = initial_time_usec;               // now current to the wall clock
      //      break;  //this is the common exit from the loop          // exit skipping accelerate
      //}                     // some rare cases will exit from while()


      // DJRobX's crazy latency-reduction code: Artificially lengthen the execution of the physics loop by X usecs, to give more opportunities to read changes from input(s) (try values in the multiple 100s up to maximum 1000 range, in general: the more, the faster the CPU is)
      //                                        Intended mainly to be used if vsync is enabled (e.g. most idle time is shifted from vsync-waiting to here)
      // FIXME the initial idea of this implementation is somewhat defeated by the fact that in single threaded mode, the main thread is mostly stalled waiting for GPU (solved in multithreaded mode) => remove ?
      #if !defined(ENABLE_BGFX)
      if (g_pplayer && !virtualTime && g_pplayer->m_minphyslooptime > 0)
      {
         const uint64_t basetime = SDL_GetTicksNS() / 1000;
         const uint64_t targettime = ((uint64_t)g_pplayer->m_minphyslooptime * m_phys_iterations) + m_lastFlipTime;
         // If we're 3/4 of the way through the loop, fire a "controller sync" timer (timers with an interval set to -2) event so VPM can react to input.
         if (m_phys_iterations == 750 / ((int)g_pplayer->m_fps + 1))
            g_pplayer->FireTimers(-2);
         if (basetime < targettime)
         {
            g_pplayer->m_renderProfiler->EnterProfileSection(FrameProfiler::PROFILE_SLEEP);
            uSleep(targettime - basetime);
            g_pplayer->m_renderProfiler->ExitProfileSection();
         }
      }
      #endif
      // end DJRobX's crazy code

      // Anti hung mechanism
      if (g_pplayer && !virtualTime && g_pplayer->m_playMode != Player::PlayMode::CaptureAttract)
      {
         const uint64_t cur_time_usec = SDL_GetTicksNS() / 1000
            - delta_frame; //!! one could also do this directly in the while loop condition instead (so that the while loop will really match with the current time), but that leads to some stuttering on some heavy frames

         // hung in the physics loop over 200 milliseconds or the number of physics iterations to catch up on is high (i.e. very low/unplayable FPS)
         if ((cur_time_usec - initial_time_usec > 200000) || (m_physicsMaxLoops != 0 && m_phys_iterations > m_physicsMaxLoops))
         { // can not keep up to real time
            m_curPhysicsFrameTime = initial_time_usec; // skip physics forward ... slip-cycles -> 'slowed' down physics
            m_nextPhysicsFrameTime = initial_time_usec + PHYSICS_STEPTIME;
            break; // go draw frame
         }

         //update keys, hid, plumb, nudge, timers, etc
         //const uint32_t sim_msec = (uint32_t)(m_curPhysicsFrameTime / 1000);
         const uint32_t cur_time_msec = (uint32_t)(cur_time_usec / 1000);

#if !defined(ENABLE_BGFX)
         // FIXME remove ? To be done correctly, we should process OS messages and sync back controller
         if (g_pplayer)
            g_pplayer->m_pininput.ProcessInput();
#endif

         // FIXME remove or at least move legacy ushock to a plugin
         ushock_output_update(/*sim_msec*/ cur_time_msec);
      }

#ifdef ACCURATETIMERS
      if (g_pplayer && !virtualTime
#if !defined(ENABLE_BGFX)
         && (g_pplayer->GetVideoSyncMode() == VideoSyncMode::VSM_FRAME_PACING
            || g_pplayer->m_logicProfiler.Get(FrameProfiler::PROFILE_SCRIPT) <= 1000 * MAX_TIMERS_MSEC_OVERALL) // if overall script time per frame exceeded, skip
#endif
      )
         g_pplayer->FireTimers(0);
#endif

      // Since we are deriving forces/accelerations from velocities by doing a simple substract without scaling by delta time, we need dtime to be constant
      assert(fabs(physics_diff_time - ((double)PHYSICS_STEPTIME / (double)DEFAULT_STEPTIME)) < 1e-5);

      if (g_pplayer)
      {
         g_pplayer->m_pininput.m_nudgeHandler->StepOneMillisecond();
         g_pplayer->m_pininput.m_plungerHandler->StepOneMillisecond();
      }

      const Vertex2D cabinetAcceleration = GetCabinetAcceleration();
      m_plumbHandler.StepOneMillisecond(cabinetAcceleration);
      if (g_pplayer)
         g_pplayer->m_pininput.PlayNudgeRumble(cabinetAcceleration);

      for (size_t i = 0; i < m_vmover.size(); i++)
         m_vmover[i]->UpdateVelocities();      // always on integral physics frame boundary (spinner, gate, flipper, plunger, ball)

      //primary physics loop
      PhysicsSimulateCycle(physics_diff_time); // main simulator call

      // Store new position of balls for ball trails
      for (HitBall *const ball : m_vballs)
         ball->OnPhysicStepProcessed(m_time_msec);

      //PLOGD << "PT: " << physics_diff_time << ' ' << physics_to_graphic_diff_time << ' ' << (uint32_t)(m_curPhysicsFrameTime/1000) << ' ' << (uint32_t)(initial_time_usec/1000) << ' ' << cur_time_msec;

      m_curPhysicsFrameTime = m_nextPhysicsFrameTime; // new cycle, on physics frame boundary
      m_nextPhysicsFrameTime += PHYSICS_STEPTIME;     // advance physics position
   } // end while (m_curPhysicsFrameTime < initial_time_usec)

   assert(m_curPhysicsFrameTime < m_nextPhysicsFrameTime);
   assert(m_curPhysicsFrameTime <= initial_time_usec);
   assert(initial_time_usec <= m_nextPhysicsFrameTime);

   // The physics is emulated by PHYSICS_STEPTIME, but the overall emulation time is more precise
   m_time_sec = (double)(initial_time_usec - m_startTime_usec) / 1000000.0;
   //m_time_sec = (double)(max(initial_time_usec, m_curPhysicsFrameTime) - m_startTime_usec) / 1000000.0;
   // m_time_msec = (uint32_t)((max(initial_time_usec, m_curPhysicsFrameTime) - m_startTime_usec) / 1000); // Not needed since PHYSICS_STEPTIME happens to be 1ms
   if (g_pplayer)
   {
      g_pplayer->m_time_sec = m_time_sec;
      if (virtualTime)
         g_pplayer->m_time_msec = m_time_msec;
   }

   if (g_pplayer)
      g_pplayer->m_logicProfiler.ExitProfileSection();
}

void PhysicsEngine::PhysicsSimulateCycle(float dtime) // move physics forward to this time
{
   // PLOGD << "Cycle " << dtime;

   int StaticCnts = STATICCNTS; // maximum number of static counts
   int stalledSteps = 0; // consecutive steps that did not change dtime (progress guard below)
   // it's okay to have this code outside of the inner loop, as the ball hitrects already include the maximum distance they can travel in that timespan
   m_hitoctree_dynamic.Update();

   while (dtime > 0.f)
   {
      // first find hits, if any +++++++++++++++++++++ 
      #ifdef DEBUGPHYSICS
         c_timesearch++;
      #endif
      float hittime = dtime; // begin time search from now ...  until delta ends

      // find earliest time where a flipper collides with its stop
      for (size_t i = 0; i < m_vFlippers.size(); ++i)
      {
         const float fliphit = m_vFlippers[i]->GetHitTime();
         //if ((fliphit >= 0.f) && !sign(fliphit) && (fliphit <= hittime))
         if ((fliphit > 0.f) && (fliphit <= hittime)) //!! >= 0.f causes infinite loop
            hittime = fliphit;
      }

      m_recordContacts = true;
      m_contacts.clear();

      #ifdef USE_EMBREE
            for (size_t i = 0; i < m_vballs.size(); i++)
               if (!m_vballs[i]->m_d.m_lockedInKicker
#ifdef C_DYNAMIC
                  && m_vballs[i]->m_dynamic > 0
#endif
                  ) // don't play with frozen balls
               {
                  m_vballs[i]->m_coll.m_hittime = hittime; // search upto current hittime
                  m_vballs[i]->m_coll.m_obj = nullptr;
               }

            if (!m_vballs.empty())
            {
               m_hitoctree.HitTestBall(m_vballs); // find the hit objects hit times
               m_hitoctree_dynamic.HitTestBall(m_vballs); // dynamic objects !! should reuse the same embree scene created already in m_hitoctree.HitTestBall!
            }
      #endif

      for (size_t i = 0; i < m_vballs.size(); i++)
      {
         HitBall *const pball = m_vballs[i];

         if (!pball->m_d.m_lockedInKicker
         #ifdef C_DYNAMIC
             && pball->m_dynamic > 0
         #endif
            ) // don't play with frozen balls
         {
            #ifndef USE_EMBREE
               pball->m_coll.m_hittime = hittime;          // search upto current hittime
               pball->m_coll.m_obj = nullptr;
            #endif

            // always check for playfield and top glass
            if (m_implicitPlayfieldMesh)
               DoHitTest(pball, &m_hitPlayfield, pball->m_coll);
            DoHitTest(pball, &m_hitTopGlass, pball->m_coll);

            #ifndef USE_EMBREE
               if (rand_mt_01() < 0.5f) // swap order of dynamic and static obj checks randomly
               {
                  m_hitoctree_dynamic.HitTestBall(pball, pball->m_coll); // dynamic objects
                  m_hitoctree.HitTestBall(pball, pball->m_coll);         // find the static hit objects hit times
               }
               else
               {
                  m_hitoctree.HitTestBall(pball, pball->m_coll);         // find the static hit objects hit times
                  m_hitoctree_dynamic.HitTestBall(pball, pball->m_coll); // dynamic objects
               }
            #endif
            const float htz = pball->m_coll.m_hittime; // this ball's hit time
            if (htz < 0.f) pball->m_coll.m_obj = nullptr; // no negative time allowed

            if (pball->m_coll.m_obj)                   // hit object
            {
               #ifdef DEBUGPHYSICS
                  ++c_hitcnts;                            // stats for display
                  if (/*pball->m_coll.m_hitRigid &&*/ pball->m_coll.m_hitdistance < -0.0875f) //rigid and embedded
                     ++c_embedcnts;
               #endif
               ///////////////////////////////////////////////////////////////////////////

               if (htz <= hittime)                     // smaller hit time??
               {
                  hittime = htz;                       // record actual event time

                  if (hittime < STATICTIME)            // less than static time interval
                  {
                     /*if (!pball->m_coll.m_hitRigid) hittime = STATICTIME; // non-rigid ... set Static time
                     else*/ if (--StaticCnts < 0)
                     {
                        StaticCnts = 0;                // keep from wrapping
                        hittime = STATICTIME;
                     }
                  }
               }
            }
         }
      } // end loop over all balls

      m_recordContacts = false;

      // hittime now set ... or full frame if no hit 
      // now update displacements to collide-contact or end of physics frame
      // !!!!! 2) move objects to hittime

      // Progress guard: the static count above only bounds runs of tiny ball events. A step below half an ulp of dtime does not
      // change it (dtime -= hittime), so a source repeating such times (e.g. a flipper stop) would spin here forever. After
      // STATICCNTS stalled steps in a row, force STATICTIME steps (the ball event clamp), capped at dtime
      if (dtime - hittime != dtime)
         stalledSteps = 0;
      else if (++stalledSteps > STATICCNTS)
      {
         if (!m_cycleGuardReported)
         {
            m_cycleGuardReported = true;
            PLOGE << "Physics cycle not progressing (step " << hittime << " of " << dtime << "), forcing minimum steps";
         }
         hittime = min(dtime, STATICTIME);
      }

      if (hittime > STATICTIME) StaticCnts = STATICCNTS; // allow more zeros next round

      for (size_t i = 0; i < m_vmover.size(); i++)
         m_vmover[i]->UpdateDisplacements(hittime); // step 2: move the objects about according to velocities (spinner, gate, flipper, plunger, ball)

      // find balls that need to be collided and script'ed (generally there will be one, but more are possible)

      for (size_t i = 0; i < m_vballs.size(); i++) // use m_vballs.size(), in case script deletes a ball
      {
         HitBall *const pball = m_vballs[i];

         if (
         #ifdef C_DYNAMIC
             pball->m_dynamic > 0 &&
         #endif
             pball->m_coll.m_obj && pball->m_coll.m_hittime <= hittime) // find balls with hit objects and minimum time
         {
            // now collision, contact and script reactions on active ball (object)+++++++++
            HitObject * const pho = pball->m_coll.m_obj; // object that ball hit in trials
            if (g_pplayer)
               g_pplayer->m_pactiveball = pball->m_pBall; // For script that wants the ball doing the collision
#ifdef DEBUGPHYSICS
            c_collisioncnt++;
#endif
            if (m_collisionObserver)
            {
               // A free ball/ball pair is reported once, matching the processing guard in HitBall::Collide.
               bool reportCollision = true;
               if (pho->GetType() == eBall)
               {
                  const HitBall* const other = static_cast<const HitBall*>(pho);
                  if (((m_swap_ball_collision_handling && pball >= other) || (!m_swap_ball_collision_handling && pball <= other)) && !other->m_d.m_lockedInKicker)
                     reportCollision = false;
               }
               if (reportCollision)
                  m_collisionObserver(pball->m_coll);
            }

            pho->Collide(pball->m_coll);                 //!!!!! 3) collision on active ball
            pball->m_coll.m_obj = nullptr;               // remove trial hit object pointer

            // Collide may have changed the velocity of the ball, 
            // and therefore the bounding box for the next hit cycle
            if (i >= m_vballs.size() || m_vballs[i] != pball) // Ball still exists? may have been deleted from list
            {
               // collision script deleted the ball, back up one count
               --i;
               continue;
            }
            else
            {
               #ifdef C_DYNAMIC
                  // is this ball static? .. set static and quench
                  if (/*pball->m_coll.m_hitRigid &&*/ (pball->m_coll.m_hitdistance < (float)PHYS_TOUCH)) //rigid and close distance contacts //!! rather test isContact??
                  {
                     const float mag = pball->m_vel.x*pball->m_vel.x + pball->m_vel.y*pball->m_vel.y; // values below are taken from simulation
                     if (pball->m_drsq < 8.0e-5f && mag < 1.0e-3f*m_gravity*m_gravity / GRAVITYCONST / GRAVITYCONST && fabsf(pball->m_vel.z) < 0.2f*m_gravity / GRAVITYCONST)
                     {
                        if (--pball->m_dynamic <= 0)            //... ball static, cancels next gravity increment
                        {                                       // m_dynamic is cleared in ball gravity section
                           pball->m_dynamic = 0;
                           #ifdef DEBUGPHYSICS
                              c_staticcnt++;
                           #endif
                           pball->m_vel.x = pball->m_vel.y = pball->m_vel.z = 0.f; //quench the remaining velocity and set ...
                        }
                     }
                  }
               #endif
            }
         }
      }

      #ifdef DEBUGPHYSICS
         c_contactcnt = (uint32_t)m_contacts.size();
      #endif

      // Now handle contacts.

      // At this point UpdateDisplacements() was already called, so the state is different
      // from that at HitTest(). However, contacts have zero relative velocity, so
      // hopefully nothing catastrophic has happened in the meanwhile.

      // Maybe a two-phase setup where we first process only contacts, then only collisions
      // could also work.
         if (GetPhysicProfile() == PhysicProfile::V10_9)
         {
            // Ball/ball contacts first: contacts can change a ball's normal velocity on its other supports (the friction stopping the
            // spin of a ball pressed against another ball or a wall pushes it up), which the static contacts resolved after them
            // (see HitBall::HandleStaticContact)
            for (HitBall *const pball : m_vballs)
               pball->m_contactDeltaV.SetZero();
            const bool forward = rand_mt_01() < 0.5f; // swap order of contact handling randomly
            for (int pass = 0; pass < 2; ++pass)
               for (size_t i = 0; i < m_contacts.size(); ++i)
               {
                  CollisionEvent &contact = m_contacts[forward ? i : m_contacts.size() - 1 - i];
                  if ((contact.m_obj->GetType() == eBall) == (pass == 0))
                  {
                     if (m_contactObserver)
                        m_contactObserver(contact);
                     contact.m_obj->Contact(contact, hittime);
                  }
               }
         }
      else
      {
         // V10_8: single unordered pass over the contacts, like VPX 10.8 (ball/ball contacts still resolve, inline with the others)
         if (rand_mt_01() < 0.5f) // swap order of contact handling randomly
            for (size_t i = 0; i < m_contacts.size(); ++i)
            {
               CollisionEvent& contact = m_contacts[i];
               if (m_contactObserver)
                  m_contactObserver(contact);
               contact.m_obj->Contact(contact, hittime);
            }
         else
            for (int i = (int)m_contacts.size() - 1; i != -1; --i)
            {
               CollisionEvent& contact = m_contacts[i];
               if (m_contactObserver)
                  m_contactObserver(contact);
               contact.m_obj->Contact(contact, hittime);
            }
      }

      m_contacts.clear();

      #ifdef C_BALL_SPIN_HACK
         // hacky killing of ball spin on resting balls (very low and very high spinning). V10_8 only: the V10_9 contact
         // friction bleeds the spin of resting balls (this quench stopped a pinned ball's spin ~10x faster)
         if (m_physicProfile == PhysicProfile::V10_8)
         for (HitBall *const hitBall : m_vballs)
         {
            if (hitBall->m_coll.m_hitdistance >= (float)PHYS_TOUCH)
               continue;

            const Vertex3Ds oldPos0 = hitBall->GetOldPosition(m_time_msec - 90); // Position 90ms ago
            if (oldPos0.x == FLT_MAX)
               continue;

            const Vertex3Ds oldPos1 = hitBall->GetOldPosition(m_time_msec - 80); // Position 80ms ago
            if (oldPos1.x == FLT_MAX)
               continue;

            /*
            const float mag = hitBall->m_vel.x*hitBall->m_vel.x + hitBall->m_vel.y*hitBall->m_vel.y; // values below are copy pasted from above
            if (hitBall->m_drsq < 8.0e-5f
                  && mag < 1.0e-3f*m_gravity*m_gravity / GRAVITYCONST / GRAVITYCONST
                  && fabsf(hitBall->m_vel.z) < 0.2f*m_gravity / GRAVITYCONST
                  && hitBall->m_angularmomentum.Length() < 0.9f*m_gravity / GRAVITYCONST)
                  //&& rand_mt_01() < 0.95f)
            {
               hitBall->m_angularmomentum *= 0.05f; // do not kill spin completely, otherwise stuck balls will happen during regular gameplay
            }
            */

            const Vertex3Ds diff_pos = oldPos0 - hitBall->m_d.m_pos;
            const float mag = diff_pos.x * diff_pos.x + diff_pos.y * diff_pos.y; // squared distance in the playfield plane, since 90ms
            const Vertex3Ds diff_pos2 = oldPos1 - hitBall->m_d.m_pos;
            const float mag2 = diff_pos2.x * diff_pos2.x + diff_pos2.y * diff_pos2.y; // squared distance in the playfield plane, since 80ms

            const float threshold = (hitBall->m_angularmomentum.x*hitBall->m_angularmomentum.x + hitBall->m_angularmomentum.y*hitBall->m_angularmomentum.y) / max(mag, mag2);

            if (!infNaN(threshold) && threshold > 666.f)
            {
               const float damp = clamp(1.0f - (threshold - 666.f) / 10000.f, 0.23f, 1.f); // do not kill spin completely, otherwise stuck balls will happen during regular gameplay
               hitBall->m_angularmomentum *= damp;
            }
         }
      #endif

      dtime -= hittime; //new delta .. i.e. time remaining

      m_swap_ball_collision_handling = !m_swap_ball_collision_handling; // swap order of ball-ball collisions

   } // end physics loop
}

string PhysicsEngine::GetPerfInfo(bool resetMax)
{
   const uint32_t lastPhysTime = g_pplayer ? g_pplayer->m_logicProfiler.GetPrev(FrameProfiler::PROFILE_PHYSICS) : 0;
   if (resetMax || lastPhysTime > m_phys_max)
      m_phys_max = lastPhysTime;

   if (resetMax || m_phys_iterations > m_phys_max_iterations)
      m_phys_max_iterations = m_phys_iterations;

   if (m_count == 0)
   {
      m_phys_total_iterations = m_phys_iterations;
      m_count = 1;
   }
   else
   {
      m_phys_total_iterations += m_phys_iterations;
      m_count++;
   }

   std::ostringstream info;
   info << std::fixed << std::setprecision(1);

   info << "Physics: " << m_phys_iterations << " iterations per frame (" << ((uint32_t)(m_phys_total_iterations / m_count)) << " avg " << m_phys_max_iterations
        << " max)\n";
#ifdef DEBUGPHYSICS
   info << std::setprecision(5);
   info << "Hits:" << c_hitcnts << " Collide:" << c_collisioncnt << " Ctacs:" << c_contactcnt;
#ifdef C_DYNAMIC
   info << " Static:" << c_staticcnt;
#endif
   info << " Embed:" << c_embedcnts << " TimeSearch:" << c_timesearch << '\n';
   info << " kDObjects:" << m_hitoctree_dynamic.GetObjectCount() << " kD:" << m_hitoctree_dynamic.GetNLevels() << '\n'
        << " QuadObjects:" << m_hitoctree.GetObjectCount() << " Quadtree:" << m_hitoctree.GetNLevels() << '\n'
        << " Traversed:" << c_traversed << " Tested:" << c_tested << " DeepTested:" << c_deepTested << '\n';
   info << std::setprecision(1);
#endif

   return info.str();
}

void PhysicsEngine::OnBallWallHit(const HitBall& ball, const Vertex3Ds& hitNormal, const float impactSpeed)
{
   for (HitPlunger* const plunger : m_vPlungers)
      plunger->OnBallWallHit(ball, hitNormal, impactSpeed);
}

Vertex2D PhysicsEngine::GetCabinetAcceleration() const { return g_pplayer ? g_pplayer->m_pininput.m_nudgeHandler->GetCabinetAcceleration() : m_cabinetAcceleration; }

Vertex3Ds PhysicsEngine::GetFrameAcceleration() const
{
   const float slope = ANGTORAD(m_table->GetPlayfieldSlope()); // nudge acceleration is in the horizontal cabinet plane, reference frame is the playfield
   const Vertex2D a = GetCabinetAcceleration();
   return Vertex3Ds(-MS2TOVPUVPT2(a.x), -MS2TOVPUVPT2(a.y) * cosf(slope), -MS2TOVPUVPT2(a.y) * sinf(slope));
}

BallControl *PhysicsEngine::GetBallControl() const { return (g_pplayer && g_pplayer->m_liveUI) ? &g_pplayer->m_liveUI->m_ballControl : nullptr; }

PlungerHandler *PhysicsEngine::GetPlungerHandler() const { return g_pplayer ? g_pplayer->m_pininput.m_plungerHandler.get() : nullptr; }

InputAction *PhysicsEngine::GetLaunchBallAction() const { return g_pplayer ? g_pplayer->m_pininput.GetInputActions()[g_pplayer->m_pininput.GetLaunchBallActionId()].get() : nullptr; }

void PhysicsEngine::PlayBallBallRumble(const float speed) const
{
   if (g_pplayer)
      g_pplayer->m_pininput.PlayBallBallRumble(speed);
}

void PhysicsEngine::PlaySlingshotRumble() const
{
   if (g_pplayer)
      g_pplayer->m_pininput.PlaySlingshotRumble();
}

void PhysicsEngine::PlayFlipperContactRumble(const float speed) const
{
   if (g_pplayer)
      g_pplayer->m_pininput.PlayFlipperContactRumble(speed);
}

void PhysicsEngine::PlayPlungerRumble(const float amplitude) const
{
   if (g_pplayer)
      g_pplayer->m_pininput.PlayPlungerRumble(amplitude);
}

void PhysicsEngine::PlayPlungerLaunchRumble(const float amplitude) const
{
   if (g_pplayer)
      g_pplayer->m_pininput.PlayPlungerLaunchRumble(amplitude);
}
