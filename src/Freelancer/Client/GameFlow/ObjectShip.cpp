// The player's ship as a room object in the base view: model rebuild from the ship's loadout,
// equipment mounting, engine effects and sound, launch and landing scripts. The class is
// declared in ObjectShip.h.
//
// Retail: freelancer.exe, Client\Gf\ObjectShip.cpp.

#include "ObjectShip.h"

#include "Core/Player.h"
#include "Common/CliArch.h"
#include "Common/Graphics/FadeToBlack.h"
#include "Core/GameOptions.h"
#include "GF.h"
#include "GameFlow/Thorn/Script.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Common/MiscUtil.h"
#include "Common/Graphics/VisEffectArch.h"

#include "DALib/DALib.h"
#include "Alchemy/Alchemy.h"
#include "Common/Archetype.h"
#include "Common/Object.h"
#include "Common/Hierarchy.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/NewCharDB.h"
#include "Common/RTCSlider.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "SoundManager/SoundManager.h"
#include "X86Math/X86Math.h"
#include "Port/BitCast.h"

#include <list>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// Helpers local to this file.
namespace
{
    // The CObjectShip singleton. Written by RebuildModel, cleared by the destructor.
    CObjectShip* g_GFObjectShip = nullptr;

    // ObjectShip.cpp's 3DMathEngine, acquired on first use.
    CI3DMathEngine* g_ObjectShipMath = nullptr;
    // The second one, GFShipPlaceOnMount's.
    CI3DMathEngine* g_ObjectShipMountMath = nullptr;

    char const g_ObjectShipCpp[] = "E:\\FL\\Scratch\\Source\\Client\\Gf\\ObjectShip.cpp";

    CI3DMathEngine* ObjectShipMath()
    {
        if (g_ObjectShipMath == nullptr)
            g_ObjectShipMath = Acquire3DMathEngine();
        return g_ObjectShipMath;
    }

    CI3DMathEngine* ObjectShipMountMath()
    {
        if (g_ObjectShipMountMath == nullptr)
            g_ObjectShipMountMath = Acquire3DMathEngine();
        return g_ObjectShipMountMath;
    }

    // The inverse frame the ObjectShip functions build inline: R^T P negated as the
    // translation, R transposed as the rotation.
    void ShipInverseFrame(Transform& out, Matrix const& r, Vector const& p)
    {
        Vector rotated;
        ShipTransposeRotate(rotated, r, p);
        Vector negated;
        negated.x = -rotated.x;
        negated.y = -rotated.y;
        negated.z = -rotated.z;
        int row = 0;
        for (row = 0; row < 3; ++row)
        {
            int col = 0;
            for (col = 0; col < 3; ++col)
                out.rotation.e[row][col] = r.e[col][row];
        }
        out.translation = negated;
    }

    // vsprintf into a 0x100-byte local, then out->Value = StringAlloc(buffer, false). The
    // previous value is not freed, as in the original.
    // Retail: 0x00447ec0
    void FormatHardpointName(CacheString* out, char const* format, ...)
    {
        char buffer[0x100];
        va_list args;
        va_start(args, format);
        vsprintf(buffer, format, args);
        va_end(args);
        out->Value = StringAlloc(buffer, false);
    }

    // CliObjRecomputeLODPickExplicit on the companion unless handle is -1.
    // Retail: 0x005595a0
    void RecomputeShipCompanionLOD(Archetype::ICliObj* companion, long handle)
    {
        if (handle == -1)
            return;
        Archetype::CliObjRecomputeLODPickExplicit(companion, handle, nullptr, false);
    }
} // namespace

// Retail: 0x00447be0
void ShipTransposeRotate(Vector& out, Matrix const& m, Vector const& v)
{
    Vector scratch;
    ObjectShipMath()->TransposeTransform(scratch, m, v);
    out = scratch;
}

// ---------------------------------------------------------------------------------------
// The description
// ---------------------------------------------------------------------------------------

// Retail: 0x00446bf0
ObjectShipDesc::ObjectShipDesc()
    : Ship(nullptr), LaunchScript(nullptr), Shadow(0), FloorHeight(0.0f), Equipment(nullptr)
{
    Pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(Orient);
}

// Retail: 0x00446c50
ObjectShipDesc::~ObjectShipDesc()
{
    MallocStrfree(&LaunchScript);
}

// ---------------------------------------------------------------------------------------
// Engine flame effects
// ---------------------------------------------------------------------------------------

