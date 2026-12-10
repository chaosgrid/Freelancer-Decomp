// The launchers: CELauncher with its fire result and launch record, CEGun, and the mine and
// counter-measure droppers.
//
// Retail: Common.dll, classes CELauncher, CEGun, CEMineDropper and CECounterMeasureDropper.

#pragma once

#include "Common/AnimDB.h"
#include "Common/Equip.h"
#include "Common/Watchable.h"

// The result of CanFire. Fire is CanFire and resets the refire timer unless the result is
// FIRE_REFIRE_DELAY.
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

// The launch record of one projectile: position, orientation, velocity and, for a lock seeker,
// the locked target.
struct ProjLaunchInfo
{
    Vector Pos;
    Matrix Orient;
    Vector Velocity;
    CSimple* LockTarget;
    unsigned short LockSubID;         // CEGun's m_LockSubID
};

// The launcher base: up to eight barrels found on the HPFire hardpoints, the projectile
// archetype and the refire timer.
class COMMON_API CELauncher : public CAttachedEquip
{
public:
    // Memberwise copy through CAttachedEquip(other) plus m_Projectile, m_RefireElapsed and
    // m_Barrels.
    CELauncher(CELauncher const& other);
    virtual ~CELauncher();

    virtual bool Update(float dt, unsigned flags) override;
    virtual bool IsDisabled() const override;
    virtual bool Connect(char const* hpName) override;
    virtual void GetStatus(EquipStatus& outStatus) const override;
    // Virtuals introduced here. The original declares the last six protected.
    virtual FireResult Fire(Vector const& target);
    virtual void ConsumeFireResources();
    virtual void ComputeLaunchInfo(std::vector<ProjLaunchInfo>& out, Vector const& target) const;
    // Returns the product unrounded (PowerNeedsMet subtracts it unrounded).
    virtual double GetPowerDrawPerFire() const;
    virtual int GetAmmoCount() const;
    virtual bool AmmoNeedsMet() const;

    // retail: ComputeProjectilePosAndVelocity_OneBarrel
    void ComputeProjectilePosAndVelocityOneBarrel(Vector& pos, Vector& vel, int barrel,
                                                   Vector const& target) const;
    unsigned GetProjectilesPerFire() const;
    // One barrel: its hardpoint instance and the hardpoint's orientation and position.
    struct Barrel
    {
        int EngineIndex;              // -1 unused
        Matrix Orient;
        Vector Position;
    };

    Barrel const* GetBarrelInfo(unsigned index) const;
    Vector GetBarrelPosWS(unsigned barrel) const;
    Vector GetBarrelDirWS(unsigned barrel) const;
    Vector GetAvgBarrelPosWS() const;
    Vector GetAvgBarrelDirWS() const;
    static CELauncher* __cdecl Cast(CEquip* equip);  // retail: cast
    static CELauncher const* __cdecl Cast(CEquip const* equip);  // retail: cast
    Archetype::CLauncherArchetype const* LauncherArch() const;
    // The loaded projectile archetype.
    Archetype::CProjectileArchetype const* ProjectileArch() const;

protected:
    // Protected; only the concrete launchers construct one.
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
    Archetype::CEquipmentArchetype* m_Projectile;
    float m_RefireElapsed;
    Barrel m_Barrels[8];
};

// The gun: a launcher with an optional turret (yaw and pitch joints) and, for a lock seeker, a
// lock on a target CSimple that builds up over the munition's TimeToLock.
class COMMON_API CEGun : public CELauncher
{
public:
    // One turret joint (m_Yaw or m_Pitch), driven through AnimDB as a CVChannel.
    struct CJointChannel : public AnimDB::CVChannel  // retail: JointChannel
    {
        CJointChannel();

        // Slew m_Current toward m_Desired at the gun archetype's TurnRate, push the angle into
        // the engine joint and read it back.
        virtual void Tick(float dt) override;
        // The joint's engine instance.
        virtual int GetID() const override;

        // Bind to an engine joint instance.
        void Bind(CEGun* newOwner, long instance);
        // The default ctor's stores again: unbound, limited, both angles 0, not settled.
        void Reset();

        // |m_Current - m_Desired|; an unlimited joint turns a delta above pi into pi - delta.
        double AbsDelta() const;
        // True for an unbound joint, else AbsDelta() < threshold.
        bool IsWithin(float threshold) const;

        int GetEngineIndex() const { return m_EngineIndex; }
        void SetDesired(float value) { m_Desired = value; }
        float GetCurrent() const { return m_Current; }
        bool IsSettled() const { return m_Settled != 0; }

    private:
        CEGun* m_Owner;
        int m_EngineIndex;                  // -1 none
        // 1 = the joint has a limited range, so the angle delta is used as-is; cleared by
        // Bind when |min-max| >= 2pi (a full-rotation joint), which makes Tick wrap the delta
        // into (-pi, pi].
        unsigned char m_Limited;
        float m_Desired;                    // aim angle written by Update
        float m_Current;                    // engine joint angle, read back from the engine
        // Tick sets it when the read-back moved less than 1e-4 from the old m_Current (greater,
        // equal or unordered clears it), i.e. the joint has come to rest.
        unsigned char m_Settled;
    };

    CEGun(CEqObj* ownerObj, unsigned short equipID, Archetype::CGunArchetype const* arch,
          bool missionFlag);
    CEGun(CEGun const& other);
    virtual ~CEGun();

