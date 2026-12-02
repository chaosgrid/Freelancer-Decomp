// Reputation::Vibe: the per-object store of affiliation, rank, name, infocard and group feelings.
//
// A vibe is keyed by group (object nickname) id. While the universe loads, vibes go into a static
// store that is sorted afterwards; later ones go into a dynamic map. Also the attitude between
// groups (AttitudeTowards, AdjustAttitude, the feelings getters and setters) and the
// client-id and affiliation change maps. Declared in common_reputation.h.
//
// Retail: Common.dll, Common\Reputation.cpp.

#include "common_reputation.h"
#include "Reputation/common_reputation_internal.h"

#include "common_ini.h"
#include "common_misc.h"
#include "common_net.h"
#include "dacom.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

using CmnReputation::EnsureStoryFactionIDs;
using CmnReputation::Group;
using CmnReputation::FindGroupConst;
using CmnReputation::g_StoryFactionIDs;

namespace
{
    // Reputation::Vibe keeps its records in two stores (see the note on Reputation::Vibe in
    // common_reputation.h).
    //
    // The static store: retail's std::vector at DAT_064018b4 (ctor LAB_06320210, atexit
    // LAB_06320240), 0x90-byte elements. Filled while the universe loads (BeginStaticLoad ..
    // EndStaticLoad), survives FreeDynamic, emptied by FreeStatic.
    struct VibeSlot
    {
        int key;
        Reputation::Vibe::VibeValue value;
    };
    std::vector<VibeSlot> g_StaticVibes;
    // DAT_06401934: set by BeginStaticLoad, cleared by EndStaticLoad. While set, Alloc appends
    // to the static store and FindStaticVibe scans it linearly; afterwards it is sorted and
    // binary-searched.
    bool g_StaticVibeLoading = false;
    // DAT_06401938: FindStaticVibe's one-entry cache (the last slot it returned, or null).
    VibeSlot* g_StaticVibeHit = nullptr;

    // The dynamic store: retail's std::map<int, VibeValue> DAT_064018c4 (signed key compare;
    // ctor FUN_06320080, atexit FUN_06320120). Alloc inserts here once the universe has loaded;
    // FreeDynamic empties it.
    typedef std::map<int, Reputation::Vibe::VibeValue> DynamicVibeMap;
    DynamicVibeMap g_DynamicVibes;
    // DAT_064018d8: the last node a lookup landed on, end() when it missed.
    DynamicVibeMap::iterator g_DynamicVibeHit = g_DynamicVibes.end();

    // DAT_06401900 (ctor .text:0631e6c0, atexit .text:0631e6f0): client id -> previous
    // affiliation. Written by SetAffiliation and the auto-affiliation pass; cleared by the
    // consumers of GetChangedAffiliationClientMap.
    std::map<unsigned int, unsigned int> g_ChangedAffiliationClientMap;

    // DAT_063ed5d0 / DAT_063ed5d4 (.data, never written).
    float const AFFILIATION_KEEP_FEELING = 0.65f;
    float const AFFILIATION_JOIN_FEELING = 0.9f;

    // Retail quirk kept: static-store keys are compared by subtraction (the sort FUN_063241c0
    // and the bsearch comparator FUN_063782e0). The 32-bit difference wraps for keys more than
    // 2^31 apart (nickname hashes, so such pairs exist), which makes the order non-transitive:
    // the sort result, and which keys bsearch then finds, depend on the exact algorithms, so
    // both are reproduced below.
    int StaticVibeKeyDiff(int a, int b)
    {
        return (int)((unsigned)a - (unsigned)b);
    }

    bool StaticVibeSlotBefore(VibeSlot const& a, VibeSlot const& b)
    {
        return StaticVibeKeyDiff(a.key, b.key) < 0;
    }

    // FUN_063782e0, handed to MSVCRT bsearch: the search key against a slot's key.
    int __cdecl StaticVibeKeyCompare(void const* keyPtr, void const* slotPtr)
    {
        return StaticVibeKeyDiff(*static_cast<int const*>(keyPtr), static_cast<VibeSlot const*>(slotPtr)->key);
    }

    // VC6 <algorithm> std::sort as FUN_063241c0 instantiates it for the static store: _Sort
    // FUN_06324640, _Median FUN_06324b00, _Insertion_sort FUN_06324920, _Unguarded_insert
    // FUN_06324830, iter_swap FUN_06324d10, copy_backward FUN_06323e90; slot copy ctor
    // FUN_06324570.
    int const VC6_SORT_MAX = 16;

