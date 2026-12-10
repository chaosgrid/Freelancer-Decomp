// The CSrvLoot object wrapper: creation, update, decay, stack splitting and damage of loot floating
// in space.
//
// The class is declared in src/Game/Server/Space/SrvGameObject.h.
//
// Retail: Server.dll, Server\Space\Loot.cpp, class Loot.

#include "SrvGameObject.h"
#include "Common/Constants.h"
#include "Server/StarSystem.h"
#include "Server/Controller.h"
#include "Common/CmnMisc.h"
#include "Common/FLIDMaker.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Common/Loot.h"

#include <cstdlib>
#include <list>
#include <vector>

// Server_ControllerDispatch is pub::Controller::_SendMessage's dispatch core; a target of 0
// broadcasts.

// Constants local to this file.
namespace
{
// The source path every FDUMP of the original's Loot.cpp passes.
char const g_LootCppPath[] = "E:\\FL\\Scratch\\Source\\Server\\Space\\Loot.cpp";
} // namespace

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// Retail: 0x06cf2440
bool CSrvLoot::Create(Archetype::CRootArchetype* arch)
{
    m_Object = CObject::Alloc(CObject::CLASS_LOOT);

    // The CLoot narrowing is applied only to the open() call, with no null test.
    CObject* narrowed = m_Object;
    if (narrowed == nullptr || !IsObjectClass(narrowed, CObject::CLASS_LOOT))
    {
        narrowed = nullptr;
    }
    narrowed->Open(arch);

    Advise(true);

    // Unlike CSrvShip and CSrvSolar, CSrvLoot makes the engine instance after Open and
    // Advise; the engine stores the id in the CObject through
    // IEngineInstance::InitializeInstance.
    arch->CreateInstance(static_cast<IEngineInstance*>(m_Object));

    // No null test on the engine.
    DALib::g_Engine->UpdateInstance(m_Object->GetIndex(), 0, nullptr);

    return GetIndex() != -1;
}

CSrvLoot::~CSrvLoot()
{
}

CSrvLoot::CSrvLoot()
    : m_CheckTimer(0.0f)
    , m_UnseenLife(0.0f)
    , m_DecayAccum(0.0f)
{
    // The original has no constructor of its own: the loot spawner runs
    // CSrvGameObject's and zeroes the three timers inline.
}

