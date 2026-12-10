// The remaining equipment classes: thruster, tractor, scanner, armor, cargo pod, light,
// effect, trade-lane, repair-droid and cloaking equipment.
//
// Retail: Common.dll, classes CEThruster .. CECloakingDevice.

#pragma once

#include "Common/EngineEquip.h"
#include "Common/Watchable.h"

// Thruster equipment: attached equipment that is also a physics controller, pushing the ship
// along its -Z axis while it functions.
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

    // Override the same-named virtual functions of both bases.
    virtual bool EnableController() override;
    virtual bool DisableController() override;

    virtual bool IsControllerEnabled() const override;

protected:
    // Clears m_CouldThrust; when functioning, drains PowerUsage * dt from the ship's
    // CShip::m_ThrustPower pool and pushes MaxThrust * dt along the owner's -Z, then sets
    // m_CouldThrust -- or, when the pool cannot cover it, sends Notify(NOT_ENOUGH_POWER, 0).
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

public:

    static CEThruster* __cdecl Cast(CEquip* equip);  // retail: cast
    static CEThruster const* __cdecl Cast(CEquip const* equip);  // retail: cast
    Archetype::CThrusterArchetype const* ThrusterArch() const;

private:
    // Zeroed by the constructor and by a failed Activate; read by CouldThrust.
    bool m_CouldThrust;
};

// CETractor::VerifyTarget return codes. A global enum; the names are the port's. AddTarget
// forwards the result and TractorArm::Update treats only TRACTOR_OK as a valid target.
enum TractorFailureCode
{
    TRACTOR_OK                = 0,
    TRACTOR_NO_CONTENTS        = 1,  // target null or its contents unit count is 0
    TRACTOR_OUT_OF_RANGE        = 2,  // beyond the tractor archetype's MaxLength
    TRACTOR_CARGO_FULL         = 3,  // CShip::GetCargoHoldRemaining() < contents archetype Volume
    // A_CLASS_SHIELD_BATTERY: CShip::GetShieldBatteryCapacityRemaining() == 0
    TRACTOR_SHIELD_BATT_FULL    = 4,
    TRACTOR_REPAIR_KIT_FULL     = 5,  // A_CLASS_REPAIR_KIT: CShip::GetRepairKitCapacityRemaining() == 0
    // A_CLASS_MUNITION / A_CLASS_MINE / A_CLASS_COUNTER_MEASURE:
    // CShip::GetAmmoCapacityRemaining() == 0
    TRACTOR_AMMO_FULL          = 6,
};

struct CLoot;
class TractorArm;

// Tractor beam equipment: the beam source hardpoint and one TractorArm per towed loot.
class COMMON_API CETractor : public CInternalEquip
{
public:
    CETractor(CShip* ownerShip, unsigned short equipID, Archetype::CTractorArchetype const* arch,
              bool missionFlag);
    // Copies the CInternalEquip fields, then the transform, the flag and the arm array.
    CETractor(CETractor const& other);
    virtual ~CETractor();

    virtual bool Update(float dt, unsigned flags) override;

    float GetRange() const;
    int CountActiveArms() const;
    TractorFailureCode AddTarget(CLoot* target);
    void RemoveTarget(unsigned targetID);
    TractorFailureCode VerifyTarget(CLoot const* target) const;
    // World-space position of the tractor beam's source hardpoint (owner ship's world
    // Transform composed with this equip's own m_HPXform).
    Vector GetSourcePos() const;
    // Null if no arm currently holds a target with this id.
    TractorArm const* GetTractorArm(unsigned targetID) const;
    static CETractor* __cdecl Cast(CEquip* equip);  // retail: cast
    static CETractor const* __cdecl Cast(CEquip const* equip);  // retail: cast
    Archetype::CTractorArchetype const* TractorArch() const;
    // The arm vector itself.
    std::vector<TractorArm> const& GetTractorArms() const { return m_Arms; }

protected:
    // Line-of-sight range check only (no actual raycast) -- same range test as VerifyTarget's
    // first check, against an arbitrary target position.
    bool CanSeeTarget(CLoot const* target) const;

