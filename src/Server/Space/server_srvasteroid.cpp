// The server's asteroid bookkeeping: per-system asteroid fields and cubes, and the objects that
// stand in for live asteroids and mines (MedAsteroid, MedMine).
//
// Retail: Server.dll, Server\Space\SrvAsteroid.cpp.

#include "../../include/server_pub.h"
#include "../../include/common_net.h"
#include "../../include/common_physys.h"
#include "../../include/common_casteroid.h" // CmnAsteroid::CAsteroidSystem (SrvAsteroidSystem AddRef/Release/get_sys_id)
#include "../../include/server_playerdata.h"
#include "../../include/common_ini.h"
#include "../../include/common_misc.h"
#include "../../include/common_universe.h"
#include "../../include/common_reputation.h"
#include "../../include/server_sysdb.h"
#include "../../include/server_gameobject.h" // GameObject's +0x154..+0x160 slots (StarSystem::RemovePlayer/unload)
#include "../../include/common_cobjdb.h"  // IObjDB::GetZoneDB (SrvAsteroid_UpdateSystem, FUN_06d03480)
#include "../../include/DALib.h"          // DALib::g_Data (SrvAsteroid's GetFileSysPath calls)
#include "../../include/rpc_iclient.h"
#include "../server_internal.h"
#include <windows.h>
#include <cstring>
#include <cmath>
#include <list>
#include <map>

// ===========================================================================
// SrvAsteroid -- the server's per-system asteroid bookkeeping. Retail source file
// "E:\FL\Scratch\Source\Server\Space\SrvAsteroid.cpp" (.rdata:06d6777c).
//
// Three levels, all owned by the Server.dll-static map DAT_06d8d980:
//   std::map<unsigned int, SrvAsteroidSystem>   one per loaded system
//     SrvAsteroidSystem::m_Fields               one SrvAsteroidField per
//                                               CmnAsteroid::CAsteroidField
//       SrvAsteroidField::Cubes                one SrvAsteroidCube per cube
//                                               that reported changes
//         SrvAsteroidCube::Objects             the server object standing in
//                                               for each live asteroid/mine
// The containers are std:: containers, not VC6 layouts; every member keeps its retail
// offset in a comment.
//
// The server objects are MedAsteroid (ctor FUN_06d04ba0, vtable .rdata:06d67894) and
// MedMine (ctor FUN_06d04c70, vtable .rdata:06d67aec), declared in server_gameobject.h;
// StarSystem makes them (CreateMedAsteroid / CreateMedMine, FUN_06d09bb0 /
// FUN_06d09c80).
// ===========================================================================

namespace SrvAsteroid {
namespace {

// DAT_06d8d980 (static initializer LAB_06d03270, atexit FUN_06d032a0).
typedef std::map<unsigned int, SrvAsteroidSystem> SrvAsteroidSystemMap;

SrvAsteroidSystemMap g_SrvAsteroidSystems;

} // namespace

// FUN_06d032b0: 2 when the system is already loaded (ref-counted), else 1 after loading.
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

// FUN_06d03410: 0 when missing, 2 while still referenced, 1 after the erase.
int SrvAsteroid_UnloadSystem(unsigned int systemID) {
    SrvAsteroidSystemMap::iterator it = g_SrvAsteroidSystems.find(systemID);
    if (it == g_SrvAsteroidSystems.end())
        return 0;
    if (--it->second.m_RefCount != 0)
        return 2;
    g_SrvAsteroidSystems.erase(it);
    return 1;
}

// The value of a field entry's cube map, 0x24 bytes (offsets from FUN_06d04480).
struct SrvAsteroidCube {
    CmnAsteroid::AsteroidCube* m_Cube;              // +0x00
    unsigned int m_SystemID;                         // +0x04 (FUN_06d04ab0 reads it for SysMap)
    unsigned long m_CubeID;                          // +0x08
    int m_CubeSize;                                  // +0x0c
    // +0x10..+0x20: asteroid_marker::AsteroidId -> the server object (node+0x10).
    // Size at +0x20 is what FUN_06d04480's prune pass tests (node+0x30).
    std::map<unsigned long, CSrvGameObject*> m_Objects;

