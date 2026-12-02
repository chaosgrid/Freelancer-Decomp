// The pub::Zone, pub::System and pub::Market exports, pub::ReportFreeTerminal and the
// single-player state writer.
//
// Retail: Server.dll.

#include "../include/server_pub.h"
#include "../include/common_pathfind.h" // PathfindManager (pub::AI::SubmitState)
#include "../include/common_id.h"
#include "../include/common_goods.h"
#include "../include/common_universe.h"
#include "../include/common_archetype.h"
#include "../include/common_reputation.h"
#include "../include/common_iface.h"
#include "../include/common_cobjdb.h"
#include "../include/common_csys.h"
#include "../include/common_cobject.h"
#include "../include/server_playerdata.h"
#include "../include/server_exports.h"
#include "../include/server_basedb.h"
#include "../include/server_cobject.h"
#include "../include/common_physys.h"
#include "../include/server_gameobject.h"
#include "../include/server_sysdb.h"
#include "../include/common_misc.h"
#include "../include/common_net.h"      // IsMPServer (AdjustCash's gate)
#include "../include/common_newchar.h"   // RtcSlider::get_slider (pub::GF::GetRtcPerformanceSlider)
#include "../include/x86math.h"      // CI3DMathEngine::MatrixToQuaternion (pub::Player::SetCamera)
#include "../include/server_createinfo.h" // Server_Acquire3DMathEngine (FUN_06d5ff70)
#include "../include/rpc_iclient.h"
#include "../include/rpc_iclient_args.h" // PayloadServerSetDirective (pub::AI::SubmitDirective)
#include "../include/server_savefile.h"   // SaveGame_Writer / ISave / Server_FLS1Transform
#include "../include/common_casteroid.h"
#include "server_internal.h"
#include <windows.h>
#include <cstdint>
#include <new>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>   // std::out_of_range (Server_VibeID_Free, FUN_06d15f90)
#include <vector>
#include <list>
#include <cwchar>      // wcslen / wcstombs / swprintf

int g_ReportedFreeTerminal = 0;
namespace pub {

// pub::ReportFreeTerminal -- retail .text:06cffd10 (RVA 0x1fd10, ordinal 363). The first
// argument is never read.
SERVER_API int __cdecl ReportFreeTerminal(unsigned int p1, int p2) {
    g_ReportedFreeTerminal = p2;
    return 0;
}
} // namespace pub -- the save-file family below is not in pub::

// Server_SaveSinglePlayerState -- retail FUN_06d447c0, cdecl (ISave*). The writer half of
// Server_LoadSinglePlayerState (FUN_06d44810, server_iserverimpl.cpp); only called by the
// serializer below, in single player. The clock sum is narrowed to float.
void Server_SaveSinglePlayerState(ISave* writer) {
    writer->WriteSection("Time");
    writer->WriteFloat("seconds", (float)(g_ElapsedTimeAccum + g_ServerTimeBase));
    ::Reputation::Save(writer);
    Server_ControllerDispatch(0, pub::Controller::Message::SAVE_GAME, writer->GetFile());
}

namespace pub {

// ===========================================================================
// pub::Zone exports
// ===========================================================================
namespace Zone {

// pub::Zone::VerifyId -- retail 0x1b920.
SERVER_API bool __cdecl VerifyID(unsigned int zoneID) {  // retail: VerifyId
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    return zone != nullptr;
}

// pub::Zone::GetId -- retail 0x1b940.
SERVER_API unsigned int __cdecl GetID(unsigned int systemID, const char* name) {  // retail: GetId
    Universe::IZone const* zone = Universe::GetZone(systemID, name);
    if (zone != nullptr) {
        return zone->m_NicknameID;
    }
    return 0;
}

// pub::Zone::GetSystem -- retail 0x1b970.
SERVER_API unsigned int __cdecl GetSystem(unsigned int zoneID) {
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr) {
        return zone->m_SystemID;
    }
    return 0;
}

// pub::Zone::GetPopulation -- retail 0x1b990, ?GetPopulation@Zone@pub@@YAHIAAPBV?$weighted_vector@I@@@Z
// (a reference to a const pointer). Slot +0x6c is the address of IZone::Population (+0x8c).
SERVER_API int __cdecl GetPopulation(unsigned int zoneID, const WeightedVector<unsigned int>*& outPopulation) {

    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr) {
        outPopulation = &zone->m_Population;
        return 0;
    }
    outPopulation = nullptr;
    return -2;
}

