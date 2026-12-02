// The player's ship as a room object in the base view: model rebuild from the ship's loadout,
// equipment mounting, engine effects and sound, launch and landing scripts. The class is
// declared in gf_object_ship.h.
//
// Retail: freelancer.exe, Client\Gf\ObjectShip.cpp.

#include "GameFlow/gf_object_ship.h"

#include "Core/player_state.h" // GetPlayerEquipDescListRetail (FUN_004c4060) & co.
#include "Common/client_cliobj.h"          // CliObjMaterialPaths, CliEngine*, CliObjRecomputeLODPickExplicit
#include "Common/Graphics/fade_to_black.h"          // SetFadeImmediate (FUN_00412070), SetFadeTarget (FUN_00412050)
#include "Core/game_options.h"           // GetGameOption (FUN_005792b0)
#include "GameFlow/gameflow.h"               // FUN_00558a30 / FUN_00558c00
#include "GameFlow/Thorn/gf_script.h"       // g_GFScriptManager (DAT_0066d2d0)
#include "Common/Audio/sound_arch.h"        // LookupClientSoundArch (FUN_0042ae40), PlayClientSoundArch
#include "Common/misc_util.h"              // MiscUtilLoadEngineInstance (FUN_0041c540)
#include "Common/Graphics/vis_effect_arch.h"        // FindEffectArch (FUN_0040f080)

#include "DALib/DALib.h"
#include "Alchemy/Alchemy.h"
#include "Common/Archetype.h"
#include "Common/Object.h"   // CompoundInstanceList
#include "Common/Goods.h"
#include "Common/INIReader.h"       // StringAlloc
#include "Common/CmnMisc.h"      // malloc_strcpy / malloc_strfree
#include "Common/NewCharDB.h"   // RtcSlider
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

namespace
{
    // DAT_00668a9c -- the ObjectShip singleton. Written by RebuildModel, cleared by the destructor.
    CObjectShip* g_GFObjectShip = nullptr;

    // DAT_00668a98 -- ObjectShip.cpp's 3DMathEngine, FUN_005b73e0 on first use.
    CI3DMathEngine* g_ObjectShipMath = nullptr;
    // DAT_00668aac -- the second one, FUN_00448c40's.
    CI3DMathEngine* g_ObjectShipMountMath = nullptr;

    // .rdata 0x005cbdbc.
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

    // The inverse frame the ObjectShip functions build inline: FUN_00447be0 (R^T P), FUN_00411350
    // (negated), FUN_00447b60 with the nine elements pushed transposed, FUN_00447bb0.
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

    void ToFMatrix(Matrix& out, Matrix const& in)
    {
        out = in;
    }

    void ToFVector(Vector& out, Vector const& in)
    {
        out = in;
    }

    // FUN_00447ec0 (cdecl Out, Format, ...) -- vsprintf into a 0x100-byte local, then
    // Out->Value = StringAlloc(Buffer, false). The previous value is not freed (retail).
    void FormatHardpointName(CacheString* out, char const* format, ...)
    {
        char buffer[0x100];
        va_list args;
        va_start(args, format);
        vsprintf(buffer, format, args);
        va_end(args);
        out->m_Value = StringAlloc(buffer, false);
    }

    // FUN_005595a0 (cdecl) -- FUN_00406cd0(Handle, 0, 0) on the companion unless Handle is -1.
    void RecomputeShipCompanionLOD(Archetype::ICliObj* companion, long handle)
    {
        if (handle == -1)
            return;
        Archetype::CliObjRecomputeLODPickExplicit(companion, handle, nullptr, false);
    }

    // The sound play key FUN_00447f90 builds on the stack (0x18 bytes, FUN_00428680's layout:
    // offset, flags, the position, +0x14).
    struct EngineSoundKey
    {
        unsigned offset;    // +0x00 0
        unsigned flags;     // +0x04 low byte (garbage & 0xf8) | 3: looping, spatial
        Vector pos;       // +0x08 the hardpoint instance's position
        // +0x14 the source's attenuation in dB: a float's bits (0 = 0.0). Declared unsigned
        // because a float member set to 0.0f compiles to a different instruction sequence in
        // StartEngineSound than the plain integer store of 0.
        unsigned attenuationDB;
    };
}

