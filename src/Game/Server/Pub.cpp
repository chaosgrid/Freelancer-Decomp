// The pub::Zone, pub::System and pub::Market exports and pub::ReportFreeTerminal.
//
// Retail: Server.dll.

#include "Server/Pub.h"
#include "Common/Geometry.h"
#include "Common/PathfindManager.h"
#include "Common/FLIDMaker.h"
#include "Common/GoodList.h"
#include "Common/Universe.h"
#include "Common/Archetype.h"
#include "Common/Reputation.h"
#include "Common/IObjInspectImpl.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "Common/Object.h"
#include "Server/PlayerData.h"
#include "Server/Exports.h"
#include "GF/BaseDB.h"
#include "Server/SpaceObjInfo.h"
#include "Common/PhySys.h"
#include "Space/SrvGameObject.h"
#include "Server/StarSystem.h"
#include "Common/CmnMisc.h"
#include "Common/NewCharDB.h"
#include "X86Math/X86Math.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "SaveGame.h"
#include "Common/AsteroidSystem.h"
#include "ServerInternal.h"
#include <windows.h>
#include <cstdint>
#include <new>
#include <cmath>
#include <cstring>
#include <map>
#include <set>
#include <stdexcept>
#include <vector>
#include <list>
#include <cwchar>

int g_ReportedFreeTerminal = 0;

// Variables local to this file.
namespace
{
    // The source file name this file's FDUMP lines carry.
    char const* const PUB_SOURCE = "Pub.cpp";

    // The systems pub::System::EnumerateConnections has reported as having more connections
    // than a ConnectionEnumerator holds.
    std::set<unsigned int> g_ReportedFullConnectionSystems;
} // namespace

namespace pub {

// The first argument is never read.
// Retail: 0x06cffd10
SERVER_API int __cdecl ReportFreeTerminal(unsigned int dockTargetID, int terminalIndex) {
    g_ReportedFreeTerminal = terminalIndex;
    return 0;
}

// ===========================================================================
// pub::Zone exports
// ===========================================================================
namespace Zone {

// Retail: 0x06cfb920
SERVER_API bool __cdecl VerifyID(unsigned int zoneID) {  // retail: VerifyId
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    return zone != nullptr;
}

// Retail: 0x06cfb940
SERVER_API unsigned int __cdecl GetID(unsigned int systemID, const char* name) {  // retail: GetId
    Universe::IZone const* zone = Universe::GetZone(systemID, name);
    if (zone != nullptr) {
        return zone->GetNicknameID();
    }
    return 0;
}

// Retail: 0x06cfb970
SERVER_API unsigned int __cdecl GetSystem(unsigned int zoneID) {
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr) {
        return zone->SystemID;
    }
    return 0;
}

// The out-parameter is a reference to a const pointer, set to the zone's population weights.
// Retail: 0x06cfb990
SERVER_API int __cdecl GetPopulation(unsigned int zoneID, const WeightedVector<unsigned int>*& outPopulation) {

    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr) {
        outPopulation = &zone->GetPopulationWeights();
        return 0;
    }
    outPopulation = nullptr;
    return -2;
}

// No id-mask guard.
// Retail: 0x06cfb9d0
SERVER_API Vector __cdecl GetPos(unsigned int zoneID) {
    Vector result = {};
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (!zone) return result;
    result = zone->GetPosition();
    return result;
}

// Retail: 0x06cfba20
SERVER_API int __cdecl GetOrientation(const unsigned int& zoneID, Matrix& outMatrix) {
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr) {
        outMatrix = zone->GetOrientation();
        return 0;
    }
    return -2;
}

// Returns the zone's cached per-shape radius.
// Retail: 0x06cfba60
SERVER_API float __cdecl GetRadius(unsigned int zoneID) {
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr)
        return zone->GetRadius();
    return 0.0f;
}

