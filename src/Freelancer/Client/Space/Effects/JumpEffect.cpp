// The JumpShipEffect and m_JumpGateEffect: the effects a ship and a jump gate play during a jump,
// and the loader of their ini sections.
//
// The classes and the descriptors are declared in JumpEffect.h.
//
// Retail: freelancer.exe, Client\Space\JumpEffect.cpp.

#include "JumpEffect.h"

#include "CliLauncher.h" // CliEffectCompanionArmStop / Clear
#include "Common/Solar.h"     // CSolar
#include "Common/Graphics/GameLight.h" // CGameLight::AttachLocalXform (FUN_005377c0)
#include "Space/Objects/ClientSolarGameobj.h"
#include "Space/Objects/ClientShipGameobj.h"
#include "Common/Object.h"    // CObject
#include "Common/INIReader.h"        // INI_Reader, StringAlloc
#include "Common/CmnMisc.h"       // GetFileSysPath
#include "GateTunnel.h"
#include "Core/Globals.h"           // g_Display (DAT_00679bc0), [Data] m_JumpEffect at +0x770
#include "ParticleEffect.h"   // the effect factories, FUN_00503f40 / FUN_00503070 / FUN_004f7d20
#include "Space/PlayerBehavior.h"   // GetPlayerObjRW (FUN_0054baf0)
#include "Common/Graphics/VisEffectArch.h"   // FindEffectArch (FUN_0040f080)

#include "DACOM/DACOM.h" // FDUMP
#include "SoundManager/SoundManager.h"      // ISoundSource::SetPose

#include <list>
#include <new>

// Helpers local to this file.
namespace
{
    // .rdata 0x005da80c.
    char const* const g_JumpEffectCpp = "E:\\FL\\Scratch\\Source\\Client\\Space\\JumpEffect.cpp";

    // DAT_00674fd0 -- the loaded (or lazily defaulted) JumpShipEffectDesc. Freed by
    // FUN_00502aa0 (JumpEffectDescsClear) at space teardown.
    JumpShipEffectDesc* g_JumpShipEffectDesc = nullptr;

    // DAT_00674fd8 (sentinel) / DAT_00674fdc (count) -- the [m_JumpGateEffect] records, appended
    // by JumpEffectINILoad (FUN_005020a0) and emptied by JumpEffectDescsClear (FUN_00502aa0).
    std::list<JumpEffectDesc> g_JumpEffectDescs;

    // DAT_005d1f04 -- the jump camera-shake amplitude.
    constexpr float JUMP_SHAKE_AMPLITUDE = 0.015f;

    // The inline CSolar fetch: the object when its class has all of 0x303, else null.
    CSolar const* AsSolar(CObject const* obj)
    {
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_SOLAR))
            return nullptr;
        return static_cast<CSolar const*>(obj);
    }
} // namespace

JumpFXCompanion::~JumpFXCompanion()
{
    // FUN_00502d90.
    Clear();
}

JumpGateRingFX::JumpGateRingFX()
{
    // LAB_00502de0.
    created = 0;
    createTime = 0.0f;
    position = {0.0f, 0.0f, 0.0f};
}