    SrvAsteroidCube()
        : m_Cube(nullptr)
        , m_SystemID(0)
        , m_CubeID(0)
        , m_CubeSize(0xfa) {
    }

    // FUN_06d048f0 / FUN_06d046c0: DestroyNotify on every object, in map order.
    ~SrvAsteroidCube() {
        for (std::map<unsigned long, CSrvGameObject*>::iterator it = m_Objects.begin(); it != m_Objects.end(); ++it)
            it->second->DestroyNotify();
    }

    void ApplyMarker(CmnAsteroid::AsteroidMarker const* marker);
};

// A field entry, operator_new(0x20).
struct SrvAsteroidField {
    CmnAsteroid::AsteroidField* m_Field;                   // +0x00
    std::map<unsigned long, SrvAsteroidCube> m_Cubes;      // +0x04..+0x14, keyed by CubeId
    int m_CubeSize;                                         // +0x18
    unsigned int m_SystemID;                                // +0x1c

    SrvAsteroidField()
        : m_Field(nullptr)
        , m_CubeSize(0xfa)
        , m_SystemID(0) {
    }

    // FUN_06d03fc0 (scalar deleting destructor FUN_06d038a0); the cube map's destructor
    // runs after this body, as in retail.
    ~SrvAsteroidField() {
        if (m_Field != nullptr)
            m_Field->Release();
    }

    void SetField(CmnAsteroid::AsteroidField* inField);
    void Load(char const* path);
    void Update();
};

// FUN_06d03480 (cdecl). The argument is the StarSystem as an IObjDB; GetZoneDB gives its
// Universe::ISystem, whose id (NicknameId in this port) keys the map.
void SrvAsteroid_UpdateSystem(IObjDB* db) {
    Universe::ISystem const* info = db->GetZoneDB();
    unsigned int systemID = info->m_NicknameID;
    SrvAsteroidSystemMap::iterator it = g_SrvAsteroidSystems.find(systemID);
    if (it == g_SrvAsteroidSystems.end())
        return;
    for (std::list<SrvAsteroidField*>::iterator field = it->second.m_Fields.begin();
         field != it->second.m_Fields.end(); ++field)
        (*field)->Update();
}

// FUN_06d03500 (cdecl), single player. No find first: an existing entry is kept and reused,
// and its fields are mapped again.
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

// Retail .text:06d03710 (ordinal 17).
SrvAsteroidSystem::SrvAsteroidSystem()
    : m_CmnSystem(nullptr)
    , m_SystemID(0)
    , m_RefCount(0) {
}

// Retail .text:06ce30d0 (ordinal 16): member-wise; CmnSystem without an AddRef, the entry
// pointers shallow.
SrvAsteroidSystem::SrvAsteroidSystem(const SrvAsteroidSystem& other)
    : m_CmnSystem(other.m_CmnSystem)
    , m_Fields(other.m_Fields)
    , m_SystemID(other.m_SystemID)
    , m_RefCount(other.m_RefCount) {
}

// Retail .text:06d03740 (ordinal 22).
SrvAsteroidSystem::~SrvAsteroidSystem() {
    if (m_CmnSystem != nullptr)
        m_CmnSystem->Release();
    for (std::list<SrvAsteroidField*>::iterator it = m_Fields.begin(); it != m_Fields.end(); ++it) {
        if (*it != nullptr)
            delete *it;
    }
    m_Fields.clear();
}

// Retail .text:06ce3170 (ordinal 32): CmnSystem copied without AddRef; retail's self check
// guards only the list assign.
SrvAsteroidSystem& SrvAsteroidSystem::operator=(const SrvAsteroidSystem& other) {
    m_CmnSystem = other.m_CmnSystem;
    m_Fields = other.m_Fields;
    m_SystemID = other.m_SystemID;
    m_RefCount = other.m_RefCount;
    return *this;
}

namespace {

// .rdata:06d6777c -- the __FILE__ of SrvAsteroidSystem::load's FDUMP.
char const* const g_SrvAsteroidSource = "E:\\FL\\Scratch\\Source\\Server\\Space\\SrvAsteroid.cpp";

// FUN_06d03cf0 (cdecl); the same body is CopyBoundedString in server_characterfile.cpp.
// SrvAsteroidSystem::load inlines the null arm itself.
unsigned int SrvAsteroid_CopyBounded(char* dst, unsigned int size, char const* src) {
    unsigned int length = (unsigned int)strlen(src);
    if (!(length < size))
        length = size - 1;
    memcpy(dst, src, length);
    dst[length] = '\0';
    return length;
}

} // namespace

// Retail .text:06d038c0 (ordinal 498): every [Asteroids] section with both a "file" and a
// "zone" becomes a field entry. A missing zone FDUMPs and retail then calls through it
// anyway.
void SrvAsteroidSystem::Load(const char* path) {
    INIReader reader;
    char fullPath[0x100];
    GetFileSysPath(fullPath, path, DALib::g_Data);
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

        CmnAsteroid::AsteroidField* field = CmnAsteroid::CreateAsteroidField(m_SystemID);
        m_Fields.push_back(new SrvAsteroidField());
        SrvAsteroidField* entry = m_Fields.back();
        entry->m_Field = field;
        if (field != nullptr) {
            field->AddRef();
            entry->m_CubeSize = entry->m_Field->m_CubeSize;
        }
        entry->m_SystemID = m_SystemID;

        Universe::IZone const* zone = Universe::GetZone(m_SystemID, zoneName);
        if (zone == nullptr)
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: AsteroidField linked to missing Zone (%s)",
                  g_SrvAsteroidSource, 0xa1, zoneName);
        // Zone vtable +0x18, the shape id; retail discards the result. A null zone faults
        // here, as in retail.
        (void)zone->m_Shape;
        field->SetZone(zone);
        entry->Load(fileName);
    }
}

