// PhysicalSystem, the game's wrapper for one Ipion physics environment (one star system):
// creating bodies, stepping the simulation, collision events and ray and sphere queries.
//
// PhySys::Startup, Shutdown and Update drive it. Also the PhyPerfCounter that every
// PhysicalSystem hands to its environment, which does nothing. The class is declared in
// PhySysInternal.h.
//
// Retail: Common.dll, class PhysicalSystem.

#include "PhySysInternal.h"
#include "Port/BitCast.h"  // BitCast

using namespace CmnPhySys;

// ============================================================================
// PhySys::PhyPerfCounter -- the IVP performance counter every PhysicalSystem hands to its
// environment. RTTI: .?AVPhyPerfCounter@PhySys@@ : IVP_PerformanceCounter, vtable
// .rdata:0639baac, 0xc bytes. Every slot is a no-op (ICF-shared RETs), the deleting call or
// the destructor.
// ============================================================================
namespace PhySys
{
    class CPhyPerfCounter : public IVP_PerformanceCounter  // retail: PhyPerfCounter
    {
    public:
        // FUN_06285df0
        CPhyPerfCounter()
            : m_Unread04(0)
            , m_Unread08(0)
        {
        }

        virtual void start_pcount() override {}
        virtual void pcount(int32_t /*Arg*/) override {}
        virtual void stop_pcount() override {}

        // LAB_06285e30: the deleting destructor.
        virtual void environment_is_going_to_be_deleted(IVP_Environment* /*Env*/) override
        {
            delete this;
        }

        virtual void reset_and_print_performance_counters(float /*Arg0*/, float /*Arg1*/) override {}

        // FUN_063602c0 (ICF-folded).
        virtual ~CPhyPerfCounter() {}

        // Zeroed by the ctor, never read.
        int32_t m_Unread04;   // +0x04
        uint8_t m_Unread08;   // +0x08
    };
}

// Helpers local to this file.
namespace
{
    // DAT_063fc0c8: the multiplayer time accumulator Update keeps (one double for all
    // systems).
    double g_PhySysSimAccumulator = 0.0;

    // The IVP_Compact_Edge part id: the fourth dword of the edge's start point.
    unsigned PhySys_PartIDOfEdge(IVP_Compact_Edge const* edge)
    {
        IVP_U_Float_Point const* point = edge->GetStartPoint();
        return BitCast<unsigned>(point->HesseVal);
    }
} // namespace

CPhysicalSystem::CPhysicalSystem(unsigned inSystemID)
    : IVP_Listener_Collision(IVP_LISTENER_COLLISION_CALLBACK_PRE_COLLISION)
    , IVP_Collision_Filter_Coll_Group_Ident(0)
    , m_SystemID(inSystemID)
    , m_Environment(nullptr)
    , m_RefCount(0)
{
}

// LAB_0628c300. The object's client data is the CObject; a null one is skipped.
void CPhysicalSystem::event_object_deleted(IVP_Environment_Object_Notify_Event* event)
{
    CObject* const object = static_cast<CObject*>(event->Object->client_data);
    if (object == nullptr)
        return;
    m_MovingObjects.erase(object);
}

// LAB_0628c5b0: a null client is skipped, otherwise a unique insert.
void CPhysicalSystem::event_object_revived(IVP_Environment_Object_Notify_Event* event)
{
    CObject* const object = static_cast<CObject*>(event->Object->client_data);
    if (object == nullptr)
        return;
    m_MovingObjects.insert(object);
}

// LAB_0628c660: the same erase without the null test, so a null client erases a null key
// (normally absent).
void CPhysicalSystem::event_object_frozen(IVP_Environment_Object_Notify_Event* event)
{
    CObject* const object = static_cast<CObject*>(event->Object->client_data);
    m_MovingObjects.erase(object);
}

