// The server's asteroid bookkeeping: per-system asteroid fields and cubes, and the objects that
// stand in for live asteroids and mines (CSrvMedAsteroid, CSrvMedMine).
//
// Retail: Server.dll, Server\Space\SrvAsteroid.cpp.

#include "Server/Pub.h"
#include "Common/Hierarchy.h"
#include "Common/PhySys.h"
#include "Common/AsteroidSystem.h"
#include "Server/PlayerData.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "Common/Reputation.h"
#include "Server/StarSystem.h"
#include "SrvGameObject.h"
#include "Common/IObjDB.h"
#include "DALib/DALib.h"
#include "RPC/IClient.h"
#include "../ServerInternal.h"
#include <windows.h>
#include <cstring>
#include <cmath>
#include <list>
#include <map>

// ===========================================================================
// SrvAsteroid -- the server's per-system asteroid bookkeeping.
//
// Three levels, all owned by the file-static map g_SrvAsteroidSystems:
//   std::map<unsigned int, SrvAsteroidSystem>   one per loaded system
//     SrvAsteroidSystem::m_Fields               one SrvAsteroidField per
//                                               CmnAsteroid::AsteroidField
//       SrvAsteroidField::Cubes                one SrvAsteroidCube per cube
//                                               that reported changes
//         SrvAsteroidCube::Objects             the server object standing in
//                                               for each live asteroid/mine
//
// The server objects are CSrvMedAsteroid and CSrvMedMine, declared in SrvGameObject.h;
// CStarSystem makes them (CreateMedAsteroid / CreateMedMine).
// ===========================================================================

namespace SrvAsteroid {
// Types and helpers local to this file.
namespace {

typedef std::map<unsigned int, SrvAsteroidSystem> SrvAsteroidSystemMap;

SrvAsteroidSystemMap g_SrvAsteroidSystems;

} // namespace

// 2 when the system is already loaded (ref-counted), else 1 after loading.
// Retail: 0x06d032b0
int SrvAsteroid_LoadSystem(unsigned int systemID, const char* path) {
    SrvAsteroidSystemMap::iterator it = g_SrvAsteroidSystems.find(systemID);
    if (it != g_SrvAsteroidSystems.end()) {
        ++it->second.m_RefCount;
        return 2;
    }
    it = g_SrvAsteroidSystems.insert(std::make_pair(systemID, SrvAsteroidSystem())).first;
    ++it->second.m_RefCount;
    it->second.m_SystemID = systemID;
    it->second.Load(path);
    return 1;
}

// 0 when missing, 2 while still referenced, 1 after the erase.
// Retail: 0x06d03410
int SrvAsteroid_UnloadSystem(unsigned int systemID) {
    SrvAsteroidSystemMap::iterator it = g_SrvAsteroidSystems.find(systemID);
    if (it == g_SrvAsteroidSystems.end())
        return 0;
    if (--it->second.m_RefCount != 0)
        return 2;
    g_SrvAsteroidSystems.erase(it);
    return 1;
}

// The value of a field entry's cube map: one cube that reported changes and the server
// objects standing in for its live asteroids and mines.
struct SrvAsteroidCube {
    CmnAsteroid::AsteroidCube* Cube;
    unsigned int SystemID;                         // ApplyMarker looks it up in g_SysMap
    unsigned long CubeID;
    int CubeSize;
    // AsteroidMarker::AsteroidID -> the server object. SrvAsteroidField::Update erases the
    // cubes whose map is empty.
    std::map<unsigned long, CSrvGameObject*> Objects;

    SrvAsteroidCube()
        : Cube(nullptr)
        , SystemID(0)
        , CubeID(0)
        , CubeSize(0xfa) {
    }

    // DestroyNotify on every object, in map order.
    // Retail: 0x06d048f0
    ~SrvAsteroidCube() {
        for (std::map<unsigned long, CSrvGameObject*>::iterator it = Objects.begin(); it != Objects.end(); ++it)
            it->second->DestroyNotify();
    }

    void ApplyMarker(CmnAsteroid::AsteroidMarker const* marker);
};

// A field entry: one common asteroid field and the cubes of it that reported changes.
struct SrvAsteroidField {
    CmnAsteroid::AsteroidField* Field;
    std::map<unsigned long, SrvAsteroidCube> Cubes;      // keyed by CubeID
    int CubeSize;
    unsigned int SystemID;

