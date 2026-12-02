// Declarations of the equipment classes of Common.dll: CEquip, CEquipManager and the internal and
// external equipment (cargo, power, engine, launcher, gun, shield, thruster, tractor, ...).
//
// The slice that CEqObj::init and CShip::init build. Layouts: CEquip 0x20, CExternalEquip 0x28,
// CEquipManager 0x20 at CEqObj+0xe4, CECargo 0x2c, CEPower 0x20, CEEngine 0x58, CELauncher 0x1F4,
// CEGun 0x270, CEShieldGenerator 0x60, CEShield 0x88. Lists are heap std::list, not VC6 dummy
// nodes. See docs/re/common_physys.md.
//
// Retail: Common.dll, class CEquip and its subclasses.

#pragma once

#include "common_exports.h"

// CEquip / CEquipManager — CEqObj::init / CShip::init slice.
// Layout: CEquip 0x20, CExternalEquip 0x28, CEquipManager 0x20 at CEqObj+0xe4,
// CECargo 0x2c, CEPower 0x20, CEEngine 0x58, CELauncher 0x1F4, CEGun 0x270,
// CEShieldGenerator 0x60, CEShield 0x88. Lists are heap std::list, not VC6 dummy nodes.
// See docs/re/common_physys.md.

#include "common_animdb.h"   // AnimDB::VChannel (CEGun::JointChannel's base)
#include "common_archetype.h"
#include "common_goods.h"
#include "common_misc.h"     // DamageEntry::SubObjFate (CAttachedEquip::SetFate)
#include "common_physys.h"
#include "common_pubai.h"      // pub::AI::DirectiveCallback (CLaunchAction base)
#include "common_strafedir.h"  // StrafeDir

#include <cstddef>
#include <list>
#include <vector>

struct CEqObj;
class CEquip;
class CECargo;
class CECargoPod;
struct CObject;
struct CSimple;
struct CShip;
class CAttachedEquip;
struct IObjRW;
struct IObjInspect;
struct EquipStatus;  // common_iface.h (included there after common_cequip.h -- forward decl only)

// Retail nests this enum inside a global IObject, and the mangling says so:
// ?get_speed@IObjInspectImpl@@UBEMMW4ThrustEquipType@IObject@@@Z. Whether IObjInspect actually
// derives from IObject is not settled from the listing (Common.dll exports no IObject member at
// all), so the port declares only the scope the ABI needs.
struct IObject
{
    enum ThrustEquipType
    {
        THRUST_EQUIP_NORMAL = 0,
        THRUST_EQUIP_ENGINE = 1,
        THRUST_EQUIP_THRUSTER = 2,
        THRUST_EQUIP_TRADELANE = 3,
        THRUST_EQUIP_CRUISE = 4,
        THRUST_EQUIP_COUNT
    };
};

// Spelled unqualified everywhere in the port; the alias keeps the mangling at IObject's scope,
// and the constants keep the enumerator names usable without the qualification.
typedef IObject::ThrustEquipType ThrustEquipType;
ThrustEquipType const THRUST_EQUIP_NORMAL = IObject::THRUST_EQUIP_NORMAL;
ThrustEquipType const THRUST_EQUIP_ENGINE = IObject::THRUST_EQUIP_ENGINE;
ThrustEquipType const THRUST_EQUIP_THRUSTER = IObject::THRUST_EQUIP_THRUSTER;
ThrustEquipType const THRUST_EQUIP_TRADELANE = IObject::THRUST_EQUIP_TRADELANE;
ThrustEquipType const THRUST_EQUIP_CRUISE = IObject::THRUST_EQUIP_CRUISE;
ThrustEquipType const THRUST_EQUIP_COUNT = IObject::THRUST_EQUIP_COUNT;

// FORMATION_RTYPE (global, returned by CShip::add_formation_follower) is declared
// once, in common_pubai.h, which this header includes.

// Retail's name for retail CShip+0x2ac (?get_bay_state@CShip@@QBE?AW4BayState@@XZ). The enumerator
// names are the port's, read off the transitions in CShip::update / open_bay / close_bay:
// open_bay moves 0/1 -> 3 (or straight to 2 without a bay animation), update moves 3 -> 2
// when the opening animation ends and 1 -> 0 when the closing one ends.
enum BayState
{
    BAY_CLOSED = 0,
    BAY_CLOSING = 1,
    BAY_OPEN = 2,
    BAY_OPENING = 3
};

enum EquipType
{
    EQUIP_TYPE_NONE = 0,   // no equipment: a damage event that is not for an equipment item
    EQUIP_TYPE_LIGHT = 1,
    EQUIP_TYPE_ATTACHED_FX = 2,
    EQUIP_TYPE_MINE_DROPPER = 0x20,
    EQUIP_TYPE_CM_DROPPER = 0x40,
    EQUIP_TYPE_GUN = 0x80,
    EQUIP_TYPE_SHIELD = 0x100,
    EQUIP_TYPE_SHIELD_GEN = 0x200,
    EQUIP_TYPE_THRUSTER = 0x400,
    EQUIP_TYPE_CARGO_POD = 0x800,
    EQUIP_TYPE_CLOAK = 0x1000,
    EQUIP_TYPE_CARGO = 0x10000,
    EQUIP_TYPE_ENGINE = 0x20000,
    EQUIP_TYPE_POWER = 0x40000,
    EQUIP_TYPE_SCANNER = 0x80000,
    EQUIP_TYPE_TRACTOR = 0x100000,
    EQUIP_TYPE_REPAIR_DROID = 0x200000,
    EQUIP_TYPE_INTERNAL_FX = 0x400000,
    EQUIP_TYPE_TRADE_LANE = 0x800000,   // CETradeLaneEquip (ctor 06294ed7, cast 0629fca8)
    EQUIP_TYPE_ARMOR = 0x1000000
};

// A DALib::g_Anim script handle (-1 = none) held as a member with a destructor:
// `if (Index != -1) { Anim slot 0x38 StopPlayback(Index); Anim slot 0x28 DestroyScript(Index);
// Index = -1; }` -- no AnimDB::Rem. Owners: CEInternalFX +0x20 (Unwind@06393be8 -> FUN_0629abd0;
// ~CEInternalFX / Destroy also run the same body inline before CEquip::Destroy), CShip retail +0x22c
// (Unwind@06394555 -> FUN_0629abd0; ~CShip inlines it at .text:062b0ada..062b0b0b), CSolar +0x1c0
// (Unwind@063947d8 -> FUN_0629abd0) and the values of CSolar's +0x1cc std::list (scalar
// deleting form FUN_062bb4d0, list erase FUN_062b94c0, list destructor FUN_062b8e30). Copies
// copy the dword (CShip .text:06287f72, CSolar .text:0629aae7). Release() is that body, which
// retail inlines wherever an owner releases the handle before its own destruction.
struct AnimScriptRef
{
    int m_Index;                        // +0x00

    AnimScriptRef()
        : m_Index(-1)
    {
    }
    AnimScriptRef(AnimScriptRef const& other) = default;
    AnimScriptRef& operator=(AnimScriptRef const&) = delete;
    ~AnimScriptRef();

    void Release();
};

static_assert(sizeof(AnimScriptRef) == 0x04, "FAnimScriptRef sizeof 4");

// ============================================================================
// INotify — equipment/object notification listener interface
// ============================================================================
// Common.dll has no concrete implementation; it is an opaque listener type here
// (CEquip::ConnectServerEquip/ConnectClientEquip/NotifyDisconnecting/Notify). CEqObj has its
// own INotify* slot at +0x168 with its own connect/disconnect/notify.
//
// Slot 0 is notify(Event, void*): CEqObj::notify (`?notify@CEqObj@@UAEXW4Event@INotify@@PAX@Z`)
// overrides it, and every CEquip::Notify call dispatches through slot 0. No virtual
// destructor precedes it (retail never deletes through an INotify*).
struct INotify
{
    // Event codes seen at retail CEquip::Notify call sites. Names follow the sending site;
    // the numbering is not contiguous or CEquip-specific.
    enum Event
    {
        DOCK_ANIM_ENDED             = 0x0,  // CEqObj::update_docking_animations (062aabac / 062aac5f): a docking animation reached an end; Param = unsigned char* (1 = back at the start, 0 = at the end)
        SOLAR_GATE_STATE_CHANGED     = 0x1,  // CSolar::update gate animation (csolar.cpp): Param = &int sub-code, 0 the gate opens, 2 it closes and fires, 3 it is removed
        BAY_STATE_CHANGED           = 0x2,  // CShip::open_bay (062b2b5b) / close_bay (062b2ca7): Param = unsigned char* (1 = opening)
        EQUIP_EXPIRED              = 0x3,  // CEqObj damage list of cause LOOT_DECAY, non-cargo equipment: Param = the SubObjId; the client plays "weapon_expired"
        CARGO_EXPIRED              = 0x4,  // the same for a cargo stack; the client plays "cargo_expired"
        EQUIP_SEPARATED            = 0x5,  // CAttachedEquip::Disconnect, FATE 2 (debris) with a debris object: Param = the CAttachedEquip*
        EQUIP_DETACHED_IN_PLACE      = 0x6,  // CAttachedEquip::Disconnect, FATE other than 1/2: Param = the CAttachedEquip*
        ARCH_GROUP_SEPARATED        = 0x7,  // CArchGroup::Destroy, FATE 2 with a debris object: Param = the CArchGroup*
        ARCH_GROUP_DETACHED_IN_PLACE  = 0x8,  // CArchGroup::Destroy, FATE 3/4/5: Param = the CArchGroup*
        ARCH_GROUP_DAMAGED          = 0x9,  // CArchGroup::SetHitPoints, a positive decrease: Param = the CArchGroup*
        EQUIP_DESTROYING           = 0xa,  // CEquip::Destroy: Param = equipment Id (ushort, zero-extended)
        EQUIP_ACTIVATING           = 0xb,  // CEquip::Activate(true) on a 0->1 edge: Param = nullptr
        EQUIP_DEACTIVATING         = 0xc,  // CEquip::Activate(false) on a 1->0 edge: Param = nullptr
        ARCH_GROUP_DESTROYED        = 0xd,  // CEEngine::NotifyArchGroupDestroyed (06296120): nozzle arch group destroyed; Param = SubObjId
        ENGINE_CRUISE_STATE_CHANGED  = 0xe,  // CEEngine::Update charge-threshold edge (Param =
                                           // &int, 2 while spooling up / 3 once fully charged)
                                           // and CEEngine::EngageCruise engage/disengage edges
                                           // (Param = &int, 0 normal disengage / 1 instant
                                           // disengage / 2 charge-already-elapsed instant-engage
                                           // / 3 zero-charge-time instant-engage)
        NOT_ENOUGH_POWER            = 0xf,  // CEThruster::Update (0629d384): power pool cannot cover thrust draw; Param = nullptr
        SHIELD_GENERATOR_SET_CHANGED = 0x10, // CEShield::RemGen: dominant generator archetype changed; Param = nullptr
        SHIELD_OFFLINE_STATE_CHANGED = 0x11, // CEShield Activate/Update/SetHitPoints/RemGen: Param = &(offline flag)
        SHIELD_WENT_OFFLINE         = 0x12, // CEShield::SetHitPoints: relative health dropped to/below
                                           // m_OfflineThreshold while functioning; Param = nullptr
        SHIELD_CAN_REACTIVATE       = 0x13, // CEShield::Update/SetHitPoints: an inactive-but-active
                                           // shield's relative health recovered above m_OfflineThreshold;
                                           // Param = nullptr
        TRACTOR_TARGET_REJECTED     = 0x14, // CETractor::AddTarget verify failure: Param = &TractorFailureCode
        TRACTOR_ARM_FAILED          = 0x15, // TractorArm::Update lost/invalid target: Param = the TractorArm*
        TRACTOR_ARM_REACHED_TARGET   = 0x17, // TractorArm::Update, the tip reached the target: Param = the TractorArm*
        TRACTOR_ARM_ACQUIRE_TIME_UP   = 0x18, // TractorArm::Update consume timer elapsed: Param = the TractorArm*
        INCOMING_MISSILE_DETECTED   = 0x19, // CECounterMeasureDropper::Update: a guided missile targeting the owner within AiRange; Param = nullptr.
                                           // Server's and the client's dropper listeners fire the dropper on it.
    };

    virtual void Notify(Event code, void* param) = 0;
};

class COMMON_API CEquip
{
public:
    CEquip(unsigned typeBits, CEqObj* ownerObj, unsigned short equipID,
           Archetype::CEquipmentArchetype const* arch, bool missionFlag);
    virtual ~CEquip();

    // ??2/??3CEquip: class-scope allocation, a bare jump to msvcrt malloc/free
    // (listing 0x9d560 / 0x9d570). Every CE* object is created and freed through these.
    // noexcept: malloc returns null on failure, and a VC6 new-expression tests the result for
    // null before running the constructor (e.g. CSolar::alloc_equip 062b7f41..062b7f47).
    static void* operator new(size_t size) noexcept;
    static void operator delete(void* block);

    // Retail exports no copy assignment for CEquip or any class derived from it (the
    // copy constructors are exported). Deleting it keeps the compiler from generating
    // and exporting one, and from declaring move members.
    CEquip& operator=(CEquip const&) = delete;