// Retail: 0x06cfba80
SERVER_API int __cdecl GetSize(unsigned int zoneID, Vector& outSize) {
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr) {
        outSize = zone->GetDimensions();
        return 0;
    }
    return -2;
}

// Retail: 0x06cfbad0
SERVER_API int __cdecl GetShape(unsigned int zoneID, ZoneShape& outShape) {
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr) {
        outShape = (ZoneShape)zone->GetShapeType();
        return 0;
    }
    outShape = (ZoneShape)0;
    return -2;
}

// No zone -> 1.0 (outside).
// Retail: 0x06cfbb10
SERVER_API float __cdecl ClassifyPoint(unsigned int zoneID, const Vector& point) {
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr) {
        return zone->ClassifyPoint(point);
    }
    return 1.0f;
}

// Retail: 0x06cfbb40
SERVER_API bool __cdecl InZone(unsigned int zoneID, const Vector& point, float margin) {
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr) {
        return zone->InZone(point, margin);
    }
    return false;
}

// Signed (negative inside), not clamped.
// Retail: 0x06cfbb70
SERVER_API float __cdecl GetDistance(unsigned int zoneID, const Vector& point) {
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr) {
        return zone->GetDistance(point);
    }
    return 0.0f;
}

// Retail: 0x06cfbba0
SERVER_API bool __cdecl Intersect(unsigned int zoneID, const Vector& start, const Vector& end, Vector& hitPoint) {
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr) {
        return zone->Intersect(start, end, hitPoint) ? true : false;
    }
    return false;
}

// Retail: 0x06cfbbe0
SERVER_API int __cdecl GetProperties(unsigned int zoneID, unsigned long& outProps) {
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr) {
        outProps = (unsigned long)zone->GetPropertyFlags();
        return 0;
    }
    return -2;
}

// The string outs are cleared and the ints zeroed first.
// Retail: 0x06cfbc10
SERVER_API int __cdecl GetLootableInfo(unsigned int zoneID, IDString& outAsteroidLoot,
                                        IDString& outDynamicLoot, int& outDifficulty,
                                        int& outCountMin, int& outCountMax) {
    outAsteroidLoot.Clear();
    outDynamicLoot.Clear();
    outCountMax = 0;
    outCountMin = 0;
    outDifficulty = 0;
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone == nullptr)
        return -2;
    // The zone's CmnAsteroid::LootableZoneEntry ("[LootableZone]"). A null record still
    // returns 0.
    CmnAsteroid::LootableZoneEntry const* const loot = zone->GetLootableInfo();
    if (loot == nullptr)
        return 0;
    outAsteroidLoot = loot->AsteroidLootCommodityID;
    outDynamicLoot = loot->DynamicLootCommodityID;
    outDifficulty = loot->AsteroidLootDifficulty;
    outCountMin = loot->AsteroidLootCountMin;
    outCountMax = loot->AsteroidLootCountMax;
    return 0;
}

// Retail: 0x06cfbca0
SERVER_API int __cdecl GetName(unsigned int zoneID, unsigned int& outNameID) {
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr) {
        outNameID = (unsigned int)zone->GetIDsName();
        return 0;
    }
    return -2;
}

} // namespace Zone

