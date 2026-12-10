// Declarations of the equipment classes of Common.dll: CEquip, EquipManager and the internal and
// external equipment (cargo, power, engine, launcher, gun, shield, thruster, tractor, ...).
//
// The equipment a CEqObj and a CShip build when they are initialized. The equipment lists are
// heap std::list objects. See docs/re/common_physys.md.
//
// Retail: Common.dll, class CEquip and its subclasses.

#pragma once

#include "Exports.h"

#include "Archetype.h"
#include "EquipDesc.h"
#include "EquipmentArchetype.h"
#include "Hardpoint.h"
#include "DamageList.h"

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
struct EquipStatus;  // IObjInspect.h

// The original nests this enum inside a global IObject. Common.dll exports no IObject member, so
// whether IObjInspect derives from IObject is not known; only the scope the enum needs is
// declared.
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

// Spelled unqualified everywhere; the alias keeps the enum at IObject's scope, and the
// constants keep the enumerator names usable without the qualification.
typedef IObject::ThrustEquipType ThrustEquipType;
ThrustEquipType const THRUST_EQUIP_NORMAL = IObject::THRUST_EQUIP_NORMAL;
ThrustEquipType const THRUST_EQUIP_ENGINE = IObject::THRUST_EQUIP_ENGINE;
ThrustEquipType const THRUST_EQUIP_THRUSTER = IObject::THRUST_EQUIP_THRUSTER;
ThrustEquipType const THRUST_EQUIP_TRADELANE = IObject::THRUST_EQUIP_TRADELANE;
ThrustEquipType const THRUST_EQUIP_CRUISE = IObject::THRUST_EQUIP_CRUISE;

// FormationRtype (global, returned by CShip::AddFormationFollower) is declared once, in
// PubTypes.h.

// The bay state of a CShip (CShip::GetBayState). The enumerator names are read off the
// transitions in CShip::Update, OpenBay and CloseBay: OpenBay moves 0/1 -> 3 (or straight to 2
// without a bay animation), Update moves 3 -> 2 when the opening animation ends and 1 -> 0 when
// the closing one ends.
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
    EQUIP_TYPE_TRADE_LANE = 0x800000,   // CETradeLaneEquip
    EQUIP_TYPE_ARMOR = 0x1000000
};

// A DALib::g_Anim script handle (-1 = none) held as a member with a destructor: if Index is not
// -1, stops the playback, destroys the script and sets Index to -1; no AnimDB::Rem. Owners:
// CEInternalFX (whose dtor and Destroy also release it before CEquip::Destroy), CShip, CSolar
// and the values of CSolar's script list. Copies copy the handle. Release() is that body, for
// an owner that releases the handle before its own destruction.
struct AnimScriptRef
{
    int Index;

    AnimScriptRef()
        : Index(-1)
    {
    }
    AnimScriptRef(AnimScriptRef const& other) = default;
    AnimScriptRef& operator=(AnimScriptRef const&) = delete;
    ~AnimScriptRef();

    void Release();
};