    // Declared in retail's ??_7CEquip@@6B@ slot order (listing 0x0639bdcc..0x0639be20).
    virtual bool IsActive() const;
    virtual bool IsDestroyed() const;
    virtual bool IsFunctioning() const;
    virtual bool IsDisabled() const;
    virtual bool IsTemporary() const;
    virtual bool CanDelete() const;
    // Slot 7 (+0x1c): retail's base body is the shared ICF fold 0x062ed730, a bare `RET 4`.
    // CEEngine, CELightEquip and CEAttachedFX override it; CEqObj::destroy_equipment's
    // arch-group traversal calls it.
    virtual void NotifyArchGroupDestroyed(unsigned short subObjID);
    virtual bool IsLootable() const;
    virtual bool Update(float dt, unsigned flags);
    virtual bool GetEquipDesc(EquipDesc& desc) const;
    virtual void GetStatus(EquipStatus& outStatus) const;
    virtual bool Activate(bool on);
    virtual void Destroy();
    virtual float GetMaxHitPoints() const;
    virtual float GetHitPoints() const;
    virtual void SetHitPoints(float hit);
    // .text:0629af90: the quotient is left unrounded in ST0 (FDIV, RET) and every retail caller
    // consumes it there, so it is double here (export ?GetRelativeHealth@CEquip, same
    // class/method/arity).
    virtual double GetRelativeHealth() const;
    // 0x0632c0c0: base default always returns false (params unused). Overridden by
    // CExternalEquip::GetConnectionPosition (0x0629ee00).
    virtual bool GetConnectionPosition(Vector* outPos, Matrix* outMatrix) const;
    virtual bool EnableController();
    virtual bool DisableController();
    virtual bool IsControllerEnabled() const;

    unsigned GetType() const;
    unsigned short GetID() const;
    // Listing 0x3fb90 (ICF-shared by every leaf *Arch accessor): return [this+0xc].
    Archetype::CEquipmentArchetype const* EquipArch() const;
    // Listing 0x71ad0 (ICF-shared): return [this+0x4].
    CEqObj* GetOwner() const;
    char const* IdentifyEquipment() const;
    void ConnectServerEquip(INotify* notifyParam);  // 0x3afd0
    void ConnectClientEquip(INotify* notifyParam);  // 0xbd950
    void NotifyDisconnecting(INotify* notifyParam); // 0x3afe0
    void Notify(INotify::Event code, void* param);  // 0x3b010

    CEqObj* m_Owner;                    // +0x04
    unsigned short m_ID;                // +0x08 (+0x0a: alignment, the ctor 0629ad70 leaves it)
    Archetype::CEquipmentArchetype* m_Arch;       // +0x0c
    unsigned char m_Active;            // +0x10
    unsigned char m_Destroyed;         // +0x11
    unsigned char m_Mission;           // +0x12 (+0x13: alignment, the ctor leaves it)
    unsigned m_Type;                    // +0x14
    INotify* m_NotifyA;                 // +0x18
    INotify* m_NotifyB;                 // +0x1c

private:
    // ??0CEquip@@AAE@XZ (listing 0x26d60): private default constructor.
    CEquip();
};

static_assert(sizeof(CEquip) == 0x20, "CEquip sizeof 0x20");
static_assert(offsetof(CEquip, m_Owner) == 0x04, "CEquip+0x04 owner");
static_assert(offsetof(CEquip, m_Arch) == 0x0c, "CEquip+0x0c arch");
static_assert(offsetof(CEquip, m_Type) == 0x14, "CEquip+0x14 type");

class COMMON_API CInternalEquip : public CEquip
{
public:
    CInternalEquip(unsigned typeBits, CEqObj* ownerObj, unsigned short equipID,
                   Archetype::CEquipmentArchetype const* arch, bool missionFlag);
    // 0x349e0. Adds no fields: CEquip(Other) plus this class's vtable.
    CInternalEquip(CInternalEquip const& other);
    virtual ~CInternalEquip();

    virtual bool GetEquipDesc(EquipDesc& desc) const override;

    // 0x3f320: type & 0x1ff0000.
    static CInternalEquip* __cdecl Cast(CEquip* equip);  // retail: cast
    static CInternalEquip const* __cdecl Cast(CEquip const* equip);  // retail: cast
};

// Listing CExternalEquip 0x28. Hardpoint CacheString +0x20, connection index +0x24 = -1.
// Connect: StringAlloc + GetParentConnector(true) = FindHardpoint(owner instance, hp).
// Cast: type & 0x1fe3.
class COMMON_API CExternalEquip : public CEquip
{
public:
    CExternalEquip(unsigned typeBits, CEqObj* ownerObj, unsigned short equipID,
                   Archetype::CEquipmentArchetype const* arch, bool missionFlag);
    // 0x32800. Memberwise copy, base level first (same shape as CAttachedEquip's).
    CExternalEquip(CExternalEquip const& other);
    virtual ~CExternalEquip();

    virtual bool GetEquipDesc(EquipDesc& desc) const override;
    // 0x3ed60. m_Destroyed when IsConnected() (vtable+0x58), else true (an unconnected equip
    // counts as destroyed).
    virtual bool IsDestroyed() const override;
    virtual void Destroy() override;
    virtual bool Update(float dt, unsigned flags) override;
    // 0x0629ee00. Ghidra's decompile is corrupt here; ported from the listing.
    virtual bool GetConnectionPosition(Vector* outPos, Matrix* outMatrix) const override;
    // Virtuals introduced here, declared in retail's ??_7CExternalEquip@@6B@ slot order
    // (listing 0x0639c4f4..0x0639c510): IsConnected, Connect, GetParentHPName,
    // GetParentConnector, GetHardPointInfo, GetVelocity, GetCenterOfMass, Disconnect.
    virtual bool IsConnected() const;
    virtual bool Connect(char const* hpName);
    // 0x327f0 -- returns HardpointName by value. No override in retail.
    virtual CacheString GetParentHPName() const;
    // 0x3eed0 (?GetParentConnector@CExternalEquip@@UBEJ_N@Z, public virtual).
    virtual long GetParentConnector(bool search) const;
    // 0x0629ef60, vtable+0x68. Queries the engine's hardpoint store for m_ConnectionIndex +
    // HardpointName on every call (no cache), so a moving parent is reflected.
    virtual bool GetHardPointInfo(HardpointInfo& info) const;
    // 0x0629efe0, vtable+0x6c. Zeroes Out; when connected copies Owner->get_velocity()
    // (no null check on Owner). Retail quirk kept: always returns false.
    virtual bool GetVelocity(Vector& out) const;
    // 0x0629f030, vtable+0x70. Zeroes Out; when connected, the connector instance's world
    // position via DALib::g_Engine vtable+0x90 on GetParentConnector(false). Retail quirk kept:
    // always returns false.
    virtual bool GetCenterOfMass(Vector& out) const;
    static CExternalEquip* __cdecl Cast(CEquip* equip);  // retail: cast
    static CExternalEquip const* __cdecl Cast(CEquip const* equip);  // retail: cast

protected:
    // ?Disconnect@CExternalEquip@@MAEXXZ: protected virtual, last slot this class adds.
    virtual void Disconnect();

public:
    CacheString m_HardpointName;        // +0x20
    int m_ConnectionIndex;              // +0x24  -1
};

static_assert(sizeof(CExternalEquip) == 0x28, "CExternalEquip sizeof 0x28");
static_assert(offsetof(CExternalEquip, m_HardpointName) == 0x20, "CExternalEquip+0x20 hp");
static_assert(offsetof(CExternalEquip, m_ConnectionIndex) == 0x24, "CExternalEquip+0x24 index");

// Listing CAttachmentObj / CNonPhys 0x10 / CPhys 8. vtable+4 GetRootIndex, +0x10 Connect.
// Retail's own vftable ??_7CAttachmentObj@@6B@ (.rdata:0639c6b0) is the deleting dtor
// (LAB_06292b90) followed by five _purecall slots (LAB_06391fb0): the class is abstract and
// exports none of these five, only its special members and vftable.
class COMMON_API CAttachmentObj
{
public:
    virtual ~CAttachmentObj();
    virtual long GetRootIndex() const = 0;
    virtual CObject* GetPhysicsOwner() const = 0;
    virtual void EnableCollisions(bool enable) = 0;
    virtual bool Connect(CAttachedEquip* equip) = 0;
    virtual CObject* Disconnect(CAttachedEquip* equip, bool makeDebris) = 0;
};

class COMMON_API CNonPhysAttachment : public CAttachmentObj
{
public:
    CNonPhysAttachment();
    CNonPhysAttachment(const CNonPhysAttachment& other);
    CNonPhysAttachment& operator=(const CNonPhysAttachment& other);
    virtual ~CNonPhysAttachment();

    virtual long GetRootIndex() const;
    virtual CObject* GetPhysicsOwner() const;
    virtual void EnableCollisions(bool enable);
    virtual bool Connect(CAttachedEquip* equip);
    virtual CObject* Disconnect(CAttachedEquip* equip, bool makeDebris);

    long m_EngineInstanceID;            // +0x04  -1
    unsigned m_HPCRC;                   // +0x08
    unsigned char m_Collisions;        // +0x0c
    // +0x0d: caches the is_shield_part-style byte (CObject m_PartMap word[2]) of this
    // attachment's m_PartMap entry across EnableCollisions(false)/(true) (.text:06293815 /
    // 0629386c). The copy ctor/operator= copy this byte but not +0x0e/+0x0f.
    unsigned char m_CachedShieldFlag;   // +0x0d
    // +0x0e..+0x0f: alignment padding; retail never writes or copies it.
};

static_assert(sizeof(CNonPhysAttachment) == 0x10, "CNonPhysAttachment sizeof 0x10");
static_assert(offsetof(CNonPhysAttachment, m_EngineInstanceID) == 0x04, "CNonPhys+0x04 instance");

class COMMON_API CPhysAttachment : public CAttachmentObj
{
public:
    CPhysAttachment();
    CPhysAttachment(const CPhysAttachment& other);
    virtual ~CPhysAttachment();

    virtual long GetRootIndex() const;
    virtual CObject* GetPhysicsOwner() const;
    virtual void EnableCollisions(bool enable);
    virtual bool Connect(CAttachedEquip* equip);
    virtual CObject* Disconnect(CAttachedEquip* equip, bool makeDebris);

    CObject* m_EquipObject;             // +0x04
};

static_assert(sizeof(CPhysAttachment) == 8, "CPhysAttachment sizeof 8");
static_assert(offsetof(CPhysAttachment, m_EquipObject) == 0x04, "CPhys+0x04 CObject");

// Listing CAttachedEquip 0x4c. Ctor Arch->load (slot 3). Connect: CNonPhys if parent
// UserData+0x58 CRC list hits hp, else CPhys. GetRootIndex = attachment instance.
class COMMON_API CAttachedEquip : public CExternalEquip
{
public:
    CAttachedEquip(unsigned typeBits, CEqObj* ownerObj, unsigned short equipID,
                   Archetype::CEquipmentArchetype const* arch, bool missionFlag);
    // 0x32a70. Memberwise copy, base level first. No caller found in the retail listing.
    CAttachedEquip(CAttachedEquip const& other);
    virtual ~CAttachedEquip();

    virtual bool Update(float dt, unsigned flags) override;
    virtual float GetHitPoints() const override;
    virtual void SetHitPoints(float hit) override;
    virtual bool IsConnected() const override;
    virtual bool Connect(char const* hpName) override;
    // 0x334e0. Connected guard, then Attachment->GetPhysicsOwner()->
    // get_velocity(). Zeroes Out and returns false when not connected or physics-less.
    virtual bool GetVelocity(Vector& out) const override;
    // Listing 0x33570. Zeroes Out; when connected fills the bound cache once (vtable+0x8c) and
    // returns m_BoundCenter transformed by the root instance's world transform
    // (IEngine::GetInstanceTransform + CI3DMathEngine::TransformXform). Returns true when connected.
    virtual bool GetCenterOfMass(Vector& out) const override;
    // Virtuals introduced here, declared in retail's ??_7CAttachedEquip@@6B@ slot order
    // (listing 0x0639c694..0x0639c6a8): GetToughness, GetRadius, IsInstOnEquip,
    // GetRootIndex, SetFate, ComputeBoundingSphere.
    // Listing 0x33200 (?GetToughness@CAttachedEquip@@UBEHXZ): return Arch->Toughness.
    virtual int GetToughness() const;
    // 0x06293650, vtable+0x7c. Same IsConnected guard and lazy m_BoundsValid cache as
    // GetCenterOfMass; returns the cached m_BoundRadius (local space, not re-transformed).
    virtual bool GetRadius(float& outRadius) const;
    // 0x062936a0, vtable+0x80. True when InstIndex is GetRootIndex() (vtable+0x84) or a
    // descendant of it.
    virtual bool IsInstOnEquip(long instIndex) const;
    virtual long GetRootIndex() const;
    // 0x063275d0 (ICF fold `MOV [ECX+0x34],EAX; RET 4`) -- sets Fate.
    virtual void SetFate(DamageEntry::SubObjFate fateValue);
    CObject* GetPhysicsOwner() const;
    CObject* RetrieveDebrisObject();
    // Listing 0x3fb90 (ICF-shared): return [this+0xc].
    Archetype::CAttachedEquipmentArchetype const* AttachedEquipArch() const;
    static CAttachedEquip* __cdecl Cast(CEquip* equip);  // retail: cast
    static CAttachedEquip const* __cdecl Cast(CEquip const* equip);  // retail: cast

protected:
    // ?Disconnect@CAttachedEquip@@MAEXXZ (protected; overrides CExternalEquip's slot).
    virtual void Disconnect() override;
    // Listing 0x33740. Vtable+0x8c. IEngine::GetInstanceExtent(GetRootIndex(), 0, &OutRadius,
    // &OutCenter) (+0x88); the extent arguments are pushed before the 0-arg GetRootIndex vcall.
    virtual void ComputeBoundingSphere(float& outRadius, Vector& outCenter) const;

public:
    CAttachmentObj* m_Attachment;       // +0x28
    CObject* m_Debris;                  // +0x2c
    float m_HitPts;                     // +0x30
    int m_Fate;                         // +0x34  ctor 1
    // mutable: GetCenterOfMass/GetRadius (both const per retail's vtable signature) lazily
    // populate this cache on first read, matching retail's const-method-mutates-cache pattern.
    mutable unsigned char m_BoundsValid; // +0x38 (+0x39..+0x3b: alignment)
    mutable float m_BoundRadius;          // +0x3c
    mutable Vector m_BoundCenter;         // +0x40
};

