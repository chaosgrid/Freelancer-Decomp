// Loaders and lookups of the faction properties, name tables, faction goods and reputation
// empathy declared in FactionProps.h.
//
// Retail: Content.dll, TU48 (06f4ed80-06f55e20).

#include "FactionProps.h"

#include "Core/ContentInternal.h"    // OpenContentDataINI, g_ContentNextUniqueID
#include "Core/Sort.h"        // ContentSort (VC6 std::sort)
#include "Core/StaticIDs.h"
#include "Core/RandomIndex.h"
#include "NpcArchetypes.h"           // ParseSpaceCostume
#include "Comms/Voices.h"             // FindVoiceProperties, VoiceProperties
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/Controller.h"   // pub::SetTimer, pub::Controller::TimerExpired

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <utility>

std::vector<unsigned int> g_FactionGroups;
FactionPropsMap g_FactionProps;
FactionNamesMap g_FactionNames;
FactionEmpathyMap g_FactionEmpathy;

// Types and helpers local to this file.
namespace
{
    // Three timer message ids drawn in this order (_initterm) from the module id generator
    // DAT_06fce76c: DAT_06fd0cd4 (pilot names), DAT_06fd0cd0 (large ship names), DAT_06fd0ccc
    // (formation designations).
    unsigned int const FACTION_NAME_MSG_PILOT = g_ContentNextUniqueID++;
    unsigned int const FACTION_NAME_MSG_LARGE_SHIP = g_ContentNextUniqueID++;
    unsigned int const FACTION_NAME_MSG_FORMATION = g_ContentNextUniqueID++;

    // FUN_06f53ab0 / the inlined FUN_06f55310 loops: find by the pair only.
    std::vector<FactionNamePairUse>::iterator FindPairUse(std::vector<FactionNamePairUse>* uses,
                                                           int first, int second)
    {
        std::vector<FactionNamePairUse>::iterator it = uses->begin();
        while (it != uses->end() && !(it->first == first && it->second == second))
            ++it;
        return it;
    }

    // FUN_06f52f40 / the inlined name loops: find by the name.
    std::vector<FactionNameUse>::iterator FindNameUse(std::vector<FactionNameUse>* uses, int name)
    {
        std::vector<FactionNameUse>::iterator it = uses->begin();
        while (it != uses->end() && it->name != name)
            ++it;
        return it;
    }

    // FUN_06f52720 / FUN_06f52ff0 / FUN_06f51db0 bodies.
    void AddPairUse(std::vector<FactionNamePairUse>* uses, int first, int second)
    {
        std::vector<FactionNamePairUse>::iterator it = FindPairUse(uses, first, second);
        if (it != uses->end())
        {
            ++it->useCount;
            return;
        }
        FactionNamePairUse use;
        use.first = first;
        use.second = second;
        use.useCount = 1;
        uses->insert(uses->end(), 1, use);
    }

    // FUN_06f52ec0 / FUN_06ef6bb0 paths of FUN_06f51b80.
    void AddNameUse(std::vector<FactionNameUse>* uses, int name)
    {
        std::vector<FactionNameUse>::iterator it = FindNameUse(uses, name);
        if (it != uses->end())
        {
            ++it->useCount;
            return;
        }
        FactionNameUse use;
        use.name = name;
        use.useCount = 1;
        uses->insert(uses->end(), 1, use);
    }

    // FUN_06f52810 and the immediate paths of FUN_06f51ee0 / FUN_06f520d0.
    bool ReleasePairUse(std::vector<FactionNamePairUse>* uses, int first, int second,
                        int* outCount)
    {
        std::vector<FactionNamePairUse>::iterator it = FindPairUse(uses, first, second);
        if (it == uses->end())
        {
            if (outCount != nullptr)
                *outCount = 0;
            return false;
        }
        --it->useCount;
        if (outCount != nullptr)
            *outCount = it->useCount;
        if (it->useCount == 0)
            uses->erase(it);
        return true;
    }

    // FUN_06f526a0 and the immediate path of FUN_06f51fe0.
    bool ReleaseNameUse(std::vector<FactionNameUse>* uses, int name, int* outCount)
    {
        std::vector<FactionNameUse>::iterator it = FindNameUse(uses, name);
        if (it == uses->end())
        {
            if (outCount != nullptr)
                *outCount = 0;
            return false;
        }
        --it->useCount;
        if (outCount != nullptr)
            *outCount = it->useCount;
        if (it->useCount == 0)
            uses->erase(it);
        return true;
    }

