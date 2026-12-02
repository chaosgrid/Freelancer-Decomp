// Implementation of the random-mission generator declared in RandomMissionGen.h: the table
// loaders, the offer request and tree walk, the path filters of each mission type, and the
// building of the offers.
//
// Retail: Content.dll, TU63.

#include "RandomMissions/RandomMissionGen.h"

#include "Comms/Gcs.h"                // EVoiceRole
#include "Core/ContentInternal.h"
#include "Core/ContentStaticIds.h"
#include "Encounters/RandomEncounters.h"
#include "RandomMissions/RandomMissionDB.h"
#include "RandomMissions/RandomMissionMachine.h"   // RM_RECORD_FLAG_TARGET
#include "NPCs/Cargo.h"              // GetFactionShipLineArchs (TU44 FUN_06f357d0)
#include "Encounters/EncounterParams.h"    // EncounterShip
#include "Encounters/Formations.h"         // FindFormation (FUN_06efd1a0)
#include "NPCs/FactionProps.h"       // GetFactionProps, GetFactionNames
#include "NPCs/NpcNames.h"           // NpcNameRequest, BuildNpcName
#include "NPCs/NpcArchetypes.h"           // NpcShipArch
#include "NPCs/PilotPersonalities.h" // GetPilotPersonality (FUN_06f3e020)
#include "RandomMissions/RandomMission.h"      // RmRef overloads for the offer
#include "RandomMissions/RandomMissionOffer.h"
#include "Universe/SystemInfo.h"         // CSystemInfo::SystemId (GetRmZoneAtPosition)
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"        // random_inside_ring (FUN_06f9c100)
#include "Server/Pub.h"
#include "Common/WeightedVector.h"
#include "Port/MsvcrtCompat.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <list>
#include <memory>
#include <stdlib.h>
#include <string.h>

// =======================================================================================
// TU63 -- solar formation pick
// =======================================================================================

// FUN_06f97d90. Walks the formations in key order; the 0x40th candidate ends the walk at
// once. The index is (rand() * count) / 0x8000 as a signed shift.
RmSolarFormation* __cdecl PickSolarFormation(std::vector<int> const* spawnTypes)
{
    RmSolarFormation* candidates[0x40];
    int candidateCount = 0;

    std::map<unsigned int, RmSolarFormation>* formations = GetSolarFormations();
    std::map<unsigned int, RmSolarFormation>::iterator it = formations->begin();
    if (it == formations->end())
        return nullptr;

    for (; it != formations->end(); ++it)
    {
        RmSolarFormation* formation = &it->second;
        std::vector<int> mandatory;
        std::vector<int> optional;
        formation->CollectMandatorySlotTypes(&mandatory);
        formation->CollectOptionalSlotTypes(&optional);

        bool matches = true;
        for (std::vector<int>::const_iterator type = mandatory.begin(); type != mandatory.end();
             ++type)
        {
            if (std::find(spawnTypes->begin(), spawnTypes->end(), *type) == spawnTypes->end())
            {
                matches = false;
                break;
            }
        }
        if (matches)
        {
            for (std::vector<int>::const_iterator type = spawnTypes->begin();
                 type != spawnTypes->end(); ++type)
            {
                if (std::find(mandatory.begin(), mandatory.end(), *type) != mandatory.end())
                    continue;
                if (std::find(optional.begin(), optional.end(), *type) == optional.end())
                {
                    matches = false;
                    break;
                }
            }
        }
        if (!matches)
            continue;

        candidates[candidateCount] = formation;
        ++candidateCount;
        if (candidateCount == 0x40)
            break;
    }

    if (candidateCount <= 0)
        return nullptr;

    int const product = rand() * candidateCount;
    int const index = (product + ((product >> 31) & 0x7fff)) >> 15;
    return candidates[index];
}

// FUN_06f98010. Both radius compares are ordered only (-1.0 is DAT_06fb5e84). Navmap cell:
// 133333.0 is DAT_06fbcd10, 0.25 DAT_06fbbb5c; Size and Cell are stored as float, the
// quotients are floored as doubles.
unsigned int __cdecl GetRmZoneAtPosition(CSystemInfo const* system, Vector const* position)
{
    Vector const where = *position;
    unsigned int zones[0x14];
    unsigned int zoneCount = 0;
    pub::System::InZones(system->m_SystemID, where, 1.0f, zones, 0x14, zoneCount);

    std::vector<std::pair<unsigned int, float>> named;
    if (zoneCount > 0)
        named.reserve(zoneCount);
    for (unsigned int index = 0; index < zoneCount; ++index)
    {
        unsigned int nameID = 0;
        if (pub::Zone::GetName(zones[index], nameID) == 0 && nameID != 0)
        {
            float const radius = pub::Zone::GetRadius(zones[index]);
            named.insert(named.end(), 1, std::pair<unsigned int, float>(zones[index], radius));
        }
    }

    unsigned int bestZone = 0;
    float bestRadius = -1.0f;
    for (std::vector<std::pair<unsigned int, float>>::const_iterator it = named.begin();
         it != named.end(); ++it)
    {
        if (it->second < bestRadius || bestRadius == -1.0f)
        {
            bestRadius = it->second;
            bestZone = it->first;
        }
    }
    if (bestZone != 0)
        return bestZone;

    float scale = 0.0f;
    pub::GetNavMapScale(system->m_SystemID, scale);
    float const size = 133333.0f / scale;
    float const cell = size * 0.25f;
    int const column = (int)(
        std::floor(((double)where.x + (double)size) /
                   (double)cell));
    int const row = (int)(
        std::floor(((double)where.z + (double)size) /
                   (double)cell));
    return (unsigned int)(row + column * 8 + 1);
}

// =======================================================================================
// TU63 -- NpcRankToDiff / Diff2Money
// =======================================================================================

std::map<int, std::vector<float>> g_RmNpcRankToDifficulty;   // DAT_06fd3cd4
std::map<float, int> g_RmDiff2Money;                        // DAT_06fd3cec

// FUN_06f98540 -- [RankAndFormationSizeToDifficulty] "NPCRank = rank, diff1, diff2, ...".
// A repeated rank appends to the existing entry.
void __cdecl LoadNpcRankToDifficulty(INIReader* reader)
{
    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("RankAndFormationSizeToDifficulty") || !reader->ReadValue())
            continue;
        do
        {
            if (!reader->IsValue("NPCRank"))
                continue;

            int rank = reader->GetValueInt(0);
            g_RmNpcRankToDifficulty.insert(std::make_pair(rank, std::vector<float>()));
            std::vector<float>& difficulties = g_RmNpcRankToDifficulty[rank];
            for (unsigned int index = 1; !reader->IsValueEmpty(index); ++index)
                difficulties.insert(difficulties.end(), reader->GetValueFloat(index));
        } while (reader->ReadValue());
    }
}

// FUN_06f98380: linear interpolation between the entries around Difficulty on the x87
// stack, truncated before RoundRmMoney; the money difference and lo.money are ints.
unsigned int __cdecl RmDifficultyToMoney(float difficulty)
{
    std::map<float, int>::iterator hi = g_RmDiff2Money.begin();
    while (hi != g_RmDiff2Money.end() && !(hi->first > difficulty))
        ++hi;

    if (hi == g_RmDiff2Money.end())
    {
        // Retail returns the map head node's unconstructed value slot (+0x10); the port
        // returns 0.
        return 0;
    }

    // Retail decrements begin() (FUN_06f00610, no nil check) onto the head node and reads
    // its unconstructed key/value (or, when begin() is the root, lo == hi: NaN -> 0). This
    // needs Difficulty below the first Diff2Money key (0 in DATA); the port interpolates
    // from {0, 0}.
    float loKey = 0.0f;
    int loMoney = 0;
    if (hi != g_RmDiff2Money.begin())
    {
        std::map<float, int>::iterator lo = hi;
        --lo;
        loKey = lo->first;
        loMoney = lo->second;
    }

    double fraction = ((double)difficulty - (double)loKey) /
                      ((double)hi->first - (double)loKey);
    int money = (int)(fraction * (double)(hi->second - loMoney) +
                                 (double)loMoney);
    return RoundRmMoney((unsigned int)money);
}

// TU44 FUN_06f35b50: for Amount > 100, keep the two leading decimal digits and, when the
// leading digit is below 5, add 5 (third digit >= 5) or 0 in the unit below the second.
unsigned int __cdecl RoundRmMoney(unsigned int amount)
{
    if (amount <= 100)
        return amount;

    unsigned int digits[16];
    unsigned int power = 1;
    int count = 0;
    for (; amount != 0; amount = amount / 10)
    {
        power = power * 10;
        digits[count] = amount % 10;
        ++count;
    }
    unsigned int second = (power / 10) / 10;
    amount = digits[count - 1] * (power / 10) + digits[count - 2] * second;
    if (digits[count - 1] < 5)
    {
        unsigned int third = digits[count - 3] < 5 ? 0u : 5u;
        amount = amount + third * (second / 10);
    }
    return amount;
}

// =======================================================================================
// TU63 -- all reputation groups (DAT_06fd3cb8)
// =======================================================================================

CRmAllGroupsEnumerator* g_RmAllGroups = nullptr;   // DAT_06fd3d8c

// FUN_06f98bf0
CRmAllGroupsEnumerator::CRmAllGroupsEnumerator()
    : m_Enumerated(false)
{
    g_RmAllGroups = this;
}

// FUN_06f98c90.
CRmAllGroupsEnumerator::~CRmAllGroupsEnumerator()
{
    g_RmAllGroups = nullptr;
}

// LAB_06f98c20.
char CRmAllGroupsEnumerator::Execute(unsigned int groupID)
{
    std::vector<unsigned int>::iterator it = m_Groups.begin();
    for (; it != m_Groups.end(); ++it)
    {
        if (*it == groupID)
            break;
    }
    if (it == m_Groups.end())
        m_Groups.insert(m_Groups.end(), groupID);
    return 1;
}

static CRmAllGroupsEnumerator g_RmAllGroupsInstance;   // DAT_06fd3cb8

// =======================================================================================
// TU63 -- generator root (DAT_06fd3c78)
// =======================================================================================

CRandomMissionGenerator* g_RandomMissionGenerator = nullptr;   // DAT_06fcf25c

// Published before the members are built.
CRmGeneratorRegistration::CRmGeneratorRegistration(CRandomMissionGenerator* generator)
{
    g_RandomMissionGenerator = generator;
}

// FUN_06f9fc10 (also inlined in the generator dtor, after its members).
CRmGeneratorRegistration::~CRmGeneratorRegistration()
{
    g_RandomMissionGenerator = nullptr;
}

// FUN_06f9d550. Every table is opened with FUN_06f24280 and closed only when it opened.
CRandomMissionGenerator::CRandomMissionGenerator()
    : CRmGeneratorRegistration(this)
    , m_Loaded(false)
    , m_Linked(false)
    , m_RootNodeID(0xffffffff)
{
    INIReader reader;
    if (OpenContentDataINI("RandomMissions\\NpcRankToDiff.ini", &reader))
    {
        LoadNpcRankToDifficulty(&reader);                               // FUN_06f98540
        reader.Close();
    }

    // Read inline; FUN_06fa0860 is a unique insert.
    if (OpenContentDataINI("RandomMissions\\Diff2Money.ini", &reader))
    {
        while (reader.ReadHeader())
        {
            if (!reader.IsHeader("Diff2Money") || !reader.ReadValue())
                continue;
            do
            {
                if (reader.IsValue("Diff2Money"))
                {
                    float difficulty = reader.GetValueFloat(0);
                    int money = reader.GetValueInt(1);
                    g_RmDiff2Money.insert(std::make_pair(difficulty, money));
                }
            } while (reader.ReadValue());
        }
        reader.Close();
    }

    if (OpenContentDataINI("RandomMissions\\RMLootInfo.ini", &reader))
    {
        LoadRmLootInfo(&reader);                                        // FUN_06f566a0
        reader.Close();
    }
    if (OpenContentDataINI("RandomMissions\\SolarFormations.ini", &reader))
    {
        LoadSolarFormations(&reader);                                   // FUN_06f58f30
        reader.Close();
    }
    if (OpenContentDataINI("RandomMissions\\KillableSolars.ini", &reader))
    {
        LoadKillableSolars(&reader);                                    // FUN_06f95040
        reader.Close();
    }
    if (OpenContentDataINI("RandomMissions\\VignetteCriticalLoot.ini", &reader))
    {
        LoadVignetteCriticalLoot(&reader);                              // FUN_06f95890
        reader.Close();
    }
    if (OpenContentDataINI("RandomMissions\\VignetteParams.ini", &reader))
    {
        // Called directly, not through the vtable.
        Load(&reader);
        reader.Close();
    }
}

// FUN_06f9d970; DAT_06fcf25c is cleared last by the registration base (FUN_06f9fc10).
CRandomMissionGenerator::~CRandomMissionGenerator()
{
    if (!m_Loaded)
        return;

    m_Loaded = false;
    m_Linked = false;
    m_RootNodeID = 0xffffffff;
    m_LeafNodeIDs.clear();
    m_Nodes.clear();
}

// LAB_06f9f600 (vtable slot 2); the map clear is inlined (FUN_06fa38c0 / FUN_06fa3470).
void CRandomMissionGenerator::Unload()
{
    m_Loaded = false;
    m_Linked = false;
    m_RootNodeID = 0xffffffff;
    m_LeafNodeIDs.clear();
    m_Nodes.clear();
}

// FUN_06f9ecb0 (vtable slot 1). The node headers run an inline copy of LAB_06f99e40; any
// other header still inserts a default node keyed -1. FUN_06fa0e70 is a unique insert: an
// existing key keeps its node.
void CRandomMissionGenerator::Load(INIReader* reader)
{
    while (reader->ReadHeader())
    {
        CRmVignetteNode node;
        if (reader->IsHeader("DecisionNode") || reader->IsHeader("DocumentationNode") ||
            reader->IsHeader("DataNode"))
        {
            node.Load(reader);
        }
        m_Nodes.insert(std::make_pair(node.m_NodeID, node));
    }
    Link();                                                             // FUN_06f9dd50
    m_Loaded = true;
}