static_assert(sizeof(CAttachedEquip) == 0x4c, "CAttachedEquip sizeof 0x4c");
static_assert(offsetof(CAttachedEquip, m_Attachment) == 0x28, "CAttachedEquip+0x28 attachment");
static_assert(offsetof(CAttachedEquip, m_HitPts) == 0x30, "CAttachedEquip+0x30 hit_pts");
static_assert(offsetof(CAttachedEquip, m_BoundCenter) == 0x40, "CAttachedEquip+0x40 bound center");

class COMMON_API CECargo : public CInternalEquip
{
public:
    CECargo(CEqObj* ownerObj, unsigned short equipID, Archetype::CEquipmentArchetype const* arch,
            bool missionFlag);
    // 0x35380: memberwise copy through CInternalEquip(Other) plus CargoPod/HitPts/Count.
    CECargo(CECargo const& other);
    virtual ~CECargo();

    virtual bool IsDestroyed() const override;
    virtual void Destroy() override;
    virtual float GetHitPoints() const override;
    virtual void SetHitPoints(float hit) override;  // 0x35820
    virtual bool GetEquipDesc(EquipDesc& desc) const override;
    // ??_7CECargo@@6B@ adds two slots after CEquip's: GetType (listing 0x35740, returns the
    // constant 0x10000 -- a virtual that hides the non-virtual CEquip::GetType) and Init.
    virtual unsigned GetType() const;
    virtual void Init(float healthFrac, unsigned stackCount, CacheString const& hardpoint);

    // Listing 0x3d880 (ICF-shared): return [this+0x20], the pod holding this stack.
    CECargoPod const* GetContainer() const;

    void AddToStack(unsigned amount, float healthFrac);
    void RemoveFromStack(unsigned amount);
    float GetDecayDamagePerSecond() const;
    unsigned GetCount() const;
    void SetCount(unsigned count);  // 0xdbae0
    static CECargo* __cdecl Cast(CEquip* equip);  // retail: cast
    static CECargo const* __cdecl Cast(CEquip const* equip);  // retail: cast

    CECargoPod* m_CargoPod;             // +0x20  linked pod (FillPod / EmptyPod)
    float m_HitPts;                     // +0x24
    unsigned m_Count;                   // +0x28
};

static_assert(sizeof(CECargo) == 0x2c, "CECargo sizeof 0x2c");
static_assert(offsetof(CECargo, m_Count) == 0x28, "CECargo+0x28 count");

class COMMON_API EquipTraverser  // retail: CEquipTraverser
{
public:
    // User-declared so that no implicit move members are generated and exported:
    // VC6 had none, and retail exports exactly the copy assignment.
    EquipTraverser& operator=(EquipTraverser const&) = default;

    EquipTraverser();
    explicit EquipTraverser(int typeMask);
    EquipTraverser(int typeMask, bool includeDestroyed);
    void Restart();

    // The values of State: where the walk stands between the two lists. Traverse runs
    // Start -> External -> SecondList -> Internal, ReverseTraverse Start -> Internal ->
    // SecondList -> External; SecondList is "the first list is done, the other one starts next".
    enum
    {
        STATE_START = 0,
        STATE_EXTERNAL = 1,
        STATE_SECOND_LIST = 2,
        STATE_INTERNAL = 3,
    };
    unsigned m_TypeMask;                // +0x00
    unsigned char m_IncludeDestroyed;  // +0x04 (+0x05..+0x07: alignment padding)
    int m_State;                       // +0x08  0 ext-start, 1 ext, 2 int-start, 3 int
    CEquip* m_Current;                  // +0x0c  last returned (port: not VC6 node*)
};

static_assert(sizeof(EquipTraverser) == 0x10, "CEquipTraverser sizeof 0x10");

class COMMON_API EquipManager  // retail: CEquipManager
{
public:
    EquipManager();
    ~EquipManager();

    // 0x26fb0/0x270d0: retail's compiler-generated copy ctor/operator= copy the two lists
    // (element pointers by value, not the CEquip objects). No CALL site in the listing.
    EquipManager(EquipManager const& other);
    EquipManager& operator=(EquipManager const& other);

    bool Init(CEqObj* ownerObj);
    bool AddNewEquipment(CEquip* equip);
    void Clear();
    // 0x3b380/0x3b8c0: removes every CanDelete() equipment item from both lists
    // (decrementing m_DecayingCargoCount for decaying cargo before deleting it), Internal first
    // then External. Returns the total number of items removed.
    int CleanUp();
    int Size() const;
    bool HasDecayingCargo() const;
    // ?FindFirst@CEquipManager@@QBEPBVCEquip@@I@Z -- const, and it hands back a const CEquip.
    // Retail's own callers (get_scanlist at 062c03e0, for one) immediately treat the result as
    // mutable, so the constness buys nothing; it is reproduced because the ABI says so.
    CEquip const* FindFirst(unsigned typeMask) const;
    // Listing 0x3b720, the same body as the const overload.
    CEquip* FindFirst(unsigned typeMask);
    CEquip* Traverse(EquipTraverser& walk);
    // Listing 0x3b430: a bare JMP to the non-const Traverse.
    CEquip const* Traverse(EquipTraverser& walk) const;
    // 0x3b530/0x3b540: mirror of Traverse that walks both lists back-to-front and
    // visits Internal before External (i.e. the reverse of Traverse's own External-then-Internal
    // order). Retail's initial guard is m_ExternalCount==0 || m_InternalCount==0 (OR, not AND like
    // Traverse's own guard) -- reproduced verbatim even though it looks asymmetric.
    CEquip* ReverseTraverse(EquipTraverser& walk);
    // Listing 0x3b530: a bare JMP to the non-const ReverseTraverse.
    CEquip const* ReverseTraverse(EquipTraverser& walk) const;
    CEquip* FindByID(unsigned short equipID);
    CEquip const* FindByID(unsigned short equipID) const;
    // Listing 0x3b640 (both overloads share the body): walks external equipment
    // (mask 0x1fe3) and returns the first whose GetParentHPName() matches Hardpoint.
    CExternalEquip* FindByHardpoint(CacheString const& hardpoint);
    CExternalEquip const* FindByHardpoint(CacheString const& hardpoint) const;
    // 0x3b3a0: maps an engine instance id to the Id of the CAttachedEquip it belongs to
    // (TypeMask 0x1fe0 == kAttachedEquipMask, CAttachedEquip::IsInstOnEquip at vtable+0x80);
    // SUBOBJ_ID_NONE if Instance == -1 or nothing matches.
    unsigned short InstToSubObjID(long instance) const;
    // 0x3b750: cross-checks a serialized EquipDescList against this manager's live
    // equipment (Id/m_ArchID/relative-health match, plus a discarded-result hardpoint stricmp for
    // external equips -- retail computes it but never checks it, reproduced verbatim), then walks
    // every live equip that reports a GetEquipDesc() and requires each to be present in the list.
    bool VerifyListSync(EquipDescList const& other) const;

private:
    // Listing 0x3b8c0: removes every CanDelete() item from one list (decrementing
    // m_DecayingCargoCount for decaying cargo first) and returns how many were removed.
    int CleanUp(std::list<CEquip*>& list);
    // Listing 0x3b860: deletes every item of one list and empties it.
    static void __cdecl Clear(std::list<CEquip*>& list);

public:
    CEqObj* m_Owner;                    // +0x00
    unsigned m_ExternalAllocator;       // +0x04  retail VC6 list allocator byte
    std::list<CEquip*>* m_External;     // +0x08  retail dummy node*
    unsigned m_ExternalCount;           // +0x0c
    unsigned m_InternalAllocator;       // +0x10  retail VC6 list allocator byte
    std::list<CEquip*>* m_Internal;     // +0x14  retail dummy node*
    unsigned m_InternalCount;           // +0x18
    int m_DecayingCargoCount;           // +0x1c
};

static_assert(sizeof(EquipManager) == 0x20, "CEquipManager sizeof 0x20");
static_assert(offsetof(EquipManager, m_ExternalCount) == 0x0c, "CEquipManager+0x0c");
static_assert(offsetof(EquipManager, m_InternalCount) == 0x18, "CEquipManager+0x18");

// Listing CEPower operator_new(0x20). Type 0x40000. Capacity from Power+0x70.
// Base is CInternalEquip: ??_7CEPower@@6B@ (.rdata:0639ca64) slot 10 is
// CInternalEquip::GetEquipDesc, and ~CEPower (.text:0629f3ea) restamps the CInternalEquip table.
class COMMON_API CEPower : public CInternalEquip
{
public:
    CEPower(CEqObj* ownerObj, unsigned short equipID, Archetype::CPowerArchetype const* arch,
            bool missionFlag);
    // 0x34a90. Adds no fields: CEquip(Other) plus this class's vtable.
    CEPower(CEPower const& other);
    virtual ~CEPower();

    virtual bool Update(float dt, unsigned flags) override;
    float GetChargeRate() const;
    float GetCapacity() const;
    float GetThrustCapacity() const;
    float GetThrustChargeRate() const;
    static CEPower* __cdecl Cast(CEquip* equip);  // retail: cast
    static CEPower const* __cdecl Cast(CEquip const* equip);  // retail: cast

protected:
    // ?PowerArch@CEPower@@IBEPBUPower@Archetype@@XZ (listing 0x3fb90, ICF-shared).
    Archetype::CPowerArchetype const* PowerArch() const;
};

static_assert(sizeof(CEPower) == 0x20, "CEPower sizeof 0x20");

// Defined ahead of CEEngine and CEThruster, which derive from it (CEEngine at +0x20,
// CEThruster at +0x4c); CSteering/CNudgeEngine/CStrafeEngine further down derive from it too.
// CPhysControllerEquip — base equipment physics controller (0x3b090)
class COMMON_API CPhysControllerEquip : public PhySys::CController
{
public:
    CPhysControllerEquip();
    CPhysControllerEquip(CPhysControllerEquip const& other);
    virtual ~CPhysControllerEquip();
    CPhysControllerEquip& operator=(CPhysControllerEquip const& other);

    // ??_7CPhysControllerEquip@@6B@ (listing 0x0639be44..0x0639be50): slot 7 EnableController
    // is _purecall (no ?EnableController@CPhysControllerEquip export), then DisableController,
    // IsControllerEnabled (listing 0x26e60: return retail [this+0x10]) and the protected
    // ControlObject.
    virtual bool EnableController() = 0;
    virtual bool DisableController();
    virtual bool IsControllerEnabled() const;

protected:
    // ?ControlObject@CPhysControllerEquip@@MAE_NPAUCObject@@@Z (listing 0x3b090).
    virtual bool ControlObject(CObject* object);

public:
    bool m_ControllerEnabled; // +0x0c (retail +0x10)
};

// 0x10 (retail 0x14), not 0x14: the base ends at the m_ControllerEnabled byte. The ctor
// (.text:06286e40) writes only m_ControllerEnabled, the copy ctor (.text:06286e70) and operator=
// (.text:06280ad0) stop there, and CEEngine keeps its own member right after this base, at this
// base's +0x10 (retail +0x14; .text:06295cb7, copy .text:06295ad8). The OwnerShip dword at +0x10
// (retail +0x14) belongs to CSteering/CNudgeEngine/CStrafeEngine, whose ctors (.text:062bb5ed,
// 062ad22d, 062bb92d) zero it themselves.
static_assert(sizeof(CPhysControllerEquip) == 0x10, "CPhysControllerEquip sizeof 0x10 (retail 0x14)");
static_assert(offsetof(CPhysControllerEquip, m_ControllerEnabled) == 0x0c, "CPhysControllerEquip+0x0c (retail +0x10)");

// Listing CEEngine operator_new(0x58). Type 0x20000.
// Two bases, as retail's two exported tables say: ??_7CEEngine@@6BCInternalEquip@@@ (.rdata
// 0639ce6c) and ??_7CEEngine@@6BCPhysControllerEquip@@@ (.rdata 0639ce3c). The ctor
// (.text:06295c8c-06295caa) constructs CInternalEquip at +0 and CPhysControllerEquip at +0x20
// (Controller() then [+0x2c (retail +0x30)] = 0), and stamps both tables at
// .text:06295cdc/06295ce3.
// EnableController/DisableController/IsControllerEnabled override the same-named virtuals of
// both bases; slots 7..9 of the second table are the compiler's this-0x20 adjustor thunks
// (.text:06296960.. SUB ECX,0x20; JMP), which is exactly what an override of both produces.
// Slot 4 of the second table (.rdata:0639ce4c) is do_simulation_controller, the protected
// override declared below.
class COMMON_API CEEngine : public CInternalEquip, public CPhysControllerEquip
{
public:
    CEEngine(CShip* ownerShip, unsigned short equipID, Archetype::CEngineArchetype const* arch,
             bool missionFlag);
    // 0x35a40. Deep-copies the nozzle array (exact-fit allocation) and the embedded
    // Controller-region bytes; see the .cpp.
    CEEngine(CEEngine const& other);
    virtual ~CEEngine();

