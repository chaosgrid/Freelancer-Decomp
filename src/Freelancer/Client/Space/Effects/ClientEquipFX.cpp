// The equipment effect wrappers (one per equipment type: light, shield, cloak, thruster, engine,
// tractor, trade lane ring, ...) and the factory that builds them for a game object.
//
// CClientGameobj::CreateEquipFX switches on the equipment type, ClearEquipFX and RebuildEquipFX
// maintain the per-object list. The wrappers derive from CClientEquip (ClientEquipFX.h). See
// docs/re/equip_fx_factory.md.
//
// Retail: freelancer.exe, Client\Space\EquippedObj.cpp, CliThruster.cpp, FlashLight.cpp.

#include "ClientEquipFX.h"
#include "Common/EShield.h"
#include "Port/BitCast.h"

#include "CliLauncher.h"
#include "Common/Loot.h"
#include "Common/Projectile.h"
#include "CliTractorBeam.h" // CliTractorBeamCreate / CCliTractorBeam::Init (FUN_0052fa10)
#include "EffectBase.h"
#include "EffectTypes.h" // EFT_FLASHLIGHT
#include "Common/Graphics/EngineLight.h"
#include "Common/Graphics/GameLight.h"
#include "ParticleEffect.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Core/Player.h"
#include "Common/CliArch.h" // CliTradeLaneAddEffectRef / CliTradeLaneReleaseEffectRef
#include "Space/Objects/EquippedObj.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/AnimDB.h" // AnimDB::Add (LAB_00516ea0)
#include "Common/Archetype.h"
#include "Common/Equip.h"
#include "Common/Object.h"
#include "Common/Csys.h"
#include "ClientFuse.h"
#include "Common/Constants.h"
#include "GameFlow/ObjectShip.h" // ShipTransposeRotate (FUN_00447be0)
#include "Common/CmnMisc.h"  // SinglePlayer
#include "Core/GameOptions.h"
#include "NeuroNet/NNMessaging.h" // NNVoiceEnqueue (FUN_00489e80) -- engine notify 0xa
#include "Space/PlayerBehavior.h" // GetPlayerObjRW (FUN_0054baf0)
#include "Space/PlayerSpawn.h"
#include "Render/IFLAppearance.h" // RemoveAppearanceInstanceValue (FUN_00532170)
#include "Render/IRenderPipeline.h"
#include "Shading/Shading.h"
#include "Common/Graphics/ScreenQuadState.h"
#include "Space/Cameras/SpaceCamera.h"
#include "SoundManager/SoundManager.h"
#include "Common/Graphics/ShapeDB.h"
#include "Common/Graphics/VisEffectArch.h"

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <vector>
#include <windows.h>
#include "Common/ColorRGB.h"

// Types and helpers local to this file.
namespace
{
    struct CCliEquipGameLight;

    // Client\space\FlashLight.cpp's CliEquipLight: operator new through FUN_004f79a0(0x9c),
    // constructor FUN_004fd9d0, the Effect head (FUN_004f79f0, type 0x2e = EFT_FLASHLIGHT's
    // bucket) and this tail. Retail links it into bucket 0x2e from the owner's effect list sweep
    // (FUN_004fd040 sets +8 bit 0 and FUN_004f7af0 for a node's effect slot), and the bucket walk
    // FUN_004f7810 then runs slots +0x14 / +0x18 / +0x1c / +0x10 on it.
    //
    // PTR_LAB_005da3f8 (9 slots) -- G_CliEquipLightVtable below:
    //   0 LAB_004f7ab0  Effect base start (CEffectBase::Start)
    //   1 FUN_004f7bd0  Effect base kill (CEffectBase::Kill)
    //   2 LAB_004fe040  world position out, radius back
    //   3 0x0053e4a0    empty (a shared folded stub)
    //   4 LAB_004fd990  Flags +8 bit 0
    //   5 LAB_004fdcf0  clear bit 0, return the old bit 0
    //   6 FUN_004fdd00  blink tick
    //   7 LAB_004fdfe0  FLASHLIGHTS gate, then the flare FUN_004fdda0
    //   8 FUN_004fd9a0  scalar deleting dtor (body FUN_004fd920, free 0x9c)
    struct CCliEquipLight : CEffectBase
    {
        explicit CCliEquipLight(unsigned char playerOwnedParam);
        ~CCliEquipLight() override;
        float GetWorldPos(Vector* out) override;
        unsigned char IsAlive() override;
        unsigned char UpdateVisibility(float dt, CSpaceCamera* cam) override;
        unsigned char TickDraw(float dt, CSpaceCamera* cam) override;
        unsigned char BuildGeometry(CSpaceCamera* cam) override;
        Archetype::ICliObj* m_Companion;      // +0x6c the CliEQLight (FUN_004fda00)
        float m_BlinkDuty;                    // +0x70
        float m_BlinkRate;                    // +0x74
        float m_BlinkPhase;                   // +0x78
        float m_BlinkBrightness;              // +0x7c
        unsigned char m_PlayerOwned;         // +0x80 FUN_004fd9d0's argument
        unsigned long m_TexFrame[5];          // +0x84 TextureLib slot +0x58 frame of "shine"
        CCliEquipGameLight* m_EngineLight;    // +0x98 the real light (player-owned only)

        // FUN_004fda00 -- blink parameters from the CliEQLight, the "shine" frame, and for a
        // player-owned light a real GameLight. Always returns 1.
        unsigned char Init(Archetype::ICliObj* companion);

    private:
        // FUN_004fdda0 -- the flare. Returns 1.
        unsigned char DrawFlare(CSpaceCamera* cam);
    };

    // The real light FUN_004fda00 creates for a player-owned CliEquipLight: FUN_00537a90(0x130),
    // GameLight constructor FUN_005374e0, +0x12c = the owner, vtable PTR_FUN_005da424 =
    // {FUN_005375a0, FUN_00537690, FUN_005376f0, LAB_004fdcb0}.
    // Retail size 0x130.
    struct CCliEquipGameLight : CGameLight
    {
        void Tick(float dt) override;
        CCliEquipLight* m_Owner;              // +0x12c
    };

    // EquippedObj+0xb8 list node (FUN_0042a7e0 operator_new(0xc)), published as EquipFXListNode.
    using CliEquipFXListNode = EquipFXListNode;

    // EquippedObj +0xb8 / +0xbc.
    CliEquipFXListNode*& EquipFXSentinelRef(CClientGameobj* host)
    {
        return reinterpret_cast<CliEquipFXListNode*&>(
            static_cast<CClientEquippedObj*>(host)->GetMutableEquipFX().head);
    }

    int& EquipFXCountRef(CClientGameobj* host)
    {
        return static_cast<CClientEquippedObj*>(host)->GetMutableEquipFX().count;
    }

    // EquippedObj +0xc4 / +0xc8 -- the std::list of FuseBurnNode (FUN_00534240 Ignite /
    // FUN_00534010 Burn). Sentinel allocated in the EquippedObj ctor.
    FuseBurnNode*& HostFuseSentinelRef(CClientGameobj* host)
    {
        return reinterpret_cast<FuseBurnNode*&>(static_cast<CClientEquippedObj*>(host)->GetMutableFuses().head);
    }

    int& HostFuseCountRef(CClientGameobj* host)
    {
        return static_cast<CClientEquippedObj*>(host)->GetMutableFuses().count;
    }

} // namespace

// FUN_00534240 — the Ignite slot (+0x1c0; NOT FUN_005340b0 at +0x1a0).
bool CClientEquippedObj::LightFuse(unsigned sourceID, IDString const* inFuseID,
                                   unsigned short subObjID, float atT, float overrideLifetime)
{
    IDString const& fuseID = *inFuseID;

    // The first burn-list node whose fuse nickname matches is ignited and the walk stops.
    FuseBurnNode* sentinel = HostFuseSentinelRef(this);
    for (FuseBurnNode* node = sentinel->next; node != sentinel; node = node->next)
    {
        if (node->live.Name().m_ID == fuseID.m_ID)
        {
            node->live.IgniteAt(sourceID, subObjID, atT);
            return true;
        }
    }

    CClientFuse* proto = ClientFuseDB::Find(fuseID.m_ID);
    if (proto == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Fuse(%s) not found in FuseDB. Aborting.",
              "E:\\FL\\Scratch\\Source\\Client\\Space\\EquippedObj.cpp", 0x2b8,
              fuseID.GetString());
        return false;
    }

    // A temporary copy of the prototype (the Fuse copy ctor clones the actions), pushed back
    // as a copy of it (FUN_00535a20), then destroyed.
    {
        CClientFuse temp(*proto);
        FuseBurnNode* newNode = new FuseBurnNode{sentinel, sentinel->prev, temp};
        sentinel->prev->next = newNode;
        sentinel->prev = newNode;
        HostFuseCountRef(this) = HostFuseCountRef(this) + 1;
    }

    // All on the new last node.
    CClientFuse& live = sentinel->prev->live;
    live.BindHost(this);
    live.RandomizeActions();
    // Unless exactly -1.0f (DAT_005c7500).
    if (overrideLifetime != -1.0f)
        live.OverrideLifetime(overrideLifetime);
    live.IgniteAt(sourceID, subObjID, atT);
    return true;
}

// Types and helpers local to this file.
namespace
{

    CEqObj* ResolveEqObjFromHost(CClientGameobj* host)
    {
        if (host == nullptr || host->GetObject() == nullptr)
            return nullptr;
        CObject* obj = host->GetObject();
        if (!IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
            return nullptr;
        return static_cast<CEqObj*>(obj);
    }

    // The light equipment's client wrapper: operator new(0x20) in the factory FUN_00533160,
    // constructor FUN_00531b40, vtable PTR_FUN_005de14c {notify FUN_00531c20, scalar deleting
    // dtor FUN_005323a0 (body FUN_005323c0), FUN_00532000}. Its base (vtable PTR_FUN_005de13c,
    // notify FUN_00531b20, dtor FUN_00531ab0) is CClientEquip; retail inlines its constructor
    // (FUN_00531a30) and destructor (FUN_00531af0) here, the port runs them as the base's.
    // Slot 2 (Update) is the base's FUN_00532000.
    struct CCliLightEquipFX : CClientEquip
    {
        // FUN_00531b40.
        CCliLightEquipFX(CEquip* equipParam, CClientGameobj* hostParam);
        // FUN_005323c0.
        ~CCliLightEquipFX() override;

        // FUN_00531c20.
        void Notify(Event code, void* param) override;
        // FUN_00531cf0: a new CliEquipLight on the hardpoint, taken into Companion and the
        // host's effect list.
        unsigned char Activate();

    private:
        // +0x10 the 0x10-byte effect companion {arch, ISoundSource*, effect, CGameLight*}; only
        // the effect slot is ever filled here (the CliEquipLight).
        EffectCompanion m_Companion;
    };

    // FUN_00536100 / FUN_00536170 are ExplosionArchAddRef / ExplosionArchRelease
    // (Objects/GameObj.h).

    // ---- CliEquipLight (Client\space\FlashLight.cpp) -------------------------------------

    constexpr float RAND_UNIT = 3.0517578125e-05f;          // DAT_005caeec, 1/32768
    constexpr double BLINK_JITTER_SCALE = 0.20000004768371582; // DAT_005da4c0
    constexpr double BLINK_JITTER_BASE = 0.8999999761581421;   // DAT_005da4b8
    constexpr float FULL_CONE_DEGREES = 180.0f;               // DAT_005da41c
    constexpr float FAST_INV_SQRT_HALF = 0.5f;                 // DAT_005c75e0
    constexpr float FAST_INV_SQRT_THREE_HALVES = 1.5f;          // DAT_005ca220
    constexpr float BLINK_PEAK = 2.0f;                       // DAT_005d55b4
    constexpr char const g_FlashLightCpp[] =                  // .rdata 0x005da434
        "E:\\FL\\Scratch\\Source\\Client\\space\\FlashLight.cpp";

    // FUN_004fda00's colour byte: floor(c * 255.0 + 0.5) in double, truncated, low byte kept.
    unsigned char LightColorByte(float component)
    {
        double const scaled = (double)component * 255.0 + 0.5;
        return (unsigned char)(long)floor(scaled);
    }

    // FUN_004fd920 -- the destructor body; the Effect base destructor FUN_004f8dd0 follows.
    CCliEquipLight::~CCliEquipLight()
    {
        CCliEquipLight* const self = this;
        if (self->m_EngineLight != nullptr)
        {
            self->m_EngineLight->Disable();
            self->m_EngineLight->Release();
            self->m_EngineLight = nullptr;
        }
    }

    // FUN_004fd9d0 -- nothing else of the tail is written here; FUN_004fda00 fills it.
    CCliEquipLight::CCliEquipLight(unsigned char playerOwnedParam) : CEffectBase(EFT_FLASHLIGHT)
    {
        CCliEquipLight* const self = this;
        self->m_PlayerOwned = playerOwnedParam;
        self->m_EngineLight = nullptr;
    }

    // FUN_004fda00 -- blink parameters from the CliEQLight, the "shine" frame, and for a
    // player-owned light a real GameLight. Always returns 1.
    unsigned char CCliEquipLight::Init(Archetype::ICliObj* companion)
    {
        m_Companion = companion;
        m_BlinkRate = 0.0f;
        m_BlinkDuty = 1.0f;
        Archetype::CCliEQLightArchetype const* const view =
            static_cast<Archetype::CCliEQLightArchetype const*>(m_Companion);

        // The period (rand / 32768 * 0.2 + 0.9) * avg_delay is tested unrounded and kept as a
        // float for the rest.
        double const periodExt =
            ((double)rand() * RAND_UNIT * BLINK_JITTER_SCALE + BLINK_JITTER_BASE) *
            view->m_AvgDelay;
        float const period = (float)periodExt;
        // Only a period above zero (not NaN) blinks.
        if (periodExt > 0.0)
        {
            // The quotient stays unrounded for the duty below.
            double const rateExt = 1.0 / (double)period;
            m_BlinkRate = (float)rateExt;
            // blink_duration at or below the period (or NaN) is used as is, above it the period.
            float const lit = (view->m_BlinkDuration > period) ? period : view->m_BlinkDuration;
            m_BlinkDuty = (float)(rateExt * (double)lit);
        }

        m_BlinkBrightness = 1.0f;
        m_BlinkPhase = (float)((double)rand() * RAND_UNIT);

        // The inlined ShapeDB lookup FDUMPs a miss; the record is not tested before use.
        TexShape* const shine = g_EffectShapeDB.Find("shine");
        DALib::g_TextureLib->GetTextureFrame(shine->m_Texture, 0, m_TexFrame);

        // Only an intensity above zero.
        if (!(view->m_Intensity > 0.0f))
            return 1;

        // Only an exact 0.0 rate is quiet.
        if (m_BlinkRate != 0.0f)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_FlashLightCpp, 0x8d,
                  "CliEquipLight: real light sources so no longer blink");
        }

        if (m_PlayerOwned == 0)
            return 1;

        // FUN_00537a90(0x130) is a plain malloc, not the pool; +0x98 stored either way.
        void* const mem = GameLightHeapAlloc(sizeof(CCliEquipGameLight));
        CCliEquipGameLight* light = nullptr;
        if (mem != nullptr)
        {
            light = ::new (mem) CCliEquipGameLight();
            light->m_Owner = this;
        }
        m_EngineLight = light;

        unsigned char rgb[3];
        rgb[0] = LightColorByte(view->m_Color.r);
        rgb[1] = LightColorByte(view->m_Color.g);
        rgb[2] = LightColorByte(view->m_Color.b);
        light->SetColorBytesAlt(rgb);
        light->SetRadius(view->m_Intensity);

        // A cone below 180 is a spot (type 2), anything else (NaN too) a point.
        if (view->m_LightsourceCone < FULL_CONE_DEGREES)
        {
            light->SetType(LIGHT_SPOT, true);
            light->SetConeAngle(view->m_LightsourceCone);
        }
        else
        {
            light->SetType(LIGHT_POINT, true);
        }