    // The predicate of the empathy-rate sort FUN_06f55a00 / FUN_06f55cd0.
    bool EmpathyRateLess(FactionEmpathyRate const& a, FactionEmpathyRate const& b)
    {
        return a.rate < b.rate;
    }

    // The three release timers (30.0f = DAT_06fbb78c / DAT_06fbb790 / DAT_06fbb794).
    void SetFactionNameTimer(unsigned int messageID, unsigned int group)
    {
        pub::Controller::TimerExpired timer;
        timer.param1 = messageID;
        timer.param2 = group;
        pub::SetTimer(g_SpaceSupportControllerID, timer, 30.0f);
    }

    // LAB_06f50160 (vtable 06fbb7a4); retail's second linear find has no effect.
    struct CFactionGroupCollector : public pub::Reputation::CEnumerator
    {
        char Execute(unsigned int groupID) override
        {
            if (std::find(g_FactionGroups.begin(), g_FactionGroups.end(), groupID) ==
                g_FactionGroups.end())
            {
                g_FactionGroups.insert(g_FactionGroups.end(), 1, groupID);
            }
            return 1;
        }
    };

    // LAB_06f50c40 (vtable 06fbb928).
    struct CFactionGroupCounter : public pub::Reputation::CEnumerator
    {
    private:
        int m_Count = 0;              // +0x04

    public:
        char Execute(unsigned int groupID) override
        {
            (void)groupID;
            ++m_Count;
            return 1;
        }

        int GetCount() const
        {
            return m_Count;
        }
    };

    // The reputation clamp of FUN_06f50c50 (x87; DAT_06fbb788 / DAT_06fbb784 are float,
    // DAT_06fbb930 is double 0.1). Retail tests the upper bound twice, once on the unrounded
    // sum and once on the stored float.
    float ClampFactionReputation(double sum)
    {
        double const upper = (double)1.0f - 0.1;
        double const lower = (double)(-1.0f) + 0.1;
        float const sumF = (float)sum;

        double const candidate = (upper < sum) ? upper : (double)sumF;
        if (candidate <= lower)
            return (float)lower;
        if (upper < (double)sumF)
            return (float)upper;
        return sumF;
    }
} // namespace

// ---------------------------------------------------------------------------------------
// CFactionProps
// ---------------------------------------------------------------------------------------

// FUN_06f4f060.
CFactionProps::CFactionProps()
    : CCommReferrable()
    , m_JumpPreference(FACTION_JUMP_ANY)
    , m_ScanChance(1.0f)
    , m_ScanAnnounce(true)
    , m_Legality(FACTION_LEGALITY_UNSET)
    , m_SingularNickname(true)
    , m_McCostume(0)
{
}

// FUN_06f4f3d0.
bool CFactionProps::GetFormation(unsigned int const* key, unsigned int* out) const
{
    std::map<unsigned int, unsigned int>::const_iterator it = m_Formations.find(*key);
    if (it == m_Formations.end())
        return false;
    *out = it->second;
    return true;
}

// FUN_06f4f430.
bool CFactionProps::PickSpaceCostume(int gender, Costume* out) const
{
    std::vector<unsigned int> matches;
    if (!m_SpaceCostumes.empty())
        matches.reserve(m_SpaceCostumes.size());

    // The out-gender slot is the argument's own stack slot in retail.
    for (unsigned int index = 0; index < m_SpaceCostumes.size(); ++index)
    {
        int skeletonGender = gender;
        pub::GF::GetCostumeSkeletonGender(m_SpaceCostumes[index], skeletonGender);
        if (gender == skeletonGender)
            matches.insert(matches.end(), 1, index);
    }

    if (matches.empty())
        return false;

    int const matchCount = (int)matches.size();
    int const pick = RandomIndex(matchCount);
    Costume const& source = m_SpaceCostumes[matches[pick]];
    out->m_PartIDs[0] = source.m_PartIDs[0];
    out->m_PartIDs[1] = source.m_PartIDs[1];
    out->m_PartIDs[2] = source.m_PartIDs[2];
    out->m_PartIDs[3] = source.m_PartIDs[3];
    out->m_AccessoryCount = source.m_AccessoryCount;
    for (int accessory = 0; accessory < (int)out->m_AccessoryCount; ++accessory)
        out->m_AccessoryIDs[accessory] = source.m_AccessoryIDs[accessory];
    return true;
}

