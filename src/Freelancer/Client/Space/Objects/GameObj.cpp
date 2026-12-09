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
#include "EquippedObj.h" // CClientEquippedObj (CreateOpenConnect)
#include "Port/BitCast.h"

#include "GameObjInternal.h"

#include "DALib/DALib.h"
#include "Space/Effects/CliLauncher.h"   // GameobjEffectListStorage::Clear / fire-host ports
#include "Common/CliArch.h"       // Archetype::CliShipBayDoorSound (CliShip +0x54 / +0x58, retail +0x58 / +0x5c)
#include "Debris.h"       // FindDebrisArch / CreateDebrisGameobjForObject (FUN_00533d10)
#include "Space/Effects/ClientEquipFX.h"     // CClientGameobj::RebuildEquipFX / CClientGameobj::ClearEquipFX
#include "Space/Effects/Action_Explode.h"    // Action_Explode (FUN_005361e0)
#include "Space/Effects/ClientFuse.h"         // FuseBurnNode
#include "ClientObjDB.h"        // GetClientObjDB (DAT_00678a2c)
#include "Common/Csys.h"         // Transform (the launch camera's Csys)
#include "Common/FLIDMaker.h"           // CreateID
#include "Common/INIReader.h"          // INI_Reader (Solar ReadINI, FUN_005485c0)
#include "Common/NewCharDB.h"
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"      // DestroyType
#include "Common/CmnMisc.h"         // SinglePlayer, GetFileSysPath (Common exports)
#include "DACOM/DACOM.h"               // FDUMP
#include "Common/PhySys.h"       // Collision::CalcCollisionDamage
#include "Space/Effects/EffectTypes.h"    // EffectTypeWithinPerf (FUN_004fd570)
#include "EngBase/EngBase.h"
#include "Common/Graphics/FadeToBlack.h"       // SetFadeImmediate (FUN_00412070)
#include "Common/Graphics/EngineLight.h"        // m_EngineLight setters (FUN_00544230)
#include "Core/GameOptions.h"        // GetGameOption (FUN_005792b0)
#include "Core/RenderMgr.h"           // g_RenderSurfaceWidth (DAT_00610850)
#include "Core/PerfOptions.h"        // GetPerfOptionSlot (FUN_005b3510)
#include "Common/Audio/ClientSoundArch.h"     // LookupClientSoundArch (FUN_0042ae40), Source3D factory
#include "NeuroNet/NNMessaging.h"        // NNVoiceEnqueue (FUN_00489e80)
#include "NeuroNet/NNModal.h"            // g_NNScreenUp (DAT_0067dcc8), NNArrivalTextShow (FUN_0045b310)
#include "Interface/EventHandler.h" // HUDPostCommand (FUN_005763b0)
#include "Space/HUD/HUD_DamageIndicator.h" // GetHUDDamageIndicator (DAT_00674a10), FUN_004d6d40 / 004d6cd0
#include "Space/HUD/HUD_Status.h"     // GetHUDStatus (DAT_00674aa0)
#include "Space/Effects/JumpEffect.h"         // JumpShipEffect (Ship +0x188, dtor FUN_00503a80)
#include "Space/Effects/GateTunnel.h"         // CGateTunnel::Light (+0x2a8, Ship slot 97 LAB_00546480)
#include "Common/Graphics/PartCache.h"          // CopyTransform12 (FUN_00406880)
#include "Render/IFLAppearance.h" // FUN_005462d0 / 00546380 / 00546400
#include "Space/HUD/HUD_Waypoint.h"        // CHUD_Waypoint::GetInstance (DAT_00674bc8), FUN_004f4d20 / 004f4ca0
#include "Common/Mouse.h"       // GetClientMouseCursorDrawFlag (FUN_0041dd90)
#include "Interface/Controls/UIPulse.h"         // g_NNPaletteViolet (DAT_00679b80)
#include "Interface/Win3DEngineSubmit.h" // FUN_00433f40 / FUN_00434630 (Solar waypoint marker)
#include "Space/ActionLand.h"  // Action_Land (FUN_00542b70)
#include "Space/Effects/ParticleEffect.h"     // CParticleEffect, CParticleEffect::Kill / Release
#include "Space/PlayerBehavior.h"     // GetPlayerObjRW (FUN_0054baf0)
#include "Space/PlayerSpawn.h"        // GetPlayerCharacterID (DAT_00673378), GetPlayerConnectionID
#include "RendComp/RendComp.h"     // IRenderer2 (Guided slot 112's extents / centre)
#include "Shading/Shading.h"          // IMaterialBatcher2::FlushAll
#include "Network/ServerConnect.h"      // GetLocalServerInterface (DAT_0067ecd0)
#include "SoundManager/SoundManager.h"        // ISoundSource
#include "Space/Cameras/SpaceCamera.h"        // CSpaceApp::SetDockingCameraTransform / CSpaceApp::RequestCameraMode
#include "Space/SceneObjDraw.h" // GameobjMathEngine, FUN_00533880 / FUN_00533930
#include "Space/SpaceApp.h"         // SetPendingLandBase (FUN_00548ef0)
#include "Space/Environment/StarSphere.h"         // CStarSphere (Solar +0xe4)
#include "Space/Environment/StarSys.h"            // StarSysSuppressPlayerCollisions, GetAttitudeClass
#include "Space/Environment/TexturePanels.h"      // TexturePanelsCreate / Load (Solar "ring", FUN_005485c0)
#include "Space/Effects/TradeLaneRingRuntime.h"        // TradeLaneShipGoHandler (the LAB_00546e90 tail)
#include "Common/Graphics/VisEffectArch.h"     // FindEffectArch / EffectArch::AddRef / EffectArch::Release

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