        // A refused enable releases the light.
        if (!light->Enable())
        {
            m_EngineLight->Release();
            m_EngineLight = nullptr;
        }
        return 1;
    }

    // FUN_004fdda0 -- the flare: the "shine" node of the screen-quad batch, the fade from the
    // flare cone, then FUN_004038f0. Returns 1.
    unsigned char CCliEquipLight::DrawFlare(CSpaceCamera* cam)
    {
        Transform world;
        GetWorldTransform(&world);
        ScreenQuadBeginBatchFrame(m_TexFrame, SCREEN_QUAD_BLEND_ONE_ONE, true);

        Archetype::CCliEQLightArchetype const* const view =
            static_cast<Archetype::CCliEQLightArchetype const*>(m_Companion);
        float fade = 1.0f;
        // Only m_FlareConeCos[0] strictly above m_FlareConeCos[1] fades.
        if (view->m_FlareConeCos[0] > view->m_FlareConeCos[1])
        {
            const Vector* const camPos = AsCamera(cam)->GetPosition();
            Vector dir;
            dir.x = world.translation.x - camPos->x;
            dir.y = world.translation.y - camPos->y;
            dir.z = world.translation.z - camPos->z;

            // The fast inverse square root on the float length^2, one Newton step in double.
            float const lengthSq = (float)(
                (double)dir.z * dir.z + (double)dir.y * dir.y +
                (double)dir.x * dir.x);
            int bits = BitCast<int>(lengthSq);
            bits = 0x5f3759df - (bits >> 1);
            float guess = BitCast<float>(bits);
            double const invLength =
                (FAST_INV_SQRT_THREE_HALVES - (double)guess * guess * lengthSq *
                                               FAST_INV_SQRT_HALF) *
                guess;
            dir.x = (float)(dir.x * invLength);
            dir.y = (float)(dir.y * invLength);
            dir.z = (float)(dir.z * invLength);

            // The dot with the forward column, (z + y) + x, rounded to float.
            float const dot = (float)(
                (double)dir.z * world.rotation.e[2][2] +
                (double)dir.y * world.rotation.e[1][2] +
                (double)dir.x * world.rotation.e[0][2]);

            // Below the outer cosine no flare, between the two a linear fade, otherwise (NaN
            // too) full.
            if (dot < view->m_FlareConeCos[1])
            {
                fade = 0.0f;
            }
            else if (dot < view->m_FlareConeCos[0])
            {
                fade = (float)(
                    ((double)dot - view->m_FlareConeCos[1]) /
                    ((double)view->m_FlareConeCos[0] - view->m_FlareConeCos[1]));
            }
        }

        float const brightness = m_BlinkBrightness;
        ColorRGB glow;
        glow.r = brightness * view->m_GlowColor.r;
        glow.g = brightness * view->m_GlowColor.g;
        glow.b = brightness * view->m_GlowColor.b;

        // The bulb colour, min_color + brightness * (color - min_color); x and y go through a
        // float temporary, z stays unrounded.
        ColorRGB span;
        span.r = view->m_Color.r - view->m_MinColor.r;
        span.g = view->m_Color.g - view->m_MinColor.g;
        span.b = view->m_Color.b - view->m_MinColor.b;
        float const scaledX = brightness * span.r;
        float const scaledY = brightness * span.g;
        ColorRGB bulb;
        bulb.r = scaledX + view->m_MinColor.r;
        bulb.g = scaledY + view->m_MinColor.g;
        bulb.b = (float)((double)brightness * span.b + view->m_MinColor.b);

        glow.r = glow.r * fade;
        glow.g = glow.g * fade;
        glow.b = glow.b * fade;

        Vector const position = {world.translation.x, world.translation.y, world.translation.z};
        ScreenQuadEnqueueFlare(AsCamera(cam), &position, &bulb, &glow, view->m_BulbSize,
                               view->m_GlowSize);
        return 1;
    }

    // Slots 0 and 1 are the Effect base's LAB_004f7ab0 / FUN_004f7bd0.

    // Slot 2 -- LAB_004fe040: the world position out, and the larger of bulb_size / glow_size
    // back (bulb_size unless it is strictly below glow_size).
    float CCliEquipLight::GetWorldPos(Vector* out)
    {
        CCliEquipLight* const self = this;
        Transform world;
        self->GetWorldTransform(&world);
        *out = world.translation;
        Archetype::CCliEQLightArchetype const* const view =
            static_cast<Archetype::CCliEQLightArchetype const*>(self->m_Companion);
        if (view->m_BulbSize < view->m_GlowSize)
            return view->m_GlowSize;
        return view->m_BulbSize;
    }

    // Slot 3 -- 0x0053e4a0, empty.


    // Slot 4 -- LAB_004fd990: Flags +8 bit 0 (set by the owner's list sweep FUN_004fd040).
    unsigned char CCliEquipLight::IsAlive()
    {
        CCliEquipLight* const self = this;
        return (unsigned char)(self->m_EffectFlags & EFFECT_FLAG_LIVE);
    }

    // Slot 5 -- LAB_004fdcf0 (both arguments unread): bit 0 cleared, its old value back.
    unsigned char CCliEquipLight::UpdateVisibility(float /*Dt*/, CSpaceCamera* /*Cam*/)
    {
        CCliEquipLight* const self = this;
        unsigned char const flags = self->m_EffectFlags;
        self->m_EffectFlags = (unsigned char)(flags & ~EFFECT_FLAG_LIVE);
        return (unsigned char)(flags & EFFECT_FLAG_LIVE);
    }

    // Slot 6 -- FUN_004fdd00: the blink. Returns 1.
    unsigned char CCliEquipLight::TickDraw(float dt, CSpaceCamera* cam)
    {
        CCliEquipLight* const self = this;
        // A rate of exactly 0.0 does nothing.
        if (self->m_BlinkRate == 0.0f)
            return 1;

        // The unrounded new phase at or above 1.0 (NaN keeps it) wraps to x - floor(x).
        double const phase =
            (double)dt * self->m_BlinkRate + (double)self->m_BlinkPhase;
        self->m_BlinkPhase = (float)phase;
        if (phase >= 1.0)
            self->m_BlinkPhase = (float)(phase - floor(phase));

        // Past the duty the light is dark.
        if (self->m_BlinkPhase > self->m_BlinkDuty)
        {
            self->m_BlinkBrightness = 0.0f;
            return 1;
        }

        // The triangle 2/duty * phase, folded above 1.0 as 2 - x.
        double wave = (double)BLINK_PEAK / self->m_BlinkDuty * self->m_BlinkPhase;
        if (wave > 1.0)
            wave = BLINK_PEAK - wave;
        self->m_BlinkBrightness = (float)wave;
        return 1;
    }

    // Slot 7 -- LAB_004fdfe0: the FLASHLIGHTS option is read twice.
    unsigned char CCliEquipLight::BuildGeometry(CSpaceCamera* cam)
    {
        CCliEquipLight* const self = this;
        if (GetGameOption(GAME_OPT_FLASHLIGHTS) == 0)
            return 0;
        // Only a negative brightness (ordered) stops it.
        if (self->m_BlinkBrightness < 0.0f)
            return 0;
        if (GetGameOption(GAME_OPT_FLASHLIGHTS) == 1)
            return self->DrawFlare(cam);
        return 1;
    }

    // Slot 8 -- FUN_004fd9a0, the scalar deleting destructor.


    // PTR_FUN_005da424 slot 3 -- LAB_004fdcb0: the GameLight tick, then the owner's world
    // transform.
    void CCliEquipGameLight::Tick(float dt)
    {
        CGameLight::Tick(dt);
        Transform world;
        m_Owner->GetWorldTransform(&world);
        SetTransform(&world.rotation, &world.translation);
    }

    CCliLightEquipFX::CCliLightEquipFX(CEquip* equipParam, CClientGameobj* hostParam)
    {
        // FUN_00531b40, with the base constructor inlined. No test of Equip.
        m_Equip = equipParam;
        m_Host = hostParam;
        m_SeparationExplosion = nullptr;
        m_Equip->ConnectClientEquip(this);
        CAttachedEquip* const attached = CAttachedEquip::Cast(m_Equip);
        if (attached != nullptr && !attached->AttachedEquipArch()->m_SeparationExplosion.IsEmpty())
        {
            m_SeparationExplosion =
                Archetype::GetExplosion(attached->AttachedEquipArch()->m_SeparationExplosion);
            if (m_SeparationExplosion != nullptr)
                ExplosionArchAddRef(m_SeparationExplosion);
        }

        m_Companion.m_EffectArch = nullptr;
        m_Companion.m_Sound = nullptr;
        m_Companion.m_Effect = nullptr;
        m_Companion.m_Light = nullptr;

        // An equipment already on lights at once.
        if (m_Equip->IsActive())
            Activate();
    }

    CCliLightEquipFX::~CCliLightEquipFX()
    {
        // FUN_005323c0. The node the host's effect list holds keeps its own references.
        m_Companion.Clear();
        // The inlined base destructor is ~CClientEquip.
    }

    void CCliLightEquipFX::Notify(Event code, void* /*Param*/)
    {
        // FUN_00531c20.
        if (code == EQUIP_DEACTIVATING)
        {
            // The light leaves the host's effect list while anything of it still runs -- a live
            // effect, an active sound or a light without anim keys.
            CEffectBase const* const effect = m_Companion.m_Effect;
            ISoundSource* const sound = m_Companion.m_Sound;
            CGameLight const* const light = m_Companion.m_Light;
            if ((effect != nullptr && (effect->m_EffectFlags & EFFECT_FLAG_DEACTIVATED) == 0) ||
                (sound != nullptr && sound->IsActive() != 0) ||
                (light != nullptr && light->m_Anim.m_Keys == nullptr))
            {
                m_Host->RemoveEffect(&m_Companion);
            }
            return;
        }

        if (code == EQUIP_ACTIVATING)
        {
            // Nothing while any of the same three still runs, otherwise a fresh light.
            CEffectBase const* const effect = m_Companion.m_Effect;
            if (effect != nullptr && (effect->m_EffectFlags & EFFECT_FLAG_DEACTIVATED) == 0)
                return;
            ISoundSource* const sound = m_Companion.m_Sound;
            if (sound != nullptr && sound->IsActive() != 0)
                return;
            CGameLight const* const light = m_Companion.m_Light;
            if (light != nullptr && light->m_Anim.m_Keys == nullptr)
                return;
            Activate();
            return;
        }

        if (code == EQUIP_DESTROYING)
        {
            m_Host->RemoveEffect(&m_Companion);
            m_Equip->NotifyDisconnecting(this);
            m_Equip = nullptr;
        }
    }

    unsigned char CCliLightEquipFX::Activate()
    {
        // FUN_00531cf0. "The host is the player" is a raw pointer compare.
        void* const mem = EffectAlloc(0x9c);
        CCliEquipLight* light = nullptr;
        if (mem != nullptr)
        {
            unsigned char const player = (unsigned char)(
                static_cast<IObjRW*>(m_Host) == GetPlayerObjRW() ? 1 : 0);
            light = ::new (mem) CCliEquipLight(player);
        }

        // Called on the CEquip without a cast check.
        CExternalEquip const* const external = static_cast<CExternalEquip const*>(m_Equip);
        HardpointInfo hardpoint;
        if (!external->GetHardPointInfo(hardpoint))
        {
            light->Release();
            return 0;
        }

        // The hardpoint as the local frame, on the parent connector's part.
        Transform local;
        local.rotation = hardpoint.orient;
        local.translation = hardpoint.position;
        long const part = external->GetParentConnector(false);
        light->Attach(m_Host, (int)part, &local);

        // The arch's CliEQLight companion, null without an equipment.
        Archetype::ICliObj* const lightArch = (m_Equip != nullptr) ? m_Equip->EquipArch()->m_Companion : nullptr;
        unsigned char const ok = light->Init(lightArch);
        if (ok != 0)
        {
            // A local companion {0, 0, light, 0} (its copy takes a reference), assigned into
            // +0x10 (the old contents released), then the local destroyed.
            EffectCompanion const local = {nullptr, nullptr, light, nullptr};
            if (light != nullptr)
                light->AddRef();
            m_Companion.Clear();
            m_Companion.m_EffectArch = local.m_EffectArch;
            m_Companion.m_Effect = local.m_Effect;
            if (light != nullptr)
                light->AddRef();
            m_Companion.m_Sound = local.m_Sound;
            m_Companion.m_Light = local.m_Light;
            if (light != nullptr)
                light->Release();

            m_Host->InsertEffect(&m_Companion);
        }

        // The allocation's own reference goes.
        light->Release();
        return ok;
    }

    // The factory's light arm (FUN_00533160): operator new(0x20), FUN_00531b40.
    CCliLightEquipFX* CliLightEquipFXConstruct(CEquip* equip, CClientGameobj* host)
    {
        return new CCliLightEquipFX(equip, host);
    }

    void EquipFXListInsert(CClientGameobj* host, CClientEquip* wrapper)
    {
        if (host == nullptr || wrapper == nullptr)
            return;
        CliEquipFXListNode* sentinel = EquipFXSentinelRef(host);
        if (sentinel == nullptr)
            return;
        CliEquipFXListNode* node =
            static_cast<CliEquipFXListNode*>(::operator new(sizeof(CliEquipFXListNode)));
        node->next = sentinel;
        node->prev = sentinel->prev;
        node->wrapper = wrapper;
        sentinel->prev = node;
        if (node->prev != nullptr)
            node->prev->next = node;
        EquipFXCountRef(host) = EquipFXCountRef(host) + 1;
    }

    void EquippedObjResolveExplosion(CClientGameobj* host)
    {
        // Part of FUN_00539740 on EquippedObj: the explosion arch stored at +0x40.
        if (host == nullptr)
            return;
        CObject* obj = host->GetObject();
        if (obj == nullptr)
            return;
        Archetype::CRootArchetype* arch = obj->GetArchetype();
        if (arch == nullptr || arch->m_ExplosionArch.IsEmpty())
            return;
        Archetype::Explosion* expl = Archetype::GetExplosion(arch->m_ExplosionArch);
        host->SetExplosionArch(expl);
        ExplosionArchAddRef(expl);
    }

    // --- Equip-FX type wrappers (FUN_00531a30 family) ---

    // The ClientEquip base is published as CClientEquip (ClientEquipFX.h); its members are
    // defined at the end of this file.
    using CCliEquipFXBase = CClientEquip;

    // The code-0xa "the player lost this" test the equipment notifies inline (shield generator,
    // engine, thruster, the launcher family): the host is the player's (a pointer compare), not
    // reaped, and its object narrowed by Mask (null otherwise -- get_hit_pts is called on it
    // regardless) has hit points above 0 (NaN fails).
    // Its first half alone (the repair droid): the player's host, not reaped.
    bool CliEquipHostIsPlayer(CClientGameobj* host)
    {
        if (static_cast<IObjRW*>(host) != GetPlayerObjRW())
            return false;
        return !host->IsDead();
    }

    bool CliEquipHostIsLivePlayer(CClientGameobj* host, unsigned mask)
    {
        if (!CliEquipHostIsPlayer(host))
            return false;
        CSimple* simple = nullptr;
        if (host != nullptr && host->GetObject() != nullptr &&
            ((unsigned)host->GetObject()->GetObjectClass() & mask) == mask)
        {
            simple = static_cast<CSimple*>(host->GetObject());
        }
        return simple->GetHitPts() > 0.0f;
    }

    // DAT_0067545c, filled by the static initializer LAB_0052ebf0.
    unsigned const SHIELD_DESTROYED_ID = CreateID("shield_destroyed");

    // The shield generator's client wrapper: operator new(0x10), constructor FUN_0052eb10,
    // vtable PTR_FUN_005ddb40 {notify FUN_0052eb60, scalar deleting dtor FUN_0052eb30 (the
    // base's FUN_00531af0 through the thunk 0052eb50), Update FUN_00532000}.
    struct CCliShieldGenEquipFX : CCliEquipFXBase
    {
        // FUN_0052eb60.
        void Notify(Event code, void* param) override;
    };

    void CCliShieldGenEquipFX::Notify(Event code, void* param)
    {
        // FUN_0052eb60: code 0xa on the player's live host (class 0x103) queues
        // "shield_destroyed" (FUN_00489e80 with DAT_0067545c, 0); every code then goes to
        // FUN_00531b20 with both arguments.
        if (code == EQUIP_DESTROYING && CliEquipHostIsLivePlayer(m_Host, CObject::CLASS_EQ_OBJ))
            NNVoiceEnqueue(SHIELD_DESTROYED_ID, 0);
        CClientEquip::Notify(code, param);
    }

    // The cloaking device's client wrapper: operator new(0x10), constructor FUN_00531e80 (the
    // base FUN_00531a30 inlined), vtable PTR_LAB_005de15c {notify LAB_00532010, scalar deleting
    // dtor FUN_00531f10 (body FUN_00531f30), Update FUN_00532000}.
    struct CCliCloakEquipFX : CCliEquipFXBase
    {
        // FUN_00531f30.
        ~CCliCloakEquipFX() override;
        // LAB_00532010.
        void Notify(Event code, void* param) override;
    };

    CCliCloakEquipFX::~CCliCloakEquipFX()
    {
        // FUN_00531f30 (no test of the host), with FUN_00532170 inlined. The base destructor
        // follows.
        long const index = m_Host->GetIndex();
        RemoveAppearanceInstanceValue((int)index);
    }

    void CCliCloakEquipFX::Notify(Event code, void* /*Param*/)
    {
        // LAB_00532010. FUN_00531b20 is never called.
        CEquip* const device = m_Equip;
        if (code == EQUIP_ACTIVATING)
        {
            // cloakout_fx on the host's root part, identity frame, no companion.
            Transform identity;
            TransformSetIdentity(identity);
            long const root = static_cast<CAttachedEquip*>(device)->GetRootIndex();
            CClientGameobj* const owner = m_Host;
            IDString fxID;
            fxID.m_ID = static_cast<CECloakingDevice*>(device)->CloakArch()->m_CloakOutFX;
            if (!fxID.IsEmpty())
            {
                CliCreateEffectOneShot(FindEffectArch(&fxID.m_ID), owner, (int)root,
                                       &identity, nullptr);
            }
            return;
        }
        if (code == EQUIP_DEACTIVATING)
        {
            // cloakin_fx in world space at the host's frame (the Transform its orientation
            // points into) with its velocity, no companion.
            RemoveAppearanceInstanceValue((int)m_Host->GetIndex());
            Vector const velocity = m_Host->GetVelocity();
            Matrix const& orientation = m_Host->GetOrientation();
            IDString fxID;
            fxID.m_ID = static_cast<CECloakingDevice*>(device)->CloakArch()->m_CloakInFX;
            if (!fxID.IsEmpty())
            {
                CliCreateEffectWorldOneShot(FindEffectArch(&fxID.m_ID),
                                            reinterpret_cast<Transform const*>(&orientation),
                                            &velocity, nullptr);
            }
            return;
        }
        if (code == EQUIP_DESTROYING)
        {
            device->NotifyDisconnecting(this);
            m_Equip = nullptr;
        }
    }

    // DAT_00675468 / DAT_0067546c / DAT_00675464 / DAT_00675460, filled by the static
    // initializers LAB_0052ea90 / LAB_0052eab0 / LAB_0052ead0 / LAB_0052eaf0 (LAB_0052eaf5 is
    // only that initializer's tail; its other apparent XREFs are immediates that happen to
    // match).
    unsigned const SHIELD_DEACTIVATED_ID = CreateID("shield_deactivated");
    unsigned const SHIELD_ACTIVATED_ID = CreateID("shield_activated");
    unsigned const SHIELD_FAILED_ID = CreateID("nnv_shield_failed");
    unsigned const SHIELD_RESTORED_ID = CreateID("shield_restored");

    // The shield's client wrapper (RTTI .?AUCliShield@@, seven slots): operator new(0x18) in the
    // factory, constructor FUN_0052e200, vtable PTR_LAB_005ddad4 {notify LAB_0052e3e0, scalar deleting
    // dtor FUN_0052e2c0 (body FUN_0052e2e0), Update FUN_00532000, then four slots of its own:
    // +0xc LAB_0052e350, +0x10 FUN_0052e3c0, +0x14 LAB_0052e760, +0x18 FUN_0052e8c0}. The
    // equipped object's hit slots (FUN_005340b0 / FUN_00534190) reach +0x14 / +0x18 on the
    // wrapper of a shield sub-object (CEquip type 0x100).
    struct CCliShieldEquipFX : CCliEquipFXBase
    {
        // FUN_0052e2e0.
        ~CCliShieldEquipFX() override;
        // LAB_0052e3e0.
        void Notify(Event code, void* param) override;
        // +0x0c LAB_0052e350: the collapse / rebuilt sound archetypes looked up and acquired
        // again (neither is released or cleared first).
        virtual void ReloadSounds();
        // +0x10 FUN_0052e3c0: both released, neither cleared.
        virtual void ReleaseSounds();
        // +0x14 LAB_0052e760: a collision on the shield bubble. HitInfo is the hit point (+0)
        // and the surface normal (+0xc); the third argument is not read.
        virtual void OnCollisionHit(ClientCollisionRecord const* hitInfo, CClientGameobj* other,
                                    void const* unused);
        // +0x18 FUN_0052e8c0: a munition hitting the shield bubble.
        virtual void OnMunitionHit(ClientCollisionRecord const* hitInfo, CClientGameobj* munition);

        // The body both the constructor and ReloadSounds run.
        void LoadSounds();

        // Factory arm: operator new(0x18), null-tested; FUN_0052e200.
        static CCliShieldEquipFX* Construct(CEquip* equip, CClientGameobj* host);

    private:
        Archetype::ISound* m_CollapseSound; // +0x10  CliEQShieldGenerator +0x58 (FUN_0042ae40, Acquire'd)
        Archetype::ISound* m_RebuiltSound;  // +0x14  CliEQShieldGenerator +0x5c
    };

    // The dominant generator's companion as every shield slot reads it: the equipment (+4),
    // its +0x70 (CEShield::m_DominantGenArch, read with no cast) and that archetype's +4
    // companion (a CliEQShieldGenerator), null when any link is.
    Archetype::ICliObj* CliShieldGenCompanion(CEquip* equip)
    {
        if (equip == nullptr)
            return nullptr;
        Archetype::CShieldGeneratorArchetype* const gen = static_cast<CEShield*>(equip)->GetDominantGenArch();
        if (gen == nullptr)
            return nullptr;
        return gen->m_Companion;
    }

    void CCliShieldEquipFX::LoadSounds()
    {
        // The generator companion's +0x58 / +0x5c sounds, acquired with no test of the lookup.
        Archetype::ICliObj* const comp = CliShieldGenCompanion(m_Equip);
        if (comp == nullptr)
            return;
        Archetype::CCliShieldGeneratorArchetype const* const gen =
            static_cast<Archetype::CCliShieldGeneratorArchetype const*>(comp);
        IDString const* const collapse = &gen->m_CollapseSound;
        if (!collapse->IsEmpty())
        {
            m_CollapseSound = LookupClientSoundArch(collapse);
            m_CollapseSound->Acquire();
        }
        IDString const* const rebuilt = &gen->m_RebuiltSound;
        if (!rebuilt->IsEmpty())
        {
            m_RebuiltSound = LookupClientSoundArch(rebuilt);
            m_RebuiltSound->Acquire();
        }
    }

    void CCliShieldEquipFX::ReloadSounds()
    {
        // LAB_0052e350: the constructor's lookup, as is.
        LoadSounds();
    }

    void CCliShieldEquipFX::ReleaseSounds()
    {
        // FUN_0052e3c0.
        if (m_CollapseSound != nullptr)
            m_CollapseSound->Release();
        if (m_RebuiltSound != nullptr)
            m_RebuiltSound->Release();
    }

    CCliShieldEquipFX::~CCliShieldEquipFX()
    {
        // FUN_0052e2e0: the body of FUN_0052e3c0 inlined (neither pointer cleared), then the
        // base destructor FUN_00531af0.
        if (m_CollapseSound != nullptr)
            m_CollapseSound->Release();
        if (m_RebuiltSound != nullptr)
            m_RebuiltSound->Release();
    }

    // The play key FUN_00428680 gets from both shield sounds: +0 zero, +4 the flag byte with
    // its low three bits cleared and bit 1 set (positional; the upper bits are whatever the
    // stack held in retail, zero here), +8 the position, +0x14 zero. Pos is the position of
    // the shield's world frame, copied as it is.
    void CliShieldPlayAt(Archetype::ISound* sound, Vector const& pos)
    {
        SoundPlayKey key = {};
        key.flags = 2;
        key.position = pos;
        PlayClientSoundArch(sound, &key, nullptr, 0);
    }

    // The shield's world frame: its root part's engine transform (no test of the cast).
    Transform const* CliShieldWorldFrame(CEquip* equip)
    {
        CEShield* const shield = CEShield::Cast(equip);
        long const root = shield->GetRootIndex();
        return DALib::g_Engine->GetInstanceTransform(
            root);
    }

    void CCliShieldEquipFX::Notify(Event code, void* param)
    {
        // LAB_0052e3e0: every path ends in the base notify with a null Param, whatever came in.
        switch (code)
        {
        case EQUIP_ACTIVATING:
            // The player's host (a pointer compare only).
            if (static_cast<IObjRW*>(m_Host) == GetPlayerObjRW())
                NNVoiceEnqueue(SHIELD_ACTIVATED_ID, 0);
            break;
        case EQUIP_DEACTIVATING:
        {
            // The player's host whose ship (null when it is not one; is_launching is called with
            // no test) is not launching.
            CClientGameobj* const owner = m_Host;
            if (static_cast<IObjRW*>(owner) != GetPlayerObjRW())
                break;
            CShip* ship = nullptr;
            if (owner != nullptr && owner->GetObject() != nullptr &&
                IsObjectClass(owner->GetObject(), CObject::CLASS_SHIP))
            {
                ship = static_cast<CShip*>(owner->GetObject());
            }
            if (!ship->IsLaunching())
                NNVoiceEnqueue(SHIELD_DEACTIVATED_ID, 0);
            break;
        }
        case SHIELD_GENERATOR_SET_CHANGED:
            ReleaseSounds();
            ReloadSounds();
            break;
        case SHIELD_OFFLINE_STATE_CHANGED:
        {
            // *(bool*)Param and a rebuilt sound -> played at the shield's world position.
            unsigned char const* const flag = static_cast<unsigned char const*>(param);
            if (*flag != 0 && m_RebuiltSound != nullptr)
            {
                CliShieldPlayAt(m_RebuiltSound, CliShieldWorldFrame(m_Equip)->translation);
            }
            // Then the host's own INotify (EquippedObj +0xac) with the same code and Param.
            static_cast<INotify*>(static_cast<CClientEquippedObj*>(m_Host))->Notify(code, param);
            break;
        }
        case SHIELD_WENT_OFFLINE:
        {
            // A host already exploding -> nothing.
            if (m_Host->IsExploding())
                break;
            if (CliEquipHostIsLivePlayer(m_Host, CObject::CLASS_SHIP))
                NNVoiceEnqueue(SHIELD_FAILED_ID, 0);
            Transform const* const frame = CliShieldWorldFrame(m_Equip);
            // With a generator companion: the owner's velocity (read before the id test), then
            // collapse_particle in world space at the frame, no companion.
            Archetype::ICliObj* const comp = CliShieldGenCompanion(m_Equip);
            if (comp != nullptr)
            {
                IDString const* const particle =
                    &static_cast<Archetype::CCliShieldGeneratorArchetype const*>(comp)->m_CollapseParticle;
                Vector const velocity = m_Equip->GetOwner()->GetVelocity();
                if (!particle->IsEmpty())
                {
                    CliCreateEffectWorldOneShot(FindEffectArch(&particle->m_ID), frame, &velocity,
                                                nullptr);
                }
            }
            if (m_CollapseSound != nullptr)
                CliShieldPlayAt(m_CollapseSound, frame->translation);
            break;
        }
        case SHIELD_CAN_REACTIVATE:
            if (CliEquipHostIsLivePlayer(m_Host, CObject::CLASS_SHIP))
                NNVoiceEnqueue(SHIELD_RESTORED_ID, 0);
            break;
        default:
            // 0xd, 0xe, 0xf and anything outside 0xb..0x13.
            break;
        }
        CClientEquip::Notify(code, nullptr);
    }

    void CCliShieldEquipFX::OnCollisionHit(ClientCollisionRecord const* hitInfo, CClientGameobj* other,
                                           void const* /*Unused*/)
    {
        // LAB_0052e760.
        Archetype::ICliObj* const comp = CliShieldGenCompanion(m_Equip);
        if (comp == nullptr)
            return;
        // The relative speed (the host's velocity read first).
        Vector const hostVelocity = m_Host->GetVelocity();
        Vector const otherVelocity = other->GetVelocity();
        float const dz = otherVelocity.z - hostVelocity.z;
        float const dy = otherVelocity.y - hostVelocity.y;
        float const dx = otherVelocity.x - hostVelocity.x;
        float const speed = sqrtf(dx * dx + dy * dy + dz * dz);
        float const damage = other->GetMass() * g_CollisionDamageFactor * speed;
        // The companion is re-read (null tests again) to pick the hit effect (FUN_00409f10).
        EffectArch* const hitArch = Archetype::CliShieldGeneratorPickHitEffect(comp, damage);
        EffectCompanion companion = {nullptr, nullptr, nullptr, nullptr};
        m_Host->SpawnSurfaceHitEffect(other->GetID(), hitArch, &hitInfo->point, &hitInfo->surfaceNormal, &companion);
        // Dead in retail: FUN_00539f90 never writes its fifth argument, so the slot stays null
        // and this does not run.
        CEffectBase* const effect = companion.m_Effect;
        if (effect != nullptr)
        {
            effect->SetIntensity(m_Equip->GetRelativeHealth());
        }
        companion.Clear();
    }

    void CCliShieldEquipFX::OnMunitionHit(ClientCollisionRecord const* hitInfo, CClientGameobj* munition)
    {
        // FUN_0052e8c0.
        Archetype::ICliObj* const comp = CliShieldGenCompanion(m_Equip);
        if (comp == nullptr)
            return;
        // The munition's class & 7 object (no null test before the archetype read).
        CObject* const munObject = munition->GetObject();
        CObject* shot7 = nullptr;
        if (munObject != nullptr && IsObjectClass(munObject, CObject::CLASS_PROJECTILE))
            shot7 = munObject;
        Archetype::CMunitionArchetype const* const munArch =
            static_cast<Archetype::CMunitionArchetype const*>(shot7->GetArchetype());
        float const damage =
            munArch->m_HullDamage * ShieldEquipConsts::g_HullDamageFactor + munArch->m_EnergyDamage;
        EffectArch* const hitArch = Archetype::CliShieldGeneratorPickHitEffect(comp, damage);
        // Keyed by the shot's owner (the object as a munition, no test before the read).
        EffectCompanion companion = {nullptr, nullptr, nullptr, nullptr};
        CProjectile const* const shot = ObjectCast<CProjectile>(munObject, CObject::CLASS_MUNITION);
        m_Host->SpawnSurfaceHitEffect(shot->GetOwner(), hitArch, &hitInfo->point, &hitInfo->surfaceNormal, &companion);
        // As in OnCollisionHit (never runs: the slot stays null).
        CEffectBase* const effect = companion.m_Effect;
        if (effect != nullptr)
        {
            effect->SetIntensity(m_Equip->GetRelativeHealth());
        }
        // A random live effect of the munition archetype's companion (FUN_00408a70).
        EffectArch* const liveEffect =
            Archetype::CliMunitionPickLiveEffect(shot7->GetArchetype()->m_Companion);
        // The class & 1 object's velocity (no test).
        CObject* shot1 = nullptr;
        if (munObject != nullptr && IsObjectClass(munObject, CObject::CLASS_OBJECT))
            shot1 = munObject;
        Vector const velocity = shot1->GetVelocity();
        m_Host->SpawnSplashHitEffect(liveEffect, &hitInfo->point, &hitInfo->surfaceNormal, &velocity, nullptr);
        companion.Clear();
    }

    // The thruster's client wrapper (CliThruster.cpp): operator new(0x20), constructor
    // FUN_0052ec40, vtable PTR_FUN_005ddbd8 {notify FUN_0052ee40, scalar deleting dtor
    // FUN_0052eda0 (body FUN_0052edc0), Update FUN_00532000}.
    struct CCliThrusterEquipFX : CCliEquipFXBase
    {
        // FUN_0052edc0.
        ~CCliThrusterEquipFX() override;
        // FUN_0052ee40.
        void Notify(Event code, void* param) override;

        // +0x10 the 0x10-byte effect companion {arch, ISoundSource*, effect, CGameLight*} that
        // FUN_00503070 fills with the exhaust particle.
        EffectCompanion m_Companion;
    };

    // The attached-FX equipment's client wrapper: operator new(0x20) in the factory FUN_00533160,
    // constructor FUN_00532210, vtable PTR_LAB_005de16c {notify LAB_00532460, scalar deleting
    // dtor FUN_005323a0 (body FUN_005323c0 -- the same folded body as the light wrapper's),
    // Update FUN_00532490}.
    struct CCliAttachedFXEquipFX : CCliEquipFXBase
    {
        // FUN_00532210.
        CCliAttachedFXEquipFX(CEquip* equipParam, CClientGameobj* hostParam);
        // FUN_005323c0.
        ~CCliAttachedFXEquipFX() override;
        // LAB_00532460.
        void Notify(Event code, void* param) override;
        // FUN_00532490.
        bool Update(float dt) override;

        // +0x10 the 0x10-byte effect companion {arch, ISoundSource*, effect, CGameLight*} that
        // FUN_00503070 fills.
        EffectCompanion m_Companion;
    };

    // The repair droid's client wrapper: operator new(0x20), constructor FUN_00532800 (the base
    // FUN_00531a30 inlined), vtable PTR_LAB_005de18c {notify LAB_00532980, scalar deleting dtor
    // FUN_005328c0 (body FUN_005328e0), Update FUN_00532000}.
    struct CCliRepairDroidEquipFX : CCliEquipFXBase
    {
        // FUN_005328e0.
        ~CCliRepairDroidEquipFX() override;
        // LAB_00532980.
        void Notify(Event code, void* param) override;
        // Factory arm: operator new(0x20), null-tested; FUN_00532800.
        static CCliRepairDroidEquipFX* Construct(CEquip* equip, CClientGameobj* host);

    private:
        // +0x10 the 0x10-byte effect companion {arch, ISoundSource*, effect, CGameLight*} that
        // FUN_00503070 fills on activation.
        EffectCompanion m_Companion;
    };

    // The internal-FX equipment's client wrapper: operator new(0x14), constructor FUN_00532530,
    // vtable PTR_LAB_005de17c {notify LAB_005327d0, scalar deleting dtor FUN_00532720 (body
    // FUN_00532740), Update FUN_00532000 (the base's)}.
    struct CCliInternalFXEquipFX : CCliEquipFXBase
    {
        // FUN_00532740.
        ~CCliInternalFXEquipFX() override;
        // LAB_005327d0.
        void Notify(Event code, void* param) override;
        // FUN_00532530, with the base (FUN_00531a30) inlined.
        static CCliInternalFXEquipFX* Construct(CEquip* equip, CClientGameobj* host);

    private:
        ISoundSource* m_Voice; // +0x10 Source3D looping on the companion's +0x54 sound
    };

    // The tractor's client wrapper: operator new(0x38), constructor FUN_0052f540, vtable
    // PTR_LAB_005ddcdc {notify LAB_0052f740, scalar deleting dtor FUN_0052f640 (body
    // FUN_0052f660), Update FUN_00532000}.
    struct CCliTractorEquipFX : CCliEquipFXBase
    {
        // FUN_0052f660.
        ~CCliTractorEquipFX() override;
        // LAB_0052f740.
        void Notify(Event code, void* param) override;
        // FUN_0052fa10: a fresh tractor beam effect into +0x10 and the host's effect list.
        unsigned char StartBeam();
        // FUN_0052f9a0.
        void DropLoot(unsigned lootID, int units);
        // Factory arm: operator new(0x38), null-tested; FUN_0052f540.
        static CCliTractorEquipFX* Construct(CEquip* equip, CClientGameobj* host);

    private:
        EffectCompanion m_BeamCompanion; // +0x10 {0, 0, the CliTractorBeam, 0} (FUN_0052fa10)
        EffectCompanion m_OperatingCompanion; // +0x20 the operating_effect one-shot (notify 0xb)
        EffectArch* m_OperatingEffect; // +0x30 CliEQTractor +0x58, FUN_0040e960(..., 1)
        Archetype::ISound* m_CompleteSound; // +0x34 CliEQTractor +0x5c, looked up and acquired
    };

    // Retail size 0xc.
    struct CliEngineNozzleSlot
    {
        unsigned short m_SubObjID;    // +0x00
        CParticleEffect* m_TrailFX;   // +0x04  companion+0x9c
        CParticleEffect* m_CruiseFX;  // +0x08  companion+0xa0/+0xa4

        // FUN_00528d00 -- the slot's destructor body: the cruise reference, then the trail
        // reference.
        void Destruct();
    };

    // The engine wrapper's VC6 std::vector<nozzle slot> at +0x10 {allocator byte, first, last,
    // end}, held as a std::vector: retail's own member functions on it are the VC6 template
    // instantiations -- insert(pos, n, value) FUN_005299b0 (only ever insert(end, 1, empty) =
    // push_back, from FUN_00528980), erase(first, last) FUN_00529920 -- and the element copy
    // FUN_00529ce0 (id, AddRef on both effects) paired with the destroy of the old buffer
    // (release both) leaves every reference count as it was, which is what a bitwise
    // relocation of these plain slots does too. The wrapper is only ever reached by member
    // name in the port, so retail's field offsets after +0x10 are documentation, not layout.
    // The destructor is FUN_005298e0: the EH unwind action of both the engine constructor
    // FUN_00527b80 and the engine destructor FUN_00527d10, whose normal path inlines it. A
    // member with its own destructor, so every exit runs it.
    struct CliEngineNozzleVector
    {
        CliEngineNozzleVector()
        {
        }
        // FUN_005298e0.
        ~CliEngineNozzleVector();
        CliEngineNozzleVector(CliEngineNozzleVector const&) = delete;
        CliEngineNozzleVector& operator=(CliEngineNozzleVector const&) = delete;

        // [first, last) of the slots, as retail's loops walk them.
        CliEngineNozzleSlot* First()
        {
            return m_Slots.data();
        }
        CliEngineNozzleSlot* Last()
        {
            return m_Slots.data() + m_Slots.size();
        }

        std::vector<CliEngineNozzleSlot> m_Slots; // retail +0x04 first, +0x08 last, +0x0c end
    };

    // Slots of CCliEngineEquipFX::m_SoundEmitters, in the order of g_EngineSoundCue.
    enum EngineSound
    {
        ENGINE_SOUND_RUMBLE = 0,
        ENGINE_SOUND_CHARACTER_START,
        ENGINE_SOUND_CHARACTER_LOOP,
        ENGINE_SOUND_KILL,
        ENGINE_SOUND_CRUISE_START,
        ENGINE_SOUND_CRUISE_LOOP,
        ENGINE_SOUND_CRUISE_STOP,
        ENGINE_SOUND_CRUISE_DISRUPT,
        ENGINE_SOUND_CRUISE_BACKFIRE,
        ENGINE_SOUND_COUNT,
    };

    // The engine's client wrapper, FUN_00527b80, vtable PTR_LAB_005dd134 (slot 2 LAB_00528020).
    struct CCliEngineEquipFX : CCliEquipFXBase
    {
        // FUN_00527b80.
        CCliEngineEquipFX(CEquip* inEquip, CClientGameobj* inHost);
        // FUN_00527d10 (the body of the scalar deleting FUN_00527cf0).
        ~CCliEngineEquipFX() override;
        // FUN_00527e70.
        void Notify(Event code, void* param) override;
        // LAB_00528020.
        bool Update(float dt) override;
        // FUN_00528240: the rumble / character / cruise loop sounds.
        void UpdateSound(float throttle, float dt);

    private:
        CliEngineNozzleVector m_Nozzles;  // +0x10 .. +0x1c
        float m_FXThrottle;                // +0x20 the throttle the effects follow (LAB_00528020)
        float m_ThrottleSteadyTime;         // +0x24 seconds m_FXThrottle has not moved
        float m_CruiseTime;                 // +0x28 seconds the cruise loop has played
        float m_AttenMod;                   // +0x2c the character loop's attenuation offset
        float m_CruiseSpeed;                // +0x30
        CruiseState m_CruiseState;          // the state last received from the engine
        ISoundSource* m_SoundEmitters[ENGINE_SOUND_COUNT];   // one per EngineSound, null when the cue is missing
        EffectArch* m_TrailEffect;         // +0x5c companion+0xa8

        // FUN_00528d70 -- the average nozzle position in the host's frame, added into OutPos;
        // returns how many nozzles resolved.
        int AvgNozzleLocalPos(Vector* outPos);
        // FUN_005295d0 -- stop, release and clear every sound emitter.
        void ReleaseSoundEmitters();
        // FUN_00528f90 -- the nine sound emitters at the nozzles' average.
        void SoundInit();
        // FUN_00528980 -- one nozzle slot with a trail and a cruise effect per resolved nozzle.
        void AttachExhaustEffects();
        // FUN_005288a0 -- notify 0xb passes 0, 0xc passes 1.
        void SetActiveSounds(unsigned char deactivating);
        // FUN_00528560 -- notify 0xe, the new cruise state.
        void SetCruiseState(CruiseState state);
        // FUN_005296d0 -- notify 0xd: every emitter re-seated on the nozzles that are left.
        void RepositionSounds();
        // FUN_005299b0 as FUN_00528980 calls it: insert(end, 1, empty slot) and the new slot
        // (the caller overwrites it).
        CliEngineNozzleSlot* PushNozzle();
        // FUN_00529920 (on the vector at +0x10): erase(begin, end).
        void ClearNozzles();
    };
    // Retail sizeof 0x60 (operator new(0x60) in FUN_00527b80's caller); the offsets on the
    // members above are retail's -- the std::vector at +0x10 is not VC6-sized, and nothing
    // reaches this wrapper by offset.

    // Companion sound cue CreateIDs (CCliEngineArchetype::ReadUnknown).
    IDString Archetype::CCliEngineArchetype::* const g_EngineSoundCue[ENGINE_SOUND_COUNT] = {
        &Archetype::CCliEngineArchetype::m_RumbleSound,         // rumble_sound
        &Archetype::CCliEngineArchetype::m_CharacterStartSound, // character_start_sound
        &Archetype::CCliEngineArchetype::m_CharacterLoopSound,  // character_loop_sound
        &Archetype::CCliEngineArchetype::m_EngineKillSound,     // engine_kill_sound
        &Archetype::CCliEngineArchetype::m_CruiseStartSound,    // cruise_start_sound
        &Archetype::CCliEngineArchetype::m_CruiseLoopSound,     // cruise_loop_sound
        &Archetype::CCliEngineArchetype::m_CruiseStopSound,     // cruise_stop_sound
        &Archetype::CCliEngineArchetype::m_CruiseDisruptSound,  // cruise_disrupt_sound
        &Archetype::CCliEngineArchetype::m_CruiseBackfireSound, // cruise_backfire_sound
    };
    unsigned char const g_EngineSoundLoop[ENGINE_SOUND_COUNT] = {1, 0, 1, 0, 0, 1, 0, 0, 0};

    // DAT_006753f8 -- FUN_00528d70's lazily acquired 3DMathEngine.
    CI3DMathEngine* g_EngineNozzleMath = nullptr;

    // FUN_00528d70 (on the wrapper): the average nozzle position in the HOST's
    // frame. Adds into *OutPos (the callers zero it) and returns how many nozzles resolved.
    int CCliEngineEquipFX::AvgNozzleLocalPos(Vector* outPos)
    {
        // The equipment's nozzle vector (read with no class test): no element returns 0 with
        // *OutPos untouched.
        std::vector<ExhaustNozzleInfo> const& nozzles =
            static_cast<CEEngine*>(m_Equip)->NozzleInfos();
        if (nozzles.empty())
            return 0;

        // One hardpoint frame shared by the whole loop, starting at identity.
        Transform hpXform;
        TransformSetIdentity(hpXform);

        int count = 0;
        for (std::vector<ExhaustNozzleInfo>::const_iterator cur = nozzles.begin(); cur != nozzles.end();
             ++cur)
        {
            if (!cur->GetHardpointOffsetNS(hpXform))
                continue;
            // World = instance frame of the nozzle's part (no test) * hardpoint.
            Transform const* const instance = DALib::g_Engine->GetInstanceTransform(
                cur->m_ParentInstance);
            if (g_EngineNozzleMath == nullptr)
                g_EngineNozzleMath = Acquire3DMathEngine();
            Transform combined;
            g_EngineNozzleMath->MulTransform(combined, *instance, hpXform);
            Transform const world = combined;

            // The inverse of the host's frame (the Transform get_orientation points into carries
            // the position at +0x24): rotation transposed, position -(M^T * P).
            Transform const& hostFrame =
                reinterpret_cast<Transform const&>(m_Host->GetOrientation());
            Matrix const& hostRotation = hostFrame.rotation;
            Vector hostPos;
            hostPos = hostFrame.translation;
            Vector rotated;
            ShipTransposeRotate(rotated, hostRotation, hostPos); // FUN_00447be0
            Transform inverse;
            for (int row = 0; row < 3; ++row)
            {
                for (int col = 0; col < 3; ++col)
                    inverse.rotation.e[row][col] = hostRotation.e[col][row];
            }
            inverse.translation.x = -rotated.x;
            inverse.translation.y = -rotated.y;
            inverse.translation.z = -rotated.z;

            // Local = Inverse * World; its position is added into *OutPos.
            if (g_EngineNozzleMath == nullptr)
                g_EngineNozzleMath = Acquire3DMathEngine();
            Transform local;
            g_EngineNozzleMath->MulTransform(local, inverse, world);
            Transform const localCopy = local;
            outPos->x = (float)((double)localCopy.translation.x +
                                           (double)outPos->x);
            ++count;
            outPos->y = (float)((double)localCopy.translation.y +
                                           (double)outPos->y);
            outPos->z = (float)((double)localCopy.translation.z +
                                           (double)outPos->z);
        }

        // Retail (00528f50 `fdivr` 1.0 / Count) has no test for 0: with nozzles but none resolved
        // the zero sums are multiplied by +inf and NaN goes on to the sound emitters. The port
        // returns 0 with *OutPos untouched (zero), as for an engine without nozzles above.
        if (count == 0)
            return 0;
        double const inv = 1.0 / (double)count;
        outPos->x = (float)(inv * (double)outPos->x);
        outPos->y = (float)(inv * (double)outPos->y);
        outPos->z = (float)(inv * (double)outPos->z);
        return count;
    }

    // FUN_004291c0 on an emitter's own +0x64 archetype: Start(arch, 0).
    void CliEngineStartEmitter(ISoundSource* emitter)
    {
        emitter->Start(GetClientEquipSoundEmitterArch(emitter), 0);
    }

    // The "restart" idiom: IsActive (+0x14) -> SetStartOffset(0) (+0x64), else Start.
    void CliEngineRestartEmitter(ISoundSource* emitter)
    {
        if (emitter->IsActive())
            emitter->SetStartOffset(0);
        else
            CliEngineStartEmitter(emitter);
    }

    void CCliEngineEquipFX::ReleaseSoundEmitters()
    {
        // FUN_005295d0: +0x38..+0x58 in order, each when set: Stop (+0x60), Release (+8),
        // clear (every slot is also cleared on the null path).
        for (int index = 0; index < ENGINE_SOUND_COUNT; ++index)
        {
            ISoundSource* src = m_SoundEmitters[index];
            if (src == nullptr)
                continue;
            src->Stop();
            src->Release();
            m_SoundEmitters[index] = nullptr;
        }
    }

    void CCliEngineEquipFX::SoundInit()
    {
        // FUN_00528f90 (on the wrapper). No nozzle resolved and the archetype not
        // indestructible (read with no class test) ends here.
        Vector nozzleAvg = {0.0f, 0.0f, 0.0f};
        int const nozzleCount = AvgNozzleLocalPos(&nozzleAvg);
        if (nozzleCount == 0 &&
            !static_cast<Archetype::CEngineArchetype const*>(m_Equip->EquipArch())->m_Indestructible)
        {
            return;
        }
        if (DALib::g_Sound == nullptr)
            return;

        // Identity orientation, the average as the position.
        Transform poseXform;
        TransformSetIdentity(poseXform);
        poseXform.translation = nozzleAvg;

        // The companion (a null equipment gives a null companion that is read anyway): cone
        // angles +0x54 / +0x58 as unsigned ints to float, cone outside volume +0x5c raw.
        Archetype::CCliEngineArchetype const* const comp = static_cast<Archetype::CCliEngineArchetype const*>(
            m_Equip != nullptr ? m_Equip->EquipArch()->m_Companion : nullptr);
        float const coneInner = (float)(long long)comp->m_InsideSoundCone;
        float const coneOuter = (float)(long long)comp->m_OutsideSoundCone;
        float const coneOutsideVol = comp->m_OutsideConeAttenuation;

        // Per cue, in slot order: a found archetype gets an emitter (FUN_00527a70); the slot
        // takes the emitter or null. Every emitter but engine_kill, cruise_disrupt and
        // cruise_backfire gets the cone; the host's index is read per emitter.
        static unsigned char const ENGINE_SOUND_CONE[ENGINE_SOUND_COUNT] = {1, 1, 1, 0, 1, 1, 1, 0, 0};
        for (int index = 0; index < ENGINE_SOUND_COUNT; ++index)
        {
            IDString const* const cue = &(comp->*g_EngineSoundCue[index]);
            ISoundSource* emitter = nullptr;
            if (!cue->IsEmpty())
            {
                Archetype::ISound* const soundArch = LookupClientSoundArch(cue);
                if (soundArch != nullptr)
                    emitter = CreateClientEquipSoundEmitter(soundArch);
            }
            m_SoundEmitters[index] = emitter;
            if (emitter == nullptr)
                continue;
            if (ENGINE_SOUND_CONE[index] != 0)
            {
                SetClientSoundSourceCone(emitter, coneInner, coneOuter);
                SetClientSoundSourceConeOutsideVolume(emitter, coneOutsideVol);
            }
            emitter->SetPose((int)m_Host->GetIndex(),
                             &poseXform);
            emitter->SetLooping(g_EngineSoundLoop[index]);
        }

        // In cruise (no class test) the cruise loop starts, otherwise rumble, character start
        // and character loop.
        if (static_cast<CEEngine*>(m_Equip)->IsCruiseEngaged())
        {
            if (m_SoundEmitters[ENGINE_SOUND_CRUISE_LOOP] != nullptr)
                CliEngineStartEmitter(m_SoundEmitters[ENGINE_SOUND_CRUISE_LOOP]);
            return;
        }
        if (m_SoundEmitters[ENGINE_SOUND_RUMBLE] != nullptr)
            CliEngineStartEmitter(m_SoundEmitters[ENGINE_SOUND_RUMBLE]);
        if (m_SoundEmitters[ENGINE_SOUND_CHARACTER_START] != nullptr)
            CliEngineStartEmitter(m_SoundEmitters[ENGINE_SOUND_CHARACTER_START]);
        if (m_SoundEmitters[ENGINE_SOUND_CHARACTER_LOOP] != nullptr)
            CliEngineStartEmitter(m_SoundEmitters[ENGINE_SOUND_CHARACTER_LOOP]);
    }

    // FUN_005299b0 as FUN_00528980 uses it: insert(end, 1, an empty slot) on the nozzle vector,
    // i.e. push_back. On a reallocation retail copy-constructs the old slots across
    // (FUN_00529ce0: id, AddRef on both effects) and destroys the originals (release both),
    // which leaves every count as it was -- std::vector relocates the plain slots as they are.
    // The new slot is the empty value: both effects null (its id is a stray stack word the
    // caller overwrites; 0 here).
    CliEngineNozzleSlot* CCliEngineEquipFX::PushNozzle()
    {
        CliEngineNozzleSlot empty;
        empty.m_SubObjID = 0;
        empty.m_TrailFX = nullptr;
        empty.m_CruiseFX = nullptr;
        m_Nozzles.m_Slots.push_back(empty);
        return &m_Nozzles.m_Slots.back();
    }

    // The reference store both arms of FUN_00528980 inline: when the effect is not already the slot's, release the old one
    // (clear), store it and AddRef (FUN_004f7a80).
    void CliEngineAssignParticleRef(CParticleEffect*& ref, CParticleEffect* effect)
    {
        if (ref == effect)
            return;
        if (ref != nullptr)
        {
            ref->Release();
            ref = nullptr;
        }
        ref = effect;
        effect->AddRef();
    }

    // FUN_00528980 (on the wrapper): one slot per nozzle whose hardpoint resolves, with a trail
    // and a cruise particle effect.
    void CCliEngineEquipFX::AttachExhaustEffects()
    {
        // A null equipment gives a null companion that is read anyway.
        Archetype::CCliEngineArchetype const* const comp = static_cast<Archetype::CCliEngineArchetype const*>(
            m_Equip != nullptr ? m_Equip->EquipArch()->m_Companion : nullptr);
        EffectArch* trailArch = nullptr;
        EffectArch* cruiseNpcArch = nullptr;
        EffectArch* cruisePlayerArch = nullptr;
        IDString const* const flameID = &comp->m_FlameEffect;
        if (!flameID->IsEmpty())
            trailArch = FindEffectArch(&flameID->m_ID);
        // The player's engine (host id against DAT_00673378) takes +0xa4, every other +0xa0.
        if (m_Host->GetID() != GetPlayerCharacterID())
        {
            IDString const* const trailID = &comp->m_TrailEffect;
            if (!trailID->IsEmpty())
                cruiseNpcArch = FindEffectArch(&trailID->m_ID);
        }
        else
        {
            IDString const* const trailPlayerID = &comp->m_TrailEffectPlayer;
            if (!trailPlayerID->IsEmpty())
                cruisePlayerArch = FindEffectArch(&trailPlayerID->m_ID);
        }
        if (trailArch == nullptr && cruiseNpcArch == nullptr && cruisePlayerArch == nullptr)
            return;

        // One hardpoint frame for the whole loop, starting at identity; the nozzle vector is
        // read with no class test.
        Transform hpXform;
        TransformSetIdentity(hpXform);
        std::vector<ExhaustNozzleInfo> const& nozzles =
            static_cast<CEEngine*>(m_Equip)->NozzleInfos();
        for (std::vector<ExhaustNozzleInfo>::const_iterator cur = nozzles.begin(); cur != nozzles.end();
             ++cur)
        {
            if (!cur->GetHardpointOffsetNS(hpXform))
                continue;

            // An empty slot appended, then it takes the nozzle's +0 word.
            CliEngineNozzleSlot* const slot = PushNozzle();
            slot->m_SubObjID = cur->m_SubObjID;
            Transform const* const local = &hpXform;
            int const part = (int)cur->m_ParentInstance;

            // Trail: a failed allocation leaves null, used anyway; the creation reference is
            // dropped either way.
            if (trailArch != nullptr)
            {
                CParticleEffect* const effect = ParticleEffectCreate();
                effect->Attach(m_Host, part, local);
                if (effect->Start(trailArch) != 0)
                    CliEngineAssignParticleRef(slot->m_TrailFX, effect);
                effect->Release();
            }
            // Cruise: the NPC arch makes the 0x90 cruise effect, the player's arch a plain one.
            EffectArch* cruiseArch = nullptr;
            CParticleEffect* cruise = nullptr;
            if (cruiseNpcArch != nullptr)
            {
                cruise = ParticleEffectCreateCruise();
                cruiseArch = cruiseNpcArch;
            }
            else if (cruisePlayerArch != nullptr)
            {
                cruise = ParticleEffectCreate();
                cruiseArch = cruisePlayerArch;
            }
            if (cruiseArch == nullptr)
                continue;

            cruise->Attach(m_Host, part, local);
            if (cruise->Start(cruiseArch) != 0)
                CliEngineAssignParticleRef(slot->m_CruiseFX, cruise);
            cruise->Release();
        }
    }

    struct CCliTradeLaneEquipFX;

    // One TLR joint channel: an AnimDB::VChannel (vtable PTR_LAB_005db914 = {Tick LAB_00516cd0,
    // GetId LAB_004313f0}) carrying the engine child instance (-1 = none) and the wrapper whose
    // spin angle it drives.
    // Retail size 0xc.
    struct CTradeLaneRingChannel : AnimDB::CVChannel
    {
        // LAB_00516cd0: the owner's spin angle in radians (* DAT_005c77f4) as joint parameter 0
        // of GetId()'s instance. Dt is not read.
        void Tick(float dt) override;
        // LAB_004313f0 (shared with other channel tables).
        int GetID() const override;

        int m_ChildIndex;                         // +0x04
        CCliTradeLaneEquipFX* m_Owner;            // +0x08 set by FUN_00516af0
    };

    // FUN_00516c30 layout 0x34, vtable PTR_FUN_005db904 {notify FUN_00531b20 (the base's),
    // scalar deleting dtor FUN_00516c10 (body FUN_00516bb0), Update LAB_00516ea0}.
    // +0x10 / +0x1c are the two TLR_Left / TLR_Right joint channels.
    // Retail size 0x34.
    struct CCliTradeLaneEquipFX : CCliEquipFXBase
    {
        ~CCliTradeLaneEquipFX() override;
        // LAB_00516ea0.
        bool Update(float dt) override;
        // FUN_00516c30 -- TradeLane 0x800000.
        static CCliTradeLaneEquipFX* Construct(CEquip* equip, CClientGameobj* host);

        float GetSpinAngle() const { return m_SpinAngle; }
        int GetShipsUsingLane() const { return m_ShipsUsingLane; }
        // One ship more / fewer using the lane.
        void AddShipUsingLane() { m_ShipsUsingLane = m_ShipsUsingLane + 1; }
        void RemoveShipUsingLane() { m_ShipsUsingLane = m_ShipsUsingLane - 1; }

    private:
        CTradeLaneRingChannel m_TlrLeft;         // +0x10
        CTradeLaneRingChannel m_TlrRight;         // +0x1c
        float m_SpinAngle;                        // +0x28 degrees, wrapped to (.., 360]
        float m_SpinSpeed;                        // +0x2c degrees/s, starts at CliEQTradeLane +0xac
        // +0x30: ships using the lane -- zeroed by the constructor, stepped +/-1 by the solar's
        // lane switch FUN_00516910; Update
        // spins the rings up while it is 0 and down otherwise.
        int m_ShipsUsingLane;

    public:
        // FUN_00516af0 -- the TLR_Left / TLR_Right joint channels.
        void FindTlrHardpoints();
        // FUN_00516d10 -- the lane and shield effects.
        void AttachLaneEffects();
    };

    // DAT_005c77f4.
    float const TRADE_LANE_DEG_TO_RAD = 0.01745329238474369f;

    void CTradeLaneRingChannel::Tick(float /*Dt*/)
    {
        float const radians = m_Owner->GetSpinAngle() * TRADE_LANE_DEG_TO_RAD;
        int const id = GetID();
        DALib::g_Engine->SetJointParams(id, 0,
                                      &radians);
    }

    int CTradeLaneRingChannel::GetID() const
    {
        return m_ChildIndex;
    }

    // FUN_00516af0 — walk Engine GetRelatedInstance(OwnerRoot, 0, cursor) for TLR_Left/Right.
    void CCliTradeLaneEquipFX::FindTlrHardpoints()
    {
        if (m_Equip == nullptr || DALib::g_Engine == nullptr)
            return;
        CEqObj* owner = m_Equip->GetOwner();
        if (owner == nullptr)
            return;
        InstanceIndex root = owner->GetIndex();
        InstanceIndex child = DALib::g_Engine->GetRelatedInstance(root, 0, -1);
        while (child != 0 && child != INVALID_INSTANCE_INDEX &&
               (ptrdiff_t)child != -1)
        {
            NameKey nameOut = {};
            NameKey* name = DALib::g_Engine->GetInstanceName(&nameOut, child);
            char const* text = "";
            if (name != nullptr && name->name != nullptr)
                text = name->name;
            int const childID = (int)child;
            if (std::strcmp(text, "TLR_Right") == 0)
            {
                m_TlrRight.m_ChildIndex = childID;
                m_TlrRight.m_Owner = this;
                if (m_TlrLeft.m_ChildIndex != -1)
                    return;
            }
            else if (std::strcmp(text, "TLR_Left") == 0)
            {
                m_TlrLeft.m_ChildIndex = childID;
                m_TlrLeft.m_Owner = this;
                if (m_TlrRight.m_ChildIndex != -1)
                    return;
            }
            child = DALib::g_Engine->GetRelatedInstance(root, 0, child);
        }
    }

    // FUN_00516d10. No test of Host, Equip, arch or companion. The lane effect goes on
    // HpRightLane then HpLeftLane (each tried on its own), the shield effect on HpShield01. Every
    // effect is attached to the root index, not the hardpoint handle FindHardpoint_PS wrote
    // (that out value is unused).
    void CCliTradeLaneEquipFX::AttachLaneEffects()
    {
        CClientGameobj* const host = m_Host;
        long const root = host->GetIndex();
        Archetype::CCliTradeLaneArchetype* const comp =
            static_cast<Archetype::CCliTradeLaneArchetype*>(m_Equip->EquipArch()->m_Companion);

        EffectArch* const laneFX = FindEffectArch(&comp->m_RingTube.m_ID);
        if (laneFX != nullptr)
        {
            long hpHandle = 0;
            HardpointInfo hpInfo;
            Transform xform;
            if (FindHardpointPS(root, "HpRightLane", hpHandle, hpInfo))
            {
                xform.rotation = hpInfo.orient;
                xform.translation = hpInfo.position;
                CliCreateEffectOneShot(laneFX, host, (int)root, &xform, nullptr);
            }
            if (FindHardpointPS(root, "HpLeftLane", hpHandle, hpInfo))
            {
                xform.rotation = hpInfo.orient;
                xform.translation = hpInfo.position;
                CliCreateEffectOneShot(laneFX, host, (int)root, &xform, nullptr);
            }
        }

        EffectArch* const shieldFX = FindEffectArch(&comp->m_RingShield.m_ID);
        if (shieldFX == nullptr)
            return;

        long hpHandle = 0;
        HardpointInfo hpInfo;
        if (!FindHardpointPS(root, "HpShield01", hpHandle, hpInfo))
            return;

        Transform xform;
        xform.rotation = hpInfo.orient;
        xform.translation = hpInfo.position;
        CliCreateEffectOneShot(shieldFX, host, (int)root, &xform, nullptr);
    }

    // FUN_0040c690 (the CliEQTradeLane companion's effect AddRef) is Archetype::
    // CliTradeLaneAddEffectRef in CliArch.cpp; its release FUN_0040c7d0 is
    // Archetype::CliTradeLaneReleaseEffectRef.

    CCliShieldGenEquipFX* CliShieldGenEquipFXConstruct(CEquip* equip, CClientGameobj* host)
    {
        // Factory arm: operator new(0x10), null-tested; FUN_0052eb10.
        CCliShieldGenEquipFX* wrapper = new (std::nothrow) CCliShieldGenEquipFX();
        if (wrapper == nullptr)
            return nullptr;
        wrapper->BaseFill(equip, host);
        return wrapper;
    }

    CCliCloakEquipFX* CliCloakEquipFXConstruct(CEquip* equip, CClientGameobj* host)
    {
        // Factory arm: operator new(0x10), null-tested; FUN_00531e80.
        CCliCloakEquipFX* wrapper = new (std::nothrow) CCliCloakEquipFX();
        if (wrapper == nullptr)
            return nullptr;
        wrapper->BaseFill(equip, host);
        return wrapper;
    }

    CCliRepairDroidEquipFX* CCliRepairDroidEquipFX::Construct(CEquip* equip, CClientGameobj* host)
    {
        // Factory arm: operator new(0x20), null-tested; FUN_00532800.
        CCliRepairDroidEquipFX* wrapper = new (std::nothrow) CCliRepairDroidEquipFX();
        if (wrapper == nullptr)
            return nullptr;
        wrapper->BaseFill(equip, host);
        wrapper->m_Companion.m_EffectArch = nullptr;
        wrapper->m_Companion.m_Sound = nullptr;
        wrapper->m_Companion.m_Effect = nullptr;
        wrapper->m_Companion.m_Light = nullptr;
        return wrapper;
    }

    // DAT_00675520 / DAT_0067551c / DAT_00675518, filled by the static initializers
    // LAB_005319d0 / LAB_005319f0 / LAB_00531a10.
    unsigned const REPAIR_DROID_ACTIVATED_ID = CreateID("repair_droid_activated");
    unsigned const REPAIR_DROID_DEACTIVATED_ID = CreateID("repair_droid_deactivated");
    unsigned const REPAIR_DROID_EXHAUSTED_ID = CreateID("repair_droid_exhausted");

    CCliRepairDroidEquipFX::~CCliRepairDroidEquipFX()
    {
        // FUN_005328e0; the base destructor follows.
        m_Companion.Clear();
    }

    void CCliRepairDroidEquipFX::Notify(Event code, void* /*Param*/)
    {
        // LAB_00532980. FUN_00531b20 is never called.
        if (code == EQUIP_ACTIVATING)
        {
            CliEffectCompanionArmStop(&m_Companion);
            m_Companion.Clear();
            // The companion archetype is null without an equipment and read anyway.
            Transform identity;
            TransformSetIdentity(identity);
            Archetype::CCliRepairDroidArchetype const* const comp = static_cast<Archetype::CCliRepairDroidArchetype const*>(
                m_Equip != nullptr ? m_Equip->EquipArch()->m_Companion : nullptr);
            long const index = m_Host->GetIndex();
            CClientGameobj* const owner = m_Host;
            IDString const* const fxID = &comp->m_ActiveEffect;
            if (!fxID->IsEmpty())
            {
                CliCreateEffectOneShot(FindEffectArch(&fxID->m_ID), owner, (int)index,
                                       &identity, &m_Companion);
            }
            if (CliEquipHostIsPlayer(m_Host))
                NNVoiceEnqueue(REPAIR_DROID_ACTIVATED_ID, 0);
            return;
        }
        if (code == EQUIP_DEACTIVATING)
        {
            m_Host->RemoveEffect(&m_Companion);
            if (!CliEquipHostIsPlayer(m_Host))
                return;

            // Hit points above 0 pick "deactivated", else (NaN included) "exhausted".
            if (m_Equip->GetHitPoints() > 0.0f)
                NNVoiceEnqueue(REPAIR_DROID_DEACTIVATED_ID, 0);
            else
                NNVoiceEnqueue(REPAIR_DROID_EXHAUSTED_ID, 0);
            return;
        }
        if (code == EQUIP_DESTROYING)
        {
            // No test of Equip.
            m_Equip->NotifyDisconnecting(this);
            m_Equip = nullptr;
        }
    }

    CCliShieldEquipFX* CCliShieldEquipFX::Construct(CEquip* equip, CClientGameobj* host)
    {
        // Factory arm: operator new(0x18), null-tested; FUN_0052e200. LoadSounds reads the
        // equipment's +0x70 with no cast, as every shield slot does.
        CCliShieldEquipFX* wrapper = new (std::nothrow) CCliShieldEquipFX();
        if (wrapper == nullptr)
            return nullptr;
        wrapper->BaseFill(equip, host);
        wrapper->m_CollapseSound = nullptr;
        wrapper->m_RebuiltSound = nullptr;
        wrapper->LoadSounds();
        return wrapper;
    }

    CCliTractorEquipFX* CCliTractorEquipFX::Construct(CEquip* equip, CClientGameobj* host)
    {
        // Factory arm: operator new(0x38), null-tested; FUN_0052f540.
        CCliTractorEquipFX* wrapper = new (std::nothrow) CCliTractorEquipFX();
        if (wrapper == nullptr)
            return nullptr;
        wrapper->BaseFill(equip, host);
        wrapper->m_BeamCompanion.m_EffectArch = nullptr;
        wrapper->m_OperatingCompanion.m_EffectArch = nullptr;
        wrapper->m_BeamCompanion.m_Sound = nullptr;
        wrapper->m_OperatingCompanion.m_Sound = nullptr;
        wrapper->m_BeamCompanion.m_Effect = nullptr;
        wrapper->m_OperatingCompanion.m_Effect = nullptr;
        wrapper->m_BeamCompanion.m_Light = nullptr;
        wrapper->m_OperatingCompanion.m_Light = nullptr;
        wrapper->m_OperatingEffect = nullptr;
        wrapper->m_CompleteSound = nullptr;

        // Each use re-reads the companion archetype (null without an equipment), and the
        // +0x58 / +0x5c address is taken either way.
        Archetype::CCliTractorArchetype const* const comp = static_cast<Archetype::CCliTractorArchetype const*>(
            wrapper->GetEquip() != nullptr ? wrapper->GetEquip()->EquipArch()->m_Companion : nullptr);
        IDString const* const operating = &comp->m_OperatingEffect;
        if (!operating->IsEmpty())
        {
            wrapper->m_OperatingEffect = FindEffectArch(&operating->m_ID);
            wrapper->m_OperatingEffect->AddRef(1);
        }
        // tractor_complete_snd, acquired with no test of the lookup.
        IDString const* const complete = &comp->m_CompleteSound;
        if (!complete->IsEmpty())
        {
            wrapper->m_CompleteSound = LookupClientSoundArch(complete);
            wrapper->m_CompleteSound->Acquire();
        }
        return wrapper;
    }

    // DAT_00675498 / DAT_00675494, filled by the static initializers LAB_0052f500 /
    // LAB_0052f520.
    unsigned const TRACTOR_FAILURE_VOICE_ID = CreateID("nnv_tractor_failure");
    unsigned const TARGET_OUT_OF_RANGE_VOICE_ID = CreateID("target_out_of_range");

    CCliTractorEquipFX::~CCliTractorEquipFX()
    {
        // FUN_0052f660.
        if (m_OperatingEffect != nullptr)
            m_OperatingEffect->Release();
        // Not cleared.
        if (m_CompleteSound != nullptr)
            m_CompleteSound->Release();
        // The two companions in reverse member order.
        m_OperatingCompanion.Clear();
        m_BeamCompanion.Clear();
        // The base destructor FUN_00531af0 follows.
    }

    unsigned char CCliTractorEquipFX::StartBeam()
    {
        // FUN_0052fa10. A failed allocation leaves null, used anyway.
        CCliTractorBeam* const beam = CliTractorBeamCreate();
        unsigned char const ok = beam->Init(this);
        if (ok != 0)
        {
            // A local companion {0, 0, beam, 0} (its copy takes a reference) into the host's
            // list, then destroyed.
            void* local[4] = {nullptr, nullptr, beam, nullptr};
            if (beam != nullptr)
                beam->AddRef();
            m_Host->InsertEffect(local);
            if (local[2] != nullptr)
                static_cast<CEffectBase*>(local[2])->Release();

            // A second local {0, 0, beam, 0} assigned into +0x10 (the old contents released),
            // then the local released.
            if (beam != nullptr)
                beam->AddRef();
            m_BeamCompanion.Clear();
            m_BeamCompanion.m_Effect = beam;
            if (beam != nullptr)
                beam->AddRef();
            m_BeamCompanion.m_Sound = nullptr;
            m_BeamCompanion.m_Light = nullptr;
            if (beam != nullptr)
                beam->Release();
        }
        // The allocation's own reference, no test.
        beam->Release();
        return ok;
    }

    void CCliTractorEquipFX::DropLoot(unsigned lootID, int units)
    {
        // FUN_0052f9a0.
        if (m_Equip == nullptr || m_Equip->IsDestroyed())
            return;
        // No cast check.
        CETractor* const tractor = static_cast<CETractor*>(m_Equip);
        TractorArm const* const arm = tractor->GetTractorArm(lootID);
        if (arm == nullptr)
            return;
        // Loot with units left (signed) stays on the arm.
        CLoot const* const loot = arm->GetTarget();
        if (loot != nullptr && (int)loot->GetUnits() - units > 0)
            return;
        // The player's host (a pointer compare), or any host outside single player.
        if (static_cast<IObjRW*>(m_Host) != GetPlayerObjRW() && SinglePlayer())
            return;
        tractor->RemoveTarget(lootID);
    }

    void CCliTractorEquipFX::Notify(Event code, void* param)
    {
        // LAB_0052f740: every arm ends in the base notify with both arguments.
        switch (code)
        {
        case EQUIP_DESTROYING:
            m_Host->RemoveEffect(&m_BeamCompanion);
            m_Host->RemoveEffect(&m_OperatingCompanion);
            break;
        case EQUIP_ACTIVATING:
            StartBeam();
            if (m_OperatingEffect != nullptr)
            {
                Transform identity;
                TransformSetIdentity(identity);
                long const index = m_Host->GetIndex();
                CliCreateEffectOneShot(m_OperatingEffect, m_Host, (int)index, &identity,
                                       &m_OperatingCompanion);
            }
            break;
        case EQUIP_DEACTIVATING:
        {
            // The complete sound at the tractor's source (no cast), positional (the key's upper
            // flag bits are stack garbage in retail, zero here); no test of the archetype.
            Vector const source = static_cast<CETractor*>(m_Equip)->GetSourcePos();
            SoundPlayKey key = {};
            key.flags = 2;
            key.position = source;
            PlayClientSoundArch(m_CompleteSound, &key, nullptr, 0);
            m_Host->RemoveEffect(&m_BeamCompanion);
            m_Host->RemoveEffect(&m_OperatingCompanion);
            break;
        }
        case TRACTOR_TARGET_REJECTED:
        {
            // The player's host with no arm active: out of range -> "target_out_of_range",
            // cargo full .. ammo full -> "nnv_tractor_failure".
            CETractor* const tractor = static_cast<CETractor*>(m_Equip);
            if (static_cast<IObjRW*>(m_Host) != GetPlayerObjRW())
                break;
            if (tractor->CountActiveArms() != 0)
                break;
            int const failure = *static_cast<int const*>(param);
            if (failure == TRACTOR_OUT_OF_RANGE)
                NNVoiceEnqueue(TARGET_OUT_OF_RANGE_VOICE_ID, 0);
            else if (failure > TRACTOR_OUT_OF_RANGE && failure <= TRACTOR_AMMO_FULL)
                NNVoiceEnqueue(TRACTOR_FAILURE_VOICE_ID, 0);
            break;
        }
        case TRACTOR_ARM_FAILED:
        {
            // The same with exactly one arm active and the arm's own error code (Param is the
            // TractorArm).
            CETractor* const tractor = static_cast<CETractor*>(m_Equip);
            if (static_cast<IObjRW*>(m_Host) != GetPlayerObjRW())
                break;
            if (tractor->CountActiveArms() != 1)
                break;
            int const failure = (int)static_cast<TractorArm const*>(param)->m_ErrorCode;
            if (failure == TRACTOR_OUT_OF_RANGE)
                NNVoiceEnqueue(TARGET_OUT_OF_RANGE_VOICE_ID, 0);
            else if (failure > TRACTOR_OUT_OF_RANGE && failure <= TRACTOR_AMMO_FULL)
                NNVoiceEnqueue(TRACTOR_FAILURE_VOICE_ID, 0);
            break;
        }
        default:
            break;
        }
        CClientEquip::Notify(code, param);
    }

    CCliThrusterEquipFX* CliThrusterEquipFXConstruct(CEquip* equip, CClientGameobj* host)
    {
        // Factory arm: operator new(0x20), null-tested; FUN_0052ec40.
        CCliThrusterEquipFX* wrapper = new (std::nothrow) CCliThrusterEquipFX();
        if (wrapper == nullptr)
            return nullptr;
        wrapper->BaseFill(equip, host);
        wrapper->m_Companion.m_EffectArch = nullptr;
        wrapper->m_Companion.m_Sound = nullptr;
        wrapper->m_Companion.m_Effect = nullptr;
        wrapper->m_Companion.m_Light = nullptr;

        // The companion archetype, no tests; hp_particles (+0x58) is a char pointer.
        Archetype::CCliEQThrusterArchetype const* const comp =
            static_cast<Archetype::CCliEQThrusterArchetype const*>(equip->EquipArch()->m_Companion);
        char const* const hpName = comp->m_HPParticles.m_Value;
        if (hpName[0] == '\0')
            return wrapper;
        IDString const* const particles = &comp->m_Particles;
        if (particles->IsEmpty())
            return wrapper;
        // No cast check.
        long const root = static_cast<CAttachedEquip*>(equip)->GetRootIndex();
        long hpHandle;
        HardpointInfo hpInfo;
        if (!FindHardpointPS(root, hpName, hpHandle, hpInfo))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Thruster hardpoint not found: %s\n",
                  "E:\\FL\\Scratch\\Source\\Client\\Space\\CliThruster.cpp", 0x2c, hpName);
            return wrapper;
        }
        Transform xform;
        xform.rotation = hpInfo.orient;
        xform.translation = hpInfo.position;
        // Particles tested again (retail).
        if (particles->IsEmpty())
            return wrapper;
        // The hardpoint handle is passed as the part index.
        CliCreateEffectOneShot(FindEffectArch(&particles->m_ID), host, (int)hpHandle,
                               &xform, &wrapper->m_Companion);
        return wrapper;
    }

    // DAT_00675480, filled by the static initializer LAB_0052ef90.
    unsigned const THRUSTER_DESTROYED_ID = CreateID("thruster_destroyed");

    CCliThrusterEquipFX::~CCliThrusterEquipFX()
    {
        // FUN_0052edc0; the base destructor FUN_00531af0 follows.
        m_Companion.Clear();
    }

    void CCliThrusterEquipFX::Notify(Event code, void* param)
    {
        // FUN_0052ee40: every arm ends in the base notify with both arguments.
        switch (code)
        {
        case EQUIP_DESTROYING:
            if (CliEquipHostIsLivePlayer(m_Host, CObject::CLASS_SHIP))
                NNVoiceEnqueue(THRUSTER_DESTROYED_ID, 0);
            m_Host->RemoveEffect(&m_Companion);
            break;
        case EQUIP_ACTIVATING:
        case EQUIP_DEACTIVATING:
        {
            CEffectBase* const effect = m_Companion.m_Effect;
            if (effect != nullptr)
            {
                effect->SetIntensity(code == EQUIP_ACTIVATING ? 1.0f : 0.0f);
            }
            break;
        }
        case NOT_ENOUGH_POWER:
        {
            // The host object's owner (a non-CSimple counts as the local player, DAT_00673344);
            // the local player's thrusters are switched off.
            CObject* const obj = m_Host->GetObject();
            unsigned const owner =
                (obj != nullptr && IsObjectClass(obj, CObject::CLASS_SIMPLE))
                    ? static_cast<CSimple const*>(obj)->GetOwnerPlayer()
                    : GetPlayerConnectionID();
            if (owner == GetPlayerConnectionID())
                static_cast<IObjAffect*>(m_Host)->ToggleThrusters(
                    false, (int)GetPlayerConnectionID());
            break;
        }
        default:
            // 0xd, 0xe and everything out of range: the base only.
            break;
        }
        CClientEquip::Notify(code, param);
    }

    CCliAttachedFXEquipFX::CCliAttachedFXEquipFX(CEquip* equipParam, CClientGameobj* hostParam)
    {
        // FUN_00532210, with the base (FUN_00531a30) inlined.
        BaseFill(equipParam, hostParam);

        m_Companion.m_EffectArch = nullptr;
        m_Companion.m_Sound = nullptr;
        m_Companion.m_Effect = nullptr;
        m_Companion.m_Light = nullptr;

        // The CliEQAttachedFX is null without an equipment -- retail then reads +0x54 off null.
        Archetype::ICliObj* const comp = (m_Equip != nullptr) ? m_Equip->EquipArch()->m_Companion : nullptr;
        if (static_cast<Archetype::CCliEQAttachedFXArchetype const*>(comp)->m_Particles.IsEmpty())
            return;

        // GetHardPointInfo's result is not tested.
        CExternalEquip const* const external = static_cast<CExternalEquip const*>(m_Equip);
        HardpointInfo hardpoint;
        external->GetHardPointInfo(hardpoint);
        Transform local;
        local.rotation = hardpoint.orient;
        local.translation = hardpoint.position;

        // The companion read again, and a second IsEmpty on the same "particles".
        Archetype::ICliObj* const comp2 = (m_Equip != nullptr) ? m_Equip->EquipArch()->m_Companion : nullptr;
        long const part = external->GetParentConnector(false);
        Archetype::CCliEQAttachedFXArchetype const* const view =
            static_cast<Archetype::CCliEQAttachedFXArchetype const*>(comp2);
        if (view->m_Particles.IsEmpty())
            return;

        CliCreateEffectOneShot(FindEffectArch(&view->m_Particles.m_ID), m_Host, (int)part,
                               &local, &m_Companion);
    }

    CCliAttachedFXEquipFX::~CCliAttachedFXEquipFX()
    {
        // FUN_005323c0 (shared with the light wrapper): the companion's destructor, then the
        // inlined base destructor (~CClientEquip).
        m_Companion.Clear();
    }

    void CCliAttachedFXEquipFX::Notify(Event code, void* /*Param*/)
    {
        // LAB_00532460: code 0xa only.
        if (code == EQUIP_DESTROYING)
        {
            m_Host->RemoveEffect(&m_Companion);
            m_Equip->NotifyDisconnecting(this);
            m_Equip = nullptr;
        }
    }

    bool CCliAttachedFXEquipFX::Update(float /*Dt*/)
    {
        // FUN_00532490. A live equipment with a particle whose CliEQAttachedFX has use_throttle,
        // on a ship host: the particle's intensity follows CShip::Throttle (+0x29c).
        if (m_Equip != nullptr && !m_Equip->IsDestroyed() && m_Companion.m_Effect != nullptr)
        {
            Archetype::ICliObj* const comp = (m_Equip != nullptr) ? m_Equip->EquipArch()->m_Companion : nullptr;
            if (static_cast<Archetype::CCliEQAttachedFXArchetype const*>(comp)->m_UseThrottle && m_Host != nullptr &&
                m_Host->GetObject() != nullptr &&
                IsObjectClass(m_Host->GetObject(), CObject::CLASS_SHIP))
            {
                CShip const* const ship = static_cast<CShip const*>(m_Host->GetObject());
                CEffectBase* const effect = m_Companion.m_Effect;
                effect->SetIntensity(ship->GetThrottle());
            }
        }
        return m_Equip != nullptr;
    }

    CCliAttachedFXEquipFX* CliAttachedFXEquipFXConstruct(CEquip* equip, CClientGameobj* host)
    {
        // The factory's attached-FX arm (FUN_00533160): operator new(0x20), FUN_00532210.
        return new CCliAttachedFXEquipFX(equip, host);
    }

    CCliInternalFXEquipFX* CCliInternalFXEquipFX::Construct(CEquip* equip, CClientGameobj* host)
    {
        // FUN_00532530, with the base (FUN_00531a30) inlined.
        CCliInternalFXEquipFX* wrapper = new (std::nothrow) CCliInternalFXEquipFX();
        if (wrapper == nullptr)
            return nullptr;
        wrapper->BaseFill(equip, host);
        wrapper->m_Voice = nullptr;

        // A null equipment gives a null companion, read anyway.
        Archetype::CCliInternalFXArchetype const* const comp = static_cast<Archetype::CCliInternalFXArchetype const*>(
            wrapper->GetEquip() != nullptr ? wrapper->GetEquip()->EquipArch()->m_Companion : nullptr);
        IDString const* const soundID = &comp->m_UseSound;
        if (soundID->IsEmpty())
            return wrapper;
        Archetype::ISound* const soundArch = LookupClientSoundArch(soundID);
        if (soundArch == nullptr)
            return wrapper;

        // A Source3D; a failed allocation stores null and is used anyway.
        ISoundSource* const voice = CreateClientSoundSource3D();
        wrapper->m_Voice = voice;
        voice->SetLooping(1);
        Transform identityXform;
        TransformSetIdentity(identityXform);
        voice->SetPose((int)host->GetIndex(),
                       &identityXform);
        voice->Start(soundArch, 0);
        return wrapper;
    }

    CCliEngineEquipFX::CCliEngineEquipFX(CEquip* inEquip, CClientGameobj* inHost)
    {
        // FUN_00527b80. Its EH states unwind the nozzle vector and then the base, as a real
        // constructor does.
        CCliEngineEquipFX* const wrapper = this;
        wrapper->BaseFill(inEquip, inHost);
        // Retail copies a stray stack byte into the nozzle vector's allocator byte (+0x10);
        // nothing reads it.
        wrapper->m_FXThrottle = 0.0f;
        wrapper->m_ThrottleSteadyTime = 0.0f;
        wrapper->m_CruiseTime = 0.0f;
        wrapper->m_AttenMod = 0.0f;
        wrapper->m_CruiseSpeed = 0.0f;
        wrapper->m_CruiseState = CRUISE_STATE_OFF;
        for (int i = 0; i < ENGINE_SOUND_COUNT; ++i)
            wrapper->m_SoundEmitters[i] = nullptr;
        wrapper->m_TrailEffect = nullptr;

        // The host's CShip (null otherwise -- get_speed is called on it regardless).
        CShip* ship = nullptr;
        if (wrapper->m_Host != nullptr && wrapper->m_Host->GetObject() != nullptr &&
            IsObjectClass(wrapper->m_Host->GetObject(), CObject::CLASS_SHIP))
        {
            ship = static_cast<CShip*>(wrapper->m_Host->GetObject());
        }
        wrapper->m_CruiseSpeed = ship->GetSpeed(1.0f, THRUST_EQUIP_ENGINE);
        // With game option 0x2d ("[AUDIO]") at 2, the thruster speed replaces it.
        if (GetGameOption(GAME_OPT_AUDIO_GROUP) == 2)
        {
            CShip* thrusterShip = nullptr;
            if (wrapper->m_Host != nullptr && wrapper->m_Host->GetObject() != nullptr &&
                IsObjectClass(wrapper->m_Host->GetObject(), CObject::CLASS_SHIP))
            {
                thrusterShip = static_cast<CShip*>(wrapper->m_Host->GetObject());
            }
            wrapper->m_CruiseSpeed = thrusterShip->GetSpeed(1.0f, THRUST_EQUIP_THRUSTER);
        }

        // The companion's +0xa8 (a null equipment gives a null companion, read anyway); the
        // found arch is referenced with no null test.
        Archetype::CCliEngineArchetype const* const comp = static_cast<Archetype::CCliEngineArchetype const*>(
            wrapper->m_Equip != nullptr ? wrapper->m_Equip->EquipArch()->m_Companion : nullptr);
        IDString const* const cruiseDisruptID = &comp->m_CruiseDisruptEffect;
        if (!cruiseDisruptID->IsEmpty())
        {
            wrapper->m_TrailEffect = FindEffectArch(&cruiseDisruptID->m_ID);
            wrapper->m_TrailEffect->AddRef(0);
        }

        wrapper->AttachExhaustEffects();
        wrapper->SoundInit();
    }

    CCliEngineEquipFX* CliEngineEquipFXConstruct(CEquip* equip, CClientGameobj* host)
    {
        // operator new(0x60) (null on failure, tested), then FUN_00527b80.
        return new (std::nothrow) CCliEngineEquipFX(equip, host);
    }

    CCliTradeLaneEquipFX* CCliTradeLaneEquipFX::Construct(CEquip* equip, CClientGameobj* host)
    {
        // FUN_00516c30 — TradeLane 0x800000. Wires FUN_00516af0 / FUN_00516d10 / FUN_0040c690.
        CCliTradeLaneEquipFX* wrapper = new (std::nothrow) CCliTradeLaneEquipFX();
        if (wrapper == nullptr)
            return nullptr;
        wrapper->BaseFill(equip, host);
        // The speed starts at CliEQTradeLane +0xac (spin_max), read with no test. The channels'
        // owners are left for FUN_00516af0.
        wrapper->m_TlrLeft.m_Owner = nullptr;
        wrapper->m_TlrRight.m_Owner = nullptr;
        wrapper->m_SpinSpeed = 0.0f;
        wrapper->m_SpinAngle = 0.0f;
        wrapper->m_ShipsUsingLane = 0;
        wrapper->m_TlrLeft.m_ChildIndex = -1;
        wrapper->m_TlrRight.m_ChildIndex = -1;
        wrapper->m_SpinSpeed = static_cast<Archetype::CCliTradeLaneArchetype const*>(equip->EquipArch()->m_Companion)->m_SpinMax;
        wrapper->FindTlrHardpoints();
        wrapper->AttachLaneEffects();
        // FUN_0040c690 on the companion, no test.
        Archetype::CliTradeLaneAddEffectRef(equip->EquipArch()->m_Companion);
        return wrapper;
    }

    // DAT_005ca23c.
    float const TRADE_LANE_FULL_TURN = 360.0f;

    bool CCliTradeLaneEquipFX::Update(float dt)
    {
        // LAB_00516ea0. Nothing without the TRADE_LANES option.
        if (GetGameOption(GAME_OPT_TRADE_LANES) == 0)
            return true;

        // The companion is read with no test. No ship on the lane: speed up, capped at
        // spin_max; otherwise slow down, floored at 0 (NaN skips either clamp). The compare
        // is on the unrounded value.
        Archetype::CCliTradeLaneArchetype const* const comp =
            static_cast<Archetype::CCliTradeLaneArchetype const*>(m_Equip->EquipArch()->m_Companion);
        float const spinAccel = comp->m_SpinAccel;
        float const spinMax = comp->m_SpinMax;
        double const step = (double)spinAccel * (double)dt;
        if (m_ShipsUsingLane == 0)
        {
            double const speed = (double)m_SpinSpeed + step;
            m_SpinSpeed = (float)speed;
            if (speed > (double)spinMax)
                m_SpinSpeed = spinMax;
        }
        else
        {
            double const speed = (double)m_SpinSpeed - step;
            m_SpinSpeed = (float)speed;
            if (speed < 0.0)
                m_SpinSpeed = 0.0f;
        }

        // Wrapped by repeated subtraction on the unrounded value, stored once at the end.
        double angle = (double)dt * (double)m_SpinSpeed +
                       (double)m_SpinAngle;
        m_SpinAngle = (float)angle;
        if (angle > (double)TRADE_LANE_FULL_TURN)
        {
            do
            {
                angle = angle - (double)TRADE_LANE_FULL_TURN;
            } while (angle > (double)TRADE_LANE_FULL_TURN);
            m_SpinAngle = (float)angle;
        }

        // Each bound joint channel is registered for this frame.
        if (m_TlrLeft.m_ChildIndex != -1)
            AnimDB::Add(&m_TlrLeft);
        if (m_TlrRight.m_ChildIndex != -1)
            AnimDB::Add(&m_TlrRight);
        return true;
    }

    // The derived destructors that carry work of their own; ~CClientEquip (FUN_00531af0) runs
    // after each and releases the separation explosion (FUN_00536170).
    CCliInternalFXEquipFX::~CCliInternalFXEquipFX()
    {
        // FUN_00532740; then the inlined base destructor (~CClientEquip).
        if (m_Voice != nullptr)
        {
            m_Voice->Stop();
            m_Voice->Release();
            m_Voice = nullptr;
        }
    }

    void CCliInternalFXEquipFX::Notify(Event code, void* /*Param*/)
    {
        // LAB_005327d0: code 0xa only; no test of the equipment. The base FUN_00531b20 is not
        // called (its body is what the tail repeats).
        if (code != EQUIP_DESTROYING)
            return;

        if (m_Voice != nullptr)
            m_Voice->Stop();
        m_Equip->NotifyDisconnecting(this);
        m_Equip = nullptr;
    }

    // DAT_006753e8, filled by the static initializer LAB_005298a0.
    unsigned const ENGINE_DESTROYED_ID = CreateID("engine_destroyed");

    // FUN_005298c0 (on the reference).
    void CliEngineReleaseParticleRef(CParticleEffect*& ref)
    {
        if (ref != nullptr)
        {
            ref->Release();
            ref = nullptr;
        }
    }

    // FUN_00528d00: the nozzle slot's destructor body -- the cruise reference (+8), then the
    // trail reference (+4), each through the FUN_005298c0 body. Not a C++ destructor: the
    // std::vector relocates the slots bitwise.
    void CliEngineNozzleSlot::Destruct()
    {
        CliEngineReleaseParticleRef(m_CruiseFX);
        CliEngineReleaseParticleRef(m_TrailFX);
    }

    // FUN_00529920 (on the vector at +0x10): erase(begin, end). The copy-down loop
    // over [end, end) moves nothing, so what is left is the element destructor on every slot
    // and End = Begin.
    void CCliEngineEquipFX::ClearNozzles()
    {
        CliEngineNozzleVector& vec = m_Nozzles;
        for (CliEngineNozzleSlot* slot = vec.First(); slot != vec.Last(); ++slot)
            slot->Destruct();
        vec.m_Slots.clear();
    }

    CliEngineNozzleVector::~CliEngineNozzleVector()
    {
        // FUN_005298e0 (also the inlined tail of FUN_00527d10): every slot destroyed; the buffer
        // itself goes with the std::vector member.
        for (CliEngineNozzleSlot* slot = First(); slot != Last(); ++slot)
            slot->Destruct();
    }

    // FUN_005288a0: notify 0xb passes 0, 0xc passes 1.
    void CCliEngineEquipFX::SetActiveSounds(unsigned char deactivating)
    {
        ISoundSource** const snd = m_SoundEmitters;
        if (deactivating != 0)
        {
            // Stop rumble, character loop and character start.
            if (snd[ENGINE_SOUND_RUMBLE] != nullptr)
                snd[ENGINE_SOUND_RUMBLE]->Stop();
            if (snd[ENGINE_SOUND_CHARACTER_LOOP] != nullptr)
                snd[ENGINE_SOUND_CHARACTER_LOOP]->Stop();
            if (snd[ENGINE_SOUND_CHARACTER_START] != nullptr)
                snd[ENGINE_SOUND_CHARACTER_START]->Stop();
            // A cruise stop sound still playing ends here; otherwise the kill sound restarts.
            if (snd[ENGINE_SOUND_CRUISE_STOP] != nullptr && snd[ENGINE_SOUND_CRUISE_STOP]->IsActive())
                return;
            if (snd[ENGINE_SOUND_KILL] == nullptr)
                return;
            CliEngineRestartEmitter(snd[ENGINE_SOUND_KILL]);
            return;
        }
        // Stop the kill sound, start rumble and character loop (no IsActive test), restart
        // the character start sound.
        if (snd[ENGINE_SOUND_KILL] != nullptr)
            snd[ENGINE_SOUND_KILL]->Stop();
        if (snd[ENGINE_SOUND_RUMBLE] != nullptr)
            CliEngineStartEmitter(snd[ENGINE_SOUND_RUMBLE]);
        if (snd[ENGINE_SOUND_CHARACTER_LOOP] != nullptr)
            CliEngineStartEmitter(snd[ENGINE_SOUND_CHARACTER_LOOP]);
        if (snd[ENGINE_SOUND_CHARACTER_START] == nullptr)
            return;
        CliEngineRestartEmitter(snd[ENGINE_SOUND_CHARACTER_START]);
    }

    // FUN_00528560: notify 0xe, the new cruise state. The old one is +0x34.
    void CCliEngineEquipFX::SetCruiseState(CruiseState state)
    {
        ISoundSource** const snd = m_SoundEmitters;
        // A value outside the enum takes the common tail.
        switch (state)
        {
        case CRUISE_STATE_OFF:
        {
            // Only from charged or charging; anything else is the common tail.
            CruiseState const old = m_CruiseState;
            if (old != CRUISE_STATE_CHARGED && old != CRUISE_STATE_CHARGING)
                break;
            if (old == CRUISE_STATE_CHARGED)
            {
                // Cruise stop restarted, cruise loop stopped.
                if (snd[ENGINE_SOUND_CRUISE_STOP] != nullptr)
                    CliEngineRestartEmitter(snd[ENGINE_SOUND_CRUISE_STOP]);
                if (snd[ENGINE_SOUND_CRUISE_LOOP] != nullptr)
                    snd[ENGINE_SOUND_CRUISE_LOOP]->Stop();
            }
            else
            {
                if (snd[ENGINE_SOUND_CRUISE_START] != nullptr)
                    snd[ENGINE_SOUND_CRUISE_START]->Stop();
            }
            // Rumble and character loop started when idle.
            if (snd[ENGINE_SOUND_RUMBLE] != nullptr && !snd[ENGINE_SOUND_RUMBLE]->IsActive())
                CliEngineStartEmitter(snd[ENGINE_SOUND_RUMBLE]);
            if (snd[ENGINE_SOUND_CHARACTER_LOOP] != nullptr && !snd[ENGINE_SOUND_CHARACTER_LOOP]->IsActive())
                CliEngineStartEmitter(snd[ENGINE_SOUND_CHARACTER_LOOP]);
            break;
        }
        case CRUISE_STATE_DISRUPTED:
        {
            if (m_CruiseState == CRUISE_STATE_CHARGED)
            {
                // Cruise loop stopped, disrupt restarted.
                if (snd[ENGINE_SOUND_CRUISE_LOOP] != nullptr)
                    snd[ENGINE_SOUND_CRUISE_LOOP]->Stop();
                if (snd[ENGINE_SOUND_CRUISE_DISRUPT] != nullptr)
                    CliEngineRestartEmitter(snd[ENGINE_SOUND_CRUISE_DISRUPT]);
            }
            else
            {
                // Cruise start stopped, backfire restarted.
                if (snd[ENGINE_SOUND_CRUISE_START] != nullptr)
                    snd[ENGINE_SOUND_CRUISE_START]->Stop();
                if (snd[ENGINE_SOUND_CRUISE_BACKFIRE] != nullptr)
                    CliEngineRestartEmitter(snd[ENGINE_SOUND_CRUISE_BACKFIRE]);
            }
            if (snd[ENGINE_SOUND_RUMBLE] != nullptr && !snd[ENGINE_SOUND_RUMBLE]->IsActive())
                CliEngineStartEmitter(snd[ENGINE_SOUND_RUMBLE]);
            if (snd[ENGINE_SOUND_CHARACTER_LOOP] != nullptr && !snd[ENGINE_SOUND_CHARACTER_LOOP]->IsActive())
                CliEngineStartEmitter(snd[ENGINE_SOUND_CHARACTER_LOOP]);
            // With a backfire effect, one one-shot per nozzle whose hardpoint resolves (one
            // frame shared by the loop), no companion. The nozzle vector is read without a
            // class test.
            if (m_TrailEffect == nullptr)
                break;
            Transform xform;
            TransformSetIdentity(xform);
            std::vector<ExhaustNozzleInfo> const& nozzles =
                static_cast<CEEngine*>(m_Equip)->NozzleInfos();
            for (std::vector<ExhaustNozzleInfo>::const_iterator cur = nozzles.begin();
                 cur != nozzles.end(); ++cur)
            {
                if (cur->GetHardpointOffsetNS(xform))
                {
                    CliCreateEffectOneShot(m_TrailEffect, m_Host,
                                           (int)cur->m_ParentInstance,
                                           &xform, nullptr);
                }
            }
            break;
        }
        case CRUISE_STATE_CHARGING:
            // Stop rumble, character start, character loop and kill; restart cruise start.
            if (snd[ENGINE_SOUND_RUMBLE] != nullptr)
                snd[ENGINE_SOUND_RUMBLE]->Stop();
            if (snd[ENGINE_SOUND_CHARACTER_START] != nullptr)
                snd[ENGINE_SOUND_CHARACTER_START]->Stop();
            if (snd[ENGINE_SOUND_CHARACTER_LOOP] != nullptr)
                snd[ENGINE_SOUND_CHARACTER_LOOP]->Stop();
            if (snd[ENGINE_SOUND_KILL] != nullptr)
                snd[ENGINE_SOUND_KILL]->Stop();
            if (snd[ENGINE_SOUND_CRUISE_START] != nullptr)
                CliEngineRestartEmitter(snd[ENGINE_SOUND_CRUISE_START]);
            break;
        case CRUISE_STATE_CHARGED:
            // The same four stops, the cruise loop started with no IsActive test. Only the state
            // is stored: this arm returns without resetting m_CruiseTime.
            if (snd[ENGINE_SOUND_RUMBLE] != nullptr)
                snd[ENGINE_SOUND_RUMBLE]->Stop();
            if (snd[ENGINE_SOUND_CHARACTER_START] != nullptr)
                snd[ENGINE_SOUND_CHARACTER_START]->Stop();
            if (snd[ENGINE_SOUND_CHARACTER_LOOP] != nullptr)
                snd[ENGINE_SOUND_CHARACTER_LOOP]->Stop();
            if (snd[ENGINE_SOUND_KILL] != nullptr)
                snd[ENGINE_SOUND_KILL]->Stop();
            if (snd[ENGINE_SOUND_CRUISE_LOOP] != nullptr)
                CliEngineStartEmitter(snd[ENGINE_SOUND_CRUISE_LOOP]);
            m_CruiseState = state;
            return;
        default:
            break;
        }
        // The common tail.
        m_CruiseTime = 0.0f;
        m_CruiseState = state;
    }

    // FUN_005296d0: notify 0xd, after a nozzle's effects went. Re-seats every emitter on the
    // average of the nozzles that are left (FUN_00528d70), and drops all of them when none
    // is left and the engine is not indestructible (archetype +0x84, read without a test).
    void CCliEngineEquipFX::RepositionSounds()
    {
        Vector avg = {0.0f, 0.0f, 0.0f};
        int const count = AvgNozzleLocalPos(&avg);
        if (count == 0 &&
            !static_cast<Archetype::CEngineArchetype const*>(m_Equip->EquipArch())->m_Indestructible)
        {
            ReleaseSoundEmitters();
        }
        // Retail goes on after the release; every emitter is null by then.
        Transform pose;
        TransformSetIdentity(pose);
        pose.translation = avg;
        // The host's index is read per emitter.
        for (int index = 0; index < ENGINE_SOUND_COUNT; ++index)
        {
            ISoundSource* const emitter = m_SoundEmitters[index];
            if (emitter != nullptr)
            {
                emitter->SetPose((int)m_Host->GetIndex(),
                                 &pose);
            }
        }
    }

    void CCliEngineEquipFX::Notify(Event code, void* param)
    {
        // FUN_00527e70: codes 0xa..0xe, then the base notify with both arguments on every path.
        switch (code)
        {
        case EQUIP_DESTROYING:
        {
            // Per nozzle, both effects killed and released.
            for (CliEngineNozzleSlot* slot = m_Nozzles.First(); slot != m_Nozzles.Last(); ++slot)
            {
                if (slot->m_TrailFX != nullptr)
                {
                    slot->m_TrailFX->Kill();
                    if (slot->m_TrailFX != nullptr)
                    {
                        slot->m_TrailFX->Release();
                        slot->m_TrailFX = nullptr;
                    }
                }
                if (slot->m_CruiseFX != nullptr)
                {
                    slot->m_CruiseFX->Kill();
                    CliEngineReleaseParticleRef(slot->m_CruiseFX);
                }
            }
            ClearNozzles();
            ReleaseSoundEmitters();
            if (CliEquipHostIsLivePlayer(m_Host, CObject::CLASS_SHIP))
                NNVoiceEnqueue(ENGINE_DESTROYED_ID, 0);
            break;
        }
        case EQUIP_ACTIVATING:
            SetActiveSounds(0);
            break;
        case EQUIP_DEACTIVATING:
            SetActiveSounds(1);
            break;
        case ARCH_GROUP_DESTROYED:
        {
            // The slots whose sub-object id is the low word of Param lose both effects.
            unsigned short const subObjID =
                (unsigned short)reinterpret_cast<uintptr_t>(param);
            for (CliEngineNozzleSlot* slot = m_Nozzles.First(); slot != m_Nozzles.Last(); ++slot)
            {
                if (slot->m_SubObjID != subObjID)
                    continue;
                if (slot->m_TrailFX != nullptr)
                {
                    slot->m_TrailFX->Kill();
                    if (slot->m_TrailFX != nullptr)
                    {
                        slot->m_TrailFX->Release();
                        slot->m_TrailFX = nullptr;
                    }
                }
                if (slot->m_CruiseFX == nullptr)
                    continue;

                slot->m_CruiseFX->Kill();
                if (slot->m_CruiseFX != nullptr)
                {
                    slot->m_CruiseFX->Release();
                    slot->m_CruiseFX = nullptr;
                }
            }
            RepositionSounds();
            break;
        }
        case ENGINE_CRUISE_STATE_CHANGED:
            SetCruiseState(*static_cast<CruiseState const*>(param));
            break;
        default:
            break;
        }
        CClientEquip::Notify(code, param);
    }

    CCliEngineEquipFX::~CCliEngineEquipFX()
    {
        // FUN_00527d10. Per nozzle, trail then cruise: kill, then -- re-read -- release.
        for (CliEngineNozzleSlot* slot = m_Nozzles.First(); slot != m_Nozzles.Last(); ++slot)
        {
            if (slot->m_TrailFX != nullptr)
            {
                slot->m_TrailFX->Kill();
                if (slot->m_TrailFX != nullptr)
                {
                    slot->m_TrailFX->Release();
                    slot->m_TrailFX = nullptr;
                }
            }
            if (slot->m_CruiseFX == nullptr)
                continue;

            slot->m_CruiseFX->Kill();
            if (slot->m_CruiseFX != nullptr)
            {
                slot->m_CruiseFX->Release();
                slot->m_CruiseFX = nullptr;
            }
        }
        // The inlined erase(begin, end).
        ClearNozzles();
        ReleaseSoundEmitters();
        // The pointer is left as it is.
        if (m_TrailEffect != nullptr)
            m_TrailEffect->Release();
        // The vector's destructor (FUN_005298e0 inlined) runs as the Nozzles member's after this
        // body; ~CClientEquip (FUN_00531af0) follows it.
    }

    // DAT_005c75dc / DAT_005c75f8.
    float const ENGINE_FX_FULL = 1.0f;
    double const ENGINE_RUMBLE_MIN_SPEED = 0.001;

    bool CCliEngineEquipFX::Update(float dt)
    {
        // LAB_00528020. Nothing but the base's answer without an equipment.
        if (m_Equip != nullptr)
        {
            CShip const* ship = nullptr;
            if (m_Host != nullptr && m_Host->GetObject() != nullptr &&
                IsObjectClass(m_Host->GetObject(), CObject::CLASS_SHIP))
            {
                ship = static_cast<CShip const*>(m_Host->GetObject());
            }
            CEEngine const* const engine = static_cast<CEEngine const*>(m_Equip);

            // The target throttle: 0 while the engine is off, 1 in cruise, else the ship's
            // throttle (read with no test of the ship).
            double target = 0.0;
            if (m_Equip->IsActive())
            {
                if (engine->IsCruiseEngaged())
                    target = (double)ENGINE_FX_FULL;
                else
                    target = (double)ship->GetThrottle();
            }

            // Step m_FXThrottle toward the target by at most Dt * MAX_DELTA_FX_THROTTLE. The
            // difference and the step are stored as floats; the compare uses the unrounded step.
            // Otherwise the sign of the difference (NaN subtracts) picks m_FXThrottle +/- step.
            float const diff =
                (float)((target - (double)m_FXThrottle) * (double)dt);
            double const stepX87 = (double)dt *
                                   (double)EngineEquipConsts::g_MaxDeltaFXThrottle;
            float const step = (float)stepX87;
            float newThrottle = 0.0f;
            if (stepX87 > (double)std::fabs(diff))
                newThrottle = (float)target;
            else if (diff > 0.0f)
                newThrottle = (float)((double)step + (double)m_FXThrottle);
            else
                newThrottle = (float)((double)m_FXThrottle - (double)step);

            // Unchanged counts the steady time up by Dt; any change (or NaN) resets it.
            if (newThrottle == m_FXThrottle)
                m_ThrottleSteadyTime = (float)((double)dt + (double)m_ThrottleSteadyTime);
            else
                m_ThrottleSteadyTime = 0.0f;

            // The exhaust intensity. In cruise with charge time elapsed and an archetype
            // cruise_charge_time > 0 it blends toward 1:
            // New * MAX_ENGINE_FX_THROTTLE + (elapsed / charge) * (1 - MAX_ENGINE_FX_THROTTLE);
            // charge time 0 gives New itself; otherwise New * MAX_ENGINE_FX_THROTTLE.
            float intensity = 0.0f;
            double const maxFX = (double)EngineEquipConsts::g_MaxEngineFXThrottle;
            if (engine->IsCruiseEngaged())
            {
                float const elapsed = engine->GetCruiseChargeTimeElapsed();
                if (elapsed > 0.0f)
                {
                    float const charge = engine->EngineArch()->m_CruiseChargeTime;
                    if (charge > 0.0f)
                    {
                        double const blend =
                            (double)newThrottle * maxFX +
                            ((double)elapsed / (double)charge) *
                                ((double)ENGINE_FX_FULL - maxFX);
                        intensity = (float)blend;
                    }
                    else
                    {
                        intensity = newThrottle;
                    }
                }
                else
                {
                    intensity = (float)((double)newThrottle * maxFX);
                }
            }
            else
            {
                intensity = (float)((double)newThrottle * maxFX);
            }

            // Every nozzle particle gets the intensity, floored at 0 (NaN gives 0).
            for (CliEngineNozzleSlot* slot = m_Nozzles.First(); slot != m_Nozzles.Last(); ++slot)
            {
                if (slot->m_TrailFX != nullptr)
                {
                    float const value = (intensity > 0.0f) ? intensity : 0.0f;
                    CParticleEffect* const effect = slot->m_TrailFX;
                    effect->SetIntensity(value);
                }
                if (slot->m_CruiseFX != nullptr)
                {
                    float const value = (intensity > 0.0f) ? intensity : 0.0f;
                    CParticleEffect* const effect = slot->m_CruiseFX;
                    effect->SetIntensity(value);
                }
            }

            UpdateSound(newThrottle, dt);
            m_FXThrottle = newThrottle;
        }
        return CClientEquip::Update(dt);
    }

    void CCliEngineEquipFX::UpdateSound(float throttle, float dt)
    {
        // FUN_00528240. Nothing while the engine is off (no test of Equip).
        if (!m_Equip->IsActive())
            return;
        CEEngine const* const engine = static_cast<CEEngine const*>(m_Equip);
        ISoundSource* const rumble = m_SoundEmitters[ENGINE_SOUND_RUMBLE];
        ISoundSource* const characterLoop = m_SoundEmitters[ENGINE_SOUND_CHARACTER_LOOP];
        ISoundSource* const cruiseLoop = m_SoundEmitters[ENGINE_SOUND_CRUISE_LOOP];

        if (!engine->IsCruiseEngaged())
        {
            if (rumble != nullptr)
            {
                // The rumble plays only above 0.001 (unrounded; NaN stops it) and off a
                // tradelane.
                bool usingTradelane = false;
                m_Host->IsUsingTradelane(&usingTradelane);
                Vector const velocity = m_Host->GetVelocity();
                double const speedX87 = std::sqrt((double)velocity.x * velocity.x +
                                                  (double)velocity.y * velocity.y +
                                                  (double)velocity.z * velocity.z);
                float const speed = (float)speedX87;
                if (speedX87 > ENGINE_RUMBLE_MIN_SPEED && !usingTradelane)
                {
                    // An idle rumble restarts on its stashed archetype.
                    if (rumble->IsActive() == 0)
                        rumble->Start(GetClientEquipSoundEmitterArch(rumble), 0);

                    // Speed over the cruise speed; with the [AUDIO] option at 2, capped at 1
                    // (NaN takes 1).
                    float ratio = (float)((double)speed /
                                                     (double)m_CruiseSpeed);
                    if (GetGameOption(GAME_OPT_AUDIO_GROUP) == 2 && !(ratio < ENGINE_FX_FULL))
                        ratio = ENGINE_FX_FULL;

                    // Pitch and attenuation interpolated across the companion's int ranges.
                    Archetype::CCliEngineArchetype const* const ranges = static_cast<Archetype::CCliEngineArchetype const*>(
                        (m_Equip != nullptr) ? m_Equip->EquipArch()->m_Companion : nullptr);
                    int const pitchSpan = ranges->m_RumblePitchRange[1] - ranges->m_RumblePitchRange[0];
                    rumble->SetPitch((float)(
                        (double)pitchSpan * (double)ratio +
                        (double)ranges->m_RumblePitchRange[0]));
                    int const attenSpan = ranges->m_RumbleAttenRange[1] - ranges->m_RumbleAttenRange[0];
                    rumble->SetAttenuation((float)(
                        (double)attenSpan * (double)ratio +
                        (double)ranges->m_RumbleAttenRange[0]));
                }
                else if (rumble->IsActive() != 0)
                {
                    rumble->Stop();
                }
            }

            // The character loop; without one, nothing more.
            if (characterLoop == nullptr)
                return;
            if (characterLoop->IsActive() == 0)
                characterLoop->Start(GetClientEquipSoundEmitterArch(characterLoop), 0);
            if (characterLoop->IsActive() != 0)
            {
                Archetype::CCliEngineArchetype const* const ranges = static_cast<Archetype::CCliEngineArchetype const*>(
                    (m_Equip != nullptr) ? m_Equip->EquipArch()->m_Companion : nullptr);
                int const pitchSpan =
                    ranges->m_CharacterPitchRange[1] - ranges->m_CharacterPitchRange[0];
                characterLoop->SetPitch((float)(
                    (double)pitchSpan * (double)throttle +
                    (double)ranges->m_CharacterPitchRange[0]));
            }

            // The attenuation offset. Before THROTTLE_STEADY_TIME (NaN counts as steady) it
            // climbs by Dt * DELTA_THROTTLE_ATTEN_MOD_CHANGING, capped at 0; once steady it moves
            // by Dt * DELTA_THROTTLE_ATTEN_MOD_STEADY, floored at -THROTTLE_ATTEN_MOD_RANGE. The
            // stored value is rounded twice.
            double mod = 0.0;
            if (m_ThrottleSteadyTime < EngineEquipConsts::g_ThrottleSteadyTime)
            {
                mod = (double)dt *
                          (double)EngineEquipConsts::g_DeltaThrottleAttenModChanging +
                      (double)m_AttenMod;
                m_AttenMod = (float)mod;
                if (0.0 < mod)
                    mod = 0.0;
            }
            else
            {
                mod = (double)dt *
                          (double)EngineEquipConsts::g_DeltaThrottleAttenModSteady +
                      (double)m_AttenMod;
                m_AttenMod = (float)mod;
                double const floorValue = -(double)EngineEquipConsts::g_ThrottleAttenModRange;
                if (floorValue > mod)
                    mod = floorValue;
            }
            m_AttenMod = (float)mod;
            characterLoop->SetAttenuation(m_AttenMod);
            return;
        }

        // In cruise, a playing cruise loop counts m_CruiseTime up by Dt; past CRUISE_STEADY_TIME
        // (NaN keeps 0) its attenuation is
        // (m_CruiseTime - CRUISE_STEADY_TIME) * DELTA_CRUISE_ATTEN_MOD_STEADY, floored at
        // -CRUISE_ATTEN_MOD_RANGE; before that 0.
        if (cruiseLoop != nullptr && cruiseLoop->IsActive() != 0)
        {
            double const time = (double)dt + (double)m_CruiseTime;
            m_CruiseTime = (float)time;
            float atten = 0.0f;
            if (time > (double)EngineEquipConsts::g_CruiseSteadyTime)
            {
                atten = (float)(
                    (time - (double)EngineEquipConsts::g_CruiseSteadyTime) *
                    (double)EngineEquipConsts::g_DeltaCruiseAttenModSteady);
                double const floorValue = -(double)EngineEquipConsts::g_CruiseAttenModRange;
                if (floorValue > (double)atten)
                    atten = (float)floorValue;
            }
            cruiseLoop->SetAttenuation(atten);
            return;
        }
        m_CruiseTime = 0.0f;
    }

    CCliTradeLaneEquipFX::~CCliTradeLaneEquipFX()
    {
        // FUN_00516bc0: FUN_0040c7d0, the release matching the constructor's FUN_0040c690. No
        // null tests in retail.
        Archetype::CliTradeLaneReleaseEffectRef(m_Equip->EquipArch()->m_Companion);
    }

    // ClientEquip slot 1 with 1 (the scalar deleting destructor), as FUN_00533080 calls it.
    void DeleteEquipFXWrapper(CClientEquip* wrapper)
    {
        delete wrapper;
    }

    void EquippedObjScanFuseIgnitions(CClientGameobj* host)
    {
        // The fuse block of FUN_00533e10: the hit-point threshold walks that ignite fuses, and
        // Fuse::Load on each prototype. The host's object narrowed by 0x103 (null otherwise, then
        // read anyway); its root fuse list at archetype +0x78.
        CObject* const obj = ResolveEqObjFromHost(host);
        Archetype::CEqObjArchetype const* const eqArch =
            static_cast<Archetype::CEqObjArchetype const*>(obj->GetArchetype());
        if (eqArch->m_Fuses != nullptr)
        {
            std::vector<Archetype::GroupFuse> const& list = *eqArch->m_Fuses;
            for (size_t index = 0; index < list.size(); ++index)
            {
                Archetype::GroupFuse const& node = list[index];
                // Hit points re-read per node; hp <= Value1 ignites (NaN does not). The host's
                // own Ignite slot (a ship runs FUN_00545a90).
                if (static_cast<CSimple*>(obj)->GetHitPts() <= node.value1)
                {
                    static_cast<CClientEquippedObj*>(host)->LightFuse(0, &node.fuse, SUBOBJ_ID_ROOT,
                                                                   node.value2, -1.0f);
                }
                // FUN_00432240 find in DAT_00675400.
                CClientFuse* proto = ClientFuseDB::Find(node.fuse.m_ID);
                if (proto != nullptr)
                    proto->Load();
            }
        }

        CEqObj* eq = static_cast<CEqObj*>(obj);
        ArchGrpTraverser trav;
        ArchGroup* group = eq->GetMutableArchGroups().Traverse(trav);
        while (group != nullptr)
        {
            Archetype::FuseIgnitionList const& fuseList = group->FuseIgnitions();
            if (fuseList.items != nullptr)
            {
                std::vector<Archetype::GroupFuse> const& items = *fuseList.items;
                for (size_t index = 0; index < items.size(); ++index)
                {
                    Archetype::GroupFuse const& node = items[index];
                    // As above, on the group's hit points and its arch id (no test).
                    if (group->GetHitPoints() <= node.value1)
                    {
                        static_cast<CClientEquippedObj*>(host)->LightFuse(
                            0, &node.fuse, group->GetID(), node.value2, -1.0f);
                    }
                    // FUN_0052c7a0 (a find) in DAT_00675400.
                    CClientFuse* proto = ClientFuseDB::Find(node.fuse.m_ID);
                    if (proto != nullptr)
                        proto->Load();
                }
            }
            group = eq->GetMutableArchGroups().Traverse(trav);
        }
    }

} // namespace

