// Common-internal declarations shared by the physics source files that retail's physys.cpp and
// PhyObj.cpp are split into, and the include set they share.
//
// Shared helpers live in namespace CmnPhySys; CPhysicalSystem and FLControllerGolemParms keep
// their global names because other headers forward-declare them.
//
// Not a public header; it only arranges declarations for the physics source files.

#pragma once


#include "Common/PhySys.h"

#include "Common/Archetype.h"
#include "Common/Object.h"
#include "Common/Projectile.h"
#include "Common/IObjDB.h"
#include "Common/FLIDMaker.h"
#include "Common/Universe.h"
#include "Common/PhyArch.h"
#include "Common/CmnMisc.h"
#include "Server/Pub.h"
#include "Common/Csys.h"

#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "X86Math/X86Math.h"
#include "ivp_collision/ivp_collision.h"
#include "ivp_physics/ivp_core.h"
#include "ivp_physics/ivp_real_object.h"
#include "ivp_physics/ivp_environment.h"
#include "ivp_physics/ivp_controller.h"
#include "ivp_physics/ivp_material.h"
#include "ivp_physics/ivp_listener.h"
#include "ivp_physics/ivp_mindist_settings.h"
#include "ivp_collision/ivp_mindist.h"
#include "ivp_collision/ivp_compact_ledge.h"
#include "ivp_compact_builder/ivp_surface_builder_pointsoup.h"
#include "ivp_compact_builder/ivp_surface_builder_ledge_soup.h"
#include "ivp_physics/ivp_surman_polygon.h"
#include "ivp_collision/ivp_ray_solver.h"
#include "ivp_collision/ivp_sphere_query.h"

#include <assert.h>
#include <cstdint>
#include <float.h>
#include <math.h>
#include <new>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <map>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

#include <mmsystem.h>  // timeGetTime; winmm is linked by PlayerAccount.cpp

// Win32 macro conflict: PhySys::GetCurrentTime vs windows.h GetCurrentTime()
#ifdef GetCurrentTime
#undef GetCurrentTime
#endif


class IVP_Material;

// ============================================================================
// CPhysicalSystem -- one per star system: its Ipion environment, collision events and moving
// objects. The mapped value of the world map g_PhysicalSystems.
// ============================================================================
// retail: PhysicalSystem
struct CPhysicalSystem : public IVP_Listener_Object,
                        public IVP_Listener_Collision,
                        public IVP_Collision_Filter_Coll_Group_Ident
{
    explicit CPhysicalSystem(unsigned inSystemID);
    // Member teardown only; it does not delete the environment.
    virtual ~CPhysicalSystem() {}

    CPhysicalSystem(CPhysicalSystem const&) = delete;
    CPhysicalSystem& operator=(CPhysicalSystem const&) = delete;

    // First-use environment creation + refcount.
    void AddRef();
    // One reference dropped; the last one destroys the environment.
    void Release();
    // One PhySys::Update tick.
    void Update(float dt);
    // One simulation step of dt, counted in m_StepCount.
    void SimulateStep(float dt);
    // The beam ray cast of PhySys::GenerateCollisions.
    void GenerateCollisions(CBeam* beam, Vector const& direction, float length);
    int FindRayCollisions(Vector const& from, Vector const& to, PhySys::RayHit* hits, int maxHits);
    int FindSphereCollisions(Vector const& center, float radius, CObject** outObjects, int maxObjects);
    // Build Object's polygon body in this system.
    void CreatePolygonBody(CObject* object, IVP_RealObjectConstructionTemplate* vpRealObjectConstructionTemplate);
    // Build a ball body in this system.
    IVP_Ball* CreateBallBody(Vector const& position, Matrix const& orientation, float radius,
                             IVP_RealObjectConstructionTemplate* vpRealObjectConstructionTemplate);

    // IVP_Listener_Object
    virtual void event_object_deleted(IVP_Environment_Object_Notify_Event* event) override;
    // A no-op.
    virtual void event_object_created(IVP_Environment_Object_Notify_Event* /*Event*/) override {}
    virtual void event_object_revived(IVP_Environment_Object_Notify_Event* event) override;
    virtual void event_object_frozen(IVP_Environment_Object_Notify_Event* event) override;

    // IVP_Listener_Collision (the other slots keep the base's no-op bodies)
    virtual void event_pre_collision(IVP_Event_Collision* event) override;

    // IVP_Collision_Filter
    virtual int32_t check_objects_for_collision_detection(IVP_Real_Object* a, IVP_Real_Object* b) override;
    virtual void environment_will_be_deleted(IVP_Environment* env) override;

    unsigned SystemID;
    IVP_Environment* Environment;
    std::vector<PhySys::CollisionEvent> Collisions;
    std::set<CObject*> MovingObjects;
    int RefCount;
    // Simulation steps run so far (PhySys::GetStepCount).
    unsigned m_StepCount;
};