void CClientGameobj::CreateOfClass(CObject::Class objectClass, Archetype::CRootArchetype* arch)
{
    // FUN_00539bc0. create_instance's return value is dropped (the engine stores the id at
    // CObject+4 through IEngineInstance::initialize_instance). No null tests. open is NOT part
    // of it -- the caller does that afterwards.
    m_Object = CObject::Alloc(objectClass);
    arch->CreateInstance(static_cast<IEngineInstance*>(m_Object));
    DALib::g_Engine->UpdateInstance(m_Object->GetIndex(), 0,
                                  nullptr);
    Advise(true);
}

// The create tail FUN_005477d0 (solar, 0x303) and LAB_00546550 (ship, 0x503) share. No
// null test on the narrowed object.
void CreateOpenConnect(CClientEquippedObj* self, CObject::Class objectClass,
                       Archetype::CRootArchetype* arch)
{
    self->CreateOfClass(objectClass, arch);
    ObjectCast<CObject>(self->GetObject(), objectClass)->Open(arch);
    ObjectCast<CEqObj>(self->GetObject(), objectClass)->Connect(static_cast<INotify*>(self));
}

bool FindAndConnect(CClientEquippedObj* self, CObject::Class objectClass, unsigned const& id)
{
    // The reference overload ?Find@CObject@@SAPAU1@ABIW4Class@1@@Z, as the exe imports.
    self->CBase::Cobject(CObject::Find(id, objectClass));
    self->Advise(true);
    ObjectCast<CEqObj>(self->GetObject(), objectClass)
        ->Connect(static_cast<INotify*>(self));
    return self->GetObject() != nullptr;
}

// Helpers local to this file.
namespace
{
    // DAT_00613e60 (.data, 3; read only by FUN_00539f90): how many m_HitEffects slots it scans.
    constexpr int HIT_EFFECT_SLOT_COUNT = 3;
    // The replace-by-lowest ceiling (an immediate in FUN_00539f90).
    constexpr float HIT_EFFECT_REPLACE_CEILING = 100.0f;
    static_assert(sizeof(CClientGameobj::m_HitEffects) / sizeof(CClientGameobj::m_HitEffects[0]) ==
                      HIT_EFFECT_SLOT_COUNT,
                  "HitEffects holds DAT_00613e60 slots");

    // The companion of the object's archetype, or null -- CObject::get_archetype called twice
    // with a null test on the object and on the archetype, as slots 104 / 105 do.
    Archetype::ICliObj* CompanionOfObjectArchetype(CObject* obj)
    {
        if (obj == nullptr || obj->GetArchetype() == nullptr)
            return nullptr;
        return obj->GetArchetype()->Companion;
    }

