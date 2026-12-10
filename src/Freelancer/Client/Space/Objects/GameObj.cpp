// The client game object base: CClientGameobj (the object every ship, solar, loot and
// projectile wraps), CClientSimpleGameobj, and the explosion archetype reference counting.
// Its effect list is in Effects/EffectCompanion.cpp.
//
// The classes are declared in GameObj.h. EquippedObj and Solar are in
// EquippedObj.cpp,
// the ship in ClientShipGameobj.cpp, projectiles, munitions and loot in Munition.cpp;
// equipment effect wrappers are in Effects/ClientEquipFX.cpp, the scene draw and the
// per-object lighting in SceneObjDraw.cpp.
//
// Retail: freelancer.exe, Client\space\Gameobj.cpp.

#include "GameObj.h"
#include "Common/Projectile.h"
#include "EquippedObj.h"
#include "Port/BitCast.h"

#include "GameObjInternal.h"

#include "DALib/DALib.h"
#include "Space/Effects/CliLauncher.h"
#include "Common/CliArch.h"
#include "Debris.h"
#include "Space/Effects/ClientEquipFX.h"
#include "Space/Effects/Action_Explode.h"
#include "Space/Effects/ClientFuse.h"
#include "ClientObjDB.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/NewCharDB.h"
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "Common/PhySys.h"
#include "Space/Effects/EffectTypes.h"
#include "EngBase/EngBase.h"
#include "Common/Graphics/FadeToBlack.h"
#include "Common/Graphics/EngineLight.h"
#include "Core/GameOptions.h"
#include "Core/RenderMgr.h"
#include "Core/PerfOptions.h"
#include "Common/Audio/ClientSoundArch.h"
#include "NeuroNet/NNMessaging.h"
#include "NeuroNet/NNModal.h"
#include "Interface/EventHandler.h"
#include "Space/HUD/HUD_DamageIndicator.h"
#include "Space/HUD/HUD_Status.h"
#include "Space/Effects/JumpEffect.h"
#include "Space/Effects/GateTunnel.h"
#include "Common/Graphics/PartCache.h"
#include "Render/IFLAppearance.h"
#include "Space/HUD/HUD_Waypoint.h"
#include "Common/Mouse.h"
#include "Interface/Controls/UIPulse.h"
#include "Interface/Win3DEngineSubmit.h"
#include "Space/ActionLand.h"
#include "Space/Effects/ParticleEffect.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "RendComp/RendComp.h"
#include "Shading/Shading.h"
#include "Network/ServerConnect.h"
#include "SoundManager/SoundManager.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SceneObjDraw.h"
#include "Space/SpaceApp.h"
#include "Space/Environment/StarSphere.h"
#include "Space/Environment/StarSys.h"
#include "Space/Environment/TexturePanels.h"
#include "Space/Effects/TradeLaneRingRuntime.h"
#include "Common/Graphics/VisEffectArch.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <set>
#include <string>
#include <windows.h>

// Constants local to this file.
namespace
{
    char const g_GameobjSourceFile[] = "E:\\FL\\Scratch\\Source\\Client\\space\\Gameobj.cpp";
} // namespace

// Retail: 0x00539bc0
void CClientGameobj::CreateOfClass(CObject::Class objectClass, Archetype::CRootArchetype* arch)
{
    // CreateInstance's return value is dropped (the engine stores the id in the CObject
    // through IEngineInstance::InitializeInstance). No null tests. Open is not part of it --
    // the caller does that afterwards.
    m_Object = CObject::Alloc(objectClass);
    arch->CreateInstance(static_cast<IEngineInstance*>(m_Object));
    DALib::g_Engine->UpdateInstance(m_Object->GetIndex(), 0,
                                  nullptr);
    Advise(true);
}

// The create tail the solar and ship Create share. No null test on the narrowed object.
void CreateOpenConnect(CClientEquippedObj* self, CObject::Class objectClass,
                       Archetype::CRootArchetype* arch)
{
    self->CreateOfClass(objectClass, arch);
    ObjectCast<CObject>(self->GetObject(), objectClass)->Open(arch);
    ObjectCast<CEqObj>(self->GetObject(), objectClass)->Connect(static_cast<INotify*>(self));
}

bool FindAndConnect(CClientEquippedObj* self, CObject::Class objectClass, unsigned const& id)
{
    // The overload that takes the id by reference. An id with no object of the class (one the
    // server already destroyed) connects nothing and answers false.
    self->CBase::Cobject(CObject::Find(id, objectClass));
    self->Advise(true);
    CEqObj* const eqObj = ObjectCast<CEqObj>(self->GetObject(), objectClass);
    if (eqObj == nullptr)
        return false;
    eqObj->Connect(static_cast<INotify*>(self));
    return true;
}

// Helpers local to this file.
namespace
{
    // How many m_HitEffects slots SpawnSurfaceHitEffect scans.
    constexpr int HIT_EFFECT_SLOT_COUNT = 3;
    // SpawnSurfaceHitEffect's replace-by-lowest ceiling.
    constexpr float HIT_EFFECT_REPLACE_CEILING = 100.0f;
    static_assert(sizeof(CClientGameobj::m_HitEffects) / sizeof(CClientGameobj::m_HitEffects[0]) ==
                      HIT_EFFECT_SLOT_COUNT,
                  "HitEffects holds DAT_00613e60 slots");

