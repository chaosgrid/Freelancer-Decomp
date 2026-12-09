// The CounterMeasure object wrapper (a flare or decoy): creation, update, and diverting nearby
// missiles. It has no fields of its own beyond GameObject's 0x60 bytes.
//
// The class is declared in SrvGameObject.h.
//
// Retail: Server.dll, class CounterMeasure.

#include "SrvGameObject.h"
#include "Server/StarSystem.h"   // StarSystem::explode / FindObject
#include "Common/CmnMisc.h"
#include "Common/FLIDMaker.h"
#include "Common/PhySys.h"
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

// No field of its own is written.
// Retail: 0x06ce6170
CSrvCounterMeasure::CSrvCounterMeasure()
{
}

// Retail: 0x06ce61f0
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

// Retail: 0x06ce6200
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

// Vtable +0x168: always false.
// Retail: 0x06d02cb0
bool CSrvCounterMeasure::Find(unsigned int const& id)
{
    (void)id;
    return false;
}

// Retail: 0x06ce6280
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

// Retail: 0x06ce6300
void CSrvCounterMeasure::DivertMissiles()
{
    // The archetype's Range, read through the raw CBase::Object.
    Archetype::CCounterMeasureArchetype const* const arch =
        static_cast<Archetype::CCounterMeasureArchetype const*>(m_Object->GetArchetype());
    int const count = PhySys::FindSphereCollisions(GetOwnerSystem()->GetSystemInfo()->NicknameID,
                                                   GetPosition(), arch->Range,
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

        // A roll above diversionPctg keeps the target (the archetype fetched again).
        Archetype::CCounterMeasureArchetype const* const rollArch =
            static_cast<Archetype::CCounterMeasureArchetype const*>(m_Object->GetArchetype());
        if (roll > rollArch->DiversionPctg)
            continue;

        static_cast<IObjAffect*>(missile)->SetTarget(static_cast<IObjRW*>(this),
                                                      SUBOBJ_ID_NONE, 0);
    }
}

// Retail: 0x06ce63f0
bool CSrvCounterMeasure::Destroy(int kind, unsigned int objID)
{
    // The base result is not used.
    CSrvGameObject::Destroy(kind, objID);

    // Only a real kill blows up, and only with an explosion that has a radius and some
    // effect above 0.0001 (DAT_06d65190).
    if (kind != DESTROY_FUSE)
        return true;

    if (m_Object->GetArchetype()->ExplosionArch.IsEmpty())
        return true;

    Archetype::Explosion* const explosion =
        Archetype::GetExplosion(m_Object->GetArchetype()->ExplosionArch);
    double const epsilon = 0.0001;
    if (explosion != nullptr &&
        (double)explosion->Radius > epsilon &&
        ((double)explosion->Impulse > epsilon ||
         (double)explosion->HullDamage > epsilon ||
         (double)explosion->EnergyDamage > epsilon))
    {
        // The owner read off the raw object with no narrowing; cause 4.
        ExplosionDamageEvent blast;
        blast.ExplodingObjID = GetID();
        blast.InflictorID = static_cast<CProjectile*>(m_Object)->GetOwner();
        blast.Cause = DamageCause::EXPLOSION;
        blast.Position = GetPosition();
        blast.ExplosionArch = explosion;
        blast.SkipCollisionGroup = nullptr;
        GetOwnerSystem()->Explode(blast);
    }

    return true;
}

// Vtable +0x17c AND +0x180: any hit destroys it.
// Retail: 0x06cf4230
void CSrvCounterMeasure::DamageSubObj(SubObjDamage const& hit, DamageList& damage)
{
    (void)hit;
    damage.Destroyed = true;
}

// Retail: 0x06cf4230
void CSrvCounterMeasure::MunitionHit(MunitionImpact const& hit, DamageList& damage)
{
    (void)hit;
    damage.Destroyed = true;
}
