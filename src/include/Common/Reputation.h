// Reputation and costumes of Common.dll: the Reputation vibe tables (affiliations, relations) and
// CostumeDescriptions (body parts, accessories, costumes).
//
// See docs/re/common.md (reputation, costumes).
//
// Retail: Common.dll.

#pragma once

#include "Exports.h"

// Common.dll Reputation + CostumeDescriptions (bodyparts / costumes).
// See docs/re/common.md (reputation, costumes).

#include "IObjDB.h"
#include "FLIDMaker.h"
#include "Text.h"

#include <cstddef>
#include <cstring>
#include <list>
#include <map>
#include <string>
#include <utility>
#include <vector>

// The Affiliation of a group that has none: VibeValue::Affiliation's default, and what
// Reputation::Vibe::GetAffiliation answers for it.
static const unsigned int NO_AFFILIATION = 0xffffffff;

class INIReader;
// The save writer Reputation::Save writes through. Declared once, in ISave.h
// (Server implements it); retail's export spells it `struct ISave` at global scope.
struct ISave;

// Parts of a split header, included in place.
#include "Common/Costume.h"

namespace Reputation
{
    struct Relation
    {
        unsigned groupID;
        float feeling;
    };

    struct CRepGroupCB  // retail: RepGroupCB
    {
        virtual char Execute(unsigned const* groupID) = 0;
    };

    COMMON_API bool __cdecl Startup(char const* path);
    COMMON_API void __cdecl Shutdown();
    COMMON_API void __cdecl Save(ISave* writer);
    COMMON_API void __cdecl LoadFeelings(INIReader& reader);
    COMMON_API void __cdecl FreeFeelings();

    COMMON_API unsigned __cdecl GetID(FixedString<16> const& name);  // retail: get_id
    // retail: get_nickname
    COMMON_API int __cdecl GetNickname(FixedString<16>& out, unsigned const& groupID);
    COMMON_API unsigned __cdecl GetName(unsigned groupID);  // retail: get_name
    COMMON_API unsigned __cdecl GetShortName(unsigned groupID);  // retail: get_short_name
    COMMON_API unsigned __cdecl GetInfoCard(unsigned groupID);  // retail: get_info_card
    COMMON_API unsigned __cdecl GroupCount();  // retail: group_count
    COMMON_API void __cdecl Enumerate(CRepGroupCB* callback);  // retail: enumerate
    // retail: get_feelings_towards
    COMMON_API int __cdecl GetFeelingsTowards(unsigned fromID, unsigned toID, float& out);
    // retail: affect_relation
    COMMON_API int __cdecl AffectRelation(unsigned const& fromID, unsigned const& toID, float delta);
    COMMON_API bool __cdecl IsStoryFaction(unsigned groupID);
    // Relation* const: retail mangles the top-level const (Q, not P).
    // retail: set
    COMMON_API void __cdecl Set(FixedString<16> const& name, Relation* const rels, unsigned count);

    // .text:0631e8d0. The changed-affiliation map (DAT_06401900): client id -> that client's
    // previous affiliation, filled by Vibe::SetAffiliation (MP, Notify) and by the
    // auto-affiliation pass after Vibe::Set / Vibe::SetGroupFeelingsTowards (MP). Null while
    // empty. Common never clears it: the consumers do (Server's per-system update, the
    // client's reputation notice).
    COMMON_API std::map<unsigned int, unsigned int>* __cdecl GetChangedAffiliationClientMap();