    // FUN_06324550: the slot assignment every step of the sort uses. It prepends the source's
    // deltas to the destination's list without freeing it (CopyFieldsFrom).
    void Vc6AssignSlot(VibeSlot& dst, VibeSlot const& src)
    {
        dst.key = src.key;
        dst.value.CopyFieldsFrom(src.value);
    }

    // FUN_06324d10
    void Vc6IterSwap(VibeSlot* x, VibeSlot* y)
    {
        VibeSlot const tmp = *x;
        Vc6AssignSlot(*x, *y);
        Vc6AssignSlot(*y, tmp);
    }

    // FUN_06323e90
    VibeSlot* Vc6CopyBackward(VibeSlot* first, VibeSlot* last, VibeSlot* destLast)
    {
        while (first != last)
            Vc6AssignSlot(*--destLast, *--last);
        return destLast;
    }

    void Vc6UnguardedInsert(VibeSlot* last, VibeSlot value)
    {
        VibeSlot* mid = last;
        while (StaticVibeSlotBefore(value, *--mid))
        {
            Vc6AssignSlot(*last, *mid);
            last = mid;
        }
        Vc6AssignSlot(*last, value);
    }

    void Vc6InsertionSort(VibeSlot* first, VibeSlot* last)
    {
        if (first == last)
            return;
        for (VibeSlot* mid = first; ++mid != last;)
        {
            VibeSlot value = *mid;
            if (!StaticVibeSlotBefore(value, *first))
            {
                Vc6UnguardedInsert(mid, value);
            }
            else
            {
                Vc6CopyBackward(first, mid, mid + 1);
                Vc6AssignSlot(*first, value);
            }
        }
    }

    VibeSlot Vc6Median(VibeSlot const& x, VibeSlot const& y, VibeSlot const& z)
    {
        if (StaticVibeSlotBefore(x, y))
            return StaticVibeSlotBefore(y, z) ? y : (StaticVibeSlotBefore(x, z) ? z : x);
        return StaticVibeSlotBefore(x, z) ? x : (StaticVibeSlotBefore(y, z) ? z : y);
    }

    VibeSlot* Vc6UnguardedPartition(VibeSlot* first, VibeSlot* last, VibeSlot const& pivot)
    {
        for (;; ++first)
        {
            while (StaticVibeSlotBefore(*first, pivot))
                ++first;
            while (StaticVibeSlotBefore(pivot, *--last))
            {
            }
            if (last <= first)
                return first;
            Vc6IterSwap(first, last);
        }
    }

    void Vc6Sort(VibeSlot* first, VibeSlot* last)
    {
        while (VC6_SORT_MAX < last - first)
        {
            VibeSlot* mid = nullptr;
            {
                // The pivot temporary dies before the recursion.
                VibeSlot const pivot =
                    Vc6Median(*first, *(first + (last - first) / 2), *(last - 1));
                mid = Vc6UnguardedPartition(first, last, pivot);
            }
            if (last - mid <= mid - first)
            {
                Vc6Sort(mid, last);
                last = mid;
            }
            else
            {
                Vc6Sort(first, mid);
                first = mid;
            }
        }
    }

    void Vc6SortStaticVibes(VibeSlot* first, VibeSlot* last)
    {
        if (last - first <= VC6_SORT_MAX)
        {
            Vc6InsertionSort(first, last);
            return;
        }
        Vc6Sort(first, last);
        Vc6InsertionSort(first, first + VC6_SORT_MAX);
        for (first += VC6_SORT_MAX; first != last; ++first)
            Vc6UnguardedInsert(first, *first);
    }

    // FUN_06320290: the static-store lookup. Retail's bsearch key is a lazily constructed static
    // slot (DAT_06401820) of which only the key is read; the port passes the key alone. A miss
    // also becomes the (null) cache.
    Reputation::Vibe::VibeValue* FindStaticVibe(int key)
    {
        if (g_StaticVibeHit != nullptr && g_StaticVibeHit->key == key)
            return &g_StaticVibeHit->value;

        VibeSlot* found = nullptr;
        if (g_StaticVibeLoading)
        {
            std::size_t index = 0;
            for (; index < g_StaticVibes.size(); ++index)
            {
                if (g_StaticVibes[index].key == key)
                {
                    found = &g_StaticVibes[index];
                    break;
                }
            }
        }
        else
        {
            int searchKey = key;
            found = (VibeSlot*)bsearch(&searchKey, g_StaticVibes.data(), g_StaticVibes.size(),
                                        sizeof(VibeSlot), StaticVibeKeyCompare);
        }

        g_StaticVibeHit = found;
        if (found == nullptr)
            return nullptr;
        return &found->value;
    }

