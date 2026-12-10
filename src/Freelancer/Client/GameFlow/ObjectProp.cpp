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
    // The source path ObjectProp.cpp hands FDUMP.
    char const g_ObjectPropCpp[] = "E:\\FL\\Scratch\\Source\\Client\\Gf\\ObjectProp.cpp";

    // The CHardpointSummary LoadLoadout allocates: a subclass whose only addition is its own
    // destructor.
    class CObjectPropHardpoints : public CHardpointSummary
    {
    public:
        ~CObjectPropHardpoints() override {}
    };

    // Which options show a prop of type (inline in DrawOpaque and DrawTranslucent).
    bool IsPropTypeShown(int type)
    {
        if (type == PETAL_CATEGORY_ROOM)
            return GetGameOption(GAME_OPT_BACKGROUND_GROUP) >= 1;
        if (type == PETAL_CATEGORY_SPACESHIP)
            return GetGameOption(GAME_OPT_OBJECTS_GROUP) != 0 && GetGameOption(GAME_OPT_SHIPS) != 0;
        return GetGameOption(GAME_OPT_OBJECTS_GROUP) != 0;
    }
} // namespace

// Retail: 0x00445e20
PropData::PropData()
    : Type(-1)
{
    Pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(Orient);
}

// Retail: 0x00445f40
CObjectProp::CObjectProp(CRoomRuntime* inOwner, PropData const& data)
    : CRoomObject(inOwner)
    , m_Instance(ROOM_OBJECT_NO_INSTANCE)
    , m_Type(0)
    , m_Detached(0)
    , RoomMain(0)
    , m_Hardpoints(nullptr)
{
    // Both Init and Reset run on the script table, as in the original.
    m_Scripts.Init();
    m_Scripts.Reset();
    Load(data);
}

// Retail: 0x00446020
CObjectProp::~CObjectProp()
{
    // A detached prop leaves its instances alone.
    if (m_Detached == 0 && m_Instance != ROOM_OBJECT_NO_INSTANCE)
    {
        std::list<InstanceIndex>::iterator it = m_Attached.begin();
        for (; it != m_Attached.end(); ++it)
            DALib::g_Engine->DestroyInstance(*it);
        DALib::g_Engine->DestroyInstance(m_Instance);
    }
    m_Scripts.Destroy();
    if (m_Hardpoints != nullptr)
    {
        delete m_Hardpoints;
        m_Hardpoints = nullptr;
    }
    // The member destructors follow (the original destroys the script table a second time,
    // already empty), then ~CRoomObject.
}

// Retail: 0x00446a60
void CObjectProp::Update(double deltaSeconds)
{
    float const delta = (float)deltaSeconds;
    if (RunningLights != 0)
        m_Flashlights.Update(m_Hardpoints, delta);
    DALib::g_Anim->MixerWalk((unsigned long)m_Instance, delta);
    DALib::g_Engine->UpdateInstance(m_Instance, 2, AsOpaqueDword(delta));
}

// Retail: 0x00443870
InstanceIndex CObjectProp::GetEngineInstance()
{
    return m_Instance;
}

// Retail: 0x00446ac0
void CObjectProp::DrawOpaque(ICamera* /*Camera*/)
{
    if (!IsPropTypeShown(m_Type))
        return;
    if (m_Detached != 0)
        return;
    // An equipment cart prop first casts its shadow.
    if (m_Type == PETAL_CATEGORY_EQUIPMENT_CART)
    {
        Owner->DrawShadow((unsigned long)GetEngineInstance(), 0.0f,
                          0);
    }
    Owner->DrawObject(this);
}

// Retail: 0x00446b40
void CObjectProp::DrawTranslucent(ICamera* camera)
{
    if (!IsPropTypeShown(m_Type))
        return;
    if (m_Detached != 0)
        return;
    if (RunningLights == 0)
        return;
    m_Flashlights.Draw(camera);
}