    static CEEngine* __cdecl Cast(CEquip* equip);  // retail: cast
    static CEEngine const* __cdecl Cast(CEquip const* equip);  // retail: cast
    // Listing 0x3fb90 (ICF-shared): return [this+0xc].
    Archetype::CEngineArchetype const* EngineArch() const;

    // 0x36600: formats "HpEngine0<Index>" via vsprintf+StringAlloc.
    static void __cdecl BuildNozzleHPName(int index, CacheString& out);

    // 0x35ee0: IsActive() && !IsDisabled() (+0x10) && !IsDestroyed() &&
    // IsControllerEnabled() (+0x54) && (has a nozzle OR Arch->m_Indestructible).
    virtual bool IsFunctioning() const override;
    // 0x35f60. On deactivate, retail first calls EngageCruise(false, false); then
    // CEquip::Activate, then EnableController()/DisableController() (vtbl+0x4c/+0x50) on
    // success/failure respectively.
    virtual bool Activate(bool on) override;
    // .text:06295fa0..06296113: when functioning, the cruise charge timer and its
    // ENGINE_CRUISE_STATE_CHANGED notifications, then (Flags bit 0 clear) PhySys::Controller::wakeup
    // when the ship throttle changed to a non-zero value; always CEquip::Update.
    virtual bool Update(float dt, unsigned flags) override;
    // .text:06296250..062963db. Non-virtual. Notify codes are ints 3/2/1/0 (Ghidra shows their
    // bit patterns as tiny floats); every state change ends in PhySys::Controller::wakeup.
    bool EngageCruise(bool engage, bool instant);
    // .text:062961a0: if IsActive() (vtbl+4), the virtual ControlObject(Owner) of the
    // CPhysControllerEquip base (vtbl+0x28 of the table at +0x20); else false.
    virtual bool EnableController() override;
    // .text:062961c0: ADD ECX,0x20; JMP CPhysControllerEquip::DisableController.
    virtual bool DisableController() override;
    // 0x36120, slot 7 override. Removes every nozzle record whose leading uint16 equals
    // SubObjId, calling Notify(ARCH_GROUP_DESTROYED, SubObjId) per removal.
    virtual void NotifyArchGroupDestroyed(unsigned short subObjID) override;

    float GetLinearDrag() const;
    // .text:062963e0: FLD Arch+0x74; FADD CRUISE_DRAG -- the sum is returned unrounded in ST0
    // (callers FADD onto it before one FSTP), hence double.
    double GetCruiseDrag() const;
    float GetThrust(float throttle) const;
    float GetPowerDraw(float throttle) const;
    float GetCruiseThrust(float linearDrag) const;
    float GetCruisePowerDraw() const;
    bool IsCruiseEngaged() const;
    // .text:062961d0: MOV AL,[this+0x30] (retail offset) -- the CPhysControllerEquip base's
    // m_ControllerEnabled.
    // Slot 21 of the CInternalEquip table, so CEquip*/CInternalEquip* callers (IsFunctioning's
    // own vtbl[0x54] call) reach it.
    virtual bool IsControllerEnabled() const override;
    float GetCruiseChargeTimeElapsed() const;
    float GetCruiseChargeTime() const;

protected:
    // .text:06296430 (ordinal 2442, protected virtual; `this` is the CPhysControllerEquip
    // subobject at +0x20). Per PSI: when functioning, picks the thrust force and power rate by
    // cruise state (normal throttle thrust while cruise is still charging; the ramped
    // cruise force once charged; plain throttle thrust otherwise), drains Power by
    // rate * dt (no push if that would go negative), and pushes along -Z of the ship.
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

public:
    // .text:06295a30 (ordinal 1867, ICF-folded with accessory::get_materials):
    // `LEA EAX,[this+0x34]; RET` (retail offset) -- the exhaust nozzle vector.
    std::vector<ExhaustNozzleInfo> const& NozzleInfos() const { return m_Nozzles; }

    // The port's CPhysControllerEquip base is 4 bytes smaller than retail's (PhySys::CController
    // leaves out retail's unused +0x0c), so every member below sits 4 lower than in retail.
    // +0x20 .. +0x2f: the CPhysControllerEquip base (m_ControllerEnabled at +0x2c, retail +0x30).
    // +0x30 (retail +0x34): retail's VC6 std::vector<ExhaustNozzleInfo> (allocator byte, then
    // begin/end/capacity at retail +0x38/+0x3c/+0x40; element stride 0x3c ==
    // sizeof(ExhaustNozzleInfo)). The ctor appends through FUN_06296640 (.text:06295d67), the
    // dtor frees retail +0x38 (.text:06295e7d). No retail ABI: a modern std::vector, so the
    // fields below sit at these offsets only where the vector is 0x10 bytes; they are reached
    // by name.
    std::vector<ExhaustNozzleInfo> m_Nozzles; // +0x30 (retail +0x34)
    // +0x40 (retail +0x44): the ship throttle (CShip::m_Throttle) the last time Update woke the
    // controller (.text:062960d6..06296101: a changed, non-zero throttle calls wakeup() and is
    // stored here).
    float m_LastWakeThrottle;
    unsigned char m_Opaque48[0x4];      // +0x44 (retail +0x48)  never written by the ctor
                                        // (.text:06295c40)
    // +0x48 (retail +0x4c): the cruise thrust ramp's elapsed time. do_simulation_controller
    // adds dt once the charge is done and scales cruise thrust by it / CRUISE_ACCEL_TIME
    // (capped at 1). A non-instant EngageCruise seeds it with CRUISE_ACCEL_TIME *
    // m_ThrustMultiplier / (ShipLinearDrag * CRUISING_SPEED), the point where the ramp matches
    // full throttle thrust; disengage zeroes it.
    float m_CruiseRampElapsed;
    float m_CruiseChargeTimeElapsed;    // +0x4c (retail +0x50)
    unsigned char m_CruiseActive;      // +0x50 (retail +0x54)  CShip::is_cruise_active
                                       // (+0x51..+0x53 padding)
};

static_assert(offsetof(CEEngine, m_Nozzles) == 0x30, "CEEngine+0x30 nozzle vector");

// Listing CanFire returns. Fire itself is CanFire + zero +0x50 unless result==2.
enum FireResult
{
    FIRE_DESTROYED = 0,
    FIRE_DISABLED = 1,
    FIRE_REFIRE_DELAY = 2,
    FIRE_NO_AMMO = 3,
    FIRE_NO_POWER = 4,
    FIRE_MUZZLE_CONE = 5,
    FIRE_CRUISE = 6,
    FIRE_TRADELANE = 7,
    FIRE_CLOAK_ACTIVE = 8,
    FIRE_OK = 9
};

// Listing ProjLaunchInfo 0x44: pos, 3x3, velocity, Seeker==2 lock. Spawn hook.
struct ProjLaunchInfo
{
    Vector pos;                       // +0x00
    Matrix orient;                    // +0x0c
    Vector velocity;                  // +0x30
    CSimple* lockTarget;              // +0x3c  Watchable* - 0x9c
    unsigned short lockSubID;         // +0x40  CEGun+0x258 (+0x42: alignment)
};

static_assert(sizeof(ProjLaunchInfo) == 0x44, "ProjLaunchInfo sizeof 0x44");
static_assert(offsetof(ProjLaunchInfo, velocity) == 0x30, "ProjLaunchInfo+0x30 vel");
static_assert(offsetof(ProjLaunchInfo, lockTarget) == 0x3c, "ProjLaunchInfo+0x3c lock");
static_assert(offsetof(ProjLaunchInfo, lockSubID) == 0x40, "ProjLaunchInfo+0x40 sub");

// Listing CELauncher 0x1F4. CAttachedEquip 0x4c + projectile +0x4c / refire +0x50 / barrels +0x54.
class COMMON_API CELauncher : public CAttachedEquip
{
public:
    // 0x369d0: memberwise copy through CAttachedEquip(Other) plus
    // Projectile/m_RefireElapsed/Barrels[8].
    CELauncher(CELauncher const& other);
    virtual ~CELauncher();

    virtual bool Update(float dt, unsigned flags) override;
    virtual bool IsDisabled() const override;
    virtual bool Connect(char const* hpName) override;
    virtual void GetStatus(EquipStatus& outStatus) const override;
    // Virtuals introduced here, in retail's ??_7CELauncher@@6B@ slot order (listing
    // 0x0639cf74..0x0639cfa0). The last six are protected in retail (MAE/MBE).
    virtual FireResult Fire(Vector const& target);
    virtual void ConsumeFireResources();
    virtual void ComputeLaunchInfo(std::vector<ProjLaunchInfo>& out, Vector const& target) const;
    // Retail returns the product unrounded in ST0 (PowerNeedsMet subtracts it on the FPU).
    virtual double GetPowerDrawPerFire() const;
    virtual int GetAmmoCount() const;
    virtual bool AmmoNeedsMet() const;

    // retail: ComputeProjectilePosAndVelocity_OneBarrel
    void ComputeProjectilePosAndVelocityOneBarrel(Vector& pos, Vector& vel, int barrel,
                                                   Vector const& target) const;
    unsigned GetProjectilesPerFire() const;
    // ?GetBarrelInfo@CELauncher@@QBEPBUBarrel@1@I@Z -- Barrel is nested in CELauncher.
    // Listing barrel 0x34: hp instance, HardpointInfo 3x3 @ +0x04, pos @ +0x28.
    struct Barrel
    {
        int engineIndex;              // +0x00  -1 unused
        Matrix orient;                // +0x04
        Vector position;              // +0x28
    };

    Barrel const* GetBarrelInfo(unsigned index) const;
    Vector GetBarrelPosWS(unsigned barrel) const;
    Vector GetBarrelDirWS(unsigned barrel) const;
    Vector GetAvgBarrelPosWS() const;
    Vector GetAvgBarrelDirWS() const;
    static CELauncher* __cdecl Cast(CEquip* equip);  // retail: cast
    static CELauncher const* __cdecl Cast(CEquip const* equip);  // retail: cast
    // Listing 0x3fb90 (ICF-shared): return [this+0xc].
    Archetype::CLauncherArchetype const* LauncherArch() const;
    // Listing 0x369c0 (ICF-shared): return [this+0x4c], the loaded projectile archetype.
    Archetype::CProjectileArchetype const* ProjectileArch() const;

protected:
    // ??0CELauncher@@IAE@...: protected; only the concrete launchers construct one.
    CELauncher(unsigned typeBits, CEqObj* ownerObj, unsigned short equipID,
               Archetype::CLauncherArchetype const* arch, bool missionFlag);

    virtual void Disconnect() override;
    // retail: ComputeLaunchInfo_OneBarrel
    virtual void ComputeLaunchInfoOneBarrel(ProjLaunchInfo& out, int barrel,
                                             Vector const& target) const;
    virtual FireResult CanFire(Vector const& target) const;
    virtual bool PowerNeedsMet() const;
    virtual void DrawPower(int barrelCount);
    virtual void DrawAmmoFromCargo(int barrelCount);
    virtual bool RefireDelayElapsed() const;

public:
    Archetype::CEquipmentArchetype* m_Projectile; // +0x4c
    float m_RefireElapsed;                  // +0x50
    Barrel m_Barrels[8];                    // +0x54  8 * 0x34
};

static_assert(sizeof(CELauncher::Barrel) == 0x34, "CELauncher::Barrel sizeof 0x34");
static_assert(offsetof(CELauncher::Barrel, position) == 0x28, "CELauncher::Barrel+0x28");
static_assert(sizeof(CELauncher) == 0x1F4, "CELauncher sizeof 0x1F4");
static_assert(offsetof(CELauncher, m_Projectile) == 0x4c, "CELauncher+0x4c projectile");
static_assert(offsetof(CELauncher, m_RefireElapsed) == 0x50, "CELauncher+0x50 refire");
static_assert(offsetof(CELauncher, m_Barrels) == 0x54, "CELauncher+0x54 barrels");

// Listing CEGun operator_new(0x270). Type 0x80. Fire JMP CELauncher::Fire; CanFire adds cone.
// Seeker==2 lock: BaseWatcher at +0x250 (Watchable* = CSimple+0x9c), subid +0x258,
// lock elapsed +0x26c vs Munition::m_TimeToLock. ComputeLaunchInfo_OneBarrel 0x37870.
// Update 0x37120: turret aim + AnimDB::Add + lock timer on +0x26c.
class COMMON_API CEGun : public CELauncher
{
public:
    // Retail RTTI ".?AUJointChannel@CEGun@@" (COL .rdata:063a7c10, base list JointChannel,
    // AnimDB::VChannel), vftable .rdata:0639d200 = { Tick 06299130, GetId 062a66a0 }. One per
    // turret joint at CEGun+0x1f4 (yaw) / +0x210 (pitch). The default ctor is inlined into
    // CEGun's ctors (.text:06296f78..06296fd7) and LoseJoints (.text:06298192..062981d0).
    struct CJointChannel : public AnimDB::CVChannel  // retail: JointChannel
    {
        CJointChannel();

        // .text:06299130: slew Current toward Desired at Gun::m_TurnRate, push the angle into the
        // engine joint and read it back.
        virtual void Tick(float dt) override;
        // .text:062a66a0 (ICF-folded `MOV EAX,[this+8]; RET`): the joint's engine instance.
        virtual int GetID() const override;

        // FUN_06299080 (__thiscall, RET 8): bind to an engine joint instance.
        void Bind(CEGun* newOwner, long instance);