// FUN_06f4f620.
bool CFactionProps::PickVoice(unsigned int roles, unsigned int* out) const
{
    std::vector<unsigned int> candidates(m_Voices.begin(), m_Voices.end());

    while (!candidates.empty())
    {
        // One candidate draws index 0 without calling rand().
        int const count = (int)candidates.size();
        int pick = 0;
        if (count != 1)
            pick = RandomIndex(count);

        VoiceProperties* props = FindVoiceProperties(&candidates[pick]);   // FUN_06fa6e50
        if (props != nullptr && props->SupportsRoles(roles))                // FUN_06fa6e30
        {
            *out = candidates[pick];
            return true;
        }
        candidates.erase(candidates.begin() + pick);
    }
    return false;
}

// FUN_06f4f7c0.
bool CFactionProps::PickGender(int* out) const
{
    unsigned int maleCount = 0;
    for (std::vector<unsigned int>::const_iterator it = m_Voices.begin(); it != m_Voices.end(); ++it)
    {
        VoiceProperties* props = FindVoiceProperties(&*it);
        if (props != nullptr && props->SupportsRoles(1))
            ++maleCount;
    }

    if (m_Voices.empty())
        return false;

    // Unsigned compare.
    int const count = (int)m_Voices.size();
    unsigned int const draw = (unsigned int)(RandomIndex(count));
    *out = (draw < maleCount) ? 1 : 2;
    return true;
}

// ---------------------------------------------------------------------------------------
// FactionNames
// ---------------------------------------------------------------------------------------

FactionNameList::FactionNameList()
    : m_Count(0)
{
}

void FactionNameList::AddRange(INIReader* reader)
{
    FactionNameRange range;
    range.first = reader->GetValueInt(0);
    if (reader->IsValueEmpty(1))
        range.last = range.first;
    else
        range.last = reader->GetValueInt(1);
    m_Ranges.insert(m_Ranges.end(), 1, range);
    m_Count += range.last - range.first + 1;
}

// FUN_06f4f020 (unsigned compares).
int FactionNameList::GetName(unsigned int index) const
{
    std::vector<FactionNameRange>::const_iterator range = m_Ranges.begin();
    unsigned int size = (unsigned int)(range->last - range->first + 1);
    while (size <= index)
    {
        index -= size;
        ++range;
        size = (unsigned int)(range->last - range->first + 1);
    }
    return range->first + (int)index;
}

// FUN_06f4f050.
bool FactionNameList::IsEmpty() const
{
    return m_Count == 0;
}

// FUN_06f50ff0. Group (+0x00) is not written.
FactionNames::FactionNames()
    : m_LargeShipDesig(0)
    , m_ShortGroupName(0)
{
    m_RankDesig[0] = 0;
    m_RankDesig[1] = 0;
    m_RankDesig[2] = 0;
    for (int index = 0; index < 8; ++index)
        m_NameIDs[index] = 0;
    m_RankThreshold[0] = 0;
    m_RankThreshold[1] = 0;
}

// FUN_06f52230.
bool FactionNames::ReadINIValue(INIReader* reader)
{
    if (reader->IsValue("affiliation"))
    {
        pub::Reputation::GetReputationGroup(m_Group, reader->GetValueString());
        pub::Reputation::GetShortGroupName(m_Group, m_ShortGroupName);
        return false;
    }
    if (reader->IsValue("firstname"))
        return false;
    if (reader->IsValue("firstname_male"))
    {
        m_MaleFirstNames.AddRange(reader);
        return true;
    }
    if (reader->IsValue("firstname_female"))
    {
        m_FemaleFirstNames.AddRange(reader);
        return true;
    }
    if (reader->IsValue("lastname"))
    {
        m_LastNames.AddRange(reader);
        return true;
    }
    if (reader->IsValue("formation_desig"))
    {
        m_FormationDesigs.AddRange(reader);
        return true;
    }
    if (reader->IsValue("large_ship_names"))
    {
        m_LargeShipNames.AddRange(reader);
        return true;
    }
    if (reader->IsValue("large_ship_desig"))
    {
        m_LargeShipDesig = reader->GetValueInt(0);
        return false;
    }
    if (!reader->IsValue("rank_desig"))
        return false;

    for (int index = 0; index < 3; ++index)
        m_RankDesig[index] = (unsigned int)reader->GetValueInt(index);
    m_RankThreshold[0] = reader->GetValueInt(3);
    m_RankThreshold[1] = reader->GetValueInt(4);
    return false;
}