JumpGateEffect::JumpGateEffect(CClientSolarGameobj* inSolar)
{
    // FUN_00502ba0. A null solar is reported but used.
    m_Solar = inSolar;
    if (inSolar == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_JumpEffectCpp, 0xe3,
              "null solar passed to JumpGateEffect constructor");
    }

    // The solar's +0x200 id, or "jump_effect_default" when it is empty.
    m_Desc = nullptr;
    IDString wanted = m_Solar->GetJumpEffectID();
    if (wanted.IsEmpty())
        wanted.m_ID = CreateID("jump_effect_default");
    for (std::list<JumpEffectDesc>::iterator it = g_JumpEffectDescs.begin();
         it != g_JumpEffectDescs.end(); ++it)
    {
        if (wanted.m_ID == it->nickname.m_ID)
        {
            m_Desc = &*it;
            break;
        }
    }
    if (m_Desc == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Missing jump effect: %s\n", g_JumpEffectCpp, 0xf8,
              wanted.GetString());
    }

    m_Clock = 0.0f;
    m_Fire = 0;

    // The m_JumpOutHP lookup's result is not tested, the position is copied either way. The
    // archetype read has no test (a non-solar crashes).
    CSolar const* const solarObj = AsSolar(m_Solar != nullptr ? m_Solar->GetObject() : nullptr);
    Archetype::CSolarArchetype const* const arch = static_cast<Archetype::CSolarArchetype const*>(solarObj->GetArchetype());
    HardpointInfo info;
    long hpHandle = 0;
    FindHardpointPS(m_Solar->GetIndex(), arch->m_JumpOutHP.m_Value, hpHandle, info);
    m_JumpOutPosition = info.position;

    // Each descriptor ring (count re-read every lap, the descriptor used with no test).
    for (int ring = 0; ring < m_Desc->ringCount; ++ring)
    {
        FindHardpointPS(m_Solar->GetIndex(), m_Desc->rings[ring].hp.m_Value, hpHandle, info);
        m_Rings[ring].position = info.position;
        m_Rings[ring].createTime = m_Desc->rings[ring].createTime;
    }
}

JumpGateEffect::~JumpGateEffect()
{
    // FUN_00502e40. The descriptor is used with no test; the rings and companions follow as
    // member destruction.
    if (m_Solar != nullptr)
    {
        for (int ring = 0; ring < m_Desc->ringCount; ++ring)
            m_Solar->RemoveEffect(&m_Rings[ring].fx);
    }
}

void JumpGateEffect::Update(float dt)
{
    // FUN_00502f00. The clock stops once fired.
    if (m_Fire == 0)
        m_Clock = m_Clock + dt;

    // The count is re-read after each lap and the descriptor used with no test.
    for (int ring = 0; ring < m_Desc->ringCount; ++ring)
    {
        JumpGateRingFX& ringFX = m_Rings[ring];
        // Once only, and only when the clock is above the ring's create time (NaN skips).
        if (ringFX.created != 0)
            continue;
        if (!(m_Clock > ringFX.createTime))
            continue;
        ringFX.created = 1;

        // Identity orientation at the ring's hardpoint position, on the solar's own instance.
        Transform local;
        for (int row = 0; row < 3; ++row)
        {
            for (int col = 0; col < 3; ++col)
                local.rotation.e[row][col] = (row == col) ? 1.0f : 0.0f;
        }
        local.translation = ringFX.position;
        int const index = (int)m_Solar->GetIndex();

        // The solar is the list owner.
        IDString const& effect = m_Desc->rings[ring].effect;
        if (!effect.IsEmpty() &&
            CliCreateEffectOneShot(FindEffectArch(&effect.m_ID), m_Solar, index, &local,
                                   &ringFX.fx) != 0)
            continue;

        // An empty name or a failed start warns.
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: jump gate effect number (%d) named (%s) did not create.",
              g_JumpEffectCpp, 0x12c, ring, effect.GetString());
    }
}

void JumpGateEffect::Fire()
{
    // FUN_00503380.
    m_Fire = 1;
}

JumpShipEffectDesc* JumpShipEffectDescGet()
{
    // FUN_00502b00: DAT_00674fd0 when set; otherwise a warning and a default (FUN_00503a50
    // inlined); a failed new stores and returns null.
    if (g_JumpShipEffectDesc == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_JumpEffectCpp, 0xd5,
              "no JumpShipEffectDesc was loaded, creating a default");
        g_JumpShipEffectDesc = new (std::nothrow) JumpShipEffectDesc();
    }
    return g_JumpShipEffectDesc;
}