// FUN_06f9dd50. The parent pass goes through map operator[] (FUN_06f9fc20), so a child id
// with no node of its own gets a default node (NodeId -1) inserted; afterwards every child
// id is a key and the later finds always hit.
void CRandomMissionGenerator::Link()
{
    if (m_Linked)
        return;

    for (std::map<unsigned int, CRmVignetteNode>::iterator it = m_Nodes.begin();
         it != m_Nodes.end(); ++it)
    {
        CRmVignetteNode& parent = it->second;
        for (unsigned int index = 0; index < parent.m_Children.size(); ++index)
        {
            CRmVignetteNode& child = m_Nodes[parent.m_Children[index]];
            child.m_Parents.insert(child.m_Parents.end(), parent.m_NodeID);  // FUN_06eb5770
        }
    }

    m_RootNodeID = m_Nodes.begin()->first;
    for (;;)
    {
        CRmVignetteNode& node = m_Nodes.find(m_RootNodeID)->second;           // FUN_06f7b0f0
        if (node.m_Parents.empty())
            break;
        m_RootNodeID = node.m_Parents[0];
    }

    for (std::map<unsigned int, CRmVignetteNode>::iterator it = m_Nodes.begin();
         it != m_Nodes.end(); ++it)
    {
        CRmVignetteNode& node = it->second;
        if (node.m_Implemented)
            continue;
        for (unsigned int index = 0; index < node.m_Children.size(); ++index)
        {
            CRmVignetteNode& child = m_Nodes.find(node.m_Children[index])->second;
            if (child.m_Implemented)
            {
                child.m_Implemented = false;
                DisableChildren(&child.m_Children);
            }
        }
    }

    for (std::map<unsigned int, CRmVignetteNode>::iterator it = m_Nodes.begin();
         it != m_Nodes.end(); ++it)
    {
        CRmVignetteNode& node = it->second;
        if (node.m_Implemented && node.m_Children.empty())
            m_LeafNodeIDs.insert(m_LeafNodeIDs.end(), node.m_NodeID);        // FUN_06f937c0
    }

    PropagateDifficultyWindows(m_RootNodeID);
    m_Linked = true;
}

// FUN_06f9da60.
void CRandomMissionGenerator::DisableChildren(std::vector<unsigned int> const* childIDs)
{
    for (unsigned int index = 0; index < childIDs->size(); ++index)
    {
        CRmVignetteNode& child = m_Nodes.find((*childIDs)[index])->second;
        if (child.m_Implemented)
        {
            child.m_Implemented = false;
            DisableChildren(&child.m_Children);
        }
    }
}

// FUN_06f9dad0. The equal-window search of an empty list is retail's (it never matches).
// The recursion goes into the child's NodeId (map node +0x18), not the child id. Children
// created by Link's operator[] carry NodeId -1 there; retail then searches -1 (and reads the
// map head node when no key -1 exists).
void CRandomMissionGenerator::PropagateDifficultyWindows(unsigned int nodeID)
{
    CRmVignetteNode& node = m_Nodes.find(nodeID)->second;
    if (node.m_Windows.m_Windows.empty())
    {
        bool found = false;
        for (std::list<CRmDifficultyWindow>::iterator it = node.m_Windows.m_Windows.begin();
             it != node.m_Windows.m_Windows.end(); ++it)
        {
            if (it->Equals(&node.m_Params.m_Difficulty))
            {
                found = true;
                break;
            }
        }
        if (!found)
            node.m_Windows.PushBack(&node.m_Params.m_Difficulty);
    }

    for (unsigned int index = 0; index < node.m_Children.size(); ++index)
    {
        CRmVignetteNode& child = m_Nodes.find(node.m_Children[index])->second;

        CRmDifficultyWindowList shifted;                                // FUN_06fa0350 copy
        shifted.m_Windows = node.m_Windows.m_Windows;
        if (shifted.m_Windows.empty())
        {
            shifted.AddUnique(&child.m_Params.m_Difficulty);
        }
        else
        {
            for (std::list<CRmDifficultyWindow>::iterator it = shifted.m_Windows.begin();
                 it != shifted.m_Windows.end(); ++it)
            {
                it->Add(&child.m_Params.m_Difficulty);
            }
        }
        for (std::list<CRmDifficultyWindow>::iterator it = shifted.m_Windows.begin();
             it != shifted.m_Windows.end(); ++it)
        {
            child.m_Windows.AddUnique(&*it);
        }

        PropagateDifficultyWindows(child.m_NodeID);
    }
}

// =======================================================================================
// TU63 -- vignette node pieces
// =======================================================================================

CRmDifficultyWindow::CRmDifficultyWindow()
    : m_Min(0.0f)
    , m_Max(0.0f)
{
}

// FUN_06f9d500
CRmDifficultyWindow::CRmDifficultyWindow(float inMin, float inMax)
    : m_Min(inMin)
    , m_Max(inMax)
{
}

// LAB_06f9cff0 (sdtor).
CRmDifficultyWindow::~CRmDifficultyWindow()
{
}

// LAB_06f9cfa0. Unordered -> false.
bool CRmDifficultyWindow::IsInRange(float difficulty) const
{
    return m_Min <= difficulty && difficulty <= m_Max;
}

// LAB_06f98cc0; all three tests go through vtable slot 1.
bool CRmDifficultyWindow::Overlaps(CRmDifficultyWindow const* other) const
{
    if (IsInRange(other->m_Min))
        return true;
    if (IsInRange(other->m_Max))
        return true;
    if (other->IsInRange(m_Min))
        return true;
    return false;
}

// LAB_06f98d10: "difficulty = min, max".
void CRmDifficultyWindow::Parse(INIReader* reader)
{
    m_Min = reader->GetValueFloat(0);
    m_Max = reader->GetValueFloat(1);
}

// LAB_06f9cfd0
void CRmDifficultyWindow::Set(float inMin, float inMax)
{
    m_Min = inMin;
    m_Max = inMax;
}

// FUN_06f98dc0. Unordered -> false.
bool CRmDifficultyWindow::Equals(CRmDifficultyWindow const* other) const
{
    return other->m_Min == m_Min && other->m_Max == m_Max;
}

// FUN_06f9dcb0.
void CRmDifficultyWindow::Add(CRmDifficultyWindow const* other)
{
    m_Min = other->m_Min + m_Min;
    m_Max = other->m_Max + m_Max;
}

// FUN_06f9dcd0.
CRmDifficultyWindowList::~CRmDifficultyWindowList()
{
}

// FUN_06f98d40.
void CRmDifficultyWindowList::AddUnique(CRmDifficultyWindow const* window)
{
    for (std::list<CRmDifficultyWindow>::iterator it = m_Windows.begin(); it != m_Windows.end();
         ++it)
    {
        if (window->m_Min == it->m_Min && window->m_Max == it->m_Max)
            return;
    }
    m_Windows.push_back(*window);                                         // FUN_06fa4160
}

// FUN_06f9f860.
void CRmDifficultyWindowList::PushBack(CRmDifficultyWindow const* window)
{
    m_Windows.push_back(*window);
}

RmOfferTextEntry::RmOfferTextEntry()
    : strID(0)
    , form(RM_OFFER_TEXT_DEFAULT)
{
}

// Inlined in FUN_06f998c0.
CRmOfferText::CRmOfferText()
    : m_Append(false)
{
}

// FUN_06f99010. From value 1 on: a numeric token is the entry's StrId, followed by parameter
// names; the first name not in g_RmTextParamNames closes the entry and is read again as the
// first token of the next one. A non-numeric token ("singular" / "plural" / anything else)
// leaves the entry open.
void CRmOfferText::Parse(INIReader* reader)
{
    char const* mode = reader->GetValueString(0);
    if (_stricmp(mode, "append") == 0)
        m_Append = true;
    else if (_stricmp(mode, "replace") == 0)
        m_Append = false;

    unsigned int index = 1;
    bool newEntry = true;
    RmOfferTextEntry* entry = nullptr;
    while (!reader->IsValueEmpty(index))
    {
        if (newEntry)
        {
            newEntry = false;
            m_Entries.insert(m_Entries.end(), RmOfferTextEntry());         // FUN_06fa1eb0
            entry = &m_Entries.back();
        }

        char const* token = reader->GetValueString(index);
        if (MsvcrtAtoi(token) != 0)
        {
            entry->strID = reader->GetValueInt(index);
            ++index;
            while (!reader->IsValueEmpty(index))
            {
                char const* name = reader->GetValueString(index);
                int row = 0;
                for (; row < 15; ++row)
                {
                    if (g_RmTextParamNames[row].name != nullptr &&
                        _stricmp(name, g_RmTextParamNames[row].name) == 0)
                        break;
                }
                if (row == 15)
                    break;
                entry->params.insert(entry->params.end(), g_RmTextParamNames[row].value);
                ++index;
            }
            newEntry = true;
        }
        else
        {
            if (_stricmp(token, "singular") == 0)
                entry->form = RM_OFFER_TEXT_SINGULAR;
            else if (_stricmp(token, "plural") == 0)
                entry->form = RM_OFFER_TEXT_PLURAL;
            ++index;
        }
    }
}

// LAB_06f99390.
bool CRmOfferText::IsEmpty() const
{
    return m_Entries.empty();
}

// FUN_06f993c0. Form 1 (singular) / 2 (plural) entries build only when the group named by
// their parameter 1 (offer group) or 2 (hostile group) matches; Form 3 always builds, any
// other Form is skipped.
void CRmOfferText::Build(bool offerGroupSingular, bool hostileGroupSingular, FmtStr* out,
                         IRmTextParamSource* source)
{
    bool const flag1 = offerGroupSingular;
    bool const flag2 = hostileGroupSingular;
    for (std::vector<RmOfferTextEntry>::iterator entry = m_Entries.begin(); entry != m_Entries.end();
         ++entry)
    {
        bool const has1 = std::find(entry->params.begin(), entry->params.end(), 1) !=
                           entry->params.end();
        bool build = false;
        if (entry->form == RM_OFFER_TEXT_SINGULAR)
        {
            if (has1 && flag1)
                build = true;
            else if (std::find(entry->params.begin(), entry->params.end(), 2) !=
                     entry->params.end())
                build = flag2;
        }
        else if (entry->form == RM_OFFER_TEXT_PLURAL)
        {
            if (has1 && !flag1)
                build = true;
            else if (std::find(entry->params.begin(), entry->params.end(), 2) !=
                     entry->params.end())
                build = !flag2;
        }
        else if (entry->form == RM_OFFER_TEXT_DEFAULT)
        {
            build = true;
        }
        if (!build)
            continue;

        FmtStr part;
        part.BeginMadLib((unsigned int)entry->strID);
        for (std::vector<int>::iterator param = entry->params.begin();
             param != entry->params.end(); ++param)
            source->GetTextParam(*param, &part);
        part.EndMadLib();
        out->AppendFmtStr(part);
    }
}

// FUN_06f99560. A repeated objective re-parses the existing text. Retail quirk: an unknown
// name uses the stack slot holding this (the saved ECX) as the key.
char CRmObjectiveText::Parse(INIReader* reader, unsigned int index)
{
    char const* name = reader->GetValueString(index);
    int objective = 0;
    if (_stricmp(name, "guide_to_main_battle") == 0)
        objective = RM_OBJ_GUIDE_TO_MAIN_BATTLE;
    else if (_stricmp(name, "guide_to_pre_battle") == 0)
        objective = RM_OBJ_GUIDE_TO_PRE_BATTLE;
    else if (_stricmp(name, "guide_to_main_from_pre") == 0)
        objective = RM_OBJ_GUIDE_TO_MAIN_FROM_PRE;
    else if (_stricmp(name, "kill_big_solar") == 0)
        objective = RM_OBJ_KILL_BIG_SOLAR;
    else if (_stricmp(name, "kill_other_solars") == 0)
        objective = RM_OBJ_KILL_OTHER_SOLARS;
    else if (_stricmp(name, "pb_kill_ships") == 0)
        objective = RM_OBJ_PB_KILL_SHIPS;
    else if (_stricmp(name, "pb_kill_big_ships") == 0)
        objective = RM_OBJ_PB_KILL_BIG_SHIPS;
    else if (_stricmp(name, "pb_dont_kill_ships") == 0)
        objective = RM_OBJ_PB_DONT_KILL_SHIPS;
    else if (_stricmp(name, "mb_kill_ships") == 0)
        objective = RM_OBJ_MB_KILL_SHIPS;
    else if (_stricmp(name, "mb_kill_big_ships") == 0)
        objective = RM_OBJ_MB_KILL_BIG_SHIPS;
    else if (_stricmp(name, "mb_dont_kill_ships") == 0)
        objective = RM_OBJ_MB_DONT_KILL_SHIPS;
    else if (_stricmp(name, "return_to_battle") == 0)
        objective = RM_OBJ_RETURN_TO_BATTLE;
    else if (_stricmp(name, "destroy_loot") == 0)
        objective = RM_OBJ_DESTROY_LOOT;
    else if (_stricmp(name, "tractor_loot") == 0)
        objective = RM_OBJ_TRACTOR_LOOT;
    else if (_stricmp(name, "return_loot") == 0)
        objective = RM_OBJ_RETURN_LOOT;
    else if (_stricmp(name, "jettison_loot") == 0)
        objective = RM_OBJ_JETTISON_LOOT;
    else
        objective = (int)reinterpret_cast<intptr_t>(this);

    std::pair<std::map<int, CRmParamText>::iterator, bool> inserted =
        m_Texts.insert(std::make_pair(objective, CRmParamText()));
    inserted.first->second.Parse(reader, index + 1);
    return 0;
}

// Inlined in FUN_06f98df0.
RmCommLine::RmCommLine()
    : speaker(1)
    , length(0)
{
    text[0] = '\0';
}

// Inlined in FUN_06f998c0.
RmCommSequence::RmCommSequence()
    : m_Trigger(0)
    , m_Target(1)
    , Field_0x08(0.0f)
    , m_MinDelay(0.0f)
    , m_MaxDelay(0.0f)
{
}

// FUN_06f98df0: "comm_sequence = trigger, target, f, f, f, {speaker, text}...". No name
// match keeps the default. For triggers 13..16 an unordered m_MaxDelay is not clamped, an
// unordered m_MinDelay is.
void RmCommSequence::Parse(INIReader* reader)
{
    char const* triggerName = reader->GetValueString(0);
    for (int row = 0; row < 17; ++row)
    {
        if (g_RmCommTriggerNames[row].name != nullptr &&
            _stricmp(triggerName, g_RmCommTriggerNames[row].name) == 0)
        {
            m_Trigger = g_RmCommTriggerNames[row].value;
            break;
        }
    }
    char const* targetName = reader->GetValueString(1);
    for (int row = 0; row < 12; ++row)
    {
        if (g_RmCommTargetNames[row].name != nullptr &&
            _stricmp(targetName, g_RmCommTargetNames[row].name) == 0)
        {
            m_Target = g_RmCommTargetNames[row].value;
            break;
        }
    }
    Field_0x08 = reader->GetValueFloat(2);
    m_MinDelay = reader->GetValueFloat(3);
    m_MaxDelay = reader->GetValueFloat(4);
    if (m_Trigger == RM_COMM_GLOBAL_SUCCESS || m_Trigger == RM_COMM_GLOBAL_FAIL_COMBAT_RANGE ||
        m_Trigger == RM_COMM_GLOBAL_FAIL_DESTROYED_CRITICAL_LOOT || m_Trigger == RM_COMM_GLOBAL_FAIL_OTHER)
    {
        if (m_MaxDelay > 5.0f)
        {
            m_MaxDelay = 5.0f;
            if (!(m_MinDelay < 5.0f))
                m_MinDelay = 5.0f;
        }
    }

    unsigned int index = 5;
    while (!reader->IsValueEmpty(index))
    {
        m_Lines.insert(m_Lines.end(), RmCommLine());
        RmCommLine& line = m_Lines.back();
        char const* speakerName = reader->GetValueString(index);
        ++index;
        for (int row = 0; row < 12; ++row)
        {
            if (g_RmCommTargetNames[row].name != nullptr &&
                _stricmp(speakerName, g_RmCommTargetNames[row].name) == 0)
            {
                line.speaker = g_RmCommTargetNames[row].value;
                break;
            }
        }
        char const* lineText = reader->GetValueString(index);
        ++index;
        if (lineText == nullptr)
        {
            line.length = 0;
            line.text[0] = '\0';
        }
        else
        {
            unsigned int length = (unsigned int)strlen(lineText);
            if (length >= 0x40)
                length = 0x3f;
            memcpy(line.text, lineText, length);
            line.text[length] = '\0';
            line.length = length;
        }
    }
}