// FUN_00447be0.
void ShipTransposeRotate(Vector& out, Matrix const& m, Vector const& v)
{
    Vector scratch;
    ObjectShipMath()->TransposeTransform(scratch, m, v);
    out = scratch;
}

// ---------------------------------------------------------------------------------------
// The description
// ---------------------------------------------------------------------------------------

ObjectShipDesc::ObjectShipDesc()
    : ship(nullptr), launchScript(nullptr), shadow(0), floorHeight(0.0f), equipment(nullptr)
{
    // FUN_00446bf0.
    pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(orient);
}

ObjectShipDesc::~ObjectShipDesc()
{
    // FUN_00446c50.
    MallocStrfree(&launchScript);
}

// ---------------------------------------------------------------------------------------
// Engine flame effects (+0xa0)
// ---------------------------------------------------------------------------------------

ObjectShipEngineFX::ObjectShipEngineFX()
    : m_Instance(ROOM_OBJECT_NO_INSTANCE), m_Stopping(0), m_Lifetime(0.0f)
{
    // LAB_00446c60. The frame (+0x0c..+0x3b) is not written.
    m_Particles.m_Effect = nullptr;
    m_Particles.m_Vis = nullptr;
}

ObjectShipEngineFX::~ObjectShipEngineFX()
{
    // FUN_00446c80.
    m_Particles.Destroy();
    m_Instance = ROOM_OBJECT_NO_INSTANCE;
    m_Stopping = 0;
    m_Lifetime = 0.0f;
}

void ObjectShipEngineFX::Start(unsigned archID, float inLifetime, InstanceIndex inInstance,
                                Vector const& inPos, Matrix const& inOrient)
{
    // FUN_00446ca0.
    m_Particles.Destroy();
    m_Orient = inOrient;
    m_Instance = inInstance;
    m_Pos = inPos;
    m_Stopping = 0;
    m_Lifetime = 0.0f;

    // Retail does not test the archetype for null.
    Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(archID);
    if (equip->GetClassType() == Archetype::A_CLASS_ENGINE)
    {
        // The companion's +0x9c flame_effect.
        IDString const* const flame = Archetype::CliEngineFlameEffect(equip->m_Companion);
        if (!flame->IsEmpty())
        {
            EffectArch* const arch = FindEffectArch(&flame->m_ID);
            if (arch != nullptr)
            {
                if (m_Particles.Create(arch->m_VisEffect))
                {
                    m_Stopping = 0;
                    m_Lifetime = inLifetime;
                    Update(0.0f);
                    return;
                }
            }
            else
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: Cannot load engine flame effect ID=%u, name=%s\n",
                      g_ObjectShipCpp, 0x84, flame->m_ID, flame->GetString());
            }
        }
    }
    Update(0.0f);
}

void ObjectShipEngineFX::Update(float delta)
{
    // FUN_00446d90.
    if (m_Particles.m_Effect == nullptr)
        return;

    // The effect's frame = the instance's transform times the local frame.
    Transform local;
    ToFMatrix(local.rotation, m_Orient);
    ToFVector(local.translation, m_Pos);
    Transform const* const instanceXform =
        DALib::g_Engine->GetInstanceTransform(m_Instance);
    Transform product;
    ObjectShipMath()->MulTransform(product, *instanceXform, local);
    Transform xform = product;

    m_Particles.m_Effect->SetTransform(0, &xform);
    // IFxEffect slots 7 / 8 take the float Delta as a pointer-sized argument.
    m_Particles.m_Effect->ComposeTransforms(BitCast<void*>(delta));
    m_Particles.m_Effect->Update(BitCast<void*>(delta));

    if (m_Stopping == 0)
    {
        // x87 compare: a negative or NaN Lifetime is endless.
        if (!((double)m_Lifetime >= 0.0))
            return;
        // The float is stored, the unrounded difference compared; a NaN keeps counting.
        double const remaining = (double)m_Lifetime - (double)delta;
        m_Lifetime = (float)remaining;
        if (remaining > 0.0 || remaining != remaining)
            return;
        if (m_Particles.m_Effect != nullptr)
            m_Particles.m_Effect->DestroyNodes(reinterpret_cast<void*>(1));
        m_Stopping = 1;
        m_Lifetime = 0.0f;
        return;
    }

    // Stopping: only the low byte of the result is tested.
    Genresult const done = m_Particles.m_Effect->IsFinished(reinterpret_cast<void*>(4));
    if (((unsigned)done & 0xff) != 0)
        m_Particles.Destroy();
}