    // The hit-effect placement shared by FUN_00539f90 and FUN_0053a230: GetDirectionMatrix on
    // {the object's orientation, zero translation} and the object-space direction; the result's
    // columns taken in the order 0, -2, 1; the object-space point as the translation. No null
    // test on the object.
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
// GameObject
// ===========================================================================

CClientGameobj::CClientGameobj(ClientGameobjKind kind)
    // The effect list is a member (EH state 1 -> 2); from here on an exception destroys it
    // through FUN_005393e0.
    : m_EffectList((unsigned char)(int)kind)
{
    // FUN_005392d0. ListNext / ListPrev (+0x14 / +0x18), m_CachedAttitude (+0x9c) and
    // bWatchListed (+0xa8) are not written: the ObjDB link, FUN_0053a960 and the derived
    // constructors set them.
    unsigned char const kindByte = (unsigned char)(int)kind;
    m_ManagerKind = kind;

    // Only the low nibble of the flag byte is cleared; the rest keeps whatever the allocation
    // held.
    m_Flags = (unsigned char)(m_Flags & 0xf0);
    m_NebulaUpdateTimer = 0.0f;
    m_CurrentNebula = nullptr;
    m_NebulaFogFactor = 0.0f;
    m_ExplosionArch = nullptr;
    // m_HUDLabel: FUN_004144b0 -- FontString's own constructor, run as a member.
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

CClientGameobj::~CClientGameobj()
{
    // FUN_005394b0 (this = the CBase sub-object).
    m_HUDLabel.ClearContents(); // FUN_004144f0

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
        effect->Kill(); // vt+4 (LAB_004f84d0, shared by both particle vtables)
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

    // The font string's own destructor, inlined in retail at this point. Called explicitly to
    // keep retail's order against the hand-written teardowns around it; ~FontString then runs
    // on an empty string.
    m_HUDLabel.Destroy();

    // Retail then inlines the effect list's destructor (FUN_005393e0) -- here
    // ~GameobjEffectList, run as a member after ~FontString (+0x48) and before ~ActionDB
    // (+0x20), the order retail's EH states give.
}

unsigned int const CClientGameobj::GetID() const
{
    // LAB_00524e70
    CObject* const obj = ObjectCast<CObject>(m_Object, CObject::CLASS_SIMPLE);
    if (obj == nullptr)
        return 0;
    return static_cast<CSimple const*>(obj)->GetID();
}

CEqObj* CClientGameobj::GetEqObject() const
{
    return ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
}

bool CClientGameobj::IsExploding() const
{
    // LAB_00524e20
    return ((m_Flags >> 2) & 1) != 0;
}

bool CClientGameobj::IsDead() const
{
    // LAB_00524e30
    return (m_Flags & 1) != 0;
}

void CClientGameobj::MarkForRemoval(bool value)
{
    // FUN_00539c10: the object's collisions go off whatever the argument was.
    m_Flags = (unsigned char)((m_Flags & ~1u) | ((unsigned)value & 1));
    if (m_Object != nullptr)
        m_Object->EnableCollisionsR(false);
}

bool CClientGameobj::Slot160() const
{
    // LAB_00524e40
    return ((m_Flags >> 1) & 1) != 0;
}

void CClientGameobj::Slot164(bool value)
{
    // LAB_00539c40
    m_Flags = (unsigned char)((m_Flags & ~2u) | (((unsigned)value << 1) & 2));
}

void CClientGameobj::Create(Archetype::CRootArchetype* arch)
{
    // LAB_005396f0: FUN_00539bc0's body inlined with class 1.
    CreateOfClass(CObject::CLASS_OBJECT, arch);
}

void CClientGameobj::PostCreateInit()
{
    // FUN_00539740 -- no null tests on the object or its archetype.
    Archetype::CRootArchetype* const arch = m_Object->GetArchetype();
    IDString const* const explosionID = &arch->ExplosionArch; // Arch+0x24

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

void CClientGameobj::Update(float dt)
{
    // FUN_00539c60
    m_Actions.Update(dt);
    UpdateNebula(dt);
}

float CClientGameobj::GetPhysicalRadiusAndCenter(Vector& center)
{
    // FUN_00539810: no null test.
    return m_Object->GetPhysicalRadiusR(center);
}

// FUN_00539820 -- CClientGameobj::PickLOD (vtable +0x17c).
unsigned* CClientGameobj::PickLOD(unsigned* outLOD, CSpaceCamera* camera, unsigned const* cachedLOD)
{
    // FUN_00539820. A cached LOD whose low word is non-zero is the answer.
    if (cachedLOD != nullptr && static_cast<unsigned short>(*cachedLOD) != 0)
    {
        *outLOD = *cachedLOD;
        return outLOD;
    }

    Vector center;
    const float radius = GetPhysicalRadiusAndCenter(center);

    // Center into view space through DAT_006789d0.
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

        // The archetype's companion, or 0 without an object or an archetype; its +0x08 / +0x0c
        // are read with no further test.
        Archetype::CCliObjArchetype const* companion = nullptr;
        if (m_Object != nullptr && m_Object->GetArchetype() != nullptr)
            companion = static_cast<Archetype::CCliObjArchetype const*>(
                m_Object->GetArchetype()->Companion);
        const float distRender = companion->GetDistanceRender();
        const float distLOD = companion->GetLODPick();

        // +0x08 > 0 (ordered): DistSq strictly below its square ends the pick; otherwise
        // high = 1.
        bool done = false;
        if (distRender > 0.0f)
        {
            const double renderSq = (double)distRender * distRender;
            if (distSq < renderSq)
                done = true;
            else
                lodHigh = 1;
        }
        // +0x0c > 0 and DistSq strictly above its square -> high = 2.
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

// FUN_00539980 -- CClientGameobj::SubmitDraw (vtable +0x188).
unsigned* CClientGameobj::SubmitDraw(unsigned* outLOD, CSpaceCamera* camera, unsigned cachedLOD,
                                  Transform const* xform, void* extra)
{
    // FUN_00539980
    PreSubmitDraw();

    // The pick is written back over the CachedLod argument, which every later read uses.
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

    // 8 unless this object is the player's IObjRW. For the player, FUN_004022d0 (DAT_006101d4)
    // above 0.75 (or unordered) -> 0; otherwise FUN_00402580 with its result unused, and 0x80.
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

    // FUN_005b3510(0) above 0 (NaN skips).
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

    // Renderer Slot7; no test of the renderer.
    int const result = DALib::g_Renderer->RenderInstance(camera, (intptr_t)inst,
                                              1.0f, flags, submitXform, extra);

    // Signed compare.
    if (result >= 3)
        DALib::g_MaterialBatcher->FlushAll(1);

    *outLOD = (unsigned)(unsigned short)result | 0xffff0000;
    return outLOD;
}

void CClientGameobj::PreSubmitDraw()
{
    // LAB_00401e90: empty.
}

CNebulaEffect* CClientGameobj::GetNebula(float* outB)
{
    // LAB_00524e50
    *outB = m_NebulaFogFactor;
    return m_CurrentNebula;
}

void CClientGameobj::ResetNebula()
{
    // LAB_00524e60
    m_CurrentNebula = nullptr;
    m_NebulaFogFactor = 0.0f;
    m_NebulaUpdateTimer = 10.0f;
}

void CClientGameobj::OnCollision(ClientCollisionRecord const* a, void const* b, CClientGameobj* other, void const* d)
{
    // FUN_00539c90. No null test on Other.
    other->OnSurfaceCollisionHit(a, d, this, b);
    ReportCollisionToServer(a, b, other, d);
}

void CClientGameobj::ApplyDamageList(DamageList const& damage)
{
    // LAB_0053e4a0: empty.
    (void)damage;
}

void CClientGameobj::Destroy(int destroyType)
{
    // FUN_0053a820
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

void CClientGameobj::OnSurfaceCollisionHit(ClientCollisionRecord const* contact, void const* b, CClientGameobj* other,
                             void const* d)
{
    // FUN_00539cd0. B and D are not read.
    (void)b;
    (void)d;
    Vector const* const hit = &contact->Point;
    float const speed = sqrtf(hit->x * hit->x + hit->y * hit->y + hit->z * hit->z);
    // Other's mass is read first.
    float const otherMass = other->GetMass();
    float const myMass = GetMass();
    float const damage = Collision::CalcCollisionDamage(speed, myMass, otherMass);
    // FUN_00407450 picks the distance record for the damage.
    EffectArch* const effect =
        Archetype::CliObjPickDistanceRecord(CompanionOfObjectArchetype(m_Object), damage);
    SpawnSurfaceHitEffect(other->GetID(), effect, hit, &contact->SurfaceNormal, nullptr);
}

void CClientGameobj::OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition)
{
    // FUN_00539d80. A points at the hit point and the surface normal (+0x0c); B is not read.
    // None of the narrowed munition objects below is tested for null.
    (void)b;
    Vector const* const hit = &a->Point;
    Archetype::CMunitionArchetype const* const munArch =
        static_cast<Archetype::CMunitionArchetype const*>(ObjectCast<CObject>(munition->m_Object, CObject::CLASS_PROJECTILE)->GetArchetype());
    // FUN_00407450: the distance record for the munition's hull_damage.
    EffectArch* const hullEffect =
        Archetype::CliObjPickDistanceRecord(CompanionOfObjectArchetype(m_Object), munArch->HullDamage);
    // Keyed by the shot's owner.
    CProjectile const* const shot = ObjectCast<CProjectile>(munition->m_Object, CObject::CLASS_MUNITION);
    SpawnSurfaceHitEffect(shot->GetOwner(), hullEffect, hit, &a->SurfaceNormal, nullptr);
    // FUN_00408a70: a random live effect of the munition's companion.
    EffectArch* const liveEffect = Archetype::CliMunitionPickLiveEffect(
        ObjectCast<CObject>(munition->m_Object, CObject::CLASS_PROJECTILE)->GetArchetype()->Companion);
    Vector const velocity = ObjectCast<CObject>(munition->m_Object, CObject::CLASS_OBJECT)->GetVelocity();
    SpawnSplashHitEffect(liveEffect, hit, &a->SurfaceNormal, &velocity, nullptr);
}

void CClientGameobj::SetSubTarget(unsigned short subObj, unsigned targetID, unsigned short targetSubObj)
{
    // LAB_0053f780: empty.
    (void)subObj;
    (void)targetID;
    (void)targetSubObj;
}

void CClientGameobj::ReportCollisionToServer(ClientCollisionRecord const* a, void const* b, CClientGameobj* other, void const* d)
{
    // FUN_00539e70. A is not read; B and D are sub-object ids (low words).
    (void)a;
    if (other->GetID() == 0)
        return;
    // In multiplayer only collisions of objects the local player owns report; a failed narrow
    // compares the player's own connection id (DAT_00673344) and so passes.
    if (!SinglePlayer())
    {
        CObject* const otherObj = ObjectCast<CObject>(other->m_Object, CObject::CLASS_SIMPLE);
        unsigned const owner = (otherObj != nullptr)
                                   ? static_cast<CSimple const*>(otherObj)->GetOwnerPlayer()
                                   : GetPlayerConnectionID();
        if (owner != GetPlayerConnectionID())
            return;
    }
    // Other's velocity is read first.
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
    // Retail never writes +0x0e; zero here.
    SPObjCollisionInfo info;
    info.SourceID = GetID();
    info.SourceSubObjID = (unsigned short)reinterpret_cast<uintptr_t>(b);
    info.Pad_0x06 = 0;
    info.TargetID = other->GetID();
    info.TargetSubObjID = (unsigned short)reinterpret_cast<uintptr_t>(d);
    info.Pad_0x0e = 0;
    info.DamageBits = BitCast<unsigned>(damage);
    // IServer slot 55 (+0xdc), no null test.
    GetLocalServerInterface()->SPObjCollision(info, GetPlayerConnectionID());
}

void CClientGameobj::Explode(Vector const* pos)
{
    // FUN_0053a880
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

void CClientGameobj::PlayHitSound(unsigned sourceID, Archetype::ISound* soundArch, Vector const* pos)
{
    // FUN_0053a4c0. SoundArch is a client sound archetype (SoundArch.cpp); one whose slot 12
    // (+0x30, the lod link) is null plays nothing.
    if (soundArch == nullptr || GetClientSoundArchLinked(soundArch) == nullptr)
        return;

    int const count = (m_SoundsBegin == nullptr) ? 0 : (int)(m_SoundsEnd - m_SoundsBegin);
    ISoundSource* voice = nullptr;

    // The first entry keyed to SourceId whose voice's archetype has the id of this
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

    // Otherwise the first idle voice is taken over for SourceId.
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
    // the VC6 vector insert at end, growing by max(size, 1).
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

void CClientGameobj::SpawnSurfaceHitEffect(unsigned sourceID, EffectArch* effectArch,
                                           Vector const* pos, Vector const* normal,
                                           EffectCompanion* companionOut)
{
    // FUN_00539f90. CompanionOut is never read.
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
// FUN_004f8160 — vtable[0] start(EffectArch*).
        if (effect->Start(effectArch) == 0)
        {
            effect->Release();
        }
        else
        {
            // The slot: the first empty or dying (EffectFlags bit 1) one, else the one whose +0x78
            // is lowest strictly below 100.0f, else slot 0.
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
            // Every m_HitEffects entry is a base ParticleEffect made right here, so its vt+4 is
            // LAB_004f84d0.
            if (m_HitEffects[chosen] != nullptr)
            {
                m_HitEffects[chosen]->CleanupAlchemy();
                m_HitEffects[chosen]->Kill();
                m_HitEffects[chosen]->Release();
                m_HitEffects[chosen] = nullptr;
            }
            m_HitEffects[chosen] = effect;

            // Into object space (DAT_006789d0's math engine); no null test on the object.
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

void CClientGameobj::SpawnSplashHitEffect(EffectArch* effectArch, Vector const* pos,
                                          Vector const* normal, Vector const* velocity,
                                          EffectCompanion* companionOut)
{
    // FUN_0053a230
    if (static_cast<IObjRW*>(this) == GetPlayerObjRW() &&
        GetGameOption(GAME_OPT_SPLASH_HIT_EFFECTS) == 0)
        return;
    if (effectArch == nullptr)
        return;
    if (!EffectTypeWithinPerf(effectArch->EffectType))
        return;

    // Into object space. The object-space velocity is computed and never read again (retail
    // overwrites its buffer).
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

    // The negated WORLD velocity is reflected off the object-space normal (retail mixes the
    // two spaces).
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

void CClientGameobj::UpdateNebula(float dt)
{
    // LAB_0053e4a0: empty.
    (void)dt;
}

int CClientGameobj::GetCachedAttitude()
{
    // FUN_0053a960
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
    m_CachedAttitude = GetAttitudeClass(player, this); // FUN_0045a490
    return m_CachedAttitude;
}

bool CClientGameobj::GetFlag3IfSurfaceWidthUnchanged() const
{
    // FUN_0053a9f0
    if ((unsigned)m_HUDLabelSurfaceWidth != g_RenderSurfaceWidth)
        return false;
    return ((m_Flags >> 3) & 1) != 0;
}

void CClientGameobj::SetFlag3(bool value)
{
    // FUN_0053aa10
    m_Flags = (unsigned char)((m_Flags & ~8u) | (((unsigned)value << 3) & 8));
    if ((m_Flags & 8) != 0)
        m_HUDLabelSurfaceWidth = (int)g_RenderSurfaceWidth;
}

// IObjAffect -- CClientGameobj's own table, .rdata:005de76c. Each entry is a retail
// one-instruction error stub (-3, -8 or 0; the stub's address is on each line) -- the same
// pattern as Server.dll GameObject's .rdata:06d6576c. Simple (005e0024) and Solar (005e0284)
// keep every entry; EquippedObj and Ship override some.
int CClientGameobj::SetThrottle(float) { return -3; }                                   // 0053a950
int CClientGameobj::SetAxisThrottle(Vector const&) { return -3; }                      // 0053a950
int CClientGameobj::SetNudgeVec(Vector const&) { return -3; }                          // 0053a950
int CClientGameobj::SetStrafeDir(StrafeDir) { return -3; }                             // 0053a950
int CClientGameobj::SetFormationLeader(IObjRW*) { return -8; }                         // 0053a900
int CClientGameobj::SetFormationOffset(Vector const&) { return -8; }                   // 0053a900
int CClientGameobj::AddFormationFollower(IObjRW*) { return -8; }                       // 0053a900
int CClientGameobj::RemoveFormationFollower(IObjRW*) { return -8; }                    // 0053a900
int CClientGameobj::GetFormationFollowerCount() { return 0; }                         // 004b5010
int CClientGameobj::SetFollowLeader(IObjRW*) { return -8; }                            // 0053a900
int CClientGameobj::SetFollowOffset(Vector const&) { return -8; }                      // 0053a900
int CClientGameobj::AddFollowFollower(IObjRW*) { return -8; }                          // 0053a900
int CClientGameobj::RemoveFollowFollower(IObjRW*) { return -8; }                       // 0053a900
int CClientGameobj::FireWeapons(unsigned short const*, unsigned, Vector const*, int) { return -3; }  // 0053a920
int CClientGameobj::JettisonCargo(unsigned short, int, int) { return -3; }                     // 0053a910
int CClientGameobj::TractorAll(unsigned short const*, std::vector<IObjRW*> const&, int) { return -3; }  // 0053a910
int CClientGameobj::TractorSingle(unsigned short const*, IObjRW*, int) { return -3; }          // 0053a910
int CClientGameobj::SetGunTarget(unsigned short const*, IObjRW*, unsigned short, int) { return -3; }  // 0053a920
int CClientGameobj::SetTarget(IObjRW*, unsigned short, int) { return -3; }              // 0053a910
int CClientGameobj::ToggleItem(unsigned short const*, bool, int) { return -3; }             // 0053a910
int CClientGameobj::ToggleCruise(bool, bool, int) { return -3; }                              // 0053a910
int CClientGameobj::ToggleThrusters(bool, int) { return -3; }                                    // 0053a940
int CClientGameobj::UseItem(unsigned short, unsigned, int) { return -3; }                // 0053a910
int CClientGameobj::RequestEvent(int, unsigned const*, unsigned const*, int, CRequestCB*) { return -3; }  // 0053a8f0
int CClientGameobj::RequestCancel(int, unsigned const*, int) { return -3; }                    // 0053a910
int CClientGameobj::GoTradelane(IObjInspect const*, IObjInspect const*, bool, float) { return -3; }  // 0053a920
int CClientGameobj::StopTradelane() { return -3; }                                      // 0053a930
int CClientGameobj::PlayShipVoice(int, int) { return -3; }                                     // 0053a940
int CClientGameobj::LaunchComplete(unsigned) { return -3; }                             // 0053a950
int CClientGameobj::JumpInComplete(unsigned) { return -3; }                            // 0053a950

// ===========================================================================
// Simple
// ===========================================================================

CClientSimpleGameobj::CClientSimpleGameobj(ClientGameobjKind kind)
    : CClientGameobj(kind)
{
    // FUN_00547440
    m_WatchListed = 0;
}

CClientSimpleGameobj::~CClientSimpleGameobj()
{
    // FUN_00547470 -> thunk_FUN_005394b0: nothing of Simple's own.
}

void CClientSimpleGameobj::ApplyDamageList(DamageList const& damage)
{
    // FUN_005474a0: multiplayer only. Every entry of the list whose sub-object is the root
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

void CClientSimpleGameobj::Destroy(int destroyType)
{
    // FUN_00547500: no null test on the narrowed object.
    ObjectCast<CSimple>(m_Object, CObject::CLASS_SIMPLE)->SetHitPts(0.0f);
    CClientGameobj::Destroy(destroyType);
}

unsigned CClientSimpleGameobj::GetTypeBits() const
{
    // LAB_00547530: the CSimple's +0xe0, no null test.
    return ObjectCast<CSimple>(m_Object, CObject::CLASS_SIMPLE)->GetType();
}

void CClientSimpleGameobj::SetWatchListed(int unused, int watch)
{
    // FUN_00547550: the first argument is never read.
    (void)unused;
    bool const on = (watch == 1);
    m_WatchListed = on ? 1 : 0;
    if (on)
        GameobjWatchListAdd(this);
    else
        GameobjWatchListRemove(this);
}

void ExplosionArchAddRef(Archetype::Explosion const* expl)
{
    // FUN_00536100. The effect entries are a std::list at +0x24 in retail; the port keeps a
    // vector. Innards debris ids are the vector at +0x44.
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

void ExplosionArchRelease(Archetype::Explosion const* expl)
{
    // FUN_00536170. Archetype::Root::Release is the Common import, not a virtual call.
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
