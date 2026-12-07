// Solar, the server wrapper for a solar object (a station, planet, gate or other fixed object):
// creation, update, destruction and damage, and the choice of arrival location.
//
// The class is declared in SrvGameObject.h.
//
// Retail: Server.dll, Server\Space\Solar.cpp, class Solar.

#include "SrvGameObject.h"
#include "Server/StarSystem.h"   // StarSystem::OnObjectDestroyed (GameObject::destroy)
#include "Server/Controller.h"
#include "Server/CreateInfo.h" // Server_MathEngine (DAT_06d8d71c)
#include "X86Math/X86Math.h"          // CI3DMathEngine::MatrixToQuaternion
#include <cmath>
#include <windows.h>
#include "RPC/IClient.h"   // IClient (Ship::RequestReturned / set_formation_*)
#include "DALib/DALib.h"         // DALib::g_Engine (Ship::create / Solar::create)
#include "EngBase/EngBase.h"     // IEngine +0x6c
#include "Common/INIReader.h"              // StringAlloc (EqObj::*_by_name / DumpCargo)
#include "Server/Pub.h"           // Server_BroadcastGroupControl (EqObj::destroy)
#include "../ServerInternal.h"
#include "Common/Solar.h"

CSrvSolar::~CSrvSolar()
{
    // Solar's +0x15c entry is EqObj's DestroyNotify (.text:06ce7c80); ~EqObj
    // (FUN_06ce6710) follows as the base destructor.
    DestroyNotify();
}

// FUN_06d02c20. AddRef on Obj untested.
bool CSrvSolar::AttachExisting(CObject* obj)
{
    m_Object = obj;
    obj->AddRef();
    Advise(true);
    return m_Object != nullptr;
}

// ---------------------------------------------------------------------------
// Solar -- create .text:06d02c50
// ---------------------------------------------------------------------------

CSrvSolar::CSrvSolar()
{
}

bool CSrvSolar::Create(Archetype::CRootArchetype* arch)
{
    // .text:06d02c50. Same steps as Ship::create (CreateOfClass) except that
    // CObject::open runs BEFORE CBase::advise(true). No null checks, as in
    // retail.
    m_Object = CObject::Alloc(CObject::CLASS_SOLAR);
    arch->CreateInstance(static_cast<IEngineInstance*>(m_Object));
    DALib::g_Engine->UpdateInstance(m_Object->GetIndex(), 0, nullptr);
    m_Object->Open(arch);
    Advise(true);
    return m_Object != nullptr;
}

bool CSrvSolar::Find(unsigned int const& id)
{
    // .text:06d02cb0, the "return false" ICF body Loot/Bullet/Mine's find and
    // MedAsteroid's create share: a Solar is never found by id. Single player
    // wraps an existing CSolar through AttachExisting (FUN_06d02c20) instead.
    // Ship's is the only EqObj-family find that calls CObject::Find.
    (void)id;
    return false;
}

// +0x16c .text:06d02cc0. The EqObj body (FUN_06ce7e20) directly; the 0x303
// narrowing is not null-tested and CObject::update's result is dropped.
bool CSrvSolar::Update(float dt)
{
    if (!CSrvEqObj::Update(dt))
        return false;
    Csolar()->Update(dt, CObject::UPDATE_DEFAULT);
    return true;
}

// +0x158 .text:06d02d10. The EqObj body (FUN_06ce8080) directly; on success the
// owning system drops the solar (FUN_06d08940).
bool CSrvSolar::Destroy(int kind, unsigned int objID)
{
    if (!CSrvEqObj::Destroy(kind, objID))
        return false;
    GetOwnerSystem()->RemoveSolar(this);
    return true;
}

// +0x17c .text:06d02d40. A solar that is not destructible (CSolar +0x1a8 clear,
// read through the unguarded 0x303 narrowing) ignores a hit on its root;
// everything else is EqObj's (FUN_06ce9250, a tail jump).
void CSrvSolar::DamageSubObj(SubObjDamage const& hit, DamageList& damage)
{
    if (!Csolar()->IsDestructible() && hit.SubObjID == SUBOBJ_ID_ROOT)
        return;
    CSrvEqObj::DamageSubObj(hit, damage);
}

// +0x180 .text:06d02d90. A destructible solar, or a hit on a sub-object, takes
// the EqObj body (FUN_06ce9350). A root hit on an indestructible solar only
// reports: an ObjectDamagedMessage with no damage and full relative health (system
// id read first) to controller event 0xd, the same nine dwords as a type-0
// behavior event (through the unguarded 0x303 narrowing), then DamagePower with
// the munition's energyDamage.
void CSrvSolar::MunitionHit(MunitionImpact const& hit, DamageList& damage)
{
    if (Csolar()->IsDestructible())
    {
        CSrvEqObj::MunitionHit(hit, damage);
        return;
    }
    if (hit.SubObjID != SUBOBJ_ID_ROOT)
    {
        CSrvEqObj::MunitionHit(hit, damage);
        return;
    }

    ObjectDamagedMessage event = {};
    event.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
    event.InflictorID = damage.InflictorID;
    event.ObjID = GetID();
    event.Cause = damage.Cause;
    event.RelativeHealth = 1.0f;
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DAMAGED, &event);

    IBehaviorManager* const behavior = Csolar()->GetBehaviorInterface();
    if (behavior != nullptr)
    {
        // The 0xd record reordered into BehaviorDamageEvent.
        BehaviorDamageEvent payload;
        payload.SystemID = event.SystemID;
        payload.InflictorID = event.InflictorID;
        payload.ObjID = event.ObjID;
        payload.Cause = (int)event.Cause;
        payload.Damage = event.Damage;
        payload.RelativeDamage = event.RelativeDamage;
        payload.RelativeHealth = event.RelativeHealth;
        payload.DamagedEquipType = EQUIP_TYPE_NONE;
        payload.CollisionGroupType = Archetype::CollisionGroup::GROUP_TYPE_NONE;
        BehaviorManagerEvent damageEvent;
        damageEvent.EventType = BehaviorManagerEvent::EVENT_DAMAGE_TAKEN;
        damageEvent.Data = &payload;
        behavior->OnEvent(&damageEvent);
    }

    DamagePower(hit.Munition->EnergyDamage, damage);
}

