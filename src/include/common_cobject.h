// Declarations of the object classes of Common.dll: CObject, CSimple, CEqObj, CShip, CSolar and
// the projectile, loot, mine, counter-measure and asteroid classes, with the archetype groups and
// the dead-reckoned vector.
//
// Layouts are taken from the retail constructors. EngineObject is the IEngineInstance
// implementation under every object. See docs/re/common_physys.md.
//
// Retail: Common.dll, class CObject and its subclasses.

#pragma once

#include "common_exports.h"

// Common.dll CObject / CSimple / CEqObj / CShip — layouts from the retail ctors.
// See docs/re/common_physys.md.

#include "common_archetype.h"
#include "common_cequip.h"
#include "common_csys.h"
#include "common_goods.h"   // BaseWatcher (CGuided::m_TargetWatch)
#include "common_misc.h"    // DamageEntry::SubObjFate (CArchGroup::Kill)
#include "common_physys.h"
#include "common_reputation.h" // Costume (CEqObj::SpaceCostume)
#include "common_cheapset.h" // CheapSet<CObject*> (CObject::get_intruder_set_r)
#include "dacom.h"
#include "engine/engine_instance.h" // IEngineInstance (EngineObject's base)

// Forward declarations for CShip's watcher members and its atmosphere pointer
struct IObjRW;
struct CSolar;
class IBehaviorManager;
class IVP_SurfaceManager;           // CObject::m_SurfaceManager (+0x5c)
class IVP_Real_Object;              // CObject::m_BodyPtr (+0x54)
class IVP_Controller;               // CObject::m_GolemController (+0x60)

#include <cmath>
#include <cstddef>
#include <list>
#include <map>
#include <set>
#include <vector>

struct IObjDB;

// One CObject::m_PartMap element (0xc bytes, stride read off part_to_inst .text:0627d1e0 and
// FUN_0628f700): the part id (hardpoint CRC), its engine instance, and the is_shield_part
// flag in the low byte of the third word (is_shield_part reads, flag_part_as_shield writes
// only that byte).
struct PartMapEntry
{
    unsigned partID;                    // +0x00
    long engineInstanceID;              // +0x04
    unsigned char shieldPart;          // +0x08 (+0x09..+0x0b: alignment, no reader)
};
static_assert(sizeof(PartMapEntry) == 0xc, "FPartMapEntry is 0xc bytes");

namespace Archetype
{
    struct CRootArchetype;
    struct CShipArchetype;
}

// EngineObject ctor 0xa98a0. Prefix of every CObject. sizeof 0x4c. Retail spells it a struct
// (??4EngineObject@@QAEAAU0@ABU0@@Z) and keeps every IEngineInstance override private
// (?initialize_instance@EngineObject@@EAGXJ@Z -- E = private virtual): the engine reaches them
// through IEngineInstance only.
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
    // Listing 0xa99b0 / 0xa99f0. Base-level defaults: always the zero vector (retail backs
    // these with a lazily-constructed function-local static). CObject's no-arg
    // get_velocity()/get_angular_velocity() hide them by name.
    // Retail vftable 0x0639b5bc: +0x38 deleting dtor, +0x3c get_velocity, +0x40 set_velocity,
    // +0x44 get_angular_velocity, +0x48 set_angular_velocity -- 19 slots, so CObject's own
    // first new virtual (open) lands at +0x4c. Both setters are the shared empty body
    // .text:062a8910 (`RET 0xc`).
    virtual Vector const& DACOM_API GetVelocity(long inst) const;  // retail: get_velocity
    virtual void DACOM_API SetVelocity(long inst, Vector const& vel);  // retail: set_velocity
    // retail: get_angular_velocity
    virtual Vector const& DACOM_API GetAngularVelocity(long inst) const;
    // retail: set_angular_velocity
    virtual void DACOM_API SetAngularVelocity(long inst, Vector const& angVel);

public:
    // Thiscall listing 0x1cb10 / 0x1cb30 / 0x1cb50 / 0x1caf0 / 0x1cb70.
    void SetPosition(Vector const& pos);  // retail: set_position
    void SetOrientation(Matrix const& orient);  // retail: set_orientation
    void SetTransform(Transform const& xform);  // retail: set_transform
    Transform const& GetTransform() const;  // retail: get_transform
    // .text:06263b80 (ICF with get_transform): LEA EAX,[this+0x8].
    Matrix const& GetOrientation() const;  // retail: get_orientation
    // .text:06356500: LEA EAX,[this+0x2c].
    Vector const& GetPosition() const;  // retail: get_position
    // .text:062d1ad0: MOV EAX,[this+0x4].
    long GetIndex() const;  // retail: get_index
    // Retail returns a const-qualified float: ?get_radius@EngineObject@@QBE?BMXZ.
    float const GetRadius() const;  // retail: get_radius
    void UpdateTree() const;  // retail: update_tree

    int m_EngineInstanceID; // +0x04  FEngineInstance* from initialize_instance
    Matrix m_Orientation;   // +0x08  identity — IEngine+0xa0 / +0x98
    Vector m_WorldPosition; // +0x2c
    float m_Radius;         // +0x38
    Vector m_RadiusCenter;  // +0x3c  get/set_centered_radius
    unsigned long m_InstanceFlags; // +0x48  get/set_instance_flags 06309a90/06309aa0

private:
    // Listing 0x1cb80. Dispatches through vtable slot +0x28
    // (set_centered_radius(EngineInstanceId, NewRadius, Center)), not a direct store.
    void SetCenteredRadius(float newRadius, Vector const& center);  // retail: set_centered_radius
};

static_assert(sizeof(CEngineObject) == 0x4c, "CEngineObject sizeof 0x4c");
static_assert(offsetof(CEngineObject, m_EngineInstanceID) == 0x04, "CEngineObject+0x04 instance");
static_assert(offsetof(CEngineObject, m_Orientation) == 0x08, "CEngineObject+0x08 matrix");
static_assert(offsetof(CEngineObject, m_WorldPosition) == 0x2c, "CEngineObject+0x2c position");
static_assert(offsetof(CEngineObject, m_Radius) == 0x38, "CEngineObject+0x38 radius");
static_assert(offsetof(CEngineObject, m_Orientation) + sizeof(Matrix) ==
                  offsetof(CEngineObject, m_WorldPosition),
              "Orientation+WorldPosition overlay Transform");

struct COMMON_API CObject : public CEngineObject
{
public:
    // Alloc switch (0x062aee50). All 11 classes constructed.
    enum Class
    {
        CLASS_OBJECT = 1,
        // 0x03 / 0x103: the default arguments retail's `default constructor closure's push
        // for CSimple (.text:06281440 PUSH 0x3) and CEqObj (.text:06287600 PUSH 0x103). No
        // retail object is allocated with either value (both classes are abstract).
        CLASS_SIMPLE = 0x03,
        CLASS_EQ_OBJ = 0x103,
        // The three low bits every CProjectile subclass carries (Mine, CounterMeasure, Beam, Guided);
        // CProjectile is abstract, no object is allocated with exactly this value. Retail tests
        // (ObjectClass & 7) == 7 to mean "a projectile".
        CLASS_PROJECTILE = 0x07,
        // The bits every CMunition subclass carries (Beam 0x67, Guided 0xa7; CMine and
        // CCounterMeasure derive from CProjectile directly and lack 0x20). CMunition is abstract;
        // no object is allocated with exactly this value. Retail tests (ObjectClass & 0x27) == 0x27.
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

    // Flag bits for update(float, unsigned) below, exported as `public: static unsigned int
    // const CObject::<NAME>` in .rdata 0x0639e524..0x0639e53c (ordinals 2068, 1853, 1854, 1851,
    // 1850, 1852, 2069). UPDATE_DUMB == 0x3d is NO_DYNAMICS|NO_SCANNER|NO_BEHAVIOR|NO_ACTIONS|
    // NO_COUNTERMEASURE_AI. Retail exports no constant for bit 0x02.
    static unsigned int const UPDATE_DEFAULT;        // 0x0639e524 = 0x00
    static unsigned int const NO_DYNAMICS;           // 0x0639e528 = 0x01, read at 062960aa/062b0e75
    static unsigned int const NO_SCANNER;            // 0x0639e52c = 0x04, read at 0629f719
    static unsigned int const NO_BEHAVIOR;           // 0x0639e530 = 0x08, read at 062aa5b0
    static unsigned int const NO_ACTIONS;            // 0x0639e534 = 0x10, read at 062b0e3a
    static unsigned int const NO_COUNTERMEASURE_AI;  // 0x0639e538 = 0x20, read at 0629a33a
    static unsigned int const UPDATE_DUMB;           // 0x0639e53c = 0x3d

protected:
    // Default argument: retail's CObject::`default constructor closure' (.text:0627d040) is
    // `PUSH 0x1 / CALL CObject::CObject / RET`. The ctor itself is protected in retail
    // (??0CObject@@IAE@W4Class@0@@Z); CObject::Alloc, a static member, builds the bare
    // CLASS_OBJECT case.
    explicit CObject(Class objectClass = CLASS_OBJECT);

public:
    // Retail has no standalone CObject copy ctor symbol: this field copy (0x062811b0) is
    // inlined at the top of every CSimple-family copy ctor. Out of line here so CSimple(Other)
    // can delegate to it.
    CObject(CObject const& other);

protected:
    // Retail: ??1CObject@@MAE@XZ (M = protected virtual). Objects die through Release().
    virtual ~CObject();

public:
    // Listing 0x4f610 stdcall. Clears this+4; refcount==1 → dtor slot +0x38 (delete this).
    // Not FindChild / IVP. EngBase FreeOwnedTransform CallRelease still 1-arg.
    virtual void DACOM_API DestroyInstance(long inst);  // retail: destroy_instance

    static CObject* __cdecl Alloc(Class objectClass);
    static int __cdecl Count(Class objectClass);
    static CObject* __cdecl Find(long engineInstanceID, Class objectClass);
    static CObject* __cdecl Find(unsigned const& id, Class objectClass);
    static CObject* __cdecl FindFirst(Class objectClass);
    static CObject* __cdecl FindNext();
    // Listing 0x4ef00. Retail never releases or deletes a live CObject here; see the .cpp.
    static void __cdecl ReleaseAll();

    virtual void Open(Archetype::CRootArchetype* arch);  // retail: open
    void EnableCollisionsR(bool enable);  // retail: enable_collisions_r
    virtual int Update(float dt, unsigned flags);  // retail: update
    // Listing 0x1d120. Vcall +0x54 from CELauncher::ComputeLaunchInfo. IVP body @ +0x54.
    virtual Vector GetVelocity() const;  // retail: get_velocity
    // Listing 0x1d150. Angular velocity from the IVP body, or zero. Vtable+0x58.
    virtual Vector GetAngularVelocity() const;  // retail: get_angular_velocity
    // Retail vtable+0x5c / +0x60 (??_7CObject@@6B@ 0x0639b6c8 / 0x0639b6cc). At this level
    // both slots are the single empty body at .text:062a8920 (`RET`) exported under both
    // names; CEqObj's vftable (0x0639beb8 / 0x0639bebc) names them, disable first.
    // unmake_physical() calls +0x5c before PhySys::UnMakePhysicalR, remake_physical() calls
    // +0x60 after PhySys::ReMakePhysicalR (.text:062ad50a CALL [EDX+0x60]).
    virtual void DisableControllers();  // retail: disable_controllers
    virtual void EnableControllers();  // retail: enable_controllers
    virtual float GetPhysicalRadiusR(Vector& outCenter) const;  // retail: get_physical_radius_r
    // Listing 0x1cdd0 / 0x1cdf0. Non-virtual public aliases that dispatch through the same
    // vtable slot (+0x64) as get_physical_radius_r -- i.e. just call it. The no-arg overload
    // discards the computed center into a throwaway local.
    float HierarchyRadius() const;  // retail: hierarchy_radius
    float HierarchyRadius(Vector& outCenter) const;  // retail: hierarchy_radius
    // .text:062ad7c0 ?get_intruder_set_r@CObject@@QAEXAAU?$CheapSet@PAUCObject@@U?$less@PAUCObject@@@std@@@@@Z.
    // Collects this object and every CObject in its engine hierarchy, then adds the phantom
    // intruders' roots of each one whose collision state is on.
    // retail: get_intruder_set_r
    void GetIntruderSetR(CheapSet<CObject*, std::less<CObject*>>& out);
    virtual Vector GetCenterOfMass() const;  // retail: get_center_of_mass
    // Listing 0x4da60. Returns mass from IVP body or archetype.
    virtual float GetMass() const;  // retail: get_mass
    // 0x4d470, vtable+0x70. Reads the two Vectors at m_PhyPart+8/+0x14 into OutMin/OutMax;
    // false if m_PhyPart (+0x58) is null.
    // retail: get_surface_extents
    virtual bool GetSurfaceExtents(Vector& outMin, Vector& outMax) const;
    virtual void UnmakePhysical();  // retail: unmake_physical
    // Listing 0x4d4f0: PhySys::ReMakePhysicalR(this, Parms, Radius) then
    // enable_controllers() (vtable +0x60).
    // retail: remake_physical
    virtual void RemakePhysical(PhySys::CreateParms const& parms, float radius);
    // Listing 0x1cb70, the last CObject vtable slot (+0x7c). Beam/attach object at
    // position/orientation.
    // retail: beam_object
    virtual void BeamObject(Vector const& pos, Matrix const& orient, bool attach);
    // Listing 0x1d1e0. Map part index to engine instance. Non-virtual
    // (?part_to_inst@CObject@@QBEJI@Z).
    long PartToInst(unsigned partID) const;  // retail: part_to_inst
    // Listing 0x1d0b0. IVP moment-of-inertia, or zero vector without a physics body.
    Vector GetMomentOfInertia() const;  // retail: get_moment_of_inertia
    // Listing 0x1d0e0. No-op without a physics body.
    void AddImpulse(Vector const& impulse);  // retail: add_impulse
    // Listing 0x1d100. No-op without a physics body.
    void AddImpulse(Vector const& impulse, Vector const& point);  // retail: add_impulse
    // Listing 0x1d220. Reverse lookup of part_to_inst: engine instance -> part index, or 0.
    unsigned InstToPart(long engineInst) const;  // retail: inst_to_part
    // Listing 0x1d250. True if the m_PartMap entry for PartId has its shield-part byte set.
    bool IsShieldPart(unsigned partID) const;  // retail: is_shield_part
    // 0x4d4c0. Same m_PartMap scan as is_shield_part, but sets the
    // shield-part byte to 1 on a match instead of reading it. False if PartId isn't found.
    bool FlagPartAsShield(unsigned partID);  // retail: flag_part_as_shield

    Archetype::CRootArchetype* GetArchetype() const;  // retail: get_archetype
    unsigned AddRef();
    unsigned Release();
    // .text:062af660 ?advise@CObject@@QAEXPAUCBase@@_N@Z: bOn -> push_back onto Advisors;
    // otherwise remove every element equal to the first match.
    void Advise(CBase* advisor, bool on);  // retail: advise

    // .text:062adbc0 / .text:062adc40. Per-size Heap pools (0x9c, 0xf0, 0x104, 0x120, 0x1ec,
    // 0x2dc; every other size goes to malloc/free). noexcept so a new-expression checks the
    // result for null before running the constructor, as retail's CObject::Alloc does.
    static void* operator new(unsigned int size) noexcept;
    static void operator delete(void* ptr, unsigned int size);

    // Retail exports no CObject::operator= (VC6 only emitted the implicit one on use, and
    // nothing assigns a CObject).
    CObject& operator=(CObject const&) = delete;

