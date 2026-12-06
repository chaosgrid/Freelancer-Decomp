// Gf::ObjectProp: a room prop (one engine instance from a PetalDB archetype, with optional ship
// loadout equipment and blinking lights). The class is declared in ObjectProp.h.
//
// Retail: freelancer.exe, Client\Gf\ObjectProp.cpp.

#include "ObjectProp.h"

#include "Common/CliArch.h"
#include "Common/ClientMath.h"
#include "Core/GameOptions.h"
#include "Common/MiscUtil.h"

#include "DALib/DALib.h"
#include "Common/Archetype.h"
#include "Common/AsteroidArchetype.h"
#include "Common/EqObjArchetype.h"
#include "Common/Fuse.h"
#include "Common/PetalInterfaceDatabase.h"
#include "Common/EquipmentArchetype.h"
#include "Common/Loadout.h"
#include "Common/FLIDMaker.h"
#include "Common/NewCharDB.h"
#include "Common/RTCSlider.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"

#include <stdint.h>
#include <string.h>

// Types and helpers local to this file.
namespace
{
    // .rdata 0x005cbc74 -- the source path ObjectProp.cpp hands FDUMP.
    char const g_ObjectPropCpp[] = "E:\\FL\\Scratch\\Source\\Client\\Gf\\ObjectProp.cpp";

    // The HardpointSummary FUN_004467e0 allocates (operator new(0x20), then the Common
    // constructor, then vptr 0x005cbd68). That vtable's only slot is FUN_004468d0, the scalar
    // deleting destructor: ~HardpointSummary, then operator delete on flag bit 0.
    class CObjectPropHardpoints : public CHardpointSummary
    {
    public:
        ~CObjectPropHardpoints() override {}
    };

    // FUN_005595a0 (cdecl) -- FUN_00406cd0(Handle, 0, 0) on the companion unless Handle is -1.
    void RecomputeCompanionLOD(Archetype::ICliObj* companion, long handle)
    {
        if (handle == -1)
            return;
        Archetype::CliObjRecomputeLODPickExplicit(companion, handle, nullptr, false);
    }

    // The 0x30-byte frame FUN_004464f0 builds for Engine +0x9c: the 9-dword orientation first,
    // then the position (+0x24..+0x2c).
    // Inlined in FUN_00446ac0 / FUN_00446b40: which options show a prop of Type.
    bool IsPropTypeShown(int type)
    {
        if (type == PETAL_CATEGORY_ROOM)
            return GetGameOption(GAME_OPT_BACKGROUND_GROUP) >= 1;
        if (type == PETAL_CATEGORY_SPACESHIP)
            return GetGameOption(GAME_OPT_OBJECTS_GROUP) != 0 && GetGameOption(GAME_OPT_SHIPS) != 0;
        return GetGameOption(GAME_OPT_OBJECTS_GROUP) != 0;
    }
} // namespace

PropData::PropData()
    : type(-1)
{
    // FUN_00445e20.
    pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(orient);
}

CObjectProp::CObjectProp(CRoomRuntime* inOwner, PropData const& data)
    : CRoomObject(inOwner)
    , m_Instance(ROOM_OBJECT_NO_INSTANCE)
    , m_Type(0)
    , m_Detached(0)
    , m_RoomMain(0)
    , m_Hardpoints(nullptr)
{
    // FUN_00445f40. Retail runs both FUN_00555a40 and FUN_00555a70 on +0x4c.
    m_Scripts.Init();
    m_Scripts.Reset();
    Load(data);
}