void JumpEffectINILoad()
{
    // FUN_005020a0. The [Data] m_JumpEffect path (DAT_0067a334).
    INIReader reader;
    char path[MAX_PATH];
    GetFileSysPath(path, g_Display.m_JumpEffect.m_Text, nullptr);
    bool const opened = reader.Open(path, false);

    // The previous JumpShipEffectDesc is freed whether or not the file opened.
    if (g_JumpShipEffectDesc != nullptr)
        delete g_JumpShipEffectDesc;
    g_JumpShipEffectDesc = nullptr;

    // The three per-ring key counts are zeroed ONCE, and the record lives for the whole
    // function: a later [m_JumpGateEffect] section that omits a key inherits the previous
    // section's value, as in retail. Only the ids are re-cleared per section. Retail leaves the
    // first section's unset fields as stack garbage; the port starts them at zero.
    int effectCount = 0;
    int hpCount = 0;
    int timeCount = 0;
    JumpEffectDesc record = JumpEffectDesc();

    if (!opened)
        return;
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("JumpGateEffect"))
        {
            record.nickname.Clear();
            for (int ring = 0; ring < 5; ++ring)
            {
                // FUN_00502a80.
                record.rings[ring].effect.Clear();
                record.rings[ring].hp.Clear();
            }
            record.jumpTunnelEffect.Clear();
            record.jumpTunnel.Clear();

            while (reader.ReadValue())
            {
                if (reader.IsValue("nickname"))
                {
                    record.nickname.m_ID = CreateID(reader.GetValueString());
                }
                else if (reader.IsValue("glow_ring_effect"))
                {
                    // Every non-empty value i of the five sets the count to i + 1.
                    for (int index = 0; index < 5; ++index)
                    {
                        if (!reader.IsValueEmpty((unsigned)index))
                        {
                            effectCount = index + 1;
                            record.rings[index].effect.m_ID =
                                CreateID(reader.GetValueString((unsigned)index));
                        }
                    }
                }
                else if (reader.IsValue("glow_ring_hp"))
                {
                    for (int index = 0; index < 5; ++index)
                    {
                        if (!reader.IsValueEmpty((unsigned)index))
                        {
                            hpCount = index + 1;
                            record.rings[index].hp.m_Value = StringAlloc(
                                reader.GetValueString((unsigned)index), false);
                        }
                    }
                }
                else if (reader.IsValue("glow_create_time"))
                {
                    for (int index = 0; index < 5; ++index)
                    {
                        if (!reader.IsValueEmpty((unsigned)index))
                        {
                            timeCount = index + 1;
                            record.rings[index].createTime =
                                reader.GetValueFloat((unsigned)index);
                        }
                    }
                }
                else if (reader.IsValue("jump_out_time"))
                {
                    record.jumpOutTime = reader.GetValueFloat(0);
                }
                else if (reader.IsValue("jump_out_tunnel_time"))
                {
                    record.jumpOutTunnelTime = reader.GetValueFloat(0);
                }
                else if (reader.IsValue("jump_in_tunnel_time"))
                {
                    record.jumpInTunnelTime = reader.GetValueFloat(0);
                }
                else if (reader.IsValue("jump_in_time"))
                {
                    record.jumpInTime = reader.GetValueFloat(0);
                }
                else if (reader.IsValue("kill_time_before_done"))
                {
                    record.killTimeBeforeDone = reader.GetValueFloat(0);
                }
                else if (reader.IsValue("jump_tunnel_effect"))
                {
                    record.jumpTunnelEffect.m_ID = CreateID(reader.GetValueString());
                }
                else if (reader.IsValue("jump_tunnel"))
                {
                    record.jumpTunnel.m_ID = CreateID(reader.GetValueString());
                }
                else if (reader.IsValue("jump_ambient"))
                {
                    // Each float truncated, low byte stored.
                    for (int index = 0; index < 3; ++index)
                    {
                        record.jumpAmbient[index] = (unsigned char)(
                            (int)reader.GetValueFloat((unsigned)index));
                    }
                }
                else if (reader.IsValue("jump_background_color"))
                {
                    for (int index = 0; index < 3; ++index)
                    {
                        record.jumpBackgroundColor[index] = (unsigned char)(
                            (int)reader.GetValueFloat((unsigned)index));
                    }
                }
                else
                {
                    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_JumpEffectCpp, 0x84,
                          "UNKNOWN jumpeffect parameter");
                }
            }

            // The ring count is the smallest of the three key counts (signed).
            int count = (timeCount < hpCount) ? timeCount : hpCount;
            if (effectCount < count)
                count = effectCount;
            record.ringCount = count;

            // A plain memberwise copy (FUN_005048a0): the CacheString pointers are shared, not
            // duplicated.
            g_JumpEffectDescs.push_back(record);
        }
        else if (reader.IsHeader("JumpShipEffect"))
        {
            if (g_JumpShipEffectDesc != nullptr)
            {
                delete g_JumpShipEffectDesc;
                g_JumpShipEffectDesc = nullptr;
            }
            g_JumpShipEffectDesc = new (std::nothrow) JumpShipEffectDesc();

            // Each key stores with no test of the descriptor; the id at +0 is never written here.
            while (reader.ReadValue())
            {
                if (reader.IsValue("jump_out_effect"))
                {
                    g_JumpShipEffectDesc->ids[1].m_ID = CreateID(reader.GetValueString());
                }
                else if (reader.IsValue("jump_in_effect"))
                {
                    g_JumpShipEffectDesc->ids[2].m_ID = CreateID(reader.GetValueString());
                }
                else if (reader.IsValue("jump_done_effect_player"))
                {
                    g_JumpShipEffectDesc->ids[3].m_ID = CreateID(reader.GetValueString());
                }
                else if (reader.IsValue("jump_done_effect_nonplayer"))
                {
                    g_JumpShipEffectDesc->ids[4].m_ID = CreateID(reader.GetValueString());
                }
                else
                {
                    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_JumpEffectCpp, 0xb1,
                          "UNKNOWN jump ship effect parameter");
                }
            }
        }
    }
}