    SrvAsteroidField()
        : Field(nullptr)
        , CubeSize(0xfa)
        , SystemID(0) {
    }

    // The cube map's destructor runs after this body, as in the original.
    // Retail: 0x06d03fc0
    ~SrvAsteroidField() {
        if (Field != nullptr)
            Field->Release();
    }

    void SetField(CmnAsteroid::AsteroidField* inField);
    void Load(char const* path);
    void Update();
};

// The argument is the CStarSystem as an IObjDB; GetZoneDB gives its
// Universe::ISystem, whose NicknameID keys the map.
// Retail: 0x06d03480
void SrvAsteroid_UpdateSystem(IObjDB* db) {
    Universe::ISystem const* info = db->GetZoneDB();
    unsigned int systemID = info->NicknameID;
    SrvAsteroidSystemMap::iterator it = g_SrvAsteroidSystems.find(systemID);
    if (it == g_SrvAsteroidSystems.end())
        return;
    for (std::list<SrvAsteroidField*>::iterator field = it->second.m_Fields.begin();
         field != it->second.m_Fields.end(); ++field)
        (*field)->Update();
}

// Single player. No find first: an existing entry is kept and reused,
// and its fields are mapped again.
// Retail: 0x06d03500
void SrvAsteroid_MapSystem(unsigned int systemID) {
    CmnAsteroid::AsteroidSystem* cmn = CmnAsteroid::Find(systemID);
    if (cmn == nullptr)
        return;
    cmn->AddRef();
    SrvAsteroidSystemMap::iterator it =
        g_SrvAsteroidSystems.insert(std::make_pair(systemID, SrvAsteroidSystem())).first;
    SrvAsteroidSystem& system = it->second;
    ++system.m_RefCount;
    system.SetCmnSystem(cmn);
    system.MapAsteroidFields();
    cmn->Release();
}

// Retail: 0x06d03710
SrvAsteroidSystem::SrvAsteroidSystem()
    : m_CmnSystem(nullptr)
    , m_SystemID(0)
    , m_RefCount(0) {
}

// Member-wise; m_CmnSystem without an AddRef, the entry pointers shallow.
// Retail: 0x06ce30d0
SrvAsteroidSystem::SrvAsteroidSystem(const SrvAsteroidSystem& other)
    : m_CmnSystem(other.m_CmnSystem)
    , m_Fields(other.m_Fields)
    , m_SystemID(other.m_SystemID)
    , m_RefCount(other.m_RefCount) {
}

// Retail: 0x06d03740
SrvAsteroidSystem::~SrvAsteroidSystem() {
    if (m_CmnSystem != nullptr)
        m_CmnSystem->Release();
    for (std::list<SrvAsteroidField*>::iterator it = m_Fields.begin(); it != m_Fields.end(); ++it) {
        if (*it != nullptr)
            delete *it;
    }
    m_Fields.clear();
}

// m_CmnSystem copied without AddRef; the original's self check guards only the list
// assign.
// Retail: 0x06ce3170
SrvAsteroidSystem& SrvAsteroidSystem::operator=(const SrvAsteroidSystem& other) {
    m_CmnSystem = other.m_CmnSystem;
    m_Fields = other.m_Fields;
    m_SystemID = other.m_SystemID;
    m_RefCount = other.m_RefCount;
    return *this;
}

// Helpers local to this file.
namespace {

// The __FILE__ of SrvAsteroidSystem::Load's FDUMP.
char const* const g_SrvAsteroidSource = "E:\\FL\\Scratch\\Source\\Server\\Space\\SrvAsteroid.cpp";

// The same body is CopyBoundedString in CharacterFile.cpp.
// SrvAsteroidSystem::Load handles a null value itself.
// Retail: 0x06d03cf0
unsigned int SrvAsteroid_CopyBounded(char* dst, unsigned int size, char const* src) {
    unsigned int length = (unsigned int)strlen(src);
    if (!(length < size))
        length = size - 1;
    memcpy(dst, src, length);
    dst[length] = '\0';
    return length;
}

} // namespace

// Every [Asteroids] section with both a "file" and a "zone" becomes a field entry. A
// missing zone FDUMPs and is then called through anyway, as in the original.
// Retail: 0x06d038c0
void SrvAsteroidSystem::Load(const char* path) {
    INIReader reader;
    char fullPath[0x100];
    GetFileSysPath(fullPath, path, DALib::g_DataFileSystem);
    if (!reader.Open(fullPath, false))
        return;

    while (reader.ReadHeader()) {
        if (!reader.IsHeader("Asteroids"))
            continue;

        unsigned int fileLen = 0;
        char fileName[0x100];
        fileName[0] = '\0';
        unsigned int zoneLen = 0;
        char zoneName[0x40];
        zoneName[0] = '\0';

        while (reader.ReadValue()) {
            if (reader.IsValue("file")) {
                char const* value = reader.GetValueString();
                if (value == nullptr) {
                    fileLen = 0;
                    fileName[0] = '\0';
                } else {
                    fileLen = SrvAsteroid_CopyBounded(fileName, 0x100, value);
                }
            } else if (reader.IsValue("zone")) {
                char const* value = reader.GetValueString();
                if (value == nullptr) {
                    zoneLen = 0;
                    zoneName[0] = '\0';
                } else {
                    zoneLen = SrvAsteroid_CopyBounded(zoneName, 0x40, value);
                }
            }
        }

        if (fileLen == 0 || zoneLen == 0)
            continue;

        // A field whose zone does not exist is left out: its exclusion zones and cubes are
        // placed relative to the zone.
        Universe::IZone const* zone = Universe::GetZone(m_SystemID, zoneName);
        if (zone == nullptr) {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: %s: [Asteroids] file %s names zone %s, which does not "
                  "exist; the field is left out\n",
                  g_SrvAsteroidSource, __LINE__, reader.GetFileName(), fileName, zoneName);
            continue;
        }

        CmnAsteroid::AsteroidField* field = CmnAsteroid::CreateAsteroidField(m_SystemID);
        m_Fields.push_back(new SrvAsteroidField());
        SrvAsteroidField* entry = m_Fields.back();
        entry->Field = field;
        if (field != nullptr) {
            field->AddRef();
            entry->CubeSize = entry->Field->GetCubeSize();
        }
        entry->SystemID = m_SystemID;

        // The shape type is read and discarded.
        (void)zone->GetShapeType();
        field->SetZone(zone);
        entry->Load(fileName);
    }
}