    // The dynamic-store lookup every accessor inlines (or reaches through FUN_063227c0,
    // FUN_06321eb0, FUN_0627f670). end() is cached too.
    Reputation::Vibe::VibeValue* FindDynamicVibe(int key)
    {
        if (g_DynamicVibeHit == g_DynamicVibes.end() || g_DynamicVibeHit->first != key)
            g_DynamicVibeHit = g_DynamicVibes.find(key);
        if (g_DynamicVibeHit == g_DynamicVibes.end())
            return nullptr;
        return &g_DynamicVibeHit->second;
    }

    // Every accessor except SetClientID / GetClientID: the dynamic store first, then the
    // static one.
    Reputation::Vibe::VibeValue* FindVibe(int key)
    {
        Reputation::Vibe::VibeValue* value = FindDynamicVibe(key);
        if (value != nullptr)
            return value;
        return FindStaticVibe(key);
    }

    // The delta-list purge FreeDynamic and Free inline: every AttitudeDelta whose GroupId equals
    // Key is unlinked and freed.
    void PurgeVibeDeltas(Reputation::Vibe::VibeValue& value, int key)
    {
        Reputation::Vibe::AttitudeDelta** link = &value.m_Deltas;
        while (*link != nullptr)
        {
            Reputation::Vibe::AttitudeDelta* node = *link;
            if (node->groupID == (unsigned)key)
            {
                *link = node->next;
                delete node;
            }
            else
            {
                link = &node->next;
            }
        }
    }

    // FUN_0631fdd0 (thiscall on the entry): the player-only auto-affiliation pass that ends
    // Vibe::Set and Vibe::SetGroupFeelingsTowards. A player who still likes the current
    // affiliation more than 0.65 keeps it; otherwise the new one is the group with the highest
    // feeling strictly above 0.9 that is not a story faction, or none. The changed-affiliation
    // map is written only outside SinglePlayer.
    void UpdatePlayerAffiliation(Reputation::Vibe::VibeValue& v)
    {
        if (v.m_ClientID == 0)
            return;

        float bestFeeling = AFFILIATION_JOIN_FEELING;
        unsigned newAffiliation = NO_AFFILIATION;
        std::vector<Reputation::Vibe::GroupFeeling>::const_iterator it = v.m_GroupFeelings.begin();
        for (; it != v.m_GroupFeelings.end(); ++it)
        {
            if (it->groupID == v.m_Affiliation && it->feeling > AFFILIATION_KEEP_FEELING)
                return;
            if (!(it->feeling > bestFeeling))
                continue;

            EnsureStoryFactionIDs();
            bool storyFaction = false;
            std::size_t index = 0;
            for (; index < g_StoryFactionIDs.size(); ++index)
            {
                if (g_StoryFactionIDs[index] == it->groupID)
                {
                    storyFaction = true;
                    break;
                }
            }
            if (storyFaction)
                continue;

            newAffiliation = it->groupID;
            bestFeeling = it->feeling;
        }

        unsigned const oldAffiliation = v.m_Affiliation;
        if (newAffiliation == oldAffiliation)
            return;
        v.m_Affiliation = newAffiliation;
        if (SinglePlayer())
        {
            v.m_AffiliationGroup = nullptr;
            return;
        }
        g_ChangedAffiliationClientMap[v.m_ClientID] = oldAffiliation;
        v.m_AffiliationGroup = nullptr;
    }
}

std::map<unsigned int, unsigned int>* __cdecl Reputation::GetChangedAffiliationClientMap()
{
    // .text:0631e8d0: null when the map is empty.
    if (g_ChangedAffiliationClientMap.size() != 0)
        return &g_ChangedAffiliationClientMap;
    return nullptr;
}

Reputation::Vibe::VibeValue::VibeValue()
    : m_Affiliation(NO_AFFILIATION)
    , m_AttitudeTowardsPlayer(0.0f)
    , m_ClientID(0)
    , m_AffiliationGroup(nullptr)
    , m_Infocard(0)
    , m_Rank(0)
    , Reserved78(0)
    , m_Deltas(nullptr)
{
    // FUN_0631f9a0, the default record Alloc builds on its stack.
    m_DisplayName[0] = L'\0';
}