void JumpEffectDescsClear()
{
    // FUN_00502aa0. No record destructor runs: the glow_ring_hp strings are not freed.
    g_JumpEffectDescs.clear();
    if (g_JumpShipEffectDesc != nullptr)
    {
        delete g_JumpShipEffectDesc;
        g_JumpShipEffectDesc = nullptr;
    }
}

JumpShipEffect::JumpShipEffect(CClientShipGameobj* inShip)
{
    // FUN_005038c0. The four companions are zeroed by their constructors.
    m_TunnelEffect.Clear();

    TransformSetIdentity(m_GateHardpointFrame);

    // FUN_00502b00 inlined.
    m_Desc = JumpShipEffectDescGet();
    if (m_Desc == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_JumpEffectCpp, 0x1d5,
              "no JumpShipEffect descriptor found");
    }

    m_JumpOutTunnelTime = 5.0f;
    m_JumpInTunnelTime = 5.0f;
    m_KillTimeBeforeDone = 0.5f;
    m_JumpInTime = 0.5f;
    m_Tunnel = nullptr;
    Field_0x6c = 0;
    m_TunnelEffectKilled = 0;
    m_Clock = 0.0f;
    m_SkipFirstJumpInTick = 0;
    m_JumpOutTime = 0.0f;
    m_Ambient = nullptr;
    m_Color = nullptr;
    m_Ship = inShip;
}