    // ============================================================================
    // Reputation::Vibe -- per-GroupId *dynamic/runtime* reputation record: a name override,
    // custom infocard, rank, per-player attitude, and per-other-group feeling overrides, layered
    // on top of the static Relation matrix above (GetGroupFeelingsTowards/AttitudeTowards fall
    // back to Reputation::get_feelings_towards when a group has no override of its own).
    //
    // Retail keeps these records in TWO stores, and so does the port (Vibe.cpp):
    //  - the static store, a std::vector of {int key; VibeValue} slots (DAT_064018b4), filled
    //    while the universe loads (BeginStaticLoad .. EndStaticLoad: Alloc appends, lookups
    //    scan linearly), then sorted and binary-searched with a one-slot cache (DAT_06401938);
    //    FreeDynamic keeps it, FreeStatic empties it;
    //  - the dynamic store, a std::map<int, VibeValue> (DAT_064018c4) with a last-node cache
    //    (DAT_064018d8); Alloc inserts here outside the universe load, FreeDynamic empties it.
    // Every accessor looks in the dynamic store first and then in the static one, except
    // SetClientID / GetClientID, which only see the dynamic store; Free only frees from the
    // dynamic store.
    namespace Vibe
    {
        // Per-other-group feeling override: the std::vector at VibeValue+0x7c, read by
        // GetGroupFeelingsTowards and grown by SetGroupFeelingsTowards.
        struct GroupFeeling
        {
            unsigned groupID;
            float feeling;
        };

        // Node of the VibeValue+0x88 singly-linked attitude-delta list. AdjustAttitude
        // (0x06321af0) allocates one per distinct target GroupId and prepends it; VibeValue's
        // copy tail (FUN_0631fad0) deep-copies the chain.
        struct AttitudeDelta
        {
            AttitudeDelta* next;
            unsigned groupID;
            float delta;
        };

        // Per-GroupId dynamic reputation record. Offsets from the dtor (FUN_063221f0), the
        // shared copy tail (FUN_0631fad0) and the accessors. Not exported by retail, so not
        // COMMON_API.
        struct VibeValue
        {
            unsigned m_Affiliation;              // +0x00, default 0xffffffff ("no affiliation")
            float m_AttitudeTowardsPlayer;        // +0x04
            unsigned m_ClientID;                   // +0x08, doubles as "is player-owned" (!=0)
            // +0x0c: the Affiliation group's record inside the group registry DAT_064018ec
            // (the port's GGroups value). Written by SetAffiliation and Set, cleared by the
            // auto-affiliation pass FUN_0631fdd0 and SetAffiliation's MP-notify path; the
            // attitude blend FUN_0631ff70 reads its +0x20 (feelings map), null = "no base
            // relation". Opaque because the record type is private to Common
            // (CmnReputation::FGroup, src/Common/Reputation/ReputationInternal.h).
            void const* m_AffiliationGroup;          // +0x0c
            FmtStr m_Name1;                          // +0x10
            FmtStr m_Name2;                           // +0x28
            unsigned m_Infocard;                       // +0x40
            wchar_t m_DisplayName[0x18];                // +0x44, wcsncpy-filled, NUL-terminated
            unsigned m_Rank;                              // +0x74
            unsigned Reserved78;                         // +0x78: in retail the allocator byte of
                                                           // the VC6 std::vector that follows;
                                                           // no data.
            AttitudeDelta* m_Deltas;                          // retail +0x88, head of the delta list
            std::vector<GroupFeeling> m_GroupFeelings;       // retail +0x7c

            VibeValue();
            VibeValue(VibeValue const& other);
            VibeValue& operator=(VibeValue const& other) = delete; // copying goes through CopyFieldsFrom
            ~VibeValue();

            // FUN_0631fad0: retail's shared copy/assign tail (this = destination). Public
            // because Reputation::Vibe::Alloc applies it to an existing entry directly.
            void CopyFieldsFrom(VibeValue const& other);

