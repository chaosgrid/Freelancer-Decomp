// The pub::Reputation exports and the vibe-id allocator they use: allocating and freeing a vibe,
// affiliation, reputation and attitude between vibes and groups, group names and enumeration.
//
// Retail: Server.dll, namespace pub::Reputation.

#include "Server/Pub.h"
#include "Server/PlayerDB.h"
#include "Common/PathfindManager.h"
#include "Common/FLIDMaker.h"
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
#include <stdexcept>
#include <vector>
#include <list>
#include <cwchar>

namespace GlobalReputation = ::Reputation;

// ===========================================================================
// pub::Reputation exports
// ===========================================================================

// Variables local to this file.
namespace
{
    // The vibe ID bitmap (0x1000 bits, a std::bitset in the original) and the last
    // allocated index.
    unsigned int g_VibeBitmap[128] = {};
    unsigned int g_VibeBitmapHint = 0;
} // namespace

// Callers: PlayerData::ApplySavedCharacter (CharacterFile.cpp) and pub::Reputation below.
// Scans from hint + 1; the wrap to 0 skips the hint test, and arriving back at the hint
// fails whatever its bit says (the hint slot itself is never tried). Failure writes
// 0xffffffff.
// Retail: 0x06d45b60
void Server_VibeID_Alloc(unsigned int* outID)
{
    unsigned int index = g_VibeBitmapHint + 1;
    bool firstLap = true;
    if (index >= 0x1000)
        index = 0;
    for (;;) {
        unsigned int const mask = 1u << (index & 0x1f);
        bool const taken = (g_VibeBitmap[index >> 5] & mask) != 0;
        if (!firstLap)
            break;
        if (!taken) {
            g_VibeBitmap[index >> 5] |= mask;
            g_VibeBitmapHint = index;
            *outID = index;
            return;
        }
        ++index;
        if (index >= 0x1000)
            index = 0;
        else if (index == g_VibeBitmapHint)
            firstLap = false;
    }
    *outID = 0xFFFFFFFF;
}

// Helpers local to this file.
namespace
{
    // Only caller pub::Reputation::Free. An id >= 0x1000 throws std::out_of_range, as in
    // the original.
    // Retail: 0x06d45c20
    void Server_VibeID_Free(unsigned int const* id)
    {
        unsigned int const index = *id;
        if (index >= 0x1000)
            throw std::out_of_range("invalid bitset<N> position");
        g_VibeBitmap[index >> 5] &= ~(1u << (index & 0x1f));
    }
} // namespace

