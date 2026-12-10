// Loaders and lookups of the faction properties, name tables, faction goods and reputation
// empathy declared in FactionProps.h.
//
// Retail: Content.dll.

#include "FactionProps.h"

#include "Core/ContentInternal.h"
#include "Port/Vc6Sort.h"
#include "Core/StaticIDs.h"
#include "Core/RandomIndex.h"
#include "NpcArchetypes.h"
#include "Comms/Voices.h"
#include "Encounters/Formations.h"
#include "Guides/Guides.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "DACOM/DACOM.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>

std::vector<unsigned int> g_FactionGroups;
FactionPropsMap g_FactionProps;
FactionNamesMap g_FactionNames;
FactionEmpathyMap g_FactionEmpathy;

// Types and helpers local to this file.
namespace
{
    // Three timer message ids drawn in this order from the module's id counter: pilot names,
    // large ship names, formation designations.
    unsigned int const FACTION_NAME_MSG_PILOT = g_ContentNextUniqueID++;
    unsigned int const FACTION_NAME_MSG_LARGE_SHIP = g_ContentNextUniqueID++;
    unsigned int const FACTION_NAME_MSG_FORMATION = g_ContentNextUniqueID++;

    // The formation name words of FactionNames' per-guide-type table.
    constexpr unsigned int PATROL_NAME_STRID = 0x4074;     // "Patrol"
    constexpr unsigned int RAIDERS_NAME_STRID = 0x4075;    // "Raiders"
    constexpr unsigned int CONVOY_NAME_STRID = 0x4076;     // "Convoy"

    // Find by the pair only.
    std::vector<FactionNamePairUse>::iterator FindPairUse(std::vector<FactionNamePairUse>* uses,
                                                           int first, int second)
    {
        std::vector<FactionNamePairUse>::iterator it = uses->begin();
        while (it != uses->end() && !(it->First == first && it->Second == second))
            ++it;
        return it;
    }

    // Find by the name.
    std::vector<FactionNameUse>::iterator FindNameUse(std::vector<FactionNameUse>* uses, int name)
    {
        std::vector<FactionNameUse>::iterator it = uses->begin();
        while (it != uses->end() && it->Name != name)
            ++it;
        return it;
    }

    void AddPairUse(std::vector<FactionNamePairUse>* uses, int first, int second)
    {
        std::vector<FactionNamePairUse>::iterator it = FindPairUse(uses, first, second);
        if (it != uses->end())
        {
            ++it->UseCount;
            return;
        }
        FactionNamePairUse use;
        use.First = first;
        use.Second = second;
        use.UseCount = 1;
        uses->insert(uses->end(), 1, use);
    }

    void AddNameUse(std::vector<FactionNameUse>* uses, int name)
    {
        std::vector<FactionNameUse>::iterator it = FindNameUse(uses, name);
        if (it != uses->end())
        {
            ++it->UseCount;
            return;
        }
        FactionNameUse use;
        use.Name = name;
        use.UseCount = 1;
        uses->insert(uses->end(), 1, use);
    }