// The tuning struct PhySys::AttachGolemController builds on the stack and hands to the golem
// constructor (PhySys::RCBegin builds one the same way with its RC_* values).
struct FLControllerGolemParms : public IVP_Controller_Motion_Parms
{
    float MaxDeltaPosition;        // default 10.0f
    float DeltaOrientation;        // default PI/2
    // Default 10.0f; only copied into the golem controller, which never reads it.
    float Field_0x2c;
    // Default 1e20f; only copied into the golem controller, which never reads it.
    float Field_0x30;
    // Default 5.0f; only copied into the golem controller, which never reads it.
    float Field_0x34;

    // The base and the derived default constructor (FLControllerGolem.cpp).
    FLControllerGolemParms();
};

namespace CmnPhySys
{
    // The source-file names the original passes to FDUMP.
    const char g_PhySysSource[] = "E:\\FL\\Scratch\\Source\\Common\\physys.cpp";
    const char g_PhyObjSource[] = "E:\\FL\\Scratch\\Source\\Common\\PhyObj.cpp";

    // The game's single IVP material (PhySys.cpp).
    extern IVP_Material* g_PhySysMaterial;
    // The world map: one CPhysicalSystem per system id (PhySys.cpp).
    extern std::map<unsigned, CPhysicalSystem> g_PhysicalSystems;

    // The system a systemID names, looked up as the original's world-map readers do. Kept on
    // purpose as in the original: the lookup is not tested for end(), so a miss uses the
    // tree's head node, whose value storage was never constructed; the content is
    // uninitialised. Reading the node pointer never dereferences the iterator, so no
    // checked-iterator assert fires.
    // Callers: PhySys::Update, GetCollisions, GetCurrentTime, MovingObjectCount,
    // GenerateCollisions, FindSphereCollisions, BuildIVPSphere, PhySys_SplitInstance,
    // PhySys_ReMakeBody and the three CreatePhantom. The callers that do test (Startup,
    // Shutdown, PhySys_BuildPartIVP_Real, FindRayCollisions) use find().
    inline CPhysicalSystem& PhySys_FindSystem(unsigned systemID)
    {
        return g_PhysicalSystems.find(systemID)._Ptr->_Myval.second;
    }

    // Each helper below is exactly one IEngine call on an engine instance id (-1 for "none"),
    // nothing more.
    // GetRelatedInstance(from, flags, cursor): cursor -1 starts a walk, -1 ends it.
    // RELATED_CHILDREN walks from's direct children, RELATED_DESCENDANTS its whole subtree.
    enum : unsigned long
    {
        RELATED_DESCENDANTS = 0,
        RELATED_CHILDREN = 1,
    };
    inline long PhySys_RelatedInstance(long from, unsigned long flags, long cursor)
    {
        return DALib::g_Engine->GetRelatedInstance(from, flags, cursor);
    }

    // GetInstanceUserData: the CObject PhySys stored on the instance, or null.
    inline CObject* PhySys_InstanceObject(long instance)
    {
        return static_cast<CObject*>(DALib::g_Engine->GetInstanceUserData(instance));
    }

    // SetInstanceUserData.
    inline void PhySys_SetInstanceObject(long instance, CObject* object)
    {
        DALib::g_Engine->SetInstanceUserData(instance, object);
    }

    // GetInstanceParent.
    inline long PhySys_InstanceParent(long instance)
    {
        return DALib::g_Engine->GetInstanceParent(instance);
    }

    // Re-pose Object's jointed child instances (PhySys.cpp).
    void PhySys_UpdateJointedChildren(long instance, CObject* object);
    // The MatrixToQuaternion pose conversion of the body builders and CreatePhantom
    // (PhysicalSystem.cpp).
    void PhySys_OrientationToIvpQuat(Matrix const& orientation, IVP_U_Quat& out);
    // Deletes an old body pointer, null ignored (PhySysBuild.cpp).
    void PhySys_DeleteBody(IVP_Real_Object* body);
    // dst = a + b * scale (Phantom.cpp).
    void PhySys_Vec3AddMul(Vector& dst, Vector const& a, Vector const& b, float scale);
    // A phantom handle's position (Phantom.cpp).
    int PhySys_GetPhantomPosition(void* handle, Vector* outPosition);
    int PhySys_SetPhantomPosition(void* handle, Vector const* newPosition);
}
