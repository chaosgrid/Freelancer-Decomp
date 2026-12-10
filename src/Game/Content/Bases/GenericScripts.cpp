// Loaders for the generic bar scripts and the GCS exclusions, and the bar behavior builder.
//
// The bar behavior builder BuildBarBehavior and its script-set helpers (fed by the bar
// character and its offer from BaseDB) are at the end. See GenericScripts.h.
//
// Retail: Content.dll.

// First, so that the static IDs are initialised before g_GcsExclusions and
// g_GenericScripts.
#include "Core/StaticIDs.h"

#include "GenericScripts.h"

#include "Core/ContentInternal.h"
#include "Common/ScriptBehavior.h"
#include "Core/ContentPlayerState.h"
#include "Core/RandomIndex.h"
#include "RandomMissions/RandomMission.h"
#include "RandomMissions/RandomMissionDB.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "DACOM/DACOM.h"

#include <cstdlib>
#include <cstring>

// Initialised in this order: g_GcsExclusions, then g_GenericScripts.
std::map<unsigned int, std::vector<std::string>> g_GcsExclusions;
std::vector<std::string> g_GenericScripts[0x108];

// Types and helpers local to this file.
namespace
{
    // The source name of the error lines.
    char const GENERIC_SCRIPTS_SOURCE[] = "GenericScripts.cpp";
    // The slot count of g_GenericScripts.
    int const GENERIC_SCRIPT_SLOTS = (int)(sizeof(g_GenericScripts) / sizeof(g_GenericScripts[0]));

    struct GenericScriptSegment
    {
        int Value;
        char const* Name;
    };

    // 0x42 {value, name} pairs read only by LoadGenericScripts; every value equals its
    // index.
    GenericScriptSegment const g_GenericScriptSegments[GSEG_COUNT] = {
        {GSEG_FIDGET, "FIDGET"}, {GSEG_A01AG, "A01aG"}, {GSEG_A02AG, "A02aG"},
        {GSEG_A02CG, "A02cG"}, {GSEG_A02DG, "A02dG"}, {GSEG_A02EB, "A02eB"},
        {GSEG_A03AG, "A03aG"}, {GSEG_A04AG, "A04aG"}, {GSEG_C01AR, "C01aR"},
        {GSEG_D01AN, "D01aN"}, {GSEG_D01BG, "D01bG"}, {GSEG_D01CG, "D01cG"},
        {GSEG_D01DG, "D01dG"}, {GSEG_D01FG, "D01fG"}, {GSEG_D01FGM, "D01fGm"},
        {GSEG_D01HG, "D01hG"}, {GSEG_D01KG, "D01kG"}, {GSEG_D01KGM, "D01kGm"},
        {GSEG_D02AP, "D02aP"}, {GSEG_D02APM, "D02aPm"}, {GSEG_D02BP, "D02bP"},
        {GSEG_D02DP, "D02dP"}, {GSEG_D02EP, "D02eP"}, {GSEG_D03AN, "D03aN"},
        {GSEG_D04AG, "D04aG"}, {GSEG_D04BB, "D04bB"}, {GSEG_D05AP, "D05aP"},
        {GSEG_D05BP, "D05bP"}, {GSEG_D06AG, "D06aG"}, {GSEG_D07AG, "D07aG"},
        {GSEG_D07BG, "D07bG"}, {GSEG_F01AB, "F01aB"}, {GSEG_F01BB, "F01bB"},
        {GSEG_F01DG, "F01dG"}, {GSEG_F01EG, "F01eG"}, {GSEG_F01FG, "F01fG"},
        {GSEG_F01JG, "F01jG"}, {GSEG_F02AP, "F02aP"}, {GSEG_F03AR, "F03aR"},
        {GSEG_F03BR, "F03bR"}, {GSEG_F03CR, "F03cR"}, {GSEG_F03DR, "F03dR"},
        {GSEG_F04AG, "F04aG"}, {GSEG_F04DG, "F04dG"}, {GSEG_F04FG, "F04fG"},
        {GSEG_F04GP, "F04gP"}, {GSEG_F05AG, "F05aG"}, {GSEG_F05BG, "F05bG"},
        {GSEG_F05CG, "F05cG"}, {GSEG_F06AP, "F06aP"}, {GSEG_F07AP, "F07aP"},
        {GSEG_F07BP, "F07bP"}, {GSEG_F07CP, "F07cP"}, {GSEG_F08DR, "F08dR"},
        {GSEG_F08BR, "F08bR"}, {GSEG_F08CR, "F08cR"}, {GSEG_F09BP, "F09bP"},
        {GSEG_F10AR, "F10aR"}, {GSEG_F10BR, "F10bR"}, {GSEG_F10BRM, "F10bRm"},
        {GSEG_W01CG, "W01cG"}, {GSEG_W01BB, "W01bB"}, {GSEG_W02AF, "W02aF"},
        {GSEG_W03BB, "W03bB"}, {GSEG_W04BP, "W04bP"}, {GSEG_W04CP, "W04cP"},
    };