        CEGun* m_Owner;                     // +0x04
        int m_EngineIndex;                  // +0x08  -1 none
        // +0x0c: 1 = the joint has a limited range, so the angle delta is used as-is; cleared by
        // Bind when |min-max| >= 2pi (a full-rotation joint), which makes Tick wrap the delta
        // into (-pi, pi].
        unsigned char m_Limited;
        float m_Desired;                    // +0x10  aim angle written by Update
        float m_Current;                    // +0x14  engine joint angle (IEngine+0xcc read-back)
        // +0x18: Tick sets it when the read-back moved less than 1e-4 from the old Current
        // (.text:0629923f..06299261: |Current - ReadBack| FCOMP 1e-4, TEST AH,0x5 / JP taken to
        // the zero store when greater, equal or unordered), i.e. the joint has come to rest.
        unsigned char m_Settled;
    };

    CEGun(CEqObj* ownerObj, unsigned short equipID, Archetype::CGunArchetype const* arch,
          bool missionFlag);
    // 0x36d00.
    CEGun(CEGun const& other);
    virtual ~CEGun();

    virtual bool Update(float dt, unsigned flags) override;
    virtual bool Connect(char const* hpName) override;
    virtual FireResult Fire(Vector const& target) override;
    virtual void ConsumeFireResources() override;
    // 0x370e0: if IsActive() changes and Owner is a CShip, mark
    // CShip::m_GunStatsDirty (Owner+0x2c4) so get_gun_stats recomputes.
    virtual bool Activate(bool on) override;
    // 0x36ce0: Projectile->Seeker != 0 (Archetype::Munition+0x90).
    bool IsGuided() const;  // retail: is_guided
    bool SetTarget(CSimple* target, unsigned short subID);
    void GetTarget(CSimple*& outTarget, unsigned short& outSubID) const;
    void SetTargetPoint(Vector const& point);
    bool ComputeTgtLeadPosition(Vector& out) const;
    bool CanSeeTargetPoint(Vector const& point, float angle) const;
    bool CanSeeTargetObject(float angle) const;
    bool CanPointAt(Vector const& point, float angle) const;
    Vector GetTurretOrigin() const;
    bool IsJointInMotion() const;
    float GetMunitionRange() const;
    float GetSecondsTillLock() const;
    static bool __cdecl ComputeTimeToTgt(Vector const& relPos, Vector const& relVel, float speed,
                                         float& outTime);
    static CEGun* __cdecl Cast(CEquip* equip);  // retail: cast
    static CEGun const* __cdecl Cast(CEquip const* equip);  // retail: cast
    // Listing 0x3fb90 (ICF-shared): return [this+0xc].
    Archetype::CGunArchetype const* GunArch() const;
    // Listing 0x369c0 (ICF-shared): return [this+0x4c].
    Archetype::CMunitionArchetype const* MunitionArch() const;

protected:
    virtual void Disconnect() override;
    // retail: ComputeLaunchInfo_OneBarrel
    virtual void ComputeLaunchInfoOneBarrel(ProjLaunchInfo& out, int barrel,
                                             Vector const& target) const override;
    virtual FireResult CanFire(Vector const& target) const override;

    // ?GetTargetObjectPos@CEGun@@IBE_NAAVVector@@@Z (protected).
    bool GetTargetObjectPos(Vector& out) const;
    // Listing 0x38170 (?LoseJoints@CEGun@@IAEXXZ): drops both turret joints -- AnimDB::Rem
    // for a bound joint, then resets owner/instance/wrap/desired/current/in-motion.
    void LoseJoints();
    bool IsMovable() const;
    // 0x062980d0. Rediscovers Yaw/Pitch from GetRootIndex() (Connect()'s joint walk) and
    // always ends by recomputing m_TurretFrame. Its only reference in the listing is a data
    // table entry at 0x063b67ec, no CALL site.
    void LocateJoints();
    // 0x06297c70 (Ghidra's decompile is corrupt; see the .cpp).
    void ComputeTurretFrame();
    // .text:06297fc0 (?DecomposeJointMotion@CEGun@@IBEXABVVector@@AAM1@Z, ordinal 1349,
    // protected const). Expresses the world direction Dir in the frame
    // (connector orientation * m_TurretFrame) and returns its yaw atan2(x, -z) and pitch
    // atan2(y / hypot(x, z), 1).
    void DecomposeJointMotion(Vector const& dir, float& outYaw, float& outPitch) const;

public:

    CJointChannel m_Yaw;                     // +0x1f4
    CJointChannel m_Pitch;                   // +0x210
    Matrix m_TurretFrame;                   // +0x22c  world turret basis in connector-local space;
                                           // ctor identity, filled by ComputeTurretFrame()
    // +0x250: a BaseWatcher on the target CSimple's Watchable (CSimple+0x9c). SetTarget
    // (.text:06298243), the copy ctor (06296e74) and the dtor (062970b7) all go through
    // BaseWatcher::set_pointer, so ~Watchable clears it when the target dies.
    BaseWatcher m_LockWatcher;              // +0x250  watched = target CSimple + 0x9c
    unsigned short m_LockSubID;             // +0x258 (+0x25a: alignment padding, never written)
    Vector m_TargetPoint;                  // +0x25c  SetTargetPoint: world - origin
    float m_TargetPointAge;                 // +0x268  ctor 0x7f7fffff; SetTargetPoint zeros
    float m_LockElapsed;                    // +0x26c  ConsumeFireResources zeros

protected:
    // Retail `protected: static float const CEGun::TARGET_POINT_VALID_TIME`, exported as
    // ordinal 2046 from .rdata 0x0639cedc = 2.0f. m_TargetPointAge (+0x268) accumulates dt and
    // is FCOMP'd against this at 06297174, 06297439, 06298285 and 062985d3 -- i.e. a stored
    // target point goes stale after two seconds. The port already used the bare literal at
    // those sites; naming it here also restores the exported symbol other modules link to.
    static float const TARGET_POINT_VALID_TIME;
};

static_assert(sizeof(CEGun::CJointChannel) == 0x1C, "CEGun::CJointChannel sizeof 0x1C");
static_assert(offsetof(CEGun::CJointChannel, m_Owner) == 0x04, "CJointChannel+4 owner");
static_assert(offsetof(CEGun::CJointChannel, m_EngineIndex) == 0x08, "CJointChannel+8 instance");
static_assert(offsetof(CEGun::CJointChannel, m_Limited) == 0x0c, "CJointChannel+0xc limited");
static_assert(offsetof(CEGun::CJointChannel, m_Desired) == 0x10, "CJointChannel+0x10 desired");
static_assert(offsetof(CEGun::CJointChannel, m_Current) == 0x14, "CJointChannel+0x14 current");
static_assert(offsetof(CEGun::CJointChannel, m_Settled) == 0x18, "CJointChannel+0x18 settled");
static_assert(sizeof(CEGun) == 0x270, "CEGun sizeof 0x270");
static_assert(offsetof(CEGun, m_Yaw) == 0x1f4, "CEGun+0x1f4 yaw joint");
static_assert(offsetof(CEGun, m_Pitch) == 0x210, "CEGun+0x210 pitch joint");
static_assert(offsetof(CEGun, m_TurretFrame) == 0x22c, "CEGun+0x22c turret frame");
static_assert(offsetof(CEGun, m_LockWatcher) == 0x250, "CEGun+0x250 lock watcher");
static_assert(offsetof(CEGun, m_LockSubID) == 0x258, "CEGun+0x258 lock subid");
static_assert(offsetof(CEGun, m_TargetPoint) == 0x25c, "CEGun+0x25c target point");
static_assert(offsetof(CEGun, m_TargetPointAge) == 0x268, "CEGun+0x268 target age");
static_assert(offsetof(CEGun, m_LockElapsed) == 0x26c, "CEGun+0x26c lock elapsed");

class CEShield;

// Listing CEShieldGenerator operator_new(0x60). Type 0x200. CAttachedEquip + m_LinkedShield +0x4c.
class COMMON_API CEShieldGenerator : public CAttachedEquip
{
public:
    CEShieldGenerator(CEqObj* ownerObj, unsigned short equipID,
                      Archetype::CShieldGeneratorArchetype const* arch, bool missionFlag);
    // 0x3bc50: memberwise copy, then m_LinkedShield as a raw pointer (not re-linked: the
    // shield's generator list still points at the original, as in CEShield's copy ctor)
    // plus m_Opaque50Value/LastUpdateTime; the +0x54 gap is not copied.
    CEShieldGenerator(CEShieldGenerator const& other);
    virtual ~CEShieldGenerator();

    virtual bool IsFunctioning() const override;
    virtual bool Update(float dt, unsigned flags) override;
    virtual void Destroy() override;

    void LinkShield(CEShield* shield);
    bool IsLinked() const;
    // 0x3cf70. Inverse of LinkShield: if still linked, removes this
    // generator from the CEShield's generator list, then clears m_LinkedShield.
    void UnLinkShield();
    static CEShieldGenerator* __cdecl Cast(CEquip* equip);  // retail: cast
    static CEShieldGenerator const* __cdecl Cast(CEquip const* equip);  // retail: cast
    // Listing 0x3fb90 (ICF-shared): return [this+0xc].
    Archetype::CShieldGeneratorArchetype const* ShieldGenArch() const;

    CEShield* m_LinkedShield;            // +0x4c
    float m_Opaque50Value;               // +0x50: zeroed at construction, never read in retail
    double m_LastUpdateTime;             // +0x58: Timing::GetGlobalTime() snapshot; Update()
                                        // computes its OWN Dt from (Now - LastUpdateTime)
                                        // instead of trusting the Dt parameter it's passed.
};

static_assert(sizeof(CEShieldGenerator) == 0x60, "CEShieldGenerator sizeof 0x60");
static_assert(offsetof(CEShieldGenerator, m_LinkedShield) == 0x4c, "CEShieldGenerator+0x4c");
static_assert(offsetof(CEShieldGenerator, m_Opaque50Value) == 0x50, "CEShieldGenerator+0x50");
static_assert(offsetof(CEShieldGenerator, m_LastUpdateTime) == 0x58, "CEShieldGenerator+0x58");

// Listing CEShield operator_new(0x88). Type 0x100. Built in link_shields, not alloc_equip.
// Base is CAttachedEquip: the ctor (0x3bd70) calls CAttachedEquip::CAttachedEquip, the copy
// ctor (0x3ba70) stamps the CEquip/CExternalEquip/CAttachedEquip tables in turn, and the
// dtor and Update/Connect/Disconnect call the CAttachedEquip versions. Vtable .rdata
// 0x0639d50c; its +0x44 slot is CEquip::GetRelativeHealth.
//
// CEShieldIntruderChecker: RTTI .?AVCEShieldIntruderChecker@@ (COL .rdata:063a7dc0, bases
// itself + PhySys::CObjectCB), vftable .rdata:0639d6a8 with two slots. Not exported. Retail
// code only ever destroys one (the vptr store at 0629bf7e/0629c160 is the inlined destructor
// in ~CEShield/CEShield::Destroy); no constructor or other writer of CEShield+0x80 exists in
// Common.dll (the ctor zeroes it, the copy ctor copies it), so the checker is never created
// in retail and every path below is dead there. Ported 1:1 anyway.
class CEShieldIntruderChecker : public PhySys::CObjectCB
{
public:
    // .text:0629cd10: INC [this+0xc] (an intruder entered the phantom).
    virtual void Added(CObject* obj) override;
    // .text:0629cd20: DEC [this+0xc] (an intruder left it).
    virtual void Deleted(CObject* obj) override;
    // FUN_0629cb70 (thiscall, RET 4): (re)build the phantom on the shield's geometry.
    void Attach(CEShield* shield);

    unsigned m_Field04;   // +0x04  no instruction in common.dll reads or writes it (class never built)
    void* m_Phantom;      // +0x08  PhySys phantom handle
    int m_IntruderCount;  // +0x0c  -1 while torn down, 0 after Attach, +1/-1 per intruder
};

static_assert(sizeof(CEShieldIntruderChecker) == 0x10, "CEShieldIntruderChecker 0x10");

class COMMON_API CEShield : public CAttachedEquip
{
public:
    CEShield(CEqObj* ownerObj, unsigned short equipID, Archetype::CShieldArchetype const* arch,
             bool missionFlag);
    // 0x3ba70. Memberwise copy, base level first.
    CEShield(CEShield const& other);
    virtual ~CEShield();

