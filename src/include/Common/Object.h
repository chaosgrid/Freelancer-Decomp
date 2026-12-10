// Declarations of CObject, the base of the object classes of Common.dll, with CEngineObject and
// CEquipmentObj. The subclasses (CSimple, the projectile, loot and asteroid classes,
// CEqObj, CShip, CSolar) have their own headers.
//
// CEngineObject is the IEngineInstance implementation under every object. See
// docs/re/common_physys.md.
//
// Retail: Common.dll, class CObject and its subclasses.

#pragma once

#include "Exports.h"

#include "Archetype.h"
// Object.h itself needs CBase, the object archetypes and IObjDB only by pointer; the next three
// lines serve the files that include it (the object subclass headers and most Common TUs use
// the definitions through it).
#include "BaseProperties.h"
#include "EqObjArchetype.h"
#include "IObjDB.h"
#include "PhySys.h"
#include "CheapSet.h"
#include "DACOM/DACOM.h"
#include "EngBase/IEngineInstance.h"

// Forward declarations for CShip's watcher members and its atmosphere pointer
struct IObjRW;
struct CSolar;
class IBehaviorManager;
class IVP_SurfaceManager;           // CObject::SurfaceManager
class IVP_Real_Object;              // CObject::BodyPtr
class IVP_Controller;               // CObject::GolemController
namespace PhySys
{
    class CPhyCollisionStateManager;  // CObject::CollisionStateMgr
}

#include <cmath>
#include <cstddef>
#include <list>
#include <map>
#include <set>
#include <vector>

// One CObject::PartMap element: the part id (hardpoint CRC), its engine instance, and the
// shield-part flag that IsShieldPart reads and FlagPartAsShield sets.
struct PartMapEntry
{
    unsigned PartID;
    long EngineInstanceID;
    unsigned char ShieldPart;
};

// The start of every CObject: the engine instance, its transform, radius and instance flags.
// Every IEngineInstance override is private: the engine reaches them through IEngineInstance
// only.
struct COMMON_API CEngineObject : public IEngineInstance  // retail: EngineObject
{
public:
    CEngineObject();
    virtual ~CEngineObject();

private:
    virtual void DACOM_API InitializeInstance(long inst);  // retail: initialize_instance
    virtual void DACOM_API CreateInstance(long inst);  // retail: create_instance
    virtual void DACOM_API DestroyInstance(long inst);  // retail: destroy_instance
    virtual void DACOM_API SetPosition(long inst, Vector const& pos);  // retail: set_position
    virtual Vector const& DACOM_API GetPosition(long inst) const;  // retail: get_position
    // retail: set_orientation
    virtual void DACOM_API SetOrientation(long inst, Matrix const& orient);
    virtual Matrix const& DACOM_API GetOrientation(long inst) const;  // retail: get_orientation
    // retail: set_transform
    virtual void DACOM_API SetTransform(long inst, Transform const& xform);
    virtual Transform const& DACOM_API GetTransform(long inst) const;  // retail: get_transform
    // retail: get_centered_radius
    virtual void DACOM_API GetCenteredRadius(long inst, float* outRadius,
                                               Vector* outCenter) const;
    // retail: set_centered_radius
    virtual void DACOM_API SetCenteredRadius(long inst, float newRadius,
                                               Vector const& center);
    // retail: set_instance_flags
    virtual void DACOM_API SetInstanceFlags(long inst, unsigned long flags);
    // retail: get_instance_flags
    virtual unsigned long DACOM_API GetInstanceFlags(long inst) const;
    virtual bool DACOM_API JointChanged(long inst);  // retail: joint_changed
    // Base-level defaults: the getters always return the zero vector (the original backs
    // them with a lazily-constructed function-local static) and the setters do nothing.
    // CObject's no-arg GetVelocity() / GetAngularVelocity() hide them by name.
    virtual Vector const& DACOM_API GetVelocity(long inst) const;  // retail: get_velocity
    virtual void DACOM_API SetVelocity(long inst, Vector const& vel);  // retail: set_velocity
    // retail: get_angular_velocity
    virtual Vector const& DACOM_API GetAngularVelocity(long inst) const;
    // retail: set_angular_velocity
    virtual void DACOM_API SetAngularVelocity(long inst, Vector const& angVel);

public:
    void SetPosition(Vector const& pos);  // retail: set_position
    void SetOrientation(Matrix const& orient);  // retail: set_orientation
    void SetTransform(Transform const& xform);  // retail: set_transform
    Transform const& GetTransform() const;  // retail: get_transform
    Matrix const& GetOrientation() const;  // retail: get_orientation
    Vector const& GetPosition() const;  // retail: get_position
    long GetIndex() const;  // retail: get_index
    // The original returns a const-qualified float.
    float const GetRadius() const;  // retail: get_radius
    void UpdateTree() const;  // retail: update_tree

protected:
    int m_EngineInstanceID; // +0x04  set by InitializeInstance
    Matrix m_Orientation;   // +0x08  starts as identity
    Vector m_WorldPosition; // +0x2c

private:
    float m_Radius;         // +0x38
    Vector m_RadiusCenter;  // +0x3c  GetCenteredRadius / SetCenteredRadius
    unsigned long m_InstanceFlags; // +0x48  GetInstanceFlags / SetInstanceFlags

private:
    // Calls the virtual SetCenteredRadius(m_EngineInstanceID, newRadius, center) instead of
    // storing the fields directly.
    void SetCenteredRadius(float newRadius, Vector const& center);  // retail: set_centered_radius