CObjectProp::~CObjectProp()
{
    // FUN_00446020. A detached prop leaves its instances alone.
    if (m_Detached == 0 && m_Instance != ROOM_OBJECT_NO_INSTANCE)
    {
        std::list<InstanceIndex>::iterator it = m_Attached.begin();
        for (; it != m_Attached.end(); ++it)
            DALib::g_Engine->DestroyInstance(*it);
        DALib::g_Engine->DestroyInstance(m_Instance);
    }
    m_Scripts.Destroy(); // FUN_00555a90
    if (m_Hardpoints != nullptr)
    {
        delete m_Hardpoints;
        m_Hardpoints = nullptr;
    }
    // The member destructors follow (retail runs FUN_00555a90 a second time, on the already
    // empty table), then ~CRoomObject (FUN_005594b0).
}

void CObjectProp::Update(double deltaSeconds)
{
    // FUN_00446a60. Flashlights.Update is FUN_00558470.
    float const delta = (float)deltaSeconds;
    if (HasRunningLights() != 0)
        m_Flashlights.Update(m_Hardpoints, delta);
    DALib::g_Anim->MixerWalk((unsigned long)m_Instance, delta);
    DALib::g_Engine->UpdateInstance(m_Instance, 2, AsOpaqueDword(delta));
}

InstanceIndex CObjectProp::GetEngineInstance()
{
    // LAB_00443870.
    return m_Instance;
}

void CObjectProp::DrawOpaque(ICamera* /*Camera*/)
{
    // FUN_00446ac0.
    if (!IsPropTypeShown(m_Type))
        return;
    if (m_Detached != 0)
        return;
    // A type-5 prop first casts its shadow (FUN_0044b370).
    if (m_Type == PETAL_CATEGORY_EQUIPMENT_CART)
    {
        GetOwner()->DrawShadow((unsigned long)GetEngineInstance(), 0.0f,
                          0);
    }
    GetOwner()->DrawObject(this); // FUN_0044af60
}

void CObjectProp::DrawTranslucent(ICamera* camera)
{
    // FUN_00446b40. Flashlights.Draw is FUN_00558580.
    if (!IsPropTypeShown(m_Type))
        return;
    if (m_Detached != 0)
        return;
    if (HasRunningLights() == 0)
        return;
    m_Flashlights.Draw(camera);
}

void CObjectProp::Load(PropData const& data)
{
    // FUN_004464f0.
    m_Name = data.name;
    m_Type = data.type;
    char const* templateObject = data.templateObject.c_str();

    Archetype::CRootArchetype* arch = nullptr;
    switch (data.type)
    {
    case PETAL_CATEGORY_ROOM:
    case PETAL_CATEGORY_EQUIPMENT_CART:
    case PETAL_CATEGORY_PROP:
    {
        // The PetalDB record of that category.
        unsigned const id = ResolveTemplate(templateObject);
        PetalInterfaceDatabase::PetalRecord const* record =
            PetalDBGet()->FindRecord(data.type, id);
        LoadPetal(record, templateObject);
        break;
    }
    case PETAL_CATEGORY_SPACESHIP:
        arch = Archetype::GetShip(ResolveTemplate(templateObject));
        break;
    case PETAL_CATEGORY_SOLAR:
        arch = Archetype::GetSolar(ResolveTemplate(templateObject));
        break;
    case PETAL_CATEGORY_ASTEROID:
        arch = Archetype::GetAsteroid(ResolveTemplate(templateObject));
        break;
    case PETAL_CATEGORY_EQUIPMENT:
        arch = Archetype::GetEquipment(ResolveTemplate(templateObject));
        break;
    default:
        break;
    }

    if (data.type >= PETAL_CATEGORY_SPACESHIP && data.type <= PETAL_CATEGORY_EQUIPMENT)
    {
        if (arch == nullptr)
        {
            // The equipment case builds the severity with FUN_00411c50(0x10000, 1), the others
            // pass 0x100001 directly -- the same value.
            unsigned severity = 0x100001;
            if (data.type == PETAL_CATEGORY_EQUIPMENT)
                PackNibbleByte(&severity, 0x10000, 1);
            g_Fdump(severity, "%s(%d) : *** ERROR: No valid archetype for prop %s\n",
                  g_ObjectPropCpp, 0x69, templateObject);
        }
        else
        {
            // +0x13 = the companion's envmap material is not empty; FUN_0041c540, FUN_005595a0.
            Archetype::ICliObj* companion = arch->m_Companion;
            SetEnvMap(Archetype::CliObjEnvmapMaterial(companion)[0] != '\0' ? 1 : 0);
            long handle = -1;
            m_Instance = MiscUtilLoadEngineInstance(arch->m_DAArchetype.m_Value, DALib::g_Data, &m_Scripts,
                                                  nullptr, Archetype::CliObjMaterialPaths(companion),
                                                  &m_MaterialEntries, &handle);
            RecomputeCompanionLOD(companion, handle);
        }
    }

    if (data.type == PETAL_CATEGORY_SPACESHIP && data.loadout.length() != 0 && RtcSlider::IsEnabled("ship_loadouts"))
        LoadLoadout(data.loadout.c_str());

    Transform xform;
    xform.rotation = data.orient;
    xform.translation = data.pos;
    DALib::g_Engine->SetInstanceMatrix(m_Instance, &xform);
    DALib::g_Engine->UpdateInstance(m_Instance, 0, nullptr);
}