JumpShipEffect::JumpShipEffect(CClientShipGameobj* inShip, CClientSolarGameobj* gateSolar)
{
    // FUN_00503440.
    m_TunnelEffect.Clear();
    TransformSetIdentity(m_GateHardpointFrame);

    // A null gate solar or ship returns at once, everything else as the member constructors
    // left it.
    if (gateSolar == nullptr || inShip == nullptr)
        return;

    m_Desc = JumpShipEffectDescGet();
    if (m_Desc == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_JumpEffectCpp, 0x1d5,
              "no JumpShipEffect descriptor found");
    }

    m_Ship = inShip;
    m_Tunnel = nullptr;
    Field_0x6c = 0;
    m_TunnelEffectKilled = 0;
    m_Clock = 0.0f;
    m_SkipFirstJumpInTick = 0;
    m_JumpOutTime = 0.0f;
    m_JumpOutTunnelTime = 5.0f;
    m_JumpInTunnelTime = 5.0f;
    m_JumpInTime = 0.0f;
    m_KillTimeBeforeDone = 0.5f;
    m_Ambient = nullptr;
    m_Color = nullptr;

    // The solar's +0x204 m_JumpGateEffect (FUN_00548890); without one a temporary is built, and a
    // failed new skips to the hardpoint.
    JumpGateEffect* gate = gateSolar->GetJumpGateEffect();
    JumpGateEffect* temp = nullptr;
    JumpEffectDesc* gateDesc = nullptr;
    bool haveGate = true;
    if (gate == nullptr)
    {
        gate = new (std::nothrow) JumpGateEffect(gateSolar);
        temp = gate;
        haveGate = gate != nullptr;
    }

    if (haveGate)
    {
        // With the gate's descriptor, copy its ship parameters (JumpOutTime 0 when the solar's
        // type has bit 0x800).
        unsigned type = 0;
        gateSolar->GetType(type);
        bool const noJumpOut = ((type >> 11) & 1) != 0;
        gateDesc = gate->m_Desc;
        if (gateDesc != nullptr)
        {
            m_JumpOutTime = noJumpOut ? 0.0f : gateDesc->jumpOutTime;
            m_JumpOutTunnelTime = gateDesc->jumpOutTunnelTime;
            m_JumpInTunnelTime = gateDesc->jumpInTunnelTime;
            m_JumpInTime = gateDesc->jumpInTime;
            m_KillTimeBeforeDone = gateDesc->killTimeBeforeDone;
            m_TunnelEffect = gateDesc->jumpTunnelEffect;
            m_Ambient = gateDesc->jumpAmbient;
            m_Color = gateDesc->jumpBackgroundColor;
        }
        else
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_JumpEffectCpp, 0x181,
                  "no jump descriptor in JumpGateEffect");
        }
    }

    // The gate solar's CSolar is used with no test; its archetype's m_JumpOutHP is looked up on
    // its engine instance.
    CSolar const* const solarObj = AsSolar(gateSolar->Cobject());
    long const instance = solarObj->GetIndex();
    Archetype::CSolarArchetype const* const arch = static_cast<Archetype::CSolarArchetype const*>(solarObj->GetArchetype());
    TransformSetIdentity(m_GateHardpointFrame);
    HardpointInfo info;
    long hpHandle = 0;
    if (FindHardpointPS(instance, arch->m_JumpOutHP.m_Value, hpHandle, info))
    {
        HardpointToWorld(instance, info);
        m_GateHardpointFrame.rotation = info.orient;
        m_GateHardpointFrame.translation = info.position;
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Hardpoint (%s) not found on jumpgate",
              g_JumpEffectCpp, 0x196, arch->m_JumpOutHP.m_Value);
        TransformSetIdentity(m_GateHardpointFrame);
    }

    // For the player's ship, the gate descriptor's jump_tunnel.
    if (static_cast<IObjRW*>(m_Ship) == GetPlayerObjRW())
    {
        CGateTunnel* found = nullptr;
        if (gateDesc != nullptr)
        {
            found = GateTunnelFind(&gateDesc->jumpTunnel);
            if (found == nullptr)
            {
                // Retail (0050378b..00503791) pushes the id dword for this %s, so the formatter
                // reads the hash as a pointer. Only the hash is kept; the port passes
                // ID_String::get_string ("0x" + hex), as the sound archetype warnings do.
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: gate tunnel '%s' not found.",
                      g_JumpEffectCpp, 0x1a5, gateDesc->jumpTunnel.GetString());
            }
        }
        m_Tunnel = found;
        if (found != nullptr)
        {
            found->SetShip(m_Ship);
            found->SetFrame(m_GateHardpointFrame);
        }
        m_DestSystem = solarObj->GetDestSystem();
    }

    delete temp;
}

JumpShipEffect::~JumpShipEffect()
{
    // FUN_00503a80. The order is A, C, D, B; the ship pointer is used with no test.
    CliEffectCompanionArmStop(&m_FXA);
    m_FXA.Clear();
    CliEffectCompanionArmStop(&m_FXC);
    m_FXC.Clear();
    m_Ship->RemoveEffect(&m_FXD);
    CliEffectCompanionArmStop(&m_FXB);
    m_FXB.Clear();
}