// FUN_06f9efb0
CRmVignetteParams::CRmVignetteParams()
    : m_Weight(0.0f)
    , m_AllowableZoneTypes(VIGNETTE_ZONE_OPEN | VIGNETTE_ZONE_FIELD | VIGNETTE_ZONE_EXCLUSION)
{
}

// FUN_06f9f100
CRmVignetteParams::~CRmVignetteParams()
{
}

// "offer_group" / "hostile_group" of FUN_06f998c0: "all" enumerates every group once into
// DAT_06fd3cb8.
static void ParseRmReputationGroups(INIReader* reader, std::vector<unsigned int>* groups)
{
    if (_stricmp(reader->GetValueString(0), "all") == 0)
    {
        CRmAllGroupsEnumerator* allGroups = g_RmAllGroups;
        if (!allGroups->m_Enumerated)
        {
            pub::Reputation::EnumerateGroups(*allGroups);
            allGroups->m_Enumerated = true;
        }
        *groups = allGroups->m_Groups;
        return;
    }
    // One out-slot for every value; GetReputationGroup writes it on both paths (the id or
    // -1), so its initial value is never read.
    unsigned int groupID = 0;
    for (unsigned int index = 0; !reader->IsValueEmpty(index); ++index)
    {
        pub::Reputation::GetReputationGroup(groupID, reader->GetValueString(index));
        RmInsertUnique(groups, groupID);
    }
}

// FUN_06f998c0 (vtable slot 1): 1 when the key was one of this block's.
char CRmVignetteParams::ParseKey(INIReader* reader)
{
    if (reader->IsValue("weight"))
    {
        m_Weight = reader->GetValueFloat(0);
        return 1;
    }
    if (reader->IsValue("offer_text"))
    {
        // FUN_06fa2db0 appends a {m_Append 0, []} element, then its slot 0 parses.
        m_OfferTexts.insert(m_OfferTexts.end(), CRmOfferText());
        m_OfferTexts.back().Parse(reader);
        return 1;
    }
    if (reader->IsValue("objective_text"))
    {
        m_ObjectiveText.Parse(reader, 0);
        return 1;
    }
    if (reader->IsValue("failure_text"))
    {
        m_FailureText.Parse(reader, 0);
        return 1;
    }
    if (reader->IsValue("reward_text"))
    {
        m_RewardText.Parse(reader, 0);
        return 1;
    }
    if (reader->IsValue("difficulty"))
    {
        m_Difficulty.Parse(reader);
        return 1;
    }
    if (reader->IsValue("offer_group"))
    {
        ParseRmReputationGroups(reader, &m_OfferGroups);
        return 1;
    }
    if (reader->IsValue("hostile_group"))
    {
        ParseRmReputationGroups(reader, &m_HostileGroups);
        return 1;
    }
    if (reader->IsValue("comm_sequence"))
    {
        m_CommSequences.insert(m_CommSequences.end(), RmCommSequence());
        m_CommSequences.back().Parse(reader);
        return 1;
    }
    if (!reader->IsValue("allowable_zone_types"))
        return 0;

    m_AllowableZoneTypes = 0;
    for (unsigned int index = 0; !reader->IsValueEmpty(index); ++index)
    {
        if (_stricmp(reader->GetValueString(index), "open") == 0)
            m_AllowableZoneTypes = m_AllowableZoneTypes | VIGNETTE_ZONE_OPEN;
        else if (_stricmp(reader->GetValueString(index), "field") == 0)
            m_AllowableZoneTypes = m_AllowableZoneTypes | VIGNETTE_ZONE_FIELD;
        else if (_stricmp(reader->GetValueString(index), "exclusion") == 0)
            m_AllowableZoneTypes = m_AllowableZoneTypes | VIGNETTE_ZONE_EXCLUSION;
    }
    return 1;
}

// Inlined in FUN_06f9ecb0 and FUN_06f9fc20.
CRmVignetteNode::CRmVignetteNode()
    : m_NodeID(0xffffffff)
    , m_Implemented(true)
    , m_FirstChildChance(-1.0f)
{
    m_Nickname.Clear();
}

// LAB_06f99e40 (vtable slot 0).
void CRmVignetteNode::Load(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (!ParseCommonKey(reader))
            m_Params.ParseKey(reader);
    }
    if (m_Params.m_Weight == 0.0f)
        m_Params.m_Weight = 1.0f;
}

// FUN_06f99d60.
bool CRmVignetteNode::ParseCommonKey(INIReader* reader)
{
    if (reader->IsValue("node_id"))
    {
        m_NodeID = (unsigned int)reader->GetValueInt(0);
        return true;
    }
    if (reader->IsValue("child_node"))
    {
        unsigned int childID = (unsigned int)reader->GetValueInt(0);
        m_Children.insert(m_Children.end(), childID);
        return true;
    }
    if (reader->IsValue("implemented"))
    {
        m_Implemented = reader->GetValueBool(0);
        return true;
    }
    if (reader->IsValue("nickname") || reader->IsValue("documentation"))
    {
        m_Nickname.m_ID = CreateID(reader->GetValueString());
        return true;
    }
    return false;
}

static CRandomMissionGenerator g_RandomMissionGeneratorInstance;   // DAT_06fd3c78

// =======================================================================================
// TU63 -- offer request, tree path, path filters
// =======================================================================================

// FUN_06f9cac0.
RmOfferQuery::RmOfferQuery()
    : offerGroup(-1)
    , enemyGroup(0xffffffff)
    , reward(0)
    , repReward(0.0f)
    , repHit(0.0f)
    , offerBase(0)
    , difficulty(0.0f)
    , objectiveZone(0)
    , playerID(0)
    , destSys(0)
{
    objectivePos = {0.0f, 0.0f, 0.0f};
}

// LAB_06f99ea0. No length check on the 0x400-byte stack buffer, as in retail.
void CRmTreePath::Save(FILE* file)
{
    char text[0x400];
    unsigned int length = 0;
    for (std::vector<char>::const_iterator it = m_Bits.begin(); it != m_Bits.end(); ++it)
    {
        text[length] = (*it == 0) ? 'F' : 'T';
        ++length;
    }
    text[length] = '\0';
    fprintf(file, "tree_path = %s\n", text);
}

// FUN_06f99f10. The repeated is_value test is retail's.
void CRmTreePath::Load(INIReader* reader)
{
    if (!reader->IsValue("tree_path"))
        return;
    m_Bits.clear();

    char text[0x400];
    unsigned int length = 0;
    if (reader->IsValue("tree_path"))
    {
        char const* value = reader->GetValueString(0);
        if (value != nullptr)
        {
            length = (unsigned int)strlen(value);
            if (length >= 0x400)
                length = 0x3ff;
            memcpy(text, value, length);
            text[length] = '\0';
        }
    }
    for (unsigned int index = 0; index < length; ++index)
        m_Bits.insert(m_Bits.end(), (char)(text[index] == 'T' ? 1 : 0));
}

// Inlined at 06f9e9e0.
CRmPathFilter::CRmPathFilter()
    : m_RandomMission(false)
    , m_DestroySolars(false)
    , m_Assassinate(false)
    , m_DestroyShips(false)
    , m_LootItem(false)
{
}

// FUN_06ea1450.
int CRmPathFilter::Slot00() const
{
    return 0;
}

// FUN_06f9a170: random_mission does not count.
bool CRmPathFilter::HasMissionType() const
{
    return m_DestroySolars || m_Assassinate || m_DestroyShips || m_LootItem;
}

// FUN_06f9a1a0: only a taken branch (Bit != 0) is looked at. The unused IsEmpty call is
// retail's.
bool CRmPathFilter::ApplyNode(CRmVignetteNode const* node, char bit)
{
    if (bit == 0)
        return false;
    IDString const& nickname = node->m_Nickname;
    if (nickname.m_ID == CreateID("random_mission"))
    {
        m_RandomMission = true;
        return true;
    }
    if (nickname.m_ID == CreateID("destroy_solars_mission"))
    {
        m_DestroySolars = true;
        return true;
    }
    if (nickname.m_ID == CreateID("assassinate_mission"))
    {
        m_Assassinate = true;
        return true;
    }
    if (nickname.m_ID == CreateID("destroy_ships_mission"))
    {
        m_DestroyShips = true;
        return true;
    }
    if (nickname.m_ID == CreateID("loot_item_mission"))
    {
        m_LootItem = true;
        return true;
    }
    nickname.IsEmpty();
    return false;
}

// FUN_06f9a270. Destroy-ships and loot-item start with every flag cleared, unlike the other
// two.
CRmPathFilter* CRmPathFilter::Specialize() const
{
    if (m_DestroySolars)
    {
        CRmDestroySolarsFilter* filter = new CRmDestroySolarsFilter();
        filter->m_RandomMission = m_RandomMission;
        filter->m_DestroySolars = m_DestroySolars;
        filter->m_Assassinate = m_Assassinate;
        filter->m_DestroyShips = m_DestroyShips;
        filter->m_LootItem = m_LootItem;
        return filter;
    }
    if (m_Assassinate)
    {
        CRmAssassinateFilter* filter = new CRmAssassinateFilter();
        filter->m_RandomMission = m_RandomMission;
        filter->m_DestroySolars = m_DestroySolars;
        filter->m_Assassinate = m_Assassinate;
        filter->m_DestroyShips = m_DestroyShips;
        filter->m_LootItem = m_LootItem;
        return filter;
    }
    if (m_DestroyShips)
        return new CRmDestroyShipsFilter();
    if (m_LootItem)
        return new CRmLootItemFilter();
    return nullptr;
}

// LAB_06f9a430 (byte table 06f9a458): parameters 1..3 (OFFER_GROUP, HOSTILE_GROUP,
// BIG_SOLAR) and 9..13 (FACTION_HIT .. TARGET_ZONE).
bool CRmPathFilter::SupportsTextParam(int param) const
{
    unsigned int const index = (unsigned int)param - 1;
    if (index > 0xc)
        return false;
    return index <= 2 || index >= 8;
}

// Inlined at 06f9a2aa / 06f9a6aa.
CRmDestroySolarsFilter::CRmDestroySolarsFilter()
    : m_BigSolar(false)
    , m_PkBigSolar(false)
    , m_DefensiveSolars(false)
    , m_PkDefensiveSolars(false)
    , m_Cavalry(false)
    , m_HostileShips(false)
    , m_PkHostileShips(false)
    , m_HostileShipsAtInstallation(false)
    , m_HostileShipsAfter30S(false)
    , m_HostileWaves(false)
    , m_FriendlyShips(false)
    , m_FriendlyShipsAtInstallation(false)
    , m_FriendlyShipsAfter30S(false)
    , m_FriendlyWaves(false)
{
}

// FUN_06f06190.
bool CRmDestroySolarsFilter::HasMissionType() const
{
    return m_Cavalry;
}

// LAB_06f9a470: the names are in field order (+0x0c..+0x19). The unused IsEmpty call is
// retail's.
bool CRmDestroySolarsFilter::ApplyNode(CRmVignetteNode const* node, char bit)
{
    static char const* const names[14] = {
        "big_solar", "pk_big_solar", "defensive_solars", "pk_defensive_solars", "cavalry",
        "hostile_ships", "pk_hostile_ships", "hostile_ships_at_installation",
        "hostile_ships_after_30_s", "hostile_waves", "friendly_ships",
        "friendly_ships_at_installation", "friendly_ships_after_30_s", "friendly_waves",
    };
    bool* const flags[14] = {
        &m_BigSolar, &m_PkBigSolar, &m_DefensiveSolars, &m_PkDefensiveSolars, &m_Cavalry,
        &m_HostileShips, &m_PkHostileShips, &m_HostileShipsAtInstallation,
        &m_HostileShipsAfter30S, &m_HostileWaves, &m_FriendlyShips,
        &m_FriendlyShipsAtInstallation, &m_FriendlyShipsAfter30S, &m_FriendlyWaves,
    };

    if (bit == 0)
        return false;
    IDString const& nickname = node->m_Nickname;
    for (int index = 0; index < 14; ++index)
    {
        if (nickname.m_ID == CreateID(names[index]))
        {
            *flags[index] = true;
            return true;
        }
    }
    if (nickname.m_ID == CreateID("branch"))
        return true;
    nickname.IsEmpty();
    return false;
}

// FUN_06f9a690: the cavalry filter starts with every flag cleared, base flags included.
CRmPathFilter* CRmDestroySolarsFilter::Specialize() const
{
    if (!m_Cavalry)
        return nullptr;
    return new CRmCavalryFilter();
}

// FUN_06f9abe0 (byte tables 06f9ac50 / 06f9ac70).
bool CRmDestroySolarsFilter::SupportsTextParam(int param) const
{
    switch (param)
    {
    case RM_TEXT_PARAM_OFFER_GROUP:
        return false;
    case RM_TEXT_PARAM_OTHER_SOLAR:
        return m_PkBigSolar;
    case RM_TEXT_PARAM_CRITICAL_LOOT:
        return m_PkDefensiveSolars;
    case 22:
        return m_PkHostileShips;
    case 24:
        return !m_PkHostileShips;
    default:
        return CRmPathFilter::SupportsTextParam(param);
    }
}

// Slot 6 of 06fbd034 / 06fbd164, LAB_06ee9e10 (ICF-shared).
int CRmDestroySolarsFilter::Slot06() const
{
    return 1;
}

// FUN_06ea1480.
bool CRmCavalryFilter::HasMissionType() const
{
    return false;
}

// FUN_06f9a6f0.
bool CRmCavalryFilter::ApplyNode(CRmVignetteNode const* /*Node*/, char /*Bit*/)
{
    return false;
}

// FUN_06ea1480.
bool CRmDestroyShipsFilter::HasMissionType() const
{
    return false;
}