// Retail: 0x00446c60
ObjectShipEngineFX::ObjectShipEngineFX()
    : Instance(ROOM_OBJECT_NO_INSTANCE), Stopping(0), Lifetime(0.0f)
{
    // The frame (Pos, Orient) is not written.
    Particles.Clear();
}

// Retail: 0x00446c80
ObjectShipEngineFX::~ObjectShipEngineFX()
{
    Particles.Destroy();
    Instance = ROOM_OBJECT_NO_INSTANCE;
    Stopping = 0;
    Lifetime = 0.0f;
}

// Retail: 0x00446ca0
void ObjectShipEngineFX::Start(unsigned archID, float inLifetime, InstanceIndex inInstance,
                                Vector const& inPos, Matrix const& inOrient)
{
    Particles.Destroy();
    Orient = inOrient;
    Instance = inInstance;
    Pos = inPos;
    Stopping = 0;
    Lifetime = 0.0f;

    // Retail does not test the archetype for null.
    Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(archID);
    if (equip->GetClassType() == Archetype::A_CLASS_ENGINE)
    {
        // The companion's flame_effect.
        IDString const* const flame = Archetype::CliEngineFlameEffect(equip->Companion);
        if (!flame->IsEmpty())
        {
            EffectArch* const arch = FindEffectArch(&flame->ID);
            if (arch != nullptr)
            {
                if (Particles.Create(arch->VisEffect))
                {
                    Stopping = 0;
                    Lifetime = inLifetime;
                    Update(0.0f);
                    return;
                }
            }
            else
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: Cannot load engine flame effect ID=%u, name=%s\n",
                      g_ObjectShipCpp, 0x84, flame->ID, flame->GetString());
            }
        }
    }
    Update(0.0f);
}

// Retail: 0x00446d90
void ObjectShipEngineFX::Update(float delta)
{
    if (Particles.GetEffect() == nullptr)
        return;

    // The effect's frame = the instance's transform times the local frame.
    Transform local;
    local.rotation = Orient;
    local.translation = Pos;
    Transform const* const instanceXform =
        DALib::g_Engine->GetInstanceTransform(Instance);
    Transform product;
    ObjectShipMath()->MulTransform(product, *instanceXform, local);
    Transform xform = product;

    Particles.GetEffect()->SetTransform(0, &xform);
    // ComposeTransforms and Update take the float delta as a pointer-sized argument.
    Particles.GetEffect()->ComposeTransforms(BitCast<void*>(delta));
    Particles.GetEffect()->Update(BitCast<void*>(delta));

    if (Stopping == 0)
    {
        // x87 compare: a negative or NaN Lifetime is endless.
        if (!((double)Lifetime >= 0.0))
            return;
        // The float is stored, the unrounded difference compared; a NaN keeps counting.
        double const remaining = (double)Lifetime - (double)delta;
        Lifetime = (float)remaining;
        if (remaining > 0.0 || remaining != remaining)
            return;
        if (Particles.GetEffect() != nullptr)
            Particles.GetEffect()->DestroyNodes(reinterpret_cast<void*>(1));
        Stopping = 1;
        Lifetime = 0.0f;
        return;
    }

    // Stopping: only the low byte of the result is tested.
    Genresult const done = Particles.GetEffect()->IsFinished(reinterpret_cast<void*>(4));
    if (((unsigned)done & 0xff) != 0)
        Particles.Destroy();
}

// ---------------------------------------------------------------------------------------
// Engine sounds
// ---------------------------------------------------------------------------------------

// Retail: 0x00446eb0
ObjectShipEngineSound::ObjectShipEngineSound()
    : Instance(ROOM_OBJECT_NO_INSTANCE), Source(nullptr)
{
}

// Retail: 0x00446ec0
ObjectShipEngineSound::~ObjectShipEngineSound()
{
    if (Source != nullptr)
        Source->SetLooping(0);
    Instance = ROOM_OBJECT_NO_INSTANCE;
    Source = nullptr;
}

// ---------------------------------------------------------------------------------------
// ObjectShip
// ---------------------------------------------------------------------------------------

// Retail: 0x00446be0
CObjectShip* GFObjectShip()
{
    return g_GFObjectShip;
}