// ============================================================================
// INotify — equipment/object notification listener interface
// ============================================================================
// Common.dll has no concrete implementation; it is an opaque listener type here
// (CEquip::ConnectServerEquip/ConnectClientEquip/NotifyDisconnecting/Notify). CEqObj has its
// own INotify* with its own connect, disconnect and notify.
//
// CEqObj::Notify overrides Notify, and every CEquip::Notify call dispatches through it. There is
// no virtual destructor (nothing deletes through an INotify*).
struct INotify
{
    // The event codes sent through CEquip::Notify and CEqObj::Notify. Names follow the sending
    // site; the numbering is not contiguous or CEquip-specific.
    enum Event
    {
        // CEqObj::UpdateDockingAnimations: a docking animation reached an end; param = unsigned
        // char* (1 = back at the start, 0 = at the end).
        DOCK_ANIM_ENDED             = 0x0,
        // CSolar::Update gate animation: param = &int sub-code, 0 the gate opens, 2 it closes and
        // fires, 3 it is removed.
        SOLAR_GATE_STATE_CHANGED     = 0x1,
        // CShip::OpenBay / CloseBay: param = unsigned char* (1 = opening).
        BAY_STATE_CHANGED           = 0x2,
        // CEqObj damage list of cause LOOT_DECAY, non-cargo equipment: param = the SubObjID; the
        // client plays "weapon_expired".
        EQUIP_EXPIRED              = 0x3,
        // The same for a cargo stack; the client plays "cargo_expired".
        CARGO_EXPIRED              = 0x4,
        // CAttachedEquip::Disconnect, fate 2 (debris) with a debris object: param = the
        // CAttachedEquip*.
        EQUIP_SEPARATED            = 0x5,
        // CAttachedEquip::Disconnect, a fate other than 1/2: param = the CAttachedEquip*.
        EQUIP_DETACHED_IN_PLACE      = 0x6,
        // ArchGroup::Destroy, fate SEPARATED with a debris object: param = the ArchGroup*.
        ARCH_GROUP_SEPARATED        = 0x7,
        // ArchGroup::Destroy, fate DISAPPEAR, LOOT or FUSE_LOOT: param = the ArchGroup*.
        ARCH_GROUP_DETACHED_IN_PLACE  = 0x8,
        // ArchGroup::SetHitPoints, a positive decrease: param = the ArchGroup*.
        ARCH_GROUP_DAMAGED          = 0x9,
        // CEquip::Destroy: param = the equipment ID (unsigned short, zero-extended).
        EQUIP_DESTROYING           = 0xa,
        // CEquip::Activate(true) on a 0->1 edge: param = nullptr.
        EQUIP_ACTIVATING           = 0xb,
        // CEquip::Activate(false) on a 1->0 edge: param = nullptr.
        EQUIP_DEACTIVATING         = 0xc,
        // CEEngine::NotifyArchGroupDestroyed: a nozzle arch group was destroyed; param = the
        // SubObjID.
        ARCH_GROUP_DESTROYED        = 0xd,
        // CEEngine::Update and CEEngine::EngageCruise, on each change of the cruise state;
        // param = &CruiseState.
        ENGINE_CRUISE_STATE_CHANGED  = 0xe,
        // CEThruster::Update: the power pool cannot cover the thrust draw; param = nullptr.
        NOT_ENOUGH_POWER            = 0xf,
        // CEShield::RemGen: the dominant generator archetype changed; param = nullptr.
        SHIELD_GENERATOR_SET_CHANGED = 0x10,
        // CEShield Activate/Update/SetHitPoints/RemGen: param = &(offline flag).
        SHIELD_OFFLINE_STATE_CHANGED = 0x11,
        // CEShield::SetHitPoints: the relative health dropped to or below m_OfflineThreshold
        // while functioning; param = nullptr.
        SHIELD_WENT_OFFLINE         = 0x12,
        // CEShield::Update/SetHitPoints: an inactive-but-active shield's relative health
        // recovered above m_OfflineThreshold; param = nullptr.
        SHIELD_CAN_REACTIVATE       = 0x13,
        // CETractor::AddTarget, the verify failed: param = &TractorFailureCode.
        TRACTOR_TARGET_REJECTED     = 0x14,
        // TractorArm::Update, a lost or invalid target: param = the TractorArm*.
        TRACTOR_ARM_FAILED          = 0x15,
        // TractorArm::Update, the tip reached the target: param = the TractorArm*.
        TRACTOR_ARM_REACHED_TARGET   = 0x17,
        // TractorArm::Update, the consume timer elapsed: param = the TractorArm*.
        TRACTOR_ARM_ACQUIRE_TIME_UP   = 0x18,
        // CECounterMeasureDropper::Update: a guided missile targeting the owner within AIRange;
        // param = nullptr. The server's and the client's dropper listeners fire the dropper on it.
        INCOMING_MISSILE_DETECTED   = 0x19,
    };

