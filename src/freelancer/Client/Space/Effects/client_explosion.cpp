// The Action_Explode action: runs the effects, debris and shatter of an exploding game object.
//
// The class is declared in client_explosion.h. PickExplosionDebrisArch picks a debris archetype
// for the shatter and for the innards.
//
// Retail: freelancer.exe, Client\space\explosion.cpp.

#include "Space/Effects/client_explosion.h"

#include "DALib/DALib.h"
#include "Common/client_cliobj.h"         // Archetype::HookUpInstanceTreeMaterials (FUN_00425480)
#include "Space/client_debris.h"         // DebrisArch, the Debris gameobj factories
#include "Space/client_gameobj.h"
#include "Space/client_objdb.h"          // ClientObjDB_GetKindHead (FUN_00540fc0)
#include "Common/CmnMisc.h"           // random_on_unit_sphere / random_inside_sphere
#include "Common/PhySys.h"
#include "Common/Universe.h"       // Archetype::GetSimpleID / GetSimple
#include "DACOM/DACOM.h"                 // FDUMP
#include "EngBase/EngBase.h"
#include "Space/HUD/hud_damage_indicator.h"  // GetHUDDamageIndicator (DAT_00674a10), FUN_004d6f00
#include "Space/Effects/particle_effect.h"       // CliCreateEffectWorldOneShot (FUN_00503f40)
#include "Space/player_behavior.h"       // GetPlayerObjRW (FUN_0054baf0)
#include "Space/Environment/star_sys.h"              // StarSysGetActiveSystemID (FUN_00554e90)
#include "Common/Graphics/vis_effect_arch.h"       // FindEffectArch (FUN_0040f080)
#include "X86Math/X86Math.h"               // Transform

#include <cmath>
#include <cstdlib>
#include <cstring>

static_assert(sizeof(CAction_Explode) == 0x28, "CAction_Explode is IAction::operator new(0x28)");

namespace
{
    char const g_ExplosionSourceFile[] = "E:\\FL\\Scratch\\Source\\Client\\space\\explosion.cpp";

    // DAT_005caeec: 1/32768, the rand() scale.
    constexpr float RAND_SCALE = 3.0517578125e-05f;
    // DAT_005de598: the piece mass per unit of radius.
    constexpr float PIECE_MASS_PER_RADIUS = 200.0f;
    // DAT_005de590 (double): the share of the radius the shatter piece's sphere gets.
    constexpr double PIECE_SPHERE_SCALE = 0.65;
    // DAT_005dbc98 (double): below this centre distance a piece flies off in a random
    // direction.
    constexpr double PIECE_MIN_DISTANCE = 0.0001;
    // DAT_005cbf58 (double): the scatter radius as a share of debris_impulse.
    constexpr double PIECE_SCATTER_SHARE = 0.25;

    // The Gameobj's object narrowed by (m_ObjectClass & Mask) == Mask, null otherwise -- the
    // tests every call site here inlines.
    CObject* NarrowGameobjObject(CClientGameobj* gameobj, unsigned mask)
    {
        if (gameobj == nullptr)
            return nullptr;
        CObject* const obj = gameobj->m_Object;
        if (obj == nullptr || ((unsigned)obj->m_ObjectClass & mask) != mask)
            return nullptr;
        return obj;
    }

    // FUN_0054baf0 -- the player's IObjRW is the player's Gameobj (IObjRW is its first base).
    CClientGameobj* PlayerGameobj()
    {
        return static_cast<CClientGameobj*>(GetPlayerObjRW());
    }
}

// ===========================================================================
// Action_Explode
// ===========================================================================

CAction_Explode::CAction_Explode(Archetype::Explosion* inArch, CClientGameobj* inGameobj,
                               Vector const& inPos)
    : m_Arch(inArch), m_Gameobj(inGameobj), m_Pos(inPos), m_Lifetime(0.0f), m_Elapsed(-1.0f),
      m_PrevElapsed(-1.0f)
{
    // Inlined in FUN_005361e0.
    float const lifetimeMin = m_Arch->m_Lifetime;    // +0x18
    float const lifetimeMax = m_Arch->m_LifetimeMax; // +0x1c
    m_Lifetime = (float)rand() * RAND_SCALE * (lifetimeMax - lifetimeMin) +
               lifetimeMin;
}

