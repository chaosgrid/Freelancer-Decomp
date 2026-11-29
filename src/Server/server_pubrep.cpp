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

namespace GlobalReputation = ::Reputation;

// ===========================================================================
// pub::Reputation exports
// ===========================================================================

// Vibe ID bitmap, retail .data:06d8f768 (a std::bitset<0x1000>; FUN_06d15f90 is its
// out_of_range throw), and the last allocated index .data:06d8f968. Both .bss.
static unsigned int g_VibeBitmap[128] = {};
static unsigned int g_VibeBitmapHint = 0;

// Server_VibeID_Alloc -- retail FUN_06d45b60, cdecl. Callers: PlayerData::apply_saved_character
// (FUN_06d4a5d0, server_characterfile.cpp) and pub::Reputation below. Scans from hint + 1; the
// wrap to 0 skips the hint test, and arriving back at the hint fails whatever its bit
// says (the hint slot itself is never tried). Failure writes 0xffffffff.
void Server_VibeID_Alloc(unsigned int* OutId)
{
    unsigned int Index = g_VibeBitmapHint + 1;
    bool bFirstLap = true;
    if (Index >= 0x1000)
        Index = 0;
    for (;;) {
        unsigned int const Mask = 1u << (Index & 0x1f);
        bool const bTaken = (g_VibeBitmap[Index >> 5] & Mask) != 0;
        if (!bFirstLap)
            break;
        if (!bTaken) {
            g_VibeBitmap[Index >> 5] |= Mask;
            g_VibeBitmapHint = Index;
            *OutId = Index;
            return;
        }
        ++Index;
        if (Index >= 0x1000)
            Index = 0;
        else if (Index == g_VibeBitmapHint)
            bFirstLap = false;
    }
    *OutId = 0xFFFFFFFFu;
}

// Server_VibeID_Free -- retail FUN_06d45c20, cdecl, id by address. Only caller
// pub::Reputation::Free. An id >= 0x1000 throws std::out_of_range (bitset's _Xran,
// FUN_06d15f90), as retail.
static void Server_VibeID_Free(unsigned int const* Id)
{
    unsigned int const Index = *Id;
    if (Index >= 0x1000)
        throw std::out_of_range("invalid bitset<N> position");
    g_VibeBitmap[Index >> 5] &= ~(1u << (Index & 0x1f));
}

