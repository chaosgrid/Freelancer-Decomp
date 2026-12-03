// The remaining equipment classes: thruster, tractor, scanner, armor, cargo pod, the mine
// and counter-measure droppers, light, effect, trade-lane, repair-droid and cloaking
// equipment.
//
// Retail: Common.dll, classes CEThruster .. CECloakingDevice.

#pragma once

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
    // The +0x50 offset check lives in the CETractor(CShip*, ...) ctor body in ETractor.cpp:
    // Arms is protected, and a member function added here only for the check would be exported
    // with the class (retail Common.dll exports no such member).
};

// TractorArm: one grab arm of a CETractor (tractor beam equipment), tracking a single CLoot
// pull in progress. Cluster: ctor(CETractor*) 0x3db80, copy-ctor 0x3d890, operator= 0x3d920,
// dtor 0x3dbd0, GetTarget 0x3d870, SetTarget 0x3ded0, TurnOff 0x3dea0, Update 0x3dc40,
// GetTipPos 0x3df10. Update/GetTipPos both compose the owner ship's world Transform with
// CETractor's m_HPXform through the 3DMathEngine's MulTransform (ResolveTractorSourceXform in
// ETractor.cpp); DAT_063fc22c is this cluster's cached Acquire3DMathEngine() slot.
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
    // Retail `protected: static float const` exports (defined in TractorArm.cpp).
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

// ShipGunStats is declared once, in Ship.h (beside CShip::get_gun_stats).
// The retail "engine object" wrapper (ctor 0xa98a0, sizeof 0x4c) is EngineObject in
// Ship.h.

#include "ActionDB.h"

// Parts of a split header, included in place.
#include "Common/Steering.h"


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
