// Implementation of the random-mission generator declared in RandomMissionGen.h: the table
// loaders, the offer request and tree walk, the path filters of each mission type, and the
// building of the offers.
//
// Retail: Content.dll.

#include "RandomMissionGen.h"

#include "Comms/Gcs.h"
#include "Comms/Voices.h"
#include "Core/ContentInternal.h"
#include "Core/IDLists.h"
#include "Core/StaticIDs.h"
#include "Core/RandomIndex.h"
#include "Encounters/RandomEncounters.h"
#include "RandomMissionDB.h"
#include "RandomMissionMachine.h"
#include "NPCs/Cargo.h"
#include "Encounters/EncounterParameters.h"
#include "Encounters/Formations.h"
#include "NPCs/FactionProps.h"
#include "NPCs/NpcNames.h"
#include "NPCs/NpcArchetypes.h"
#include "NPCs/PilotPersonalities.h"
#include "RandomMission.h"
#include "RandomMissionOffer.h"
#include "Universe/SystemInfo.h"
#include "Universe/SystemZoneEnumerator.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Server/Pub.h"
#include "Common/WeightedVector.h"
#include "Port/MsvcrtCompat.h"
#include "DACOM/DACOM.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <list>
#include <memory>
#include <set>
#include <utility>
#include <stdlib.h>
#include <string.h>

// =======================================================================================
// Solar formation pick
// =======================================================================================

// Walks the formations in key order; the 0x40th candidate ends the walk at once. The index
// is (rand() * count) / 0x8000 as a signed shift.
// Retail: 0x06f97d90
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

    return candidates[RandomIndex(candidateCount)];
}

// Both radius compares are ordered only. Navmap cell: size and cell are stored as float, the
// quotients are floored as doubles.
// Retail: 0x06f98010
unsigned int __cdecl GetRmZoneAtPosition(CSystemInfo const* system, Vector const* position)
{
    Vector const where = *position;
    unsigned int zones[0x14];
    unsigned int zoneCount = 0;
    pub::System::InZones(system->GetSystemID(), where, 1.0f, zones, 0x14, zoneCount);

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
    pub::GetNavMapScale(system->GetSystemID(), scale);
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
// NpcRankToDiff / Diff2Money
// =======================================================================================

std::map<int, std::vector<float>> g_RmNpcRankToDifficulty;
std::map<float, int> g_RmDiff2Money;

// [RankAndFormationSizeToDifficulty] "NPCRank = rank, diff1, diff2, ...". A repeated rank
// appends to the existing entry.
// Retail: 0x06f98540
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

// Linear interpolation between the entries around difficulty on the x87 stack, truncated
// before RoundRmMoney; the money difference and the lower entry's money are ints.
// Retail: 0x06f98380
unsigned int __cdecl RmDifficultyToMoney(float difficulty)
{
    std::map<float, int>::iterator hi = g_RmDiff2Money.begin();
    while (hi != g_RmDiff2Money.end() && !(hi->first > difficulty))
        ++hi;

    if (hi == g_RmDiff2Money.end())
    {
        // The original returns the map head node's unconstructed value; here the result is
        // 0.
        return 0;
    }

    // The original decrements begin() (no nil check) onto the head node and reads its
    // unconstructed key and value (or, when begin() is the root, lo == hi: NaN -> 0). This
    // needs difficulty below the first Diff2Money key (0 in the data); here the
    // interpolation starts from {0, 0}.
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

// For amount > 100, keep the two leading decimal digits and, when the leading digit is below
// 5, add 5 (third digit >= 5) or 0 in the unit below the second.
// Retail: 0x06f35b50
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
// All reputation groups
// =======================================================================================

CRmAllGroupsEnumerator* g_RmAllGroups = nullptr;

// Retail: 0x06f98bf0
CRmAllGroupsEnumerator::CRmAllGroupsEnumerator()
    : Enumerated(false)
{
    g_RmAllGroups = this;
}

// Retail: 0x06f98c90
CRmAllGroupsEnumerator::~CRmAllGroupsEnumerator()
{
    g_RmAllGroups = nullptr;
}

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

// Variables local to this file.
namespace
{
    CRmAllGroupsEnumerator g_RmAllGroupsInstance;
} // namespace

// =======================================================================================
// Generator root
// =======================================================================================

CRandomMissionGenerator* g_RandomMissionGenerator = nullptr;

// Published before the members are built.
CRmGeneratorRegistration::CRmGeneratorRegistration(CRandomMissionGenerator* generator)
{
    g_RandomMissionGenerator = generator;
}

// Runs after the generator's members are destroyed.
// Retail: 0x06f9fc10
CRmGeneratorRegistration::~CRmGeneratorRegistration()
{
    g_RandomMissionGenerator = nullptr;
}

// Every table is opened with OpenContentDataINI and closed only when it opened.
// Retail: 0x06f9d550
CRandomMissionGenerator::CRandomMissionGenerator()
    : CRmGeneratorRegistration(this)
    , m_Loaded(false)
    , m_Linked(false)
    , m_RootNodeID(0xffffffff)
{
    INIReader reader;
    if (OpenContentDataINI("RandomMissions\\NpcRankToDiff.ini", &reader))
    {
        LoadNpcRankToDifficulty(&reader);
        reader.Close();
    }

    // Read inline; the insert is unique.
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
        LoadRmLootInfo(&reader);
        reader.Close();
    }
    if (OpenContentDataINI("RandomMissions\\SolarFormations.ini", &reader))
    {
        LoadSolarFormations(&reader);
        reader.Close();
    }
    if (OpenContentDataINI("RandomMissions\\KillableSolars.ini", &reader))
    {
        LoadKillableSolars(&reader);
        reader.Close();
    }
    if (OpenContentDataINI("RandomMissions\\VignetteCriticalLoot.ini", &reader))
    {
        LoadVignetteCriticalLoot(&reader);
        reader.Close();
    }
    if (OpenContentDataINI("RandomMissions\\VignetteParams.ini", &reader))
    {
        Load(&reader);
        reader.Close();
    }
}

// g_RandomMissionGenerator is cleared last by the registration base.
// Retail: 0x06f9d970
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

// Retail: 0x06f9f600
void CRandomMissionGenerator::Unload()
{
    m_Loaded = false;
    m_Linked = false;
    m_RootNodeID = 0xffffffff;
    m_LeafNodeIDs.clear();
    m_Nodes.clear();
}

// The node headers run CRmVignetteNode::Load; any other header still inserts a default node
// keyed -1. The insert is unique: an existing key keeps its node.
// Retail: 0x06f9ecb0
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
        m_Nodes.insert(std::make_pair(node.NodeID, node));
    }
    Link();
    m_Loaded = true;
}

// The parent pass goes through map operator[], so a child id with no node of its own gets a
// default node (NodeID -1) inserted; afterwards every child id is a key and the later finds
// always hit.
// Retail: 0x06f9dd50
void CRandomMissionGenerator::Link()
{
    if (m_Linked)
        return;

    for (std::map<unsigned int, CRmVignetteNode>::iterator it = m_Nodes.begin();
         it != m_Nodes.end(); ++it)
    {
        CRmVignetteNode& parent = it->second;
        for (unsigned int index = 0; index < parent.Children.size(); ++index)
        {
            CRmVignetteNode& child = m_Nodes[parent.Children[index]];
            child.Parents.insert(child.Parents.end(), parent.NodeID);
        }
    }

    m_RootNodeID = m_Nodes.begin()->first;
    for (;;)
    {
        CRmVignetteNode& node = m_Nodes.find(m_RootNodeID)->second;
        if (node.Parents.empty())
            break;
        m_RootNodeID = node.Parents[0];
    }

    for (std::map<unsigned int, CRmVignetteNode>::iterator it = m_Nodes.begin();
         it != m_Nodes.end(); ++it)
    {
        CRmVignetteNode& node = it->second;
        if (node.Implemented)
            continue;
        for (unsigned int index = 0; index < node.Children.size(); ++index)
        {
            CRmVignetteNode& child = m_Nodes.find(node.Children[index])->second;
            if (child.Implemented)
            {
                child.Implemented = false;
                DisableChildren(&child.Children);
            }
        }
    }

    for (std::map<unsigned int, CRmVignetteNode>::iterator it = m_Nodes.begin();
         it != m_Nodes.end(); ++it)
    {
        CRmVignetteNode& node = it->second;
        if (node.Implemented && node.Children.empty())
            m_LeafNodeIDs.insert(m_LeafNodeIDs.end(), node.NodeID);
    }

    PropagateDifficultyWindows(m_RootNodeID);
    m_Linked = true;
}

void CRandomMissionGenerator::DisableChildren(std::vector<unsigned int> const* childIDs)
{
    for (unsigned int index = 0; index < childIDs->size(); ++index)
    {
        CRmVignetteNode& child = m_Nodes.find((*childIDs)[index])->second;
        if (child.Implemented)
        {
            child.Implemented = false;
            DisableChildren(&child.Children);
        }
    }
}

// The equal-window search of an empty list is the original's (it never matches). The
// recursion goes into the child's NodeID, not the child id. Children created by Link's
// operator[] carry NodeID -1; the original then searches -1 (and reads the map head node
// when no key -1 exists).
// Retail: 0x06f9dad0
void CRandomMissionGenerator::PropagateDifficultyWindows(unsigned int nodeID)
{
    CRmVignetteNode& node = m_Nodes.find(nodeID)->second;
    if (node.Windows.Windows.empty())
    {
        bool found = false;
        for (std::list<CRmDifficultyWindow>::const_iterator it = node.Windows.Windows.begin();
             it != node.Windows.Windows.end(); ++it)
        {
            if (it->Equals(&node.Params.Difficulty))
            {
                found = true;
                break;
            }
        }
        if (!found)
            node.Windows.PushBack(&node.Params.Difficulty);
    }

    for (unsigned int index = 0; index < node.Children.size(); ++index)
    {
        CRmVignetteNode& child = m_Nodes.find(node.Children[index])->second;

        CRmDifficultyWindowList shifted;
        shifted.Windows = node.Windows.Windows;
        if (shifted.Windows.empty())
        {
            shifted.AddUnique(&child.Params.Difficulty);
        }
        else
        {
            for (std::list<CRmDifficultyWindow>::iterator it = shifted.Windows.begin();
                 it != shifted.Windows.end(); ++it)
            {
                it->Add(&child.Params.Difficulty);
            }
        }
        for (std::list<CRmDifficultyWindow>::const_iterator it = shifted.Windows.begin();
             it != shifted.Windows.end(); ++it)
        {
            child.Windows.AddUnique(&*it);
        }

        PropagateDifficultyWindows(child.NodeID);
    }
}

// =======================================================================================
// Vignette node pieces
// =======================================================================================

CRmDifficultyWindow::CRmDifficultyWindow()
    : m_Min(0.0f)
    , m_Max(0.0f)
{
}

// Retail: 0x06f9d500
CRmDifficultyWindow::CRmDifficultyWindow(float inMin, float inMax)
    : m_Min(inMin)
    , m_Max(inMax)
{
}

CRmDifficultyWindow::~CRmDifficultyWindow()
{
}