// SrvAsteroidField::Update on every field entry.
// Retail: 0x06d03d40
void SrvAsteroidSystem::Update() {
    for (std::list<SrvAsteroidField*>::iterator it = m_Fields.begin(); it != m_Fields.end(); ++it)
        (*it)->Update();
}

// Retail: 0x06d03d70
void SrvAsteroidSystem::SetSysID(unsigned int systemID) {
    m_SystemID = systemID;
}

// The previous pointer is NOT released.
// Retail: 0x06d03d80
void SrvAsteroidSystem::SetCmnSystem(CmnAsteroid::AsteroidSystem* sys) {
    m_CmnSystem = sys;
    if (sys == nullptr) {
        m_SystemID = 0;
        return;
    }
    sys->AddRef();
    m_SystemID = m_CmnSystem->GetSysID();
}

// No null check on m_CmnSystem.
// Retail: 0x06d03db0
void SrvAsteroidSystem::MapAsteroidFields() {
    CmnAsteroid::AsteroidField* field = m_CmnSystem->FindFirst();
    while (field != nullptr) {
        field->AddRef();
        m_Fields.push_back(new SrvAsteroidField());
        SrvAsteroidField* entry = m_Fields.back();
        entry->SetField(field);
        entry->SystemID = m_SystemID;
        field->Release();
        field = m_CmnSystem->FindNext();
    }
}

// Retail: 0x06d03ed0
int SrvAsteroidSystem::AddRef() {
    return ++m_RefCount;
}

// Retail: 0x06d03ee0
int SrvAsteroidSystem::Release() {
    return --m_RefCount;
}