// Retail: 0x00446ef0
CObjectShip::CObjectShip(CRoomRuntime* inOwner, ObjectShipDesc const& desc)
    : CRoomObject(inOwner),
      m_Ship(nullptr),
      m_LaunchScript(nullptr),
      m_Shadow(0),
      m_Equipment(nullptr),
      m_Instance(ROOM_OBJECT_NO_INSTANCE),
      m_EngineFX(nullptr),
      m_LoopSounds(nullptr),
      m_RumbleSounds(nullptr),
      m_ScriptState(SHIP_SCRIPT_NONE)
{
    m_Visuals.ResetFields();
    Load(desc);
}

// Retail: 0x00446fb0
CObjectShip::~CObjectShip()
{
    if (m_Equipment != nullptr)
        delete m_Equipment;
    MallocStrfree(&m_LaunchScript);
    int index = 0;
    for (index = 0; index < m_Visuals.GetCount(); ++index)
        m_Visuals.Detach(index);
    delete[] m_EngineFX;
    delete[] m_LoopSounds;
    delete[] m_RumbleSounds;
    m_EngineFX = nullptr;
    m_LoopSounds = nullptr;
    m_RumbleSounds = nullptr;
    m_Visuals.Clear();
    // m_Instance keeps its value after the model is destroyed.
    if (m_Instance != ROOM_OBJECT_NO_INSTANCE)
        DALib::g_Engine->DestroyInstance(m_Instance);
    // Cleared whichever ship this is.
    g_GFObjectShip = nullptr;
}

// Retail: 0x0044fd00
bool CObjectShip::IsVisible()
{
    return false;
}

// Retail: 0x00447120
void CObjectShip::Load(ObjectShipDesc const& desc)
{
    m_Ship = desc.Ship;
    m_Pos = desc.Pos;
    m_Orient = desc.Orient;
    MallocStrcpy(&m_LaunchScript, desc.LaunchScript);
    m_Shadow = desc.Shadow;
    SetFloorHeight(desc.FloorHeight);
    m_Equipment = new EquipDescList();
    *m_Equipment = *desc.Equipment;
    m_ScriptState = SHIP_SCRIPT_NONE;
    RebuildModel();
    RenderMode = ROOM_RENDER_MESH;
    LightGroup = 3;
    Layer = 0;
    RunningLights = 0;
}

// Retail: 0x00447210
void CObjectShip::RebuildModel()
{
    g_GFObjectShip = this;
    int index = 0;
    for (index = 0; index < m_Visuals.GetCount(); ++index)
        m_Visuals.Detach(index);
    delete[] m_EngineFX;
    delete[] m_LoopSounds;
    delete[] m_RumbleSounds;
    m_EngineFX = nullptr;
    m_LoopSounds = nullptr;
    m_RumbleSounds = nullptr;
    m_Visuals.Clear();
    if (m_Instance != ROOM_OBJECT_NO_INSTANCE)
    {
        DALib::g_Engine->DestroyInstance(m_Instance);
        m_Instance = ROOM_OBJECT_NO_INSTANCE;
    }

    // The original reads the ship archetype with no test; without one (the player has no ship)
    // the model stays empty here, as after a failed instance load.
    if (m_Ship == nullptr)
        return;

    // The material entries go into the room object's MaterialEntries.
    Archetype::ICliObj* const companion = m_Ship->Companion;
    long handle = -1;
    m_Instance = MiscUtilLoadEngineInstance(m_Ship->DAArchetype.Value, DALib::g_DataFileSystem, nullptr, nullptr,
                                          Archetype::CliObjMaterialPaths(companion),
                                          &MaterialEntries, &handle);
    if (m_Instance != ROOM_OBJECT_NO_INSTANCE)
    {
        GFShipApplyCollisionDamage(m_Instance);
        Csys frame;
        frame.Pos = m_Pos;
        frame.Orient = m_Orient;
        GFShipPlaceOnMount(m_Instance, &frame);
        EnvMap = Archetype::CliObjEnvmapMaterial(companion)[0] != '\0' ? 1 : 0;
        m_Visuals.Populate(m_Instance);
        if (RtcSlider::IsEnabled("ship_loadouts"))
        {
            m_Visuals.AttachAll(m_Equipment);
            m_Visuals.AddFlashLights(m_Equipment);
        }
        BuildHardpointArrays();
    }
    // On both paths.
    RecomputeShipCompanionLOD(companion, handle);
}