    Class m_ObjectClass;                  // +0x4c
    // +0x50: the PhySys system (star-system) id this object's physics body lives in -- the
    // key of PhySys's system map DAT_063fc098 (the record's +0x14). Written next to m_BodyPtr
    // by PhySys::BuildIVP_Sphere (.text:06289471) and ReMakePhysicalR (.text:0628a681),
    // cleared with it on teardown, and passed to PhySys::GetCurrentTime(unsigned) by
    // AnimDB::Update (.text:0627e261).
    // Copied from PhySys::CreateParms::SystemId (+0x14).
    unsigned m_PhysicsSystemID;           // +0x50
    IVP_Real_Object* m_BodyPtr;           // +0x54  IVP physics body, null if not physical
    // +0x58: the object's physics part (Archetype-owned, not freed by ~CObject), or null.
    // Written by PhySys::BuildPartIVP_Real (.text:06289138) and the part-instance builder
    // (.text:0628a14d, Root::get_phy_part or PhyArch::GetDefaultPart); zeroed by the ctor
    // (.text:062af317). get_surface_extents reads its m_ExtentsMin/m_ExtentsMax (+0x08/+0x14),
    // CAttachedEquip::Connect its hardpoint id list.
    PhyArch::Part const* m_PhyPart;       // +0x58
    // +0x5c: the IVP surface manager of this object's compound (part-mapped) body, or null.
    // PhySys::BuildPartIVP_Real (FUN_06289100) stores it, FUN_0628c7b0 hands it to the IVP
    // polygon creation, and part_to_inst only tests it for 0 (.text:0627d1e0: no surface
    // manager -> EngineInstanceId).
    IVP_SurfaceManager* m_SurfaceManager;
    // +0x60: the PhySys "golem" force controller, or null. A 0xd0-byte heap object (vtable
    // .rdata:0x0639c1c8) allocated by FUN_06288e60, the tail of PhySys::BuildIVP_Real, only
    // for control mode 1, initialised from the GOLEM_* factors. AnimDB::Update drives it
    // (FUN_06343580 / FUN_06343670, .text:0627e2c3 / 0627e2d9).
    // Typed IVP_Controller* because retail's __RTDynamicCast calls name that source type
    // (PhySys::GetVelocity .text:0628580f, CSimple::update_zones .text:062b5d38). It holds
    // a FLControllerGolem (AttachGolemController) or a CRemotePhysicsController
    // (PhySys::RCBegin), both IVP_Controller at offset 0.
    IVP_Controller* m_GolemController;    // +0x60
    // +0x64: std::vector<PartMapEntry> (VC6 layout: allocator byte +0x64, _First +0x68,
    // _Last +0x6c, _End +0x70). The ctor zeroes the three pointers (.text:062af327..062af32d;
    // the byte at +0x64 is the allocator, copied from an uninitialised temporary); the copy in
    // CSimple's copy ctor (.text:06281259..0628129e) deep-copies it exact-size (FUN_06282da0
    // count, operator_new(n*0xc), FUN_06282dc0 element copy); ~CObject frees _First
    // (.text:062af5c9..062af5df). FUN_0628f700 (vector::_Insert_n) appends at _Last from the
    // non-physical attachment paths.
    std::vector<PartMapEntry> m_PartMap; // +0x64 .. +0x73
    // +0x74: retail's anim_technique, a PhySys::AnimTechnique: none, golem (driven by
    // m_GolemController) or merged (the body merged into the root's core), set from
    // PhySys::CreateParms+0x18 by FUN_06288e60 (.text:06288e99 / 06288edd). AnimDB::Update
    // dispatches on it (.text:0627e12a): golem drives m_GolemController, merged m_BodyPtr
    // (FUN_06343cc0).
    int m_PhysicsControlMode;             // +0x74
    // +0x78: std::list<void*> of the PhySys phantoms attached to this object (VC6 layout:
    // allocator byte +0x78, _Myhead +0x7c, _Mysize +0x80). The ctor builds the empty head
    // (.text:062af337..062af351); PhySys::AttachPhantom push_backs the phantom and sets
    // phantom+0x14 = this (.text:0628b5cc..0628b5ff); ~CObject calls PhySys::DetachPhantom on
    // the front element until the list is empty (.text:062af4f3..062af513), then frees the
    // head (.text:062af59f..062af5c6). Deep-copied by CSimple's copy ctor (FUN_062819b0).
    std::list<void*> m_Phantoms;          // +0x78 .. +0x83
    // +0x84: the object's PhySys collision-state manager (operator_new(0x14) in the PhySys
    // build paths, freed by PhySys::UnMakePhysical); CObject::update forwards to it. Zeroed by
    // the ctor (.text:062af357), copied as a dword.
    PhySys::CPhyCollisionStateManager* m_CollisionStateMgr; // +0x84
    Archetype::CRootArchetype* m_Archetype;         // +0x88  copied as a raw pointer in the copy ctor (no
                                         // AddRef observed at the copy site).
    // +0x8c: std::list<CBase*> of advisors (VC6 layout: allocator byte +0x8c, _Myhead +0x90,
    // _Mysize +0x94), whose nodes come from the shared list-node pool DAT_063fc434/438/440
    // (VC6 allocator internals). CObject::advise(CBase*, bool) adds / removes; ~CObject calls
    // CBase::notify_of_destruction(this) on every element (.text:062af4d4..062af4f1). Retail
    // Common never calls advise itself (only the export entry references it).
    std::list<CBase*> m_Advisors;         // +0x8c .. +0x97
    unsigned m_RefCount;                  // +0x98  the copy ctor copies the source's live
                                         // refcount, not reset to 1 (retail quirk).
};

static_assert(sizeof(CObject) == 0x9c, "CObject sizeof 0x9c");
static_assert(offsetof(CObject, m_ObjectClass) == 0x4c, "CObject+0x4c Class");
static_assert(offsetof(CObject, m_PhysicsSystemID) == 0x50, "CObject+0x50 PhySys system id");
static_assert(offsetof(CObject, m_BodyPtr) == 0x54, "CObject+0x54 IVP body");
static_assert(offsetof(CObject, m_SurfaceManager) == 0x5c, "CObject+0x5c surface manager");
static_assert(offsetof(CObject, m_GolemController) == 0x60, "CObject+0x60 golem force controller");
static_assert(offsetof(CObject, m_PartMap) == 0x64, "CObject+0x64 part map vector");
static_assert(offsetof(CObject, m_PhysicsControlMode) == 0x74, "CObject+0x74 physics control mode");
static_assert(offsetof(CObject, m_Phantoms) == 0x78, "CObject+0x78 phantom list");
static_assert(offsetof(CObject, m_CollisionStateMgr) == 0x84, "CObject+0x84 collision state manager");
static_assert(offsetof(CObject, m_Archetype) == 0x88, "CObject+0x88 archetype");
static_assert(offsetof(CObject, m_Advisors) == 0x8c, "CObject+0x8c advisor list");
static_assert(offsetof(CObject, m_RefCount) == 0x98, "CObject+0x98 refcount");

// The class test the original writes out wherever it narrows a CObject: true when the object's
// ObjectClass has every bit of objectClass (CLASS_EQ_OBJ 0x103 matches ships and solars too).
// Reads ObjectClass once per call; object must not be null.
inline bool IsObjectClass(CObject const* object, CObject::Class objectClass)
{
    return ((unsigned)object->m_ObjectClass & (unsigned)objectClass)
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

// Listing operator_new(0x9c) Alloc(0x2001). CPhysAttachment::Connect gun mesh CObject.
class COMMON_API CEquipmentObj : public CObject
{
public:
    // .text:062940a0 ??0CEquipmentObj@@QAE@W4Class@CObject@@@Z; the default argument is what
    // CEquipmentObj::`default constructor closure' (.text:06292f40) pushes: 0x2001.
    explicit CEquipmentObj(Class objectClass = CLASS_EQUIPMENT_OBJ);
    // ??0CEquipmentObj@@QAE@ABV0@@Z (.text:06292d40): CObject(Other) + the vptr.
    CEquipmentObj(CEquipmentObj const& other);
    virtual ~CEquipmentObj();

    CEquipmentObj& operator=(CEquipmentObj const&) = delete;
};

static_assert(sizeof(CEquipmentObj) == 0x9c, "CEquipmentObj sizeof 0x9c");

struct COMMON_API CSimple : public CObject
{
public:
    // CSimple::CreateParms — CSimple::init 0x55b60. 0x5C bytes: the default member initializers
    // are retail's compiled default constructor (common.dll 062a6560, server.dll 06d08e20,
    // Freelancer.exe 0052e0a0), which writes +0x00..+0x58 and nothing else; every derived
    // record's own fields start at +0x5C.
    struct CreateParms
    {
        unsigned id = 0;                  // +0x00 → this+0xb0
        IObjDB* objDB = nullptr;          // +0x04 connect() → this+0xac
        unsigned ownerPlayer = 0;         // +0x08 → this+0xb4
        float hitPts = -1.0f;             // +0x0c  -1.0f = arch max
        Vector pos{0.0f, 0.0f, 0.0f};     // +0x10 → EngineObject+0x2c
        Matrix orient{1.0f, 0.0f, 0.0f,
                       0.0f, 1.0f, 0.0f,
                       0.0f, 0.0f, 1.0f}; // +0x1c → EngineObject+0x08
        Vector velocity{0.0f, 0.0f, 0.0f};        // +0x40 init_physics
        Vector angularVelocity{0.0f, 0.0f, 0.0f}; // +0x4c init_physics
        // +0x58 the client's CREATESHIP stores its own connection id here when the record is
        // marked by it (Freelancer.exe 0053b62f); every other creator leaves the constructor's 0.
        // No init reads it.
        unsigned markedByPlayerID = 0;
    };

    static_assert(offsetof(CreateParms, pos) == 0x10, "CSimple::CreateParms+0x10 pos");
    static_assert(offsetof(CreateParms, orient) == 0x1c, "CSimple::CreateParms+0x1c matrix");
    static_assert(offsetof(CreateParms, velocity) == 0x40, "CSimple::CreateParms+0x40 vel");
    static_assert(offsetof(CreateParms, markedByPlayerID) == 0x58, "CSimple::CreateParms+0x58 marked by");
    static_assert(sizeof(CreateParms) == 0x5c, "CSimple::CreateParms sizeof 0x5c");

    // Default argument: CSimple::`default constructor closure' (.text:06281440) pushes 0x3.
    explicit CSimple(Class objectClass = CLASS_SIMPLE);
    // 0x062811b0. CObject(Other), then CSimple's own fields including m_AttachedDamageObjs;
    // see common_csimple.cpp.
    CSimple(CSimple const& other);
    virtual ~CSimple();

    CSimple& operator=(CSimple const&) = delete;

    // New virtuals in retail slot order (??_7CSimple@@6B@ 0x0639b884): +0x80 init,
    // +0x84 cache_physical_props, +0x88 get_name, +0x8c is_targetable, +0x90 connect,
    // +0x94 disconnect, +0x98 set_hit_pts, +0x9c init_physics (_purecall, .text:06391fb0).
    virtual void Init(CreateParms const& parms);  // retail: init
    virtual void CachePhysicalProps();  // retail: cache_physical_props
    // Listing 0x55f70. Returns archetype nickname ID.
    virtual unsigned GetName() const;  // retail: get_name
    // .text:06281190: `MOV AL,[this+0xa0] / AND AL,1 / RET`.
    virtual bool IsTargetable() const;  // retail: is_targetable
    virtual void Connect(IObjDB* objDB);  // retail: connect
    virtual void Disconnect(IObjDB* objDB);  // retail: disconnect
    virtual void Open(Archetype::CRootArchetype* arch);  // retail: open
    virtual float GetPhysicalRadiusR(Vector& outCenter) const;  // retail: get_physical_radius_r
    // Listing 0x55fb0. Returns archetype HitPts field. NOT virtual in retail
    // (?get_max_hit_pts@CSimple@@QBEMXZ is Q, not U) -- nothing derives an override.
    float GetMaxHitPts() const;  // retail: get_max_hit_pts
    // Listing 0x55fc0. Returns current hit points (clamped to max).
    float GetHitPts() const;  // retail: get_hit_pts
    // Listing 0x55fd0. Stores hit points verbatim (no clamping in retail).
    virtual void SetHitPts(float newHitPts);  // retail: set_hit_pts
    // Pure in retail: CSimple's and CEqObj's vftable slot +0x9c is _purecall (.text:06391fb0),
    // and no CSimple::init_physics symbol exists.
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity) = 0;
    // .text:062b5fe0: HitPts / archetype HitPts, left unrounded in ST0; retail consumers compare
    // it there (Common 062aa548 FCOMP double, 062bf3a2 FCOMP; freelancer.exe 004dc791, 005355b3,
    // 00545ff0; Server.dll 06ce73d7, 06ce7ee6, 06ceb3be, 06ceee3a), so it is double here
    // (export ?get_relative_health@CSimple@@QBENXZ; retail QBEMXZ).
    double GetRelativeHealth() const;  // retail: get_relative_health
    // Listing 0x55e00. NOT virtual in retail (?get_scanner_interference@CSimple@@QBEMXZ is Q).
    // Re-samples the current zone's interference modifier through ITS OWN vtable slot +0x60
    // (a Zone-side virtual, unrelated to CObject's own +0x60 enable_controllers slot) and
    // scales the cached m_ZoneImmersion value (set by update_zones), clamped to [0,1].
    float GetScannerInterference() const;  // retail: get_scanner_interference
    // Listing 0x1cb70 override / 0x55ea0. CObject::beam_object then a refresh of the cached
    // center-of-mass/radius (vtable+0x84 -- see cpp for the ICF identity with
    // cache_physical_props).
    // retail: beam_object
    virtual void BeamObject(Vector const& pos, Matrix const& orient, bool attach) override;
    virtual void UnmakePhysical();  // retail: unmake_physical
    unsigned int const& GetID() const;  // retail: get_id
    unsigned int GetType() const;  // retail: get_type
    IObjDB* GetObjectDatabase() const;  // retail: get_object_database
    unsigned int GetOwnerPlayer() const;
    void SetOwnerPlayer(unsigned int playerID);

protected:
    // Retail: ?update_zones@CSimple@@IAEXMI@Z (I = protected); called from the derived
    // classes' update().
    void UpdateZones(float dt, unsigned int flags);  // retail: update_zones

public:

    // +0x9c. Every CSimple can be watched through this embedded Watchable; watchers recover
    // the CSimple by subtracting 0x9c (TractorArm::GetTarget/SetTarget, CEGun's lock).
    CWatchable m_SelfWatchable;    // +0x9c
    // m_SimpleFlags's bits.
    enum
    {
        SIMPLE_FLAG_TARGETABLE = 0x01,
    };
    unsigned char m_SimpleFlags;  // // +0xa0  bit0 targetable (+0xa1..+0xa3: alignment, never written)
    // +0xa4 / +0xa8: set by update_zones, the smallest physical zone at the object's position
    // (Common ZONE, vftable 063a5094) and that zone's GetImmersion there.
    Universe::IZone* m_CurrentZone; // +0xa4
    float m_ZoneImmersion;        // +0xa8

    IObjDB* m_ObjectDB;           // +0xac
    unsigned m_ID;                // +0xb0
    unsigned m_OwnerPlayer;       // +0xb4
    float m_HitPts;               // +0xb8
    // +0xbc (0x14 bytes in retail): the set of damaged-object hardpoint names already attached
    // to this object -- a VC6 std::set<CacheString> (allocator byte +0xbc, _Head +0xc0, _Nil
    // +0xc4, _Multi byte +0xc8, _Size +0xcc). Identified from its two users:
    //   CEqObj::is_damaged_obj_attached (.text:062a9590) = find(Name) != end(): lower_bound
    //     via FUN_062fcfb0 on this+0xbc, then `CMP ECX,[EAX+0xc] / JC` against the node key;
    //   CEqObj::attaching_damaged_obj (.text:062a95f0) = insert(Name): descend from
    //     [_Head+4] comparing `CMP EBP,[ESI+0xc] / SETC` (unsigned), then FUN_0628fd80 (_Insert).
    // The key is compared as the raw 32-bit CacheString::Value pointer (interned strings), so
    // the ordering is pointer order, not string order -- CacheStringLess below. The CSimple
    // copy ctor deep-copies it and the dtor frees it, as std::set's do.
    struct CacheStringLess
    {
        bool operator()(CacheString const& left, CacheString const& right) const
        {
            // A pointer compare is the same unsigned 32-bit compare (SETC).
            return left.m_Value < right.m_Value;
        }
    };
    std::set<CacheString, CacheStringLess> m_AttachedDamageObjs; // +0xbc
    unsigned char m_PadBcSet[0x14 - sizeof(std::set<CacheString, CacheStringLess>)]; // keeps +0xd0
    // +0xd0 / +0xdc: the lazily-cached center of mass and radius. cache_physical_props
    // (0x062b5ed0) writes both; get_physical_radius_r reads them and recomputes while
    // m_CachedRadius is the ctor's -1.0f sentinel.
    Vector m_CachedCenterOfMass;          // +0xd0 .. +0xdb
    float m_CachedRadius;                 // +0xdc .. +0xdf  -1.0f = not yet cached
    unsigned m_TypeBits;          // +0xe0  arch m_ObjectType after open
};

static_assert(sizeof(CSimple) == 0xe4, "CSimple sizeof 0xe4");
static_assert(offsetof(CSimple, m_SelfWatchable) == 0x9c, "CSimple+0x9c self-watchable");
static_assert(offsetof(CSimple, m_ObjectDB) == 0xac, "CSimple+0xac IObjDB");
static_assert(offsetof(CSimple, m_ID) == 0xb0, "CSimple+0xb0 id");
static_assert(offsetof(CSimple, m_OwnerPlayer) == 0xb4, "CSimple+0xb4 owner");
static_assert(offsetof(CSimple, m_HitPts) == 0xb8, "CSimple+0xb8 hit_pts");
static_assert(offsetof(CSimple, m_AttachedDamageObjs) == 0xbc, "CSimple+0xbc attached damage-object set");
static_assert(offsetof(CSimple, m_CachedCenterOfMass) == 0xd0, "CSimple+0xd0 cached center of mass");
static_assert(offsetof(CSimple, m_CachedRadius) == 0xdc, "CSimple+0xdc cached radius");
static_assert(offsetof(CSimple, m_TypeBits) == 0xe0, "CSimple+0xe0 type bits");

// Listing Heap DAT_063fc3e0 size 0x104 / DAT_063fc3f0 size 0x120.
// CProjectile 0xf0: CSimple + owner +0xe4 / lifetime +0xe8 / owner_safe +0xec.
struct COMMON_API CProjectile : public CSimple
{
public:
    struct CreateParms : CSimple::CreateParms
    {
        unsigned ownerID = 0; // +0x5c → this+0xe4
    };