// FUN_06f521d0.
int FactionNames::GetLargeShipDesig() const
{
    return m_LargeShipDesig;
}

// FUN_06f521e0.
unsigned int FactionNames::GetShortGroupName() const
{
    return m_ShortGroupName;
}

// FUN_06f521f0.
unsigned int FactionNames::GetNameID(int index) const
{
    return m_NameIDs[index];
}

// FUN_06f52200 (signed compares).
unsigned int FactionNames::GetRankDesig(int const* level) const
{
    if (*level < m_RankThreshold[0])
        return m_RankDesig[0];
    if (*level < m_RankThreshold[1])
        return m_RankDesig[1];
    return m_RankDesig[2];
}

// FUN_06f51520.
bool FactionNames::PickPilotName(int* outFirst, int* outLast, int gender, bool reserve)
{
    FactionNameList const* firstNames = (gender == GENDER_MALE) ? &m_MaleFirstNames : &m_FemaleFirstNames;
    int const firstCount = firstNames->m_Count;
    int const lastCount = m_LastNames.m_Count;
    int first = 0;
    int last = 0;
    bool result;

    // Unsigned compare of the use count with the pair count.
    if ((unsigned int)m_PilotNameUses.size() <
        (unsigned int)(lastCount * firstCount))
    {
        if (outFirst != nullptr && outLast != nullptr)
        {
            // Retail quirk: the inner walk compares the counter before its increment, so a
            // first name whose last names are all taken ends with the counter at
            // LastCount + 1 and is accepted like a free pair.
            int outer = 0;
            int const firstStart = RandomIndex(firstCount);
            if (firstCount > 0)
            {
                for (;;)
                {
                    first = firstNames->GetName(
                        (unsigned int)((firstStart + outer) % firstCount));
                    int inner = 0;
                    int const lastStart = RandomIndex(lastCount);
                    for (;;)
                    {
                        last = m_LastNames.GetName(
                            (unsigned int)((lastStart + inner) % lastCount));
                        if (FindPairUse(&m_PilotNameUses, first, last) == m_PilotNameUses.end())
                            break;
                        int const previous = inner;
                        ++inner;
                        if (!(previous < lastCount))
                            break;
                    }
                    if (inner != lastCount)
                        break;
                    ++outer;
                    if (!(outer < firstCount))
                        break;
                }
            }
            result = outer < firstCount;
        }
        else if (outFirst == nullptr && outLast != nullptr)
        {
            // Last name only, key {1, last}.
            first = 1;
            int inner = 0;
            int const start = RandomIndex(lastCount);
            for (;;)
            {
                last = m_LastNames.GetName((unsigned int)((start + inner) % lastCount));
                if (FindPairUse(&m_PilotNameUses, 1, last) == m_PilotNameUses.end())
                    break;
                int const previous = inner;
                ++inner;
                if (!(previous < lastCount))
                    break;
            }
            result = inner != lastCount;
        }
        else
        {
            // First name only, key {first, 1}; the draw and the modulus use the last-name
            // count.
            last = 1;
            int inner = 0;
            int const start = RandomIndex(lastCount);
            for (;;)
            {
                first = firstNames->GetName(
                    (unsigned int)((start + inner) % lastCount));
                if (FindPairUse(&m_PilotNameUses, first, 1) == m_PilotNameUses.end())
                    break;
                int const previous = inner;
                ++inner;
                if (!(previous < lastCount))
                    break;
            }
            result = inner != lastCount;
        }
    }
    else
    {
        // Every pair is in use.
        if (outFirst != nullptr)
            first = firstNames->GetName((unsigned int)RandomIndex(firstCount));
        else
            first = 1;
        if (outLast != nullptr)
            last = m_LastNames.GetName((unsigned int)RandomIndex(lastCount));
        else
            first = 1;                                      // retail writes First, not Last
        result = false;
    }

    if (reserve)
        AddPairUse(&m_PilotNameUses, first, last);
    if (outFirst != nullptr)
        *outFirst = first;
    if (outLast != nullptr)
        *outLast = last;
    return result;
}

