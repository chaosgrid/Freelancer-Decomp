// Reputation and costumes of Common.dll: the Reputation vibe tables (affiliations, relations) and
// CostumeDescriptions (body parts, accessories, costumes).
//
// See docs/re/common.md (reputation, costumes).
//
// Retail: Common.dll.

#pragma once

#include "Common/INIReader.h"

#include "Exports.h"

// Common.dll Reputation + CostumeDescriptions (bodyparts / costumes).
// See docs/re/common.md (reputation, costumes).

#include "Common/FixedString.h"
#include "FmtStr.h"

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

namespace Reputation
{
    // {group, feeling}: Vibe::Get / Set's relation arrays, the per-group feeling overrides of a
    // vibe (VibeValue::GroupFeelings), the group block of the player stats.
    struct Relation
    {
        unsigned GroupID;
        float Feeling;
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
    // Relation* const: the top-level const is part of the exported signature.
    // retail: set
    COMMON_API void __cdecl Set(FixedString<16> const& name, Relation* const rels, unsigned count);

    // The changed-affiliation map: client id -> that client's
    // previous affiliation, filled by Vibe::SetAffiliation (MP, Notify) and by the
    // auto-affiliation pass after Vibe::Set / Vibe::SetGroupFeelingsTowards (MP). Null while
    // empty. Common never clears it: the consumers do (Server's per-system update, the
    // client's reputation notice).
    COMMON_API std::map<unsigned int, unsigned int>* __cdecl GetChangedAffiliationClientMap();

    // ============================================================================
    // Reputation::Vibe -- per-group-id *dynamic/runtime* reputation record: a name override,
    // custom infocard, rank, per-player attitude, and per-other-group feeling overrides, layered
    // on top of the static Relation matrix above (GetGroupFeelingsTowards/AttitudeTowards fall
    // back to Reputation::GetFeelingsTowards when a group has no override of its own).
    //
    // The records live in two stores (Vibe.cpp):
    //  - the static store, a std::vector of {int key; VibeValue} slots, filled while the
    //    universe loads (BeginStaticLoad .. EndStaticLoad: Alloc appends, lookups scan
    //    linearly), then sorted and binary-searched with a one-slot cache; FreeDynamic keeps
    //    it, FreeStatic empties it;
    //  - the dynamic store, a std::map<int, VibeValue> with a last-node cache; Alloc inserts
    //    here outside the universe load, FreeDynamic empties it.
    // Every accessor looks in the dynamic store first and then in the static one, except
    // SetClientID / GetClientID, which only see the dynamic store; Free only frees from the
    // dynamic store.
    namespace Vibe
    {
        // Node of the singly-linked attitude-delta list VibeValue::Deltas. AdjustAttitude
        // allocates one per distinct target group id and prepends it;
        // VibeValue::CopyFieldsFrom deep-copies the chain.
        struct AttitudeDelta
        {
            AttitudeDelta* Next;
            unsigned GroupID;
            float Delta;
        };

        // Per-group-id dynamic reputation record. Not exported by the original, so not
        // COMMON_API.
        struct VibeValue
        {
            unsigned Affiliation;              // NO_AFFILIATION by default
            float AttitudeTowardsPlayer;
            unsigned ClientID;                   // non-zero for a player-owned entry
            // The Affiliation group's record in the group registry. Written by SetAffiliation
            // and Set, cleared by the auto-affiliation pass (UpdatePlayerAffiliation) and
            // SetAffiliation's MP-notify path; the attitude blend reads its feelings map, null =
            // "no base relation". Opaque because the record type is private to Common
            // (CmnReputation::Group, src/Game/Common/Reputation/ReputationInternal.h).
            void const* AffiliationGroup;
            // Name: the object's caption name (Content: the solar's name, or the NPC's group and
            // designation); PilotName: the NPC's pilot name, empty for solars.
            FmtStr Name;
            FmtStr PilotName;
            unsigned Infocard;
            wchar_t DisplayName[0x18];                // wcsncpy-filled, NUL-terminated
            unsigned Rank;
            // The original has 4 more bytes here (an allocator byte of the vector below) that
            // hold no data; they are left out.
            AttitudeDelta* Deltas;                         // head of the attitude-delta list
            // Per-other-group feeling overrides, read by GetGroupFeelingsTowards and grown by
            // SetGroupFeelingsTowards.
            std::vector<Relation> GroupFeelings;