namespace pub {

// Called by pub::Reputation's Alloc, SetAffiliation, SetReputation, SetAttitude and the
// group-pair SetReputation. Both branches send FLPACKET_SERVER_SETREPUTATION with a
// ServerSetReputationInfo (IClientArgs.h).
// SP: Vibe::Get fills the record and it goes to every active player.
// MP: only to sessionID itself (not the slot's client id), with AttitudeTowards the
// player's vibe.
// The original leaves a few fields as stack residue (one in SP, two in MP, which rpclocal
// serializes); here they start at zero.
// Retail: 0x06d5f130
static void Server_NotifyRepChange(int const* vibeHandle, unsigned int sessionID)
{
    if (SinglePlayer()) {
        ServerSetReputationInfo info;
        info.Attitude = 0.0f;               // the original leaves it unset
        info.Affiliation = 0;
        info.Rank = 0;
        info.Relations = nullptr;
        info.RelationCount = 0;
        info.Pad_0x15[0] = 0;
        info.Pad_0x15[1] = 0;
        info.Pad_0x15[2] = 0;
        info.DisplayName[0] = L'\0';
        info.VibeHandle = *vibeHandle;
        info.Relations = static_cast< ::Reputation::Relation*>(
            ::operator new(GlobalReputation::GroupCount() * 8));
        wchar_t const* vibeName = nullptr;
        GlobalReputation::Vibe::Get(info.VibeHandle, info.Affiliation, info.Rank,
                                    info.RelationCount, info.Relations, info.NameA,
                                    info.NameB, vibeName);
        if (vibeName != nullptr) {
            wcscpy(info.DisplayName, vibeName);                         // unbounded, as in the original
        } else {
            info.DisplayName[0] = L'\0';
        }
        for (PlayerData* active = g_Players.TraverseActive(nullptr); active != nullptr;
             active = g_Players.TraverseActive(active)) {
            g_ClientInterface->SendServerSetReputation(active->ClientID, info);
        }
        ::operator delete(info.Relations);
        return;
    }

    if (sessionID == 0 || (sessionID - 1) >= PlayerDB_GetMaxPlayers()) return;
    if (g_Players[sessionID].ClientID == 0) return;

    ServerSetReputationInfo info;
    info.Affiliation = 0;                    // the original leaves it unset
    info.Rank = 0;
    info.Relations = nullptr;
    info.RelationCount = 0;
    info.Pad_0x15[0] = 0;
    info.Pad_0x15[1] = 0;
    info.Pad_0x15[2] = 0;
    info.DisplayName[0] = L'\0';
    info.VibeHandle = *vibeHandle;
    int const playerVibe = g_Players[sessionID].RepVibe;
    info.Attitude = 0.0f;
    GlobalReputation::Vibe::AttitudeTowards(info.VibeHandle, playerVibe,
                                            info.Attitude);
    g_ClientInterface->SendServerSetReputation(sessionID, info);
}

namespace Reputation {

// Server_VibeID_Alloc, Vibe::Alloc, Vibe::SetName, Server_NotifyRepChange.
// Retail: 0x06d5f0f0
SERVER_API int __cdecl Alloc(int& vibeHandle, const FmtStr& nameFmtstr, const FmtStr& nicknameFmtstr) {
    unsigned int vibeID = (unsigned int)vibeHandle;
    Server_VibeID_Alloc(&vibeID);
    vibeHandle = (int)vibeID;
    // A non-zero Vibe::Alloc result skips SetName and the notify.
    int result = GlobalReputation::Vibe::Alloc(vibeHandle);
    if (result != 0)
        return result;
    GlobalReputation::Vibe::SetName(vibeHandle, nameFmtstr, nicknameFmtstr, nullptr);
    int vibeTmp = vibeHandle;
    Server_NotifyRepChange(&vibeTmp, 0);
    return result;
}

// No guard: Vibe::Free, then the bitmap bit is cleared through the same reference
// (Server_VibeID_Free throws for >= 0x1000).
// Retail: 0x06d5f3e0
SERVER_API int __cdecl Free(const int& vibeHandle) {
    int result = GlobalReputation::Vibe::Free(vibeHandle);
    Server_VibeID_Free(reinterpret_cast<unsigned int const*>(&vibeHandle));
    return result;
}

// 0xFFFFFFFF on failure.
// Retail: 0x06d5f400
SERVER_API int __cdecl GetAffiliation(const int& vibeHandle, unsigned int& outAffiliation) {
    int result = GlobalReputation::Vibe::GetAffiliation(vibeHandle, outAffiliation, true);
    if (result == 0) return 0;
    outAffiliation = 0xFFFFFFFF;
    return -2;
}

// No guard.
// Retail: 0x06d5f430
SERVER_API int __cdecl SetAffiliation(const int& vibeHandle, const unsigned int& affiliation) {
    int result = GlobalReputation::Vibe::SetAffiliation(vibeHandle, affiliation, false);
    if (result == 0) {
        Server_NotifyRepChange(&vibeHandle, 0);
        return 0;
    }
    return -2;
}

// The vibe overload.
// Retail: 0x06d5f470
SERVER_API int __cdecl SetReputation(const int& vibeHandle, const unsigned int& groupID, float value) {
    int result = GlobalReputation::Vibe::SetGroupFeelingsTowards(vibeHandle, groupID, value);
    if (result != 0)
        return -2;
    int vibeTmp = vibeHandle;
    Server_NotifyRepChange(&vibeTmp, 0);
    return 0;
}

// The vibe overload.
// Retail: 0x06d5f4b0
SERVER_API int __cdecl GetReputation(const int& vibeHandle, const unsigned int& groupID, float& outValue) {
    outValue = 0.0f;
    int result = GlobalReputation::Vibe::GetGroupFeelingsTowards(vibeHandle, groupID, outValue);
    if (result == 0) return 0;
    return -2;
}

// Retail: 0x06d5f4e0
SERVER_API int __cdecl GetAttitude(const int& vibe1, const int& vibe2, float& outAttitude) {
    outAttitude = 0.0f;
    int result = GlobalReputation::Vibe::AttitudeTowards(vibe1, vibe2, outAttitude);
    if (result == 0) return 0;
    if (result == -1) return -2;
    if (result == -2) return -3;
    // Any other result is Common's -3 (the second vibe is unknown), returned as is. The
    // original returns the address of outAttitude here.
    return result;
}

// Outside SP, the target vibe's client session is notified.
// Retail: 0x06d5f520
SERVER_API int __cdecl SetAttitude(const int& vibe1, const int& vibe2, float attitude) {
    int result = GlobalReputation::Vibe::AdjustAttitude(vibe1, vibe2, attitude);
    if (result == 0) {
        if (SinglePlayer())
            return 0;
        unsigned int clientID = GlobalReputation::Vibe::GetClientID(vibe2);
        if (clientID != 0) {
            int vibeTmp = vibe1;
            Server_NotifyRepChange(&vibeTmp, clientID);
        }
        return 0;
    }
    if (result == -1) return -2;
    if (result == -2) return -3;
    // Any other result is Common's -3 (the second vibe is unknown), returned as is. The
    // original returns the raw bits of attitude here (0 for 0.0f).
    return result;
}

// No guard. The rank is converted as an unsigned value.
// Retail: 0x06d5f590
SERVER_API int __cdecl GetRank(const int& vibeHandle, float& outRank) {
    unsigned rankVal = 0;
    int result = GlobalReputation::Vibe::GetRank(vibeHandle, rankVal);
    if (result == 0) {
        outRank = (float)rankVal;
        return 0;
    }
    outRank = 0.0f;
    return -2;
}

// Outside SP, when the vibe has a client (a client id with a value bit set) and the rank
// actually changed, every active player gets SendServerMiscObjUpdateRank; the interface is
// not null-tested.
// Retail: 0x06d5f5e0
SERVER_API int __cdecl SetRank(const int& vibeHandle, float rank) {
    unsigned int clientID = 0;
    // Seeded 0xffffffff, so a rank of 0 counts as a change when GetRank never runs.
    unsigned int oldRank = 0xffffffff;
    if (!SinglePlayer()) {
        clientID = GlobalReputation::Vibe::GetClientID(vibeHandle);
        if ((clientID & FLIDMaker::ID_VALUE_MASK) != 0) {
            int cid = (int)clientID;
            GlobalReputation::Vibe::GetRank(cid, oldRank);
        }
    }
    unsigned newRank = (unsigned)(int)rank;                             // truncated
    int result = GlobalReputation::Vibe::SetRank(vibeHandle, newRank);
    if (result != 0) return -2;
    if ((clientID & FLIDMaker::ID_VALUE_MASK) == 0 || newRank == oldRank)
        return 0;
    for (PlayerData* active = g_Players.TraverseActive(nullptr); active != nullptr;
         active = g_Players.TraverseActive(active)) {
        g_ClientInterface->SendServerMiscObjUpdateRank(active->ClientID, clientID,
                                                        (int)newRank);
    }
    return 0;
}

// The name is copied into a local FixedString<16> (at most 15 chars) for GetID.
// Retail: 0x06d5f6a0
SERVER_API int __cdecl GetReputationGroup(unsigned int& outID, const char* name) {
    char localName[16] = {};
    if (name != nullptr) {
        unsigned int len = 0;
        while (len < 15 && name[len] != '\0') {
            localName[len] = name[len];
            len++;
        }
        localName[len] = '\0';
    }
    // Length is zeroed for a null name.
    FixedString<16> tname;
    tname.Length = 0;
    while (tname.Length < 15 && localName[tname.Length] != '\0') {
        ++tname.Length;
    }
    memcpy(tname.Data, localName, sizeof(tname.Data));
    unsigned int id = GlobalReputation::GetID(tname);
    if (id != 0xFFFFFFFF) {
        outID = id;
        return 0;
    }
    outID = 0xFFFFFFFF;
    return -2;
}

// Retail: 0x06d5f730
SERVER_API int __cdecl GetName(const int& vibeHandle, FmtStr& outNameFmta, FmtStr& outNameFmtb) {
    wchar_t const* wideName = nullptr;
    int result = GlobalReputation::Vibe::GetName(vibeHandle, outNameFmta, outNameFmtb, wideName);
    if (result == 0) return 0;
    return -2;
}

// The group-pair overload.
// Retail: 0x06d5f760
SERVER_API int __cdecl GetReputation(const unsigned int& groupA, const unsigned int& groupB, float& outValue) {
    if (groupA == 0xFFFFFFFF || groupB == 0xFFFFFFFF) return -4;
    int result = GlobalReputation::GetFeelingsTowards(groupA, groupB, outValue);
    if (result == 0) return 0;
    return -2;
}

// The group-pair overload. Applies value - current via AffectRelation.
// Retail: 0x06d5f7a0
SERVER_API int __cdecl SetReputation(const unsigned int& groupA, const unsigned int& groupB, float value) {
    if (groupA == 0xFFFFFFFF || groupB == 0xFFFFFFFF) return -4;
    float current = 0.0f;
    int result = GlobalReputation::GetFeelingsTowards(groupA, groupB, current);
    if (result != 0)
        return -2;
    float delta = value - current;
    GlobalReputation::AffectRelation(groupA, groupB, delta);
    int tmp = (int)groupA;
    Server_NotifyRepChange(&tmp, 0);
    return 0;
}

// The out-param is written on failure too.
// Retail: 0x06d5f810
SERVER_API int __cdecl GetGroupName(const unsigned int& groupID, unsigned int& outNameID) {
    unsigned int nameID = GlobalReputation::GetName(groupID);
    outNameID = nameID;
    if (nameID != 0xFFFFFFFF) return 0;
    return -2;
}

// As GetGroupName.
// Retail: 0x06d5f840
SERVER_API int __cdecl GetShortGroupName(const unsigned int& groupID, unsigned int& outNameID) {
    unsigned int nameID = GlobalReputation::GetShortName(groupID);
    outNameID = nameID;
    if (nameID != 0xFFFFFFFF) return 0;
    return -2;
}

// Only -1 maps to -2.
// Retail: 0x06d5f870
SERVER_API int __cdecl GetGroupFeelingsTowards(const int& vibeHandle, const unsigned int& groupID, float& outFeeling) {
    int result = GlobalReputation::Vibe::GetGroupFeelingsTowards(vibeHandle, groupID, outFeeling);
    if (result != -1) return 0;
    return -2;
}

// The name overload; outRep is written unconditionally. The id goes to FindSolarRep as a
// stack IDString.
// Retail: 0x06d5f8a0
SERVER_API int __cdecl GetReputation(int& outRep, const char* name) {
    IDString key;
    key.ID = CreateID(name);
    int rep = ::SolarReps::FindSolarRep(key);
    outRep = rep;
    if (rep != -1) return 0;
    return -2;
}

// The IDString overload; outRep is written unconditionally.
// Retail: 0x06d5f8e0
SERVER_API int __cdecl GetReputation(int& outRep, const IDString& id) {
    int rep = ::SolarReps::FindSolarRep(id);
    outRep = rep;
    if (rep != -1) return 0;
    return -2;
}

// A stack adapter for Common's Reputation::Enumerate; it dereferences the group id and
// calls the CEnumerator's Execute with it by value. Always returns 0.
// Retail: 0x06d5f910
SERVER_API int __cdecl EnumerateGroups(CEnumerator& enumerator) {
    struct CRepGroupAdapter : GlobalReputation::CRepGroupCB {
    private:
        CEnumerator* m_Sink;

    public:
        void SetSink(CEnumerator* value) { m_Sink = value; }
        virtual char Execute(unsigned const* groupID) { return m_Sink->Execute(*groupID); }
    };
    CRepGroupAdapter adapter;
    adapter.SetSink(&enumerator);
    GlobalReputation::Enumerate(&adapter);
    return 0;
}

} // namespace Reputation

} // namespace pub