CAction_Explode::~CAction_Explode()
{
    // FUN_00536430: IAction::~IAction; the deleting form frees through IAction::operator delete.
}

CAction_Explode* CAction_Explode::Create(Archetype::Explosion* arch, CClientGameobj* gameobj,
                                       Vector const* pos)
{
    // FUN_005361e0.
    CAction_Explode* const action = new CAction_Explode(arch, gameobj, *pos);

    // The impulse reaches the player's ship unless it is the one exploding, then every Gameobj
    // of ObjDB kind 10 (Debris) and kind 9.
    if (arch->m_Impulse > 0.0f)
    {
        CClientGameobj* const player = PlayerGameobj();
        if (player != nullptr)
        {
            unsigned const ownerID = gameobj->GetID();
            if (player->GetID() != ownerID)
                action->ApplyImpulse(player);
        }
        int kind = (int)ClientGameobjKind::DEBRIS;
        CClientGameobj* go = ClientObjDB_GetKindHead(&kind);
        while (go != nullptr)
        {
            action->ApplyImpulse(go);
            go = go->m_ListNext;
        }
        kind = (int)ClientGameobjKind::DYNAMIC_ASTEROID;
        go = ClientObjDB_GetKindHead(&kind);
        while (go != nullptr)
        {
            action->ApplyImpulse(go);
            go = go->m_ListNext;
        }
    }

    // A damaging blast whose radius reaches the player's (other) ship's physical sphere flashes
    // the HUD damage indicator towards it (the radius pushed as its second argument is unread).
    if (arch->m_HullDamage > 0.0f || arch->m_EnergyDamage > 0.0f)
    {
        CClientGameobj* const player = PlayerGameobj();
        if (player != nullptr)
        {
            unsigned const playerID = player->GetID();
            if (playerID != gameobj->GetID())
            {
                float playerRadius = 0.0f;
                Vector playerCenter;
                player->GetPhysicalRadius(playerRadius, playerCenter);
                float const reach = playerRadius + arch->m_Radius;
                float const dx = action->m_Pos.x - playerCenter.x;
                float const dy = action->m_Pos.y - playerCenter.y;
                float const dz = action->m_Pos.z - playerCenter.z;
                // Summed dx, dz, dy; strictly greater only.
                if (reach * reach > dx * dx + dz * dz + dy * dy)
                {
                    CHUD_DamageIndicator* const indicator = GetHUDDamageIndicator();
                    if (indicator != nullptr)
                    {
                        indicator->FlashTowardsPoint(&action->m_Pos, arch->m_Radius);
                    }
                }
            }
        }
    }

    // The first update, with no time passed.
    action->Update(0.0f);
    return action;
}

bool CAction_Explode::LifetimeEndedThisTick() const
{
    // The lifetime is now <= 0 and either this is the first tick or it was still above 0
    // before it. Retail spells this out inline for a negative effect delay, a negative innards
    // start time and the death. Comparisons are ordered (NaN fails).
    if (!(m_Lifetime <= 0.0f))
        return false;
    // The first tick (m_PrevElapsed is still the -1.0f bit pattern).
    if (m_PrevElapsed == -1.0f)
        return true;
    return m_Elapsed - m_PrevElapsed + m_Lifetime > 0.0f;
}

bool CAction_Explode::DelayReachedThisTick(float delay) const
{
    // Inlined in retail for each effect and for the innards. A delay below 0 or NaN takes the
    // lifetime test.
    if (!(delay >= 0.0f))
        return LifetimeEndedThisTick();
    if (!(m_PrevElapsed < delay))
        return false;
    return m_Elapsed >= delay;
}

