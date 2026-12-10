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
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "ReadFile/ReadFile.h"
#include "RPC/IClient.h"
#include "Common/AsteroidSystem.h"
#include "ServerInternal.h"
#include <windows.h>
#include <new>
#include <cstring>
#include <cstdlib>
#include "Server/IServerImpl.h"
#include "Common/INIReader.h"
#include "Server/Controller.h"

// Variables local to this file.
namespace
{
    unsigned int g_TimerCount = 0;
} // namespace

// A node of the controller timer list.
struct TimerNode {
    TimerNode* Prev;
    TimerNode* Next;
    unsigned int TargetController; // target controller flid
    // TimerID and UserData are pub::Controller::TimerExpired's two dwords, copied by
    // pub::SetTimer and handed back to the controller as the message payload when the timer
    // fires.
    unsigned int TimerID;
    unsigned int UserData;
    float RemainingTime;          // countdown
};

// Variables local to this file.
namespace
{
    // The timer list Server_TimerFiring walks.
    TimerNode g_TimerListSentinel = { &g_TimerListSentinel, &g_TimerListSentinel, 0, 0, 0, 0.0f };
} // namespace

// The timer list's destructor at exit. The original's head is a heap node that is freed
// and nulled; here the head is the static sentinel, relinked to itself instead.
// Retail: 0x06d5df00
struct TimerListTeardown {
    ~TimerListTeardown() {
        TimerNode* cur = g_TimerListSentinel.Next;
        while (cur != &g_TimerListSentinel) {
            TimerNode* node = cur;
            cur = cur->Next;
            node->Prev->Next = node->Next;
            node->Next->Prev = node->Prev;
            free(node);
            g_TimerCount--;
        }
        g_TimerListSentinel.Prev = &g_TimerListSentinel;
        g_TimerListSentinel.Next = &g_TimerListSentinel;
        g_TimerCount = 0;
    }
};

// Helpers local to this file.
namespace
{
    TimerListTeardown g_TimerListTeardown;

    void TimerListRemove(TimerNode* node) {
        node->Prev->Next = node->Next;
        node->Next->Prev = node->Prev;
        node->Prev = node;
        node->Next = node;
    }
} // namespace

// Timer firing.
// Retail: 0x06d5df60
void Server_TimerFiring(float dt) {
    TimerNode* expired[128];
    unsigned int expiredCount = 0;

    // Every timer loses dt; while fewer than 0x80 are collected, one whose remaining time
    // is below 0.0 is collected.
    TimerNode* cur = g_TimerListSentinel.Next;
    while (cur != &g_TimerListSentinel) {
        cur->RemainingTime -= dt;
        if (expiredCount < 128 && cur->RemainingTime < 0.0f) {
            expired[expiredCount] = cur;
            expiredCount++;
            // Filling the 128th entry warns once (the message text says 64).
            if (expiredCount == 128) {
                FixedString<256> text;
                text.Clear();
                Server_FormatTString256(&text,
                    "%x timers are trying to fire on the same frame.  Only 64 will fire now.  "
                    "The next ones will fire on the next frame.",
                    g_TimerCount);
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
                      "E:\\FL\\Scratch\\Source\\Server\\pubMisc.cpp", 0x3c, text.Data);
            }
        }
        cur = cur->Next;
    }

    for (unsigned int i = 0; i < expiredCount; i++) {
        TimerNode* timer = expired[i];
        // Delivered to the timer's own controller, not broadcast.
        Server_ControllerDispatch(timer->TargetController, pub::Controller::Message::TIMER_EXPIRED,
                                  &timer->TimerID);
        TimerListRemove(timer);
        g_TimerCount--;
        free(timer);
    }
}

// ===========================================================================
// pub global functions
// ===========================================================================