    virtual void Notify(Event code, void* param) = 0;
};

class COMMON_API CEquip
{
public:
    CEquip(unsigned typeBits, CEqObj* ownerObj, unsigned short equipID,
           Archetype::CEquipmentArchetype const* arch, bool missionFlag);
    virtual ~CEquip();

    // Class-scope allocation through msvcrt malloc/free. Every CE* object is created and freed
    // through these. noexcept: malloc returns null on failure, and a new-expression tests the
    // result for null before running the constructor.
    static void* operator new(size_t size) noexcept;
    static void operator delete(void* block);

    // The original exports no copy assignment for CEquip or any class derived from it (the
    // copy constructors are exported). Deleting it keeps the compiler from generating
    // and exporting one, and from declaring move members.
    CEquip& operator=(CEquip const&) = delete;

    // Declared in the original's order.
    virtual bool IsActive() const;
    virtual bool IsDestroyed() const;
    virtual bool IsFunctioning() const;
    virtual bool IsDisabled() const;
    virtual bool IsTemporary() const;
    virtual bool CanDelete() const;
    // The base body is empty. CEEngine, CELightEquip and CEAttachedFX override it;
    // CEqObj::DestroyEquipment's arch-group traversal calls it.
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
    // The quotient is returned unrounded and every caller uses it unrounded, so it is double.
    virtual double GetRelativeHealth() const;
    // The base always returns false (params unused). Overridden by
    // CExternalEquip::GetConnectionPosition.
    virtual bool GetConnectionPosition(Vector* outPos, Matrix* outMatrix) const;
    virtual bool EnableController();
    virtual bool DisableController();
    virtual bool IsControllerEnabled() const;

    unsigned GetType() const;
    unsigned short GetID() const;
    Archetype::CEquipmentArchetype const* EquipArch() const;
    // The stored non-const pointer, for callers that pass the archetype on as non-const.
    Archetype::CEquipmentArchetype* GetArch() const { return m_Arch; }
    CEqObj* GetOwner() const;
    char const* IdentifyEquipment() const;
    void ConnectServerEquip(INotify* notifyParam);
    void ConnectClientEquip(INotify* notifyParam);
    void NotifyDisconnecting(INotify* notifyParam);
    void Notify(INotify::Event code, void* param);

protected:
    CEqObj* m_Owner;
    unsigned short m_ID;
    Archetype::CEquipmentArchetype* m_Arch;
    unsigned char m_Active;
    unsigned char m_Destroyed;
    unsigned char m_Mission;

private:
    unsigned m_Type;
    INotify* m_ServerNotify;
    INotify* m_ClientNotify;

private:
    // Private default constructor.
    CEquip();
};

class COMMON_API CInternalEquip : public CEquip
{
public:
    CInternalEquip(unsigned typeBits, CEqObj* ownerObj, unsigned short equipID,
                   Archetype::CEquipmentArchetype const* arch, bool missionFlag);
    // Adds no fields: CEquip(other).
    CInternalEquip(CInternalEquip const& other);
    virtual ~CInternalEquip();

    virtual bool GetEquipDesc(EquipDesc& desc) const override;

    // Accepts the internal equipment types (type & 0x1ff0000).
    static CInternalEquip* __cdecl Cast(CEquip* equip);  // retail: cast
    static CInternalEquip const* __cdecl Cast(CEquip const* equip);  // retail: cast
};

// Equipment on a hardpoint: the hardpoint name and the connection index (-1 until Connect).
// Connect stores the name and resolves it with GetParentConnector(true), which is
// FindHardpoint(owner instance, hp). Cast accepts type & 0x1fe3.
class COMMON_API CExternalEquip : public CEquip
{
public:
    CExternalEquip(unsigned typeBits, CEqObj* ownerObj, unsigned short equipID,
                   Archetype::CEquipmentArchetype const* arch, bool missionFlag);
    // Memberwise copy, base level first (same shape as CAttachedEquip's).
    CExternalEquip(CExternalEquip const& other);
    virtual ~CExternalEquip();