    static_assert(offsetof(CreateParms, ownerID) == 0x5c, "CProjectile::CreateParms+0x5c owner");
    static_assert(sizeof(CreateParms) == 0x60, "CProjectile::CreateParms sizeof 0x60");

    explicit CProjectile(Class objectClass);
    virtual ~CProjectile();

    CProjectile& operator=(CProjectile const&) = delete;

    // ??_7CProjectile@@6B@ 0x0639bb0c: +0xa0 init, +0xa4 set_dead, +0xa8 expire_safe_time
    // (_purecall .text:06391fb0 -- no CProjectile::expire_safe_time symbol exists; CBeam,
    // CGuided, CMine and CCounterMeasure each supply one).
    virtual void Init(CreateParms const& parms);  // retail: init
    virtual int Update(float dt, unsigned flags);  // retail: update
    virtual void SetDead();  // retail: set_dead
    virtual void ExpireSafeTime() = 0;

    // 0x06262d50, ICF-folded `MOV EAX,[this+0x88]; RET` (see CMunition::munitionarch).
    Archetype::CProjectileArchetype const* Projarch() const;  // retail: projarch
    unsigned int const& GetOwner() const;  // retail: get_owner
    bool IsAlive() const;  // retail: is_alive
    bool IsOwnerSafe() const;  // retail: is_owner_safe

    unsigned m_OwnerID;        // +0xe4
    float m_Lifetime;          // +0xe8  arch Projectile+0x70
    float m_OwnerSafeTime;     // +0xec  arch Projectile+0x74
};

static_assert(sizeof(CProjectile) == 0xf0, "CProjectile sizeof 0xf0");
static_assert(offsetof(CProjectile, m_OwnerID) == 0xe4, "CProjectile+0xe4 owner");
static_assert(offsetof(CProjectile, m_Lifetime) == 0xe8, "CProjectile+0xe8 lifetime");
static_assert(offsetof(CProjectile, m_OwnerSafeTime) == 0xec, "CProjectile+0xec owner_safe");

// CMunition: the interposing layer between CProjectile and the guided/beam weapons.
// Retail exports exactly five CMunition symbols and nothing else:
//   ??0CMunition@@QAE@W4Class@CObject@@@Z   0x06286380  ctor(Class)
//   ??0CMunition@@QAE@ABU0@@Z               0x062863a0  copy ctor
//   ??1CMunition@@UAE@XZ                    0x06286c80  dtor (ICF-folded, see below)
//   ?munitionarch@CMunition@@QBEPBUMunition@Archetype@@XZ 0x06262d50 (ICF-folded)
//   ??_7CMunition@@6B@                      0x0639bbbc  vftable
//
// Layout: CMunition::CMunition(Class) at 0x06286380 is nine instructions --
// CALL CProjectile::CProjectile / MOV [ESI],&CMunition::`vftable' / MOV EAX,ESI / RET 4.
// It initialises no field of its own. The copy ctor at 0x062863a0 confirms this from the
// other side: it copies +0x04..+0xec and stops (0xec is CProjectile::m_OwnerSafeTime, the
// last CProjectile field), then re-stamps the vptr. So sizeof(CMunition)==sizeof(CProjectile).
//
// Vtable: 0x0639bbbc holds 43 slots (0x0639bbbc..0x0639bc64; 0x0639bc68 is CGuided's COL).
// All 43 match CProjectile::`vftable' (0x0639bb0c..0x0639bbb4): CMunition overrides
// nothing and adds only munitionarch().
//
// Hierarchy (RTTI BaseClassArrays, the authority -- ctor CALLs are useless here because
// MSVC elides the redundant intermediate vptr store):
//   CMunition COL 0x063a6ca8 -> hierarchy desc 0x063a6c98, 7 bases from array 0x063a6c78
//   CGuided   COL 0x063a6d08 -> 8 bases from array 0x063a6cd4: CGuided, CMunition, CProjectile, ...
//   CBeam     COL ...        -> 8 bases from array 0x063a6d34: CBeam,   CMunition, CProjectile, ...
//   CMine                    -> 7 bases from array 0x063a87f4: CMine,   CProjectile, ...  (NO CMunition)
// So CGuided and CBeam derive from CMunition; CMine and CCounterMeasure stay on CProjectile.
struct COMMON_API CMunition : public CProjectile
{
public:
    explicit CMunition(Class objectClass);
    virtual ~CMunition();

    CMunition& operator=(CMunition const&) = delete;

    // 0x06262d50, ICF-folded with CObject::get_archetype, CAsteroid::asteroidarch,
    // CMine::minearch, CShip::shiparch and ten more: `MOV EAX,[this+0x88]; RET`.
    // No null check in retail -- the fold body is two instructions.
    Archetype::CMunitionArchetype const* Munitionarch() const;  // retail: munitionarch
};

static_assert(sizeof(CMunition) == 0xf0, "CMunition sizeof 0xf0 (adds no field to CProjectile)");

// Listing Alloc(0xa7) Heap 0x104. CMunition vtable then CGuided fields.
struct COMMON_API CGuided : public CMunition
{
public:
    // operator= copies 0x1a dwords. Target is IObjRW* (Watchable at +8).
    struct COMMON_API CreateParms : CProjectile::CreateParms
    {
        // User-declared so that no implicit move members are generated and exported:
        // VC6 had none, and retail exports exactly the default ctor and copy assignment.
        CreateParms& operator=(CreateParms const&) = default;

        IObjRW* target = nullptr;           // +0x60
        unsigned short subTarget = 0;       // +0x64 (+0x66: padding; the ctor 062865e0 leaves it)
    };

    static_assert(offsetof(CreateParms, target) == 0x60, "CGuided::CreateParms+0x60 target");
    static_assert(offsetof(CreateParms, subTarget) == 0x64, "CGuided::CreateParms+0x64 sub");
    static_assert(sizeof(CreateParms) == 0x68, "CGuided::CreateParms sizeof 0x68");

    // Default argument: CGuided::`default constructor closure' (.text:06286820) pushes 0xa7.
    explicit CGuided(Class objectClass = CLASS_GUIDED);
    virtual ~CGuided();

    CGuided& operator=(CGuided const&) = delete;

    void Init(CreateParms const& parms);  // retail: init
    virtual int Update(float dt, unsigned flags);  // retail: update

protected:
    // Retail: ?init_physics@CGuided@@MAEXABVVector@@0@Z / ?expire_safe_time@CGuided@@MAEXXZ
    // (M = protected virtual).
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity);
    virtual void ExpireSafeTime();  // retail: expire_safe_time

public:
    IObjRW* GetTarget() const;  // retail: get_target
    void SetTarget(IObjRW* target);  // retail: set_target
    unsigned short GetSubTarget() const;  // retail: get_sub_target
    void SetSubTarget(unsigned short subTargetID);  // retail: set_sub_target
    bool MotorOn() const;  // retail: motor_on
    Archetype::MotorData const* GetMotorArch() const;  // retail: get_motor_arch
    bool SeekerCanSee(Vector const& pos) const;  // retail: seeker_can_see
    // .text:062acd60. The same range+cone test for an arbitrary seeker position/forward and
    // munition archetype: true when |Target-From| < m_SeekerRange and the unit direction's dot
    // with Forward is >= m_SeekerFovCos.
    // retail: seeker_can_see
    static bool __cdecl SeekerCanSee(Vector const& from, Vector const& target, Vector const& forward,
                                       Archetype::CMunitionArchetype const* arch);

    BaseWatcher m_TargetWatch;                  // +0xf0 watches Target's Watchable (IObjRW+8)
    unsigned short m_SubTarget;                 // +0xf8 (+0xfa: alignment, never written)
    Archetype::MotorData const* m_MotorArch;    // +0xfc
    float m_SeekerElapsed;                      // +0x100
};

static_assert(sizeof(CGuided) == 0x104, "CGuided sizeof 0x104");
static_assert(offsetof(CGuided, m_TargetWatch) == 0xf0, "CGuided+0xf0 watcher");
static_assert(offsetof(CGuided, m_SubTarget) == 0xf8, "CGuided+0xf8 sub_target");
static_assert(offsetof(CGuided, m_MotorArch) == 0xfc, "CGuided+0xfc motor");
static_assert(offsetof(CGuided, m_SeekerElapsed) == 0x100, "CGuided+0x100 elapsed");

// Listing Alloc(0x67) Heap 0x120. CMunition then colgroup / vel / trail.
// CBeam's copy ctor stamps CMunition::`vftable' (0x06286bd8) before copying its own
// +0xf0.. fields, matching its 8-entry RTTI base array.
struct COMMON_API CBeam : public CMunition
{
public:
    // Default argument: CBeam::`default constructor closure' (.text:06286c90) pushes 0x67.
    explicit CBeam(Class objectClass = CLASS_BEAM);
    virtual ~CBeam();

    CBeam& operator=(CBeam const&) = delete;

    // 0x06262d50 (ICF fold, `MOV EAX,[this+0x88]; RET`). Retail CBeam redeclares it, hiding
    // CMunition::munitionarch with the identical body.
    Archetype::CMunitionArchetype const* Munitionarch() const;  // retail: munitionarch

protected:
    // Retail: protected virtual (?init_physics@CBeam@@MAE..., ?expire_safe_time@CBeam@@MAEXXZ).
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity);
    virtual void ExpireSafeTime();  // retail: expire_safe_time

public:
    virtual Vector GetVelocity() const;  // retail: get_velocity
    virtual float GetMass() const;  // retail: get_mass

    void Move(float dt);  // retail: move
    void SetVelocity(Vector const& vel);  // retail: set_velocity
    Vector const& GetLastPos() const;  // retail: get_last_pos
    char const* GetCollisionGroup() const;  // retail: get_collision_group

    char m_CollisionGroup[8];  // +0xf0  itoa(owner, radix 0x18)
    Vector m_Velocity;         // +0xf8
    Vector m_OriginPos;        // +0x104 first-move snapshot
    Vector m_LastPos;          // +0x110 get_last_pos when bMoved
    unsigned char m_Moved;    // +0x11c (+0x11d..+0x11f: alignment)
};

static_assert(sizeof(CBeam) == 0x120, "CBeam sizeof 0x120");
static_assert(offsetof(CBeam, m_CollisionGroup) == 0xf0, "CBeam+0xf0 colgroup");
static_assert(offsetof(CBeam, m_Velocity) == 0xf8, "CBeam+0xf8 velocity");
static_assert(offsetof(CBeam, m_OriginPos) == 0x104, "CBeam+0x104 origin");
static_assert(offsetof(CBeam, m_LastPos) == 0x110, "CBeam+0x110 last pos");
static_assert(offsetof(CBeam, m_Moved) == 0x11c, "CBeam+0x11c moved");

// CMine: projectile subclass for space mines. Heap size 0xf0 (same as CProjectile).
// Derives from CProjectile directly, NOT from CMunition: CMine's RTTI base array at
// 0x063a87f4 has 7 entries (CMine, CProjectile, CSimple, ...) against CGuided's/CBeam's 8.
struct COMMON_API CMine : public CProjectile
{
public:
    struct CreateParms : CProjectile::CreateParms
    {
        // Extends CProjectile::CreateParms with mine-specific fields if any
    };

    // Default argument: CMine::`default constructor closure' (.text:062ac9d0) pushes 0xf.
    explicit CMine(Class objectClass = CLASS_MINE);
    virtual ~CMine();

    CMine& operator=(CMine const&) = delete;

    virtual int Update(float dt, unsigned flags);  // retail: update

    // ?minearch@CMine@@QAEPBUMine@Archetype@@XZ -- not const. 0x06262d50 ICF fold.
    Archetype::CMineArchetype const* Minearch();  // retail: minearch

protected:
    // Retail: protected virtual (?init_physics@CMine@@MAE..., ?expire_safe_time@CMine@@MAEXXZ).
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity);
    virtual void ExpireSafeTime();  // retail: expire_safe_time
};

static_assert(sizeof(CMine) == 0xf0, "CMine sizeof 0xf0 (inherits CProjectile)");

// CCounterMeasure: projectile subclass for countermeasures (chaff/flares).
// Like CMine, derives from CProjectile directly: RTTI base array 0x063a8124 (COL 0x063a8154,
// hierarchy descriptor 0x063a8144, numBaseClasses 7) reads CCounterMeasure, CProjectile,
// CSimple, ... -- no CMunition entry.
struct COMMON_API CCounterMeasure : public CProjectile
{
public:
    struct CreateParms : CProjectile::CreateParms
    {
    };

    // Default argument: CCounterMeasure::`default constructor closure' (.text:062a8570)
    // pushes 0x17.
    explicit CCounterMeasure(Class objectClass = CLASS_COUNTER_MEASURE);
    virtual ~CCounterMeasure();

    CCounterMeasure& operator=(CCounterMeasure const&) = delete;

    virtual int Update(float dt, unsigned flags);  // retail: update

    // ?countermeasure_arch@CCounterMeasure@@QAEPBUCounterMeasure@Archetype@@XZ -- not const.
    Archetype::CCounterMeasureArchetype const* CountermeasureArch();  // retail: countermeasure_arch

protected:
    // Retail: protected virtual (?init_physics@CCounterMeasure@@MAE...,
    // ?expire_safe_time@CCounterMeasure@@MAEXXZ).
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity);
    virtual void ExpireSafeTime();  // retail: expire_safe_time
};

static_assert(sizeof(CCounterMeasure) == 0xf0, "CCounterMeasure sizeof 0xf0");

// CLoot: cargo container dropped by destroyed ships/solars.
// CLoot::init 0x4c460 / CLoot::CLoot 0x4c400 / CLoot::update 0x4c680.
// Size from the allocation site, operator_new(0x104) before CLoot::CLoot.
struct COMMON_API CLoot : public CSimple
{
public:
    struct CreateParms : CSimple::CreateParms
    {
        unsigned ownerID;    // +0x5c → this+0xe4
        int nameID;          // +0x60 → this+0xe8  (IDS override; 0 → falls back to ContentsArch->IdsName)
        Archetype::CEquipmentArchetype const* contentsArch; // +0x64 → this+0xec (pre-resolved pointer, not an id)
        unsigned units;      // +0x68 → this+0xf0
        float contentsHitPts; // +0x6c → this+0xf4
        bool canAITractor;  // +0x70 → this+0xfc
        bool temporary;     // +0x71 → this+0xfd (+0x72/+0x73: alignment)
    };

    static_assert(offsetof(CreateParms, ownerID) == 0x5c, "CLoot::CreateParms+0x5c owner");
    static_assert(offsetof(CreateParms, nameID) == 0x60, "CLoot::CreateParms+0x60 name id");
    static_assert(offsetof(CreateParms, contentsArch) == 0x64, "CLoot::CreateParms+0x64 contents arch ptr");
    static_assert(offsetof(CreateParms, units) == 0x68, "CLoot::CreateParms+0x68 units");
    static_assert(offsetof(CreateParms, contentsHitPts) == 0x6c, "CLoot::CreateParms+0x6c hp");
    static_assert(offsetof(CreateParms, canAITractor) == 0x70, "CLoot::CreateParms+0x70 can_ai_tractor");
    static_assert(offsetof(CreateParms, temporary) == 0x71, "CLoot::CreateParms+0x71 temp flag");
    static_assert(sizeof(CreateParms) == 0x74, "CLoot::CreateParms sizeof 0x74");

    // Default argument: CLoot::`default constructor closure' (.text:0629d7f0) pushes 0x803.
    explicit CLoot(Class objectClass = CLASS_LOOT);
    // ??0CLoot@@QAE@ABU0@@Z (.text:0629d530): CSimple(Other) inlined, then CLoot's own fields.
    CLoot(CLoot const& other);
    virtual ~CLoot();

    CLoot& operator=(CLoot const&) = delete;