    // The companion of the object's archetype, or null -- CObject::GetArchetype called twice
    // with a null test on the object and on the archetype, as OnSurfaceCollisionHit and
    // OnMunitionHit do.
    Archetype::ICliObj* CompanionOfObjectArchetype(CObject* obj)
    {
        if (obj == nullptr || obj->GetArchetype() == nullptr)
            return nullptr;
        return obj->GetArchetype()->Companion;
    }

    // The hit-effect placement SpawnSurfaceHitEffect and SpawnSplashHitEffect share:
    // GetDirectionMatrix on {the object's orientation, zero translation} and the object-space
    // direction; the result's columns taken in the order 0, -2, 1; the object-space point as the
    // translation. No null test on the object.
    void BuildHitEffectTransform(Transform* out, CObject* obj, Vector const& direction,
                                 Vector const& localPos)
    {
        Transform basis;
        basis.rotation = obj->GetOrientation();
        basis.translation = {0.0f, 0.0f, 0.0f};
        Vector target;
        target = direction;
        Matrix const facing = GetDirectionMatrix(basis, target);
        int row = 0;
        for (row = 0; row < 3; ++row)
        {
            out->rotation.e[row][0] = facing.e[row][0];
            out->rotation.e[row][1] = -facing.e[row][2];
            out->rotation.e[row][2] = facing.e[row][1];
        }
        out->translation = localPos;
    }
} // namespace

// ===========================================================================
// CClientGameobj
// ===========================================================================

// Retail: 0x005392d0
CClientGameobj::CClientGameobj(ClientGameobjKind kind)
    // The effect list is a member; from here on an exception destroys it through
    // ~GameobjEffectList.
    : m_EffectList((unsigned char)(int)kind)
{
    // m_ListNext / m_ListPrev, m_CachedAttitude and m_WatchListed are not written: the ObjDB
    // link, GetCachedAttitude and the derived constructors set them.
    unsigned char const kindByte = (unsigned char)(int)kind;
    m_ManagerKind = kind;

    // Only the low nibble of the flag byte is cleared; the rest keeps whatever the allocation
    // held.
    m_Flags = (unsigned char)(m_Flags & 0xf0);
    m_NebulaUpdateTimer = 0.0f;
    m_CurrentNebula = nullptr;
    m_NebulaFogFactor = 0.0f;
    m_ExplosionArch = nullptr;
    // m_HUDLabel: FontString's own constructor, run as a member.
    m_HUDLabelSurfaceWidth = 0;
    m_SoundAllocatorByte = kindByte;
    m_SoundsBegin = nullptr;
    m_SoundsEnd = nullptr;
    m_SoundsCap = nullptr;
    m_FactionDiscovered = 0;
    m_AttitudeCountdown = -1;
    m_HitEffects[0] = nullptr;
    m_HitEffects[1] = nullptr;
    m_HitEffects[2] = nullptr;
}

// Retail: 0x005394b0
CClientGameobj::~CClientGameobj()
{
    m_HUDLabel.ClearContents();

    // The count is taken once; a null begin counts as empty.
    int const soundCount = (m_SoundsBegin == nullptr) ? 0 : (int)(m_SoundsEnd - m_SoundsBegin);
    for (int index = 0; index < soundCount; ++index)
    {
        ISoundSource* const source = m_SoundsBegin[index].Source;
        if (source == nullptr)
            continue;
        source->Stop();
        m_SoundsBegin[index].Source->Release();
    }

    for (int index = 0; index < 3; ++index)
    {
        CParticleEffect* const effect = m_HitEffects[index];
        if (effect == nullptr)
            continue;
        effect->Kill();
        m_HitEffects[index]->Release();
        m_HitEffects[index] = nullptr;
    }

    m_EffectList.Clear(0);
    m_Actions.Free();
    if (m_ExplosionArch != nullptr)
        ExplosionArchRelease(m_ExplosionArch);
    Advise(false);
    if (m_Object != nullptr)
        m_Object->Release();

    ::operator delete(m_SoundsBegin);
    m_SoundsBegin = nullptr;
    m_SoundsEnd = nullptr;
    m_SoundsCap = nullptr;

    // The font string's own destructor, called explicitly to keep the original's order against
    // the hand-written teardowns around it; ~FontString then runs on an empty string.
    m_HUDLabel.Destroy();

    // ~GameobjEffectList then runs as a member, after ~FontString and before ~ActionDB, as in
    // the original.
}

// Retail: 0x00524e70
unsigned int const CClientGameobj::GetID() const
{
    CObject* const obj = ObjectCast<CObject>(m_Object, CObject::CLASS_SIMPLE);
    if (obj == nullptr)
        return 0;
    return static_cast<CSimple const*>(obj)->GetID();
}

CEqObj* CClientGameobj::GetEqObject() const
{
    return ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
}

// Retail: 0x00524e20
bool CClientGameobj::IsExploding() const
{
    return ((m_Flags >> 2) & 1) != 0;
}

// Retail: 0x00524e30
bool CClientGameobj::IsDead() const
{
    return (m_Flags & 1) != 0;
}