bool CAction_Explode::Update(float dt)
{
    // FUN_00536460. The Gameobj is done (slot 86) -- the action is too.
    if (m_Gameobj->IsDead())
        return false;

    // Elapsed = Dt the first time (still the -1.0f pattern).
    m_PrevElapsed = m_Elapsed;
    if (m_Elapsed == -1.0f)
        m_Elapsed = dt;
    else
        m_Elapsed = dt + m_Elapsed;
    m_Lifetime = m_Lifetime - dt;

    // Every effect whose delay was reached starts as a world one-shot at the blast point with
    // the Gameobj's orientation and velocity (DAT_00674c60, no companion).
    std::vector<Archetype::ExplosionEffect> const& effects = m_Arch->m_Effects;
    size_t index = 0;
    for (index = 0; index < effects.size(); ++index)
    {
        Archetype::ExplosionEffect const& effect = effects[index];
        if (!DelayReachedThisTick(effect.strength))                       // node +0x0c
            continue;
        // Both read before the id test.
        Transform const& gameobjXform = m_Gameobj->GetTransform();
        Transform world;
        world.rotation = gameobjXform.rotation;
        world.translation = m_Pos;
        Vector const velocity = m_Gameobj->GetVelocity();
        if (effect.fx.IsEmpty())                                          // node +0x08
            continue;
        CliCreateEffectWorldOneShot(FindEffectArch(&effect.fx.m_ID), &world, &velocity.x,
                                    nullptr);
    }

    if (m_Arch->m_InnardsDebrisNum > 0.0f &&
        DelayReachedThisTick(m_Arch->m_InnardsDebrisStartTime))
        SpawnInnardsDebris();

    // The lifetime ran out this tick: unless process = none (2) the Gameobj is finished
    // (slot 87), and process = shatter (0) breaks it up.
    if (!LifetimeEndedThisTick())
        return !(m_Lifetime <= 0.0f);

    if (m_Arch->m_Process != Archetype::Explosion::PROCESS_NONE)
        m_Gameobj->MarkForRemoval(true);
    if (m_Arch->m_Process == Archetype::Explosion::PROCESS_SHATTER)
        Shatter();

    // Still running while Lifetime > 0 (or NaN).
    return !(m_Lifetime <= 0.0f);
}

void CAction_Explode::ApplyImpulse(CClientGameobj* target)
{
    // FUN_005366a0. The target's object narrowed by class & 1 -- no null test on the result.
    CObject* const simple = NarrowGameobjObject(target, CObject::CLASS_OBJECT);
    Vector const center = simple->GetCenterOfMass();

    // Strictly inside the blast radius only.
    float const radius = m_Arch->m_Radius;
    float const dx = center.x - m_Pos.x;
    float const dy = center.y - m_Pos.y;
    float const dz = center.z - m_Pos.z;
    if (!(radius * radius > dz * dz + dy * dy + dx * dx))
        return;

    // The direction away from the blast, normalised; a centre exactly on the blast point takes
    // random_on_unit_sphere.
    Vector direction;
    direction.x = center.x - m_Pos.x;
    direction.y = center.y - m_Pos.y;
    direction.z = center.z - m_Pos.z;
    float const lengthSq =
        direction.z * direction.z + direction.y * direction.y + direction.x * direction.x;
    if (lengthSq == 0.0f)
    {
        direction = RandomOnUnitSphere();
    }
    else
    {
        float const invLength = 1.0f / std::sqrt(lengthSq);              // DAT_005c75dc = 1.0f
        direction.x = direction.x * invLength;
        direction.y = direction.y * invLength;
        direction.z = direction.z * invLength;
    }

    // Applied at the blast point when the object has a physics body.
    float const impulse = m_Arch->m_Impulse;
    direction.x = direction.x * impulse;
    direction.y = direction.y * impulse;
    direction.z = direction.z * impulse;
    if (simple->m_BodyPtr != nullptr)
        PhySys::AddImpulseAtPoint(simple, direction, m_Pos);
}