    virtual bool GetEquipDesc(EquipDesc& desc) const;
    // 0x3bfe0: IsActive() && !IsDisabled() && !IsDestroyed() && m_Online.
    virtual bool IsFunctioning() const override;
    // 0x3c020. If not currently functioning but active and CanActivate() holds,
    // fires INotify::SHIELD_CAN_REACTIVATE and brings the shield back online via
    // Activate_Internal(true), then forwards to CAttachedEquip::Update.
    virtual bool Update(float dt, unsigned flags) override;
    virtual void Destroy() override;
    // 0x3c190. CEquip::Activate(bOn) first; if now active, tries
    // CanActivate()/Activate_Internal(true); if now inactive and still online, deactivates via
    // Activate_Internal(false).
    virtual bool Activate(bool on) override;
    // 0x3c2d0. Clamps to m_MaxHitPoints, sets m_CurrentHitPoints, then either fires
    // SHIELD_WENT_OFFLINE + Activate_Internal(false) (a functioning shield's relative health
    // dropped to/below m_OfflineThreshold; also arms the m_OfflineEndTime cooldown) or
    // SHIELD_CAN_REACTIVATE + Activate_Internal(true) (an inactive-but-active shield recovered
    // above m_OfflineThreshold) -- the same online/offline pattern as Update/Activate.
    virtual void SetHitPoints(float hit) override;
    // Returns m_CurrentHitPoints (COMDAT-folded with CEEngine::GetCruiseChargeTimeElapsed).
    virtual float GetHitPoints() const override;
    // 0x3c470. CAttachedEquip::Connect(), then flag_part_as_shield on the owner's part for
    // the root instance, sync the Attachment's collisions to m_Online, and publish the
    // shield's physical sphere as the root instance's engine extent
    // (IEngine::SetInstanceExtent; Ghidra's unaff_EBX there is the Radius local).
    virtual bool Connect(char const* hpName) override;
    // Listing 0x3ba00 (ICF-shared "xor al,al; ret"): a shield is never lootable.
    virtual bool IsLootable() const override;
    // Listing 0x8d730 (ICF-shared bare "ret 4"): a shield ignores sub-object fate.
    virtual void SetFate(DamageEntry::SubObjFate fateValue) override;
    static CEShield* __cdecl Cast(CEquip* equip);  // retail: cast
    static CEShield const* __cdecl Cast(CEquip const* equip);  // retail: cast
    virtual float GetMaxHitPoints() const override;
    float GetOfflineThreshold() const;
    float GetOfflineRebuildTime() const;  // 0x3ba50
    Archetype::CShieldGeneratorArchetype const* ShieldGenArch() const;  // 0x3ba60
    // Listing 0x3fb90 (ICF-shared): return [this+0xc].
    Archetype::CShieldArchetype const* ShieldArch() const;
    // 0x3c9b0: average, over Gens, of WeaponModDBGetShieldMod(WeaponType.Id,
    // Gen->Arch->m_ShieldType.Id) -- see common_fuses.h. Defaults to 1.0 with no generators.
    // Returns double: retail leaves the average unrounded in ST0 (.text:0629ca29 FDIVR; RET).
    double GetWeaponModifier(IDString const& weaponType) const;

protected:
    // CEShieldGenerator::LinkShield/UnLinkShield/Destroy maintain the generator list through
    // the protected AddGen/RemGen below.
    friend class CEShieldGenerator;

    virtual void Disconnect() override;
    // ?AddGen@CEShield@@IAEXPAVCEShieldGenerator@@@Z / ?RemGen@... (protected).
    void AddGen(CEShieldGenerator* gen);
    void RemGen(CEShieldGenerator* gen);
    // 0x3ca50 (?CanActivate@CEShield@@IBE_NXZ). Out-of-line twin of the identical
    // condition inlined into the ctor/Update/Activate/SetHitPoints: not in the post-damage
    // cooldown window, relative health above m_OfflineThreshold, and (if ever allocated) the
    // intruder-checker phantom idle.
    bool CanActivate() const;
    // 0x3cad0 (?Activate_Internal@CEShield@@IAE_N_N@Z). Flips m_Online via
    // Attachment->EnableCollisions(bOn) + Notify(SHIELD_OFFLINE_STATE_CHANGED, &m_Online); a no-op
    // if m_Online already equals bOn. Warns (does not crash) when called with no Attachment.
    bool ActivateInternal(bool on);  // retail: Activate_Internal

public:
    // Listing 0x3c950: if the checker exists, Attach(this) and set its phantom's collision
    // state to !m_Online.
    void AttachIntruderChecker();
    // Listing 0x3c980: if the checker exists, count = -1, destroy its phantom, phantom = 0.
    void DestroyIntruderChecker();
    // 0x3caa0 (?ShieldBatteryBoost@CEShield@@QAEXM@Z). If m_MaxHitPoints > 0, clears
    // the post-damage cooldown window (m_OfflineEndTime = 0) and adds Amount to m_CurrentHitPoints
    // via SetHitPoints (vtable+0x40), re-running the online/offline check.
    void ShieldBatteryBoost(float amount);

    unsigned char m_Online;          // +0x4c (+0x4d..+0x4f: alignment)
    float m_CurrentHitPoints;         // +0x50 (CEShield::GetHitPoints() override)
    unsigned char m_Opaque54[4];      // +0x54 .. +0x57: gap, never touched
    double m_OfflineEndTime;          // +0x58, compared against Timing::GetGlobalTime()
    unsigned char m_MissionFlagCopy;  // +0x60: ctor's bMissionFlag argument, never read
    unsigned char m_Opaque61[3];
    std::vector<CEShieldGenerator*>* m_Gens; // +0x64 heap; retail VC6 vector at +0x64
    unsigned char m_Opaque68[8];      // +0x68 .. +0x6f: rest of retail's inline vector block
    // AddGen (0x3c5e0): the linked generator with the highest
    // Arch->Toughness (Archetype::AttachedEquipment+0x84). Retail stores the WINNING
    // GENERATOR'S ARCHETYPE pointer here, not the CEShieldGenerator* itself.
    Archetype::CShieldGeneratorArchetype* m_DominantGenArch; // +0x70
    float m_OfflineThreshold;       // +0x74
    float m_OfflineRebuildTime;     // +0x78
    float m_MaxHitPoints;           // +0x7c
    // See CEShieldIntruderChecker above (never created by retail code).
    CEShieldIntruderChecker* m_IntruderChecker; // +0x80
};

static_assert(sizeof(CEShield) == 0x88, "CEShield sizeof 0x88");
static_assert(offsetof(CEShield, m_Online) == 0x4c, "CEShield+0x4c online flag");
static_assert(offsetof(CEShield, m_CurrentHitPoints) == 0x50, "CEShield+0x50 hit points");
static_assert(offsetof(CEShield, m_OfflineEndTime) == 0x58, "CEShield+0x58 offline end time");
static_assert(offsetof(CEShield, m_MissionFlagCopy) == 0x60, "CEShield+0x60 mission flag copy");
static_assert(offsetof(CEShield, m_Gens) == 0x64, "CEShield+0x64 gens vector");
static_assert(offsetof(CEShield, m_DominantGenArch) == 0x70, "CEShield+0x70 dominant gen arch");
static_assert(offsetof(CEShield, m_OfflineThreshold) == 0x74, "CEShield+0x74 offline threshold");
static_assert(offsetof(CEShield, m_OfflineRebuildTime) == 0x78, "CEShield+0x78 offline rebuild");
static_assert(offsetof(CEShield, m_MaxHitPoints) == 0x7c, "CEShield+0x7c max hit points");
static_assert(offsetof(CEShield, m_IntruderChecker) == 0x80, "CEShield+0x80 intruder checker");

// Two bases, per retail's ??_7CEThruster@@6BCAttachedEquip@@@ (.rdata 0639d744) and
// ??_7CEThruster@@6BCPhysControllerEquip@@@ (.rdata 0639d710): the ctor (.text:0629d159-
// 0629d174) builds CAttachedEquip at +0 and CPhysControllerEquip at +0x4c (Controller(), then
// [+0x58 (retail +0x5c)] = 0), and stamps both tables at .text:0629d189/0629d18f.
class COMMON_API CEThruster : public CAttachedEquip, public CPhysControllerEquip
{
public:
    CEThruster(CEqObj* ownerObj, unsigned short equipID, Archetype::CThrusterArchetype const* arch,
               bool missionFlag);
    virtual ~CEThruster();

    float GetThrust() const;
    float GetPowerDraw() const;
    bool CouldThrust() const;

    virtual bool Activate(bool on) override;

    // Override the same-named virtuals of both bases (slots 19..21 of the CAttachedEquip table,
    // slots 7..9 of the CPhysControllerEquip one as this-0x4c thunks, .text:0629d410..).
    virtual bool EnableController() override;
    virtual bool DisableController() override;

    virtual bool IsControllerEnabled() const override;

protected:
    // .text:0629d2d0 (ordinal 2443, protected virtual; slot 4 of the CPhysControllerEquip
    // table at +0x4c). Clears m_CouldThrust; when functioning, drains Arch->m_PowerUsage * dt from
    // the ship's CShip::m_ThrustPower pool and pushes m_MaxThrust * dt along the owner's -Z, then sets
    // m_CouldThrust -- or, when the pool cannot cover it, fires Notify(NOT_ENOUGH_POWER, 0).
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

public:

    static CEThruster* __cdecl Cast(CEquip* equip);  // retail: cast
    static CEThruster const* __cdecl Cast(CEquip const* equip);  // retail: cast
    // Listing 0x3fb90 (ICF-shared): return [this+0xc].
    Archetype::CThrusterArchetype const* ThrusterArch() const;

    // +0x4c .. +0x5b: the CPhysControllerEquip base (m_ControllerEnabled at +0x58, retail
    // +0x5c), 4 bytes smaller than retail's.
    bool m_CouldThrust;                // +0x5c (retail +0x60)  zeroed by the ctor (.text:0629d185)
                                       // and by a failed Activate (.text:0629d263); read by
                                       // CouldThrust (.text:0629d2c0); +0x5d..+0x5f: alignment
};

static_assert(sizeof(CEThruster) == 0x60, "CEThruster sizeof 0x60 (retail 0x64)");

// CETractor::VerifyTarget return codes. Free enum (mangled W4TractorFailureCode@@); names are
// the port's, values from VerifyTarget's `return N` sites. AddTarget forwards the result and
// TractorArm::Update treats only 0 as a valid target.
enum TractorFailureCode
{
    TRACTOR_OK                = 0,
    TRACTOR_NO_CONTENTS        = 1,  // target CLoot* null or its contents unit count (+0xf0) is 0
    TRACTOR_OUT_OF_RANGE        = 2,  // beyond CETractor arch's range (+0xc -> Archetype::Tractor+0x70)
    TRACTOR_CARGO_FULL         = 3,  // CShip::get_cargo_hold_remaining() < contents archetype Volume
    TRACTOR_SHIELD_BATT_FULL    = 4,  // ammo type 0x1b: CShip::get_shield_battery_capacity_remaining() == 0
    TRACTOR_REPAIR_KIT_FULL     = 5,  // ammo type 0x1a: CShip::get_repair_kit_capacity_remaining() == 0
    TRACTOR_AMMO_FULL          = 6,  // ammo type 0x1f/0x20/0x21: CShip::get_ammo_capacity_remaining() == 0
};

struct CLoot;
class TractorArm;

// CETractor layout from its ctor (0x3e030) and copy ctor (0x3d9a0): +0x20..+0x4F is a
// Transform (identity diagonal at +0x20/+0x30/+0x40), and +0x50 a VC6 std::vector<TractorArm>
// (allocator byte +0x50, begin/end/capacity +0x54/+0x58/+0x5c, stride 0x24). AddTarget grows
// it through FUN_0629e840. The byte the ctor writes at +0x50 is the allocator copy, not a
// flag. No retail ABI: a modern std::vector.
class COMMON_API CETractor : public CInternalEquip
{
public:
    CETractor(CShip* ownerShip, unsigned short equipID, Archetype::CTractorArchetype const* arch,
              bool missionFlag);
    // 0x3d9a0. Retail inlines CInternalEquip(Other)'s field copy before copying
    // Transform/flag/arm array.
    CETractor(CETractor const& other);
    virtual ~CETractor();

    // 0x3e440.
    virtual bool Update(float dt, unsigned flags) override;

    float GetRange() const;
    // 0x3e240.
    int CountActiveArms() const;
    // 0x3e270.
    TractorFailureCode AddTarget(CLoot* target);
    // 0x3e3d0.
    void RemoveTarget(unsigned targetID);
    // 0x3e4a0.
    TractorFailureCode VerifyTarget(CLoot const* target) const;
    // 0x3e730. World-space position of the tractor beam's source
    // hardpoint (owner ship's world Transform composed with this equip's own m_HPXform).
    Vector GetSourcePos() const;
    // 0x3e7a0. Null if no arm currently holds a target with this id.
    TractorArm const* GetTractorArm(unsigned targetID) const;
    static CETractor* __cdecl Cast(CEquip* equip);  // retail: cast
    static CETractor const* __cdecl Cast(CEquip const* equip);  // retail: cast
    // Listing 0x3fb90 (ICF-shared): return [this+0xc].
    Archetype::CTractorArchetype const* TractorArch() const;
    // .text:0629d990 (ordinal 1687, ICF-folded with CAsteroidField::get_axis_rotations):
    // `LEA EAX,[this+0x50]; RET` -- the arm vector itself.
    std::vector<TractorArm> const& GetTractorArms() const { return m_Arms; }

protected:
    // 0x3e660. Line-of-sight range check only (no actual raycast) --
    // same range test as VerifyTarget's first check, against an arbitrary target position.
    bool CanSeeTarget(CLoot const* target) const;

    Transform m_HPXform;               // +0x20  beam source hardpoint, parent(ship)-space
    std::vector<TractorArm> m_Arms;    // +0x50  (TractorArm is completed right after CETractor)
    // The +0x50 offset check lives in the CETractor(CShip*, ...) ctor body in common_cetractor.cpp:
    // Arms is protected, and a member function added here only for the check would be exported
    // with the class (retail Common.dll exports no such member).
};

// TractorArm: one grab arm of a CETractor (tractor beam equipment), tracking a single CLoot
// pull in progress. Cluster: ctor(CETractor*) 0x3db80, copy-ctor 0x3d890, operator= 0x3d920,
// dtor 0x3dbd0, GetTarget 0x3d870, SetTarget 0x3ded0, TurnOff 0x3dea0, Update 0x3dc40,
// GetTipPos 0x3df10. Update/GetTipPos both compose the owner ship's world Transform with
// CETractor's m_HPXform through the 3DMathEngine's MulTransform (ResolveTractorSourceXform in
// common_cetractor.cpp); DAT_063fc22c is this cluster's cached Acquire3DMathEngine() slot.
class COMMON_API TractorArm
{
public:
    // From TractorArm::Update: 0 = off (no target, Update no-ops), 1 = the tip extending toward
    // the target, 2 = the tip on the target, Timer counting down before consumption.
    enum Mode { MODE_OFF = 0, MODE_REACHING = 1, MODE_HOLDING = 2 };