// FUN_06f9a6f0.
bool CRmDestroyShipsFilter::ApplyNode(CRmVignetteNode const* /*Node*/, char /*Bit*/)
{
    return false;
}

// FUN_06ea1480.
bool CRmLootItemFilter::HasMissionType() const
{
    return false;
}

// FUN_06f9a6f0.
bool CRmLootItemFilter::ApplyNode(CRmVignetteNode const* /*Node*/, char /*Bit*/)
{
    return false;
}

// Node names of LAB_06f9b3f0 in flag order (+0x0c..+0x26).
char const* const g_RmAssassinateNodeNames[RM_ASN_NODE_COUNT] = {
    "assassinate_ship", "assassinate_solar", "target_drops_critical_loot", "bring_back_loot",
    "tractor_in_loot", "destroy_loot", "target_spawns_with_wave", "pre_battle",
    "target_spawns_at_pre_battle", "pre_battle_non_target_wave", "pre_battle_wave_runs",
    "pk_pre_battle_wave", "target_runs_to_main_battle", "main_battle",
    "defensive_solars_at_main_battle", "target_spawns_at_main_battle",
    "main_battle_non_target_wave", "wave_just_after_main_battle_starts",
    "continuous_reenforcements", "pk_all_ships", "pre_battle_wave_1", "pre_battle_wave_2",
    "main_battle_wave_1", "main_battle_wave_2", "friendly_ships_at_main_battle",
    "friendly_ships_after_30_s", "friendly_ships_come_in_to_whoop_up",
};

// FUN_06f9b390.
CRmAssassinateFilter::CRmAssassinateFilter()
{
    for (int index = 0; index < RM_ASN_NODE_COUNT; ++index)
        m_Flags[index] = false;
}

// LAB_06f9a400.
int CRmAssassinateFilter::Slot00() const
{
    return m_Flags[RM_ASN_ASSASSINATE_SHIP] ? 2 : 3;
}

// FUN_06ea1480.
bool CRmAssassinateFilter::HasMissionType() const
{
    return false;
}

// FUN_06f9b3f0: same shape as LAB_06f9a470; the unused IsEmpty call is retail's.
bool CRmAssassinateFilter::ApplyNode(CRmVignetteNode const* node, char bit)
{
    if (bit == 0)
        return false;
    IDString const& nickname = node->m_Nickname;
    for (int index = 0; index < RM_ASN_NODE_COUNT; ++index)
    {
        if (nickname.m_ID == CreateID(g_RmAssassinateNodeNames[index]))
        {
            m_Flags[index] = true;
            return true;
        }
    }
    if (nickname.m_ID == CreateID("branch"))
        return true;
    nickname.IsEmpty();
    return false;
}

// FUN_06ea1450 (slot 3).
CRmPathFilter* CRmAssassinateFilter::Specialize() const
{
    return nullptr;
}

// FUN_06f9ba50 (byte table 06f9bac4).
bool CRmAssassinateFilter::SupportsTextParam(int param) const
{
    switch (param)
    {
    case RM_TEXT_PARAM_OFFER_GROUP:
    case RM_TEXT_PARAM_BIG_SOLAR:
    case 19:
        return m_Flags[RM_ASN_PRE_BATTLE];
    case 20:
        return m_Flags[RM_ASN_TARGET_SPAWNS_AT_PRE_BATTLE];
    case RM_TEXT_PARAM_OTHER_SOLAR:
    case RM_TEXT_PARAM_CRITICAL_LOOT:
    case 21:
    case 24:
        return false;
    case 22:
        return m_Flags[RM_ASN_TARGET_SPAWNS_AT_MAIN_BATTLE] && m_Flags[RM_ASN_MAIN_BATTLE_NON_TARGET_WAVE];
    case 23:
        return m_Flags[RM_ASN_TARGET_SPAWNS_AT_MAIN_BATTLE];
    default:
        return CRmPathFilter::SupportsTextParam(param);
    }
}

// =======================================================================================
// TU63 -- offer node and tree path choice
// =======================================================================================

namespace
{
    // {path, weight} entry of the tree path pick (8 bytes; a plain vector local in retail).
    struct RmWeightedPath
    {
        CRmTreePath* path;
        float weight;
    };
}

// FUN_06f9cb00. The candidates are a Common weighted_vector<unsigned int>; its Pick is
// inlined in retail. The leaf lookup has no end check, as retail.
unsigned int CRandomMissionGenerator::PickOfferNode(RmOfferQuery const* query)
{
    WeightedVector<unsigned int> candidates;
    unsigned int const offerGroup = (unsigned int)query->offerGroup;
    for (std::vector<unsigned int>::const_iterator leafIt = m_LeafNodeIDs.begin();
         leafIt != m_LeafNodeIDs.end(); ++leafIt)
    {
        CRmVignetteNode const& node = m_Nodes.find(*leafIt)->second;
        std::vector<unsigned int> const& offerGroups = node.m_Params.m_OfferGroups;
        if (std::find(offerGroups.begin(), offerGroups.end(), offerGroup) == offerGroups.end())
            continue;
        std::vector<unsigned int> const& hostileGroups = node.m_Params.m_HostileGroups;
        if (std::find(hostileGroups.begin(), hostileGroups.end(), query->enemyGroup) ==
            hostileGroups.end())
            continue;
        float const difficulty = query->difficulty;
        for (std::list<CRmDifficultyWindow>::const_iterator window = node.m_Windows.m_Windows.begin();
             window != node.m_Windows.m_Windows.end(); ++window)
        {
            if (!window->IsInRange(difficulty))
                continue;

            candidates.m_Items.insert(candidates.m_Items.end(), 1,
                                    std::pair<unsigned int, float>(node.m_NodeID,
                                                                   node.m_Params.m_Weight));
            break;
        }
    }

    if (candidates.m_Items.empty())
        return 0xffffffff;

    std::pair<unsigned int, float> const* picked = candidates.Pick();
    if (picked != candidates.m_Items.data() + candidates.m_Items.size())
        return picked->first;
    // Retail returns the dword after the last candidate (undefined); the port returns -1. A
    // zero sum is unreachable while every node weight is forced non-zero (FUN_06f99e40), a
    // run past the end only through float rounding.
    return 0xffffffff;
}

// FUN_06f9cd00. The decision bits of the current branch live in the function-static list
// DAT_06fd3ca8 (guard DAT_06fd3cb4 bit 0, atexit FUN_06f9d010). Node lookups have no end
// check, as retail.
void CRandomMissionGenerator::CollectTreePaths(std::vector<CRmTreePath>* outPaths,
                                               unsigned int nodeID, CRmDifficultyWindow window,
                                               int offerGroup)
{
    static std::list<char> choices;

    CRmVignetteNode const& node = m_Nodes.find(nodeID)->second;
    if (node.m_Parents.empty())
    {
        outPaths->insert(outPaths->end(), CRmTreePath());
        std::vector<char>& bits = outPaths->back().m_Bits;
        for (std::list<char>::const_iterator it = choices.begin(); it != choices.end(); ++it)
            bits.insert(bits.end(), *it);
        return;
    }

    for (std::vector<unsigned int>::const_iterator parentIt = node.m_Parents.begin();
         parentIt != node.m_Parents.end(); ++parentIt)
    {
        CRmVignetteNode const& parent = m_Nodes.find(*parentIt)->second;
        char const bit = (parent.m_Children.front() == nodeID) ? 1 : 0;

        std::list<CRmDifficultyWindow>::const_iterator parentWindow =
            parent.m_Windows.m_Windows.begin();
        while (parentWindow != parent.m_Windows.m_Windows.end() && !parentWindow->Overlaps(&window))
            ++parentWindow;
        if (parentWindow == parent.m_Windows.m_Windows.end())
            continue;

        std::vector<unsigned int> const& offerGroups = parent.m_Params.m_OfferGroups;
        if (!offerGroups.empty() &&
            std::find(offerGroups.begin(), offerGroups.end(),
                      (unsigned int)offerGroup) == offerGroups.end())
            continue;

        choices.insert(choices.begin(), bit);
        CRmDifficultyWindow const shifted(window.m_Min - parent.m_Params.m_Difficulty.m_Max,
                                          window.m_Max - parent.m_Params.m_Difficulty.m_Min);
        CollectTreePaths(outPaths, parent.m_NodeID, shifted, offerGroup);
        choices.erase(choices.begin());
    }
}

// FUN_06f9d070. A chance of exactly -1.0 means 1 / child count. Products are rounded to
// float at every step.
CRmTreePath* CRandomMissionGenerator::PickTreePath(std::vector<CRmTreePath>* paths)
{
    std::vector<RmWeightedPath> weighted;
    for (std::vector<CRmTreePath>::iterator pathIt = paths->begin(); pathIt != paths->end();
         ++pathIt)
    {
        RmWeightedPath entry;
        entry.path = &*pathIt;
        entry.weight = 1.0f;
        weighted.insert(weighted.end(), entry);
        float& weight = weighted.back().weight;

        unsigned int currentID = m_RootNodeID;
        for (std::vector<char>::const_iterator bitIt = pathIt->m_Bits.begin();
             bitIt != pathIt->m_Bits.end(); ++bitIt)
        {
            CRmVignetteNode const& node = m_Nodes.find(currentID)->second;
            bool const uniform = (node.m_FirstChildChance == -1.0f);
            double const chance =
                uniform ? 1.0 / (double)node.m_Children.size()
                         : (double)node.m_FirstChildChance;
            if (*bitIt == 1)
            {
                weight = (float)(chance * weight);
                currentID = node.m_Children[0];
            }
            else
            {
                weight = (float)((1.0 - chance) * weight);
                currentID = node.m_Children[1];
            }
        }
    }

    double sum = 0.0;
    for (std::vector<RmWeightedPath>::const_iterator it = weighted.begin();
         it != weighted.end(); ++it)
        sum += it->weight;
    float const total = (float)sum;
    if (sum == 0.0)
    {
        // Deviation: retail returns the dword at Weighted.end() (06f9d28b, heap garbage), which
        // ChooseTreePath then dereferences; the port returns null and so faults there.
        return nullptr;
    }

    float const target = (float)(
        (double)rand() * (double)(3.0517578e-05f) * total);
    double accum = 0.0;
    for (std::vector<RmWeightedPath>::const_iterator it = weighted.begin();
         it != weighted.end(); ++it)
    {
        accum += it->weight;
        if ((double)target <= accum)
            return it->path;
    }
    // Retail returns the dword after the last entry (undefined).
    return nullptr;
}

// FUN_06f9d2b0: true as soon as at least one path exists.
bool CRandomMissionGenerator::ChooseTreePath(CRmTreePath* outPath, unsigned int offerNodeID,
                                             float difficulty, int offerGroup)
{
    bool chosen = false;
    std::vector<CRmTreePath> paths;
    CollectTreePaths(&paths, offerNodeID, CRmDifficultyWindow(difficulty, difficulty),
                     offerGroup);
    if (paths.empty())
        return chosen;

    chosen = true;
    CRmTreePath* picked = PickTreePath(&paths);
    if (&outPath->m_Bits != &picked->m_Bits)
        outPath->m_Bits = picked->m_Bits;
    return chosen;
}

// =======================================================================================
// TU63 -- voice properties
// =======================================================================================

std::vector<VoiceProperties> g_VoiceProperties;   // DAT_06fd3d90

// FUN_06fa6760 -- [mVoiceProp] sections; called by LoadContentGameTables (FUN_06efe300) for
// audio\voices_space_male.ini, voices_space_female.ini, voices_recognizable.ini and
// missions\voice_properties.ini.
void __cdecl LoadVoiceProperties(INIReader* reader)
{
    // One GetVoiceID out-slot for all sections.
    unsigned int voiceID = 0;

    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("mVoiceProp"))
            continue;

        // The record being filled -- an existing element, or a heap record (operator new
        // 0x1c) that is copied in at the end of the section and freed.
        VoiceProperties* record = nullptr;
        std::unique_ptr<VoiceProperties> fresh;
        bool existing = false;

        while (reader->ReadValue())
        {
            if (reader->IsValue("voice"))
            {
                pub::GetVoiceID(voiceID, reader->GetValueString());
                VoiceProperties* found = nullptr;
                for (std::vector<VoiceProperties>::iterator it = g_VoiceProperties.begin();
                     it != g_VoiceProperties.end(); ++it)
                {
                    if (it->m_VoiceID == voiceID)
                    {
                        found = &*it;
                        break;
                    }
                }
                if (found != nullptr)
                {
                    existing = true;
                    record = found;
                }
                else
                {
                    fresh.reset(new VoiceProperties());
                    fresh->m_VoiceID = 0;
                    fresh->m_Flags = 0;
                    record = fresh.get();
                }
                record->m_VoiceID = voiceID;
            }
            else if (reader->IsValue("gender"))
            {
                // "male" is compared case-insensitively, "female" case-sensitively.
                char const* value = reader->GetValueString();
                if (_stricmp(value, "male") == 0)
                    record->m_Flags |= VOICE_GENDER_MALE;
                else if (strcmp(value, "female") == 0)
                    record->m_Flags |= VOICE_GENDER_FEMALE;
            }
            else if (reader->IsValue("supports_roles"))
            {
                // Compared case-sensitively.
                for (unsigned int index = 0; !reader->IsValueEmpty(index); ++index)
                {
                    char const* role = reader->GetValueString(index);
                    if (strcmp(role, "combat_lev_1") == 0)
                        record->m_Flags |= VOICE_ROLE_COMBAT_LEV_1;
                    else if (strcmp(role, "combat_lev_2") == 0)
                        record->m_Flags |= VOICE_ROLE_COMBAT_LEV_2;
                    else if (strcmp(role, "combat_lev_3") == 0)
                        record->m_Flags |= VOICE_ROLE_COMBAT_LEV_3;
                    else if (strcmp(role, "scan") == 0)
                        record->m_Flags |= VOICE_ROLE_SCAN;
                    else if (strcmp(role, "hail_hailee") == 0)
                        record->m_Flags |= VOICE_ROLE_HAIL_HAILEE;
                    else if (strcmp(role, "hail_dock") == 0)
                        record->m_Flags |= VOICE_ROLE_HAIL_DOCK;
                    else if (strcmp(role, "dockrequest_dock") == 0)
                        record->m_Flags |= VOICE_ROLE_DOCKREQUEST_DOCK;
                    else if (strcmp(role, "dockrequest_docker") == 0)
                        record->m_Flags |= VOICE_ROLE_DOCKREQUEST_DOCKER;
                    else if (strcmp(role, "behavior") == 0)
                        record->m_Flags |= VOICE_ROLE_BEHAVIOR;
                    else if (strcmp(role, "misc_chatter") == 0)
                        record->m_Flags |= VOICE_ROLE_MISC_CHATTER;
                    else if (strcmp(role, "fidget") == 0)
                        record->m_Flags |= VOICE_ROLE_FIDGET;
                    else if (strcmp(role, "combat_dock") == 0)
                        record->m_Flags |= VOICE_ROLE_COMBAT_DOCK;
                    else if (strcmp(role, "random_mission_ship") == 0)
                        record->m_Flags |= VOICE_ROLE_RANDOM_MISSION_SHIP;
                    else if (strcmp(role, "mission_commission") == 0)
                        record->m_Flags |= VOICE_ROLE_MISSION_COMMISSION;
                }
            }
            else if (reader->IsValue("permutation_count"))
            {
                // Unique insert: an existing key is kept.
                unsigned int key = pub::GetNicknameID(reader->GetValueString(0));
                int count = reader->GetValueInt(1);
                record->m_PermutationCounts.insert(std::make_pair(key, count));
            }
        }

        // The record is dereferenced unconditionally, as in retail (a section without a
        // "voice" key has none).
        if (!existing)
            g_VoiceProperties.insert(g_VoiceProperties.end(), *record);
    }
}