// pub::Zone::GetPos -- retail 0x1b9d0. No id-mask guard.
SERVER_API Vector __cdecl GetPos(unsigned int zoneID) {
    Vector result = {};
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (!zone) return result;
    result = zone->m_Pos;
    return result;
}

// pub::Zone::GetOrientation -- retail 0x1ba20 (vtable +0x14).
SERVER_API int __cdecl GetOrientation(const unsigned int& zoneID, Matrix& outMatrix) {
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr) {
        outMatrix = zone->GetOrientation();
        return 0;
    }
    return -2;
}

// pub::Zone::GetRadius -- retail 0x1ba60. Tail call to ZONE::GetRadius (vtable +0x30, the
// cached per-shape radius).
SERVER_API float __cdecl GetRadius(unsigned int zoneID) {
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr)
        return zone->GetRadius();
    return 0.0f;
}

// pub::Zone::GetSize -- retail 0x1ba80.
SERVER_API int __cdecl GetSize(unsigned int zoneID, Vector& outSize) {
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr) {
        outSize = zone->m_Size;
        return 0;
    }
    return -2;
}

// pub::Zone::GetShape -- retail 0x1bad0.
SERVER_API int __cdecl GetShape(unsigned int zoneID, ZoneShape& outShape) {
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr) {
        outShape = (ZoneShape)zone->m_Shape;
        return 0;
    }
    outShape = (ZoneShape)0;
    return -2;
}

// pub::Zone::ClassifyPoint -- retail 0x1bb10 (vtable +0x48). No zone -> 1.0 (outside).
SERVER_API float __cdecl ClassifyPoint(unsigned int zoneID, const Vector& point) {
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr) {
        return zone->ClassifyPoint(point);
    }
    return 1.0f;
}

// pub::Zone::InZone -- retail 0x1bb40 (vtable +0x34).
SERVER_API bool __cdecl InZone(unsigned int zoneID, const Vector& point, float margin) {
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr) {
        return zone->InZone(point, margin);
    }
    return false;
}

// pub::Zone::GetDistance -- retail 0x1bb70 (vtable +0x3c). Signed (negative inside), not
// clamped.
SERVER_API float __cdecl GetDistance(unsigned int zoneID, const Vector& point) {
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr) {
        return zone->GetDistance(point);
    }
    return 0.0f;
}

// pub::Zone::Intersect -- retail 0x1bba0 (vtable +0x4c).
SERVER_API bool __cdecl Intersect(unsigned int zoneID, const Vector& start, const Vector& end, Vector& hitPoint) {
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr) {
        return zone->Intersect(start, end, hitPoint) ? true : false;
    }
    return false;
}

// pub::Zone::GetProperties -- retail 0x1bbe0 (vtable +0x1c).
SERVER_API int __cdecl GetProperties(unsigned int zoneID, unsigned long& outProps) {
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr) {
        outProps = (unsigned long)zone->m_PropertyFlags;
        return 0;
    }
    return -2;
}

// pub::Zone::GetLootableInfo -- retail 0x1bc10. The string outs are ID_String::clear'd and
// the ints zeroed first.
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
    // vtable +0x7c returns IZone::m_OwnedLootEntry, a CmnAsteroid::LootableZoneEntry
    // ("[LootableZone]", installed by the +0x8c setter FUN_0633aea0). A null record
    // still returns 0.
    CmnAsteroid::LootableZoneEntry const* const loot = zone->GetLootableInfo();
    if (loot == nullptr)
        return 0;
    outAsteroidLoot = loot->asteroidLootCommodityID;  // +0x08
    outDynamicLoot = loot->dynamicLootCommodityID;    // +0x0c
    outDifficulty = loot->asteroidLootDifficulty;      // +0x20
    outCountMin = loot->asteroidLootCountMin;         // +0x10
    outCountMax = loot->asteroidLootCountMax;         // +0x14
    return 0;
}