// Retail .text:06d03d40 (ordinal 520): FUN_06d04480 on every field entry.
void SrvAsteroidSystem::Update() {
    for (std::list<SrvAsteroidField*>::iterator it = m_Fields.begin(); it != m_Fields.end(); ++it)
        (*it)->Update();
}

// Retail .text:06d03d70 (ordinal 514).
void SrvAsteroidSystem::SetSysID(unsigned int systemID) {
    m_SystemID = systemID;
}

// Retail .text:06d03d80 (ordinal 511). The previous pointer is NOT released.
void SrvAsteroidSystem::SetCmnSystem(CmnAsteroid::AsteroidSystem* sys) {
    m_CmnSystem = sys;
    if (sys == nullptr) {
        m_SystemID = 0;
        return;
    }
    sys->AddRef();
    m_SystemID = m_CmnSystem->GetSysID();
}

// Retail .text:06d03db0 (ordinal 504). No null check on CmnSystem.
void SrvAsteroidSystem::MapAsteroidFields() {
    CmnAsteroid::AsteroidField* field = m_CmnSystem->FindFirst();
    while (field != nullptr) {
        field->AddRef();
        m_Fields.push_back(new SrvAsteroidField());
        SrvAsteroidField* entry = m_Fields.back();
        entry->SetField(field);
        entry->m_SystemID = m_SystemID;
        field->Release();
        field = m_CmnSystem->FindNext();
    }
}

// Retail .text:06d03ed0 (ordinal 54).
int SrvAsteroidSystem::AddRef() {
    return ++m_RefCount;
}

// Retail .text:06d03ee0 (ordinal 358).
int SrvAsteroidSystem::Release() {
    return --m_RefCount;
}