// FUN_06fa6de0; callers in GCS.
int VoiceProperties::GetPermutationCount(unsigned int const* nicknameID) const
{
    std::map<unsigned int, int>::const_iterator it = m_PermutationCounts.find(*nicknameID);
    if (it == m_PermutationCounts.end())
        return 0;
    return it->second;
}

// FUN_06fa6e30; callers in GCS TU25, TU38, TU48.
bool VoiceProperties::SupportsRoles(unsigned int mask) const
{
    return (m_Flags & mask) == mask;
}

// FUN_06fa6e50; callers in GCS TU25, TU38, TU48.
VoiceProperties* __cdecl FindVoiceProperties(unsigned int const* voiceID)
{
    for (std::vector<VoiceProperties>::iterator it = g_VoiceProperties.begin();
         it != g_VoiceProperties.end(); ++it)
    {
        if (it->m_VoiceID == *voiceID)
            return &*it;
    }
    return nullptr;
}

// =======================================================================================
// TU63 -- building the TU61 offer (RandomMissionOffer.h)
// =======================================================================================

namespace
{
    // .rdata DAT_06fbcc58 (single player) and DAT_06fbcc7c (multiplayer), indexed by the
    // formation size: nine floats each, stored back to back.
    float const g_RmFormationSizeWeights[18] = {
        0.0f, 0.0f, 3.0f, 9.0f, 6.0f, 2.0f, 1.0f, 1.0f, 1.0f,
        0.0f, 0.0f, 2.0f, 3.0f, 9.0f, 6.0f, 4.0f, 2.0f, 1.0f,
    };

    // The 0x10-byte candidate of FUN_06f98780.
    struct RmFormationSizeChoice
    {
        RmShipSize size;
        float weight;
    };

    // DAT_06fd3d88: the counter of the "Vignette_solar_%X" nicknames (FUN_06f9af40,
    // FUN_06f9bb00).
    unsigned int g_RmVignetteSolarCounter = 0;
    // DAT_06fd3d00: the .data buffer both solar spawners format the nickname into (0x20 bytes
    // up to DAT_06fd3d20).
    char g_RmVignetteSolarName[0x20];

    // .rdata 06fbcbf8: the pilots of vignette solars, 0x18 bytes apart.
    char const* const g_RmSolarPilotNames[4] = {
        "pilot_rm_solar_easiest",
        "pilot_rm_solar_easy",
        "pilot_rm_solar_hard",
        "pilot_rm_solar_hardest",
    };

    // Inlined in FUN_06f9e9b0 (x87): Difficulty -> offer +0x2c. NaN takes the log branch;
    // 0.5 is DAT_06fb74e0.
    float RemapRmOfferDifficulty(float difficulty)
    {
        double const logThreshold = 0.900376;       // DAT_06fbccd0 3feccfe1'54434e33
        double const logScale = 6.3693;             // DAT_06fbcca8 40197a29'c779a6b5
        double const logOffset = 13.668;            // DAT_06fbcca0 402b5604'189374bc
        double const cubeScale = 15.193;            // DAT_06fbccc8 402e62d0'e5604189
        double const squareScale = 28.236;          // DAT_06fbccc0 403c3c6a'7ef9db23
        double const linearScale = 28.682;          // DAT_06fbccb8 403cae97'8d4fdf3b
        double const cubicOffset = 1.0113;          // DAT_06fbccb0 3ff02e48'e8a71de7

        double const d = (double)difficulty;
        double mapped = 0.0;
        if (!(d < logThreshold))
            mapped = std::log(d) * logScale + logOffset;
        else
            mapped = d * linearScale + (d * d * d * cubeScale - d * d * squareScale) - cubicOffset;
        if (mapped < 0.0)
            mapped = 0.0;
        int const rounded = (int)std::floor(mapped + 0.5);
        float rank = (float)rounded;
        if (1.0f > rank)
            rank = 1.0f;
        return rank;
    }
}

// FUN_06f98780. The level flags (0x1a bytes) and the weight index (the count; at most 8 with
// the eight values per rank of npcranktodiff.ini) have no bound check, as retail. The
// class-id local is a bare vector<uint> in retail; FUN_06f357d0 reads only that vector,
// which is EncounterShip::shipClasses here. The weighted pick is weighted_vector::Pick
// inlined.
void __cdecl PickRmShipFormationSize(RmShipSize* out, float difficulty, unsigned int faction)
{
    EncounterShip line;
    line.shipClasses.push_back(CreateID("class_fighter"));
    std::list<NpcShipArch*> archs;
    GetFactionShipLineArchs(faction, &line, &archs);

    unsigned char levels[0x1a] = {};
    for (std::list<NpcShipArch*>::const_iterator it = archs.begin(); it != archs.end(); ++it)
    {
        int const level = (*it)->m_Level;
        if (level != 0)
            levels[level] = 1;
    }

    int counts[0x1a];
    for (int level = 1; level <= 0x19; ++level)
    {
        counts[level] = -1;
        if (levels[level] == 0)
            continue;
        std::vector<float> const& diffs = g_RmNpcRankToDifficulty[level];
        for (unsigned int index = 0; index < diffs.size(); ++index)
        {
            if (!(diffs[index] > difficulty))
                continue;

            if (index == 0)
                break;

            double const below = (double)difficulty - diffs[index - 1];
            double const above = (double)diffs[index] - difficulty;
            unsigned int const picked = (above < below) ? index : index - 1;
            counts[level] = (int)picked + 1;
            break;
        }
    }

    std::vector<RmFormationSizeChoice> choices;
    float const* const weights =
        pub::SinglePlayer() ? &g_RmFormationSizeWeights[0] : &g_RmFormationSizeWeights[9];
    for (int level = 1; level <= 0x19; ++level)
    {
        int const count = counts[level];
        if (count < 1)
            continue;
        RmFormationSizeChoice choice;
        choice.size.difficulty = g_RmNpcRankToDifficulty[level][count - 1];
        choice.size.level = level;
        choice.size.count = count;
        choice.weight = weights[count];
        choices.insert(choices.end(), 1, choice);
    }

    if (!choices.empty())
    {
        float sum = 0.0f;
        for (unsigned int index = 0; index < choices.size(); ++index)
            sum += choices[index].weight;
        if (sum != 0.0f)
        {
            float const target = (float)rand() * (1.0f / 32768.0f) * sum;
            float running = 0.0f;
            for (unsigned int index = 0; index < choices.size(); ++index)
            {
                running += choices[index].weight;
                if (target <= running)
                {
                    *out = choices[index].size;
                    return;
                }
            }
        }
    }
    out->count = 0;
}

namespace
{
    // DAT_06fd3d84: the counter of the "Vignette_ship_%X" nicknames (FUN_06f97580).
    unsigned int g_RmVignetteShipCounter = 0;
    // DAT_06fd3d20: the .data buffer FUN_06f97580 formats the nickname into (0x20 bytes; the
    // TU's static-ID globals follow at DAT_06fd3d40).
    char g_RmVignetteShipName[0x20];
}

// FUN_06f97580. GetFactionProps (GetFormation FUN_06f4f3d0, result ignored) and FindFormation
// (FUN_06efd1a0) are unchecked. The "D%d" / "D1" formats are DAT_06fbcd00 / DAT_06fbcd04.
// The arch pick is FUN_06f35890; the ship local is FUN_06f862e0.
bool __cdecl BuildRmShips(RmShipGroup* group, unsigned int groupID, RmShipSize size,
                          int firstTargetFlags, int otherTargetFlags, int firstShipKind,
                          int otherShipKind, RmLootSpawn const* loot, NpcNameParams* targetName,
                          bool matchLevel)
{
    if (size.count == 0)
        return false;

    unsigned int formationType = CreateID("fighters");
    GetFactionProps(&groupID)->GetFormation(&formationType, &group->formation.m_ID);
    int slotsLeft = (int)FindFormation(&group->formation.m_ID)->m_Slots.size();

    EncounterShip classes;
    std::vector<unsigned int>& classIDs = classes.shipClasses;
    unsigned int classID = CreateID("class_fighter");
    if (std::find(classIDs.begin(), classIDs.end(), classID) == classIDs.end())
        classIDs.insert(classIDs.end(), classID);

    char levelClass[8];
    if (size.level == 0)
        std::strcpy(levelClass, "D1");
    else
        std::sprintf(levelClass, "D%d", size.level);
    classID = CreateID(levelClass);
    if (std::find(classIDs.begin(), classIDs.end(), classID) == classIDs.end())
        classIDs.insert(classIDs.end(), classID);

    NpcShipArch* const arch = PickFactionShipLineArch(groupID, &classes, -1);
    if (arch == nullptr)
        return false;
    if (matchLevel)
    {
        if (size.level == 0)
            return false;
        if (std::abs(arch->m_Level - size.level) >= 2)
            return false;
    }

    CRmShipSpawn ship;
    bool const hasLoot = (loot != nullptr);
    ship.m_RandomName = 1;
    ship.m_Npc.affiliation = groupID;
    ship.m_Npc.npcShipArch.m_ID = arch->m_Nickname.m_ID;
    bool first = true;
    for (int index = 0; index < size.count; ++index)
    {
        int const slots = slotsLeft;
        --slotsLeft;
        if (slots <= 0)
            break;

        if (first)
        {
            first = false;
            if (hasLoot)
                ship.m_Loot.insert(ship.m_Loot.end(), 1, *loot);
            ship.m_TargetFlags = firstTargetFlags;
            ship.m_ShipKind = firstShipKind;
            if (firstShipKind == RM_SHIP_KIND_BIG)
            {
                ship.m_RandomName = 0;
                ship.m_TargetName = targetName;
            }
        }
        else
        {
            ship.m_Loot.clear();
            ship.m_TargetFlags = otherTargetFlags;
            ship.m_ShipKind = otherShipKind;
            ship.m_RandomName = 1;
            ship.m_TargetName = nullptr;
        }

        std::sprintf(g_RmVignetteShipName, "Vignette_ship_%X", g_RmVignetteShipCounter);
        ++g_RmVignetteShipCounter;
        ship.m_Nickname = g_RmVignetteShipName;
        group->ships.insert(group->ships.end(), 1, ship);
    }
    return true;
}

// FUN_06f979b0. -0.9f is DAT_06fbcbd4; the hit points scale constants 0.7f / 0.3f are
// DAT_06fbcd08 / DAT_06fbbc10, widened to double. The critical (FUN_06f95cd0) and bonus
// (FUN_06f564d0) loot picks are not null-checked, as retail.
bool __cdecl BuildRmShipGroup(RmOfferQuery const* query, CRmShipComponent* component,
                              RmShipBlock const* block, Vector const* position,
                              bool friendly, NpcNameParams* targetName)
{
    component->m_Active = true;
    unsigned int const groupID =
        friendly ? (unsigned int)query->offerGroup : query->enemyGroup;

    component->m_Groups.insert(component->m_Groups.end(), 1, RmShipGroup());
    RmShipGroup* const group = &component->m_Groups.back();
    group->required = block->required;
    group->clearPriorTargets = block->clearPriorTargets;
    group->spawnTriggerMode = block->spawnTriggerMode;
    group->spawnTriggerParam = block->spawnTriggerParam;
    group->position = *position;
    group->attitude = friendly ? 0.9f : -0.9f;
    group->system = FindSystemInfo(&query->destSys);

    int firstTargetFlags = 0;
    int otherTargetFlags = 0;
    if (block->killAllShips != 0)
    {
        firstTargetFlags = RM_RECORD_FLAG_TARGET;
        otherTargetFlags = RM_RECORD_FLAG_TARGET;
    }
    if (block->hasTargetShip != 0)
    {
        firstTargetFlags = RM_RECORD_FLAG_TARGET;
        otherTargetFlags = 0;
    }

    bool lootFlag = true;
    if (block->dropsCriticalLoot == 0)
    {
        float const roll = (float)((double)rand() *
                                              (double)(1.0f / 32768.0f));
        lootFlag = GetRmBonusLootDropChance() > roll;
    }

    RmLootSpawn loot;
    RmLootSpawn const* lootArg = nullptr;
    if (lootFlag)
    {
        loot.m_Info.canAITractor = 0;
        if (block->dropsCriticalLoot != 0)
        {
            RmCriticalLoot* const critical =
                PickCriticalLoot(groupID, (unsigned int)block->criticalLootMode);
            loot.kind = RM_LOOT_CRITICAL;
            loot.criticalLoot = critical;
            loot.criticalLootMode = block->criticalLootMode;
            loot.m_Info.equipArchID = critical->archetypeID;
            loot.m_Info.units = 1;
        }
        else
        {
            RmBonusLootEntry const* const bonus =
                PickRmBonusLoot(query->enemyGroup, query->difficulty);
            loot.kind = RM_LOOT_BONUS;
            loot.criticalLoot = nullptr;
            loot.criticalLootMode = RM_CRITICAL_LOOT_NONE;
            loot.m_Info.equipArchID = bonus->archetype;
            int const minimum = bonus->numToDropMin;
            loot.m_Info.units = (unsigned int)(
                (rand() * (bonus->numToDropMax - minimum + 1)) / 0x8000 + minimum);
        }
        loot.m_RelPos = 1;
        loot.m_Info.systemID = query->destSys;
        loot.m_RelPosOffset = {0.0f, 0.0f, 0.0f};
        loot.m_Info.hitPtsScale = (float)(
            (double)rand() * (double)(1.0f / 32768.0f) *
                (double)0.7f +
            (double)0.3f);
        lootArg = &loot;
    }

    int const firstShipKind = (block->hasTargetShip != 0) ? RM_SHIP_KIND_BIG : RM_SHIP_KIND_DEFENSIVE;
    return BuildRmShips(group, groupID, block->size, firstTargetFlags, otherTargetFlags,
                        firstShipKind, 1, lootArg, targetName, !friendly);
}