// Retail: 0x00447690
void CObjectShip::BuildHardpointArrays()
{
    int const hpCount = m_Visuals.GetCount();
    m_EngineFX = new ObjectShipEngineFX[hpCount];
    m_LoopSounds = new ObjectShipEngineSound[hpCount];
    m_RumbleSounds = new ObjectShipEngineSound[hpCount];
    // GetInstance is called once per array.
    int index = 0;
    for (index = 0; index < hpCount; ++index)
    {
        m_LoopSounds[index].Instance =
            m_Visuals.GetSummary()->GetInstance(index);
        m_RumbleSounds[index].Instance =
            m_Visuals.GetSummary()->GetInstance(index);
    }
}

// Retail: 0x004473a0
void CObjectShip::Update(double deltaSeconds)
{
    if (GetGameOption(GAME_OPT_OBJECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_SHIPS) == 0)
        return;

    float const delta = deltaSeconds;
    int index = 0;
    for (index = 0; index < m_Visuals.GetCount(); ++index)
    {
        // A bound sound follows its instance.
        ObjectShipEngineSound& loop = m_LoopSounds[index];
        if (loop.Instance != ROOM_OBJECT_NO_INSTANCE && loop.Source != nullptr)
        {
            Vector const* const at = DALib::g_Engine->GetInstancePosition(loop.Instance);
            Vector where = {at->x, at->y, at->z};
            loop.Source->SetPosition(&where);
        }
        ObjectShipEngineSound& rumble = m_RumbleSounds[index];
        if (rumble.Instance != ROOM_OBJECT_NO_INSTANCE && rumble.Source != nullptr)
        {
            const Vector* const at = DALib::g_Engine->GetInstancePosition(rumble.Instance);
            Vector where = {at->x, at->y, at->z};
            rumble.Source->SetPosition(&where);
        }
        m_EngineFX[index].Update(delta);
    }

    DALib::g_Anim->MixerWalk((unsigned long)m_Instance, delta);
    DALib::g_Engine->UpdateInstance(m_Instance, 0, AsOpaqueDword(delta));
    if (RunningLights != 0)
        m_Visuals.UpdateFlashLights(delta);
}

// Retail: 0x00451360
InstanceIndex CObjectShip::GetEngineInstance()
{
    return m_Instance;
}

// Retail: 0x00447500
void CObjectShip::DrawOpaque(ICamera* camera)
{
    if (GetGameOption(GAME_OPT_OBJECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_SHIPS) == 0)
        return;
    if (GetGameOption(GAME_OPT_LIKE_PETAL) != 0)
        return;
    if (m_Instance == ROOM_OBJECT_NO_INSTANCE)
        return;
    if (camera == nullptr)
        return;
    if (m_Shadow != 0)
    {
        float const height = GetFloorHeight();
        Owner->DrawShadow((unsigned long)m_Instance, height, 0);
    }
    Owner->DrawObject(this);
}

// Retail: 0x00447570
void CObjectShip::DrawTranslucent(ICamera* camera)
{
    if (GetGameOption(GAME_OPT_OBJECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_SHIPS) == 0)
        return;
    if (RunningLights == 0)
        return;
    m_Visuals.DrawFlashLights(camera);
}

// Retail: 0x004475b0
void CObjectShip::DrawEffects(ICamera* camera)
{
    if (GetGameOption(GAME_OPT_OBJECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_SHIPS) == 0)
        return;
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_PARTICLES) == 0)
        return;
    int index = 0;
    for (index = 0; index < m_Visuals.GetCount(); ++index)
        m_EngineFX[index].Particles.Draw(camera);
}

// Retail: 0x00447d70
void CObjectShip::StartEngineEffects()
{
    // Only the first engine in the player's list is used.
    EquipDescList& list = GetPlayerEquipDescList();
    std::list<EquipDesc>::iterator it = list.begin();
    for (; it != list.end(); ++it)
    {
        Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(it->GetArchID());
        if (equip != nullptr && equip->GetClassType() == Archetype::A_CLASS_ENGINE)
            break;
    }
    if (it == list.end())
        return;

    unsigned const archID = it->GetArchID();
    int const nozzles = m_Ship->NumExhaustNozzles;
    CacheString hpName;
    hpName.Clear();
    int number = 0;
    for (number = 1; number <= nozzles; ++number)
    {
        FormatHardpointName(&hpName, "HpEngine0%d", number);
        int const index = m_Visuals.GetSummary()->FindName(hpName.Value);
        if (index == -1)
            continue;
        HardpointInfo const& info = m_Visuals.GetSummary()->GetInfo(index);
        const InstanceIndex hpInstance =
            m_Visuals.GetSummary()->GetInstance(index);
        m_EngineFX[index].Start(archID, -1.0f, hpInstance, info.Position, info.Orient);
    }
}