// Retail: 0x004464f0
void CObjectProp::Load(PropData const& data)
{
    m_Name = data.Name;
    m_Type = data.Type;
    char const* templateObject = data.TemplateObject.c_str();

    Archetype::CRootArchetype* arch = nullptr;
    switch (data.Type)
    {
    case PETAL_CATEGORY_ROOM:
    case PETAL_CATEGORY_EQUIPMENT_CART:
    case PETAL_CATEGORY_PROP:
    {
        // The PetalDB record of that category.
        unsigned const id = ResolveTemplate(templateObject);
        PetalInterfaceDatabase::PetalRecord const* record =
            PetalDBGet()->FindRecord(data.Type, id);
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

    if (data.Type >= PETAL_CATEGORY_SPACESHIP && data.Type <= PETAL_CATEGORY_EQUIPMENT)
    {
        if (arch == nullptr)
        {
            // The equipment case builds the severity with PackNibbleByte(0x10000, 1), the others
            // pass 0x100001 directly -- the same value.
            unsigned severity = 0x100001;
            if (data.Type == PETAL_CATEGORY_EQUIPMENT)
                PackNibbleByte(&severity, 0x10000, 1);
            g_Fdump(severity, "%s(%d) : *** ERROR: No valid archetype for prop %s\n",
                  g_ObjectPropCpp, 0x69, templateObject);
        }
        else
        {
            // EnvMap = the companion's envmap material is not empty.
            Archetype::ICliObj* companion = arch->Companion;
            EnvMap = Archetype::CliObjEnvmapMaterial(companion)[0] != '\0' ? 1 : 0;
            long handle = -1;
            m_Instance = MiscUtilLoadEngineInstance(arch->DAArchetype.Value, DALib::g_DataFileSystem, &m_Scripts,
                                                  nullptr, Archetype::CliObjMaterialPaths(companion),
                                                  &MaterialEntries, &handle);
            Archetype::CliObjRecomputeInstanceLODPick(companion, handle);
        }
    }

    if (data.Type == PETAL_CATEGORY_SPACESHIP && data.Loadout.length() != 0 && RtcSlider::IsEnabled("ship_loadouts"))
        LoadLoadout(data.Loadout.c_str());

    Transform xform;
    xform.rotation = data.Orient;
    xform.translation = data.Pos;
    DALib::g_Engine->SetInstanceMatrix(m_Instance, &xform);
    DALib::g_Engine->UpdateInstance(m_Instance, 0, nullptr);
}

// Retail: 0x00446160
void CObjectProp::LoadPetal(void const* recordPtr, char const* templateObject)
{
    PetalInterfaceDatabase::PetalRecord const* record =
        static_cast<PetalInterfaceDatabase::PetalRecord const*>(recordPtr);
    if (record == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: No valid PetalDB archetype for prop %s\n",
              g_ObjectPropCpp, 0x86, templateObject);
        return;
    }

    // The record's extra material names as {name, -1} pairs.
    Archetype::CliVc6Vector<Archetype::CliMaterialPathPair> extras;
    extras.Cookie = 0;
    extras.Begin = nullptr;
    extras.End = nullptr;
    extras.Capacity = nullptr;
    std::vector<char const*>::const_iterator it = record->Extras.begin();
    for (; it != record->Extras.end(); ++it)
    {
        CacheString path;
        path.Clear();
        path.Value = *it;
        Archetype::PushMaterialPathPair(&extras, path.Value, 0xffffffff);
    }

    char const* mesh = record->Mesh.c_str();
    m_Instance = MiscUtilLoadEngineInstance(mesh, DALib::g_DataFileSystem, &m_Scripts, nullptr, &extras,
                                          &MaterialEntries, nullptr);
    delete[] extras.Begin;
}

// Retail: 0x00446280
unsigned CObjectProp::ResolveTemplate(char const* templateObject)
{
    if (templateObject[0] != '$')
        return CreateID(templateObject);

    // The current base's slot for the indirection.
    Universe::IBase* base = Universe::GetBase(Owner->GetBaseID());
    if (_stricmp(templateObject, "$ship_sml_01") == 0)
        return base->ShipSml[0];
    if (_stricmp(templateObject, "$ship_sml_02") == 0)
        return base->ShipSml[1];
    if (_stricmp(templateObject, "$ship_sml_03") == 0)
        return base->ShipSml[2];
    if (_stricmp(templateObject, "$ship_mdm_01") == 0)
        return base->ShipMdm[0];
    if (_stricmp(templateObject, "$ship_mdm_02") == 0)
        return base->ShipMdm[1];
    if (_stricmp(templateObject, "$ship_mdm_03") == 0)
        return base->ShipMdm[2];
    if (_stricmp(templateObject, "$ship_lrg_01") == 0)
        return base->ShipLrg[0];
    if (_stricmp(templateObject, "$ship_lrg_02") == 0)
        return base->ShipLrg[1];
    if (_stricmp(templateObject, "$ship_lrg_03") == 0)
        return base->ShipLrg[2];
    if (_stricmp(templateObject, "$terrain_tiny") == 0)
        return base->TerrainTiny;
    if (_stricmp(templateObject, "$terrain_sml") == 0)
        return base->TerrainSml;
    if (_stricmp(templateObject, "$terrain_mdm") == 0)
        return base->TerrainMdm;
    if (_stricmp(templateObject, "$terrain_lrg") == 0)
        return base->TerrainLrg;
    if (_stricmp(templateObject, "$terrain_dyna_01") == 0)
        return base->TerrainDyna01;
    if (_stricmp(templateObject, "$terrain_dyna_02") == 0)
        return base->TerrainDyna02;

    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Invalid indirection template name %s in prop\n",
          g_ObjectPropCpp, 0xd8, templateObject);
    return 0;
}