            // FUN_0631fdd0: the player-only auto-affiliation pass that ends Vibe::Set and
            // Vibe::SetGroupFeelingsTowards (Vibe.cpp).
            void UpdatePlayerAffiliation();
            // FUN_0631ff30: m_GroupFeelings' feeling for sourceAffiliation, 0 when absent or
            // when sourceAffiliation is NO_AFFILIATION. Called only by Vibe::AdjustAttitude.
            float FindGroupFeelingOverride(unsigned sourceAffiliation) const;
        };
        // No retail ABI: retail has m_GroupFeelings at +0x7c and Deltas at +0x88; the port
        // declares them in the reverse order. This build's std::vector is 16 bytes (MSVC Debug iterator proxy)
        // against retail's 12, so the vector goes last and nothing after it is asserted (as
        // for EqObj::m_DockingSpheres). All access is through the named members.
        static_assert(offsetof(VibeValue, m_Affiliation) == 0x00, "VibeValue::Affiliation at +0x00");
        static_assert(offsetof(VibeValue, m_AttitudeTowardsPlayer) == 0x04, "VibeValue::AttitudeTowardsPlayer at +0x04");
        static_assert(offsetof(VibeValue, m_ClientID) == 0x08, "VibeValue::ClientID at +0x08");
        static_assert(offsetof(VibeValue, m_AffiliationGroup) == 0x0c, "VibeValue::AffiliationGroup at +0x0c");
        static_assert(offsetof(VibeValue, m_Name1) == 0x10, "VibeValue::Name1 at +0x10");
        static_assert(offsetof(VibeValue, m_Name2) == 0x28, "VibeValue::Name2 at +0x28");
        static_assert(offsetof(VibeValue, m_Infocard) == 0x40, "VibeValue::Infocard at +0x40");
        static_assert(offsetof(VibeValue, m_DisplayName) == 0x44, "VibeValue::DisplayName at +0x44");
        static_assert(offsetof(VibeValue, m_Rank) == 0x74, "VibeValue::Rank at +0x74");
        static_assert(offsetof(VibeValue, m_Deltas) == 0x7c, "VibeValue::Deltas");

        COMMON_API unsigned __cdecl Count();
        COMMON_API bool __cdecl Verify(int groupID);
        // .text:06320720. Returns -1 for GroupId -1; otherwise makes sure GroupId has an entry
        // and RESETS it to the default record through the copy tail (so an existing entry
        // loses its affiliation, names, rank, feelings and client id -- but keeps its
        // attitude-delta list, which the copy tail only prepends to), and returns 0. During
        // the universe load the entry lives in the static store, otherwise in the dynamic one.
        COMMON_API int __cdecl Alloc(int const& groupID);
        // Calls Alloc only when GroupId has no entry yet. Always returns 0.
        COMMON_API int __cdecl EnsureExists(int const& groupID);
        // .text:06320ae0. Frees GroupId's DYNAMIC entry (-2 when it has none) and drops every
        // other entry's attitude deltas towards it.
        COMMON_API int __cdecl Free(int const& groupID);
        COMMON_API void __cdecl FreeDynamic();

        // Common.dll-internal (not exported by retail), called by the universe load:
        // FUN_06320430 -- static-store loading mode on, capacity at least 0x1000 slots;
        void __cdecl BeginStaticLoad();
        // FUN_06320530 -- loading mode off, the static store sorted by key;
        void __cdecl EndStaticLoad();
        // FUN_06320550 (via the thunk 062b8e20) -- the static store emptied.
        void __cdecl FreeStatic();

        // 0x06321720. With ExcludeIfPlayerOwned and a player-owned entry (ClientID != 0), Out
        // is 0xffffffff instead of the Affiliation. Returns -2 if GroupId has no entry (Out
        // preset to 0xffffffff either way).
        COMMON_API int __cdecl GetAffiliation(int const& groupID, unsigned& out, bool excludeIfPlayerOwned);
        // .text:063213b0. -2 if GroupId has no entry, -3 if Affiliation is not a registered
        // group, 0 otherwise. On a real change outside SinglePlayer() with Notify set, the
        // client's previous affiliation is recorded in the changed-affiliation map (see
        // GetChangedAffiliationClientMap) keyed by the entry's ClientID.
        COMMON_API int __cdecl SetAffiliation(int const& groupID, unsigned affiliation, bool notify);
        // .text:06320ea0 / 06320f10: the DYNAMIC store only -- an entry that lives in the static
        // store is not found (-2 / 0). Returns 0/current ClientID, or -2/0.
        COMMON_API int __cdecl SetClientID(int groupID, unsigned clientID);
        COMMON_API unsigned __cdecl GetClientID(int groupID);
        COMMON_API int __cdecl GetInfocard(int const& groupID, unsigned& out);
        COMMON_API int __cdecl SetInfocard(int const& groupID, unsigned infocard);
        COMMON_API int __cdecl GetRank(int const& groupID, unsigned& out);
        COMMON_API int __cdecl SetRank(int const& groupID, unsigned rank);
        // *DisplayName receives a pointer into the entry's internal buffer, as in retail.
        COMMON_API int __cdecl GetName(int const& groupID, FmtStr& name1Out, FmtStr& name2Out, wchar_t const*& displayNameOut);
        // DisplayName may be null (clears the stored display name); otherwise copied via
        // wcsncpy(..., 0x17) with a forced NUL at DisplayName[0x17].
        COMMON_API int __cdecl SetName(int const& groupID, FmtStr const& name1, FmtStr const& name2, wchar_t const* displayName);
        // .text:06320fc0: -2 if GroupId has no entry, -3 if get_feelings_towards(Other,
        // Affiliation) fails, else 0 with Out = clamp(override + base).
        COMMON_API int __cdecl GetGroupFeelingsTowards(int const& groupID, unsigned const& otherGroupID, float& out);
        COMMON_API int __cdecl SetGroupFeelingsTowards(int const& groupID, unsigned const& otherGroupID, float feeling);
        // Direct field write, no blending.
        COMMON_API int __cdecl SetAttitudeTowardsPlayer(int groupID, float attitude);