// ---------------------------------------------------------------------------------------
// Engine sounds (+0xa4 / +0xa8)
// ---------------------------------------------------------------------------------------

ObjectShipEngineSound::ObjectShipEngineSound()
    : instance(ROOM_OBJECT_NO_INSTANCE), source(nullptr)
{
    // LAB_00446eb0.
}

ObjectShipEngineSound::~ObjectShipEngineSound()
{
    // FUN_00446ec0.
    if (source != nullptr)
        source->SetLooping(0);
    instance = ROOM_OBJECT_NO_INSTANCE;
    source = nullptr;
}

// ---------------------------------------------------------------------------------------
// ObjectShip
// ---------------------------------------------------------------------------------------

CObjectShip* GFObjectShip()
{
    // FUN_00446be0.
    return g_GFObjectShip;
}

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
    // FUN_00446ef0.
    m_Visuals.ResetFields();
    Load(desc);
}

CObjectShip::~CObjectShip()
{
    // FUN_00446fb0.
    if (m_Equipment != nullptr)
        delete m_Equipment;
    MallocStrfree(&m_LaunchScript);
    int index = 0;
    for (index = 0; index < m_Visuals.m_Count; ++index)
        m_Visuals.Detach(index);
    delete[] m_EngineFX;
    delete[] m_LoopSounds;
    delete[] m_RumbleSounds;
    m_EngineFX = nullptr;
    m_LoopSounds = nullptr;
    m_RumbleSounds = nullptr;
    m_Visuals.Clear();
    // +0x70 keeps its value after the model is destroyed.
    if (m_Instance != ROOM_OBJECT_NO_INSTANCE)
        DALib::g_Engine->DestroyInstance(m_Instance);
    // Cleared whichever ship this is.
    g_GFObjectShip = nullptr;
}

bool CObjectShip::IsVisible()
{
    // FUN_0044fd00.
    return false;
}

void CObjectShip::Load(ObjectShipDesc const& desc)
{
    // FUN_00447120.
    m_Ship = desc.ship;
    m_Pos = desc.pos;
    m_Orient = desc.orient;
    MallocStrcpy(&m_LaunchScript, desc.launchScript);
    m_Shadow = desc.shadow;
    SetFloorHeight(desc.floorHeight);
    m_Equipment = new EquipDescList();
    m_Equipment->m_Items = desc.equipment->m_Items;
    m_ScriptState = SHIP_SCRIPT_NONE;
    RebuildModel();
    m_RenderMode = ROOM_RENDER_MESH;
    m_LightGroup = 3;
    m_Layer = 0;
    m_RunningLights = 0;
}

