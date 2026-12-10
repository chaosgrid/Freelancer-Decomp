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
    // The default member initializers are the original's default constructor, which sets
    // every field here and nothing else.
    struct CreateParms
    {
        unsigned ID = 0;                  // -> m_ID
        IObjDB* ObjDB = nullptr;          // Connect() -> m_ObjectDB
        unsigned OwnerPlayer = 0;         // -> m_OwnerPlayer
        float HitPts = -1.0f;             // -1.0f = archetype max
        Vector Pos{0.0f, 0.0f, 0.0f};     // -> m_WorldPosition
        Matrix Orient{1.0f, 0.0f, 0.0f,
                       0.0f, 1.0f, 0.0f,
                       0.0f, 0.0f, 1.0f}; // -> m_Orientation
        Vector Velocity{0.0f, 0.0f, 0.0f};        // InitPhysics
        Vector AngularVelocity{0.0f, 0.0f, 0.0f}; // InitPhysics
        // The client's CREATESHIP stores its own connection id here when the record is marked
        // by it; every other creator leaves the constructor's 0. No Init reads it.
        unsigned MarkedByPlayerID = 0;
    };

    explicit CSimple(Class objectClass = CLASS_SIMPLE);
    // CObject(other), then CSimple's own fields including m_AttachedDamageObjs; see
    // Simple.cpp.
    CSimple(CSimple const& other);
    virtual ~CSimple();

    CSimple& operator=(CSimple const&) = delete;

    virtual void Init(CreateParms const& parms);  // retail: init
    virtual void CachePhysicalProps();  // retail: cache_physical_props
    // The archetype's name id.
    virtual unsigned GetName() const;  // retail: get_name
    virtual bool IsTargetable() const;  // retail: is_targetable
    virtual void Connect(IObjDB* objDB);  // retail: connect
    virtual void Disconnect(IObjDB* objDB);  // retail: disconnect
    virtual void Open(Archetype::CRootArchetype* arch);  // retail: open
    virtual float GetPhysicalRadiusR(Vector& outCenter) const;  // retail: get_physical_radius_r
    // The archetype's HitPts. Not virtual; nothing overrides it.
    float GetMaxHitPts() const;  // retail: get_max_hit_pts
    // Current hit points.
    float GetHitPts() const;  // retail: get_hit_pts
    // Stores the hit points as given, without clamping.
    virtual void SetHitPts(float newHitPts);  // retail: set_hit_pts
    // Pure, as in the original: every subclass builds its own physics.
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity) = 0;
    // m_HitPts / the archetype's HitPts. A double because the original leaves the quotient
    // unrounded on the x87 stack and its callers compare it there.
    double GetRelativeHealth() const;  // retail: get_relative_health
    // Not virtual. Re-samples the current zone's interference modifier and scales the cached
    // m_ZoneImmersion (set by UpdateZones) with it, clamped to [0,1].
    float GetScannerInterference() const;  // retail: get_scanner_interference
    // CObject::BeamObject, then a refresh of the cached center of mass and radius
    // (CachePhysicalProps).
    // retail: beam_object
    virtual void BeamObject(Vector const& pos, Matrix const& orient, bool attach) override;
    virtual void UnmakePhysical();  // retail: unmake_physical
    unsigned int const& GetID() const;  // retail: get_id
    unsigned int GetType() const;  // retail: get_type
    IObjDB* GetObjectDatabase() const;  // retail: get_object_database
    unsigned int GetOwnerPlayer() const;
    void SetOwnerPlayer(unsigned int playerID);

protected:
    // Protected, as in the original; called from the derived classes' Update().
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

protected:
    // +0x9c. Every CSimple can be watched through this embedded CWatchable; watchers recover
    // the CSimple with FromSelfWatchable (TractorArm::GetTarget/SetTarget, CEGun's lock).
    CWatchable m_SelfWatchable;    // +0x9c
    unsigned char m_SimpleFlags;  // +0xa0  SIMPLE_FLAG_TARGETABLE
    // +0xa4 / +0xa8: set by UpdateZones, the smallest physical zone at the object's position
    // and that zone's GetImmersion there.
    Universe::IZone* m_CurrentZone; // +0xa4
    float m_ZoneImmersion;        // +0xa8

    IObjDB* m_ObjectDB;           // +0xac
    unsigned m_ID;                // +0xb0
    unsigned m_OwnerPlayer;       // +0xb4
    float m_HitPts;               // +0xb8

    // +0xbc: the hardpoint names of the damaged objects already attached to this object.
    // CEqObj::IsDamagedObjAttached looks a name up, CEqObj::AttachingDamagedObj inserts one.
    // The key is compared as the raw CacheString::Value pointer (interned strings), so the
    // ordering is pointer order, not string order (CacheStringLess below). The copy
    // constructor deep-copies it.
    struct CacheStringLess
    {
        bool operator()(CacheString const& left, CacheString const& right) const
        {
            // An unsigned pointer compare, as in the original.
            return left.Value < right.Value;
        }
    };
    std::set<CacheString, CacheStringLess> m_AttachedDamageObjs; // +0xbc
    unsigned char m_PadBcSet[0x14 - sizeof(std::set<CacheString, CacheStringLess>)]; // keeps +0xd0

    // +0xd0 / +0xdc: the lazily-cached center of mass and radius. CachePhysicalProps writes
    // both; GetPhysicalRadiusR reads them and recomputes while m_CachedRadius is the
    // constructor's -1.0f sentinel.
    Vector m_CachedCenterOfMass;          // +0xd0 .. +0xdb
    float m_CachedRadius;                 // +0xdc .. +0xdf  -1.0f = not yet cached
    unsigned m_TypeBits;          // +0xe0  the archetype's ObjectType, set by Open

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