// FUN_06f9a410: the base filter never creates an offer.
bool CRmPathFilter::CreateOffer(RmOfferQuery const* /*Query*/, CRmOffer** outOffer)
{
    if (*outOffer != nullptr)
    {
        (*outOffer)->Release();
        *outOffer = nullptr;
    }
    return false;
}

// FUN_06f9a700. The offer is new 0x218 + FUN_06f88240(1). Shares on x87: 0.5 is
// DAT_06fb605c, 0.6 DAT_06fbd180; an unordered divisor becomes 1.0. A friendly block with no
// count gets count 1 (and level 1 for level 0) on a copy of the block. Every block is built
// even after a failure; the results are ANDed.
bool CRmDestroySolarsFilter::CreateOffer(RmOfferQuery const* query, CRmOffer** outOffer)
{
    CRmVignetteOffer* const newOffer = new CRmVignetteOffer(1);
    RmRef<CRmVignetteOffer> holder(newOffer);
    newOffer->Release();
    CRmVignetteOffer* const offer = holder.Get();

    offer->m_General.m_Active = true;
    offer->m_Type = 1;
    bool success = FillSolarSpawns(query, &offer->m_Solars);
    Vector const position = query->objectivePos;
    offer->m_Ships.m_Position = position;

    double divisor =
        (double)((int)m_HostileShipsAfter30S +
                            (int)m_HostileShipsAtInstallation) +
        (double)(int)m_HostileWaves * 0.5;
    if (!(1.0 <= divisor))
        divisor = 1.0;
    float const hostileShare =
        (float)((double)0.6f / divisor * query->difficulty);
    float const friendlyShare = hostileShare * 0.5f;

    if (m_HostileShipsAtInstallation)
    {
        RmShipBlock block = {};
        block.required = m_PkHostileShips;
        block.killAllShips = m_PkHostileShips;
        block.size.difficulty = 0.0f;
        block.spawnTriggerParam = -1;
        PickRmShipFormationSize(&block.size, hostileShare, query->enemyGroup);
        bool const built =
            BuildRmShipGroup(query, &offer->m_Ships, &block, &position, false, nullptr);
        success = success && built;
    }

    if (m_FriendlyShipsAtInstallation)
    {
        RmShipBlock block = {};
        block.size.difficulty = 0.0f;
        block.spawnTriggerMode = RM_SPAWN_PHASE_DELAY;
        block.spawnTriggerParam = 1;
        PickRmShipFormationSize(&block.size, friendlyShare, (unsigned int)query->offerGroup);
        RmShipBlock friendly = block;
        if (block.size.count == 0)
        {
            if (block.size.level == 0)
                friendly.size.level = 1;
            friendly.size.count = 1;
        }
        bool const built =
            BuildRmShipGroup(query, &offer->m_Ships, &friendly, &position, true, nullptr);
        success = success && built;
    }

    if (m_HostileShipsAfter30S)
    {
        RmShipBlock block = {};
        block.required = m_PkHostileShips;
        block.killAllShips = m_PkHostileShips;
        block.size.difficulty = 0.0f;
        if (m_HostileShipsAtInstallation)
        {
            block.spawnTriggerMode = RM_SPAWN_SHIPS_LEFT;
            block.spawnTriggerParam = 1;
        }
        else
        {
            block.spawnTriggerMode = RM_SPAWN_PHASE_DELAY;
            block.spawnTriggerParam = 8;
        }
        PickRmShipFormationSize(&block.size, hostileShare, query->enemyGroup);
        bool const built =
            BuildRmShipGroup(query, &offer->m_Ships, &block, &position, false, nullptr);
        success = success && built;
    }

    if (m_FriendlyShipsAfter30S)
    {
        RmShipBlock block = {};
        block.size.difficulty = 0.0f;
        block.spawnTriggerMode = RM_SPAWN_PHASE_DELAY;
        block.spawnTriggerParam = 9;
        PickRmShipFormationSize(&block.size, friendlyShare, (unsigned int)query->offerGroup);
        RmShipBlock friendly = block;
        if (block.size.count == 0)
        {
            if (block.size.level == 0)
                friendly.size.level = 1;
            friendly.size.count = 1;
        }
        bool const built =
            BuildRmShipGroup(query, &offer->m_Ships, &friendly, &position, true, nullptr);
        success = success && built;
    }

    if (m_HostileWaves)
    {
        RmShipBlock block = {};
        block.killAllShips = m_PkHostileShips;
        block.size.difficulty = 0.0f;
        if ((m_HostileShipsAtInstallation || m_HostileShipsAfter30S) && (rand() % 2) != 0)
        {
            block.spawnTriggerMode = RM_SPAWN_SHIPS_LEFT;
            block.spawnTriggerParam = 1;
        }
        else
        {
            block.spawnTriggerMode = RM_SPAWN_PHASE_DELAY;
            block.spawnTriggerParam = 0xf0;
        }
        PickRmShipFormationSize(&block.size, hostileShare, query->enemyGroup);
        bool const built =
            BuildRmShipGroup(query, &offer->m_Ships, &block, &position, false, nullptr);
        success = success && built;
    }

    if (*outOffer == offer)
        return success;

    if (*outOffer != nullptr)
    {
        (*outOffer)->Release();
        *outOffer = nullptr;
    }
    *outOffer = offer;
    offer->AddRef();
    return success;
}

// FUN_06f9ac80. Each scale product is stored as float; 0.4 is DAT_06fbd188, 0.6
// DAT_06fbd180, 0.39999998 DAT_06fbd184.
bool CRmDestroySolarsFilter::FillSolarSpawns(RmOfferQuery const* query,
                                             CRmSolarComponent* solars) const
{
    solars->m_Position = query->objectivePos;
    solars->m_Active = true;

    std::vector<int> types;
    if (m_BigSolar)
    {
        if (std::find(types.begin(), types.end(), 0) == types.end())
            types.push_back(0);
    }
    if (m_DefensiveSolars)
    {
        if (std::find(types.begin(), types.end(), 1) == types.end())
            types.push_back(1);
    }

    RmSolarFormation* const formation = PickSolarFormation(&types);
    if (formation == nullptr)
        return false;

    unsigned long nestedProps = 0;
    pub::System::GetNestedProperties(query->destSys, query->objectivePos, nestedProps);

    std::vector<std::pair<RmKillableSolar*, float>> entries;
    for (std::vector<int>::const_iterator type = types.begin(); type != types.end(); ++type)
    {
        float scaled = query->difficulty;
        if (*type == RM_SOLAR_BIG)
        {
            if (m_HostileShipsAtInstallation)
                scaled = scaled * 0.4f;
            if (m_DefensiveSolars)
                scaled = scaled * 0.6f;
        }
        else if (*type == RM_SOLAR_DEFENSIVE)
        {
            if (m_HostileShipsAtInstallation)
                scaled = scaled * 0.4f;
            if (m_BigSolar)
                scaled = scaled * 0.39999998f;
        }
        RmKillableSolar* const entry = PickKillableSolar(
            query->enemyGroup, *type, (unsigned int)nestedProps, scaled);
        if (entry == nullptr)
            return false;
        entries.insert(entries.end(), 1, std::pair<RmKillableSolar*, float>(entry, scaled));
    }

    SpawnSolars(query, query->enemyGroup, query->difficulty, formation, &entries,
                &solars->m_Solars);
    return true;
}

// FUN_06f9af40. The solar local is FUN_06f852e0; -0.9 is DAT_06fbcbd0. An unordered fraction
// takes the cap.
void CRmDestroySolarsFilter::SpawnSolars(
    RmOfferQuery const* query, unsigned int enemyGroup, float difficulty,
    RmSolarFormation* formation,
    std::vector<std::pair<RmKillableSolar*, float>> const* entries,
    std::list<RmSolarSpawn>* outSolars) const
{
    int const slotCount = formation->GetSlotCount();
    float committed = 0.0f;
    for (std::vector<std::pair<RmKillableSolar*, float>>::const_iterator entry =
             entries->begin();
         entry != entries->end(); ++entry)
    {
        RmKillableSolar const* const arch = entry->first;
        float const scaled = entry->second;

        int mode = 0;
        if (arch->solarType == RM_SOLAR_BIG)
        {
            if (m_PkBigSolar)
                mode = 2;
        }
        else if (arch->solarType == RM_SOLAR_DEFENSIVE)
        {
            if (m_PkDefensiveSolars)
                mode = 2;
        }

        float used = 0.0f;
        for (int slotIndex = 0; slotIndex < slotCount; ++slotIndex)
        {
            RmSolarFormationSlot const* const slot =
                formation->GetSlot((unsigned int)slotIndex);
            if (slot->solarType == arch->solarType && (used == 0.0f || committed < difficulty))
            {
                RmSolarSpawn solar;

                std::sprintf(g_RmVignetteSolarName, "Vignette_solar_%X", g_RmVignetteSolarCounter);
                ++g_RmVignetteSolarCounter;
                unsigned int length =
                    (unsigned int)std::strlen(g_RmVignetteSolarName);
                if (length > 0x2f)
                    length = 0x2f;
                std::memcpy(solar.m_Nickname.data, g_RmVignetteSolarName, length);
                solar.m_Nickname.data[length] = '\0';
                solar.m_Nickname.length = length;

                solar.m_Faction = enemyGroup;
                solar.m_Orientation = slot->orientation;
                solar.m_Position.x = slot->position.x + query->objectivePos.x;
                solar.m_Position.y = slot->position.y + query->objectivePos.y;
                solar.m_Position.z = slot->position.z + query->objectivePos.z;
                solar.m_ArchetypeID = arch->archetypeID;
                solar.m_LoadoutID = arch->loadoutID;

                float const fractionCap = 0.999f;                                   // 0x3f7fbe77
                float fraction = (scaled - arch->difficultyMin) /
                                 (arch->difficultyMax - arch->difficultyMin);
                if (!(fraction < fractionCap))
                    fraction = fractionCap;
                int const pilotIndex = (int)(
                    (double)arch->pilotChoices * fraction);
                unsigned int pilotID = CreateID(g_RmSolarPilotNames[pilotIndex]);
                GetPilotPersonality(&pilotID, &solar.m_Personality);

                solar.attitude = -0.9f;
                solar.m_Pilot = 1;
                solar.destSys = query->destSys;
                solar.modeFlag = mode;
                solar.hitpoints = (int)(
                    ((double)arch->hitpointsMax - arch->hitpointsMin) * fraction +
                    arch->hitpointsMin);
                solar.loot.clear();
                solar.solarType = arch->solarType;
                solar.arch = arch;
                used = scaled + used;
                outSolars->push_back(solar);
            }
            if (used + committed >= difficulty)
                break;
        }
        committed = used + committed;
    }
}

// FUN_06f9b790. 0.9 is DAT_06fbd3e4.
bool CRmAssassinateFilter::CreateOffer(RmOfferQuery const* query, CRmOffer** outOffer)
{
    CRmVignetteOffer* const newOffer = new CRmVignetteOffer(m_Flags[RM_ASN_ASSASSINATE_SHIP] ? 2 : 3);
    RmRef<CRmVignetteOffer> holder(newOffer);
    newOffer->Release();
    CRmVignetteOffer* const offer = holder.Get();

    offer->m_General.m_Active = true;
    if (m_Flags[RM_ASN_ASSASSINATE_SHIP])
    {
        if (m_Flags[RM_ASN_BRING_BACK_LOOT])
            offer->m_Type = 4;
        else if (m_Flags[RM_ASN_TRACTOR_IN_LOOT])
            offer->m_Type = 5;
        else if (m_Flags[RM_ASN_DESTROY_LOOT])
            offer->m_Type = 3;
        else
            offer->m_Type = 2;
    }
    else
    {
        offer->m_Type = 0;
    }

    RmOfferQuery scaled = *query;
    if (m_Flags[RM_ASN_TARGET_DROPS_CRITICAL_LOOT] && m_Flags[RM_ASN_BRING_BACK_LOOT])
        scaled.difficulty = scaled.difficulty * 0.9f;

    if (m_Flags[RM_ASN_ASSASSINATE_SHIP])
    {
        FactionNames* const names = GetFactionNames(&scaled.enemyGroup);
        if (names->m_MaleFirstNames.IsEmpty())
            return false;
        offer->m_TargetName.gender = 1;
        NpcNameRequest request;
        if (!BuildNpcName(scaled.enemyGroup, &request, &offer->m_TargetName, true))
            return false;
    }

    int count = 0;
    if (m_Flags[RM_ASN_PRE_BATTLE])
        count = m_Flags[RM_ASN_PK_ALL_SHIPS]
                    ? (int)m_Flags[RM_ASN_PRE_BATTLE_WAVE2] + 1
                    : (int)m_Flags[RM_ASN_PRE_BATTLE_NON_TARGET_WAVE] +
                          (int)m_Flags[RM_ASN_TARGET_SPAWNS_AT_PRE_BATTLE];
    int const mainBattle =
        m_Flags[RM_ASN_PK_ALL_SHIPS]
            ? (int)m_Flags[RM_ASN_CONTINUOUS_REENFORCEMENTS] +
                  (int)m_Flags[RM_ASN_MAIN_BATTLE_WAVE2] * 2
            : (int)m_Flags[RM_ASN_WAVE_JUST_AFTER_MAIN_BATTLE_STARTS] +
                  (int)m_Flags[RM_ASN_CONTINUOUS_REENFORCEMENTS] +
                  (int)m_Flags[RM_ASN_MAIN_BATTLE_NON_TARGET_WAVE] +
                  (int)m_Flags[RM_ASN_TARGET_SPAWNS_AT_MAIN_BATTLE];
    count = count + mainBattle;
    float share = 0.0f;
    if (count != 0)
        share = (float)((double)scaled.difficulty /
                                   (((double)count + 1.0) * 0.5));

    // The target ships replace the success byte; the ship groups are ANDed.
    bool success = true;
    if (m_Flags[RM_ASN_PRE_BATTLE])
        success = FillTargetShips(&scaled, &offer->m_TargetShips, share, &offer->m_TargetName);
    bool const ships =
        FillShipGroups(&scaled, &offer->m_Ships, share, &offer->m_Solars, &offer->m_TargetName);
    success = success && ships;

    if (*outOffer == offer)
        return success;

    if (*outOffer != nullptr)
    {
        (*outOffer)->Release();
        *outOffer = nullptr;
    }
    *outOffer = offer;
    offer->AddRef();
    return success;
}

namespace
{
    // The inline block templates of FUN_06f9c100 / FUN_06f9c410.
    void ResetRmShipBlock(RmShipBlock* block, unsigned char field00, unsigned char field01,
                          unsigned char field02, unsigned char field03, unsigned char field04,
                          int field18, int field1c)
    {
        block->required = field00;
        block->hasTargetShip = field01;
        block->killAllShips = field02;
        block->clearPriorTargets = field03;
        block->dropsCriticalLoot = field04;
        block->size.difficulty = 0.0f;
        block->size.level = 0;
        block->size.count = 0;
        block->criticalLootMode = RM_CRITICAL_LOOT_NONE;
        block->spawnTriggerMode = field18;
        block->spawnTriggerParam = field1c;
    }