void CClientGameobj::ClearEquipFX()
{
    // FUN_00533080.
    CliEquipFXListNode* sentinel = EquipFXSentinelRef(this);
    if (sentinel == nullptr)
        return;
    for (CliEquipFXListNode* node = sentinel->next; node != nullptr && node != sentinel;
         node = node->next)
    {
        if (node->wrapper != nullptr)
        {
            DeleteEquipFXWrapper(node->wrapper);
            node->wrapper = nullptr;
        }
    }
    CliEquipFXListNode* cur = sentinel->next;
    while (cur != nullptr && cur != sentinel)
    {
        CliEquipFXListNode* next = cur->next;
        if (cur->prev != nullptr)
            cur->prev->next = cur->next;
        if (cur->next != nullptr)
            cur->next->prev = cur->prev;
        ::operator delete(cur);
        EquipFXCountRef(this) = EquipFXCountRef(this) - 1;
        cur = next;
    }
    sentinel->next = sentinel;
    sentinel->prev = sentinel;
}

void CClientGameobj::CreateEquipFX(unsigned short equipID)
{
    // FUN_00533160 — full type switch.
    CEqObj* eq = ResolveEqObjFromHost(this);
    if (eq == nullptr)
        return;
    CEquip* equip = eq->GetMutableEquipManager().FindByID(equipID);
    if (equip == nullptr)
        return;
    unsigned const type = equip->GetType();
    CClientEquip* wrapper = nullptr;

    if (type == (unsigned)EQUIP_TYPE_LIGHT)
        wrapper = CliLightEquipFXConstruct(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_GUN)
        wrapper = CliGunEquipFXConstruct(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_ATTACHED_FX)
        wrapper = CliAttachedFXEquipFXConstruct(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_ENGINE)
        wrapper = CliEngineEquipFXConstruct(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_SHIELD_GEN)
        wrapper = CliShieldGenEquipFXConstruct(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_THRUSTER)
        wrapper = CliThrusterEquipFXConstruct(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_TRACTOR)
        wrapper = CCliTractorEquipFX::Construct(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_MINE_DROPPER)
        wrapper = CliMineEquipFXConstruct(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_CM_DROPPER)
        wrapper = CliCmEquipFXConstruct(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_SHIELD)
        wrapper = CCliShieldEquipFX::Construct(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_CLOAK)
        wrapper = CliCloakEquipFXConstruct(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_REPAIR_DROID)
        wrapper = CCliRepairDroidEquipFX::Construct(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_INTERNAL_FX)
        wrapper = CCliInternalFXEquipFX::Construct(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_TRADE_LANE)
        wrapper = CCliTradeLaneEquipFX::Construct(equip, this);
    else
    {
        return;
    }
    if (wrapper == nullptr)
        return;
    EquipFXListInsert(this, wrapper);
}

