// The pub::Reputation exports and the vibe-id allocator they use: allocating and freeing a vibe,
// affiliation, reputation and attitude between vibes and groups, group names and enumeration.
//
// Retail: Server.dll, namespace pub::Reputation.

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

namespace GlobalReputation = ::Reputation;

// ===========================================================================
// pub::Reputation exports
// ===========================================================================

// Vibe ID bitmap, retail .data:06d8f768 (a std::bitset<0x1000>; FUN_06d15f90 is its
// out_of_range throw), and the last allocated index .data:06d8f968. Both .bss.
static unsigned int g_VibeBitmap[128] = {};
static unsigned int g_VibeBitmapHint = 0;

// Server_VibeID_Alloc -- retail FUN_06d45b60, cdecl. Callers: PlayerData::ApplySavedCharacter
// (FUN_06d4a5d0, server_characterfile.cpp) and pub::Reputation below. Scans from hint + 1; the
// wrap to 0 skips the hint test, and arriving back at the hint fails whatever its bit
// says (the hint slot itself is never tried). Failure writes 0xffffffff.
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

// Server_VibeID_Free -- retail FUN_06d45c20, cdecl, id by address. Only caller
// pub::Reputation::Free. An id >= 0x1000 throws std::out_of_range (bitset's _Xran,
// FUN_06d15f90), as retail.
static void Server_VibeID_Free(unsigned int const* id)
{
    unsigned int const index = *id;
    if (index >= 0x1000)
        throw std::out_of_range("invalid bitset<N> position");
    g_VibeBitmap[index >> 5] &= ~(1u << (index & 0x1f));
}

