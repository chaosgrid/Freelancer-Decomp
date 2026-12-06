// The miscellaneous pub:: exports: id and nickname lookups (goods, ships, loadouts, systems,
// bases, locations), good and ship properties, ini readers for a system or base, server time,
// timers, and pub::Audio.
//
// Retail: Server.dll, Server\pubMisc.cpp.

#include "Server/Pub.h"
#include "Common/Hierarchy.h"
#include "Server/PlayerDB.h"
#include "Common/FLIDMaker.h"
#include "Common/GoodList.h"
#include "Common/Loadout.h"
#include "Common/Universe.h"
#include "Common/Archetype.h"
#include "Common/Reputation.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "Common/Object.h"
#include "Server/PlayerData.h"
#include "Server/Exports.h"
#include "GF/BaseDB.h"
#include "Common/PhySys.h"
#include "Space/SrvGameObject.h"
#include "Server/StarSystem.h"
#include "Common/CmnMisc.h"
#include "DALib/DALib.h"            // DALib::g_Engine (pub::FindHardpoint releases the archetype handle)
#include "EngBase/EngBase.h"
#include "ReadFile/ReadFile.h"         // IFileSystem::GetFileSysPath (+0x84, pub::BuildBaseReader)
#include "RPC/IClient.h"
#include "Common/AsteroidSystem.h"
#include "ServerInternal.h"
#include <windows.h>
#include <new>
#include <cstring>
#include <cstdlib>     // rand, wcstombs
#include "Server/IServerImpl.h"   // IServerImpl, Server
#include "Common/INIReader.h"
#include "Server/Controller.h"

// Variables local to this file.
namespace
{
    unsigned int g_TimerCount = 0;            // DAT_06d9046c
} // namespace

// Timer node of the FUN_06d5df60 timer list.
struct TimerNode {
    TimerNode* prev;             // +0x00
    TimerNode* next;             // +0x04
    unsigned int targetController; // +0x08  target controller flid
    // +0x0c/+0x10 are pub::Controller::TimerExpired's two dwords, copied by pub::SetTimer
    // and handed back to the controller as the message payload when the timer fires.
    unsigned int param1;          // +0x0C
    unsigned int param2;          // +0x10
    float remainingTime;          // +0x14  countdown
};

// Variables local to this file.
namespace
{
    // Timer list for FUN_06d5df60
    TimerNode g_TimerListSentinel = { &g_TimerListSentinel, &g_TimerListSentinel, 0, 0, 0, 0.0f };
} // namespace

// Retail 0x06d5df00 -- the timer list's destructor, registered through _onexit by the
// list's static initializer 0x06d5dec0. Retail's head is a 0x18-byte heap node that is
// freed and nulled; the port's head is the static sentinel, relinked to itself instead.
struct TimerListTeardown {
    ~TimerListTeardown() {
        TimerNode* cur = g_TimerListSentinel.next;
        while (cur != &g_TimerListSentinel) {
            TimerNode* node = cur;
            cur = cur->next;
            node->prev->next = node->next;
            node->next->prev = node->prev;
            free(node);
            g_TimerCount--;
        }
        g_TimerListSentinel.prev = &g_TimerListSentinel;
        g_TimerListSentinel.next = &g_TimerListSentinel;
        g_TimerCount = 0;
    }
};

// Helpers local to this file.
namespace
{
    TimerListTeardown g_TimerListTeardown;

    void TimerListRemove(TimerNode* node) {
        node->prev->next = node->next;
        node->next->prev = node->prev;
        node->prev = node;
        node->next = node;
    }
} // namespace

