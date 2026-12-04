// The solar game object (CClientSolarGameobj): creation, update, the radius, the draw with
// the waypoint marker, collisions, the explosion, the [Solar] keys and the door / effect
// notify; and its factory ClientGameobjCreateSolar.
//
// The class is declared in Objects/ClientSolarGameobj.h; the base classes are in GameObj.cpp
// and EquippedObj.cpp.
//
// Retail: freelancer.exe, Client\space\solar.cpp.

#include "ClientSolarGameobj.h"
#include "EquippedObj.h"
#include "Common/EShield.h"
#include "Common/Loot.h"
#include "Common/Solar.h"
#include "GameObjInternal.h"
#include "DALib/DALib.h"
#include "Space/Effects/CliLauncher.h"   // GameobjEffectListStorage::Clear / CliEquipFirePacket / fire-host ports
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
#include "Space/HUD/HUD_Waypoint.h"        // GetHUDWaypoint (DAT_00674bc8), FUN_004f4d20 / 004f4ca0
#include "Common/Mouse.h"       // GetClientMouseCursorDrawFlag (FUN_0041dd90)
#include "Interface/Controls/UIPulse.h"         // g_NNPaletteViolet (DAT_00679b80)
#include "Interface/Win3DEngineSubmit.h" // FUN_00433f40 / FUN_00434630 (Solar waypoint marker)
#include "Space/ActionLand.h"  // Action_Land (FUN_00542b70)
#include "Space/Effects/ParticleEffect.h"     // CParticleEffect, CParticleEffect::Kill / Release
#include "Space/PlayerBehavior.h"     // GetPlayerObjRW (FUN_0054baf0)
#include "Space/PlayerSpawn.h"        // GetPlayerCharacterID (DAT_00673378), GetPlayerConnectionID
#include "RendComp/RendComp.h"     // IRenderer2 (Guided slot 112's extents / centre)
#include "Network/ServerConnect.h"      // GetLocalServerInterface (DAT_0067ecd0)
#include "SoundManager/SoundManager.h"        // ISoundSource
#include "Space/Cameras/SpaceCamera.h"        // SetDockingCameraTransform / RequestSpaceCameraMode
#include "Space/SceneObjDraw.h" // SetAppearanceInstanceValue (FUN_00533880), FUN_00533930
#include "Space/SpaceApp.h"         // SetPendingLandBase (FUN_00548ef0)
#include "Space/Environment/StarSphere.h"         // CStarSphere (Solar +0xe4)
#include "Space/Environment/StarSys.h"            // StarSysSuppressPlayerCollisions, GetAttitudeClass
#include "Space/Environment/TexturePanels.h"      // TexturePanelsCreate / Load (Solar "ring", FUN_005485c0)
#include "Space/Effects/TradeLaneRingRuntime.h"        // TradeLaneShipGoHandler (the LAB_00546e90 tail)
#include "Common/Graphics/VisEffectArch.h"     // FindEffectArch / EffectArch::AddRef / EffectArch::Release
#include "CreateEffect.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <set>
#include <string>
#include <windows.h>

// Helpers local to this file.
namespace
{
    // DAT_00678b88 -- solar.cpp's 3DMathEngine, acquired on first use by the radius slot.
    CI3DMathEngine* g_SolarMath = nullptr;
} // namespace

CClientSolarGameobj::CClientSolarGameobj()
    : CClientEquippedObj(ClientGameobjKind::SOLAR)
{
    // FUN_005475b0. m_DockScript's buffer past the first char is not written.
    m_StarSphere = 0;
    m_DockScript.length = 0;
    m_DockScript.data[0] = '\0';
    m_TradeLaneIdle = 1;
    m_BurnColor.r = 1.0f;
    m_BurnColor.g = 1.0f;
    m_BurnColor.b = 1.0f;
    m_JumpEffectID.Clear();
    m_JumpGateEffect = nullptr;
}