// Unordered -> false.
// Retail: 0x06f9cfa0
bool CRmDifficultyWindow::IsInRange(float difficulty) const
{
    return m_Min <= difficulty && difficulty <= m_Max;
}

// All three tests go through the virtual IsInRange.
// Retail: 0x06f98cc0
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

// "difficulty = min, max".
// Retail: 0x06f98d10
void CRmDifficultyWindow::Parse(INIReader* reader)
{
    m_Min = reader->GetValueFloat(0);
    m_Max = reader->GetValueFloat(1);
}

// Retail: 0x06f9cfd0
void CRmDifficultyWindow::Set(float inMin, float inMax)
{
    m_Min = inMin;
    m_Max = inMax;
}

// Unordered -> false.
// Retail: 0x06f98dc0
bool CRmDifficultyWindow::Equals(CRmDifficultyWindow const* other) const
{
    return other->m_Min == m_Min && other->m_Max == m_Max;
}

void CRmDifficultyWindow::Add(CRmDifficultyWindow const* other)
{
    m_Min = other->m_Min + m_Min;
    m_Max = other->m_Max + m_Max;
}

// Retail: 0x06f9dcd0
CRmDifficultyWindowList::~CRmDifficultyWindowList()
{
}

void CRmDifficultyWindowList::AddUnique(CRmDifficultyWindow const* window)
{
    for (std::list<CRmDifficultyWindow>::iterator it = Windows.begin(); it != Windows.end();
         ++it)
    {
        if (window->GetMin() == it->GetMin() && window->GetMax() == it->GetMax())
            return;
    }
    Windows.push_back(*window);
}

void CRmDifficultyWindowList::PushBack(CRmDifficultyWindow const* window)
{
    Windows.push_back(*window);
}

RmOfferTextEntry::RmOfferTextEntry()
    : StrID(0)
    , Form(RM_OFFER_TEXT_DEFAULT)
{
}

CRmOfferText::CRmOfferText()
    : m_Append(false)
{
}

// From value 1 on: a numeric token is the entry's StrID, followed by parameter names; the
// first name not in g_RmTextParamNames closes the entry and is read again as the first token
// of the next one. A non-numeric token ("singular" / "plural" / anything else) leaves the
// entry open.
// Retail: 0x06f99010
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
            m_Entries.insert(m_Entries.end(), RmOfferTextEntry());
            entry = &m_Entries.back();
        }

        char const* token = reader->GetValueString(index);
        if (MsvcrtAtoi(token) != 0)
        {
            entry->StrID = reader->GetValueInt(index);
            ++index;
            while (!reader->IsValueEmpty(index))
            {
                char const* name = reader->GetValueString(index);
                int row = 0;
                for (; row < 15; ++row)
                {
                    if (g_RmTextParamNames[row].Name != nullptr &&
                        _stricmp(name, g_RmTextParamNames[row].Name) == 0)
                        break;
                }
                if (row == 15)
                    break;
                entry->Params.insert(entry->Params.end(), g_RmTextParamNames[row].Value);
                ++index;
            }
            newEntry = true;
        }
        else
        {
            if (_stricmp(token, "singular") == 0)
                entry->Form = RM_OFFER_TEXT_SINGULAR;
            else if (_stricmp(token, "plural") == 0)
                entry->Form = RM_OFFER_TEXT_PLURAL;
            ++index;
        }
    }
}

// Retail: 0x06f99390
bool CRmOfferText::IsEmpty() const
{
    return m_Entries.empty();
}

// RM_OFFER_TEXT_SINGULAR / RM_OFFER_TEXT_PLURAL entries build only when the group named by
// their parameter 1 (offer group) or 2 (hostile group) matches; RM_OFFER_TEXT_DEFAULT always
// builds, any other Form is skipped.
// Retail: 0x06f993c0
void CRmOfferText::Build(bool offerGroupSingular, bool hostileGroupSingular, FmtStr* out,
                         IRmTextParamSource* source)
{
    bool const flag1 = offerGroupSingular;
    bool const flag2 = hostileGroupSingular;
    for (std::vector<RmOfferTextEntry>::iterator entry = m_Entries.begin(); entry != m_Entries.end();
         ++entry)
    {
        bool const has1 = std::find(entry->Params.begin(), entry->Params.end(), 1) !=
                           entry->Params.end();
        bool build = false;
        if (entry->Form == RM_OFFER_TEXT_SINGULAR)
        {
            if (has1 && flag1)
                build = true;
            else if (std::find(entry->Params.begin(), entry->Params.end(), 2) !=
                     entry->Params.end())
                build = flag2;
        }
        else if (entry->Form == RM_OFFER_TEXT_PLURAL)
        {
            if (has1 && !flag1)
                build = true;
            else if (std::find(entry->Params.begin(), entry->Params.end(), 2) !=
                     entry->Params.end())
                build = !flag2;
        }
        else if (entry->Form == RM_OFFER_TEXT_DEFAULT)
        {
            build = true;
        }
        if (!build)
            continue;

        FmtStr part;
        part.BeginMadLib((unsigned int)entry->StrID);
        for (std::vector<int>::iterator param = entry->Params.begin();
             param != entry->Params.end(); ++param)
            source->GetTextParam(*param, &part);
        part.EndMadLib();
        out->AppendFmtStr(part);
    }
}

// A repeated objective re-parses the existing text. As in the original, an unknown name uses
// the bits of this as the key.
// Retail: 0x06f99560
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
        Texts.insert(std::make_pair(objective, CRmParamText()));
    inserted.first->second.Parse(reader, index + 1);
    return 0;
}

RmCommLine::RmCommLine()
    : Speaker(1)
    , Length(0)
{
    Text[0] = '\0';
}

RmCommSequence::RmCommSequence()
    : Trigger(0)
    , Target(1)
    , MinDelay(0.0f)
    , MaxDelay(0.0f)
{
}

// "comm_sequence = trigger, target, f, f, f, {speaker, text}...". No name match keeps the
// default. For the four RM_COMM_GLOBAL_* triggers an unordered maxDelay is not clamped, an
// unordered minDelay is.
// Retail: 0x06f98df0
void RmCommSequence::Parse(INIReader* reader)
{
    char const* triggerName = reader->GetValueString(0);
    for (int row = 0; row < 17; ++row)
    {
        if (g_RmCommTriggerNames[row].Name != nullptr &&
            _stricmp(triggerName, g_RmCommTriggerNames[row].Name) == 0)
        {
            Trigger = g_RmCommTriggerNames[row].Value;
            break;
        }
    }
    char const* targetName = reader->GetValueString(1);
    for (int row = 0; row < 12; ++row)
    {
        if (g_RmCommTargetNames[row].Name != nullptr &&
            _stricmp(targetName, g_RmCommTargetNames[row].Name) == 0)
        {
            Target = g_RmCommTargetNames[row].Value;
            break;
        }
    }
    reader->GetValueFloat(2); // value 2 is read (a missing one is reported) but not kept
    MinDelay = reader->GetValueFloat(3);
    MaxDelay = reader->GetValueFloat(4);
    if (Trigger == RM_COMM_GLOBAL_SUCCESS || Trigger == RM_COMM_GLOBAL_FAIL_COMBAT_RANGE ||
        Trigger == RM_COMM_GLOBAL_FAIL_DESTROYED_CRITICAL_LOOT || Trigger == RM_COMM_GLOBAL_FAIL_OTHER)
    {
        if (MaxDelay > 5.0f)
        {
            MaxDelay = 5.0f;
            if (!(MinDelay < 5.0f))
                MinDelay = 5.0f;
        }
    }

    unsigned int index = 5;
    while (!reader->IsValueEmpty(index))
    {
        Lines.insert(Lines.end(), RmCommLine());
        RmCommLine& line = Lines.back();
        char const* speakerName = reader->GetValueString(index);
        ++index;
        for (int row = 0; row < 12; ++row)
        {
            if (g_RmCommTargetNames[row].Name != nullptr &&
                _stricmp(speakerName, g_RmCommTargetNames[row].Name) == 0)
            {
                line.Speaker = g_RmCommTargetNames[row].Value;
                break;
            }
        }
        char const* lineText = reader->GetValueString(index);
        ++index;
        if (lineText == nullptr)
        {
            line.Length = 0;
            line.Text[0] = '\0';
        }
        else
        {
            unsigned int length = (unsigned int)strlen(lineText);
            if (length >= 0x40)
                length = 0x3f;
            memcpy(line.Text, lineText, length);
            line.Text[length] = '\0';
            line.Length = length;
        }
    }
}

// Retail: 0x06f9efb0
CRmVignetteParams::CRmVignetteParams()
    : Weight(0.0f)
    , AllowableZoneTypes(VIGNETTE_ZONE_OPEN | VIGNETTE_ZONE_FIELD | VIGNETTE_ZONE_EXCLUSION)
{
}

// Retail: 0x06f9f100
CRmVignetteParams::~CRmVignetteParams()
{
}

// Helpers local to this file.
namespace
{
    // "offer_group" / "hostile_group" of CRmVignetteParams::ParseKey: "all" enumerates every
    // group once into g_RmAllGroups.
    void ParseRmReputationGroups(INIReader* reader, std::vector<unsigned int>* groups)
    {
        if (_stricmp(reader->GetValueString(0), "all") == 0)
        {
            CRmAllGroupsEnumerator* allGroups = g_RmAllGroups;
            if (!allGroups->Enumerated)
            {
                pub::Reputation::EnumerateGroups(*allGroups);
                allGroups->Enumerated = true;
            }
            *groups = allGroups->GetGroups();
            return;
        }
        // One output variable for every value; GetReputationGroup writes it on both paths (the
        // id or -1), so its initial value is never read.
        unsigned int groupID = 0;
        for (unsigned int index = 0; !reader->IsValueEmpty(index); ++index)
        {
            pub::Reputation::GetReputationGroup(groupID, reader->GetValueString(index));
            AppendUnique(groups, groupID);
        }
    }
} // namespace

// 1 when the key was one of this block's.
// Retail: 0x06f998c0
char CRmVignetteParams::ParseKey(INIReader* reader)
{
    if (reader->IsValue("weight"))
    {
        Weight = reader->GetValueFloat(0);
        return 1;
    }
    if (reader->IsValue("offer_text"))
    {
        // Appends a {m_Append false, []} element, then parses into it.
        OfferTexts.insert(OfferTexts.end(), CRmOfferText());
        OfferTexts.back().Parse(reader);
        return 1;
    }
    if (reader->IsValue("objective_text"))
    {
        ObjectiveText.Parse(reader, 0);
        return 1;
    }
    if (reader->IsValue("failure_text"))
    {
        FailureText.Parse(reader, 0);
        return 1;
    }
    if (reader->IsValue("reward_text"))
    {
        RewardText.Parse(reader, 0);
        return 1;
    }
    if (reader->IsValue("difficulty"))
    {
        Difficulty.Parse(reader);
        return 1;
    }
    if (reader->IsValue("offer_group"))
    {
        ParseRmReputationGroups(reader, &OfferGroups);
        return 1;
    }
    if (reader->IsValue("hostile_group"))
    {
        ParseRmReputationGroups(reader, &HostileGroups);
        return 1;
    }
    if (reader->IsValue("comm_sequence"))
    {
        CommSequences.insert(CommSequences.end(), RmCommSequence());
        CommSequences.back().Parse(reader);
        return 1;
    }
    if (!reader->IsValue("allowable_zone_types"))
        return 0;

    AllowableZoneTypes = 0;
    for (unsigned int index = 0; !reader->IsValueEmpty(index); ++index)
    {
        if (_stricmp(reader->GetValueString(index), "open") == 0)
            AllowableZoneTypes = AllowableZoneTypes | VIGNETTE_ZONE_OPEN;
        else if (_stricmp(reader->GetValueString(index), "field") == 0)
            AllowableZoneTypes = AllowableZoneTypes | VIGNETTE_ZONE_FIELD;
        else if (_stricmp(reader->GetValueString(index), "exclusion") == 0)
            AllowableZoneTypes = AllowableZoneTypes | VIGNETTE_ZONE_EXCLUSION;
    }
    return 1;
}