// FUN_06d5df60 -- timer firing.
void Server_TimerFiring(float dt) {
    TimerNode* expired[128];
    unsigned int expiredCount = 0;

    // Every timer loses dt; while fewer than 0x80 are collected, one whose remaining time
    // is below 0.0 is collected.
    TimerNode* cur = g_TimerListSentinel.next;
    while (cur != &g_TimerListSentinel) {
        cur->remainingTime -= dt;
        if (expiredCount < 128 && cur->remainingTime < 0.0f) {
            expired[expiredCount] = cur;
            expiredCount++;
            // Filling the 128th entry warns once (retail's text says 64).
            if (expiredCount == 128) {
                FixedString<256> text;
                text.Clear();
                Server_FormatTString256(&text,
                    "%x timers are trying to fire on the same frame.  Only 64 will fire now.  "
                    "The next ones will fire on the next frame.",
                    g_TimerCount);
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
                      "E:\\FL\\Scratch\\Source\\Server\\pubMisc.cpp", 0x3c, text.data);
            }
        }
        cur = cur->next;
    }

    for (unsigned int i = 0; i < expiredCount; i++) {
        TimerNode* timer = expired[i];
        // Delivered to the timer's own controller, not broadcast.
        Server_ControllerDispatch(timer->targetController, pub::Controller::Message::TIMER_EXPIRED,
                                  &timer->param1);
        TimerListRemove(timer);
        g_TimerCount--;
        free(timer);
    }
}

// ===========================================================================
// pub global functions -- .text:06d5e440..06d5f033 (0x7e440-0x7f033)
// ===========================================================================