    virtual bool GetEquipDesc(EquipDesc& desc) const override;
    // m_Destroyed when IsConnected(), else true (an unconnected equip counts as destroyed).
    virtual bool IsDestroyed() const override;
    virtual void Destroy() override;
    virtual bool Update(float dt, unsigned flags) override;
    virtual bool GetConnectionPosition(Vector* outPos, Matrix* outMatrix) const override;
    // Virtuals introduced here: IsConnected, Connect, GetParentHPName, GetParentConnector,
    // GetHardPointInfo, GetVelocity, GetCenterOfMass, Disconnect.
    virtual bool IsConnected() const;
    virtual bool Connect(char const* hpName);
    // Returns m_HardpointName by value. Nothing overrides it.
    virtual CacheString GetParentHPName() const;
    virtual long GetParentConnector(bool search) const;
    // Queries the engine's hardpoint store for m_ConnectionIndex and m_HardpointName on every
    // call (no cache), so a moving parent is reflected.
    virtual bool GetHardPointInfo(HardpointInfo& info) const;
    // Zeroes out; when connected copies m_Owner->GetVelocity() (no null check on m_Owner).
    // Always returns false, as in the original.
    virtual bool GetVelocity(Vector& out) const;
    // Zeroes out; when connected, the world position of the GetParentConnector(false)
    // instance. Always returns false, as in the original.
    virtual bool GetCenterOfMass(Vector& out) const;
    static CExternalEquip* __cdecl Cast(CEquip* equip);  // retail: cast
    static CExternalEquip const* __cdecl Cast(CEquip const* equip);  // retail: cast

protected:
    // Protected virtual, the last one this class adds.
    virtual void Disconnect();

public:
    int GetConnectionIndex() const { return m_ConnectionIndex; }

private:
    CacheString m_HardpointName;
    int m_ConnectionIndex;
};

// How a CAttachedEquip hangs on its parent: CNonPhysAttachment or CPhysAttachment. The class
// is abstract; the original exports only its constructors, destructor and assignment.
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

private:
    long m_EngineInstanceID;
    unsigned m_HPCRC;
    unsigned char m_Collisions;
    // Caches the shield-part flag of this attachment's CObject part map entry across
    // EnableCollisions(false)/(true). The copy ctor and operator= copy it.
    unsigned char m_CachedShieldFlag;
};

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

private:
    CObject* m_EquipObject;
};

// Equipment with its own engine instance on a hardpoint. The ctor loads the archetype. Connect
// makes a CNonPhysAttachment when the parent part's hardpoint list holds the hardpoint, else a
// CPhysAttachment. GetRootIndex is the attachment's instance.
class COMMON_API CAttachedEquip : public CExternalEquip
{
public:
    CAttachedEquip(unsigned typeBits, CEqObj* ownerObj, unsigned short equipID,
                   Archetype::CEquipmentArchetype const* arch, bool missionFlag);
    // Memberwise copy, base level first. Nothing in Common.dll calls it.
    CAttachedEquip(CAttachedEquip const& other);
    virtual ~CAttachedEquip();

