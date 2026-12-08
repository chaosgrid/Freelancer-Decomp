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
    Created = 0;
    CreateTime = 0.0f;
    Position = {0.0f, 0.0f, 0.0f};
}

JumpGateEffect::JumpGateEffect(CClientSolarGameobj* inSolar)
{
    // FUN_00502ba0. A null solar is reported but used.
    Solar = inSolar;
    if (inSolar == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_JumpEffectCpp, 0xe3,
              "null solar passed to JumpGateEffect constructor");
    }

    // The solar's +0x200 id, or "jump_effect_default" when it is empty.
    Desc = nullptr;
    IDString wanted = Solar->JumpEffectID;
    if (wanted.IsEmpty())
        wanted.ID = CreateID("jump_effect_default");
    for (std::list<JumpEffectDesc>::iterator it = g_JumpEffectDescs.begin();
         it != g_JumpEffectDescs.end(); ++it)
    {
        if (wanted.ID == it->Nickname.ID)
        {
            Desc = &*it;
            break;
        }
    }
    if (Desc == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Missing jump effect: %s\n", g_JumpEffectCpp, 0xf8,
              wanted.GetString());
    }

    Clock = 0.0f;
    Firing = 0;

    // The jumpOutHP lookup's result is not tested, the position is copied either way. The
    // archetype read has no test (a non-solar crashes).
    CSolar const* const solarObj = AsSolar(Solar != nullptr ? Solar->GetObject() : nullptr);
    Archetype::CSolarArchetype const* const arch = static_cast<Archetype::CSolarArchetype const*>(solarObj->GetArchetype());
    HardpointInfo info;
    long hpHandle = 0;
    FindHardpointPS(Solar->GetIndex(), arch->JumpOutHP.Value, hpHandle, info);
    JumpOutPosition = info.Position;

    // Each descriptor ring (count re-read every lap, the descriptor used with no test).
    for (int ring = 0; ring < Desc->RingCount; ++ring)
    {
        FindHardpointPS(Solar->GetIndex(), Desc->Rings[ring].HP.Value, hpHandle, info);
        Rings[ring].Position = info.Position;
        Rings[ring].CreateTime = Desc->Rings[ring].CreateTime;
    }
}

JumpGateEffect::~JumpGateEffect()
{
    // FUN_00502e40. The descriptor is used with no test; the rings and companions follow as
    // member destruction.
    if (Solar != nullptr)
    {
        for (int ring = 0; ring < Desc->RingCount; ++ring)
            Solar->RemoveEffect(&Rings[ring].FX);
    }
}