    virtual void Init(CreateParms const& parms);  // retail: init
    virtual int Update(float dt, unsigned flags);  // retail: update
    virtual void SetHitPts(float newHitPts);  // retail: set_hit_pts
    virtual unsigned GetName() const;  // retail: get_name

protected:
    // Retail: ?init_physics@CLoot@@MAEXABVVector@@0@Z (M = protected virtual).
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity);

public:
    unsigned GetOwner() const;  // retail: get_owner
    unsigned GetUnits() const;  // retail: get_units
    float GetVolume() const;  // retail: get_volume
    float GetContentsHitPts() const;  // retail: get_contents_hit_pts
    void SetUnits(unsigned count);  // retail: set_units
    void SetContentsHitPts(float pts);  // retail: set_contents_hit_pts
    bool IsLootTemporary() const;  // retail: is_loot_temporary
    bool CanAITractor() const;  // retail: can_ai_tractor
    // Retail returns a non-const pointer from a const method:
    // ?contents_arch@CLoot@@QBEPAUEquipment@Archetype@@XZ (and container_arch alike).
    Archetype::CEquipmentArchetype* ContentsArch() const;  // retail: contents_arch
    Archetype::CEquipmentArchetype* ContainerArch() const;  // retail: container_arch

    unsigned m_OwnerID;             // +0xe4
    int m_NameID;                   // +0xe8  IDS override; 0 → falls back to ContentsArch->IdsName
    Archetype::CEquipmentArchetype const* m_ContentsArch; // +0xec  cached resolved pointer (not an id)
    unsigned m_Units;               // +0xf0
    float m_ContentsHitPts;         // +0xf4
    float m_OwnerSafeTime;          // +0xf8  counts down from LOOT_OWNER_SAFE_TIME while OwnerId != 0
    bool m_CanAITractor;           // +0xfc
    bool m_Temporary;              // +0xfd (+0xfe/+0xff: alignment, never written)
    unsigned Reserved100;         // +0x100  zeroed/copied by retail ctor/copy-ctor; not read anywhere in this module
};

static_assert(sizeof(CLoot) == 0x104, "CLoot sizeof 0x104 (retail operator_new(0x104) before CLoot::CLoot)");
static_assert(offsetof(CLoot, m_OwnerID) == 0xe4, "CLoot+0xe4 owner");
static_assert(offsetof(CLoot, m_NameID) == 0xe8, "CLoot+0xe8 name id");
static_assert(offsetof(CLoot, m_ContentsArch) == 0xec, "CLoot+0xec contents arch ptr");
static_assert(offsetof(CLoot, m_Units) == 0xf0, "CLoot+0xf0 units");
static_assert(offsetof(CLoot, m_ContentsHitPts) == 0xf4, "CLoot+0xf4 hp");
static_assert(offsetof(CLoot, m_OwnerSafeTime) == 0xf8, "CLoot+0xf8 owner safe time");
static_assert(offsetof(CLoot, m_CanAITractor) == 0xfc, "CLoot+0xfc can_ai_tractor");
static_assert(offsetof(CLoot, m_Temporary) == 0xfd, "CLoot+0xfd temp flag");
static_assert(offsetof(CLoot, Reserved100) == 0x100, "CLoot+0x100 reserved");

// CmnAsteroid::CAsteroidField is a distinct, non-CObject subsystem (common_casteroid.h).
// CAsteroid only ever stores a back-pointer to it, so a forward declaration is enough here.
namespace CmnAsteroid
{
    class AsteroidField;
}

// CAsteroid: static asteroid rock spawned by CmnAsteroid::CAsteroidCube. A CSimple subclass
// (ObjectClass 0x1003): its ctor (0x062a2840) calls CSimple::CSimple(this, 0x1003) and the
// factory allocates 0xfc. CLoot calls that Ghidra shows as "CAsteroid::asteroidarch" are the
// shared ICF fold of every `MOV EAX,[this+0x88]` arch() accessor, not inheritance.
//
// CDynamicAsteroid (below) is unrelated: its ctor calls CObject::CObject(this, 0x4001)
// directly and operator_new(0x9c) == sizeof(CObject), so it adds no data members.
struct COMMON_API CAsteroid : public CSimple
{
public:
    // CAsteroid::init 0x428f0. init() extends CSimple::CreateParms with fields copied
    // straight into the matching CAsteroid+0xe8.. members below.
    struct CreateParms : CSimple::CreateParms
    {
        unsigned long asteroidID;    // +0x5c -> this+0xe8
        // The id of the owning asteroid cube: the cube's populate fills it (.text:062a6331)
        // and init() copies it to this+0xec (.text:062a290a).
        unsigned cubeID;             // +0x60 -> this+0xec
        bool mine;                  // +0x64 -> this+0xf0 (CAsteroid::is_mine)
        bool instantKill;           // +0x65 -> this+0xf1 (CAsteroid::is_instant_kill) (+0x66/+0x67: alignment)
        CmnAsteroid::AsteroidField const* ownerField; // +0x68 -> this+0xf8 (get_owner_field)
    };

    static_assert(offsetof(CreateParms, asteroidID) == 0x5c, "CAsteroid::CreateParms+0x5c id");
    static_assert(offsetof(CreateParms, cubeID) == 0x60, "CAsteroid::CreateParms+0x60 cube id");
    static_assert(offsetof(CreateParms, mine) == 0x64, "CAsteroid::CreateParms+0x64 mine");
    static_assert(offsetof(CreateParms, instantKill) == 0x65, "CAsteroid::CreateParms+0x65");
    static_assert(offsetof(CreateParms, ownerField) == 0x68, "CAsteroid::CreateParms+0x68 field");
    static_assert(sizeof(CreateParms) == 0x6c, "CAsteroid::CreateParms sizeof 0x6c");

    CAsteroid();
    CAsteroid(CAsteroid const& other);
    virtual ~CAsteroid();

    CAsteroid& operator=(CAsteroid const&) = delete;

    // 0x062a28f0. Non-virtual: hides CSimple::init (the +0x80 slot at 0639dc14 is still
    // CSimple::init); the cube's spawn loop calls CAsteroid::init by name.
    void Init(CreateParms const& parms);  // retail: init

protected:
    // 0x062a2930. Builds a near-immovable IVP body (Mass 1000, linear and angular damping
    // 1e6); retail never applies Velocity/AngularVelocity, so asteroids never move.
    // Retail: ?init_physics@CAsteroid@@MAEXABVVector@@0@Z (M = protected virtual).
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity);

public:
    // 0x062a28e0. Trivial passthrough (COMDAT-folded with CDynamicAsteroid::update).
    virtual int Update(float dt, unsigned flags);  // retail: update
    // 0x063623d0. COMDAT-folded with CSolar::get_velocity: always the zero vector.
    virtual Vector GetVelocity() const;  // retail: get_velocity

    Archetype::CAsteroidArchetype const* Asteroidarch() const;  // retail: asteroidarch
    // Retail's four accessors are non-const (?get_asteroid_id@CAsteroid@@QAEKXZ etc.):
    // .text:062a22b0 / 062a22c0 / 062a22d0 / 062a22e0.
    unsigned long GetAsteroidID();  // retail: get_asteroid_id
    bool IsMine();  // retail: is_mine
    bool IsInstantKill();  // retail: is_instant_kill
    CmnAsteroid::AsteroidField const* GetOwnerField();  // retail: get_owner_field
    // .text:0629d4d0 (ICF-folded with CLoot::set_contents_hit_pts): `MOV [this+0xf4],EAX`.
    // Stores the star-system id the owning cube passes in (SystemId below).
    void SetSystem(unsigned int inSystemID);  // retail: set_system

    unsigned char m_OpaqueE4[4];      // +0xe4 unidentified; only ever bulk-copied (copy ctor)
    unsigned long m_AsteroidID;       // +0xe8
    unsigned m_CubeID;                // +0xec  owning cube's id (CreateParms::CubeId)
    bool m_Mine;                     // +0xf0
    bool m_InstantKill;              // +0xf1
    // Stored by the owning CAsteroidCube before init() (the cube's SystemId, cube+0x50), not
    // through CreateParms. init_physics passes it as PhySys::CreateParms::SystemId.
    unsigned m_SystemID;              // +0xf4
    CmnAsteroid::AsteroidField const* m_OwnerField;  // +0xf8
};

static_assert(sizeof(CAsteroid) == 0xfc, "CAsteroid sizeof 0xfc (operator_new(0xfc), Alloc case 0x1003)");
static_assert(offsetof(CAsteroid, m_AsteroidID) == 0xe8, "CAsteroid+0xe8 id");
static_assert(offsetof(CAsteroid, m_CubeID) == 0xec, "CAsteroid+0xec cube id");
static_assert(offsetof(CAsteroid, m_Mine) == 0xf0, "CAsteroid+0xf0 mine");
static_assert(offsetof(CAsteroid, m_InstantKill) == 0xf1, "CAsteroid+0xf1 instant_kill");
static_assert(offsetof(CAsteroid, m_SystemID) == 0xf4, "CAsteroid+0xf4 system id");
static_assert(offsetof(CAsteroid, m_OwnerField) == 0xf8, "CAsteroid+0xf8 owner field");

// CDynamicAsteroid: animated/scripted asteroid-like scenery (ObjectClass 0x4001). A direct
// CObject subclass with no data members of its own (see CAsteroid above).
struct COMMON_API CDynamicAsteroid : public CObject
{
public:
    // CDynamicAsteroid::init (0x42a70) forwards straight into its own virtual init_physics,
    // passing pieces of this struct -- there's no CSimple-style CreateParms chain since
    // CDynamicAsteroid isn't a CSimple.
    struct CreateParms
    {
        unsigned systemID;          // +0x00
        Vector velocity;            // +0x04

        Vector angularVelocity;     // +0x10
    };

    static_assert(offsetof(CreateParms, velocity) == 0x04, "CDynamicAsteroid::CreateParms+0x4");
    static_assert(offsetof(CreateParms, angularVelocity) == 0x10, "CDynamicAsteroid::CreateParms+0x10");
    static_assert(sizeof(CreateParms) == 0x1c, "CDynamicAsteroid::CreateParms sizeof 0x1c");

    CDynamicAsteroid();
    CDynamicAsteroid(CDynamicAsteroid const& other);
    virtual ~CDynamicAsteroid();

    CDynamicAsteroid& operator=(CDynamicAsteroid const&) = delete;

    // 0x06262d50 (ICF fold, `MOV EAX,[this+0x88]; RET`).
    // retail: dynamicAsteroidArch
    Archetype::CDynamicAsteroidArchetype const* DynamicAsteroidArch() const;

    // 0x062a2a70. Non-virtual; just forwards to the virtual init_physics below.
    void Init(CreateParms const& parms);  // retail: init
    // 0x062a2a90. Mass 1.0, linearDamping 1e-5, angularDamping (0,0,0);
    // SystemId comes from CreateParms rather than a cube (unlike CAsteroid).
    // Retail never applies Velocity/AngularVelocity here either.
    // Retail: ?init_physics@CDynamicAsteroid@@MAEXABVVector@@0I@Z (M = protected virtual).
protected:
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity, unsigned systemID);

public:
    // Vtable slot 0639dc8c is COMDAT-folded with CAsteroid::update (a CObject::update
    // passthrough).
    virtual int Update(float dt, unsigned flags);  // retail: update
};

static_assert(sizeof(CDynamicAsteroid) == 0x9c, "CDynamicAsteroid sizeof 0x9c (== sizeof(CObject), no added fields)");

#include "common_deadreckonedvector.h"

#include "common_carchgroup.h"

// Return type of CEqObj::activate (?activate@CEqObj@@UAE?AW4...).
// Retail never names these values; the names are ours. The numbers come from the success path
// of CEqObj::activate (.text:062ab16e..062ab17d) and CSolar::activate (.text:062b7d0c..
// 062b7d1f): `CMP new,old; SETNZ; TEST; SETZ AL; INC EAX`, i.e. 1 when the stored byte changed
// and 2 when it already held the requested value. Every failure path returns 0; CSolar's
// lane-ring branch (.text:062b7d2a) returns 1.
enum ObjActivateResult
{
    OBJ_ACTIVATE_FAILED = 0,
    OBJ_ACTIVATE_CHANGED = 1,
    OBJ_ACTIVATE_NO_CHANGE = 2,
};

struct COMMON_API CEqObj : public CSimple
{
public:
    // CEqObj::CreateParms extends CSimple::CreateParms (init 0x492e0).
    struct CreateParms : CSimple::CreateParms
    {
        unsigned dockingBaseID;   // +0x5c → CEqObj::DockingBaseId (+0x160); a solar's "base"
        unsigned vibeID;          // +0x60 → this+0x104 (stored as int)
        Costume spaceCostume;     // +0x64 → this+0x108 (13 dwords)
        unsigned voiceID;         // +0x98 → this+0x13c
        EquipDescVector equipment; // +0x9c load_equip_and_cargo
        // Retail +0xac: a std::list<CollisionGroupDesc> (VC6: allocator, head, size). The
        // export ?load_arch_groups@CEqObj@@QAEXABV?$list@UCollisionGroupDesc@@...@std@@@Z takes
        // it, CEqObj::init passes Parms+0xac, and CSolar::ReadObj hands the same address to
        // Archetype::EqObj::get_undamaged_collision_group_list (.text:062b808e-062b8097).
        // A modern std::list is smaller than VC6's, so every offset from here on is retail's,
        // given in the comments only; the fields are reached by name.
        std::list<CollisionGroupDesc> archGroupDescs; // retail +0xac load_arch_groups
        // Retail +0xb8, an ID_String. Read by CSolar::init (0x57560) to seed CSolar+0x1a4 and to name the object in its "dockable but no destination"
        // warning. CEqObj/CShip themselves never read it -- only CSolar does.
        IDString nicknameSrc;
        // Retail +0xbc..+0xe7: written by CSolar::ReadObj (0x57ff0) and read back by
        // CSolar::init (0x57560). Named after the CSolar fields they seed.
        unsigned char visitValue;        // retail +0xbc  "visit" -> CSolar::VisitValue
                                         // retail +0xbd..+0xbf: alignment
        unsigned parentNicknameID;       // retail +0xc0  "parent" -> CSolar::m_ParentNickname
        unsigned char destructible;     // retail +0xc4  "destructible" -> CSolar::bDestructible
        unsigned char dynamic;          // retail +0xc5  -> CSolar::bDynamic
                                         // retail +0xc6/+0xc7: alignment
        unsigned destSystem;             // retail +0xc8  "goto" system -> CSolar::DestSystem
        unsigned destGateID;             // retail +0xcc  "goto" gate -> CSolar::m_DestGate
        unsigned prevRing;               // retail +0xd0  "prev_ring"
        unsigned nextRing;               // retail +0xd4  "next_ring"
        unsigned tradelaneSpaceNameID;   // retail +0xd8  "tradelane_space_name" (an int in the ini)
        float atmosphereRange;           // retail +0xdc  "atmosphere_range"
        unsigned dockWithBaseID;         // retail +0xe0  "dock_with" -> CSolar::init_docking_points
        // Retail's CEqObj::CreateParms ends here, at +0xe4. Both extensions start at that
        // boundary with unrelated content: CSolar::CreateParms puts its anim-name std::list
        // there (+0xe4..+0xef), CShip::CreateParms its own fields (+0xe8..+0xf4). Server's
        // ~CSolar::CreateParms FUN_06d0a120 destroys the list at +0xe4 and only then the
        // base's +0xac list and +0x9c vector (FUN_06d0a080 is the base part alone).

        // freelancer.exe FUN_004f4930 (thiscall, returns this) -- freelancer.exe's own compiled
        // default constructor of this record (0xb8 bytes in retail): the CSimple part
        // (+0x0..+0x8 = 0, +0xc = -1.0f, +0x10..+0x18 = 0, identity at +0x1c, +0x40..+0x54 =
        // 0), +0x58 / +0x5c = 0, +0x60 = -1, +0x64..+0x70 = 0, +0x94 / +0x98 = 0, the
        // equipment vector and collision-group list empty. +0x74..+0x90 are not written. A
        // named member run on a freshly constructed record, whose std containers start empty
        // as retail's inline construction does. Callers: SetWaypoint and the multiplayer
        // CREATESOLAR build FUN_0053ac10 (freelancer's hud_waypoint.cpp).
        void SetDefaults();
    };

