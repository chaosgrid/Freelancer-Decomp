// Declarations of CObject, the base of the object classes of Common.dll, with EngineObject and
// the archetype groups. The subclasses (CSimple, the projectile, loot and asteroid classes,
// CEqObj, CShip, CSolar) have their own headers.
//
// Layouts are taken from the retail constructors. EngineObject is the IEngineInstance
// implementation under every object. See docs/re/common_physys.md.
//
// Retail: Common.dll, class CObject and its subclasses.

#pragma once

#include "Exports.h"

// Common.dll CObject / CSimple / CEqObj / CShip — layouts from the retail ctors.
// See docs/re/common_physys.md.

#include "Archetype.h"
// Object.h itself needs CBase, the object archetypes and IObjDB only by pointer; the next three
// lines serve the files that include it (the object subclass headers and most Common TUs use
// the definitions through it).
#include "BaseProperties.h"
#include "EqObjArchetype.h"
#include "IObjDB.h"
#include "PhySys.h"
#include "CheapSet.h" // CheapSet<CObject*> (CObject::get_intruder_set_r)
#include "DACOM/DACOM.h"
#include "EngBase/IEngineInstance.h" // IEngineInstance (EngineObject's base)

// Forward declarations for CShip's watcher members and its atmosphere pointer
struct IObjRW;
struct CSolar;
class IBehaviorManager;
class IVP_SurfaceManager;           // CObject::m_SurfaceManager (+0x5c)
class IVP_Real_Object;              // CObject::m_BodyPtr (+0x54)
class IVP_Controller;               // CObject::m_GolemController (+0x60)
namespace PhySys
{
    class CPhyCollisionStateManager;  // CObject::m_CollisionStateMgr (+0x84)
}

#include <cmath>
#include <cstddef>
#include <list>
#include <map>
#include <set>
#include <vector>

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

protected:
    int m_EngineInstanceID; // +0x04  FEngineInstance* from initialize_instance
    Matrix m_Orientation;   // +0x08  identity — IEngine+0xa0 / +0x98
    Vector m_WorldPosition; // +0x2c

private:
    float m_Radius;         // +0x38
    Vector m_RadiusCenter;  // +0x3c  get/set_centered_radius
    unsigned long m_InstanceFlags; // +0x48  get/set_instance_flags 06309a90/06309aa0

private:
    // Listing 0x1cb80. Dispatches through vtable slot +0x28
    // (set_centered_radius(EngineInstanceId, NewRadius, Center)), not a direct store.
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

    Class GetObjectClass() const { return m_ObjectClass; }
    unsigned GetPhysicsSystemID() const { return m_PhysicsSystemID; }
    IVP_Real_Object* GetBodyPtr() const { return m_BodyPtr; }
    // Stores the physics body and the PhySys system it lives in.
    void SetBody(IVP_Real_Object* body, unsigned physicsSystemID)
    {
        m_BodyPtr = body;
        m_PhysicsSystemID = physicsSystemID;
    }
    // Forgets the physics body: body pointer null, system id 0.
    void ClearBody()
    {
        m_BodyPtr = nullptr;
        m_PhysicsSystemID = 0;
    }
    PhyArch::Part const* GetPhyPart() const { return m_PhyPart; }
    void SetPhyPart(PhyArch::Part const* part) { m_PhyPart = part; }
    IVP_SurfaceManager* GetSurfaceManager() const { return m_SurfaceManager; }
    void SetSurfaceManager(IVP_SurfaceManager* manager) { m_SurfaceManager = manager; }
    IVP_Controller* GetGolemController() const { return m_GolemController; }
    void SetGolemController(IVP_Controller* controller) { m_GolemController = controller; }
    std::vector<PartMapEntry> const& GetPartMap() const { return m_PartMap; }
    std::vector<PartMapEntry>& GetMutablePartMap() { return m_PartMap; }
    void AddPartMapEntry(PartMapEntry const& entry) { m_PartMap.push_back(entry); }
    int GetPhysicsControlMode() const { return m_PhysicsControlMode; }
    void SetPhysicsControlMode(int mode) { m_PhysicsControlMode = mode; }
    std::list<void*> const& GetPhantoms() const { return m_Phantoms; }
    std::list<void*>& GetMutablePhantoms() { return m_Phantoms; }
    void AddPhantom(void* phantom) { m_Phantoms.push_back(phantom); }
    PhySys::CPhyCollisionStateManager* GetCollisionStateMgr() const { return m_CollisionStateMgr; }
    void SetCollisionStateMgr(PhySys::CPhyCollisionStateManager* manager)
    {
        m_CollisionStateMgr = manager;
    }

private:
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

    struct LayoutCheck;
};

static_assert(sizeof(CObject) == 0x9c, "CObject sizeof 0x9c");

struct CObject::LayoutCheck
{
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
};

// The class test the original writes out wherever it narrows a CObject: true when the object's
// ObjectClass has every bit of objectClass (CLASS_EQ_OBJ 0x103 matches ships and solars too).
// Reads ObjectClass once per call; object must not be null.
inline bool IsObjectClass(CObject const* object, CObject::Class objectClass)
{
    return ((unsigned)object->GetObjectClass() & (unsigned)objectClass)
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