void JumpGateEffect::Update(float dt)
{
    // FUN_00502f00. The clock stops once fired.
    if (Firing == 0)
        Clock = Clock + dt;

    // The count is re-read after each lap and the descriptor used with no test.
    for (int ring = 0; ring < Desc->RingCount; ++ring)
    {
        JumpGateRingFX& ringFX = Rings[ring];
        // Once only, and only when the clock is above the ring's create time (NaN skips).
        if (ringFX.Created != 0)
            continue;
        if (!(Clock > ringFX.CreateTime))
            continue;
        ringFX.Created = 1;

        // Identity orientation at the ring's hardpoint position, on the solar's own instance.
        Transform local;
        for (int row = 0; row < 3; ++row)
        {
            for (int col = 0; col < 3; ++col)
                local.rotation.e[row][col] = (row == col) ? 1.0f : 0.0f;
        }
        local.translation = ringFX.Position;
        int const index = (int)Solar->GetIndex();

        // The solar is the list owner.
        IDString const& effect = Desc->Rings[ring].Effect;
        if (!effect.IsEmpty() &&
            CliCreateEffectOneShot(FindEffectArch(&effect.ID), Solar, index, &local,
                                   &ringFX.FX) != 0)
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
    Firing = 1;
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
    GetFileSysPath(path, g_Display.JumpEffect.Text, nullptr);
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
            record.Nickname.Clear();
            for (int ring = 0; ring < 5; ++ring)
            {
                // FUN_00502a80.
                record.Rings[ring].Effect.Clear();
                record.Rings[ring].HP.Clear();
            }
            record.JumpTunnelEffect.Clear();
            record.JumpTunnel.Clear();

            while (reader.ReadValue())
            {
                if (reader.IsValue("nickname"))
                {
                    record.Nickname.ID = CreateID(reader.GetValueString());
                }
                else if (reader.IsValue("glow_ring_effect"))
                {
                    // Every non-empty value i of the five sets the count to i + 1.
                    for (int index = 0; index < 5; ++index)
                    {
                        if (!reader.IsValueEmpty((unsigned)index))
                        {
                            effectCount = index + 1;
                            record.Rings[index].Effect.ID =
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
                            record.Rings[index].HP.Value = StringAlloc(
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
                            record.Rings[index].CreateTime =
                                reader.GetValueFloat((unsigned)index);
                        }
                    }
                }
                else if (reader.IsValue("jump_out_time"))
                {
                    record.JumpOutTime = reader.GetValueFloat(0);
                }
                else if (reader.IsValue("jump_out_tunnel_time"))
                {
                    record.JumpOutTunnelTime = reader.GetValueFloat(0);
                }
                else if (reader.IsValue("jump_in_tunnel_time"))
                {
                    record.JumpInTunnelTime = reader.GetValueFloat(0);
                }
                else if (reader.IsValue("jump_in_time"))
                {
                    record.JumpInTime = reader.GetValueFloat(0);
                }
                else if (reader.IsValue("kill_time_before_done"))
                {
                    record.KillTimeBeforeDone = reader.GetValueFloat(0);
                }
                else if (reader.IsValue("jump_tunnel_effect"))
                {
                    record.JumpTunnelEffect.ID = CreateID(reader.GetValueString());
                }
                else if (reader.IsValue("jump_tunnel"))
                {
                    record.JumpTunnel.ID = CreateID(reader.GetValueString());
                }
                else if (reader.IsValue("jump_ambient"))
                {
                    // Each float truncated, low byte stored.
                    for (int index = 0; index < 3; ++index)
                    {
                        record.JumpAmbient[index] = (unsigned char)(
                            (int)reader.GetValueFloat((unsigned)index));
                    }
                }
                else if (reader.IsValue("jump_background_color"))
                {
                    for (int index = 0; index < 3; ++index)
                    {
                        record.JumpBackgroundColor[index] = (unsigned char)(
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
            record.RingCount = count;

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
                    g_JumpShipEffectDesc->IDs[1].ID = CreateID(reader.GetValueString());
                }
                else if (reader.IsValue("jump_in_effect"))
                {
                    g_JumpShipEffectDesc->IDs[2].ID = CreateID(reader.GetValueString());
                }
                else if (reader.IsValue("jump_done_effect_player"))
                {
                    g_JumpShipEffectDesc->IDs[3].ID = CreateID(reader.GetValueString());
                }
                else if (reader.IsValue("jump_done_effect_nonplayer"))
                {
                    g_JumpShipEffectDesc->IDs[4].ID = CreateID(reader.GetValueString());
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
    TunnelEffect.Clear();

    TransformSetIdentity(GateHardpointFrame);

    // FUN_00502b00 inlined.
    Desc = JumpShipEffectDescGet();
    if (Desc == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_JumpEffectCpp, 0x1d5,
              "no JumpShipEffect descriptor found");
    }

    JumpOutTunnelTime = 5.0f;
    JumpInTunnelTime = 5.0f;
    KillTimeBeforeDone = 0.5f;
    JumpInTime = 0.5f;
    Tunnel = nullptr;
    Field_0x6c = 0;
    TunnelEffectKilled = 0;
    Clock = 0.0f;
    SkipFirstJumpInTick = 0;
    JumpOutTime = 0.0f;
    Ambient = nullptr;
    Color = nullptr;
    Ship = inShip;
}

JumpShipEffect::JumpShipEffect(CClientShipGameobj* inShip, CClientSolarGameobj* gateSolar)
{
    // FUN_00503440.
    TunnelEffect.Clear();
    TransformSetIdentity(GateHardpointFrame);

    // A null gate solar or ship returns at once, everything else as the member constructors
    // left it.
    if (gateSolar == nullptr || inShip == nullptr)
        return;

    Desc = JumpShipEffectDescGet();
    if (Desc == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_JumpEffectCpp, 0x1d5,
              "no JumpShipEffect descriptor found");
    }

    Ship = inShip;
    Tunnel = nullptr;
    Field_0x6c = 0;
    TunnelEffectKilled = 0;
    Clock = 0.0f;
    SkipFirstJumpInTick = 0;
    JumpOutTime = 0.0f;
    JumpOutTunnelTime = 5.0f;
    JumpInTunnelTime = 5.0f;
    JumpInTime = 0.0f;
    KillTimeBeforeDone = 0.5f;
    Ambient = nullptr;
    Color = nullptr;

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
        gateDesc = gate->Desc;
        if (gateDesc != nullptr)
        {
            JumpOutTime = noJumpOut ? 0.0f : gateDesc->JumpOutTime;
            JumpOutTunnelTime = gateDesc->JumpOutTunnelTime;
            JumpInTunnelTime = gateDesc->JumpInTunnelTime;
            JumpInTime = gateDesc->JumpInTime;
            KillTimeBeforeDone = gateDesc->KillTimeBeforeDone;
            TunnelEffect = gateDesc->JumpTunnelEffect;
            Ambient = gateDesc->JumpAmbient;
            Color = gateDesc->JumpBackgroundColor;
        }
        else
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_JumpEffectCpp, 0x181,
                  "no jump descriptor in JumpGateEffect");
        }
    }

    // The gate solar's CSolar is used with no test; its archetype's jumpOutHP is looked up on
    // its engine instance.
    CSolar const* const solarObj = AsSolar(gateSolar->Cobject());
    long const instance = solarObj->GetIndex();
    Archetype::CSolarArchetype const* const arch = static_cast<Archetype::CSolarArchetype const*>(solarObj->GetArchetype());
    TransformSetIdentity(GateHardpointFrame);
    HardpointInfo info;
    long hpHandle = 0;
    if (FindHardpointPS(instance, arch->JumpOutHP.Value, hpHandle, info))
    {
        HardpointToWorld(instance, info);
        GateHardpointFrame.rotation = info.Orient;
        GateHardpointFrame.translation = info.Position;
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Hardpoint (%s) not found on jumpgate",
              g_JumpEffectCpp, 0x196, arch->JumpOutHP.Value);
        TransformSetIdentity(GateHardpointFrame);
    }

    // For the player's ship, the gate descriptor's jump_tunnel.
    if (static_cast<IObjRW*>(Ship) == GetPlayerObjRW())
    {
        CGateTunnel* found = nullptr;
        if (gateDesc != nullptr)
        {
            found = GateTunnelFind(&gateDesc->JumpTunnel);
            if (found == nullptr)
            {
                // Retail (0050378b..00503791) pushes the id dword for this %s, so the formatter
                // reads the hash as a pointer. Only the hash is kept; the port passes
                // ID_String::get_string ("0x" + hex), as the sound archetype warnings do.
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: gate tunnel '%s' not found.",
                      g_JumpEffectCpp, 0x1a5, gateDesc->JumpTunnel.GetString());
            }
        }
        Tunnel = found;
        if (found != nullptr)
        {
            found->SetShip(Ship);
            found->SetFrame(GateHardpointFrame);
        }
        DestSystem = solarObj->GetDestSystem();
    }

    delete temp;
}