namespace pub {

// pub::TranslateGoodToMsgIdPrefix -- retail RVA 0x7E050,
// ?TranslateGoodToMsgIdPrefix@pub@@YAHIAAU?$TString@$0EA@@@@Z. GetMsgIdPrefix is
// CommReferrable slot 1; an empty prefix still returns 0.
SERVER_API int __cdecl TranslateGoodToMsgIDPrefix(unsigned int goodID,
                                                   FixedString<64>& outPrefix)
{
    CGoodInfo const* info = GoodList::FindByID(goodID);
    if (info == nullptr)
        return -4;

    outPrefix = info->GetMsgIDPrefix().data;
    return 0;
}

// pub::TranslateShipToMsgIdPrefix -- retail RVA 0x7E0D0. As the Good version, on the
// ship's CommReferrable subobject at +0x94.
SERVER_API int __cdecl TranslateShipToMsgIDPrefix(unsigned int shipArchID,
                                                   FixedString<64>& outPrefix)
{
    Archetype::CShipArchetype* shipArch = Archetype::GetShip(shipArchID);
    if (shipArch == nullptr)
        return -4;

    outPrefix = shipArch->GetMsgIDPrefix().data;
    return 0;
}

// pub::TranslateSystemToMsgIdPrefix -- retail RVA 0x7E160, ordinal 468. GetMsgIdPrefix is
// ISystem slot 1 (SYSTEM's CommReferrable half); an empty prefix still returns 0.
SERVER_API int __cdecl TranslateSystemToMsgIDPrefix(unsigned int systemID, FixedString<64>& outPrefix) {
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    if (sys == nullptr) {
        return -4;
    }
    outPrefix = sys->GetMsgIDPrefix().data;
    return 0;
}

// pub::SinglePlayer -- retail 0x7e1e0 (ordinal 451).
SERVER_API bool __cdecl SinglePlayer() {
    return ::SinglePlayer();
}

// ===========================================================================
// pub:: archetype utility functions
// ===========================================================================

// pub::GetFullHealth -- retail 0x7e1f0 (ordinal 182). Root::HitPts is +0x1c.
SERVER_API int __cdecl GetFullHealth(const unsigned int& objID, unsigned int& outHealth) {
    int result = -4;
    if ((objID & 0x3fffffff) == 0)
        return result;
    Archetype::CShipArchetype* shipArch = Archetype::GetShip(objID);
    if (shipArch != nullptr) {
        // ftol truncates to 64 bits; the low dword is stored.
        outHealth = (unsigned int)(long long)shipArch->m_HitPts;
        return 0;
    }
    result = -2;
    return result;
}

// pub::GetShipArchSTRID -- retail 0x7e230 (ordinal 269). Root::IdsName is +0x14; retail
// reads it without a null test on the archetype.
SERVER_API int __cdecl GetShipArchSTRID(const unsigned int& objID, unsigned int& outStrid) {
    if ((objID & 0x3fffffff) == 0)
        return -4;
    Archetype::CShipArchetype* shipArch = Archetype::GetShip(objID);
    unsigned int stridValue = (unsigned int)shipArch->m_IDsName;
    outStrid = stridValue;
    // 0 for a valid strid, -2 otherwise (branchless in retail).
    return (-(int)((stridValue & 0x3fffffff) != 0) & 2) - 2;
}

// ===========================================================================
// pub:: utility batch 2
// ===========================================================================

// pub::FindHardpoint -- retail RVA 0x7E270, ?FindHardpoint@pub@@YAHPBDIAAVVector@@AAVMatrix@@@Z.
// 0 found, -2 load failed, -3 hardpoint not found. GetShip is not null-tested. The engine
// index lives in the ship-id argument's own stack slot, so it starts as the archetype id,
// not -1.
SERVER_API int __cdecl FindHardpoint(char const* name, unsigned int shipArchID,
                                     Vector& outPos, Matrix& outRot)
{
    Archetype::CShipArchetype* shipArch = Archetype::GetShip(shipArchID);
    char const* daPath = shipArch->m_DAArchetype.m_Value;
    long engineIndex = (long)shipArchID;
    bool loaded = Archetype::LoadMesh(daPath, &engineIndex, nullptr);
    if (!loaded)
        return -2;

    bool found = HardpointPositionA(engineIndex, name, &outPos, &outRot);
    // IEngine::ReleaseHandle (+0x3C) straight on DALib::g_Engine, no null check.
    DALib::g_Engine->ReleaseHandle(engineIndex);
    return found ? 0 : -3;
}

// pub::GetShipID -- retail RVA 0x7E2E0, ?GetShipID@pub@@YAHAAIPBD@Z.
SERVER_API int __cdecl GetShipID(unsigned int& outShipID, char const* shipName)
{
    if (shipName == nullptr || shipName[0] == '\0')
        return -4;

    unsigned int nicknameID = CreateID(shipName);
    IDString name;
    name.m_ID = nicknameID;
    unsigned int shipID = Archetype::GetShipID(name);
    outShipID = shipID;
    if ((shipID & 0x3fffffff) != 0)
        return 0;
    return -2;
}

// pub::GetType -- retail 0x7e330 (ordinal 294). Root::m_ObjectType is +0x10.
SERVER_API int __cdecl GetType(const unsigned int& objID, unsigned int& outType) {
    int result = -4;
    if ((objID & 0x3fffffff) == 0)
        return result;
    Archetype::CShipArchetype* shipArch = Archetype::GetShip(objID);
    if (shipArch != nullptr) {
        outType = shipArch->m_ObjectType;
        return 0;
    }
    result = -2;
    return result;
}

// pub::GetSolarType -- retail 0x7e370 (ordinal 279). GetType over Archetype::GetSolar.
SERVER_API int __cdecl GetSolarType(const unsigned int& objID, unsigned int& outType) {
    int result = -4;
    if ((objID & 0x3fffffff) == 0)
        return result;
    Archetype::CSolarArchetype* solarArch = Archetype::GetSolar(objID);
    if (solarArch != nullptr) {
        outType = solarArch->m_ObjectType;
        return 0;
    }
    result = -2;
    return result;
}

// pub::GetMaxHitPoints -- retail 0x7e3b0 (ordinal 211). GetFullHealth over solars.
SERVER_API int __cdecl GetMaxHitPoints(const unsigned int& objID, int& outHP) {
    int result = -4;
    if ((objID & 0x3fffffff) == 0)
        return result;
    Archetype::CSolarArchetype* solarArch = Archetype::GetSolar(objID);
    if (solarArch != nullptr) {
        // ftol: 64-bit truncation, low dword stored.
        outHP = (int)(long long)solarArch->m_HitPts;
        return 0;
    }
    result = -2;
    return result;
}

// pub::GetGoodProperties -- retail 0x7e3f0 (ordinal 187). Volume +0x5c, Mass +0x20.
SERVER_API int __cdecl GetGoodProperties(const unsigned int& goodID, float& outVolume, float& outMass) {
    int result = -4;
    if ((goodID & 0x3fffffff) == 0)
        return result;
    unsigned int archID = Good2Arch(goodID);
    Archetype::CEquipmentArchetype* equip = Archetype::GetEquipment(archID);
    if (equip != nullptr) {
        outVolume = equip->m_Volume;
        outMass = equip->m_Mass;
        return 0;
    }
    result = -2;
    return result;
}

// pub::IsCommodity -- retail 0x7e440 (ordinal 311). Category is GoodInfo+0x4c.
SERVER_API int __cdecl IsCommodity(const unsigned int& goodID, bool& outCommodity) {
    CGoodInfo const* info = GoodList::FindByID(goodID);
    if (info == nullptr)
        return -4;
    outCommodity = (info->m_Category == GOOD_CATEGORY_COMMODITY);
    return 0;
}

// pub::GetCargoHoldSize -- retail 0x7e480 (ordinal 161). m_HoldSize is Ship+0x100 (ftol).
SERVER_API int __cdecl GetCargoHoldSize(const unsigned int& shipArchID, unsigned int& outSize) {
    outSize = 0;
    if ((shipArchID & 0x3fffffff) == 0)
        return -4;
    Archetype::CShipArchetype* shipArch = Archetype::GetShip(shipArchID);
    if (shipArch == nullptr)
        return -2;
    outSize = (unsigned int)(long long)shipArch->m_HoldSize;
    return 0;
}

// pub::GetLoadoutName -- retail 0x7e4d0 (ordinal 203). Retail quirks kept: it rejects an
// output buffer whose first byte is already 0, and strncpy adds no forced terminator.
SERVER_API int __cdecl GetLoadoutName(const unsigned int& loadoutID, char* outBuffer, int maxLen) {
    if (outBuffer == nullptr || outBuffer[0] == '\0')
        return -2;
    Loadout::Map const* loadoutMap = Loadout::Get(loadoutID);
    if (loadoutMap == nullptr)
        return -2;
    IDString name;
    name.m_ID = loadoutMap->nicknameID;
    char const* str = name.GetString();
    if (str == nullptr)
        return -2;
    strncpy(outBuffer, str, (size_t)maxLen);
    return 0;
}

// pub::GetLoadoutID -- retail 0x7e520 (ordinal 202).
SERVER_API int __cdecl GetLoadoutID(unsigned int& outID, const char* nickname) {
    if (nickname == nullptr || nickname[0] == '\0')
        return -4;
    unsigned int id = Loadout::GetID(nickname);
    if (id == 0)
        return -2;
    outID = id;
    return 0;
}

// pub::GetLoadout -- retail 0x7e560 (ordinal 201). Inlined VC6 vector<EquipDesc> assign
// (EquipDesc is 0x20 bytes). Retail's self-assignment test (.text:06d5e58d) is dropped:
// in the port Map::Items is a std::vector owned by Common, so it cannot alias OutLoadout.
SERVER_API int __cdecl GetLoadout(EquipDescVector& outLoadout, const unsigned int& loadoutID) {
    if (loadoutID == 0) {
        return -4;
    }
    Loadout::Map const* loadoutMap = Loadout::Get(loadoutID);
    if (loadoutMap == nullptr) {
        return -2;
    }
    EquipDesc* srcBegin = const_cast<EquipDesc*>(loadoutMap->items.data());
    unsigned int srcCount = (unsigned int)loadoutMap->items.size();
    EquipDesc* dstBegin = outLoadout.begin();
    unsigned int dstSize = 0;
    unsigned int dstCap = 0;
    if (dstBegin != nullptr) {
        dstSize = (unsigned int)(outLoadout.end() - dstBegin);
        dstCap = (unsigned int)(outLoadout.GetCap() - dstBegin);
    }
    if (srcCount <= dstSize) {
        for (unsigned int i = 0; i < srcCount; i++) {
            dstBegin[i] = srcBegin[i];
        }
        if (srcCount > 0) {
            outLoadout.SetEnd(dstBegin + srcCount);
        } else {
            outLoadout.SetEnd(dstBegin);
        }
        return 0;
    }
    if (srcCount <= dstCap) {
        for (unsigned int i = 0; i < dstSize; i++) {
            dstBegin[i] = srcBegin[i];
        }
        for (unsigned int i = dstSize; i < srcCount; i++) {
            new (&dstBegin[i]) EquipDesc(srcBegin[i]);
        }
        outLoadout.SetEnd(dstBegin + srcCount);
        return 0;
    }
    // Reallocate: operator delete (FUN_06d5ffb0) on the old Begin without a null test, then
    // a fresh block with End = Cap. ::operator new/delete pair with ~EquipDescVector
    // (Common 0x06269110).
    ::operator delete(dstBegin);
    EquipDesc* newBuf = static_cast<EquipDesc*>(::operator new(srcCount * sizeof(EquipDesc)));
    outLoadout.SetBegin(newBuf);
    for (unsigned int i = 0; i < srcCount; i++) {
        new (&newBuf[i]) EquipDesc(srcBegin[i]);
    }
    outLoadout.SetEnd(newBuf + srcCount);
    outLoadout.SetCap(newBuf + srcCount);
    return 0;
}

// pub::GetEquipmentID -- retail 0x7e740 (ordinal 181).
SERVER_API int __cdecl GetEquipmentID(unsigned int& outID, const char* nickname) {
    if (nickname == nullptr || nickname[0] == '\0')
        return -4;
    IDString name;
    name.m_ID = CreateID(nickname);
    unsigned int id = Archetype::GetEquipmentID(name);
    outID = id;
    return ((id & 0x3fffffff) != 0) ? 0 : -2;
}

// pub::GetGoodID -- retail 0x7e790 (ordinal 185). Id is GoodInfo+0x48.
SERVER_API int __cdecl GetGoodID(unsigned int& outID, const char* nickname) {
    if (nickname == nullptr || nickname[0] == '\0')
        return -4;
    CGoodInfo const* info = GoodList::FindByNickname(nickname);
    if (info == nullptr)
        return -2;
    unsigned int id = info->m_ID;
    outID = id;
    return ((id & 0x3fffffff) != 0) ? 0 : -2;
}

// pub::TranslateArchToGood -- retail 0x7e7d0 (ordinal 465). The zero test is unmasked.
SERVER_API int __cdecl TranslateArchToGood(const unsigned int& archID, unsigned int& outGoodID) {
    if (archID == 0)
        return -4;
    unsigned int goodID = Arch2Good(archID);
    outGoodID = goodID;
    return ((goodID & 0x3fffffff) != 0) ? 0 : -2;
}

// pub::GetVoiceID -- retail 0x7e800 (ordinal 296).
SERVER_API int __cdecl GetVoiceID(unsigned int& outID, const char* nickname) {
    if (nickname == nullptr || nickname[0] == '\0')
        return -4;
    outID = CreateID(nickname);
    return 0;
}

// pub::GetCostumeID -- retail 0x7e830 (ordinal 175). OutId is written on a miss too.
SERVER_API int __cdecl GetCostumeID(int& outID, const char* nickname) {
    if (nickname == nullptr || nickname[0] == '\0')
        return -4;
    CostumeEntry const* found = GetCostumeDescriptions()->FindCostume(nickname);
    int id = 0;
    if (found != nullptr)
        id = (int)found->id;
    outID = id;
    return (id != 0) ? 0 : -2;
}

// pub::GetDataPath -- retail 0x7e880 (ordinal 177).
SERVER_API IFileSystem* __cdecl GetDataPath() {
    return DALib::g_Data;
}

SERVER_API int __cdecl GetTime(double& outTime) {
    // Retail 0x7e890; the sum is FUN_06d447b0.
    outTime = (g_ElapsedTimeAccum + g_ServerTimeBase) * g_DaysPerSecond;
    return 0;
}

SERVER_API int __cdecl GetRwTime(double& outTime) {
    // Retail 0x7e8b0: raw seconds, no DaysPerSecond scale.
    outTime = g_ElapsedTimeAccum + g_ServerTimeBase;
    return 0;
}

// pub::NextSystemID -- retail 0x7e8c0 (ordinal 346). Retail does not resume Common's
// iterator: it restarts at GetFirstSystem and steps past the system matching InOutId.
SERVER_API bool __cdecl NextSystemID(unsigned int& inOutID) {
    Universe::ISystem const* sys = Universe::GetFirstSystem();
    if (inOutID != 0) {
        while (sys != nullptr) {
            bool const match = (sys->m_NicknameID == inOutID);
            sys = Universe::GetNextSystem();
            if (match)
                break;
        }
    }
    if (sys == nullptr)
        return false;
    inOutID = sys->m_NicknameID;
    return true;
}

// pub::NextBaseID -- retail 0x7e910 (ordinal 345). The NextSystemID walk over bases.
SERVER_API bool __cdecl NextBaseID(unsigned int& inOutID) {
    Universe::IBase const* base = Universe::GetFirstBase();
    if (inOutID != 0) {
        while (base != nullptr) {
            bool const match = (base->m_NicknameID == inOutID);
            base = Universe::GetNextBase();
            if (match)
                break;
        }
    }
    if (base == nullptr)
        return false;
    inOutID = base->m_NicknameID;
    return true;
}

// pub::GetSystemID -- retail 0x7e960 (ordinal 287).
SERVER_API int __cdecl GetSystemID(unsigned int& outID, const char* nickname) {
    if (nickname == nullptr || nickname[0] == '\0')
        return -4;
    unsigned int id = Universe::GetSystemID(nickname);
    if ((id & 0x3fffffff) == 0)
        return -2;
    outID = id;
    return 0;
}

SERVER_API int __cdecl GetSystemGateConnection(const unsigned int& gateID, unsigned int& outConnectedSystemID) {
    // Retail 0x7e9a0.
    unsigned int sysID = Universe::GetGateSystem(gateID);
    outConnectedSystemID = sysID;
    if ((sysID & 0x3fffffff) != 0) {
        return 0;
    }
    return -2;
}

// pub::GetBaseID -- retail 0x7e9d0 (ordinal 153). An unknown base returns -4, not -2.
SERVER_API int __cdecl GetBaseID(unsigned int& outID, const char* nickname) {
    outID = 0;
    if (nickname == nullptr || nickname[0] == '\0')
        return -4;
    unsigned int id = Universe::GetBaseID(nickname);
    if ((id & 0x3fffffff) == 0)
        return -4;
    outID = id;
    return 0;
}

// pub::BuildSystemReader -- retail 0x7ea10 (ordinal 68).
SERVER_API int __cdecl BuildSystemReader(INIReader& reader, const unsigned int& systemID) {
    reader.Close();
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    if (sys == nullptr)
        return -2;
    char path[0x104];
    Universe::GetFilename(path, sys->m_File);
    if (reader.Open(path, false))
        return 0;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: missing System file '%s'",
          "E:\\FL\\Scratch\\Source\\Server\\pubMisc.cpp", 0x2b3, path);
    return -2;
}

