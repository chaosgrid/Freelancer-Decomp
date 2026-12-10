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
#include "CliTractorBeam.h"
#include "EffectBase.h"
#include "EffectTypes.h"
#include "Common/Graphics/EngineLight.h"
#include "Common/Graphics/GameLight.h"
#include "ParticleEffect.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Core/Player.h"
#include "Common/CliArch.h"
#include "Space/Objects/EquippedObj.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/AnimDB.h"
#include "Common/Archetype.h"
#include "Common/Equip.h"
#include "Common/Object.h"
#include "Common/Csys.h"
#include "ClientFuse.h"
#include "Common/Constants.h"
#include "GameFlow/ObjectShip.h"
#include "Common/CmnMisc.h"
#include "Core/GameOptions.h"
#include "NeuroNet/NNMessaging.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Render/IFLAppearance.h"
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

    // The blinking light of a light equipment (CliEquipLight, Client\space\FlashLight.cpp): an
    // effect of type EFT_FLASHLIGHT. The owner's effect list sweep marks it live and links it
    // into that type's bucket, and the bucket walk then runs its visibility, tick and draw.
    struct CCliEquipLight : CEffectBase
    {
        explicit CCliEquipLight(unsigned char playerOwnedParam);
        ~CCliEquipLight() override;
        float GetWorldPos(Vector* out) override;
        unsigned char IsAlive() override;
        unsigned char UpdateVisibility(float dt, CSpaceCamera* cam) override;
        unsigned char TickDraw(float dt, CSpaceCamera* cam) override;
        unsigned char BuildGeometry(CSpaceCamera* cam) override;

    private:
        Archetype::ICliObj* m_Companion;      // the CliEQLight archetype (set by Init)
        float m_BlinkDuty;
        float m_BlinkRate;
        float m_BlinkPhase;
        float m_BlinkBrightness;
        unsigned char m_PlayerOwned;         // the constructor's argument
        unsigned long m_TexFrame[5];          // the texture frame of "shine"
        CCliEquipGameLight* m_EngineLight;    // the real light (player-owned only)

    public:
        // Blink parameters from the CliEQLight, the "shine" frame, and for a
        // player-owned light a real GameLight. Always returns 1.
        unsigned char Init(Archetype::ICliObj* companion);

    private:
        // The flare. Returns 1.
        unsigned char DrawFlare(CSpaceCamera* cam);
    };

    // The real light Init creates for a player-owned CCliEquipLight; it follows the owner's
    // world transform.
    struct CCliEquipGameLight : CGameLight
    {
        void Tick(float dt) override;

        void SetOwner(CCliEquipLight* value) { m_Owner = value; }

    private:
        CCliEquipLight* m_Owner;
    };

    // The equipped object's EquipFX list node.
    using CliEquipFXListNode = EquipFXListNode;

    // The equipped object's EquipFX list head and count.
    CliEquipFXListNode*& EquipFXSentinelRef(CClientGameobj* host)
    {
        return reinterpret_cast<CliEquipFXListNode*&>(
            static_cast<CClientEquippedObj*>(host)->EquipFX.Head);
    }

    int& EquipFXCountRef(CClientGameobj* host)
    {
        return static_cast<CClientEquippedObj*>(host)->EquipFX.Count;
    }

    // The equipped object's Fuses list of FuseBurnNode (LightFuse ignites, the equipped
    // object's update burns). The sentinel is allocated in the CClientEquippedObj constructor.
    FuseBurnNode*& HostFuseSentinelRef(CClientGameobj* host)
    {
        return reinterpret_cast<FuseBurnNode*&>(static_cast<CClientEquippedObj*>(host)->Fuses.Head);
    }

    int& HostFuseCountRef(CClientGameobj* host)
    {
        return static_cast<CClientEquippedObj*>(host)->Fuses.Count;
    }

} // namespace

// Retail: 0x00534240
bool CClientEquippedObj::LightFuse(unsigned sourceID, IDString const* inFuseID,
                                   unsigned short subObjID, float atT, float overrideLifetime)
{
    IDString const& fuseID = *inFuseID;

    // The first burn-list node whose fuse nickname matches is ignited and the walk stops.
    FuseBurnNode* sentinel = HostFuseSentinelRef(this);
    for (FuseBurnNode* node = sentinel->Next; node != sentinel; node = node->Next)
    {
        if (node->Live.Name().ID == fuseID.ID)
        {
            node->Live.IgniteAt(sourceID, subObjID, atT);
            return true;
        }
    }

    CClientFuse* proto = ClientFuseDB::Find(fuseID.ID);
    if (proto == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Fuse(%s) not found in FuseDB. Aborting.",
              "E:\\FL\\Scratch\\Source\\Client\\Space\\EquippedObj.cpp", 0x2b8,
              fuseID.GetString());
        return false;
    }

    // A temporary copy of the prototype (the CFuse copy constructor clones the actions), pushed
    // back as a copy of it, then destroyed.
    {
        CClientFuse temp(*proto);
        FuseBurnNode* newNode = new FuseBurnNode{sentinel, sentinel->Prev, temp};
        sentinel->Prev->Next = newNode;
        sentinel->Prev = newNode;
        HostFuseCountRef(this) = HostFuseCountRef(this) + 1;
    }

    // All on the new last node.
    CClientFuse& live = sentinel->Prev->Live;
    live.BindHost(this);
    live.RandomizeActions();
    // Unless exactly -1.0f.
    if (overrideLifetime != -1.0f)
        live.OverrideLifetime(overrideLifetime);
    live.IgniteAt(sourceID, subObjID, atT);
    return true;
}

// Types and helpers local to this file.
namespace
{

    // The light equipment's client wrapper. Update is the base's.
    struct CCliLightEquipFX : CClientEquip
    {
        CCliLightEquipFX(CEquip* equipParam, CClientGameobj* hostParam);
        ~CCliLightEquipFX() override;

        void Notify(Event code, void* param) override;
        // A new CCliEquipLight on the hardpoint, taken into m_Companion and the
        // host's effect list.
        unsigned char Activate();

    private:
        // The effect companion {archetype, sound, effect, light}; only the effect is ever
        // filled here (the CCliEquipLight).
        EffectCompanion m_Companion;
    };

    // ---- CCliEquipLight (Client\space\FlashLight.cpp) ------------------------------------

    constexpr float RAND_UNIT = 3.0517578125e-05f;
    constexpr double BLINK_JITTER_SCALE = 0.20000004768371582;
    constexpr double BLINK_JITTER_BASE = 0.8999999761581421;
    constexpr float FULL_CONE_DEGREES = 180.0f;
    constexpr float FAST_INV_SQRT_HALF = 0.5f;
    constexpr float FAST_INV_SQRT_THREE_HALVES = 1.5f;
    constexpr float BLINK_PEAK = 2.0f;
    constexpr char const g_FlashLightCpp[] =
        "E:\\FL\\Scratch\\Source\\Client\\space\\FlashLight.cpp";

    // Init's colour byte: floor(c * 255.0 + 0.5) in double, truncated, low byte kept.
    unsigned char LightColorByte(float component)
    {
        double const scaled = (double)component * 255.0 + 0.5;
        return (unsigned char)(long)floor(scaled);
    }

    // The CEffectBase destructor follows.
    // Retail: 0x004fd920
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

    // Nothing else of the class's own fields is written here; Init fills them.
    // Retail: 0x004fd9d0
    CCliEquipLight::CCliEquipLight(unsigned char playerOwnedParam) : CEffectBase(EFT_FLASHLIGHT)
    {
        CCliEquipLight* const self = this;
        self->m_PlayerOwned = playerOwnedParam;
        self->m_EngineLight = nullptr;
    }

    // Blink parameters from the CliEQLight, the "shine" frame, and for a
    // player-owned light a real GameLight. Always returns 1.
    // Retail: 0x004fda00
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
            view->AvgDelay;
        float const period = (float)periodExt;
        // Only a period above zero (not NaN) blinks.
        if (periodExt > 0.0)
        {
            // The quotient stays unrounded for the duty below.
            double const rateExt = 1.0 / (double)period;
            m_BlinkRate = (float)rateExt;
            // blink_duration at or below the period (or NaN) is used as is, above it the period.
            float const lit = (view->BlinkDuration > period) ? period : view->BlinkDuration;
            m_BlinkDuty = (float)(rateExt * (double)lit);
        }

        m_BlinkBrightness = 1.0f;
        m_BlinkPhase = (float)((double)rand() * RAND_UNIT);

        // The ShapeDB lookup FDUMPs a miss; the record is not tested before use.
        TexShape* const shine = g_EffectShapeDB.Find("shine");
        DALib::g_TextureLib->GetTextureFrame(shine->Texture, 0, m_TexFrame);

        // Only an intensity above zero.
        if (!(view->Intensity > 0.0f))
            return 1;