    Transform m_HPXform;               // beam source hardpoint, parent(ship)-space
    std::vector<TractorArm> m_Arms;    // (TractorArm is completed right after CETractor)
    // The offset check of m_Arms lives in the CETractor(CShip*, ...) constructor body in
    // ETractor.cpp: m_Arms is protected, and a member function added here only for the check
    // would be exported with the class (the original exports no such member).
};

// TractorArm: one grab arm of a CETractor (tractor beam equipment), tracking a single CLoot
// pull in progress. Update and GetTipPos compose the owner ship's world Transform with
// CETractor's m_HPXform through the 3D math engine's MulTransform (ResolveTractorSourceXform
// in ETractor.cpp).
class COMMON_API TractorArm
{
public:
    // MODE_OFF: no target, Update does nothing; MODE_REACHING: the tip extending toward the
    // target; MODE_HOLDING: the tip on the target, Timer counting down before consumption.
    enum Mode { MODE_OFF = 0, MODE_REACHING = 1, MODE_HOLDING = 2 };

    explicit TractorArm(CETractor* ownerTractor);
    TractorArm(TractorArm const& other);
    TractorArm& operator=(TractorArm const& other);
    ~TractorArm();

    Mode GetMode() const { return (Mode)State; }
    // On while State is anything but MODE_OFF.
    bool IsOn() const { return State != MODE_OFF; }
    // The stored ErrorCode.
    TractorFailureCode GetErrorCode() const { return ErrorCode; }
    // The CSimple that owns the watched Watchable, as in CGuided::GetTarget.
    CLoot* GetTarget() const;
    void SetTarget(CLoot* target);
    void TurnOff();
    void Update(float dt);
    Vector GetTipPos() const;

    CETractor* Owner;
    unsigned State;               // Mode
    BaseWatcher TargetWatch;      // watches the target's CSimple::m_SelfWatchable
    Vector PullOffset;            // accumulated pull toward beam tip (State == MODE_REACHING)
    float Timer;                  // countdown after reaching the tip (State == MODE_HOLDING)
    TractorFailureCode ErrorCode;

protected:
    // Protected static constants, as in the original (defined in TractorArm.cpp).
    // ACQUIRE_DELAY (1.0) is moved into Timer when State becomes MODE_HOLDING -- the countdown
    // before the towed CLoot is consumed. GRAB_TOLERANCE_SQUARED (1.0) has no reader in
    // Common.dll.
    static float const ACQUIRE_DELAY;
    static float const GRAB_TOLERANCE_SQUARED;
};

struct IObjDB;

// ScanList -- a list of up to 256 watched objects, at global scope as in the original. Its
// only instance is CEScanner's Scans member; IObjInspectImpl::GetScanlist hands out a pointer
// to it.
struct COMMON_API ScanList
{
    // AddInRange calls AddObj on every candidate. CEScanner is the implementor. The original
    // has no table of its own for it, so it is a pure interface.
    struct CFilter  // retail: Filter
    {
        virtual bool AddObj(IObjRW* obj) = 0;
    };

    ScanList();
    // Per-entry watcher copy, then m_Count and m_Capacity.
    ScanList(ScanList const& other);
    ScanList& operator=(ScanList const& other);

    bool Add(IObjRW* obj);  // retail: add
    void Remove(IObjRW* obj);  // retail: remove
    void Reset();  // retail: reset
    // retail: add_in_range
    int AddInRange(Vector const& pos, float range, IObjDB* db, unsigned typeMask, CFilter* filt);

    BaseWatcher const* GetEntries() const { return m_Entries; }
    int GetCount() const { return m_Count; }

private:
    BaseWatcher m_Entries[256];
    int m_Count;
    int m_Capacity;               // always 256 (never resized)
};

// Scanner equipment: internal equipment that is also the ScanList filter. It keeps the scan
// list of nearby objects and the results of the last cargo scan.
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

    // Values of ScanCargo: out of range returns SCAN_TOO_FAR, insufficient power
    // SCAN_NOT_ENOUGH_POWER. Callers check only SCAN_COMPLETE.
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
    // Protected, as in the original.
    virtual bool AddObj(IObjRW* obj) override;  // retail: add_obj

