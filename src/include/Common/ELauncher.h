// The launchers: CELauncher with its fire result and launch record, CEGun, and the mine and
// counter-measure droppers.
//
// Retail: Common.dll, classes CELauncher, CEGun, CEMineDropper and CECounterMeasureDropper.

#pragma once

#include "Common/AnimDB.h"
#include "Common/Equip.h"
#include "Common/Watchable.h"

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
// Retail size 0x44.
struct ProjLaunchInfo
{
    Vector pos;                       // +0x00
    Matrix orient;                    // +0x0c
    Vector velocity;                  // +0x30
    CSimple* lockTarget;              // +0x3c  Watchable* - 0x9c
    unsigned short lockSubID;         // +0x40  CEGun+0x258 (+0x42: alignment)
};

// Listing CELauncher 0x1F4. CAttachedEquip 0x4c + projectile +0x4c / refire +0x50 / barrels +0x54.
// Retail size 0x1f4.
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
    // Retail size 0x34.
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
    Archetype::CEquipmentArchetype* GetProjectile() const { return m_Projectile; }
    Barrel const* GetBarrels() const { return m_Barrels; }

private:
    Archetype::CEquipmentArchetype* m_Projectile; // +0x4c
    float m_RefireElapsed;                  // +0x50
    Barrel m_Barrels[8];                    // +0x54  8 * 0x34
};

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
    // Retail size 0x1c.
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
        // The default ctor's stores again: unbound, limited, both angles 0, not settled.
        void Reset();

        // |Current - Desired|; an unlimited joint folds a delta above pi to pi - delta.
        double AbsDelta() const;
        // True for an unbound joint, else AbsDelta() < threshold.
        bool IsWithin(float threshold) const;

        int GetEngineIndex() const { return m_EngineIndex; }
        void SetDesired(float value) { m_Desired = value; }
        float GetCurrent() const { return m_Current; }
        bool IsSettled() const { return m_Settled != 0; }

    private:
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
    // 0x06297c70 (see the .cpp).
    void ComputeTurretFrame();
    // .text:06297fc0 (?DecomposeJointMotion@CEGun@@IBEXABVVector@@AAM1@Z, ordinal 1349,
    // protected const). Expresses the world direction Dir in the frame
    // (connector orientation * m_TurretFrame) and returns its yaw atan2(x, -z) and pitch
    // atan2(y / hypot(x, z), 1).
    void DecomposeJointMotion(Vector const& dir, float& outYaw, float& outPitch) const;

private:
    // Binds m_Yaw to a revolute Root and m_Pitch to the last revolute child of Root.
    void BindTurretJoints(long root);

public:
    Matrix const& GetTurretFrame() const { return m_TurretFrame; }

private:
    CJointChannel m_Yaw;                   // +0x1f4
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

// Retail size 0x1f4.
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

// Retail size 0x1f4.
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
