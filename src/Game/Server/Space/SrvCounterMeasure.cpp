// The CounterMeasure object wrapper (a flare or decoy): creation, update, and diverting nearby
// missiles. It has no fields of its own beyond GameObject's 0x60 bytes.
//
// The class is declared in SrvGameObject.h.
//
// Retail: Server.dll, class CounterMeasure.

#include "SrvGameObject.h"
#include "Server/StarSystem.h"   // StarSystem::explode / FindObject
#include "Common/CmnMisc.h"    // SUBOBJ_ID_NONE
#include "Common/FLIDMaker.h"      // ID_String::IsEmpty
#include "Common/PhySys.h"  // PhySys::FindSphereCollisions
#include "DALib/DALib.h"          // DALib::g_Engine (CounterMeasure::create)
#include "EngBase/EngBase.h"      // IEngine +0x6c
#include "Common/Projectile.h"

#include <cstdlib>   // rand

// Variables local to this file.
namespace
{
    // CounterMeasure vtable .rdata:06d64fcc.
    // DAT_06d8d588 -- the file-static hit buffer DivertMissiles hands to FindSphereCollisions.
    CObject* g_CounterMeasureHits[0x1e];
} // namespace

// FUN_06ce6170. No field of its own is written.
CSrvCounterMeasure::CSrvCounterMeasure()
{
}

// LAB_06ce61f0.
unsigned int CSrvCounterMeasure::GetTypeBits() const
{
    return OBJ_COUNTERMEASURE;
}

CCounterMeasure* CSrvCounterMeasure::Ccountermeasure() const
{
    CObject* const obj = m_Object;
    if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_COUNTER_MEASURE))
        return nullptr;
    return static_cast<CCounterMeasure*>(obj);
}

// LAB_06ce6200 -- vtable +0x164.
bool CSrvCounterMeasure::Create(Archetype::CRootArchetype* arch)
{
    m_Object = CObject::Alloc(CObject::CLASS_COUNTER_MEASURE);

    arch->CreateInstance(static_cast<IEngineInstance*>(m_Object));

    DALib::g_Engine->UpdateInstance(m_Object->GetIndex(), 0, nullptr);

    // The (& 3) narrowing is not null-tested.
    CObject* narrowed = m_Object;
    if (narrowed == nullptr || !IsObjectClass(narrowed, CObject::CLASS_SIMPLE))
        narrowed = nullptr;
    narrowed->Open(arch);

    Advise(true);

    return GetIndex() != -1;
}

// .text:06d02cb0 -- vtable +0x168: always false.
bool CSrvCounterMeasure::Find(unsigned int const& id)
{
    (void)id;
    return false;
}

// FUN_06ce6280 -- vtable +0x16c.
bool CSrvCounterMeasure::Update(float dt)
{
    if (!CSrvGameObject::Update(dt))
        return false;

    // Not null-tested.
    CCounterMeasure* const cm = Ccountermeasure();
    cm->Update(dt, CObject::UPDATE_DEFAULT);

    // A spent lifetime (below zero, or unordered on x87) destroys it quietly.
    if (!(cm->GetLifetime() >= 0.0f))
        Destroy(DESTROY_VANISH, 0);

    return !IsDestroyed();
}

// FUN_06ce6300.
void CSrvCounterMeasure::DivertMissiles()
{
    // The archetype's Range, read through the raw CBase::Object.
    Archetype::CCounterMeasureArchetype const* const arch =
        static_cast<Archetype::CCounterMeasureArchetype const*>(m_Object->GetArchetype());
    int const count = PhySys::FindSphereCollisions(GetOwnerSystem()->GetSystemInfo()->m_NicknameID,
                                                   GetPosition(), arch->m_Range,
                                                   g_CounterMeasureHits, 0x1e);

    for (int index = 0; index < count; ++index)
    {
        // Missiles only ((& 0xa7), a CGuided).
        CObject* const hit = g_CounterMeasureHits[index];
        if (hit == nullptr || !IsObjectClass(hit, CObject::CLASS_GUIDED))
            continue;

        // Not a missile of this countermeasure's own owner (this side's narrowing is not
        // null-tested).
        CCounterMeasure* const cm = Ccountermeasure();
        if (static_cast<CProjectile*>(hit)->GetOwner() == cm->GetOwner())
            continue;

        CSrvGameObject* const missile = GetOwnerSystem()->FindObject(static_cast<CSimple*>(hit)->GetID());
        if (missile == nullptr)
            continue;

        // 0..99, with MSVC's signed-division rounding.
        int const roll = (std::rand() * 100) / 0x8000;

        // A roll above m_DiversionPctg keeps the target (the archetype fetched again).
        Archetype::CCounterMeasureArchetype const* const rollArch =
            static_cast<Archetype::CCounterMeasureArchetype const*>(m_Object->GetArchetype());
        if (roll > rollArch->m_DiversionPctg)
            continue;

        static_cast<IObjAffect*>(missile)->SetTarget(static_cast<IObjRW*>(this),
                                                      SUBOBJ_ID_NONE, 0);
    }
}

// LAB_06ce63f0 -- vtable +0x158.
bool CSrvCounterMeasure::Destroy(int kind, unsigned int objID)
{
    // The base result is not used.
    CSrvGameObject::Destroy(kind, objID);

    // Only a real kill blows up, and only with an explosion that has a radius and some
    // effect above 0.0001 (DAT_06d65190).
    if (kind != DESTROY_FUSE)
        return true;

    if (m_Object->GetArchetype()->m_ExplosionArch.IsEmpty())
        return true;

    Archetype::Explosion* const explosion =
        Archetype::GetExplosion(m_Object->GetArchetype()->m_ExplosionArch);
    double const epsilon = 0.0001;
    if (explosion != nullptr &&
        (double)explosion->m_Radius > epsilon &&
        ((double)explosion->m_Impulse > epsilon ||
         (double)explosion->m_HullDamage > epsilon ||
         (double)explosion->m_EnergyDamage > epsilon))
    {
        // The owner read off the raw object with no narrowing; cause 4.
        ExplosionDamageEvent blast;
        blast.explodingObjID = GetID();
        blast.inflictorID = static_cast<CProjectile*>(m_Object)->GetOwner();
        blast.cause = DamageCause::EXPLOSION;
        blast.position = GetPosition();
        blast.explosion = explosion;
        blast.skipCollisionGroup = nullptr;
        GetOwnerSystem()->Explode(blast);
    }

    return true;
}

// LAB_06cf4230 -- vtable +0x17c AND +0x180: any hit destroys it.
void CSrvCounterMeasure::DamageSubObj(SubObjDamage const& hit, DamageList& damage)
{
    (void)hit;
    damage.m_Destroyed = true;
}

void CSrvCounterMeasure::MunitionHit(MunitionImpact const& hit, DamageList& damage)
{
    (void)hit;
    damage.m_Destroyed = true;
}