    struct LayoutCheck;
};

static_assert(sizeof(CEngineObject) == 0x4c, "CEngineObject sizeof 0x4c");

struct CEngineObject::LayoutCheck
{
    static_assert(offsetof(CEngineObject, m_EngineInstanceID) == 0x04, "CEngineObject+0x04 instance");
    static_assert(offsetof(CEngineObject, m_Orientation) == 0x08, "CEngineObject+0x08 matrix");
    static_assert(offsetof(CEngineObject, m_WorldPosition) == 0x2c, "CEngineObject+0x2c position");
    static_assert(offsetof(CEngineObject, m_Radius) == 0x38, "CEngineObject+0x38 radius");
    static_assert(offsetof(CEngineObject, m_Orientation) + sizeof(Matrix) ==
                      offsetof(CEngineObject, m_WorldPosition),
                  "Orientation+WorldPosition overlay Transform");
};

struct COMMON_API CObject : public CEngineObject
{
    // The object class tags. A derived class carries every bit of its bases; Alloc builds the
    // eleven concrete classes.
    enum Class
    {
        CLASS_OBJECT = 1,
        // The default arguments of the CSimple and CEqObj constructors. No object is allocated
        // with either value (both classes are abstract).
        CLASS_SIMPLE = 0x03,
        CLASS_EQ_OBJ = 0x103,
        // The three low bits every CProjectile subclass carries (CMine, CCounterMeasure, CBeam,
        // CGuided); CProjectile is abstract, no object is allocated with exactly this value. The
        // original tests (ObjectClass & 7) == 7 to mean "a projectile".
        CLASS_PROJECTILE = 0x07,
        // The bits every CMunition subclass carries (CLASS_BEAM, CLASS_GUIDED; CMine and
        // CCounterMeasure derive from CProjectile directly and lack 0x20). CMunition is abstract;
        // no object is allocated with exactly this value. The original tests
        // (ObjectClass & 0x27) == 0x27.
        CLASS_MUNITION = 0x27,
        CLASS_MINE = 0x0f,
        CLASS_COUNTER_MEASURE = 0x17,
        CLASS_BEAM = 0x67,
        CLASS_GUIDED = 0xa7,
        CLASS_SOLAR = 0x303,
        CLASS_SHIP = 0x503,
        CLASS_LOOT = 0x803,
        CLASS_ASTEROID = 0x1003,
        CLASS_EQUIPMENT_OBJ = 0x2001,
        CLASS_DYNAMIC_ASTEROID = 0x4001
    };