// Retail: 0x004467e0
void CObjectProp::LoadLoadout(char const* loadoutName)
{
    Loadout::Map const* loadoutMap = Loadout::Get(CreateID(loadoutName));
    if (loadoutMap == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Failed to find loadout %s\n", g_ObjectPropCpp, 0x158,
              loadoutName);
        return;
    }

    m_Hardpoints = new CObjectPropHardpoints();
    m_Hardpoints->AnalyzeInstance(reinterpret_cast<long>(m_Instance));

    // An item that names no equipment archetype is left out of the prop.
    std::vector<EquipDesc>::const_iterator it = loadoutMap->Items.begin();
    for (; it != loadoutMap->Items.end(); ++it)
    {
        if (Archetype::GetEquipment(it->GetArchID()) == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Loadout %s names equipment 0x%08x, which is not an equipment "
                  "archetype; the item is left out\n",
                  g_ObjectPropCpp, __LINE__, loadoutName, it->GetArchID());
            continue;
        }
        AttachEquipment(&*it, m_Hardpoints);
    }
}

// Retail: 0x004468f0
void CObjectProp::AttachEquipment(void const* itemPtr, CHardpointSummary* summary)
{
    EquipDesc const* item = static_cast<EquipDesc const*>(itemPtr);
    Archetype::CEquipmentArchetype* arch = Archetype::GetEquipment(item->GetArchID());
    Archetype::ICliObj* companion = arch->Companion;

    // A light that is always on blinks on its hardpoint.
    if (arch->GetClassType() == Archetype::A_CLASS_LIGHT)
    {
        if (!static_cast<Archetype::CLightArchetype*>(arch)->AlwaysOn)
            return;
        int const index = summary->FindName(item->GetHardpoint().Value);
        if (index == -1)
            return;
        m_Flashlights.Add(companion, index);
        return;
    }

    if (!arch->IsAttached())
        return;

    InstanceIndex child = MiscUtilLoadEngineInstance(arch->DAArchetype.Value, DALib::g_DataFileSystem, nullptr,
                                             nullptr, Archetype::CliObjMaterialPaths(companion),
                                             &MaterialEntries, nullptr);
    m_Attached.push_back(child);

    ArchetypeIndex archHandle = DALib::g_Engine->GetInstanceArchetype(child);
    Archetype::CliObjRecomputeLODPickExplicit(companion, reinterpret_cast<long>(archHandle),
                                              nullptr, false);
    DALib::g_Engine->ReleaseHandle(archHandle);

    // The item's HP_child goes to the loadout hardpoint.
    char const* hpName = item->GetHardpoint().Value;
    char const* hpChild = static_cast<Archetype::CAttachedEquipmentArchetype*>(arch)->HPChild.Value;
    if (hpName == nullptr || hpChild == nullptr)
        return;
    long const parent = summary->FindNameInstance(hpName);
    if (parent == -1)
        return;
    NameKey childKey;
    childKey.Name = hpChild;
    childKey.CRC = DACOM_CRC::GetCRC32(hpChild);
    NameKey parentKey;
    parentKey.Name = hpName;
    parentKey.CRC = DACOM_CRC::GetCRC32(hpName);
    DALib::g_Hardpoint->ConnectHardpoints(parent, &parentKey, child,
                                        &childKey);
}