namespace pub {

// Server_NotifyRepChange -- retail FUN_06d5f130, cdecl (int const* Vibe, unsigned int
// SessionId). Called by pub::Reputation's Alloc, SetAffiliation, SetReputation, SetAttitude
// and the group-pair SetReputation. Both branches send IClient +0x108
// (FLPACKET_SERVER_SETREPUTATION) with a ServerSetReputationInfo (rpc_iclient_args.h).
// SP: Vibe::Get fills the record and it goes to every active player.
// MP: only to SessionId itself (not the slot's +0x348), with AttitudeTowards the player's
// vibe (+0x318).
// Deviation: fields retail leaves as stack residue (+0x04 in SP; +0x08/+0x0c in MP, which
// rpclocal serializes) are zeroed by the port; no retail value exists to copy.
static void Server_NotifyRepChange(int const* vibeHandle, unsigned int sessionID)
{
    if (SinglePlayer()) {
        ServerSetReputationInfo info;
        info.attitude = 0.0f;               // never written by retail (stack residue)
        info.affiliation = 0;
        info.rank = 0;
        info.relations = nullptr;
        info.relationCount = 0;
        info.Pad_0x15[0] = 0;
        info.Pad_0x15[1] = 0;
        info.Pad_0x15[2] = 0;
        info.displayName[0] = L'\0';
        info.vibeHandle = *vibeHandle;
        info.relations = static_cast< ::Reputation::Relation*>(
            ::operator new(GlobalReputation::GroupCount() * 8));
        wchar_t const* vibeName = nullptr;
        GlobalReputation::Vibe::Get(info.vibeHandle, info.affiliation, info.rank,
                                    info.relationCount, info.relations, info.nameA,
                                    info.nameB, vibeName);
        if (vibeName != nullptr) {
            wcscpy(info.displayName, vibeName);                         // unbounded, as retail
        } else {
            info.displayName[0] = L'\0';
        }
        for (PlayerData* active = g_Players.TraverseActive(nullptr); active != nullptr;
             active = g_Players.TraverseActive(active)) {
            g_ClientInterface->SendServerSetReputation(active->GetClientID(), info);
        }
        ::operator delete(info.relations);                              // FUN_06d5ffb0
        return;
    }

    if (sessionID == 0 || (sessionID - 1) >= PlayerDB_GetMaxPlayers()) return;
    if (g_Players[sessionID].GetClientID() == 0) return;

    ServerSetReputationInfo info;
    info.affiliation = 0;                    // stack residue in retail
    info.rank = 0;
    info.relations = nullptr;
    info.relationCount = 0;
    info.Pad_0x15[0] = 0;
    info.Pad_0x15[1] = 0;
    info.Pad_0x15[2] = 0;
    info.displayName[0] = L'\0';
    info.vibeHandle = *vibeHandle;
    int const playerVibe = g_Players[sessionID].GetRepVibe();
    info.attitude = 0.0f;
    GlobalReputation::Vibe::AttitudeTowards(info.vibeHandle, playerVibe,
                                            info.attitude);
    g_ClientInterface->SendServerSetReputation(sessionID, info);
}

namespace Reputation {

// pub::Reputation::Alloc -- retail 0x7f0f0: Server_VibeID_Alloc, Vibe::Alloc, Vibe::SetName,
// Server_NotifyRepChange.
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

// pub::Reputation::Free -- retail 0x7f3e0. No guard: Vibe::Free, then the bitmap bit is
// cleared through the same reference (Server_VibeID_Free throws for >= 0x1000).
SERVER_API int __cdecl Free(const int& vibeHandle) {
    int result = GlobalReputation::Vibe::Free(vibeHandle);
    Server_VibeID_Free(reinterpret_cast<unsigned int const*>(&vibeHandle));
    return result;
}

// pub::Reputation::GetAffiliation -- retail 0x7f400. 0xFFFFFFFF on failure.
SERVER_API int __cdecl GetAffiliation(const int& vibeHandle, unsigned int& outAffiliation) {
    int result = GlobalReputation::Vibe::GetAffiliation(vibeHandle, outAffiliation, true);
    if (result == 0) return 0;
    outAffiliation = 0xFFFFFFFF;
    return -2;
}

// pub::Reputation::SetAffiliation -- retail 0x7f430. No guard.
SERVER_API int __cdecl SetAffiliation(const int& vibeHandle, const unsigned int& affiliation) {
    int result = GlobalReputation::Vibe::SetAffiliation(vibeHandle, affiliation, false);
    if (result == 0) {
        Server_NotifyRepChange(&vibeHandle, 0);
        return 0;
    }
    return -2;
}

// pub::Reputation::SetReputation (vibe overload) -- retail 0x7f470.
SERVER_API int __cdecl SetReputation(const int& vibeHandle, const unsigned int& groupID, float value) {
    int result = GlobalReputation::Vibe::SetGroupFeelingsTowards(vibeHandle, groupID, value);
    if (result != 0)
        return -2;
    int vibeTmp = vibeHandle;
    Server_NotifyRepChange(&vibeTmp, 0);
    return 0;
}

// pub::Reputation::GetReputation (vibe overload) -- retail 0x7f4b0.
SERVER_API int __cdecl GetReputation(const int& vibeHandle, const unsigned int& groupID, float& outValue) {
    outValue = 0.0f;
    int result = GlobalReputation::Vibe::GetGroupFeelingsTowards(vibeHandle, groupID, outValue);
    if (result == 0) return 0;
    return -2;
}

// pub::Reputation::GetAttitude -- retail 0x7f4e0.
SERVER_API int __cdecl GetAttitude(const int& vibe1, const int& vibe2, float& outAttitude) {
    outAttitude = 0.0f;
    int result = GlobalReputation::Vibe::AttitudeTowards(vibe1, vibe2, outAttitude);
    if (result == 0) return 0;
    if (result == -1) return -2;
    if (result == -2) return -3;
    // Any other result: Common's -3 (the second vibe is unknown). Retail returns the address
    // of out_attitude here (06d5f518); the port returns -3.
    return result;
}

// pub::Reputation::SetAttitude -- retail 0x7f520. Outside SP, the target vibe's client
// session is notified.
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
    // Any other result: Common's -3 (the second vibe is unknown). Retail returns the raw bits
    // of attitude here (06d5f57d; 0 for 0.0f); the port returns -3.
    return result;
}

// pub::Reputation::GetRank -- retail 0x7f590. No guard. The rank is converted as an
// unsigned value (FILD of a zero-extended QWORD).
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

// pub::Reputation::SetRank -- retail 0x7f5e0. Outside SP, when the vibe has a client
// (0x3fffffff mask real here) and the rank actually changed, every active player gets
// IClient slot 117 (+0x1d4, SendServerMiscObjUpdateRank); the interface is not null-tested.
SERVER_API int __cdecl SetRank(const int& vibeHandle, float rank) {
    unsigned int clientID = 0;
    // Seeded 0xffffffff, so a rank of 0 counts as a change when GetRank never runs.
    unsigned int oldRank = 0xffffffff;
    if (!SinglePlayer()) {
        clientID = GlobalReputation::Vibe::GetClientID(vibeHandle);
        if ((clientID & 0x3fffffff) != 0) {
            int cid = (int)clientID;
            GlobalReputation::Vibe::GetRank(cid, oldRank);
        }
    }
    unsigned newRank = (unsigned)(int)rank;                             // ftol
    int result = GlobalReputation::Vibe::SetRank(vibeHandle, newRank);
    if (result != 0) return -2;
    if ((clientID & 0x3fffffff) == 0 || newRank == oldRank)
        return 0;
    for (PlayerData* active = g_Players.TraverseActive(nullptr); active != nullptr;
         active = g_Players.TraverseActive(active)) {
        g_ClientInterface->SendServerMiscObjUpdateRank(active->GetClientID(), clientID,
                                                        (int)newRank);
    }
    return 0;
}

// pub::Reputation::GetReputationGroup -- retail 0x7f6a0. The name is copied into a local
// TString<16> (at most 15 chars) for get_id.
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
    // Retail builds the TString in place; Length is zeroed for a null name.
    FixedString<16> tname;
    tname.length = 0;
    while (tname.length < 15 && localName[tname.length] != '\0') {
        ++tname.length;
    }
    memcpy(tname.data, localName, sizeof(tname.data));
    unsigned int id = GlobalReputation::GetID(tname);
    if (id != 0xFFFFFFFF) {
        outID = id;
        return 0;
    }
    outID = 0xFFFFFFFF;
    return -2;
}