CRmVignetteNode::CRmVignetteNode()
    : NodeID(0xffffffff)
    , Implemented(true)
    , FirstChildChance(-1.0f)
{
    Nickname.Clear();
}

// Retail: 0x06f99e40
void CRmVignetteNode::Load(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (!ParseCommonKey(reader))
            Params.ParseKey(reader);
    }
    if (Params.Weight == 0.0f)
        Params.Weight = 1.0f;
}

bool CRmVignetteNode::ParseCommonKey(INIReader* reader)
{
    if (reader->IsValue("node_id"))
    {
        NodeID = (unsigned int)reader->GetValueInt(0);
        return true;
    }
    if (reader->IsValue("child_node"))
    {
        unsigned int childID = (unsigned int)reader->GetValueInt(0);
        Children.insert(Children.end(), childID);
        return true;
    }
    if (reader->IsValue("implemented"))
    {
        Implemented = reader->GetValueBool(0);
        return true;
    }
    if (reader->IsValue("nickname") || reader->IsValue("documentation"))
    {
        Nickname.ID = CreateID(reader->GetValueString());
        return true;
    }
    return false;
}

// Variables local to this file.
namespace
{
    CRandomMissionGenerator g_RandomMissionGeneratorInstance;
} // namespace

// =======================================================================================
// Offer request, tree path, path filters
// =======================================================================================

// Retail: 0x06f9cac0
RmOfferQuery::RmOfferQuery()
    : OfferGroup(-1)
    , EnemyGroup(0xffffffff)
    , Reward(0)
    , RepReward(0.0f)
    , RepHit(0.0f)
    , OfferBase(0)
    , Difficulty(0.0f)
    , ObjectiveZone(0)
    , PlayerID(0)
    , DestSys(0)
{
    ObjectivePos = {0.0f, 0.0f, 0.0f};
}

// No length check on the 0x400-byte buffer, as in the original.
// Retail: 0x06f99ea0
void CRmTreePath::Save(FILE* file)
{
    char text[0x400];
    unsigned int length = 0;
    for (std::vector<char>::const_iterator it = Bits.begin(); it != Bits.end(); ++it)
    {
        text[length] = (*it == 0) ? 'F' : 'T';
        ++length;
    }
    text[length] = '\0';
    fprintf(file, "tree_path = %s\n", text);
}

// The repeated IsValue test is the original's.
// Retail: 0x06f99f10
void CRmTreePath::Load(INIReader* reader)
{
    if (!reader->IsValue("tree_path"))
        return;
    Bits.clear();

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
        Bits.insert(Bits.end(), (char)(text[index] == 'T' ? 1 : 0));
}

CRmPathFilter::CRmPathFilter()
    : m_RandomMission(false)
    , m_DestroySolars(false)
    , m_Assassinate(false)
    , m_DestroyShips(false)
    , m_LootItem(false)
{
}

// Retail: 0x06ea1450
int CRmPathFilter::Slot00() const
{
    return 0;
}

// random_mission does not count.
// Retail: 0x06f9a170
bool CRmPathFilter::HasMissionType() const
{
    return m_DestroySolars || m_Assassinate || m_DestroyShips || m_LootItem;
}

// Only a taken branch (bit != 0) is looked at. The unused IsEmpty call is the original's.
// Retail: 0x06f9a1a0
bool CRmPathFilter::ApplyNode(CRmVignetteNode const* node, char bit)
{
    if (bit == 0)
        return false;
    IDString const& nickname = node->Nickname;
    if (nickname.ID == CreateID("random_mission"))
    {
        m_RandomMission = true;
        return true;
    }
    if (nickname.ID == CreateID("destroy_solars_mission"))
    {
        m_DestroySolars = true;
        return true;
    }
    if (nickname.ID == CreateID("assassinate_mission"))
    {
        m_Assassinate = true;
        return true;
    }
    if (nickname.ID == CreateID("destroy_ships_mission"))
    {
        m_DestroyShips = true;
        return true;
    }
    if (nickname.ID == CreateID("loot_item_mission"))
    {
        m_LootItem = true;
        return true;
    }
    nickname.IsEmpty();
    return false;
}

// Destroy-ships and loot-item start with every flag cleared, unlike the other two.
// Retail: 0x06f9a270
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

// Parameters RM_TEXT_PARAM_OFFER_GROUP .. RM_TEXT_PARAM_BIG_SOLAR and
// RM_TEXT_PARAM_FACTION_HIT .. RM_TEXT_PARAM_TARGET_ZONE.
// Retail: 0x06f9a430
bool CRmPathFilter::SupportsTextParam(int param) const
{
    unsigned int const index = (unsigned int)param - 1;
    if (index > 0xc)
        return false;
    return index <= 2 || index >= 8;
}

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

// Retail: 0x06f06190
bool CRmDestroySolarsFilter::HasMissionType() const
{
    return m_Cavalry;
}

// The names are in field order. The unused IsEmpty call is the original's.
// Retail: 0x06f9a470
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
    IDString const& nickname = node->Nickname;
    for (int index = 0; index < 14; ++index)
    {
        if (nickname.ID == CreateID(names[index]))
        {
            *flags[index] = true;
            return true;
        }
    }
    if (nickname.ID == CreateID("branch"))
        return true;
    nickname.IsEmpty();
    return false;
}

// The cavalry filter starts with every flag cleared, base flags included.
// Retail: 0x06f9a690
CRmPathFilter* CRmDestroySolarsFilter::Specialize() const
{
    if (!m_Cavalry)
        return nullptr;
    return new CRmCavalryFilter();
}

// Retail: 0x06f9abe0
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

// The original shares this body with other functions that return 1.
// Retail: 0x06ee9e10
int CRmDestroySolarsFilter::Slot06() const
{
    return 1;
}

// Retail: 0x06ea1480
bool CRmCavalryFilter::HasMissionType() const
{
    return false;
}

// Retail: 0x06f9a6f0
bool CRmCavalryFilter::ApplyNode(CRmVignetteNode const* /*Node*/, char /*Bit*/)
{
    return false;
}

// Retail: 0x06ea1480
bool CRmDestroyShipsFilter::HasMissionType() const
{
    return false;
}

// Retail: 0x06f9a6f0
bool CRmDestroyShipsFilter::ApplyNode(CRmVignetteNode const* /*Node*/, char /*Bit*/)
{
    return false;
}

// Retail: 0x06ea1480
bool CRmLootItemFilter::HasMissionType() const
{
    return false;
}

// Retail: 0x06f9a6f0
bool CRmLootItemFilter::ApplyNode(CRmVignetteNode const* /*Node*/, char /*Bit*/)
{
    return false;
}

// Node names of CRmAssassinateFilter::ApplyNode in flag order.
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

// Retail: 0x06f9b390
CRmAssassinateFilter::CRmAssassinateFilter()
{
    for (int index = 0; index < RM_ASN_NODE_COUNT; ++index)
        m_Flags[index] = false;
}

// Retail: 0x06f9a400
int CRmAssassinateFilter::Slot00() const
{
    return m_Flags[RM_ASN_ASSASSINATE_SHIP] ? 2 : 3;
}

// Retail: 0x06ea1480
bool CRmAssassinateFilter::HasMissionType() const
{
    return false;
}

// Same shape as CRmDestroySolarsFilter::ApplyNode; the unused IsEmpty call is the original's.
// Retail: 0x06f9b3f0
bool CRmAssassinateFilter::ApplyNode(CRmVignetteNode const* node, char bit)
{
    if (bit == 0)
        return false;
    IDString const& nickname = node->Nickname;
    for (int index = 0; index < RM_ASN_NODE_COUNT; ++index)
    {
        if (nickname.ID == CreateID(g_RmAssassinateNodeNames[index]))
        {
            m_Flags[index] = true;
            return true;
        }
    }
    if (nickname.ID == CreateID("branch"))
        return true;
    nickname.IsEmpty();
    return false;
}

// Retail: 0x06ea1450
CRmPathFilter* CRmAssassinateFilter::Specialize() const
{
    return nullptr;
}

// Retail: 0x06f9ba50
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
// Offer node and tree path choice
// =======================================================================================

// Types and helpers local to this file.
namespace
{
    // {path, weight} entry of the tree path pick.
    struct RmWeightedPath
    {
        CRmTreePath* Path;
        float Weight;
    };
} // namespace

// The candidates are a WeightedVector<unsigned int>. The leaf lookup has no end check, as in
// the original.
// Retail: 0x06f9cb00
unsigned int CRandomMissionGenerator::PickOfferNode(RmOfferQuery const* query)
{
    WeightedVector<unsigned int> candidates;
    unsigned int const offerGroup = (unsigned int)query->OfferGroup;
    for (std::vector<unsigned int>::const_iterator leafIt = m_LeafNodeIDs.begin();
         leafIt != m_LeafNodeIDs.end(); ++leafIt)
    {
        CRmVignetteNode const& node = m_Nodes.find(*leafIt)->second;
        std::vector<unsigned int> const& offerGroups = node.Params.OfferGroups;
        if (std::find(offerGroups.begin(), offerGroups.end(), offerGroup) == offerGroups.end())
            continue;
        std::vector<unsigned int> const& hostileGroups = node.Params.HostileGroups;
        if (std::find(hostileGroups.begin(), hostileGroups.end(), query->EnemyGroup) ==
            hostileGroups.end())
            continue;
        float const difficulty = query->Difficulty;
        for (std::list<CRmDifficultyWindow>::const_iterator window = node.Windows.Windows.begin();
             window != node.Windows.Windows.end(); ++window)
        {
            if (!window->IsInRange(difficulty))
                continue;

            candidates.Items.insert(candidates.Items.end(), 1,
                                    std::pair<unsigned int, float>(node.NodeID,
                                                                   node.Params.Weight));
            break;
        }
    }

    if (candidates.Items.empty())
        return 0xffffffff;

    std::pair<unsigned int, float> const* picked = candidates.Pick();
    if (picked != candidates.Items.data() + candidates.Items.size())
        return picked->first;
    // The original returns the value after the last candidate (undefined); here the result is
    // -1. A zero sum is unreachable while every node weight is forced non-zero
    // (CRmVignetteNode::Load), a run past the end only through float rounding.
    return 0xffffffff;
}