CClientSolarGameobj::~CClientSolarGameobj()
{
    // FUN_00547680. The m_JumpGateEffect field (dtor FUN_00502e40) is not written back.
    if (m_JumpGateEffect != nullptr)
        delete m_JumpGateEffect;
    // Disconnect from the ObjDB (DAT_00678a2c) and from this INotify; no null test on the
    // narrowed object.
    if (m_Object != nullptr)
    {
        CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
        eqObj->Disconnect(GetClientObjDB());
        ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->Disconnect(static_cast<INotify*>(this));
    }
}

void CClientSolarGameobj::Create(Archetype::CRootArchetype* arch)
{
    // FUN_005477d0
    CreateOpenConnect(this, CObject::CLASS_SOLAR, arch);
}

bool CClientSolarGameobj::Find(unsigned const& id)
{
    // FUN_00547760
    return FindAndConnect(this, CObject::CLASS_SOLAR, id);
}

void CClientSolarGameobj::PostCreateInit()
{
    // FUN_00547850: then the nebula at the position into +0x38, its fog factor into +0x3c
    // (FUN_005553b0).
    CClientEquippedObj::PostCreateInit();
    CNebulaEffect* const nebula =
        StarSysFindNebula(&GetPosition(), &m_NebulaFogFactor, nullptr);
    m_CurrentNebula = nebula;
}

void CClientSolarGameobj::Update(float dt)
{
    // FUN_00547880. In multiplayer the CSolar (no null test) runs the dumb update.
    if (!SinglePlayer())
        ObjectCast<CObject>(m_Object, CObject::CLASS_SOLAR)->Update(dt, CObject::UPDATE_DUMB);

    CClientEquippedObj::Update(dt);

    if (m_JumpGateEffect != nullptr)
        m_JumpGateEffect->Update(dt); // FUN_00502f00

    // The star's slot 2 (LAB_00511690).
    if (m_StarSphere != nullptr)
    {
        m_StarSphere->UpdateIntensity(dt);
    }
}

float CClientSolarGameobj::GetPhysicalRadiusAndCenter(Vector& center)
{
    // LAB_00548110 -- the solar's radius about Center. A star gives its owner's position and
    // its glow extent.
    if (m_StarSphere != nullptr)
    {
        Vector starPos;
        m_StarSphere->GetOwnerPosition(&starPos);
        center = starPos;
        return m_StarSphere->MaxGlowScale();
    }

    // A planet / star / moon type (TypeBits & 7; no null test on the narrowed object) -> the
    // engine instance's extent, Center taken to world space.
    CSimple* const simple = ObjectCast<CSimple>(m_Object, CObject::CLASS_SOLAR);
    if ((simple->m_TypeBits & (OBJ_MOON | OBJ_PLANET | OBJ_SUN)) != 0)
    {
        float radius = 0.0f;
        long const inst = GetIndex();
        DALib::g_Engine->GetInstanceExtent(inst, 0,
                                         &radius, &center);
        Transform const& xform = reinterpret_cast<Transform const&>(GetOrientation());
        if (g_SolarMath == nullptr)
            g_SolarMath = Acquire3DMathEngine();
        Vector world;
        g_SolarMath->TransformXform(world, xform, center);
        center = world;
        return radius;
    }

    return CClientGameobj::GetPhysicalRadiusAndCenter(center);
}