    // Flag bits for Update(float, unsigned) below, exported by the original. UPDATE_DUMB is
    // NO_DYNAMICS|NO_SCANNER|NO_BEHAVIOR|NO_ACTIONS|NO_COUNTERMEASURE_AI. The original exports
    // no constant for bit 0x02.
    static unsigned int const UPDATE_DEFAULT;
    static unsigned int const NO_DYNAMICS;
    static unsigned int const NO_SCANNER;
    static unsigned int const NO_BEHAVIOR;
    static unsigned int const NO_ACTIONS;
    static unsigned int const NO_COUNTERMEASURE_AI;
    static unsigned int const UPDATE_DUMB;

protected:
    // Protected, as in the original; CObject::Alloc, a static member, builds the bare
    // CLASS_OBJECT case.
    explicit CObject(Class objectClass = CLASS_OBJECT);

public:
    // Copies every field; the containers are deep-copied. The CSimple-family copy constructors
    // delegate to it.
    CObject(CObject const& other);

protected:
    // Protected, as in the original: objects die through Release().
    virtual ~CObject();

public:
    // Sets m_EngineInstanceID to -1 and deletes the object when it holds the last reference.
    virtual void DACOM_API DestroyInstance(long inst);  // retail: destroy_instance

    static CObject* __cdecl Alloc(Class objectClass);
    static int __cdecl Count(Class objectClass);
    static CObject* __cdecl Find(long engineInstanceID, Class objectClass);
    static CObject* __cdecl Find(unsigned const& id, Class objectClass);
    static CObject* __cdecl FindFirst(Class objectClass);
    static CObject* __cdecl FindNext();
    static void __cdecl ShrinkHeaps();  // retail: ReleaseAll

    virtual void Open(Archetype::CRootArchetype* arch);  // retail: open
    void EnableCollisionsR(bool enable);  // retail: enable_collisions_r
    virtual int Update(float dt, unsigned flags);  // retail: update
    // Velocity of the physics body, or zero without one.
    virtual Vector GetVelocity() const;  // retail: get_velocity
    // Angular velocity of the physics body in world space, or zero without one.
    virtual Vector GetAngularVelocity() const;  // retail: get_angular_velocity
    // Both do nothing at this level; CEqObj overrides them. UnmakePhysical() calls
    // DisableControllers() before PhySys::UnMakePhysicalR, RemakePhysical() calls
    // EnableControllers() after PhySys::ReMakePhysicalR.
    virtual void DisableControllers();  // retail: disable_controllers
    virtual void EnableControllers();  // retail: enable_controllers
    virtual float GetPhysicalRadiusR(Vector& outCenter) const;  // retail: get_physical_radius_r
    // Non-virtual aliases that call GetPhysicalRadiusR. The no-arg overload discards the
    // computed center into a throwaway local.
    float HierarchyRadius() const;  // retail: hierarchy_radius
    float HierarchyRadius(Vector& outCenter) const;  // retail: hierarchy_radius
    // Collects this object and every CObject in its engine hierarchy, then adds the phantom
    // intruders' roots of each one whose collision state is on.
    // retail: get_intruder_set_r
    void GetIntruderSetR(CheapSet<CObject*, std::less<CObject*>>& out);
    virtual Vector GetCenterOfMass() const;  // retail: get_center_of_mass
    // Mass of the physics body, or the archetype's mass without one.
    virtual float GetMass() const;  // retail: get_mass
    // Copies the physics part's extents into outMin / outMax; false if PhyPart is null.
    // retail: get_surface_extents
    virtual bool GetSurfaceExtents(Vector& outMin, Vector& outMax) const;
    virtual void UnmakePhysical();  // retail: unmake_physical
    // PhySys::ReMakePhysicalR(this, parms, radius), then EnableControllers().
    // retail: remake_physical
    virtual void RemakePhysical(PhySys::CreateParms const& parms, float radius);
    // Moves the object to the position and orientation, attached when attach is set.
    // retail: beam_object
    virtual void BeamObject(Vector const& pos, Matrix const& orient, bool attach);
    // Maps a part id to its engine instance.
    long PartToInst(unsigned partID) const;  // retail: part_to_inst
    // Moment of inertia of the physics body, or the zero vector without one.
    Vector GetMomentOfInertia() const;  // retail: get_moment_of_inertia
    // No-op without a physics body.
    void AddImpulse(Vector const& impulse);  // retail: add_impulse
    // No-op without a physics body.
    void AddImpulse(Vector const& impulse, Vector const& point);  // retail: add_impulse
    // Reverse lookup of PartToInst: engine instance -> part id, or 0.
    unsigned InstToPart(long engineInst) const;  // retail: inst_to_part
    // True if the PartMap entry for partID has its shield-part flag set.
    bool IsShieldPart(unsigned partID) const;  // retail: is_shield_part
    // Same PartMap scan as IsShieldPart, but sets the shield-part flag on a match instead of
    // reading it. False if partID isn't found.
    bool FlagPartAsShield(unsigned partID);  // retail: flag_part_as_shield

