// CSimple, the object with hit points, owner and archetype under every projectile, loot,
// asteroid and equipped object.
//
// Retail: Common.dll, class CSimple.

#pragma once

#include "Common/Object.h"
#include "Common/Universe.h"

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

    // Default argument: CSimple::`default constructor closure' (.text:06281440) pushes 0x3.
    explicit CSimple(Class objectClass = CLASS_SIMPLE);
    // 0x062811b0. CObject(Other), then CSimple's own fields including m_AttachedDamageObjs;
    // see Simple.cpp.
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
    // m_SimpleFlags's bits.
    enum
    {
        SIMPLE_FLAG_TARGETABLE = 0x01,
    };

    CWatchable const& GetSelfWatchable() const { return m_SelfWatchable; }
    // The CSimple whose m_SelfWatchable is watchable (no base class to cast to).
    static CSimple* FromSelfWatchable(CWatchable const* watchable)
    {
        return reinterpret_cast<CSimple*>(
            reinterpret_cast<char*>(const_cast<CWatchable*>(watchable)) - offsetof(CSimple, m_SelfWatchable));
    }
    unsigned char GetSimpleFlags() const { return m_SimpleFlags; }
    Universe::IZone* GetCurrentZone() const { return m_CurrentZone; }
    float GetZoneImmersion() const { return m_ZoneImmersion; }

private:
    // +0x9c. Every CSimple can be watched through this embedded Watchable; watchers recover
    // the CSimple by subtracting 0x9c (TractorArm::GetTarget/SetTarget, CEGun's lock).
    CWatchable m_SelfWatchable;    // +0x9c
    unsigned char m_SimpleFlags;  // // +0xa0  bit0 targetable (+0xa1..+0xa3: alignment, never written)
    // +0xa4 / +0xa8: set by update_zones, the smallest physical zone at the object's position
    // (Common ZONE, vftable 063a5094) and that zone's GetImmersion there.
    Universe::IZone* m_CurrentZone; // +0xa4
    float m_ZoneImmersion;        // +0xa8

    IObjDB* m_ObjectDB;           // +0xac
    unsigned m_ID;                // +0xb0
    unsigned m_OwnerPlayer;       // +0xb4
    float m_HitPts;               // +0xb8

protected:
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

private:
    unsigned char m_PadBcSet[0x14 - sizeof(std::set<CacheString, CacheStringLess>)]; // keeps +0xd0

protected:
    // +0xd0 / +0xdc: the lazily-cached center of mass and radius. cache_physical_props
    // (0x062b5ed0) writes both; get_physical_radius_r reads them and recomputes while
    // m_CachedRadius is the ctor's -1.0f sentinel.
    Vector m_CachedCenterOfMass;          // +0xd0 .. +0xdb
    float m_CachedRadius;                 // +0xdc .. +0xdf  -1.0f = not yet cached
    unsigned m_TypeBits;          // +0xe0  arch m_ObjectType after open

    struct LayoutCheck;
};

static_assert(sizeof(CSimple) == 0xe4, "CSimple sizeof 0xe4");

struct CSimple::LayoutCheck
{
    static_assert(offsetof(CSimple, m_SelfWatchable) == 0x9c, "CSimple+0x9c self-watchable");
    static_assert(offsetof(CSimple, m_ObjectDB) == 0xac, "CSimple+0xac IObjDB");
    static_assert(offsetof(CSimple, m_ID) == 0xb0, "CSimple+0xb0 id");
    static_assert(offsetof(CSimple, m_OwnerPlayer) == 0xb4, "CSimple+0xb4 owner");
    static_assert(offsetof(CSimple, m_HitPts) == 0xb8, "CSimple+0xb8 hit_pts");
    static_assert(offsetof(CSimple, m_AttachedDamageObjs) == 0xbc, "CSimple+0xbc attached damage-object set");
    static_assert(offsetof(CSimple, m_CachedCenterOfMass) == 0xd0, "CSimple+0xd0 cached center of mass");
    static_assert(offsetof(CSimple, m_CachedRadius) == 0xdc, "CSimple+0xdc cached radius");
    static_assert(offsetof(CSimple, m_TypeBits) == 0xe0, "CSimple+0xe0 type bits");
};