// Retail: 0x00539c10
void CClientGameobj::MarkForRemoval(bool value)
{
    // The object's collisions go off whatever the argument was.
    m_Flags = (unsigned char)((m_Flags & ~1u) | ((unsigned)value & 1));
    if (m_Object != nullptr)
        m_Object->EnableCollisionsR(false);
}

// Retail: 0x00524e40
bool CClientGameobj::Slot160() const
{
    return ((m_Flags >> 1) & 1) != 0;
}

// Retail: 0x00539c40
void CClientGameobj::Slot164(bool value)
{
    m_Flags = (unsigned char)((m_Flags & ~2u) | (((unsigned)value << 1) & 2));
}

// Retail: 0x005396f0
void CClientGameobj::Create(Archetype::CRootArchetype* arch)
{
    CreateOfClass(CObject::CLASS_OBJECT, arch);
}

// Retail: 0x00539740
void CClientGameobj::PostCreateInit()
{
    // No null tests on the object or its archetype.
    Archetype::CRootArchetype* const arch = m_Object->GetArchetype();
    IDString const* const explosionID = &arch->ExplosionArch;

    if (!explosionID->IsEmpty())
    {
        m_ExplosionArch = Archetype::GetExplosion(*explosionID);
        if (m_ExplosionArch != nullptr)
        {
            ExplosionArchAddRef(m_ExplosionArch);
        }
        else
        {
            // The id's string is fetched first.
            char const* const explName = explosionID->GetString();
            char const* const archName = m_Object->GetArchetype()->Nickname.GetString();
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Archtype(%s) explosion_arch(%s) not found.",
                  g_GameobjSourceFile, 0x85, archName, explName);
        }
    }

    // get_type's result is not tested.
    Uint type = 0;
    GetType(type);
    if ((type & (OBJ_LOOT | OBJ_SHIP_MASK | OBJ_SOLAR_NO_WAYPOINT_MASK)) != 0 && m_WatchListed != 0)
        GameobjWatchListAdd(this);
}

// Retail: 0x00539c60
void CClientGameobj::Update(float dt)
{
    m_Actions.Update(dt);
    UpdateNebula(dt);
}

// Retail: 0x00539810
float CClientGameobj::GetPhysicalRadiusAndCenter(Vector& center)
{
    // No null test.
    return m_Object->GetPhysicalRadiusR(center);
}

// Retail: 0x00539820
unsigned* CClientGameobj::PickLOD(unsigned* outLOD, CSpaceCamera* camera, unsigned const* cachedLOD)
{
    // A cached LOD whose low word is non-zero is the answer.
    if (cachedLOD != nullptr && static_cast<unsigned short>(*cachedLOD) != 0)
    {
        *outLOD = *cachedLOD;
        return outLOD;
    }

    Vector center;
    const float radius = GetPhysicalRadiusAndCenter(center);

    // center into view space through the game object math engine.
    Transform const* const view = camera->GetViewTransform();
    CI3DMathEngine* const math = GameobjMathEngine();
    Vector local;
    math->TransformXform(local, *view, center);
    const Vector viewPoint = local;

    // ClassifySphere -> low word; the high word is 0xffff and stays so when the class is below
    // 3.
    const int classify = camera->ClassifySphere(&viewPoint, radius);
    unsigned short lodLow = static_cast<unsigned short>(classify);
    unsigned short lodHigh = 0xffff;
    if (lodLow >= SPHERE_STRADDLING)
    {
        lodHigh = 0;
        const float distSq = (float)(
            (double)viewPoint.y * viewPoint.y +
            (double)viewPoint.z * viewPoint.z +
            (double)viewPoint.x * viewPoint.x);

        // The archetype's companion, or 0 without an object or an archetype; its render and
        // LOD distances are read with no further test.
        Archetype::CCliObjArchetype const* companion = nullptr;
        if (m_Object != nullptr && m_Object->GetArchetype() != nullptr)
            companion = static_cast<Archetype::CCliObjArchetype const*>(
                m_Object->GetArchetype()->Companion);
        const float distRender = companion->GetDistanceRender();
        const float distLOD = companion->GetLODPick();

        // Render distance > 0 (ordered): distSq strictly below its square ends the pick;
        // otherwise high = 1.
        bool done = false;
        if (distRender > 0.0f)
        {
            const double renderSq = (double)distRender * distRender;
            if (distSq < renderSq)
                done = true;
            else
                lodHigh = 1;
        }
        // LOD distance > 0 and distSq strictly above its square -> high = 2.
        if (!done && distLOD > 0.0f)
        {
            const double lodSq = (double)distLOD * distLOD;
            if (distSq > lodSq)
                lodHigh = 2;
        }
    }

    *outLOD = static_cast<unsigned>(lodLow) | (static_cast<unsigned>(lodHigh) << 16);
    return outLOD;
}