// The decision bits of the current branch live in a function-static list. Node lookups have
// no end check, as in the original.
// Retail: 0x06f9cd00
void CRandomMissionGenerator::CollectTreePaths(std::vector<CRmTreePath>* outPaths,
                                               unsigned int nodeID, CRmDifficultyWindow window,
                                               int offerGroup)
{
    static std::list<char> choices;

    CRmVignetteNode const& node = m_Nodes.find(nodeID)->second;
    if (node.Parents.empty())
    {
        outPaths->insert(outPaths->end(), CRmTreePath());
        std::vector<char>& bits = outPaths->back().Bits;
        for (std::list<char>::const_iterator it = choices.begin(); it != choices.end(); ++it)
            bits.insert(bits.end(), *it);
        return;
    }

    for (std::vector<unsigned int>::const_iterator parentIt = node.Parents.begin();
         parentIt != node.Parents.end(); ++parentIt)
    {
        CRmVignetteNode const& parent = m_Nodes.find(*parentIt)->second;
        char const bit = (parent.Children.front() == nodeID) ? 1 : 0;

        std::list<CRmDifficultyWindow>::const_iterator parentWindow =
            parent.Windows.Windows.begin();
        while (parentWindow != parent.Windows.Windows.end() && !parentWindow->Overlaps(&window))
            ++parentWindow;
        if (parentWindow == parent.Windows.Windows.end())
            continue;

        std::vector<unsigned int> const& offerGroups = parent.Params.OfferGroups;
        if (!offerGroups.empty() &&
            std::find(offerGroups.begin(), offerGroups.end(),
                      (unsigned int)offerGroup) == offerGroups.end())
            continue;

        choices.insert(choices.begin(), bit);
        CRmDifficultyWindow const shifted(window.GetMin() - parent.Params.Difficulty.GetMax(),
                                          window.GetMax() - parent.Params.Difficulty.GetMin());
        CollectTreePaths(outPaths, parent.NodeID, shifted, offerGroup);
        choices.erase(choices.begin());
    }
}

// A chance of exactly -1.0 means 1 / child count. Products are rounded to float at every
// step.
// Retail: 0x06f9d070
CRmTreePath* CRandomMissionGenerator::PickTreePath(std::vector<CRmTreePath>* paths)
{
    std::vector<RmWeightedPath> weighted;
    for (std::vector<CRmTreePath>::iterator pathIt = paths->begin(); pathIt != paths->end();
         ++pathIt)
    {
        RmWeightedPath entry;
        entry.Path = &*pathIt;
        entry.Weight = 1.0f;
        weighted.insert(weighted.end(), entry);
        float& weight = weighted.back().Weight;

        unsigned int currentID = m_RootNodeID;
        for (std::vector<char>::const_iterator bitIt = pathIt->Bits.begin();
             bitIt != pathIt->Bits.end(); ++bitIt)
        {
            CRmVignetteNode const& node = m_Nodes.find(currentID)->second;
            bool const uniform = (node.FirstChildChance == -1.0f);
            double const chance =
                uniform ? 1.0 / (double)node.Children.size()
                         : (double)node.FirstChildChance;
            if (*bitIt == 1)
            {
                weight = (float)(chance * weight);
                currentID = node.Children[0];
            }
            else
            {
                weight = (float)((1.0 - chance) * weight);
                currentID = node.Children[1];
            }
        }
    }

    double sum = 0.0;
    for (std::vector<RmWeightedPath>::const_iterator it = weighted.begin();
         it != weighted.end(); ++it)
        sum += it->Weight;
    float const total = (float)sum;
    if (sum == 0.0)
    {
        // The original returns the value past the end of weighted (heap garbage), which
        // ChooseTreePath then dereferences; here the result is null, which faults there.
        return nullptr;
    }

    float const target = (float)(
        (double)rand() * (double)(3.0517578e-05f) * total);
    double accum = 0.0;
    for (std::vector<RmWeightedPath>::const_iterator it = weighted.begin();
         it != weighted.end(); ++it)
    {
        accum += it->Weight;
        if ((double)target <= accum)
            return it->Path;
    }
    // The original returns the value after the last entry (undefined).
    return nullptr;
}

// True as soon as at least one path exists.
// Retail: 0x06f9d2b0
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
    if (&outPath->Bits != &picked->Bits)
        outPath->Bits = picked->Bits;
    return chosen;
}

// =======================================================================================
// Voice properties
// =======================================================================================

// Declared in Comms/Voices.h with its loader and lookup (Voices.cpp); the definition stays
// here so that its static initialiser keeps its place among this file's.
std::vector<VoiceProperties> g_VoiceProperties;

// =======================================================================================
// Building the offer (RandomMissionOffer.h)
// =======================================================================================

// Types and helpers local to this file.
namespace
{
    // Single player, then multiplayer, indexed by the formation size: nine floats each,
    // stored back to back.
    float const g_RmFormationSizeWeights[18] = {
        0.0f, 0.0f, 3.0f, 9.0f, 6.0f, 2.0f, 1.0f, 1.0f, 1.0f,
        0.0f, 0.0f, 2.0f, 3.0f, 9.0f, 6.0f, 4.0f, 2.0f, 1.0f,
    };

    // A candidate of PickRmShipFormationSize.
    struct RmFormationSizeChoice
    {
        RmShipSize Size;
        float Weight;
    };

    // The counter of the "Vignette_solar_%X" nicknames (both solar spawners).
    unsigned int g_RmVignetteSolarCounter = 0;
    // The buffer both solar spawners format the nickname into.
    char g_RmVignetteSolarName[0x20];

    // The pilots of vignette solars.
    char const* const g_RmSolarPilotNames[4] = {
        "pilot_rm_solar_easiest",
        "pilot_rm_solar_easy",
        "pilot_rm_solar_hard",
        "pilot_rm_solar_hardest",
    };

    // Used by BuildOfferFromPath (x87): the query's difficulty -> the offer's difficulty. NaN
    // takes the log branch.
    float RemapRmOfferDifficulty(float difficulty)
    {
        double const logThreshold = 0.900376;
        double const logScale = 6.3693;
        double const logOffset = 13.668;
        double const cubeScale = 15.193;
        double const squareScale = 28.236;
        double const linearScale = 28.682;
        double const cubicOffset = 1.0113;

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
} // namespace

// The level flags and the weight index (the count; at most 8 with the eight values per rank
// of npcranktodiff.ini) have no bound check, as in the original. The class-id local is a bare
// vector<uint> in the original; GetFactionShipLineArchs reads only that vector, which is
// EncounterShip::ShipClasses here. The weighted pick follows WeightedVector::Pick.
// Retail: 0x06f98780
void __cdecl PickRmShipFormationSize(RmShipSize* out, float difficulty, unsigned int faction)
{
    EncounterShip line;
    line.ShipClasses.push_back(CreateID("class_fighter"));
    std::list<NpcShipArch*> archs;
    GetFactionShipLineArchs(faction, &line, &archs);

    unsigned char levels[0x1a] = {};
    for (std::list<NpcShipArch*>::const_iterator it = archs.begin(); it != archs.end(); ++it)
    {
        int const level = (*it)->Level;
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
        choice.Size.Difficulty = g_RmNpcRankToDifficulty[level][count - 1];
        choice.Size.Level = level;
        choice.Size.Count = count;
        choice.Weight = weights[count];
        choices.insert(choices.end(), 1, choice);
    }

    if (!choices.empty())
    {
        float sum = 0.0f;
        for (unsigned int index = 0; index < choices.size(); ++index)
            sum += choices[index].Weight;
        if (sum != 0.0f)
        {
            float const target = (float)rand() * (1.0f / 32768.0f) * sum;
            float running = 0.0f;
            for (unsigned int index = 0; index < choices.size(); ++index)
            {
                running += choices[index].Weight;
                if (target <= running)
                {
                    *out = choices[index].Size;
                    return;
                }
            }
        }
    }
    out->Count = 0;
}

// Variables local to this file.
namespace
{
    // The counter of the "Vignette_ship_%X" nicknames (BuildRmShips).
    unsigned int g_RmVignetteShipCounter = 0;
    // The buffer BuildRmShips formats the nickname into.
    char g_RmVignetteShipName[0x20];

    // The source name of the error lines.
    char const RANDOM_MISSION_GEN_SOURCE[] = "RandomMissionGen.cpp";
    // The factions whose ship groups BuildRmShips has reported.
    std::set<unsigned int> g_ReportedShipGroupFactions;

    // Logs once per faction why random missions cannot build its ship groups.
    void LogShipGroupFaction(int line, unsigned int faction, unsigned int formationID,
                             char const* problem)
    {
        if (!g_ReportedShipGroupFactions.insert(faction).second)
            return;
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: Faction 0x%08x (formation 0x%08x) %s; random missions with "
                "its ships are not offered\n",
                RANDOM_MISSION_GEN_SOURCE, line, faction, formationID, problem);
    }
} // namespace

// The group's formation is the faction's "fighters" formation (GetFormation, result ignored:
// a faction without one keeps the group's default). A faction with no [FactionProps], or a
// formation that formations.ini does not define, builds no ships.
// Retail: 0x06f97580
bool __cdecl BuildRmShips(RmShipGroup* group, unsigned int groupID, RmShipSize size,
                          int firstTargetFlags, int otherTargetFlags, int firstShipKind,
                          int otherShipKind, RmLootSpawn const* loot, NpcNameParams* targetName,
                          bool matchLevel)
{
    if (size.Count == 0)
        return false;

    unsigned int formationType = CreateID("fighters");
    CFactionProps* const props = GetFactionProps(&groupID);
    if (props == nullptr)
    {
        LogShipGroupFaction(__LINE__, groupID, group->Formation.ID,
                            "has no [FactionProps] in faction_prop.ini");
        return false;
    }
    props->GetFormation(&formationType, &group->Formation.ID);
    Formation const* const formation = FindFormation(&group->Formation.ID);
    if (formation == nullptr)
    {
        LogShipGroupFaction(__LINE__, groupID, group->Formation.ID,
                            "has a fighters formation, or without one the default "
                            "transport_liberty, that formations.ini does not define");
        return false;
    }
    int slotsLeft = (int)formation->Slots.size();

    EncounterShip classes;
    std::vector<unsigned int>& classIDs = classes.ShipClasses;
    unsigned int classID = CreateID("class_fighter");
    AppendUnique(&classIDs, classID);

    char levelClass[8];
    if (size.Level == 0)
        std::strcpy(levelClass, "D1");
    else
        std::sprintf(levelClass, "D%d", size.Level);
    classID = CreateID(levelClass);
    AppendUnique(&classIDs, classID);

    NpcShipArch* const arch = PickFactionShipLineArch(groupID, &classes, -1);
    if (arch == nullptr)
        return false;
    if (matchLevel)
    {
        if (size.Level == 0)
            return false;
        if (std::abs(arch->Level - size.Level) >= 2)
            return false;
    }

    CRmShipSpawn ship;
    bool const hasLoot = (loot != nullptr);
    ship.RandomName = 1;
    ship.Npc.Affiliation = groupID;
    ship.Npc.NpcShipArch.ID = arch->Nickname.ID;
    bool first = true;
    for (int index = 0; index < size.Count; ++index)
    {
        int const slots = slotsLeft;
        --slotsLeft;
        if (slots <= 0)
            break;

        if (first)
        {
            first = false;
            if (hasLoot)
                ship.Loot.insert(ship.Loot.end(), 1, *loot);
            ship.TargetFlags = firstTargetFlags;
            ship.ShipKind = firstShipKind;
            if (firstShipKind == RM_SHIP_KIND_BIG)
            {
                ship.RandomName = 0;
                ship.TargetName = targetName;
            }
        }
        else
        {
            ship.Loot.clear();
            ship.TargetFlags = otherTargetFlags;
            ship.ShipKind = otherShipKind;
            ship.RandomName = 1;
            ship.TargetName = nullptr;
        }

        std::sprintf(g_RmVignetteShipName, "Vignette_ship_%X", g_RmVignetteShipCounter);
        ++g_RmVignetteShipCounter;
        ship.Nickname = g_RmVignetteShipName;
        group->Ships.insert(group->Ships.end(), 1, ship);
    }
    return true;
}