    // Also the immediate paths of ReleasePilotName / ReleaseFormationDesig.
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
        --it->UseCount;
        if (outCount != nullptr)
            *outCount = it->UseCount;
        if (it->UseCount == 0)
            uses->erase(it);
        return true;
    }

    // Also the immediate path of ReleaseLargeShipName.
    bool ReleaseNameUse(std::vector<FactionNameUse>* uses, int name, int* outCount)
    {
        std::vector<FactionNameUse>::iterator it = FindNameUse(uses, name);
        if (it == uses->end())
        {
            if (outCount != nullptr)
                *outCount = 0;
            return false;
        }
        --it->UseCount;
        if (outCount != nullptr)
            *outCount = it->UseCount;
        if (it->UseCount == 0)
            uses->erase(it);
        return true;
    }

    // The predicate of the empathy-rate sort.
    bool EmpathyRateLess(FactionEmpathyRate const& a, FactionEmpathyRate const& b)
    {
        return a.Rate < b.Rate;
    }

    // The three release timers (30 s).
    void SetFactionNameTimer(unsigned int messageID, unsigned int group)
    {
        pub::Controller::TimerExpired timer;
        timer.TimerID = messageID;
        timer.UserData = group;
        pub::SetTimer(g_SpaceSupportControllerID, timer, 30.0f);
    }

    // The source name of the loader's error lines.
    const char g_FactionPropsSource[] = "FactionProps.cpp";

    // The original's second linear find has no effect. A group with no [FactionProps] flies
    // no NPC ships; it is left out, so that the faction lookups over all groups find props for
    // every group.
    struct CFactionGroupCollector : public pub::Reputation::CEnumerator
    {
        char const* FileName = "";

        char Execute(unsigned int groupID) override
        {
            if (g_FactionProps.find(groupID) == g_FactionProps.end())
            {
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: %s: reputation group 0x%08x has no [FactionProps]; "
                        "it is left out of the encounter factions\n",
                        g_FactionPropsSource, __LINE__, FileName, groupID);
                return 1;
            }
            if (std::find(g_FactionGroups.begin(), g_FactionGroups.end(), groupID) ==
                g_FactionGroups.end())
            {
                g_FactionGroups.insert(g_FactionGroups.end(), 1, groupID);
            }
            return 1;
        }
    };

    struct CFactionGroupCounter : public pub::Reputation::CEnumerator
    {
    private:
        int m_Count = 0;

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

    // The reputation clamp of ApplyFactionReputationChange (x87; the bounds 1.0 / -1.0 are
    // float, the margin 0.1 is double). The original tests the upper bound twice, once on the
    // unrounded sum and once on the stored float.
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

// Retail: 0x06f4f060
CFactionProps::CFactionProps()
    : CCommReferrable()
    , JumpPreference(FACTION_JUMP_ANY)
    , ScanChance(1.0f)
    , ScanAnnounce(true)
    , Legality(FACTION_LEGALITY_UNSET)
    , SingularNickname(true)
    , McCostume(0)
{
}

// Retail: 0x06f4f3d0
bool CFactionProps::GetFormation(unsigned int const* key, unsigned int* out) const
{
    std::map<unsigned int, unsigned int>::const_iterator it = Formations.find(*key);
    if (it == Formations.end())
        return false;
    *out = it->second;
    return true;
}

// Retail: 0x06f4f430
bool CFactionProps::PickSpaceCostume(int gender, Costume* out) const
{
    std::vector<unsigned int> matches;
    if (!SpaceCostumes.empty())
        matches.reserve(SpaceCostumes.size());

    // The out-gender starts as gender, as in the original.
    for (unsigned int index = 0; index < SpaceCostumes.size(); ++index)
    {
        int skeletonGender = gender;
        pub::GF::GetCostumeSkeletonGender(SpaceCostumes[index], skeletonGender);
        if (gender == skeletonGender)
            matches.insert(matches.end(), 1, index);
    }

    if (matches.empty())
        return false;

    int const matchCount = (int)matches.size();
    int const pick = RandomIndex(matchCount);
    Costume const& source = SpaceCostumes[matches[pick]];
    out->PartIDs[0] = source.PartIDs[0];
    out->PartIDs[1] = source.PartIDs[1];
    out->PartIDs[2] = source.PartIDs[2];
    out->PartIDs[3] = source.PartIDs[3];
    out->AccessoryCount = source.AccessoryCount;
    for (int accessory = 0; accessory < (int)out->AccessoryCount; ++accessory)
        out->AccessoryIDs[accessory] = source.AccessoryIDs[accessory];
    return true;
}

// Retail: 0x06f4f620
bool CFactionProps::PickVoice(unsigned int roles, unsigned int* out) const
{
    std::vector<unsigned int> candidates(Voices.begin(), Voices.end());

    while (!candidates.empty())
    {
        // One candidate draws index 0 without calling rand().
        int const count = (int)candidates.size();
        int pick = 0;
        if (count != 1)
            pick = RandomIndex(count);

        VoiceProperties* props = FindVoiceProperties(&candidates[pick]);
        if (props != nullptr && props->SupportsRoles(roles))
        {
            *out = candidates[pick];
            return true;
        }
        candidates.erase(candidates.begin() + pick);
    }
    return false;
}

// Retail: 0x06f4f7c0
bool CFactionProps::PickGender(int* out) const
{
    unsigned int maleCount = 0;
    for (std::vector<unsigned int>::const_iterator it = Voices.begin(); it != Voices.end(); ++it)
    {
        VoiceProperties* props = FindVoiceProperties(&*it);
        if (props != nullptr && props->SupportsRoles(1))
            ++maleCount;
    }

    if (Voices.empty())
        return false;

    // Unsigned compare.
    int const count = (int)Voices.size();
    unsigned int const draw = (unsigned int)(RandomIndex(count));
    *out = (draw < maleCount) ? 1 : 2;
    return true;
}

// ---------------------------------------------------------------------------------------
// FactionNames
// ---------------------------------------------------------------------------------------

FactionNameList::FactionNameList()
    : Count(0)
{
}

void FactionNameList::AddRange(INIReader* reader)
{
    FactionNameRange range;
    range.First = reader->GetValueInt(0);
    if (reader->IsValueEmpty(1))
        range.Last = range.First;
    else
        range.Last = reader->GetValueInt(1);
    Ranges.insert(Ranges.end(), 1, range);
    Count += range.Last - range.First + 1;
}

// Unsigned compares.
// Retail: 0x06f4f020
int FactionNameList::GetName(unsigned int index) const
{
    std::vector<FactionNameRange>::const_iterator range = Ranges.begin();
    unsigned int size = (unsigned int)(range->Last - range->First + 1);
    while (size <= index)
    {
        index -= size;
        ++range;
        size = (unsigned int)(range->Last - range->First + 1);
    }
    return range->First + (int)index;
}

// Retail: 0x06f4f050
bool FactionNameList::IsEmpty() const
{
    return Count == 0;
}

// m_Group is not written.
// Retail: 0x06f50ff0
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

// Retail: 0x06f52230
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

// Retail: 0x06f521d0
int FactionNames::GetLargeShipDesig() const
{
    return m_LargeShipDesig;
}

// Retail: 0x06f521e0
unsigned int FactionNames::GetShortGroupName() const
{
    return m_ShortGroupName;
}

// Retail: 0x06f521f0
unsigned int FactionNames::GetNameID(int index) const
{
    return m_NameIDs[index];
}

// Signed compares.
// Retail: 0x06f52200
unsigned int FactionNames::GetRankDesig(int const* level) const
{
    if (*level < m_RankThreshold[0])
        return m_RankDesig[0];
    if (*level < m_RankThreshold[1])
        return m_RankDesig[1];
    return m_RankDesig[2];
}

// Retail: 0x06f51520
bool FactionNames::PickPilotName(int* outFirst, int* outLast, int gender, bool reserve)
{
    FactionNameList const* firstNames = (gender == GENDER_MALE) ? &m_MaleFirstNames : &m_FemaleFirstNames;
    int const firstCount = firstNames->Count;
    int const lastCount = m_LastNames.Count;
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
            // lastCount + 1 and is accepted like a free pair.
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
            first = 1;                                      // the original writes first, not last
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

// Retail: 0x06f51920
bool FactionNames::PickFormationDesig(int* outDesig, int* outNumber, bool reserve)
{
    int const count = m_FormationDesigs.Count;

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

// Retail: 0x06f51b80
bool FactionNames::PickLargeShipName(int* outName, bool reserve)
{
    int const count = m_LargeShipNames.Count;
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

// Retail: 0x06f51db0
void FactionNames::AddFormationDesigUse(int desig, int number)
{
    AddPairUse(&m_FormationDesigUses, desig, number);
}

// Retail: 0x06f51ee0
void FactionNames::ReleasePilotName(int first, int last, bool immediate)
{
    if (immediate)
    {
        ReleasePairUse(&m_PilotNameUses, first, last, nullptr);
        return;
    }
    FactionNamePair pending;
    pending.First = first;
    pending.Second = last;
    m_PendingPilotNames.push_back(pending);
    SetFactionNameTimer(FACTION_NAME_MSG_PILOT, m_Group);
}

// Retail: 0x06f51fe0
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

// Retail: 0x06f520d0
void FactionNames::ReleaseFormationDesig(int desig, int number, bool immediate)
{
    if (immediate)
    {
        ReleasePairUse(&m_FormationDesigUses, desig, number, nullptr);
        return;
    }
    FactionNamePair pending;
    pending.First = desig;
    pending.Second = number;
    m_PendingFormationDesigs.push_back(pending);
    SetFactionNameTimer(FACTION_NAME_MSG_FORMATION, m_Group);
}

// Retail: 0x06f513c0
void __cdecl HandleFactionNameTimer(pub::Controller::TimerExpired const* timer)
{
    unsigned int const group = timer->UserData;
    if (timer->TimerID == FACTION_NAME_MSG_PILOT)
    {
        FactionNames* names = GetFactionNames(&group);
        names->ReleaseFirstPendingPilotName();
    }
    else if (timer->TimerID == FACTION_NAME_MSG_LARGE_SHIP)
    {
        FactionNames* names = GetFactionNames(&group);
        names->ReleaseFirstPendingLargeShipName();
    }
    else if (timer->TimerID == FACTION_NAME_MSG_FORMATION)
    {
        FactionNames* names = GetFactionNames(&group);
        names->ReleaseFirstPendingFormationDesig();
    }
}

void FactionNames::ReleaseFirstPendingPilotName()
{
    FactionNamePair const front = m_PendingPilotNames.front();
    ReleasePilotName(front.First, front.Second, true);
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
    ReleasePairUse(&m_FormationDesigUses, front.First, front.Second, nullptr);
    m_PendingFormationDesigs.pop_front();
}

// ---------------------------------------------------------------------------------------
// Loaders
// ---------------------------------------------------------------------------------------

// Retail: 0x06f4f870
void __cdecl CFactionProps::LoadFactionProps(INIReader* reader)
{
    // Locals that outlive a section. The original never initialises them; here they start
    // at 0.
    unsigned int group = 0;
    unsigned int good = 0;
    unsigned int voice = 0;

    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("FactionProps"))
            continue;

        CFactionProps props;
        FactionNames names;
        // Kept for the error lines below; the reader reuses its value buffer.
        std::string affiliationName;

        while (reader->ReadValue())
        {
            if (reader->IsValue("affiliation"))
            {
                affiliationName = reader->GetValueString();
                pub::Reputation::GetReputationGroup(group, reader->GetValueString());
                names.ReadINIValue(reader);                              // result ignored
            }
            else if (reader->IsValue("scan_announce"))
            {
                props.ScanAnnounce = reader->GetValueBool(0);
            }
            else if (reader->IsValue("formation"))
            {
                // A formation that formations.ini does not define is left out; the faction's
                // ships of that guide type fly without a formation layout.
                unsigned int const key = CreateID(reader->GetValueString(0));
                unsigned int const value = CreateID(reader->GetValueString(1));
                if (FindFormation(&value) == nullptr)
                {
                    g_Fdump(FDUMP_ERROR,
                            "%s(%d) : *** ERROR: %s: [FactionProps] %s names formation %s, which "
                            "does not exist; the line is left out\n",
                            g_FactionPropsSource, __LINE__, reader->GetFileName(),
                            affiliationName.c_str(), reader->GetValueString(1));
                    continue;
                }
                if (props.Formations.find(key) == props.Formations.end())
                    props.Formations.insert(std::make_pair(key, value));
            }
            else if (reader->IsValue("scan_chance"))
            {
                props.ScanChance = reader->GetValueFloat(0);
            }
            else if (reader->IsValue("npc_ship"))
            {
                // An npc_ship that the npcships files do not define is left out.
                unsigned int const arch = CreateID(reader->GetValueString());
                if (FindNpcShipArch(&arch, &g_NpcShipArchs) == nullptr)
                {
                    g_Fdump(FDUMP_ERROR,
                            "%s(%d) : *** ERROR: %s: [FactionProps] %s names npc_ship %s, which "
                            "does not exist; the line is left out\n",
                            g_FactionPropsSource, __LINE__, reader->GetFileName(),
                            affiliationName.c_str(), reader->GetValueString());
                    continue;
                }
                props.NpcShips.insert(props.NpcShips.end(), 1, arch);
            }
            else if (reader->IsValue("scan_for_cargo"))
            {
                // Appended when not present.
                FactionScanCargo cargo;
                cargo.Archetype = 0;
                cargo.Level = 0;
                pub::GetGoodID(good, reader->GetValueString(0));
                pub::SpaceObj::GetArchetypeID(good, cargo.Archetype);
                int const level = reader->GetValueInt(1);
                if (level == 0)
                    cargo.Level = 0;
                else if (level == 1)
                    cargo.Level = 1;
                else if (level == 2)
                    cargo.Level = 2;

                std::vector<FactionScanCargo>::iterator it = props.ScanForCargo.begin();
                while (it != props.ScanForCargo.end() &&
                       !(it->Archetype == cargo.Archetype && it->Level == cargo.Level))
                {
                    ++it;
                }
                if (it == props.ScanForCargo.end())
                    props.ScanForCargo.insert(props.ScanForCargo.end(), cargo);
            }
            else if (props.ReadCommINIData(*reader))
            {
                // msg_id_prefix.
            }
            else if (reader->IsValue("mc_costume"))
            {
                pub::GetCostumeID(props.McCostume, reader->GetValueString(0));
            }
            else if (reader->IsValue("space_costume"))
            {
                // The accessory slots are not cleared.
                Costume appearance;
                appearance.PartIDs[0] = 0;
                appearance.PartIDs[1] = 0;
                appearance.PartIDs[2] = 0;
                appearance.PartIDs[3] = 0;
                appearance.AccessoryCount = 0;
                ParseSpaceCostume(&appearance, reader);
                props.SpaceCostumes.insert(props.SpaceCostumes.end(), 1, appearance);
            }
            else if (reader->IsValue("voice"))
            {
                pub::GetVoiceID(voice, reader->GetValueString());
                props.Voices.insert(props.Voices.end(), 1, voice);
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
                    props.JumpPreference = FACTION_JUMP_GATE;
                else if (value != nullptr && strcmp(value, "jumphole") == 0)
                    props.JumpPreference = FACTION_JUMP_HOLE;
                else
                    props.JumpPreference = FACTION_JUMP_ANY;
            }
            else if (reader->IsValue("assassinate_target"))
            {
                unsigned int const target = CreateID(reader->GetValueString(0));
                props.AssassinateTargets.insert(props.AssassinateTargets.end(), 1, target);
            }
            else if (reader->IsValue("Legality"))
            {
                if (_stricmp(reader->GetValueString(0), "lawful") == 0)
                    props.Legality = FACTION_LEGALITY_LAWFUL;
                else if (_stricmp(reader->GetValueString(0), "unlawful") == 0)
                    props.Legality = FACTION_LEGALITY_UNLAWFUL;
            }
            else if (reader->IsValue("nickname_plurality"))
            {
                if (_stricmp(reader->GetValueString(0), "singular") == 0)
                    props.SingularNickname = true;
                else if (_stricmp(reader->GetValueString(0), "plural") == 0)
                    props.SingularNickname = false;
            }
        }

        // The formation name words per guide type.
        if (props.Legality == FACTION_LEGALITY_LAWFUL || props.Legality == FACTION_LEGALITY_UNLAWFUL)
        {
            unsigned int const legalityID =
                (props.Legality == FACTION_LEGALITY_LAWFUL) ? PATROL_NAME_STRID : RAIDERS_NAME_STRID;
            names.SetNameID(GUIDE_TYPE_PATROL_GUIDE, legalityID);
            names.SetNameID(GUIDE_TYPE_PATROL_PATH, legalityID);
            names.SetNameID(GUIDE_TYPE_TRADE, CONVOY_NAME_STRID);
            names.SetNameID(GUIDE_TYPE_WANDER, legalityID);
        }

        // An existing key keeps its entry.
        g_FactionNames.insert(std::make_pair(group, names));
        g_FactionProps.insert(std::make_pair(group, props));
    }

    CFactionGroupCollector collector;
    collector.FileName = reader->GetFileName();
    pub::Reputation::EnumerateGroups(collector);
}

// Retail: 0x06f503d0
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
                props->MarketGoods.insert(props->MarketGoods.end(), 1, good);
            }
        }
    }
}