// FUN_06f51920.
bool FactionNames::PickFormationDesig(int* outDesig, int* outNumber, bool reserve)
{
    int const count = m_FormationDesigs.m_Count;

    if ((unsigned int)m_FormationDesigUses.size() < (unsigned int)(count * 20))
    {
        // Same walk (and quirk) as the pilot names, 20 numbers per designation.
        int outer = 0;
        int const start = RandomIndex(count);
        if (count > 0)
        {
            for (;;)
            {
                *outDesig = m_FormationDesigs.GetName((unsigned int)((start + outer) % count));
                int inner = 0;
                int const numberStart = RandomIndex(20);
                for (;;)
                {
                    int const number = (numberStart + inner) % 20;
                    *outNumber = number;
                    if (FindPairUse(&m_FormationDesigUses, *outDesig, number) == m_FormationDesigUses.end())
                        break;
                    int const previous = inner;
                    ++inner;
                    if (!(previous < 20))
                        break;
                }
                if (inner != 20)
                    break;
                ++outer;
                if (!(outer < count))
                    break;
            }
        }
        if (reserve)
            AddPairUse(&m_FormationDesigUses, *outDesig, *outNumber);
        return true;
    }

    *outDesig = m_FormationDesigs.GetName((unsigned int)RandomIndex(count));
    int const number = RandomIndex(20);
    *outNumber = number;
    if (reserve)
        AddPairUse(&m_FormationDesigUses, *outDesig, number);
    return false;
}

// FUN_06f51b80.
bool FactionNames::PickLargeShipName(int* outName, bool reserve)
{
    int const count = m_LargeShipNames.m_Count;
    int name;

    if ((unsigned int)m_LargeShipNameUses.size() < (unsigned int)count)
    {
        // The first free name from a random start.
        int draw = RandomIndex(count);
        for (;;)
        {
            name = m_LargeShipNames.GetName((unsigned int)(draw % count));
            ++draw;
            if (FindNameUse(&m_LargeShipNameUses, name) == m_LargeShipNameUses.end())
                break;
        }
        if (reserve)
            AddNameUse(&m_LargeShipNameUses, name);
        *outName = name;
        return true;
    }

    name = m_LargeShipNames.GetName((unsigned int)RandomIndex(count));
    if (reserve)
        AddNameUse(&m_LargeShipNameUses, name);
    *outName = name;
    return false;
}

// FUN_06f51db0.
void FactionNames::AddFormationDesigUse(int desig, int number)
{
    AddPairUse(&m_FormationDesigUses, desig, number);
}

// FUN_06f51ee0.
void FactionNames::ReleasePilotName(int first, int last, bool immediate)
{
    if (immediate)
    {
        ReleasePairUse(&m_PilotNameUses, first, last, nullptr);
        return;
    }
    FactionNamePair pending;
    pending.first = first;
    pending.second = last;
    m_PendingPilotNames.push_back(pending);
    SetFactionNameTimer(FACTION_NAME_MSG_PILOT, m_Group);
}

// FUN_06f51fe0.
void FactionNames::ReleaseLargeShipName(int name, bool immediate)
{
    if (immediate)
    {
        ReleaseNameUse(&m_LargeShipNameUses, name, nullptr);
        return;
    }
    m_PendingLargeShipNames.push_back(name);
    SetFactionNameTimer(FACTION_NAME_MSG_LARGE_SHIP, m_Group);
}

// FUN_06f520d0.
void FactionNames::ReleaseFormationDesig(int desig, int number, bool immediate)
{
    if (immediate)
    {
        ReleasePairUse(&m_FormationDesigUses, desig, number, nullptr);
        return;
    }
    FactionNamePair pending;
    pending.first = desig;
    pending.second = number;
    m_PendingFormationDesigs.push_back(pending);
    SetFactionNameTimer(FACTION_NAME_MSG_FORMATION, m_Group);
}

// FUN_06f513c0.
void __cdecl HandleFactionNameTimer(pub::Controller::TimerExpired const* timer)
{
    unsigned int const group = timer->param2;
    if (timer->param1 == FACTION_NAME_MSG_PILOT)
    {
        FactionNames* names = GetFactionNames(&group);
        names->ReleaseFirstPendingPilotName();
    }
    else if (timer->param1 == FACTION_NAME_MSG_LARGE_SHIP)
    {
        FactionNames* names = GetFactionNames(&group);
        names->ReleaseFirstPendingLargeShipName();
    }
    else if (timer->param1 == FACTION_NAME_MSG_FORMATION)
    {
        FactionNames* names = GetFactionNames(&group);
        names->ReleaseFirstPendingFormationDesig();
    }
}

void FactionNames::ReleaseFirstPendingPilotName()
{
    FactionNamePair const front = m_PendingPilotNames.front();
    ReleasePilotName(front.first, front.second, true);
    m_PendingPilotNames.pop_front();
}