    static_assert(offsetof(CreateParms, dockingBaseID) == 0x5c, "CEqObj::CreateParms+0x5c");
    static_assert(offsetof(CreateParms, vibeID) == 0x60, "CEqObj::CreateParms+0x60");
    static_assert(offsetof(CreateParms, spaceCostume) == 0x64, "CEqObj::CreateParms+0x64 costume");
    static_assert(offsetof(CreateParms, voiceID) == 0x98, "CEqObj::CreateParms+0x98 voice");
    static_assert(offsetof(CreateParms, equipment) == 0x9c, "CEqObj::CreateParms+0x9c EquipDescVector");
    static_assert(offsetof(CreateParms, archGroupDescs) == 0xac, "CEqObj::CreateParms+0xac CollisionGroupDesc");

protected:
    // Retail: ??0CEqObj@@IAE@W4Class@CObject@@@Z (I = protected).
    // Default argument: CEqObj::`default constructor closure' (.text:06287600) pushes 0x103.
    explicit CEqObj(Class objectClass = CLASS_EQ_OBJ);

public:
    // 0x062872c0. Exported (dllexport class) but has no caller in any module. Retail's body is
    // the memberwise copy with the CSimple, CEquipManager and CArchGroupManager copies inlined.
    CEqObj(CEqObj const& other);

protected:
    // Retail: ??1CEqObj@@MAE@XZ and ?init@CEqObj@@MAEXABUCreateParms@1@@Z (M = protected
    // virtual). CShip::init and CSolar::init reach init through the qualified base call.
    virtual ~CEqObj();

    CEqObj& operator=(CEqObj const&) = delete;

    virtual void Init(CreateParms const& parms);  // retail: init

public:
    // retail: load_equip_and_cargo
    virtual void LoadEquipAndCargo(EquipDescVector const& items, bool clear);
    virtual void ClearEquipAndCargo();  // retail: clear_equip_and_cargo
    virtual bool AddItem(EquipDesc const& desc);  // retail: add_item
    // 0x062a9f00 (?get_equip_desc_list@CEqObj@@UBEXAAUEquipDescVector@@@Z).
    // Reserves OutList for (m_ExternalCount + m_InternalCount) more elements, then appends one
    // EquipDesc per equip whose GetEquipDesc (vtable+0x28) returns true -- the inlined VC6
    // reserve and insert(end(), 1, x) with their own growth.
    virtual void GetEquipDescList(EquipDescVector& outList) const;  // retail: get_equip_desc_list

protected:
    // Retail: ?alloc_equip@CEqObj@@MAEPAVCEquip@@GPAUEquipment@Archetype@@_N@Z (protected).
    // retail: alloc_equip
    virtual CEquip* AllocEquip(unsigned short equipID, Archetype::CEquipmentArchetype* arch,
                                bool missionFlag);

public:
    // Listing 0x4a420. Returns archetype nickname ID (overrides CSimple).
    virtual unsigned GetName() const;  // retail: get_name
    // .text:06287240: `(m_SimpleFlags & 1) && !(m_CloakPercent >= 1.0f)` (FCOMP vs DAT_0639a1d0 = 1.0f,
    // TEST AH,1 -> true when m_CloakPercent is below it or NaN).
    virtual bool IsTargetable() const override;  // retail: is_targetable
    // Overrides of CObject's +0x5c / +0x60 (CEqObj vftable 0x0639beb8 / 0x0639bebc).
    virtual void DisableControllers() override;  // retail: disable_controllers
    virtual void EnableControllers() override;  // retail: enable_controllers
    virtual void FlushAnimations();  // retail: flush_animations
    // Overrides CSimple::connect/disconnect(IObjDB*) -- a separate overload from the
    // INotify* connect/disconnect pair below (different retail addresses/vtable slots).
    virtual void Connect(IObjDB* objDB);  // retail: connect
    virtual void Disconnect(IObjDB* objDB);  // retail: disconnect
    virtual void Connect(INotify* notifyParam);  // retail: connect
    virtual void Disconnect(INotify* notifyParam);  // retail: disconnect
    virtual void Notify(INotify::Event eventParam, void* context);  // retail: notify
    // 0x062aa3d0. A third disconnect overload, with its own vtable slot. When the object
    // m_BehaviorMgr's +0xF0 watcher holds is Watcher, the manager is destroyed (FUN_062d2530,
    // ~IBehaviorManager) and freed, and m_BehaviorMgr is cleared.
    virtual void Disconnect(IObjRW* watcher);  // retail: disconnect
    // .text:062aa2f0: CEShield::DestroyIntruderChecker on every shield equip, then
    // CSimple::unmake_physical.
    virtual void UnmakePhysical() override;  // retail: unmake_physical
    // .text:062aa360: CObject::remake_physical, then CEShield::AttachIntruderChecker on every
    // shield equip.
    // retail: remake_physical
    virtual void RemakePhysical(PhySys::CreateParms const& parms, float radius) override;
    // .text:062aa520: base update, per-equip Update, the behavior manager's tick
    // (IBehaviorManager::UpdateBehaviorTick, FUN_062d2b10) when allowed, docking animations.
    virtual int Update(float dt, unsigned flags) override;  // retail: update
    // 0x062ab130. Toggles m_DockingPoints[DockIndex]'s activation flag. m_DockingPoints mirrors
    // Archetype::EqObj::m_DockingSpheres 1:1, so its size() stands in for retail's archetype
    // begin/end count.
    virtual ObjActivateResult Activate(bool on, unsigned dockIndex);  // retail: activate
    // 0x062ab190. Appends one bool per m_DockingPoints entry (bActive) and returns true if
    // any docking point is active.
    // ?get_activate_state@CEqObj@@UAE_NAAV?$vector@_N...@std@@@Z -- not const in retail.
    virtual bool GetActivateState(std::vector<bool>& outStates);  // retail: get_activate_state
    // .text:062ab330: Out = get_velocity() first; then CExternalEquip::GetVelocity (+0x6c) or
    // CArchGroup::GetVelocity into a temporary that overwrites Out on success.
    // retail: get_sub_obj_velocity
    virtual bool GetSubObjVelocity(unsigned short subObjID, Vector& out) const;
    // 0x062ab3f0. Equip branch: CExternalEquip::GetCenterOfMass (+0x70); arch-group branch:
    // CArchGroup::GetCenterOfMass. Retail leaves Out untouched on failure.
    // retail: get_sub_obj_center_of_mass
    virtual bool GetSubObjCenterOfMass(unsigned short subObjID, Vector& out) const;
    // 0x062ab820: CEquip::GetMaxHitPoints or CArchGroup::GetMaxHitPoints.
    // retail: get_sub_obj_max_hit_pts
    virtual bool GetSubObjMaxHitPts(unsigned short subObjID, float& out) const;
    // 0x062ab8a0: CEquip::GetRelativeHealth, CArchGroup::GetRelativeHealth, or for
    // SubObjId 1 CSimple::get_relative_health.
    // retail: get_sub_obj_relative_health
    virtual bool GetSubObjRelativeHealth(unsigned short subObjID, float& out) const;
    // 0x062ab990. Equip branch: CAttachedEquip::cast then GetRootIndex (vtable+0x84);
    // arch-group and SubObjId 1 (EngineInstanceId) branches are direct.
    virtual long SubObjIDToInst(unsigned short subObjID) const;  // retail: sub_obj_id_to_inst
    // 0x062ac240. Retail allocates a 0x1cc-byte IBehaviorManager via
    // FUN_062d2220(Owner), which binds Owner into the manager's +0xf0 watcher (the same
    // sub-object disconnect(IObjRW*) above refers to) and builds its PathfindManager; the
    // port's IBehaviorManager(IObjRW*) does both. Then, whether the manager was just built or
    // already existed, IBehaviorManager::ConnectObjectDB(m_ObjectDB) (FUN_062d2830, .text:062ac2ab)
    // and set_state_graph(GraphId, false).
    // retail: create_behavior_interface
    IBehaviorManager* CreateBehaviorInterface(IObjRW* owner, int graphID);
    // 0x062a9920 (?sync_cargo@CEqObj@@QAE_NABVEquipDescList@@@Z).
    // First pass: walk existing CECargo equips (CEquipTraverser filtered to EQUIP_TYPE_CARGO),
    // zeroing Count for anything missing from List, else syncing Count/HitPoints from it.
    // Second pass: for every non-equipped List entry with no existing equip of that Id, spawn
    // a new CECargo (mirrors add_cargo_item).
    bool SyncCargo(EquipDescList const& list);  // retail: sync_cargo

    // 0x06262d50 (ICF fold, `MOV EAX,[this+0x88]; RET`): ?eqobjarch@CEqObj@@QBEPAUEqObj@Archetype@@XZ
    // -- a const method returning a non-const pointer.
    Archetype::CEqObjArchetype* Eqobjarch() const;  // retail: eqobjarch
    // .text:062a9590: m_AttachedDamageObjs.find(Name) != end().
    bool IsDamagedObjAttached(CacheString const& name) const;  // retail: is_damaged_obj_attached
    // .text:062a95f0: m_AttachedDamageObjs.insert(Name).
    void AttachingDamagedObj(CacheString const& name);  // retail: attaching_damaged_obj

protected:
    // Retail: ?add_equipped_item@CEqObj@@IAE_NABUEquipDesc@@@Z / ?add_cargo_item@... (I =
    // protected). link_shields is declared with the protected virtuals at the end of the class.
    bool AddEquippedItem(EquipDesc const& desc);  // retail: add_equipped_item
    bool AddCargoItem(EquipDesc const& desc);  // retail: add_cargo_item

public:
    void LoadArchGroups(std::list<CollisionGroupDesc> const& descs);  // retail: load_arch_groups
    // 0x062a94f0. Thin wrapper: m_ArchGroups.Clear().
    void ClearArchGroups();  // retail: clear_arch_groups
    // 0x062a9500 (?get_collision_group_description@CEqObj@@QBEXAAV?$list@...).
    // Appends one CollisionGroupDesc per live arch group (via m_ArchGroups.Traverse +
    // CArchGroup::GetCollisionGroupDesc) to the caller-supplied list.
    // retail: get_collision_group_description
    void GetCollisionGroupDescription(std::list<CollisionGroupDesc>& outDescs) const;
    // Listing 0x4a640. Reputation-based attitude towards another CEqObj.
    float AttitudeTowards(CEqObj const* other) const;  // retail: attitude_towards
    // Listing 0x4a600. Bidirectional reputation-based attitude.
    // retail: attitude_towards_symmetrical
    void AttitudeTowardsSymmetrical(float& outAtt, CEqObj const* other,
                                      float& outReverse) const;
    // Listing 0x4a980. Resolves a docking/launch hardpoint by index to a world position and
    // orientation (spread-adjusted); false + this object's own transform when HardpointIndex
    // is out of range. See common_ceqobj.cpp for the retail asm trace.
    // retail: launch_pos
    bool LaunchPos(Vector& outPos, Matrix& outOrient, int hardpointIndex) const;
    // Listing 0x4bd50. Lazily-cached bounding sphere used by the explosion-damage-impulse
    // system; see compute_explosion_dmg_bounding_sphere for the one-time computation.
    // retail: get_explosion_dmg_bounding_sphere
    bool GetExplosionDmgBoundingSphere(float& outRadius, Vector& outCenter) const;
    // ?get_behavior_interface@CEqObj@@QAEPAVIBehaviorManager@@XZ -- not const in retail.
    IBehaviorManager* GetBehaviorInterface();  // retail: get_behavior_interface

    void SetControlExclusion(unsigned int flags);  // retail: set_control_exclusion
    bool IsControlExcluded(unsigned int flags) const;  // retail: is_control_excluded
    float GetCloakPercentage() const;  // retail: get_cloak_percentage
    // 0x06287210. m_CloakPercent >= 1.0f (fully cloaked). Retail returns int 1/0
    // (?is_cloaked@CEqObj@@QBEHXZ; .text:06287223 MOV EAX,1 / .text:06287229 XOR EAX,EAX).
    int IsCloaked() const;  // retail: is_cloaked
    unsigned GetBase() const;  // retail: get_base
    bool IsBase() const;  // retail: is_base
    unsigned int const& GetDockTarget() const;  // retail: get_dock_target
    bool IsDock() const;  // retail: is_dock
    float GetPower() const;  // retail: get_power
    void SetPower(float newPower);  // 0x062876c0; retail: set_power
    float GetMaxPower() const;  // retail: get_max_power
    // 0x062876e0. Power / m_MaxPower, or 0 if m_MaxPower <= 0.
    float GetPowerRatio() const;  // retail: get_power_ratio
    int GetVibe() const;  // retail: get_vibe
    // 0x062aba50 (?destroy_sub_objs@CEqObj@@UAEXABUDamageList@@_N@Z). Forwards to the private
    // destroy_equipment() helper below, then CArchGroupManager::DestroyGroups(List, Param2).
    virtual void DestroySubObjs(DamageList const& list, bool param2);  // retail: destroy_sub_objs
    // 0x062aba80 (?enumerate_sub_objs@CEqObj@@UBEHXZ). Sum of external+internal
    // attached-equipment counts plus the live arch-group count -- the total number of
    // destructible sub-objects this CEqObj currently exposes.
    virtual int EnumerateSubObjs() const;  // retail: enumerate_sub_objs
    // 0x062ab100 (?get_base_name@CEqObj@@QBEIXZ). DockingBaseId's nickname ID
    // via Universe::get_base(), or 0 when not docked/DockingBaseId's low 30 bits are unset.
    unsigned GetBaseName() const;  // retail: get_base_name
    // 0x062ab4c0/0x062ab570/0x062ab620. Sum this object's own hit points/max hit points
    // (or ratio) with every attached CAttachedEquip-mask (0x1ee0) equip's own
    // GetHitPoints()/GetMaxHitPoints(), plus every non-Killed/Destroyed arch group's
    // GetHitPoints()/GetMaxHitPoints().
    virtual float GetTotalHitPts() const;  // retail: get_total_hit_pts
    virtual float GetTotalMaxHitPts() const;  // retail: get_total_max_hit_pts
    virtual float GetTotalRelativeHealth() const;  // retail: get_total_relative_health
    // 0x062ab720/0x062ab7a0. SubObjId routes to either an equip (CEquipManager::
    // FindByID + GetHitPoints/SetHitPoints) or an arch group (CArchGroupManager::FindByID +
    // CArchGroup::GetHitPoints/SetHitPoints); false if SubObjId matches neither category or
    // isn't found.
    // retail: get_sub_obj_hit_pts
    virtual bool GetSubObjHitPts(unsigned short subObjID, float& outHitPts) const;
    // retail: set_sub_obj_hit_pts
    virtual bool SetSubObjHitPts(unsigned short subObjID, float hitPts);
    // 0x062ab940 (?inst_to_subobj_id@CEqObj@@UBEGJ@Z). Engine instance handle ->
    // SubObjId: the root instance (EngineInstanceId) always yields 1; otherwise tries
    // m_EquipManager.InstToSubObjID() then m_ArchGroups.InstToSubObjID(), falling back to 1.
    virtual unsigned short InstToSubobjID(long instance) const;  // retail: inst_to_subobj_id

protected:
    // 0x062abbe0, ?link_shields@CEqObj@@MAEXXZ: protected VIRTUAL in retail, the
    // last slot of ??_7CEqObj@@6B@ (.rdata:0639bf64, right after alloc_equip). CShip's and
    // CSolar's vtables keep CEqObj's entry (.rdata:0639c134 / 0639d4cc) -- no override.
    virtual void LinkShields();  // retail: link_shields

    void InitDockingPoints(unsigned int baseID);  // retail: init_docking_points
    // Listing 0x4bda0. One-time computation behind get_explosion_dmg_bounding_sphere's cache.
    // retail: compute_explosion_dmg_bounding_sphere
    void ComputeExplosionDmgBoundingSphere(float& outRadius, Vector& outCenter) const;

private:
    // 0x062aab50, private in retail. Called from update() every tick; see common_ceqobj.cpp.
    void UpdateDockingAnimations(float dt);  // retail: update_docking_animations
    // 0x062abaa0, private in retail. Called by destroy_sub_objs(); see common_ceqobj.cpp.
    void DestroyEquipment(DamageList const& damage, bool param2);  // retail: destroy_equipment

public:

    EquipManager m_EquipManager;     // +0xe4
    int m_VibeID;                   // +0x104  Reputation group id (get_vibe returns int; -1 = none)
    // +0x108..+0x13b: the object's space costume (13 dwords: four part ids, eight accessory
    // ids, the accessory count). pub::SpaceObj::SendComm (Server.dll 06cf931a) takes
    // `LEA ESI,[EqObj+0x108]` as the default Costume const* and copies 0xd dwords; CEqObj::init
    // stores the count unclamped.
    Costume m_SpaceCostume;
    unsigned m_VoiceID;             // +0x13c  SendComm's default voice (06cf930c)
    // +0x140: the cloak fraction 0..1 (get_cloak_percentage 06287230 returns it; CECloakingDevice
    // update 06294738 stores cloak_percent() here; >= 1.0 = fully cloaked).
    float m_CloakPercent;
    ArchGroupManager m_ArchGroups; // +0x144
    unsigned char m_WeaponsOffline; // +0x15c  CELauncher::IsDisabled gate (+0x15d..: padding)
    unsigned m_DockingBaseID;       // +0x160
    // Retail name CEqObj::DockAnimInfo: ctor .text:06287270 (byte +0 = 0, +4 = -1, +8 = 0,
    // +0xc = 0), operator= .text:06287290 (four-dword copy, ICF-folded with
    // CEquipTraverser::operator=). CEqObj::activate (.text:062ab130) reads and writes +0 as a
    // byte (`MOV DL,[EAX+ESI]` / `MOV [EAX],CL`), so it is a bool, not a dword of flags.
    struct COMMON_API DockAnimInfo
    {
        DockAnimInfo();
        DockAnimInfo& operator=(DockAnimInfo const&) = default;

