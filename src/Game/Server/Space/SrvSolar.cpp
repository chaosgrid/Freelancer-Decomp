// CSrvSolar, the server wrapper for a solar object (a station, planet, gate or other fixed object):
// creation, update, destruction and damage, and the choice of arrival location.
//
// The class is declared in SrvGameObject.h.
//
// Retail: Server.dll, Server\Space\Solar.cpp, class Solar.

#include "SrvGameObject.h"
#include "Server/StarSystem.h"
#include "Server/Controller.h"
#include "Server/CreateInfo.h"
#include "X86Math/X86Math.h"
#include <cmath>
#include <windows.h>
#include "RPC/IClient.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "../ServerInternal.h"
#include "Common/Solar.h"

CSrvSolar::~CSrvSolar()
{
    // CSrvSolar has no DestroyNotify of its own, so this is CSrvEqObj's;
    // ~CSrvEqObj follows as the base destructor.
    DestroyNotify();
}

// AddRef on obj is not null-tested.
// Retail: 0x06d02c20
bool CSrvSolar::AttachExisting(CObject* obj)
{
    m_Object = obj;
    obj->AddRef();
    Advise(true);
    return m_Object != nullptr;
}

CSrvSolar::CSrvSolar()
{
}

// Retail: 0x06d02c50
bool CSrvSolar::Create(Archetype::CRootArchetype* arch)
{
    // Same steps as CSrvShip::Create (CreateOfClass) except that CObject::Open
    // runs before Advise(true). No null checks, as in the original.
    m_Object = CObject::Alloc(CObject::CLASS_SOLAR);
    arch->CreateInstance(static_cast<IEngineInstance*>(m_Object));
    DALib::g_Engine->UpdateInstance(m_Object->GetIndex(), 0, nullptr);
    m_Object->Open(arch);
    Advise(true);
    return m_Object != nullptr;
}

// Retail: 0x06d02cb0
bool CSrvSolar::Find(unsigned int const& id)
{
    // A CSrvSolar is never found by id. Single player wraps an existing CSolar
    // through AttachExisting instead. CSrvShip's is the only CSrvEqObj-family
    // Find that calls CObject::Find.
    (void)id;
    return false;
}

// CSrvEqObj's body directly; the Csolar() result is not null-tested and
// CObject::Update's result is dropped.
// Retail: 0x06d02cc0
bool CSrvSolar::Update(float dt)
{
    if (!CSrvEqObj::Update(dt))
        return false;
    Csolar()->Update(dt, CObject::UPDATE_DEFAULT);
    return true;
}

// CSrvEqObj's body directly; on success the owning system drops the solar.
// Retail: 0x06d02d10
bool CSrvSolar::Destroy(int kind, unsigned int objID)
{
    if (!CSrvEqObj::Destroy(kind, objID))
        return false;
    GetOwnerSystem()->RemoveSolar(this);
    return true;
}

// A solar that is not destructible (read through the unguarded Csolar())
// ignores a hit on its root; everything else is CSrvEqObj's.
// Retail: 0x06d02d40
void CSrvSolar::DamageSubObj(SubObjDamage const& hit, DamageList& damage)
{
    if (!Csolar()->IsDestructible() && hit.SubObjID == SUBOBJ_ID_ROOT)
        return;
    CSrvEqObj::DamageSubObj(hit, damage);
}

// A destructible solar, or a hit on a sub-object, takes CSrvEqObj's body. A
// root hit on an indestructible solar only reports: an ObjectDamagedMessage
// with no damage and full relative health (system id read first) as
// OBJECT_DAMAGED to the controller, the same values as an EVENT_DAMAGE_TAKEN
// behavior event (through the unguarded Csolar()), then DamagePower with the
// munition's EnergyDamage.
// Retail: 0x06d02d90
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
        // The OBJECT_DAMAGED record reordered into a BehaviorDamageEvent.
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

// A destructible solar takes CSrvEqObj's hull pass. An indestructible one only
// reports the blast, as MunitionHit does -- no damage at all; blast is not read
// on that path.
// Retail: 0x06d02f20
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

// The type bits pick the branch:
//   OBJ_JUMP_GATE or OBJ_JUMP_HOLE -- somewhere on a 500-unit ring 350 units
//     behind the solar. The solar's transform is copied whole. 2pi is the float
//     value widened to double.
//   OBJ_AIRLOCK_GATE -- in place, turned round: a half turn about the local Y
//     axis with cos/sin(pi) on the x87 (pi is the float value widened to
//     double), both rows from the old values.
//   anything else -- FDUMP, {35000, 0, 35000} and identity.
// Retail: 0x06d03070
void CSrvSolar::ChooseSystemArrivalLocation(CSrvGameObject* arriving, Vector& outPos, Matrix& outOrient)
{
    (void)arriving;   // pushed by both callers, never read
    unsigned int const typeBits = GetTypeBits();

    if ((typeBits & OBJ_JUMP_GATE) != 0 || (typeBits & OBJ_JUMP_HOLE) != 0)
    {
        Transform const xform = GetTransform();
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