// LAB_0628c410, on the IVP_Listener_Collision sub-object.
void CPhysicalSystem::event_pre_collision(IVP_Event_Collision* event)
{
    // Proceeds only when strictly greater (NaN returns).
    if (!((double)(event->d_time_since_last_collision) > PhySys::g_MinTimeBetweenCollisions))
        return;

    IVP_Contact_Situation* const situation = event->contact_situation;
    CObject* const objectA = static_cast<CObject*>(situation->objects[0]->client_data);
    CObject* const objectB = static_cast<CObject*>(situation->objects[1]->client_data);

    if (objectA != nullptr)
    {
        if (objectB != nullptr)
        {
            PhySys::CollisionEvent collision;
            collision.objectA = objectA;
            collision.objectB = objectB;
            collision.partIDA = PhySys_PartIDOfEdge(situation->compact_edges[0]);
            collision.partIDB = PhySys_PartIDOfEdge(situation->compact_edges[1]);
            collision.point.x = situation->contact_point_ws[0];
            collision.point.y = situation->contact_point_ws[1];
            collision.point.z = situation->contact_point_ws[2];
            collision.surfaceNormal.x = situation->surf_normal[0];
            collision.surfaceNormal.y = situation->surf_normal[1];
            collision.surfaceNormal.z = situation->surf_normal[2];
            collision.relativeVelocity.x = situation->speed[0];
            collision.relativeVelocity.y = situation->speed[1];
            collision.relativeVelocity.z = situation->speed[2];
            m_Collisions.push_back(collision);
        }

        // A class with the three low bits set (the projectile classes) is taken out of
        // collision after its first contact. The body is not tested.
        if (IsObjectClass(objectA, CObject::CLASS_PROJECTILE))
        {
            objectA->m_BodyPtr->disable_simulation();
            objectA->EnableCollisionsR(false);
        }
    }

    if (objectB != nullptr && IsObjectClass(objectB, CObject::CLASS_PROJECTILE))
    {
        objectB->m_BodyPtr->disable_simulation();
        objectB->EnableCollisionsR(false);
    }
}

// FUN_0628c770, on the filter sub-object. When the base filter allows the pair (== 1) and a
// game filter is installed, the game filter's answer is returned instead.
int32_t CPhysicalSystem::check_objects_for_collision_detection(IVP_Real_Object* a, IVP_Real_Object* b)
{
    int32_t const result = IVP_Collision_Filter_Coll_Group_Ident::check_objects_for_collision_detection(a, b);
    if (PhySys::g_CollisionFilter != nullptr && result == 1)
        return (int32_t)PhySys::g_CollisionFilter(a, b);
    return result;
}

// LAB_0628c7a0: only Environment is cleared; the base's self-delete is not called.
void CPhysicalSystem::environment_will_be_deleted(IVP_Environment* /*Env*/)
{
    m_Environment = nullptr;
}

// Helpers local to this file.
namespace
{
    // FUN_0628cbe0: copy an IVP body's pose into its CObject.
    void PhySys_SyncObjectFromBody(CObject* object)
    {
        IVP_U_Quat bodyQuat;
        IVP_U_Point bodyPos;
        object->m_BodyPtr->calc_at_time_AT(&bodyQuat, &bodyPos);

        // The quaternion goes from IVP's (x, y, z, w) to the math engine's (w, x, y, z).
        Vector position;
        position.x = bodyPos.x;
        position.y = bodyPos.y;
        position.z = bodyPos.z;
        Quaternion quat;
        quat.w = bodyQuat.w;
        quat.x = bodyQuat.x;
        quat.y = bodyQuat.y;
        quat.z = bodyQuat.z;

        Matrix orientation;
        Acquire3DMathEngine()->QuaternionToMatrix(orientation, quat);

        static_assert(sizeof(Matrix) == sizeof(Matrix), "CEngineObject orientation is 9 floats");
        object->m_WorldPosition = position;
        object->m_Orientation = orientation;

        // With an engine instance, read the instance extent (flags 1) and write the same values
        // back, then update the jointed children. Retail reuses the position copy as the vector
        // buffer for both calls.
        if (object->m_EngineInstanceID != -1)
        {
            float extent;
            DALib::g_Engine->GetInstanceExtent(object->m_EngineInstanceID, 1, &extent, &position);
            DALib::g_Engine->SetInstanceExtent(object->m_EngineInstanceID, 1, extent, &position);
            PhySys_UpdateJointedChildren(object->m_EngineInstanceID, object);   // FUN_062883c0
        }

        // CSimple-derived classes re-cache their physical properties.
        if (IsObjectClass(object, CObject::CLASS_SIMPLE))
            static_cast<CSimple*>(object)->CachePhysicalProps();
    }
} // namespace