// pub::BuildBaseReader -- retail 0x7eab0 (ordinal 66). Unlike BuildSystemReader, no FDUMP
// on a missing file.
SERVER_API int __cdecl BuildBaseReader(INIReader& reader, const unsigned int& baseID) {
    reader.Close();
    Universe::IBase const* base = Universe::GetBase(baseID);
    if (base == nullptr)
        return -2;
    char dataDir[0x104];
    DALib::g_Data->GetFileSysPath(dataDir, 0x104);
    char path[0x104];
    _makepath(path, nullptr, dataDir, base->m_File, nullptr);
    if (reader.Open(path, false))
        return 0;
    return -2;
}

// pub::GetSystemNickname -- retail 0x7eb60 (ordinal 288). Returns the needed size when
// the buffer is too small, 0 on success and on a miss.
SERVER_API unsigned int __cdecl GetSystemNickname(char* outBuffer, unsigned int maxLen, const unsigned int& systemID) {
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    if (sys == nullptr)
        return 0;
    unsigned int needed = (unsigned int)strlen(sys->m_Nickname) + 1;
    if (maxLen < needed)
        return needed;
    memcpy(outBuffer, sys->m_Nickname, needed);
    return 0;
}

// pub::GetBaseNickname -- retail 0x7ebc0 (ordinal 154). As GetSystemNickname.
SERVER_API unsigned int __cdecl GetBaseNickname(char* outBuffer, unsigned int maxLen, const unsigned int& baseID) {
    Universe::IBase const* base = Universe::GetBase(baseID);
    if (base == nullptr)
        return 0;
    unsigned int needed = (unsigned int)strlen(base->m_Nickname) + 1;
    if (needed > maxLen)
        return needed;
    memcpy(outBuffer, base->m_Nickname, needed);
    return 0;
}