namespace pub {

// GetMsgIDPrefix comes from the good's CCommReferrable part; an empty prefix still
// returns 0.
// Retail: 0x06d5e050
SERVER_API int __cdecl TranslateGoodToMsgIDPrefix(unsigned int goodID,
                                                   FixedString<64>& outPrefix)
{
    CGoodInfo const* info = GoodList::FindByID(goodID);
    if (info == nullptr)
        return -4;

    outPrefix = info->GetMsgIDPrefix().Data;
    return 0;
}

// As the good version, on the ship's CCommReferrable part.
// Retail: 0x06d5e0d0
SERVER_API int __cdecl TranslateShipToMsgIDPrefix(unsigned int shipArchID,
                                                   FixedString<64>& outPrefix)
{
    Archetype::CShipArchetype* shipArch = Archetype::GetShip(shipArchID);
    if (shipArch == nullptr)
        return -4;

    outPrefix = shipArch->GetMsgIDPrefix().Data;
    return 0;
}

// GetMsgIDPrefix comes from the system's CCommReferrable part; an empty prefix still
// returns 0.
// Retail: 0x06d5e160
SERVER_API int __cdecl TranslateSystemToMsgIDPrefix(unsigned int systemID, FixedString<64>& outPrefix) {
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    if (sys == nullptr) {
        return -4;
    }
    outPrefix = sys->GetMsgIDPrefix().Data;
    return 0;
}

// Retail: 0x06d5e1e0
SERVER_API bool __cdecl SinglePlayer() {
    return ::SinglePlayer();
}

// ===========================================================================
// pub:: archetype utility functions
// ===========================================================================

// Retail: 0x06d5e1f0
SERVER_API int __cdecl GetFullHealth(const unsigned int& objID, unsigned int& outHealth) {
    int result = -4;
    if ((objID & FLIDMaker::ID_VALUE_MASK) == 0)
        return result;
    Archetype::CShipArchetype* shipArch = Archetype::GetShip(objID);
    if (shipArch != nullptr) {
        // Truncated to 64 bits; the low dword is stored.
        outHealth = (unsigned int)(long long)shipArch->HitPts;
        return 0;
    }
    result = -2;
    return result;
}

// IDsName is read without a null test on the archetype.
// Retail: 0x06d5e230
SERVER_API int __cdecl GetShipArchSTRID(const unsigned int& objID, unsigned int& outStrid) {
    if ((objID & FLIDMaker::ID_VALUE_MASK) == 0)
        return -4;
    Archetype::CShipArchetype* shipArch = Archetype::GetShip(objID);
    unsigned int stridValue = (unsigned int)shipArch->IDsName;
    outStrid = stridValue;
    // 0 for a valid strid, -2 otherwise.
    return (-(int)((stridValue & FLIDMaker::ID_VALUE_MASK) != 0) & 2) - 2;
}

// ===========================================================================
// pub:: utility batch 2
// ===========================================================================

// 0 found, -2 load failed, -3 hardpoint not found. GetShip is not null-tested. The engine
// index starts as the archetype id, not -1, as in the original.
// Retail: 0x06d5e270
SERVER_API int __cdecl FindHardpoint(char const* name, unsigned int shipArchID,
                                     Vector& outPos, Matrix& outRot)
{
    Archetype::CShipArchetype* shipArch = Archetype::GetShip(shipArchID);
    char const* daPath = shipArch->DAArchetype.Value;
    long engineIndex = (long)shipArchID;
    bool loaded = Archetype::LoadMesh(daPath, &engineIndex, nullptr);
    if (!loaded)
        return -2;

    bool found = HardpointPositionLocal(engineIndex, name, &outPos, &outRot);
    // IEngine::ReleaseHandle straight on DALib::g_Engine, no null check.
    DALib::g_Engine->ReleaseHandle(engineIndex);
    return found ? 0 : -3;
}

// Retail: 0x06d5e2e0
SERVER_API int __cdecl GetShipID(unsigned int& outShipID, char const* shipName)
{
    if (shipName == nullptr || shipName[0] == '\0')
        return -4;

    unsigned int nicknameID = CreateID(shipName);
    IDString name;
    name.ID = nicknameID;
    unsigned int shipID = Archetype::GetShipID(name);
    outShipID = shipID;
    if ((shipID & FLIDMaker::ID_VALUE_MASK) != 0)
        return 0;
    return -2;
}

// Retail: 0x06d5e330
SERVER_API int __cdecl GetType(const unsigned int& objID, unsigned int& outType) {
    int result = -4;
    if ((objID & FLIDMaker::ID_VALUE_MASK) == 0)
        return result;
    Archetype::CShipArchetype* shipArch = Archetype::GetShip(objID);
    if (shipArch != nullptr) {
        outType = shipArch->ObjectType;
        return 0;
    }
    result = -2;
    return result;
}

// GetType over Archetype::GetSolar.
// Retail: 0x06d5e370
SERVER_API int __cdecl GetSolarType(const unsigned int& objID, unsigned int& outType) {
    int result = -4;
    if ((objID & FLIDMaker::ID_VALUE_MASK) == 0)
        return result;
    Archetype::CSolarArchetype* solarArch = Archetype::GetSolar(objID);
    if (solarArch != nullptr) {
        outType = solarArch->ObjectType;
        return 0;
    }
    result = -2;
    return result;
}

// GetFullHealth over solars.
// Retail: 0x06d5e3b0
SERVER_API int __cdecl GetMaxHitPoints(const unsigned int& objID, int& outHP) {
    int result = -4;
    if ((objID & FLIDMaker::ID_VALUE_MASK) == 0)
        return result;
    Archetype::CSolarArchetype* solarArch = Archetype::GetSolar(objID);
    if (solarArch != nullptr) {
        // Truncated to 64 bits, low dword stored.
        outHP = (int)(long long)solarArch->HitPts;
        return 0;
    }
    result = -2;
    return result;
}

// Retail: 0x06d5e3f0
SERVER_API int __cdecl GetGoodProperties(const unsigned int& goodID, float& outVolume, float& outMass) {
    int result = -4;
    if ((goodID & FLIDMaker::ID_VALUE_MASK) == 0)
        return result;
    unsigned int archID = Good2Arch(goodID);
    Archetype::CEquipmentArchetype* equip = Archetype::GetEquipment(archID);
    if (equip != nullptr) {
        outVolume = equip->Volume;
        outMass = equip->Mass;
        return 0;
    }
    result = -2;
    return result;
}

// Retail: 0x06d5e440
SERVER_API int __cdecl IsCommodity(const unsigned int& goodID, bool& outCommodity) {
    CGoodInfo const* info = GoodList::FindByID(goodID);
    if (info == nullptr)
        return -4;
    outCommodity = (info->Category == GOOD_CATEGORY_COMMODITY);
    return 0;
}

// HoldSize is truncated to an integer.
// Retail: 0x06d5e480
SERVER_API int __cdecl GetCargoHoldSize(const unsigned int& shipArchID, unsigned int& outSize) {
    outSize = 0;
    if ((shipArchID & FLIDMaker::ID_VALUE_MASK) == 0)
        return -4;
    Archetype::CShipArchetype* shipArch = Archetype::GetShip(shipArchID);
    if (shipArch == nullptr)
        return -2;
    outSize = (unsigned int)(long long)shipArch->HoldSize;
    return 0;
}

// As in the original, it rejects an output buffer whose first byte is already 0, and
// strncpy adds no forced terminator.
// Retail: 0x06d5e4d0
SERVER_API int __cdecl GetLoadoutName(const unsigned int& loadoutID, char* outBuffer, int maxLen) {
    if (outBuffer == nullptr || outBuffer[0] == '\0')
        return -2;
    Loadout::Map const* loadoutMap = Loadout::Get(loadoutID);
    if (loadoutMap == nullptr)
        return -2;
    IDString name;
    name.ID = loadoutMap->NicknameID;
    char const* str = name.GetString();
    if (str == nullptr)
        return -2;
    strncpy(outBuffer, str, (size_t)maxLen);
    return 0;
}

// Retail: 0x06d5e520
SERVER_API int __cdecl GetLoadoutID(unsigned int& outID, const char* nickname) {
    if (nickname == nullptr || nickname[0] == '\0')
        return -4;
    unsigned int id = Loadout::GetID(nickname);
    if (id == 0)
        return -2;
    outID = id;
    return 0;
}

// An inlined vector<EquipDesc> assign. The original's self-assignment test is left out:
// Map::Items is a std::vector owned by Common, so it cannot alias outLoadout.
// Retail: 0x06d5e560
SERVER_API int __cdecl GetLoadout(EquipDescVector& outLoadout, const unsigned int& loadoutID) {
    if (loadoutID == 0) {
        return -4;
    }
    Loadout::Map const* loadoutMap = Loadout::Get(loadoutID);
    if (loadoutMap == nullptr) {
        return -2;
    }
    EquipDesc* srcBegin = const_cast<EquipDesc*>(loadoutMap->Items.data());
    unsigned int srcCount = (unsigned int)loadoutMap->Items.size();
    EquipDesc* dstBegin = outLoadout.begin();
    unsigned int dstSize = 0;
    unsigned int dstCap = 0;
    if (dstBegin != nullptr) {
        dstSize = (unsigned int)(outLoadout.End - dstBegin);
        dstCap = (unsigned int)(outLoadout.Cap - dstBegin);
    }
    if (srcCount <= dstSize) {
        for (unsigned int i = 0; i < srcCount; i++) {
            dstBegin[i] = srcBegin[i];
        }
        if (srcCount > 0) {
            outLoadout.End = dstBegin + srcCount;
        } else {
            outLoadout.End = dstBegin;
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
        outLoadout.End = dstBegin + srcCount;
        return 0;
    }
    // Reallocate: operator delete on the old Begin without a null test, then a fresh block
    // with End = Cap. ::operator new/delete pair with ~EquipDescVector.
    ::operator delete(dstBegin);
    EquipDesc* newBuf = static_cast<EquipDesc*>(::operator new(srcCount * sizeof(EquipDesc)));
    outLoadout.Begin = newBuf;
    for (unsigned int i = 0; i < srcCount; i++) {
        new (&newBuf[i]) EquipDesc(srcBegin[i]);
    }
    outLoadout.End = newBuf + srcCount;
    outLoadout.Cap = newBuf + srcCount;
    return 0;
}

// Retail: 0x06d5e740
SERVER_API int __cdecl GetEquipmentID(unsigned int& outID, const char* nickname) {
    if (nickname == nullptr || nickname[0] == '\0')
        return -4;
    IDString name;
    name.ID = CreateID(nickname);
    unsigned int id = Archetype::GetEquipmentID(name);
    outID = id;
    return (id & FLIDMaker::ID_VALUE_MASK) != 0 ? 0 : -2;
}

// Retail: 0x06d5e790
SERVER_API int __cdecl GetGoodID(unsigned int& outID, const char* nickname) {
    if (nickname == nullptr || nickname[0] == '\0')
        return -4;
    CGoodInfo const* info = GoodList::FindByNickname(nickname);
    if (info == nullptr)
        return -2;
    unsigned int id = info->ID;
    outID = id;
    return (id & FLIDMaker::ID_VALUE_MASK) != 0 ? 0 : -2;
}

// The zero test is unmasked.
// Retail: 0x06d5e7d0
SERVER_API int __cdecl TranslateArchToGood(const unsigned int& archID, unsigned int& outGoodID) {
    if (archID == 0)
        return -4;
    unsigned int goodID = Arch2Good(archID);
    outGoodID = goodID;
    return (goodID & FLIDMaker::ID_VALUE_MASK) != 0 ? 0 : -2;
}

// Retail: 0x06d5e800
SERVER_API int __cdecl GetVoiceID(unsigned int& outID, const char* nickname) {
    if (nickname == nullptr || nickname[0] == '\0')
        return -4;
    outID = CreateID(nickname);
    return 0;
}

// outID is written on a miss too.
// Retail: 0x06d5e830
SERVER_API int __cdecl GetCostumeID(int& outID, const char* nickname) {
    if (nickname == nullptr || nickname[0] == '\0')
        return -4;
    CostumeEntry const* found = GetCostumeDescriptions()->FindCostume(nickname);
    int id = 0;
    if (found != nullptr)
        id = (int)found->ID;
    outID = id;
    return (id != 0) ? 0 : -2;
}

// Retail: 0x06d5e880
SERVER_API IFileSystem* __cdecl GetDataPath() {
    return DALib::g_DataFileSystem;
}

// Retail: 0x06d5e890
SERVER_API int __cdecl GetTime(double& outTime) {
    outTime = (g_ElapsedTimeAccum + g_ServerTimeBase) * g_DaysPerSecond;
    return 0;
}

// Retail: 0x06d5e8b0
SERVER_API int __cdecl GetRwTime(double& outTime) {
    // Raw seconds, no g_DaysPerSecond scale.
    outTime = g_ElapsedTimeAccum + g_ServerTimeBase;
    return 0;
}

// It does not resume Common's iterator: it restarts at GetFirstSystem and steps past the
// system matching inOutID.
// Retail: 0x06d5e8c0
SERVER_API bool __cdecl NextSystemID(unsigned int& inOutID) {
    Universe::ISystem const* sys = Universe::GetFirstSystem();
    if (inOutID != 0) {
        while (sys != nullptr) {
            bool const match = (sys->NicknameID == inOutID);
            sys = Universe::GetNextSystem();
            if (match)
                break;
        }
    }
    if (sys == nullptr)
        return false;
    inOutID = sys->NicknameID;
    return true;
}

// The NextSystemID walk over bases.
// Retail: 0x06d5e910
SERVER_API bool __cdecl NextBaseID(unsigned int& inOutID) {
    Universe::IBase const* base = Universe::GetFirstBase();
    if (inOutID != 0) {
        while (base != nullptr) {
            bool const match = (base->NicknameID == inOutID);
            base = Universe::GetNextBase();
            if (match)
                break;
        }
    }
    if (base == nullptr)
        return false;
    inOutID = base->NicknameID;
    return true;
}

// Retail: 0x06d5e960
SERVER_API int __cdecl GetSystemID(unsigned int& outID, const char* nickname) {
    if (nickname == nullptr || nickname[0] == '\0')
        return -4;
    unsigned int id = Universe::GetSystemID(nickname);
    if ((id & FLIDMaker::ID_VALUE_MASK) == 0)
        return -2;
    outID = id;
    return 0;
}

SERVER_API int __cdecl GetSystemGateConnection(const unsigned int& gateID, unsigned int& outConnectedSystemID) {
    unsigned int sysID = Universe::GetGateSystem(gateID);
    outConnectedSystemID = sysID;
    if ((sysID & FLIDMaker::ID_VALUE_MASK) != 0) {
        return 0;
    }
    return -2;
}

// An unknown base returns -4, not -2.
// Retail: 0x06d5e9d0
SERVER_API int __cdecl GetBaseID(unsigned int& outID, const char* nickname) {
    outID = 0;
    if (nickname == nullptr || nickname[0] == '\0')
        return -4;
    unsigned int id = Universe::GetBaseID(nickname);
    if ((id & FLIDMaker::ID_VALUE_MASK) == 0)
        return -4;
    outID = id;
    return 0;
}

// Retail: 0x06d5ea10
SERVER_API int __cdecl BuildSystemReader(INIReader& reader, const unsigned int& systemID) {
    reader.Close();
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    if (sys == nullptr)
        return -2;
    char path[0x104];
    Universe::GetFilename(path, sys->File.Value);
    if (reader.Open(path, false))
        return 0;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: missing System file '%s'",
          "E:\\FL\\Scratch\\Source\\Server\\pubMisc.cpp", 0x2b3, path);
    return -2;
}

// Unlike BuildSystemReader, no FDUMP on a missing file.
// Retail: 0x06d5eab0
SERVER_API int __cdecl BuildBaseReader(INIReader& reader, const unsigned int& baseID) {
    reader.Close();
    Universe::IBase const* base = Universe::GetBase(baseID);
    if (base == nullptr)
        return -2;
    char dataDir[0x104];
    DALib::g_DataFileSystem->GetFileSysPath(dataDir, 0x104);
    char path[0x104];
    _makepath(path, nullptr, dataDir, base->File.Value, nullptr);
    if (reader.Open(path, false))
        return 0;
    return -2;
}

// Returns the needed size when the buffer is too small, 0 on success and on a miss.
// Retail: 0x06d5eb60
SERVER_API unsigned int __cdecl GetSystemNickname(char* outBuffer, unsigned int maxLen, const unsigned int& systemID) {
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    if (sys == nullptr)
        return 0;
    unsigned int needed = (unsigned int)strlen(sys->Nickname.Value) + 1;
    if (maxLen < needed)
        return needed;
    memcpy(outBuffer, sys->Nickname.Value, needed);
    return 0;
}

// As GetSystemNickname.
// Retail: 0x06d5ebc0
SERVER_API unsigned int __cdecl GetBaseNickname(char* outBuffer, unsigned int maxLen, const unsigned int& baseID) {
    Universe::IBase const* base = Universe::GetBase(baseID);
    if (base == nullptr)
        return 0;
    unsigned int needed = (unsigned int)strlen(base->Nickname.Value) + 1;
    if (needed > maxLen)
        return needed;
    memcpy(outBuffer, base->Nickname.Value, needed);
    return 0;
}

// Retail: 0x06d5ec20
SERVER_API int __cdecl GetBaseStridName(unsigned int& outStrid, const unsigned int& baseID) {
    Universe::IBase const* base = Universe::GetBase(baseID);
    if (base) {
        outStrid = base->StridName;
        return 0;
    }
    return -2;
}

// Tries all seven fixed room names; the loop does not stop early when the output is full.
// Retail: 0x06d5ec50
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

// The room is dereferenced without a null test.
// Retail: 0x06d5ed10
SERVER_API unsigned int __cdecl GetLocationNickname(char* outBuffer, unsigned int maxLen, const unsigned int& roomID) {
    RoomData* room = BaseDataListGet()->GetRoomData(roomID);
    unsigned int needed = (unsigned int)strlen(room->Nickname) + 1;
    if (needed > maxLen)
        return needed;
    memcpy(outBuffer, room->Nickname, needed);
    return 0;
}

// Walks every base, leaving Common's base iterator exhausted.
// Retail: 0x06d5ed60
SERVER_API int __cdecl GetBases(const unsigned int& systemID, unsigned int* const outBases, unsigned int maxCount, unsigned int& outCount) {
    unsigned int count = 0;
    Universe::IBase const* base = Universe::GetFirstBase();
    while (base != nullptr) {
        if (base->SystemID == systemID && count < maxCount) {
            outBases[count] = base->NicknameID;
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
        outSystemID = base->SystemID;
        return 0;
    }
    return -2;
}

} // namespace pub

// Helpers local to this file.
namespace
{
    void TimerListInsertBefore(TimerNode* sentinel, TimerNode* node) {
        node->Next = sentinel;
        node->Prev = sentinel->Prev;
        sentinel->Prev->Next = node;
        sentinel->Prev = node;
    }
} // namespace

// pub::SetTimer's body: a node pushed at the END of the timer list. Only timeout < 0 is
// checked (-4); neither the flid nor the allocation is.
extern "C" int __cdecl Server_ControllerSetTimer(unsigned int flid, unsigned int timerID,
                                                 unsigned int userData, float timeout) {
    if (timeout < 0.0f) return -4;
    TimerNode* node = static_cast<TimerNode*>(malloc(sizeof(TimerNode)));
    node->TargetController = flid;
    node->TimerID = timerID;
    node->UserData = userData;
    node->RemainingTime = timeout;
    TimerListInsertBefore(&g_TimerListSentinel, node);
    g_TimerCount++;
    return 0;
}

namespace pub {

// Only timeout < 0 is rejected (-4); the flid is not validated. A node goes on the timer
// list. Nothing is sent at insert time; TIMER_EXPIRED goes to that one controller when
// Server_TimerFiring expires the timer.
// Retail: 0x06d5ee00
SERVER_API int __cdecl SetTimer(const unsigned int& flid, const Controller::TimerExpired& timer, float timeout) {
    return Server_ControllerSetTimer(flid, timer.TimerID, timer.UserData, timeout);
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

// No validation; SendServerSetMusic with the Tryptich unpacked field by field.
// Retail: 0x06d5eec0
SERVER_API int __cdecl SetMusic(unsigned int playerID, const Tryptich& track) {
    // FadeBits holds the fade's float bits.
    float fade = 0.0f;
    memcpy(&fade, &track.FadeBits, sizeof(fade));
    g_ClientInterface->SendServerSetMusic(playerID, track.SpaceMusic, track.DangerMusic, track.BattleMusic,
                                           track.OverrideMusic, track.PlayOnce != 0, fade);
    return 0;
}

// Retail: 0x06d5ef00
SERVER_API int __cdecl CancelMusic(unsigned int playerID) {
    g_ClientInterface->SendServerCancelMusic(playerID);
    return 0;
}

// Retail: 0x06d5ef20
SERVER_API int __cdecl PlaySoundEffect(unsigned int playerID, unsigned int soundID) {
    g_ClientInterface->SendServerPlaySoundEffect(playerID, soundID);
    return 0;
}

} // namespace Audio

// Other levels print nothing.
// Retail: 0x06d5ef40
SERVER_API void __cdecl DebugPrint(const char* msg, int level) {
    if (level == 1) {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: pub: %s",
              "E:\\FL\\Scratch\\Source\\Server\\pubMisc.cpp", 0x3c5, msg);
    } else if (level == 2) {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: pub: %s",
              "E:\\FL\\Scratch\\Source\\Server\\pubMisc.cpp", 0x3c6, msg);
    }
}

// Single player only. saveType 1 is the autosave (PlayerData::AutoSave); anything else
// goes to PlayerData::MissionSave with saveType itself as the descrip_strid. The slot is
// not validated. Always returns 0.
// Retail: 0x06d5efa0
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

// Retail: 0x06d5f000
SERVER_API int __cdecl GetNavMapScale(unsigned int systemID, float& outScale) {
    outScale = 0.0f;
    Universe::ISystem const* sys = Universe::GetSystem(systemID);
    if (sys == nullptr)
        return -1;
    outScale = sys->NavMapScale;
    return 0;
}

} // namespace pub