unsigned* CClientSolarGameobj::SubmitDraw(unsigned* outLOD, CSpaceCamera* camera, unsigned cachedLOD,
                                       Transform const* xform, void* extra)
{
    // LAB_00548220 -- the solar draw. Every path that draws nothing returns LOD {0, 0xffff}.
    unsigned lod = 0xffff0000;
    CSimple* const simple = ObjectCast<CSimple>(m_Object, CObject::CLASS_SOLAR);

    // A star is drawn only with option 0x24 on, and gives {4, 0xffff}.
    if (m_StarSphere != nullptr)
    {
        if (GetGameOption(GAME_OPT_SUN) == 0)
        {
            *outLOD = lod;
            return outLOD;
        }
        m_StarSphere->DrawSimple(camera);
        *outLOD = 0xffff0004;
        return outLOD;
    }

    unsigned const typeBits = simple->m_TypeBits;
    bool submit = false;
    if ((typeBits & (OBJ_MOON | OBJ_PLANET | OBJ_SUN)) != 0)
    {
        // Planet / star / moon -> drawn only with option 0x23 on.
        if (GetGameOption(GAME_OPT_PLANETS) == 0)
        {
            *outLOD = lod;
            return outLOD;
        }
        submit = true;
    }
    else if ((typeBits & OBJ_BLACKHOLE) != 0)
    {
        *outLOD = lod;
        return outLOD;
    }
    else if (((typeBits >> 9) & 1) == 0)
    {
        // Not a waypoint solar (bit 9) -> the ordinary draw.
        submit = true;
    }

    if (submit)
    {
        // EquippedObj's draw FUN_00533780 into a temporary.
        unsigned temp = 0;
        unsigned* const result =
            CClientEquippedObj::SubmitDraw(&temp, camera, cachedLOD, xform, extra);
        *outLOD = *result;
        return outLOD;
    }

    // The waypoint marker -- only while the software cursor is drawn and the HUD_Waypoint
    // exists and is active; its fade is fetched before the active test.
    if (GetClientMouseCursorDrawFlag() == 0)
    {
        *outLOD = lod;
        return outLOD;
    }
    CHUD_Waypoint* const waypoint = GetHUDWaypoint();
    if (waypoint == nullptr)
    {
        *outLOD = lod;
        return outLOD;
    }
    bool const active = GetHUDWaypoint()->IsActive();
    float const fade = GetHUDWaypoint()->GetScale();
    if (!active)
    {
        *outLOD = lod;
        return outLOD;
    }

    // Size: distance beyond 2500 (DAT_005db7d8) * 0.0005 (DAT_005e04d8), capped at 99
    // (DAT_005e04d4).
    unsigned long color = g_NNPaletteViolet;
    float size = 1.0f;
    IObjRW* const player = GetPlayerObjRW();
    if (player != nullptr)
    {
        Vector const& playerPos = player->GetPosition();
        Vector const& pos = GetPosition();
        double const dx = (double)pos.x - playerPos.x;
        double const dy = (double)pos.y - playerPos.y;
        double const dz = (double)pos.z - playerPos.z;
        double const distance = std::sqrt((dy * dy + dx * dx) + dz * dz);
        if (distance > 2500.0)
        {
            double const scaled = distance * (double)0.0005f;
            size = (float)scaled;
            if (scaled > 99.0)
                size = 99.0f;
        }
    }

    // FUN_00433f40's answer is the new LOD {answer, 0xffff}.
    unsigned char colorBytes[4];
    std::memcpy(colorBytes, &color, sizeof(colorBytes));
    colorBytes[3] = (unsigned char)(
        (long)((double)colorBytes[3] * fade));
    long const inst = GetIndex();
    int const answer = SubmitWin3DMaterialEngineInstance(
        camera, (intptr_t)inst, 1, colorBytes, 0, size, 0,
        0);
    lod = 0xffff0000 | (unsigned short)answer;

    // Bit 9 is re-read.
    if ((unsigned short)answer < 3 ||
        ((ObjectCast<CSimple>(m_Object, CObject::CLASS_SOLAR)->m_TypeBits >> 9) & 1) == 0)
    {
        *outLOD = lod;
        return outLOD;
    }

    // The outline pass (FUN_00434630); 255.0f is DAT_005c75d8.
    unsigned char outline[4];
    outline[0] = 0xff;
    outline[1] = 0x80;
    outline[2] = 0xff;
    outline[3] = (unsigned char)(long)((double)fade * 255.0f);
    long const outlineInst = GetIndex();
    SubmitWin3DTintedEngineInstanceWrapped(
        camera, (intptr_t)outlineInst, 1, outline, 0, size,
        0);
    *outLOD = lod;
    return outLOD;
}