void CClientGameobj::RebuildEquipFX()
{
    // FUN_00533e10 (returns nothing: EAX is whatever FUN_00539740 left).
    ClearEquipFX();
    // Each step narrows the object by 0x103 again (null otherwise) and traverses its equipment
    // without a test.
    CEqObj* eq = ResolveEqObjFromHost(this);
    EquipTraverser walk;
    CEquip* equip = eq->GetMutableEquipManager().Traverse(walk);
    while (equip != nullptr)
    {
        CreateEquipFX(equip->GetID());
        equip = eq->GetMutableEquipManager().Traverse(walk);
    }
    EquippedObjScanFuseIgnitions(this);
    EquippedObjResolveExplosion(this);
}

// The CliEquipLights are linked into bucket 0x2e by the owner's effect-list sweep (FUN_004fd040,
// GameobjEffectList::Sweep in EffectCompanion.cpp) and ticked / drawn by the bucket walk
// FUN_004f7810 inside FUN_004f7480, whose FUN_00403ea0 flushes the flares.

// ---- ClientEquip (vtable PTR_FUN_005de13c) -------------------------------------------------

// Retail has no out-of-line default constructor: FUN_00531a30 (the base constructor proper, with
// its CEquip::ConnectClientEquip and separation-explosion reference) is what the wrappers run;
// the port's derived constructors still do that part themselves (BaseFill,
// CCliLauncherFX::Fill, CCliLightEquipFX's constructor), so this one only nulls the fields.
CClientEquip::CClientEquip()
    : m_Equip(nullptr)
    , m_Host(nullptr)
    , m_SeparationExplosion(nullptr)
{
}