        bool active;                                      // +0x00 (+0x01..+0x03: alignment, the ctor leaves them)
        int animChannel;                                   // +0x04 (-1 if none/failed)
        // +0x08: update_docking_animations caches the previous frame's Anim
        // GetStoredDuration() (vtable slot 16) here for its threshold comparisons.
        float lastDuration;                                // +0x08
        Archetype::CEqObjArchetype::DockingSphere const* archPoint;  // +0x0C (pointer into Archetype)
    };

    unsigned m_DockingPointBaseID;  // +0x164
    struct INotify* m_Notify;       // +0x168
    // get_explosion_dmg_bounding_sphere's lazy cache (0x062abd50/0x062abda0). Both
    // accessors are const in retail (QBE/IBE...const), so the cache fields are mutable.
    // +0x16c is a byte: ctor 062a90fa `MOV byte [ESI+0x16c],BL`, getter 062abd56 `MOV AL,byte`
    // / 062abd70 `MOV byte ..,1`, copy ctor 0628750f byte copy. The 3 bytes after it are
    // never written by any of them.
    mutable bool m_ExplosionDmgCached;        // +0x16c  false = not yet computed (+0x16d..: padding)
    mutable float m_ExplosionDmgRadius;        // +0x170  local-space (instance-relative) radius
    mutable Vector m_ExplosionDmgCenter;       // +0x174  local-space (instance-relative) center
    std::vector<DockAnimInfo> m_DockingPoints; // +0x180
    unsigned int m_ControlExclusion; // +0x190
    IBehaviorManager* m_BehaviorMgr; // +0x194
    float m_Power;                  // +0x198  set to m_MaxPower at init
    float m_MaxPower;               // +0x19c  CEPower arch+0x70 sum
    int m_BehaviorIndex;            // +0x1a0  -1; the behaviour index set by the behaviour manager (062d35a9), read when no manager is attached
};

static_assert(sizeof(CEqObj) == 0x1a4, "CEqObj sizeof 0x1a4: CShip's Controller starts there");
static_assert(offsetof(CEqObj, m_EquipManager) == 0xe4, "CEqObj+0xe4 CEquipManager");
static_assert(offsetof(CEqObj, m_VibeID) == 0x104, "CEqObj+0x104 vibe");
static_assert(offsetof(CEqObj, m_SpaceCostume) == 0x108, "CEqObj+0x108 space costume");
static_assert(offsetof(CEqObj, m_VoiceID) == 0x13c, "CEqObj+0x13c voice id");
static_assert(offsetof(CEqObj, m_CloakPercent) == 0x140, "CEqObj+0x140 cloak percent");
static_assert(offsetof(CEqObj, m_ArchGroups) == 0x144, "CEqObj+0x144 CArchGroupManager");
static_assert(offsetof(CEqObj, m_WeaponsOffline) == 0x15c, "CEqObj+0x15c IsDisabled gate");
static_assert(offsetof(CEqObj, m_DockingBaseID) == 0x160, "CEqObj+0x160");
static_assert(offsetof(CEqObj, m_ExplosionDmgCached) == 0x16c, "CEqObj+0x16c explosion dmg cache flag");
static_assert(offsetof(CEqObj, m_ExplosionDmgRadius) == 0x170, "CEqObj+0x170 explosion dmg radius");
static_assert(offsetof(CEqObj, m_ExplosionDmgCenter) == 0x174, "CEqObj+0x174 explosion dmg center");
static_assert(offsetof(CEqObj, m_ControlExclusion) == 0x190, "CEqObj+0x190 control exclusion flags");
static_assert(offsetof(CEqObj, m_BehaviorMgr) == 0x194, "CEqObj+0x194 BehaviorMgr");
static_assert(offsetof(CEqObj, m_Power) == 0x198, "CEqObj+0x198 power");
static_assert(offsetof(CEqObj, m_MaxPower) == 0x19c, "CEqObj+0x19c max power");
static_assert(offsetof(CEqObj, m_BehaviorIndex) == 0x1a0, "CEqObj+0x1a0 behaviour index");

// CShip::get_gun_stats return structure. From disasm at 0x514f0/0x514b0/0x51290.
// Retail traverses EQUIP_TYPE_GUN equips and reads each Archetype::Gun through an ICF-folded
// "return this->Arch" accessor (Ghidra names CEArmor::ArmorArch or
// CECounterMeasureDropper::CounterMeasureArch). Guns whose munition Seeker == 0 accumulate into m_ActiveGunCount / m_AvgMuzzleVelocity /
// m_MaxMunitionRange below; seeker guns (missiles/torpedoes, Munition::Seeker != 0) accumulate
// into m_ActiveMissileCount / m_MaxActiveMissileRange instead.
struct COMMON_API ShipGunStats
{
    // .text:06287ae0 (ordinal 439): stores 0 into all five dwords +0x00..+0x10. Retail
    // inlines it into CShip's ctor as the m_GunStats member construction (.text:062b07c9-062b07d8,
    // EH state 0xf).
    ShipGunStats()
        : m_ActiveGunCount(0)
        , m_AvgMuzzleVelocity(0.0f)
        , m_MaxMunitionRange(0.0f)
        , m_ActiveMissileCount(0)
        , m_MaxActiveMissileRange(0.0f)
    {
    }

    // User-declared so that no implicit move members are generated and exported:
    // VC6 had none, and retail exports exactly the copy assignment.
    ShipGunStats& operator=(ShipGunStats const&) = default;

    int m_ActiveGunCount;           // +0x00
    float m_AvgMuzzleVelocity;      // +0x04  sum of Launcher::m_MuzzleVelocity over active guns, averaged
    float m_MaxMunitionRange;       // +0x08  farthest active non-seeker gun's CEGun::GetMunitionRange()
    int m_ActiveMissileCount;       // +0x0c  active seeker (missile/torpedo) guns
    float m_MaxActiveMissileRange;  // +0x10  farthest active seeker gun's CEGun::GetMunitionRange()

    // Listing 0x27b00: zeroes all five fields (same body as the default ctor at 0x27ae0).
    void Clear()  // retail: clear
    {
        m_ActiveGunCount = 0;
        m_AvgMuzzleVelocity = 0.0f;
        m_MaxMunitionRange = 0.0f;
        m_ActiveMissileCount = 0;
        m_MaxActiveMissileRange = 0.0f;
    }
};

static_assert(sizeof(ShipGunStats) == 0x14, "ShipGunStats sizeof 0x14");

// Retail's typed watcher: a BaseWatcher with no data and no vtable of its own whose Watched
// points at the Watchable that sits WatchableOffset bytes into a T. Its copy constructor
// re-derives the owner from the source and watches it again, which keeps the intrusive chain
// right when a std::vector of them reallocates (copy the element, destroy the old one):
//   FUN_062904d0 (T = IObjRW, Watchable at +8):     zero both words; W = Src.Watched;
//       W != 0 -> Owner = W - 8; Owner != 0 -> set_pointer(Owner + 8)        (.text:062904ee..0629051b)
//   FUN_06290530 (T = CSimple, Watchable at +0x9c): the same with 0x9c          (.text:0629054e..0629057f)
// Its destructor is BaseWatcher's (FUN_062b57e0 = ~BaseWatcher, then an optional free).
// Retail only ever appends to the vectors of these (FUN_062b5200 / FUN_062b54f0 insert at
// _Last) and never erases or assigns an element, so assignment is deleted rather than
// inherited from BaseWatcher's raw two-dword operator=.
template <class T, unsigned watchableOffset>
struct Watcher : public BaseWatcher
{
    Watcher()
    {
    }

    // `Object != 0 -> set_pointer(Object + WatchableOffset)`: the temporary retail builds
    // before an append (.text:062b48b4..062b48d2, 062b2541..062b2568).
    explicit Watcher(T* object)
    {
        if (object != nullptr)
            SetPointer(WatchableOf(object));
    }

    Watcher(Watcher const& other)
        : Watcher(other.Get())
    {
    }

    Watcher& operator=(Watcher const&) = delete;

    // `W = Watched; W != 0 -> W - WatchableOffset`, the owner every reader tests for null.
    T* Get() const
    {
        CWatchable const* const watched = Target();
        if (watched == nullptr)
            return nullptr;
        return reinterpret_cast<T*>(
            reinterpret_cast<char*>(const_cast<CWatchable*>(watched)) - watchableOffset);
    }

    // `EAX = Object ? Object + WatchableOffset : 0; CMP EAX,[this]; JZ; set_pointer(EAX)`.
    void Watch(T* object)
    {
        Set(object != nullptr ? WatchableOf(object) : nullptr);
    }

    static CWatchable const* WatchableOf(T* object)
    {
        return reinterpret_cast<CWatchable const*>(reinterpret_cast<char*>(object) + watchableOffset);
    }
};

using ObjRWWatcher = Watcher<IObjRW, 0x08>;
using SimpleWatcher = Watcher<CSimple, 0x9c>;

static_assert(sizeof(ObjRWWatcher) == 0x08, "TWatcher adds no data to BaseWatcher");

// AnimScriptRef (CShip::m_BayAnim, CSolar +0x1c0 / +0x1cc) is declared in common_cequip.h,
// next to its third owner CEInternalFX.

struct COMMON_API CShip : public CEqObj, public PhySys::CController
{
public:
    // CShip::CreateParms extends CEqObj (init 0x52690).
    struct CreateParms : CEqObj::CreateParms
    {
        // Retail offsets; the base's std::list makes the port's own offsets differ.
        // Retail +0xe4 is neither written by Server's CreateShip nor read by CShip::init.
        unsigned fieldE8;        // retail +0xe8  zeroed by CreateShip (.text:06d0aa50), read by nothing known
        unsigned groupNameID;    // retail +0xec → m_GroupNameID
        unsigned rank;           // retail +0xf0  Vibe::SetRank
        unsigned char usingTradelane; // retail +0xf4 → m_UsingTradelane
    };

    CShip();
    // 0x06287bb0. Exported (dllexport class) but has no caller in any module; delegates to
    // the CEqObj/PhySys::Controller copy ctors (see common_cship.cpp).
    CShip(CShip const& other);
    virtual ~CShip();

    CShip& operator=(CShip const&) = delete;

    virtual void Init(CreateParms const& parms);  // retail: init

protected:
    // Retail: ?init_physics@CShip@@MAE... and ?alloc_equip@CShip@@MAE... (protected virtual).
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity);
    // retail: alloc_equip
    virtual CEquip* AllocEquip(unsigned short equipID, Archetype::CEquipmentArchetype* arch,
                                bool missionFlag);

public:
    // Listing 0x55f70 (shared with CSimple). Returns archetype nickname ID.
    virtual unsigned GetName() const;  // retail: get_name
    // Listing 0x50e30. Main game loop update for ships.
    virtual int Update(float dt, unsigned flags) override;  // retail: update
    // .text:062b2aa0. Opens ship bay doors. Retail ?open_bay@CShip@@QAEMXZ returns float, but
    // its counter path leaves Script - Stored unrounded in ST0 and freelancer.exe 005468b4
    // adds it on the FPU, so the port returns double (Server drops the result).
    double OpenBay();  // retail: open_bay
    // Listing 0x524d0. Notifies ship about target change.
    void NotifySetTarget(CShip* targetShip, bool isTarget);  // retail: notify_set_target
    // Listing 0x52a20. Launches ship from dock/base.
    void Launch(IObjRW* dockObj, CEqObj* baseObj, int dockPortIndex);  // retail: launch
    int GetStatus(char* p1, int p2) const;  // retail: get_status

    // Physics setters
    void SetThrottle(float throttleValue);  // retail: set_throttle
    void SetNudgeVec(Vector const& nudgeValue);  // retail: set_nudge_vec
    void SetStrafeDir(StrafeDir dir);  // retail: set_strafe_dir
    void SetSubTarget(unsigned short subTargetID);  // retail: set_sub_target

    // Tradelane methods
    void UseTradelane(bool useTradelane);  // retail: use_tradelane
    void StopTradelane();  // retail: stop_tradelane
    void RequestExitTradelane();  // retail: request_exit_tradelane
    void SetTradelaneSpeed(float speed);  // retail: set_tradelane_speed
    // .text:062b4f00: `LEA EAX,[this+0x1e8]; RET` (retail offset) -- a reference to
    // m_FollowOffset, and not const (?get_follow_offset@CShip@@QAEABVVector@@XZ).
    Vector const& GetFollowOffset();  // retail: get_follow_offset
    void SetFollowOffset(Vector const& offset);  // retail: set_follow_offset

    // Formation methods
    void SetFollowLeader(IObjRW* leader);  // retail: set_follow_leader
    FormationRtype RemoveFollowFollower(IObjRW* follower);  // retail: remove_follow_follower
    FormationRtype RemoveFormationFollower(IObjRW* follower);  // retail: remove_formation_follower

private:
    // Retail: ?recalculate_formation_speed@CShip@@AAEXXZ (A = private).
    void RecalculateFormationSpeed();  // retail: recalculate_formation_speed

public:
    IObjRW* NextEnemy();  // retail: next_enemy
    IObjRW* PreviousEnemy();  // retail: previous_enemy
    IObjRW* NextTarget(bool reverse);  // retail: next_target
    bool LeavingSystemUpdate(unsigned& leavingObjID);  // retail: leaving_system_update
    Archetype::CShipArchetype const* Shiparch() const;  // retail: shiparch

    static float const JETTISON_CLEARANCE_TIME;
    // Listing 0x52310. Returns renderable subtarget index.
    long GetRenderableSubtarget() const;  // retail: get_renderable_subtarget

    bool IsCruiseActive() const;  // retail: is_cruise_active
    bool IsUsingTradelane() const;  // retail: is_using_tradelane
    // Listing 0x51660. Checks if any thrusters are active.
    bool AnyThrustersOn() const;  // retail: any_thrusters_on
    // Listing 0x51480. Computes lead fire position for current target.
    bool GetTgtLeadFirePos(Vector& outPos) const;  // retail: get_tgt_lead_fire_pos
    // Listing 0x52300. Returns sub-target index.
    unsigned short GetSubTarget() const;  // retail: get_sub_target
    // Listing 0x523c0. Returns current target IObjRW pointer.
    IObjRW* GetTarget() const;  // retail: get_target
    // Listing 0x523e0. Sets current target.
    void SetTarget(IObjRW* newTarget);  // retail: set_target
    // Listing 0x54a90. Returns formation follower count.
    int GetFormationFollowerCount();  // retail: get_formation_follower_count
    // Listing 0x54ac0. Fills array with formation followers.
    // retail: get_formation_followers
    int GetFormationFollowers(IObjRW** const outFollowers, unsigned int maxCount);
    // Listing 0x54ee0. Returns follow leader IObjRW pointer.
    IObjRW* GetFollowLeader();  // retail: get_follow_leader
    // Listing 0x51700. Returns nudge direction vector.
    Vector GetNudgeVec() const;  // retail: get_nudge_vec
    // Listing 0x51740. Returns strafe direction enum.
    StrafeDir GetStrafeDir() const;  // retail: get_strafe_dir
    // Listing 0x514b0. Returns farthest active gun range.
    bool GetFarthestActiveGunRange(float& outRange) const;  // retail: get_farthest_active_gun_range
    // Listing 0x514f0. Returns the cached gun statistics by reference
    // (?get_gun_stats@CShip@@QBEABUShipGunStats@@XZ).
    ShipGunStats const& GetGunStats() const;  // retail: get_gun_stats
    // Listing 0x53040. Returns remaining cargo hold capacity.
    // .text:062b3040. Retail ?get_cargo_hold_remaining@CShip@@QBEMXZ returns float, but leaves
    // Hold - Used unrounded in ST0 and its consumers (Common 0629e59d / 062ce8e8 / 062cebe2,
    // freelancer.exe 004c230d.., Server 06cf9728) keep it on the FPU, so the port returns double.
    double GetCargoHoldRemaining() const;  // retail: get_cargo_hold_remaining
    // Listing 0x530f0. Returns remaining repair kit capacity.
    int GetRepairKitCapacityRemaining() const;  // retail: get_repair_kit_capacity_remaining
    // Listing 0x53180. Returns remaining shield battery capacity.
    int GetShieldBatteryCapacityRemaining() const;  // retail: get_shield_battery_capacity_remaining
    // Listing 0x53220. Returns ammo capacity for given equipment type.
    // retail: get_ammo_capacity_remaining
    int GetAmmoCapacityRemaining(unsigned equipClassType) const;
    // 0x062b3210: thin overload forwarding Arch->get_id() to the unsigned overload.
    // retail: get_ammo_capacity_remaining
    int GetAmmoCapacityRemaining(Archetype::CEquipmentArchetype const* arch) const;
    // Listing 0x532e0. Returns space available for cargo type.
    // retail: get_space_for_cargo_type
    int GetSpaceForCargoType(Archetype::CEquipmentArchetype const* cargoArch) const;
    // Listing 0x53630. Returns pilot name string (retail ?get_pilot_name@CShip@@QBEPBGXZ,
    // G = VC6 wchar_t).
    wchar_t const* GetPilotName() const;  // retail: get_pilot_name
    // Listing 0x51a00. Returns true if ship is launching.
    bool IsLaunching() const;  // retail: is_launching
    // Listing 0x51a20. Returns true if ship is jumping.
    bool IsJumping() const;  // retail: is_jumping
    // Listing 0x51b70. Checks if other object is enemy based on reputation. Retail's is NOT
    // const (?is_enemy@CShip@@QAE_NPAUIObjInspect@@@Z).
    bool IsEnemy(IObjInspect* otherInspect);  // retail: is_enemy
    // Listing 0x52640. Returns group name hash.
    unsigned GetGroupName() const;  // retail: get_group_name
    // Listing 0x524a0. Returns count of enemies targeting this ship.
    int GetTargetedEnemyCount();  // retail: get_targeted_enemy_count
    // Listing 0x54810. Adds object to formation.
    FormationRtype AddFormationFollower(IObjRW* follower);  // retail: add_formation_follower
    // Listing 0x54d10. Adds object as follow follower.
    FormationRtype AddFollowFollower(IObjRW* follower);  // retail: add_follow_follower
    // Listing 0x54f10. Generates offset for follow formation.
    // retail: generate_follow_offset
    bool GenerateFollowOffset(IObjInspect const* inspect, Transform& outOffset) const;
    // Listing 0x51810. Returns tradelane entrance ring.
    unsigned GetTradelaneEntranceRing();  // retail: get_tradelane_entrance_ring
    // Listing 0x51840. Returns tradelane exit ring.
    unsigned GetTradelaneExitRing();  // retail: get_tradelane_exit_ring
    // Listing 0x517c0. Returns tradelane speed.
    float GetTradelaneSpeed();  // retail: get_tradelane_speed
    // Listing 0x51960. Initiates tradelane jump.
    // retail: go_tradelane
    int GoTradelane(IObjInspect const* entranceRing, IObjInspect const* exitRing,
                     IObjRW* tradelaneObj, bool fastExit, float speed);
    // Listing 0x52ff0. Airlocks ship into base at position/orientation.
    void AirlockIn(Vector const& pos, Matrix const& orient);  // retail: airlock_in
    // Listing 0x52c10. Closes bay doors.
    float CloseBay();  // retail: close_bay
    // Listing 0x52d40. Jumps ship in from hyperspace.
    // retail: jump_in
    void JumpIn(IObjRW* jumpObj, Vector const& pos, Matrix const& orient, float duration);