JumpShipEffect::~JumpShipEffect()
{
    // FUN_00503a80. The order is A, C, D, B; the ship pointer is used with no test.
    CliEffectCompanionArmStop(&FXA);
    FXA.Clear();
    CliEffectCompanionArmStop(&FXC);
    FXC.Clear();
    Ship->RemoveEffect(&FXD);
    CliEffectCompanionArmStop(&FXB);
    FXB.Clear();
}

double JumpShipEffect::ShakeAmplitude() const
{
    // FUN_00503e20: on the ship's +0x158 jump state.
    switch (Ship->GetJumpState())
    {
    case JUMP_STATE_JUMP_OUT:
        // A JumpOutTime not above 0 (NaN included) returns the amplitude itself.
        if (JumpOutTime > 0.0f)
            return (double)JUMP_SHAKE_AMPLITUDE / JumpOutTime * Clock;
        return JUMP_SHAKE_AMPLITUDE;
    case JUMP_STATE_JUMP_OUT_TUNNEL:
    case JUMP_STATE_JUMP_IN_TUNNEL:
        return JUMP_SHAKE_AMPLITUDE;
    case JUMP_STATE_JUMP_IN:
        // A JumpInTime not above 0 (NaN included) gives 0.
        if (JumpInTime > 0.0f)
            return (1.0 - (double)Clock / JumpInTime) * JUMP_SHAKE_AMPLITUDE;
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
        if (fx.Effect != nullptr)
            fx.Effect->Attach(ship, index, &xform);
        if (fx.Sound != nullptr)
            fx.Sound->SetPose(index, &xform);
        if (fx.Light != nullptr)
            fx.Light->AttachLocalXform(index, &xform);
    }
} // namespace

void JumpShipEffect::StartJumpOut()
{
    // FUN_00503ea0. Nothing without a tunnel.
    if (Tunnel == nullptr)
        return;

    Tunnel->SetState(GATE_TUNNEL_STATE_JUMP_OUT);

    // The tunnel effect starts at the gate hardpoint through the jump-effect factory
    // DAT_00674fcc. An empty name, or a start that fails, warns.
    Vector const velocity = {0.0f, 0.0f, 0.0f};
    bool started = false;
    if (!TunnelEffect.IsEmpty())
    {
        started = CLI_EFFECT_FACTORY_JUMP.CreateEffectWorldOneShotOn(FindEffectArch(&TunnelEffect.ID),
                       &GateHardpointFrame, &velocity, &FXB) != 0;
    }
    if (!started)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: jump out effect (%s) did not create.",
              g_JumpEffectCpp, 0x246, TunnelEffect.GetString());
    }

    TunnelEffectKilled = 0;
}