CClientEquip::~CClientEquip()
{
    // FUN_00531af0 (the body of the scalar deleting FUN_00531ab0).
    if (m_Equip != nullptr)
        m_Equip->NotifyDisconnecting(this);
    if (m_SeparationExplosion != nullptr)
        ExplosionArchRelease(m_SeparationExplosion);
}

bool CClientEquip::Update(float /*Dt*/)
{
    // FUN_00532000.
    return m_Equip != nullptr;
}

void CClientEquip::Notify(Event code, void* /*Param*/)
{
    // FUN_00531b20: only 0xa, and no test of Equip before the call.
    if (code == EQUIP_DESTROYING)
    {
        m_Equip->NotifyDisconnecting(this);
        m_Equip = nullptr;
    }
}

// ---- CliTradeLaneEquip access for the solar's lane switch FUN_00516910 ---------------------

int CliTradeLaneEquipFXShipCount(CClientEquip* wrapper)
{
    // FUN_00516910 reads [wrapper+0x30] directly.
    return static_cast<CCliTradeLaneEquipFX*>(wrapper)->GetShipsUsingLane();
}

void CliTradeLaneEquipFXStepShipCount(CClientEquip* wrapper, bool shipLeft)
{
    // FUN_00516910 writes [wrapper+0x30] directly.
    if (shipLeft)
        static_cast<CCliTradeLaneEquipFX*>(wrapper)->RemoveShipUsingLane();
    else
        static_cast<CCliTradeLaneEquipFX*>(wrapper)->AddShipUsingLane();
}