// Retail: 0x06f50880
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
    rate.Group = 0;
    rate.Rate = 0.0f;

    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("RepChangeEffects"))
            continue;

        FactionEmpathy empathy;
        empathy.EventRates[0] = 0.0f;
        empathy.EventRates[1] = 0.0f;
        empathy.EventRates[2] = 0.0f;
        empathy.EventRates[3] = 0.0f;
        empathy.EmpathyRates.reserve((unsigned int)counter.GetCount());
        unsigned int group = 0xFFFFFFFF;

        while (reader.ReadValue())
        {
            if (reader.IsValue("empathy_rate"))
            {
                pub::Reputation::GetReputationGroup(rate.Group, reader.GetValueString(0));
                rate.Rate = reader.GetValueFloat(1);
                empathy.EmpathyRates.insert(empathy.EmpathyRates.end(), 1, rate);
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
                empathy.EventRates[index] = reader.GetValueFloat(1);
            }
        }

        // The original's sort algorithm is kept because it fixes the order of equal rates,
        // which GetFactionHostileGroups exposes.
        if (!empathy.EmpathyRates.empty())
        {
            FactionEmpathyRate* first = &empathy.EmpathyRates[0];
            Vc6Sort::Sort(first, first + empathy.EmpathyRates.size(), &EmpathyRateLess);
        }

        g_FactionEmpathy.insert(std::make_pair(group, empathy));
    }
}