// ===========================================================================
// pub::System exports
// ===========================================================================
namespace System {

// No id mask test (that lives inside AddPlayer); a miss returns -1, not -2.
// CStarSystem::AddPlayer(0) loads the system and then falls out because the session id is
// zero.
// Retail: 0x06cface0
SERVER_API int __cdecl LoadSystem(const unsigned int& systemID) {
    CStarSystem* sys = SysDB_LookupSystem(systemID);
    if (!sys) {
        return -1;
    }
    sys->AddPlayer(0);
    return 0;
}

// Looks the solar up with CStarSystem::FindSolar; outID is written only on success.
// Retail: 0x06cfb260
SERVER_API int __cdecl Find(const unsigned int& systemID, const char* name, unsigned int& outID) {
    if (name == nullptr || name[0] == '\0') return -4;
    if ((systemID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CStarSystem* sys = SysDB_LookupSystem(systemID);
    if (!sys) return -2;
    unsigned int key = CreateID(name);
    CSrvGameObject* solar = sys->FindSolar(&key);
    if (solar == nullptr) return -3;
    outID = solar->GetID();
    return 0;
}

// Retail: 0x06cfb8e0
SERVER_API int __cdecl GetName(unsigned int systemID, unsigned int& outNameID) {
    outNameID = 0;
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    if (!sys) return -2;
    outNameID = sys->StridName;
    return 0;
}

// ISystem::GetNestedProperties with a zero-radius sphere at the position.
// Retail: 0x06cfb880
SERVER_API int __cdecl GetNestedProperties(const unsigned int& systemID, const Vector& position, unsigned long& outProps) {
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    if (!sys) return -2;
    Geometry::Sphere query;
    query.center = position;
    query.radius = 0.0f;
    outProps = sys->GetNestedProperties(&query);
    return 0;
}

// GetConnection's (always false) result is not read. CONN_TYPE_ALL takes every record,
// CONN_TYPE_JUMP_GATE / CONN_TYPE_JUMP_HOLE only that GateType, any other type none.
// Appended at [Count]; a record that finds the arrays full is left out, and the system is
// logged the first time.
// Retail: 0x06cfb170
SERVER_API int __cdecl EnumerateConnections(const unsigned int& systemID, ConnectionEnumerator& enumerator, ConnectionType connectionType) {
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    if (!sys) return -2;

    int const count = sys->GetConnectionCount();
    for (int index = 0; index < count; ++index) {
        Universe::SystemConnection record;
        record.Object.Clear();
        sys->GetConnection((unsigned int)index, &record);
        if (connectionType == CONN_TYPE_JUMP_GATE) {
            if (record.GateType != Universe::SOLAR_GATE_JUMP_GATE) continue;
        } else if (connectionType == CONN_TYPE_JUMP_HOLE) {
            if (record.GateType != Universe::SOLAR_GATE_JUMP_HOLE) continue;
        } else if (connectionType != CONN_TYPE_ALL) {
            continue;
        }
        if (enumerator.Count >= ConnectionEnumerator::CAPACITY) {
            if (g_ReportedFullConnectionSystems.insert(systemID).second) {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: System %s has more than %u jump gates and jump "
                      "holes; the ones past the %uth are left out of its connection list\n",
                      PUB_SOURCE, __LINE__, sys->GetNickname(),
                      ConnectionEnumerator::CAPACITY, ConnectionEnumerator::CAPACITY);
            }
            break;
        }
        unsigned int const slot = enumerator.Count;
        enumerator.GotoSystemID[slot] = record.GotoSystemID;
        enumerator.Object[slot] = record.Object;
        enumerator.ObjectID[slot] = record.ObjectID;
        enumerator.Pos[slot] = record.Pos;
        ++enumerator.Count;
    }
    return 0;
}

// Constructs an INIReader it never opens, as the original does. GetSystemObject's result is
// not read. Each record becomes a SysObj (two strncpy of 0x20, no terminator forced);
// OnObject returning false stops the walk.
// Retail: 0x06cfb2e0
SERVER_API int __cdecl EnumerateObjects(const unsigned int& systemID, CSysObjEnumerator& enumerator) {
    int result = -2;
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    INIReader reader;
    if (!sys) return result;

    result = 0;
    int const count = sys->GetObjectCount();
    for (int index = 0; index < count; ++index) {
        Universe::SystemObject record;
        record.Nickname.Clear();
        record.Reputation.Clear();
        record.NextRing.Clear();
        record.PrevRing.Clear();
        sys->GetSystemObject((unsigned int)index, &record);

        SysObj object;
        strncpy(object.Nickname, record.Nickname.Data, 0x20);
        object.Pos = record.Pos;
        object.ArchetypeID = record.ArchetypeID;
        object.IDsName = record.IDsName;
        object.IDsInfo = record.IDsInfo;
        strncpy(object.Reputation, record.Reputation.Data, 0x20);
        object.DockWith = record.DockWith;
        object.GotoValue = record.GotoValue;
        object.SystemID = systemID;
        if (!enumerator.OnObject(&object)) break;
    }
    return result;
}

// Opens the system file and, for every zone-list entry, restores the reader state and
// calls OnZone with the zone id and the reader.
// Retail: 0x06cfad60
SERVER_API int __cdecl EnumerateZones(const unsigned int& systemID, CZoneEnumerator& enumerator) {
    int result = -2;
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    INIReader reader;
    if (!sys) return result;

    char path[0x104];
    Universe::GetFilename(path, sys->GetFile());
    if (!reader.Open(path, false)) return result;

    std::list<Universe::SystemZone> const* zones = sys->GetZones();
    std::list<Universe::SystemZone>::const_iterator it = zones->begin();
    std::list<Universe::SystemZone>::const_iterator end = zones->end();
    for (; it != end; ++it) {
        reader.SetState(it->ReaderState);
        unsigned int zoneID = it->Zone->GetID();
        enumerator.OnZone(&zoneID, &reader);
    }
    result = 0;
    return result;
}

// CStarSystem::ScanObjects: the third parameter is the buffer capacity, the sixth the type
// mask. No id mask test.
// Retail: 0x06cfad10
SERVER_API int __cdecl ScanObjects(const unsigned int& systemID, unsigned int* const buffer,
                                    unsigned int maxResults, const Vector& position, float radius,
                                    unsigned int typeMask, unsigned int& outCount) {
    outCount = 0;
    CStarSystem* const system = SysDB_LookupSystem(systemID);
    if (system == nullptr) return -2;
    outCount = system->ScanObjects(buffer, maxResults, &position, radius, typeMask);
    return 0;
}

// The Vector overload: a sphere query on the zone tree with a 0x800-entry result buffer;
// the maxZones bound is tested before each hit.
// Retail: 0x06cfb640
SERVER_API int __cdecl InZones(unsigned int systemID, const Vector& position, float radius,
                                       unsigned int* const outZones, unsigned int maxZones,
                                       unsigned int& outCount) {
    outCount = 0;
    if (radius < 0.0f) return -4;
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    if (!sys) return -2;

    ISpatialPartition* tree = sys->GetZoneTree();
    Geometry::Sphere query;
    query.center = position;
    query.radius = radius;
    SpatialQueryResult hits;
    hits.Capacity = 0x800;
    hits.Count = 0;
    SpatialFill(tree, &query, &hits);

    for (unsigned int index = 0; index < hits.Count; ++index) {
        if (outCount >= maxZones) break;
        Universe::IZone const* zone = static_cast<Universe::IZone const*>(hits.Items[index]);
        if (SphereCull(query, zone)) continue;
        outZones[outCount] = zone->GetID();
        ++outCount;
    }
    return 0;
}

// The Transform overload. The floats are the frustum's angleX / angleY / distance. No radius
// test in this overload; otherwise as the Vector overload with FrustumCull.
// Retail: 0x06cfb760
SERVER_API int __cdecl InZones(unsigned int systemID, const Transform& transform,
                                          float angleX, float angleY, float distance,
                                          unsigned int* const outZones, unsigned int maxZones,
                                          unsigned int& outCount) {
    outCount = 0;
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    if (!sys) return -2;

    ISpatialPartition* tree = sys->GetZoneTree();
    Geometry::Frustum query;
    query.xform = transform;
    query.angleX = angleX;
    query.angleY = angleY;
    query.distance = distance;
    SpatialQueryResult hits;
    hits.Capacity = 0x800;
    hits.Count = 0;
    SpatialFillFrustum(tree, &query, &hits);

    for (unsigned int index = 0; index < hits.Count; ++index) {
        if (outCount >= maxZones) break;
        Universe::IZone const* zone = static_cast<Universe::IZone const*>(hits.Items[index]);
        if (FrustumCull(query, zone)) continue;
        outZones[outCount] = zone->GetID();
        ++outCount;
    }
    return 0;
}

} // namespace System

// ===========================================================================
// pub::Market exports
// ===========================================================================
namespace Market {

// Every export goes through BaseDB::FindBase (a miss FDUMPs "Base %u is invalid") and a
// lookup in the base's market map. Every failure returns -4, never -1. Only
// IsGoodInDemand, GetNumCommoditiesForSale and GetNumCommoditiesInDemand clear their
// out-parameter before the bad-id check.

// MinInventory on a hit, 0 on a miss.
// Retail: 0x06d185c0
SERVER_API int __cdecl GetMinInventory(unsigned int baseID, unsigned int goodID, int& outInv) {
    if ((baseID & FLIDMaker::ID_VALUE_MASK) == 0 || (goodID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    BaseEntry* entry = GetBaseDB()->FindBase(baseID);
    if (!entry) return -4;
    BaseData* base = entry->Data;
    std::map<unsigned int, MarketGoodInfo>::const_iterator it = base->Market.find(goodID);
    outInv = (it != base->Market.end()) ? it->second.MinInventory : 0;
    return 0;
}

// Returns the stored price; Common computes and truncates it once at load time
// (MarketGoodInfo, BaseData.h), nothing is recomputed here.
// Retail: 0x06d18610
SERVER_API int __cdecl GetPrice(unsigned int baseID, unsigned int goodID, float& outPrice) {
    if ((baseID & FLIDMaker::ID_VALUE_MASK) == 0 || (goodID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    BaseEntry* entry = GetBaseDB()->FindBase(baseID);
    if (!entry) return -4;
    BaseData* base = entry->Data;
    std::map<unsigned int, MarketGoodInfo>::const_iterator it = base->Market.find(goodID);
    if (it != base->Market.end()) {
        outPrice = it->second.Price;
        return 0;
    }
    // A miss falls back to the nominal CGoodInfo::Price, with no null test.
    outPrice = GoodList::FindByID(goodID)->Price;
    return 0;
}

// Retail: 0x06d18660
SERVER_API int __cdecl GetNominalPrice(unsigned int goodID, float& outPrice) {
    if ((goodID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    CGoodInfo const* good = GoodList::FindByID(goodID);
    if (!good) return -4;
    outPrice = good->Price;
    return 0;
}

// Unlike its neighbours it does not screen the good id first.
// Retail: 0x06d18690
SERVER_API int __cdecl GetGoodJumpDist(unsigned int goodID, unsigned int& outDist) {
    CGoodInfo const* good = GoodList::FindByID(goodID);
    if (!good) return -4;
    outDist = (unsigned int)good->JumpDist;
    return 0;
}

// Retail: 0x06d186c0
SERVER_API int __cdecl IsGoodInDemand(unsigned int baseID, unsigned int goodID, bool& outDemand) {
    outDemand = false;
    if ((baseID & FLIDMaker::ID_VALUE_MASK) == 0 || (goodID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    BaseEntry* entry = GetBaseDB()->FindBase(baseID);
    if (!entry) return -4;
    BaseData* base = entry->Data;
    std::map<unsigned int, MarketGoodInfo>::const_iterator it = base->Market.find(goodID);
    if (it != base->Market.end()) {
        outDemand = (it->second.Type == TRANSACTION_BUY_AND_SELL ||
                     it->second.Type == TRANSACTION_DEMAND_ONLY);
    }
    return 0;
}

// The two commodity filters. GoodList::FindByID gets the id out of the mapped value, not
// the map key, and the good must be in the commodity category.
static bool MarketGoodIsCommodity(MarketGoodInfo const& entry) {
    CGoodInfo const* info = GoodList::FindByID(entry.GoodID);
    return info != nullptr && info->Category == (unsigned int)GOOD_CATEGORY_COMMODITY;
}

static bool MarketGoodForSale(MarketGoodInfo const& entry) {
    return MarketGoodIsCommodity(entry) &&
           (entry.Type == TRANSACTION_BUY_AND_SELL || entry.Type == TRANSACTION_SALE_ONLY);
}

static bool MarketGoodInDemand(MarketGoodInfo const& entry) {
    return MarketGoodIsCommodity(entry) &&
           (entry.Type == TRANSACTION_BUY_AND_SELL || entry.Type == TRANSACTION_DEMAND_ONLY);
}

// Retail: 0x06d18710
SERVER_API int __cdecl GetNumCommoditiesForSale(unsigned int baseID, int* outCount) {
    *outCount = 0;   // before the id test, with no pointer test
    if ((baseID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    BaseEntry* entry = GetBaseDB()->FindBase(baseID);
    if (!entry) return -4;
    BaseData* base = entry->Data;
    int count = 0;
    for (std::map<unsigned int, MarketGoodInfo>::const_iterator it = base->Market.begin();
         it != base->Market.end(); ++it) {
        if (MarketGoodForSale(it->second))
            count++;
    }
    *outCount = count;
    return 0;
}

// The cap is read from *inOutCount once; an over-cap good is skipped but the walk
// continues. No pointer tests.
// Retail: 0x06d18750
SERVER_API int __cdecl GetCommoditiesForSale(unsigned int baseID, unsigned int* const outGoods, int* inOutCount) {
    if ((baseID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    BaseEntry* entry = GetBaseDB()->FindBase(baseID);
    if (!entry) return -4;
    BaseData* base = entry->Data;
    int const maxCount = *inOutCount;
    int count = 0;
    for (std::map<unsigned int, MarketGoodInfo>::const_iterator it = base->Market.begin();
         it != base->Market.end(); ++it) {
        if (!MarketGoodForSale(it->second))
            continue;
        if (count >= maxCount)
            continue;
        outGoods[count++] = it->second.GoodID;
    }
    *inOutCount = count;
    return 0;
}

// Retail: 0x06d18790
SERVER_API int __cdecl GetNumCommoditiesInDemand(unsigned int baseID, int* outCount) {
    *outCount = 0;   // before the id test, with no pointer test
    if ((baseID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    BaseEntry* entry = GetBaseDB()->FindBase(baseID);
    if (!entry) return -4;
    BaseData* base = entry->Data;
    int count = 0;
    for (std::map<unsigned int, MarketGoodInfo>::const_iterator it = base->Market.begin();
         it != base->Market.end(); ++it) {
        if (MarketGoodInDemand(it->second))
            count++;
    }
    *outCount = count;
    return 0;
}

// As GetCommoditiesForSale.
// Retail: 0x06d187d0
SERVER_API int __cdecl GetCommoditiesInDemand(unsigned int baseID, unsigned int* const outGoods, int* inOutCount) {
    if ((baseID & FLIDMaker::ID_VALUE_MASK) == 0) return -4;
    BaseEntry* entry = GetBaseDB()->FindBase(baseID);
    if (!entry) return -4;
    BaseData* base = entry->Data;
    int const maxCount = *inOutCount;
    int count = 0;
    for (std::map<unsigned int, MarketGoodInfo>::const_iterator it = base->Market.begin();
         it != base->Market.end(); ++it) {
        if (!MarketGoodInDemand(it->second))
            continue;
        if (count >= maxCount)
            continue;
        outGoods[count++] = it->second.GoodID;
    }
    *inOutCount = count;
    return 0;
}

} // namespace Market

} // namespace pub