// Retail: 0x00539980
unsigned* CClientGameobj::SubmitDraw(unsigned* outLOD, CSpaceCamera* camera, unsigned cachedLOD,
                                  Transform const* xform, void* extra)
{
    PreSubmitDraw();

    // The pick is written back over the cachedLOD argument, which every later read uses.
    unsigned pickedLOD = 0;
    cachedLOD = *PickLOD(&pickedLOD, camera, &cachedLOD);
    unsigned short const lo = (unsigned short)cachedLOD;
    short const hi = (short)(cachedLOD >> 16);

    // Low word unsigned, high word signed.
    if (lo < 3 || hi >= 2)
    {
        *outLOD = cachedLOD;
        return outLOD;
    }

    if (hi < 1)
        m_EffectList.Sweep();

    UpdateDrawLighting(camera);

    // 8 unless this object is the player's IObjRW. For the player, the archetype LOD scale
    // above 0.75 (or unordered) -> 0; otherwise BindRendererLods with its result unused, and
    // 0x80.
    unsigned long flags = 0;
    if (static_cast<IObjRW*>(this) != GetPlayerObjRW())
    {
        flags = 8;
    }
    else
    {
        float scale = 0.0f;
        Archetype::GetArchLODGlobals(&scale);
        if (!((double)scale <= 0.75))
        {
            flags = 0;
        }
        else
        {
            BindRendererLods((intptr_t)GetIndex(), 1,
                             nullptr);
            flags = 0x80;
        }
    }

    if (lo == 4 && hi <= 0)
        flags |= 0x100;

    Transform const* submitXform = nullptr;
    if (xform != nullptr)
    {
        submitXform = xform;
        flags |= 0x120;
    }

    long const inst = GetIndex();

    // The environment-map perf option above 0 (NaN skips).
    if (GetPerfOptionSlot(PERF_SLOT_USE_ENVIRONMENT_MAPS) > 0.0f && hi < 1 && extra == nullptr)
    {
        // The companion's envmap name is read with no test; an empty name skips.
        Archetype::ICliObj* companion = nullptr;
        if (m_Object != nullptr && m_Object->GetArchetype() != nullptr)
            companion = m_Object->GetArchetype()->Companion;
        if (Archetype::CliObjEnvmapMaterial(companion)[0] != '\0')
        {
            // The same lookup again for the name that is passed on.
            Archetype::ICliObj* nameCompanion = nullptr;
            if (m_Object != nullptr && m_Object->GetArchetype() != nullptr)
                nameCompanion = m_Object->GetArchetype()->Companion;
            char const* const envmap = Archetype::CliObjEnvmapMaterial(nameCompanion);

            if (GetAppearanceOverrideMaterial(4, &extra))
                SetAppearanceInstanceValue((intptr_t)inst,
                                   const_cast<char*>(envmap));
        }
    }

    // No test of the renderer.
    int const result = DALib::g_Renderer->RenderInstance(camera, (intptr_t)inst,
                                              1.0f, flags, submitXform, extra);

    // Signed compare.
    if (result >= 3)
        DALib::g_MaterialBatcher->FlushAll(1);

    *outLOD = (unsigned)(unsigned short)result | 0xffff0000;
    return outLOD;
}

// Retail: 0x00401e90
void CClientGameobj::PreSubmitDraw()
{
}

// Retail: 0x00524e50
CNebulaEffect* CClientGameobj::GetNebula(float* outB)
{
    *outB = m_NebulaFogFactor;
    return m_CurrentNebula;
}

// Retail: 0x00524e60
void CClientGameobj::ResetNebula()
{
    m_CurrentNebula = nullptr;
    m_NebulaFogFactor = 0.0f;
    m_NebulaUpdateTimer = 10.0f;
}

// Retail: 0x00539c90
void CClientGameobj::OnCollision(ClientCollisionRecord const* a, void const* b, CClientGameobj* other, void const* d)
{
    // No null test on other.
    other->OnSurfaceCollisionHit(a, d, this, b);
    ReportCollisionToServer(a, b, other, d);
}

// Retail: 0x0053e4a0
void CClientGameobj::ApplyDamageList(DamageList const& damage)
{
    (void)damage;
}

// Retail: 0x0053a820
void CClientGameobj::Destroy(int destroyType)
{
    if (destroyType == DESTROY_VANISH)
    {
        MarkForRemoval(true);
        return;
    }
    if (destroyType == DESTROY_FUSE)
    {
        m_Flags = (unsigned char)(m_Flags | 4u);
        Explode(nullptr);
        return;
    }
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_GameobjSourceFile, 0x2a4, "Invalid DestroyType!");
}

// Retail: 0x00539cd0
void CClientGameobj::OnSurfaceCollisionHit(ClientCollisionRecord const* contact, void const* b, CClientGameobj* other,
                             void const* d)
{
    // b and d are not read.
    (void)b;
    (void)d;
    Vector const* const hit = &contact->Point;
    float const speed = sqrtf(hit->x * hit->x + hit->y * hit->y + hit->z * hit->z);
    // other's mass is read first.
    float const otherMass = other->GetMass();
    float const myMass = GetMass();
    float const damage = Collision::CalcCollisionDamage(speed, myMass, otherMass);
    // The archetype's distance record for the damage.
    EffectArch* const effect =
        Archetype::CliObjPickDistanceRecord(CompanionOfObjectArchetype(m_Object), damage);
    SpawnSurfaceHitEffect(other->GetID(), effect, hit, &contact->SurfaceNormal, nullptr);
}