namespace pub {

// Server_NotifyRepChange -- retail FUN_06d5f130, cdecl (int const* Vibe, unsigned int
// SessionId). Called by pub::Reputation's Alloc, SetAffiliation, SetReputation, SetAttitude
// and the group-pair SetReputation. Both branches send IClient +0x108
// (FLPACKET_SERVER_SETREPUTATION) with an FServerSetReputationInfo (rpc_iclient_args.h).
// SP: Vibe::Get fills the record and it goes to every active player.
// MP: only to SessionId itself (not the slot's +0x348), with AttitudeTowards the player's
// vibe (+0x318).
// Deviation: fields retail leaves as stack residue (+0x04 in SP; +0x08/+0x0c in MP, which
// rpclocal serializes) are zeroed by the port; no retail value exists to copy.
static void Server_NotifyRepChange(int const* vibe_handle, unsigned int session_id)
{
    if (SinglePlayer()) {
        FServerSetReputationInfo Info;
        Info.Attitude = 0.0f;               // never written by retail (stack residue)
        Info.Affiliation = 0;
        Info.Rank = 0;
        Info.Relations = nullptr;
        Info.RelationCount = 0;
        Info.Pad_0x15[0] = 0;
        Info.Pad_0x15[1] = 0;
        Info.Pad_0x15[2] = 0;
        Info.DisplayName[0] = L'\0';
        Info.VibeHandle = *vibe_handle;
        Info.Relations = static_cast< ::Reputation::Relation*>(
            ::operator new(GlobalReputation::group_count() * 8));
        wchar_t const* VibeName = nullptr;
        GlobalReputation::Vibe::Get(Info.VibeHandle, Info.Affiliation, Info.Rank,
                                    Info.RelationCount, Info.Relations, Info.NameA,
                                    Info.NameB, VibeName);
        if (VibeName != nullptr) {
            wcscpy(Info.DisplayName, VibeName);                         // unbounded, as retail
        } else {
            Info.DisplayName[0] = L'\0';
        }
        for (PlayerData* Active = Players.traverse_active(nullptr); Active != nullptr;
             Active = Players.traverse_active(Active)) {
            g_pClientInterface->SendServerSetReputation(Active->client_id, Info);
        }
        ::operator delete(Info.Relations);                              // FUN_06d5ffb0
        return;
    }

    if (session_id == 0 || (session_id - 1) >= PlayerDB_GetMaxPlayers()) return;
    if (Players[session_id].client_id == 0) return;

    FServerSetReputationInfo Info;
    Info.Affiliation = 0;                    // stack residue in retail
    Info.Rank = 0;
    Info.Relations = nullptr;
    Info.RelationCount = 0;
    Info.Pad_0x15[0] = 0;
    Info.Pad_0x15[1] = 0;
    Info.Pad_0x15[2] = 0;
    Info.DisplayName[0] = L'\0';
    Info.VibeHandle = *vibe_handle;
    int const PlayerVibe = Players[session_id].rep_vibe;
    Info.Attitude = 0.0f;
    GlobalReputation::Vibe::AttitudeTowards(Info.VibeHandle, PlayerVibe,
                                            Info.Attitude);
    g_pClientInterface->SendServerSetReputation(session_id, Info);
}

namespace Reputation {

// pub::Reputation::Alloc -- retail 0x7f0f0: Server_VibeID_Alloc, Vibe::Alloc, Vibe::SetName,
// Server_NotifyRepChange.
SERVER_API int __cdecl Alloc(int& vibe_handle, const FmtStr& name_fmtstr, const FmtStr& nickname_fmtstr) {
    unsigned int vibe_id = (unsigned int)vibe_handle;
    Server_VibeID_Alloc(&vibe_id);
    vibe_handle = (int)vibe_id;
    // A non-zero Vibe::Alloc result skips SetName and the notify.
    int result = GlobalReputation::Vibe::Alloc(vibe_handle);
    if (result == 0) {
        GlobalReputation::Vibe::SetName(vibe_handle, name_fmtstr, nickname_fmtstr, nullptr);
        int vibe_tmp = vibe_handle;
        Server_NotifyRepChange(&vibe_tmp, 0);
    }
    return result;
}

// pub::Reputation::Free -- retail 0x7f3e0. No guard: Vibe::Free, then the bitmap bit is
// cleared through the same reference (Server_VibeID_Free throws for >= 0x1000).
SERVER_API int __cdecl Free(const int& vibe_handle) {
    int result = GlobalReputation::Vibe::Free(vibe_handle);
    Server_VibeID_Free(reinterpret_cast<unsigned int const*>(&vibe_handle));
    return result;
}

// pub::Reputation::GetAffiliation -- retail 0x7f400. 0xFFFFFFFF on failure.
SERVER_API int __cdecl GetAffiliation(const int& vibe_handle, unsigned int& out_affiliation) {
    int result = GlobalReputation::Vibe::GetAffiliation(vibe_handle, out_affiliation, true);
    if (result == 0) return 0;
    out_affiliation = 0xFFFFFFFF;
    return -2;
}

// pub::Reputation::SetAffiliation -- retail 0x7f430. No guard.
SERVER_API int __cdecl SetAffiliation(const int& vibe_handle, const unsigned int& affiliation) {
    int result = GlobalReputation::Vibe::SetAffiliation(vibe_handle, affiliation, false);
    if (result == 0) {
        Server_NotifyRepChange(&vibe_handle, 0);
        return 0;
    }
    return -2;
}

// pub::Reputation::SetReputation (vibe overload) -- retail 0x7f470.
SERVER_API int __cdecl SetReputation(const int& vibe_handle, const unsigned int& group_id, float value) {
    int result = GlobalReputation::Vibe::SetGroupFeelingsTowards(vibe_handle, group_id, value);
    if (result == 0) {
        int vibe_tmp = vibe_handle;
        Server_NotifyRepChange(&vibe_tmp, 0);
        return 0;
    }
    return -2;
}

// pub::Reputation::GetReputation (vibe overload) -- retail 0x7f4b0.
SERVER_API int __cdecl GetReputation(const int& vibe_handle, const unsigned int& group_id, float& out_value) {
    out_value = 0.0f;
    int result = GlobalReputation::Vibe::GetGroupFeelingsTowards(vibe_handle, group_id, out_value);
    if (result == 0) return 0;
    return -2;
}

// pub::Reputation::GetAttitude -- retail 0x7f4e0.
SERVER_API int __cdecl GetAttitude(const int& vibe1, const int& vibe2, float& out_attitude) {
    out_attitude = 0.0f;
    int result = GlobalReputation::Vibe::AttitudeTowards(vibe1, vibe2, out_attitude);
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
        if (!SinglePlayer()) {
            unsigned int client_id = GlobalReputation::Vibe::GetClientID(vibe2);
            if (client_id != 0) {
                int vibe_tmp = vibe1;
                Server_NotifyRepChange(&vibe_tmp, client_id);
            }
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
SERVER_API int __cdecl GetRank(const int& vibe_handle, float& out_rank) {
    unsigned rank_val = 0;
    int result = GlobalReputation::Vibe::GetRank(vibe_handle, rank_val);
    if (result == 0) {
        out_rank = (float)rank_val;
        return 0;
    }
    out_rank = 0.0f;
    return -2;
}

// pub::Reputation::SetRank -- retail 0x7f5e0. Outside SP, when the vibe has a client
// (0x3fffffff mask real here) and the rank actually changed, every active player gets
// IClient slot 117 (+0x1d4, SendServerMiscObjUpdateRank); the interface is not null-tested.
SERVER_API int __cdecl SetRank(const int& vibe_handle, float rank) {
    unsigned int client_id = 0;
    // Seeded 0xffffffff, so a rank of 0 counts as a change when GetRank never runs.
    unsigned int old_rank = 0xffffffff;
    if (!SinglePlayer()) {
        client_id = GlobalReputation::Vibe::GetClientID(vibe_handle);
        if ((client_id & 0x3fffffff) != 0) {
            int cid = (int)client_id;
            GlobalReputation::Vibe::GetRank(cid, old_rank);
        }
    }
    unsigned new_rank = (unsigned)(int)rank;                             // ftol
    int result = GlobalReputation::Vibe::SetRank(vibe_handle, new_rank);
    if (result != 0) return -2;
    if ((client_id & 0x3fffffff) != 0 && new_rank != old_rank) {
        for (PlayerData* Active = Players.traverse_active(nullptr); Active != nullptr;
             Active = Players.traverse_active(Active)) {
            g_pClientInterface->SendServerMiscObjUpdateRank(Active->client_id, client_id,
                                                            static_cast<int>(new_rank));
        }
    }
    return 0;
}

// pub::Reputation::GetReputationGroup -- retail 0x7f6a0. The name is copied into a local
// TString<16> (at most 15 chars) for get_id.
SERVER_API int __cdecl GetReputationGroup(unsigned int& out_id, const char* name) {
    char local_name[16] = {};
    if (name != nullptr) {
        unsigned int len = 0;
        while (len < 15 && name[len] != '\0') {
            local_name[len] = name[len];
            len++;
        }
        local_name[len] = '\0';
    }
    // Retail builds the TString in place; Length is zeroed for a null name.
    TString<16> tname;
    tname.Length = 0;
    while (tname.Length < 15 && local_name[tname.Length] != '\0') {
        ++tname.Length;
    }
    memcpy(tname.Data, local_name, sizeof(tname.Data));
    unsigned int id = GlobalReputation::get_id(tname);
    if (id != 0xFFFFFFFF) {
        out_id = id;
        return 0;
    }
    out_id = 0xFFFFFFFF;
    return -2;
}

// pub::Reputation::GetName -- retail 0x7f730.
SERVER_API int __cdecl GetName(const int& vibe_handle, FmtStr& out_name_fmta, FmtStr& out_name_fmtb) {
    wchar_t const* wide_name = nullptr;
    int result = GlobalReputation::Vibe::GetName(vibe_handle, out_name_fmta, out_name_fmtb, wide_name);
    if (result == 0) return 0;
    return -2;
}

// pub::Reputation::GetReputation (group, group) -- retail 0x7f760,
// ?GetReputation@Reputation@pub@@YAHABI0AAM@Z (an overload, not a separate name).
SERVER_API int __cdecl GetReputation(const unsigned int& group_a, const unsigned int& group_b, float& out_value) {
    if (group_a == 0xFFFFFFFF || group_b == 0xFFFFFFFF) return -4;
    int result = GlobalReputation::get_feelings_towards(group_a, group_b, out_value);
    if (result == 0) return 0;
    return -2;
}

// pub::Reputation::SetReputation (group, group) -- retail 0x7f7a0,
// ?SetReputation@Reputation@pub@@YAHABI0M@Z. Applies value - current via affect_relation.
SERVER_API int __cdecl SetReputation(const unsigned int& group_a, const unsigned int& group_b, float value) {
    if (group_a == 0xFFFFFFFF || group_b == 0xFFFFFFFF) return -4;
    float current = 0.0f;
    int result = GlobalReputation::get_feelings_towards(group_a, group_b, current);
    if (result == 0) {
        float delta = value - current;
        GlobalReputation::affect_relation(group_a, group_b, delta);
        int tmp = (int)group_a;
        Server_NotifyRepChange(&tmp, 0);
        return 0;
    }
    return -2;
}

// pub::Reputation::GetGroupName -- retail 0x7f810. The out-param is written on failure too.
SERVER_API int __cdecl GetGroupName(const unsigned int& group_id, unsigned int& out_name_id) {
    unsigned int name_id = GlobalReputation::get_name(group_id);
    out_name_id = name_id;
    if (name_id != 0xFFFFFFFF) return 0;
    return -2;
}

// pub::Reputation::GetShortGroupName -- retail 0x7f840. As GetGroupName.
SERVER_API int __cdecl GetShortGroupName(const unsigned int& group_id, unsigned int& out_name_id) {
    unsigned int name_id = GlobalReputation::get_short_name(group_id);
    out_name_id = name_id;
    if (name_id != 0xFFFFFFFF) return 0;
    return -2;
}

// pub::Reputation::GetGroupFeelingsTowards -- retail 0x7f870. Only -1 maps to -2.
SERVER_API int __cdecl GetGroupFeelingsTowards(const int& vibe_handle, const unsigned int& group_id, float& out_feeling) {
    int result = GlobalReputation::Vibe::GetGroupFeelingsTowards(vibe_handle, group_id, out_feeling);
    if (result != -1) return 0;
    return -2;
}

// pub::Reputation::GetReputation (name) -- retail 0x7f8a0, ?GetReputation@Reputation@pub@@YAHAAHPBD@Z
// (out param is `int&`, written unconditionally). The id goes to FindSolarRep as a stack
// ID_String.
SERVER_API int __cdecl GetReputation(int& out_rep, const char* name) {
    ID_String Key;
    Key.Id = CreateID(name);
    int rep = ::SolarReps::FindSolarRep(Key);
    out_rep = rep;
    if (rep != -1) return 0;
    return -2;
}

// pub::Reputation::GetReputation (ID_String) -- retail 0x7f8e0,
// ?GetReputation@Reputation@pub@@YAHAAHABUID_String@@@Z. Out written unconditionally.
SERVER_API int __cdecl GetReputation(int& out_rep, const ID_String& id) {
    int rep = ::SolarReps::FindSolarRep(id);
    out_rep = rep;
    if (rep != -1) return 0;
    return -2;
}

// pub::Reputation::EnumerateGroups -- retail 0x06d5f910, ordinal 120. An 8-byte stack
// adapter (vtable 0x06d5f940) for Common's Reputation::enumerate; its thunk dereferences
// the group id and calls the Enumerator's slot 0 by value. Always returns 0.
SERVER_API int __cdecl EnumerateGroups(Enumerator& enumerator) {
    struct FRepGroupAdapter : GlobalReputation::RepGroupCB {
        Enumerator* Sink;
        virtual char Execute(unsigned const* GroupId) { return Sink->Execute(*GroupId); }
    };
    FRepGroupAdapter Adapter;
    Adapter.Sink = &enumerator;
    GlobalReputation::enumerate(&Adapter);
    return 0;
}

} // namespace Reputation

} // namespace pub
