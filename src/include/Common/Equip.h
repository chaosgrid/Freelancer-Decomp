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

#include "Exports.h"

// CEquip / CEquipManager — CEqObj::init / CShip::init slice.
// Layout: CEquip 0x20, CExternalEquip 0x28, CEquipManager 0x20 at CEqObj+0xe4,
// CECargo 0x2c, CEPower 0x20, CEEngine 0x58, CELauncher 0x1F4, CEGun 0x270,
// CEShieldGenerator 0x60, CEShield 0x88. Lists are heap std::list, not VC6 dummy nodes.
// See docs/re/common_physys.md.

#include "AnimDB.h"   // AnimDB::VChannel (CEGun::JointChannel's base)
#include "Archetype.h"
#include "Goods.h"
#include "CmnMisc.h"     // DamageEntry::SubObjFate (CAttachedEquip::SetFate)
#include "PhySys.h"
#include "PubAI.h"      // pub::AI::DirectiveCallback (CLaunchAction base)
#include "StrafeDir.h"  // StrafeDir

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

#include "Common/EngineEquip.h"

#include "Common/ELauncher.h"

#include "Common/EShield.h"

#include "Common/UtilityEquip.h"