private:
    // Listing 0x54540. Collects force components for thrust calculation. Retail:
    // ?collect_force_components@CShip@@ABEXMW4ThrustEquipType@IObject@@AAM1@Z (private).
    // retail: collect_force_components
    void CollectForceComponents(float throttle, ThrustEquipType thrustType,
                                  float& outForceX, float& outForceY) const;
    // Listing 0x54700. Collects angular force components for rotation (private in retail).
    // retail: collect_angular_force_components
    void CollectAngularForceComponents(unsigned axis, float throttle,
                                          float& outTorqueX, float& outTorqueY) const;

public:
    // Listing 0x53730. Returns linear drag coefficient. Retail ?get_linear_drag@CShip@@QBEMXZ
    // returns float, but the zone branch leaves the product unrounded in ST0 and every caller
    // (CEEngine 062962fd / 0629640c / 06296505, all in Common) keeps it on the FPU, so the
    // port returns double. No caller outside Common imports it.
    double GetLinearDrag() const;  // retail: get_linear_drag
    // Listing 0x537b0. Returns angular drag vector.
    Vector GetAngularDrag() const;  // retail: get_angular_drag
    // .text:062b37f0. Time to accelerate from FromSpeed to ToSpeed at the given throttle.
    // retail: get_time_to_accelerate
    float GetTimeToAccelerate(float throttle, float fromSpeed, float toSpeed,
                                 ThrustEquipType thrustType) const;
    // .text:062b3db0. Roll-axis acceleration time (3 params).
    // retail: get_time_to_accelerate_angularly
    float GetTimeToAccelerateAngularly(float throttle, float fromAngVel,
                                           float toAngVel) const;
    // .text:062b3ce0. Pitch/yaw acceleration time (4 params).
    // retail: get_time_to_accelerate_angularly
    float GetTimeToAccelerateAngularly(float pitchThrottle, float yawThrottle,
                                           float fromAngVel, float toAngVel) const;
    // .text:062b3900. Distance travelled in Time starting at FromSpeed.
    // retail: get_distance_travelled
    float GetDistanceTravelled(float throttle, float fromSpeed, float time,
                                 ThrustEquipType thrustType) const;
    // Listing 0x53aa0. Coasting distance from initial speed.
    // retail: get_initial_speed_to_coast_distance
    float GetInitialSpeedToCoastDistance(float speed, bool stop) const;
    // Listing 0x53c30. Speed at given throttle for thrust type.
    float GetSpeed(float throttle, ThrustEquipType thrustType) const;  // retail: get_speed
    // Listing 0x53b70. Throttle needed for desired speed.
    // retail: get_projected_throttle
    float GetProjectedThrottle(float speed, ThrustEquipType thrustType) const;
    // Listing 0x540e0. Projected throttle in XY plane.
    float GetProjectedAxisThrottleXY(float speed) const;  // retail: get_projected_axis_throttle_XY
    // Listing 0x541b0. Projected throttle in Z axis.
    float GetProjectedAxisThrottleZ(float speed) const;  // retail: get_projected_axis_throttle_Z
    // Listing 0x54250. Angular speed in XY plane.
    // retail: get_angular_speed_XY
    float GetAngularSpeedXY(float maxRollRate, float maxPitchRate) const;
    // Listing 0x542c0. Angular speed around Z axis.
    float GetAngularSpeedZ(float maxYawRate) const;  // retail: get_angular_speed_Z
    // .text:062b3fb0. Roll-axis angular distance travelled (3 params).
    // retail: get_angular_distance_travelled
    float GetAngularDistanceTravelled(float throttle, float fromAngVel,
                                         float time) const;
    // .text:062b3e40. Pitch/yaw angular distance travelled (4 params).
    // retail: get_angular_distance_travelled
    float GetAngularDistanceTravelled(float pitchThrottle, float yawThrottle,
                                         float fromAngVel, float time) const;
    // Listing 0x27ba0. Returns maximum bank angle.
    float GetMaxBankAngle() const;  // retail: get_max_bank_angle
    // Listing 0x28270. Returns thrust power ratio.
    float GetThrustPowerRatio() const;  // retail: get_thrust_power_ratio
    // Listing 0x51190. Verifies current target is valid.
    void VerifyTarget();
    // Listing 0x51290. Lead fire position for specific target.
    // retail: get_tgt_lead_fire_pos
    bool GetTgtLeadFirePos(IObjInspect const* targetInspect, Vector& outPos) const;
    // Listing 0x54bf0. Checks formation follower status over time.
    bool CheckFormationFollowerStatus(float dt);  // retail: check_formation_follower_status
    // Listing 0x50dd0. Flushes all animations.
    virtual void FlushAnimations();  // retail: flush_animations
    // Listing 0x50d30. Disables steering controllers.
    virtual void DisableControllers();  // retail: disable_controllers
    // Listing 0x50d80. Enables steering controllers.
    virtual void EnableControllers();  // retail: enable_controllers

private:
    // .text:062b42f0. Internal acceleration time helper.
    // retail: get_time_to_accelerate
    float GetTimeToAccelerate(float forceOverMass, float mass, float drag,
                                 float fromSpeed, float toSpeed) const;
    // .text:062b4440. Internal distance travelled helper.
    // retail: get_distance_travelled
    float GetDistanceTravelled(float forceOverMass, float mass, float drag,
                                 float fromSpeed, float time) const;
    // .text:062b44f0. Internal coast distance helper: (A / B) * C with A > 0, B >= 0,
    // C >= 0.01f (meaning of B/C not established -- no retail caller besides the export).
    // retail: get_initial_speed_to_coast_distance
    float GetInitialSpeedToCoastDistance(float a, float b, float c) const;
    // .text:0628f050 (ordinal 2445, ?do_simulation_controller@CShip@@EAEXPAVIVP_Event_Sim@@
    // PAV?$IVP_U_Vector@VIVP_Core@@@@@Z -- E = private virtual): slot 4 of CShip's
    // PhySys::Controller table (.rdata:0639c01c). The body is a bare `RET 0x8` (ICF-folded
    // with JustifyNode::Execute and many other two-argument no-ops): CShip's own controller
    // exerts nothing; its equipment controllers (CEEngine, CEThruster, CSteering, ...) do.
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

public:
    // Field access. The retail-named ones are inline in the original too (their exported
    // copies sit among the emitted inline members, .text:06287b40..062882a0).
    bool IsPlayer() const { return m_IsPlayer != 0; }  // retail: is_player
    // The member m_BayState hides the enum inside CShip, hence the elaborated type specifier.
    enum BayState GetBayState() const { return (enum BayState)m_BayState; }  // retail: get_bay_state
    float GetThrottle() const { return m_Throttle; }  // retail: get_throttle
    Vector const& GetAxisThrottle() const { return m_Steering.GetAxisThrottle(); }  // retail: get_axis_throttle
    void SetAxisThrottle(Vector const& axisThrottleValue) { m_Steering.SetAxisThrottle(axisThrottleValue); }  // retail: set_axis_throttle
    float GetThrustPower() const { return m_ThrustPower; }  // retail: get_thrust_power
    void SetThrustPower(float power) { m_ThrustPower = power; }  // retail: set_thrust_power
    float GetMaxThrustPower() const { return m_MaxThrustPower; }  // retail: get_max_thrust_power
    void SetAngularDragFactor(float factor) { m_AngularDragFactor = factor; }  // retail: set_angular_drag_factor
    void SetGunStatsDirty() { m_GunStatsDirty = 1; }  // retail: set_gun_stats_dirty

    unsigned GetGroupID() const { return m_GroupID; }
    void SetGroupID(unsigned groupID) { m_GroupID = groupID; }
    // The stored id; GetGroupName falls back to the vibe's affiliation when it is 0.
    unsigned GetGroupNameID() const { return m_GroupNameID; }

    ObjRWWatcher const& GetFormationLeader() const { return m_FormationLeader; }
    // Inline, defined in common_iface.h after IObjRW (the conversion needs the complete type).
    void SetFormationLeader(IObjRW* leader);
    Vector const& GetFormationOffset() const { return m_FormationOffset; }
    void SetFormationOffset(Vector const& offset) { m_FormationOffset = offset; }
    // Slot lists: a removed follower leaves a cleared watcher behind; readers skip null owners.
    std::vector<ObjRWWatcher> const& GetFormationFollowerSlots() const { return m_FormationFollowers; }
    std::vector<ObjRWWatcher> const& GetFollowFollowerSlots() const { return m_FollowFollowers; }

    bool HasJumpedOut() const { return m_JumpedOut != 0; }
    void SetJumpedOut(bool jumpedOut) { m_JumpedOut = jumpedOut; }
    CSolar* GetAtmosphereSolar() const { return m_AtmosphereSolar; }

private:
    struct LayoutCheck;  // the offset static_asserts after the class

    // The offsets below are the port's. Its PhySys::CController base (+0x1a4) and the three
    // controllers embedded below are each 4 bytes smaller than retail's (CController leaves out
    // retail's unused +0x0c), so the members sit 4 lower than retail's up to m_Steering, 8 lower
    // for m_NudgeEngine, 12 for m_StrafeEngine and 16 from m_Throttle on (retail sizeof 0x2dc).
    //
    // +0x1b0: the multiplayer group id. Not part of PhySys::Controller (that ctor runs on +0x1a4
    // at 0x062b06a8; +0x1b0 is zeroed separately at 0x062b06ad, copied by the copy ctor at
    // 0x06287d4b). Writers: Server CPlayerGroup::AddMember / DelMember (0x06d5b8a5 /
    // 0x06d5bb1b), the server's ship creation (0x06d0acc3), the client's IClient slot 113
    // (MISCOBJUPDATE 0x0009, 0x0053e2b0). Readers compare two player ships' values: Common
    // 0x062cb7a2, freelancer.exe 0x0045a4e0 / 0x004d0250 / 0x004d0470 / 0x004d3fd0 (equal and
    // non-zero -> same group).
    unsigned m_GroupID;
    // +0x1b4 .. +0x1bb: a BaseWatcher on the leader's Watchable (IObjRW+8) -- Watched at +0x1b4,
    // Next at +0x1b8. ctor 0x062b06b3/b9 zeroes both, the copy ctor builds it from the other
    // ship's leader (0x06287d57..86 set_pointer), the dtor releases it (0x062b0be0..fe),
    // get_formation_leader returns Watched - 8 (0x062c030d). Writers outside Common go through
    // BaseWatcher::set (Server 0x06d029e5, freelancer.exe 0x00547182 -- the inline compare +
    // set_pointer).
    ObjRWWatcher m_FormationLeader;    // +0x1b4
    Vector m_FormationOffset;          // +0x1bc  get_formation_offset (IObjInspectImpl @ 0x602B0)
    // +0x1c8: the slowest formation follower's speed at throttle 1 (1.0e8f, 0x4cbebc20, when
    // there is none), written only by recalculate_formation_speed and the add / remove follower paths.
    // The ctor stores 0 (.text:062b06c9).
    float m_FormationSpeed;
    // +0x1cc / +0x1f0: VC6 std::vector<ObjRWWatcher> (allocator byte, _First, _Last, _End), the
    // ctor reserves 16 in each (.text:062b0839..062b0906, 062b0909..062b0989). Formation
    // followers come and go through add_ / remove_formation_follower, follow followers through
    // add_ / remove_follow_follower. Removing never erases: the slot's watcher is cleared, and
    // the next add reuses the first cleared slot. Readers skip slots whose owner is null.
    std::vector<ObjRWWatcher> m_FormationFollowers;   // +0x1cc .. +0x1db
    ObjRWWatcher m_FollowLeader;                       // +0x1dc  set_ / get_follow_leader
    Vector m_FollowOffset;              // +0x1e4  set_follow_offset / get_follow_offset (3 floats)
    std::vector<ObjRWWatcher> m_FollowFollowers;      // +0x1f0 .. +0x1ff
    // +0x200: VC6 std::vector<SimpleWatcher> of the ships that currently target this one,
    // maintained by notify_set_target from the targeting ship's set_target / update; reserved
    // to 16 by the ctor (FUN_062b5100, .text:062b0994).
    std::vector<SimpleWatcher> m_Targeters;            // +0x200 .. +0x20f
    // +0x210: set when a non-player ship has finished jumping out in single player.
    // Common only zeroes (.text:062b0718) and copies it. freelancer.exe sets it to 1 when the
    // ship's "JumpOut" action completes (.text:00543978); Server.dll clears it on the single-
    // player jump path (.text:06d0cb27), and its death arm (.text:06d014d8) removes a ship with
    // the flag set at once instead of running the death timer.
    unsigned char m_JumpedOut;         // (+0x211 .. +0x213: padding)
    // +0x214: the CSolar whose atmosphere this ship is inside, or null; CShip::update rewrites
    // it every frame (.text:062b1005 / 062b10d1).
    CSolar* m_AtmosphereSolar;
    // +0x218: the name id get_group_name returns when non-zero (else the vibe's affiliation
    // name); set from CreateParms retail +0xec by init (.text:062b26a3).
    unsigned m_GroupNameID;
    ObjRWWatcher m_Target;             // +0x21c  get_target / set_target
    unsigned short m_SubTargetIndex;    // +0x224  set_sub_target/get_renderable_subtarget (+0x226: padding)
    AnimScriptRef m_BayAnim;           // +0x228  bay door animation script, -1 = none
    CSteering m_Steering;               // +0x22c (0x24 bytes, 0x22c..0x24f)
    CNudgeEngine m_NudgeEngine;         // +0x250 (0x24 bytes, 0x250..0x273)
    CStrafeEngine m_StrafeEngine;       // +0x274 (0x18 bytes, 0x274..0x28b)
    float m_Throttle;                   // +0x28c  get_throttle / airlock_in (=1.0f)
    float m_ThrustPower;                // +0x290  get/set_thrust_power; drained by thrusters and strafe
    float m_MaxThrustPower;             // +0x294  get_max_thrust_power: sum of power plants' m_ThrustCapacity
    int m_BayDoorCounter;               // +0x298  close_bay (DEC)
    int m_BayState;                     // +0x29c  close_bay (CMP 2,3)
    ActionDB m_Actions;                 // +0x2a0  (0x08 bytes, 0x2a0..0x2a7)
    float m_TradelaneSpeed;             // +0x2a8  get_tradelane_speed (when is_using_tradelane)
    unsigned char m_UsingTradelane;    // +0x2ac  is_using_tradelane flag
    unsigned char m_IsPlayer;          // +0x2ad  (OwnerPlayer != 0) (+0x2ae: padding)
    float m_AngularDragFactor;          // +0x2b0  1.0f (angular drag factor)
    mutable unsigned char m_GunStatsDirty; // +0x2b4  get_gun_stats flag (mutable for const method) (+0x2b5: padding)
    // ShipGunStats cached at +0x2b8..+0x2cb; get_gun_stats returns a reference to it
    // (?get_gun_stats@CShip@@QBEABUShipGunStats@@XZ).
    mutable ShipGunStats m_GunStats;    // +0x2b8
};