void CClientSolarGameobj::OnSurfaceCollisionHit(ClientCollisionRecord const* contact, void const* b, CClientGameobj* other,
                                  void const* d)
{
    // LAB_00548520: a solar of type bits 0..3 ignores the hit (no null test on the narrowed
    // object).
    if ((ObjectCast<CSimple>(m_Object, CObject::CLASS_SOLAR)->m_TypeBits & (OBJ_MOON | OBJ_PLANET | OBJ_SUN | OBJ_BLACKHOLE)) != 0)
        return;
    CClientEquippedObj::OnSurfaceCollisionHit(contact, b, other, d);
}

void CClientSolarGameobj::OnMunitionHit(ClientCollisionRecord const* a, void const* b, CClientGameobj* munition)
{
    // LAB_00548570: the same test.
    if ((ObjectCast<CSimple>(m_Object, CObject::CLASS_SOLAR)->m_TypeBits & (OBJ_MOON | OBJ_PLANET | OBJ_SUN | OBJ_BLACKHOLE)) != 0)
        return;
    CClientEquippedObj::OnMunitionHit(a, b, munition);
}

void CClientSolarGameobj::Explode(Vector const* pos)
{
    // LAB_005485b0
    CClientEquippedObj::Explode(pos);
}

void CClientSolarGameobj::ReadINI(INIReader& reader)
{
    // FUN_005485c0. The EquippedObj body FUN_00533e10 is called directly (not the solar's own
    // slot 92).
    CClientEquippedObj::PostCreateInit();

    while (reader.ReadValue())
    {
        if (reader.IsValue("ring"))
        {
            // A new TexturePanels (FUN_0050bfa0); nothing keeps the pointer but the panels'
            // global list.
            FixedString<0x20> zone;
            zone = reader.GetValueString(0);
            FixedString<0x104> file;
            file = reader.GetValueString(1);
            TexturePanelsCreate()->Load(file.data, zone.data);
        }
        else if (reader.IsValue("burn_color"))
        {
            // Retail tests "burn_color" a second time (always true) and reads value 1, value 0,
            // value 2.
            float const green = reader.GetValueFloat(1);
            float const red = reader.GetValueFloat(0);
            float const blue = reader.GetValueFloat(2);
            float const INV255 = 1.0f / 255.0f; // DAT_005c7f68
            m_BurnColor.r = red * INV255;
            m_BurnColor.g = green * INV255;
            m_BurnColor.b = blue * INV255;
        }
        else if (reader.IsValue("dock_script"))
        {
            m_DockScript = reader.GetValueString();
        }
        else if (reader.IsValue("voice"))
        {
            // No null test on the narrowed object.
            char const* const voice = reader.GetValueString();
            CSolar* const solar = ObjectCast<CSolar>(m_Object, CObject::CLASS_SOLAR);
            solar->m_VoiceID = CreateID(voice);
        }
        else if (reader.IsValue("jump_effect"))
        {
            m_JumpEffectID.m_ID = CreateID(reader.GetValueString());
        }
        else if (reader.IsValue("star"))
        {
            // FUN_0050c630 (a listed star).
            m_StarSphere = StarSphereCreateListed(this);
            char path[0x104];
            GetFileSysPath(path, "solar\\stararch.ini", DALib::g_Data);
            m_StarSphere->Load(path, reader.GetValueString());
        }
    }

    // The nebula into +0x38, its fog factor into +0x3c (FUN_005553b0).
    CNebulaEffect* const nebula =
        StarSysFindNebula(&GetPosition(), &m_NebulaFogFactor, nullptr);
    m_CurrentNebula = nebula;
}

CClientGameobj* ClientGameobjCreateSolar()
{
    return new CClientSolarGameobj();
}