// pub::Reputation::GetName -- retail 0x7f730.
SERVER_API int __cdecl GetName(const int& vibeHandle, FmtStr& outNameFmta, FmtStr& outNameFmtb) {
    wchar_t const* wideName = nullptr;
    int result = GlobalReputation::Vibe::GetName(vibeHandle, outNameFmta, outNameFmtb, wideName);
    if (result == 0) return 0;
    return -2;
}

// pub::Reputation::GetReputation (group, group) -- retail 0x7f760,
// ?GetReputation@Reputation@pub@@YAHABI0AAM@Z (an overload, not a separate name).
SERVER_API int __cdecl GetReputation(const unsigned int& groupA, const unsigned int& groupB, float& outValue) {
    if (groupA == 0xFFFFFFFF || groupB == 0xFFFFFFFF) return -4;
    int result = GlobalReputation::GetFeelingsTowards(groupA, groupB, outValue);
    if (result == 0) return 0;
    return -2;
}

// pub::Reputation::SetReputation (group, group) -- retail 0x7f7a0,
// ?SetReputation@Reputation@pub@@YAHABI0M@Z. Applies value - current via affect_relation.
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

// pub::Reputation::GetGroupName -- retail 0x7f810. The out-param is written on failure too.
SERVER_API int __cdecl GetGroupName(const unsigned int& groupID, unsigned int& outNameID) {
    unsigned int nameID = GlobalReputation::GetName(groupID);
    outNameID = nameID;
    if (nameID != 0xFFFFFFFF) return 0;
    return -2;
}

// pub::Reputation::GetShortGroupName -- retail 0x7f840. As GetGroupName.
SERVER_API int __cdecl GetShortGroupName(const unsigned int& groupID, unsigned int& outNameID) {
    unsigned int nameID = GlobalReputation::GetShortName(groupID);
    outNameID = nameID;
    if (nameID != 0xFFFFFFFF) return 0;
    return -2;
}

// pub::Reputation::GetGroupFeelingsTowards -- retail 0x7f870. Only -1 maps to -2.
SERVER_API int __cdecl GetGroupFeelingsTowards(const int& vibeHandle, const unsigned int& groupID, float& outFeeling) {
    int result = GlobalReputation::Vibe::GetGroupFeelingsTowards(vibeHandle, groupID, outFeeling);
    if (result != -1) return 0;
    return -2;
}

// pub::Reputation::GetReputation (name) -- retail 0x7f8a0, ?GetReputation@Reputation@pub@@YAHAAHPBD@Z
// (out param is `int&`, written unconditionally). The id goes to FindSolarRep as a stack
// ID_String.
SERVER_API int __cdecl GetReputation(int& outRep, const char* name) {
    IDString key;
    key.m_ID = CreateID(name);
    int rep = ::SolarReps::FindSolarRep(key);
    outRep = rep;
    if (rep != -1) return 0;
    return -2;
}

// pub::Reputation::GetReputation (ID_String) -- retail 0x7f8e0,
// ?GetReputation@Reputation@pub@@YAHAAHABUID_String@@@Z. Out written unconditionally.
SERVER_API int __cdecl GetReputation(int& outRep, const IDString& id) {
    int rep = ::SolarReps::FindSolarRep(id);
    outRep = rep;
    if (rep != -1) return 0;
    return -2;
}

// pub::Reputation::EnumerateGroups -- retail 0x06d5f910, ordinal 120. An 8-byte stack
// adapter (vtable 0x06d5f940) for Common's Reputation::enumerate; its thunk dereferences
// the group id and calls the Enumerator's slot 0 by value. Always returns 0.
SERVER_API int __cdecl EnumerateGroups(CEnumerator& enumerator) {
    struct CRepGroupAdapter : GlobalReputation::CRepGroupCB {
        CEnumerator* m_Sink;
        virtual char Execute(unsigned const* groupID) { return m_Sink->Execute(*groupID); }
    };
    CRepGroupAdapter adapter;
    adapter.m_Sink = &enumerator;
    GlobalReputation::Enumerate(&adapter);
    return 0;
}

} // namespace Reputation

} // namespace pub