// path is the [Asteroids] "file" value; only caller SrvAsteroidSystem::Load.
// [Field] cube_size / fill_dist / empty_cube_frequency are truncated to ints; with a field
// set, the reader is rewound for AsteroidField::Load and the two values stored (the
// frequency as a float).
// Retail: 0x06d04140
void SrvAsteroidField::Load(char const* path) {
    int fillDist = 0;
    int emptyFreq = 0;
    INIReader reader;
    char fullPath[0x100];
    GetFileSysPath(fullPath, path, DALib::g_DataFileSystem);
    if (!reader.Open(fullPath, false))
        return;

    INIReader::State start;
    reader.GetState(start);
    while (reader.ReadHeader()) {
        if (!reader.IsHeader("Field"))
            continue;
        while (reader.ReadValue()) {
            // x87: the unrounded value is truncated to 64 bits and the low 32 bits kept.
            if (reader.IsValue("cube_size"))
                CubeSize = (int)(long long)reader.GetValueFloat(0);
            else if (reader.IsValue("fill_dist"))
                fillDist = (int)(long long)reader.GetValueFloat(0);
            else if (reader.IsValue("empty_cube_frequency"))
                emptyFreq = (int)(long long)reader.GetValueFloat(0);
        }
    }

    if (Field == nullptr)
        return;
    reader.SetState(start);
    Field->Load(reader, CubeSize);
    Field->SetFillDist(fillDist);
    Field->SetEmptyFreq((float)emptyFreq);
}

// Callers SrvAsteroidSystem::Update and SrvAsteroid_UpdateSystem.
// Each changed marker is applied to its cube record (created on first sight); then every
// record with no objects is erased.
// Retail: 0x06d04480
void SrvAsteroidField::Update() {
    CmnAsteroid::AsteroidMarker* marker = Field->GetChanges();
    while (marker != nullptr) {
        SrvAsteroidCube* record;
        std::map<unsigned long, SrvAsteroidCube>::iterator it = Cubes.find(marker->CubeID);
        if (it == Cubes.end()) {
            it = Cubes.insert(std::make_pair(marker->CubeID, SrvAsteroidCube())).first;
            record = &it->second;
            CmnAsteroid::AsteroidCube* cube = Field->FindCube(marker->CubeID);
            if (cube != nullptr) {
                record->Cube = cube;
                record->CubeID = cube->GetID();
                record->CubeSize = CubeSize;
                record->SystemID = SystemID;
            }
        } else {
            record = &it->second;
        }
        record->ApplyMarker(marker);
        marker = marker->Next;
    }

    std::map<unsigned long, SrvAsteroidCube>::iterator it = Cubes.begin();
    while (it != Cubes.end()) {
        if (it->second.Objects.size() == 0)
            it = Cubes.erase(it);
        else
            ++it;
    }
}

// The previous field is not released.
// Retail: 0x06d04810
void SrvAsteroidField::SetField(CmnAsteroid::AsteroidField* inField) {
    Field = inField;
    if (inField != nullptr) {
        inField->AddRef();
        CubeSize = Field->GetCubeSize();
    }
}

// Only caller SrvAsteroidField::Update. An inactive cube destroys the marker's object; an
// active one with no object creates a CSrvMedMine (armed with the archetype's detect
// radius, read through Cobject() with no class narrowing) or a CSrvMedAsteroid, with no end
// check on the g_SysMap lookup. An active one with an object calls GetPosition and drops
// the result.
// Retail: 0x06d04ab0
void SrvAsteroidCube::ApplyMarker(CmnAsteroid::AsteroidMarker const* marker) {
    std::map<unsigned long, CSrvGameObject*>::iterator it = Objects.find(marker->AsteroidID);
    if (!marker->CubeActive) {
        if (it != Objects.end()) {
            it->second->DestroyNotify();
            Objects.erase(it);
        }
        return;
    }
    if (it == Objects.end()) {
        CStarSystem& system = SysDB::g_SysMap.find(SystemID)->second;
        CSrvGameObject* obj = nullptr;
        if (marker->Mine) {
            CSrvMedMine* const mine = system.CreateMedMine(marker->ObjID);
            Archetype::CAsteroidArchetype const* const arch =
                static_cast<Archetype::CAsteroidArchetype const*>(mine->Cobject()->GetArchetype());
            mine->Arm(arch->DetectRadius, SystemID);
            obj = mine;
        } else {
            obj = system.CreateMedAsteroid(marker->ObjID);
        }
        Objects.insert(std::map<unsigned long, CSrvGameObject*>::value_type(marker->AsteroidID, obj));
        return;
    }
    it->second->GetPosition();
}