// Retail: 0x00447f00
void CObjectShip::StopEngineEffects()
{
    int index = 0;
    for (index = 0; index < m_Visuals.GetCount(); ++index)
    {
        ObjectShipEngineFX& fx = m_EngineFX[index];
        if (fx.Particles.GetEffect() != nullptr)
            fx.Particles.GetEffect()->DestroyNodes(reinterpret_cast<void*>(1));
        fx.Stopping = 1;
        fx.Lifetime = 0.0f;
    }
}

// Retail: 0x00447f90
void CObjectShip::StartEngineSound()
{
    // Unlike StartEngineEffects, every engine of the player's list is walked; a later engine
    // overwrites the sources of an earlier one without releasing them, as in the original.
    EquipDescList& list = GetPlayerEquipDescList();
    std::list<EquipDesc>::iterator it = list.begin();
    for (; it != list.end(); ++it)
    {
        Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(it->GetArchID());
        if (equip == nullptr)
            continue;
        if (equip->GetClassType() != Archetype::A_CLASS_ENGINE)
            continue;

        Archetype::ICliObj* const companion = equip->Companion;
        int const nozzles = m_Ship->NumExhaustNozzles;
        CacheString hpName;
        hpName.Clear();
        int number = 0;
        for (number = 1; number <= nozzles; ++number)
        {
            FormatHardpointName(&hpName, "HpEngine0%d", number);
            int const index = m_Visuals.GetSummary()->FindName(hpName.Value);
            if (index == -1)
                continue;

            // character_loop_sound, the element's source as the handle. The original leaves
            // bits 3..7 of the flag byte unset; here they start at zero.
            ObjectShipEngineSound& loop = m_LoopSounds[index];
            const Vector* const loopAt = DALib::g_Engine->GetInstancePosition(loop.Instance);
            SoundPlayKey loopKey;
            loopKey.Offset = 0;
            loopKey.Flags = 3;
            loopKey.Position = *loopAt;
            loopKey.AttenuationDB = 0.0f;
            PlayClientSoundArch(LookupClientSoundArch(Archetype::CliEngineCharacterLoopSound(companion)),
                                &loopKey, &loop.Source, 0);

            // rumble_sound, the same way.
            ObjectShipEngineSound& rumble = m_RumbleSounds[index];
            const Vector* const rumbleAt = DALib::g_Engine->GetInstancePosition(rumble.Instance);
            SoundPlayKey rumbleKey;
            rumbleKey.Offset = 0;
            rumbleKey.Flags = 3;
            rumbleKey.Position = *rumbleAt;
            rumbleKey.AttenuationDB = 0.0f;
            PlayClientSoundArch(LookupClientSoundArch(Archetype::CliEngineRumbleSound(companion)),
                                &rumbleKey, &rumble.Source, 0);
        }
    }
}

// Retail: 0x004481b0
void CObjectShip::StopEngineSound()
{
    int index = 0;
    for (index = 0; index < m_Visuals.GetCount(); ++index)
    {
        if (m_LoopSounds[index].Source != nullptr)
            m_LoopSounds[index].Source->SetLooping(0);
        if (m_RumbleSounds[index].Source != nullptr)
            m_RumbleSounds[index].Source->SetLooping(0);
    }
}

// Retail: 0x00448210
void CObjectShip::SetEngineSoundAttenuation(float attenuation)
{
    int index = 0;
    for (index = 0; index < m_Visuals.GetCount(); ++index)
    {
        if (m_LoopSounds[index].Source != nullptr)
            m_LoopSounds[index].Source->SetAttenuation(attenuation);
        if (m_RumbleSounds[index].Source != nullptr)
            m_RumbleSounds[index].Source->SetAttenuation(attenuation);
    }
}

// Retail: 0x00448540
void CObjectShip::SetEquipment(EquipDescList const* list)
{
    if (m_Equipment != nullptr)
        delete m_Equipment;
    m_Equipment = new EquipDescList();
    *m_Equipment = *list;
}

// Retail: 0x00448680
void CObjectShip::SetShipArchetype(unsigned archID)
{
    m_Ship = Archetype::GetShip(archID);
}