    virtual bool Update(float dt, unsigned flags) override;
    virtual float GetHitPoints() const override;
    virtual void SetHitPoints(float hit) override;
    virtual bool IsConnected() const override;
    virtual bool Connect(char const* hpName) override;
    // Connected guard, then m_Attachment->GetPhysicsOwner()->GetVelocity(). Zeroes out and
    // returns false when not connected or without physics.
    virtual bool GetVelocity(Vector& out) const override;
    // Zeroes out; when connected fills the bound cache once (ComputeBoundingSphere) and
    // returns m_BoundCenter transformed by the root instance's world transform
    // (IEngine::GetInstanceTransform + CI3DMathEngine::TransformXform). Returns true when connected.
    virtual bool GetCenterOfMass(Vector& out) const override;
    // Virtuals introduced here: GetToughness, GetRadius, IsInstOnEquip, GetRootIndex, SetFate,
    // ComputeBoundingSphere.
    // The archetype's Toughness.
    virtual int GetToughness() const;
    // Same IsConnected guard and lazy m_BoundsValid cache as GetCenterOfMass; returns the
    // cached m_BoundRadius (local space, not re-transformed).
    virtual bool GetRadius(float& outRadius) const;
    // True when instIndex is GetRootIndex() or a descendant of it.
    virtual bool IsInstOnEquip(long instIndex) const;
    virtual long GetRootIndex() const;
    // Sets m_Fate.
    virtual void SetFate(DamageEntry::SubObjFate fateValue);
    CObject* GetPhysicsOwner() const;
    CObject* RetrieveDebrisObject();
    Archetype::CAttachedEquipmentArchetype const* AttachedEquipArch() const;
    static CAttachedEquip* __cdecl Cast(CEquip* equip);  // retail: cast
    static CAttachedEquip const* __cdecl Cast(CEquip const* equip);  // retail: cast

protected:
    // Protected; overrides CExternalEquip's Disconnect.
    virtual void Disconnect() override;
    // IEngine::GetInstanceExtent(GetRootIndex(), 0, &outRadius, &outCenter).
    virtual void ComputeBoundingSphere(float& outRadius, Vector& outCenter) const;

public:
    CAttachmentObj* GetAttachment() const { return m_Attachment; }
    CObject* GetDebris() const { return m_Debris; }

private:
    CAttachmentObj* m_Attachment;
    CObject* m_Debris;
    float m_HitPts;

protected:
    int m_Fate;                         // 1 from the ctor

private:
    // mutable: GetCenterOfMass and GetRadius are const and fill this cache on first read.
    mutable unsigned char m_BoundsValid;
    mutable float m_BoundRadius;
    mutable Vector m_BoundCenter;
};

class COMMON_API CECargo : public CInternalEquip
{
public:
    CECargo(CEqObj* ownerObj, unsigned short equipID, Archetype::CEquipmentArchetype const* arch,
            bool missionFlag);
    // Memberwise copy through CInternalEquip(other) plus m_CargoPod, m_HitPts and m_Count.
    CECargo(CECargo const& other);
    virtual ~CECargo();

    virtual bool IsDestroyed() const override;
    virtual void Destroy() override;
    virtual float GetHitPoints() const override;
    virtual void SetHitPoints(float hit) override;
    virtual bool GetEquipDesc(EquipDesc& desc) const override;
    // Two virtuals added after CEquip's: GetType (returns EQUIP_TYPE_CARGO; a virtual that
    // hides the non-virtual CEquip::GetType) and Init.
    virtual unsigned GetType() const;
    virtual void Init(float healthFrac, unsigned stackCount, CacheString const& hardpoint);

    // The pod holding this stack.
    CECargoPod const* GetContainer() const;

    void AddToStack(unsigned amount, float healthFrac);
    void RemoveFromStack(unsigned amount);
    float GetDecayDamagePerSecond() const;
    unsigned GetCount() const;
    void SetCount(unsigned count);
    static CECargo* __cdecl Cast(CEquip* equip);  // retail: cast
    static CECargo const* __cdecl Cast(CEquip const* equip);  // retail: cast

    // The stored pointer as it is; GetContainer hands it out const.
    CECargoPod* GetCargoPod() const { return m_CargoPod; }
    void SetCargoPod(CECargoPod* pod) { m_CargoPod = pod; }

private:
    CECargoPod* m_CargoPod;             // linked pod (FillPod / EmptyPod)
    float m_HitPts;
    unsigned m_Count;
};