// Helpers local to this file.
namespace
{
    // The faction / mode pairs and the factions already reported by the two loot logs.
    std::set<std::pair<unsigned int, int>> g_ReportedCriticalLoot;
    std::set<unsigned int> g_ReportedBonusLoot;

    // The VignetteCriticalLoot.ini "type" word of a critical loot mode.
    char const* CriticalLootModeName(int mode)
    {
        switch (mode)
        {
        case RM_CRITICAL_LOOT_DESTROY:
            return "destroy";
        case RM_CRITICAL_LOOT_TRACTOR:
            return "tractor";
        case RM_CRITICAL_LOOT_RETURN:
            return "return";
        default:
            return "none";
        }
    }

    // Logs a faction and mode with no [critical_loot], once per pair.
    void LogMissingCriticalLoot(unsigned int faction, int mode)
    {
        if (!g_ReportedCriticalLoot.insert(std::make_pair(faction, mode)).second)
            return;
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: VignetteCriticalLoot.ini has no [critical_loot] for faction "
                "0x%08x with type %s; random missions that need it are not offered\n",
                RANDOM_MISSION_GEN_SOURCE, __LINE__, faction, CriticalLootModeName(mode));
    }

    // Logs a faction with no [RMBonusLoot] at the difficulty, once per faction.
    void LogMissingBonusLoot(unsigned int faction, float difficulty)
    {
        if (!g_ReportedBonusLoot.insert(faction).second)
            return;
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: RMLootInfo.ini has no [RMBonusLoot] with a weight for "
                "faction 0x%08x at difficulty %g; its random mission ships drop no bonus loot\n",
                RANDOM_MISSION_GEN_SOURCE, __LINE__, faction, (double)difficulty);
    }
} // namespace

// The hit points scale constants 0.7f / 0.3f are widened to double. No critical loot for the
// group and mode fails the group (and with it the offer); no bonus loot leaves the group
// without loot.
// Retail: 0x06f979b0
bool __cdecl BuildRmShipGroup(RmOfferQuery const* query, CRmShipComponent* component,
                              RmShipBlock const* block, Vector const* position,
                              bool friendly, NpcNameParams* targetName)
{
    component->Active = true;
    unsigned int const groupID =
        friendly ? (unsigned int)query->OfferGroup : query->EnemyGroup;

    component->Groups.insert(component->Groups.end(), 1, RmShipGroup());
    RmShipGroup* const group = &component->Groups.back();
    group->Required = block->Required;
    group->ClearPriorTargets = block->ClearPriorTargets;
    group->SpawnTriggerMode = block->SpawnTriggerMode;
    group->SpawnTriggerParam = block->SpawnTriggerParam;
    group->Position = *position;
    group->Attitude = friendly ? 0.9f : -0.9f;
    group->System = FindSystemInfo(&query->DestSys);

    int firstTargetFlags = 0;
    int otherTargetFlags = 0;
    if (block->KillAllShips != 0)
    {
        firstTargetFlags = RM_RECORD_FLAG_TARGET;
        otherTargetFlags = RM_RECORD_FLAG_TARGET;
    }
    if (block->HasTargetShip != 0)
    {
        firstTargetFlags = RM_RECORD_FLAG_TARGET;
        otherTargetFlags = 0;
    }

    bool lootFlag = true;
    if (block->DropsCriticalLoot == 0)
    {
        float const roll = (float)((double)rand() *
                                              (double)(1.0f / 32768.0f));
        lootFlag = GetRmBonusLootDropChance() > roll;
    }

    RmLootSpawn loot;
    bool hasLoot = lootFlag;
    if (hasLoot)
    {
        loot.Info.CanAITractor = 0;
        if (block->DropsCriticalLoot != 0)
        {
            RmCriticalLoot* const critical =
                PickCriticalLoot(groupID, (unsigned int)block->CriticalLootMode);
            if (critical == nullptr)
            {
                LogMissingCriticalLoot(groupID, block->CriticalLootMode);
                return false;
            }
            loot.Kind = RM_LOOT_CRITICAL;
            loot.CriticalLoot = critical;
            loot.CriticalLootMode = block->CriticalLootMode;
            loot.Info.EquipArchID = critical->ArchetypeID;
            loot.Info.Units = 1;
        }
        else
        {
            RmBonusLootEntry const* const bonus =
                PickRmBonusLoot(query->EnemyGroup, query->Difficulty);
            if (bonus == nullptr)
            {
                LogMissingBonusLoot(query->EnemyGroup, query->Difficulty);
                hasLoot = false;
            }
            else
            {
                loot.Kind = RM_LOOT_BONUS;
                loot.CriticalLoot = nullptr;
                loot.CriticalLootMode = RM_CRITICAL_LOOT_NONE;
                loot.Info.EquipArchID = bonus->Archetype;
                int const minimum = bonus->NumToDropMin;
                loot.Info.Units = (unsigned int)(
                    RandomIndex(bonus->NumToDropMax - minimum + 1) + minimum);
            }
        }
    }
    if (hasLoot)
    {
        loot.RelPos = 1;
        loot.Info.SystemID = query->DestSys;
        loot.RelPosOffset = {0.0f, 0.0f, 0.0f};
        loot.Info.HitPtsScale = (float)(
            (double)rand() * (double)(1.0f / 32768.0f) *
                (double)0.7f +
            (double)0.3f);
    }

    int const firstShipKind = (block->HasTargetShip != 0) ? RM_SHIP_KIND_BIG : RM_SHIP_KIND_DEFENSIVE;
    return BuildRmShips(group, groupID, block->Size, firstTargetFlags, otherTargetFlags,
                        firstShipKind, 1, hasLoot ? &loot : nullptr, targetName, !friendly);
}

// The base filter never creates an offer.
// Retail: 0x06f9a410
bool CRmPathFilter::CreateOffer(RmOfferQuery const* /*Query*/, CRmOffer** outOffer)
{
    if (*outOffer != nullptr)
    {
        (*outOffer)->Release();
        *outOffer = nullptr;
    }
    return false;
}