// pub::Zone::GetName -- retail 0x1bca0 (vtable +0x84).
SERVER_API int __cdecl GetName(unsigned int zoneID, unsigned int& outNameID) {
    Universe::IZone const* zone = Universe::GetZone(zoneID);
    if (zone != nullptr) {
        outNameID = (unsigned int)zone->m_IDsName;
        return 0;
    }
    return -2;
}

} // namespace Zone

// ===========================================================================
// pub::System exports
// ===========================================================================
namespace System {

// pub::System::LoadSystem -- retail .text:06cface0 (RVA 0x1ace0, ordinal 327). No id mask
// test (that lives inside AddPlayer); a miss returns -1, not -2. StarSystem::AddPlayer(0)
// (FUN_06d07e20) loads the system and then falls out because the session id is zero.
SERVER_API int __cdecl LoadSystem(const unsigned int& systemID) {
    CStarSystem* sys = SysDB_LookupSystem(systemID);
    if (!sys) {
        return -1;
    }
    sys->AddPlayer(0);
    return 0;
}

// pub::System::Find -- retail .text:06cfb260 (RVA 0x1b260, ordinal 124). Looks the solar up
// with StarSystem::FindSolar; out_id is written only on success.
SERVER_API int __cdecl Find(const unsigned int& systemID, const char* name, unsigned int& outID) {
    if (name == nullptr || name[0] == '\0') return -4;
    if ((systemID & 0x3fffffff) == 0) return -4;
    CStarSystem* sys = SysDB_LookupSystem(systemID);
    if (!sys) return -2;
    unsigned int key = CreateID(name);
    CSrvGameObject* solar = sys->FindSolar(&key);
    if (solar == nullptr) return -3;
    outID = solar->GetID();
    return 0;
}

// pub::System::GetName -- retail 0x1b8e0 (ISystem vtable +0xc).
SERVER_API int __cdecl GetName(unsigned int systemID, unsigned int& outNameID) {
    outNameID = 0;
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    if (!sys) return -2;
    outNameID = sys->m_StridName;
    return 0;
}

// pub::System::GetNestedProperties -- retail .text:06cfb880 (RVA 0x1b880). ISystem slot 9
// (+0x24) with a zero-radius sphere at the position.
SERVER_API int __cdecl GetNestedProperties(const unsigned int& systemID, const Vector& position, unsigned long& outProps) {
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    if (!sys) return -2;
    Geometry::Sphere query;
    query.center = position;
    query.radius = 0.0f;
    outProps = sys->GetNestedProperties(&query);
    return 0;
}

// pub::System::EnumerateConnections -- retail .text:06cfb170 (RVA 0x1b170). ISystem slots
// 13/14 (+0x34/+0x38); slot 14's (always false) result is not read. Type 0 takes every
// record, 1/2 only that GateType, any other type none. Appended at [Count] with no bound
// check.
SERVER_API int __cdecl EnumerateConnections(const unsigned int& systemID, ConnectionEnumerator& enumerator, ConnectionType connectionType) {
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    if (!sys) return -2;

    int const count = sys->GetConnectionCount();
    for (int index = 0; index < count; ++index) {
        Universe::SystemConnection record;
        record.object.Clear();
        sys->GetConnection((unsigned int)index, &record);
        if (connectionType == CONN_TYPE_JUMP_GATE) {
            if (record.gateType != Universe::SOLAR_GATE_JUMP_GATE) continue;
        } else if (connectionType == CONN_TYPE_JUMP_HOLE) {
            if (record.gateType != Universe::SOLAR_GATE_JUMP_HOLE) continue;
        } else if (connectionType != CONN_TYPE_ALL) {
            continue;
        }
        unsigned int const slot = enumerator.count;
        enumerator.gotoSystemID[slot] = record.gotoSystemID;
        enumerator.object[slot] = record.object;
        enumerator.objectID[slot] = record.objectID;
        enumerator.pos[slot] = record.pos;
        ++enumerator.count;
    }
    return 0;
}

// pub::System::EnumerateObjects -- retail .text:06cfb2e0 (RVA 0x1b2e0). Retail constructs an
// INI_Reader it never opens. ISystem slots 15/16 (+0x3c/+0x40), slot 16's result not read.
// Each record becomes a 0x64-byte SysObj (two strncpy of 0x20, no terminator forced);
// enumerator slot 0 returning false stops the walk.
SERVER_API int __cdecl EnumerateObjects(const unsigned int& systemID, CSysObjEnumerator& enumerator) {
    int result = -2;
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    INIReader reader;
    if (!sys) return result;

    result = 0;
    int const count = sys->GetObjectCount();
    for (int index = 0; index < count; ++index) {
        Universe::SystemObject record;
        record.nickname.length = 0;
        record.nickname.data[0] = '\0';
        record.reputation.length = 0;
        record.reputation.data[0] = '\0';
        record.nextRing.length = 0;
        record.nextRing.data[0] = '\0';
        record.prevRing.length = 0;
        record.prevRing.data[0] = '\0';
        sys->GetSystemObject((unsigned int)index, &record);

        SysObj object;
        strncpy(object.nickname, record.nickname.data, 0x20);
        object.pos = record.pos;
        object.archetypeID = record.archetypeID;
        object.idsName = record.idsName;
        object.idsInfo = record.idsInfo;
        strncpy(object.reputation, record.reputation.data, 0x20);
        object.dockWith = record.dockWith;
        object.gotoValue = record.gotoValue;
        object.systemID = systemID;
        if (!enumerator.OnObject(&object)) break;
    }
    return result;
}

// pub::System::EnumerateZones -- retail .text:06cfad60 (RVA 0x1ad60). Opens the system file
// (ISystem slot 5) and, for every zone-list entry (slot 6), restores the reader state and
// calls enumerator slot 0 with the zone id and the reader. The enumerator's answer is
// ignored.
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
        reader.SetState(it->state);
        unsigned int zoneID = it->zone->GetID();      // zone vt+0x04
        enumerator.OnZone(&zoneID, &reader);
    }
    result = 0;
    return result;
}