// FUN_06d04140 (thiscall; the [Asteroids] "file" value), only caller SrvAsteroidSystem::load.
// [Field] cube_size / fill_dist / empty_cube_frequency are ftol'd ints; with a field set,
// the reader is rewound for CAsteroidField::load and the two values stored (the frequency
// as a float).
void SrvAsteroidField::Load(char const* path) {
    int fillDist = 0;
    int emptyFreq = 0;
    INIReader reader;
    char fullPath[0x100];
    GetFileSysPath(fullPath, path, DALib::g_Data);
    if (!reader.Open(fullPath, false))
        return;

    INIReader::State start;
    reader.GetState(start);
    while (reader.ReadHeader()) {
        if (!reader.IsHeader("Field"))
            continue;
        while (reader.ReadValue()) {
            // x87: ftol straight on the unrounded ST0 (64-bit truncation, low dword stored).
            if (reader.IsValue("cube_size"))
                m_CubeSize = (int)(long long)reader.GetValueFloat(0);
            else if (reader.IsValue("fill_dist"))
                fillDist = (int)(long long)reader.GetValueFloat(0);
            else if (reader.IsValue("empty_cube_frequency"))
                emptyFreq = (int)(long long)reader.GetValueFloat(0);
        }
    }

    if (m_Field == nullptr)
        return;
    reader.SetState(start);
    m_Field->Load(reader, m_CubeSize);
    m_Field->m_FillDist = fillDist;
    m_Field->m_EmptyFreq = (float)emptyFreq;
}

// FUN_06d04480 (thiscall on the entry); callers SrvAsteroidSystem::update and FUN_06d03480.
// Each changed marker is applied to its cube record (created on first sight); then every
// record with no objects is erased.
void SrvAsteroidField::Update() {
    CmnAsteroid::AsteroidMarker* marker = m_Field->GetChanges();
    while (marker != nullptr) {
        SrvAsteroidCube* record;
        std::map<unsigned long, SrvAsteroidCube>::iterator it = m_Cubes.find(marker->cubeID);
        if (it == m_Cubes.end()) {
            it = m_Cubes.insert(std::make_pair(marker->cubeID, SrvAsteroidCube())).first;
            record = &it->second;
            CmnAsteroid::AsteroidCube* cube = m_Field->FindCube(marker->cubeID);
            if (cube != nullptr) {
                record->m_Cube = cube;
                record->m_CubeID = cube->GetID();
                record->m_CubeSize = m_CubeSize;
                record->m_SystemID = m_SystemID;
            }
        } else {
            record = &it->second;
        }
        record->ApplyMarker(marker);
        marker = marker->next;
    }

    std::map<unsigned long, SrvAsteroidCube>::iterator it = m_Cubes.begin();
    while (it != m_Cubes.end()) {
        if (it->second.m_Objects.size() == 0)
            it = m_Cubes.erase(it);
        else
            ++it;
    }
}

// FUN_06d04810. The previous field is not released.
void SrvAsteroidField::SetField(CmnAsteroid::AsteroidField* inField) {
    m_Field = inField;
    if (inField != nullptr) {
        inField->AddRef();
        m_CubeSize = m_Field->m_CubeSize;
    }
}

// FUN_06d04ab0 (thiscall); only caller FUN_06d04480. An inactive cube destroys the marker's
// object; an active one with no object creates a MedMine (armed with the archetype's detect
// radius, read through cobject() with no class narrowing) or a MedAsteroid, with no end
// check on the SysMap lookup. An active one with an object calls get_position and drops the
// result.
void SrvAsteroidCube::ApplyMarker(CmnAsteroid::AsteroidMarker const* marker) {
    std::map<unsigned long, CSrvGameObject*>::iterator it = m_Objects.find(marker->asteroidID);
    if (!marker->cubeActive) {
        if (it != m_Objects.end()) {
            it->second->DestroyNotify();
            m_Objects.erase(it);
        }
        return;
    }
    if (it == m_Objects.end()) {
        CStarSystem& system = SysDB::g_SysMap.find(m_SystemID)->second;
        CSrvGameObject* obj = nullptr;
        if (marker->mine) {
            CSrvMedMine* const mine = system.CreateMedMine(marker->objID);
            Archetype::CAsteroidArchetype const* const arch =
                static_cast<Archetype::CAsteroidArchetype const*>(mine->Cobject()->GetArchetype());
            mine->Arm(arch->m_DetectRadius, m_SystemID);
            obj = mine;
        } else {
            obj = system.CreateMedAsteroid(marker->objID);
        }
        m_Objects.insert(std::map<unsigned long, CSrvGameObject*>::value_type(marker->asteroidID, obj));
        return;
    }
    it->second->GetPosition();
}

// ---------------------------------------------------------------------------
// MedAsteroid / MedMine. Declarations and the vtable dump in
// src/include/server_gameobject.h.
// ---------------------------------------------------------------------------