void Reputation::Vibe::VibeValue::CopyFieldsFrom(VibeValue const& other)
{
    // FUN_0631fad0. Retail quirk kept: each source delta (+0x88 list) is PREPENDED to this
    // entry's EXISTING list, which is never freed here (so the copy is reversed).
    m_Affiliation = other.m_Affiliation;
    m_AffiliationGroup = other.m_AffiliationGroup;
    m_ClientID = other.m_ClientID;

    for (AttitudeDelta const* src = other.m_Deltas; src != nullptr; src = src->next)
    {
        AttitudeDelta* node = new AttitudeDelta();
        node->groupID = src->groupID;
        node->delta = src->delta;
        node->next = m_Deltas;
        m_Deltas = node;
    }

    m_Rank = other.m_Rank;
    if (&m_GroupFeelings != &other.m_GroupFeelings)
        m_GroupFeelings = other.m_GroupFeelings;
    m_Name1 = other.m_Name1;
    m_Name2 = other.m_Name2;
    m_AttitudeTowardsPlayer = other.m_AttitudeTowardsPlayer;
    m_Infocard = other.m_Infocard;
    wcsncpy(m_DisplayName, other.m_DisplayName, 0x17);
    m_DisplayName[0x17] = L'\0';
}

Reputation::Vibe::VibeValue::VibeValue(VibeValue const& other)
    : m_Affiliation(NO_AFFILIATION)
    , m_AttitudeTowardsPlayer(other.m_AttitudeTowardsPlayer)
    , m_ClientID(0)
    , m_AffiliationGroup(nullptr)
    , m_Infocard(0)
    , m_Rank(0)
    , Reserved78(0)
    , m_Deltas(nullptr)
{
    m_DisplayName[0] = L'\0';
    CopyFieldsFrom(other);
}

Reputation::Vibe::VibeValue::~VibeValue()
{
    // FUN_063221f0
    for (AttitudeDelta* node = m_Deltas; node != nullptr;)
    {
        AttitudeDelta* next = node->next;
        delete node;
        node = next;
    }
}

unsigned __cdecl Reputation::Vibe::Count()
{
    // .text:06320f80
    return (unsigned)(g_StaticVibes.size() + g_DynamicVibes.size());
}

bool __cdecl Reputation::Vibe::Verify(int groupID)
{
    // .text:063206c0
    return FindVibe(groupID) != nullptr;
}

void __cdecl Reputation::Vibe::BeginStaticLoad()
{
    // FUN_06320430, called by the universe load right after its INI opens. The static cache is
    // not touched: the load has just cleared it through FreeStatic.
    g_StaticVibeLoading = true;
    if (g_StaticVibes.capacity() < 0x1000)
        g_StaticVibes.reserve(0x1000);
}

void __cdecl Reputation::Vibe::EndStaticLoad()
{
    // FUN_06320530. The cache is kept: it still points at a slot, and FindStaticVibe's key check
    // handles whatever key now sits there.
    g_StaticVibeLoading = false;
    Vc6SortStaticVibes(g_StaticVibes.data(), g_StaticVibes.data() + g_StaticVibes.size());
}

void __cdecl Reputation::Vibe::FreeStatic()
{
    // FUN_06320550 (thunk 062b8e20), from the universe object's destructor FUN_06336ea0,
    // Universe::Startup, the universe load and Universe::Shutdown. Capacity is kept.
    g_StaticVibes.clear();
    g_StaticVibeHit = nullptr;
}

int __cdecl Reputation::Vibe::Alloc(int const& groupID)
{
    // .text:06320720. An existing record is reset through the copy tail FUN_0631fad0, which
    // resets every field but keeps the record's own delta list. After loading, the static store
    // is not consulted: a key that already has a static slot gets a dynamic record too, which
    // every later lookup finds first. The dynamic insert does not touch the cache.
    if (groupID == -1)
        return -1;

    if (g_StaticVibeLoading)
    {
        VibeValue const defaultObject;
        VibeValue* found = FindStaticVibe(groupID);
        if (found != nullptr)
        {
            found->CopyFieldsFrom(defaultObject);
        }
        else
        {
            VibeSlot slot;
            slot.key = groupID;
            slot.value.CopyFieldsFrom(defaultObject);
            g_StaticVibes.push_back(slot);
            g_StaticVibeHit = &g_StaticVibes.back();
        }
        return 0;
    }

    DynamicVibeMap::iterator it;
    {
        VibeValue const defaultObject;
        it = g_DynamicVibes.insert(std::pair<int const, VibeValue>(groupID, defaultObject)).first;
    }
    VibeValue const reset;
    it->second.CopyFieldsFrom(reset);
    return 0;
}

int __cdecl Reputation::Vibe::EnsureExists(int const& groupID)
{
    // .text:06320a70. Alloc's result is ignored.
    if (FindVibe(groupID) == nullptr)
        Alloc(groupID);
    return 0;
}