// Helpers local to this file.
namespace
{
    // FUN_005478f0 codes 0 and 1: the solar's open_sound (CliSolar +0x54) or close_sound
    // (+0x58) at the root, pose identity -- the same createeffect.h sequence as the ship's bay
    // doors, with FUN_005480c0 doing the attach.
    void SolarDoorSound(CClientSolarGameobj* go, bool open)
    {
        // The archetype is read through the 0x303 narrowing without a null test.
        CObject* const obj = go->m_Object;
        CObject* const solar = ObjectCast<CObject>(obj, CObject::CLASS_SOLAR);
        ScopedEffectArch scoped; // FUN_0040e250; FUN_0040e2a0 at scope exit
        EffectArch& arch = scoped.arch;
        IDString const* const soundID =
            Archetype::CliSolarDoorSound(solar->m_Archetype->m_Companion, open);
        arch.m_SndEffect = LookupClientSoundArch(soundID);

        Transform pose = {Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f), {0.0f, 0.0f, 0.0f}};
        long const engineIndex = go->GetIndex();
        CreateEffectOnGameobj(go, &arch, engineIndex, &pose);
    }
} // namespace

void CClientSolarGameobj::Notify(Event code, void* param)
{
    // FUN_005478f0 (INotify slot 0 on the +0xac sub-object). Codes 0, 1 and 0x11; every path
    // ends in EquippedObj's notify.
    int const kind = (int)code;
    if (kind == INotify::DOCK_ANIM_ENDED)
    {
        // The archetype is read through the narrowing without a null test.
        CObject* const obj = m_Object;
        CObject* const solar = ObjectCast<CObject>(obj, CObject::CLASS_SOLAR);
        Archetype::CEqObjArchetype const* const solarArch =
            static_cast<Archetype::CEqObjArchetype const*>(solar->m_Archetype);
        if (solarArch->m_DockingCamera)
            SolarDoorSound(this, *static_cast<unsigned char const*>(param) != 0);
    }
    else if (kind == INotify::SOLAR_GATE_STATE_CHANGED)
    {
        // A sub-code in the first dword of Param -- 0, 2 and 3 (1 does nothing). The "has a
        // jump gate effect" test calls GetTypeBits twice, as retail does.
        int const sub = *static_cast<int const*>(param);
        if (sub == 0)
        {
            // operator new(0xe0) + FUN_00502ba0; a failed allocation stores null.
            SolarDoorSound(this, true);
            if ((GetTypeBits() & OBJ_JUMP_GATE) != 0 || (GetTypeBits() & OBJ_JUMP_HOLE) != 0)
            {
                if (m_JumpGateEffect == nullptr)
                    m_JumpGateEffect = new (std::nothrow) JumpGateEffect(this);
            }
        }
        else if (sub == 2)
        {
            // FUN_00503380 sets the effect's +0x18 fire flag.
            SolarDoorSound(this, false);
            if ((GetTypeBits() & OBJ_JUMP_GATE) != 0 || (GetTypeBits() & OBJ_JUMP_HOLE) != 0)
            {
                if (m_JumpGateEffect != nullptr)
                    m_JumpGateEffect->Fire();
            }
        }
        else if (sub == 3)
        {
            if ((GetTypeBits() & OBJ_JUMP_GATE) != 0 || (GetTypeBits() & OBJ_JUMP_HOLE) != 0)
            {
                if (m_JumpGateEffect != nullptr)
                    delete m_JumpGateEffect;
                m_JumpGateEffect = nullptr;
            }
        }
    }
    else if (kind == INotify::SHIELD_OFFLINE_STATE_CHANGED)
    {
        // A trade lane ring (TypeBits bit 7) switches its lane (FUN_00516910) when its shield
        // goes offline or back online. No null test on
        // the narrowed object.
        CObject* const obj = m_Object;
        CSimple const* const simple = ObjectCast<CSimple>(obj, CObject::CLASS_SOLAR);
        if ((simple->m_TypeBits & OBJ_TRADELANE_RING) != 0)
            m_TradeLaneIdle =
                TradeLaneSolarLaneSwitch(this, *static_cast<unsigned char const*>(param));
    }
    CClientEquippedObj::Notify(code, param);
}