void CAction_Explode::Shatter()
{
    // FUN_00536800. Every piece of the Gameobj's instance tree, at most num_child_pieces.
    long const rootInstance = m_Gameobj->GetIndex();
    std::vector<CObject*> pieces;
    CollectChildPieces(rootInstance, m_Arch->m_NumChildPieces, pieces);

    size_t index = 0;
    for (index = 0; index < pieces.size(); ++index)
    {
        CObject* const piece = pieces[index];

        // A piece with no radius is released.
        Vector radiusCenter;
        if (!(piece->GetPhysicalRadiusR(radiusCenter) > 0.0f))
        {
            piece->Release();
            continue;
        }

        // Its debris record, drawn from debris_type.
        DebrisArch* const debrisArch = PickExplosionDebrisArch(&m_Arch->m_DebrisTypes);
        if (debrisArch == nullptr)
            continue;

        // A piece with no physics body gets a sphere: mass = radius *
        // 200, the default damping, type 2 with collisions on, no inertia, the current system,
        // and the exploding object's collision group as the name; sphere radius = radius * 0.65.
        if (piece->m_BodyPtr == nullptr)
        {
            PhySys::CreateParms parms;
            std::memset(&parms, 0, sizeof(parms));
            parms.mass = 1.0f;
            parms.linearDamping = PhySys::g_DefaultLinearDamping;
            parms.angularDamping.x = PhySys::g_DefaultAngularDamping.x;
            parms.angularDamping.y = PhySys::g_DefaultAngularDamping.y;
            parms.angularDamping.z = PhySys::g_DefaultAngularDamping.z;
            parms.systemID = 0;
            parms.type = 2;
            parms.physicalUnmoveable = 0;
            parms.enableCollisions = 1;
            parms.hasInertia = 0;
            parms.inertia = {0.0f, 0.0f, 0.0f};
            parms.name[0] = '\0';
            Vector massCenter;
            parms.mass = piece->GetPhysicalRadiusR(massCenter) * PIECE_MASS_PER_RADIUS;
            parms.systemID = StarSysGetActiveSystemID();
            // The exploding object's collision group copied into the name (an inline strcpy,
            // no length limit).
            char const* group = PhySys::GetCollisionGroup(NarrowGameobjObject(m_Gameobj, CObject::CLASS_OBJECT));
            char* out = parms.name;
            char ch = '\0';
            do
            {
                ch = *group;
                ++group;
                *out = ch;
                ++out;
            } while (ch != '\0');
            Vector sphereCenter;
            float const sphereRadius = (float)(
                (double)piece->GetPhysicalRadiusR(sphereCenter) *
                PIECE_SPHERE_SCALE);
            PhySys::BuildIVPSphere(piece, sphereRadius, parms);
        }

        CreateDebrisGameobjForObject(piece, debrisArch);

        // The direction from the Gameobj's centre of mass to the piece's; the Gameobj's
        // velocity is read between the two.
        Vector const gameobjCenter = m_Gameobj->GetCenterOfMass();
        Vector const gameobjVelocity = m_Gameobj->GetVelocity();
        Vector const pieceCenter = PhySys::GetCenterOfMass(piece);
        Vector direction;
        direction.x = pieceCenter.x - gameobjCenter.x;
        direction.y = pieceCenter.y - gameobjCenter.y;
        direction.z = pieceCenter.z - gameobjCenter.z;

        // Strictly closer than 0.0001: a random direction.
        double const dy = (double)direction.y;
        double const dz = (double)direction.z;
        double const dx = (double)direction.x;
        double const distance = std::sqrt(dy * dy + dz * dz + dx * dx);
        if (distance < PIECE_MIN_DISTANCE)
            direction = RandomOnUnitSphere();

        // Scaled to debris_impulse, plus a random point inside a sphere of a quarter of it.
        float const debrisImpulse = m_Arch->m_DebrisImpulse;
        float const length = std::sqrt(
            direction.y * direction.y + direction.z * direction.z + direction.x * direction.x);
        float const scale = debrisImpulse / length;
        direction.x = direction.x * scale;
        direction.y = direction.y * scale;
        direction.z = direction.z * scale;
        Vector const scatter = RandomInsideSphere(
            (float)((double)debrisImpulse * PIECE_SCATTER_SHARE));
        direction.x = direction.x + scatter.x;
        direction.y = direction.y + scatter.y;
        direction.z = direction.z + scatter.z;

        PhySys::AddToVelocity(piece, gameobjVelocity);
        if (piece->m_BodyPtr != nullptr)
            PhySys::LinearImpulse(piece, direction, 1.0f);
        PhySys::AddToAngularVelocityOS(piece, RandomInsideSphere(2.0f));
    }
}