void CObjectShip::RebuildModel()
{
    // FUN_00447210.
    g_GFObjectShip = this;
    int index = 0;
    for (index = 0; index < m_Visuals.m_Count; ++index)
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

    // Retail reads the ship archetype with no test (004472bf); without one (the player has no
    // ship) the port leaves the model empty, as a failed instance load does.
    if (m_Ship == nullptr)
        return;

    // The material entries go into RoomObject +0x20.
    Archetype::ICliObj* const companion = m_Ship->m_Companion;
    long handle = -1;
    m_Instance = MiscUtilLoadEngineInstance(m_Ship->m_DAArchetype.m_Value, DALib::g_Data, nullptr, nullptr,
                                          Archetype::CliObjMaterialPaths(companion),
                                          &m_MaterialEntries, &handle);
    if (m_Instance != ROOM_OBJECT_NO_INSTANCE)
    {
        GFShipApplyCollisionDamage(m_Instance);
        Csys frame;
        frame.m_Pos = m_Pos;
        frame.m_Orient = m_Orient;
        GFShipPlaceOnMount(m_Instance, &frame);
        // +0x13.
        m_EnvMap = Archetype::CliObjEnvmapMaterial(companion)[0] != '\0' ? 1 : 0;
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

void CObjectShip::BuildHardpointArrays()
{
    // FUN_00447690.
    int const hpCount = m_Visuals.m_Count;
    m_EngineFX = new ObjectShipEngineFX[hpCount];
    m_LoopSounds = new ObjectShipEngineSound[hpCount];
    m_RumbleSounds = new ObjectShipEngineSound[hpCount];
    // get_instance is called once per array.
    int index = 0;
    for (index = 0; index < hpCount; ++index)
    {
        m_LoopSounds[index].instance =
            m_Visuals.m_Summary->GetInstance(index);
        m_RumbleSounds[index].instance =
            m_Visuals.m_Summary->GetInstance(index);
    }
}

void CObjectShip::Update(double deltaSeconds)
{
    // LAB_004473a0.
    if (GetGameOption(GAME_OPT_OBJECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_SHIPS) == 0)
        return;

    float const delta = deltaSeconds;
    int index = 0;
    for (index = 0; index < m_Visuals.m_Count; ++index)
    {
        // A bound sound follows its instance.
        ObjectShipEngineSound& loop = m_LoopSounds[index];
        if (loop.instance != ROOM_OBJECT_NO_INSTANCE && loop.source != nullptr)
        {
            const float* const at = reinterpret_cast<const float*>(DALib::g_Engine->GetInstancePosition(loop.instance));
            Vector where = {at[0], at[1], at[2]};
            loop.source->SetPosition(&where);
        }
        ObjectShipEngineSound& rumble = m_RumbleSounds[index];
        if (rumble.instance != ROOM_OBJECT_NO_INSTANCE && rumble.source != nullptr)
        {
            const Vector* const at = DALib::g_Engine->GetInstancePosition(rumble.instance);
            Vector where = {at->x, at->y, at->z};
            rumble.source->SetPosition(&where);
        }
        m_EngineFX[index].Update(delta);
    }

    DALib::g_Anim->MixerWalk((unsigned long)m_Instance, delta);
    DALib::g_Engine->UpdateInstance(m_Instance, 0, AsOpaqueDword(delta));
    if (m_RunningLights != 0)
        m_Visuals.UpdateFlashLights(delta);
}

InstanceIndex CObjectShip::GetEngineInstance()
{
    // LAB_00451360.
    return m_Instance;
}

void CObjectShip::DrawOpaque(ICamera* camera)
{
    // LAB_00447500.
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
        m_Owner->DrawShadow((unsigned long)m_Instance, height, 0);
    }
    m_Owner->DrawObject(this);
}

void CObjectShip::DrawTranslucent(ICamera* camera)
{
    // LAB_00447570.
    if (GetGameOption(GAME_OPT_OBJECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_SHIPS) == 0)
        return;
    if (m_RunningLights == 0)
        return;
    m_Visuals.DrawFlashLights(camera);
}

void CObjectShip::DrawEffects(ICamera* camera)
{
    // LAB_004475b0.
    if (GetGameOption(GAME_OPT_OBJECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_SHIPS) == 0)
        return;
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_PARTICLES) == 0)
        return;
    int index = 0;
    for (index = 0; index < m_Visuals.m_Count; ++index)
        m_EngineFX[index].m_Particles.Draw(camera);
}

void CObjectShip::StartEngineEffects()
{
    // FUN_00447d70. Only the first engine in the player's list is used.
    EquipDescList& list = GetPlayerEquipDescListRetail();
    std::list<EquipDesc>::iterator it = list.m_Items.begin();
    for (; it != list.m_Items.end(); ++it)
    {
        Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(it->GetArchID());
        if (equip != nullptr && equip->GetClassType() == Archetype::A_CLASS_ENGINE)
            break;
    }
    if (it == list.m_Items.end())
        return;

    unsigned const archID = it->GetArchID();
    int const nozzles = m_Ship->m_NumExhaustNozzles; // +0xfc
    CacheString hpName;
    hpName.Clear();
    int number = 0;
    for (number = 1; number <= nozzles; ++number)
    {
        FormatHardpointName(&hpName, "HpEngine0%d", number);
        int const index = m_Visuals.m_Summary->FindName(hpName.m_Value);
        if (index == -1)
            continue;
        HardpointInfo const& info = m_Visuals.m_Summary->GetInfo(index);
        const InstanceIndex hpInstance =
            m_Visuals.m_Summary->GetInstance(index);
        m_EngineFX[index].Start(archID, -1.0f, hpInstance, info.position, info.orient);
    }
}