void FactionNames::ReleaseFirstPendingLargeShipName()
{
    int const front = m_PendingLargeShipNames.front();
    ReleaseNameUse(&m_LargeShipNameUses, front, nullptr);
    m_PendingLargeShipNames.pop_front();
}

void FactionNames::ReleaseFirstPendingFormationDesig()
{
    FactionNamePair const front = m_PendingFormationDesigs.front();
    ReleasePairUse(&m_FormationDesigUses, front.first, front.second, nullptr);
    m_PendingFormationDesigs.pop_front();
}

// ---------------------------------------------------------------------------------------
// Loaders
// ---------------------------------------------------------------------------------------

// FUN_06f4f870.
void __cdecl CFactionProps::LoadFactionProps(INIReader* reader)
{
    // Frame locals that outlive a section. Retail never initialises them; the port starts
    // them at 0.
    unsigned int group = 0;
    unsigned int good = 0;
    unsigned int voice = 0;

    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("FactionProps"))
            continue;

        CFactionProps props;
        FactionNames names;

        while (reader->ReadValue())
        {
            if (reader->IsValue("affiliation"))
            {
                pub::Reputation::GetReputationGroup(group, reader->GetValueString());
                names.ReadINIValue(reader);                              // result ignored
            }
            else if (reader->IsValue("scan_announce"))
            {
                props.m_ScanAnnounce = reader->GetValueBool(0);
            }
            else if (reader->IsValue("formation"))
            {
                unsigned int const key = CreateID(reader->GetValueString(0));
                unsigned int const value = CreateID(reader->GetValueString(1));
                if (props.m_Formations.find(key) == props.m_Formations.end())
                    props.m_Formations.insert(std::make_pair(key, value));
            }
            else if (reader->IsValue("scan_chance"))
            {
                props.m_ScanChance = reader->GetValueFloat(0);
            }
            else if (reader->IsValue("npc_ship"))
            {
                unsigned int const arch = CreateID(reader->GetValueString());
                props.m_NpcShips.insert(props.m_NpcShips.end(), 1, arch);
            }
            else if (reader->IsValue("scan_for_cargo"))
            {
                // Appended when not present.
                FactionScanCargo cargo;
                cargo.archetype = 0;
                cargo.level = 0;
                pub::GetGoodID(good, reader->GetValueString(0));
                pub::SpaceObj::GetArchetypeID(good, cargo.archetype);
                int const level = reader->GetValueInt(1);
                if (level == 0)
                    cargo.level = 0;
                else if (level == 1)
                    cargo.level = 1;
                else if (level == 2)
                    cargo.level = 2;

                std::vector<FactionScanCargo>::iterator it = props.m_ScanForCargo.begin();
                while (it != props.m_ScanForCargo.end() &&
                       !(it->archetype == cargo.archetype && it->level == cargo.level))
                {
                    ++it;
                }
                if (it == props.m_ScanForCargo.end())
                    props.m_ScanForCargo.insert(props.m_ScanForCargo.end(), cargo);
            }
            else if (props.ReadCommINIData(*reader))
            {
                // msg_id_prefix.
            }
            else if (reader->IsValue("mc_costume"))
            {
                pub::GetCostumeID(props.m_McCostume, reader->GetValueString(0));
            }
            else if (reader->IsValue("space_costume"))
            {
                // The accessory slots are not cleared.
                Costume appearance;
                appearance.m_PartIDs[0] = 0;
                appearance.m_PartIDs[1] = 0;
                appearance.m_PartIDs[2] = 0;
                appearance.m_PartIDs[3] = 0;
                appearance.m_AccessoryCount = 0;
                ParseSpaceCostume(&appearance, reader);
                props.m_SpaceCostumes.insert(props.m_SpaceCostumes.end(), 1, appearance);
            }
            else if (reader->IsValue("voice"))
            {
                pub::GetVoiceID(voice, reader->GetValueString());
                props.m_Voices.insert(props.m_Voices.end(), 1, voice);
            }
            else if (names.ReadINIValue(reader))
            {
            }
            else if (reader->IsValue("jump_preference"))
            {
                // Retail compares a TString<0x20> copy case-sensitively; a truncated copy can
                // never equal either word, so comparing the value itself is the same test.
                char const* value = reader->GetValueString(0);
                if (value != nullptr && strcmp(value, "jumpgate") == 0)
                    props.m_JumpPreference = FACTION_JUMP_GATE;
                else if (value != nullptr && strcmp(value, "jumphole") == 0)
                    props.m_JumpPreference = FACTION_JUMP_HOLE;
                else
                    props.m_JumpPreference = FACTION_JUMP_ANY;
            }
            else if (reader->IsValue("assassinate_target"))
            {
                unsigned int const target = CreateID(reader->GetValueString(0));
                props.m_AssassinateTargets.insert(props.m_AssassinateTargets.end(), 1, target);
            }
            else if (reader->IsValue("Legality"))
            {
                if (_stricmp(reader->GetValueString(0), "lawful") == 0)
                    props.m_Legality = FACTION_LEGALITY_LAWFUL;
                else if (_stricmp(reader->GetValueString(0), "unlawful") == 0)
                    props.m_Legality = FACTION_LEGALITY_UNLAWFUL;
            }
            else if (reader->IsValue("nickname_plurality"))
            {
                if (_stricmp(reader->GetValueString(0), "singular") == 0)
                    props.m_SingularNickname = true;
                else if (_stricmp(reader->GetValueString(0), "plural") == 0)
                    props.m_SingularNickname = false;
            }
        }

        // Legality name ids.
        if (props.m_Legality == FACTION_LEGALITY_LAWFUL || props.m_Legality == FACTION_LEGALITY_UNLAWFUL)
        {
            unsigned int const legalityID =
                (props.m_Legality == FACTION_LEGALITY_LAWFUL) ? 0x4074u : 0x4075u;
            names.SetNameID(7, legalityID);
            names.SetNameID(3, legalityID);
            names.SetNameID(2, 0x4076);
            names.SetNameID(4, legalityID);
        }

        // An existing key keeps its entry.
        g_FactionNames.insert(std::make_pair(group, names));
        g_FactionProps.insert(std::make_pair(group, props));
    }

    CFactionGroupCollector collector;
    pub::Reputation::EnumerateGroups(collector);
}