// FUN_0628c900
void CPhysicalSystem::AddRef()
{
    // The environment is built only on 0 -> 1.
    int const previousRefCount = m_RefCount;
    m_RefCount = previousRefCount + 1;
    if (previousRefCount != 0)
        return;

    IVP_Environment_Create_Parms parms;
    parms.CollisionFilter = this;                              // implicit upcast: this + 0x0c
    parms.PerformanceCounter = new PhySys::CPhyPerfCounter();

    m_Environment = IVP_Environment_Manager::get_environment_manager()->create_environment(
        &parms, "digitalanvil", 0x11c2de34);

    // IVP's MAX_SPAWNED_MINDIST_COUNT is written between the division and the call, as in
    // retail.
    float const psiTime = 1.0f / PhySys::g_PhysicalSimRate;
    G_IVP_MindistSettings.max_spawned_mindist_count = PhySys::g_MaxSpawnedMindistCount;
    m_Environment->set_delta_PSI_time(psiTime);

    IVP_Range_Manager* const rangeManager = m_Environment->range_manager;
    rangeManager->look_ahead_time_world = PhySys::g_RmgrLookAheadTimeWorld;                 // +0x20
    rangeManager->look_ahead_max_radius_world = PhySys::g_RmgrLookAheadMaxRadiusWorld;     // +0x24
    rangeManager->look_ahead_min_distance_world = PhySys::g_RmgrLookAheadMinDistanceWorld; // +0x28
    rangeManager->look_ahead_max_distance_world = PhySys::g_RmgrLookAheadMaxDistanceWorld; // +0x2c
    rangeManager->look_ahead_min_seconds_world = PhySys::g_RmgrLookAheadMinSecondsWorld;   // +0x30
    rangeManager->look_ahead_time_intra = PhySys::g_RmgrLookAheadTimeIntra;                 // +0x0c
    rangeManager->look_ahead_max_radius_intra = PhySys::g_RmgrLookAheadMaxRadiusIntra;     // +0x10
    rangeManager->look_ahead_min_distance_intra = PhySys::g_RmgrLookAheadMinDistanceIntra; // +0x14
    rangeManager->look_ahead_max_distance_intra = PhySys::g_RmgrLookAheadMaxDistanceIntra; // +0x18
    rangeManager->look_ahead_min_seconds_intra = PhySys::g_RmgrLookAheadMinSecondsIntra;   // +0x1c

    // Zero gravity (the fourth float is not written).
    IVP_U_Point gravity;
    gravity.set(0.0f, 0.0f, 0.0f);
    m_Environment->set_gravity(&gravity);

    // The IVP helpers take void*, so the base sub-objects are formed first (implicit upcasts:
    // IVP_Listener_Object at +0x00, IVP_Listener_Collision at +0x04).
    IVP_Listener_Object* const objectListener = this;
    IVP_Listener_Collision* const collisionListener = this;
    m_Environment->add_listener_object(objectListener);
    m_Environment->add_listener_collision(collisionListener);

    m_Environment->anomaly_limits->MaxVelocity = PhySys::g_AnomLimitsMaxVelocity;
    m_Environment->anomaly_limits->MaxAngularVelocityPerPsi = PhySys::g_AnomLimitsMaxAngularVelocityPerPsi;
}

