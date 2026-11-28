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
#include "../include/x86math.h"      // I3DMathEngine::MatrixToQuaternion (pub::Player::SetCamera)
#include "../include/server_createinfo.h" // Server_Acquire3DMathEngine (FUN_06d5ff70)
#include "../include/rpc_iclient.h"
#include "../include/rpc_iclient_args.h" // FPayloadServerSetDirective (pub::AI::SubmitDirective)
#include "../include/server_savefile.h"   // SaveGame_Writer / ISave / Server_FLS1Transform
#include "../include/common_casteroid.h"
#include "server_internal.h"
#include <windows.h>
#include <cstdint>
#include <new>
#include <cmath>
#include <cstring>     // std::memcpy (SpaceObj::Create EquipIdMaker seed)
#include <map>
#include <stdexcept>   // std::out_of_range (Server_VibeID_Free, FUN_06d15f90)
#include <vector>
#include <list>
#include <cwchar>      // wcslen / wcstombs / swprintf

int GReportedFreeTerminal = 0;
namespace pub {

// pub::ReportFreeTerminal -- retail .text:06cffd10 (RVA 0x1fd10, ordinal 363). The first
// argument is never read.
SERVER_API int __cdecl ReportFreeTerminal(unsigned int P1, int P2) {
    GReportedFreeTerminal = P2;
    return 0;
}
} // namespace pub -- the save-file family below is not in pub::

// Server_SaveSinglePlayerState -- retail FUN_06d447c0, cdecl (ISave*). The writer half of
// Server_LoadSinglePlayerState (FUN_06d44810, server_iserverimpl.cpp); only called by the
// serializer below, in single player. The clock sum is narrowed to float.
void Server_SaveSinglePlayerState(ISave* Writer) {
    Writer->WriteSection("Time");
    Writer->WriteFloat("seconds", static_cast<float>(g_ElapsedTimeAccum + GServerTimeBase));
    ::Reputation::Save(Writer);
    Server_ControllerDispatch(0, pub::Controller::EMessage::SaveGame, Writer->GetFile());
}