// pub::GetBaseStridName -- retail 0x7ec20 (ordinal 156).
SERVER_API int __cdecl GetBaseStridName(unsigned int& outStrid, const unsigned int& baseID) {
    Universe::IBase const* base = Universe::GetBase(baseID);
    if (base) {
        outStrid = base->m_StridName;
        return 0;
    }
    return -2;
}

// pub::GetLocations -- retail 0x7ec50 (ordinal 207). Tries all seven fixed room names;
// the loop does not stop early when the output is full.
SERVER_API int __cdecl GetLocations(const unsigned int& baseID, unsigned int* const outLocations, unsigned int maxCount, unsigned int& outCount) {
    static char const* const roomNames[7] = {
        "Bar", "Deck", "Trader", "Equipment", "Cityscape", "ShipDealer", "Planetside"
    };
    unsigned int count = 0;
    if (BaseDataListGet()->GetBaseData(baseID) == nullptr) {
        outCount = count;
        return 0;
    }
    for (unsigned int index = 0; index < 7; ++index) {
        unsigned int roomID = MakeLocationID(baseID, roomNames[index]);
        if (BaseDataListGet()->GetRoomData(roomID) != nullptr && count < maxCount) {
            outLocations[count] = roomID;
            ++count;
        }
    }
    outCount = count;
    return 0;
}