        // Only an exact 0.0 rate is quiet.
        if (m_BlinkRate != 0.0f)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_FlashLightCpp, 0x8d,
                  "CliEquipLight: real light sources so no longer blink");
        }

        if (m_PlayerOwned == 0)
            return 1;

        // GameLightHeapAlloc is a plain malloc, not the pool; m_EngineLight is stored either
        // way.
        void* const mem = GameLightHeapAlloc(sizeof(CCliEquipGameLight));
        CCliEquipGameLight* light = nullptr;
        if (mem != nullptr)
        {
            light = ::new (mem) CCliEquipGameLight();
            light->SetOwner(this);
        }
        m_EngineLight = light;

        unsigned char rgb[3];
        rgb[0] = LightColorByte(view->Color.r);
        rgb[1] = LightColorByte(view->Color.g);
        rgb[2] = LightColorByte(view->Color.b);
        light->SetColorBytesAlt(rgb);
        light->SetRadius(view->Intensity);

        // A cone below 180 is a spot, anything else (NaN too) a point.
        if (view->LightsourceCone < FULL_CONE_DEGREES)
        {
            light->SetType(LIGHT_SPOT, true);
            light->SetConeAngle(view->LightsourceCone);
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

    // The flare: the "shine" node of the screen-quad batch, the fade from the flare cone, then
    // ScreenQuadEnqueueFlare. Returns 1.
    // Retail: 0x004fdda0
    unsigned char CCliEquipLight::DrawFlare(CSpaceCamera* cam)
    {
        Transform world;
        GetWorldTransform(&world);
        ScreenQuadBeginBatchFrame(m_TexFrame, SCREEN_QUAD_BLEND_ONE_ONE, true);

        Archetype::CCliEQLightArchetype const* const view =
            static_cast<Archetype::CCliEQLightArchetype const*>(m_Companion);
        float fade = 1.0f;
        // Only FlareConeCos[0] strictly above FlareConeCos[1] fades.
        if (view->FlareConeCos[0] > view->FlareConeCos[1])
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
            if (dot < view->FlareConeCos[1])
            {
                fade = 0.0f;
            }
            else if (dot < view->FlareConeCos[0])
            {
                fade = (float)(
                    ((double)dot - view->FlareConeCos[1]) /
                    ((double)view->FlareConeCos[0] - view->FlareConeCos[1]));
            }
        }

        float const brightness = m_BlinkBrightness;
        ColorRGB glow;
        glow.r = brightness * view->GlowColor.r;
        glow.g = brightness * view->GlowColor.g;
        glow.b = brightness * view->GlowColor.b;

        // The bulb colour, min_color + brightness * (color - min_color); x and y go through a
        // float temporary, z stays unrounded.
        ColorRGB span;
        span.r = view->Color.r - view->MinColor.r;
        span.g = view->Color.g - view->MinColor.g;
        span.b = view->Color.b - view->MinColor.b;
        float const scaledX = brightness * span.r;
        float const scaledY = brightness * span.g;
        ColorRGB bulb;
        bulb.r = scaledX + view->MinColor.r;
        bulb.g = scaledY + view->MinColor.g;
        bulb.b = (float)((double)brightness * span.b + view->MinColor.b);

        glow.r = glow.r * fade;
        glow.g = glow.g * fade;
        glow.b = glow.b * fade;

        Vector const position = {world.translation.x, world.translation.y, world.translation.z};
        ScreenQuadEnqueueFlare(AsCamera(cam), &position, &bulb, &glow, view->BulbSize,
                               view->GlowSize);
        return 1;
    }

    // Start and Kill are CEffectBase's.

    // The world position out, and the larger of bulb_size / glow_size
    // back (bulb_size unless it is strictly below glow_size).
    // Retail: 0x004fe040
    float CCliEquipLight::GetWorldPos(Vector* out)
    {
        CCliEquipLight* const self = this;
        Transform world;
        self->GetWorldTransform(&world);
        *out = world.translation;
        Archetype::CCliEQLightArchetype const* const view =
            static_cast<Archetype::CCliEQLightArchetype const*>(self->m_Companion);
        if (view->BulbSize < view->GlowSize)
            return view->GlowSize;
        return view->BulbSize;
    }

    // EFFECT_FLAG_LIVE (set by the owner's effect list sweep).
    // Retail: 0x004fd990
    unsigned char CCliEquipLight::IsAlive()
    {
        CCliEquipLight* const self = this;
        return (unsigned char)(self->EffectFlags & EFFECT_FLAG_LIVE);
    }

    // Both arguments unread: EFFECT_FLAG_LIVE cleared, its old value back.
    // Retail: 0x004fdcf0
    unsigned char CCliEquipLight::UpdateVisibility(float /*Dt*/, CSpaceCamera* /*Cam*/)
    {
        CCliEquipLight* const self = this;
        unsigned char const flags = self->EffectFlags;
        self->EffectFlags = (unsigned char)(flags & ~EFFECT_FLAG_LIVE);
        return (unsigned char)(flags & EFFECT_FLAG_LIVE);
    }

    // The blink. Returns 1.
    // Retail: 0x004fdd00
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

    // The FLASHLIGHTS option is read twice.
    // Retail: 0x004fdfe0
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

    // The CGameLight tick, then the owner's world transform.
    // Retail: 0x004fdcb0
    void CCliEquipGameLight::Tick(float dt)
    {
        CGameLight::Tick(dt);
        Transform world;
        m_Owner->GetWorldTransform(&world);
        SetTransform(&world.rotation, &world.translation);
    }

    // Retail: 0x00531b40
    CCliLightEquipFX::CCliLightEquipFX(CEquip* equipParam, CClientGameobj* hostParam)
    {
        // The base constructor's work, done here. No test of m_Equip.
        m_Equip = equipParam;
        m_Host = hostParam;
        m_SeparationExplosion = nullptr;
        m_Equip->ConnectClientEquip(this);
        CAttachedEquip* const attached = CAttachedEquip::Cast(m_Equip);
        if (attached != nullptr && !attached->AttachedEquipArch()->SeparationExplosion.IsEmpty())
        {
            m_SeparationExplosion =
                Archetype::GetExplosion(attached->AttachedEquipArch()->SeparationExplosion);
            if (m_SeparationExplosion != nullptr)
                ExplosionArchAddRef(m_SeparationExplosion);
        }

        m_Companion.EffectArchetype = nullptr;
        m_Companion.Sound = nullptr;
        m_Companion.Effect = nullptr;
        m_Companion.Light = nullptr;

        // An equipment already on lights at once.
        if (m_Equip->IsActive())
            Activate();
    }

    // Retail: 0x005323c0
    CCliLightEquipFX::~CCliLightEquipFX()
    {
        // The node the host's effect list holds keeps its own references.
        m_Companion.Clear();
        // ~CClientEquip follows.
    }

    // Retail: 0x00531c20
    void CCliLightEquipFX::Notify(Event code, void* /*Param*/)
    {
        if (code == EQUIP_DEACTIVATING)
        {
            // The light leaves the host's effect list while anything of it still runs -- a live
            // effect, an active sound or a light without anim keys.
            CEffectBase const* const effect = m_Companion.Effect;
            ISoundSource* const sound = m_Companion.Sound;
            CGameLight const* const light = m_Companion.Light;
            if ((effect != nullptr && (effect->EffectFlags & EFFECT_FLAG_DEACTIVATED) == 0) ||
                (sound != nullptr && sound->IsActive() != 0) ||
                (light != nullptr && light->GetAnim().Keys == nullptr))
            {
                m_Host->RemoveEffect(&m_Companion);
            }
            return;
        }

        if (code == EQUIP_ACTIVATING)
        {
            // Nothing while any of the same three still runs, otherwise a fresh light.
            CEffectBase const* const effect = m_Companion.Effect;
            if (effect != nullptr && (effect->EffectFlags & EFFECT_FLAG_DEACTIVATED) == 0)
                return;
            ISoundSource* const sound = m_Companion.Sound;
            if (sound != nullptr && sound->IsActive() != 0)
                return;
            CGameLight const* const light = m_Companion.Light;
            if (light != nullptr && light->GetAnim().Keys == nullptr)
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

    // Retail: 0x00531cf0
    unsigned char CCliLightEquipFX::Activate()
    {
        // "The host is the player" is a raw pointer compare.
        void* const mem = EffectAlloc(sizeof(CCliEquipLight));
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
        local.rotation = hardpoint.Orient;
        local.translation = hardpoint.Position;
        long const part = external->GetParentConnector(false);
        light->Attach(m_Host, (int)part, &local);

        // The arch's CliEQLight companion, null without an equipment.
        Archetype::ICliObj* const lightArch = (m_Equip != nullptr) ? m_Equip->EquipArch()->Companion : nullptr;
        unsigned char const ok = light->Init(lightArch);
        if (ok != 0)
        {
            // A local companion {0, 0, light, 0} (its copy takes a reference), assigned into
            // m_Companion (the old contents released), then the local destroyed.
            EffectCompanion const local = {nullptr, nullptr, light, nullptr};
            if (light != nullptr)
                light->AddRef();
            m_Companion.Clear();
            m_Companion.EffectArchetype = local.EffectArchetype;
            m_Companion.Effect = local.Effect;
            if (light != nullptr)
                light->AddRef();
            m_Companion.Sound = local.Sound;
            m_Companion.Light = local.Light;
            if (light != nullptr)
                light->Release();

            m_Host->InsertEffect(&m_Companion);
        }

        // The allocation's own reference goes.
        light->Release();
        return ok;
    }

    // The factory's light arm.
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
        node->Next = sentinel;
        node->Prev = sentinel->Prev;
        node->Wrapper = wrapper;
        sentinel->Prev = node;
        if (node->Prev != nullptr)
            node->Prev->Next = node;
        EquipFXCountRef(host) = EquipFXCountRef(host) + 1;
    }

    void EquippedObjResolveExplosion(CClientGameobj* host)
    {
        // Part of the equipped object's setup: the archetype's explosion, stored with
        // SetExplosionArch.
        if (host == nullptr)
            return;
        CObject* obj = host->GetObject();
        if (obj == nullptr)
            return;
        Archetype::CRootArchetype* arch = obj->GetArchetype();
        if (arch == nullptr || arch->ExplosionArch.IsEmpty())
            return;
        Archetype::Explosion* expl = Archetype::GetExplosion(arch->ExplosionArch);
        host->SetExplosionArch(expl);
        ExplosionArchAddRef(expl);
    }

    // --- Equip-FX type wrappers ---

    // The ClientEquip base is published as CClientEquip (ClientEquipFX.h); its members are
    // defined at the end of this file.
    using CCliEquipFXBase = CClientEquip;

    // The EQUIP_DESTROYING "the player lost this" test the equipment notifies inline (shield
    // generator, engine, thruster, the launcher family): the host is the player's (a pointer
    // compare), not reaped, and its object narrowed by mask (null otherwise -- GetHitPts is
    // called on it regardless) has hit points above 0 (NaN fails).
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
            ((unsigned)host->GetObject()->ObjectClass & mask) == mask)
        {
            simple = static_cast<CSimple*>(host->GetObject());
        }
        return simple->GetHitPts() > 0.0f;
    }

    unsigned const SHIELD_DESTROYED_ID = CreateID("shield_destroyed");

    // The shield generator's client wrapper.
    struct CCliShieldGenEquipFX : CCliEquipFXBase
    {
        void Notify(Event code, void* param) override;
    };

    // Retail: 0x0052eb60
    void CCliShieldGenEquipFX::Notify(Event code, void* param)
    {
        // EQUIP_DESTROYING on the player's live host (CObject::CLASS_EQ_OBJ) queues
        // "shield_destroyed"; every code then goes to the base notify with both arguments.
        if (code == EQUIP_DESTROYING && CliEquipHostIsLivePlayer(m_Host, CObject::CLASS_EQ_OBJ))
            NNVoiceEnqueue(SHIELD_DESTROYED_ID, 0);
        CClientEquip::Notify(code, param);
    }

    // The cloaking device's client wrapper.
    struct CCliCloakEquipFX : CCliEquipFXBase
    {
        ~CCliCloakEquipFX() override;
        void Notify(Event code, void* param) override;
    };

    // Retail: 0x00531f30
    CCliCloakEquipFX::~CCliCloakEquipFX()
    {
        // No test of the host. The base destructor follows.
        long const index = m_Host->GetIndex();
        RemoveAppearanceInstanceValue((int)index);
    }

    // Retail: 0x00532010
    void CCliCloakEquipFX::Notify(Event code, void* /*Param*/)
    {
        // The base notify is never called.
        CEquip* const device = m_Equip;
        if (code == EQUIP_ACTIVATING)
        {
            // cloakout_fx on the host's root part, identity frame, no companion.
            Transform identity;
            TransformSetIdentity(identity);
            long const root = static_cast<CAttachedEquip*>(device)->GetRootIndex();
            CClientGameobj* const owner = m_Host;
            IDString fxID;
            fxID.ID = static_cast<CECloakingDevice*>(device)->CloakArch()->CloakOutFX;
            if (!fxID.IsEmpty())
            {
                CliCreateEffectOneShot(FindEffectArch(&fxID.ID), owner, (int)root,
                                       &identity, nullptr);
            }
            return;
        }
        if (code == EQUIP_DEACTIVATING)
        {
            // cloakin_fx in world space at the host's transform with its velocity, no
            // companion.
            RemoveAppearanceInstanceValue((int)m_Host->GetIndex());
            Vector const velocity = m_Host->GetVelocity();
            Transform const& hostXform = m_Host->GetTransform();
            IDString fxID;
            fxID.ID = static_cast<CECloakingDevice*>(device)->CloakArch()->CloakInFX;
            if (!fxID.IsEmpty())
            {
                CliCreateEffectWorldOneShot(FindEffectArch(&fxID.ID),
                                            &hostXform,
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

    unsigned const SHIELD_DEACTIVATED_ID = CreateID("shield_deactivated");
    unsigned const SHIELD_ACTIVATED_ID = CreateID("shield_activated");
    unsigned const SHIELD_FAILED_ID = CreateID("nnv_shield_failed");
    unsigned const SHIELD_RESTORED_ID = CreateID("shield_restored");

    // The shield's client wrapper. The equipped object's hit handlers reach OnCollisionHit /
    // OnMunitionHit on the wrapper of a shield sub-object.
    struct CCliShieldEquipFX : CCliEquipFXBase
    {
        ~CCliShieldEquipFX() override;
        void Notify(Event code, void* param) override;
        // The collapse / rebuilt sound archetypes looked up and acquired again (neither is
        // released or cleared first).
        virtual void ReloadSounds();
        // Both released, neither cleared.
        virtual void ReleaseSounds();
        // A collision on the shield bubble. hitInfo gives the hit point and the surface normal;
        // the third argument is not read.
        virtual void OnCollisionHit(ClientCollisionRecord const* hitInfo, CClientGameobj* other,
                                    void const* unused);
        // A munition hitting the shield bubble.
        virtual void OnMunitionHit(ClientCollisionRecord const* hitInfo, CClientGameobj* munition);

        // The body both the constructor and ReloadSounds run.
        void LoadSounds();

        // Factory arm; null on a failed allocation.
        static CCliShieldEquipFX* Construct(CEquip* equip, CClientGameobj* host);

    private:
        Archetype::ISound* m_CollapseSound; // the generator companion's collapse sound, acquired
        Archetype::ISound* m_RebuiltSound;  // the generator companion's rebuilt sound, acquired
    };

    // The dominant generator's companion as every shield function reads it: m_Equip, its
    // dominant generator archetype (read with no cast) and that archetype's companion (a
    // CCliShieldGeneratorArchetype), null when any link is.
    Archetype::ICliObj* CliShieldGenCompanion(CEquip* equip)
    {
        if (equip == nullptr)
            return nullptr;
        Archetype::CShieldGeneratorArchetype* const gen = static_cast<CEShield*>(equip)->GetDominantGenArch();
        if (gen == nullptr)
            return nullptr;
        return gen->Companion;
    }

    void CCliShieldEquipFX::LoadSounds()
    {
        // The generator companion's collapse / rebuilt sounds, acquired with no test of the
        // lookup.
        Archetype::ICliObj* const comp = CliShieldGenCompanion(m_Equip);
        if (comp == nullptr)
            return;
        Archetype::CCliShieldGeneratorArchetype const* const gen =
            static_cast<Archetype::CCliShieldGeneratorArchetype const*>(comp);
        IDString const* const collapse = &gen->GetCollapseSound();
        if (!collapse->IsEmpty())
        {
            m_CollapseSound = LookupClientSoundArch(collapse);
            m_CollapseSound->Acquire();
        }
        IDString const* const rebuilt = &gen->GetRebuiltSound();
        if (!rebuilt->IsEmpty())
        {
            m_RebuiltSound = LookupClientSoundArch(rebuilt);
            m_RebuiltSound->Acquire();
        }
    }

    // Retail: 0x0052e350
    void CCliShieldEquipFX::ReloadSounds()
    {
        // The constructor's lookup, as is.
        LoadSounds();
    }

    // Retail: 0x0052e3c0
    void CCliShieldEquipFX::ReleaseSounds()
    {
        if (m_CollapseSound != nullptr)
            m_CollapseSound->Release();
        if (m_RebuiltSound != nullptr)
            m_RebuiltSound->Release();
    }

    // Retail: 0x0052e2e0
    CCliShieldEquipFX::~CCliShieldEquipFX()
    {
        // The releases of ReleaseSounds (neither pointer cleared), then the base destructor.
        if (m_CollapseSound != nullptr)
            m_CollapseSound->Release();
        if (m_RebuiltSound != nullptr)
            m_RebuiltSound->Release();
    }

    // The play key both shield sounds are played with: the flag byte with its low three bits
    // cleared and bit 1 set (positional; the upper bits are whatever the stack held in the
    // original, zero here), the position, everything else zero. pos is the position of the
    // shield's world frame, copied as it is.
    void CliShieldPlayAt(Archetype::ISound* sound, Vector const& pos)
    {
        SoundPlayKey key = {};
        key.Flags = 2;
        key.Position = pos;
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

    // Retail: 0x0052e3e0
    void CCliShieldEquipFX::Notify(Event code, void* param)
    {
        // Every path ends in the base notify with a null param, whatever came in.
        switch (code)
        {
        case EQUIP_ACTIVATING:
            // The player's host (a pointer compare only).
            if (static_cast<IObjRW*>(m_Host) == GetPlayerObjRW())
                NNVoiceEnqueue(SHIELD_ACTIVATED_ID, 0);
            break;
        case EQUIP_DEACTIVATING:
        {
            // The player's host whose ship (null when it is not one; IsLaunching is called with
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
            // *(bool*)param and a rebuilt sound -> played at the shield's world position.
            unsigned char const* const flag = static_cast<unsigned char const*>(param);
            if (*flag != 0 && m_RebuiltSound != nullptr)
            {
                CliShieldPlayAt(m_RebuiltSound, CliShieldWorldFrame(m_Equip)->translation);
            }
            // Then the host's own INotify with the same code and param.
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
                    &static_cast<Archetype::CCliShieldGeneratorArchetype const*>(comp)->GetCollapseParticle();
                Vector const velocity = m_Equip->GetOwner()->GetVelocity();
                if (!particle->IsEmpty())
                {
                    CliCreateEffectWorldOneShot(FindEffectArch(&particle->ID), frame, &velocity,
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
            // Every other code.
            break;
        }
        CClientEquip::Notify(code, nullptr);
    }

    // Retail: 0x0052e760
    void CCliShieldEquipFX::OnCollisionHit(ClientCollisionRecord const* hitInfo, CClientGameobj* other,
                                           void const* /*Unused*/)
    {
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
        // The companion is re-read (null tests again) to pick the hit effect.
        EffectArch* const hitArch = Archetype::CliShieldGeneratorPickHitEffect(comp, damage);
        EffectCompanion companion = {nullptr, nullptr, nullptr, nullptr};
        m_Host->SpawnSurfaceHitEffect(other->GetID(), hitArch, &hitInfo->Point, &hitInfo->SurfaceNormal, &companion);
        // Never runs, as in the original: SpawnSurfaceHitEffect never writes its companion
        // argument, so the effect stays null.
        CEffectBase* const effect = companion.Effect;
        if (effect != nullptr)
        {
            effect->SetIntensity(m_Equip->GetRelativeHealth());
        }
        companion.Clear();
    }

    // Retail: 0x0052e8c0
    void CCliShieldEquipFX::OnMunitionHit(ClientCollisionRecord const* hitInfo, CClientGameobj* munition)
    {
        Archetype::ICliObj* const comp = CliShieldGenCompanion(m_Equip);
        if (comp == nullptr)
            return;
        // The munition's CObject::CLASS_PROJECTILE object (no null test before the archetype
        // read).
        CObject* const munObject = munition->GetObject();
        CObject* shot7 = nullptr;
        if (munObject != nullptr && IsObjectClass(munObject, CObject::CLASS_PROJECTILE))
            shot7 = munObject;
        Archetype::CMunitionArchetype const* const munArch =
            static_cast<Archetype::CMunitionArchetype const*>(shot7->GetArchetype());
        float const damage =
            munArch->HullDamage * ShieldEquipConsts::g_HullDamageFactor + munArch->EnergyDamage;
        EffectArch* const hitArch = Archetype::CliShieldGeneratorPickHitEffect(comp, damage);
        // Keyed by the shot's owner (the object as a munition, no test before the read).
        EffectCompanion companion = {nullptr, nullptr, nullptr, nullptr};
        CProjectile const* const shot = ObjectCast<CProjectile>(munObject, CObject::CLASS_MUNITION);
        m_Host->SpawnSurfaceHitEffect(shot->GetOwner(), hitArch, &hitInfo->Point, &hitInfo->SurfaceNormal, &companion);
        // As in OnCollisionHit (never runs: the slot stays null).
        CEffectBase* const effect = companion.Effect;
        if (effect != nullptr)
        {
            effect->SetIntensity(m_Equip->GetRelativeHealth());
        }
        // A random live effect of the munition archetype's companion.
        EffectArch* const liveEffect =
            Archetype::CliMunitionPickLiveEffect(shot7->GetArchetype()->Companion);
        // The CObject::CLASS_OBJECT object's velocity (no test).
        CObject* shot1 = nullptr;
        if (munObject != nullptr && IsObjectClass(munObject, CObject::CLASS_OBJECT))
            shot1 = munObject;
        Vector const velocity = shot1->GetVelocity();
        m_Host->SpawnSplashHitEffect(liveEffect, &hitInfo->Point, &hitInfo->SurfaceNormal, &velocity, nullptr);
        companion.Clear();
    }

    // The thruster's client wrapper (CliThruster.cpp).
    struct CCliThrusterEquipFX : CCliEquipFXBase
    {
        ~CCliThrusterEquipFX() override;
        void Notify(Event code, void* param) override;

        // The effect companion {archetype, sound, effect, light} that CliCreateEffectOneShot
        // fills with the exhaust particle.
        EffectCompanion Companion;
    };

    // The attached-FX equipment's client wrapper.
    struct CCliAttachedFXEquipFX : CCliEquipFXBase
    {
        CCliAttachedFXEquipFX(CEquip* equipParam, CClientGameobj* hostParam);
        ~CCliAttachedFXEquipFX() override;
        void Notify(Event code, void* param) override;
        bool Update(float dt) override;

    private:
        // The effect companion {archetype, sound, effect, light} that CliCreateEffectOneShot
        // fills.
        EffectCompanion m_Companion;
    };

    // The repair droid's client wrapper.
    struct CCliRepairDroidEquipFX : CCliEquipFXBase
    {
        ~CCliRepairDroidEquipFX() override;
        void Notify(Event code, void* param) override;
        // Factory arm; null on a failed allocation.
        static CCliRepairDroidEquipFX* Construct(CEquip* equip, CClientGameobj* host);

    private:
        // The effect companion {archetype, sound, effect, light} that CliCreateEffectOneShot
        // fills on activation.
        EffectCompanion m_Companion;
    };

    // The internal-FX equipment's client wrapper. Update is the base's.
    struct CCliInternalFXEquipFX : CCliEquipFXBase
    {
        ~CCliInternalFXEquipFX() override;
        void Notify(Event code, void* param) override;
        // Factory arm; null on a failed allocation.
        static CCliInternalFXEquipFX* Construct(CEquip* equip, CClientGameobj* host);

    private:
        ISoundSource* m_Voice; // a Source3D looping on the companion's use sound
    };

    // The tractor's client wrapper.
    struct CCliTractorEquipFX : CCliEquipFXBase
    {
        ~CCliTractorEquipFX() override;
        void Notify(Event code, void* param) override;
        // A fresh tractor beam effect into m_BeamCompanion and the host's effect list.
        unsigned char StartBeam();
        void DropLoot(unsigned lootID, int units);
        // Factory arm; null on a failed allocation.
        static CCliTractorEquipFX* Construct(CEquip* equip, CClientGameobj* host);

    private:
        EffectCompanion m_BeamCompanion; // {0, 0, the CCliTractorBeam, 0} (StartBeam)
        // The operating_effect one-shot (EQUIP_ACTIVATING).
        EffectCompanion m_OperatingCompanion;
        EffectArch* m_OperatingEffect; // the companion's operating_effect, AddRef(1)
        // The companion's tractor_complete_snd, looked up and acquired.
        Archetype::ISound* m_CompleteSound;
    };

    struct CliEngineNozzleSlot
    {
        unsigned short SubObjID;
        CParticleEffect* TrailFX;   // from the companion's flame effect
        CParticleEffect* CruiseFX;  // from the companion's trail effect (NPC or player)

        // The slot's destructor body: the cruise reference, then the trail reference.
        void Destruct();
    };

    // The engine wrapper's nozzle slots. The original's element copy on a reallocation (id,
    // AddRef on both effects) paired with the destroy of the old buffer (release both) leaves
    // every reference count as it was, which is what a bitwise relocation of these plain
    // slots does too. The destructor releases every slot, when the engine constructor unwinds
    // and at the end of the engine destructor. A member with its own destructor, so every exit
    // runs it.
    struct CliEngineNozzleVector
    {
        CliEngineNozzleVector()
        {
        }
        ~CliEngineNozzleVector();
        CliEngineNozzleVector(CliEngineNozzleVector const&) = delete;
        CliEngineNozzleVector& operator=(CliEngineNozzleVector const&) = delete;

        // [first, last) of the slots, as retail's loops walk them.
        CliEngineNozzleSlot* First()
        {
            return Slots.data();
        }
        CliEngineNozzleSlot* Last()
        {
            return Slots.data() + Slots.size();
        }

        std::vector<CliEngineNozzleSlot> Slots;
    };

    // Slots of CCliEngineEquipFX::m_SoundEmitters, in the order of
    // Archetype::CCliEngineArchetype::SOUND_CUES.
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

    // The engine's client wrapper: the exhaust effects on the nozzles and the engine sounds.
    struct CCliEngineEquipFX : CCliEquipFXBase
    {
        CCliEngineEquipFX(CEquip* inEquip, CClientGameobj* inHost);
        ~CCliEngineEquipFX() override;
        void Notify(Event code, void* param) override;
        bool Update(float dt) override;
        // The rumble / character / cruise loop sounds.
        void UpdateSound(float throttle, float dt);

    private:
        CliEngineNozzleVector m_Nozzles;
        float m_FXThrottle;                // the throttle the effects follow (Update)
        float m_ThrottleSteadyTime;         // seconds m_FXThrottle has not moved
        float m_CruiseTime;                 // seconds the cruise loop has played
        float m_AttenMod;                   // the character loop's attenuation offset
        float m_CruiseSpeed;
        CruiseState m_CruiseState;          // the state last received from the engine
        ISoundSource* m_SoundEmitters[ENGINE_SOUND_COUNT];   // one per EngineSound, null when the cue is missing
        EffectArch* m_TrailEffect;         // the companion's cruise disrupt effect

        // The average nozzle position in the host's frame, added into outPos;
        // returns how many nozzles resolved.
        int AvgNozzleLocalPos(Vector* outPos);
        // Stop, release and clear every sound emitter.
        void ReleaseSoundEmitters();
        // The nine sound emitters at the nozzles' average.
        void SoundInit();
        // One nozzle slot with a trail and a cruise effect per resolved nozzle.
        void AttachExhaustEffects();
        // EQUIP_ACTIVATING passes 0, EQUIP_DEACTIVATING passes 1.
        void SetActiveSounds(unsigned char deactivating);
        // ENGINE_CRUISE_STATE_CHANGED, the new cruise state.
        void SetCruiseState(CruiseState state);
        // ARCH_GROUP_DESTROYED: every emitter re-seated on the nozzles that are left.
        void RepositionSounds();
        // push_back of an empty slot; returns the new slot (the caller overwrites it).
        CliEngineNozzleSlot* PushNozzle();
        // erase(begin, end) on m_Nozzles.
        void ClearNozzles();
    };

    unsigned char const g_EngineSoundLoop[ENGINE_SOUND_COUNT] = {1, 0, 1, 0, 0, 1, 0, 0, 0};

    // AvgNozzleLocalPos's lazily acquired 3DMathEngine.
    CI3DMathEngine* g_EngineNozzleMath = nullptr;

    // The average nozzle position in the HOST's frame. Adds into *outPos (the callers zero it)
    // and returns how many nozzles resolved.
    // Retail: 0x00528d70
    int CCliEngineEquipFX::AvgNozzleLocalPos(Vector* outPos)
    {
        // The equipment's nozzle vector (read with no class test): no element returns 0 with
        // *outPos untouched.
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
                cur->ParentInstance);
            if (g_EngineNozzleMath == nullptr)
                g_EngineNozzleMath = Acquire3DMathEngine();
            Transform combined;
            g_EngineNozzleMath->MulTransform(combined, *instance, hpXform);
            Transform const world = combined;

            // The inverse of the host's transform: rotation transposed, position -(M^T * P).
            Transform const& hostFrame = m_Host->GetTransform();
            Matrix const& hostRotation = hostFrame.rotation;
            Vector hostPos;
            hostPos = hostFrame.translation;
            Vector rotated;
            ShipTransposeRotate(rotated, hostRotation, hostPos);
            Transform inverse;
            for (int row = 0; row < 3; ++row)
            {
                for (int col = 0; col < 3; ++col)
                    inverse.rotation.e[row][col] = hostRotation.e[col][row];
            }
            inverse.translation.x = -rotated.x;
            inverse.translation.y = -rotated.y;
            inverse.translation.z = -rotated.z;

            // local = inverse * world; its position is added into *outPos.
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

        // The original has no test for 0 before 1.0 / count: with nozzles but none resolved the
        // zero sums are multiplied by +inf and NaN goes on to the sound emitters. Here the
        // result is 0 with *outPos untouched (zero), as for an engine without nozzles above.
        if (count == 0)
            return 0;
        double const inv = 1.0 / (double)count;
        outPos->x = (float)(inv * (double)outPos->x);
        outPos->y = (float)(inv * (double)outPos->y);
        outPos->z = (float)(inv * (double)outPos->z);
        return count;
    }

    // Start(arch, 0) on the emitter's own stored archetype.
    void CliEngineStartEmitter(ISoundSource* emitter)
    {
        emitter->Start(GetClientEquipSoundEmitterArch(emitter), 0);
    }

    // The "restart" idiom: IsActive -> SetStartOffset(0), else Start.
    void CliEngineRestartEmitter(ISoundSource* emitter)
    {
        if (emitter->IsActive())
            emitter->SetStartOffset(0);
        else
            CliEngineStartEmitter(emitter);
    }

    // Retail: 0x005295d0
    void CCliEngineEquipFX::ReleaseSoundEmitters()
    {
        // Every emitter in order, each when set: Stop, Release, clear (every slot is also
        // cleared on the null path).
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

    // Retail: 0x00528f90
    void CCliEngineEquipFX::SoundInit()
    {
        // No nozzle resolved and the archetype not indestructible (read with no class test)
        // ends here.
        Vector nozzleAvg = {0.0f, 0.0f, 0.0f};
        int const nozzleCount = AvgNozzleLocalPos(&nozzleAvg);
        if (nozzleCount == 0 &&
            !static_cast<Archetype::CEngineArchetype const*>(m_Equip->EquipArch())->Indestructible)
        {
            return;
        }
        if (DALib::g_Sound == nullptr)
            return;

        // Identity orientation, the average as the position.
        Transform poseXform;
        TransformSetIdentity(poseXform);
        poseXform.translation = nozzleAvg;

        // The companion (a null equipment gives a null companion that is read anyway): the
        // inside / outside sound cone angles as unsigned ints to float, the outside cone
        // attenuation as it is.
        Archetype::CCliEngineArchetype const* const comp = static_cast<Archetype::CCliEngineArchetype const*>(
            m_Equip != nullptr ? m_Equip->EquipArch()->Companion : nullptr);
        float const coneInner = (float)(long long)comp->GetInsideSoundCone();
        float const coneOuter = (float)(long long)comp->GetOutsideSoundCone();
        float const coneOutsideVol = comp->GetOutsideConeAttenuation();

        // Per cue, in slot order: a found archetype gets an emitter; the slot
        // takes the emitter or null. Every emitter but engine_kill, cruise_disrupt and
        // cruise_backfire gets the cone; the host's index is read per emitter.
        static unsigned char const ENGINE_SOUND_CONE[ENGINE_SOUND_COUNT] = {1, 1, 1, 0, 1, 1, 1, 0, 0};
        for (int index = 0; index < ENGINE_SOUND_COUNT; ++index)
        {
            IDString const* const cue = &(comp->*Archetype::CCliEngineArchetype::SOUND_CUES[index]);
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

    // push_back of an empty slot on the nozzle vector. On a reallocation the original
    // copy-constructs the old slots across (id, AddRef on both effects) and destroys the
    // originals (release both), which leaves every count as it was -- std::vector relocates
    // the plain slots as they are.
    // The new slot is the empty value: both effects null (its id is a stray stack word the
    // caller overwrites; 0 here).
    CliEngineNozzleSlot* CCliEngineEquipFX::PushNozzle()
    {
        CliEngineNozzleSlot empty;
        empty.SubObjID = 0;
        empty.TrailFX = nullptr;
        empty.CruiseFX = nullptr;
        m_Nozzles.Slots.push_back(empty);
        return &m_Nozzles.Slots.back();
    }

    // The reference store both arms of AttachExhaustEffects inline: when the effect is not
    // already the slot's, release the old one (clear), store it and AddRef.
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

    // One slot per nozzle whose hardpoint resolves, with a trail and a cruise particle effect.
    // Retail: 0x00528980
    void CCliEngineEquipFX::AttachExhaustEffects()
    {
        // A null equipment gives a null companion that is read anyway.
        Archetype::CCliEngineArchetype const* const comp = static_cast<Archetype::CCliEngineArchetype const*>(
            m_Equip != nullptr ? m_Equip->EquipArch()->Companion : nullptr);
        EffectArch* trailArch = nullptr;
        EffectArch* cruiseNpcArch = nullptr;
        EffectArch* cruisePlayerArch = nullptr;
        IDString const* const flameID = &comp->GetFlameEffect();
        if (!flameID->IsEmpty())
            trailArch = FindEffectArch(&flameID->ID);
        // The player's engine (host id against GetPlayerCharacterID) takes the player trail
        // effect, every other the plain trail effect.
        if (m_Host->GetID() != GetPlayerCharacterID())
        {
            IDString const* const trailID = &comp->GetTrailEffect();
            if (!trailID->IsEmpty())
                cruiseNpcArch = FindEffectArch(&trailID->ID);
        }
        else
        {
            IDString const* const trailPlayerID = &comp->GetTrailEffectPlayer();
            if (!trailPlayerID->IsEmpty())
                cruisePlayerArch = FindEffectArch(&trailPlayerID->ID);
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

            // An empty slot appended, then it takes the nozzle's SubObjID.
            CliEngineNozzleSlot* const slot = PushNozzle();
            slot->SubObjID = cur->SubObjID;
            Transform const* const local = &hpXform;
            int const part = (int)cur->ParentInstance;

            // Trail: a failed allocation leaves null, used anyway; the creation reference is
            // dropped either way.
            if (trailArch != nullptr)
            {
                CParticleEffect* const effect = ParticleEffectCreate();
                effect->Attach(m_Host, part, local);
                if (effect->Start(trailArch) != 0)
                    CliEngineAssignParticleRef(slot->TrailFX, effect);
                effect->Release();
            }
            // Cruise: the NPC arch makes a cruise particle effect (ParticleEffectCreateCruise),
            // the player's arch a plain one.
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
                CliEngineAssignParticleRef(slot->CruiseFX, cruise);
            cruise->Release();
        }
    }

    struct CCliTradeLaneEquipFX;

    // One TLR joint channel: an AnimDB::CVChannel carrying the engine child instance (-1 =
    // none) and the wrapper whose spin angle it drives.
    struct CTradeLaneRingChannel : AnimDB::CVChannel
    {
        // The owner's spin angle in radians as joint parameter 0 of GetID()'s instance. dt is
        // not read.
        void Tick(float dt) override;
        // The original shares this body with other channels.
        int GetID() const override;

        int ChildIndex;
        CCliTradeLaneEquipFX* Owner;            // set by FindTlrHardpoints
    };

    // The trade lane ring's client wrapper: spins the TLR_Left / TLR_Right rings and attaches
    // the lane and shield effects. Notify is the base's.
    struct CCliTradeLaneEquipFX : CCliEquipFXBase
    {
        ~CCliTradeLaneEquipFX() override;
        bool Update(float dt) override;
        // Factory arm (EQUIP_TYPE_TRADE_LANE); null on a failed allocation.
        static CCliTradeLaneEquipFX* Construct(CEquip* equip, CClientGameobj* host);

        float GetSpinAngle() const { return m_SpinAngle; }
        int GetShipsUsingLane() const { return m_ShipsUsingLane; }
        // One ship more / fewer using the lane.
        void AddShipUsingLane() { m_ShipsUsingLane = m_ShipsUsingLane + 1; }
        void RemoveShipUsingLane() { m_ShipsUsingLane = m_ShipsUsingLane - 1; }

    private:
        CTradeLaneRingChannel m_TlrLeft;
        CTradeLaneRingChannel m_TlrRight;
        float m_SpinAngle;                        // degrees, wrapped to (.., 360]
        float m_SpinSpeed;                        // degrees/s, starts at the companion's spin_max
        // Ships using the lane -- zeroed by the constructor, stepped +/-1 by the solar's lane
        // switch; Update spins the rings up while it is 0 and down otherwise.
        int m_ShipsUsingLane;

    public:
        // The TLR_Left / TLR_Right joint channels.
        void FindTlrHardpoints();
        // The lane and shield effects.
        void AttachLaneEffects();
    };

    float const TRADE_LANE_DEG_TO_RAD = 0.01745329238474369f;

    // Retail: 0x00516cd0
    void CTradeLaneRingChannel::Tick(float /*Dt*/)
    {
        float const radians = Owner->GetSpinAngle() * TRADE_LANE_DEG_TO_RAD;
        int const id = GetID();
        DALib::g_Engine->SetJointParams(id, 0,
                                      &radians);
    }

    // Retail: 0x004313f0
    int CTradeLaneRingChannel::GetID() const
    {
        return ChildIndex;
    }

    // Walk the engine's GetRelatedInstance(owner root, 0, cursor) for TLR_Left/Right.
    // Retail: 0x00516af0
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
            if (name != nullptr && name->Name != nullptr)
                text = name->Name;
            int const childID = (int)child;
            if (std::strcmp(text, "TLR_Right") == 0)
            {
                m_TlrRight.ChildIndex = childID;
                m_TlrRight.Owner = this;
                if (m_TlrLeft.ChildIndex != -1)
                    return;
            }
            else if (std::strcmp(text, "TLR_Left") == 0)
            {
                m_TlrLeft.ChildIndex = childID;
                m_TlrLeft.Owner = this;
                if (m_TlrRight.ChildIndex != -1)
                    return;
            }
            child = DALib::g_Engine->GetRelatedInstance(root, 0, child);
        }
    }

    // No test of m_Host, m_Equip, arch or companion. The lane effect goes on
    // HpRightLane then HpLeftLane (each tried on its own), the shield effect on HpShield01. Every
    // effect is attached to the root index, not the hardpoint handle FindHardpointPS wrote
    // (that out value is unused).
    // Retail: 0x00516d10
    void CCliTradeLaneEquipFX::AttachLaneEffects()
    {
        CClientGameobj* const host = m_Host;
        long const root = host->GetIndex();
        Archetype::CCliTradeLaneArchetype* const comp =
            static_cast<Archetype::CCliTradeLaneArchetype*>(m_Equip->EquipArch()->Companion);

        EffectArch* const laneFX = FindEffectArch(&comp->RingTube.ID);
        if (laneFX != nullptr)
        {
            long hpHandle = 0;
            HardpointInfo hpInfo;
            Transform xform;
            if (FindHardpointPS(root, "HpRightLane", hpHandle, hpInfo))
            {
                xform.rotation = hpInfo.Orient;
                xform.translation = hpInfo.Position;
                CliCreateEffectOneShot(laneFX, host, (int)root, &xform, nullptr);
            }
            if (FindHardpointPS(root, "HpLeftLane", hpHandle, hpInfo))
            {
                xform.rotation = hpInfo.Orient;
                xform.translation = hpInfo.Position;
                CliCreateEffectOneShot(laneFX, host, (int)root, &xform, nullptr);
            }
        }

        EffectArch* const shieldFX = FindEffectArch(&comp->RingShield.ID);
        if (shieldFX == nullptr)
            return;

        long hpHandle = 0;
        HardpointInfo hpInfo;
        if (!FindHardpointPS(root, "HpShield01", hpHandle, hpInfo))
            return;

        Transform xform;
        xform.rotation = hpInfo.Orient;
        xform.translation = hpInfo.Position;
        CliCreateEffectOneShot(shieldFX, host, (int)root, &xform, nullptr);
    }

    // Retail: 0x0052eb10
    CCliShieldGenEquipFX* CliShieldGenEquipFXConstruct(CEquip* equip, CClientGameobj* host)
    {
        // Factory arm; null on a failed allocation.
        CCliShieldGenEquipFX* wrapper = new (std::nothrow) CCliShieldGenEquipFX();
        if (wrapper == nullptr)
            return nullptr;
        wrapper->BaseFill(equip, host);
        return wrapper;
    }

    // Retail: 0x00531e80
    CCliCloakEquipFX* CliCloakEquipFXConstruct(CEquip* equip, CClientGameobj* host)
    {
        // Factory arm; null on a failed allocation.
        CCliCloakEquipFX* wrapper = new (std::nothrow) CCliCloakEquipFX();
        if (wrapper == nullptr)
            return nullptr;
        wrapper->BaseFill(equip, host);
        return wrapper;
    }

    // Retail: 0x00532800
    CCliRepairDroidEquipFX* CCliRepairDroidEquipFX::Construct(CEquip* equip, CClientGameobj* host)
    {
        // Factory arm; null on a failed allocation.
        CCliRepairDroidEquipFX* wrapper = new (std::nothrow) CCliRepairDroidEquipFX();
        if (wrapper == nullptr)
            return nullptr;
        wrapper->BaseFill(equip, host);
        wrapper->m_Companion.EffectArchetype = nullptr;
        wrapper->m_Companion.Sound = nullptr;
        wrapper->m_Companion.Effect = nullptr;
        wrapper->m_Companion.Light = nullptr;
        return wrapper;
    }

    unsigned const REPAIR_DROID_ACTIVATED_ID = CreateID("repair_droid_activated");
    unsigned const REPAIR_DROID_DEACTIVATED_ID = CreateID("repair_droid_deactivated");
    unsigned const REPAIR_DROID_EXHAUSTED_ID = CreateID("repair_droid_exhausted");

    // Retail: 0x005328e0
    CCliRepairDroidEquipFX::~CCliRepairDroidEquipFX()
    {
        // The base destructor follows.
        m_Companion.Clear();
    }

    // Retail: 0x00532980
    void CCliRepairDroidEquipFX::Notify(Event code, void* /*Param*/)
    {
        // The base notify is never called.
        if (code == EQUIP_ACTIVATING)
        {
            CliEffectCompanionArmStop(&m_Companion);
            m_Companion.Clear();
            // The companion archetype is null without an equipment and read anyway.
            Transform identity;
            TransformSetIdentity(identity);
            Archetype::CCliRepairDroidArchetype const* const comp = static_cast<Archetype::CCliRepairDroidArchetype const*>(
                m_Equip != nullptr ? m_Equip->EquipArch()->Companion : nullptr);
            long const index = m_Host->GetIndex();
            CClientGameobj* const owner = m_Host;
            IDString const* const fxID = &comp->GetActiveEffect();
            if (!fxID->IsEmpty())
            {
                CliCreateEffectOneShot(FindEffectArch(&fxID->ID), owner, (int)index,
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
            // No test of m_Equip.
            m_Equip->NotifyDisconnecting(this);
            m_Equip = nullptr;
        }
    }

    // Retail: 0x0052e200
    CCliShieldEquipFX* CCliShieldEquipFX::Construct(CEquip* equip, CClientGameobj* host)
    {
        // Factory arm; null on a failed allocation. LoadSounds reads the dominant generator
        // with no cast, as every shield function does.
        CCliShieldEquipFX* wrapper = new (std::nothrow) CCliShieldEquipFX();
        if (wrapper == nullptr)
            return nullptr;
        wrapper->BaseFill(equip, host);
        wrapper->m_CollapseSound = nullptr;
        wrapper->m_RebuiltSound = nullptr;
        wrapper->LoadSounds();
        return wrapper;
    }

    // Retail: 0x0052f540
    CCliTractorEquipFX* CCliTractorEquipFX::Construct(CEquip* equip, CClientGameobj* host)
    {
        // Factory arm; null on a failed allocation.
        CCliTractorEquipFX* wrapper = new (std::nothrow) CCliTractorEquipFX();
        if (wrapper == nullptr)
            return nullptr;
        wrapper->BaseFill(equip, host);
        wrapper->m_BeamCompanion.EffectArchetype = nullptr;
        wrapper->m_OperatingCompanion.EffectArchetype = nullptr;
        wrapper->m_BeamCompanion.Sound = nullptr;
        wrapper->m_OperatingCompanion.Sound = nullptr;
        wrapper->m_BeamCompanion.Effect = nullptr;
        wrapper->m_OperatingCompanion.Effect = nullptr;
        wrapper->m_BeamCompanion.Light = nullptr;
        wrapper->m_OperatingCompanion.Light = nullptr;
        wrapper->m_OperatingEffect = nullptr;
        wrapper->m_CompleteSound = nullptr;

        // Each use re-reads the companion archetype (null without an equipment), and the
        // operating_effect / tractor_complete_snd address is taken either way.
        Archetype::CCliTractorArchetype const* const comp = static_cast<Archetype::CCliTractorArchetype const*>(
            wrapper->GetEquip() != nullptr ? wrapper->GetEquip()->EquipArch()->Companion : nullptr);
        IDString const* const operating = &comp->GetOperatingEffect();
        if (!operating->IsEmpty())
        {
            wrapper->m_OperatingEffect = FindEffectArch(&operating->ID);
            wrapper->m_OperatingEffect->AddRef(1);
        }
        // tractor_complete_snd, acquired with no test of the lookup.
        IDString const* const complete = &comp->GetCompleteSound();
        if (!complete->IsEmpty())
        {
            wrapper->m_CompleteSound = LookupClientSoundArch(complete);
            wrapper->m_CompleteSound->Acquire();
        }
        return wrapper;
    }

    unsigned const TRACTOR_FAILURE_VOICE_ID = CreateID("nnv_tractor_failure");
    unsigned const TARGET_OUT_OF_RANGE_VOICE_ID = CreateID("target_out_of_range");

    // Retail: 0x0052f660
    CCliTractorEquipFX::~CCliTractorEquipFX()
    {
        if (m_OperatingEffect != nullptr)
            m_OperatingEffect->Release();
        // Not cleared.
        if (m_CompleteSound != nullptr)
            m_CompleteSound->Release();
        // The two companions in reverse member order.
        m_OperatingCompanion.Clear();
        m_BeamCompanion.Clear();
        // The base destructor follows.
    }

    // Retail: 0x0052fa10
    unsigned char CCliTractorEquipFX::StartBeam()
    {
        // A failed allocation leaves null, used anyway.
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

            // A second local {0, 0, beam, 0} assigned into m_BeamCompanion (the old contents released),
            // then the local released.
            if (beam != nullptr)
                beam->AddRef();
            m_BeamCompanion.Clear();
            m_BeamCompanion.Effect = beam;
            if (beam != nullptr)
                beam->AddRef();
            m_BeamCompanion.Sound = nullptr;
            m_BeamCompanion.Light = nullptr;
            if (beam != nullptr)
                beam->Release();
        }
        // The allocation's own reference, no test.
        beam->Release();
        return ok;
    }

    // Retail: 0x0052f9a0
    void CCliTractorEquipFX::DropLoot(unsigned lootID, int units)
    {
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

    // Retail: 0x0052f740
    void CCliTractorEquipFX::Notify(Event code, void* param)
    {
        // Every arm ends in the base notify with both arguments.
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
            // flag bits are stack garbage in the original, zero here); no test of the archetype.
            Vector const source = static_cast<CETractor*>(m_Equip)->GetSourcePos();
            SoundPlayKey key = {};
            key.Flags = 2;
            key.Position = source;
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
            // The same with exactly one arm active and the arm's own error code (param is the
            // TractorArm).
            CETractor* const tractor = static_cast<CETractor*>(m_Equip);
            if (static_cast<IObjRW*>(m_Host) != GetPlayerObjRW())
                break;
            if (tractor->CountActiveArms() != 1)
                break;
            int const failure = (int)static_cast<TractorArm const*>(param)->ErrorCode;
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

    // Retail: 0x0052ec40
    CCliThrusterEquipFX* CliThrusterEquipFXConstruct(CEquip* equip, CClientGameobj* host)
    {
        // Factory arm; null on a failed allocation.
        CCliThrusterEquipFX* wrapper = new (std::nothrow) CCliThrusterEquipFX();
        if (wrapper == nullptr)
            return nullptr;
        wrapper->BaseFill(equip, host);
        wrapper->Companion.EffectArchetype = nullptr;
        wrapper->Companion.Sound = nullptr;
        wrapper->Companion.Effect = nullptr;
        wrapper->Companion.Light = nullptr;

        // The companion archetype, no tests; hp_particles is a char pointer.
        Archetype::CCliEQThrusterArchetype const* const comp =
            static_cast<Archetype::CCliEQThrusterArchetype const*>(equip->EquipArch()->Companion);
        char const* const hpName = comp->GetHPParticles().Value;
        if (hpName[0] == '\0')
            return wrapper;
        IDString const* const particles = &comp->GetParticles();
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
        xform.rotation = hpInfo.Orient;
        xform.translation = hpInfo.Position;
        // Particles tested again, as in the original.
        if (particles->IsEmpty())
            return wrapper;
        // The hardpoint handle is passed as the part index.
        CliCreateEffectOneShot(FindEffectArch(&particles->ID), host, (int)hpHandle,
                               &xform, &wrapper->Companion);
        return wrapper;
    }

    unsigned const THRUSTER_DESTROYED_ID = CreateID("thruster_destroyed");

    // Retail: 0x0052edc0
    CCliThrusterEquipFX::~CCliThrusterEquipFX()
    {
        // The base destructor follows.
        Companion.Clear();
    }

    // Retail: 0x0052ee40
    void CCliThrusterEquipFX::Notify(Event code, void* param)
    {
        // Every arm ends in the base notify with both arguments.
        switch (code)
        {
        case EQUIP_DESTROYING:
            if (CliEquipHostIsLivePlayer(m_Host, CObject::CLASS_SHIP))
                NNVoiceEnqueue(THRUSTER_DESTROYED_ID, 0);
            m_Host->RemoveEffect(&Companion);
            break;
        case EQUIP_ACTIVATING:
        case EQUIP_DEACTIVATING:
        {
            CEffectBase* const effect = Companion.Effect;
            if (effect != nullptr)
            {
                effect->SetIntensity(code == EQUIP_ACTIVATING ? 1.0f : 0.0f);
            }
            break;
        }
        case NOT_ENOUGH_POWER:
        {
            // The host object's owner (a non-CSimple counts as the local player);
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
            // Every other code: the base only.
            break;
        }
        CClientEquip::Notify(code, param);
    }

    // Retail: 0x00532210
    CCliAttachedFXEquipFX::CCliAttachedFXEquipFX(CEquip* equipParam, CClientGameobj* hostParam)
    {
        BaseFill(equipParam, hostParam);

        m_Companion.EffectArchetype = nullptr;
        m_Companion.Sound = nullptr;
        m_Companion.Effect = nullptr;
        m_Companion.Light = nullptr;

        // The CliEQAttachedFX is null without an equipment -- the original then reads particles
        // off null.
        Archetype::ICliObj* const comp = (m_Equip != nullptr) ? m_Equip->EquipArch()->Companion : nullptr;
        if (static_cast<Archetype::CCliEQAttachedFXArchetype const*>(comp)->GetParticles().IsEmpty())
            return;

        // GetHardPointInfo's result is not tested.
        CExternalEquip const* const external = static_cast<CExternalEquip const*>(m_Equip);
        HardpointInfo hardpoint;
        external->GetHardPointInfo(hardpoint);
        Transform local;
        local.rotation = hardpoint.Orient;
        local.translation = hardpoint.Position;

        // The companion read again, and a second IsEmpty on the same "particles".
        Archetype::ICliObj* const comp2 = (m_Equip != nullptr) ? m_Equip->EquipArch()->Companion : nullptr;
        long const part = external->GetParentConnector(false);
        Archetype::CCliEQAttachedFXArchetype const* const view =
            static_cast<Archetype::CCliEQAttachedFXArchetype const*>(comp2);
        if (view->GetParticles().IsEmpty())
            return;

        CliCreateEffectOneShot(FindEffectArch(&view->GetParticles().ID), m_Host, (int)part,
                               &local, &m_Companion);
    }

    // Retail: 0x005323c0
    CCliAttachedFXEquipFX::~CCliAttachedFXEquipFX()
    {
        // The same body as the light wrapper's: the companion's destructor, then
        // ~CClientEquip.
        m_Companion.Clear();
    }

    // Retail: 0x00532460
    void CCliAttachedFXEquipFX::Notify(Event code, void* /*Param*/)
    {
        // EQUIP_DESTROYING only.
        if (code == EQUIP_DESTROYING)
        {
            m_Host->RemoveEffect(&m_Companion);
            m_Equip->NotifyDisconnecting(this);
            m_Equip = nullptr;
        }
    }

    // Retail: 0x00532490
    bool CCliAttachedFXEquipFX::Update(float /*Dt*/)
    {
        // A live equipment with a particle whose CliEQAttachedFX has use_throttle, on a ship
        // host: the particle's intensity follows the ship's throttle.
        if (m_Equip != nullptr && !m_Equip->IsDestroyed() && m_Companion.Effect != nullptr)
        {
            Archetype::ICliObj* const comp = (m_Equip != nullptr) ? m_Equip->EquipArch()->Companion : nullptr;
            if (static_cast<Archetype::CCliEQAttachedFXArchetype const*>(comp)->IsThrottleUsed() && m_Host != nullptr &&
                m_Host->GetObject() != nullptr &&
                IsObjectClass(m_Host->GetObject(), CObject::CLASS_SHIP))
            {
                CShip const* const ship = static_cast<CShip const*>(m_Host->GetObject());
                CEffectBase* const effect = m_Companion.Effect;
                effect->SetIntensity(ship->GetThrottle());
            }
        }
        return m_Equip != nullptr;
    }

    CCliAttachedFXEquipFX* CliAttachedFXEquipFXConstruct(CEquip* equip, CClientGameobj* host)
    {
        // The factory's attached-FX arm.
        return new CCliAttachedFXEquipFX(equip, host);
    }

    // Retail: 0x00532530
    CCliInternalFXEquipFX* CCliInternalFXEquipFX::Construct(CEquip* equip, CClientGameobj* host)
    {
        CCliInternalFXEquipFX* wrapper = new (std::nothrow) CCliInternalFXEquipFX();
        if (wrapper == nullptr)
            return nullptr;
        wrapper->BaseFill(equip, host);
        wrapper->m_Voice = nullptr;

        // A null equipment gives a null companion, read anyway.
        Archetype::CCliInternalFXArchetype const* const comp = static_cast<Archetype::CCliInternalFXArchetype const*>(
            wrapper->GetEquip() != nullptr ? wrapper->GetEquip()->EquipArch()->Companion : nullptr);
        IDString const* const soundID = &comp->GetUseSound();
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

    // Retail: 0x00527b80
    CCliEngineEquipFX::CCliEngineEquipFX(CEquip* inEquip, CClientGameobj* inHost)
    {
        // An exception unwinds the nozzle vector and then the base, as for any constructor.
        CCliEngineEquipFX* const wrapper = this;
        wrapper->BaseFill(inEquip, inHost);
        // The original copies a stray stack byte into the nozzle vector's allocator; nothing
        // reads it.
        wrapper->m_FXThrottle = 0.0f;
        wrapper->m_ThrottleSteadyTime = 0.0f;
        wrapper->m_CruiseTime = 0.0f;
        wrapper->m_AttenMod = 0.0f;
        wrapper->m_CruiseSpeed = 0.0f;
        wrapper->m_CruiseState = CRUISE_STATE_OFF;
        for (int i = 0; i < ENGINE_SOUND_COUNT; ++i)
            wrapper->m_SoundEmitters[i] = nullptr;
        wrapper->m_TrailEffect = nullptr;

        // The host's CShip (null otherwise -- GetSpeed is called on it regardless).
        CShip* ship = nullptr;
        if (wrapper->m_Host != nullptr && wrapper->m_Host->GetObject() != nullptr &&
            IsObjectClass(wrapper->m_Host->GetObject(), CObject::CLASS_SHIP))
        {
            ship = static_cast<CShip*>(wrapper->m_Host->GetObject());
        }
        wrapper->m_CruiseSpeed = ship->GetSpeed(1.0f, THRUST_EQUIP_ENGINE);
        // With GAME_OPT_AUDIO_GROUP at 2, the thruster speed replaces it.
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

        // The companion's cruise disrupt effect (a null equipment gives a null companion, read
        // anyway); the found arch is referenced with no null test.
        Archetype::CCliEngineArchetype const* const comp = static_cast<Archetype::CCliEngineArchetype const*>(
            wrapper->m_Equip != nullptr ? wrapper->m_Equip->EquipArch()->Companion : nullptr);
        IDString const* const cruiseDisruptID = &comp->GetCruiseDisruptEffect();
        if (!cruiseDisruptID->IsEmpty())
        {
            wrapper->m_TrailEffect = FindEffectArch(&cruiseDisruptID->ID);
            wrapper->m_TrailEffect->AddRef(0);
        }

        wrapper->AttachExhaustEffects();
        wrapper->SoundInit();
    }

    CCliEngineEquipFX* CliEngineEquipFXConstruct(CEquip* equip, CClientGameobj* host)
    {
        // Null on a failed allocation.
        return new (std::nothrow) CCliEngineEquipFX(equip, host);
    }

    // Retail: 0x00516c30
    CCliTradeLaneEquipFX* CCliTradeLaneEquipFX::Construct(CEquip* equip, CClientGameobj* host)
    {
        // Wires FindTlrHardpoints, AttachLaneEffects and CliTradeLaneAddEffectRef.
        CCliTradeLaneEquipFX* wrapper = new (std::nothrow) CCliTradeLaneEquipFX();
        if (wrapper == nullptr)
            return nullptr;
        wrapper->BaseFill(equip, host);
        // The speed starts at the companion's spin_max, read with no test. The channels' owners
        // are left for FindTlrHardpoints.
        wrapper->m_TlrLeft.Owner = nullptr;
        wrapper->m_TlrRight.Owner = nullptr;
        wrapper->m_SpinSpeed = 0.0f;
        wrapper->m_SpinAngle = 0.0f;
        wrapper->m_ShipsUsingLane = 0;
        wrapper->m_TlrLeft.ChildIndex = -1;
        wrapper->m_TlrRight.ChildIndex = -1;
        wrapper->m_SpinSpeed = static_cast<Archetype::CCliTradeLaneArchetype const*>(equip->EquipArch()->Companion)->SpinMax;
        wrapper->FindTlrHardpoints();
        wrapper->AttachLaneEffects();
        // On the companion, no test.
        Archetype::CliTradeLaneAddEffectRef(equip->EquipArch()->Companion);
        return wrapper;
    }

    float const TRADE_LANE_FULL_TURN = 360.0f;

    // Retail: 0x00516ea0
    bool CCliTradeLaneEquipFX::Update(float dt)
    {
        // Nothing without the TRADE_LANES option.
        if (GetGameOption(GAME_OPT_TRADE_LANES) == 0)
            return true;

        // The companion is read with no test. No ship on the lane: speed up, capped at
        // spin_max; otherwise slow down, floored at 0 (NaN skips either clamp). The compare
        // is on the unrounded value.
        Archetype::CCliTradeLaneArchetype const* const comp =
            static_cast<Archetype::CCliTradeLaneArchetype const*>(m_Equip->EquipArch()->Companion);
        float const spinAccel = comp->SpinAccel;
        float const spinMax = comp->SpinMax;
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
        if (m_TlrLeft.ChildIndex != -1)
            AnimDB::Add(&m_TlrLeft);
        if (m_TlrRight.ChildIndex != -1)
            AnimDB::Add(&m_TlrRight);
        return true;
    }

    // The derived destructors that carry work of their own; ~CClientEquip runs after each and
    // releases the separation explosion.
    // Retail: 0x00532740
    CCliInternalFXEquipFX::~CCliInternalFXEquipFX()
    {
        // Then ~CClientEquip.
        if (m_Voice != nullptr)
        {
            m_Voice->Stop();
            m_Voice->Release();
            m_Voice = nullptr;
        }
    }

    // Retail: 0x005327d0
    void CCliInternalFXEquipFX::Notify(Event code, void* /*Param*/)
    {
        // EQUIP_DESTROYING only; no test of the equipment. The base notify is not called (its
        // body is what the tail repeats).
        if (code != EQUIP_DESTROYING)
            return;

        if (m_Voice != nullptr)
            m_Voice->Stop();
        m_Equip->NotifyDisconnecting(this);
        m_Equip = nullptr;
    }

    unsigned const ENGINE_DESTROYED_ID = CreateID("engine_destroyed");

    // Retail: 0x005298c0
    void CliEngineReleaseParticleRef(CParticleEffect*& ref)
    {
        if (ref != nullptr)
        {
            ref->Release();
            ref = nullptr;
        }
    }

    // The nozzle slot's destructor body -- the cruise reference, then the trail reference, each
    // through CliEngineReleaseParticleRef. Not a C++ destructor: the std::vector relocates the
    // slots bitwise.
    // Retail: 0x00528d00
    void CliEngineNozzleSlot::Destruct()
    {
        CliEngineReleaseParticleRef(CruiseFX);
        CliEngineReleaseParticleRef(TrailFX);
    }

    // erase(begin, end) on m_Nozzles. The copy-down loop over [end, end) moves nothing, so what
    // is left is the element destructor on every slot and end = begin.
    // Retail: 0x00529920
    void CCliEngineEquipFX::ClearNozzles()
    {
        CliEngineNozzleVector& vec = m_Nozzles;
        for (CliEngineNozzleSlot* slot = vec.First(); slot != vec.Last(); ++slot)
            slot->Destruct();
        vec.Slots.clear();
    }

    // Retail: 0x005298e0
    CliEngineNozzleVector::~CliEngineNozzleVector()
    {
        // Every slot destroyed; the buffer itself goes with the std::vector member.
        for (CliEngineNozzleSlot* slot = First(); slot != Last(); ++slot)
            slot->Destruct();
    }

    // EQUIP_ACTIVATING passes 0, EQUIP_DEACTIVATING passes 1.
    // Retail: 0x005288a0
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

    // ENGINE_CRUISE_STATE_CHANGED, the new cruise state. The old one is m_CruiseState.
    // Retail: 0x00528560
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
                                           (int)cur->ParentInstance,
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

    // ARCH_GROUP_DESTROYED, after a nozzle's effects went. Re-seats every emitter on the
    // average of the nozzles that are left (AvgNozzleLocalPos), and drops all of them when none
    // is left and the engine is not indestructible (read without a test).
    // Retail: 0x005296d0
    void CCliEngineEquipFX::RepositionSounds()
    {
        Vector avg = {0.0f, 0.0f, 0.0f};
        int const count = AvgNozzleLocalPos(&avg);
        if (count == 0 &&
            !static_cast<Archetype::CEngineArchetype const*>(m_Equip->EquipArch())->Indestructible)
        {
            ReleaseSoundEmitters();
        }
        // The original goes on after the release; every emitter is null by then.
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

    // Retail: 0x00527e70
    void CCliEngineEquipFX::Notify(Event code, void* param)
    {
        // EQUIP_DESTROYING through ENGINE_CRUISE_STATE_CHANGED, then the base notify with both
        // arguments on every path.
        switch (code)
        {
        case EQUIP_DESTROYING:
        {
            // Per nozzle, both effects killed and released.
            for (CliEngineNozzleSlot* slot = m_Nozzles.First(); slot != m_Nozzles.Last(); ++slot)
            {
                if (slot->TrailFX != nullptr)
                {
                    slot->TrailFX->Kill();
                    if (slot->TrailFX != nullptr)
                    {
                        slot->TrailFX->Release();
                        slot->TrailFX = nullptr;
                    }
                }
                if (slot->CruiseFX != nullptr)
                {
                    slot->CruiseFX->Kill();
                    CliEngineReleaseParticleRef(slot->CruiseFX);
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
            // The slots whose sub-object id is the low word of param lose both effects.
            unsigned short const subObjID =
                (unsigned short)reinterpret_cast<uintptr_t>(param);
            for (CliEngineNozzleSlot* slot = m_Nozzles.First(); slot != m_Nozzles.Last(); ++slot)
            {
                if (slot->SubObjID != subObjID)
                    continue;
                if (slot->TrailFX != nullptr)
                {
                    slot->TrailFX->Kill();
                    if (slot->TrailFX != nullptr)
                    {
                        slot->TrailFX->Release();
                        slot->TrailFX = nullptr;
                    }
                }
                if (slot->CruiseFX == nullptr)
                    continue;

                slot->CruiseFX->Kill();
                if (slot->CruiseFX != nullptr)
                {
                    slot->CruiseFX->Release();
                    slot->CruiseFX = nullptr;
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

    // Retail: 0x00527d10
    CCliEngineEquipFX::~CCliEngineEquipFX()
    {
        // Per nozzle, trail then cruise: kill, then -- re-read -- release.
        for (CliEngineNozzleSlot* slot = m_Nozzles.First(); slot != m_Nozzles.Last(); ++slot)
        {
            if (slot->TrailFX != nullptr)
            {
                slot->TrailFX->Kill();
                if (slot->TrailFX != nullptr)
                {
                    slot->TrailFX->Release();
                    slot->TrailFX = nullptr;
                }
            }
            if (slot->CruiseFX == nullptr)
                continue;

            slot->CruiseFX->Kill();
            if (slot->CruiseFX != nullptr)
            {
                slot->CruiseFX->Release();
                slot->CruiseFX = nullptr;
            }
        }
        // erase(begin, end).
        ClearNozzles();
        ReleaseSoundEmitters();
        // The pointer is left as it is.
        if (m_TrailEffect != nullptr)
            m_TrailEffect->Release();
        // The vector's destructor runs as m_Nozzles's after this body; ~CClientEquip follows
        // it.
    }

    float const ENGINE_FX_FULL = 1.0f;
    double const ENGINE_RUMBLE_MIN_SPEED = 0.001;

    // Retail: 0x00528020
    bool CCliEngineEquipFX::Update(float dt)
    {
        // Nothing but the base's answer without an equipment.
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

            // Step m_FXThrottle toward the target by at most dt * MAX_DELTA_FX_THROTTLE. The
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

            // Unchanged counts the steady time up by dt; any change (or NaN) resets it.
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
                    float const charge = engine->EngineArch()->CruiseChargeTime;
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
                if (slot->TrailFX != nullptr)
                {
                    float const value = (intensity > 0.0f) ? intensity : 0.0f;
                    CParticleEffect* const effect = slot->TrailFX;
                    effect->SetIntensity(value);
                }
                if (slot->CruiseFX != nullptr)
                {
                    float const value = (intensity > 0.0f) ? intensity : 0.0f;
                    CParticleEffect* const effect = slot->CruiseFX;
                    effect->SetIntensity(value);
                }
            }

            UpdateSound(newThrottle, dt);
            m_FXThrottle = newThrottle;
        }
        return CClientEquip::Update(dt);
    }

    // Retail: 0x00528240
    void CCliEngineEquipFX::UpdateSound(float throttle, float dt)
    {
        // Nothing while the engine is off (no test of m_Equip).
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
                        (m_Equip != nullptr) ? m_Equip->EquipArch()->Companion : nullptr);
                    int const pitchSpan = ranges->GetRumblePitchRange()[1] - ranges->GetRumblePitchRange()[0];
                    rumble->SetPitch((float)(
                        (double)pitchSpan * (double)ratio +
                        (double)ranges->GetRumblePitchRange()[0]));
                    int const attenSpan = ranges->GetRumbleAttenRange()[1] - ranges->GetRumbleAttenRange()[0];
                    rumble->SetAttenuation((float)(
                        (double)attenSpan * (double)ratio +
                        (double)ranges->GetRumbleAttenRange()[0]));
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
                    (m_Equip != nullptr) ? m_Equip->EquipArch()->Companion : nullptr);
                int const pitchSpan =
                    ranges->GetCharacterPitchRange()[1] - ranges->GetCharacterPitchRange()[0];
                characterLoop->SetPitch((float)(
                    (double)pitchSpan * (double)throttle +
                    (double)ranges->GetCharacterPitchRange()[0]));
            }

            // The attenuation offset. Before THROTTLE_STEADY_TIME (NaN counts as steady) it
            // climbs by dt * DELTA_THROTTLE_ATTEN_MOD_CHANGING, capped at 0; once steady it moves
            // by dt * DELTA_THROTTLE_ATTEN_MOD_STEADY, floored at -THROTTLE_ATTEN_MOD_RANGE. The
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

        // In cruise, a playing cruise loop counts m_CruiseTime up by dt; past CRUISE_STEADY_TIME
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

    // Retail: 0x00516bb0
    CCliTradeLaneEquipFX::~CCliTradeLaneEquipFX()
    {
        // The release matching the constructor's CliTradeLaneAddEffectRef. No null tests, as
        // in the original.
        Archetype::CliTradeLaneReleaseEffectRef(m_Equip->EquipArch()->Companion);
    }

    // The virtual delete ClearEquipFX runs on each wrapper.
    void DeleteEquipFXWrapper(CClientEquip* wrapper)
    {
        delete wrapper;
    }

    void EquippedObjScanFuseIgnitions(CClientGameobj* host)
    {
        // The fuse block of RebuildEquipFX: the hit-point threshold walks that ignite fuses, and
        // CFuse::Load on each prototype. The host's object narrowed by CObject::CLASS_EQ_OBJ
        // (null otherwise, then read anyway); its root fuse list is the archetype's Fuses.
        CObject* const obj = host->GetEqObject();
        Archetype::CEqObjArchetype const* const eqArch =
            static_cast<Archetype::CEqObjArchetype const*>(obj->GetArchetype());
        if (eqArch->Fuses != nullptr)
        {
            std::vector<Archetype::GroupFuse> const& list = *eqArch->Fuses;
            for (size_t index = 0; index < list.size(); ++index)
            {
                Archetype::GroupFuse const& node = list[index];
                // Hit points re-read per node; hp <= HitPointThreshold ignites at StartOffset
                // (NaN does not), through the host's own LightFuse.
                if (static_cast<CSimple*>(obj)->GetHitPts() <= node.HitPointThreshold)
                {
                    static_cast<CClientEquippedObj*>(host)->LightFuse(0, &node.Fuse, SUBOBJ_ID_ROOT,
                                                                   node.StartOffset, -1.0f);
                }
                // Find in the client fuse database.
                CClientFuse* proto = ClientFuseDB::Find(node.Fuse.ID);
                if (proto != nullptr)
                    proto->Load();
            }
        }

        CEqObj* eq = static_cast<CEqObj*>(obj);
        ArchGrpTraverser trav;
        ArchGroup* group = eq->GetArchGroups().Traverse(trav);
        while (group != nullptr)
        {
            Archetype::FuseIgnitionList const& fuseList = group->FuseIgnitions();
            if (fuseList.Items != nullptr)
            {
                std::vector<Archetype::GroupFuse> const& items = *fuseList.Items;
                for (size_t index = 0; index < items.size(); ++index)
                {
                    Archetype::GroupFuse const& node = items[index];
                    // As above, on the group's hit points and its arch id (no test).
                    if (group->GetHitPoints() <= node.HitPointThreshold)
                    {
                        static_cast<CClientEquippedObj*>(host)->LightFuse(
                            0, &node.Fuse, group->GetID(), node.StartOffset, -1.0f);
                    }
                    // Find in the client fuse database.
                    CClientFuse* proto = ClientFuseDB::Find(node.Fuse.ID);
                    if (proto != nullptr)
                        proto->Load();
                }
            }
            group = eq->GetArchGroups().Traverse(trav);
        }
    }

} // namespace

// Retail: 0x00533080
void CClientGameobj::ClearEquipFX()
{
    CliEquipFXListNode* sentinel = EquipFXSentinelRef(this);
    if (sentinel == nullptr)
        return;
    for (CliEquipFXListNode* node = sentinel->Next; node != nullptr && node != sentinel;
         node = node->Next)
    {
        if (node->Wrapper != nullptr)
        {
            DeleteEquipFXWrapper(node->Wrapper);
            node->Wrapper = nullptr;
        }
    }
    CliEquipFXListNode* cur = sentinel->Next;
    while (cur != nullptr && cur != sentinel)
    {
        CliEquipFXListNode* next = cur->Next;
        if (cur->Prev != nullptr)
            cur->Prev->Next = cur->Next;
        if (cur->Next != nullptr)
            cur->Next->Prev = cur->Prev;
        ::operator delete(cur);
        EquipFXCountRef(this) = EquipFXCountRef(this) - 1;
        cur = next;
    }
    sentinel->Next = sentinel;
    sentinel->Prev = sentinel;
}

// Retail: 0x00533160
void CClientGameobj::CreateEquipFX(unsigned short equipID)
{
    // The full type switch.
    CEqObj* eq = GetEqObject();
    if (eq == nullptr)
        return;
    CEquip* equip = eq->GetEquipManager().FindByID(equipID);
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

// Retail: 0x00533e10
void CClientGameobj::RebuildEquipFX()
{
    ClearEquipFX();
    // Each step narrows the object by CObject::CLASS_EQ_OBJ again (null otherwise) and
    // traverses its equipment without a test.
    CEqObj* eq = GetEqObject();
    EquipTraverser walk;
    CEquip* equip = eq->GetEquipManager().Traverse(walk);
    while (equip != nullptr)
    {
        CreateEquipFX(equip->GetID());
        equip = eq->GetEquipManager().Traverse(walk);
    }
    EquippedObjScanFuseIgnitions(this);
    EquippedObjResolveExplosion(this);
}

// The CCliEquipLights are linked into the EFT_FLASHLIGHT bucket by the owner's effect-list
// sweep (GameobjEffectList::Sweep in EffectCompanion.cpp) and ticked / drawn by the effect
// bucket walk, which then flushes the flares.

// ---- CClientEquip --------------------------------------------------------------------------

// The original has no out-of-line default constructor: BaseFill (the base constructor proper,
// with its CEquip::ConnectClientEquip and separation-explosion reference) is what the wrappers
// run; the derived constructors here still do that part themselves (BaseFill,
// CCliLauncherFX::Fill, CCliLightEquipFX's constructor), so this one only nulls the fields.
CClientEquip::CClientEquip()
    : m_Equip(nullptr)
    , m_Host(nullptr)
    , m_SeparationExplosion(nullptr)
{
}

// Retail: 0x00531af0
CClientEquip::~CClientEquip()
{
    if (m_Equip != nullptr)
        m_Equip->NotifyDisconnecting(this);
    if (m_SeparationExplosion != nullptr)
        ExplosionArchRelease(m_SeparationExplosion);
}

// Retail: 0x00532000
bool CClientEquip::Update(float /*Dt*/)
{
    return m_Equip != nullptr;
}

// Retail: 0x00531b20
void CClientEquip::Notify(Event code, void* /*Param*/)
{
    // Only EQUIP_DESTROYING, and no test of m_Equip before the call.
    if (code == EQUIP_DESTROYING)
    {
        m_Equip->NotifyDisconnecting(this);
        m_Equip = nullptr;
    }
}

// ---- CCliTradeLaneEquipFX access for the solar's lane switch --------------------------------

int CliTradeLaneEquipFXShipCount(CClientEquip* wrapper)
{
    // The original lane switch reads the count directly.
    return static_cast<CCliTradeLaneEquipFX*>(wrapper)->GetShipsUsingLane();
}

void CliTradeLaneEquipFXStepShipCount(CClientEquip* wrapper, bool shipLeft)
{
    // The original lane switch writes the count directly.
    if (shipLeft)
        static_cast<CCliTradeLaneEquipFX*>(wrapper)->RemoveShipUsingLane();
    else
        static_cast<CCliTradeLaneEquipFX*>(wrapper)->AddShipUsingLane();
}

void CliTradeLaneEquipFXAttachLaneEffects(CClientEquip* wrapper)
{
    // The lane switch calls this when the count returns to 0.
    static_cast<CCliTradeLaneEquipFX*>(wrapper)->AttachLaneEffects();
}

// Retail: 0x00531a30
void CClientEquip::BaseFill(CEquip* equip, CClientGameobj* host)
{
    // No test of equip; an attached
    // equipment's separation_explosion is resolved and referenced when found.
    m_Equip = equip;
    m_Host = host;
    m_SeparationExplosion = nullptr;
    equip->ConnectClientEquip(this);
    CAttachedEquip* const attached = CAttachedEquip::Cast(equip);
    if (attached == nullptr ||
        attached->AttachedEquipArch()->SeparationExplosion.IsEmpty())
        return;

    m_SeparationExplosion =
        Archetype::GetExplosion(attached->AttachedEquipArch()->SeparationExplosion);
    if (m_SeparationExplosion != nullptr)
        ExplosionArchAddRef(m_SeparationExplosion);
}

// Retail: 0x00532170
bool RemoveAppearanceInstanceValue(int key)
{
    // "1.11_IFLAppearance" from DALib::g_Engine.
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

// Retail: 0x00533100
CClientEquip* CClientGameobj::FindEquipFX(unsigned short equipID)
{
    // The original uses the narrowed object untested and then the equipped object's wrapper
    // list, which only ships and solars have; here any other gameobj gets no wrapper.
    CEqObj* const eq = GetEqObject();
    if (eq == nullptr)
        return nullptr;
    CEquip const* const equip = eq->GetEquipManager().FindByID(equipID);
    // The first wrapper on the EquipFX list whose m_Equip is that equipment.
    CliEquipFXListNode* const sentinel = EquipFXSentinelRef(this);
    for (CliEquipFXListNode* node = sentinel->Next; node != sentinel; node = node->Next)
    {
        if (node->Wrapper->GetEquip() == equip)
            return node->Wrapper;
    }
    return nullptr;
}

void CliTractorEquipFXDropLoot(CClientEquip* wrapper, unsigned lootID, int units)
{
    // The caller picks the wrapper with FindEquipFX by the tractor's equipment id. The
    // original runs DropLoot on the wrapper of whatever equipment the id names
    // (CETractor::GetTractorArm with no type test); here a loot is dropped only for a tractor.
    if (CETractor::Cast(wrapper->GetEquip()) == nullptr)
        return;
    static_cast<CCliTractorEquipFX*>(wrapper)->DropLoot(lootID, units);
}

void CliShieldEquipFXCollisionHit(CClientEquip* wrapper, ClientCollisionRecord const* hitInfo,
                                  CClientGameobj* other, void const* unused)
{
    static_cast<CCliShieldEquipFX*>(wrapper)->OnCollisionHit(hitInfo, other, unused);
}

void CliShieldEquipFXMunitionHit(CClientEquip* wrapper, ClientCollisionRecord const* hitInfo,
                                 CClientGameobj* munition)
{
    static_cast<CCliShieldEquipFX*>(wrapper)->OnMunitionHit(hitInfo, munition);
}