void JumpShipEffect::EnterTunnel()
{
    // FUN_00504210.
    if (Tunnel != nullptr)
        Tunnel->SetState(GATE_TUNNEL_STATE_IN_TUNNEL);

    {
        Transform const local = MakeLocalXform(0.0f, 0.0f, 0.0f);
        int const index = (int)Ship->GetIndex();
        AttachCompanionToShip(FXB, Ship, index, local);
    }

    Vector const& shipPos = Ship->GetPosition();
    Transform const world = MakeLocalXform(shipPos.x, shipPos.y, shipPos.z);
    Vector const velocity = {0.0f, 0.0f, 0.0f};

    IDString const& jumpOutEffect = Desc->IDs[1];
    if (!jumpOutEffect.IsEmpty() &&
        CLI_EFFECT_FACTORY_JUMP.CreateEffectWorldOneShotOn(FindEffectArch(&jumpOutEffect.ID),
                                                          &world, &velocity, &FXA) != 0)
    {
        Transform const local = MakeLocalXform(0.0f, 0.0f, 0.0f);
        int const index = (int)Ship->GetIndex();
        AttachCompanionToShip(FXA, Ship, index, local);
        return;
    }

    // Retail quirk kept: the warning names the TUNNEL effect, not the one that failed.
    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: jump out effect (%s) did not create.",
          g_JumpEffectCpp, 0x25e, TunnelEffect.GetString());
}

void JumpShipEffect::StartJumpIn()
{
    // FUN_00504470.
    if (Tunnel != nullptr)
        Tunnel->SetState(GATE_TUNNEL_STATE_JUMP_IN);

    Vector const& shipPos = Ship->GetPosition();
    Transform const world = MakeLocalXform(shipPos.x, shipPos.y, shipPos.z);
    Vector const velocity = {0.0f, 0.0f, 0.0f};

    IDString const& jumpInEffect = Desc->IDs[2];
    if (!jumpInEffect.IsEmpty() &&
        CLI_EFFECT_FACTORY_JUMP.CreateEffectWorldOneShotOn(FindEffectArch(&jumpInEffect.ID),
                                                          &world, &velocity, &FXC) != 0)
    {
        Transform const local = MakeLocalXform(0.0f, 0.0f, 0.0f);
        int const index = (int)Ship->GetIndex();
        AttachCompanionToShip(FXC, Ship, index, local);
    }
    else
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: jump in effect (%s) did not create.",
              g_JumpEffectCpp, 0x277, jumpInEffect.GetString());
    }

    // On every path.
    SkipFirstJumpInTick = 1;
}

void JumpShipEffect::FinishJump()
{
    // FUN_00504640.
    if (Tunnel != nullptr)
        Tunnel->SetState(GATE_TUNNEL_STATE_IDLE);

    // The player's ship takes jump_done_effect_player, any other jump_done_effect_nonplayer.
    bool const player = static_cast<IObjRW*>(Ship) == GetPlayerObjRW();
    IDString const& doneEffect = player ? Desc->IDs[3] : Desc->IDs[4];

    // An empty name returns quietly.
    if (doneEffect.IsEmpty())
        return;

    // The name is tested a second time (retail); the ship is the list owner.
    Transform const local = MakeLocalXform(0.0f, 0.0f, 0.0f);
    int const index = (int)Ship->GetIndex();
    if (!doneEffect.IsEmpty() &&
        CliCreateEffectOneShot(FindEffectArch(&doneEffect.ID), Ship, index, &local, &FXD) != 0)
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
    int const state = Ship->GetJumpState();
    if ((state == JUMP_STATE_JUMP_OUT_TUNNEL || state == JUMP_STATE_JUMP_IN_TUNNEL) && Tunnel != nullptr)
        Tunnel->Update(dt);

    // Everything else only in state 4 (jump in), re-read from the ship.
    if (Ship->GetJumpState() != JUMP_STATE_JUMP_IN)
        return;

    // The first update after StartJumpIn only clears the flag.
    if (SkipFirstJumpInTick != 0)
    {
        SkipFirstJumpInTick = 0;
        return;
    }

    // Once only, and only when JumpInTime - KillTimeBeforeDone < clock (ordered). The
    // difference is unrounded, hence the double arithmetic.
    if (TunnelEffectKilled != 0)
        return;
    if (!((double)JumpInTime - (double)KillTimeBeforeDone <
          (double)Clock))
        return;

    // The tunnel effect companion is stopped and released (both inlined in retail).
    CliEffectCompanionArmStop(&FXB);
    FXB.Clear();
    TunnelEffectKilled = 1;
}
