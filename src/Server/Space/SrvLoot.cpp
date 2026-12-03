// The Loot object wrapper: creation, update, decay, stack splitting and damage of loot floating
// in space.
//
// The class is declared in src/Server/Space/SrvGameObject.h.
//
// Retail: Server.dll, Server\Space\Loot.cpp (06cf24c0..06cf2c03).

#include "SrvGameObject.h"
#include "Common/Constants.h"
#include "Server/StarSystem.h"   // StarSystem::explode / FindObject, StarSystem::DamageObject
#include "Server/Controller.h"
#include "Common/CmnMisc.h"    // LOOT_UNSEEN_*, SUBOBJ_ID_ROOT / SUBOBJ_ID_POWER
#include "Common/FLIDMaker.h"      // ID_String::IsEmpty / get_string
#include "DACOM/DACOM.h"          // FDUMP
#include "DALib/DALib.h"          // DALib::g_Engine (Loot::create)
#include "EngBase/EngBase.h"      // IEngine +0x6c
#include "Common/Loot.h"

#include <cstdlib>
#include <list>
#include <vector>

// Server_ControllerDispatch is pub::Controller::_SendMessage's dispatch core; retail
// FUN_06d43650 is `_SendMessage(0 /* broadcast */, MsgId, MsgData)`.

namespace
{
// .rdata:06d65f9c -- the __FILE__ every Loot.cpp FDUMP passes.
char const g_LootCppPath[] = "E:\\FL\\Scratch\\Source\\Server\\Space\\Loot.cpp";
} // namespace

// ---------------------------------------------------------------------------
// FUN_06cf2440 -- vtable +0x164.
// ---------------------------------------------------------------------------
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

    // Unlike Ship/Solar, Loot makes the engine instance after open and advise; the engine
    // stores the id at CObject+4 through IEngineInstance::initialize_instance.
    arch->CreateInstance(static_cast<IEngineInstance*>(m_Object));

    // No null test on the engine.
    DALib::g_Engine->UpdateInstance(m_Object->m_EngineInstanceID, 0, nullptr);

    return GetIndex() != -1;
}

CSrvLoot::~CSrvLoot()
{
}

// ---------------------------------------------------------------------------
// Loot -- create .text:06cf2440
// ---------------------------------------------------------------------------

CSrvLoot::CSrvLoot()
    : m_CheckTimer(0.0f)
    , m_UnseenLife(0.0f)
    , m_DecayAccum(0.0f)
{
    // Retail has no Loot constructor of its own: the spawner FUN_06d08a40 runs
    // GameObject's (FUN_06cee360), zeroes +0x60/+0x64/+0x68 and stores the
    // three Loot vtables.
}

// Loot::create (.text:06cf2440) lives in SrvLoot.cpp.

bool CSrvLoot::Find(unsigned int const& id)
{
    // .text:06d02cb0, the shared "return false" ICF body: a Loot is never found
    // by id, it is only ever created.
    (void)id;
    return false;
}

