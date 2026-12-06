// Common-internal declarations shared by the physics source files that retail's physys.cpp and
// PhyObj.cpp are split into, and the include set they share.
//
// Shared helpers live in namespace CmnPhySys; PhysicalSystem and FLControllerGolemParms keep
// their global names because other headers forward-declare them.
//
// Port-only: not a public header; it only arranges declarations for the physics source files.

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
#include "Common/Csys.h"  // Acquire3DMathEngine

#include "DACOM/DACOM.h"
#include "DALib/DALib.h"    // DALib::g_Engine (the instance-id helpers below)
#include "EngBase/EngBase.h"
#include "X86Math/X86Math.h"  // Quaternion, Matrix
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
// PhysicalSystem -- one per star system; the mapped value of the world map DAT_063fc098.
// RTTI: .?AUPhysicalSystem@@ with bases IVP_Listener_Object (+0x00), IVP_Listener_Collision
// (+0x04) and IVP_Collision_Filter_Coll_Group_Ident (+0x0c).
// ============================================================================
// retail: PhysicalSystem
struct CPhysicalSystem : public IVP_Listener_Object,
                        public IVP_Listener_Collision,
                        public IVP_Collision_Filter_Coll_Group_Ident
{
    // FUN_0628c1f0
    explicit CPhysicalSystem(unsigned inSystemID);
    // FUN_06289790 (deleting FUN_0628c2e0). Member teardown only; it does not delete the
    // environment.
    virtual ~CPhysicalSystem() {}

    CPhysicalSystem(CPhysicalSystem const&) = delete;
    CPhysicalSystem& operator=(CPhysicalSystem const&) = delete;

    // FUN_0628c900: first-use environment creation + refcount.
    void AddRef();
    // One reference dropped; the last one destroys the environment.
    void Release();
    // FUN_0628ca80: one PhySys::Update tick.
    void Update(float dt);
    // FUN_0628ccf0: the beam ray cast of PhySys::GenerateCollisions.
    void GenerateCollisions(CBeam* beam, Vector const& direction, float length);
    // FUN_0628d1a0
    int FindRayCollisions(Vector const& from, Vector const& to, PhySys::RayHit* hits, int maxHits);
    // FUN_0628d450
    int FindSphereCollisions(Vector const& center, float radius, CObject** outObjects, int maxObjects);
    // FUN_0628c7b0: build Object's polygon body in this system.
    void CreatePolygonBody(CObject* object, IVP_RealObjectConstructionTemplate* vpRealObjectConstructionTemplate);
    // FUN_0628c860: build a ball body in this system.
    IVP_Ball* CreateBallBody(Vector const& position, Matrix const& orientation, float radius,
                             IVP_RealObjectConstructionTemplate* vpRealObjectConstructionTemplate);

    // IVP_Listener_Object
    virtual void event_object_deleted(IVP_Environment_Object_Notify_Event* event) override; // LAB_0628c300
    // ICF-shared no-op.
    virtual void event_object_created(IVP_Environment_Object_Notify_Event* /*Event*/) override {}
    virtual void event_object_revived(IVP_Environment_Object_Notify_Event* event) override; // LAB_0628c5b0
    virtual void event_object_frozen(IVP_Environment_Object_Notify_Event* event) override;  // LAB_0628c660

    // IVP_Listener_Collision (the other slots keep the base's no-op bodies)
    virtual void event_pre_collision(IVP_Event_Collision* event) override; // LAB_0628c410

    // IVP_Collision_Filter
    virtual int32_t check_objects_for_collision_detection(IVP_Real_Object* a, IVP_Real_Object* b) override; // FUN_0628c770
    virtual void environment_will_be_deleted(IVP_Environment* env) override; // LAB_0628c7a0

    unsigned GetSystemID() const { return m_SystemID; }
    IVP_Environment* GetEnvironment() const { return m_Environment; }
    std::vector<PhySys::CollisionEvent> const& GetCollisions() const { return m_Collisions; }
    std::set<CObject*> const& GetMovingObjects() const { return m_MovingObjects; }
    int GetRefCount() const { return m_RefCount; }

private:
    unsigned m_SystemID;                                // +0x14
    IVP_Environment* m_Environment;                     // +0x18
    std::vector<PhySys::CollisionEvent> m_Collisions;   // +0x1c
    std::set<CObject*> m_MovingObjects;                 // +0x2c
    int m_RefCount;                                     // +0x40
};