// Retail: 0x00539d80
void CClientGameobj::OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition)
{
    // a points at the hit point and the surface normal; b is not read.
    // None of the narrowed munition objects below is tested for null.
    (void)b;
    Vector const* const hit = &a->Point;
    Archetype::CMunitionArchetype const* const munArch =
        static_cast<Archetype::CMunitionArchetype const*>(ObjectCast<CObject>(munition->m_Object, CObject::CLASS_PROJECTILE)->GetArchetype());
    // The distance record for the munition's hull damage.
    EffectArch* const hullEffect =
        Archetype::CliObjPickDistanceRecord(CompanionOfObjectArchetype(m_Object), munArch->HullDamage);
    // Keyed by the shot's owner.
    CProjectile const* const shot = ObjectCast<CProjectile>(munition->m_Object, CObject::CLASS_MUNITION);
    SpawnSurfaceHitEffect(shot->GetOwner(), hullEffect, hit, &a->SurfaceNormal, nullptr);
    // A random live effect of the munition's companion.
    EffectArch* const liveEffect = Archetype::CliMunitionPickLiveEffect(
        ObjectCast<CObject>(munition->m_Object, CObject::CLASS_PROJECTILE)->GetArchetype()->Companion);
    Vector const velocity = ObjectCast<CObject>(munition->m_Object, CObject::CLASS_OBJECT)->GetVelocity();
    SpawnSplashHitEffect(liveEffect, hit, &a->SurfaceNormal, &velocity, nullptr);
}

// Retail: 0x0053f780
void CClientGameobj::SetSubTarget(unsigned short subObj, unsigned targetID, unsigned short targetSubObj)
{
    (void)subObj;
    (void)targetID;
    (void)targetSubObj;
}

// Retail: 0x00539e70
void CClientGameobj::ReportCollisionToServer(ClientCollisionRecord const* a, void const* b, CClientGameobj* other, void const* d)
{
    // a is not read; b and d are sub-object ids (low words).
    (void)a;
    if (other->GetID() == 0)
        return;
    // In multiplayer only collisions of objects the local player owns report; a failed narrow
    // compares the player's own connection id and so passes.
    if (!SinglePlayer())
    {
        CObject* const otherObj = ObjectCast<CObject>(other->m_Object, CObject::CLASS_SIMPLE);
        unsigned const owner = (otherObj != nullptr)
                                   ? static_cast<CSimple const*>(otherObj)->GetOwnerPlayer()
                                   : GetPlayerConnectionID();
        if (owner != GetPlayerConnectionID())
            return;
    }
    // other's velocity is read first.
    Vector const otherVelocity = other->GetVelocity();
    Vector const myVelocity = GetVelocity();
    Vector relative;
    relative.x = myVelocity.x - otherVelocity.x;
    relative.y = myVelocity.y - otherVelocity.y;
    relative.z = myVelocity.z - otherVelocity.z;
    // Note the mass order: the opposite of OnSurfaceCollisionHit's.
    float const myMass = GetMass();
    float const otherMass = other->GetMass();
    float const speed =
        sqrtf(relative.x * relative.x + relative.z * relative.z + relative.y * relative.y);
    float const damage = Collision::CalcCollisionDamage(speed, otherMass, myMass);
    // The original leaves Pad_0x0e unset; here it is zero.
    SPObjCollisionInfo info;
    info.SourceID = GetID();
    info.SourceSubObjID = (unsigned short)reinterpret_cast<uintptr_t>(b);
    info.Pad_0x06 = 0;
    info.TargetID = other->GetID();
    info.TargetSubObjID = (unsigned short)reinterpret_cast<uintptr_t>(d);
    info.Pad_0x0e = 0;
    info.DamageBits = BitCast<unsigned>(damage);
    // No null test on the server interface.
    GetLocalServerInterface()->SPObjCollision(info, GetPlayerConnectionID());
}

// Retail: 0x0053a880
void CClientGameobj::Explode(Vector const* pos)
{
    if (m_ExplosionArch == nullptr)
    {
        MarkForRemoval(true);
        return;
    }
    m_EffectList.Clear(0);
    Vector const* const where = (pos != nullptr) ? pos : &GetPosition();
    Vector const copy = *where;
    m_Actions.Add(CAction_Explode::Create(m_ExplosionArch, this, &copy));
}