    explicit TractorArm(CETractor* ownerTractor);
    TractorArm(TractorArm const& other);
    TractorArm& operator=(TractorArm const& other);
    ~TractorArm();

    Mode GetMode() const { return (Mode)m_State; }
    // 0x0629d860 (ordinal 1778): on while State (+0x04) is anything but MODE_OFF.
    bool IsOn() const { return m_State != MODE_OFF; }
    // 0x0629d880 (ordinal 1577, ICF-folded with CECargo::GetContainer): the stored ErrorCode.
    TractorFailureCode GetErrorCode() const { return m_ErrorCode; }
    // 0x3d870: the watched Watchable* minus CSimple::m_SelfWatchable's offset (0x9c), as in
    // CGuided::get_target.
    CLoot* GetTarget() const;
    void SetTarget(CLoot* target);  // 0x3ded0
    void TurnOff();                 // 0x3dea0
    void Update(float dt);          // 0x3dc40
    Vector GetTipPos() const;       // 0x3df10

    CETractor* m_Owner;             // +0x00
    unsigned m_State;               // +0x04  Mode
    BaseWatcher m_TargetWatch;      // +0x08  watches Target's CSimple::m_SelfWatchable
    Vector m_PullOffset;            // +0x10  accumulated pull toward beam tip (State == MODE_REACHING)
    float m_Timer;                  // +0x1c  countdown after reaching the tip (State == MODE_HOLDING)
    TractorFailureCode m_ErrorCode; // +0x20

protected:
    // Retail `protected: static float const` exports (defined in common_tractorarm.cpp).
    // ACQUIRE_DELAY (ordinal 1174, 0x0639d80c = 1.0f) is moved into Timer (+0x1c) at 0629de02
    // when State becomes 2 -- the countdown before the towed CLoot is consumed.
    // GRAB_TOLERANCE_SQUARED (ordinal 1481, 0x0639d810 = 1.0f) has no reader in Common.dll.
    static float const ACQUIRE_DELAY;
    static float const GRAB_TOLERANCE_SQUARED;
};

static_assert(sizeof(TractorArm) == 0x24, "TractorArm sizeof 0x24");
static_assert(offsetof(TractorArm, m_TargetWatch) == 0x08, "TractorArm+0x08 target watcher");
static_assert(offsetof(TractorArm, m_PullOffset) == 0x10, "TractorArm+0x10 pull offset");
static_assert(offsetof(TractorArm, m_Timer) == 0x1c, "TractorArm+0x1c timer");
static_assert(offsetof(TractorArm, m_ErrorCode) == 0x20, "TractorArm+0x20 error code");

struct IObjDB;

// ScanList -- global scope in retail (UScanList@@, e.g. ?add@ScanList@@QAE_NPAUIObjRW@@@Z,
// ?get_scanlist@IObjInspectImpl@@UBEHAAPBUScanList@@I_N@Z). Layout from the ctor
// (.text:062c2610: 256 BaseWatchers of 8 bytes via the array-ctor helper FUN_06391ef0, then
// [+0x800] = 0, [+0x804] = 0x100) and every member below:
//   +0x000 BaseWatcher Entries[256], +0x800 int Count, +0x804 int Capacity. sizeof 0x808.
// Its only instance is CEScanner's own +0x24 member; IObjInspectImpl::get_scanlist hands out
// a pointer to it.
struct COMMON_API ScanList
{
    // ?add_in_range@ScanList@@QAEHABVVector@@MPAUIObjDB@@IPAUFilter@1@@Z -- a nested struct.
    // add_in_range calls slot 0 of it on every candidate (.text:062c27f8 / 062c28c9,
    // ECX = the filter, one pushed IObjRW*). CEScanner is the implementor
    // (??_7CEScanner@@6BFilter@ScanList@@@, slot 0 = ?add_obj@CEScanner@@MAE_NPAUIObjRW@@@Z).
    // Retail has no vftable of its own for it, so it is a pure interface.
    struct CFilter  // retail: Filter
    {
        virtual bool AddObj(IObjRW* obj) = 0;
    };

    ScanList();
    // ??0ScanList@@QAE@ABU0@@Z (.text:062948b0) and ??4ScanList@@QAEAAU0@ABU0@@Z
    // (.text:06294960): per-entry watcher copy, then Count and Capacity.
    ScanList(ScanList const& other);
    ScanList& operator=(ScanList const& other);

    bool Add(IObjRW* obj);  // retail: add
    void Remove(IObjRW* obj);  // retail: remove
    void Reset();  // retail: reset
    // retail: add_in_range
    int AddInRange(Vector const& pos, float range, IObjDB* db, unsigned typeMask, CFilter* filt);

    BaseWatcher m_Entries[256];   // +0x000 .. +0x7FF
    int m_Count;                  // +0x800
    int m_Capacity;               // +0x804  always 256 in practice (retail never resizes)
};

static_assert(offsetof(ScanList, m_Count) == 0x800, "ScanList+0x800 Count");
static_assert(offsetof(ScanList, m_Capacity) == 0x804, "ScanList+0x804 Capacity");
static_assert(sizeof(ScanList) == 0x808, "ScanList sizeof 0x808 (256 * sizeof(BaseWatcher) + 2 ints)");

// Listing CEScanner operator_new(0x840). Type 0x80000. Two bases, per retail's
// ??_7CEScanner@@6BCInternalEquip@@@ and ??_7CEScanner@@6BFilter@ScanList@@@ (.rdata 0639cac0):
// CInternalEquip at +0, the ScanList::Filter vptr at +0x20. Then the ScanList at +0x24, the
// mission byte at +0x82c, the cargo vector at +0x830 and the cached mask at +0x83c.
class COMMON_API CEScanner : public CInternalEquip, public ScanList::CFilter
{
public:
    CEScanner(CEqObj* ownerObj, unsigned short equipID, Archetype::CScannerArchetype const* arch,
              bool missionFlag);
    CEScanner(CEScanner const& other);
    virtual ~CEScanner();

    virtual bool Update(float dt, unsigned flags) override;

    void ScanForTypes(unsigned typeMask);  // retail: scan_for_types
    void ClearCache();  // retail: clear_cache
    float GetRadarRange() const;
    float GetCargoScanRange() const;

    // Values from ScanCargo (0x3f8c0): out of range returns 0, insufficient power 1.
    // Callers check only SCAN_COMPLETE.
    enum ScanResult
    {
        SCAN_TOO_FAR = 0,
        SCAN_NOT_ENOUGH_POWER = 1,
        SCAN_COMPLETE = 2,
        SCAN_NO_TARGET = 4
    };
    ScanResult ScanCargo(CEqObj* target);

    Archetype::CScannerArchetype const* ScannerArch() const;
    static CEScanner* __cdecl Cast(CEquip* equip);  // retail: cast
    static CEScanner const* __cdecl Cast(CEquip const* equip);  // retail: cast

protected:
    // ?add_obj@CEScanner@@MAE_NPAUIObjRW@@@Z -- protected virtual, slot 0 of the
    // ScanList::Filter table (.text:0629f7c0).
    virtual bool AddObj(IObjRW* obj) override;  // retail: add_obj

public:
    // +0x20: the ScanList::Filter vptr.
    ScanList m_Scans;                   // +0x24 .. +0x82B
    unsigned char m_MissionFlag;       // +0x82c (+0x82d..+0x82f: alignment)
    // VC6 std::vector<EquipDesc> for cargo scan results (3 pointers, matches EquipDescVector layout).
    EquipDesc* m_CargoVecBegin;         // +0x830
    EquipDesc* m_CargoVecEnd;           // +0x834
    EquipDesc* m_CargoVecCapacityEnd;   // +0x838
    unsigned m_CachedTypeMask;          // +0x83c
};

static_assert(sizeof(CEScanner) == 0x840, "CEScanner sizeof 0x840");

class COMMON_API CEArmor : public CInternalEquip
{
public:
    CEArmor(CEqObj* ownerObj, unsigned short equipID, Archetype::CArmorArchetype const* arch,
            bool missionFlag);
    // 0x350b0: adds no fields -- plain CInternalEquip(Other).
    CEArmor(CEArmor const& other);
    virtual ~CEArmor();
    Archetype::CArmorArchetype const* ArmorArch() const;
    static CEArmor* __cdecl Cast(CEquip* equip);  // retail: cast
    static CEArmor const* __cdecl Cast(CEquip const* equip);  // retail: cast
};

static_assert(sizeof(CEArmor) == 0x20, "CEArmor sizeof 0x20");

class COMMON_API CECargoPod : public CAttachedEquip
{
public:
    CECargoPod(CEqObj* ownerObj, unsigned short equipID, Archetype::CCargoPodArchetype const* arch,
               bool missionFlag);
    // 0x35270: memberwise copy through CAttachedEquip(Other) plus Cargo.
    CECargoPod(CECargoPod const& other);
    virtual ~CECargoPod();

    // 0x35980. Links the two objects: Cargo = Pod, and Pod->CargoPod = this.
    void FillPod(CECargo* cargo);
    // 0x35990. Inverse of FillPod: if still linked, clears the CECargo's
    // CargoPod back-pointer to null, then clears this->Cargo to null.
    void EmptyPod();

    // 0x35950. A cargo pod is lootable iff it holds a CECargo with a non-zero stack count.
    virtual bool IsLootable() const override;
    // Listing 0x35970: a bare JMP to CExternalEquip::Destroy.
    virtual void Destroy() override;
    // Listing 0x369c0 (ICF-shared): return [this+0x4c], the cargo stack in the pod.
    CECargo const* GetContents() const;

    // 0x359a0.
    static CECargoPod* __cdecl Cast(CEquip* equip);  // retail: cast
    static CECargoPod const* __cdecl Cast(CEquip const* equip);  // retail: cast

    CECargo* m_Cargo;                   // +0x4c
};

static_assert(sizeof(CECargoPod) == 0x50, "CECargoPod sizeof 0x50");
static_assert(offsetof(CECargoPod, m_Cargo) == 0x4c, "CECargoPod+0x4c cargo");

class COMMON_API CEMineDropper : public CELauncher
{
public:
    CEMineDropper(CEqObj* ownerObj, unsigned short equipID, Archetype::CMineDropperArchetype const* arch,
                  bool missionFlag);
    // 0x36af0: adds no fields -- plain CELauncher(Other).
    CEMineDropper(CEMineDropper const& other);
    virtual ~CEMineDropper();
    static CEMineDropper* __cdecl Cast(CEquip* equip);  // retail: cast
    static CEMineDropper const* __cdecl Cast(CEquip const* equip);  // retail: cast
    // Listing 0x3fb90 / 0x369c0 (ICF-shared, non-const in retail): [this+0xc] / [this+0x4c].
    Archetype::CMineDropperArchetype const* MineDropperArch();
    Archetype::CMineArchetype const* MineArch();

protected:
    // 0x3a270: CELauncher::CanFire, then FIRE_CRUISE when it said FIRE_OK but the owner is a
    // CShip in cruise -- mines can't be dropped while cruising.
    virtual FireResult CanFire(Vector const& target) const override;
};

static_assert(sizeof(CEMineDropper) == 500, "CEMineDropper sizeof 500");

class COMMON_API CECounterMeasureDropper : public CELauncher
{
public:
    CECounterMeasureDropper(CEqObj* ownerObj, unsigned short equipID,
                            Archetype::CCounterMeasureDropperArchetype const* arch, bool missionFlag);
    CECounterMeasureDropper(CECounterMeasureDropper const& other);
    virtual ~CECounterMeasureDropper();

    // 0x3a320. If functioning, flag 0x20 isn't set on Flags, and
    // this launcher's archetype m_AIRangeSq (already squared on read) is positive: scans the
    // owning ship's own CEScanner (Owner->m_EquipManager.FindFirst(EQUIP_TYPE_SCANNER)) tracked-
    // contact list for a same-owner missile/projectile within m_AIRangeSq of this equip's own
    // GetCenterOfMass(), and fires Notify(INotify::INCOMING_MISSILE_DETECTED, nullptr) on the first hit -- see
    // the .cpp for the full IObjRW vtable-slot trace. Then the shared CELauncher::Update
    // epilogue (m_RefireElapsed accumulate + CAttachedEquip::Update).
    virtual bool Update(float dt, unsigned flags) override;

    // 0x3a4a0.
    static CECounterMeasureDropper* __cdecl Cast(CEquip* equip);  // retail: cast
    static CECounterMeasureDropper const* __cdecl Cast(CEquip const* equip);  // retail: cast
    // Listing 0x3fb90 / 0x369c0 (ICF-shared, non-const in retail): [this+0xc] / [this+0x4c].
    Archetype::CCounterMeasureDropperArchetype const* CounterMeasureDropperArch();
    Archetype::CCounterMeasureArchetype const* CounterMeasureArch();
};

static_assert(sizeof(CECounterMeasureDropper) == 500, "CECounterMeasureDropper sizeof 500");

class COMMON_API CELightEquip : public CExternalEquip
{
public:
    CELightEquip(CEqObj* ownerObj, unsigned short equipID, Archetype::CLightArchetype const* arch,
                 bool missionFlag);
    // 0x329b0. Same copy shape as CExternalEquip's (adds no fields).
    CELightEquip(CELightEquip const& other);
    virtual ~CELightEquip();