    // The friendly block fix of FUN_06f9c410 (as FUN_06f9a700).
    RmShipBlock CopyFriendlyRmShipBlock(RmShipBlock const* block)
    {
        RmShipBlock copy = *block;
        if (block->size.count == 0)
        {
            if (block->size.level == 0)
                copy.size.level = 1;
            copy.size.count = 1;
        }
        return copy;
    }

    // The critical loot kind of a target block: bring_back_loot 3, else tractor_in_loot 2,
    // else destroy_loot 1, else 0.
    int GetRmCriticalLootKind(bool const* flags)
    {
        if (flags[RM_ASN_BRING_BACK_LOOT])
            return 3;
        if (flags[RM_ASN_TRACTOR_IN_LOOT])
            return 2;
        return flags[RM_ASN_DESTROY_LOOT] ? 1 : 0;
    }
}

// FUN_06f9c100. Ring radii 6000.0 / 5500.0 are DAT_06fbcbcc / DAT_06fbd3e8, 1.5 is
// DAT_06fb6058. The end trigger (component +0x50 / +0x54) is stored last.
bool CRmAssassinateFilter::FillTargetShips(RmOfferQuery const* query,
                                           CRmTargetShipComponent* targetShips, float share,
                                           NpcNameParams* targetName) const
{
    int field50 = 0;
    int field54 = -1;
    bool success = true;

    Vector const offset = RandomInsideRing(6000.0f, 6000.0f - 500.0f, 300.0f);
    Vector position;
    position.x = query->objectivePos.x + offset.x;
    position.y = query->objectivePos.y + offset.y;
    position.z = query->objectivePos.z + offset.z;
    targetShips->m_Position = position;

    RmShipBlock block;
    if (m_Flags[RM_ASN_PK_ALL_SHIPS])
    {
        if (m_Flags[RM_ASN_PRE_BATTLE_WAVE_RUNS])
        {
            field50 = 2;
            field54 = 1;
        }
        ResetRmShipBlock(&block, 1, 0, 1, 0, 0, 0, -1);
        PickRmShipFormationSize(&block.size, share, query->enemyGroup);
        success = BuildRmShipGroup(query, targetShips, &block, &position, false, nullptr);
        if (m_Flags[RM_ASN_PRE_BATTLE_WAVE2])
        {
            block.spawnTriggerMode = RM_SPAWN_SHIPS_LEFT;
            block.spawnTriggerParam = 1;
            PickRmShipFormationSize(&block.size, share, query->enemyGroup);
            bool const built =
                BuildRmShipGroup(query, targetShips, &block, &position, false, nullptr);
            success = success && built;
        }
    }
    else
    {
        if (m_Flags[RM_ASN_PRE_BATTLE_NON_TARGET_WAVE])
        {
            ResetRmShipBlock(&block, 1, 0, 1, 0, 0, 0, -1);
            if (!m_Flags[RM_ASN_TARGET_SPAWNS_AT_PRE_BATTLE])
            {
                if (m_Flags[RM_ASN_PRE_BATTLE_WAVE_RUNS])
                {
                    field50 = 2;
                    field54 = 1;
                }
                else
                {
                    field50 = 0;
                }
            }
            PickRmShipFormationSize(&block.size, share, query->enemyGroup);
            success = BuildRmShipGroup(query, targetShips, &block, &position, false, nullptr);
        }
        if (m_Flags[RM_ASN_TARGET_SPAWNS_AT_PRE_BATTLE])
        {
            ResetRmShipBlock(&block, 1, 1, 0, 1, m_Flags[RM_ASN_TARGET_DROPS_CRITICAL_LOOT] ? 1 : 0, 0,
                             -1);
            if (m_Flags[RM_ASN_TARGET_DROPS_CRITICAL_LOOT])
                block.criticalLootMode = GetRmCriticalLootKind(m_Flags);
            if (m_Flags[RM_ASN_PRE_BATTLE_NON_TARGET_WAVE])
            {
                std::vector<CRmShipSpawn> const& ships = targetShips->m_Groups.back().ships;
                if (ships.size() > 1)
                {
                    block.spawnTriggerMode = RM_SPAWN_SHIPS_LEFT;
                    block.spawnTriggerParam = 1;
                }
                else
                {
                    block.spawnTriggerMode = RM_SPAWN_WAVE_DELAY;
                    block.spawnTriggerParam = 8;
                }
            }
            else
            {
                block.spawnTriggerMode = RM_SPAWN_DEFAULT;
            }
            field50 = 3;
            field54 = 0x63;
            PickRmShipFormationSize(&block.size, share * 1.5f, query->enemyGroup);
            bool const built =
                BuildRmShipGroup(query, targetShips, &block, &position, false, targetName);
            success = success && built;
        }
    }

    targetShips->m_EndTriggerMode = field50;
    targetShips->m_EndTriggerParam = field54;
    return success;
}

// FUN_06f9c410. 0.5 is DAT_06fb605c, 1.3 DAT_06fbd3ec. The size picks reuse each block, so a
// failed pick keeps the previous level.
bool CRmAssassinateFilter::FillShipGroups(RmOfferQuery const* query, CRmShipComponent* ships,
                                          float share, CRmSolarComponent* solars,
                                          NpcNameParams* targetName) const
{
    Vector const position = query->objectivePos;
    bool success = true;
    if (m_Flags[RM_ASN_DEFENSIVE_SOLARS_AT_MAIN_BATTLE])
        success = FillDefensiveSolars(query, solars);
    ships->m_Position = query->objectivePos;
    float friendlyShare = share * 0.5f;
    unsigned int const offerGroup = (unsigned int)query->offerGroup;

    RmShipBlock hostile;
    RmShipBlock friendly;
    if (m_Flags[RM_ASN_PK_ALL_SHIPS])
    {
        ResetRmShipBlock(&hostile, 1, 0, 1, 0, 0, 0, -1);
        ResetRmShipBlock(&friendly, 0, 0, 0, 0, 0, 2, 1);
        if (m_Flags[RM_ASN_MAIN_BATTLE_WAVE1])
        {
            PickRmShipFormationSize(&hostile.size, share, query->enemyGroup);
            bool const built =
                BuildRmShipGroup(query, ships, &hostile, &position, false, nullptr);
            success = success && built;
        }
        if (m_Flags[RM_ASN_FRIENDLY_SHIPS_AT_MAIN_BATTLE])
        {
            PickRmShipFormationSize(&friendly.size, friendlyShare, offerGroup);
            RmShipBlock const copy = CopyFriendlyRmShipBlock(&friendly);
            bool const built = BuildRmShipGroup(query, ships, &copy, &position, true, nullptr);
            success = success && built;
        }
        if (m_Flags[RM_ASN_MAIN_BATTLE_WAVE2])
        {
            if (m_Flags[RM_ASN_MAIN_BATTLE_WAVE1])
            {
                hostile.spawnTriggerMode = RM_SPAWN_SHIPS_LEFT;
                hostile.spawnTriggerParam = 1;
            }
            else
            {
                hostile.spawnTriggerMode = RM_SPAWN_PHASE_DELAY;
                hostile.spawnTriggerParam = 8;
            }
            PickRmShipFormationSize(&hostile.size, share, query->enemyGroup);
            bool const built =
                BuildRmShipGroup(query, ships, &hostile, &position, false, nullptr);
            success = success && built;
        }
        if (m_Flags[RM_ASN_FRIENDLY_SHIPS_AFTER30S])
        {
            friendly.spawnTriggerMode = RM_SPAWN_PHASE_DELAY;
            friendly.spawnTriggerParam = 0x3c;
            PickRmShipFormationSize(&friendly.size, friendlyShare, offerGroup);
            RmShipBlock const copy = CopyFriendlyRmShipBlock(&friendly);
            bool const built = BuildRmShipGroup(query, ships, &copy, &position, true, nullptr);
            success = success && built;
        }
        if (m_Flags[RM_ASN_CONTINUOUS_REENFORCEMENTS])
        {
            hostile.required = 0;
            hostile.killAllShips = 1;
            hostile.spawnTriggerMode = RM_SPAWN_WAVE_DELAY;
            hostile.spawnTriggerParam = 0xf0;
            PickRmShipFormationSize(&hostile.size, share, query->enemyGroup);
            bool const built =
                BuildRmShipGroup(query, ships, &hostile, &position, false, nullptr);
            return success && built;
        }
        if (!m_Flags[RM_ASN_FRIENDLY_SHIPS_COME_IN_TO_WHOOP_UP])
            return success;

        friendly.spawnTriggerMode = RM_SPAWN_WAVE_DELAY;
        friendly.spawnTriggerParam = 9;
        PickRmShipFormationSize(&friendly.size, friendlyShare, offerGroup);
        for (int wave = 0; wave < 3; ++wave)
        {
            if (wave != 0)
                friendly.spawnTriggerParam = 0x19;
            RmShipBlock const copy = CopyFriendlyRmShipBlock(&friendly);
            bool const built =
                BuildRmShipGroup(query, ships, &copy, &position, true, nullptr);
            success = success && built;
        }
        return success;
    }

    if (m_Flags[RM_ASN_MAIN_BATTLE_NON_TARGET_WAVE])
    {
        unsigned char const target = m_Flags[RM_ASN_TARGET_SPAWNS_AT_MAIN_BATTLE] ? 1 : 0;
        ResetRmShipBlock(&hostile, target, 0, target, 0, 0, 0, -1);
        PickRmShipFormationSize(&hostile.size, share, query->enemyGroup);
        bool const built = BuildRmShipGroup(query, ships, &hostile, &position, false, nullptr);
        success = success && built;
    }
    if (m_Flags[RM_ASN_TARGET_SPAWNS_AT_MAIN_BATTLE])
    {
        ResetRmShipBlock(&hostile, 1, 1, 0, 1, 0, 0, -1);
        if (m_Flags[RM_ASN_MAIN_BATTLE_NON_TARGET_WAVE])
        {
            hostile.spawnTriggerMode = RM_SPAWN_WAVE_DELAY;
            hostile.spawnTriggerParam = 0x2d;
        }
        else
        {
            hostile.spawnTriggerMode = RM_SPAWN_DEFAULT;
        }
        hostile.dropsCriticalLoot = m_Flags[RM_ASN_TARGET_DROPS_CRITICAL_LOOT] ? 1 : 0;
        if (m_Flags[RM_ASN_TARGET_DROPS_CRITICAL_LOOT])
            hostile.criticalLootMode = GetRmCriticalLootKind(m_Flags);
        friendlyShare = share * 1.5f;
        if (!m_Flags[RM_ASN_MAIN_BATTLE_NON_TARGET_WAVE])
            friendlyShare = friendlyShare * 1.3f;
        PickRmShipFormationSize(&hostile.size, friendlyShare, query->enemyGroup);
        bool const built =
            BuildRmShipGroup(query, ships, &hostile, &position, false, targetName);
        success = success && built;
    }
    if (m_Flags[RM_ASN_WAVE_JUST_AFTER_MAIN_BATTLE_STARTS])
    {
        ResetRmShipBlock(&hostile, 0, 0, 0, 0, 0, 2, 0xf0);
        PickRmShipFormationSize(&hostile.size, share, query->enemyGroup);
        bool const built = BuildRmShipGroup(query, ships, &hostile, &position, false, nullptr);
        success = success && built;
    }
    if (!m_Flags[RM_ASN_CONTINUOUS_REENFORCEMENTS])
        return success;

    ResetRmShipBlock(&hostile, 0, 0, 0, 0, 0, 2, 0x78);
    PickRmShipFormationSize(&hostile.size, share, query->enemyGroup);
    bool const built = BuildRmShipGroup(query, ships, &hostile, &position, false, nullptr);
    success = success && built;
    return success;
}

// FUN_06f9bee0. 0.25 is DAT_06fbbb5c.
bool CRmAssassinateFilter::FillDefensiveSolars(RmOfferQuery const* query,
                                               CRmSolarComponent* solars) const
{
    int const count = (rand() * 3) / 0x8000 + 1;
    solars->m_Active = true;
    solars->m_Position = query->objectivePos;

    std::vector<int> types;
    int const type = 1;
    if (std::find(types.begin(), types.end(), type) == types.end())
        types.insert(types.end(), type);

    RmSolarFormation* const formation = PickSolarFormation(&types);
    if (formation == nullptr)
        return false;

    unsigned long nestedProps = 0;
    pub::System::GetNestedProperties(query->destSys, query->objectivePos, nestedProps);

    std::vector<std::pair<RmKillableSolar*, float>> entries;
    float const total = query->difficulty * 0.25f;
    float const perSolar =
        (float)((double)total / (double)count);
    RmKillableSolar* const entry = PickKillableSolar(
        query->enemyGroup, 1, (unsigned int)nestedProps, perSolar);
    if (entry == nullptr)
        return false;
    entries.insert(entries.end(), 1, std::pair<RmKillableSolar*, float>(entry, perSolar));

    SpawnSolars(query, query->enemyGroup, total, formation, &entries, &solars->m_Solars);
    return true;
}

// FUN_06f9bb00: FUN_06f9af40 without the pk mode (each solar's +0x4d8 is 0).
void CRmAssassinateFilter::SpawnSolars(
    RmOfferQuery const* query, unsigned int enemyGroup, float difficulty,
    RmSolarFormation* formation,
    std::vector<std::pair<RmKillableSolar*, float>> const* entries,
    std::list<RmSolarSpawn>* outSolars) const
{
    int const slotCount = formation->GetSlotCount();
    float committed = 0.0f;
    for (std::vector<std::pair<RmKillableSolar*, float>>::const_iterator entry =
             entries->begin();
         entry != entries->end(); ++entry)
    {
        RmKillableSolar const* const arch = entry->first;
        float const scaled = entry->second;

        float used = 0.0f;
        for (int slotIndex = 0; slotIndex < slotCount; ++slotIndex)
        {
            RmSolarFormationSlot const* const slot =
                formation->GetSlot((unsigned int)slotIndex);
            if (slot->solarType == arch->solarType && (used == 0.0f || committed < difficulty))
            {
                RmSolarSpawn solar;

                std::sprintf(g_RmVignetteSolarName, "Vignette_solar_%X", g_RmVignetteSolarCounter);
                ++g_RmVignetteSolarCounter;
                unsigned int length =
                    (unsigned int)std::strlen(g_RmVignetteSolarName);
                if (length > 0x2f)
                    length = 0x2f;
                std::memcpy(solar.m_Nickname.data, g_RmVignetteSolarName, length);
                solar.m_Nickname.data[length] = '\0';
                solar.m_Nickname.length = length;

                solar.m_Faction = enemyGroup;
                solar.m_Orientation = slot->orientation;
                solar.m_Position.x = slot->position.x + query->objectivePos.x;
                solar.m_Position.y = slot->position.y + query->objectivePos.y;
                solar.m_Position.z = slot->position.z + query->objectivePos.z;
                solar.m_ArchetypeID = arch->archetypeID;
                solar.m_LoadoutID = arch->loadoutID;

                float const fractionCap = 0.999f;                                   // 0x3f7fbe77
                float fraction = (scaled - arch->difficultyMin) /
                                 (arch->difficultyMax - arch->difficultyMin);
                if (!(fraction < fractionCap))
                    fraction = fractionCap;
                int const pilotIndex = (int)(
                    (double)arch->pilotChoices * fraction);
                unsigned int pilotID = CreateID(g_RmSolarPilotNames[pilotIndex]);
                GetPilotPersonality(&pilotID, &solar.m_Personality);

                solar.attitude = -0.9f;
                solar.m_Pilot = 1;
                solar.destSys = query->destSys;
                solar.modeFlag = 0;
                solar.hitpoints = (int)(
                    ((double)arch->hitpointsMax - arch->hitpointsMin) * fraction +
                    arch->hitpointsMin);
                solar.loot.clear();
                solar.solarType = arch->solarType;
                solar.arch = arch;
                used = scaled + used;
                outSolars->push_back(solar);
            }
            if (used + committed >= difficulty)
                break;
        }
        committed = used + committed;
    }
}