int __cdecl Reputation::Vibe::Free(int const& groupID)
{
    // .text:06320ae0. Only the dynamic store is freed from: a key that only has a static slot
    // gives -2. The cache is reset whatever the result.
    std::size_t const erased = g_DynamicVibes.erase(groupID);
    g_DynamicVibeHit = g_DynamicVibes.end();
    if (erased == 0)
        return -2;

    DynamicVibeMap::iterator it = g_DynamicVibes.begin();
    for (; it != g_DynamicVibes.end(); ++it)
        PurgeVibeDeltas(it->second, groupID);

    std::size_t index = 0;
    for (; index < g_StaticVibes.size(); ++index)
        PurgeVibeDeltas(g_StaticVibes[index].value, groupID);
    return 0;
}

void __cdecl Reputation::Vibe::FreeDynamic()
{
    // .text:06320590. The static store itself is kept; only its deltas towards dynamic keys go.
    DynamicVibeMap::iterator it = g_DynamicVibes.begin();
    for (; it != g_DynamicVibes.end(); ++it)
    {
        std::size_t index = 0;
        for (; index < g_StaticVibes.size(); ++index)
            PurgeVibeDeltas(g_StaticVibes[index].value, it->first);
    }
    g_DynamicVibes.clear();
    g_DynamicVibeHit = g_DynamicVibes.end();
}

int __cdecl Reputation::Vibe::GetAffiliation(int const& groupID, unsigned& out, bool excludeIfPlayerOwned)
{
    out = 0xffffffff;
    VibeValue const* v = FindVibe(groupID);
    if (v == nullptr)
        return -2;
    if (excludeIfPlayerOwned && v->m_ClientID != 0)
        out = 0xffffffff;
    else
        out = v->m_Affiliation;
    return 0;
}

int __cdecl Reputation::Vibe::SetAffiliation(int const& groupID, unsigned affiliation, bool notify)
{
    // .text:063213b0. Group registry DAT_064018ec.
    VibeValue* v = FindVibe(groupID);
    if (v == nullptr)
        return -2;
    Group const* group = FindGroupConst(affiliation);
    if (group == nullptr)
        return -3;
    unsigned const oldAffiliation = v->m_Affiliation;
    if (oldAffiliation == affiliation)
        return 0;
    v->m_Affiliation = affiliation;
    if (SinglePlayer() || !notify)
    {
        v->m_AffiliationGroup = group;
        return 0;
    }
    g_ChangedAffiliationClientMap[v->m_ClientID] = oldAffiliation;
    v->m_AffiliationGroup = nullptr;
    return 0;
}

unsigned __cdecl Reputation::Vibe::GetClientID(int groupID)
{
    // .text:06320f10: the dynamic store ONLY -- no static-store fallback.
    VibeValue const* v = FindDynamicVibe(groupID);
    if (v == nullptr)
        return 0;
    return v->m_ClientID;
}

int __cdecl Reputation::Vibe::SetClientID(int groupID, unsigned clientID)
{
    // .text:06320ea0: the dynamic store ONLY, like GetClientID.
    VibeValue* v = FindDynamicVibe(groupID);
    if (v == nullptr)
        return -2;
    v->m_ClientID = clientID;
    return 0;
}

int __cdecl Reputation::Vibe::GetInfocard(int const& groupID, unsigned& out)
{
    out = 0;
    VibeValue const* v = FindVibe(groupID);
    if (v == nullptr)
        return -2;
    out = v->m_Infocard;
    return 0;
}

int __cdecl Reputation::Vibe::SetInfocard(int const& groupID, unsigned infocard)
{
    VibeValue* v = FindVibe(groupID);
    if (v == nullptr)
        return -2;
    v->m_Infocard = infocard;
    return 0;
}

int __cdecl Reputation::Vibe::GetRank(int const& groupID, unsigned& out)
{
    out = 0;
    VibeValue const* v = FindVibe(groupID);
    if (v == nullptr)
        return -2;
    out = v->m_Rank;
    return 0;
}

int __cdecl Reputation::Vibe::SetRank(int const& groupID, unsigned rank)
{
    VibeValue* v = FindVibe(groupID);
    if (v == nullptr)
        return -2;
    v->m_Rank = rank;
    return 0;
}

int __cdecl Reputation::Vibe::GetName(int const& groupID, FmtStr& name1Out, FmtStr& name2Out, wchar_t const*& displayNameOut)
{
    VibeValue* v = FindVibe(groupID);
    if (v == nullptr)
        return -2;
    name1Out = v->m_Name1;
    name2Out = v->m_Name2;
    displayNameOut = v->m_DisplayName;
    return 0;
}

int __cdecl Reputation::Vibe::SetName(int const& groupID, FmtStr const& name1, FmtStr const& name2, wchar_t const* displayName)
{
    VibeValue* v = FindVibe(groupID);
    if (v == nullptr)
        return -2;
    v->m_Name1 = name1;
    v->m_Name2 = name2;
    if (displayName != nullptr)
    {
        wcsncpy(v->m_DisplayName, displayName, 0x17);
        v->m_DisplayName[0x17] = L'\0';
    }
    else
    {
        v->m_DisplayName[0] = L'\0';
    }
    return 0;
}