// Retail: 0x004477d0
void CObjectShip::MountEquipment(int combined, unsigned archID, unsigned short /*Id*/,
                                 CacheString const* hardpoint, int /*Count*/, float /*Health*/)
{
    // The cargo bay is compared by pointer.
    if (hardpoint->Value == EquipDesc::CARGO_BAY_HP_NAME.Value)
        return;
    int const index = m_Visuals.GetSummary()->FindName(hardpoint->Value);
    if (index == -1)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: missing hardpoint (%s)", g_ObjectShipCpp, 0x275,
              hardpoint->Value);
        return;
    }
    // Only an item that was not folded into an existing one.
    if (combined == 0)
        m_Visuals.Attach(index, Archetype::GetEquipment(archID));
}

// Retail: 0x00447850
void CObjectShip::UnmountEquipment(int removeResult, unsigned /*ArchId*/, unsigned /*Id*/,
                                   CacheString const* hardpoint, unsigned /*Count*/)
{
    if (hardpoint->Value == EquipDesc::CARGO_BAY_HP_NAME.Value)
        return;
    int const index = m_Visuals.GetSummary()->FindName(hardpoint->Value);
    if (index == -1)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: missing hardpoint (%s)", g_ObjectShipCpp, 0x295,
              hardpoint->Value);
        return;
    }
    // Only when the item was erased.
    if (removeResult == 0)
        m_Visuals.Detach(index);
}

// Retail: 0x00447cd0
void CObjectShip::PlayLaunchScript()
{
    if (m_LaunchScript == nullptr)
    {
        RequestGameflowMissionBriefing();
        return;
    }
    GFScriptSequence* const sequence = g_GFScriptManager.CreateSequence(Owner, 0);
    Csys frame;
    frame.SetIdentity();
    sequence->AddScript(m_LaunchScript, SCRIPT_ENTRY_PLAIN, &frame, nullptr);
    sequence->SetBindMode(0);
    sequence->SetLetterbox(1);
    sequence->SetFade(1);
    sequence->SetApplySpatial(1);
    sequence->SetRestoreCamera(0);
    sequence->SetPriority(1);
    sequence->SetTransition(1);
    sequence->SetCallback(&CObjectShip::OnScriptStopped);
    sequence->SetCallbackContext(this);
    sequence->SetCallbackB(nullptr);
    sequence->Play();
    m_ScriptState = SHIP_SCRIPT_LAUNCHING;
    RequestGameflowStateFive();
}

// Retail: 0x00447c30
void CObjectShip::PlayLandingScript(char const* script)
{
    SetFadeImmediate(1.0f);
    // 1.0 / the fade duration divided in double, then rounded to float.
    SetFadeTarget(0.0f, static_cast<float>(1.0 / static_cast<double>(GetFadeDuration())));
    GFScriptSequence* const sequence = g_GFScriptManager.CreateSequence(Owner, 0);
    Csys frame;
    frame.SetIdentity();
    sequence->AddScript(script, SCRIPT_ENTRY_PLAIN, &frame, nullptr);
    sequence->SetBindMode(0);
    sequence->SetLetterbox(1);
    sequence->SetApplySpatial(1);
    sequence->SetRestoreCamera(1);
    sequence->SetPriority(1);
    sequence->SetCallback(&CObjectShip::OnScriptStopped);
    sequence->SetCallbackContext(this);
    sequence->SetCallbackB(nullptr);
    sequence->SetPropsToRoom(1);
    sequence->Play();
    m_ScriptState = SHIP_SCRIPT_LANDING;
}

// Retail: 0x00448270
void __cdecl CObjectShip::OnScriptStopped(void* shipPtr, void* /*Unused*/, unsigned char /*bArg*/)
{
    CObjectShip* const ship = static_cast<CObjectShip*>(shipPtr);
    if (ship->m_ScriptState == SHIP_SCRIPT_NONE)
        return;
    if (ship->m_ScriptState == SHIP_SCRIPT_LAUNCHING)
    {
        // m_ScriptState is left at SHIP_SCRIPT_LAUNCHING.
        RequestGameflowMissionBriefing();
        return;
    }
    if (ship->m_ScriptState == SHIP_SCRIPT_LANDING)
        ship->m_ScriptState = SHIP_SCRIPT_NONE;
}

// ---------------------------------------------------------------------------------------
// DealerShipObject
// ---------------------------------------------------------------------------------------

// Retail: 0x00443770
DealerShipDesc::DealerShipDesc()
    : Ship(nullptr), Shadow(0), Height(0.0f), Loadout(nullptr)
{
    Pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(Orient);
}