    // _memicmp over the shorter length, then shorter < longer.
    // Retail: 0x06f02aa0
    int CompareScriptNames(std::string const& left, std::string const& right)
    {
        size_t const count = left.size() < right.size() ? left.size() : right.size();
        int const result = _memicmp(left.c_str(), right.c_str(), count);
        if (result != 0)
            return result;
        if (left.size() < right.size())
            return -1;
        return left.size() != right.size() ? 1 : 0;
    }

    // The pick idiom of PickGenericScript: a list of one is taken without calling rand;
    // otherwise rand() * count / 0x8000.
    unsigned int PickIndex(unsigned int count)
    {
        if (count - 1 == 0)
            return 0;
        return (unsigned int)(RandomIndex((int)count));
    }
} // namespace

// Retail: 0x06f01d70
void __cdecl LoadGenericScripts(char const* path)
{
    INIReader reader;
    if (!OpenContentDataINI(path, &reader))
        return;

    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("GenericScripts"))
            continue;

        // Fresh defaults per section.
        int gender = 2;
        int posture = 2;
        int segment = GSEG_COUNT;
        while (reader.ReadValue())
        {
            if (reader.IsValue("set_gender"))
            {
                gender = _stricmp(reader.GetValueString(), "male") != 0 ? 1 : 0;
            }
            else if (reader.IsValue("set_posture"))
            {
                posture = _stricmp(reader.GetValueString(), "stand") != 0 ? 1 : 0;
            }
            else if (reader.IsValue("set_segment"))
            {
                char const* name = reader.GetValueString();
                segment = GSEG_COUNT;
                for (int index = 0; index < GSEG_COUNT; ++index)
                {
                    if (_stricmp(g_GenericScriptSegments[index].Name, name) == 0)
                    {
                        segment = g_GenericScriptSegments[index].Value;
                        break;
                    }
                }
            }
            else if (reader.IsValue("script"))
            {
                std::string script(reader.GetValueString());
                // The defaults (gender 2, posture 2, segment GSEG_COUNT for a missing or unknown
                // set_segment) can give a slot past the end of the table; such a script is left
                // out.
                int const slot = posture + 2 * (gender + 2 * segment);
                if (slot >= GENERIC_SCRIPT_SLOTS)
                {
                    g_Fdump(FDUMP_ERROR,
                            "%s(%d) : *** ERROR: %s line %d: [GenericScripts] script %s has no "
                            "known set_segment, set_gender or set_posture before it; the script "
                            "is left out\n",
                            GENERIC_SCRIPTS_SOURCE, __LINE__, reader.GetFileName(),
                            reader.GetLineNum(), script.c_str());
                    continue;
                }
                std::vector<std::string>* scripts = g_GenericScripts + slot;
                scripts->insert(scripts->end(), 1, script);
            }
        }
    }
}

// Retail: 0x06f01c70
void __cdecl UnloadGenericScripts()
{
    for (int index = 0; index < 0x108; ++index)
        g_GenericScripts[index].clear();
}

// Retail: 0x06f020c0
char const* __cdecl PickGenericScript(int segment, int gender, int posture, unsigned int voiceID)
{
    int const slot = (posture != 0 ? 1 : 0) + 2 * ((gender != GENDER_MALE ? 1 : 0) + 2 * segment);
    std::vector<std::string>& scripts = g_GenericScripts[slot];

    std::vector<std::string>::iterator chosen;
    std::map<unsigned int, std::vector<std::string>>::iterator excluded = g_GcsExclusions.find(voiceID);
    if (excluded != g_GcsExclusions.end())
    {
        // Candidates = the scripts this voice is not excluded from.
        std::vector<std::vector<std::string>::iterator> candidates;
        candidates.reserve(scripts.size());
        for (std::vector<std::string>::iterator script = scripts.begin(); script != scripts.end(); ++script)
        {
            bool excludedFlag = false;
            for (std::vector<std::string>::iterator name = excluded->second.begin();
                 name != excluded->second.end(); ++name)
            {
                // Case-insensitive string compare (traits compare = _memicmp).
                if (CompareScriptNames(*script, *name) == 0)
                {
                    excludedFlag = true;
                    break;
                }
            }
            if (!excludedFlag)
                candidates.insert(candidates.end(), 1, script);
        }

        if (candidates.empty())
        {
            chosen = scripts.end();
        }
        else
        {
            unsigned int const index = PickIndex((unsigned int)candidates.size());
            chosen = index < candidates.size() ? candidates[index] : scripts.end();
        }
    }
    else if (scripts.empty())
    {
        chosen = scripts.end();
    }
    else
    {
        chosen = scripts.begin() + PickIndex((unsigned int)scripts.size());
    }

    if (chosen == scripts.end())
        return nullptr;
    return chosen->c_str();
}