            VibeValue();
            VibeValue(VibeValue const& other);
            VibeValue& operator=(VibeValue const& other) = delete; // copying goes through CopyFieldsFrom
            ~VibeValue();

            // retail's shared copy/assign tail (this = destination). Public
            // because Reputation::Vibe::Alloc applies it to an existing entry directly.
            void CopyFieldsFrom(VibeValue const& other);

            // The player-only auto-affiliation pass that ends Vibe::Set and
            // Vibe::SetGroupFeelingsTowards (Vibe.cpp).
            void UpdatePlayerAffiliation();
            // GroupFeelings' feeling for sourceAffiliation, 0 when absent or
            // when sourceAffiliation is NO_AFFILIATION. Called only by Vibe::AdjustAttitude.
            float FindGroupFeelingOverride(unsigned sourceAffiliation) const;
        };
        // The layout differs from the original's: GroupFeelings goes last. All access is
        // through the named members.

        COMMON_API unsigned __cdecl Count();
        COMMON_API bool __cdecl Verify(int groupID);
        // Returns -1 for groupID -1; otherwise makes sure groupID has an entry
        // and RESETS it to the default record through CopyFieldsFrom (so an existing entry
        // loses its affiliation, names, rank, feelings and client id -- but keeps its
        // attitude-delta list, which CopyFieldsFrom only prepends to), and returns 0. During
        // the universe load the entry lives in the static store, otherwise in the dynamic one.
        COMMON_API int __cdecl Alloc(int const& groupID);
        // Calls Alloc only when groupID has no entry yet. Always returns 0.
        COMMON_API int __cdecl EnsureExists(int const& groupID);
        // Frees groupID's DYNAMIC entry (-2 when it has none) and drops every
        // other entry's attitude deltas towards it.
        COMMON_API int __cdecl Free(int const& groupID);
        COMMON_API void __cdecl FreeDynamic();

        // Common.dll-internal (not exported by the original), called by the universe load:
        // static-store loading mode on, capacity at least 0x1000 slots;
        void __cdecl BeginStaticLoad();
        // loading mode off, the static store sorted by key;
        void __cdecl EndStaticLoad();
        // the static store emptied.
        void __cdecl FreeStatic();

