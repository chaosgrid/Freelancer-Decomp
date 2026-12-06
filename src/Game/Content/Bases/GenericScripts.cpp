// Loaders for the generic bar scripts and the GCS exclusions, and the bar behavior builder.
//
// The bar behavior builder FUN_06f00b90 and its script-set helpers (06f00870-06f01a30, fed by
// the bar character and its offer from BaseDB) are at the end. See GenericScripts.h.
//
// Retail: Content.dll, TU34 (06f00670-06f03fa0).

// 06f00670-06f00850: TU34's own 16 static-ID initializers (DAT_06fcf474..DAT_06fcf438),
// before g_GcsExclusions and g_GenericScripts.
#include "Core/StaticIDs.h"

#include "GenericScripts.h"

#include "Core/ContentInternal.h"
#include "Common/ScriptBehavior.h"       // CharacterBehaviorDescription
#include "Core/ContentPlayerState.h"  // FindContentPlayerState, CContentPlayerState
#include "Core/RandomIndex.h"
#include "RandomMissions/RandomMission.h"       // CRandomMissionLoader::CanAccept, CRandomMissionData
#include "RandomMissions/RandomMissionDB.h"     // g_RmRankDifficulties
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"

#include <cstdlib>
#include <cstring>

// _initterm order: LAB_06f01af0, then LAB_06f01c00.
std::map<unsigned int, std::vector<std::string>> g_GcsExclusions;
std::vector<std::string> g_GenericScripts[0x108];

// Types and helpers local to this file.
namespace
{
    struct GenericScriptSegment
    {
        int value;
        char const* name;
    };

    // .data 06fce380: 0x42 {value, name} pairs read only by FUN_06f01d70; every value
    // equals its index.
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

    // FUN_06f02aa0 (06f02aa0-06f02b08) with Pos 0 and Count = Left.size(): _memicmp over
    // the shorter length, then shorter < longer.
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

    // The pick idiom of FUN_06f020c0: a list of one is taken without calling rand;
    // otherwise rand() * Count / 0x8000.
    unsigned int PickIndex(unsigned int count)
    {
        if (count - 1 == 0)
            return 0;
        return (unsigned int)(RandomIndex((int)count));
    }
} // namespace

// FUN_06f01d70 (06f01d70-06f0208f).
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
                    if (_stricmp(g_GenericScriptSegments[index].name, name) == 0)
                    {
                        segment = g_GenericScriptSegments[index].value;
                        break;
                    }
                }
            }
            else if (reader.IsValue("script"))
            {
                std::string script(reader.GetValueString());
                // Reproduced on purpose: no bounds check. The defaults (Gender 2, Posture 2,
                // Segment 0x42 for a missing or unknown set_segment) reach slot 0x10e of the
                // 0x108-slot table (DAT_06fd0558, past its end; slot 0x108 is g_GcsExclusions'
                // storage in retail). Only a corrupt ini gets there; the port writes into
                // whatever follows its own table -- undefined behaviour, as in retail.
                std::vector<std::string>* scripts = g_GenericScripts + (posture + 2 * (gender + 2 * segment));
                scripts->insert(scripts->end(), 1, script);                   // FUN_06f031d0
            }
        }
    }
}

// FUN_06f01c70 (06f01c70-06f01d63).
void __cdecl UnloadGenericScripts()
{
    for (int index = 0; index < 0x108; ++index)
        g_GenericScripts[index].clear();
}

// FUN_06f020c0 (06f020c0-06f02329).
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

// FUN_06f020a0 (06f020a0-06f020b6).
char const* __cdecl PickFidgetScript(int gender, int posture)
{
    return PickGenericScript(GSEG_FIDGET, gender, posture, 0);
}

// FUN_06f01ab0 (06f01ab0-06f01ae1).
void CharacterBehaviorDescription::AppendText(char const* text, unsigned int value)
{
    if (text != nullptr && text[0] != '\0')
    {
        stringArray2[stringArray2Count] = text;
        stringArray2Dword[stringArray2Count] = value;
        ++stringArray2Count;
    }
}