int __cdecl Reputation::Vibe::GetGroupFeelingsTowards(int const& groupID, unsigned const& otherGroupID, float& out)
{
    // .text:06320fc0. A player-owned record ignores the faction base feeling.
    out = 0.0f;
    VibeValue const* v = FindVibe(groupID);
    if (v == nullptr)
        return -2;

    if (Reputation::GetFeelingsTowards(otherGroupID, v->m_Affiliation, out) != 0)
        return -3;
    if (v->m_ClientID != 0)
        out = 0.0f;

    float override = 0.0f;
    if (otherGroupID != 0xffffffff)
    {
        std::size_t index = 0;
        for (; index < v->m_GroupFeelings.size(); ++index)
        {
            if (v->m_GroupFeelings[index].groupID == otherGroupID)
            {
                override = v->m_GroupFeelings[index].feeling;
                break;
            }
        }
    }
    out = override + out;
    if (1.0f < out)
        out = 1.0f;
    if (-1.0f > out)
        out = -1.0f;
    return 0;
}

int __cdecl Reputation::Vibe::SetGroupFeelingsTowards(int const& groupID, unsigned const& otherGroupID, float feeling)
{
    // .text:063214f0. Clamp constants DAT_063a3ccc / DAT_063a3cc8. The tail runs even when
    // get_feelings_towards failed: a player whose feeling towards its own affiliation is not
    // above 0.65 loses it, then the auto-affiliation pass FUN_0631fdd0 runs.
    VibeValue* v = FindVibe(groupID);
    if (v == nullptr)
        return -2;

    int result = -3;
    float base = 0.0f;
    if (Reputation::GetFeelingsTowards(otherGroupID, v->m_Affiliation, base) == 0)
    {
        result = 0;
        float const delta = feeling - (v->m_ClientID != 0 ? 0.0f : base);
        if (FindGroupConst(otherGroupID) != nullptr)
        {
            float clamped = (1.0f < delta) ? 1.0f : delta;
            if (clamped < -1.0f)
                clamped = -1.0f;

            bool stored = false;
            std::size_t index = 0;
            for (; index < v->m_GroupFeelings.size(); ++index)
            {
                if (v->m_GroupFeelings[index].groupID == otherGroupID)
                {
                    v->m_GroupFeelings[index].feeling = clamped;
                    stored = true;
                    break;
                }
            }
            if (!stored)
            {
                GroupFeeling entry;
                entry.groupID = otherGroupID;
                entry.feeling = clamped;
                v->m_GroupFeelings.push_back(entry);
            }
        }
    }

    if (v->m_ClientID == 0)
        return result;
    if (v->m_Affiliation != NO_AFFILIATION)
    {
        float own = 0.0f;
        std::size_t index = 0;
        for (; index < v->m_GroupFeelings.size(); ++index)
        {
            if (v->m_GroupFeelings[index].groupID == v->m_Affiliation)
            {
                own = v->m_GroupFeelings[index].feeling;
                break;
            }
        }
        if (!(own <= AFFILIATION_KEEP_FEELING))
            return result;
        v->m_Affiliation = NO_AFFILIATION;
    }
    UpdatePlayerAffiliation(*v);
    return result;
}

int __cdecl Reputation::Vibe::SetAttitudeTowardsPlayer(int groupID, float attitude)
{
    VibeValue* v = FindVibe(groupID);
    if (v == nullptr)
        return -2;
    v->m_AttitudeTowardsPlayer = attitude;
    return 0;
}

int __cdecl Reputation::Vibe::Get(int const& groupID, unsigned& affiliationOut, unsigned& rankOut, unsigned char& countOut, Relation* const relations, FmtStr& name1Out, FmtStr& name2Out, wchar_t const*& displayNameOut)
{
    VibeValue* v = FindVibe(groupID);
    if (v == nullptr)
        return -2;

    affiliationOut = v->m_Affiliation;
    rankOut = v->m_Rank;

    // Single-byte counter: wraps at 256 like retail's (see the declaration in
    // common_reputation.h).
    countOut = 0;
    for (std::size_t i = 0; i < v->m_GroupFeelings.size(); ++i)
    {
        relations[countOut].groupID = v->m_GroupFeelings[i].groupID;
        relations[countOut].feeling = v->m_GroupFeelings[i].feeling;
        ++countOut;
    }

    name1Out = v->m_Name1;
    name2Out = v->m_Name2;
    displayNameOut = v->m_DisplayName;
    return 0;
}