// FUN_0628ca80
void CPhysicalSystem::Update(float dt)
{
    // The result is never used.
    timeGetTime();

    m_Collisions.clear();

    if (SinglePlayer())
    {
        // Clamped only when strictly greater (NaN passes).
        if ((double)(dt) > 0.0999)
            dt = (float)(0.0999);
        m_Environment->simulate_dtime(dt);
    }
    else
    {
        // Multiplayer: accumulate, and step only once above 0.0051.
        g_PhySysSimAccumulator += (double)(dt);
        if (g_PhySysSimAccumulator > 0.0051)
        {
            // Whole 0.0999 steps, each followed by a sync of the moving objects.
            while (g_PhySysSimAccumulator > 0.0999)
            {
                m_Environment->simulate_dtime((float)(0.0999));
                g_PhySysSimAccumulator -= 0.0999;
                for (std::set<CObject*>::iterator it = m_MovingObjects.begin(); it != m_MovingObjects.end(); ++it)
                    PhySys_SyncObjectFromBody(*it);
            }
            // The remainder, when above 1e-5f (DAT_0639c3f0).
            if (g_PhySysSimAccumulator > (double)(1.0e-5f))
            {
                m_Environment->simulate_dtime((float)(g_PhySysSimAccumulator));
            }
            g_PhySysSimAccumulator = 0.0;
        }
    }

    for (std::set<CObject*>::iterator it = m_MovingObjects.begin(); it != m_MovingObjects.end(); ++it)
        PhySys_SyncObjectFromBody(*it);
}