// ---------------------------------------------------------------------------------------
// The bar behavior builder (06f00870-06f01a30).
// ---------------------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // DAT_06fd0c34 (TU47; set only by static init LAB_06f4b030): (DAT_06fbb230 1.3689 -
    // DAT_06fb5810 1.0) * DAT_06fb605c 0.5 + 1.0, stored as a float. Read only by
    // FUN_06f4b050.
    float const RM_OFFER_DIFFICULTY_TOLERANCE = (1.3689f - 1.0f) * 0.5f + 1.0f;

    // FUN_06f4b050 (06f4b050-06f4b0c5, cdecl; TU47, its only caller is FUN_06f00870
    // 06f0098c): the difficulty of Player's stage in g_RmRankDifficulties -- the exact
    // record, else the last one below it (signed), else the first; an empty table reads
    // begin() as retail does -- against Difficulty: -1 when Difficulty lies below
    // stage / tolerance, 1 when above stage * tolerance, else 0.
    int CompareRmOfferDifficulty(CContentPlayerState const* player, float difficulty)
    {
        int const stage = (int)player->GetMissionNumber();
        std::vector<RmRankDifficulty>::const_iterator previous = g_RmRankDifficulties.begin();
        float stageDifficulty = 0.0f;
        bool found = false;
        for (std::vector<RmRankDifficulty>::const_iterator it = g_RmRankDifficulties.begin();
             it != g_RmRankDifficulties.end(); ++it)
        {
            if (it->stage == stage)
            {
                stageDifficulty = it->difficulty;
                found = true;
                break;
            }
            if (it->stage > stage)
                break;
            previous = it;
        }
        if (!found)
            stageDifficulty = previous->difficulty;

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

    // The inlined "trader" / "shipdealer" / "equipment" stricmp chain: the roles that sell
    // something.
    bool IsShopRole(BarCharacter const* character)
    {
        char const* role = character->m_Role.data;
        return _stricmp("trader", role) == 0 || _stricmp("shipdealer", role) == 0 ||
               _stricmp("equipment", role) == 0;
    }

    bool IsBartenderRole(BarCharacter const* character)
    {
        return _stricmp("bartender", character->m_Role.data) == 0;
    }

    // FUN_06f00b10 (06f00b10-06f00b5f, cdecl): a generic script of Segment for the
    // character's gender and voice, appended with Value. Retail also inlines this body many
    // times in the builders below.
    void AppendGenericScript(CharacterBehaviorDescription* behavior, int segment,
                             BarCharacter const* character, int posture, unsigned int value)
    {
        behavior->AppendText(PickGenericScript(segment, character->m_Gender, posture,
                                               character->m_Voice),
                             value);
    }

    // FUN_06f019c0 (06f019c0-06f01a1c, cdecl): the bribe text -- mad-lib m_TextIDs with the
    // bribe's group, its price, then up to three hostile groups until the first -1. Retail
    // reads the dword after the third id (+0x1c) before the count test; nothing depends on it.
    void FormatBribeOfferText(FmtStr* text, CBarBribeOffer const* bribe)
    {
        text->BeginMadLib((unsigned int)bribe->m_TextIDs);
        text->AppendRepGroup(bribe->m_Group);
        text->AppendInt((unsigned int)bribe->m_Price);
        for (unsigned int index = 0; index < 3 && bribe->m_IDs[index] != 0xffffffff; ++index)
            text->AppendRepGroup(bribe->m_IDs[index]);
        text->EndMadLib();
    }

    // FUN_06f01a30 (06f01a30-06f01aa4, cdecl): the knowledge texts -- +0x240 mad-lib 0x3efe
    // with InfoIds; +0x228 mad-lib 0x3efd + rand() / 0x8000 (always 0: rand() < 0x8000,
    // but the draw is made) with m_OfferIDs and the price.
    void FormatKnowOfferText(CharacterBehaviorDescription* behavior, BaseNpcKnow const* know)
    {
        behavior->descFmtStr.BeginMadLib(0x3efe);
        behavior->descFmtStr.AppendString((unsigned int)know->m_InfoIDs);
        behavior->descFmtStr.EndMadLib();
        behavior->nameFmtStr.BeginMadLib((unsigned int)(rand() / 0x8000 + 0x3efd));
        behavior->nameFmtStr.AppendString((unsigned int)know->m_OfferIDs);
        behavior->nameFmtStr.AppendInt((unsigned int)know->m_Price);
        behavior->nameFmtStr.EndMadLib();
    }

    // FUN_06f00870 (06f00870-06f00b0e, cdecl): the scripts of a mission offer.
    void BuildMissionOfferScripts(BarCharacter const* character,
                                  CharacterBehaviorDescription* behavior, int posture,
                                  CContentPlayerState* state)
    {
        behavior->dialogType = DIALOG_MISSION;
        AppendGenericScript(behavior, GSEG_F01JG, character, posture, SCRIPT_ENTRY_PLAIN);
        // A player already on a mission.
        if ((state->GetLiveMission() & ID_VALUE_MASK) != 0)
        {
            AppendGenericScript(behavior, GSEG_F04FG, character, posture, SCRIPT_ENTRY_PLAIN);
            return;
        }

        FmtStr reason;
        CBarMissionOffer const* offer = static_cast<CBarMissionOffer const*>(character->m_Offer.object);
        // Loader slot 7 (+0x1c); retail writes the code into the Posture argument slot (the
        // posture itself stays in a register), so a code left unwritten is the posture.
        int code = posture;
        if (!offer->GetData().loader->CanAccept(offer->GetData().mission, &reason, &code))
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
            // FUN_06f4b050 of the mission's difficulty (+0x4c).
            int const fit = CompareRmOfferDifficulty(state, offer->GetData().mission->m_Difficulty);
            int const segment = (fit < 0) ? GSEG_F05AG : ((fit == 0) ? GSEG_F05BG : GSEG_F05CG);
            AppendGenericScript(behavior, segment, character, posture, SCRIPT_ENTRY_PLAIN);
        }
        AppendGenericScript(behavior, GSEG_C01AR, character, posture, SCRIPT_ENTRY_OFFER);
        AppendGenericScript(behavior, GSEG_F07AP, character, posture, SCRIPT_ENTRY_ACCEPT);
        AppendGenericScript(behavior, GSEG_F10AR, character, posture, SCRIPT_ENTRY_ACCEPT);
        AppendGenericScript(behavior, GSEG_F07CP, character, posture, SCRIPT_ENTRY_DECLINE);
        AppendGenericScript(behavior, pub::SinglePlayer() ? GSEG_F10BR : GSEG_F10BRM, character, posture, SCRIPT_ENTRY_DECLINE);
        AppendGenericScript(behavior, GSEG_F04FG, character, posture, SCRIPT_ENTRY_OFFER_TAKEN);
        // The mission's description (+0x24).
        behavior->nameFmtStr = offer->GetData().mission->m_Description;
    }

    // FUN_06f01420 (06f01420-06f015dd, cdecl): the bartender's scripts. VnpcTalkCount is
    // compared unsigned.
    void BuildBartenderScripts(CharacterBehaviorDescription* behavior,
                               BarCharacter const* character, int posture,
                               unsigned int vnpcTalkCount)
    {
        if (character->m_TalkCount != 0)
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

    // FUN_06f011f0 (06f011f0-06f0141b, cdecl): the scripts of a character with a vnpc record.
    // false only while its mission is active, which ends the builder without offer scripts.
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

        // FUN_06f48770; not found -> NONE.
        CContentPlayerState* state = FindContentPlayerState(character->m_PlayerID);
        unsigned int missionState = VNPC_MISSION_NONE;
        if (!state->FindVnpcMissionState(state->GetBaseRecord()->GetBaseID(), &character->m_Nickname.m_ID,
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

    // FUN_06f01600 (06f01600-06f0199b, cdecl): the scripts of the character's offer. The
    // price tests are unsigned.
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
            CBarBribeOffer const* bribe = static_cast<CBarBribeOffer const*>(character->m_Offer.object);
            // Retail reads the cash into the Posture argument slot.
            int cash = posture;
            pub::Player::InspectCash(character->m_PlayerID, cash);
            AppendGenericScript(behavior,
                                ((unsigned int)cash < (unsigned int)bribe->m_Price) ? GSEG_F08DR : GSEG_F10AR,
                                character, posture, SCRIPT_ENTRY_ACCEPT);
            AppendGenericScript(behavior, pub::SinglePlayer() ? GSEG_F10BR : GSEG_F10BRM, character, posture, SCRIPT_ENTRY_DECLINE);
            FormatBribeOfferText(&behavior->nameFmtStr, bribe);
            behavior->dialogType = DIALOG_BRIBE;
            return;
        }

        case BAR_OFFER_KNOW:
        {
            AppendGenericScript(behavior, IsBartenderRole(character) ? GSEG_F01BB : GSEG_F01EG, character,
                                posture, SCRIPT_ENTRY_PLAIN);
            AppendGenericScript(behavior, GSEG_F02AP, character, posture, SCRIPT_ENTRY_PLAIN);
            BaseNpcKnow const* know = character->m_Offer.know;
            switch (know->m_RepLevel)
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
            // Retail reads the cash into the Character argument slot.
            int cash = (int)reinterpret_cast<intptr_t>(character);
            pub::Player::InspectCash(character->m_PlayerID, cash);
            if ((unsigned int)cash < (unsigned int)know->m_Price)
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
            behavior->dialogType = DIALOG_INFO;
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
            BaseNpcRumor const* rumor = character->m_Offer.rumor;
            behavior->descFmtStr.BeginMadLib((unsigned int)rumor->m_IDs[0]);
            for (int const* id = &rumor->m_IDs[1]; *id != 0; ++id)
                behavior->descFmtStr.AppendString((unsigned int)(*id));
            behavior->descFmtStr.EndMadLib();
            behavior->dialogType = DIALOG_RUMOR;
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

    // FUN_06f015e0 (06f015e0-06f015fb, cdecl; the character argument is not read).
    unsigned long CreateBarBehavior(BarCharacter const* unused,
                                    CharacterBehaviorDescription const* behavior)
    {
        (void)unused;
        if (behavior->stringArray2Count == 0)
            return 0xffffffff;
        return pub::GF::CharacterBehaviorCreate(*behavior);
    }

    // The "rand() * 101 / 32768" roll of FUN_06f00b90.
    int RollPercent()
    {
        return RandomIndex(101);
    }

    // FUN_06f00b90 (06f00b90-06f011ea, cdecl): the behavior of a bar character -- generic
    // scripts by role, then the vnpc and offer scripts -- created through
    // pub::GF::CharacterBehaviorCreate; -1 when no script was added.
    unsigned long BuildBarBehavior(BarCharacter const* character)
    {
        CharacterBehaviorDescription behavior;
        behavior.locationID = (int)character->m_RoomID;
        behavior.autoplay = 0;
        behavior.genericScript = 1;
        behavior.bindSingleCharacter = 1;
        behavior.applySpatial = 0;
        behavior.idArrayCount = 0;
        behavior.relocateLocationID = 0;
        behavior.startRoomLocationID = 0;
        bool const shop = IsShopRole(character);
        behavior.offerKind = pub::Controller::MISSION_OFFER_BAR_CHARACTER;
        behavior.dialogType = shop ? DIALOG_RUMOR : DIALOG_BLOWOFF;
        behavior.offerID = character->m_CharacterID;
        behavior.filter = character->m_PlayerID;

        CContentPlayerState* state = FindContentPlayerState(character->m_PlayerID);
        // Retail leaves it unset when the query fails.
        unsigned long postureValue = 0;
        pub::GF::GetCharacterPlacementPosture(character->m_RoomID, character->m_Placement,
                                              postureValue);
        int const posture = (int)postureValue;
        unsigned int const vnpcTalkCount =
            state->GetVnpcTalkCount(state->GetBaseRecord()->GetBaseID(), character->m_Nickname.m_ID);
        // Status ignored; the attitude slot is unset in retail when it fails. 0.0 is
        // DAT_06fb444c; an unordered attitude counts as friendly.
        int const reputation = state->GetReputation();
        unsigned int const affiliation = character->m_Affiliation;
        float attitude = 0.0f;
        pub::Reputation::GetReputation(reputation, affiliation, attitude);
        bool const friendly = attitude >= 0.0f;
        int const offerKind = character->m_Offer.m_Kind;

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
                    FindContentPlayerState(character->m_PlayerID)->GetBaseRecord();
                AppendGenericScript(&behavior,
                                    (base->GetLocalFaction() == character->m_Affiliation) ? GSEG_D07AG : GSEG_D07BG,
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

// FUN_06f00b60 (06f00b60-06f00b80).
void __cdecl StartBarCharacterScript(BarCharacterList::iterator character)
{
    if (character->m_Placement == -1)
        return;
    character->SetBehavior(BuildBarBehavior(&*character));
}

// FUN_06f02330 (06f02330-06f02657).
void __cdecl LoadGcsExclusions(char const* path)
{
    INIReader reader;
    // One slot for the whole load, written only by pub::GetVoiceID, which leaves it
    // untouched for an empty name -- an empty "voice" reuses the previous voice's id. Before
    // the first voice line retail holds stack garbage there; the port starts at 0.
    unsigned int voiceID = 0;
    if (!OpenContentDataINI(path, &reader))
        return;

    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("GCS_Exclusions"))
            continue;

        // A "script" before any "voice" writes through end() in retail as well
        // (GCSExcl.ini always opens with a voice).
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
                    current = g_GcsExclusions.insert(entry).first;               // FUN_06f027d0
                }
            }
            else if (reader.IsValue("script"))
            {
                std::string script(reader.GetValueString());
                current->second.insert(current->second.end(), 1, script);       // FUN_06f031d0
            }
        }
    }
}