// pub::GetLocationNickname -- retail 0x7ed10 (ordinal 206). Retail dereferences the room
// (nickname at RoomData+0xc) without a null test.
SERVER_API unsigned int __cdecl GetLocationNickname(char* outBuffer, unsigned int maxLen, const unsigned int& roomID) {
    RoomData* room = BaseDataListGet()->GetRoomData(roomID);
    unsigned int needed = (unsigned int)strlen(room->GetNickname()) + 1;
    if (needed > maxLen)
        return needed;
    memcpy(outBuffer, room->GetNickname(), needed);
    return 0;
}

// pub::GetBases -- retail 0x7ed60 (ordinal 157). Walks every base, leaving Common's base
// iterator exhausted.
SERVER_API int __cdecl GetBases(const unsigned int& systemID, unsigned int* const outBases, unsigned int maxCount, unsigned int& outCount) {
    unsigned int count = 0;
    Universe::IBase const* base = Universe::GetFirstBase();
    while (base != nullptr) {
        if (base->m_SystemID == systemID && count < maxCount) {
            outBases[count] = base->m_NicknameID;
            ++count;
        }
        base = Universe::GetNextBase();
    }
    outCount = count;
    return 0;
}

SERVER_API int __cdecl GetSystem(unsigned int& outSystemID, const unsigned int& baseID) {
    outSystemID = 0;
    Universe::IBase const* base = Universe::GetBase(baseID);
    if (base) {
        outSystemID = base->m_SystemID;
        return 0;
    }
    return -2;
}

} // namespace pub