void CObjectShip::StopEngineEffects()
{
    // FUN_00447f00.
    int index = 0;
    for (index = 0; index < m_Visuals.m_Count; ++index)
    {
        ObjectShipEngineFX& fx = m_EngineFX[index];
        if (fx.m_Particles.m_Effect != nullptr)
            fx.m_Particles.m_Effect->DestroyNodes(reinterpret_cast<void*>(1));
        fx.m_Stopping = 1;
        fx.m_Lifetime = 0.0f;
    }
}

void CObjectShip::StartEngineSound()
{
    // FUN_00447f90. Unlike StartEngineEffects, every engine of the player's list is walked; a
    // later engine overwrites the sources of an earlier one without releasing them (retail).
    EquipDescList& list = GetPlayerEquipDescListRetail();
    std::list<EquipDesc>::iterator it = list.m_Items.begin();
    for (; it != list.m_Items.end(); ++it)
    {
        Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(it->GetArchID());
        if (equip == nullptr)
            continue;
        if (equip->GetClassType() != Archetype::A_CLASS_ENGINE)
            continue;

        Archetype::ICliObj* const companion = equip->m_Companion;
        int const nozzles = m_Ship->m_NumExhaustNozzles;
        CacheString hpName;
        hpName.Clear();
        int number = 0;
        for (number = 1; number <= nozzles; ++number)
        {
            FormatHardpointName(&hpName, "HpEngine0%d", number);
            int const index = m_Visuals.m_Summary->FindName(hpName.m_Value);
            if (index == -1)
                continue;

            // character_loop_sound (+0x78), the element's source as the handle. Retail keeps
            // bits 3..7 of the flag byte from an unwritten stack slot; the port writes 0.
            ObjectShipEngineSound& loop = m_LoopSounds[index];
            const Vector* const loopAt = DALib::g_Engine->GetInstancePosition(loop.instance);
            EngineSoundKey loopKey;
            loopKey.offset = 0;
            loopKey.flags = 3;
            loopKey.pos = *loopAt;
            loopKey.attenuationDB = 0;
            PlayClientSoundArch(LookupClientSoundArch(Archetype::CliEngineCharacterLoopSound(companion)),
                                reinterpret_cast<unsigned*>(&loopKey),
                                &loop.source, 0);

            // rumble_sound (+0x60), the same way.
            ObjectShipEngineSound& rumble = m_RumbleSounds[index];
            const Vector* const rumbleAt = DALib::g_Engine->GetInstancePosition(rumble.instance);
            EngineSoundKey rumbleKey;
            rumbleKey.offset = 0;
            rumbleKey.flags = 3;
            rumbleKey.pos = *rumbleAt;
            rumbleKey.attenuationDB = 0;
            PlayClientSoundArch(LookupClientSoundArch(Archetype::CliEngineRumbleSound(companion)),
                                reinterpret_cast<unsigned*>(&rumbleKey),
                                &rumble.source, 0);
        }
    }
}

void CObjectShip::StopEngineSound()
{
    // FUN_004481b0.
    int index = 0;
    for (index = 0; index < m_Visuals.m_Count; ++index)
    {
        if (m_LoopSounds[index].source != nullptr)
            m_LoopSounds[index].source->SetLooping(0);
        if (m_RumbleSounds[index].source != nullptr)
            m_RumbleSounds[index].source->SetLooping(0);
    }
}

void CObjectShip::SetEngineSoundAttenuation(float attenuation)
{
    // FUN_00448210.
    int index = 0;
    for (index = 0; index < m_Visuals.m_Count; ++index)
    {
        if (m_LoopSounds[index].source != nullptr)
            m_LoopSounds[index].source->SetAttenuation(attenuation);
        if (m_RumbleSounds[index].source != nullptr)
            m_RumbleSounds[index].source->SetAttenuation(attenuation);
    }
}

void CObjectShip::SetEquipment(EquipDescList const* list)
{
    // FUN_00448540.
    if (m_Equipment != nullptr)
        delete m_Equipment;
    m_Equipment = new EquipDescList();
    m_Equipment->m_Items = list->m_Items;
}

void CObjectShip::SetShipArchetype(unsigned archID)
{
    // FUN_00448680.
    m_Ship = Archetype::GetShip(archID);
}