// ---------------------------------------------------------------------------
// LAB_06cf24c0 -- vtable +0x16c.
// ---------------------------------------------------------------------------
bool CSrvLoot::Update(float dt)
{
    if (!CSrvGameObject::Update(dt))
        return false;

    // Player-owned loot updates as a dumb (client-driven) object. The CSimple narrowing
    // (+0xb4) is not null-tested; the update goes through the raw CBase::Object.
    unsigned int const mode = (Csimple()->m_OwnerPlayer != 0) ? CObject::UPDATE_DUMB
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
        // Scan only once more than 3.0f (.rdata:06d65f90) seconds have passed.
        if (newCheckTimer > 3.0)
        {
            // RadiusSq is rounded to float; the IObjDB cursor {0, 0, 0x7f0000} walks the
            // system's ships.
            float const radiusSq = g_LootUnseenRadius * g_LootUnseenRadius;
            unsigned int cursor[3];
            cursor[0] = 0;
            cursor[1] = 0;
            cursor[2] = OBJ_SHIP_MASK;
            IObjRW* other = m_OwnerSystem->GetNext(cursor);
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
                other = m_OwnerSystem->GetNext(cursor);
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
// FUN_06cf2660 -- vtable +0x158.
// ---------------------------------------------------------------------------
bool CSrvLoot::Destroy(int kind, unsigned int objID)
{
    // Controller message 0x39 with an empty drop list; read order is id, system id
    // (FUN_06d06cd0), position.
    ObjectDestroyedEvent event;
    event.objID = GetID();
    event.killerID = objID;
    event.systemID = m_OwnerSystem->m_SystemInfo->m_NicknameID;
    event.ownerPlayer = 0;
    event.kind = kind;
    event.position = GetPosition();
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DESTROYED, &event);

    // GameObject's destroy (FUN_06cee630); its result is not used.
    CSrvGameObject::Destroy(kind, objID);

    // A real kill also blows the crate up and spills its cargo.
    if (kind == DESTROY_FUSE)
    {
        ExplodeOnDestroy(); // FUN_06cf2b10
        SplitStack();        // FUN_06cf2c10
    }

    return true;
}

// ---------------------------------------------------------------------------
// FUN_06cf2750 -- vtable +0x188.
// ---------------------------------------------------------------------------
void CSrvLoot::ApplyDamageList(DamageList& damage)
{
    // Re-entry is reported, not refused. Retail evaluates the cause string, then the
    // archetype nickname, then the id.
    if (IsInDamageCallback())
    {
        char const* const causeName = DamageList::DmgCauseToString(damage.m_Cause);
        char const* const archName = Cloot()->GetArchetype()->m_Nickname.GetString();
        unsigned int const id = GetID();
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: ID(0x%X) Arch(%s): Tried to apply damage of type %s within "
              "another damage callback.",
              g_LootCppPath, 0xa1, id, archName, causeName);
    }

    SetInDamageCallback(true);

    // An empty list skips the entries and the system broadcast.
    if (damage.m_Count != 0)
    {
        for (std::list<DamageEntry>::iterator it = damage.m_Entries.begin();
             it != damage.m_Entries.end(); ++it)
        {
            DamageEntry const& entry = *it;
            if (entry.m_SubObjID == SUBOBJ_ID_ROOT)
            {
                ApplyRootDamage(entry);
            }
            else if (entry.m_HitPts > 0.0f)
            {
                // A positive value becomes the current unit's hit points (CLoot+0xf4).
                Cloot()->m_ContentsHitPts = entry.m_HitPts;
            }
            else
            {
                // One unit is gone (CLoot+0xf0) and the next starts at the contents
                // archetype's full hit points.
                Cloot()->m_Units = Cloot()->m_Units - 1;
                Cloot()->m_ContentsHitPts = Cloot()->m_ContentsArch->m_HitPts;
            }
        }
        // FUN_06d0b800.
        m_OwnerSystem->DamageObject(this, &damage);
    }

    // The invincibility gate (+0x1b8) can block the kill.
    if (damage.m_Destroyed && !IsDamageBlocked(damage) && !IsDestroyed())
        Destroy(DESTROY_FUSE, damage.m_InflictorID);

    SetInDamageCallback(false);
}

// ---------------------------------------------------------------------------
// FUN_06cf2910.
// ---------------------------------------------------------------------------
bool CSrvLoot::UpdateDecay(float dt)
{
    // Only commodities decay; the CLoot narrowing is not null-tested.
    Archetype::CEquipmentArchetype const* const contents = Cloot()->m_ContentsArch;
    if (contents->GetClassType() != Archetype::A_CLASS_COMMODITY)
        return true;

    // The product and the sum below stay on the FPU stack, so both compares read the
    // unrounded x87 values.
    double const decay =
        (double)static_cast<Archetype::CCommodityArchetype const*>(Cloot()->m_ContentsArch)
                                ->GetDecayPerSecond() *
        (double)dt;
    if (!(decay > 0.0))
        return true;

    // More than a whole unit's hit points (strictly greater) takes a unit off.
    double const newAccum = decay + (double)m_DecayAccum;
    m_DecayAccum = (float)newAccum;
    if (!(newAccum > (double)Cloot()->m_ContentsArch->m_HitPts))
        return true;

    if (Cloot()->m_Units == 1)
    {
        Destroy(DESTROY_FUSE, GetID());
        return false;
    }

    // Cause 0x14 with one non-positive SUBOBJ_ID_POWER entry; ApplyDamageList (+0x188)
    // turns that into "one unit fewer".
    {
        DamageList damage;
        damage.m_Cause = DamageCause::LOOT_DECAY;
        damage.AddDamageEntry(SUBOBJ_ID_POWER, 0.0f, DamageEntry::SubObjFate::NONE);
        ApplyDamageList(damage);
    }

    m_DecayAccum = m_DecayAccum - Cloot()->m_ContentsArch->m_HitPts;
    return true;
}