// Retail: 0x004437d0
CDealerShipObject::CDealerShipObject(CRoomRuntime* inOwner, DealerShipDesc const& desc)
    : CRoomObject(inOwner), m_Instance(ROOM_OBJECT_NO_INSTANCE), m_Shadow(0)
{
    m_Visuals.ResetFields();
    Load(desc);
}

// Retail: 0x004438a0
CDealerShipObject::~CDealerShipObject()
{
    m_Visuals.Clear();
    if (m_Instance != ROOM_OBJECT_NO_INSTANCE)
        DALib::g_Engine->DestroyInstance(m_Instance);
}

// Retail: 0x0044fd00
bool CDealerShipObject::IsVisible()
{
    return false;
}

// Retail: 0x00443920
void CDealerShipObject::Load(DealerShipDesc const& desc)
{
    m_Shadow = desc.Shadow;
    SetFloorHeight((float)((double)desc.Height - (double)1.6f));

    // The material entries go into the room object's MaterialEntries.
    Archetype::ICliObj* const companion = desc.Ship->Companion;
    long handle = -1;
    m_Instance = MiscUtilLoadEngineInstance(desc.Ship->DAArchetype.Value, DALib::g_DataFileSystem, nullptr,
                                          nullptr, Archetype::CliObjMaterialPaths(companion),
                                          &MaterialEntries, &handle);
    if (m_Instance != ROOM_OBJECT_NO_INSTANCE)
    {
        Csys frame;
        frame.Pos = desc.Pos;
        frame.Orient = desc.Orient;
        GFShipPlaceOnMount(m_Instance, &frame);
        EnvMap = Archetype::CliObjEnvmapMaterial(companion)[0] != '\0' ? 1 : 0;
        // No "ship_loadouts" test and no flashlights here, unlike the player's ship.
        m_Visuals.Populate(m_Instance);
        m_Visuals.AttachAll(desc.Loadout);
    }
    // On both paths.
    LightGroup = 3;
    Layer = 0;
    RenderMode = ROOM_RENDER_MESH;
    RecomputeShipCompanionLOD(companion, handle);
}

// Retail: 0x00443a10
void CDealerShipObject::Update(double deltaSeconds)
{
    // No option test.
    DALib::g_Engine->UpdateInstance(m_Instance, 0, AsOpaqueDword((float)deltaSeconds));
}

// Retail: 0x00443870
InstanceIndex CDealerShipObject::GetEngineInstance()
{
    return m_Instance;
}

// Retail: 0x00443a30
void CDealerShipObject::DrawOpaque(ICamera* /*Camera*/)
{
    // No option, model or camera test.
    if (m_Shadow != 0)
    {
        float const height = GetFloorHeight();
        Owner->DrawShadow((unsigned long)m_Instance, height, 0);
    }
    Owner->DrawObject(this);
}

// ---------------------------------------------------------------------------------------
// Free functions
// ---------------------------------------------------------------------------------------