namespace pub {

// ===========================================================================
// pub::Zone exports
// ===========================================================================
namespace Zone {

// pub::Zone::VerifyId -- retail 0x1b920.
SERVER_API bool __cdecl VerifyId(unsigned int zone_id) {
    Universe::IZone const* zone = Universe::get_zone(zone_id);
    return zone != nullptr;
}

// pub::Zone::GetId -- retail 0x1b940.
SERVER_API unsigned int __cdecl GetId(unsigned int system_id, const char* name) {
    Universe::IZone const* zone = Universe::get_zone(system_id, name);
    if (zone != nullptr) {
        return zone->NicknameId;
    }
    return 0;
}

// pub::Zone::GetSystem -- retail 0x1b970.
SERVER_API unsigned int __cdecl GetSystem(unsigned int zone_id) {
    Universe::IZone const* zone = Universe::get_zone(zone_id);
    if (zone != nullptr) {
        return zone->SystemId;
    }
    return 0;
}

// pub::Zone::GetPopulation -- retail 0x1b990, ?GetPopulation@Zone@pub@@YAHIAAPBV?$weighted_vector@I@@@Z
// (a reference to a const pointer). Slot +0x6c is the address of IZone::Population (+0x8c).
SERVER_API int __cdecl GetPopulation(unsigned int zone_id, const weighted_vector<unsigned int>*& out_population) {

    Universe::IZone const* zone = Universe::get_zone(zone_id);
    if (zone != nullptr) {
        out_population = &zone->Population;
        return 0;
    }
    out_population = nullptr;
    return -2;
}

// pub::Zone::GetPos -- retail 0x1b9d0. No id-mask guard.
SERVER_API Vector __cdecl GetPos(unsigned int zone_id) {
    Vector result = {};
    Universe::IZone const* zone = Universe::get_zone(zone_id);
    if (!zone) return result;
    result = zone->Pos;
    return result;
}

// pub::Zone::GetOrientation -- retail 0x1ba20 (vtable +0x14).
SERVER_API int __cdecl GetOrientation(const unsigned int& zone_id, Matrix& out_matrix) {
    Universe::IZone const* zone = Universe::get_zone(zone_id);
    if (zone != nullptr) {
        out_matrix = zone->GetOrientation();
        return 0;
    }
    return -2;
}

// pub::Zone::GetRadius -- retail 0x1ba60. Tail call to ZONE::GetRadius (vtable +0x30, the
// cached per-shape radius).
SERVER_API float __cdecl GetRadius(unsigned int zone_id) {
    Universe::IZone const* zone = Universe::get_zone(zone_id);
    if (zone != nullptr)
        return zone->GetRadius();
    return 0.0f;
}

// pub::Zone::GetSize -- retail 0x1ba80.
SERVER_API int __cdecl GetSize(unsigned int zone_id, Vector& out_size) {
    Universe::IZone const* zone = Universe::get_zone(zone_id);
    if (zone != nullptr) {
        out_size = zone->Size;
        return 0;
    }
    return -2;
}

// pub::Zone::GetShape -- retail 0x1bad0.
SERVER_API int __cdecl GetShape(unsigned int zone_id, ZoneShape& out_shape) {
    Universe::IZone const* zone = Universe::get_zone(zone_id);
    if (zone != nullptr) {
        out_shape = (ZoneShape)zone->Shape;
        return 0;
    }
    out_shape = (ZoneShape)0;
    return -2;
}

// pub::Zone::ClassifyPoint -- retail 0x1bb10 (vtable +0x48). No zone -> 1.0 (outside).
SERVER_API float __cdecl ClassifyPoint(unsigned int zone_id, const Vector& point) {
    Universe::IZone const* zone = Universe::get_zone(zone_id);
    if (zone != nullptr) {
        return zone->ClassifyPoint(point);
    }
    return 1.0f;
}

// pub::Zone::InZone -- retail 0x1bb40 (vtable +0x34).
SERVER_API bool __cdecl InZone(unsigned int zone_id, const Vector& point, float margin) {
    Universe::IZone const* zone = Universe::get_zone(zone_id);
    if (zone != nullptr) {
        return zone->InZone(point, margin);
    }
    return false;
}

// pub::Zone::GetDistance -- retail 0x1bb70 (vtable +0x3c). Signed (negative inside), not
// clamped.
SERVER_API float __cdecl GetDistance(unsigned int zone_id, const Vector& point) {
    Universe::IZone const* zone = Universe::get_zone(zone_id);
    if (zone != nullptr) {
        return zone->GetDistance(point);
    }
    return 0.0f;
}

// pub::Zone::Intersect -- retail 0x1bba0 (vtable +0x4c).
SERVER_API bool __cdecl Intersect(unsigned int zone_id, const Vector& start, const Vector& end, Vector& hit_point) {
    Universe::IZone const* zone = Universe::get_zone(zone_id);
    if (zone != nullptr) {
        return zone->Intersect(start, end, hit_point) ? true : false;
    }
    return false;
}

// pub::Zone::GetProperties -- retail 0x1bbe0 (vtable +0x1c).
SERVER_API int __cdecl GetProperties(unsigned int zone_id, unsigned long& out_props) {
    Universe::IZone const* zone = Universe::get_zone(zone_id);
    if (zone != nullptr) {
        out_props = (unsigned long)zone->PropertyFlags;
        return 0;
    }
    return -2;
}

// pub::Zone::GetLootableInfo -- retail 0x1bc10. The string outs are ID_String::clear'd and
// the ints zeroed first.
SERVER_API int __cdecl GetLootableInfo(unsigned int zone_id, ID_String& out_asteroid_loot,
                                        ID_String& out_dynamic_loot, int& out_difficulty,
                                        int& out_count_min, int& out_count_max) {
    out_asteroid_loot.clear();
    out_dynamic_loot.clear();
    out_count_max = 0;
    out_count_min = 0;
    out_difficulty = 0;
    Universe::IZone const* zone = Universe::get_zone(zone_id);
    if (zone != nullptr) {
        // vtable +0x7c returns IZone::OwnedLootEntry, a CmnAsteroid::LootableZoneEntry
        // ("[LootableZone]", installed by the +0x8c setter FUN_0633aea0). A null record
        // still returns 0.
        CmnAsteroid::LootableZoneEntry const* const Loot = zone->GetLootableInfo();
        if (Loot != nullptr) {
            out_asteroid_loot = Loot->AsteroidLootCommodityId;  // +0x08
            out_dynamic_loot = Loot->DynamicLootCommodityId;    // +0x0c
            out_difficulty = Loot->AsteroidLootDifficulty;      // +0x20
            out_count_min = Loot->AsteroidLootCountMin;         // +0x10
            out_count_max = Loot->AsteroidLootCountMax;         // +0x14
        }
        return 0;
    }
    return -2;
}

// pub::Zone::GetName -- retail 0x1bca0 (vtable +0x84).
SERVER_API int __cdecl GetName(unsigned int zone_id, unsigned int& out_name_id) {
    Universe::IZone const* zone = Universe::get_zone(zone_id);
    if (zone != nullptr) {
        out_name_id = (unsigned int)zone->IdsName;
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
// test (that lives inside add_player); a miss returns -1, not -2. StarSystem::add_player(0)
// (FUN_06d07e20) loads the system and then falls out because the session id is zero.
SERVER_API int __cdecl LoadSystem(const unsigned int& system_id) {
    FStarSystem* sys = SysDB_LookupSystem(system_id);
    if (!sys) {
        return -1;
    }
    sys->add_player(0);
    return 0;
}

// pub::System::Find -- retail .text:06cfb260 (RVA 0x1b260, ordinal 124). Looks the solar up
// with StarSystem::find_solar; out_id is written only on success.
SERVER_API int __cdecl Find(const unsigned int& system_id, const char* name, unsigned int& out_id) {
    if (name == nullptr || name[0] == '\0') return -4;
    if ((system_id & 0x3fffffff) == 0) return -4;
    FStarSystem* sys = SysDB_LookupSystem(system_id);
    if (!sys) return -2;
    unsigned int Key = CreateID(name);
    GameObject* Solar = sys->find_solar(&Key);
    if (Solar == nullptr) return -3;
    out_id = Solar->get_id();
    return 0;
}

// pub::System::GetName -- retail 0x1b8e0 (ISystem vtable +0xc).
SERVER_API int __cdecl GetName(unsigned int system_id, unsigned int& out_name_id) {
    out_name_id = 0;
    Universe::ISystem const* sys = Universe::get_system(system_id);
    if (!sys) return -2;
    out_name_id = sys->StridName;
    return 0;
}

// pub::System::GetNestedProperties -- retail .text:06cfb880 (RVA 0x1b880). ISystem slot 9
// (+0x24) with a zero-radius sphere at the position.
SERVER_API int __cdecl GetNestedProperties(const unsigned int& system_id, const Vector& position, unsigned long& out_props) {
    Universe::ISystem const* sys = Universe::get_system(system_id);
    if (!sys) return -2;
    Geometry::Sphere Query;
    Query.Center = position;
    Query.Radius = 0.0f;
    out_props = sys->GetNestedProperties(&Query);
    return 0;
}

// pub::System::EnumerateConnections -- retail .text:06cfb170 (RVA 0x1b170). ISystem slots
// 13/14 (+0x34/+0x38); slot 14's (always false) result is not read. Type 0 takes every
// record, 1/2 only that GateType, any other type none. Appended at [Count] with no bound
// check.
SERVER_API int __cdecl EnumerateConnections(const unsigned int& system_id, ConnectionEnumerator& enumerator, ConnectionType connection_type) {
    Universe::ISystem const* sys = Universe::get_system(system_id);
    if (!sys) return -2;

    int const Count = sys->GetConnectionCount();
    for (int Index = 0; Index < Count; ++Index) {
        Universe::FSystemConnection Record;
        Record.Object.clear();
        sys->GetConnection(static_cast<unsigned int>(Index), &Record);
        if (connection_type == CONN_TYPE_JUMP_GATE) {
            if (Record.GateType != Universe::SolarGateJumpGate) continue;
        } else if (connection_type == CONN_TYPE_JUMP_HOLE) {
            if (Record.GateType != Universe::SolarGateJumpHole) continue;
        } else if (connection_type != CONN_TYPE_ALL) {
            continue;
        }
        unsigned int const Slot = enumerator.Count;
        enumerator.GotoSystemId[Slot] = Record.GotoSystemId;
        enumerator.Object[Slot] = Record.Object;
        enumerator.ObjectId[Slot] = Record.ObjectId;
        enumerator.Pos[Slot] = Record.Pos;
        ++enumerator.Count;
    }
    return 0;
}

// pub::System::EnumerateObjects -- retail .text:06cfb2e0 (RVA 0x1b2e0). Retail constructs an
// INI_Reader it never opens. ISystem slots 15/16 (+0x3c/+0x40), slot 16's result not read.
// Each record becomes a 0x64-byte FSysObj (two strncpy of 0x20, no terminator forced);
// enumerator slot 0 returning false stops the walk.
SERVER_API int __cdecl EnumerateObjects(const unsigned int& system_id, SysObjEnumerator& enumerator) {
    int Result = -2;
    Universe::ISystem const* sys = Universe::get_system(system_id);
    INI_Reader Reader;
    if (!sys) return Result;

    Result = 0;
    int const Count = sys->GetObjectCount();
    for (int Index = 0; Index < Count; ++Index) {
        Universe::FSystemObject Record;
        Record.Nickname.Length = 0;
        Record.Nickname.Data[0] = '\0';
        Record.Reputation.Length = 0;
        Record.Reputation.Data[0] = '\0';
        Record.NextRing.Length = 0;
        Record.NextRing.Data[0] = '\0';
        Record.PrevRing.Length = 0;
        Record.PrevRing.Data[0] = '\0';
        sys->GetSystemObject((unsigned int)Index, &Record);

        FSysObj Object;
        strncpy(Object.Nickname, Record.Nickname.Data, 0x20);
        Object.Pos = Record.Pos;
        Object.ArchetypeId = Record.ArchetypeId;
        Object.IdsName = Record.IdsName;
        Object.IdsInfo = Record.IdsInfo;
        strncpy(Object.Reputation, Record.Reputation.Data, 0x20);
        Object.DockWith = Record.DockWith;
        Object.Goto = Record.Goto;
        Object.SystemId = system_id;
        if (!enumerator.OnObject(&Object)) break;
    }
    return Result;
}

// pub::System::EnumerateZones -- retail .text:06cfad60 (RVA 0x1ad60). Opens the system file
// (ISystem slot 5) and, for every zone-list entry (slot 6), restores the reader state and
// calls enumerator slot 0 with the zone id and the reader. The enumerator's answer is
// ignored.
SERVER_API int __cdecl EnumerateZones(const unsigned int& system_id, ZoneEnumerator& enumerator) {
    int Result = -2;
    Universe::ISystem const* sys = Universe::get_system(system_id);
    INI_Reader Reader;
    if (!sys) return Result;

    char Path[0x104];
    Universe::get_filename(Path, sys->GetFile());
    if (!Reader.open(Path, false)) return Result;

    std::list<Universe::FSystemZone> const* Zones = sys->GetZones();
    std::list<Universe::FSystemZone>::const_iterator It = Zones->begin();
    std::list<Universe::FSystemZone>::const_iterator End = Zones->end();
    for (; It != End; ++It) {
        Reader.set_state(It->State);
        unsigned int ZoneId = It->Zone->GetId();      // zone vt+0x04
        enumerator.OnZone(&ZoneId, &Reader);
    }
    Result = 0;
    return Result;
}

// pub::System::ScanObjects -- retail .text:06cfad10 (ordinal 0x1ad10, cdecl),
// ?ScanObjects@System@pub@@YAHABIQAIIABVVector@@MIAAI@Z (QAI: `unsigned int* const`).
// StarSystem::scan_objects (FUN_06d0bcd0): the third parameter is the buffer capacity, the
// sixth the type mask. No id mask test.
SERVER_API int __cdecl ScanObjects(const unsigned int& system_id, unsigned int* const buffer,
                                    unsigned int max_results, const Vector& position, float radius,
                                    unsigned int type_mask, unsigned int& out_count) {
    out_count = 0;
    StarSystem* const System = SysDB_LookupSystem(system_id);
    if (System == nullptr) return -2;
    out_count = System->scan_objects(buffer, max_results, &position, radius, type_mask);
    return 0;
}

// pub::System::InZones (Vector) -- retail .text:06cfb640 (RVA 0x1b640),
// ?InZones@System@pub@@YAHIABVVector@@MQAIIAAI@Z. Sphere query on the zone tree (ISystem
// slot 7) with a 0x800-entry result buffer; the max_zones bound is tested before each hit.
SERVER_API int __cdecl InZones(unsigned int system_id, const Vector& position, float radius,
                                       unsigned int* const out_zones, unsigned int max_zones,
                                       unsigned int& out_count) {
    out_count = 0;
    if (radius < 0.0f) return -4;
    Universe::ISystem const* sys = Universe::get_system(system_id);
    if (!sys) return -2;

    ISpatialPartition* Tree = sys->GetZoneTree();
    Geometry::Sphere Query;
    Query.Center = position;
    Query.Radius = radius;
    FSpatialQueryResult Hits;
    Hits.Capacity = 0x800;
    Hits.Count = 0;
    SpatialFill(Tree, &Query, &Hits);

    for (unsigned int Index = 0; Index < Hits.Count; ++Index) {
        if (out_count >= max_zones) break;
        Universe::IZone const* Zone = static_cast<Universe::IZone const*>(Hits.Items[Index]);
        if (SphereCull(Query, Zone)) continue;
        out_zones[out_count] = Zone->GetId();       // zone vt+0x04
        ++out_count;
    }
    return 0;
}

// pub::System::InZones (Transform) -- retail .text:06cfb760 (RVA 0x1b760),
// ?InZones@System@pub@@YAHIABVTransform@@MMMQAIIAAI@Z. The floats are the frustum's AngleX /
// AngleY / Distance (+0x30/+0x34/+0x38). No radius test in this overload; otherwise as the
// Vector overload with FrustumCull.
SERVER_API int __cdecl InZones(unsigned int system_id, const Transform& transform,
                                          float angle_x, float angle_y, float distance,
                                          unsigned int* const out_zones, unsigned int max_zones,
                                          unsigned int& out_count) {
    out_count = 0;
    Universe::ISystem const* sys = Universe::get_system(system_id);
    if (!sys) return -2;

    ISpatialPartition* Tree = sys->GetZoneTree();
    Geometry::Frustum Query;
    Query.Xform = transform;
    Query.AngleX = angle_x;
    Query.AngleY = angle_y;
    Query.Distance = distance;
    FSpatialQueryResult Hits;
    Hits.Capacity = 0x800;
    Hits.Count = 0;
    SpatialFillFrustum(Tree, &Query, &Hits);

    for (unsigned int Index = 0; Index < Hits.Count; ++Index) {
        if (out_count >= max_zones) break;
        Universe::IZone const* Zone = static_cast<Universe::IZone const*>(Hits.Items[Index]);
        if (FrustumCull(Query, Zone)) continue;
        out_zones[out_count] = Zone->GetId();       // zone vt+0x04
        ++out_count;
    }
    return 0;
}

} // namespace System

// ===========================================================================
// pub::Market exports (retail 0x385c0 - 0x387d0)
// ===========================================================================
namespace Market {

// Every export goes through BaseDB::find_base (FUN_06d140f0; a miss FDUMPs "Base %u is
// invalid", line 0x659) and a FUN_06d12xxx helper over the market map at BaseData+0x10.
// Every failure returns -4, never -1. Only IsGoodInDemand, GetNumCommoditiesForSale and
// GetNumCommoditiesInDemand clear their out-parameter before the bad-id check.

// pub::Market::GetMinInventory -- retail 0x385c0 (helper FUN_06d12c70). The mapped value's
// +0x08 (MinInventory) on a hit, 0 on a miss.
SERVER_API int __cdecl GetMinInventory(unsigned int BaseId, unsigned int GoodId, int& OutInv) {
    if ((BaseId & 0x3fffffff) == 0 || (GoodId & 0x3fffffff) == 0) return -4;
    FBaseEntry* Entry = GetBaseDB()->find_base(BaseId);
    if (!Entry) return -4;
    BaseData* base = Entry->Data;
    std::map<unsigned int, MarketGoodInfo>::const_iterator it = base->Market.find(GoodId);
    OutInv = (it != base->Market.end()) ? it->second.MinInventory : 0;
    return 0;
}

// pub::Market::GetPrice -- retail 0x38610 (helper FUN_06d12cd0). Returns the stored price
// (mapped +0x04); Common computes and ftol-truncates it once at load time (MarketGoodInfo,
// common_goods.h), nothing is recomputed here.
SERVER_API int __cdecl GetPrice(unsigned int BaseId, unsigned int GoodId, float& OutPrice) {
    if ((BaseId & 0x3fffffff) == 0 || (GoodId & 0x3fffffff) == 0) return -4;
    FBaseEntry* Entry = GetBaseDB()->find_base(BaseId);
    if (!Entry) return -4;
    BaseData* base = Entry->Data;
    std::map<unsigned int, MarketGoodInfo>::const_iterator it = base->Market.find(GoodId);
    if (it != base->Market.end()) {
        OutPrice = it->second.Price;
        return 0;
    }
    // A miss falls back to the nominal GoodInfo+0x58, with no null test.
    OutPrice = GoodList::find_by_id(GoodId)->Price;
    return 0;
}

// pub::Market::GetNominalPrice -- retail 0x38660. GoodInfo+0x58.
SERVER_API int __cdecl GetNominalPrice(unsigned int GoodId, float& OutPrice) {
    if ((GoodId & 0x3fffffff) == 0) return -4;
    GoodInfo const* good = GoodList::find_by_id(GoodId);
    if (!good) return -4;
    OutPrice = good->Price;
    return 0;
}

// pub::Market::GetGoodJumpDist -- retail 0x38690. GoodInfo+0x6c. Unlike its neighbours it
// does not screen the good id first.
SERVER_API int __cdecl GetGoodJumpDist(unsigned int GoodId, unsigned int& OutDist) {
    GoodInfo const* good = GoodList::find_by_id(GoodId);
    if (!good) return -4;
    OutDist = (unsigned int)good->JumpDist;
    return 0;
}

// pub::Market::IsGoodInDemand -- retail 0x386c0 (helper FUN_06d12d20). TransactionType is
// mapped +0x10.
SERVER_API int __cdecl IsGoodInDemand(unsigned int BaseId, unsigned int GoodId, bool& OutDemand) {
    OutDemand = false;
    if ((BaseId & 0x3fffffff) == 0 || (GoodId & 0x3fffffff) == 0) return -4;
    FBaseEntry* Entry = GetBaseDB()->find_base(BaseId);
    if (!Entry) return -4;
    BaseData* base = Entry->Data;
    std::map<unsigned int, MarketGoodInfo>::const_iterator it = base->Market.find(GoodId);
    if (it != base->Market.end()) {
        OutDemand = (it->second.Type == TransactionBuyAndSell ||
                     it->second.Type == TransactionDemandOnly);
    }
    return 0;
}

// The two commodity filters. Retail feeds GoodList::find_by_id the id out of the mapped
// value (+0x00), not the map key, and requires the commodity category (GoodInfo+0x4c == 0).
static bool MarketGoodIsCommodity(MarketGoodInfo const& Entry) {
    GoodInfo const* info = GoodList::find_by_id(Entry.GoodId);
    return info != nullptr && info->Category == (unsigned int)GoodCategoryCommodity;
}

static bool MarketGoodForSale(MarketGoodInfo const& Entry) {
    return MarketGoodIsCommodity(Entry) &&
           (Entry.Type == TransactionBuyAndSell || Entry.Type == TransactionSaleOnly);
}

static bool MarketGoodInDemand(MarketGoodInfo const& Entry) {
    return MarketGoodIsCommodity(Entry) &&
           (Entry.Type == TransactionBuyAndSell || Entry.Type == TransactionDemandOnly);
}

// pub::Market::GetNumCommoditiesForSale -- retail 0x38710 (helper FUN_06d12d90).
SERVER_API int __cdecl GetNumCommoditiesForSale(unsigned int BaseId, int* OutCount) {
    *OutCount = 0;   // before the id test, with no pointer test
    if ((BaseId & 0x3fffffff) == 0) return -4;
    FBaseEntry* Entry = GetBaseDB()->find_base(BaseId);
    if (!Entry) return -4;
    BaseData* base = Entry->Data;
    int count = 0;
    for (std::map<unsigned int, MarketGoodInfo>::const_iterator it = base->Market.begin();
         it != base->Market.end(); ++it) {
        if (MarketGoodForSale(it->second))
            count++;
    }
    *OutCount = count;
    return 0;
}

// pub::Market::GetCommoditiesForSale -- retail 0x38750 (helper FUN_06d12e80). The cap is
// read from *InOutCount once; an over-cap good is skipped but the walk continues. No
// pointer tests.
SERVER_API int __cdecl GetCommoditiesForSale(unsigned int BaseId, unsigned int* const OutGoods, int* InOutCount) {
    if ((BaseId & 0x3fffffff) == 0) return -4;
    FBaseEntry* Entry = GetBaseDB()->find_base(BaseId);
    if (!Entry) return -4;
    BaseData* base = Entry->Data;
    int const max_count = *InOutCount;
    int count = 0;
    for (std::map<unsigned int, MarketGoodInfo>::const_iterator it = base->Market.begin();
         it != base->Market.end(); ++it) {
        if (!MarketGoodForSale(it->second))
            continue;
        if (count >= max_count)
            continue;
        OutGoods[count++] = it->second.GoodId;
    }
    *InOutCount = count;
    return 0;
}

// pub::Market::GetNumCommoditiesInDemand -- retail 0x38790 (helper FUN_06d12df0).
SERVER_API int __cdecl GetNumCommoditiesInDemand(unsigned int BaseId, int* OutCount) {
    *OutCount = 0;   // before the id test, with no pointer test
    if ((BaseId & 0x3fffffff) == 0) return -4;
    FBaseEntry* Entry = GetBaseDB()->find_base(BaseId);
    if (!Entry) return -4;
    BaseData* base = Entry->Data;
    int count = 0;
    for (std::map<unsigned int, MarketGoodInfo>::const_iterator it = base->Market.begin();
         it != base->Market.end(); ++it) {
        if (MarketGoodInDemand(it->second))
            count++;
    }
    *OutCount = count;
    return 0;
}

// pub::Market::GetCommoditiesInDemand -- retail 0x387d0 (helper FUN_06d12f40). As
// GetCommoditiesForSale.
SERVER_API int __cdecl GetCommoditiesInDemand(unsigned int BaseId, unsigned int* const OutGoods, int* InOutCount) {
    if ((BaseId & 0x3fffffff) == 0) return -4;
    FBaseEntry* Entry = GetBaseDB()->find_base(BaseId);
    if (!Entry) return -4;
    BaseData* base = Entry->Data;
    int const max_count = *InOutCount;
    int count = 0;
    for (std::map<unsigned int, MarketGoodInfo>::const_iterator it = base->Market.begin();
         it != base->Market.end(); ++it) {
        if (!MarketGoodInDemand(it->second))
            continue;
        if (count >= max_count)
            continue;
        OutGoods[count++] = it->second.GoodId;
    }
    *InOutCount = count;
    return 0;
}

} // namespace Market

} // namespace pub