int __cdecl Reputation::Vibe::Set(int const& groupID, unsigned affiliation, unsigned rank, unsigned char count, Relation const* const relations, FmtStr const& name1, FmtStr const& name2, wchar_t const* displayName)
{
    if (groupID == -1)
        return -1;
    VibeValue* v = FindVibe(groupID);
    if (v == nullptr)
        return -2;

    // .text:06320d0d (see the declaration in common_reputation.h).
    v->m_Affiliation = affiliation;
    // NPC entries cache the new affiliation's group record (null when not registered); player
    // entries leave m_AffiliationGroup as it was.
    if (v->m_ClientID == 0)
        v->m_AffiliationGroup = FindGroupConst(affiliation);
    v->m_Rank = rank;

    // Only registered groups are kept.
    v->m_GroupFeelings.clear();
    v->m_GroupFeelings.reserve(count);
    for (unsigned char i = 0; i < count; ++i)
    {
        if (FindGroupConst(relations[i].groupID) == nullptr)
            continue;
        GroupFeeling entry;
        entry.groupID = relations[i].groupID;
        entry.feeling = relations[i].feeling;
        v->m_GroupFeelings.push_back(entry);
    }

    v->m_Name1 = name1;
    v->m_Name2 = name2;
    wcsncpy(v->m_DisplayName, displayName, 0x17);
    v->m_DisplayName[0x17] = L'\0';
    UpdatePlayerAffiliation(*v);
    return 0;
}

namespace
{
    // FUN_0631ff70, the attitude-blend core of FUN_063217e0.
    //  MP client (not SinglePlayer() and not IsMPServer()): From->m_AttitudeTowardsPlayer, no
    //  blend -- a networked client trusts its last-replicated value.
    //  Authoritative side: Base comes from the CACHED From->m_AffiliationGroup (+0xc), not from
    //  get_feelings_towards: that pointer is cleared by Alloc, SetAffiliation's MP-notify path
    //  and the auto-affiliation pass, so Base is 0 for such an entry until its affiliation is
    //  set again. Base is 0 for a player-owned To. Override is the TARGET's m_GroupFeelings entry
    //  for the FROM side's faction. The delta is looked up by the *raw* target GroupId, not its
    //  affiliation, matching AdjustAttitude's bookkeeping.
    // The result stays on the x87 stack for every caller, so it is double here.
    double BlendAttitudeRaw(Reputation::Vibe::VibeValue const& from, Reputation::Vibe::VibeValue const& to, int rawToGroupID)
    {
        if (!SinglePlayer() && !IsMPServer())
            return from.m_AttitudeTowardsPlayer;

        float base = 0.0f;
        Group const* fromGroup = static_cast<Group const*>(from.m_AffiliationGroup);
        if (fromGroup != nullptr && to.m_Affiliation != NO_AFFILIATION)
        {
            if (from.m_Affiliation == to.m_Affiliation)
            {
                base = 1.0f;                                          // DAT_0639a1d0
            }
            else
            {
                std::map<unsigned, float>::const_iterator it = fromGroup->feelings.find(to.m_Affiliation);
                if (it != fromGroup->feelings.end())
                    base = it->second;
            }
        }
        if (to.m_ClientID != 0)
            base = 0.0f;

        float override = 0.0f;
        if (from.m_Affiliation != NO_AFFILIATION)
        {
            for (std::size_t i = 0; i < to.m_GroupFeelings.size(); ++i)
            {
                if (to.m_GroupFeelings[i].groupID == from.m_Affiliation)
                {
                    override = to.m_GroupFeelings[i].feeling;
                    break;
                }
            }
        }

        double sum = (double)base + override;

        unsigned rawTo = (unsigned)rawToGroupID;
        for (Reputation::Vibe::AttitudeDelta const* node = from.m_Deltas; node != nullptr; node = node->next)
        {
            if (node->groupID == rawTo)
            {
                sum += node->delta;
                break;
            }
        }

        return sum;
    }

    // FUN_063217e0's clamp (DAT_063a3ccc = +1.0f, DAT_063a3cc8 = -1.0f).
    double ClampAttitude(double value)
    {
        if (value > 1.0)
            return 1.0;
        if (value < -1.0)
            return -1.0;
        return value;
    }