double JumpShipEffect::ShakeAmplitude() const
{
    // FUN_00503e20: on the ship's +0x158 jump state.
    switch (m_Ship->GetJumpState())
    {
    case JUMP_STATE_JUMP_OUT:
        // A JumpOutTime not above 0 (NaN included) returns the amplitude itself.
        if (m_JumpOutTime > 0.0f)
            return (double)JUMP_SHAKE_AMPLITUDE / m_JumpOutTime * m_Clock;
        return JUMP_SHAKE_AMPLITUDE;
    case JUMP_STATE_JUMP_OUT_TUNNEL:
    case JUMP_STATE_JUMP_IN_TUNNEL:
        return JUMP_SHAKE_AMPLITUDE;
    case JUMP_STATE_JUMP_IN:
        // A JumpInTime not above 0 (NaN included) gives 0.
        if (m_JumpInTime > 0.0f)
            return (1.0 - (double)m_Clock / m_JumpInTime) * JUMP_SHAKE_AMPLITUDE;
        return 0.0;
    default:
        return 0.0;
    }
}

// Helpers local to this file.
namespace
{
    // The identity-rotation local transform the four state hooks build.
    Transform MakeLocalXform(float x, float y, float z)
    {
        Transform xform;
        for (int row = 0; row < 3; ++row)
        {
            for (int col = 0; col < 3; ++col)
                xform.rotation.e[row][col] = (row == col) ? 1.0f : 0.0f;
        }
        xform.translation = {x, y, z};
        return xform;
    }

    // One companion moved onto the ship (each part only when present).
    void AttachCompanionToShip(JumpFXCompanion& fx, CClientShipGameobj* ship, int index,
                               Transform const& xform)
    {
        if (fx.m_Effect != nullptr)
            fx.m_Effect->Attach(ship, index, &xform);
        if (fx.m_Sound != nullptr)
            fx.m_Sound->SetPose(index, &xform);
        if (fx.m_Light != nullptr)
            fx.m_Light->AttachLocalXform(index, &xform);
    }
} // namespace

void JumpShipEffect::StartJumpOut()
{
    // FUN_00503ea0. Nothing without a tunnel.
    if (m_Tunnel == nullptr)
        return;

    m_Tunnel->SetState(GATE_TUNNEL_STATE_JUMP_OUT);

    // The tunnel effect starts at the gate hardpoint through the jump-effect factory
    // DAT_00674fcc. An empty name, or a start that fails, warns.
    Vector const velocity = {0.0f, 0.0f, 0.0f};
    bool started = false;
    if (!m_TunnelEffect.IsEmpty())
    {
        started = CLI_EFFECT_FACTORY_JUMP.CreateEffectWorldOneShotOn(FindEffectArch(&m_TunnelEffect.m_ID),
                       &m_GateHardpointFrame, &velocity, &m_FXB) != 0;
    }
    if (!started)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: jump out effect (%s) did not create.",
              g_JumpEffectCpp, 0x246, m_TunnelEffect.GetString());
    }

    m_TunnelEffectKilled = 0;
}

void JumpShipEffect::EnterTunnel()
{
    // FUN_00504210.
    if (m_Tunnel != nullptr)
        m_Tunnel->SetState(GATE_TUNNEL_STATE_IN_TUNNEL);

    {
        Transform const local = MakeLocalXform(0.0f, 0.0f, 0.0f);
        int const index = (int)m_Ship->GetIndex();
        AttachCompanionToShip(m_FXB, m_Ship, index, local);
    }

    Vector const& shipPos = m_Ship->GetPosition();
    Transform const world = MakeLocalXform(shipPos.x, shipPos.y, shipPos.z);
    Vector const velocity = {0.0f, 0.0f, 0.0f};

    IDString const& jumpOutEffect = m_Desc->ids[1];
    if (!jumpOutEffect.IsEmpty() &&
        CLI_EFFECT_FACTORY_JUMP.CreateEffectWorldOneShotOn(FindEffectArch(&jumpOutEffect.m_ID),
                                                          &world, &velocity, &m_FXA) != 0)
    {
        Transform const local = MakeLocalXform(0.0f, 0.0f, 0.0f);
        int const index = (int)m_Ship->GetIndex();
        AttachCompanionToShip(m_FXA, m_Ship, index, local);
        return;
    }

    // Retail quirk kept: the warning names the TUNNEL effect, not the one that failed.
    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: jump out effect (%s) did not create.",
          g_JumpEffectCpp, 0x25e, m_TunnelEffect.GetString());
}