// Retail: 0x0053a4c0
void CClientGameobj::PlayHitSound(unsigned sourceID, Archetype::ISound* soundArch, Vector const* pos)
{
    // soundArch is a client sound archetype (SoundArch.cpp); one whose linked archetype is null
    // plays nothing.
    if (soundArch == nullptr || GetClientSoundArchLinked(soundArch) == nullptr)
        return;

    int const count = (m_SoundsBegin == nullptr) ? 0 : (int)(m_SoundsEnd - m_SoundsBegin);
    ISoundSource* voice = nullptr;

    // The first entry keyed to sourceID whose voice's archetype has the id of this
    // archetype's link.
    int index = 0;
    for (index = 0; index < count; ++index)
    {
        GameobjSound* const entry = &m_SoundsBegin[index];
        if (entry->SourceID != sourceID)
            continue;
        Archetype::ISound* const voiceArch = GetClientSoundSourceArch(entry->Source);
        Archetype::ISound* const linked = GetClientSoundArchLinked(soundArch);
        if (GetClientSoundArchID(voiceArch) == GetClientSoundArchID(linked))
        {
            voice = entry->Source;
            break;
        }
    }

    // Otherwise the first idle voice is taken over for sourceID.
    if (voice == nullptr)
    {
        for (index = 0; index < count; ++index)
        {
            GameobjSound* const entry = &m_SoundsBegin[index];
            if (!entry->Source->IsActive())
            {
                voice = entry->Source;
                entry->SourceID = sourceID;
                break;
            }
        }
    }

    // Otherwise a new Source3D posed on this object's engine instance, appended to the pool --
    // a vector insert at the end, growing by max(size, 1).
    if (voice == nullptr)
    {
        voice = CreateClientSoundSource3D();
        Transform pose;
        pose.rotation = Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
        pose.translation = {0.0f, 0.0f, 0.0f};
        int const attach = (int)GetIndex();
        voice->SetPose(attach, &pose);

        GameobjSound added;
        added.SourceID = sourceID;
        added.Source = voice;
        if (m_SoundsCap - m_SoundsEnd < 1)
        {
            int const size = (m_SoundsBegin == nullptr) ? 0 : (int)(m_SoundsEnd - m_SoundsBegin);
            int const grow = (m_SoundsBegin == nullptr || size <= 1) ? 1 : size;
            int newCapacity = size + grow;
            if (newCapacity < 0)
                newCapacity = 0;
            GameobjSound* const block = static_cast<GameobjSound*>(
                ::operator new((size_t)newCapacity * sizeof(GameobjSound)));
            int copy = 0;
            for (copy = 0; copy < size; ++copy)
                block[copy] = m_SoundsBegin[copy];
            block[size] = added;
            ::operator delete(m_SoundsBegin);
            m_SoundsCap = block + newCapacity;
            m_SoundsEnd = block + size + 1;
            m_SoundsBegin = block;
        }
        else
        {
            *m_SoundsEnd = added;
            ++m_SoundsEnd;
        }
    }

    // A voice already playing is rewound; an idle one starts on the archetype.
    voice->SetPosition(const_cast<Vector*>(pos));
    voice->SetPitch(GetClientSoundArchRandomPitch(soundArch));
    if (voice->IsActive())
        voice->SetStartOffset(0);
    else
        voice->Start(soundArch, 0);
}

// Retail: 0x00539f90
void CClientGameobj::SpawnSurfaceHitEffect(unsigned sourceID, EffectArch* effectArch,
                                           Vector const* pos, Vector const* normal,
                                           EffectCompanion* companionOut)
{
    // companionOut is never read.
    (void)companionOut;
    if (static_cast<IObjRW*>(this) == GetPlayerObjRW() &&
        GetGameOption(GAME_OPT_SURFACE_HIT_EFFECTS) == 0)
        return;
    if (effectArch == nullptr)
        return;

    // No VisEffect -> straight to the sound.
    if (effectArch->VisEffect != nullptr)
    {
        // No null test on the allocation.
        CParticleEffect* const effect = ParticleEffectCreate();
        if (effect->Start(effectArch) == 0)
        {
            effect->Release();
        }
        else
        {
            // The slot: the first empty or deactivated (EFFECT_FLAG_DEACTIVATED) one, else the
            // one whose run time is lowest strictly below HIT_EFFECT_REPLACE_CEILING, else slot 0.
            int chosen = 0;
            float best = HIT_EFFECT_REPLACE_CEILING;
            int index = 0;
            for (index = 0; index < HIT_EFFECT_SLOT_COUNT; ++index)
            {
                CParticleEffect* const slot = m_HitEffects[index];
                if (slot == nullptr || (slot->EffectFlags & EFFECT_FLAG_DEACTIVATED) != 0)
                {
                    chosen = index;
                    break;
                }
                if (slot->GetRunTime() < best)
                {
                    best = slot->GetRunTime();
                    chosen = index;
                }
            }
            // Every m_HitEffects entry is a base CParticleEffect made right here, so Kill is
            // CParticleEffect's own.
            if (m_HitEffects[chosen] != nullptr)
            {
                m_HitEffects[chosen]->CleanupAlchemy();
                m_HitEffects[chosen]->Kill();
                m_HitEffects[chosen]->Release();
                m_HitEffects[chosen] = nullptr;
            }
            m_HitEffects[chosen] = effect;

            // Into object space (the game object math engine); no null test on the object.
            Transform const& objXform = m_Object->GetTransform();
            Vector localPos;
            GameobjMathEngine()->InverseTransform(localPos, objXform,
                                                  *pos);
            Vector localNormal;
            GameobjMathEngine()->InverseRotate(localNormal, objXform,
                                               *normal);
            Transform attachXform;
            BuildHitEffectTransform(&attachXform, m_Object, localNormal, localPos);
            effect->Attach(this, (int)GetIndex(), &attachXform);
        }
    }

    if (effectArch->SndEffect != nullptr)
        PlayHitSound(sourceID, effectArch->SndEffect, pos);
}