        // With excludeIfPlayerOwned and a player-owned entry (ClientID != 0), out
        // is 0xffffffff instead of the Affiliation. Returns -2 if groupID has no entry (out
        // preset to 0xffffffff either way).
        COMMON_API int __cdecl GetAffiliation(int const& groupID, unsigned& out, bool excludeIfPlayerOwned);
        // -2 if groupID has no entry, -3 if affiliation is not a registered
        // group, 0 otherwise. On a real change outside SinglePlayer() with notify set, the
        // client's previous affiliation is recorded in the changed-affiliation map (see
        // GetChangedAffiliationClientMap) keyed by the entry's ClientID.
        COMMON_API int __cdecl SetAffiliation(int const& groupID, unsigned affiliation, bool notify);
        // The DYNAMIC store only -- an entry that lives in the static store is not found
        // (-2 / 0). Returns 0/current ClientID, or -2/0.
        COMMON_API int __cdecl SetClientID(int groupID, unsigned clientID);
        COMMON_API unsigned __cdecl GetClientID(int groupID);
        COMMON_API int __cdecl GetInfocard(int const& groupID, unsigned& out);
        COMMON_API int __cdecl SetInfocard(int const& groupID, unsigned infocard);
        COMMON_API int __cdecl GetRank(int const& groupID, unsigned& out);
        COMMON_API int __cdecl SetRank(int const& groupID, unsigned rank);
        // displayNameOut receives a pointer into the entry's internal buffer, as in the original.
        COMMON_API int __cdecl GetName(int const& groupID, FmtStr& name1Out, FmtStr& name2Out, wchar_t const*& displayNameOut);
        // displayName may be null (clears the stored display name); otherwise copied via
        // wcsncpy(..., 0x17) with a forced NUL at DisplayName[0x17].
        COMMON_API int __cdecl SetName(int const& groupID, FmtStr const& name1, FmtStr const& name2, wchar_t const* displayName);
        // -2 if groupID has no entry, -3 if GetFeelingsTowards(otherGroupID,
        // Affiliation) fails, else 0 with out = clamp(override + base).
        COMMON_API int __cdecl GetGroupFeelingsTowards(int const& groupID, unsigned const& otherGroupID, float& out);
        COMMON_API int __cdecl SetGroupFeelingsTowards(int const& groupID, unsigned const& otherGroupID, float feeling);
        // Direct field write, no blending.
        COMMON_API int __cdecl SetAttitudeTowardsPlayer(int groupID, float attitude);

        // Bulk getter: Affiliation, Rank, GroupFeelings (as a Relation[] snapshot), Name,
        // PilotName and DisplayName. Returns -2 if groupID has no entry. As in the original,
        // countOut is a byte counter, so more than 255 entries wrap and overwrite from the
        // start; the callers pass a 0xff-entry buffer.
        // displayNameOut aliases the entry's buffer, as in GetName.
        COMMON_API int __cdecl Get(int const& groupID, unsigned& affiliationOut, unsigned& rankOut, unsigned char& countOut, Relation* const relations, FmtStr& name1Out, FmtStr& name2Out, wchar_t const*& displayNameOut);
        // Bulk setter: replaces Affiliation, Rank, GroupFeelings (from relations[0..count)),
        // Name, PilotName and DisplayName. Returns -1 if groupID == -1, -2 if no entry exists
        // (does not create one; callers EnsureExists first).
        //  - an NPC entry (ClientID == 0) caches its new affiliation's group record in
        //    AffiliationGroup (null when the group is not registered);
        //  - only relations entries whose GroupID is a registered group are kept;
        //  - unlike SetName, displayName is copied with no null check, as in the original;
        //  - ends with the auto-affiliation pass UpdatePlayerAffiliation, which reads the
        //    story-faction id list shared with IsStoryFaction (fc_*_grp MakeID values truncated
        //    to 16 bits).
        COMMON_API int __cdecl Set(int const& groupID, unsigned affiliation, unsigned rank, unsigned char count, Relation const* const relations, FmtStr const& name1, FmtStr const& name2, wchar_t const* displayName);

        // AttitudeTowards and AttitudeTowardsSymmetrical both run AttitudeTowardsCore
        // (Vibe.cpp): -2 if fromGroupID has no entry, -3 if toGroupID has none (out1 = 0 first;
        // out2 untouched on failure), otherwise the attitude blend per direction, clamped to
        // [-1, 1] and rounded to hundredths.
        // AdjustAttitude: -2 / -3 the same way; stores in the from entry's delta list for
        // toGroupID the value `delta - clamp(override + base)` (or `delta - base` when the base
        // relation cannot be computed), so delta acts as a target attitude, not an increment.
        COMMON_API int __cdecl AttitudeTowards(int const& fromGroupID, int const& toGroupID, float& out);
        COMMON_API int __cdecl AttitudeTowardsSymmetrical(int const& fromGroupID, int const& toGroupID, float& out1, float& out2);
        COMMON_API int __cdecl AdjustAttitude(int const& fromGroupID, int const& toGroupID, float delta);
    }
}