// The shares are computed on x87; an unordered divisor becomes 1.0. A friendly block with no
// count gets count 1 (and level 1 for level 0) on a copy of the block. Every block is built
// even after a failure; the results are ANDed.
// Retail: 0x06f9a700
bool CRmDestroySolarsFilter::CreateOffer(RmOfferQuery const* query, CRmOffer** outOffer)
{
    CRmVignetteOffer* const newOffer = new CRmVignetteOffer(RM_MACHINE_DESTROY_SOLARS);
    RmRef<CRmVignetteOffer> holder(newOffer);
    newOffer->Release();
    CRmVignetteOffer* const offer = holder.Get();

    offer->General.Active = true;
    offer->Type = RM_MISSION_TYPE_DESTROY_SOLARS;
    bool success = FillSolarSpawns(query, &offer->Solars);
    Vector const position = query->ObjectivePos;
    offer->Ships.Position = position;

    double divisor =
        (double)((int)m_HostileShipsAfter30S +
                            (int)m_HostileShipsAtInstallation) +
        (double)(int)m_HostileWaves * 0.5;
    if (!(1.0 <= divisor))
        divisor = 1.0;
    float const hostileShare =
        (float)((double)0.6f / divisor * query->Difficulty);
    float const friendlyShare = hostileShare * 0.5f;

    if (m_HostileShipsAtInstallation)
    {
        RmShipBlock block = {};
        block.Required = m_PkHostileShips;
        block.KillAllShips = m_PkHostileShips;
        block.Size.Difficulty = 0.0f;
        block.SpawnTriggerParam = -1;
        PickRmShipFormationSize(&block.Size, hostileShare, query->EnemyGroup);
        bool const built =
            BuildRmShipGroup(query, &offer->Ships, &block, &position, false, nullptr);
        success = success && built;
    }

    if (m_FriendlyShipsAtInstallation)
    {
        RmShipBlock block = {};
        block.Size.Difficulty = 0.0f;
        block.SpawnTriggerMode = RM_SPAWN_PHASE_DELAY;
        block.SpawnTriggerParam = 1;
        PickRmShipFormationSize(&block.Size, friendlyShare, (unsigned int)query->OfferGroup);
        RmShipBlock friendly = block;
        if (block.Size.Count == 0)
        {
            if (block.Size.Level == 0)
                friendly.Size.Level = 1;
            friendly.Size.Count = 1;
        }
        bool const built =
            BuildRmShipGroup(query, &offer->Ships, &friendly, &position, true, nullptr);
        success = success && built;
    }

    if (m_HostileShipsAfter30S)
    {
        RmShipBlock block = {};
        block.Required = m_PkHostileShips;
        block.KillAllShips = m_PkHostileShips;
        block.Size.Difficulty = 0.0f;
        if (m_HostileShipsAtInstallation)
        {
            block.SpawnTriggerMode = RM_SPAWN_SHIPS_LEFT;
            block.SpawnTriggerParam = 1;
        }
        else
        {
            block.SpawnTriggerMode = RM_SPAWN_PHASE_DELAY;
            block.SpawnTriggerParam = 8;
        }
        PickRmShipFormationSize(&block.Size, hostileShare, query->EnemyGroup);
        bool const built =
            BuildRmShipGroup(query, &offer->Ships, &block, &position, false, nullptr);
        success = success && built;
    }

    if (m_FriendlyShipsAfter30S)
    {
        RmShipBlock block = {};
        block.Size.Difficulty = 0.0f;
        block.SpawnTriggerMode = RM_SPAWN_PHASE_DELAY;
        block.SpawnTriggerParam = 9;
        PickRmShipFormationSize(&block.Size, friendlyShare, (unsigned int)query->OfferGroup);
        RmShipBlock friendly = block;
        if (block.Size.Count == 0)
        {
            if (block.Size.Level == 0)
                friendly.Size.Level = 1;
            friendly.Size.Count = 1;
        }
        bool const built =
            BuildRmShipGroup(query, &offer->Ships, &friendly, &position, true, nullptr);
        success = success && built;
    }

    if (m_HostileWaves)
    {
        RmShipBlock block = {};
        block.KillAllShips = m_PkHostileShips;
        block.Size.Difficulty = 0.0f;
        if ((m_HostileShipsAtInstallation || m_HostileShipsAfter30S) && (rand() % 2) != 0)
        {
            block.SpawnTriggerMode = RM_SPAWN_SHIPS_LEFT;
            block.SpawnTriggerParam = 1;
        }
        else
        {
            block.SpawnTriggerMode = RM_SPAWN_PHASE_DELAY;
            block.SpawnTriggerParam = 0xf0;
        }
        PickRmShipFormationSize(&block.Size, hostileShare, query->EnemyGroup);
        bool const built =
            BuildRmShipGroup(query, &offer->Ships, &block, &position, false, nullptr);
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

// Each scale product is stored as float.
// Retail: 0x06f9ac80
bool CRmDestroySolarsFilter::FillSolarSpawns(RmOfferQuery const* query,
                                             CRmSolarComponent* solars) const
{
    solars->Position = query->ObjectivePos;
    solars->Active = true;

    std::vector<int> types;
    if (m_BigSolar)
    {
        AppendUnique(&types, 0);
    }
    if (m_DefensiveSolars)
    {
        AppendUnique(&types, 1);
    }

    RmSolarFormation* const formation = PickSolarFormation(&types);
    if (formation == nullptr)
        return false;

    unsigned long nestedProps = 0;
    pub::System::GetNestedProperties(query->DestSys, query->ObjectivePos, nestedProps);

    std::vector<std::pair<RmKillableSolar*, float>> entries;
    for (std::vector<int>::const_iterator type = types.begin(); type != types.end(); ++type)
    {
        float scaled = query->Difficulty;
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
            query->EnemyGroup, *type, (unsigned int)nestedProps, scaled);
        if (entry == nullptr)
            return false;
        entries.insert(entries.end(), 1, std::pair<RmKillableSolar*, float>(entry, scaled));
    }

    SpawnSolars(query, query->EnemyGroup, query->Difficulty, formation, &entries,
                &solars->Solars);
    return true;
}

// Helpers local to this file.
namespace
{
    // The body of both SpawnSolars: one solar per matching formation slot and entry until the
    // entries' scaled difficulties reach difficulty. An unordered fraction takes the cap. A
    // solar's ModeFlag is RM_RECORD_FLAG_TARGET for a big solar with pkBigSolar and a
    // defensive one with pkDefensiveSolars, else 0.
    void SpawnFormationSolars(RmOfferQuery const* query, unsigned int enemyGroup, float difficulty,
                              RmSolarFormation* formation,
                              std::vector<std::pair<RmKillableSolar*, float>> const* entries,
                              std::list<RmSolarSpawn>* outSolars, bool pkBigSolar,
                              bool pkDefensiveSolars)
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
            if (arch->SolarType == RM_SOLAR_BIG)
            {
                if (pkBigSolar)
                    mode = RM_RECORD_FLAG_TARGET;
            }
            else if (arch->SolarType == RM_SOLAR_DEFENSIVE)
            {
                if (pkDefensiveSolars)
                    mode = RM_RECORD_FLAG_TARGET;
            }

            float used = 0.0f;
            for (int slotIndex = 0; slotIndex < slotCount; ++slotIndex)
            {
                RmSolarFormationSlot const* const slot =
                    formation->GetSlot((unsigned int)slotIndex);
                if (slot->SolarType == arch->SolarType && (used == 0.0f || committed < difficulty))
                {
                    RmSolarSpawn solar;

                    std::sprintf(g_RmVignetteSolarName, "Vignette_solar_%X", g_RmVignetteSolarCounter);
                    ++g_RmVignetteSolarCounter;
                    unsigned int length =
                        (unsigned int)std::strlen(g_RmVignetteSolarName);
                    if (length > 0x2f)
                        length = 0x2f;
                    std::memcpy(solar.Nickname.Data, g_RmVignetteSolarName, length);
                    solar.Nickname.Data[length] = '\0';
                    solar.Nickname.Length = length;

                    solar.Faction = enemyGroup;
                    solar.Orientation = slot->Orientation;
                    solar.Position.x = slot->Position.x + query->ObjectivePos.x;
                    solar.Position.y = slot->Position.y + query->ObjectivePos.y;
                    solar.Position.z = slot->Position.z + query->ObjectivePos.z;
                    solar.ArchetypeID = arch->ArchetypeID;
                    solar.LoadoutID = arch->LoadoutID;

                    float const fractionCap = 0.999f;
                    float fraction = (scaled - arch->DifficultyMin) /
                                     (arch->DifficultyMax - arch->DifficultyMin);
                    if (!(fraction < fractionCap))
                        fraction = fractionCap;
                    int const pilotIndex = (int)(
                        (double)arch->PilotChoices * fraction);
                    unsigned int pilotID = CreateID(g_RmSolarPilotNames[pilotIndex]);
                    GetPilotPersonality(&pilotID, &solar.PilotPersonality);

                    solar.Attitude = -0.9f;
                    solar.Pilot = 1;
                    solar.DestSys = query->DestSys;
                    solar.ModeFlag = mode;
                    solar.Hitpoints = (int)(
                        ((double)arch->HitpointsMax - arch->HitpointsMin) * fraction +
                        arch->HitpointsMin);
                    solar.Loot.clear();
                    solar.SolarType = arch->SolarType;
                    solar.Arch = arch;
                    used = scaled + used;
                    outSolars->push_back(solar);
                }
                if (used + committed >= difficulty)
                    break;
            }
            committed = used + committed;
        }
    }
} // namespace

// Retail: 0x06f9af40
void CRmDestroySolarsFilter::SpawnSolars(
    RmOfferQuery const* query, unsigned int enemyGroup, float difficulty,
    RmSolarFormation* formation,
    std::vector<std::pair<RmKillableSolar*, float>> const* entries,
    std::list<RmSolarSpawn>* outSolars) const
{
    SpawnFormationSolars(query, enemyGroup, difficulty, formation, entries, outSolars, m_PkBigSolar,
                         m_PkDefensiveSolars);
}

// Retail: 0x06f9b790
bool CRmAssassinateFilter::CreateOffer(RmOfferQuery const* query, CRmOffer** outOffer)
{
    CRmVignetteOffer* const newOffer = new CRmVignetteOffer(
        m_Flags[RM_ASN_ASSASSINATE_SHIP] ? RM_MACHINE_ASSASSINATE_SHIP : RM_MACHINE_ASSASSINATE_SOLAR);
    RmRef<CRmVignetteOffer> holder(newOffer);
    newOffer->Release();
    CRmVignetteOffer* const offer = holder.Get();

    offer->General.Active = true;
    if (m_Flags[RM_ASN_ASSASSINATE_SHIP])
    {
        if (m_Flags[RM_ASN_BRING_BACK_LOOT])
            offer->Type = RM_MISSION_TYPE_ASSASSINATE_SHIP_BRING_BACK_LOOT;
        else if (m_Flags[RM_ASN_TRACTOR_IN_LOOT])
            offer->Type = RM_MISSION_TYPE_ASSASSINATE_SHIP_TRACTOR_IN_LOOT;
        else if (m_Flags[RM_ASN_DESTROY_LOOT])
            offer->Type = RM_MISSION_TYPE_ASSASSINATE_SHIP_DESTROY_LOOT;
        else
            offer->Type = RM_MISSION_TYPE_ASSASSINATE_SHIP;
    }
    else
    {
        offer->Type = RM_MISSION_TYPE_ASSASSINATE_SOLAR;
    }

    RmOfferQuery scaled = *query;
    if (m_Flags[RM_ASN_TARGET_DROPS_CRITICAL_LOOT] && m_Flags[RM_ASN_BRING_BACK_LOOT])
        scaled.Difficulty = scaled.Difficulty * 0.9f;

    if (m_Flags[RM_ASN_ASSASSINATE_SHIP])
    {
        FactionNames* const names = GetFactionNames(&scaled.EnemyGroup);
        if (names->GetMaleFirstNames().IsEmpty())
            return false;
        offer->TargetName.Gender = 1;
        NpcNameRequest request;
        if (!BuildNpcName(scaled.EnemyGroup, &request, &offer->TargetName, true))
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
        share = (float)((double)scaled.Difficulty /
                                   (((double)count + 1.0) * 0.5));

    // The target ships replace the success byte; the ship groups are ANDed.
    bool success = true;
    if (m_Flags[RM_ASN_PRE_BATTLE])
        success = FillTargetShips(&scaled, &offer->TargetShips, share, &offer->TargetName);
    bool const ships =
        FillShipGroups(&scaled, &offer->Ships, share, &offer->Solars, &offer->TargetName);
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

// Helpers local to this file.
namespace
{
    // The block templates of FillTargetShips / FillShipGroups.
    void ResetRmShipBlock(RmShipBlock* block, unsigned char required, unsigned char hasTargetShip,
                          unsigned char killAllShips, unsigned char clearPriorTargets, unsigned char dropsCriticalLoot,
                          int spawnTriggerMode, int spawnTriggerParam)
    {
        block->Required = required;
        block->HasTargetShip = hasTargetShip;
        block->KillAllShips = killAllShips;
        block->ClearPriorTargets = clearPriorTargets;
        block->DropsCriticalLoot = dropsCriticalLoot;
        block->Size.Difficulty = 0.0f;
        block->Size.Level = 0;
        block->Size.Count = 0;
        block->CriticalLootMode = RM_CRITICAL_LOOT_NONE;
        block->SpawnTriggerMode = spawnTriggerMode;
        block->SpawnTriggerParam = spawnTriggerParam;
    }

    // The friendly block fix of FillShipGroups (as in CRmDestroySolarsFilter::CreateOffer).
    RmShipBlock CopyFriendlyRmShipBlock(RmShipBlock const* block)
    {
        RmShipBlock copy = *block;
        if (block->Size.Count == 0)
        {
            if (block->Size.Level == 0)
                copy.Size.Level = 1;
            copy.Size.Count = 1;
        }
        return copy;
    }

    // The critical loot mode of a target block: bring_back_loot RM_CRITICAL_LOOT_RETURN, else
    // tractor_in_loot RM_CRITICAL_LOOT_TRACTOR, else destroy_loot RM_CRITICAL_LOOT_DESTROY,
    // else RM_CRITICAL_LOOT_NONE.
    RmCriticalLootMode GetRmCriticalLootKind(bool const* flags)
    {
        if (flags[RM_ASN_BRING_BACK_LOOT])
            return RM_CRITICAL_LOOT_RETURN;
        if (flags[RM_ASN_TRACTOR_IN_LOOT])
            return RM_CRITICAL_LOOT_TRACTOR;
        return flags[RM_ASN_DESTROY_LOOT] ? RM_CRITICAL_LOOT_DESTROY : RM_CRITICAL_LOOT_NONE;
    }
} // namespace

// Ring radii 6000.0 / 5500.0. The end trigger (EndTriggerMode / EndTriggerParam) is stored
// last.
// Retail: 0x06f9c100
bool CRmAssassinateFilter::FillTargetShips(RmOfferQuery const* query,
                                           CRmTargetShipComponent* targetShips, float share,
                                           NpcNameParams* targetName) const
{
    RmEndTriggerMode endTriggerMode = RM_END_NONE;
    int endTriggerParam = -1;
    bool success = true;

    Vector const offset = RandomInsideRing(6000.0f, 6000.0f - 500.0f, 300.0f);
    Vector position;
    position.x = query->ObjectivePos.x + offset.x;
    position.y = query->ObjectivePos.y + offset.y;
    position.z = query->ObjectivePos.z + offset.z;
    targetShips->Position = position;

    RmShipBlock block;
    if (m_Flags[RM_ASN_PK_ALL_SHIPS])
    {
        if (m_Flags[RM_ASN_PRE_BATTLE_WAVE_RUNS])
        {
            endTriggerMode = RM_END_SHIP_COUNT;
            endTriggerParam = 1;
        }
        ResetRmShipBlock(&block, 1, 0, 1, 0, 0, 0, -1);
        PickRmShipFormationSize(&block.Size, share, query->EnemyGroup);
        success = BuildRmShipGroup(query, targetShips, &block, &position, false, nullptr);
        if (m_Flags[RM_ASN_PRE_BATTLE_WAVE2])
        {
            block.SpawnTriggerMode = RM_SPAWN_SHIPS_LEFT;
            block.SpawnTriggerParam = 1;
            PickRmShipFormationSize(&block.Size, share, query->EnemyGroup);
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
                    endTriggerMode = RM_END_SHIP_COUNT;
                    endTriggerParam = 1;
                }
                else
                {
                    endTriggerMode = RM_END_NONE;
                }
            }
            PickRmShipFormationSize(&block.Size, share, query->EnemyGroup);
            success = BuildRmShipGroup(query, targetShips, &block, &position, false, nullptr);
        }
        if (m_Flags[RM_ASN_TARGET_SPAWNS_AT_PRE_BATTLE])
        {
            ResetRmShipBlock(&block, 1, 1, 0, 1, m_Flags[RM_ASN_TARGET_DROPS_CRITICAL_LOOT] ? 1 : 0, 0,
                             -1);
            if (m_Flags[RM_ASN_TARGET_DROPS_CRITICAL_LOOT])
                block.CriticalLootMode = GetRmCriticalLootKind(m_Flags);
            if (m_Flags[RM_ASN_PRE_BATTLE_NON_TARGET_WAVE])
            {
                std::vector<CRmShipSpawn> const& ships = targetShips->Groups.back().Ships;
                if (ships.size() > 1)
                {
                    block.SpawnTriggerMode = RM_SPAWN_SHIPS_LEFT;
                    block.SpawnTriggerParam = 1;
                }
                else
                {
                    block.SpawnTriggerMode = RM_SPAWN_WAVE_DELAY;
                    block.SpawnTriggerParam = 8;
                }
            }
            else
            {
                block.SpawnTriggerMode = RM_SPAWN_DEFAULT;
            }
            endTriggerMode = RM_END_SHIP_HEALTH;
            endTriggerParam = 0x63;
            PickRmShipFormationSize(&block.Size, share * 1.5f, query->EnemyGroup);
            bool const built =
                BuildRmShipGroup(query, targetShips, &block, &position, false, targetName);
            success = success && built;
        }
    }

    targetShips->EndTriggerMode = endTriggerMode;
    targetShips->EndTriggerParam = endTriggerParam;
    return success;
}