// Retail: 0x0053a230
void CClientGameobj::SpawnSplashHitEffect(EffectArch* effectArch, Vector const* pos,
                                          Vector const* normal, Vector const* velocity,
                                          EffectCompanion* companionOut)
{
    if (static_cast<IObjRW*>(this) == GetPlayerObjRW() &&
        GetGameOption(GAME_OPT_SPLASH_HIT_EFFECTS) == 0)
        return;
    if (effectArch == nullptr)
        return;
    if (!EffectTypeWithinPerf(effectArch->EffectType))
        return;

    // Into object space. The object-space velocity is computed and never read again.
    Transform const& objXform = m_Object->GetTransform();
    Vector localPos;
    GameobjMathEngine()->InverseTransform(localPos, objXform,
                                          *pos);
    Vector localNormal;
    GameobjMathEngine()->InverseRotate(localNormal, objXform,
                                       *normal);
    Vector localVelocity;
    GameobjMathEngine()->InverseRotate(localVelocity, objXform,
                                       *velocity);

    // The negated world velocity is reflected off the object-space normal (the two spaces are
    // mixed as in the original).
    Vector incoming;
    incoming.x = -velocity->x;
    incoming.y = -velocity->y;
    incoming.z = -velocity->z;
    float const scale = (localNormal.z * incoming.z + localNormal.y * incoming.y +
                         localNormal.x * incoming.x) * 2.0f;
    Vector direction;
    direction.x = localNormal.x * scale - incoming.x;
    direction.y = localNormal.y * scale - incoming.y;
    direction.z = localNormal.z * scale - incoming.z;

    Transform effectXform;
    BuildHitEffectTransform(&effectXform, m_Object, direction, localPos);
    CliCreateEffectOneShot(effectArch, this, (int)GetIndex(), &effectXform,
                           companionOut);
}

// Retail: 0x0053e4a0
void CClientGameobj::UpdateNebula(float dt)
{
    (void)dt;
}

// Retail: 0x0053a960
int CClientGameobj::GetCachedAttitude()
{
    int const countdown = m_AttitudeCountdown;
    if (countdown > 0)
    {
        m_AttitudeCountdown = countdown - 1;
        return m_CachedAttitude;
    }
    // 8 when the countdown was exactly 0, 1 when it was negative (the ctor's -1: the first
    // call refreshes again soon).
    m_AttitudeCountdown = (countdown >= 0) ? 8 : 1;
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        m_CachedAttitude = 0;
        return m_CachedAttitude;
    }
    m_CachedAttitude = GetAttitudeClass(player, this);
    return m_CachedAttitude;
}

// Retail: 0x0053a9f0
bool CClientGameobj::GetFlag3IfSurfaceWidthUnchanged() const
{
    if ((unsigned)m_HUDLabelSurfaceWidth != g_RenderSurfaceWidth)
        return false;
    return ((m_Flags >> 3) & 1) != 0;
}

// Retail: 0x0053aa10
void CClientGameobj::SetFlag3(bool value)
{
    m_Flags = (unsigned char)((m_Flags & ~8u) | (((unsigned)value << 3) & 8));
    if ((m_Flags & 8) != 0)
        m_HUDLabelSurfaceWidth = (int)g_RenderSurfaceWidth;
}

// IObjAffect: CClientGameobj's own entries. Each is a one-line error stub (-3, -8 or 0), the
// same pattern as CSrvGameObject's. CClientSimpleGameobj and CClientSolarGameobj keep every
// entry; CClientEquippedObj and CClientShipGameobj override some.
// Retail: 0x0053a950
int CClientGameobj::SetThrottle(float) { return -3; }
// Retail: 0x0053a950
int CClientGameobj::SetAxisThrottle(Vector const&) { return -3; }
// Retail: 0x0053a950
int CClientGameobj::SetNudgeVec(Vector const&) { return -3; }
// Retail: 0x0053a950
int CClientGameobj::SetStrafeDir(StrafeDir) { return -3; }
// Retail: 0x0053a900
int CClientGameobj::SetFormationLeader(IObjRW*) { return -8; }
// Retail: 0x0053a900
int CClientGameobj::SetFormationOffset(Vector const&) { return -8; }
// Retail: 0x0053a900
int CClientGameobj::AddFormationFollower(IObjRW*) { return -8; }
// Retail: 0x0053a900
int CClientGameobj::RemoveFormationFollower(IObjRW*) { return -8; }
// Retail: 0x004b5010
int CClientGameobj::GetFormationFollowerCount() { return 0; }
// Retail: 0x0053a900
int CClientGameobj::SetFollowLeader(IObjRW*) { return -8; }
// Retail: 0x0053a900
int CClientGameobj::SetFollowOffset(Vector const&) { return -8; }
// Retail: 0x0053a900
int CClientGameobj::AddFollowFollower(IObjRW*) { return -8; }
// Retail: 0x0053a900
int CClientGameobj::RemoveFollowFollower(IObjRW*) { return -8; }
// Retail: 0x0053a920
int CClientGameobj::FireWeapons(unsigned short const*, unsigned, Vector const*, int) { return -3; }
// Retail: 0x0053a910
int CClientGameobj::JettisonCargo(unsigned short, int, int) { return -3; }
// Retail: 0x0053a910
int CClientGameobj::TractorAll(unsigned short const*, std::vector<IObjRW*> const&, int) { return -3; }
// Retail: 0x0053a910
int CClientGameobj::TractorSingle(unsigned short const*, IObjRW*, int) { return -3; }
// Retail: 0x0053a920
int CClientGameobj::SetGunTarget(unsigned short const*, IObjRW*, unsigned short, int) { return -3; }
// Retail: 0x0053a910
int CClientGameobj::SetTarget(IObjRW*, unsigned short, int) { return -3; }
// Retail: 0x0053a910
int CClientGameobj::ToggleItem(unsigned short const*, bool, int) { return -3; }
// Retail: 0x0053a910
int CClientGameobj::ToggleCruise(bool, bool, int) { return -3; }
// Retail: 0x0053a940
int CClientGameobj::ToggleThrusters(bool, int) { return -3; }
// Retail: 0x0053a910
int CClientGameobj::UseItem(unsigned short, unsigned, int) { return -3; }
// Retail: 0x0053a8f0
int CClientGameobj::RequestEvent(int, unsigned const*, unsigned const*, int, CRequestCB*) { return -3; }
// Retail: 0x0053a910
int CClientGameobj::RequestCancel(int, unsigned const*, int) { return -3; }
// Retail: 0x0053a920
int CClientGameobj::GoTradelane(IObjInspect const*, IObjInspect const*, bool, float) { return -3; }
// Retail: 0x0053a930
int CClientGameobj::StopTradelane() { return -3; }
// Retail: 0x0053a940
int CClientGameobj::PlayShipVoice(int, int) { return -3; }
// Retail: 0x0053a950
int CClientGameobj::LaunchComplete(unsigned) { return -3; }
// Retail: 0x0053a950
int CClientGameobj::JumpInComplete(unsigned) { return -3; }