// Retail: 0x06d02cb0
bool CSrvLoot::Find(unsigned int const& id)
{
    // Loot is never found by id, it is only ever created.
    (void)id;
    return false;
}

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// Retail: 0x06cf24c0
bool CSrvLoot::Update(float dt)
{
    if (!CSrvGameObject::Update(dt))
        return false;

    // Player-owned loot updates as a dumb (client-driven) object. The CSimple narrowing
    // is not null-tested; the update goes through the unguarded m_Object.
    unsigned int const mode = (Csimple()->GetOwnerPlayer() != 0) ? CObject::UPDATE_DUMB
                                                            : CObject::UPDATE_DEFAULT;
    m_Object->Update(dt, mode);

    UpdateDecay(dt); // result ignored

    if (IsDestroyed())
        return false;

    // Invincible loot never times out.
    if (!IsInvincible())
    {
        // The compare reads the unrounded double sum, not the stored float.
        double const newCheckTimer = (double)dt + (double)m_CheckTimer;
        m_CheckTimer = (float)newCheckTimer;
        m_UnseenLife = m_UnseenLife - dt;
        // Scan only once more than 3 seconds have passed.
        if (newCheckTimer > 3.0)
        {
            // radiusSq is rounded to float; the cursor walks the system's ships.
            float const radiusSq = g_LootUnseenRadius * g_LootUnseenRadius;
            ObjDBCursor cursor(OBJ_SHIP_MASK);
            IObjRW* other = GetOwnerSystem()->GetNext(&cursor);
            while (other != nullptr)
            {
                if (other->IsPlayer())
                {
                    // Summed x, z, then y in double precision; strictly inside the radius
                    // resets the unseen life.
                    Vector const& mine = GetPosition();
                    Vector const& theirs = other->GetPosition();
                    double const dx = (double)theirs.x - (double)mine.x;
                    double const dy = (double)theirs.y - (double)mine.y;
                    double const dz = (double)theirs.z - (double)mine.z;
                    double const distSq = (dx * dx + dz * dz) + dy * dy;
                    if (distSq < (double)radiusSq)
                        m_UnseenLife = g_LootUnseenLifeTime;
                }
                other = GetOwnerSystem()->GetNext(&cursor);
            }

            // Expired loot is removed and the scan timer is left running; otherwise the
            // timer restarts.
            if (m_UnseenLife < 0.0f)
                Destroy(DESTROY_VANISH, GetID());
            else
                m_CheckTimer = 0.0f;
        }
    }

    return !IsDestroyed();
}

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// Retail: 0x06cf2660
bool CSrvLoot::Destroy(int kind, unsigned int objID)
{
    // Controller message OBJECT_DESTROYED with an empty drop list; read order is id,
    // system id, position.
    ObjectDestroyedMessage event;
    event.ObjID = GetID();
    event.KillerID = objID;
    event.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
    event.OwnerPlayer = 0;
    event.Kind = kind;
    event.Position = GetPosition();
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DESTROYED, &event);

    // CSrvGameObject's Destroy; its result is not used.
    CSrvGameObject::Destroy(kind, objID);

    // A real kill also blows the crate up and spills its cargo.
    if (kind == DESTROY_FUSE)
    {
        ExplodeOnDestroy();
        SplitStack();
    }

    return true;
}

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// Retail: 0x06cf2750
void CSrvLoot::ApplyDamageList(DamageList& damage)
{
    // Re-entry is reported, not refused. Retail evaluates the cause string, then the
    // archetype nickname, then the id.
    if (IsInDamageCallback())
    {
        char const* const causeName = DamageList::DmgCauseToString(damage.Cause);
        char const* const archName = Cloot()->GetArchetype()->Nickname.GetString();
        unsigned int const id = GetID();
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: ID(0x%X) Arch(%s): Tried to apply damage of type %s within "
              "another damage callback.",
              g_LootCppPath, 0xa1, id, archName, causeName);
    }

    SetInDamageCallback(true);

    // An empty list skips the entries and the system broadcast.
    if (damage.Count != 0)
    {
        for (std::list<DamageEntry>::iterator it = damage.Entries.begin();
             it != damage.Entries.end(); ++it)
        {
            DamageEntry const& entry = *it;
            if (entry.SubObjID == SUBOBJ_ID_ROOT)
            {
                ApplyRootDamage(entry);
            }
            else if (entry.HitPts > 0.0f)
            {
                // A positive value becomes the current unit's hit points.
                Cloot()->SetContentsHitPts(entry.HitPts);
            }
            else
            {
                // One unit is gone and the next starts at the contents
                // archetype's full hit points.
                Cloot()->SetUnits(Cloot()->GetUnits() - 1);
                Cloot()->SetContentsHitPts(Cloot()->ContentsArch()->HitPts);
            }
        }
        GetOwnerSystem()->DamageObject(this, &damage);
    }

    // The invincibility gate (IsDamageBlocked) can block the kill.
    if (damage.Destroyed && !IsDamageBlocked(damage) && !IsDestroyed())
        Destroy(DESTROY_FUSE, damage.InflictorID);

    SetInDamageCallback(false);
}

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// Retail: 0x06cf2910
bool CSrvLoot::UpdateDecay(float dt)
{
    // Only commodities decay; the CLoot narrowing is not null-tested.
    Archetype::CEquipmentArchetype const* const contents = Cloot()->ContentsArch();
    if (contents->GetClassType() != Archetype::A_CLASS_COMMODITY)
        return true;

    // The product and the sum below stay on the FPU stack, so both compares read the
    // unrounded x87 values.
    double const decay =
        (double)static_cast<Archetype::CCommodityArchetype const*>(Cloot()->ContentsArch())
                                ->GetDecayPerSecond() *
        (double)dt;
    if (!(decay > 0.0))
        return true;

    // More than a whole unit's hit points (strictly greater) takes a unit off.
    double const newAccum = decay + (double)m_DecayAccum;
    m_DecayAccum = (float)newAccum;
    if (!(newAccum > (double)Cloot()->ContentsArch()->HitPts))
        return true;

    if (Cloot()->GetUnits() == 1)
    {
        Destroy(DESTROY_FUSE, GetID());
        return false;
    }

    // Cause LOOT_DECAY with one non-positive SUBOBJ_ID_POWER entry; ApplyDamageList turns
    // that into "one unit fewer".
    {
        DamageList damage;
        damage.Cause = DamageCause::LOOT_DECAY;
        damage.AddDamageEntry(SUBOBJ_ID_POWER, 0.0f, DamageEntry::SubObjFate::NONE);
        ApplyDamageList(damage);
    }

    m_DecayAccum = m_DecayAccum - Cloot()->ContentsArch()->HitPts;
    return true;
}

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// Retail: 0x06cf2b10
void CSrvLoot::ExplodeOnDestroy()
{
    Archetype::CRootArchetype* const arch = Cloot()->GetArchetype();
    IDString const& explosionID = arch->ExplosionArch;
    if (explosionID.IsEmpty())
        return;

    Archetype::Explosion* const explosion = Archetype::GetExplosion(explosionID);
    if (explosion == nullptr)
        return;

    // Needs a radius and at least one of impulse, hull or energy damage above 0.0001.
    double const epsilon = 0.0001;
    if (!((double)explosion->Radius > epsilon))
        return;
    if (!((double)explosion->Impulse > epsilon) &&
        !((double)explosion->HullDamage > epsilon) &&
        !((double)explosion->EnergyDamage > epsilon))
    {
        return;
    }

    ExplosionDamageEvent blast;
    blast.InflictorID = 0;
    blast.SkipCollisionGroup = nullptr;
    blast.ExplodingObjID = GetID();
    blast.Cause = DamageCause::EXPLOSION;
    blast.Position = GetPosition();
    blast.ExplosionArch = explosion;
    GetOwnerSystem()->Explode(blast);
}