    // 0x3f270.
    static CELightEquip* __cdecl Cast(CEquip* equip);  // retail: cast
    static CELightEquip const* __cdecl Cast(CEquip const* equip);  // retail: cast
    // Listing 0x3fb90 (ICF-shared): return [this+0xc].
    Archetype::CLightArchetype const* LightArch() const;
    // Listing 0x3f110 (shared with CEAttachedFX): when connected and this light's connector
    // descends from the destroyed group's instance, disconnect and notify.
    virtual void NotifyArchGroupDestroyed(unsigned short subObjID) override;
};

static_assert(sizeof(CELightEquip) == 0x28, "CELightEquip sizeof 0x28");

class COMMON_API CEAttachedFX : public CExternalEquip
{
public:
    CEAttachedFX(CEqObj* ownerObj, unsigned short equipID,
                 Archetype::CAttachedFXEquipArchetype const* arch, bool missionFlag);
    // 0x328f0. Same copy shape as CExternalEquip's (adds no fields).
    CEAttachedFX(CEAttachedFX const& other);
    virtual ~CEAttachedFX();

    static CEAttachedFX* __cdecl Cast(CEquip* equip);  // retail: cast
    static CEAttachedFX const* __cdecl Cast(CEquip const* equip);  // retail: cast
    // Listing 0x3fb90 (ICF-shared): return [this+0xc].
    Archetype::CAttachedFXEquipArchetype const* FXArch() const;
    // Listing 0x3f110 (shared with CELightEquip); see CELightEquip::NotifyArchGroupDestroyed.
    virtual void NotifyArchGroupDestroyed(unsigned short subObjID) override;
};

static_assert(sizeof(CEAttachedFX) == 0x28, "CEAttachedFX sizeof 0x28");

// CEInternalFX — internal FX equip (asteroid-field ambient effects). Type bit 0x400000,
// inside CInternalEquip::cast's mask. Base is CInternalEquip: the vftable's GetEquipDesc slot
// is CInternalEquip::GetEquipDesc; the ctors and dtor inline CInternalEquip's trivial bodies.
class COMMON_API CEInternalFX : public CInternalEquip
{
public:
    CEInternalFX(CEqObj* ownerObj, unsigned short equipID,
                 Archetype::CInternalFXEquipArchetype const* arch, bool missionFlag);
    // 0x34ff0. CInternalEquip(Other) plus this class's vtable.
    CEInternalFX(CEInternalFX const& other);
    virtual ~CEInternalFX();
    // Listing 0x3fe70. Releases Anim (AnimDB::Rem + AnimScriptRef::Release, same as the
    // dtor) before chaining to the non-virtual CEquip::Destroy().
    virtual void Destroy();

    // 0x3fec0.
    static CEInternalFX* __cdecl Cast(CEquip* equip);  // retail: cast
    static CEInternalFX const* __cdecl Cast(CEquip const* equip);  // retail: cast
    // Listing 0x3fb90 (ICF-shared): return [this+0xc].
    Archetype::CInternalFXEquipArchetype const* InternalFXArch() const;

    AnimScriptRef m_Anim; // +0x20  ambient FX playback handle, -1 = none (AnimScriptRef above)
};

static_assert(sizeof(CEInternalFX) == 0x24, "CEInternalFX sizeof 0x24");

// ShipGunStats is declared once, in common_cobject.h (beside CShip::get_gun_stats).
// The retail "engine object" wrapper (ctor 0xa98a0, sizeof 0x4c) is EngineObject in
// common_cobject.h.

#include "common_actions.h"

// CSteering — ship steering controller (pitch/yaw/roll torques) (0x5b5e0)
class COMMON_API CSteering : public CPhysControllerEquip
{
public:
    CSteering();
    CSteering(CSteering const& other);
    virtual ~CSteering();
    CSteering& operator=(CSteering const& other);

    virtual bool EnableController() override;

    bool Activate(bool on);
    bool IsActive() const;
    // .text:062bb610: the product is left unrounded in ST0 and every retail caller (CShip,
    // 062b3d25..062b4717) FDIVs it directly, hence double.
    double GetAxisSteeringTorque(unsigned axis, float factor) const;
    Vector const& GetAxisThrottle() const;
    void SetAxisThrottle(Vector const& throttle);
    void SetOwner(CShip* ship);

protected:
    // .text:062bb7c0 (ordinal 2446, protected virtual, slot 4). When IsControllerEnabled(),
    // bActive and m_AxisThrottle is non-zero: the throttle is taken into the ship's frame
    // (CI3DMathEngine::InverseRotate), scaled per axis by Archetype::Ship::SteeringTorque{X,Y,Z},
    // rotated back out (CI3DMathEngine::Rotate) and applied with PhySys::Controller::rotate.
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

    // ?AXIS_CHANGE_THRESHOLD@CSteering@@1MB: protected static.
    static float const AXIS_CHANGE_THRESHOLD;

public:
    CShip* m_OwnerShip;        // +0x10 (retail +0x14)
    bool m_Active;            // +0x14 (retail +0x18)  (+0x15..+0x17 alignment padding, never
                              // written)
    Vector m_AxisThrottle;     // +0x18 (retail +0x1c)
};

static_assert(offsetof(CSteering, m_OwnerShip) == 0x10, "CSteering+0x10");
static_assert(sizeof(CSteering) == 0x24, "CSteering sizeof 0x24 (retail 0x28)");
static_assert(offsetof(CSteering, m_Active) == 0x14, "CSteering+0x14");
static_assert(offsetof(CSteering, m_AxisThrottle) == 0x18, "CSteering+0x18");

// CNudgeEngine — lightweight controller that applies a nudge vector to a ship (0x5b7e0)
class COMMON_API CNudgeEngine : public CPhysControllerEquip
{
public:
    CNudgeEngine();
    CNudgeEngine(CNudgeEngine const& other);
    virtual ~CNudgeEngine();
    CNudgeEngine& operator=(CNudgeEngine const& other);

    virtual bool EnableController() override;

    bool Activate(bool on);
    bool IsActive() const;
    Vector GetNudgeVec() const;
    void SetNudgeVec(Vector const& vec);
    void SetOwner(CShip* ship);

protected:
    // .text:062ad340 (ordinal 2444, protected virtual, slot 4). When IsControllerEnabled(),
    // bActive and m_CurrentNudge is non-zero (length squared compared with 0.0, not with
    // NUDGE_CHANGE_THRESHOLD): the nudge is rotated into world space (CI3DMathEngine::Rotate by
    // the ship's transform), scaled by Archetype::Ship::m_NudgeForce and pushed.
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

    // ?NUDGE_CHANGE_THRESHOLD@CNudgeEngine@@1MB: protected static.
    static float const NUDGE_CHANGE_THRESHOLD;

public:
    CShip* m_OwnerShip;        // +0x10 (retail +0x14)
    bool m_Active;            // +0x14 (retail +0x18)  (+0x15..+0x17 alignment padding, never
                              // written)
    Vector m_CurrentNudge;     // +0x18 (retail +0x1c)
};

static_assert(offsetof(CNudgeEngine, m_OwnerShip) == 0x10, "CNudgeEngine+0x10");

static_assert(sizeof(CNudgeEngine) == 0x24, "CNudgeEngine sizeof 0x24 (retail 0x28)");
static_assert(offsetof(CNudgeEngine, m_Active) == 0x14, "CNudgeEngine+0x14");
static_assert(offsetof(CNudgeEngine, m_CurrentNudge) == 0x18, "CNudgeEngine+0x18");

// CStrafeEngine — strafe thruster controller (0x5b920)
class COMMON_API CStrafeEngine : public CPhysControllerEquip
{
public:
    CStrafeEngine();
    CStrafeEngine(CStrafeEngine const& other);
    virtual ~CStrafeEngine();
    CStrafeEngine& operator=(CStrafeEngine const& other);

    virtual bool EnableController() override;

    StrafeDir GetStrafe() const;
    void SetStrafe(StrafeDir dir);
    void SetOwner(CShip* ship);

protected:
    // .text:062bb960 (ordinal 2447, protected virtual, slot 4). While m_CurrentStrafe is set:
    // drains Archetype::Ship::m_StrafePowerUsage * dt from CShip::m_ThrustPower (or, when the pool
    // cannot cover it, drops m_CurrentStrafe to STRAFE_NONE) and pushes m_StrafeForce along -/+ the
    // ship's X column (Left/Right) or +/- its Y column (Up/Down).
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

public:
    CShip* m_OwnerShip;        // +0x10 (retail +0x14)
    StrafeDir m_CurrentStrafe; // +0x14 (retail +0x18)
};

static_assert(offsetof(CStrafeEngine, m_OwnerShip) == 0x10, "CStrafeEngine+0x10");

static_assert(sizeof(CStrafeEngine) == 0x18, "CStrafeEngine sizeof 0x18 (retail 0x1c)");
static_assert(offsetof(CStrafeEngine, m_CurrentStrafe) == 0x14, "CStrafeEngine+0x14");


// CETradeLaneEquip — tradelane jump equipment attached internally to ships.
// Type bit 0x800000. Inherits CInternalEquip layout. No extra fields beyond base.
class COMMON_API CETradeLaneEquip : public CInternalEquip
{
public:
    CETradeLaneEquip(CEqObj* ownerObj, unsigned short equipID,
                     Archetype::CTradeLaneEquipArchetype const* arch, bool missionFlag);
    // 0x34f40. CInternalEquip(Other) plus this class's vtable.
    CETradeLaneEquip(CETradeLaneEquip const& other);
    virtual ~CETradeLaneEquip();

    static CETradeLaneEquip* __cdecl Cast(CEquip* equip);  // retail: cast
    static CETradeLaneEquip const* __cdecl Cast(CEquip const* equip);  // retail: cast

    Archetype::CTradeLaneEquipArchetype const* TradeLaneArch() const;
};

static_assert(sizeof(CETradeLaneEquip) == 0x20, "CETradeLaneEquip sizeof 0x20");

// CERepairDroid — repair-droid internal equip. Type bit 0x200000, inside
// CInternalEquip::cast's mask. Base is CInternalEquip: the vftable's GetEquipDesc slot is
// CInternalEquip::GetEquipDesc; the ctor (0x3fbc0) and dtor inline CInternalEquip's trivial
// bodies, so they appear to call CEquip directly.
class COMMON_API CERepairDroid : public CInternalEquip
{
public:
    CERepairDroid(CEqObj* ownerObj, unsigned short equipID,
                  Archetype::CRepairDroidArchetype const* arch, bool missionFlag);
    // 0x34e00. CInternalEquip(Other) plus this class's vtable.
    CERepairDroid(CERepairDroid const& other);
    virtual ~CERepairDroid();
    virtual float GetHitPoints() const;
    // 0x3fc50. Stores Hit; at or below 0.0f calls Activate(false) through vtable+0x30.
    virtual void SetHitPoints(float hit);

    // 0x3fc80.
    static CERepairDroid* __cdecl Cast(CEquip* equip);  // retail: cast
    static CERepairDroid const* __cdecl Cast(CEquip const* equip);  // retail: cast
    // Listing 0x3fb90 (ICF-shared): return [this+0xc].
    Archetype::CRepairDroidArchetype const* RepairDroidArch() const;

    float m_HitPts; // +0x20
};

static_assert(sizeof(CERepairDroid) == 0x24, "CERepairDroid sizeof 0x24");

class COMMON_API CECloakingDevice : public CAttachedEquip
{
public:
    CECloakingDevice(CEqObj* ownerObj, unsigned short equipID,
                     Archetype::CCloakingDeviceArchetype const* arch, bool missionFlag);
    // 0x32fb0. Memberwise copy, base level first.
    CECloakingDevice(CECloakingDevice const& other);
    virtual ~CECloakingDevice();

    virtual bool Update(float dt, unsigned flags) override;
    virtual bool Activate(bool active) override;
    // Returns double: retail leaves the fraction unrounded in ST0 (.text:0629461c / 0629464c).
    double CloakPercent() const;  // retail: cloak_percent
    static CECloakingDevice* __cdecl Cast(CEquip* equip);  // retail: cast
    static CECloakingDevice const* __cdecl Cast(CEquip const* equip);  // retail: cast
    // Listing 0x3fb90 (ICF-shared): return [this+0xc].
    Archetype::CCloakingDeviceArchetype const* CloakArch() const;

    // 0x34520-0x347e0: a 2-state cross-fade engine. m_FadeTarget is
    // the state (0/1) Activate()'s most recent call is driving toward; m_BaselineState is the
    // last state the fade fully reached (== m_FadeTarget once the transition completes). While
    // they differ, a fade is in progress and cloak_percent()/Update() derive the 0..1 fraction
    // from m_CloakTimer against the archetype's m_CloakInTime (m_FadeTarget == 0 branch) or
    // m_CloakOutTime (m_FadeTarget != 0 branch). The meaning of state 0 vs 1 relative to
    // CEquip::bActive is not established beyond the branch structure.
    float m_CloakTimer;                 // +0x4c  elapsed time in the current fade
    unsigned char m_FadeTarget;         // +0x50  state Activate() is currently driving toward
    unsigned char m_BaselineState;      // +0x51  last state the fade fully settled at (+0x52/+0x53: alignment)
};

static_assert(sizeof(CECloakingDevice) == 0x54, "CECloakingDevice sizeof 0x54");
static_assert(offsetof(CECloakingDevice, m_CloakTimer) == 0x4c, "CECloakingDevice+0x4c timer");
static_assert(offsetof(CECloakingDevice, m_FadeTarget) == 0x50, "CECloakingDevice+0x50 state");
static_assert(offsetof(CECloakingDevice, m_BaselineState) == 0x51, "CECloakingDevice+0x51 target");