// FUN_06f9f6d0. NaN fails the RepReward, RepHit and lower Difficulty tests; the
// |ObjectivePos|^2 sum is unrounded x87 and fails only on == 0.
bool CRandomMissionGenerator::BuildOffer(RmOfferQuery const* query, CRmOffer** outOffer,
                                         CRmTreePath* outPath)
{
    RegisterRmDestSystem(query->destSys);
    if (*outOffer != nullptr)
    {
        (*outOffer)->Release();
        *outOffer = nullptr;
    }

    if (query->offerGroup == -1)
        return false;
    if (query->enemyGroup == 0xffffffff)
        return false;
    if (query->reward <= 0)
        return false;
    if (!(query->repReward > 0.0f))
        return false;
    if (!(query->repHit < 0.0f))
        return false;
    if (query->offerBase == 0)
        return false;
    if (query->difficulty < 0.0f || std::isnan(query->difficulty))
        return false;
    if (query->difficulty > 100.0f)
        return false;
    if (query->objectiveZone == 0)
        return false;
    {
        double const x = query->objectivePos.x;
        double const y = query->objectivePos.y;
        double const z = query->objectivePos.z;
        if (x * x + y * y + z * z == 0.0)
            return false;
    }
    if (query->playerID == 0)
        return false;
    if (query->destSys == 0)
        return false;

    unsigned int const offerNodeID = PickOfferNode(query);
    if (offerNodeID == 0xffffffff)
        return false;
    if (!ChooseTreePath(outPath, offerNodeID, query->difficulty, query->offerGroup))
        return false;
    return BuildOfferFromPath(outPath, query, outOffer);
}

// FUN_06f9e9b0. The system / zone lookups (FUN_06f75f30 -> FUN_06f72cb0) and
// GetFactionProps are unchecked, as retail. Filters are freed with plain operator delete.
bool CRandomMissionGenerator::BuildOfferFromPath(CRmTreePath const* path,
                                                 RmOfferQuery const* query,
                                                 CRmOffer** outOffer)
{
    CRmPathFilter* filter = new CRmPathFilter();
    CSystemInfo* system = FindSystemInfo(&query->destSys);
    unsigned int const zoneTypes = system->FindZone(query->objectiveZone)->m_VignetteType;

    bool builtFlag = false;
    CRmVignetteNode const* node = &m_Nodes.find(m_RootNodeID)->second;
    std::vector<char>::const_iterator bitIt = path->m_Bits.begin();
    for (; bitIt != path->m_Bits.end(); ++bitIt)
    {
        if ((node->m_Params.m_AllowableZoneTypes & zoneTypes) == 0)
            break;
        char const bit = *bitIt;
        if (filter->ApplyNode(node, bit) && filter->HasMissionType())
        {
            CRmPathFilter* specialized = filter->Specialize();
            ::operator delete(static_cast<void*>(filter));
            filter = specialized;
        }
        unsigned int const nextID = (bit == 1) ? node->m_Children[0] : node->m_Children[1];
        node = &m_Nodes.find(nextID)->second;
    }

    if (bitIt == path->m_Bits.end() && filter->CreateOffer(query, outOffer) &&
        *outOffer != nullptr)
    {
        CRmOffer* const offer = *outOffer;
        offer->m_System = FindSystemInfo(&query->destSys);
        offer->m_OfferGroup = query->offerGroup;
        offer->m_HostileGroup = query->enemyGroup;
        offer->m_Difficulty = RemapRmOfferDifficulty(query->difficulty);
        offer->m_Reward = query->reward;
        offer->m_RepHit = query->repHit;
        offer->m_RepReward = query->repReward;
        offer->m_OfferBase = query->offerBase;
        unsigned int const offerGroup = (unsigned int)query->offerGroup;
        offer->m_McCostume = GetFactionProps(&offerGroup)->m_McCostume;
        pub::GetVoiceID(offer->m_VoiceID, "mc_leg_m01");
        BuildOfferTexts(query, path, filter, *outOffer, outOffer);
        // *OutOffer is read again; a local holder plus its by-value copy for FUN_06f9e770.
        CRmOffer* const built = *outOffer;
        if (built->m_MachineType > 0 && built->m_MachineType <= 3)
        {
            RmRef<CRmOffer> holder(built);
            BuildCommSequences(path, holder);
        }
        builtFlag = true;
    }

    ::operator delete(static_cast<void*>(filter));
    return builtFlag;
}

// FUN_06f9e1f0. GetFactionProps (FUN_06f50650) and the node finds (FUN_06f7b0f0) are
// unchecked, and the path iterator has no end check, as retail. For objective texts a later
// node wins. A "replace" offer text resets Text to an empty mad-lib first.
void CRandomMissionGenerator::BuildOfferTexts(RmOfferQuery const* query,
                                              CRmTreePath const* path, CRmPathFilter* filter,
                                              CRmOffer* source, CRmOffer** outOffer)
{
    CRmOffer* const offer = *outOffer;
    FmtStr* const text = &offer->m_Text;
    unsigned int const offerGroup = (unsigned int)query->offerGroup;
    bool const offerGroupSingular = GetFactionProps(&offerGroup)->m_SingularNickname;
    bool const hostileGroupSingular = GetFactionProps(&query->enemyGroup)->m_SingularNickname;

    CRmVignetteNode* node = &m_Nodes.find(m_RootNodeID)->second;
    CRmObjectiveText objectives;
    text->BeginMadLib(0x50001);

    std::vector<char>::const_iterator bitIt = path->m_Bits.begin();
    for (;;)
    {
        std::map<int, CRmParamText> const& nodeTexts = node->m_Params.m_ObjectiveText.m_Texts;
        for (std::map<int, CRmParamText>::const_iterator it = nodeTexts.begin();
             it != nodeTexts.end(); ++it)
        {
            std::pair<std::map<int, CRmParamText>::iterator, bool> inserted =
                objectives.m_Texts.insert(std::make_pair(it->first, CRmParamText()));
            inserted.first->second = it->second;
        }

        std::vector<CRmOfferText>& offerTexts = node->m_Params.m_OfferTexts;
        if (!offerTexts.empty())
        {
            int const count = (int)offerTexts.size();
            int index = 0;
            if (count - 1 != 0)
                index = (rand() * count) / 0x8000;
            CRmOfferText* const chosen = &offerTexts[0] + (unsigned int)index;
            if (!chosen->m_Append)
            {
                text->Destroy();
                text->m_Head = nullptr;
                text->m_MadLibID = 0;
                for (int kind = 0; kind < FmtStr::KIND_COUNT; ++kind)
                    text->m_ValueIndex[kind] = 0;
                text->BeginMadLib(0x50001);
            }
            chosen->Build(offerGroupSingular, hostileGroupSingular, text, source);
        }

        if (!node->m_Params.m_RewardText.IsEmpty())
            offer->m_RewardText = node->m_Params.m_RewardText;
        if (!node->m_Params.m_FailureText.IsEmpty())
            offer->m_FailureText = node->m_Params.m_FailureText;

        if (node->m_Children.empty())
            break;
        unsigned int const nextID = (*bitIt == 1) ? node->m_Children[0] : node->m_Children[1];
        node = &m_Nodes.find(nextID)->second;
        ++bitIt;
    }

    BuildObjectives(query, outOffer, &objectives, filter);
    text->EndMadLib();
}

// FUN_06f9dee0. Objectives: keys 1..3 (guide_to_*) are FUN_06f855f0 (new 0x5c), the rest
// FUN_06f858c0 (new 0x70). A key outside the switch is dropped (retail's inlined insert at
// 06f9e06c reads through a null map). Retail quirk kept: an objective whose key is already
// present is leaked.
void CRandomMissionGenerator::BuildObjectives(RmOfferQuery const* query, CRmOffer** outOffer,
                                              CRmObjectiveText const* texts,
                                              CRmPathFilter* /*Filter*/)
{
    RmRef<CRmOffer> holder(*outOffer);
    CRmVignetteOffer* const offer = static_cast<CRmVignetteOffer*>(holder.Get());
    CRmObjectiveMap* const generalMap = &offer->m_General.m_Objectives;
    CRmObjectiveMap* const solarMap = &offer->m_Solars.m_Objectives;
    CRmObjectiveMap* const targetMap = &offer->m_TargetShips.m_Objectives;
    CRmObjectiveMap* const shipMap = &offer->m_Ships.m_Objectives;

    for (std::map<int, CRmParamText>::const_iterator it = texts->m_Texts.begin();
         it != texts->m_Texts.end(); ++it)
    {
        int key = it->first;
        CRmParamText* objective = nullptr;
        if (key == RM_OBJ_GUIDE_TO_MAIN_BATTLE || key == RM_OBJ_GUIDE_TO_PRE_BATTLE ||
            key == RM_OBJ_GUIDE_TO_MAIN_FROM_PRE)
        {
            CRmObjectiveType2* const guide = new CRmObjectiveType2(&it->second);
            guide->SetMarker(query->destSys, 0x44d, query->objectivePos);
            objective = guide;
        }
        else
        {
            objective = new CRmObjectiveType3(&it->second);
        }

        CRmObjectiveMap* map = nullptr;
        switch (key)
        {
        case RM_OBJ_GUIDE_TO_PRE_BATTLE:
        case RM_OBJ_GUIDE_TO_MAIN_BATTLE:
        case RM_OBJ_RETURN_TO_BATTLE:
        case RM_OBJ_DESTROY_LOOT:
        case RM_OBJ_TRACTOR_LOOT:
        case RM_OBJ_RETURN_LOOT:
        case RM_OBJ_JETTISON_LOOT:
            map = generalMap;
            break;
        case RM_OBJ_KILL_BIG_SOLAR:
        case RM_OBJ_KILL_OTHER_SOLARS:
            map = solarMap;
            break;
        case RM_OBJ_GUIDE_TO_MAIN_FROM_PRE:
        case RM_OBJ_PB_KILL_SHIPS:
        case RM_OBJ_PB_KILL_BIG_SHIPS:
        case RM_OBJ_PB_DONT_KILL_SHIPS:
            map = targetMap;
            break;
        case RM_OBJ_MB_KILL_SHIPS:
        case RM_OBJ_MB_KILL_BIG_SHIPS:
        case RM_OBJ_MB_DONT_KILL_SHIPS:
            map = shipMap;
            break;
        default:
            break;
        }

        switch (key)
        {
        case RM_OBJ_PB_KILL_SHIPS:
        case RM_OBJ_MB_KILL_SHIPS:
            key = RM_OBJ_KILL_SHIPS;
            break;
        case RM_OBJ_PB_KILL_BIG_SHIPS:
        case RM_OBJ_MB_KILL_BIG_SHIPS:
            key = RM_OBJ_KILL_BIG_SHIPS;
            break;
        case RM_OBJ_PB_DONT_KILL_SHIPS:
        case RM_OBJ_MB_DONT_KILL_SHIPS:
            key = RM_OBJ_DONT_KILL_SHIPS;
            break;
        default:
            break;
        }

        // Retail's map insert, inlined in FUN_06f9dee0 after the key switch (06f9e06c), reads
        // [map+0xc] through the null map for a key no case names (an unknown objective_text
        // name). The port drops that objective.
        if (map == nullptr)
        {
            delete objective;
            continue;
        }
        map->m_Objectives.insert(std::make_pair(key, objective));
    }
}

// FUN_06f9e770. Each conversation is a local (FUN_06f849f0) appended by copy. The delay is
// computed on x87 (1/32768 is DAT_06fb4448) and stored as float. Node finds are unchecked.
void CRandomMissionGenerator::BuildCommSequences(CRmTreePath const* path, RmRef<CRmOffer> offer)
{
    CRmVignetteOffer* const vignette = static_cast<CRmVignetteOffer*>(offer.Get());
    CRmVignetteNode const* node = &m_Nodes.find(m_RootNodeID)->second;
    std::vector<char>::const_iterator bitIt = path->m_Bits.begin();
    for (;;)
    {
        std::vector<RmCommSequence> const& sequences = node->m_Params.m_CommSequences;
        for (std::vector<RmCommSequence>::const_iterator sequence = sequences.begin();
             sequence != sequences.end(); ++sequence)
        {
            {
                CRmConversation local;
                vignette->m_General.m_Conversations.insert(vignette->m_General.m_Conversations.end(),
                                                       local);
            }
            CRmConversation& conversation = vignette->m_General.m_Conversations.back();
            conversation.SetTrigger(sequence->m_Trigger);
            double const fraction =
                (double)std::rand() * (double)(3.0517578125e-05f);
            double const delay =
                ((double)sequence->m_MaxDelay - (double)sequence->m_MinDelay) *
                    fraction +
                (double)sequence->m_MinDelay;
            conversation.SetDelay((float)delay);
            for (std::vector<RmCommLine>::const_iterator commLine = sequence->m_Lines.begin();
                 commLine != sequence->m_Lines.end(); ++commLine)
            {
                CRmLine* const line = new CRmLine();
                line->m_TargetKind = sequence->m_Target;
                line->m_SpeakerKind = commLine->speaker;
                line->m_Text = commLine->text;
                CGcsLine* const appended = line;
                conversation.m_Lines.insert(conversation.m_Lines.end(), 1, appended);
            }
        }
        if (node->m_Children.empty())
            break;
        unsigned int const nextID = (*bitIt == 1) ? node->m_Children[0] : node->m_Children[1];
        node = &m_Nodes.find(nextID)->second;
        ++bitIt;
    }
}