void CObjectShip::MountEquipment(int combined, unsigned archID, unsigned short /*Id*/,
                                 CacheString const* hardpoint, int /*Count*/, float /*Health*/)
{
    // FUN_004477d0. The cargo bay is compared by pointer.
    if (hardpoint->m_Value == EquipDesc::CARGO_BAY_HP_NAME.m_Value)
        return;
    int const index = m_Visuals.m_Summary->FindName(hardpoint->m_Value);
    if (index == -1)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: missing hardpoint (%s)", g_ObjectShipCpp, 0x275,
              hardpoint->m_Value);
        return;
    }
    // Only an item that was not folded into an existing one.
    if (combined == 0)
        m_Visuals.Attach(index, Archetype::GetEquipment(archID));
}

void CObjectShip::UnmountEquipment(int removeResult, unsigned /*ArchId*/, unsigned /*Id*/,
                                   CacheString const* hardpoint, unsigned /*Count*/)
{
    // FUN_00447850.
    if (hardpoint->m_Value == EquipDesc::CARGO_BAY_HP_NAME.m_Value)
        return;
    int const index = m_Visuals.m_Summary->FindName(hardpoint->m_Value);
    if (index == -1)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: missing hardpoint (%s)", g_ObjectShipCpp, 0x295,
              hardpoint->m_Value);
        return;
    }
    // Only when the item was erased.
    if (removeResult == 0)
        m_Visuals.Detach(index);
}

void CObjectShip::PlayLaunchScript()
{
    // FUN_00447cd0.
    if (m_LaunchScript == nullptr)
    {
        RequestGameflowMissionBriefing();
        return;
    }
    GFScriptSequence* const sequence = g_GFScriptManager.CreateSequence(m_Owner, 0);
    Csys frame;
    frame.SetIdentity();
    sequence->AddScript(m_LaunchScript, 0, &frame, nullptr);
    sequence->m_BindMode = 0;
    sequence->m_Letterbox = 1;
    sequence->m_Fade = 1;
    sequence->m_ApplySpatial = 1;
    sequence->m_RestoreCamera = 0;
    sequence->m_Priority = 1;
    sequence->m_Transition = 1;
    sequence->m_Callback = &CObjectShip::OnScriptStopped;
    sequence->m_CallbackA = this;
    sequence->m_CallbackB = nullptr;
    sequence->Play();
    m_ScriptState = SHIP_SCRIPT_LAUNCHING;
    RequestGameflowStateFive();
}

void CObjectShip::PlayLandingScript(char const* script)
{
    // FUN_00447c30.
    SetFadeImmediate(1.0f);
    // 1.0 / DAT_0061650c divided in double, then rounded to float.
    SetFadeTarget(0.0f, static_cast<float>(1.0 / static_cast<double>(GetFadeDuration())));
    GFScriptSequence* const sequence = g_GFScriptManager.CreateSequence(m_Owner, 0);
    Csys frame;
    frame.SetIdentity();
    sequence->AddScript(script, 0, &frame, nullptr);
    sequence->m_BindMode = 0;
    sequence->m_Letterbox = 1;
    sequence->m_ApplySpatial = 1;
    sequence->m_RestoreCamera = 1;
    sequence->m_Priority = 1;
    sequence->m_Callback = &CObjectShip::OnScriptStopped;
    sequence->m_CallbackA = this;
    sequence->m_CallbackB = nullptr;
    sequence->m_PropsToRoom = 1;
    sequence->Play();
    m_ScriptState = SHIP_SCRIPT_LANDING;
}

void __cdecl CObjectShip::OnScriptStopped(void* shipPtr, void* /*Unused*/, unsigned char /*bArg*/)
{
    // LAB_00448270.
    CObjectShip* const ship = static_cast<CObjectShip*>(shipPtr);
    if (ship->m_ScriptState == SHIP_SCRIPT_NONE)
        return;
    if (ship->m_ScriptState == SHIP_SCRIPT_LAUNCHING)
    {
        // +0xac is left at 1.
        RequestGameflowMissionBriefing();
        return;
    }
    if (ship->m_ScriptState == SHIP_SCRIPT_LANDING)
        ship->m_ScriptState = SHIP_SCRIPT_NONE;
}

// ---------------------------------------------------------------------------------------
// DealerShipObject
// ---------------------------------------------------------------------------------------

DealerShipDesc::DealerShipDesc()
    : ship(nullptr), shadow(0), height(0.0f), loadout(nullptr)
{
    // FUN_00443770.
    pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(orient);
}