// pub::System::ScanObjects -- retail .text:06cfad10 (ordinal 0x1ad10, cdecl),
// ?ScanObjects@System@pub@@YAHABIQAIIABVVector@@MIAAI@Z (QAI: `unsigned int* const`).
// StarSystem::ScanObjects (FUN_06d0bcd0): the third parameter is the buffer capacity, the
// sixth the type mask. No id mask test.
SERVER_API int __cdecl ScanObjects(const unsigned int& systemID, unsigned int* const buffer,
                                    unsigned int maxResults, const Vector& position, float radius,
                                    unsigned int typeMask, unsigned int& outCount) {
    outCount = 0;
    CStarSystem* const system = SysDB_LookupSystem(systemID);
    if (system == nullptr) return -2;
    outCount = system->ScanObjects(buffer, maxResults, &position, radius, typeMask);
    return 0;
}

// pub::System::InZones (Vector) -- retail .text:06cfb640 (RVA 0x1b640),
// ?InZones@System@pub@@YAHIABVVector@@MQAIIAAI@Z. Sphere query on the zone tree (ISystem
// slot 7) with a 0x800-entry result buffer; the max_zones bound is tested before each hit.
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
    hits.capacity = 0x800;
    hits.count = 0;
    SpatialFill(tree, &query, &hits);

    for (unsigned int index = 0; index < hits.count; ++index) {
        if (outCount >= maxZones) break;
        Universe::IZone const* zone = static_cast<Universe::IZone const*>(hits.items[index]);
        if (SphereCull(query, zone)) continue;
        outZones[outCount] = zone->GetID();       // zone vt+0x04
        ++outCount;
    }
    return 0;
}

// pub::System::InZones (Transform) -- retail .text:06cfb760 (RVA 0x1b760),
// ?InZones@System@pub@@YAHIABVTransform@@MMMQAIIAAI@Z. The floats are the frustum's angleX /
// angleY / Distance (+0x30/+0x34/+0x38). No radius test in this overload; otherwise as the
// Vector overload with FrustumCull.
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
    hits.capacity = 0x800;
    hits.count = 0;
    SpatialFillFrustum(tree, &query, &hits);

    for (unsigned int index = 0; index < hits.count; ++index) {
        if (outCount >= maxZones) break;
        Universe::IZone const* zone = static_cast<Universe::IZone const*>(hits.items[index]);
        if (FrustumCull(query, zone)) continue;
        outZones[outCount] = zone->GetID();       // zone vt+0x04
        ++outCount;
    }
    return 0;
}

} // namespace System