    Archetype::CRootArchetype* GetArchetype() const;  // retail: get_archetype
    unsigned AddRef();
    unsigned Release();
    // on appends advisor to Advisors; otherwise removes every element equal to advisor.
    void Advise(CBase* advisor, bool on);  // retail: advise

    // Per-size Heap pools for the sizes of CObject, CProjectile, CGuided, CBeam, CSolar and
    // CShip; every other size goes to malloc/free. noexcept so a new-expression checks the
    // result for null before running the constructor, as the original's CObject::Alloc does.
    static void* operator new(unsigned int size) noexcept;
    static void operator delete(void* ptr, unsigned int size);

    // The original exports no CObject::operator=, and nothing assigns a CObject.
    CObject& operator=(CObject const&) = delete;

    // Stores the physics body and the PhySys system it lives in.
    void SetBody(IVP_Real_Object* body, unsigned physicsSystemID)
    {
        BodyPtr = body;
        PhysicsSystemID = physicsSystemID;
    }
    // Forgets the physics body: body pointer null, system id 0.
    void ClearBody()
    {
        BodyPtr = nullptr;
        PhysicsSystemID = 0;
    }

    Class ObjectClass;                  // +0x4c
    // +0x50: the PhySys system (star-system) id this object's physics body lives in, copied
    // from PhySys::CreateParms::SystemID. Set next to BodyPtr by PhySys::BuildIVPSphere and
    // ReMakePhysicalR, cleared with it on teardown, and passed to
    // PhySys::GetCurrentTime(unsigned) by AnimDB::Update.
    unsigned PhysicsSystemID;           // +0x50
    IVP_Real_Object* BodyPtr;           // +0x54  IVP physics body, null if not physical
    // +0x58: the object's physics part (owned by the archetype, not freed by ~CObject), or
    // null. Set by the PhySys part-body builders, from the root archetype's GetPhyPart or
    // PhyArch::GetDefaultPart. GetSurfaceExtents reads its ExtentsMin / ExtentsMax,
    // CAttachedEquip::Connect its hardpoint id list.
    PhyArch::Part const* PhyPart;       // +0x58
    // +0x5c: the IVP surface manager of this object's compound (part-mapped) body, or null.
    // The PhySys part-body builder stores it and hands it to the IVP polygon creation;
    // PartToInst only tests it for null.
    IVP_SurfaceManager* SurfaceManager;
    // +0x60: the PhySys "golem" force controller, or null. PhySys::BuildIVPReal creates it
    // only for control mode 1, initialised from the GOLEM_* factors; AnimDB::Update drives it.
    // Typed IVP_Controller* because the dynamic casts in PhySys::GetVelocity and
    // CSimple::UpdateZones start from that type. It holds a FLControllerGolem
    // (AttachGolemController) or a CRemotePhysicsController (PhySys::RCBegin), both
    // IVP_Controller at offset 0.
    IVP_Controller* GolemController;    // +0x60
    // +0x64: one entry per part with its engine instance. The copy constructor deep-copies
    // it; the non-physical attachment paths append to it.
    std::vector<PartMapEntry> PartMap; // +0x64 .. +0x73
    // +0x74: a PhySys::AnimTechnique (retail: anim_technique): none, golem (driven by
    // GolemController) or merged (the body merged into the root's core), set from
    // PhySys::CreateParms by PhySys::BuildIVPReal. AnimDB::Update dispatches on it: golem
    // drives GolemController, merged drives BodyPtr.
    int PhysicsControlMode;             // +0x74
    // +0x78: the PhySys phantoms attached to this object. PhySys::AttachPhantom appends the
    // phantom and points it back at this object; ~CObject calls PhySys::DetachPhantom on the
    // front element until the list is empty. Deep-copied by the copy constructor.
    std::list<void*> Phantoms;          // +0x78 .. +0x83
    // +0x84: the object's PhySys collision-state manager, created by the PhySys build paths
    // and freed by PhySys::UnMakePhysical; CObject::Update forwards to it. The copy
    // constructor copies the pointer.
    PhySys::CPhyCollisionStateManager* CollisionStateMgr; // +0x84
    // +0x88: the copy constructor copies the pointer without AddRef.
    Archetype::CRootArchetype* Archetype;
    // +0x8c: the advisors. Advise(CBase*, bool) adds and removes; ~CObject calls
    // CBase::NotifyOfDestruction(this) on every element. Nothing in Common calls Advise
    // itself.
    std::list<CBase*> Advisors;         // +0x8c .. +0x97
    // +0x98: the copy constructor copies the source's live count instead of resetting it to 1,
    // as in the original.
    unsigned RefCount;
private:

    struct LayoutCheck;
};

static_assert(sizeof(CObject) == 0x9c, "CObject sizeof 0x9c");

struct CObject::LayoutCheck
{
    static_assert(offsetof(CObject, ObjectClass) == 0x4c, "CObject+0x4c Class");
    static_assert(offsetof(CObject, PhysicsSystemID) == 0x50, "CObject+0x50 PhySys system id");
    static_assert(offsetof(CObject, BodyPtr) == 0x54, "CObject+0x54 IVP body");
    static_assert(offsetof(CObject, SurfaceManager) == 0x5c, "CObject+0x5c surface manager");
    static_assert(offsetof(CObject, GolemController) == 0x60, "CObject+0x60 golem force controller");
    static_assert(offsetof(CObject, PartMap) == 0x64, "CObject+0x64 part map vector");
    static_assert(offsetof(CObject, PhysicsControlMode) == 0x74, "CObject+0x74 physics control mode");
    static_assert(offsetof(CObject, Phantoms) == 0x78, "CObject+0x78 phantom list");
    static_assert(offsetof(CObject, CollisionStateMgr) == 0x84, "CObject+0x84 collision state manager");
    static_assert(offsetof(CObject, Archetype) == 0x88, "CObject+0x88 archetype");
    static_assert(offsetof(CObject, Advisors) == 0x8c, "CObject+0x8c advisor list");
    static_assert(offsetof(CObject, RefCount) == 0x98, "CObject+0x98 refcount");
};

// The class test the original writes out wherever it narrows a CObject: true when the object's
// ObjectClass has every bit of objectClass (CLASS_EQ_OBJ 0x103 matches ships and solars too).
// Reads ObjectClass once per call; object must not be null.
inline bool IsObjectClass(CObject const* object, CObject::Class objectClass)
{
    return ((unsigned)object->ObjectClass & (unsigned)objectClass)
        == (unsigned)objectClass;
}

// object as a T* when it is not null and passes IsObjectClass, otherwise null. Every CObject class
// has CObject at offset 0, so the cast adds no null test of its own.
template <class T>
inline T* ObjectCast(CObject* object, CObject::Class objectClass)
{
    return (object != nullptr && IsObjectClass(object, objectClass)) ? static_cast<T*>(object) : nullptr;
}

template <class T>
inline T const* ObjectCast(CObject const* object, CObject::Class objectClass)
{
    return (object != nullptr && IsObjectClass(object, objectClass)) ? static_cast<T const*>(object) : nullptr;
}

// A bare CObject with no fields of its own; CPhysAttachment::Connect creates one for a gun
// mesh.
class COMMON_API CEquipmentObj : public CObject
{
public:
    explicit CEquipmentObj(Class objectClass = CLASS_EQUIPMENT_OBJ);
    CEquipmentObj(CEquipmentObj const& other);
    virtual ~CEquipmentObj();

    CEquipmentObj& operator=(CEquipmentObj const&) = delete;
};