// Retail: 0x06f020a0
char const* __cdecl PickFidgetScript(int gender, int posture)
{
    return PickGenericScript(GSEG_FIDGET, gender, posture, 0);
}

// Retail: 0x06f01ab0
void CharacterBehaviorDescription::AppendText(char const* text, unsigned int value)
{
    if (text != nullptr && text[0] != '\0')
    {
        ScriptFiles[ScriptCount] = text;
        ScriptKinds[ScriptCount] = value;
        ++ScriptCount;
    }
}

// ---------------------------------------------------------------------------------------
// The bar behavior builder.
// ---------------------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // (1.3689 - 1.0) * 0.5 + 1.0, stored as a float. Read only by
    // CompareRmOfferDifficulty.
    float const RM_OFFER_DIFFICULTY_TOLERANCE = (1.3689f - 1.0f) * 0.5f + 1.0f;

    // The difficulty of player's stage in g_RmRankDifficulties -- the exact record, else
    // the last one below it (signed), else the first; an empty table reads begin() as the
    // original does -- against difficulty: -1 when difficulty lies below
    // stage / tolerance, 1 when above stage * tolerance, else 0. Its only caller is
    // BuildMissionOfferScripts.
    // Retail: 0x06f4b050
    int CompareRmOfferDifficulty(CContentPlayerState const* player, float difficulty)
    {
        int const stage = (int)player->GetMissionNumber();
        std::vector<RmRankDifficulty>::const_iterator previous = g_RmRankDifficulties.begin();
        float stageDifficulty = 0.0f;
        bool found = false;
        for (std::vector<RmRankDifficulty>::const_iterator it = g_RmRankDifficulties.begin();
             it != g_RmRankDifficulties.end(); ++it)
        {
            if (it->Stage == stage)
            {
                stageDifficulty = it->Difficulty;
                found = true;
                break;
            }
            if (it->Stage > stage)
                break;
            previous = it;
        }
        if (!found)
            stageDifficulty = previous->Difficulty;

        // Unordered compares fall through to 0. The x87 runs at the CRT's 53-bit precision,
        // hence double.
        double const stage64 = (double)stageDifficulty;
        double const tolerance = (double)RM_OFFER_DIFFICULTY_TOLERANCE;
        if (stage64 / tolerance > (double)difficulty)
            return -1;
        if ((double)difficulty > stage64 * tolerance)
            return 1;
        return 0;
    }

    // The "trader" / "shipdealer" / "equipment" stricmp chain: the roles that sell
    // something.
    bool IsShopRole(BarCharacter const* character)
    {
        char const* role = character->Role.Data;
        return _stricmp("trader", role) == 0 || _stricmp("shipdealer", role) == 0 ||
               _stricmp("equipment", role) == 0;
    }

    bool IsBartenderRole(BarCharacter const* character)
    {
        return _stricmp("bartender", character->Role.Data) == 0;
    }

    // A generic script of segment for the character's gender and voice, appended with
    // value.
    // Retail: 0x06f00b10
    void AppendGenericScript(CharacterBehaviorDescription* behavior, int segment,
                             BarCharacter const* character, int posture, unsigned int value)
    {
        behavior->AppendText(PickGenericScript(segment, character->Gender, posture,
                                               character->Voice),
                             value);
    }

    // The bribe text -- mad-lib TextIDs with the bribe's group, its price, then up to three
    // hostile groups until the first -1. The original reads the field after the third id
    // before the count test; nothing depends on it.
    // Retail: 0x06f019c0
    void FormatBribeOfferText(FmtStr* text, CBarBribeOffer const* bribe)
    {
        text->BeginMadLib((unsigned int)bribe->TextIDs);
        text->AppendRepGroup(bribe->Group);
        text->AppendInt((unsigned int)bribe->Price);
        for (unsigned int index = 0; index < 3 && bribe->IDs[index] != 0xffffffff; ++index)
            text->AppendRepGroup(bribe->IDs[index]);
        text->EndMadLib();
    }

    // Mad-lib texts of a knowledge offer: the description around the info text and the
    // name around the offer text and price.
    constexpr unsigned int KNOW_OFFER_DESC_STRID = 0x3efe;
    constexpr unsigned int KNOW_OFFER_NAME_STRID = 0x3efd;

    // The knowledge texts -- DescFmtStr mad-lib KNOW_OFFER_DESC_STRID with InfoIDs;
    // NameFmtStr mad-lib KNOW_OFFER_NAME_STRID + rand() / 0x8000 (always 0: rand() < 0x8000,
    // but the draw is made) with OfferIDs and the price.
    // Retail: 0x06f01a30
    void FormatKnowOfferText(CharacterBehaviorDescription* behavior, BaseNpcKnow const* know)
    {
        behavior->DescFmtStr.BeginMadLib(KNOW_OFFER_DESC_STRID);
        behavior->DescFmtStr.AppendString((unsigned int)know->InfoIDs);
        behavior->DescFmtStr.EndMadLib();
        behavior->NameFmtStr.BeginMadLib(rand() / 0x8000 + KNOW_OFFER_NAME_STRID);
        behavior->NameFmtStr.AppendString((unsigned int)know->OfferIDs);
        behavior->NameFmtStr.AppendInt((unsigned int)know->Price);
        behavior->NameFmtStr.EndMadLib();
    }

    // The scripts of a mission offer.
    // Retail: 0x06f00870
    void BuildMissionOfferScripts(BarCharacter const* character,
                                  CharacterBehaviorDescription* behavior, int posture,
                                  CContentPlayerState* state)
    {
        behavior->DialogType = DIALOG_MISSION;
        AppendGenericScript(behavior, GSEG_F01JG, character, posture, SCRIPT_ENTRY_PLAIN);
        // A player already on a mission.
        if ((state->GetLiveMission() & ID_VALUE_MASK) != 0)
        {
            AppendGenericScript(behavior, GSEG_F04FG, character, posture, SCRIPT_ENTRY_PLAIN);
            return;
        }

        FmtStr reason;
        CBarMissionOffer const* offer = static_cast<CBarMissionOffer const*>(character->Offer.Object);
        // The original writes the code into the storage of the posture argument (the posture
        // itself is kept elsewhere), so a code left unwritten is the posture.
        int code = posture;
        if (!offer->GetData().Loader->CanAccept(offer->GetData().Mission, &reason, &code))
        {
            if (code == 1)
                AppendGenericScript(behavior, GSEG_F04DG, character, posture, SCRIPT_ENTRY_PLAIN);
            else if (code == 2)
                AppendGenericScript(behavior, GSEG_F04AG, character, posture, SCRIPT_ENTRY_PLAIN);
            return;
        }

        if (!pub::SinglePlayer())
        {
            AppendGenericScript(behavior, GSEG_F06AP, character, posture, SCRIPT_ENTRY_PLAIN);
        }
        else
        {
            AppendGenericScript(behavior, GSEG_F04GP, character, posture, SCRIPT_ENTRY_PLAIN);
            int const fit = CompareRmOfferDifficulty(state, offer->GetData().Mission->Difficulty);
            int const segment = (fit < 0) ? GSEG_F05AG : ((fit == 0) ? GSEG_F05BG : GSEG_F05CG);
            AppendGenericScript(behavior, segment, character, posture, SCRIPT_ENTRY_PLAIN);
        }
        AppendGenericScript(behavior, GSEG_C01AR, character, posture, SCRIPT_ENTRY_OFFER);
        AppendGenericScript(behavior, GSEG_F07AP, character, posture, SCRIPT_ENTRY_ACCEPT);
        AppendGenericScript(behavior, GSEG_F10AR, character, posture, SCRIPT_ENTRY_ACCEPT);
        AppendGenericScript(behavior, GSEG_F07CP, character, posture, SCRIPT_ENTRY_DECLINE);
        AppendGenericScript(behavior, pub::SinglePlayer() ? GSEG_F10BR : GSEG_F10BRM, character, posture, SCRIPT_ENTRY_DECLINE);
        AppendGenericScript(behavior, GSEG_F04FG, character, posture, SCRIPT_ENTRY_OFFER_TAKEN);
        // The mission's description.
        behavior->NameFmtStr = offer->GetData().Mission->Description;
    }

    // The bartender's scripts. vnpcTalkCount is compared unsigned.
    // Retail: 0x06f01420
    void BuildBartenderScripts(CharacterBehaviorDescription* behavior,
                               BarCharacter const* character, int posture,
                               unsigned int vnpcTalkCount)
    {
        if (character->TalkCount != 0)
        {
            AppendGenericScript(behavior, pub::SinglePlayer() ? GSEG_D01FG : GSEG_D01FGM, character, posture, SCRIPT_ENTRY_PLAIN);
            AppendGenericScript(behavior, GSEG_D02DP, character, posture, SCRIPT_ENTRY_PLAIN);
            return;
        }
        if (!pub::SinglePlayer())
        {
            AppendGenericScript(behavior, GSEG_D01KGM, character, posture, SCRIPT_ENTRY_PLAIN);
            AppendGenericScript(behavior, GSEG_D05BP, character, posture, SCRIPT_ENTRY_PLAIN);
            return;
        }
        if (vnpcTalkCount > 1)
        {
            AppendGenericScript(behavior, GSEG_D01KG, character, posture, SCRIPT_ENTRY_PLAIN);
        }
        else
        {
            AppendGenericScript(behavior, GSEG_D01HG, character, posture, SCRIPT_ENTRY_PLAIN);
            AppendGenericScript(behavior, GSEG_D02EP, character, posture, SCRIPT_ENTRY_PLAIN);
            AppendGenericScript(behavior, GSEG_D03AN, character, posture, SCRIPT_ENTRY_PLAIN);
        }
        AppendGenericScript(behavior, GSEG_D05BP, character, posture, SCRIPT_ENTRY_PLAIN);
    }

    // The scripts of a character with a vnpc record. False only while its mission is
    // active, which ends the builder without offer scripts.
    // Retail: 0x06f011f0
    bool BuildVnpcScripts(CharacterBehaviorDescription* behavior, BarCharacter const* character,
                          int posture, unsigned int vnpcTalkCount)
    {
        bool const result = true;
        if (IsShopRole(character))
            return result;
        if (IsBartenderRole(character))
        {
            BuildBartenderScripts(behavior, character, posture, vnpcTalkCount);
            return result;
        }

        // Not found -> VNPC_MISSION_NONE.
        CContentPlayerState* state = FindContentPlayerState(character->PlayerID);
        unsigned int missionState = VNPC_MISSION_NONE;
        if (!state->FindVnpcMissionState(state->GetBaseRecord()->BaseID, &character->Nickname.ID,
                                         &missionState))
            missionState = VNPC_MISSION_NONE;
        if (missionState == VNPC_MISSION_NONE)
        {
            BuildBartenderScripts(behavior, character, posture, vnpcTalkCount);
            return result;
        }
        if (missionState == VNPC_MISSION_ACTIVE)
        {
            AppendGenericScript(behavior, GSEG_D01DG, character, posture, SCRIPT_ENTRY_PLAIN);
            return false;
        }
        if (!pub::SinglePlayer())
            return result;
        if (missionState == VNPC_MISSION_SUCCEEDED)
        {
            AppendGenericScript(behavior, GSEG_D01CG, character, posture, SCRIPT_ENTRY_PLAIN);
            AppendGenericScript(behavior, GSEG_D05BP, character, posture, SCRIPT_ENTRY_PLAIN);
        }
        else
        {
            AppendGenericScript(behavior, GSEG_D01BG, character, posture, SCRIPT_ENTRY_PLAIN);
            AppendGenericScript(behavior, GSEG_D02BP, character, posture, SCRIPT_ENTRY_PLAIN);
        }
        return result;
    }

    // The scripts of the character's offer. The price tests are unsigned.
    // Retail: 0x06f01600
    void BuildOfferScripts(BarCharacter const* character, CharacterBehaviorDescription* behavior,
                           int posture, CContentPlayerState* state, bool vnpc, int offerKind)
    {
        switch (offerKind)
        {
        case BAR_OFFER_MISSION:
            BuildMissionOfferScripts(character, behavior, posture, state);
            return;

        case BAR_OFFER_BRIBE:
        {
            AppendGenericScript(behavior, GSEG_F01FG, character, posture, SCRIPT_ENTRY_PLAIN);
            AppendGenericScript(behavior, GSEG_F02AP, character, posture, SCRIPT_ENTRY_PLAIN);
            AppendGenericScript(behavior, GSEG_C01AR, character, posture, SCRIPT_ENTRY_OFFER);
            AppendGenericScript(behavior, GSEG_F07AP, character, posture, SCRIPT_ENTRY_ACCEPT);
            AppendGenericScript(behavior, GSEG_F07CP, character, posture, SCRIPT_ENTRY_DECLINE);
            CBarBribeOffer const* bribe = static_cast<CBarBribeOffer const*>(character->Offer.Object);
            // The original reads the cash into the storage of the posture argument.
            int cash = posture;
            pub::Player::InspectCash(character->PlayerID, cash);
            AppendGenericScript(behavior,
                                ((unsigned int)cash < (unsigned int)bribe->Price) ? GSEG_F08DR : GSEG_F10AR,
                                character, posture, SCRIPT_ENTRY_ACCEPT);
            AppendGenericScript(behavior, pub::SinglePlayer() ? GSEG_F10BR : GSEG_F10BRM, character, posture, SCRIPT_ENTRY_DECLINE);
            FormatBribeOfferText(&behavior->NameFmtStr, bribe);
            behavior->DialogType = DIALOG_BRIBE;
            return;
        }

        case BAR_OFFER_KNOW:
        {
            AppendGenericScript(behavior, IsBartenderRole(character) ? GSEG_F01BB : GSEG_F01EG, character,
                                posture, SCRIPT_ENTRY_PLAIN);
            AppendGenericScript(behavior, GSEG_F02AP, character, posture, SCRIPT_ENTRY_PLAIN);
            BaseNpcKnow const* know = character->Offer.Know;
            switch (know->RepLevel)
            {
            case 0:
            case 1:
                AppendGenericScript(behavior, GSEG_F03AR, character, posture, SCRIPT_ENTRY_PLAIN);
                break;
            case 2:
                AppendGenericScript(behavior, GSEG_F03BR, character, posture, SCRIPT_ENTRY_PLAIN);
                break;
            case 3:
                AppendGenericScript(behavior, GSEG_F03CR, character, posture, SCRIPT_ENTRY_PLAIN);
                break;
            default:
                break;
            }
            AppendGenericScript(behavior, GSEG_C01AR, character, posture, SCRIPT_ENTRY_OFFER);
            // The original reads the cash into the storage of the character argument.
            int cash = (int)reinterpret_cast<intptr_t>(character);
            pub::Player::InspectCash(character->PlayerID, cash);
            if ((unsigned int)cash < (unsigned int)know->Price)
            {
                AppendGenericScript(behavior, GSEG_F08DR, character, posture, SCRIPT_ENTRY_ACCEPT);
            }
            else
            {
                AppendGenericScript(behavior, GSEG_C01AR, character, posture, SCRIPT_ENTRY_INFO);
                AppendGenericScript(behavior, GSEG_F09BP, character, posture, SCRIPT_ENTRY_ACCEPT);
                AppendGenericScript(behavior, GSEG_F10AR, character, posture, SCRIPT_ENTRY_ACCEPT);
            }
            AppendGenericScript(behavior, GSEG_F07BP, character, posture, SCRIPT_ENTRY_DECLINE);
            AppendGenericScript(behavior, pub::SinglePlayer() ? GSEG_F10BR : GSEG_F10BRM, character, posture, SCRIPT_ENTRY_DECLINE);
            FormatKnowOfferText(behavior, know);
            behavior->DialogType = DIALOG_INFO;
            return;
        }

        case BAR_OFFER_RUMOR:
        {
            AppendGenericScript(behavior, IsBartenderRole(character) ? GSEG_F01AB : GSEG_F01DG, character,
                                posture, SCRIPT_ENTRY_PLAIN);
            AppendGenericScript(behavior, GSEG_F02AP, character, posture, SCRIPT_ENTRY_PLAIN);
            AppendGenericScript(behavior, GSEG_F08BR, character, posture, SCRIPT_ENTRY_PLAIN);
            AppendGenericScript(behavior, GSEG_C01AR, character, posture, SCRIPT_ENTRY_OFFER);
            AppendGenericScript(behavior, GSEG_F09BP, character, posture, SCRIPT_ENTRY_PLAIN);
            AppendGenericScript(behavior, GSEG_F10AR, character, posture, SCRIPT_ENTRY_PLAIN);
            // No bound on the eight slots, as in retail (the data never fills them).
            BaseNpcRumor const* rumor = character->Offer.Rumor;
            behavior->DescFmtStr.BeginMadLib((unsigned int)rumor->IDs[0]);
            for (int const* id = &rumor->IDs[1]; *id != 0; ++id)
                behavior->DescFmtStr.AppendString((unsigned int)(*id));
            behavior->DescFmtStr.EndMadLib();
            behavior->DialogType = DIALOG_RUMOR;
            return;
        }

        default:
            if (IsBartenderRole(character))
            {
                AppendGenericScript(behavior, GSEG_A02EB, character, posture, SCRIPT_ENTRY_PLAIN);
                return;
            }
            if (IsShopRole(character))
                return;
            if (!vnpc)
                AppendGenericScript(behavior, GSEG_A01AG, character, posture, SCRIPT_ENTRY_PLAIN);
            AppendGenericScript(behavior, GSEG_A02AG, character, posture, SCRIPT_ENTRY_PLAIN);
            return;
        }
    }

    // The character argument is not read.
    // Retail: 0x06f015e0
    unsigned long CreateBarBehavior(BarCharacter const* unused,
                                    CharacterBehaviorDescription const* behavior)
    {
        (void)unused;
        if (behavior->ScriptCount == 0)
            return 0xffffffff;
        return pub::GF::CharacterBehaviorCreate(*behavior);
    }

    // The "rand() * 101 / 32768" roll of BuildBarBehavior.
    int RollPercent()
    {
        return RandomIndex(101);
    }

    // The behavior of a bar character -- generic scripts by role, then the vnpc and offer
    // scripts -- created through pub::GF::CharacterBehaviorCreate; -1 when no script was
    // added.
    // Retail: 0x06f00b90
    unsigned long BuildBarBehavior(BarCharacter const* character)
    {
        CharacterBehaviorDescription behavior;
        behavior.LocationID = (int)character->RoomID;
        behavior.Autoplay = 0;
        behavior.GenericScript = 1;
        behavior.BindSingleCharacter = 1;
        behavior.ApplySpatial = 0;
        behavior.IDArrayCount = 0;
        behavior.RelocateLocationID = 0;
        behavior.StartRoomLocationID = 0;
        bool const shop = IsShopRole(character);
        behavior.OfferKind = pub::Controller::MISSION_OFFER_BAR_CHARACTER;
        behavior.DialogType = shop ? DIALOG_RUMOR : DIALOG_BLOWOFF;
        behavior.OfferID = character->CharacterID;
        behavior.Filter = character->PlayerID;

        CContentPlayerState* state = FindContentPlayerState(character->PlayerID);
        // Retail leaves it unset when the query fails.
        unsigned long postureValue = 0;
        pub::GF::GetCharacterPlacementPosture(character->RoomID, character->Placement,
                                              postureValue);
        int const posture = (int)postureValue;
        unsigned int const vnpcTalkCount =
            state->GetVnpcTalkCount(state->GetBaseRecord()->BaseID, character->Nickname.ID);
        // Status ignored; the original leaves the attitude unset when it fails. An unordered
        // attitude counts as friendly.
        int const reputation = state->GetReputation();
        unsigned int const affiliation = character->Affiliation;
        float attitude = 0.0f;
        pub::Reputation::GetReputation(reputation, affiliation, attitude);
        bool const friendly = attitude >= 0.0f;
        int const offerKind = character->Offer.Kind;

        if (vnpcTalkCount == 0)
        {
            if (IsBartenderRole(character))
            {
                AppendGenericScript(&behavior, GSEG_W01BB, character, posture, SCRIPT_ENTRY_PLAIN);
                AppendGenericScript(&behavior, GSEG_W03BB, character, posture, SCRIPT_ENTRY_PLAIN);
                AppendGenericScript(&behavior, GSEG_W04BP, character, posture, SCRIPT_ENTRY_PLAIN);
                bool const chance = (unsigned int)RollPercent() < 0x19;
                if (pub::SinglePlayer() && chance)
                {
                    AppendGenericScript(&behavior, GSEG_D01AN, character, posture, SCRIPT_ENTRY_PLAIN);
                    AppendGenericScript(&behavior, GSEG_D02AP, character, posture, SCRIPT_ENTRY_PLAIN);
                    AppendGenericScript(&behavior, GSEG_D04BB, character, posture, SCRIPT_ENTRY_PLAIN);
                    AppendGenericScript(&behavior, GSEG_D05AP, character, posture, SCRIPT_ENTRY_PLAIN);
                }
                else
                {
                    AppendGenericScript(&behavior, GSEG_D01AN, character, posture, SCRIPT_ENTRY_PLAIN);
                    AppendGenericScript(&behavior, GSEG_D02APM, character, posture, SCRIPT_ENTRY_PLAIN);
                }
                if ((unsigned int)RollPercent() < 0x14)
                    AppendGenericScript(&behavior, GSEG_W02AF, character, posture, SCRIPT_ENTRY_PLAIN);
            }
            else if (!IsShopRole(character))
            {
                AppendGenericScript(&behavior, GSEG_W01CG, character, posture, SCRIPT_ENTRY_PLAIN);
                AppendGenericScript(&behavior, GSEG_W04CP, character, posture, SCRIPT_ENTRY_PLAIN);
                bool const chance = (unsigned int)RollPercent() < 0x19;
                if (pub::SinglePlayer() && chance)
                {
                    AppendGenericScript(&behavior, GSEG_D01AN, character, posture, SCRIPT_ENTRY_PLAIN);
                    AppendGenericScript(&behavior, GSEG_D02AP, character, posture, SCRIPT_ENTRY_PLAIN);
                    AppendGenericScript(&behavior, GSEG_D04AG, character, posture, SCRIPT_ENTRY_PLAIN);
                    AppendGenericScript(&behavior, GSEG_D05AP, character, posture, SCRIPT_ENTRY_PLAIN);
                }
                else
                {
                    AppendGenericScript(&behavior, GSEG_D01AN, character, posture, SCRIPT_ENTRY_PLAIN);
                    AppendGenericScript(&behavior, GSEG_D02APM, character, posture, SCRIPT_ENTRY_PLAIN);
                }
                AppendGenericScript(&behavior, GSEG_D06AG, character, posture, SCRIPT_ENTRY_PLAIN);
                // Retail looks the player state up again here.
                CContentBase const* base =
                    FindContentPlayerState(character->PlayerID)->GetBaseRecord();
                AppendGenericScript(&behavior,
                                    (base->LocalFaction == character->Affiliation) ? GSEG_D07AG : GSEG_D07BG,
                                    character, posture, SCRIPT_ENTRY_PLAIN);
            }
        }

        if (friendly)
        {
            if (vnpcTalkCount != 0)
            {
                if (!BuildVnpcScripts(&behavior, character, posture, vnpcTalkCount))
                    return CreateBarBehavior(character, &behavior);
            }
            else if (offerKind != 0 && (unsigned int)RollPercent() < 0x14 &&
                     !IsShopRole(character) && !IsBartenderRole(character))
            {
                AppendGenericScript(&behavior, GSEG_A01AG, character, posture, SCRIPT_ENTRY_PLAIN);
                AppendGenericScript(&behavior, GSEG_A02DG, character, posture, SCRIPT_ENTRY_PLAIN);
            }
            BuildOfferScripts(character, &behavior, posture, state, vnpcTalkCount != 0, offerKind);
        }
        else if (IsShopRole(character) || IsBartenderRole(character))
        {
            if (vnpcTalkCount != 0 && !BuildVnpcScripts(&behavior, character, posture, vnpcTalkCount))
                return CreateBarBehavior(character, &behavior);
            BuildOfferScripts(character, &behavior, posture, state, vnpcTalkCount != 0, offerKind);
        }
        else
        {
            if (vnpcTalkCount == 0)
                AppendGenericScript(&behavior, GSEG_A01AG, character, posture, SCRIPT_ENTRY_PLAIN);
            AppendGenericScript(&behavior, GSEG_A02CG, character, posture, SCRIPT_ENTRY_PLAIN);
            if (vnpcTalkCount != 0)
            {
                AppendGenericScript(&behavior, GSEG_A03AG, character, posture, SCRIPT_ENTRY_PLAIN);
                AppendGenericScript(&behavior, GSEG_A04AG, character, posture, SCRIPT_ENTRY_PLAIN);
            }
        }
        return CreateBarBehavior(character, &behavior);
    }
} // namespace