// Helpers local to this file.
namespace
{
    void TimerListInsertBefore(TimerNode* sentinel, TimerNode* node) {
        node->next = sentinel;
        node->prev = sentinel->prev;
        sentinel->prev->next = node;
        sentinel->prev = node;
    }
} // namespace

// pub::SetTimer's body -- retail 0x06d5ee00: a 0x18-byte node pushed at the END of the
// timer list. Retail checks ONLY Timeout < 0 (-4); neither the Flid nor the allocation is
// checked.
extern "C" int __cdecl Server_ControllerSetTimer(unsigned int flid, unsigned int param1,
                                                 unsigned int param2, float timeout) {
    if (timeout < 0.0f) return -4;
    TimerNode* node = static_cast<TimerNode*>(malloc(sizeof(TimerNode)));
    node->targetController = flid;
    node->param1 = param1;
    node->param2 = param2;
    node->remainingTime = timeout;
    TimerListInsertBefore(&g_TimerListSentinel, node);
    g_TimerCount++;
    return 0;
}

namespace pub {

// pub::SetTimer -- retail 0x06d5ee00. Only Timeout < 0 is rejected (-4); the Flid is not
// validated. A 0x18-byte node goes on the timer list (DAT_06d90468, count DAT_06d9046c).
// Nothing is sent at insert time; message 0x3e goes to that one controller when the tick
// (0x06d5df60) expires the timer.
SERVER_API int __cdecl SetTimer(const unsigned int& flid, const Controller::TimerExpired& timer, float timeout) {
    return Server_ControllerSetTimer(flid, timer.param1, timer.param2, timeout);
}

SERVER_API unsigned int __cdecl GetNicknameID(const char* nickname) {
    return CreateID(nickname);
}

SERVER_API unsigned short __cdecl MakeID(const char* nickname) {
    return ::MakeID(nickname);
}

// ===========================================================================
// pub::Audio exports
// ===========================================================================

namespace Audio {

// pub::Audio::SetMusic -- retail 0x06d5eec0. No validation; IClient slot 122 (+0x1e8) with
// the Tryptich unpacked field by field (the byte at +0x10 zero-extended).
SERVER_API int __cdecl SetMusic(unsigned int playerID, const Tryptich& track) {
    // Field14 holds the fade's float bits (retail pushes the dword; the sender FLDs it).
    float fade = 0.0f;
    memcpy(&fade, &track.fadeBits, sizeof(fade));
    g_ClientInterface->SendServerSetMusic(playerID, track.spaceMusic, track.dangerMusic, track.battleMusic,
                                           track.overrideMusic, track.playOnce != 0, fade);
    return 0;
}

// pub::Audio::CancelMusic -- retail 0x06d5ef00. IClient slot 123 (+0x1ec).
SERVER_API int __cdecl CancelMusic(unsigned int playerID) {
    g_ClientInterface->SendServerCancelMusic(playerID);
    return 0;
}

// pub::Audio::PlaySoundEffect -- retail 0x06d5ef20. IClient slot 124 (+0x1f0).
SERVER_API int __cdecl PlaySoundEffect(unsigned int playerID, unsigned int soundID) {
    g_ClientInterface->SendServerPlaySoundEffect(playerID, soundID);
    return 0;
}

} // namespace Audio

// pub::DebugPrint -- retail 0x7ef40 (ordinal 94). Other levels print nothing.
SERVER_API void __cdecl DebugPrint(const char* msg, int level) {
    if (level == 1) {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: pub: %s",
              "E:\\FL\\Scratch\\Source\\Server\\pubMisc.cpp", 0x3c5, msg);
    } else if (level == 2) {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: pub: %s",
              "E:\\FL\\Scratch\\Source\\Server\\pubMisc.cpp", 0x3c6, msg);
    }
}

// pub::Save -- retail 0x7efa0 (ordinal 397). Single player only. SaveType 1 is the
// autosave (FUN_06d4c430); anything else goes to the mission save (FUN_06d4c600) with
// SaveType itself as the descrip_strid. The slot is not validated. Always returns 0.
SERVER_API int __cdecl Save(unsigned int playerID, unsigned int saveType) {
    if (!::SinglePlayer())
        return 0;
    PlayerData& slot = g_Players[playerID];
    if (saveType == 1)
        slot.AutoSave();
    else
        slot.MissionSave(saveType);
    return 0;
}

// pub::GetNavMapScale -- retail 0x7f000 (ordinal 226). m_NavMapScale is ISystem+0x50.
SERVER_API int __cdecl GetNavMapScale(unsigned int systemID, float& outScale) {
    outScale = 0.0f;
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    if (sys == nullptr)
        return -1;
    outScale = sys->m_NavMapScale;
    return 0;
}

} // namespace pub