void CObjectProp::LoadPetal(void const* recordPtr, char const* templateObject)
{
    // FUN_00446160.
    PetalInterfaceDatabase::PetalRecord const* record =
        static_cast<PetalInterfaceDatabase::PetalRecord const*>(recordPtr);
    if (record == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: No valid PetalDB archetype for prop %s\n",
              g_ObjectPropCpp, 0x86, templateObject);
        return;
    }

    // The record's extra material names as {name, -1} pairs (FUN_0040d830).
    Archetype::CliVc6Vector<Archetype::CliMaterialPathPair> extras;
    extras.cookie = 0;
    extras.begin = nullptr;
    extras.end = nullptr;
    extras.capacity = nullptr;
    std::vector<char const*>::const_iterator it = record->extras.begin();
    for (; it != record->extras.end(); ++it)
    {
        CacheString path;
        path.Clear();
        path.m_Value = *it;
        Archetype::PushMaterialPathPair(&extras, path.m_Value, 0xffffffff);
    }

    char const* mesh = record->mesh.c_str();
    m_Instance = MiscUtilLoadEngineInstance(mesh, DALib::g_Data, &m_Scripts, nullptr, &extras,
                                          &m_MaterialEntries, nullptr);
    delete[] extras.begin;
}

unsigned CObjectProp::ResolveTemplate(char const* templateObject)
{
    // FUN_00446280.
    if (templateObject[0] != '$')
        return CreateID(templateObject);

    // The current base's slot for the indirection. Retail reads each through IBase's vtable
    // (+0x18 .. +0x50, getters of +0x30 .. +0x68); the port's Universe::IBase publishes the same
    // fields directly.
    Universe::IBase* base = Universe::GetBase(GetOwner()->GetBaseID());
    if (_stricmp(templateObject, "$ship_sml_01") == 0)
        return base->m_ShipSml[0];
    if (_stricmp(templateObject, "$ship_sml_02") == 0)
        return base->m_ShipSml[1];
    if (_stricmp(templateObject, "$ship_sml_03") == 0)
        return base->m_ShipSml[2];
    if (_stricmp(templateObject, "$ship_mdm_01") == 0)
        return base->m_ShipMdm[0];
    if (_stricmp(templateObject, "$ship_mdm_02") == 0)
        return base->m_ShipMdm[1];
    if (_stricmp(templateObject, "$ship_mdm_03") == 0)
        return base->m_ShipMdm[2];
    if (_stricmp(templateObject, "$ship_lrg_01") == 0)
        return base->m_ShipLrg[0];
    if (_stricmp(templateObject, "$ship_lrg_02") == 0)
        return base->m_ShipLrg[1];
    if (_stricmp(templateObject, "$ship_lrg_03") == 0)
        return base->m_ShipLrg[2];
    if (_stricmp(templateObject, "$terrain_tiny") == 0)
        return base->m_TerrainTiny;
    if (_stricmp(templateObject, "$terrain_sml") == 0)
        return base->m_TerrainSml;
    if (_stricmp(templateObject, "$terrain_mdm") == 0)
        return base->m_TerrainMdm;
    if (_stricmp(templateObject, "$terrain_lrg") == 0)
        return base->m_TerrainLrg;
    if (_stricmp(templateObject, "$terrain_dyna_01") == 0)
        return base->m_TerrainDyna01;
    if (_stricmp(templateObject, "$terrain_dyna_02") == 0)
        return base->m_TerrainDyna02;

    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Invalid indirection template name %s in prop\n",
          g_ObjectPropCpp, 0xd8, templateObject);
    return 0;
}