// FUN_06d04ba0 (vtables .rdata:06d67894 / 06d67814 / 06d67808).
CSrvMedAsteroid::CSrvMedAsteroid()
    : Field_0x60(0)
    , Field_0x64(nullptr)
{
}

// FUN_06d04c00 (scalar deleting destructor FUN_06d04bd0).
CSrvMedAsteroid::~CSrvMedAsteroid()
{
    if (Field_0x64 != nullptr)
        operator delete(Field_0x64);
}

// LAB_06d02cb0: returns false; the same body sits in 21 slots across Server.dll's wrappers.
bool CSrvMedAsteroid::Create(Archetype::CRootArchetype* arch)
{
    (void)arch;
    return false;
}

// LAB_06d02cb0 -- see MedAsteroid::create.
bool CSrvMedMine::Create(Archetype::CRootArchetype* arch)
{
    (void)arch;
    return false;
}

// LAB_06d04c30, shared by MedAsteroid and MedMine. Unlike Ship::find
// (GameObject::FindOfClass), advise runs only on a hit.
bool CSrvMedAsteroid::Find(unsigned int const& id)
{
    m_Object = CObject::Find(id, CObject::CLASS_ASTEROID);
    if (m_Object != nullptr)
        Advise(true);
    return m_Object != nullptr;
}

// LAB_06d04c30 -- see MedAsteroid::find (the same body, CLASS_ASTEROID 0x1003).
bool CSrvMedMine::Find(unsigned int const& id)
{
    m_Object = CObject::Find(id, CObject::CLASS_ASTEROID);
    if (m_Object != nullptr)
        Advise(true);
    return m_Object != nullptr;
}

// Empty (.text:06d28880, ICF-folded with IServerImpl::Connect).
void CSrvMedAsteroid::DamageSubObj(SubObjDamage const& hit, DamageList& damage)
{
    (void)hit;
    (void)damage;
}

// Empty (.text:06d28880).
void CSrvMedAsteroid::MunitionHit(MunitionImpact const& hit, DamageList& damage)
{
    (void)hit;
    (void)damage;
}

// Empty (.text:06d28880).
void CSrvMedAsteroid::ExplosionHit(ExplosionDamageEvent const& blast, DamageList& damage)
{
    (void)blast;
    (void)damage;
}

// Empty (.text:06ce1050). MedMine does NOT override this slot; it keeps GameObject's
// FUN_06ceee70.
void CSrvMedAsteroid::ApplyDamageList(DamageList& damage)
{
    (void)damage;
}

// FUN_06d04c70 (vtables .rdata:06d67aec / 06d67a6c / 06d67a60, CObjectCB .rdata:06d67a54 at
// +0x60). Retail leaves +0x64, +0x68, +0x6c..+0x74 and +0x84 for arm() to write; the port
// zeroes them.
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

// FUN_06d04ce0 (scalar deleting destructor FUN_06d04cb0). No null test before
// DestroyPhantom.
CSrvMedMine::~CSrvMedMine()
{
    PhySys::DestroyPhantom(m_Phantom);
    m_Phantom = nullptr;
}

// Empty (.text:06d28880).
void CSrvMedMine::DamageSubObj(SubObjDamage const& hit, DamageList& damage)
{
    (void)hit;
    (void)damage;
}

// Empty (.text:06d28880).
void CSrvMedMine::MunitionHit(MunitionImpact const& hit, DamageList& damage)
{
    (void)hit;
    (void)damage;
}

// Empty (.text:06d28880).
void CSrvMedMine::ExplosionHit(ExplosionDamageEvent const& blast, DamageList& damage)
{
    (void)blast;
    (void)damage;
}

// Empty (.text:06d28880) -- MedMine's own +0x1bc (.rdata:06d67ca8).
void CSrvMedMine::Slot1bc(unsigned int arg1, unsigned int arg2)
{
    (void)arg1;
    (void)arg2;
}