// ---------------------------------------------------------------------------
// FUN_06cf2b10.
// ---------------------------------------------------------------------------
void CSrvLoot::ExplodeOnDestroy()
{
    // explosion_arch is Root+0x24.
    Archetype::CRootArchetype* const arch = Cloot()->GetArchetype();
    IDString const& explosionID = arch->m_ExplosionArch;
    if (explosionID.IsEmpty())
        return;

    Archetype::Explosion* const explosion = Archetype::GetExplosion(explosionID);
    if (explosion == nullptr)
        return;

    // Needs a radius and at least one of impulse, hull or energy damage (double 0.0001 at
    // .rdata:06d65190).
    double const epsilon = 0.0001;
    if (!((double)explosion->m_Radius > epsilon))
        return;
    if (!((double)explosion->m_Impulse > epsilon) &&
        !((double)explosion->m_HullDamage > epsilon) &&
        !((double)explosion->m_EnergyDamage > epsilon))
    {
        return;
    }

    // StarSystem::explode (FUN_06d0b260).
    ExplosionDamageEvent blast;
    blast.inflictorID = 0;
    blast.skipCollisionGroup = nullptr;
    blast.explodingObjID = GetID();
    blast.cause = DamageCause::EXPLOSION;
    blast.position = GetPosition();
    blast.explosion = explosion;
    m_OwnerSystem->Explode(blast);
}

// ---------------------------------------------------------------------------
// FUN_06cf2c10: a destroyed CargoPod spills its units as new loot crates.
// ---------------------------------------------------------------------------
void CSrvLoot::SplitStack()
{
    if (Cloot()->GetArchetype()->GetClassType() != Archetype::A_CLASS_CARGO_POD)
        return;

    // Unsigned compare of Units (CLoot+0xf0) with m_UnitsPerContainer (ContentsArch+0x64):
    // nothing to split unless strictly more.
    unsigned int remaining = Cloot()->m_Units;
    unsigned int const perContainer =
        (unsigned int)Cloot()->m_ContentsArch->m_UnitsPerContainer;
    if (!(perContainer < remaining))
        return;

    // 0x6c-byte records.
    std::vector<FLootRecord> records;
    FLIDMaker* const maker = FLIDMaker::GetInstance();

    // At most five records, even if units remain.
    int index = 0;
    while (remaining != 0 && index <= 4)
    {
        index = index + 1;

        // FUN_06cf3040 appends a template: first eight dwords zero (no player to mark, +0x18,
        // no name id, +0x1c), +0x68 = 1, +0x69 = 0; the rest is written below.
        FLootRecord templateObject = {};
        templateObject.canAITractor = 1;
        templateObject.mission = 0;
        records.push_back(templateObject);
        FLootRecord& record = records.back();

        // The maker's dynamic counter, post-incremented, 30 bits.
        record.id = maker->AllocateObjectID();
        // CLoot+0xec / +0xf4.
        record.contentsArch = Cloot()->m_ContentsArch;
        record.contentsHitPts = Cloot()->m_ContentsHitPts;
        record.count = (int)((remaining > perContainer) ? perContainer : remaining);
        // The crate is the contents' loot appearance (Equipment vt+0x1c).
        Archetype::CEquipmentArchetype* const appearance =
            const_cast<Archetype::CEquipmentArchetype*>(record.contentsArch)->GetLootAppearance();
        record.arch = appearance;
        record.hitPts = appearance->m_HitPts;
        record.position = GetPosition();
        record.orientation = GetTransform().rotation;
        record.velocity = GetVelocity();

        // Random push: rand() * 2^-15 (.rdata:06d656b8) kept as a double and doubled, times
        // random_on_unit_sphere (stored as floats), times 10.0f (.rdata:06d65f98).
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
        record.velocity.x = (float)((double)kick.x +
                                               (double)record.velocity.x);
        record.velocity.y = (float)((double)kick.y +
                                               (double)record.velocity.y);
        record.velocity.z = (float)((double)kick.z +
                                               (double)record.velocity.z);

        // Spin about the crate's first column, scaled by rand() * 2^-15 * 0.8 - 0.4
        // (doubles at .rdata:06d656b0 / 06d656a8), the scale rounded to float.
        Matrix const& rot = record.orientation;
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

        // Record +0x5c.
        record.angularVelocity.x =
            (float)((double)spinX.x + (double)spinZ.x);
        record.angularVelocity.y =
            (float)((double)spinX.y + (double)spinZ.y);
        record.angularVelocity.z =
            (float)((double)spinX.z + (double)spinZ.z);

        remaining = remaining - (unsigned int)record.count;
    }

    // The system's loot spawner (FUN_06d08a40) in mode 2; retail reads this crate's id only
    // after the emptiness test.
    if (!records.empty())
    {
        int const count = (int)records.size();
        m_OwnerSystem->CreateLoot(GetID(), 2, &records[0], count);
    }
}

// .text:06d08eb0.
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