void CliTradeLaneEquipFXAttachLaneEffects(CClientEquip* wrapper)
{
    // FUN_00516910 calls FUN_00516d10 on the wrapper when the count returns to 0.
    static_cast<CCliTradeLaneEquipFX*>(wrapper)->AttachLaneEffects();
}

void CClientEquip::BaseFill(CEquip* equip, CClientGameobj* host)
{
    // FUN_00531a30 (inlined into most type constructors). No test of Equip; an attached
    // equipment's separation_explosion is resolved and referenced when found.
    m_Equip = equip;
    m_Host = host;
    m_SeparationExplosion = nullptr;
    equip->ConnectClientEquip(this);
    CAttachedEquip* const attached = CAttachedEquip::Cast(equip);
    if (attached == nullptr ||
        attached->AttachedEquipArch()->m_SeparationExplosion.IsEmpty())
        return;

    m_SeparationExplosion =
        Archetype::GetExplosion(attached->AttachedEquipArch()->m_SeparationExplosion);
    if (m_SeparationExplosion != nullptr)
        ExplosionArchAddRef(m_SeparationExplosion);
}

bool RemoveAppearanceInstanceValue(int key)
{
    // FUN_00532170. "1.11_IFLAppearance" from DALib::g_Engine.
    IFLAppearance* ifl = nullptr;
    if (DALib::g_Engine->QueryInterface(Iids::g_FLAppearance, reinterpret_cast<void**>(&ifl)) < 0)
    {
        // Released if anything came back.
        if (ifl != nullptr)
            ifl->Release();
        return false;
    }
    bool const ok = ifl->RemoveInstanceValue(key) >= 0;
    if (ifl != nullptr)
        ifl->Release();
    return ok;
}