// ---------------------------------------------------------------------------
// A destroyed cargo pod spills its units as new loot crates.
// ---------------------------------------------------------------------------
// Retail: 0x06cf2c10
void CSrvLoot::SplitStack()
{
    if (Cloot()->GetArchetype()->GetClassType() != Archetype::A_CLASS_CARGO_POD)
        return;

    // Unsigned compare of the units with the contents' UnitsPerContainer: nothing to split
    // unless strictly more.
    unsigned int remaining = Cloot()->GetUnits();
    unsigned int const perContainer =
        (unsigned int)Cloot()->ContentsArch()->UnitsPerContainer;
    if (!(perContainer < remaining))
        return;

    std::vector<FLootRecord> records;
    FLIDMaker* const maker = FLIDMaker::GetInstance();

    // At most five records, even if units remain.
    int index = 0;
    while (remaining != 0 && index <= 4)
    {
        index = index + 1;

        // Each record starts zeroed (no player to mark, no name id) with CanAITractor set
        // and Mission clear; the rest is written below.
        FLootRecord templateObject = {};
        templateObject.CanAITractor = 1;
        templateObject.Mission = 0;
        records.push_back(templateObject);
        FLootRecord& record = records.back();

        // The maker's dynamic counter, post-incremented, 30 bits.
        record.ID = maker->AllocateObjectID();
        record.ContentsArch = Cloot()->ContentsArch();
        record.ContentsHitPts = Cloot()->GetContentsHitPts();
        record.Count = (int)((remaining > perContainer) ? perContainer : remaining);
        // The crate is the contents' loot appearance.
        Archetype::CEquipmentArchetype* const appearance =
            const_cast<Archetype::CEquipmentArchetype*>(record.ContentsArch)->GetLootAppearance();
        record.Arch = appearance;
        record.HitPts = appearance->HitPts;
        record.Position = GetPosition();
        record.Orientation = GetTransform().rotation;
        record.Velocity = GetVelocity();

        // Random push: rand() * 2^-15 kept as a double and doubled, times
        // RandomOnUnitSphere (stored as floats), times 10.
        int const speedRoll = rand();
        double const speed = (double)speedRoll * (1.0 / 32768.0);
        Vector const direction = RandomOnUnitSphere();
        double const speed2 = speed + speed;
        Vector push;
        push.x = (float)(speed2 * (double)direction.x);
        push.y = (float)(speed2 * (double)direction.y);
        push.z = (float)(speed2 * (double)direction.z);
        Vector kick;
        kick.x = (float)((double)push.x * 10.0);
        kick.y = (float)((double)push.y * 10.0);
        kick.z = (float)((double)push.z * 10.0);
        record.Velocity.x = (float)((double)kick.x +
                                               (double)record.Velocity.x);
        record.Velocity.y = (float)((double)kick.y +
                                               (double)record.Velocity.y);
        record.Velocity.z = (float)((double)kick.z +
                                               (double)record.Velocity.z);

        // Spin about the crate's first column, scaled by rand() * 2^-15 * 0.8 - 0.4 in
        // double, the scale rounded to float.
        Matrix const& rot = record.Orientation;
        int const spinRollA = rand();
        float const spinA = (float)(
            (double)spinRollA * (1.0 / 32768.0) * 0.8 - 0.4);
        Vector spinX;
        spinX = {(float)((double)rot.e[0][0] * (double)spinA),
                 (float)((double)rot.e[1][0] * (double)spinA),
                 (float)((double)rot.e[2][0] * (double)spinA)};

        // The same about the third column.
        int const spinRollB = rand();
        float const spinB = (float)(
            (double)spinRollB * (1.0 / 32768.0) * 0.8 - 0.4);
        Vector spinZ;
        spinZ = {(float)((double)rot.e[0][2] * (double)spinB),
                 (float)((double)rot.e[1][2] * (double)spinB),
                 (float)((double)rot.e[2][2] * (double)spinB)};

        record.AngularVelocity.x =
            (float)((double)spinX.x + (double)spinZ.x);
        record.AngularVelocity.y =
            (float)((double)spinX.y + (double)spinZ.y);
        record.AngularVelocity.z =
            (float)((double)spinX.z + (double)spinZ.z);

        remaining = remaining - (unsigned int)record.Count;
    }

    // The system's loot spawner in mode 2; this crate's id is read only after the emptiness
    // test.
    if (!records.empty())
    {
        int const count = (int)records.size();
        GetOwnerSystem()->CreateLoot(GetID(), 2, &records[0], count);
    }
}

// Retail: 0x06d08eb0
unsigned int CSrvLoot::GetTypeBits() const
{
    return OBJ_LOOT;
}

CLoot* CSrvLoot::Cloot() const
{
    CObject* obj = Cobj();
    if (obj == nullptr)
        return nullptr;
    if (!IsObjectClass(obj, CObject::CLASS_LOOT))
        return nullptr;
    return static_cast<CLoot*>(obj);
}