CDealerShipObject::CDealerShipObject(CRoomRuntime* inOwner, DealerShipDesc const& desc)
    : CRoomObject(inOwner), m_Instance(ROOM_OBJECT_NO_INSTANCE), m_Shadow(0)
{
    // FUN_004437d0.
    m_Visuals.ResetFields();
    Load(desc);
}

CDealerShipObject::~CDealerShipObject()
{
    // FUN_004438a0.
    m_Visuals.Clear();
    if (m_Instance != ROOM_OBJECT_NO_INSTANCE)
        DALib::g_Engine->DestroyInstance(m_Instance);
}

bool CDealerShipObject::IsVisible()
{
    // FUN_0044fd00.
    return false;
}

void CDealerShipObject::Load(DealerShipDesc const& desc)
{
    // FUN_00443920.
    m_Shadow = desc.shadow;
    // 1.6f is the float DAT_005cb908.
    SetFloorHeight((float)((double)desc.height - (double)1.6f));

    // The material entries go into RoomObject +0x20.
    Archetype::ICliObj* const companion = desc.ship->m_Companion;
    long handle = -1;
    m_Instance = MiscUtilLoadEngineInstance(desc.ship->m_DAArchetype.m_Value, DALib::g_Data, nullptr,
                                          nullptr, Archetype::CliObjMaterialPaths(companion),
                                          &m_MaterialEntries, &handle);
    if (m_Instance != ROOM_OBJECT_NO_INSTANCE)
    {
        Csys frame;
        frame.m_Pos = desc.pos;
        frame.m_Orient = desc.orient;
        GFShipPlaceOnMount(m_Instance, &frame);
        m_EnvMap = Archetype::CliObjEnvmapMaterial(companion)[0] != '\0' ? 1 : 0;
        // No "ship_loadouts" test and no flashlights here, unlike the player's ship.
        m_Visuals.Populate(m_Instance);
        m_Visuals.AttachAll(desc.loadout);
    }
    // On both paths.
    m_LightGroup = 3;
    m_Layer = 0;
    m_RenderMode = ROOM_RENDER_MESH;
    RecomputeShipCompanionLOD(companion, handle);
}

void CDealerShipObject::Update(double deltaSeconds)
{
    // LAB_00443a10. No option test.
    DALib::g_Engine->UpdateInstance(m_Instance, 0, AsOpaqueDword((float)deltaSeconds));
}

InstanceIndex CDealerShipObject::GetEngineInstance()
{
    // LAB_00443870.
    return m_Instance;
}

void CDealerShipObject::DrawOpaque(ICamera* /*Camera*/)
{
    // FUN_00443a30. No option, model or camera test.
    if (m_Shadow != 0)
    {
        float const height = GetFloorHeight();
        m_Owner->DrawShadow((unsigned long)m_Instance, height, 0);
    }
    m_Owner->DrawObject(this);
}

// ---------------------------------------------------------------------------------------
// Free functions
// ---------------------------------------------------------------------------------------