// +0x1fc .text:06d02f20. A destructible solar (CSolar +0x1a8) takes EqObj's
// hull pass (FUN_06ce9550). An indestructible one only reports the blast, as
// MunitionHit does -- no damage at all; Blast is not read on that path.
void CSrvSolar::ExplosionHitHull(ExplosionDamageEvent const& blast, DamageList& out)
{
    if (Csolar()->IsDestructible())
    {
        CSrvEqObj::ExplosionHitHull(blast, out);
        return;
    }

    ObjectDamagedMessage event = {};
    event.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
    event.InflictorID = out.InflictorID;
    event.ObjID = GetID();
    event.Cause = out.Cause;
    event.RelativeHealth = 1.0f;
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DAMAGED, &event);

    IBehaviorManager* const behavior = Csolar()->GetBehaviorInterface();
    if (behavior == nullptr)
        return;

    BehaviorDamageEvent payload;
    payload.SystemID = event.SystemID;
    payload.InflictorID = event.InflictorID;
    payload.ObjID = event.ObjID;
    payload.Cause = (int)event.Cause;
    payload.Damage = event.Damage;
    payload.RelativeDamage = event.RelativeDamage;
    payload.RelativeHealth = event.RelativeHealth;
    payload.DamagedEquipType = EQUIP_TYPE_NONE;
    payload.CollisionGroupType = Archetype::CollisionGroup::GROUP_TYPE_NONE;
    BehaviorManagerEvent damageEvent;
    damageEvent.EventType = BehaviorManagerEvent::EVENT_DAMAGE_TAKEN;
    damageEvent.Data = &payload;
    behavior->OnEvent(&damageEvent);
}

// +0x250 .text:06d03070. The type bits pick the branch:
//   0x40 or 0x800 -- somewhere on a 500-unit ring 350 units behind the solar.
//     vt +0x10 is ICF-folded with get_transform, so the copy is the whole
//     Transform. 2pi is the double .rdata:06d66b80.
//   0x400 -- in place, turned round: a half turn about the local Y axis with
//     cos/sin(pi) on the x87 (pi double .rdata:06d67728), both rows from the
//     old values.
//   anything else -- FDUMP, {35000, 0, 35000} and identity.
void CSrvSolar::ChooseSystemArrivalLocation(CSrvGameObject* arriving, Vector& outPos, Matrix& outOrient)
{
    (void)arriving;   // pushed by both callers, never read
    unsigned int const typeBits = GetTypeBits();

    if ((typeBits & OBJ_JUMP_GATE) != 0 || (typeBits & OBJ_JUMP_HOLE) != 0)
    {
        Transform const xform = reinterpret_cast<Transform const&>(GetOrientation());
        int const random = rand();
        double const angle = (double)((float)random * 3.0517578125e-05f)
                           * 6.2831854820251465;
        Vector local;
        local = {(float)(cos(angle) * 500.0), (float)(sin(angle) * 500.0), -350.0f};
        Vector out;
        Server_MathEngine()->TransformXform(out, xform, local);
        outPos = out;
        outOrient = xform.rotation;
        return;
    }

    if ((typeBits & OBJ_AIRLOCK_GATE) != 0)
    {
        outPos = GetPosition();
        outOrient = GetTransform().rotation;
        double const pi = 3.1415927410125732;
        double const c = cos(pi);
        double const s = sin(pi);
        for (int column = 0; column < 3; ++column)
        {
            double const row0 = outOrient.e[0][column];
            double const row2 = outOrient.e[2][column];
            outOrient.e[0][column] = (float)(row0 * c + s * row2);
            outOrient.e[2][column] = (float)(c * row2 - row0 * s);
        }
        return;
    }

    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
          "E:\\FL\\Scratch\\Source\\Server\\Space\\Solar.cpp", 0xeb,
          "Invalid type in ChooseSystemArrivalLocation()");
    outPos = {35000.0f, 0.0f, 35000.0f};
    MatrixSetIdentity(outOrient);
}

CSolar* CSrvSolar::Csolar() const
{
    CObject* obj = Cobj();
    if (obj == nullptr)
        return nullptr;
    if (!IsObjectClass(obj, CObject::CLASS_SOLAR))
        return nullptr;
    return static_cast<CSolar*>(obj);
}