CClientEquip* CClientGameobj::FindEquipFX(unsigned short equipID)
{
    // FUN_00533100 (on the EquippedObj). Retail uses the narrowed object untested (0053312d) and
    // then the EquippedObj's wrapper list at +0xb8, which only ships and solars have; the port
    // answers no wrapper for any other gameobj.
    CEqObj* const eq = ResolveEqObjFromHost(this);
    if (eq == nullptr)
        return nullptr;
    CEquip const* const equip = eq->GetEquipManager().FindByID(equipID);
    // The first wrapper on the +0xb8 list whose +4 is that equipment.
    CliEquipFXListNode* const sentinel = EquipFXSentinelRef(this);
    for (CliEquipFXListNode* node = sentinel->next; node != sentinel; node = node->next)
    {
        if (node->wrapper->GetEquip() == equip)
            return node->wrapper;
    }
    return nullptr;
}

void CliTractorEquipFXDropLoot(CClientEquip* wrapper, unsigned lootID, int units)
{
    // FUN_0052f9a0 (on the tractor wrapper); the caller picks the wrapper with
    // FUN_00533100 by the tractor's equipment id. Retail runs it on the wrapper of whatever
    // equipment the id names (0052f9bf: CETractor::GetTractorArm with no type test); the port
    // drops a loot only for a tractor.
    if (CETractor::Cast(wrapper->GetEquip()) == nullptr)
        return;
    static_cast<CCliTractorEquipFX*>(wrapper)->DropLoot(lootID, units);
}

void CliShieldEquipFXCollisionHit(CClientEquip* wrapper, ClientCollisionRecord const* hitInfo,
                                  CClientGameobj* other, void const* unused)
{
    // Wrapper vtable +0x14: LAB_0052e760 on a shield wrapper.
    static_cast<CCliShieldEquipFX*>(wrapper)->OnCollisionHit(hitInfo, other, unused);
}

void CliShieldEquipFXMunitionHit(CClientEquip* wrapper, ClientCollisionRecord const* hitInfo,
                                 CClientGameobj* munition)
{
    // Wrapper vtable +0x18: FUN_0052e8c0 on a shield wrapper.
    static_cast<CCliShieldEquipFX*>(wrapper)->OnMunitionHit(hitInfo, munition);
}