    virtual bool Update(float dt, unsigned flags) override;
    virtual bool Connect(char const* hpName) override;
    virtual FireResult Fire(Vector const& target) override;
    virtual void ConsumeFireResources() override;
    // If IsActive() changes and m_Owner is a CShip, marks the ship's gun stats dirty so
    // GetGunStats recomputes.
    virtual bool Activate(bool on) override;
    // The munition's Seeker is not SEEKER_NONE.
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
    Archetype::CGunArchetype const* GunArch() const;
    Archetype::CMunitionArchetype const* MunitionArch() const;

protected:
    virtual void Disconnect() override;
    // retail: ComputeLaunchInfo_OneBarrel
    virtual void ComputeLaunchInfoOneBarrel(ProjLaunchInfo& out, int barrel,
                                             Vector const& target) const override;
    virtual FireResult CanFire(Vector const& target) const override;

    bool GetTargetObjectPos(Vector& out) const;
    // Drops both turret joints: AnimDB::Rem for a bound joint, then resets
    // owner/instance/wrap/desired/current/in-motion.
    void LoseJoints();
    bool IsMovable() const;
    // Rediscovers m_Yaw/m_Pitch from GetRootIndex() (Connect()'s joint walk) and always ends
    // by recomputing m_TurretFrame. Nothing in Common.dll calls it; it is reached only through
    // its export.
    void LocateJoints();
    void ComputeTurretFrame();
    // Expresses the world direction dir in the frame (connector orientation * m_TurretFrame)
    // and returns its yaw atan2(x, -z) and pitch atan2(y / hypot(x, z), 1).
    void DecomposeJointMotion(Vector const& dir, float& outYaw, float& outPitch) const;

private:
    // Binds m_Yaw to a revolute root and m_Pitch to the last revolute child of root.
    void BindTurretJoints(long root);

public:
    Matrix const& GetTurretFrame() const { return m_TurretFrame; }

private:
    CJointChannel m_Yaw;
    CJointChannel m_Pitch;
    // The turret basis in connector-local space; identity from the ctor, filled by
    // ComputeTurretFrame().
    Matrix m_TurretFrame;
    // A BaseWatcher on the target CSimple's m_SelfWatchable. SetTarget, the copy ctor and the
    // dtor all go through BaseWatcher::SetPointer, so ~CWatchable clears it when the target
    // dies.
    BaseWatcher m_LockWatcher;
    unsigned short m_LockSubID;
    Vector m_TargetPoint;                  // SetTargetPoint: world - origin
    float m_TargetPointAge;                 // ctor FLT_MAX; SetTargetPoint zeros
    float m_LockElapsed;                    // ConsumeFireResources zeros

protected:
    // Exported. m_TargetPointAge accumulates dt and is compared against two seconds, the value
    // of this constant: a stored target point goes stale after that.
    static float const TARGET_POINT_VALID_TIME;
};

class COMMON_API CEMineDropper : public CELauncher
{
public:
    CEMineDropper(CEqObj* ownerObj, unsigned short equipID, Archetype::CMineDropperArchetype const* arch,
                  bool missionFlag);
    // Adds no fields: plain CELauncher(other).
    CEMineDropper(CEMineDropper const& other);
    virtual ~CEMineDropper();
    static CEMineDropper* __cdecl Cast(CEquip* equip);  // retail: cast
    static CEMineDropper const* __cdecl Cast(CEquip const* equip);  // retail: cast
    // m_Arch and the projectile, typed; non-const as in the original.
    Archetype::CMineDropperArchetype const* MineDropperArch();
    Archetype::CMineArchetype const* MineArch();

protected:
    // CELauncher::CanFire, then FIRE_CRUISE when it said FIRE_OK but the owner is a
    // CShip in cruise -- mines can't be dropped while cruising.
    virtual FireResult CanFire(Vector const& target) const override;
};

class COMMON_API CECounterMeasureDropper : public CELauncher
{
public:
    CECounterMeasureDropper(CEqObj* ownerObj, unsigned short equipID,
                            Archetype::CCounterMeasureDropperArchetype const* arch, bool missionFlag);
    CECounterMeasureDropper(CECounterMeasureDropper const& other);
    virtual ~CECounterMeasureDropper();

    // If functioning, CObject::NO_COUNTERMEASURE_AI is not set in flags, and the archetype's
    // AIRangeSq (already squared on read) is positive: scans the owner's CEScanner contacts
    // for a guided munition targeting the owner within AIRangeSq of this equipment's
    // GetCenterOfMass(), and fires Notify(INotify::INCOMING_MISSILE_DETECTED, nullptr) on the
    // first hit. Then CELauncher::Update (m_RefireElapsed accumulate + CAttachedEquip::Update).
    virtual bool Update(float dt, unsigned flags) override;

    static CECounterMeasureDropper* __cdecl Cast(CEquip* equip);  // retail: cast
    static CECounterMeasureDropper const* __cdecl Cast(CEquip const* equip);  // retail: cast
    // m_Arch and the projectile, typed; non-const as in the original.
    Archetype::CCounterMeasureDropperArchetype const* CounterMeasureDropperArch();
    Archetype::CCounterMeasureArchetype const* CounterMeasureArch();
};