// Retail: 0x06f00b60
void __cdecl StartBarCharacterScript(BarCharacterList::iterator character)
{
    if (character->Placement == -1)
        return;
    character->SetBehavior(BuildBarBehavior(&*character));
}

// Retail: 0x06f02330
void __cdecl LoadGcsExclusions(char const* path)
{
    INIReader reader;
    // One value for the whole load, written only by pub::GetVoiceID, which leaves it
    // untouched for an empty name -- an empty "voice" reuses the previous voice's id. The
    // original leaves it unset before the first voice line; here it starts at 0.
    unsigned int voiceID = 0;
    if (!OpenContentDataINI(path, &reader))
        return;

    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("GCS_Exclusions"))
            continue;

        // A "script" before any "voice" of the section belongs to no voice and is left out.
        std::map<unsigned int, std::vector<std::string>>::iterator current = g_GcsExclusions.end();
        while (reader.ReadValue())
        {
            if (reader.IsValue("voice"))
            {
                pub::GetVoiceID(voiceID, reader.GetValueString());
                current = g_GcsExclusions.find(voiceID);
                if (current == g_GcsExclusions.end())
                {
                    std::vector<std::string> const empty;
                    std::pair<unsigned int const, std::vector<std::string>> const entry(voiceID, empty);
                    current = g_GcsExclusions.insert(entry).first;
                }
            }
            else if (reader.IsValue("script"))
            {
                std::string script(reader.GetValueString());
                if (current == g_GcsExclusions.end())
                {
                    g_Fdump(FDUMP_ERROR,
                            "%s(%d) : *** ERROR: %s line %d: [GCS_Exclusions] script %s has no "
                            "voice line before it; the line is left out\n",
                            GENERIC_SCRIPTS_SOURCE, __LINE__, reader.GetFileName(),
                            reader.GetLineNum(), script.c_str());
                    continue;
                }
                current->second.insert(current->second.end(), 1, script);
            }
        }
    }
}