void CAction_Explode::CollectChildPieces(long instance, int maxPieces,
                                        std::vector<CObject*>& pieces)
{
    // FUN_00536c20. `this` is not read.
    IEngine* const engine = DALib::g_Engine;
    const InstanceIndex inst = instance;

    // An instance with children: each child is collected (which detaches it) and the first
    // child is asked for again until there is none.
    InstanceIndex child = engine->GetRelatedInstance(inst, 1, INVALID_INSTANCE_INDEX);
    if (child != INVALID_INSTANCE_INDEX)
    {
        do
        {
            CollectChildPieces(reinterpret_cast<long>(child), maxPieces, pieces);
            child = engine->GetRelatedInstance(inst, 1, INVALID_INSTANCE_INDEX);
        } while (child != INVALID_INSTANCE_INDEX);
        return;
    }

    // A leaf: the root (no parent) stays; any other leaf is detached from its parent after both
    // owners are read.
    const InstanceIndex parent = engine->GetInstanceParent(inst);
    if (parent == INVALID_INSTANCE_INDEX)
        return;
    CObject* const owner = static_cast<CObject*>(engine->GetInstanceUserData(inst));
    CObject* const parentOwner = static_cast<CObject*>(engine->GetInstanceUserData(parent));
    engine->DestroyJoint(parent, inst);

    // The piece count compares unsigned.
    if (owner == parentOwner)
    {
        // A part of the parent's own object: a new object for it, opened on the parent object's
        // archetype, while there is room; else the instance is destroyed.
        if (pieces.size() < (unsigned)maxPieces)
        {
            CObject* const piece = CObject::Alloc(CObject::CLASS_OBJECT);
            engine->SetInstanceTransform(inst, static_cast<IEngineInstance*>(piece));
            piece->Open(parentOwner->GetArchetype());
            pieces.push_back(piece);
        }
        else
        {
            engine->DestroyInstance(inst);
        }
        return;
    }

    // An object of its own. While there is room: a body in mode 2 is
    // detached from the compound (the default damping, mass = radius * 200, no inertia) and
    // its collisions turned on, any other is deactivated; then it is collected. Without room it
    // is released.
    if (pieces.size() < (unsigned)maxPieces)
    {
        if (owner->m_PhysicsControlMode == 2)
        {
            PhySys::DetachParms parms;
            std::memset(&parms, 0, sizeof(parms));
            parms.linearDamping = PhySys::g_DefaultLinearDamping;
            parms.angularDamping = PhySys::g_DefaultAngularDamping;
            parms.mass = 1.0f;
            parms.hasInertia = 0;
            parms.inertia = {0.0f, 0.0f, 0.0f};
            parms.name[0] = '\0';
            Vector center;
            parms.mass = owner->GetPhysicalRadiusR(center) * PIECE_MASS_PER_RADIUS;
            PhySys::Detach(owner, parms);
            owner->EnableCollisionsR(true);
        }
        else
        {
            PhySys::DeactivatePhysics(owner);
        }
        pieces.push_back(owner);
    }
    else
    {
        owner->Release();
    }
}