    // FUN_063217e0's quantize step, after ClampAttitude: the attitude is rounded half away from
    // zero to two decimal places, and a value within 1e-8 (DAT_063a3ce8) of zero snaps to 0.
    // The constants come from CRT initialisers: DAT_06401920 = 1.0 / 0.01 (LAB_0631e680) and
    // DAT_06401918 = 0.5 / DAT_06401920 (LAB_0631e6a0), kept as those divisions.
    float QuantizeAttitude(double value)
    {
        double const step = 1.0 / 0.01;      // retail DAT_06401920
        double const halfStep = 0.5 / step;  // retail DAT_06401918
        double const epsilon = 1.0e-8;       // retail .rdata DAT_063a3ce8

        double const v = value;
        if (v < -epsilon)
            return (float)((double)(long)((v - halfStep) * step) / step - epsilon);
        if (v > epsilon)
            return (float)((double)(long)((v + halfStep) * step) / step + epsilon);
        return 0.0f;
    }

    // FUN_0631ff30, called only by AdjustAttitude: the same m_GroupFeelings (+0x7c) override
    // lookup BlendAttitudeRaw inlines.
    float FindGroupFeelingOverride(Reputation::Vibe::VibeValue const& owner, unsigned sourceAffiliation)
    {
        if (sourceAffiliation == NO_AFFILIATION)
            return 0.0f;

        for (std::size_t i = 0; i < owner.m_GroupFeelings.size(); ++i)
        {
            if (owner.m_GroupFeelings[i].groupID == sourceAffiliation)
                return owner.m_GroupFeelings[i].feeling;
        }
        return 0.0f;
    }
}

namespace
{
    // FUN_063217e0, the body of AttitudeTowards (null Out2) and AttitudeTowardsSymmetrical. Out2
    // is not touched before the end. The blend, the clamp and the quantize input stay on the x87
    // stack in retail: double here.
    int AttitudeTowardsCore(int const& fromGroupID, int const& toGroupID, float& out1, float* out2)
    {
        out1 = 0.0f;
        Reputation::Vibe::VibeValue const* from = FindVibe(fromGroupID);
        if (from == nullptr)
            return -2;
        Reputation::Vibe::VibeValue const* to = FindVibe(toGroupID);
        if (to == nullptr)
            return -3;

        out1 = QuantizeAttitude(ClampAttitude(BlendAttitudeRaw(*from, *to, toGroupID)));
        if (out2 == nullptr)
            return 0;
        *out2 = QuantizeAttitude(ClampAttitude(BlendAttitudeRaw(*to, *from, fromGroupID)));
        return 0;
    }
}

int __cdecl Reputation::Vibe::AttitudeTowards(int const& fromGroupID, int const& toGroupID, float& out)
{
    // .text:063217c0
    return AttitudeTowardsCore(fromGroupID, toGroupID, out, nullptr);
}

int __cdecl Reputation::Vibe::AttitudeTowardsSymmetrical(int const& fromGroupID, int const& toGroupID, float& out1, float& out2)
{
    // .text:06321a70: a tail jump to FUN_063217e0.
    return AttitudeTowardsCore(fromGroupID, toGroupID, out1, &out2);
}

int __cdecl Reputation::Vibe::AdjustAttitude(int const& fromGroupID, int const& toGroupID, float delta)
{
    // .text:06321af0. Retail also calls the blend FUN_0631ff70 and discards the result -- a pure
    // read, so the port does not call it. The repeated lookups find the records the first two
    // did and are kept as retail has them. When get_feelings_towards fails the delta is stored
    // unclamped.
    VibeValue* from = FindVibe(fromGroupID);
    if (from == nullptr)
        return -2;
    VibeValue* to = FindVibe(toGroupID);
    if (to == nullptr)
        return -3;

    unsigned const toID = (unsigned)toGroupID;
    AttitudeDelta* node = from->m_Deltas;
    while (node != nullptr && node->groupID != toID)
        node = node->next;
    if (node == nullptr)
    {
        node = new AttitudeDelta();
        node->next = from->m_Deltas;
        from->m_Deltas = node;
        node->delta = 0.0f;
        node->groupID = toID;
    }

    unsigned fromAffiliation = NO_AFFILIATION;
    VibeValue const* fromAgain = FindVibe(fromGroupID);
    if (fromAgain != nullptr)
        fromAffiliation = fromAgain->m_Affiliation;

    float base = 0.0f;
    VibeValue const* toAgain = FindVibe(toGroupID);
    if (toAgain == nullptr || Reputation::GetFeelingsTowards(fromAffiliation, toAgain->m_Affiliation, base) != 0)
    {
        node->delta = (float)((double)delta - base);
        return 0;
    }
    if (toAgain->m_ClientID != 0)
        base = 0.0f;

    // override + Base stays on the x87 stack through the clamp.
    double sum = (double)FindGroupFeelingOverride(*toAgain, fromAffiliation) + base;
    if (1.0 < sum)
        sum = 1.0;
    if (-1.0 > sum)
        sum = -1.0;
    node->delta = (float)((double)delta - sum);
    return 0;
}