// Retail: 0x06f506a0
void __cdecl UnloadFactionProps()
{
    g_FactionProps.clear();
}

// Retail: 0x06f50ed0
void __cdecl UnloadFactionEmpathy()
{
    g_FactionEmpathy.clear();
}

// ---------------------------------------------------------------------------------------
// Lookups
// ---------------------------------------------------------------------------------------

// Retail: 0x06f50650
CFactionProps* __cdecl GetFactionProps(unsigned int const* group)
{
    FactionPropsMap::iterator it = g_FactionProps.find(*group);
    if (it == g_FactionProps.end())
        return nullptr;
    return &it->second;
}

// Retail: 0x06f51370
FactionNames* __cdecl GetFactionNames(unsigned int const* group)
{
    FactionNamesMap::iterator it = g_FactionNames.find(*group);
    if (it == g_FactionNames.end())
        return nullptr;
    return &it->second;
}

// Retail: 0x06f50760
std::vector<unsigned int>* __cdecl GetFactionGroups()
{
    return &g_FactionGroups;
}

// ---------------------------------------------------------------------------------------
// Reputation empathy
// ---------------------------------------------------------------------------------------

// Retail: 0x06f50c50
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
    for (std::vector<FactionEmpathyRate>::iterator it = entry->second.EmpathyRates.begin();
         it != entry->second.EmpathyRates.end(); ++it)
    {
        pub::Reputation::GetReputation(vibeHandle, it->Group, reputation);
        double const sum = (double)delta * (double)it->Rate +
                           (double)reputation;
        clamped = ClampFactionReputation(sum);
        pub::Reputation::SetReputation(vibeHandle, it->Group, clamped);
    }
}

// Retail: 0x06f50e10
void __cdecl GetFactionHostileGroups(unsigned int group, unsigned int* out, unsigned int count)
{
    FactionEmpathyMap::iterator entry = g_FactionEmpathy.find(group);
    if (entry == g_FactionEmpathy.end())
        return;

    // The list position only moves past a negative rate, so the first rate at or above zero
    // ends the run.
    std::vector<FactionEmpathyRate>::iterator it = entry->second.EmpathyRates.begin();
    for (unsigned int index = 0; index < count; ++index)
    {
        if (it != entry->second.EmpathyRates.end() && it->Rate < 0.0f)
        {
            out[index] = it->Group;
            ++it;
        }
        else
        {
            out[index] = 0xFFFFFFFF;
        }
    }
}

// Retail: 0x06f50f90
float __cdecl GetFactionEventRate(unsigned int group, int event)
{
    FactionEmpathyMap::iterator entry = g_FactionEmpathy.find(group);
    if (entry == g_FactionEmpathy.end())
        return 0.0f;
    return entry->second.EventRates[event];
}