public:
    // Empties the scan list and the cargo scan results (the cargo storage is kept).
    void EmptyResults()
    {
        Scans.Reset();
        CargoVecEnd = CargoVecBegin;
    }

    ScanList Scans;
    unsigned char MissionFlag;
    // The cargo scan results as a [begin, end, capacity) array, the same shape as
    // EquipDescVector.
    EquipDesc* CargoVecBegin;
    EquipDesc* CargoVecEnd;
    EquipDesc* CargoVecCapacityEnd;
    unsigned CachedTypeMask;
};

class COMMON_API CEArmor : public CInternalEquip
{
public:
    CEArmor(CEqObj* ownerObj, unsigned short equipID, Archetype::CArmorArchetype const* arch,
            bool missionFlag);
    // Adds no fields: a plain CInternalEquip copy.
    CEArmor(CEArmor const& other);
    virtual ~CEArmor();
    Archetype::CArmorArchetype const* ArmorArch() const;
    static CEArmor* __cdecl Cast(CEquip* equip);  // retail: cast
    static CEArmor const* __cdecl Cast(CEquip const* equip);  // retail: cast
};

class COMMON_API CECargoPod : public CAttachedEquip
{
public:
    CECargoPod(CEqObj* ownerObj, unsigned short equipID, Archetype::CCargoPodArchetype const* arch,
               bool missionFlag);
    // Memberwise copy through the CAttachedEquip copy plus m_Cargo.
    CECargoPod(CECargoPod const& other);
    virtual ~CECargoPod();

    // Links the two objects: m_Cargo = cargo, and the cargo's CargoPod = this.
    void FillPod(CECargo* cargo);
    // Inverse of FillPod: if still linked, clears the CECargo's CargoPod back-pointer to null,
    // then clears m_Cargo to null.
    void EmptyPod();

    // A cargo pod is lootable iff it holds a CECargo with a non-zero stack count.
    virtual bool IsLootable() const override;
    // Only calls CExternalEquip::Destroy.
    virtual void Destroy() override;
    // The cargo stack in the pod.
    CECargo const* GetContents() const;

    static CECargoPod* __cdecl Cast(CEquip* equip);  // retail: cast
    static CECargoPod const* __cdecl Cast(CEquip const* equip);  // retail: cast

    // The stored pointer as it is; GetContents hands it out const.
    CECargo* GetCargo() const { return m_Cargo; }

private:
    CECargo* m_Cargo;
};

class COMMON_API CELightEquip : public CExternalEquip
{
public:
    CELightEquip(CEqObj* ownerObj, unsigned short equipID, Archetype::CLightArchetype const* arch,
                 bool missionFlag);
    // Same copy shape as CExternalEquip's (adds no fields).
    CELightEquip(CELightEquip const& other);
    virtual ~CELightEquip();

    static CELightEquip* __cdecl Cast(CEquip* equip);  // retail: cast
    static CELightEquip const* __cdecl Cast(CEquip const* equip);  // retail: cast
    Archetype::CLightArchetype const* LightArch() const;
    // When connected and this light's connector descends from the destroyed group's instance,
    // disconnect and notify.
    virtual void NotifyArchGroupDestroyed(unsigned short subObjID) override;
};

class COMMON_API CEAttachedFX : public CExternalEquip
{
public:
    CEAttachedFX(CEqObj* ownerObj, unsigned short equipID,
                 Archetype::CAttachedFXEquipArchetype const* arch, bool missionFlag);
    // Same copy shape as CExternalEquip's (adds no fields).
    CEAttachedFX(CEAttachedFX const& other);
    virtual ~CEAttachedFX();

    static CEAttachedFX* __cdecl Cast(CEquip* equip);  // retail: cast
    static CEAttachedFX const* __cdecl Cast(CEquip const* equip);  // retail: cast
    Archetype::CAttachedFXEquipArchetype const* FXArch() const;
    // See CELightEquip::NotifyArchGroupDestroyed.
    virtual void NotifyArchGroupDestroyed(unsigned short subObjID) override;
};