// Retail: 0x004482b0
void GFShipApplyCollisionDamage(InstanceIndex instancePtr)
{
    // Always the player's ship archetype and collision groups.
    long const instance = instancePtr;
    Archetype::CShipArchetype* const ship = Archetype::GetShip(GetPlayerShipArchetypeID());
    std::list<CollisionGroupDesc>& groups = GetPlayerCollisionGroupList();
    int partCount = 0;
    long* parts = nullptr;
    CompoundInstanceList(instance, &partCount, &parts);

    // A destroyed group (health exactly 0; a NaN does not count) removes every part whose
    // engine name is the group's obj.
    std::list<CollisionGroupDesc>::iterator it = groups.begin();
    for (; it != groups.end(); ++it)
    {
        if (!(it->Health == 0.0f))
            continue;
        int partIndex = 0;
        for (partIndex = 0; partIndex < partCount; ++partIndex)
        {
            const InstanceIndex part = parts[partIndex];
            NameKey nameOut;
            char const* name = DALib::g_Engine->GetInstanceName(&nameOut, part)->Name;
            if (name == nullptr)
                name = "";
            Archetype::CollisionGroup const* const group = ship->GetGroupByID(it->ID);
            // Retail re-tests the name after forcing it to "".
            if (name == nullptr || group == nullptr)
                continue;
            if (_stricmp(name, group->ObjName.Value) != 0) // DACOM stricmp
                continue;
            DALib::g_Engine->DestroyInstance(part);
            parts[partIndex] = -1;
        }
    }

    CHardpointSummary summary;
    summary.AnalyzeInstance(instance);
    // Each destroyed group's dmg_obj meshes hang by "DpConnect" on the dmg_hp hardpoint; the
    // parent instance is not checked, as in the original.
    for (it = groups.begin(); it != groups.end(); ++it)
    {
        if (!(it->Health == 0.0f))
            continue;
        // The original reads the group's damage list through null when the ship archetype has
        // no group with this id; here the group is skipped, as the loop above does.
        Archetype::CollisionGroup const* const group = ship->GetGroupByID(it->ID);
        if (group == nullptr)
            continue;
        std::vector<Archetype::DamageObjInfo>::const_iterator dmg = group->DmgObjs.Items->begin();
        for (; dmg != group->DmgObjs.Items->end(); ++dmg)
        {
            char const* const hpName = dmg->Hardpoint.Value;
            Archetype::CRootArchetype* const arch = Archetype::GetSimple(dmg->Arch.ID);
            const InstanceIndex child = MiscUtilLoadEngineInstance(
                arch->DAArchetype.Value, DALib::g_DataFileSystem, nullptr, nullptr,
                Archetype::CliObjMaterialPaths(arch->Companion), nullptr, nullptr);
            NameKey childKey;
            childKey.Name = "DpConnect";
            childKey.CRC = DACOM_CRC::GetCRC32("DpConnect");
            NameKey parentKey;
            parentKey.Name = hpName;
            parentKey.CRC = DACOM_CRC::GetCRC32(hpName);
            long const parent = summary.FindNameInstance(hpName);
            DALib::g_Hardpoint->ConnectHardpoints((intptr_t)parent,
                                                &parentKey, child, &childKey);
        }
    }

    summary.Destroy();
    ::operator delete(parts);
}

// Retail: 0x00448c40
void GFShipPlaceOnMount(InstanceIndex instance, Csys const* frame)
{
    // Only the low byte of GetHardpoint's result is tested.
    const ArchetypeIndex archHandle = DALib::g_Engine->GetInstanceArchetype(instance);
    NameKey key;
    key.Name = "HpMount";
    key.CRC = DACOM_CRC::GetCRC32("HpMount");
    HardpointInfo mount;
    if ((DALib::g_Hardpoint->GetHardpoint(archHandle, &key, &mount) & 0xff) == 0)
    {
        mount.Position = {0.0f, 0.0f, 0.0f};
        MatrixSetIdentity(mount.Orient);
    }
    DALib::g_Engine->ReleaseHandle(archHandle);

    Matrix const mountRotation = mount.Orient;
    Vector const mountPos = mount.Position;
    Transform inverse;
    ShipInverseFrame(inverse, mountRotation, mountPos);

    // This function's own math engine.
    Transform frameXform;
    frameXform.rotation = frame->Orient;
    frameXform.translation = frame->Pos;
    Transform placed;
    ObjectShipMountMath()->MulTransform(placed, frameXform, inverse);

    Transform copy = placed;
    DALib::g_Engine->SetInstanceMatrix(instance, &copy);
    DALib::g_Engine->UpdateInstance(instance, 0, nullptr);
}

// Retail: 0x004478c0
Csys GFShipMountOffset(CHardpointSummary const* summary, char const* hpName, InstanceIndex rootInstance)
{
    Csys out;
    int const index = summary->FindName(hpName);
    if (index == -1)
    {
        out.Pos = {0.0f, 0.0f, 0.0f};
        MatrixSetIdentity(out.Orient);
        return out;
    }

    const InstanceIndex hpInstance =
        summary->GetInstance(index);
    HardpointInfo const info = summary->GetInfo(index);
    Matrix const localRotation = info.Orient;
    Vector const localPos = info.Position;

    Transform const* const hpXform =
        DALib::g_Engine->GetInstanceTransform(hpInstance);
    Transform const* const rootXform =
        DALib::g_Engine->GetInstanceTransform(rootInstance);

    Transform hpInverse;
    ShipInverseFrame(hpInverse, hpXform->rotation, hpXform->translation);
    Transform relative;
    ObjectShipMath()->MulTransform(relative, hpInverse, *rootXform);
    Transform relativeCopy = relative;

    Transform localInverse;
    ShipInverseFrame(localInverse, localRotation, localPos);
    Transform result;
    ObjectShipMath()->MulTransform(result, localInverse, relativeCopy);

    out.Pos = result.translation;
    out.Orient = result.rotation;
    return out;
}