void JumpShipEffect::StartJumpIn()
{
    // FUN_00504470.
    if (m_Tunnel != nullptr)
        m_Tunnel->SetState(GATE_TUNNEL_STATE_JUMP_IN);

    Vector const& shipPos = m_Ship->GetPosition();
    Transform const world = MakeLocalXform(shipPos.x, shipPos.y, shipPos.z);
    Vector const velocity = {0.0f, 0.0f, 0.0f};

    IDString const& jumpInEffect = m_Desc->ids[2];
    if (!jumpInEffect.IsEmpty() &&
        CLI_EFFECT_FACTORY_JUMP.CreateEffectWorldOneShotOn(FindEffectArch(&jumpInEffect.m_ID),
                                                          &world, &velocity, &m_FXC) != 0)
    {
        Transform const local = MakeLocalXform(0.0f, 0.0f, 0.0f);
        int const index = (int)m_Ship->GetIndex();
        AttachCompanionToShip(m_FXC, m_Ship, index, local);
    }
    else
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: jump in effect (%s) did not create.",
              g_JumpEffectCpp, 0x277, jumpInEffect.GetString());
    }

    // On every path.
    m_SkipFirstJumpInTick = 1;
}

void JumpShipEffect::FinishJump()
{
    // FUN_00504640.
    if (m_Tunnel != nullptr)
        m_Tunnel->SetState(GATE_TUNNEL_STATE_IDLE);

    // The player's ship takes jump_done_effect_player, any other jump_done_effect_nonplayer.
    bool const player = static_cast<IObjRW*>(m_Ship) == GetPlayerObjRW();
    IDString const& doneEffect = player ? m_Desc->ids[3] : m_Desc->ids[4];

    // An empty name returns quietly.
    if (doneEffect.IsEmpty())
        return;

    // The name is tested a second time (retail); the ship is the list owner.
    Transform const local = MakeLocalXform(0.0f, 0.0f, 0.0f);
    int const index = (int)m_Ship->GetIndex();
    if (!doneEffect.IsEmpty() &&
        CliCreateEffectOneShot(FindEffectArch(&doneEffect.m_ID), m_Ship, index, &local, &m_FXD) != 0)
        return;

    if (player)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: player jump done effect (%s) did not create.",
              g_JumpEffectCpp, 0x293, doneEffect.GetString());
    }
    else
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: non-player jump done effect (%s) did not create.",
              g_JumpEffectCpp, 0x28b, doneEffect.GetString());
    }
}

void JumpShipEffect::Update(float dt)
{
    // FUN_00503cd0. The effect's clock (+0x70) is not advanced here.
    int const state = m_Ship->GetJumpState();
    if ((state == JUMP_STATE_JUMP_OUT_TUNNEL || state == JUMP_STATE_JUMP_IN_TUNNEL) && m_Tunnel != nullptr)
        m_Tunnel->Update(dt);

    // Everything else only in state 4 (jump in), re-read from the ship.
    if (m_Ship->GetJumpState() != JUMP_STATE_JUMP_IN)
        return;

    // The first update after StartJumpIn only clears the flag.
    if (m_SkipFirstJumpInTick != 0)
    {
        m_SkipFirstJumpInTick = 0;
        return;
    }

    // Once only, and only when JumpInTime - KillTimeBeforeDone < clock (ordered). The
    // difference is unrounded, hence the double arithmetic.
    if (m_TunnelEffectKilled != 0)
        return;
    if (!((double)m_JumpInTime - (double)m_KillTimeBeforeDone <
          (double)m_Clock))
        return;

    // The tunnel effect companion is stopped and released (both inlined in retail).
    CliEffectCompanionArmStop(&m_FXB);
    m_FXB.Clear();
    m_TunnelEffectKilled = 1;
}