// FUN_0628ccf0. The beam's ray through this system's environment: the nearest hit whose object
// is not in the beam's collision group and has a client object moves the beam to the hit point
// and becomes one CollisionEvent.
void CPhysicalSystem::GenerateCollisions(CBeam* beam, Vector const& direction, float length)
{
    // The start is m_LastPos when the beam moved, else its m_WorldPosition.
    Vector const& source = (beam->m_Moved != 0) ? beam->m_LastPos : beam->m_WorldPosition;
    Vector start = source;

    // When BULLET_LENGTH_FUDGE * 0.5f < Length (NaN skips): Length += fudge, and the start is
    // pulled back by (Direction * fudge) * 0.5f.
    const float fudge = PhySys::g_BulletLengthFudge;
    if ((double)(fudge) * 0.5f < length)
    {
        length = (float)((double)(fudge) + length);
        Vector scaled;
        scaled.x = (float)((double)(fudge) * direction.x);
        scaled.y = (float)((double)(fudge) * direction.y);
        scaled.z = (float)((double)(fudge) * direction.z);
        Vector half;
        half.x = (float)(0.5 * scaled.x);
        half.y = (float)(0.5 * scaled.y);
        half.z = (float)(0.5 * scaled.z);
        start.x = (float)((double)(start.x) - half.x);
        start.y = (float)((double)(start.y) - half.y);
        start.z = (float)((double)(start.z) - half.z);
    }

    // The direction is used as given (not normalised here). Retail leaves both fourth floats
    // as stack garbage; the port stores 0.
    IVP_Ray_Solver_Template vpRaySolverTemplate;
    vpRaySolverTemplate.ray_start_point.set(start.x, start.y, start.z);
    vpRaySolverTemplate.ray_start_point.hesse = 0.0f;
    vpRaySolverTemplate.ray_normized_direction.set(direction.x, direction.y, direction.z);
    vpRaySolverTemplate.ray_normized_direction.hesse = 0.0f;
    vpRaySolverTemplate.ray_length = length;
    vpRaySolverTemplate.ray_flags = 0;

    // Against everything in the simulation.
    IVP_Ray_Solver_Min_Hash solver(&vpRaySolverTemplate);
    solver.check_ray_against_all_objects_in_sim(m_Environment);

    if (solver.min_hash.counter <= 0)
        return;

    for (;;)
    {
        IVP_Ray_Hit* const hit = static_cast<IVP_Ray_Hit*>(solver.min_hash.find_min_elem());
        if (hit == nullptr)
            return;
        IVP_Real_Object* const hitObject = hit->hit_real_object;

        // A hit in the beam's own collision group (both names non-empty and equal), or one
        // without a client object, is dropped and the next one taken.
        bool drop = false;
        if (hitObject->name[0] != 0 && beam->m_CollisionGroup[0] != 0 &&
            strcmp(hitObject->name, beam->m_CollisionGroup) == 0)
            drop = true;
        else if (hitObject->client_data == nullptr)
            drop = true;
        if (drop)
        {
            solver.min_hash.remove_min();
            continue;
        }

        // The distance is the min hash element's key.
        CObject* const client = static_cast<CObject*>(hitObject->client_data);
        const float distance = solver.min_hash.stadium[1]->value;
        PhySys::CollisionEvent event;
        event.objectA = client;
        event.objectB = beam;
        event.partIDA = (hit->hit_compact_ledge != nullptr) ? (unsigned)hit->hit_compact_ledge->ClientData
                                                            : 0;
        event.partIDB = 0;

        // The hit point Start + Direction * Distance becomes the beam's m_WorldPosition.
        Vector step;
        step.x = (float)((double)(distance) * vpRaySolverTemplate.ray_normized_direction.x);
        step.y = (float)((double)(distance) * vpRaySolverTemplate.ray_normized_direction.y);
        step.z = (float)((double)(distance) * vpRaySolverTemplate.ray_normized_direction.z);
        Vector hitPoint;
        hitPoint.x = (float)((double)(start.x) + step.x);
        hitPoint.y = (float)((double)(start.y) + step.y);
        hitPoint.z = (float)((double)(start.z) + step.z);
        beam->m_WorldPosition = hitPoint;
        event.point = hitPoint;

        // The object-space hit normal rotated to world space through the cache slot.
        IVP_NarrowPhaseCacheSlot* const slot = hitObject->ResolveNarrowPhaseCacheSlot();
        IVP_U_Point normalWs;
        slot->rotate_slot_to_world_space(&hit->hit_surface_direction_os, &normalWs);
        hitObject->ReleaseNarrowPhaseCacheSlot(slot);
        event.surfaceNormal.x = normalWs.x;
        event.surfaceNormal.y = normalWs.y;
        event.surfaceNormal.z = normalWs.z;

        // The client body's surface speed at the hit point. Retail never writes the point's
        // fourth float; the port stores 0.
        IVP_U_Point hitPointWs;
        hitPointWs.set(hitPoint.x, hitPoint.y, hitPoint.z);
        hitPointWs.hesse = 0.0f;
        IVP_U_Point surfaceSpeed;
        client->m_BodyPtr->core->get_surface_speed(&hitPointWs, &surfaceSpeed);

        const Vector beamVelocity = beam->GetVelocity();
        event.relativeVelocity.x = (float)((double)(beamVelocity.x) - surfaceSpeed.x);
        event.relativeVelocity.y = (float)((double)(beamVelocity.y) - surfaceSpeed.y);
        event.relativeVelocity.z = (float)((double)(beamVelocity.z) - surfaceSpeed.z);

        // Only the first accepted hit is used.
        m_Collisions.push_back(event);
        return;
    }
}

namespace CmnPhySys
{
    // The pose conversion CreatePolygonBody / CreateBallBody inline: MatrixToQuaternion, then
    // the (W, X, Y, Z) result stored as IVP's (x, y, z, w).
    void PhySys_OrientationToIvpQuat(Matrix const& orientation, IVP_U_Quat& out)
    {
        static_assert(sizeof(Matrix) == sizeof(Matrix), "CEngineObject orientation is 9 floats");
        Quaternion quat;
        Acquire3DMathEngine()->MatrixToQuaternion(quat, orientation);
        out.x = quat.x;
        out.y = quat.y;
        out.z = quat.z;
        out.w = quat.w;
    }
}