// ===========================================================================
// CClientSimpleGameobj
// ===========================================================================

// Retail: 0x00547440
CClientSimpleGameobj::CClientSimpleGameobj(ClientGameobjKind kind)
    : CClientGameobj(kind)
{
    m_WatchListed = 0;
}

// Retail: 0x00547470
CClientSimpleGameobj::~CClientSimpleGameobj()
{
    // Nothing of its own.
}

// Retail: 0x005474a0
void CClientSimpleGameobj::ApplyDamageList(DamageList const& damage)
{
    // Multiplayer only. Every entry of the list whose sub-object is the root
    // sets the CSimple's hit points; no null test on the narrowed object.
    if (SinglePlayer())
        return;
    for (std::list<DamageEntry>::const_iterator it = damage.Entries.begin();
         it != damage.Entries.end(); ++it)
    {
        if (it->SubObjID != SUBOBJ_ID_ROOT)
            continue;
        ObjectCast<CSimple>(m_Object, CObject::CLASS_SIMPLE)->SetHitPts(it->HitPts);
    }
}

// Retail: 0x00547500
void CClientSimpleGameobj::Destroy(int destroyType)
{
    // No null test on the narrowed object.
    ObjectCast<CSimple>(m_Object, CObject::CLASS_SIMPLE)->SetHitPts(0.0f);
    CClientGameobj::Destroy(destroyType);
}

// Retail: 0x00547530
unsigned CClientSimpleGameobj::GetTypeBits() const
{
    // The CSimple's m_TypeBits, no null test.
    return ObjectCast<CSimple>(m_Object, CObject::CLASS_SIMPLE)->GetType();
}

// Retail: 0x00547550
void CClientSimpleGameobj::SetWatchListed(int unused, int watch)
{
    // The first argument is never read.
    (void)unused;
    bool const on = (watch == 1);
    m_WatchListed = on ? 1 : 0;
    if (on)
        GameobjWatchListAdd(this);
    else
        GameobjWatchListRemove(this);
}

// Retail: 0x00536100
void ExplosionArchAddRef(Archetype::Explosion const* expl)
{
    // The effect entries are a std::list in the original; here a vector.
    if (expl == nullptr)
        return;
    for (size_t index = 0; index < expl->Effects.size(); ++index)
    {
        EffectArch* const fx = FindEffectArch(&expl->Effects[index].FX.ID);
        if (fx != nullptr)
            fx->AddRef(1);
    }
    for (size_t index = 0; index < expl->InnardsDebrisObjects.size(); ++index)
    {
        Archetype::CRootArchetype* const simple = Archetype::GetSimple(expl->InnardsDebrisObjects[index]);
        if (simple != nullptr)
            simple->Load();
    }
}

// Retail: 0x00536170
void ExplosionArchRelease(Archetype::Explosion const* expl)
{
    // Archetype::Root::Release is Common's function, not a virtual call.
    if (expl == nullptr)
        return;
    for (size_t index = 0; index < expl->Effects.size(); ++index)
    {
        EffectArch* const fx = FindEffectArch(&expl->Effects[index].FX.ID);
        if (fx != nullptr)
            fx->Release();
    }
    for (size_t index = 0; index < expl->InnardsDebrisObjects.size(); ++index)
    {
        Archetype::CRootArchetype* const simple = Archetype::GetSimple(expl->InnardsDebrisObjects[index]);
        if (simple != nullptr)
            simple->Release();
    }
}