struct CShip::LayoutCheck
{
    static_assert(offsetof(CShip, m_GroupID) == 0x1b0, "CShip GroupId +0x1b0");
    static_assert(offsetof(CShip, m_FormationLeader) == 0x1b4, "CShip+0x1b4 formation leader");
    static_assert(offsetof(CShip, m_FormationOffset) == 0x1bc, "CShip+0x1bc formation offset");
    static_assert(offsetof(CShip, m_FormationSpeed) == 0x1c8, "CShip+0x1c8 formation speed");
    static_assert(offsetof(CShip, m_FormationFollowers) == 0x1cc, "CShip+0x1cc formation followers");
    static_assert(offsetof(CShip, m_FollowLeader) == 0x1dc, "CShip+0x1dc follow leader");
    static_assert(offsetof(CShip, m_FollowFollowers) == 0x1f0, "CShip+0x1f0 follow followers");
    static_assert(offsetof(CShip, m_Targeters) == 0x200, "CShip+0x200 targeters");
    static_assert(offsetof(CShip, m_JumpedOut) == 0x210, "CShip+0x210 jumped-out flag");
    static_assert(offsetof(CShip, m_AtmosphereSolar) == 0x214, "CShip+0x214 atmosphere solar");
    static_assert(offsetof(CShip, m_GroupNameID) == 0x218, "CShip+0x218");
    static_assert(offsetof(CShip, m_Target) == 0x21c, "CShip+0x21c target");
    static_assert(offsetof(CShip, m_SubTargetIndex) == 0x224, "CShip+0x224 sub target");
    static_assert(offsetof(CShip, m_BayAnim) == 0x228, "CShip+0x228 anim");
    static_assert(offsetof(CShip, m_Steering) == 0x22c, "CShip+0x22c Steering");
    static_assert(offsetof(CShip, m_NudgeEngine) == 0x250, "CShip+0x250 NudgeEngine");
    static_assert(offsetof(CShip, m_StrafeEngine) == 0x274, "CShip+0x274 StrafeEngine");
    static_assert(offsetof(CShip, m_Throttle) == 0x28c, "CShip+0x28c Throttle");
    static_assert(offsetof(CShip, m_ThrustPower) == 0x290, "CShip+0x290");
    static_assert(offsetof(CShip, m_MaxThrustPower) == 0x294, "CShip+0x294");
    static_assert(offsetof(CShip, m_Actions) == 0x2a0, "CShip+0x2a0 Actions");
    static_assert(offsetof(CShip, m_TradelaneSpeed) == 0x2a8, "CShip+0x2a8 TradelaneSpeed");
    static_assert(offsetof(CShip, m_UsingTradelane) == 0x2ac, "CShip+0x2ac");
    static_assert(offsetof(CShip, m_IsPlayer) == 0x2ad, "CShip+0x2ad player flag");
    static_assert(offsetof(CShip, m_AngularDragFactor) == 0x2b0, "CShip+0x2b0 angular drag factor");
    static_assert(offsetof(CShip, m_GunStatsDirty) == 0x2b4, "CShip+0x2b4 GunStatsDirty");
    static_assert(offsetof(CShip, m_GunStats) == 0x2b8, "CShip+0x2b8 GunStats");
};
static_assert(sizeof(CShip) == 0x2cc, "CShip sizeof 0x2cc (retail 0x2dc)");

struct COMMON_API CSolar : public CEqObj
{
public:
    explicit CSolar(Class objectClass = CLASS_SOLAR);
    // 0x0629a860. Exported (dllexport class) but has no caller in any module. CEqObj(Other),
    // then every CSolar field in declaration order.
    CSolar(CSolar const& other);
    virtual ~CSolar();

    CSolar& operator=(CSolar const&) = delete;

    // 0x06262d50 (ICF fold, `MOV EAX,[this+0x88]; RET`).
    Archetype::CSolarArchetype const* Solararch() const;  // retail: solararch

    // Retail's parameter type for CSolar::ReadObj and CSolar::init
    // (?init@CSolar@@QAEXABUCreateParms@1@@Z). Its one member past the CEqObj base is a
    // std::list<char const*> of continual-animation names at +0xe4 (VC6: allocator +0xe4,
    // head +0xe8, size +0xec). ReadObj appends one StringAlloc'd name per "anim" key
    // (.text:062b83a7 StringAlloc, 062b83ac..062b83e8 push_back through the head at +0xe8,
    // ++size at +0xec); CSolar::init walks it (.text:062b771a..062b7739). Server builds it
    // with the parms (FUN_06d1ad30 / FUN_06cfc340: a self-linked head) and destroys it in
    // ~CreateParms FUN_06d0a120 -- the destructor both LoadObject and CreateSolar run,
    // and the one their unwind funclets (Unwind@06d613f4, Unwind@06d614a9) jump to.
    struct CreateParms : public CEqObj::CreateParms
    {
        std::list<char const*> continualAnims; // retail +0xe4 anim-name list
    };

    // 0x062b7560, ?init@CSolar@@QAEXABUCreateParms@1@@Z: public and not virtual, on CSolar's
    // own CreateParms. It hides CEqObj::init rather than overriding
    // it -- CSolar's vtable keeps CEqObj::init in that slot (.rdata:0639d464) -- and calls it
    // directly (.text:062b756b `CALL CEqObj::init`).
    void Init(CreateParms const& parms);  // retail: init

    virtual void CachePhysicalProps() override;  // retail: cache_physical_props
    virtual float GetMass() const override;  // 0x0629ad00; retail: get_mass
    // 0x0629ac70 (Ghidra's decompile is corrupt; ported from the listing). Same
    // object-space-to-world rotation as CObject::get_angular_velocity, gated on m_TypeBits & 7.
    virtual Vector GetAngularVelocity() const override;  // retail: get_angular_velocity
    // .text:063623d0 (ICF-folded with CAsteroid::get_velocity): always the zero vector.
    virtual Vector GetVelocity() const override;  // retail: get_velocity
    virtual void FlushAnimations() override;  // 0x062b7fa0; retail: flush_animations

    // 0x062b7a70. Delegates to CEqObj::update, then drives the
    // system-gate open/close state machine when this solar is a gate (is_system_gate()).
    virtual int Update(float dt, unsigned flags) override;  // retail: update
    // 0x062b7cc0. System gates repurpose activate() as the
    // open/close command (bOn selects m_GateAnimDirection, DockIndex must be 0); lane rings
    // (is_lane_ring()) reject it outright; everything else falls back to CEqObj::activate.
    virtual ObjActivateResult Activate(bool on, unsigned dockIndex) override;  // retail: activate
    // 0x062b7d50. System-gate counterpart of activate() above:
    // reports m_GateAnimDirection as the single activation bit; lane rings report false;
    // everything else falls back to CEqObj::get_activate_state.
    // retail: get_activate_state
    virtual bool GetActivateState(std::vector<bool>& outStates) override;

    // 0x062b7ff0. Static per-object-class INI loader: parses one
    // Solar-section's worth of keys (archetype/nickname/pos/rotate/spin/visit/parent/goto/
    // base/dock_with/loadout/atmosphere_range/anim/prev_ring/next_ring/
    // tradelane_space_name/destructible/space_costume/voice/comm_appr) into OutParms and
    // resolves OutArch from the "archetype" key, then validates+finalizes (nickname
    // required, reputation verified, loadout equipment copied in, destructible defaulted
    // from the archetype when not explicitly overridden).
    static bool __cdecl ReadObj(INIReader& reader, Archetype::CSolarArchetype*& outArch, CreateParms& outParms);

    float GetAtmosphereImmersion(Vector const& pos) const;  // retail: get_atmosphere_immersion

    bool IsPlanetary() const;  // retail: is_planetary
    bool IsSystemGate() const;  // retail: is_system_gate
    bool IsWaypoint() const;  // retail: is_waypoint
    bool IsLaneRing() const;  // retail: is_lane_ring
    bool IsDestructible() const;  // retail: is_destructible
    bool IsDynamic() const;  // retail: is_dynamic

    float GetAtmosphereRange() const;  // retail: get_atmosphere_range
    IDString const& GetLoadout() const;  // retail: get_loadout
    unsigned GetPrevTradeRing() const;  // retail: get_prev_trade_ring
    unsigned GetNextTradeRing() const;  // retail: get_next_trade_ring
    IDString const& GetParentNickname() const;
    unsigned GetDestSystem() const;  // retail: get_dest_system
    IDString const& GetDestGate() const;  // retail: get_dest_gate
    unsigned char GetVisitValue() const;
    void SetVisitValue(unsigned char newValue);
    unsigned int GetTradelaneSpaceName() const;  // retail: get_tradelane_space_name

    // The object-instance nickname: CSolar::init copies CreateParms::NicknameSrc (+0xb8) here
    // after CEqObj::init, and uses it to name the object in its "dockable but no destination"
    // warning. The ctor clears it.
    IDString m_Nickname;             // +0x1a4
    bool m_Destructible;             // +0x1a8  is_destructible() (0x0629a840)
    bool m_Dynamic;                  // +0x1a9
                                    // +0x1aa .. +0x1ab: alignment
    float m_AtmosphereRange;          // +0x1ac
    // is_planetary/is_system_gate/is_waypoint/is_lane_ring (0x0629a7f0-0x0629a830) read
    // CSimple::m_TypeBits (+0xe0), not a CSolar field.
    IDString m_Loadout;              // +0x1b0  (retail get_loadout() returns this+0x1b0 directly)
    unsigned m_DestSystem;            // +0x1b4
    IDString m_DestGate;             // +0x1b8

    // System-gate open/close animation state machine (configure_system_gate/update_system_gate,
    // 0x062b7a00/0x062b7ab0). m_GateAnimState cycles 0->2->3->4 as the gate opens then
    // closes again; the constructor defaults it to 4 ("closed").
    unsigned char m_GateAnimDirection; // +0x1bc  update_system_gate's this[0x1bc]==0 branch selector
                                     // +0x1bd .. +0x1bf: alignment
    // +0x1c0: the gate open/close animation script (-1 = none), a member with a destructor --
    // Unwind@063947d8 of the ctor frames jumps to FUN_0629abd0 with this+0x1c0.
    AnimScriptRef m_GateAnim;         // +0x1c0
    int m_GateAnimState;                // +0x1c4  0/1/2/3 mid-cycle, 4 = closed (ctor default)
    float m_GateAnimTimer;             // +0x1c8  seconds accumulator for the current m_GateAnimState
    // +0x1cc: std::list<AnimScriptRef> of continual animations (VC6: allocator byte +0x1cc,
    // head +0x1d0, size +0x1d4). The ctor's byte store at +0x1cc is that allocator copy, not a
    // class id; Unwind@063947e6 destroys the list (FUN_062b8e30), ~CSolar erases node by node
    // (FUN_062b94c0), init_continual_anim inserts at begin() (FUN_0627f280).
    std::list<AnimScriptRef> m_ContinualAnims; // +0x1cc .. +0x1d7

    unsigned m_PrevRing;              // +0x1d8
    unsigned m_NextRing;              // +0x1dc
    // get_tradelane_space_name() (0x062b8a70) returns this field; it is not m_ParentNickname.Id
    // (CSolar::init loads them from CreateParms +0xd8 and +0xc0).
    unsigned m_TradelaneSpaceNameID;  // +0x1e0
    unsigned char m_VisitValue;       // +0x1e4
                                    // +0x1e5 .. +0x1e7: alignment
    IDString m_ParentNickname;       // +0x1e8  GetParentNickname() (0x062b4f00)

protected:
    // 0x062b7780. Builds a PhySys::CreateParms (mass from the
    // archetype, damping mode selected by whether AngularVelocity is ~zero) and calls
    // BuildIVP_Sphere for a ".sph" mesh or BuildIVP_Real otherwise, then adds
    // AngularVelocity via PhySys::AddToAngularVelocityOS when it's non-zero. Retail never
    // uses Velocity.
    // retail: init_physics
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity) override;
    // Listing 0x57a00. Starts AnimName as the gate animation (PlayScript into m_GateAnim, the
    // same sequence CSolar::init inlines for the archetype's open_anim); a no-op when
    // AnimName is empty.
    void ConfigureSystemGate(char const* animName);  // retail: configure_system_gate
    // 0x062b7ab0. System-gate open/close animation state machine,
    // driven each update() tick while is_system_gate() is true. See the .cpp for the full
    // m_GateAnimState/m_GateAnimDirection transition table.
    void UpdateSystemGate(float dt);  // retail: update_system_gate
    // 0x062b7f00. Special-cases A_CLASS_TRADE_LANE archetypes (jump
    // gates/holes) into a CETradeLaneEquip; everything else falls back to CEqObj::alloc_equip.
    // retail: alloc_equip
    virtual CEquip* AllocEquip(unsigned short equipID, Archetype::CEquipmentArchetype* arch,
                                bool missionFlag) override;

    // Listing 0x57d90. Inserts a fresh AnimScriptRef at the front of ContinualAnims, starts
    // AnimName into it (EvalPlayback + AnimDB::Add on success) or pops it again and logs the
    // miss. Called once per CreateParms anim name from CSolar::init.
    void InitContinualAnim(char const* animName);  // retail: init_continual_anim
};

static_assert(offsetof(CSolar, m_Nickname) == 0x1a4, "CSolar+0x1a4 Nickname");
static_assert(offsetof(CSolar, m_Destructible) == 0x1a8, "CSolar+0x1a8 bDestructible");
static_assert(offsetof(CSolar, m_Dynamic) == 0x1a9, "CSolar+0x1a9 bDynamic");
static_assert(offsetof(CSolar, m_AtmosphereRange) == 0x1ac, "CSolar+0x1ac AtmosphereRange");
static_assert(offsetof(CSolar, m_Loadout) == 0x1b0, "CSolar+0x1b0 Loadout");
static_assert(offsetof(CSolar, m_DestSystem) == 0x1b4, "CSolar+0x1b4 DestSystem");
static_assert(offsetof(CSolar, m_DestGate) == 0x1b8, "CSolar+0x1b8 DestGate");
static_assert(offsetof(CSolar, m_GateAnim) == 0x1c0, "CSolar+0x1c0 GateAnim");
static_assert(offsetof(CSolar, m_GateAnimState) == 0x1c4, "CSolar+0x1c4 GateAnimState");
static_assert(offsetof(CSolar, m_GateAnimTimer) == 0x1c8, "CSolar+0x1c8 GateAnimTimer");
static_assert(offsetof(CSolar, m_ContinualAnims) == 0x1cc, "CSolar+0x1cc ContinualAnims list");
static_assert(offsetof(CSolar, m_PrevRing) == 0x1d8, "CSolar+0x1d8 PrevRing");
static_assert(offsetof(CSolar, m_NextRing) == 0x1dc, "CSolar+0x1dc NextRing");
static_assert(offsetof(CSolar, m_TradelaneSpaceNameID) == 0x1e0, "CSolar+0x1e0 TradelaneSpaceNameId");
static_assert(offsetof(CSolar, m_VisitValue) == 0x1e4, "CSolar+0x1e4 VisitValue");
static_assert(offsetof(CSolar, m_ParentNickname) == 0x1e8, "CSolar+0x1e8 ParentNickname");
static_assert(sizeof(CSolar) == 0x1ec, "CSolar sizeof 0x1ec (CObject::Alloc takes it from Heap 063fc3c0)");

#include "common_hierarchy.h"