// FUN_0628c7b0
void CPhysicalSystem::CreatePolygonBody(CObject* object, IVP_RealObjectConstructionTemplate* vpRealObjectConstructionTemplate)
{
    // The fourth float of the IVP_U_Point is not written.
    IVP_U_Point position;
    position.set(object->m_WorldPosition.x, object->m_WorldPosition.y, object->m_WorldPosition.z);

    IVP_U_Quat rotation;
    PhySys_OrientationToIvpQuat(object->m_Orientation, rotation);

    if (vpRealObjectConstructionTemplate->Material == nullptr)
        vpRealObjectConstructionTemplate->Material = g_PhySysMaterial;

    // Object->m_SurfaceManager is the one BuildPartIVP_Real stores.
    IVP_Polygon* const body = m_Environment->create_polygon(object->m_SurfaceManager, vpRealObjectConstructionTemplate,
                                                          &rotation, &position);

    object->m_BodyPtr = body;
    object->m_PhysicsSystemID = m_SystemID;
    body->client_data = object;
}

// FUN_0628c860
IVP_Ball* CPhysicalSystem::CreateBallBody(Vector const& position, Matrix const& orientation, float radius,
                                         IVP_RealObjectConstructionTemplate* vpRealObjectConstructionTemplate)
{
    IVP_U_Point ballPosition;
    ballPosition.set(position.x, position.y, position.z);

    IVP_U_Quat rotation;
    PhySys_OrientationToIvpQuat(orientation, rotation);

    if (vpRealObjectConstructionTemplate->Material == nullptr)
        vpRealObjectConstructionTemplate->Material = g_PhySysMaterial;

    // The radius is passed by address (FUN_0634cdf0).
    float ballRadius = radius;
    return m_Environment->create_ball(&ballRadius, vpRealObjectConstructionTemplate, &rotation, &ballPosition);
}

// ============================================================================
// PhySys::Startup / Shutdown
// ============================================================================

void __cdecl PhySys::Startup(unsigned systemID)
{
    // FUN_06289510: the material singleton once (both constants doubles rounded to float),
    // then the system by id, created on a miss, and its reference count bumped.
    if (g_PhySysMaterial == nullptr)
    {
        g_PhySysMaterial = new IVP_Material_Simple((float)(g_MaterialFriction),
                                                   (float)(g_MaterialElasticity));
    }

    std::map<unsigned, CPhysicalSystem>::iterator it = g_PhysicalSystems.find(systemID);
    if (it == g_PhysicalSystems.end())
    {
        // Retail builds the system on the stack and copies it into the map. The port builds it
        // in place, since AddRef registers it with IVP by address.
        it = g_PhysicalSystems.emplace(std::piecewise_construct, std::forward_as_tuple(systemID),
                                       std::forward_as_tuple(systemID)).first;
    }

    it->second.AddRef();
}

void __cdecl PhySys::Shutdown(unsigned systemID)
{
    // FUN_06289910
    std::map<unsigned, CPhysicalSystem>::iterator it = g_PhysicalSystems.find(systemID);
    if (it != g_PhysicalSystems.end())
    {
        CPhysicalSystem& system = it->second;
        if (--system.m_RefCount == 0)
        {
            IVP_Environment* const env = system.m_Environment;
            if (env != nullptr)
            {
                env->destroy();
                ::operator delete(env);
            }
            system.m_Environment = nullptr;
        }
        if (system.m_RefCount == 0)
            g_PhysicalSystems.erase(it);
    }

    // The material goes when the map is empty, whether or not SystemId was found; then IVP's
    // cached point-soup surface is freed (FUN_0636c7e0).
    if (!g_PhysicalSystems.empty())
        return;

    if (g_PhySysMaterial != nullptr)
        delete g_PhySysMaterial;
    g_PhySysMaterial = nullptr;
    IVP_SurfaceBuilder_Pointsoup::Cleanup();
}

// ============================================================================
// PhySys::Update
// ============================================================================

void __cdecl PhySys::Update(unsigned systemID, float dt)
{
    // FUN_062899c0. A missing SystemId updates the map head node's unconstructed storage
    // (retail quirk, see PhySys_FindSystem).
    PhySys_FindSystem(systemID).Update(dt);
}

// ============================================================================
// Queries: ray / sphere queries against the system's IVP environment
// ============================================================================