// ===========================================================================
// pub::Market exports (retail 0x385c0 - 0x387d0)
// ===========================================================================
namespace Market {

// Every export goes through BaseDB::FindBase (FUN_06d140f0; a miss FDUMPs "Base %u is
// invalid", line 0x659) and a FUN_06d12xxx helper over the market map at BaseData+0x10.
// Every failure returns -4, never -1. Only IsGoodInDemand, GetNumCommoditiesForSale and
// GetNumCommoditiesInDemand clear their out-parameter before the bad-id check.

// pub::Market::GetMinInventory -- retail 0x385c0 (helper FUN_06d12c70). The mapped value's
// +0x08 (minInventory) on a hit, 0 on a miss.
SERVER_API int __cdecl GetMinInventory(unsigned int baseID, unsigned int goodID, int& outInv) {
    if ((baseID & 0x3fffffff) == 0 || (goodID & 0x3fffffff) == 0) return -4;
    BaseEntry* entry = GetBaseDB()->FindBase(baseID);
    if (!entry) return -4;
    BaseData* base = entry->m_Data;
    std::map<unsigned int, MarketGoodInfo>::const_iterator it = base->m_Market.find(goodID);
    outInv = (it != base->m_Market.end()) ? it->second.minInventory : 0;
    return 0;
}

// pub::Market::GetPrice -- retail 0x38610 (helper FUN_06d12cd0). Returns the stored price
// (mapped +0x04); Common computes and ftol-truncates it once at load time (MarketGoodInfo,
// common_goods.h), nothing is recomputed here.
SERVER_API int __cdecl GetPrice(unsigned int baseID, unsigned int goodID, float& outPrice) {
    if ((baseID & 0x3fffffff) == 0 || (goodID & 0x3fffffff) == 0) return -4;
    BaseEntry* entry = GetBaseDB()->FindBase(baseID);
    if (!entry) return -4;
    BaseData* base = entry->m_Data;
    std::map<unsigned int, MarketGoodInfo>::const_iterator it = base->m_Market.find(goodID);
    if (it != base->m_Market.end()) {
        outPrice = it->second.price;
        return 0;
    }
    // A miss falls back to the nominal GoodInfo+0x58, with no null test.
    outPrice = GoodList::FindByID(goodID)->m_Price;
    return 0;
}

// pub::Market::GetNominalPrice -- retail 0x38660. GoodInfo+0x58.
SERVER_API int __cdecl GetNominalPrice(unsigned int goodID, float& outPrice) {
    if ((goodID & 0x3fffffff) == 0) return -4;
    CGoodInfo const* good = GoodList::FindByID(goodID);
    if (!good) return -4;
    outPrice = good->m_Price;
    return 0;
}

// pub::Market::GetGoodJumpDist -- retail 0x38690. GoodInfo+0x6c. Unlike its neighbours it
// does not screen the good id first.
SERVER_API int __cdecl GetGoodJumpDist(unsigned int goodID, unsigned int& outDist) {
    CGoodInfo const* good = GoodList::FindByID(goodID);
    if (!good) return -4;
    outDist = (unsigned int)good->m_JumpDist;
    return 0;
}

// pub::Market::IsGoodInDemand -- retail 0x386c0 (helper FUN_06d12d20). TransactionType is
// mapped +0x10.
SERVER_API int __cdecl IsGoodInDemand(unsigned int baseID, unsigned int goodID, bool& outDemand) {
    outDemand = false;
    if ((baseID & 0x3fffffff) == 0 || (goodID & 0x3fffffff) == 0) return -4;
    BaseEntry* entry = GetBaseDB()->FindBase(baseID);
    if (!entry) return -4;
    BaseData* base = entry->m_Data;
    std::map<unsigned int, MarketGoodInfo>::const_iterator it = base->m_Market.find(goodID);
    if (it != base->m_Market.end()) {
        outDemand = (it->second.type == TRANSACTION_BUY_AND_SELL ||
                     it->second.type == TRANSACTION_DEMAND_ONLY);
    }
    return 0;
}

// The two commodity filters. Retail feeds GoodList::find_by_id the id out of the mapped
// value (+0x00), not the map key, and requires the commodity category (GoodInfo+0x4c == 0).
static bool MarketGoodIsCommodity(MarketGoodInfo const& entry) {
    CGoodInfo const* info = GoodList::FindByID(entry.goodID);
    return info != nullptr && info->m_Category == (unsigned int)GOOD_CATEGORY_COMMODITY;
}

static bool MarketGoodForSale(MarketGoodInfo const& entry) {
    return MarketGoodIsCommodity(entry) &&
           (entry.type == TRANSACTION_BUY_AND_SELL || entry.type == TRANSACTION_SALE_ONLY);
}

static bool MarketGoodInDemand(MarketGoodInfo const& entry) {
    return MarketGoodIsCommodity(entry) &&
           (entry.type == TRANSACTION_BUY_AND_SELL || entry.type == TRANSACTION_DEMAND_ONLY);
}

// pub::Market::GetNumCommoditiesForSale -- retail 0x38710 (helper FUN_06d12d90).
SERVER_API int __cdecl GetNumCommoditiesForSale(unsigned int baseID, int* outCount) {
    *outCount = 0;   // before the id test, with no pointer test
    if ((baseID & 0x3fffffff) == 0) return -4;
    BaseEntry* entry = GetBaseDB()->FindBase(baseID);
    if (!entry) return -4;
    BaseData* base = entry->m_Data;
    int count = 0;
    for (std::map<unsigned int, MarketGoodInfo>::const_iterator it = base->m_Market.begin();
         it != base->m_Market.end(); ++it) {
        if (MarketGoodForSale(it->second))
            count++;
    }
    *outCount = count;
    return 0;
}

// pub::Market::GetCommoditiesForSale -- retail 0x38750 (helper FUN_06d12e80). The cap is
// read from *InOutCount once; an over-cap good is skipped but the walk continues. No
// pointer tests.
SERVER_API int __cdecl GetCommoditiesForSale(unsigned int baseID, unsigned int* const outGoods, int* inOutCount) {
    if ((baseID & 0x3fffffff) == 0) return -4;
    BaseEntry* entry = GetBaseDB()->FindBase(baseID);
    if (!entry) return -4;
    BaseData* base = entry->m_Data;
    int const maxCount = *inOutCount;
    int count = 0;
    for (std::map<unsigned int, MarketGoodInfo>::const_iterator it = base->m_Market.begin();
         it != base->m_Market.end(); ++it) {
        if (!MarketGoodForSale(it->second))
            continue;
        if (count >= maxCount)
            continue;
        outGoods[count++] = it->second.goodID;
    }
    *inOutCount = count;
    return 0;
}

// pub::Market::GetNumCommoditiesInDemand -- retail 0x38790 (helper FUN_06d12df0).
SERVER_API int __cdecl GetNumCommoditiesInDemand(unsigned int baseID, int* outCount) {
    *outCount = 0;   // before the id test, with no pointer test
    if ((baseID & 0x3fffffff) == 0) return -4;
    BaseEntry* entry = GetBaseDB()->FindBase(baseID);
    if (!entry) return -4;
    BaseData* base = entry->m_Data;
    int count = 0;
    for (std::map<unsigned int, MarketGoodInfo>::const_iterator it = base->m_Market.begin();
         it != base->m_Market.end(); ++it) {
        if (MarketGoodInDemand(it->second))
            count++;
    }
    *outCount = count;
    return 0;
}

// pub::Market::GetCommoditiesInDemand -- retail 0x387d0 (helper FUN_06d12f40). As
// GetCommoditiesForSale.
SERVER_API int __cdecl GetCommoditiesInDemand(unsigned int baseID, unsigned int* const outGoods, int* inOutCount) {
    if ((baseID & 0x3fffffff) == 0) return -4;
    BaseEntry* entry = GetBaseDB()->FindBase(baseID);
    if (!entry) return -4;
    BaseData* base = entry->m_Data;
    int const maxCount = *inOutCount;
    int count = 0;
    for (std::map<unsigned int, MarketGoodInfo>::const_iterator it = base->m_Market.begin();
         it != base->m_Market.end(); ++it) {
        if (!MarketGoodInDemand(it->second))
            continue;
        if (count >= maxCount)
            continue;
        outGoods[count++] = it->second.goodID;
    }
    *inOutCount = count;
    return 0;
}

} // namespace Market

} // namespace pub