        // 0x06320bc0. Bulk getter: Affiliation, Rank, m_GroupFeelings (as a
        // Relation[] snapshot), Name1, Name2 and DisplayName. Returns -2 if GroupId has no
        // entry. Retail quirk kept: CountOut is a byte counter, so more than 255 entries wrap
        // and overwrite from the start; retail callers pass a 0xff-entry buffer.
        // *DisplayNameOut aliases the entry's buffer, as in GetName.
        COMMON_API int __cdecl Get(int const& groupID, unsigned& affiliationOut, unsigned& rankOut, unsigned char& countOut, Relation* const relations, FmtStr& name1Out, FmtStr& name2Out, wchar_t const*& displayNameOut);
        // 0x06320cb0. Bulk setter: replaces Affiliation, Rank, m_GroupFeelings
        // (from Relations[0..Count)), Name1, Name2 and DisplayName. Returns -1 if GroupId == -1,
        // -2 if no entry exists (does not create one; callers EnsureExists first).
        //  - an NPC entry (ClientID == 0) caches its new affiliation's group record in
        //    m_AffiliationGroup (null when the group is not registered);
        //  - only Relations entries whose GroupId is a registered group are kept;
        //  - unlike SetName, DisplayName is copied with no null check, as in retail;
        //  - ends with the auto-affiliation pass FUN_0631fdd0, which reads DAT_064018dc, the
        //    story-faction id list shared with IsStoryFaction (fc_*_grp MakeId values truncated
        //    to 16 bits).
        COMMON_API int __cdecl Set(int const& groupID, unsigned affiliation, unsigned rank, unsigned char count, Relation const* const relations, FmtStr const& name1, FmtStr const& name2, wchar_t const* displayName);

        // AttitudeTowards (.text:063217c0) and AttitudeTowardsSymmetrical (.text:06321a70) are
        // both FUN_063217e0 (AttitudeTowardsCore in Vibe.cpp): -2 if From has no
        // entry, -3 if To has none (Out1 = 0 first; Out2 untouched on failure), otherwise the
        // blend FUN_0631ff70 per direction, clamped to [-1, 1] and rounded to hundredths
        // (DAT_06401918 / DAT_06401920).
        // AdjustAttitude (.text:06321af0): -2 / -3 the same way; stores in From's delta list
        // for To the value `Delta - clamp(override + base)` (or `Delta - base` when the base
        // relation cannot be computed), so Delta acts as a target attitude, not an increment.
        COMMON_API int __cdecl AttitudeTowards(int const& fromGroupID, int const& toGroupID, float& out);
        COMMON_API int __cdecl AttitudeTowardsSymmetrical(int const& fromGroupID, int const& toGroupID, float& out1, float& out2);
        COMMON_API int __cdecl AdjustAttitude(int const& fromGroupID, int const& toGroupID, float delta);
    }
}