// FUN_0628d1a0. The ray From -> To against every object of this system's environment, nearest
// hit first, at most MaxHits; hits without a client object are skipped. Returns the number
// written.
int CPhysicalSystem::FindRayCollisions(Vector const& from, Vector const& to, PhySys::RayHit* hits, int maxHits)
{
    const float dx = (float)((double)(to.x) - from.x);
    const float dy = (float)((double)(to.y) - from.y);
    const float dz = (float)((double)(to.z) - from.z);

    // x87: the length stays on the stack; each direction component is rounded.
    const double length = sqrt(((double)(dy) * dy + (double)(dz) * dz) +
                               (double)(dx) * dx);
    const double invLength = 1.0 / length;
    const float dirX = (float)(dx * invLength);
    const float dirY = (float)(dy * invLength);
    const float dirZ = (float)(dz * invLength);

    // Retail leaves both fourth floats as stack garbage; the port stores 0.
    IVP_Ray_Solver_Template vpRaySolverTemplate;
    vpRaySolverTemplate.ray_start_point.set(from.x, from.y, from.z);
    vpRaySolverTemplate.ray_start_point.hesse = 0.0f;
    vpRaySolverTemplate.ray_normized_direction.set(dirX, dirY, dirZ);
    vpRaySolverTemplate.ray_normized_direction.hesse = 0.0f;
    vpRaySolverTemplate.ray_length = (float)(length);
    vpRaySolverTemplate.ray_flags = 0;

    IVP_Ray_Solver_Min_Hash solver(&vpRaySolverTemplate);
    solver.check_ray_against_all_objects_in_sim(m_Environment);

    int count = 0;
    PhySys::RayHit* out = hits;
    for (;;)
    {
        IVP_Ray_Hit* const hit = static_cast<IVP_Ray_Hit*>(solver.min_hash.find_min_elem());
        if (hit == nullptr || count >= maxHits)
            break;

        CObject* const client = static_cast<CObject*>(hit->hit_real_object->client_data);
        if (client != nullptr)
        {
            out->object = client;

            const double distance = hit->hit_distance;
            const float vx = (float)(dirX * distance);
            const float vy = (float)(dirY * distance);
            const float vz = (float)(dirZ * distance);
            out->point.x = (float)((double)(from.x) + vx);
            out->point.y = (float)((double)(from.y) + vy);
            out->point.z = (float)((double)(from.z) + vz);

            // The object-space hit normal through the client's orientation.
            Vector normalOs;
            normalOs.x = hit->hit_surface_direction_os.x;
            normalOs.y = hit->hit_surface_direction_os.y;
            normalOs.z = hit->hit_surface_direction_os.z;
            Vector normalWs;
            Acquire3DMathEngine()->TransformMatrix(normalWs, client->m_Orientation, normalOs);
            out->normal.x = normalWs.x;
            out->normal.y = normalWs.y;
            out->normal.z = normalWs.z;

            // The hit ledge's client data (its part id), or 0.
            out->partID = (hit->hit_compact_ledge != nullptr)
                              ? (unsigned)hit->hit_compact_ledge->ClientData
                              : 0;
            ++count;
            ++out;
        }

        solver.min_hash.remove(hit);
    }

    return count;
}

// FUN_0628d450. Every object whose client is non-null goes to OutObjects, at most MaxObjects.
// Returns Count. Nothing else is tested.
int CPhysicalSystem::FindSphereCollisions(Vector const& center, float radius, CObject** outObjects, int maxObjects)
{
    FIVP_Sphere_Query_Record record;
    record.Center.x = center.x;
    record.Center.y = center.y;
    record.Center.z = center.z;
    record.Unwritten_0x0c = 0.0f;  // uninitialised in retail; never read
    record.Radius = radius;
    record.MaxLedgeTreeDepth = 4;

    IVP_Sphere_Object_Query query;
    query.collect_objects(&record, m_Environment);

    int count = 0;
    for (int i = 0; i < (int)query.Found.n_elems; ++i)
    {
        if (count >= maxObjects)
        {
            break;
        }
        CObject* const client = static_cast<CObject*>(query.Found.elems[i]->client_data);
        if (client != nullptr)
        {
            outObjects[count] = client;
            ++count;
        }
    }
    return count;
}