class COMMON_API EquipTraverser  // retail: CEquipTraverser
{
public:
    // User-declared so that no implicit move members are generated and exported: the original
    // has none and exports exactly the copy assignment.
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
    unsigned TypeMask;
    unsigned char IncludeDestroyed;
    int State;                       // 0 ext-start, 1 ext, 2 int-start, 3 int
    CEquip* Current;                  // last returned (the original keeps the list node)
};

class COMMON_API EquipManager  // retail: CEquipManager
{
public:
    EquipManager();
    ~EquipManager();

    // Copy the two lists (element pointers by value, not the CEquip objects). Nothing in
    // Common.dll calls them.
    EquipManager(EquipManager const& other);
    EquipManager& operator=(EquipManager const& other);

    bool Init(CEqObj* ownerObj);
    bool AddNewEquipment(CEquip* equip);
    void Clear();
    // Removes every CanDelete() equipment item from both lists
    // (decrementing m_DecayingCargoCount for decaying cargo before deleting it), Internal first
    // then External. Returns the total number of items removed.
    int CleanUp();
    int Size() const;
    bool HasDecayingCargo() const;
    // Const, and it hands back a const CEquip. The original's callers (GetScanlist, for one)
    // immediately treat the result as mutable, so the constness buys nothing; the signature is
    // kept as in the original.
    CEquip const* FindFirst(unsigned typeMask) const;
    // The same body as the const overload.
    CEquip* FindFirst(unsigned typeMask);
    CEquip* Traverse(EquipTraverser& walk);
    // The non-const Traverse.
    CEquip const* Traverse(EquipTraverser& walk) const;
    // Mirror of Traverse that walks both lists back-to-front and visits Internal before
    // External (the reverse of Traverse's External-then-Internal order). The original returns
    // null when either list is empty (OR, not AND); here the guard is Traverse's.
    CEquip* ReverseTraverse(EquipTraverser& walk);
    // The non-const ReverseTraverse.
    CEquip const* ReverseTraverse(EquipTraverser& walk) const;
    CEquip* FindByID(unsigned short equipID);
    CEquip const* FindByID(unsigned short equipID) const;
    // Both overloads share the body: walks external equipment (mask 0x1fe3) and returns the
    // first whose GetParentHPName() matches hardpoint.
    CExternalEquip* FindByHardpoint(CacheString const& hardpoint);
    CExternalEquip const* FindByHardpoint(CacheString const& hardpoint) const;
    // Maps an engine instance id to the ID of the CAttachedEquip it belongs to
    // (ATTACHED_EQUIP_MASK, CAttachedEquip::IsInstOnEquip); SUBOBJ_ID_NONE if instance == -1
    // or nothing matches.
    unsigned short InstToSubObjID(long instance) const;
    // Cross-checks a serialized EquipDescList against this manager's live equipment
    // (ID/ArchID/relative-health match, plus a hardpoint stricmp for external equips whose
    // result is never checked, as in the original), then walks every live equip that reports
    // a GetEquipDesc() and requires each to be present in the list.
    bool VerifyListSync(EquipDescList const& other) const;

private:
    // Removes every CanDelete() item from one list (decrementing m_DecayingCargoCount for
    // decaying cargo first) and returns how many were removed.
    int CleanUp(std::list<CEquip*>& list);
    // Deletes every item of one list and empties it.
    static void __cdecl Clear(std::list<CEquip*>& list);

public:
    unsigned GetExternalCount() const { return m_ExternalCount; }
    unsigned GetInternalCount() const { return m_InternalCount; }
    int GetDecayingCargoCount() const { return m_DecayingCargoCount; }

private:
    CEqObj* m_Owner;
    unsigned m_ExternalAllocator;       // the original's list allocator byte
    std::list<CEquip*>* m_External;
    unsigned m_ExternalCount;
    unsigned m_InternalAllocator;       // the original's list allocator byte
    std::list<CEquip*>* m_Internal;
    unsigned m_InternalCount;
    int m_DecayingCargoCount;
};