// The size picks reuse each block, so a failed pick keeps the previous level.
// Retail: 0x06f9c410
bool CRmAssassinateFilter::FillShipGroups(RmOfferQuery const* query, CRmShipComponent* ships,
                                          float share, CRmSolarComponent* solars,
                                          NpcNameParams* targetName) const
{
    Vector const position = query->ObjectivePos;
    bool success = true;
    if (m_Flags[RM_ASN_DEFENSIVE_SOLARS_AT_MAIN_BATTLE])
        success = FillDefensiveSolars(query, solars);
    ships->Position = query->ObjectivePos;
    float friendlyShare = share * 0.5f;
    unsigned int const offerGroup = (unsigned int)query->OfferGroup;

    RmShipBlock hostile;
    RmShipBlock friendly;
    if (m_Flags[RM_ASN_PK_ALL_SHIPS])
    {
        ResetRmShipBlock(&hostile, 1, 0, 1, 0, 0, 0, -1);
        ResetRmShipBlock(&friendly, 0, 0, 0, 0, 0, 2, 1);
        if (m_Flags[RM_ASN_MAIN_BATTLE_WAVE1])
        {
            PickRmShipFormationSize(&hostile.Size, share, query->EnemyGroup);
            bool const built =
                BuildRmShipGroup(query, ships, &hostile, &position, false, nullptr);
            success = success && built;
        }
        if (m_Flags[RM_ASN_FRIENDLY_SHIPS_AT_MAIN_BATTLE])
        {
            PickRmShipFormationSize(&friendly.Size, friendlyShare, offerGroup);
            RmShipBlock const copy = CopyFriendlyRmShipBlock(&friendly);
            bool const built = BuildRmShipGroup(query, ships, &copy, &position, true, nullptr);
            success = success && built;
        }
        if (m_Flags[RM_ASN_MAIN_BATTLE_WAVE2])
        {
            if (m_Flags[RM_ASN_MAIN_BATTLE_WAVE1])
            {
                hostile.SpawnTriggerMode = RM_SPAWN_SHIPS_LEFT;
                hostile.SpawnTriggerParam = 1;
            }
            else
            {
                hostile.SpawnTriggerMode = RM_SPAWN_PHASE_DELAY;
                hostile.SpawnTriggerParam = 8;
            }
            PickRmShipFormationSize(&hostile.Size, share, query->EnemyGroup);
            bool const built =
                BuildRmShipGroup(query, ships, &hostile, &position, false, nullptr);
            success = success && built;
        }
        if (m_Flags[RM_ASN_FRIENDLY_SHIPS_AFTER30S])
        {
            friendly.SpawnTriggerMode = RM_SPAWN_PHASE_DELAY;
            friendly.SpawnTriggerParam = 0x3c;
            PickRmShipFormationSize(&friendly.Size, friendlyShare, offerGroup);
            RmShipBlock const copy = CopyFriendlyRmShipBlock(&friendly);
            bool const built = BuildRmShipGroup(query, ships, &copy, &position, true, nullptr);
            success = success && built;
        }
        if (m_Flags[RM_ASN_CONTINUOUS_REENFORCEMENTS])
        {
            hostile.Required = 0;
            hostile.KillAllShips = 1;
            hostile.SpawnTriggerMode = RM_SPAWN_WAVE_DELAY;
            hostile.SpawnTriggerParam = 0xf0;
            PickRmShipFormationSize(&hostile.Size, share, query->EnemyGroup);
            bool const built =
                BuildRmShipGroup(query, ships, &hostile, &position, false, nullptr);
            return success && built;
        }
        if (!m_Flags[RM_ASN_FRIENDLY_SHIPS_COME_IN_TO_WHOOP_UP])
            return success;

        friendly.SpawnTriggerMode = RM_SPAWN_WAVE_DELAY;
        friendly.SpawnTriggerParam = 9;
        PickRmShipFormationSize(&friendly.Size, friendlyShare, offerGroup);
        for (int wave = 0; wave < 3; ++wave)
        {
            if (wave != 0)
                friendly.SpawnTriggerParam = 0x19;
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
        PickRmShipFormationSize(&hostile.Size, share, query->EnemyGroup);
        bool const built = BuildRmShipGroup(query, ships, &hostile, &position, false, nullptr);
        success = success && built;
    }
    if (m_Flags[RM_ASN_TARGET_SPAWNS_AT_MAIN_BATTLE])
    {
        ResetRmShipBlock(&hostile, 1, 1, 0, 1, 0, 0, -1);
        if (m_Flags[RM_ASN_MAIN_BATTLE_NON_TARGET_WAVE])
        {
            hostile.SpawnTriggerMode = RM_SPAWN_WAVE_DELAY;
            hostile.SpawnTriggerParam = 0x2d;
        }
        else
        {
            hostile.SpawnTriggerMode = RM_SPAWN_DEFAULT;
        }
        hostile.DropsCriticalLoot = m_Flags[RM_ASN_TARGET_DROPS_CRITICAL_LOOT] ? 1 : 0;
        if (m_Flags[RM_ASN_TARGET_DROPS_CRITICAL_LOOT])
            hostile.CriticalLootMode = GetRmCriticalLootKind(m_Flags);
        friendlyShare = share * 1.5f;
        if (!m_Flags[RM_ASN_MAIN_BATTLE_NON_TARGET_WAVE])
            friendlyShare = friendlyShare * 1.3f;
        PickRmShipFormationSize(&hostile.Size, friendlyShare, query->EnemyGroup);
        bool const built =
            BuildRmShipGroup(query, ships, &hostile, &position, false, targetName);
        success = success && built;
    }
    if (m_Flags[RM_ASN_WAVE_JUST_AFTER_MAIN_BATTLE_STARTS])
    {
        ResetRmShipBlock(&hostile, 0, 0, 0, 0, 0, 2, 0xf0);
        PickRmShipFormationSize(&hostile.Size, share, query->EnemyGroup);
        bool const built = BuildRmShipGroup(query, ships, &hostile, &position, false, nullptr);
        success = success && built;
    }
    if (!m_Flags[RM_ASN_CONTINUOUS_REENFORCEMENTS])
        return success;

    ResetRmShipBlock(&hostile, 0, 0, 0, 0, 0, 2, 0x78);
    PickRmShipFormationSize(&hostile.Size, share, query->EnemyGroup);
    bool const built = BuildRmShipGroup(query, ships, &hostile, &position, false, nullptr);
    success = success && built;
    return success;
}

// Retail: 0x06f9bee0
bool CRmAssassinateFilter::FillDefensiveSolars(RmOfferQuery const* query,
                                               CRmSolarComponent* solars) const
{
    int const count = RandomIndex(3) + 1;
    solars->Active = true;
    solars->Position = query->ObjectivePos;

    std::vector<int> types;
    int const type = 1;
    AppendUnique(&types, type);

    RmSolarFormation* const formation = PickSolarFormation(&types);
    if (formation == nullptr)
        return false;

    unsigned long nestedProps = 0;
    pub::System::GetNestedProperties(query->DestSys, query->ObjectivePos, nestedProps);

    std::vector<std::pair<RmKillableSolar*, float>> entries;
    float const total = query->Difficulty * 0.25f;
    float const perSolar =
        (float)((double)total / (double)count);
    RmKillableSolar* const entry = PickKillableSolar(
        query->EnemyGroup, 1, (unsigned int)nestedProps, perSolar);
    if (entry == nullptr)
        return false;
    entries.insert(entries.end(), 1, std::pair<RmKillableSolar*, float>(entry, perSolar));

    SpawnSolars(query, query->EnemyGroup, total, formation, &entries, &solars->Solars);
    return true;
}

// CRmDestroySolarsFilter::SpawnSolars without the pk mode (each solar's ModeFlag is 0).
// Retail: 0x06f9bb00
void CRmAssassinateFilter::SpawnSolars(
    RmOfferQuery const* query, unsigned int enemyGroup, float difficulty,
    RmSolarFormation* formation,
    std::vector<std::pair<RmKillableSolar*, float>> const* entries,
    std::list<RmSolarSpawn>* outSolars) const
{
    SpawnFormationSolars(query, enemyGroup, difficulty, formation, entries, outSolars, false, false);
}

// NaN fails the RepReward, RepHit and lower Difficulty tests; the |ObjectivePos|^2 sum is
// unrounded x87 and fails only on == 0.
// Retail: 0x06f9f6d0
bool CRandomMissionGenerator::BuildOffer(RmOfferQuery const* query, CRmOffer** outOffer,
                                         CRmTreePath* outPath)
{
    RegisterRmDestSystem(query->DestSys);
    if (*outOffer != nullptr)
    {
        (*outOffer)->Release();
        *outOffer = nullptr;
    }

    if (query->OfferGroup == -1)
        return false;
    if (query->EnemyGroup == 0xffffffff)
        return false;
    if (query->Reward <= 0)
        return false;
    if (!(query->RepReward > 0.0f))
        return false;
    if (!(query->RepHit < 0.0f))
        return false;
    if (query->OfferBase == 0)
        return false;
    if (query->Difficulty < 0.0f || std::isnan(query->Difficulty))
        return false;
    if (query->Difficulty > 100.0f)
        return false;
    if (query->ObjectiveZone == 0)
        return false;
    {
        double const x = query->ObjectivePos.x;
        double const y = query->ObjectivePos.y;
        double const z = query->ObjectivePos.z;
        if (x * x + y * y + z * z == 0.0)
            return false;
    }
    if (query->PlayerID == 0)
        return false;
    if (query->DestSys == 0)
        return false;

    unsigned int const offerNodeID = PickOfferNode(query);
    if (offerNodeID == 0xffffffff)
        return false;
    if (!ChooseTreePath(outPath, offerNodeID, query->Difficulty, query->OfferGroup))
        return false;
    return BuildOfferFromPath(outPath, query, outOffer);
}

// The system / zone lookups and GetFactionProps are unchecked, as in the original. Filters
// are freed with plain operator delete.
// Retail: 0x06f9e9b0
bool CRandomMissionGenerator::BuildOfferFromPath(CRmTreePath const* path,
                                                 RmOfferQuery const* query,
                                                 CRmOffer** outOffer)
{
    CRmPathFilter* filter = new CRmPathFilter();
    CSystemInfo* system = FindSystemInfo(&query->DestSys);
    unsigned int const zoneTypes = system->FindZone(query->ObjectiveZone)->VignetteType;

    bool builtFlag = false;
    CRmVignetteNode const* node = &m_Nodes.find(m_RootNodeID)->second;
    std::vector<char>::const_iterator bitIt = path->Bits.begin();
    for (; bitIt != path->Bits.end(); ++bitIt)
    {
        if ((node->Params.AllowableZoneTypes & zoneTypes) == 0)
            break;
        char const bit = *bitIt;
        if (filter->ApplyNode(node, bit) && filter->HasMissionType())
        {
            CRmPathFilter* specialized = filter->Specialize();
            ::operator delete(static_cast<void*>(filter));
            filter = specialized;
        }
        unsigned int const nextID = (bit == 1) ? node->Children[0] : node->Children[1];
        node = &m_Nodes.find(nextID)->second;
    }

    if (bitIt == path->Bits.end() && filter->CreateOffer(query, outOffer) &&
        *outOffer != nullptr)
    {
        CRmOffer* const offer = *outOffer;
        offer->MissionSystem = FindSystemInfo(&query->DestSys);
        offer->OfferGroup = query->OfferGroup;
        offer->HostileGroup = query->EnemyGroup;
        offer->Difficulty = RemapRmOfferDifficulty(query->Difficulty);
        offer->Reward = query->Reward;
        offer->RepHit = query->RepHit;
        offer->RepReward = query->RepReward;
        offer->OfferBase = query->OfferBase;
        unsigned int const offerGroup = (unsigned int)query->OfferGroup;
        offer->McCostume = GetFactionProps(&offerGroup)->McCostume;
        pub::GetVoiceID(offer->VoiceID, "mc_leg_m01");
        BuildOfferTexts(query, path, filter, *outOffer, outOffer);
        // *outOffer is read again; a local holder plus its by-value copy for
        // BuildCommSequences.
        CRmOffer* const built = *outOffer;
        if (built->MachineType > 0 && built->MachineType <= RM_MACHINE_ASSASSINATE_SOLAR)
        {
            RmRef<CRmOffer> holder(built);
            BuildCommSequences(path, holder);
        }
        builtFlag = true;
    }

    ::operator delete(static_cast<void*>(filter));
    return builtFlag;
}

// GetFactionProps and the node finds are unchecked, and the path iterator has no end check,
// as in the original. For objective texts a later node wins. A "replace" offer text resets
// Text to an empty mad-lib first.
// Retail: 0x06f9e1f0
void CRandomMissionGenerator::BuildOfferTexts(RmOfferQuery const* query,
                                              CRmTreePath const* path, CRmPathFilter* filter,
                                              CRmOffer* source, CRmOffer** outOffer)
{
    CRmOffer* const offer = *outOffer;
    FmtStr* const text = &offer->Text;
    unsigned int const offerGroup = (unsigned int)query->OfferGroup;
    bool const offerGroupSingular = GetFactionProps(&offerGroup)->SingularNickname;
    bool const hostileGroupSingular = GetFactionProps(&query->EnemyGroup)->SingularNickname;

    CRmVignetteNode* node = &m_Nodes.find(m_RootNodeID)->second;
    CRmObjectiveText objectives;
    text->BeginMadLib(0x50001);

    std::vector<char>::const_iterator bitIt = path->Bits.begin();
    for (;;)
    {
        std::map<int, CRmParamText> const& nodeTexts = node->Params.ObjectiveText.Texts;
        for (std::map<int, CRmParamText>::const_iterator it = nodeTexts.begin();
             it != nodeTexts.end(); ++it)
        {
            std::pair<std::map<int, CRmParamText>::iterator, bool> inserted =
                objectives.Texts.insert(std::make_pair(it->first, CRmParamText()));
            inserted.first->second = it->second;
        }

        std::vector<CRmOfferText>& offerTexts = node->Params.OfferTexts;
        if (!offerTexts.empty())
        {
            int const count = (int)offerTexts.size();
            int index = 0;
            if (count - 1 != 0)
                index = RandomIndex(count);
            CRmOfferText* const chosen = &offerTexts[0] + (unsigned int)index;
            if (!chosen->IsAppend())
            {
                text->Reset();
                text->BeginMadLib(0x50001);
            }
            chosen->Build(offerGroupSingular, hostileGroupSingular, text, source);
        }

        if (!node->Params.RewardText.IsEmpty())
            offer->RewardText = node->Params.RewardText;
        if (!node->Params.FailureText.IsEmpty())
            offer->FailureText = node->Params.FailureText;

        if (node->Children.empty())
            break;
        unsigned int const nextID = (*bitIt == 1) ? node->Children[0] : node->Children[1];
        node = &m_Nodes.find(nextID)->second;
        ++bitIt;
    }

    BuildObjectives(query, outOffer, &objectives, filter);
    text->EndMadLib();
}

// Objectives: the three RM_OBJ_GUIDE_TO_* keys get a CRmObjectiveNavMarker, the rest a
// CRmObjectiveTargets. A key outside the switch is dropped (the original's insert reads
// through a null map). As in the original, an objective whose key is already present is
// leaked.
// Retail: 0x06f9dee0
void CRandomMissionGenerator::BuildObjectives(RmOfferQuery const* query, CRmOffer** outOffer,
                                              CRmObjectiveText const* texts,
                                              CRmPathFilter* /*Filter*/)
{
    RmRef<CRmOffer> holder(*outOffer);
    CRmVignetteOffer* const offer = static_cast<CRmVignetteOffer*>(holder.Get());
    CRmObjectiveMap* const generalMap = &offer->General.Objectives;
    CRmObjectiveMap* const solarMap = &offer->Solars.Objectives;
    CRmObjectiveMap* const targetMap = &offer->TargetShips.Objectives;
    CRmObjectiveMap* const shipMap = &offer->Ships.Objectives;

    for (std::map<int, CRmParamText>::const_iterator it = texts->Texts.begin();
         it != texts->Texts.end(); ++it)
    {
        int key = it->first;
        CRmParamText* objective = nullptr;
        if (key == RM_OBJ_GUIDE_TO_MAIN_BATTLE || key == RM_OBJ_GUIDE_TO_PRE_BATTLE ||
            key == RM_OBJ_GUIDE_TO_MAIN_FROM_PRE)
        {
            CRmObjectiveNavMarker* const guide = new CRmObjectiveNavMarker(&it->second);
            guide->SetMarker(query->DestSys, 0x44d, query->ObjectivePos);
            objective = guide;
        }
        else
        {
            objective = new CRmObjectiveTargets(&it->second);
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

        // The original's map insert after the key switch reads through the null map for a key
        // no case names (an unknown objective_text name). Here that objective is dropped.
        if (map == nullptr)
        {
            delete objective;
            continue;
        }
        map->Objectives.insert(std::make_pair(key, objective));
    }
}

// Each conversation is a local appended by copy. The delay is computed on x87 and stored as
// float. Node finds are unchecked.
// Retail: 0x06f9e770
void CRandomMissionGenerator::BuildCommSequences(CRmTreePath const* path, RmRef<CRmOffer> offer)
{
    CRmVignetteOffer* const vignette = static_cast<CRmVignetteOffer*>(offer.Get());
    CRmVignetteNode const* node = &m_Nodes.find(m_RootNodeID)->second;
    std::vector<char>::const_iterator bitIt = path->Bits.begin();
    for (;;)
    {
        std::vector<RmCommSequence> const& sequences = node->Params.CommSequences;
        for (std::vector<RmCommSequence>::const_iterator sequence = sequences.begin();
             sequence != sequences.end(); ++sequence)
        {
            {
                CRmConversation local;
                vignette->General.Conversations.insert(vignette->General.Conversations.end(),
                                                       local);
            }
            CRmConversation& conversation = vignette->General.Conversations.back();
            conversation.SetTrigger(sequence->Trigger);
            double const fraction =
                (double)std::rand() * (double)(3.0517578125e-05f);
            double const delay =
                ((double)sequence->MaxDelay - (double)sequence->MinDelay) *
                    fraction +
                (double)sequence->MinDelay;
            conversation.SetDelay((float)delay);
            for (std::vector<RmCommLine>::const_iterator commLine = sequence->Lines.begin();
                 commLine != sequence->Lines.end(); ++commLine)
            {
                CRmLine* const line = new CRmLine();
                line->TargetKind = sequence->Target;
                line->SpeakerKind = commLine->Speaker;
                line->SetText(commLine->Text);
                CGcsLine* const appended = line;
                conversation.AppendLine(appended);
            }
        }
        if (node->Children.empty())
            break;
        unsigned int const nextID = (*bitIt == 1) ? node->Children[0] : node->Children[1];
        node = &m_Nodes.find(nextID)->second;
        ++bitIt;
    }
}