void GFShipApplyCollisionDamage(InstanceIndex instancePtr)
{
    // FUN_004482b0. Always the player's ship archetype and collision groups.
    long const instance = instancePtr;
    Archetype::CShipArchetype* const ship = Archetype::GetShip(GetPlayerShipArchetypeIDRetail());
    std::list<CollisionGroupDesc>& groups = GetPlayerCollisionGroupListRetail();
    int partCount = 0;
    long* parts = nullptr;
    CompoundInstanceList(instance, &partCount, &parts);

    // A destroyed group (health exactly 0; a NaN does not count) removes every part whose
    // engine name is the group's obj.
    std::list<CollisionGroupDesc>::iterator it = groups.begin();
    for (; it != groups.end(); ++it)
    {
        if (!(it->health == 0.0f))
            continue;
        int partIndex = 0;
        for (partIndex = 0; partIndex < partCount; ++partIndex)
        {
            const InstanceIndex part = parts[partIndex];
            EngineName nameOut;
            char const* name = DALib::g_Engine->GetInstanceName(&nameOut, part)->text;
            if (name == nullptr)
                name = "";
            Archetype::CollisionGroup const* const group = ship->GetGroupByID(it->id);
            // Retail re-tests the name after forcing it to "".
            if (name == nullptr || group == nullptr)
                continue;
            if (_stricmp(name, group->objName) != 0) // DACOM stricmp
                continue;
            DALib::g_Engine->DestroyInstance(part);
            parts[partIndex] = -1;
        }
    }

    CHardpointSummary summary;
    summary.AnalyzeInstance(instance);
    // Each destroyed group's dmg_obj meshes hang by "DpConnect" on the dmg_hp hardpoint; the
    // parent instance is not checked (retail).
    for (it = groups.begin(); it != groups.end(); ++it)
    {
        if (!(it->health == 0.0f))
            continue;
        // Retail (00448423 `call [005c6220h]; mov eax,[eax+44h]`) reads the group's damage list
        // through null when the ship archetype has no group with this id; the port skips the
        // group, as the loop above does.
        Archetype::CollisionGroup const* const group = ship->GetGroupByID(it->id);
        if (group == nullptr)
            continue;
        std::vector<Archetype::DamageObjInfo>::const_iterator dmg = group->dmgObjs.m_Items->begin();
        for (; dmg != group->dmgObjs.m_Items->end(); ++dmg)
        {
            char const* const hpName = dmg->hardpoint.m_Value;
            Archetype::CRootArchetype* const arch = Archetype::GetSimple(dmg->arch.m_ID);
            const InstanceIndex child = MiscUtilLoadEngineInstance(
                arch->m_DAArchetype.m_Value, DALib::g_Data, nullptr, nullptr,
                Archetype::CliObjMaterialPaths(arch->m_Companion), nullptr, nullptr);
            HardpointKey childKey;
            childKey.name = "DpConnect";
            childKey.crc = DACOM_CRC::GetCRC32("DpConnect");
            HardpointKey parentKey;
            parentKey.name = hpName;
            parentKey.crc = DACOM_CRC::GetCRC32(hpName);
            long const parent = summary.FindNameInstance(hpName);
            DALib::g_Hardpoint->ConnectHardpoints((intptr_t)parent,
                                                &parentKey, child, &childKey);
        }
    }

    summary.Destroy();
    ::operator delete(parts);
}

void GFShipPlaceOnMount(InstanceIndex instance, Csys const* frame)
{
    // FUN_00448c40. Only the low byte of GetHardpoint's result is tested.
    const ArchetypeIndex archHandle = DALib::g_Engine->GetInstanceArchetype(instance);
    HardpointKey key;
    key.name = "HpMount";
    key.crc = DACOM_CRC::GetCRC32("HpMount");
    HardpointInfo mount;
    if ((DALib::g_Hardpoint->GetHardpoint(archHandle, &key, &mount) & 0xff) == 0)
    {
        mount.position = {0.0f, 0.0f, 0.0f};
        MatrixSetIdentity(mount.orient);
    }
    DALib::g_Engine->ReleaseHandle(archHandle);

    Matrix mountRotation;
    ToFMatrix(mountRotation, mount.orient);
    Vector mountPos;
    ToFVector(mountPos, mount.position);
    Transform inverse;
    ShipInverseFrame(inverse, mountRotation, mountPos);

    // DAT_00668aac, this function's own math engine.
    Transform frameXform;
    ToFMatrix(frameXform.rotation, frame->m_Orient);
    ToFVector(frameXform.translation, frame->m_Pos);
    Transform placed;
    ObjectShipMountMath()->MulTransform(placed, frameXform, inverse);

    Transform copy = placed;
    DALib::g_Engine->SetInstanceMatrix(instance, &copy);
    DALib::g_Engine->UpdateInstance(instance, 0, nullptr);
}

Csys GFShipMountOffset(CHardpointSummary const* summary, char const* hpName, InstanceIndex rootInstance)
{
    // FUN_004478c0.
    Csys out;
    int const index = summary->FindName(hpName);
    if (index == -1)
    {
        out.m_Pos = {0.0f, 0.0f, 0.0f};
        MatrixSetIdentity(out.m_Orient);
        return out;
    }

    // The hardpoint record is 0x48 bytes.
    const InstanceIndex hpInstance =
        summary->GetInstance(index);
    HardpointInfo const info = summary->GetInfo(index);
    Matrix localRotation;
    ToFMatrix(localRotation, info.orient);
    Vector localPos;
    ToFVector(localPos, info.position);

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

    out.m_Pos = result.translation;
    out.m_Orient = result.rotation;
    return out;
}