void CObjectProp::LoadLoadout(char const* loadoutName)
{
    // FUN_004467e0.
    Loadout::Map const* loadoutMap = Loadout::Get(CreateID(loadoutName));
    if (loadoutMap == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Failed to find loadout %s\n", g_ObjectPropCpp, 0x158,
              loadoutName);
        return;
    }

    m_Hardpoints = new CObjectPropHardpoints();
    m_Hardpoints->AnalyzeInstance(reinterpret_cast<long>(m_Instance));

    std::vector<EquipDesc>::const_iterator it = loadoutMap->items.begin();
    for (; it != loadoutMap->items.end(); ++it)
        AttachEquipment(&*it, m_Hardpoints);
}

void CObjectProp::AttachEquipment(void const* itemPtr, CHardpointSummary* summary)
{
    // FUN_004468f0.
    EquipDesc const* item = static_cast<EquipDesc const*>(itemPtr);
    Archetype::CEquipmentArchetype* arch = Archetype::GetEquipment(item->GetArchID());
    Archetype::ICliObj* companion = arch->m_Companion;

    // A light that is always on blinks on its hardpoint.
    if (arch->GetClassType() == Archetype::A_CLASS_LIGHT)
    {
        if (!static_cast<Archetype::CLightArchetype*>(arch)->m_AlwaysOn)
            return;
        int const index = summary->FindName(item->GetHardpoint().m_Value);
        if (index == -1)
            return;
        m_Flashlights.Add(companion, index);
        return;
    }

    if (!arch->IsAttached())
        return;

    InstanceIndex child = MiscUtilLoadEngineInstance(arch->m_DAArchetype.m_Value, DALib::g_Data, nullptr,
                                             nullptr, Archetype::CliObjMaterialPaths(companion),
                                             &m_MaterialEntries, nullptr);
    m_Attached.push_back(child);

    // FUN_00406cd0.
    ArchetypeIndex archHandle = DALib::g_Engine->GetInstanceArchetype(child);
    Archetype::CliObjRecomputeLODPickExplicit(companion, reinterpret_cast<long>(archHandle),
                                              nullptr, false);
    DALib::g_Engine->ReleaseHandle(archHandle);

    // The item's HP_child goes to the loadout hardpoint (Hardpoint +0x18).
    char const* hpName = item->GetHardpoint().m_Value;
    char const* hpChild = static_cast<Archetype::CAttachedEquipmentArchetype*>(arch)->m_HPChild.m_Value;
    if (hpName == nullptr || hpChild == nullptr)
        return;
    long const parent = summary->FindNameInstance(hpName);
    if (parent == -1)
        return;
    NameKey childKey;
    childKey.name = hpChild;
    childKey.crc = DACOM_CRC::GetCRC32(hpChild);
    NameKey parentKey;
    parentKey.name = hpName;
    parentKey.crc = DACOM_CRC::GetCRC32(hpName);
    DALib::g_Hardpoint->ConnectHardpoints(parent, &parentKey, child,
                                        &childKey);
}