// ---------------------------------------------------------------------------
// CSrvMedAsteroid / CSrvMedMine. Declarations in
// src/Game/Server/Space/SrvGameObject.h.
// ---------------------------------------------------------------------------

// Retail: 0x06d04ba0
CSrvMedAsteroid::CSrvMedAsteroid()
    : Field_0x64(nullptr)
{
}

// Retail: 0x06d04c00
CSrvMedAsteroid::~CSrvMedAsteroid()
{
    if (Field_0x64 != nullptr)
        operator delete(Field_0x64);
}

// Always false.
// Retail: 0x06d02cb0
bool CSrvMedAsteroid::Create(Archetype::CRootArchetype* arch)
{
    (void)arch;
    return false;
}

// Always false.
// Retail: 0x06d02cb0
bool CSrvMedMine::Create(Archetype::CRootArchetype* arch)
{
    (void)arch;
    return false;
}

// Shared by CSrvMedAsteroid and CSrvMedMine. Unlike CSrvShip::Find
// (CSrvGameObject::FindOfClass), Advise runs only on a hit.
// Retail: 0x06d04c30
bool CSrvMedAsteroid::Find(unsigned int const& id)
{
    m_Object = CObject::Find(id, CObject::CLASS_ASTEROID);
    if (m_Object != nullptr)
        Advise(true);
    return m_Object != nullptr;
}

// See CSrvMedAsteroid::Find (the same body).
// Retail: 0x06d04c30
bool CSrvMedMine::Find(unsigned int const& id)
{
    m_Object = CObject::Find(id, CObject::CLASS_ASTEROID);
    if (m_Object != nullptr)
        Advise(true);
    return m_Object != nullptr;
}

// Empty.
// Retail: 0x06d28880
void CSrvMedAsteroid::DamageSubObj(SubObjDamage const& hit, DamageList& damage)
{
    (void)hit;
    (void)damage;
}

// Empty.
// Retail: 0x06d28880
void CSrvMedAsteroid::MunitionHit(MunitionImpact const& hit, DamageList& damage)
{
    (void)hit;
    (void)damage;
}

// Empty.
// Retail: 0x06d28880
void CSrvMedAsteroid::ExplosionHit(ExplosionDamageEvent const& blast, DamageList& damage)
{
    (void)blast;
    (void)damage;
}

// Empty. CSrvMedMine does NOT override it; it keeps CSrvGameObject::ApplyDamageList.
// Retail: 0x06ce1050
void CSrvMedAsteroid::ApplyDamageList(DamageList& damage)
{
    (void)damage;
}

// The original leaves the members Arm() and Added() write unset until then; here they
// start at zero.
// Retail: 0x06d04c70
CSrvMedMine::CSrvMedMine()
    : m_Phantom(nullptr)
    , m_IntruderCount(0)
    , m_Explosion(nullptr)
    , m_RechargeTimer(1.0f)
    , m_RechargeTime(1.0f)
    , m_ExplosionOffset(0.0f)
{
    m_Direction = {0.0f, 0.0f, 0.0f};
}

// No null test before DestroyPhantom.
// Retail: 0x06d04ce0
CSrvMedMine::~CSrvMedMine()
{
    PhySys::DestroyPhantom(m_Phantom);
    m_Phantom = nullptr;
}

// Empty.
// Retail: 0x06d28880
void CSrvMedMine::DamageSubObj(SubObjDamage const& hit, DamageList& damage)
{
    (void)hit;
    (void)damage;
}

// Empty.
// Retail: 0x06d28880
void CSrvMedMine::MunitionHit(MunitionImpact const& hit, DamageList& damage)
{
    (void)hit;
    (void)damage;
}

// Empty.
// Retail: 0x06d28880
void CSrvMedMine::ExplosionHit(ExplosionDamageEvent const& blast, DamageList& damage)
{
    (void)blast;
    (void)damage;
}

// Empty. Its purpose is not known.
// Retail: 0x06d28880
void CSrvMedMine::Slot1bc(unsigned int arg1, unsigned int arg2)
{
    (void)arg1;
    (void)arg2;
}