// The stack-built tuning struct FUN_06288e60 hands to the golem constructor (PhySys::RCBegin
// builds one the same way with its RC_* values). Defaults from FUN_06342c40 + FUN_06343020.
// +0x00..+0x23 is IVP_Controller_Motion_Parms.
// Retail size 0x38.
struct FLControllerGolemParms : public IVP_Controller_Motion_Parms
{
    float maxDeltaPosition;        // +0x24  default 10.0f
    float deltaOrientation;        // +0x28  default PI/2
    float Field_0x2c;              // +0x2c  default 10.0f; only copied to IVP_Controller_Golem+0xc4 (never read there)
    float Field_0x30;              // +0x30  default 1e20f; only copied to IVP_Controller_Golem+0xc8 (never read there)
    float Field_0x34;              // +0x34  default 5.0f; only copied to IVP_Controller_Golem+0xcc (never read there)

    // FUN_06342c40 + FUN_06343020: the base and the derived default constructor
    // (FLControllerGolem.cpp).
    FLControllerGolemParms();
};

namespace CmnPhySys
{
    // .rdata source-file names retail passes to FDUMP.
    const char g_PhySysSource[] = "E:\\FL\\Scratch\\Source\\Common\\physys.cpp";
    const char g_PhyObjSource[] = "E:\\FL\\Scratch\\Source\\Common\\PhyObj.cpp";

    // DAT_063fc0bc, the game's single IVP material (PhySys.cpp).
    extern IVP_Material* g_PhySysMaterial;
    // DAT_063fc098, the world map (PhySys.cpp).
    extern std::map<unsigned, CPhysicalSystem> g_PhysicalSystems;

    // The system a SystemId names, looked up as retail's world-map readers do. Retail quirk
    // kept on purpose: the lookup is not tested for end(), so a miss uses the tree's head node,
    // whose value storage was never constructed. The port returns its own head node's storage
    // likewise (same address behaviour; the content is uninitialised in both). Reading the node
    // pointer never dereferences the iterator, so no checked-iterator assert fires.
    // Callers: PhySys::Update, GetCollisions, GetCurrentTime, MovingObjectCount,
    // GenerateCollisions, FindSphereCollisions, BuildIVP_Sphere, SplitInstance, ReMakeBody and
    // the three CreatePhantom. The callers that do test (Startup, Shutdown, BuildPartIVP_Real,
    // FindRayCollisions) use find().
    inline CPhysicalSystem& PhySys_FindSystem(unsigned systemID)
    {
        return g_PhysicalSystems.find(systemID)._Ptr->_Myval.second;
    }

    // Each helper below is exactly one IEngine slot call on an engine instance id (-1 for
    // "none"), nothing more.
    // IEngine +0xd8 GetRelatedInstance(From, Flags, Cursor): Cursor -1 starts a walk, -1 ends it.
    inline long PhySys_RelatedInstance(long from, unsigned long flags, long cursor)
    {
        return DALib::g_Engine->GetRelatedInstance(from, flags, cursor);
    }

    // IEngine +0x80 GetInstanceUserData: the CObject PhySys stored on the instance, or null.
    inline CObject* PhySys_InstanceObject(long instance)
    {
        return static_cast<CObject*>(DALib::g_Engine->GetInstanceUserData(instance));
    }

    // IEngine +0x7c SetInstanceUserData.
    inline void PhySys_SetInstanceObject(long instance, CObject* object)
    {
        DALib::g_Engine->SetInstanceUserData(instance, object);
    }

    // IEngine +0xd4 GetInstanceParent.
    inline long PhySys_InstanceParent(long instance)
    {
        return DALib::g_Engine->GetInstanceParent(instance);
    }

    // FUN_062883c0: re-pose Object's jointed child instances (PhySys.cpp).
    void PhySys_UpdateJointedChildren(long instance, CObject* object);
    // The MatrixToQuaternion pose conversion of the body builders and CreatePhantom
    // (PhysicalSystem.cpp).
    void PhySys_OrientationToIvpQuat(Matrix const& orientation, IVP_U_Quat& out);
    // FUN_06345450 on an old body pointer (PhySysBuild.cpp).
    void PhySys_DeleteBody(IVP_Real_Object* body);
    // FUN_0628be60: Dst = A + B * Scale (Phantom.cpp).
    void PhySys_Vec3AddMul(Vector& dst, Vector const& a, Vector const& b, float scale);
    // FUN_0628b740 / FUN_0628b6e0: a phantom handle's position (Phantom.cpp).
    int PhySys_GetPhantomPosition(void* handle, Vector* outPosition);
    int PhySys_SetPhantomPosition(void* handle, Vector const* newPosition);
}