// FUN_06d04d60: a phantom of the detect radius at the mine's position, listening through
// the CObjectCB sub-object (+0x60), attached to the raw CBase::Object; then the explosion,
// offset and recharge time from the archetype. Name[1..9] of the parms is never written
// (stack garbage in retail).
void CSrvMedMine::Arm(float detectRadius, unsigned int systemID)
{
    m_IntruderCount = 0;

    PhySys::PhantomParms parms;
    parms.physicalUnmoveable = 0;
    parms.resolveCompoundMindists = 0;
    parms.name[0] = '\0';
    parms.orientation = Matrix(1.0f, 0.0f, 0.0f,
                               0.0f, 1.0f, 0.0f,
                               0.0f, 0.0f, 1.0f);
    parms.systemID = systemID;
    parms.position = GetPosition();
    parms.listener = static_cast<PhySys::CObjectCB*>(this);

    PhySys::CreatePhantom(parms, detectRadius, m_Phantom);
    PhySys::AttachPhantom(m_Object, m_Phantom);
    PhySys::SetCollisionStatePhantom(m_Phantom, true);

    Archetype::CAsteroidArchetype const* const arch =
        static_cast<Archetype::CAsteroidArchetype const*>(m_Object->GetArchetype());
    m_Explosion = Archetype::GetExplosion(arch->m_ExplosionArch);
    m_ExplosionOffset = arch->m_ExplosionOffset;
    m_RechargeTime = arch->m_RechargeTime;
    m_RechargeTimer = arch->m_RechargeTime;
}

// LAB_06d04e50 -- MedMine's update (+0x16c). While an intruder is inside and the recharge
// timer has run out, the mine explodes (when the explosion has a radius and any damage
// above 0.0001, DAT_06d65190) and the mine-explosion packet goes out; a failed explosion
// test skips only the explode call, not the packet or the timer reset.
bool CSrvMedMine::Update(float dt)
{
    if (m_RechargeTimer < m_RechargeTime)
        m_RechargeTimer = dt + m_RechargeTimer;

    if (m_IntruderCount != 0 && m_RechargeTimer >= m_RechargeTime) {
        ExplosionDamageEvent blast;
        blast.explodingObjID = GetID();
        blast.inflictorID = GetID();
        blast.cause = DamageCause::MINE;
        blast.position = GetPosition();
        blast.explosion = m_Explosion;
        blast.skipCollisionGroup = nullptr;
        if (m_Explosion != nullptr && m_Explosion->m_Radius > 0.0001 &&
            (m_Explosion->m_Impulse > 0.0001 || m_Explosion->m_HullDamage > 0.0001 ||
             m_Explosion->m_EnergyDamage > 0.0001))
            m_OwnerSystem->Explode(blast);

        MineExplosion rec;
        rec.offset.x = m_ExplosionOffset * m_Direction.x;
        rec.offset.y = m_ExplosionOffset * m_Direction.y;
        rec.offset.z = m_ExplosionOffset * m_Direction.z;
        rec.mineID = GetID();
        m_OwnerSystem->SendMineExplosion(rec);
        m_RechargeTimer = 0.0f;
    }
    return !IsDestroyed();
}

// LAB_06d04fb0 -- CObjectCB slot 0 (this + 0x60). A ship root counts as an intruder; the
// direction is from the mine to the ARGUMENT's own position (not its root), normalised with
// no zero test.
void CSrvMedMine::Added(CObject* obj)
{
    CObject* const root = GetRoot(obj);
    if (root == nullptr)
        return;
    if (!IsObjectClass(root, CObject::CLASS_SHIP))
        return;

    Vector const& minePos = GetPosition();
    m_Direction.x = obj->m_WorldPosition.x - minePos.x;
    m_Direction.y = obj->m_WorldPosition.y - minePos.y;
    m_Direction.z = obj->m_WorldPosition.z - minePos.z;

    float const length = sqrtf((m_Direction.x * m_Direction.x + m_Direction.y * m_Direction.y) +
                               m_Direction.z * m_Direction.z);
    float const inverse = 1.0f / length;
    m_Direction.x = inverse * m_Direction.x;
    m_Direction.y = inverse * m_Direction.y;
    m_Direction.z = inverse * m_Direction.z;

    ++m_IntruderCount;
}

// LAB_06d05070 -- CObjectCB slot 1.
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