// CEInternalFX — internal FX equip (asteroid-field ambient effects). Its type bit (0x400000)
// is inside CInternalEquip::Cast's mask.
class COMMON_API CEInternalFX : public CInternalEquip
{
public:
    CEInternalFX(CEqObj* ownerObj, unsigned short equipID,
                 Archetype::CInternalFXEquipArchetype const* arch, bool missionFlag);
    CEInternalFX(CEInternalFX const& other);
    virtual ~CEInternalFX();
    // Releases m_Anim (AnimDB::Rem + AnimScriptRef::Release, as the destructor does) before
    // calling CEquip::Destroy().
    virtual void Destroy();

    static CEInternalFX* __cdecl Cast(CEquip* equip);  // retail: cast
    static CEInternalFX const* __cdecl Cast(CEquip const* equip);  // retail: cast
    Archetype::CInternalFXEquipArchetype const* InternalFXArch() const;

private:
    AnimScriptRef m_Anim; // ambient FX playback handle, -1 = none
};

// ShipGunStats is declared once, in Ship.h (beside CShip::GetGunStats).
// The "engine object" wrapper is EngineObject in Ship.h.

// CETradeLaneEquip — tradelane jump equipment attached internally to ships. No fields beyond
// CInternalEquip's.
class COMMON_API CETradeLaneEquip : public CInternalEquip
{
public:
    CETradeLaneEquip(CEqObj* ownerObj, unsigned short equipID,
                     Archetype::CTradeLaneEquipArchetype const* arch, bool missionFlag);
    CETradeLaneEquip(CETradeLaneEquip const& other);
    virtual ~CETradeLaneEquip();

    static CETradeLaneEquip* __cdecl Cast(CEquip* equip);  // retail: cast
    static CETradeLaneEquip const* __cdecl Cast(CEquip const* equip);  // retail: cast

    Archetype::CTradeLaneEquipArchetype const* TradeLaneArch() const;
};

// CERepairDroid — repair-droid internal equip, with hit points of its own. Its type bit
// (0x200000) is inside CInternalEquip::Cast's mask.
class COMMON_API CERepairDroid : public CInternalEquip
{
public:
    CERepairDroid(CEqObj* ownerObj, unsigned short equipID,
                  Archetype::CRepairDroidArchetype const* arch, bool missionFlag);
    CERepairDroid(CERepairDroid const& other);
    virtual ~CERepairDroid();
    virtual float GetHitPoints() const;
    // Stores hit; at or below 0.0f calls Activate(false).
    virtual void SetHitPoints(float hit);

    static CERepairDroid* __cdecl Cast(CEquip* equip);  // retail: cast
    static CERepairDroid const* __cdecl Cast(CEquip const* equip);  // retail: cast
    Archetype::CRepairDroidArchetype const* RepairDroidArch() const;

private:
    float m_HitPts;
};

class COMMON_API CECloakingDevice : public CAttachedEquip
{
public:
    CECloakingDevice(CEqObj* ownerObj, unsigned short equipID,
                     Archetype::CCloakingDeviceArchetype const* arch, bool missionFlag);
    // Memberwise copy, base level first.
    CECloakingDevice(CECloakingDevice const& other);
    virtual ~CECloakingDevice();

    virtual bool Update(float dt, unsigned flags) override;
    virtual bool Activate(bool active) override;
    // Returns double: callers use the unrounded fraction.
    double CloakPercent() const;  // retail: cloak_percent
    static CECloakingDevice* __cdecl Cast(CEquip* equip);  // retail: cast
    static CECloakingDevice const* __cdecl Cast(CEquip const* equip);  // retail: cast
    Archetype::CCloakingDeviceArchetype const* CloakArch() const;

private:
    // A two-state cross-fade. m_FadeTarget is the state (0/1) the most recent Activate() call
    // is driving toward; m_BaselineState is the last state the fade fully reached
    // (== m_FadeTarget once the transition completes). While they differ, a fade is in
    // progress and CloakPercent()/Update() derive the 0..1 fraction from m_CloakTimer against
    // the archetype's CloakInTime (m_FadeTarget == 0 branch) or CloakOutTime (m_FadeTarget != 0
    // branch). Which of 0 and 1 means cloaked, relative to CEquip's active flag, is not known.
    float m_CloakTimer;                 // elapsed time in the current fade
    unsigned char m_FadeTarget;         // state Activate() is currently driving toward
    unsigned char m_BaselineState;      // last state the fade fully settled at
};