// FUN_06f503d0.
void __cdecl CFactionProps::LoadFactionGoods(INIReader* reader)
{
    // The good id outlives the section; retail never initialises it.
    unsigned int good = 0;

    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("FactionGood"))
            continue;

        CFactionProps* props = nullptr;
        unsigned int group = 0xFFFFFFFF;
        while (reader->ReadValue())
        {
            if (reader->IsValue("faction"))
            {
                pub::Reputation::GetReputationGroup(group, reader->GetValueString(0));
                FactionPropsMap::iterator it = g_FactionProps.find(group);
                if (it != g_FactionProps.end())
                    props = &it->second;
                else
                    props = nullptr;
            }
            else if (reader->IsValue("MarketGood"))
            {
                // No null check on the props (retail faults without a faction line).
                pub::GetGoodID(good, reader->GetValueString(0));
                props->m_MarketGoods.insert(props->m_MarketGoods.end(), 1, good);
            }
        }
    }
}

// FUN_06f50880.
void __cdecl LoadFactionEmpathy(char const* relativePath)
{
    INIReader reader;
    if (!OpenContentDataINI(relativePath, &reader))
        return;

    // The group count reserves every section's rate list.
    CFactionGroupCounter counter;
    pub::Reputation::EnumerateGroups(counter);

    // Frame locals of the empathy_rate line; retail never initialises them.
    FactionEmpathyRate rate;
    rate.group = 0;
    rate.rate = 0.0f;

    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("RepChangeEffects"))
            continue;

        FactionEmpathy empathy;
        empathy.eventRates[0] = 0.0f;
        empathy.eventRates[1] = 0.0f;
        empathy.eventRates[2] = 0.0f;
        empathy.eventRates[3] = 0.0f;
        empathy.empathyRates.reserve((unsigned int)counter.GetCount());
        unsigned int group = 0xFFFFFFFF;

        while (reader.ReadValue())
        {
            if (reader.IsValue("empathy_rate"))
            {
                pub::Reputation::GetReputationGroup(rate.group, reader.GetValueString(0));
                rate.rate = reader.GetValueFloat(1);
                empathy.empathyRates.insert(empathy.empathyRates.end(), 1, rate);
            }
            else if (reader.IsValue("group"))
            {
                pub::Reputation::GetReputationGroup(group, reader.GetValueString());
            }
            else if (reader.IsValue("event"))
            {
                char const* event = reader.GetValueString(0);
                int index;
                if (_stricmp(event, "object_destruction") == 0)
                    index = FACTION_EVENT_OBJECT_DESTRUCTION;
                else if (_stricmp(event, "random_mission_success") == 0)
                    index = FACTION_EVENT_RANDOM_MISSION_SUCCESS;
                else if (_stricmp(event, "random_mission_failure") == 0)
                    index = FACTION_EVENT_RANDOM_MISSION_FAILURE;
                else if (_stricmp(event, "random_mission_abortion") == 0)
                    index = FACTION_EVENT_RANDOM_MISSION_ABORTION;
                else
                    continue;
                empathy.eventRates[index] = reader.GetValueFloat(1);
            }
        }

        // FUN_06f55a00. Retail's sort algorithm is kept because it fixes the order of equal
        // rates, which GetFactionHostileGroups exposes.
        if (!empathy.empathyRates.empty())
        {
            FactionEmpathyRate* first = &empathy.empathyRates[0];
            ContentSort(first, first + empathy.empathyRates.size(), &EmpathyRateLess);
        }

        g_FactionEmpathy.insert(std::make_pair(group, empathy));
    }
}