void CAction_Explode::SpawnInnardsDebris()
{
    // FUN_00536fb0. The spawn radius: innards_debris_radius when it is > 0, else the Gameobj's
    // physical radius (class & 1 narrowing, no null test).
    CObject* const simple = NarrowGameobjObject(m_Gameobj, CObject::CLASS_OBJECT);
    Vector radiusCenter;
    float spawnRadius = simple->GetPhysicalRadiusR(radiusCenter);
    if (m_Arch->m_InnardsDebrisRadius > 0.0f)
        spawnRadius = m_Arch->m_InnardsDebrisRadius;

    // No innards_debris_object entries is an error. The count goes to FDUMP as the double it
    // was pushed as (the format says %d).
    std::vector<unsigned> const& objects = m_Arch->m_InnardsDebrisObjects;
    int const objectCount = (int)objects.size();
    if (objectCount <= 0)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: [Explosion] %s has innards_debris_num = %d, but has no "
              "'innards_debris_object =' entries",
              g_ExplosionSourceFile, 0x21e, m_Arch->m_Nickname.GetString(),
              (double)m_Arch->m_InnardsDebrisNum);
        return;
    }

    if (!(0.0f < m_Arch->m_InnardsDebrisNum))
        return;

    int spawned = 0;
    do
    {
        // Drawn uniformly, rounded towards zero.
        int const pick = (rand() * objectCount) / 32768;
        Vector const offset = RandomInsideSphere(spawnRadius);
        Vector spawnPos;
        spawnPos.x = offset.x + m_Pos.x;
        spawnPos.y = offset.y + m_Pos.y;
        spawnPos.z = offset.z + m_Pos.z;
        IDString objectName;
        objectName.m_ID = objects[pick];
        Archetype::CRootArchetype* const objectArch =
            Archetype::GetSimple(Archetype::GetSimpleID(objectName));
        DebrisArch* const debrisArch = PickExplosionDebrisArch(&m_Arch->m_DebrisTypes);
        if (debrisArch != nullptr)
        {
            // Its object (class & 1, no null test) joins the exploding object's collision group.
            CClientDebrisGameobj* const debris =
                CreateDebrisGameobjFromArch(objectArch, debrisArch, &spawnPos);
            CObject* const debrisObject = NarrowGameobjObject(debris, CObject::CLASS_OBJECT);
            CObject* const source = NarrowGameobjObject(m_Gameobj, CObject::CLASS_OBJECT);
            PhySys::SetCollisionGroup(debrisObject, PhySys::GetCollisionGroup(source));
            Archetype::HookUpInstanceTreeMaterials(debrisObject->m_EngineInstanceID);

            // Flung along the spawn offset at rand()/32768 * 2 * debris_impulse, plus the
            // Gameobj's velocity.
            float const speed2 = m_Arch->m_DebrisImpulse + m_Arch->m_DebrisImpulse;
            Vector velocity = offset;
            float const scale =
                (float)rand() * RAND_SCALE * speed2 /
                std::sqrt(velocity.y * velocity.y + velocity.z * velocity.z +
                          velocity.x * velocity.x);
            velocity.x = velocity.x * scale;
            velocity.y = velocity.y * scale;
            velocity.z = velocity.z * scale;
            Vector const gameobjVelocity = m_Gameobj->GetVelocity();
            velocity.x = velocity.x + gameobjVelocity.x;
            velocity.y = velocity.y + gameobjVelocity.y;
            velocity.z = velocity.z + gameobjVelocity.z;
            PhySys::AddToVelocity(debrisObject, velocity);
            PhySys::AddToAngularVelocityOS(debrisObject, RandomInsideSphere(5.0f));
        }
        ++spawned;
    } while ((float)spawned < m_Arch->m_InnardsDebrisNum);
}

DebrisArch* PickExplosionDebrisArch(std::vector<Archetype::ExplosionDebrisType> const* types)
{
    // FUN_00536b50.
    float const roll = (float)rand() * RAND_SCALE;
    // The running sum stays on the x87 stack; double is the closest the port has.
    double sum = 0.0;
    int const count = (int)types->size();
    int index = 0;
    for (index = 0; index < count; ++index)
    {
        sum = sum + (double)(*types)[index].count;
        if ((double)roll < sum)
            break;
    }
    // Past the end: the default record. (Retail's Index == -1 test after this can never be
    // taken.)
    if (index >= count)
        return GetDefaultDebrisArch();

    // A miss warns and falls back to the default.
    Archetype::ExplosionDebrisType const& drawn = (*types)[index];
    DebrisArch* const found = FindDebrisArch(&drawn.debris);
    if (found != nullptr)
        return found;
    g_Fdump(FDUMP_WARNING,
          "%s(%d) : *** WARNING: Exploding: Couldn't find debris_type[%s]. using default.",
          g_ExplosionSourceFile, 0x70, drawn.debris.GetString());
    return GetDefaultDebrisArch();
}