// A phantom of the detect radius at the mine's position, listening through
// the CObjectCB base, attached to the raw m_Object; then the explosion, offset and
// recharge time from the archetype. Of the parms' Name only Name[0] is written.
// Retail: 0x06d04d60
void CSrvMedMine::Arm(float detectRadius, unsigned int systemID)
{
    m_IntruderCount = 0;

    PhySys::PhantomParms parms;
    parms.PhysicalUnmoveable = 0;
    parms.ResolveCompoundMindists = 0;
    parms.Name[0] = '\0';
    parms.Orientation = Matrix(1.0f, 0.0f, 0.0f,
                               0.0f, 1.0f, 0.0f,
                               0.0f, 0.0f, 1.0f);
    parms.SystemID = systemID;
    parms.Position = GetPosition();
    parms.Listener = static_cast<PhySys::CObjectCB*>(this);

    PhySys::CreatePhantom(parms, detectRadius, m_Phantom);
    PhySys::AttachPhantom(m_Object, m_Phantom);
    PhySys::SetCollisionStatePhantom(m_Phantom, true);

    Archetype::CAsteroidArchetype const* const arch =
        static_cast<Archetype::CAsteroidArchetype const*>(m_Object->GetArchetype());
    m_Explosion = Archetype::GetExplosion(arch->ExplosionArch);
    m_ExplosionOffset = arch->ExplosionOffset;
    m_RechargeTime = arch->RechargeTime;
    m_RechargeTimer = arch->RechargeTime;
}

// While an intruder is inside and the recharge timer has run out, the mine explodes (when
// the explosion has a radius and any damage above 0.0001) and the mine-explosion packet
// goes out; a failed explosion test skips only the explode call, not the packet or the
// timer reset.
// Retail: 0x06d04e50
bool CSrvMedMine::Update(float dt)
{
    if (m_RechargeTimer < m_RechargeTime)
        m_RechargeTimer = dt + m_RechargeTimer;

    if (m_IntruderCount != 0 && m_RechargeTimer >= m_RechargeTime) {
        ExplosionDamageEvent blast;
        blast.ExplodingObjID = GetID();
        blast.InflictorID = GetID();
        blast.Cause = DamageCause::MINE;
        blast.Position = GetPosition();
        blast.ExplosionArch = m_Explosion;
        blast.SkipCollisionGroup = nullptr;
        if (m_Explosion != nullptr && m_Explosion->Radius > 0.0001 &&
            (m_Explosion->Impulse > 0.0001 || m_Explosion->HullDamage > 0.0001 ||
             m_Explosion->EnergyDamage > 0.0001))
            GetOwnerSystem()->Explode(blast);

        MineExplosion rec;
        rec.Offset.x = m_ExplosionOffset * m_Direction.x;
        rec.Offset.y = m_ExplosionOffset * m_Direction.y;
        rec.Offset.z = m_ExplosionOffset * m_Direction.z;
        rec.MineID = GetID();
        GetOwnerSystem()->SendMineExplosion(rec);
        m_RechargeTimer = 0.0f;
    }
    return !IsDestroyed();
}

// A ship root entering the phantom counts as an intruder; the
// direction is from the mine to the ARGUMENT's own position (not its root), normalised with
// no zero test.
// Retail: 0x06d04fb0
void CSrvMedMine::Added(CObject* obj)
{
    CObject* const root = GetRoot(obj);
    if (root == nullptr)
        return;
    if (!IsObjectClass(root, CObject::CLASS_SHIP))
        return;

    Vector const& minePos = GetPosition();
    m_Direction.x = obj->GetPosition().x - minePos.x;
    m_Direction.y = obj->GetPosition().y - minePos.y;
    m_Direction.z = obj->GetPosition().z - minePos.z;

    float const length = sqrtf((m_Direction.x * m_Direction.x + m_Direction.y * m_Direction.y) +
                               m_Direction.z * m_Direction.z);
    float const inverse = 1.0f / length;
    m_Direction.x = inverse * m_Direction.x;
    m_Direction.y = inverse * m_Direction.y;
    m_Direction.z = inverse * m_Direction.z;

    ++m_IntruderCount;
}

// A ship root leaving the phantom lowers the intruder count.
// Retail: 0x06d05070
void CSrvMedMine::Deleted(CObject* obj)
{
    CObject* const root = GetRoot(obj);
    if (root == nullptr)
        return;
    if (!IsObjectClass(root, CObject::CLASS_SHIP))
        return;
    --m_IntruderCount;
}

} // namespace SrvAsteroid