// FUN_06f506a0.
void __cdecl UnloadFactionProps()
{
    g_FactionProps.clear();
}

// FUN_06f50ed0.
void __cdecl UnloadFactionEmpathy()
{
    g_FactionEmpathy.clear();
}

// ---------------------------------------------------------------------------------------
// Lookups
// ---------------------------------------------------------------------------------------

// FUN_06f50650.
CFactionProps* __cdecl GetFactionProps(unsigned int const* group)
{
    FactionPropsMap::iterator it = g_FactionProps.find(*group);
    if (it == g_FactionProps.end())
        return nullptr;
    return &it->second;
}

// FUN_06f51370.
FactionNames* __cdecl GetFactionNames(unsigned int const* group)
{
    FactionNamesMap::iterator it = g_FactionNames.find(*group);
    if (it == g_FactionNames.end())
        return nullptr;
    return &it->second;
}

// FUN_06f50760.
std::vector<unsigned int>* __cdecl GetFactionGroups()
{
    return &g_FactionGroups;
}

// ---------------------------------------------------------------------------------------
// Reputation empathy
// ---------------------------------------------------------------------------------------

// FUN_06f50c50.
void __cdecl ApplyFactionReputationChange(int vibeHandle, float delta, unsigned int group,
                                          bool empathy)
{
    // x87: unordered does not return.
    if (delta == 0.0f)
        return;
    if (group == 0xFFFFFFFF)
        return;

    // The out value is zeroed once; later reads reuse it.
    float reputation = 0.0f;
    pub::Reputation::GetReputation(vibeHandle, group, reputation);
    float clamped = ClampFactionReputation((double)reputation +
                                           (double)delta);
    pub::Reputation::SetReputation(vibeHandle, group, clamped);

    if (!empathy)
        return;

    FactionEmpathyMap::iterator entry = g_FactionEmpathy.find(group);
    if (entry == g_FactionEmpathy.end())
        return;
    for (std::vector<FactionEmpathyRate>::iterator it = entry->second.empathyRates.begin();
         it != entry->second.empathyRates.end(); ++it)
    {
        pub::Reputation::GetReputation(vibeHandle, it->group, reputation);
        double const sum = (double)delta * (double)it->rate +
                           (double)reputation;
        clamped = ClampFactionReputation(sum);
        pub::Reputation::SetReputation(vibeHandle, it->group, clamped);
    }
}

// FUN_06f50e10.
void __cdecl GetFactionHostileGroups(unsigned int group, unsigned int* out, unsigned int count)
{
    FactionEmpathyMap::iterator entry = g_FactionEmpathy.find(group);
    if (entry == g_FactionEmpathy.end())
        return;

    // The list position only moves past a negative rate, so the first rate at or above zero
    // ends the run.
    std::vector<FactionEmpathyRate>::iterator it = entry->second.empathyRates.begin();
    for (unsigned int index = 0; index < count; ++index)
    {
        if (it != entry->second.empathyRates.end() && it->rate < 0.0f)
        {
            out[index] = it->group;
            ++it;
        }
        else
        {
            out[index] = 0xFFFFFFFF;
        }
    }
}

// FUN_06f50f90.
float __cdecl GetFactionEventRate(unsigned int group, int event)
{
    FactionEmpathyMap::iterator entry = g_FactionEmpathy.find(group);
    if (entry == g_FactionEmpathy.end())
        return 0.0f;
    return entry->second.eventRates[event];
}
