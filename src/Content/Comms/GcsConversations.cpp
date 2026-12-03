// The GCS voice line names, the conversation lines (CGcsLine, CGcsPlayerListLine and the 70
// CGcsLine* classes) and the conversation classes, declared in Gcs.h and GcsInternal.h.
//
// Retail: Content.dll, TU25 (06ed5a70-06eeea30): the lines and conversations 06ed6180-06ee8a70,
// the name helpers 06eeaf10-06eec4d0 (the admission functions between them stay in Gcs.cpp).

#include "Comms/GcsInternal.h"

#include "Bases/BaseDB.h"             // FindContentBaseInfo (FUN_06eac0c0)
#include "NPCs/ContentShipBase.h"            // CContentShipBase
#include "Core/ContentInternal.h"     // game time
#include "Core/ContentPlayerState.h"  // FindContentPlayerState, FindContentPlayerStateByShip (FUN_06f49bc0)
#include "SpaceSupport/ShipFormations.h" // CollectFormationMembers (FUN_06f66220), FindFormationLeader
#include "Core/Sort.h"         // ContentSort (the VC6 std::sort of FUN_06f66440)
#include "NPCs/FactionProps.h"        // GetFactionProps (FUN_06f50650)
#include "Guides/Guides.h"            // CContentGuide::GetTargets (slot +0x34)
#include "Guides/GuidesInternal.h"    // CTradeGuide slots +0x4c / +0x50
#include "NPCs/NpcNames.h"            // CNpcNameReputation (TU42 name values)
#include "NPCs/ContentNpcShip.h"             // CContentNpcShip
#include "Universe/SystemInfo.h"      // CSystemInfo, GetSystemInfos, SendSpaceComm
#include "Comms/Voices.h"             // FindVoiceLineDuration (FUN_06f67780), FindVoiceProperties (FUN_06fa6e50)
#include "Server/Pub.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>

// =======================================================================================
// Voice line names
// =======================================================================================

void FormatTString64(FixedString<0x40>* out, char const* format, ...)
{
    // FUN_06eec2b0. vsprintf unbounded as in retail (no caller formats more than 63
    // characters); the clamped copy is TString::operator=.
    char buffer[0x40];
    va_list args;
    va_start(args, format);
    vsprintf(buffer, format, args);
    va_end(args);
    *out = buffer;
}

int __cdecl PickVoiceLine(char const* name, char const* suffix, unsigned int voiceID,
                          FixedString<0x40>* out)
{
    // FUN_06eeb010. Format "<Name>_%02d%s".
    FixedString<0x40> format;
    format.length = 0;
    format.data[0] = '\0';
    FormatTString64(&format, "%s_%%02d%%s", name);
    int result = -2;
    VoiceProperties* const voice = FindVoiceProperties(&voiceID);
    if (voice != nullptr)
    {
        unsigned int const nameID = pub::GetNicknameID(name);
        int const count = voice->GetPermutationCount(&nameID);
        if (count > 0)
        {
            // x87 order kept: n as float and as double; constants DAT_06fb4448 (2^-15),
            // DAT_06fb74e8 ((double)(float)(pi/2)), DAT_06fb5810 (1.0f), DAT_06fb74e0 (0.5).
            float const countFloat = (float)count;
            double const countDouble = (double)count;
            double const spread = cos((double)rand() *
                                      (double)(1.0f / 32768.0f) * 1.5707963705062866);
            double const pick = floor(countDouble -
                                      spread * (double)(countFloat - 1.0f) + 0.5);
            FormatTString64(out, format.data, (int)pick, suffix);
            return 0;
        }
        result = -3;
    }
    out->length = 0;
    out->data[0] = '\0';
    return result;
}

FixedString<0x40> __cdecl MakeVoiceLineName(char const* name, char const* suffix,
                                        unsigned int voiceID)
{
    // FUN_06eeaf10: an inlined copy of FUN_06eeb010 returning the result instead of a status;
    // both failure paths leave the zero-initialised local.
    FixedString<0x40> result;
    PickVoiceLine(name, suffix, voiceID, &result);
    return result;
}

FixedString<0x40> MakeTString64(char const* str)
{
    // FUN_06eec1f0: {0, ""} first, then the clamped copy (TString::operator= semantics).
    FixedString<0x40> result;
    result.length = 0;
    result.data[0] = '\0';
    result = str;
    return result;
}

int __cdecl GetBaseMsgIDPrefix(unsigned int baseID, FixedString<0x40>* out)
{
    // FUN_06eeb110. Retail's null test of the prefix's chars cannot fire.
    CContentBase* const base = FindContentBaseInfo(&baseID);
    if (base == nullptr)
        return -4;
    *out = base->GetMsgIDPrefix().data;
    return 0;
}

int __cdecl GetFactionMsgIDPrefix(unsigned int factionID, FixedString<0x40>* out)
{
    // FUN_06eeb190: FUN_06eeb110 with GetFactionProps (FUN_06f50650).
    CFactionProps* const props = GetFactionProps(&factionID);
    if (props == nullptr)
        return -4;
    *out = props->GetMsgIDPrefix().data;
    return 0;
}

FixedString<0x40> __cdecl MakeObjectReferenceName(int kind, CContentSpaceObj* object,
                                              char const* suffix)
{
    // FUN_06eeb210. For an NPC ship the reputation handle (FUN_06f33f80) is the NPC's name
    // reputation.
    FixedString<0x40> result;
    result.length = 0;
    result.data[0] = '\0';
    switch (kind)
    {
    case GCS_OBJECT_REFERENCE_BUSINESS:
    {
        // By guide type (2 trader; 3, 4, 7 patrol; others nothing), plural with formation
        // wingmen, then the faction's legality ("_leg" DAT_06fb759c, "_ill" DAT_06fb7594).
        if (!static_cast<CContentShipBase*>(object)->IsNpcShip())
            return result;
        char const* name = nullptr;
        switch (static_cast<CContentNpcShip*>(object)->GetGuideType())
        {
        case GUIDE_TYPE_TRADE:
            name = HasFormationWingmen(object) ? "gcs_dhail_mbid_traders"
                                               : "gcs_dhail_mbid_trader";
            break;
        case GUIDE_TYPE_PATROL_PATH:
        case GUIDE_TYPE_WANDER:
        case GUIDE_TYPE_PATROL_GUIDE:
            name = HasFormationWingmen(object) ? "gcs_dhail_mbid_patrollers"
                                               : "gcs_dhail_mbid_patrol";
            break;
        default:
            return result;
        }
        result = name;
        unsigned int affiliation = object->m_ReputationHandle->GetAffiliation();
        CFactionProps* const props = GetFactionProps(&affiliation);
        result.Append(props->m_Legality == FACTION_LEGALITY_LAWFUL ? "_leg" : "_ill");
        return result;
    }
    case GCS_OBJECT_REFERENCE_FORMATION_DESIG:
    {
        if (static_cast<CContentShipBase*>(object)->IsNpcShip())
        {
            int value = 0;
            if (!static_cast<CNpcNameReputation*>(object->m_ReputationHandle)
                     ->GetFormationDesig(&value))
                return result;
            FormatTString64(&result, "gcs_refer_formationdesig_%02d", value - 0x304af);
            return result;
        }
        result = "gcs_refer_formationdesig_01";
        return result;
    }
    case GCS_OBJECT_REFERENCE_NUMBER:
    {
        if (static_cast<CContentShipBase*>(object)->IsNpcShip())
        {
            int value = 0;
            if (!static_cast<CNpcNameReputation*>(object->m_ReputationHandle)
                     ->GetFormationDesigNumber(&value))
                return result;
            if (suffix != nullptr)
                FormatTString64(&result, "gcs_misc_number_%d%s", value, suffix);
            else
                FormatTString64(&result, "gcs_misc_number_%d", value);
            return result;
        }
        // A player: unsigned (PlayerId - 1) % 20 + 1; the state is not null-tested.
        unsigned int shipID = object->m_SpaceObjID;
        CContentPlayerState* const player = FindContentPlayerStateByShip(&shipID);
        FormatTString64(&result, "gcs_misc_number_%d", (player->m_PlayerID - 1) % 20 + 1);
        return result;
    }
    case GCS_OBJECT_REFERENCE_ROLLED_NUMBER:
    {
        // The NPC's rolled value (the call's result is not read); a player gets 1
        // (FUN_06f49bc0 is called, its result dropped).
        if (static_cast<CContentShipBase*>(object)->IsNpcShip())
        {
            int value = 0;
            static_cast<CNpcNameReputation*>(object->m_ReputationHandle)->RollNameValue(&value);
            FormatTString64(&result, "gcs_misc_number_%d-", value);
            return result;
        }
        unsigned int shipID = object->m_SpaceObjID;
        FindContentPlayerStateByShip(&shipID);
        FormatTString64(&result, "gcs_misc_number_%d-", 1);
        return result;
    }
    default:
        return result;
    }
}

FixedString<0x40> __cdecl MakeObjectLocationName(unsigned int spaceObjID)
{
    // FUN_06eeb730.
    FixedString<0x40> result;
    result.length = 0;
    result.data[0] = '\0';
    unsigned int baseID = 0;
    pub::SpaceObj::GetDockingTarget(spaceObjID, baseID);
    if (baseID == 0)
    {
        // A jump gate / hole: its target system's prefix.
        unsigned int type = 0;
        pub::SpaceObj::GetType(spaceObjID, type);
        if ((type & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) == 0)
            return result;
        unsigned int targetSystem = 0;
        unsigned int targetGate = 0;
        pub::SpaceObj::GetJumpTarget(spaceObjID, targetSystem, targetGate);
        pub::TranslateSystemToMsgIDPrefix(targetSystem, result);
    }
    else
    {
        // The FUN_06eeb110 body inlined (no base -> empty).
        CContentBase* const base = FindContentBaseInfo(&baseID);
        if (base != nullptr)
            result = base->GetMsgIDPrefix().data;
    }
    result.Append("-");
    return result;
}

bool __cdecl HasFormationWingmen(CContentSpaceObj* ship)
{
    // FUN_06eeb870.
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, static_cast<CContentShipBase*>(ship)->m_FormationID);
    return members.size() > 1;
}

void __cdecl MakeNumberNames(int number, char const* suffix, std::vector<FixedString<0x40>>* out)
{
    // FUN_06eeb590.
    if (out->capacity() < 3)
        out->reserve(3);
    FixedString<0x40> name;
    if (number == 0)
    {
        name.length = 0;
        name.data[0] = '\0';
        FormatTString64(&name, "gcs_misc_number_%d%s", 0, suffix);
        out->insert(out->end(), 1, name);
        return;
    }
    // The first (least significant) digit gets Suffix; each name is inserted at the front.
    bool first = true;
    while (number > 0)
    {
        int const digit = number % 10;
        number /= 10;
        name.length = 0;
        name.data[0] = '\0';
        FormatTString64(&name, "gcs_misc_number_%d", digit);
        if (first)
        {
            if (suffix != nullptr)
                name.Append(suffix);
            first = false;
        }
        out->insert(out->begin(), 1, name);
    }
}

FixedString<0x40> __cdecl MakeDockApproachName(unsigned int dockType, char const* suffix)
{
    // FUN_06eec0c0.
    FixedString<0x40> result;
    result.length = 0;
    result.data[0] = '\0';
    switch (dockType)
    {
    case TERM_BERTH:
        FormatTString64(&result, "gcs_dockrequest_todock%s", suffix);
        break;
    case TERM_MOOR_SMALL:
    case TERM_MOOR_MEDIUM:
    case TERM_MOOR_LARGE:
        FormatTString64(&result, "gcs_dockrequest_tomoor%s", suffix);
        break;
    case TERM_RING:
        FormatTString64(&result, "gcs_dockrequest_toland%s", suffix);
        break;
    default:
        break;
    }
    return result;
}

FixedString<0x40> __cdecl MakeFleeReasonName(int reason, unsigned int voiceID)
{
    // FUN_06eec030. "-" is DAT_06fb6064.
    switch (reason)
    {
    case 0:
        return MakeVoiceLineName("gcs_combat_fleereason_tough", "-", voiceID);
    case 2:
        return MakeVoiceLineName("gcs_combat_fleereason_damaged", "-", voiceID);
    case 3:
        return MakeVoiceLineName("gcs_combat_fleereason_noweapons", "-", voiceID);
    default:
        return MakeVoiceLineName("gcs_combat_fleereason_other", "-", voiceID);
    }
}

bool __cdecl IsSpaceObjIDMultipleOf5(CContentSpaceObj* object)
{
    // FUN_06eeb900.
    return object->m_SpaceObjID % 5 == 0;
}

// =======================================================================================
// Lines
// =======================================================================================

CGcsLine::CGcsLine(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener)
    : m_Speaker(inSpeaker)
    , m_Listener(inListener)
    , m_VoiceID(0)
    , m_CostumeID(0)
    , m_System(inSystem)
    , m_PermutationIDs(0)
    , m_CaptionIDs(0)
{
}

CGcsLine::~CGcsLine()
{
    // FUN_06ed61d0: vptr 06fb6254, the text buffer freed.
}

bool CGcsLine::CanPlay()
{
    // FUN_06ed6780.
    return m_PermutationIDs != 0 && m_System != nullptr && m_System->FindShipOrSolar(m_Speaker) != nullptr &&
           !m_TextIDs.empty();
}

void CGcsLine::Play()
{
    // LAB_06ed6a40. The texts go into a 16-dword stack array; retail has no bound and no
    // line ctor adds more than eleven texts (CGcsLineScanAnnounce reserves eleven).
    unsigned int texts[16];
    int const textCount = (int)m_TextIDs.size();
    for (int index = 0; index < textCount; ++index)
        texts[index] = m_TextIDs[index];
    if (m_CostumeID != 0)
    {
        Costume commCostume;
        commCostume.m_PartIDs[0] = 0;
        commCostume.m_PartIDs[1] = 0;
        commCostume.m_PartIDs[2] = 0;
        commCostume.m_PartIDs[3] = 0;
        commCostume.m_AccessoryCount = 0;
        pub::GF::GetCostumeByID(m_CostumeID, commCostume);
        SendSpaceComm(m_System, m_Speaker, m_Listener, texts, &textCount, m_VoiceID, m_CaptionIDs,
                      &commCostume, m_PermutationIDs, 0.5f, true);
    }
    else
    {
        SendSpaceComm(m_System, m_Speaker, m_Listener, texts, &textCount, m_VoiceID, m_CaptionIDs,
                      nullptr, m_PermutationIDs, 0.5f, true);
    }

    // Outside single player: a delayed "line done" after duration + DAT_06fb621c (1.25f).
    if (pub::SinglePlayer())
        return;
    GcsDelayedMessage entry;
    entry.delay = (float)((double)GetDuration() + 1.25);
    entry.systemID = m_System->m_SystemID;
    entry.speaker = m_Speaker;
    entry.listener = m_Listener;
    entry.lastTextID = m_TextIDs.back();
    entry.elapsed = 0.0f;
    g_GcsConversations.m_DelayedMessages.insert(g_GcsConversations.m_DelayedMessages.end(), 1, entry);
}

bool CGcsLine::IsDone(unsigned int const* words)
{
    // LAB_06ed67c0: {+0 listener, +4 system id, +8 speaker, +0xc last text}.
    return m_System->m_SystemID == words[1] && m_Listener == words[0] && m_Speaker == words[2] &&
           m_TextIDs.back() == words[3];
}

float CGcsLine::GetDuration()
{
    // LAB_06ed69c0. The speaker's voice when +0x0c is 0 (into a local, the field keeps 0).
    unsigned int voice = m_VoiceID;
    if (voice == 0)
        pub::SpaceObj::GetVoiceID(m_Speaker, voice);
    float sum = 0.0f;
    for (std::vector<unsigned int>::iterator it = m_TextIDs.begin(); it != m_TextIDs.end(); ++it)
    {
        // DAT_06fb5e84 (-1.0f) = unknown -> DAT_06fb6280 (5.0f); the sum is rounded to float
        // each step.
        float const duration = FindVoiceLineDuration(&voice, &*it);
        if (duration == -1.0f)
            return 5.0f;
        sum = (float)((double)duration + (double)sum);
    }
    return sum;
}

void CGcsLine::AddText(FixedString<0x40> name)
{
    // FUN_06ed6800.
    unsigned int const textID = pub::GetNicknameID(name.data);
    m_TextIDs.insert(m_TextIDs.end(), 1, textID);
}

bool CGcsLine::HasVoiceRoles(unsigned int roles)
{
    pub::SpaceObj::GetVoiceID(m_Speaker, m_VoiceID);
    VoiceProperties* const voice = FindVoiceProperties(&m_VoiceID);
    if (voice == nullptr || !voice->SupportsRoles(roles))
    {
        m_System = nullptr;
        return false;
    }
    return true;
}

void CGcsLine::PushText(char const* name)
{
    unsigned int const textID = pub::GetNicknameID(name);
    m_TextIDs.insert(m_TextIDs.end(), 1, textID);
}

void CGcsLine::BuildSingleVoiceLine(unsigned int roles, char const* name)
{
    // E.g. FUN_06edc180. rand() / 32768 is always 0 for the CRT's 15-bit rand, kept as in
    // retail.
    if (!HasVoiceRoles(roles))
        return;
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_1;
    m_TextIDs.reserve(1);
    PushText(MakeVoiceLineName(MakeTString64(name).data, "-", m_VoiceID).data);
}

// =======================================================================================
// Player list line (vtable 06fb623c)
// =======================================================================================

CGcsPlayerListLine::CGcsPlayerListLine(CSystemInfo* inSystem)
    : CGcsCloneableLine(inSystem, 0, 0)
{
    // FUN_06ed6180.
}

bool CGcsPlayerListLine::CanPlay()
{
    // FUN_06ed6710. The first player whose state has a ship object decides.
    for (std::vector<unsigned int>::iterator it = m_PlayerIDs.begin(); it != m_PlayerIDs.end(); ++it)
    {
        CContentPlayerState* const state = FindContentPlayerState(*it);
        if (state == nullptr || state->m_ShipObject == nullptr)
            continue;
        if (m_Speaker != 0 && pub::SpaceObj::ExistsAndAlive(m_Speaker) != 0)
            return false;
        return !m_TextIDs.empty();
    }
    return false;
}

void CGcsPlayerListLine::Play()
{
    // LAB_06ed6200. Same unbounded 16-dword text array as CGcsLine::Play.
    unsigned int texts[16];
    int const copyCount = (int)m_TextIDs.size();
    for (int index = 0; index < copyCount; ++index)
        texts[index] = m_TextIDs[index];

    // The costume is fetched once.
    Costume commCostume;
    Costume const* commCostumePtr = nullptr;
    if (m_CostumeID != 0)
    {
        commCostume.m_PartIDs[0] = 0;
        commCostume.m_PartIDs[1] = 0;
        commCostume.m_PartIDs[2] = 0;
        commCostume.m_PartIDs[3] = 0;
        commCostume.m_AccessoryCount = 0;
        pub::GF::GetCostumeByID(m_CostumeID, commCostume);
        commCostumePtr = &commCostume;
    }

    // System is overwritten with each player's system record. LastState (EDI in retail) is
    // cleared when a state has no ship, but not when it is missing.
    CContentPlayerState* lastState = nullptr;
    for (std::vector<unsigned int>::iterator it = m_PlayerIDs.begin(); it != m_PlayerIDs.end(); ++it)
    {
        lastState = FindContentPlayerState(*it);
        if (lastState == nullptr)
            continue;
        if (lastState->m_ShipObject == nullptr)
        {
            lastState = nullptr;
            continue;
        }
        m_System = lastState->GetSystemRecord();
        int const textCount = (int)m_TextIDs.size();
        SendSpaceComm(m_System, m_Speaker, lastState->GetShipID(), texts, &textCount, m_VoiceID,
                      m_CaptionIDs, commCostumePtr, m_PermutationIDs, 0.0f, false);
    }

    // Outside single player, with a last player: the delayed "line done" for its ship.
    if (pub::SinglePlayer() || lastState == nullptr)
        return;
    GcsDelayedMessage entry;
    entry.delay = (float)((double)GetDuration() + 1.25);
    entry.listener = lastState->GetShipID();
    entry.systemID = m_System->m_SystemID;
    entry.speaker = m_Speaker;
    entry.lastTextID = m_TextIDs.back();
    entry.elapsed = 0.0f;
    g_GcsConversations.m_DelayedMessages.insert(g_GcsConversations.m_DelayedMessages.end(), 1, entry);
}

bool CGcsPlayerListLine::IsDone(unsigned int const* words)
{
    // FUN_06ed6560. The ship lookup of word 0 is repeated for every player id.
    for (std::vector<unsigned int>::iterator it = m_PlayerIDs.begin(); it != m_PlayerIDs.end(); ++it)
    {
        CContentPlayerState* const state = FindContentPlayerStateByShip(&words[0]);
        if (state != nullptr && state->m_PlayerID == *it && m_Speaker == words[2] &&
            m_TextIDs.back() == words[3])
            return true;
    }
    return false;
}

CGcsCloneableLine* CGcsPlayerListLine::Clone()
{
    // FUN_06ed65c0.
    return new CGcsPlayerListLine(*this);
}

namespace
{
    // The inline faction step of the line ctors (e.g. 06ed9466): the ship's faction prefix,
    // "gcs_refer_faction_player" when the faction has no record, then "_short".
    FixedString<0x40> MakeShortFactionName(CContentSpaceObj* ship)
    {
        FixedString<0x40> name;
        name.length = 0;
        name.data[0] = '\0';
        if (GetFactionMsgIDPrefix(ship->m_ReputationHandle->GetAffiliation(), &name) != 0)
            name = "gcs_refer_faction_player";
        name.Append("_short");
        return name;
    }

    // The inline singular / plural step of the guide lines (e.g. 06eda8cb): "_p"
    // (DAT_06fb6844) with formation wingmen, else "_s" (DAT_06fb6840); the third "%s" is
    // DAT_06fb572c ("").
    FixedString<0x40> MakeFormationVoiceLineName(CContentSpaceObj* ship, char const* name,
                                             char const* suffix, unsigned int voiceID)
    {
        bool const plural = HasFormationWingmen(ship);
        FixedString<0x40> format;
        format.length = 0;
        format.data[0] = '\0';
        FormatTString64(&format, "%s%s%s", name, plural ? "_p" : "_s", "");
        return MakeVoiceLineName(format.data, suffix, voiceID);
    }

    // The guide of an NPC ship (FUN_06f34ca0; the callers only reach it for ships whose guide
    // type they tested).
    CContentGuide* GetShipGuide(CContentSpaceObj* ship)
    {
        return static_cast<CContentNpcShip*>(ship)->GetGuide();
    }

    // The inline system step of the jump gate lines (e.g. 06ed8a0f); the prefix status is
    // ignored.
    FixedString<0x40> MakeSystemPrefixName(unsigned int systemID)
    {
        FixedString<0x40> name;
        name.length = 0;
        name.data[0] = '\0';
        pub::TranslateSystemToMsgIDPrefix(systemID, name);
        name.Append("-");
        return name;
    }
}

// ---------------------------------------------------------------------------------------
// Line classes
// ---------------------------------------------------------------------------------------

CGcsLineLaunchClearance::CGcsLineLaunchClearance(CSystemInfo* inSystem, unsigned int inSpeaker,
                                                 unsigned int inListener,
                                                 unsigned int terminalType)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ed9330. Role 0x40 (dockrequest_dock).
    if (!HasVoiceRoles(VOICE_ROLE_DOCKREQUEST_DOCK))
        return;
    // The listener's ship is not null-tested; rand() / 32768 is always 0 (15-bit CRT rand).
    CContentSpaceObj* const ship = m_System->FindShip(m_Listener);
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_9;
    m_TextIDs.reserve(9);

    PushText(MakeShortFactionName(ship).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, ship, nullptr).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, nullptr).data);
    PushText("gcs_misc_dash");
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_ROLLED_NUMBER, ship, nullptr).data);
    PushText("gcs_misc_thisis+");

    // The dock's own place (FUN_06eeb730 inlined): an empty name's id is still added.
    PushText(MakeObjectLocationName(m_Speaker).data);

    // Any other terminal type leaves the clearance name empty.
    char const* clearance = "";
    switch (terminalType)
    {
    case TERM_BERTH:
        clearance = "gcs_docklaunch_clear_berth";
        break;
    case TERM_MOOR_SMALL:
    case TERM_MOOR_MEDIUM:
    case TERM_MOOR_LARGE:
        clearance = "gcs_docklaunch_clear_moor";
        break;
    case TERM_RING:
        clearance = "gcs_docklaunch_clear_ring";
        break;
    default:
        break;
    }
    PushText(MakeVoiceLineName(clearance, "-", m_VoiceID).data);

    AddText(MakeVoiceLineName(MakeTString64("gcs_misc_wellwish").data, "-", m_VoiceID));
}

CGcsLineAck::CGcsLineAck(CSystemInfo* inSystem, unsigned int inSpeaker,
                         unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06edf7a0: role 0x200 (misc_chatter).
    if (!HasVoiceRoles(VOICE_ROLE_MISC_CHATTER))
        return;
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_1;
    m_TextIDs.reserve(1);
    PushText(MakeVoiceLineName("gcs_misc_ack", "-", m_VoiceID).data);
}

CGcsLineDockRequest::CGcsLineDockRequest(CSystemInfo* inSystem, unsigned int inSpeaker,
                                         unsigned int inListener, unsigned int dockType)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ed6dd0: role 0x80 (dockrequest_docker).
    if (!HasVoiceRoles(VOICE_ROLE_DOCKREQUEST_DOCKER))
        return;
    // The speaker's own ship (not null-tested); the dock's lookup (FUN_06f73a40) is unused.
    CContentSpaceObj* const ship = m_System->FindShip(m_Speaker);
    m_System->FindShipOrSolar(m_Listener);
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_10;
    m_TextIDs.reserve(10);

    PushText("gcs_misc_thisis+");
    PushText(MakeShortFactionName(ship).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, ship, nullptr).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, nullptr).data);
    PushText("gcs_misc_dash");
    // Retail repeats kind 2 here (not 3).
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, nullptr).data);
    PushText("gcs_misc_to");
    PushText(MakeObjectLocationName(m_Listener).data);
    PushText(MakeVoiceLineName("gcs_dockrequest_request", "+", m_VoiceID).data); // DAT_06fb62ec
    AddText(MakeDockApproachName(dockType, "-"));
}

CGcsLineDockHostile::CGcsLineDockHostile(CSystemInfo* inSystem, unsigned int inSpeaker,
                                         unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ed72e0: role 0x40.
    if (!HasVoiceRoles(VOICE_ROLE_DOCKREQUEST_DOCK))
        return;
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_1;
    m_TextIDs.reserve(1);
    PushText(MakeVoiceLineName("gcs_dockrequest_responsehostile", "-", m_VoiceID).data);
}

CGcsLineDockGranted::CGcsLineDockGranted(CSystemInfo* inSystem, unsigned int inSpeaker,
                                         unsigned int inListener, unsigned int dockType,
                                         int dockIndex)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ed74d0: role 0x40; the ship's lookup (FUN_06f73930) is unused. No rand() test.
    if (!HasVoiceRoles(VOICE_ROLE_DOCKREQUEST_DOCK))
        return;
    m_System->FindShip(m_Listener);
    if (dockType == TERM_RING)
    {
        // Landing.
        m_PermutationIDs = IDS_COMM_ORDER_6;
        m_TextIDs.reserve(6);
        PushText(MakeVoiceLineName("gcs_misc_ack", "-", m_VoiceID).data);
        PushText("gcs_dockrequest_yourrequest+");
        PushText("gcs_dockrequest_toland");
        PushText(MakeVoiceLineName("gcs_dockrequest_granted", "-", m_VoiceID).data);
        PushText(MakeVoiceLineName("gcs_dockrequest_proceed", "+", m_VoiceID).data);
        PushText("gcs_dockrequest_toland-");
        return;
    }
    if (dockIndex <= 0x14)
    {
        // A terminal up to 20, its number (DockIndex + 1) at the end.
        m_PermutationIDs = IDS_COMM_ORDER_7;
        m_TextIDs.reserve(7);
        PushText(MakeVoiceLineName("gcs_misc_ack", "-", m_VoiceID).data);
        PushText("gcs_dockrequest_yourrequest+");
        PushText(MakeDockApproachName(dockType, "").data);          // DAT_06fb572c ""
        PushText(MakeVoiceLineName("gcs_dockrequest_granted", "-", m_VoiceID).data);
        PushText(MakeVoiceLineName("gcs_dockrequest_proceed", "+", m_VoiceID).data);
        PushText(MakeDockApproachName(dockType, "_number").data);
        FixedString<0x40> number;
        number.length = 0;
        number.data[0] = '\0';
        FormatTString64(&number, "gcs_misc_number_%d%s", dockIndex + 1, "-");
        PushText(number.data);
        return;
    }
    // A terminal above 20, its number digit by digit (two digits).
    m_PermutationIDs = IDS_COMM_ORDER_8;
    m_TextIDs.reserve(8);
    PushText(MakeVoiceLineName("gcs_misc_ack", "-", m_VoiceID).data);
    PushText("gcs_dockrequest_yourrequest+");
    PushText(MakeDockApproachName(dockType, "").data);
    AddText(MakeVoiceLineName(MakeTString64("gcs_dockrequest_granted").data, "-", m_VoiceID));
    AddText(MakeVoiceLineName(MakeTString64("gcs_dockrequest_proceed").data, "+", m_VoiceID));
    AddText(MakeDockApproachName(dockType, "_number"));
    // The first two names are read without a size test (DockIndex + 1 > 21 has two digits
    // or more).
    std::vector<FixedString<0x40>> digits;
    MakeNumberNames(dockIndex + 1, "-", &digits);
    AddText(digits[0]);
    AddText(digits[1]);
}

CGcsLineDockStandby::CGcsLineDockStandby(CSystemInfo* inSystem, unsigned int inSpeaker,
                                         unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ed7dc0: role 0x40.
    if (!HasVoiceRoles(VOICE_ROLE_DOCKREQUEST_DOCK))
        return;
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_4;
    m_TextIDs.reserve(4);
    PushText(MakeVoiceLineName("gcs_misc_ack", "-", m_VoiceID).data);
    PushText(MakeVoiceLineName("gcs_dockrequest_standby", "-", m_VoiceID).data);
    PushText(MakeVoiceLineName("gcs_dockrequest_delayedreason", "-", m_VoiceID).data);
    PushText(MakeVoiceLineName("gcs_dockrequest_willbecleared", "-", m_VoiceID).data);
}

CGcsLineDockDenied::CGcsLineDockDenied(CSystemInfo* inSystem, unsigned int inSpeaker,
                                       unsigned int inListener, unsigned int dockType)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ed80d0: role 0x40.
    if (!HasVoiceRoles(VOICE_ROLE_DOCKREQUEST_DOCK))
        return;
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_5;
    m_TextIDs.reserve(5);
    PushText(MakeVoiceLineName("gcs_misc_ack", "-", m_VoiceID).data);
    PushText("gcs_dockrequest_yourrequest+");
    PushText(MakeDockApproachName(dockType, "").data);              // DAT_06fb572c ""
    PushText(MakeVoiceLineName("gcs_dockrequest_denied", "-", m_VoiceID).data);
    PushText(MakeVoiceLineName("gcs_dockrequest_nofit", "-", m_VoiceID).data);
}

CGcsLineDockNowCleared::CGcsLineDockNowCleared(CSystemInfo* inSystem, unsigned int inSpeaker,
                                               unsigned int inListener, unsigned int dockType)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ed8450: role 0x40; the ship is not null-tested.
    if (!HasVoiceRoles(VOICE_ROLE_DOCKREQUEST_DOCK))
        return;
    CContentSpaceObj* const ship = m_System->FindShip(m_Listener);
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_7;
    m_TextIDs.reserve(7);
    PushText(MakeShortFactionName(ship).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, ship, nullptr).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, nullptr).data);
    PushText("gcs_misc_dash");
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_ROLLED_NUMBER, ship, nullptr).data);
    PushText(MakeVoiceLineName("gcs_dockrequest_nowcleared", "+", m_VoiceID).data);
    AddText(MakeDockApproachName(dockType, "-"));
}

CGcsLineJumpGateOpen::CGcsLineJumpGateOpen(CSystemInfo* inSystem, unsigned int inSpeaker,
                                           unsigned int inListener, unsigned int targetSystem)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ed8810: role 0x80.
    if (!HasVoiceRoles(VOICE_ROLE_DOCKREQUEST_DOCKER))
        return;
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_3;
    m_TextIDs.reserve(3);
    PushText(MakeVoiceLineName("gcs_dockrequest_jumpgateopen", "-", m_VoiceID).data);
    PushText(MakeVoiceLineName("gcs_dockrequest_goingto", "+", m_VoiceID).data);
    PushText(MakeSystemPrefixName(targetSystem).data);
}

CGcsLineJumpGateDelayed::CGcsLineJumpGateDelayed(CSystemInfo* inSystem, unsigned int inSpeaker,
                                                 unsigned int inListener,
                                                 unsigned int targetSystem)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ed8ac0: role 0x80.
    if (!HasVoiceRoles(VOICE_ROLE_DOCKREQUEST_DOCKER))
        return;
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_2;
    m_TextIDs.reserve(2);
    PushText(MakeVoiceLineName("gcs_dockrequest_jumpgatedelayed", "-", m_VoiceID).data);
    PushText(MakeSystemPrefixName(targetSystem).data);
}

CGcsLineJumpGateOpenAfterDelay::CGcsLineJumpGateOpenAfterDelay(CSystemInfo* inSystem,
                                                               unsigned int inSpeaker,
                                                               unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ed8d20.
    BuildSingleVoiceLine(VOICE_ROLE_DOCKREQUEST_DOCKER, "gcs_dockrequest_jumpgateopenafterdelay");
}

CGcsLineTradeLaneStart::CGcsLineTradeLaneStart(CSystemInfo* inSystem, unsigned int inSpeaker,
                                               unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ed8f10.
    BuildSingleVoiceLine(VOICE_ROLE_DOCKREQUEST_DOCKER, "gcs_dockrequest_tradelanestart");
}

CGcsLineThisOurStop::CGcsLineThisOurStop(CSystemInfo* inSystem, unsigned int inSpeaker,
                                         unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ed9100: role 0x80.
    if (!HasVoiceRoles(VOICE_ROLE_DOCKREQUEST_DOCKER))
        return;
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_2;
    m_TextIDs.reserve(2);
    PushText(MakeVoiceLineName("gcs_dockrequest_thisourstop", "-", m_VoiceID).data);
    PushText(MakeVoiceLineName("gcs_dockrequest_thankshelp", "-", m_VoiceID).data);
}

CGcsLineDockHail::CGcsLineDockHail(CSystemInfo* inSystem, unsigned int inSpeaker,
                                   unsigned int inListener, float attitude)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ed97e0: role 0x20 (hail_dock); the ship is not null-tested.
    if (!HasVoiceRoles(VOICE_ROLE_HAIL_DOCK))
        return;
    CContentShipBase* const ship = static_cast<CContentShipBase*>(m_System->FindShip(m_Listener));

    // DAT_06fb6214 (-0.6f): at or below, or unordered, refuses; no rand() test on that side.
    if (!(attitude > -0.6f))
    {
        m_PermutationIDs = IDS_COMM_ORDER_4;
        m_TextIDs.reserve(4);                                         // FUN_06eec150
        PushText("gcs_dockhail_dock_incoming+");
        FixedString<0x40> shipPrefix;
        shipPrefix.length = 0;
        shipPrefix.data[0] = '\0';
        pub::TranslateShipToMsgIDPrefix(ship->m_ShipArchID, shipPrefix);
        AddText(shipPrefix);
        AddText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_BUSINESS, ship, nullptr));
        AddText(MakeVoiceLineName(MakeTString64("gcs_dhail_nopermission").data, "-", m_VoiceID));
        return;
    }

    int const pick = (rand() * 2) / 32768;
    if (pick == 1)
    {
        m_PermutationIDs = IDS_COMM_ORDER_7;
        m_TextIDs.reserve(7);
        PushText("gcs_dockhail_dock_incoming+");
        FixedString<0x40> shipPrefix;
        shipPrefix.length = 0;
        shipPrefix.data[0] = '\0';
        pub::TranslateShipToMsgIDPrefix(ship->m_ShipArchID, shipPrefix);
        PushText(shipPrefix.data);
        PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_BUSINESS, ship, nullptr).data);
        PushText("gcs_misc_thisis+");
        PushText(MakeObjectLocationName(m_Speaker).data);             // FUN_06eeb730 inlined
        PushText(MakeVoiceLineName("gcs_dockhail_dock_hailmethod", "-", m_VoiceID).data);
        PushText(MakeVoiceLineName("gcs_dockhail_dock_idreq", "-", m_VoiceID).data);
        return;
    }
    if (pick != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_6;
    m_TextIDs.reserve(6);
    PushText("gcs_misc_thisis+");
    PushText(MakeObjectLocationName(m_Speaker).data);                 // FUN_06eeb730 inlined
    PushText("gcs_misc_to");
    FixedString<0x40> shipPrefix;
    shipPrefix.length = 0;
    shipPrefix.data[0] = '\0';
    pub::TranslateShipToMsgIDPrefix(ship->m_ShipArchID, shipPrefix);
    PushText(shipPrefix.data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_BUSINESS, ship, nullptr).data);
    PushText(MakeVoiceLineName("gcs_dockhail_dock_idreq", "-", m_VoiceID).data);
}

CGcsLineDockHailReceived::CGcsLineDockHailReceived(CSystemInfo* inSystem, unsigned int inSpeaker,
                                                   unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ed9f70: role 0x20; the ship (not null-tested); no rand() test.
    if (!HasVoiceRoles(VOICE_ROLE_HAIL_DOCK))
        return;
    CContentSpaceObj* const ship = m_System->FindShip(m_Listener);
    m_PermutationIDs = IDS_COMM_ORDER_5;
    m_TextIDs.reserve(5);
    PushText(MakeVoiceLineName("gcs_dockhail_dock_transreceived", "+", m_VoiceID).data);
    PushText(MakeShortFactionName(ship).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, ship, nullptr).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, "-").data);          // DAT_06fb6064
    PushText(MakeVoiceLineName("gcs_dockhail_dock_whereheaded", "+", m_VoiceID).data);
}

CGcsLineHaileeDataSubmit::CGcsLineHaileeDataSubmit(CSystemInfo* inSystem, unsigned int inSpeaker,
                                                   unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06eda290: role 0x10 (hail_hailee); the speaker's own ship.
    if (!HasVoiceRoles(VOICE_ROLE_HAIL_HAILEE))
        return;
    CContentSpaceObj* const ship = m_System->FindShip(m_Speaker);
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_5;
    m_TextIDs.reserve(5);
    PushText("gcs_misc_thisis+");
    // Retail calls GetFactionProps directly here; same outcome as FUN_06eeb190.
    PushText(MakeShortFactionName(ship).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, ship, nullptr).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, "-").data);
    PushText(MakeVoiceLineName("gcs_dockhail_hailee_datasubmit", "-", m_VoiceID).data);
}

CGcsLineHaileeAngry::CGcsLineHaileeAngry(CSystemInfo* inSystem, unsigned int inSpeaker,
                                         unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06eda5a0.
    BuildSingleVoiceLine(VOICE_ROLE_HAIL_HAILEE, "gcs_dhail_angry_response");
}

CGcsLineGoingTo::CGcsLineGoingTo(CSystemInfo* inSystem, unsigned int inSpeaker,
                                 unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06eda790: role 0x10; the speaker's ship.
    if (!HasVoiceRoles(VOICE_ROLE_HAIL_HAILEE))
        return;
    CContentSpaceObj* const ship = m_System->FindShip(m_Speaker);
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_2;
    m_TextIDs.reserve(2);
    PushText(MakeFormationVoiceLineName(ship, "gcs_misc_goingto", "+", m_VoiceID).data);
    // The guide's second target (slot +0x34), its place.
    unsigned int targetID1 = 0;
    unsigned int targetID2 = 0;
    CContentBase* targetBase1 = nullptr;
    CContentBase* targetBase2 = nullptr;
    GetShipGuide(ship)->GetTargets(&targetID1, &targetID2, &targetBase1, &targetBase2);
    PushText(MakeObjectLocationName(targetID2).data);
}

CGcsLinePatrolIDHome::CGcsLinePatrolIDHome(CSystemInfo* inSystem, unsigned int inSpeaker,
                                           unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06edab00: role 0x10; the speaker's ship.
    if (!HasVoiceRoles(VOICE_ROLE_HAIL_HAILEE))
        return;
    CContentSpaceObj* const ship = m_System->FindShip(m_Speaker);
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_2;
    m_TextIDs.reserve(2);
    PushText(MakeFormationVoiceLineName(ship, "gcs_patrol_idhome", "+", m_VoiceID).data);
    // The guide's first target (slot +0x34), its place.
    unsigned int targetID1 = 0;
    unsigned int targetID2 = 0;
    CContentBase* targetBase1 = nullptr;
    CContentBase* targetBase2 = nullptr;
    GetShipGuide(ship)->GetTargets(&targetID1, &targetID2, &targetBase1, &targetBase2);
    PushText(MakeObjectLocationName(targetID1).data);
}

CGcsLinePatrolStatus::CGcsLinePatrolStatus(CSystemInfo* inSystem, unsigned int inSpeaker,
                                           unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06edae70: role 0x10.
    if (!HasVoiceRoles(VOICE_ROLE_HAIL_HAILEE))
        return;
    // The ship is not null-tested; callers only get here for guide type 3. Slot +0x4c is
    // LAB_06f0b2d0. No rand() test in either branch.
    CContentSpaceObj* const ship = m_System->FindShip(m_Speaker);
    int const pointsToGo = static_cast<CPatrolGuide*>(GetShipGuide(ship))->GetPathPointsToGo();
    if (pointsToGo == 0)
    {
        m_PermutationIDs = IDS_COMM_ORDER_1;
        m_TextIDs.reserve(1);
        PushText(MakeFormationVoiceLineName(ship, "gcs_patrol_finished", "-", m_VoiceID).data);
        return;
    }
    m_PermutationIDs = IDS_COMM_ORDER_3;
    m_TextIDs.reserve(3);
    char const* have = nullptr;
    if (HasFormationWingmen(ship))
        have = pointsToGo == 1 ? "gcs_patrol_wehaveonly+" : "gcs_patrol_wehave+";
    else
        have = pointsToGo == 1 ? "gcs_patrol_ihaveonly+" : "gcs_patrol_ihave+";
    PushText(have);
    FixedString<0x40> number;
    number.length = 0;
    number.data[0] = '\0';
    FormatTString64(&number, "gcs_misc_number_%d%s", pointsToGo, "");
    PushText(number.data);
    PushText(pointsToGo == 1 ? "gcs_patrol_morewptogo-" : "gcs_patrol_morewpstogo-");
}

CGcsLineTradeStatus::CGcsLineTradeStatus(CSystemInfo* inSystem, unsigned int inSpeaker,
                                         unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06edb260: role 0x10; the speaker's ship.
    if (!HasVoiceRoles(VOICE_ROLE_HAIL_HAILEE))
        return;
    CContentSpaceObj* const ship = m_System->FindShip(m_Speaker);
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_4;
    m_TextIDs.reserve(4);

    // The trade guide's slot +0x4c (trade good), else slot +0x50 (return good).
    CTradeGuide* const guide = static_cast<CTradeGuide*>(GetShipGuide(ship));
    unsigned int const tradeGood = guide->GetTradeGood();
    char const* preposition = nullptr;
    FixedString<0x40> goodPrefix;
    if (tradeGood != 0)
    {
        PushText(MakeFormationVoiceLineName(ship, "gcs_trade_carrying", "+", m_VoiceID).data);
        goodPrefix.length = 0;
        goodPrefix.data[0] = '\0';
        pub::TranslateGoodToMsgIDPrefix(tradeGood, goodPrefix);
        PushText(goodPrefix.data);
        preposition = "gcs_misc_to";
    }
    else
    {
        unsigned int const returnGood = guide->GetReturnGood();
        if (returnGood == 0)
        {
            m_System = nullptr;
            return;
        }
        PushText(MakeFormationVoiceLineName(ship, "gcs_trade_wanttoget", "+", m_VoiceID).data);
        goodPrefix.length = 0;
        goodPrefix.data[0] = '\0';
        pub::TranslateGoodToMsgIDPrefix(returnGood, goodPrefix);
        PushText(goodPrefix.data);
        preposition = "gcs_misc_from";
    }
    PushText(preposition);

    // The guide's second target (slot +0x34).
    unsigned int targetID1 = 0;
    unsigned int targetID2 = 0;
    CContentBase* targetBase1 = nullptr;
    CContentBase* targetBase2 = nullptr;
    GetShipGuide(ship)->GetTargets(&targetID1, &targetID2, &targetBase1, &targetBase2);
    AddText(MakeObjectLocationName(targetID2));
}

CGcsLineTradeIDHome::CGcsLineTradeIDHome(CSystemInfo* inSystem, unsigned int inSpeaker,
                                         unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06edb720: role 0x10; the speaker's ship.
    if (!HasVoiceRoles(VOICE_ROLE_HAIL_HAILEE))
        return;
    CContentSpaceObj* const ship = m_System->FindShip(m_Speaker);
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_2;
    m_TextIDs.reserve(2);
    PushText(MakeFormationVoiceLineName(ship, "gcs_trade_idhome", "+", m_VoiceID).data);
    // The guide's first target (slot +0x34), its place.
    unsigned int targetID1 = 0;
    unsigned int targetID2 = 0;
    CContentBase* targetBase1 = nullptr;
    CContentBase* targetBase2 = nullptr;
    GetShipGuide(ship)->GetTargets(&targetID1, &targetID2, &targetBase1, &targetBase2);
    PushText(MakeObjectLocationName(targetID1).data);
}

CGcsLinePlayerHailBlowOff::CGcsLinePlayerHailBlowOff(CSystemInfo* inSystem,
                                                     unsigned int inSpeaker,
                                                     unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ee11c0: role 0x10.
    if (!HasVoiceRoles(VOICE_ROLE_HAIL_HAILEE))
        return;
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_1;
    m_TextIDs.reserve(1);
    PushText(MakeVoiceLineName(MakeTString64("gcs_phail_blowoff").data, "-", m_VoiceID).data);
}

CGcsLinePlayerHailCombatBlowOff::CGcsLinePlayerHailCombatBlowOff(CSystemInfo* inSystem,
                                                                 unsigned int inSpeaker,
                                                                 unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ee13b0: FUN_06ee11c0 with its own name.
    if (!HasVoiceRoles(VOICE_ROLE_HAIL_HAILEE))
        return;
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_1;
    m_TextIDs.reserve(1);
    PushText(MakeVoiceLineName(MakeTString64("gcs_phail_combatblowoff").data, "-", m_VoiceID).data);
}

CGcsLinePlayerHailIdentify::CGcsLinePlayerHailIdentify(CSystemInfo* inSystem,
                                                       unsigned int inSpeaker,
                                                       unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ee15a0: role 0x10; the ship is not null-tested.
    if (!HasVoiceRoles(VOICE_ROLE_HAIL_HAILEE))
        return;
    CContentSpaceObj* const ship = m_System->FindShip(m_Speaker);
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_4;
    m_TextIDs.reserve(4);
    PushText("gcs_misc_thisis+");
    // Retail calls GetFactionProps directly here; same outcome.
    PushText(MakeShortFactionName(ship).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, ship, nullptr).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, "-").data);
}

// ---------------------------------------------------------------------------------------
// Combat lines (CGcsCombatConversation)
// ---------------------------------------------------------------------------------------

namespace
{
    // The voice test of FUN_06edbf60 / FUN_06edc370: role 0x4000 for a ship (type &
    // 0x7f0000), 0x800 for anything else. GetType's status is not tested; retail leaves the
    // local uninitialised on failure, the port uses 0.
    bool HasCombatVoiceRoles(CGcsLine* line)
    {
        pub::SpaceObj::GetVoiceID(line->m_Speaker, line->m_VoiceID);
        VoiceProperties* const voice = FindVoiceProperties(&line->m_VoiceID);
        unsigned int type = 0;
        pub::SpaceObj::GetType(line->m_Speaker, type);
        unsigned int const roles = (type & OBJ_SHIP_MASK) != 0 ? VOICE_ROLE_COMBAT_LEV_1
                                                             : VOICE_ROLE_COMBAT_DOCK;
        if (voice == nullptr || !voice->SupportsRoles(roles))
        {
            line->m_System = nullptr;
            return false;
        }
        return true;
    }
}

CGcsLineCombatDeathSympathy::CGcsLineCombatDeathSympathy(CSystemInfo* inSystem,
                                                         unsigned int inSpeaker,
                                                         unsigned int unused)
    : CGcsLine(inSystem, inSpeaker, 0)
{
    // FUN_06edba90: +0x08 = 0 (the third argument is never read).
    (void)unused;
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_deathsympathy");
}

CGcsLineCombatTakingLead::CGcsLineCombatTakingLead(CSystemInfo* inSystem, unsigned int inSpeaker,
                                                   unsigned int unused)
    : CGcsLine(inSystem, inSpeaker, 0)
{
    // FUN_06edbc80: +0x08 = 0 (the third argument is never read); role 0x4; the ship is not
    // null-tested.
    (void)unused;
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_LEV_2))
        return;
    CContentSpaceObj* const ship = m_System->FindShip(m_Speaker);
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_6;
    m_TextIDs.reserve(6);
    PushText("gcs_misc_thisis+");
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, ship, nullptr).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, nullptr).data);
    PushText("gcs_misc_dash");
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_ROLLED_NUMBER, ship, nullptr).data);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_takinglead").data, "-", m_VoiceID).data);
}

CGcsLineCombatScream::CGcsLineCombatScream(CSystemInfo* inSystem, unsigned int inSpeaker,
                                           unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06edbf60.
    if (!HasCombatVoiceRoles(this))
        return;
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_1;
    m_TextIDs.reserve(1);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_scream").data, "-", m_VoiceID).data);
}

CGcsLineCombatBrag::CGcsLineCombatBrag(CSystemInfo* inSystem, unsigned int inSpeaker,
                                       unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06edc180.
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_brag");
}

CGcsLineCombatTakingDamage::CGcsLineCombatTakingDamage(CSystemInfo* inSystem,
                                                       unsigned int inSpeaker,
                                                       unsigned int inListener, float health)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06edc370.
    if (!HasCombatVoiceRoles(this))
        return;
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_1;
    m_TextIDs.reserve(1);
    // Double DAT_06fb6aa0 (0.49); unordered is not "below".
    char const* const name = (double)health < 0.49
                                 ? "gcs_combat_taking_damage_worst"
                                 : "gcs_combat_taking_damage";
    PushText(MakeVoiceLineName(MakeTString64(name).data, "-", m_VoiceID).data);
}

CGcsLineCombatInflictingDamage::CGcsLineCombatInflictingDamage(CSystemInfo* inSystem,
                                                               unsigned int inSpeaker,
                                                               unsigned int inListener,
                                                               float health)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06edc5d0: role 0x4000.
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_LEV_1))
        return;
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_1;
    m_TextIDs.reserve(1);
    // Double DAT_06fb6b00 (0.33); unordered is not "below".
    char const* const name = (double)health < 0.33
                                 ? "gcs_combat_inflicting_damage_worst"
                                 : "gcs_combat_inflicting_damage";
    PushText(MakeVoiceLineName(MakeTString64(name).data, "-", m_VoiceID).data);
}

CGcsLineCombatInSights::CGcsLineCombatInSights(CSystemInfo* inSystem, unsigned int inSpeaker,
                                               unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06edc800.
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_insights");
}

CGcsLineCombatHasInSights::CGcsLineCombatHasInSights(CSystemInfo* inSystem,
                                                     unsigned int inSpeaker,
                                                     unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06edc9f0.
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_hasinsights");
}

CGcsLineCombatRejoiningForm::CGcsLineCombatRejoiningForm(CSystemInfo* inSystem,
                                                         unsigned int inSpeaker,
                                                         unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06edcbe0.
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_rejoiningform");
}

CGcsLineCombatOrderDisengage::CGcsLineCombatOrderDisengage(CSystemInfo* inSystem,
                                                           unsigned int inSpeaker,
                                                           unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06edcdd0: role 0x4000.
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_LEV_1))
        return;
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_2;
    m_TextIDs.reserve(2);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_order_disengage").data, "-",
                               m_VoiceID).data);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_announce_allclear").data, "-",
                               m_VoiceID).data);
}

CGcsLineCombatAllClear::CGcsLineCombatAllClear(CSystemInfo* inSystem, unsigned int inSpeaker,
                                               unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06edd000.
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_announce_allclear");
}

CGcsLineCombatResumeTrade::CGcsLineCombatResumeTrade(CSystemInfo* inSystem,
                                                     unsigned int inSpeaker,
                                                     unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06edd1f0: role 0xc004; the ship is not null-tested.
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_LEV_3))
        return;
    CContentSpaceObj* const ship = m_System->FindShip(m_Speaker);
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_3;
    m_TextIDs.reserve(3);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_resume_trade").data, "+",
                               m_VoiceID).data);
    PushText("gcs_misc_to");
    // The guide's first target (slot +0x34), its place.
    unsigned int targetID1 = 0;
    unsigned int targetID2 = 0;
    CContentBase* targetBase1 = nullptr;
    CContentBase* targetBase2 = nullptr;
    GetShipGuide(ship)->GetTargets(&targetID1, &targetID2, &targetBase1, &targetBase2);
    PushText(MakeObjectLocationName(targetID1).data);
}

CGcsLineCombatResumePatrol::CGcsLineCombatResumePatrol(CSystemInfo* inSystem,
                                                       unsigned int inSpeaker,
                                                       unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06edd500.
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_2, "gcs_combat_resume_patrol");
}

CGcsLineCombatEngaging::CGcsLineCombatEngaging(CSystemInfo* inSystem, unsigned int inSpeaker,
                                               unsigned int inTarget)
    : CGcsLine(inSystem, inSpeaker, 0)
{
    // FUN_06edd6f0: the listener is 0, NOT the target -- SendComm goes to receiver 0 and the
    // client plays it as chatter on channel B (no talking head, HUD_Comm 004ce26c). InTarget
    // is read only for the target's ship. Role 0x4.
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_LEV_2))
        return;
    // The speaker's ship lookup is unused.
    m_System->FindShip(m_Speaker);
    CContentSpaceObj* const target = m_System->FindShip(inTarget);
    if (target == nullptr)
    {
        m_System = nullptr;
        return;
    }
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_4;
    m_TextIDs.reserve(4);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_engaging").data, "+", m_VoiceID).data);
    PushText(MakeShortFactionName(target).data);
    if (m_TextIDs.back() == 0)
    {
        m_System = nullptr;
        return;
    }
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, target, nullptr).data);
    if (m_TextIDs.back() == 0)
    {
        m_System = nullptr;
        return;
    }
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, target, "-").data);
    if (m_TextIDs.back() == 0)
        m_System = nullptr;
}

CGcsLineCombatNoEngaging::CGcsLineCombatNoEngaging(CSystemInfo* inSystem,
                                                   unsigned int inSpeaker,
                                                   unsigned int inListener, int reason)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06edda20: role 0x4.
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_LEV_2))
        return;
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_2;
    m_TextIDs.reserve(2);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_noengaging").data, "+", m_VoiceID).data);
    PushText(reason == 2 ? "gcs_combat_noengagereason_tootough_01-"
                         : "gcs_combat_noengagereason_toofar_01-");
}

CGcsLineCombatAskEngage::CGcsLineCombatAskEngage(CSystemInfo* inSystem, unsigned int inSpeaker,
                                                 unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06eddc10.
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_2, "gcs_combat_askengage");
}

CGcsLineCombatOrderEngage::CGcsLineCombatOrderEngage(CSystemInfo* inSystem,
                                                     unsigned int inSpeaker,
                                                     unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06edde00.
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_order_engage");
}

CGcsLineCombatOrderNoEngage::CGcsLineCombatOrderNoEngage(CSystemInfo* inSystem,
                                                         unsigned int inSpeaker,
                                                         unsigned int inListener, int reason)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06eddff0: FUN_06edda20 with "gcs_combat_order_noengage" and "-".
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_LEV_2))
        return;
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_2;
    m_TextIDs.reserve(2);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_order_noengage").data, "-",
                               m_VoiceID).data);
    PushText(reason == 2 ? "gcs_combat_noengagereason_tootough_01-"
                         : "gcs_combat_noengagereason_toofar_01-");
}

CGcsLineCombatEnemySighted::CGcsLineCombatEnemySighted(CSystemInfo* inSystem,
                                                       unsigned int inSpeaker,
                                                       unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ede1e0.
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_announce_enemysighted");
}

CGcsLineCombatAskForHelp::CGcsLineCombatAskForHelp(CSystemInfo* inSystem,
                                                   unsigned int inSpeaker,
                                                   unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ede3d0: role 0x4; the listener's ship is not null-tested.
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_LEV_2))
        return;
    CContentSpaceObj* const ship = m_System->FindShip(m_Listener);
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_4;
    m_TextIDs.reserve(4);
    // Retail calls GetFactionProps directly here; same outcome.
    PushText(MakeShortFactionName(ship).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, ship, nullptr).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, "-").data);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_askforhelp").data, "-", m_VoiceID).data);
}

CGcsLineCombatComingIn::CGcsLineCombatComingIn(CSystemInfo* inSystem, unsigned int inSpeaker,
                                               unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ede6c0: role 0x4; the ship is not null-tested.
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_LEV_2))
        return;
    CContentSpaceObj* const ship = m_System->FindShip(m_Speaker);
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_2;
    m_TextIDs.reserve(2);
    PushText(MakeVoiceLineName(MakeTString64("gcs_misc_ack").data, "-", m_VoiceID).data);
    PushText(MakeFormationVoiceLineName(ship, "gcs_combat_comingin", "-", m_VoiceID).data);
}

CGcsLineCombatOfferHelp::CGcsLineCombatOfferHelp(CSystemInfo* inSystem, unsigned int inSpeaker,
                                                 unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ede9b0: role 0x4; neither ship is null-tested.
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_LEV_2))
        return;
    CContentSpaceObj* const speakerShip = m_System->FindShip(m_Speaker);
    CContentSpaceObj* const listenerShip = m_System->FindShip(m_Listener);
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_9;
    m_TextIDs.reserve(9);
    PushText("gcs_misc_thisis+");
    PushText(MakeShortFactionName(speakerShip).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, speakerShip, nullptr).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, speakerShip, nullptr).data);
    PushText("gcs_misc_to");
    PushText(MakeShortFactionName(listenerShip).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, listenerShip, nullptr).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, listenerShip, "-").data);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_offerhelp").data, "-", m_VoiceID).data);
}

CGcsLineCombatRetreatTowards::CGcsLineCombatRetreatTowards(CSystemInfo* inSystem,
                                                           unsigned int inSpeaker,
                                                           unsigned int inListener, int reason)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ededd0: role 0xc004; the ship is not null-tested.
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_LEV_3))
        return;
    CContentSpaceObj* const ship = m_System->FindShip(m_Speaker);
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_4;
    m_TextIDs.reserve(4);
    PushText(MakeVoiceLineName(MakeTString64("gcs_misc_attentionallwingmen").data, "+",
                               m_VoiceID).data);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_order_retreattowards").data, "+",
                               m_VoiceID).data);
    // The guide's first target (slot +0x34), its place.
    unsigned int targetID1 = 0;
    unsigned int targetID2 = 0;
    CContentBase* targetBase1 = nullptr;
    CContentBase* targetBase2 = nullptr;
    GetShipGuide(ship)->GetTargets(&targetID1, &targetID2, &targetBase1, &targetBase2);
    PushText(MakeObjectLocationName(targetID1).data);
    PushText(MakeFleeReasonName(reason, m_VoiceID).data);
}

CGcsLineCombatAnnounceFlee::CGcsLineCombatAnnounceFlee(CSystemInfo* inSystem,
                                                       unsigned int inSpeaker,
                                                       unsigned int inListener, int reason)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06edf160: role 0x4.
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_LEV_2))
        return;
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_2;
    m_TextIDs.reserve(2);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_announce_flee").data, "-",
                               m_VoiceID).data);
    // FUN_06eec030 inlined.
    PushText(MakeFleeReasonName(reason, m_VoiceID).data);
}

CGcsLineCombatFriendlyFire::CGcsLineCombatFriendlyFire(CSystemInfo* inSystem,
                                                       unsigned int inSpeaker,
                                                       unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06edf3c0.
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_announce_ff");
}

CGcsLineCombatDrift::CGcsLineCombatDrift(CSystemInfo* inSystem, unsigned int inSpeaker,
                                         unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06edf5b0.
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_announce_combatdrift");
}

CGcsLineStationAllClear::CGcsLineStationAllClear(CSystemInfo* inSystem, unsigned int inSpeaker,
                                                 unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ee1830: role 0x800.
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_DOCK))
        return;
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_4;
    m_TextIDs.reserve(4);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_attentionallunits").data, "-",
                               m_VoiceID).data);
    PushText("gcs_misc_thisis+");
    PushText(MakeObjectLocationName(m_Speaker).data);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_announce_allclear").data, "-",
                               m_VoiceID).data);
}

CGcsLineStationEngage::CGcsLineStationEngage(CSystemInfo* inSystem, unsigned int inSpeaker,
                                             unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ee1b50: role 0x800.
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_DOCK))
        return;
    // An empty place ends the ctor with System kept and no text.
    FixedString<0x40> const place = MakeObjectLocationName(m_Speaker);
    if (place.length == 0)
        return;
    int const pick = (rand() * 2) / 32768;
    if (pick == 1)
    {
        m_PermutationIDs = IDS_COMM_ORDER_4;
        m_TextIDs.reserve(4);
        PushText(MakeVoiceLineName(MakeTString64("gcs_combat_attentionallunits").data, "-",
                                   m_VoiceID).data);
        PushText("gcs_misc_thisis+");
        PushText(place.data);
        PushText(MakeVoiceLineName(MakeTString64("gcs_combat_announce_engage").data, "-",
                                   m_VoiceID).data);
        return;
    }
    if (pick != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_1;
    m_TextIDs.reserve(1);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_manturrets").data, "-", m_VoiceID).data);
}

// ---------------------------------------------------------------------------------------
// Scan lines (CGcsScanConversation)
// ---------------------------------------------------------------------------------------

CGcsLineScanAnnounce::CGcsLineScanAnnounce(CSystemInfo* inSystem, unsigned int inSpeaker,
                                           unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ee5c20: role 0x8; neither ship is null-tested.
    if (!HasVoiceRoles(VOICE_ROLE_SCAN))
        return;
    CContentSpaceObj* const speakerShip = m_System->FindShip(m_Speaker);
    CContentSpaceObj* const listenerShip = m_System->FindShip(m_Listener);
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_11;
    m_TextIDs.reserve(11);
    PushText("gcs_misc_thisis+");
    PushText(MakeShortFactionName(speakerShip).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, speakerShip, nullptr).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, speakerShip, nullptr).data);
    PushText("gcs_misc_to");
    PushText(MakeShortFactionName(listenerShip).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, listenerShip, nullptr).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, listenerShip, nullptr).data);
    PushText("gcs_misc_dash");
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_ROLLED_NUMBER, listenerShip, nullptr).data);
    PushText(MakeVoiceLineName(MakeTString64("gcs_scan_announce").data, "-", m_VoiceID).data);
}

CGcsLineScanNothingFound::CGcsLineScanNothingFound(CSystemInfo* inSystem,
                                                   unsigned int inSpeaker,
                                                   unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ee6090.
    BuildSingleVoiceLine(VOICE_ROLE_SCAN, "gcs_scan_nothingfound");
}

CGcsLineScanOrderDrop::CGcsLineScanOrderDrop(CSystemInfo* inSystem, unsigned int inSpeaker,
                                             unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ee6280.
    BuildSingleVoiceLine(VOICE_ROLE_SCAN, "gcs_scan_orderdrop");
}

CGcsLineScanRefuse::CGcsLineScanRefuse(CSystemInfo* inSystem, unsigned int inSpeaker,
                                       unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ee6470.
    BuildSingleVoiceLine(VOICE_ROLE_SCAN, "gcs_scan_refuse");
}

CGcsLineScanComply::CGcsLineScanComply(CSystemInfo* inSystem, unsigned int inSpeaker,
                                       unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ee6660.
    BuildSingleVoiceLine(VOICE_ROLE_SCAN, "gcs_scan_comply");
}

CGcsLineScanAngry::CGcsLineScanAngry(CSystemInfo* inSystem, unsigned int inSpeaker,
                                     unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ee6850.
    BuildSingleVoiceLine(VOICE_ROLE_SCAN, "gcs_scan_angry");
}

CGcsLineScanHappy::CGcsLineScanHappy(CSystemInfo* inSystem, unsigned int inSpeaker,
                                     unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ee6a40.
    BuildSingleVoiceLine(VOICE_ROLE_SCAN, "gcs_scan_happy");
}

CGcsLineScanLootDestroyed::CGcsLineScanLootDestroyed(CSystemInfo* inSystem,
                                                     unsigned int inSpeaker,
                                                     unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ee6c30.
    BuildSingleVoiceLine(VOICE_ROLE_SCAN, "gcs_scan_lootdestroyed");
}

// ---------------------------------------------------------------------------------------
// Fidget lines (CGcsFidgetConversation)
// ---------------------------------------------------------------------------------------

CGcsLineFidgetTradeRumor::CGcsLineFidgetTradeRumor(CSystemInfo* inSystem, unsigned int inSpeaker,
                                                   unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06edf950.
    BuildSingleVoiceLine(VOICE_ROLE_FIDGET, "gcs_fidget_traderumor");
}

CGcsLineFidgetTradeIHear::CGcsLineFidgetTradeIHear(CSystemInfo* inSystem, unsigned int inSpeaker,
                                                   unsigned int inListener, unsigned int good)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06edfb40: role 0x400.
    if (!HasVoiceRoles(VOICE_ROLE_FIDGET))
        return;
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_3;
    m_TextIDs.reserve(3);
    PushText(MakeVoiceLineName(MakeTString64("gcs_fidget_trade_ihear").data, "+", m_VoiceID).data);
    // The prefix status is ignored.
    FixedString<0x40> goodPrefix;
    goodPrefix.length = 0;
    goodPrefix.data[0] = '\0';
    pub::TranslateGoodToMsgIDPrefix(good, goodPrefix);
    PushText(goodPrefix.data);
    PushText(MakeVoiceLineName(MakeTString64("gcs_fidget_talkcargo").data, "-", m_VoiceID).data);
}

CGcsLineFidgetTradeSimple::CGcsLineFidgetTradeSimple(CSystemInfo* inSystem,
                                                     unsigned int inSpeaker,
                                                     unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06edfde0.
    BuildSingleVoiceLine(VOICE_ROLE_FIDGET, "gcs_fidget_trade_simple");
}

CGcsLineFidgetStatusQuery::CGcsLineFidgetStatusQuery(CSystemInfo* inSystem,
                                                     unsigned int inSpeaker,
                                                     unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06edffd0: role 0x400; the ship is not null-tested.
    if (!HasVoiceRoles(VOICE_ROLE_FIDGET))
        return;
    CContentSpaceObj* const ship = m_System->FindShip(m_Speaker);
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_8;
    m_TextIDs.reserve(8);
    PushText(MakeVoiceLineName(MakeTString64("gcs_misc_attentionallwingmen").data, "+", m_VoiceID)
                 .data);
    PushText("gcs_misc_thisis+");
    PushText(MakeShortFactionName(ship).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, ship, nullptr).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, nullptr).data);
    PushText("gcs_misc_dash");
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_ROLLED_NUMBER, ship, nullptr).data);
    PushText(MakeVoiceLineName(MakeTString64("gcs_fidget_whatstatus").data, "-", m_VoiceID).data);
}

CGcsLineFidgetStatusReport::CGcsLineFidgetStatusReport(CSystemInfo* inSystem,
                                                       unsigned int inSpeaker,
                                                       unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ee0390: role 0x400; the ship is not null-tested.
    if (!HasVoiceRoles(VOICE_ROLE_FIDGET))
        return;
    CContentSpaceObj* const ship = m_System->FindShip(m_Speaker);
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_6;
    m_TextIDs.reserve(6);
    PushText("gcs_misc_thisis+");
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, ship, nullptr).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, nullptr).data);
    PushText("gcs_misc_dash");
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_ROLLED_NUMBER, ship, nullptr).data);
    // The health (status not tested; GetRelativeHealth writes 0 first, so a failure gives 0).
    float health = 0.0f;
    pub::SpaceObj::GetRelativeHealth(ship->m_SpaceObjID, health);
    // Double DAT_06fb7120 (0.3) / DAT_06fb70f0 (0.75) / DAT_06fb70c0 (1.0); unordered falls
    // through to "none".
    char const* name = "gcs_fidget_saystatus_damagenone";
    if ((double)health < 0.3)
        name = "gcs_fidget_saystatus_damagelarge";
    else if ((double)health < 0.75)
        name = "gcs_fidget_saystatus_damagemedium";
    else if ((double)health < 1.0)
        name = "gcs_fidget_saystatus_damagesmall";
    PushText(MakeVoiceLineName(name, "-", m_VoiceID).data);
}

CGcsLineFidgetPatrolRumor::CGcsLineFidgetPatrolRumor(CSystemInfo* inSystem,
                                                     unsigned int inSpeaker,
                                                     unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ee06d0.
    BuildSingleVoiceLine(VOICE_ROLE_FIDGET, "gcs_fidget_patrolrumor");
}

CGcsLineFidgetPatrolSimple::CGcsLineFidgetPatrolSimple(CSystemInfo* inSystem,
                                                       unsigned int inSpeaker,
                                                       unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ee08c0.
    BuildSingleVoiceLine(VOICE_ROLE_FIDGET, "gcs_fidget_patrolsimple");
}

CGcsLineFidgetWaypointQuery::CGcsLineFidgetWaypointQuery(CSystemInfo* inSystem,
                                                         unsigned int inSpeaker,
                                                         unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ee0ab0: role 0x400. Retail looks the ship up (not null-tested) between GetVoiceID
    // and the voice record; both are plain lookups, so the port asks after the voice test.
    if (!HasVoiceRoles(VOICE_ROLE_FIDGET))
        return;
    CContentSpaceObj* const ship = m_System->FindShip(m_Speaker);
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_7;
    m_TextIDs.reserve(7);
    PushText("gcs_misc_thisis+");
    PushText(MakeShortFactionName(ship).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, ship, nullptr).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, nullptr).data);
    PushText("gcs_misc_dash");
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_ROLLED_NUMBER, ship, nullptr).data);
    PushText(MakeVoiceLineName(MakeTString64("gcs_fidget_patrol_wpremainquery").data, "-",
                               m_VoiceID)
                 .data);
}

CGcsLineFidgetPatrolStatus::CGcsLineFidgetPatrolStatus(CSystemInfo* inSystem,
                                                       unsigned int inSpeaker,
                                                       unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // FUN_06ee0e10: role 0x400; the ship lookup is moved after the voice test as in
    // FUN_06ee0ab0. Slot +0x4c is LAB_06f0b2d0.
    if (!HasVoiceRoles(VOICE_ROLE_FIDGET))
        return;
    CContentSpaceObj* const ship = m_System->FindShip(m_Speaker);
    int const pointsToGo = static_cast<CPatrolGuide*>(GetShipGuide(ship))->GetPathPointsToGo();
    if (pointsToGo == 0)
    {
        // No rand() test on this branch.
        m_PermutationIDs = IDS_COMM_ORDER_1;
        m_TextIDs.reserve(1);
        PushText(MakeFormationVoiceLineName(ship, "gcs_patrol_finished", "-", m_VoiceID).data);
        return;
    }
    if (rand() / 32768 != 0)
        return;
    m_PermutationIDs = IDS_COMM_ORDER_3;
    m_TextIDs.reserve(3);
    PushText(pointsToGo == 1 ? "gcs_patrol_wehaveonly+" : "gcs_patrol_wehave+");
    FixedString<0x40> number;
    number.length = 0;
    number.data[0] = '\0';
    FormatTString64(&number, "gcs_misc_number_%d%s", pointsToGo, "");
    PushText(number.data);
    PushText(pointsToGo == 1 ? "gcs_patrol_morewptogo-" : "gcs_patrol_morewpstogo-");
}

// =======================================================================================
// Conversations
// =======================================================================================

CGcsConversation::~CGcsConversation()
{
    // FUN_06ee2b70.
    while (!m_Lines.empty())
    {
        if (m_Lines.front() != nullptr)
            delete m_Lines.front();
        m_Lines.erase(m_Lines.begin());
    }
}

void CGcsConversation::Start()
{
    // LAB_06ee1f40.
    if (!m_Lines.empty())
        m_Lines.front()->Play();
}

bool CGcsConversation::OnMessage(unsigned int const* parms)
{
    // FUN_06ee1f60.
    for (std::vector<CGcsLine*>::iterator it = m_Lines.begin(); it != m_Lines.end(); ++it)
    {
        if (!(*it)->IsDone(parms))
            continue;
        if (*it != nullptr)
            delete *it;
        it = m_Lines.erase(it);
        if (it != m_Lines.end() && (*it)->CanPlay())
        {
            (*it)->Play();
            return true;
        }
        m_Finished = true;
        return true;
    }
    return false;
}

bool CGcsConversation::IsFinished()
{
    // LAB_06ed6da0.
    return m_Finished;
}

bool CGcsConversation::AddLine(CGcsLine* line)
{
    // The inline step of the conversation ctors (e.g. 06ee89a5).
    if (line->CanPlay())
    {
        m_Lines.insert(m_Lines.end(), 1, line);
        return true;
    }
    if (line != nullptr)
        delete line;
    return false;
}

// ---------------------------------------------------------------------------------------
// Conversation classes
// ---------------------------------------------------------------------------------------

CGcsLaunchConversation::CGcsLaunchConversation(CGcsLaunchEvent const* event)
    : m_System(event->m_System)
    , m_Speaker(event->m_Speaker)
    , m_Listener(event->m_Listener)
    , m_DockIndex(event->m_DockIndex)
    , m_TerminalType(event->m_TerminalType)
{
    // FUN_06ee8880.
    m_Lines.reserve(2);
    if (!AddLine(new CGcsLineLaunchClearance(m_System, m_Speaker, m_Listener, m_TerminalType)))
    {
        m_System = nullptr;
        return;
    }
    if (FindContentPlayerStateByShip(&m_Listener) != nullptr)
        return;
    if (!AddLine(new CGcsLineAck(m_System, m_Listener, m_Speaker)))
        m_System = nullptr;
}

bool CGcsLaunchConversation::IsValid()
{
    // LAB_06ee8870.
    return m_System != nullptr;
}

CGcsPlayerHailConversation::CGcsPlayerHailConversation(CGcsPlayerObjectEvent const* event)
    : m_System(event->m_System)
    , m_Player(event->m_Player)
    , m_Object(event->m_Object)
{
    // FUN_06ee4cd0.
    m_Lines.reserve(2);

    // The leader is not null-tested.
    CContentShipBase* leader = static_cast<CContentShipBase*>(m_Object);
    if (leader->m_FormationID != NO_FORMATION_ID)
        leader = FindFormationLeader(leader->m_FormationID);

    // DAT_06fb6214 (-0.6f): below, or unordered, -> no line.
    int leaderRep = leader->m_ReputationHandle->GetReputation();
    int playerRep = m_Player->GetReputation();
    float attitude = 0.0f;
    pub::Reputation::GetAttitude(leaderRep, playerRep, attitude);
    if (!(attitude >= -0.6f))
        return;
    CContentNpcShip* const ship = static_cast<CContentNpcShip*>(leader);
    if (!ship->IsSpacePopShip())
        return;

    // The blow-off paths read the player's ship id directly; the identify path goes through
    // FUN_06f481e0 (GetShipID).
    CGcsLine* line = nullptr;
    if (leader->IsInCombat())
    {
        line = new CGcsLinePlayerHailCombatBlowOff(m_System, leader->m_SpaceObjID,
                                                   m_Player->m_ShipObject->m_SpaceObjID);
    }
    else
    {
        // The same player again within DAT_06fce370 (15.0) s of its last hail.
        bool blowOff = false;
        if (m_Player == ship->m_LastHailPlayer)
        {
            double const now = GetContentGameTime();
            double const lastHail = ship->m_LastHailTime;
            blowOff = GetContentTimeDistance(&lastHail, &now) < 15.0;
        }
        ship->SetLastHailPlayer(m_Player);
        if (blowOff)
        {
            line = new CGcsLinePlayerHailBlowOff(m_System, leader->m_SpaceObjID,
                                                 m_Player->m_ShipObject->m_SpaceObjID);
        }
        else
        {
            if (!AddLine(new CGcsLinePlayerHailIdentify(m_System, leader->m_SpaceObjID,
                                                        m_Player->GetShipID())))
            {
                m_System = nullptr;
                return;
            }

            unsigned int const playerShip = m_Player->m_ShipObject->m_SpaceObjID;
            switch (ship->GetGuideType())
            {
            case GUIDE_TYPE_TRADE:
            {
                // Trade home, then what it trades; failing that (deleted, System kept) where
                // it is going.
                if (!AddLine(new CGcsLineTradeIDHome(m_System, leader->m_SpaceObjID, playerShip)))
                {
                    m_System = nullptr;
                    return;
                }
                CGcsLine* const status =
                    new CGcsLineTradeStatus(m_System, leader->m_SpaceObjID, playerShip);
                if (status->CanPlay())
                {
                    m_Lines.insert(m_Lines.end(), 1, status);
                    return;
                }
                delete status;
                line = new CGcsLineGoingTo(m_System, leader->m_SpaceObjID, playerShip);
                break;
            }
            case GUIDE_TYPE_PATROL_PATH:
                if (!AddLine(new CGcsLinePatrolIDHome(m_System, leader->m_SpaceObjID, playerShip)) ||
                    !AddLine(new CGcsLineGoingTo(m_System, leader->m_SpaceObjID, playerShip)))
                {
                    m_System = nullptr;
                    return;
                }
                line = new CGcsLinePatrolStatus(m_System, leader->m_SpaceObjID, playerShip);
                break;
            case GUIDE_TYPE_WANDER:
                // Wander: home only.
                line = new CGcsLinePatrolIDHome(m_System, leader->m_SpaceObjID, playerShip);
                break;
            default:
                return;
            }
        }
    }

    if (!AddLine(line))
        m_System = nullptr;
}

bool CGcsPlayerHailConversation::IsValid()
{
    // LAB_06ee8870.
    return m_System != nullptr;
}

namespace
{
    // The inline "formation has wingmen" test of the combat cases (e.g. 06ee3078).
    bool HasFormationMembers(CContentShipBase* ship)
    {
        std::vector<CContentShipBase*> members;
        CollectFormationMembers(&members, ship->m_FormationID);
        return members.size() > 1;
    }

    // The inline wingman test (e.g. 06ee30d6); m_FormationSlot is +0x14c.
    bool IsFormationWingman(CContentShipBase* ship)
    {
        return ship->m_FormationSlot != 0 && ship->m_FormationID != NO_FORMATION_ID;
    }
}

CGcsCombatConversation::CGcsCombatConversation(CGcsCombatEvent const* event)
    : m_System(event->m_System)
{
    // FUN_06ee2c20 (no room reserved). Any type outside 6..0x10 adds nothing.
    unsigned int const objectA = event->m_ObjectA;
    unsigned int const objectB = event->m_ObjectB;
    switch (event->GetType())
    {
    case GCS_EVENT_DAMAGED:
    {
        // Both types, 0 when GetType fails (B first).
        float const health = static_cast<CGcsCombatDamageEvent const*>(event)->m_Health;
        unsigned int typeB = 0;
        if (pub::SpaceObj::GetType(objectB, typeB) != 0)
            typeB = 0;
        unsigned int typeA = 0;
        if (pub::SpaceObj::GetType(objectA, typeA) != 0)
            typeA = 0;
        CGcsLine* line = nullptr;
        if ((typeA & OBJ_SHIP_MASK) != 0)
        {
            // A ship hit a ship: the rand pick decides who speaks.
            if ((typeB & OBJ_SHIP_MASK) == 0)
                return;
            if ((rand() * 2) / 32768 != 0)
                line = new CGcsLineCombatInflictingDamage(m_System, objectA, 0, health);
            else
                line = new CGcsLineCombatTakingDamage(m_System, objectB, 0, health);
        }
        else
        {
            // The attacker is no ship: type & 0xfdff and a ship victim.
            if ((typeA & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0)
                return;
            if ((typeB & OBJ_SHIP_MASK) == 0)
                return;
            line = new CGcsLineCombatTakingDamage(m_System, objectB, 0, health);
        }
        AddLineOrClear(line);
        return;
    }
    case GCS_EVENT_KILLED:
    {
        // The killer's and the victim's ships.
        CContentSpaceObj* const shipA = m_System->FindShip(objectA);
        CContentSpaceObj* const shipB = m_System->FindShip(objectB);
        bool brag = false;
        if (shipB == nullptr)
        {
            if (shipA == nullptr)
            {
                m_System = nullptr;
                return;
            }
            brag = true;
        }
        else if (shipA != nullptr)
        {
            int const pick = (rand() * 2) / 32768;
            if (pick == 1)
            {
                brag = true;
            }
            else if (pick != 0)
            {
                m_System = nullptr;
                return;
            }
        }
        CGcsLine* line = nullptr;
        if (brag)
        {
            line = new CGcsLineCombatBrag(m_System, objectA, 0);
        }
        else if ((rand() * 2) / 32768 != 0)
        {
            line = new CGcsLineCombatScream(m_System, objectB, 0);
        }
        else
        {
            // The victim's formation leader (FUN_06f57640) mourns it; the victim leading
            // screams itself.
            CContentShipBase* const leader =
                static_cast<CContentShipBase*>(shipB)->GetFormationLeader();
            if (leader->m_SpaceObjID == objectB)
                line = new CGcsLineCombatScream(m_System, objectB, 0);
            else
                line = new CGcsLineCombatDeathSympathy(m_System, leader->m_SpaceObjID, objectB);
        }
        AddLineOrClear(line);
        return;
    }
    case GCS_EVENT_IN_SIGHTS:
    {
        // Who is in whose sights.
        CContentSpaceObj* const objA = m_System->FindSpaceObj(objectA);
        CContentSpaceObj* const objB = m_System->FindSpaceObj(objectB);
        CGcsLine* line = nullptr;
        if (objA == nullptr)
            line = new CGcsLineCombatInSights(m_System, objectB, 0);
        else if (objB == nullptr)
            line = new CGcsLineCombatHasInSights(m_System, objectA, 0);
        else if ((rand() * 2) / 32768 != 0)
            line = new CGcsLineCombatHasInSights(m_System, objectA, 0);
        else
            line = new CGcsLineCombatInSights(m_System, objectB, 0);
        AddLineOrClear(line);
        return;
    }
    case GCS_EVENT_ENGAGE:
    {
        // A ship engages ObjectB.
        CContentSpaceObj* const object = m_System->FindSpaceObj(objectA);
        if (object == nullptr)
        {
            // No such object here (a station): its place name must not be empty.
            if (MakeObjectLocationName(objectA).length == 0)
            {
                m_System = nullptr;
                return;
            }
            AddLineOrClear(new CGcsLineStationEngage(m_System, objectA, 0));
            return;
        }
        CContentShipBase* const ship = static_cast<CContentShipBase*>(object);
        // A lone ship says nothing.
        if (!HasFormationMembers(ship))
            return;
        if (IsFormationWingman(ship))
        {
            // A wingman engages unless its leader's id is a multiple of 5.
            if (ship->GetFormationLeader()->m_SpaceObjID % 5 == 0)
                return;
            AddLineOrClear(new CGcsLineCombatEngaging(m_System, ship->m_SpaceObjID, objectB));
            return;
        }
        if (ship->m_SpaceObjID % 5 != 0)
        {
            AddLineOrClear(new CGcsLineCombatEngaging(m_System, ship->m_SpaceObjID, objectB));
            return;
        }
        // The leader announces the enemy (or a wingman asks to engage), then the order.
        if (!AddEnemySightedLine(ship))
            return;
        if (!AddLineOrClear(new CGcsLineCombatOrderEngage(m_System, ship->m_SpaceObjID, 0)))
            return;
        // On the rand pick the wingmen acknowledge.
        if ((rand() * 2) / 32768 == 0)
            return;
        AddFormationAcks(ship);
        return;
    }
    case GCS_EVENT_COMBAT_OVER:
    {
        // The fight is over.
        CContentSpaceObj* const object = m_System->FindSpaceObj(objectA);
        if (object == nullptr)
        {
            // A station: its place name must not be empty.
            if (MakeObjectLocationName(objectA).length == 0)
            {
                m_System = nullptr;
                return;
            }
            AddLineOrClear(new CGcsLineStationAllClear(m_System, objectA, 0));
            return;
        }
        CContentShipBase* const ship = static_cast<CContentShipBase*>(object);
        if (!HasFormationMembers(ship))
        {
            AddLineOrClear(new CGcsLineCombatAllClear(m_System, ship->m_SpaceObjID, 0));
            return;
        }
        if (IsFormationWingman(ship))
        {
            // Unless the leader's id is a multiple of 5, reason 3 rejoins the formation, any
            // other announces all clear.
            if (ship->GetFormationLeader()->m_SpaceObjID % 5 == 0)
                return;
            int const reason = static_cast<CGcsCombatOverEvent const*>(event)->m_Reason;
            if (reason == 3)
                AddLineOrClear(new CGcsLineCombatRejoiningForm(m_System, ship->m_SpaceObjID, 0));
            else
                AddLineOrClear(new CGcsLineCombatAllClear(m_System, ship->m_SpaceObjID, 0));
            return;
        }
        if (!static_cast<CContentNpcShip*>(object)->IsSpacePopShip() ||
            ship->m_SpaceObjID % 5 != 0)
        {
            AddLineOrClear(new CGcsLineCombatAllClear(m_System, ship->m_SpaceObjID, 0));
            return;
        }
        if (!AddLineOrClear(new CGcsLineCombatOrderDisengage(m_System, ship->m_SpaceObjID, 0)))
            return;
        // Guide type 2 resumes trade, 3 and 4 patrol, the rest nothing.
        int const guideType = static_cast<CContentNpcShip*>(object)->GetGuideType();
        if (guideType == GUIDE_TYPE_TRADE)
        {
            if (!AddLineOrClear(new CGcsLineCombatResumeTrade(m_System, ship->m_SpaceObjID, 0)))
                return;
        }
        else if (guideType > GUIDE_TYPE_TRADE && guideType <= GUIDE_TYPE_WANDER)
        {
            if (!AddLineOrClear(new CGcsLineCombatResumePatrol(m_System, ship->m_SpaceObjID, 0)))
                return;
        }
        if ((rand() * 2) / 32768 == 0)
            return;
        AddFormationAcks(ship);
        return;
    }
    case GCS_EVENT_NO_ENGAGE:
    {
        // A ship does not engage.
        CContentSpaceObj* const object = m_System->FindSpaceObj(objectA);
        if (object == nullptr)
            return;
        CContentShipBase* const ship = static_cast<CContentShipBase*>(object);
        if (!HasFormationMembers(ship))
            return;
        int const reason = static_cast<CGcsCombatNoEngageEvent const*>(event)->m_Reason;
        bool orders = false;
        if (IsFormationWingman(ship))
        {
            if (ship->GetFormationLeader()->m_SpaceObjID % 5 == 0)
                return;
        }
        else
        {
            orders = ship->m_SpaceObjID % 5 == 0;
        }
        if (!orders)
        {
            // The enemy, then why not.
            if (!AddLineOrClear(new CGcsLineCombatEnemySighted(m_System, ship->m_SpaceObjID, 0)))
                return;
            AddLineOrClear(new CGcsLineCombatNoEngaging(m_System, ship->m_SpaceObjID, 0, reason));
            return;
        }
        if (!AddEnemySightedLine(ship))
            return;
        if (!AddLineOrClear(
                new CGcsLineCombatOrderNoEngage(m_System, ship->m_SpaceObjID, 0, reason)))
        {
            return;
        }
        if ((rand() * 2) / 32768 == 0)
            return;
        AddFormationAcks(ship);
        return;
    }
    case GCS_EVENT_HELP:
    {
        // Two NPC ships, A no wingman.
        CContentSpaceObj* const objA = m_System->FindSpaceObj(objectA);
        if (objA == nullptr || !static_cast<CContentShipBase*>(objA)->IsNpcShip())
            return;
        if (IsFormationWingman(static_cast<CContentShipBase*>(objA)))
            return;
        CContentSpaceObj* const objB = m_System->FindSpaceObj(objectB);
        if (objB == nullptr || !static_cast<CContentShipBase*>(objB)->IsNpcShip())
            return;
        if ((rand() * 2) / 32768 != 0)
        {
            // A offers B its help.
            AddLineOrClear(new CGcsLineCombatOfferHelp(m_System, objectA, objectB));
            return;
        }
        // B asks A for help, A comes in.
        if (!AddLineOrClear(new CGcsLineCombatAskForHelp(m_System, objectB, objectA)))
            return;
        AddLineOrClear(new CGcsLineCombatComingIn(m_System, objectA, objectB));
        return;
    }
    case GCS_EVENT_DRIFT:
        AddLineOrClear(new CGcsLineCombatDrift(m_System, objectA, 0));
        return;
    case GCS_EVENT_FLEE:
    {
        // A ship flees (the object is not null-tested).
        CContentShipBase* const ship =
            static_cast<CContentShipBase*>(m_System->FindSpaceObj(objectA));
        int const reason = static_cast<CGcsCombatFleeEvent const*>(event)->m_Reason;
        // Alone it announces its flight (id through FUN_06ee4cc0).
        if (!HasFormationMembers(ship))
        {
            AddLineOrClear(new CGcsLineCombatAnnounceFlee(m_System, ship->m_SpaceObjID, 0, reason));
            return;
        }
        if (IsFormationWingman(ship))
        {
            if (IsSpaceObjIDMultipleOf5(ship->GetFormationLeader()))
                return;
            AddLineOrClear(new CGcsLineCombatAnnounceFlee(m_System, ship->m_SpaceObjID, 0, reason));
            return;
        }
        if (!static_cast<CContentNpcShip*>(ship)->IsSpacePopShip() ||
            ship->m_SpaceObjID % 5 != 0)
        {
            AddLineOrClear(new CGcsLineCombatAnnounceFlee(m_System, ship->m_SpaceObjID, 0, reason));
            return;
        }
        // The leader orders the retreat.
        if (!AddLineOrClear(
                new CGcsLineCombatRetreatTowards(m_System, ship->m_SpaceObjID, 0, reason)))
        {
            return;
        }
        if ((rand() * 2) / 32768 == 0)
            return;
        AddFormationAcks(ship);
        return;
    }
    case GCS_EVENT_FRIENDLY_FIRE:
        // Friendly fire: B speaks to A.
        if (m_System->FindSpaceObj(objectB) == nullptr)
            return;
        AddLineOrClear(new CGcsLineCombatFriendlyFire(m_System, objectB, objectA));
        return;
    case GCS_EVENT_LEADER_CHANGED:
        AddLineOrClear(new CGcsLineCombatTakingLead(m_System, objectA, 0));
        return;
    default:
        return;
    }
}

bool CGcsCombatConversation::IsValid()
{
    // LAB_06ee8870.
    return m_System != nullptr;
}

bool CGcsCombatConversation::AddLineOrClear(CGcsLine* line)
{
    if (line->CanPlay())
    {
        m_Lines.insert(m_Lines.end(), 1, line);
        return true;
    }
    if (line != nullptr)
        delete line;
    m_System = nullptr;
    return false;
}

void CGcsCombatConversation::AddFormationAcks(CContentShipBase* ship)
{
    // E.g. 06ee338c: the formation is collected again; members from the second on.
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, ship->m_FormationID);
    for (std::size_t index = 1; index < members.size(); ++index)
    {
        unsigned int memberID = members[index]->m_SpaceObjID;
        if (FindContentPlayerStateByShip(&memberID) != nullptr)
            continue;
        if (!AddLineOrClear(new CGcsLineAck(m_System, members[index]->m_SpaceObjID,
                                            ship->m_SpaceObjID)))
        {
            return;
        }
    }
}

bool CGcsCombatConversation::AddEnemySightedLine(CContentShipBase* ship)
{
    // E.g. 06ee3103 (case 9) / 06ee3763 (case 0xb).
    if ((rand() * 2) / 32768 == 0)
    {
        return AddLineOrClear(new CGcsLineCombatEnemySighted(m_System, ship->m_SpaceObjID, 0));
    }
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, ship->m_FormationID);
    CContentShipBase* asker = nullptr;
    for (std::size_t index = 1; index < members.size() && asker == nullptr; ++index)
    {
        unsigned int memberID = members[index]->m_SpaceObjID;
        if (FindContentPlayerStateByShip(&memberID) == nullptr)
            asker = members[index];
    }
    CGcsLine* line = nullptr;
    if (asker != nullptr)
        line = new CGcsLineCombatAskEngage(m_System, asker->m_SpaceObjID, 0);
    else
        line = new CGcsLineCombatEnemySighted(m_System, ship->m_SpaceObjID, 0);
    return AddLineOrClear(line);
}

CGcsScanConversation::CGcsScanConversation(CGcsScanEvent const* event)
    : m_System(event->m_System)
    , m_Speaker(event->m_Speaker)
    , m_Listener(event->m_Listener)
{
    // FUN_06ee55f0.
    m_Lines.reserve(2);
    CGcsLine* line = nullptr;
    switch (event->GetType())
    {
    case GCS_EVENT_SCAN_ANNOUNCE:
        line = new CGcsLineScanAnnounce(m_System, m_Speaker, m_Listener);
        break;
    case GCS_EVENT_SCAN_NOTHING_FOUND:
        line = new CGcsLineScanNothingFound(m_System, m_Speaker, m_Listener);
        break;
    case GCS_EVENT_SCAN_CONTRABAND:
        line = new CGcsLineScanOrderDrop(m_System, m_Speaker, m_Listener);
        break;
    case GCS_EVENT_SCAN_JETTISONED:
    {
        // A player's ship gets the happy line only.
        if (FindContentPlayerStateByShip(&m_Listener) != nullptr)
        {
            line = new CGcsLineScanHappy(m_System, m_Speaker, m_Listener);
            break;
        }
        // The scanned NPC complies (speaker and listener swapped); a line that cannot play
        // goes to the tail, which deletes it.
        line = new CGcsLineScanComply(m_System, m_Listener, m_Speaker);
        if (!line->CanPlay())
            break;
        m_Lines.insert(m_Lines.end(), 1, line);
        line = new CGcsLineScanHappy(m_System, m_Speaker, m_Listener);
        break;
    }
    case GCS_EVENT_SCAN_RESPONSE:
        // Only a scanned NPC refuses (speaker and listener swapped); a player one reaches the
        // tail with no line.
        if (FindContentPlayerStateByShip(&m_Listener) != nullptr)
            break;
        line = new CGcsLineScanRefuse(m_System, m_Listener, m_Speaker);
        break;
    case GCS_EVENT_SCAN_HOSTILE:
        line = new CGcsLineScanAngry(m_System, m_Speaker, m_Listener);
        break;
    case GCS_EVENT_SCAN_LOOT_TAKEN:
        // The listener argument is the loot taker.
        line = new CGcsLineScanLootDestroyed(m_System, m_Speaker, event->m_LootTakerID);
        break;
    default:
        // Type 0x17 and anything outside 0x11..0x18.
        break;
    }

    // Retail (06ee5a61) calls CanPlay through the null line for 0x17 and for 0x15 with a player
    // listener (the scan worker never sends either); the port treats a missing line like one
    // that cannot play.
    if (line != nullptr && line->CanPlay())
    {
        m_Lines.insert(m_Lines.end(), 1, line);
        return;
    }
    if (line != nullptr)
        delete line;
    m_System = nullptr;
}

bool CGcsScanConversation::IsValid()
{
    // LAB_06ee8870.
    return m_System != nullptr;
}

namespace
{
    // FUN_06f66440 (cdecl; only caller FUN_06ee7b00): FUN_06f66220 without the player walk --
    // every m_SystemInfo's space objects (+0xdc) whose formation (+0x154) matches, sorted by the
    // formation slot +0x14c (signed) with the VC6 std::sort (ContentSort).
    void CollectSystemFormationMembers(std::vector<CContentShipBase*>* out,
                                       unsigned int formationID)
    {
        if (formationID == NO_FORMATION_ID)
            return;

        std::map<unsigned int, CSystemInfo>* systems = GetSystemInfos();
        for (std::map<unsigned int, CSystemInfo>::iterator systemIt = systems->begin();
             systemIt != systems->end(); ++systemIt)
        {
            std::list<CContentSpaceObj*>& objects = systemIt->second.m_SpaceObjs;
            for (std::list<CContentSpaceObj*>::iterator objIt = objects.begin();
                 objIt != objects.end(); ++objIt)
            {
                CContentShipBase* const member = static_cast<CContentShipBase*>(*objIt);
                if (member->m_FormationID == formationID)
                    out->insert(out->end(), 1, member);
            }
        }

        ContentSort(out->data(), out->data() + out->size(),
                    [](CContentShipBase* a, CContentShipBase* b)
                    {
                        return (int)a->m_FormationSlot < (int)b->m_FormationSlot;
                    });
    }
}

CGcsFidgetConversation::CGcsFidgetConversation(CGcsFidgetEvent const* event)
    : m_System(event->m_System)
    , m_Ship(event->m_Ship)
    , m_Kind(event->m_Kind)
{
    // FUN_06ee7b00.
    m_Lines.reserve(1);

    // The guide is not null-tested; retail calls its type getter (slot +0x28) again for every
    // comparison. Any type but 2, 3, 4 queues nothing.
    int const guideType = GetShipGuide(m_Ship)->GetType();
    unsigned int const shipID = m_Ship->m_SpaceObjID;
    CGcsLine* line = nullptr;
    if (guideType == GUIDE_TYPE_TRADE)
    {
        // Trade.
        switch (m_Kind)
        {
        case GCS_FIDGET_SIMPLE:
        {
            unsigned int const good = static_cast<CTradeGuide*>(GetShipGuide(m_Ship))->GetTradeGood();
            if (good != 0 && (rand() * 2) / 32768 == 0)
                line = new CGcsLineFidgetTradeIHear(m_System, shipID, 0, good);
            else
                line = new CGcsLineFidgetTradeSimple(m_System, shipID, 0);
            break;
        }
        case GCS_FIDGET_FORMATION_STATUS:
        {
            // The members are freed after the line is appended or deleted.
            std::vector<CContentShipBase*> members;
            CollectSystemFormationMembers(&members,
                                          static_cast<CContentShipBase*>(m_Ship)->m_FormationID);
            if (members.size() > 1)
            {
                AddStatusQuery(members);
                return;
            }
            if (!AddLine(new CGcsLineFidgetTradeSimple(m_System, shipID, 0)))
                m_System = nullptr;
            return;
        }
        case GCS_FIDGET_RUMOR:
            line = new CGcsLineFidgetTradeRumor(m_System, shipID, 0);
            break;
        default:
            return;
        }
    }
    else if (guideType == GUIDE_TYPE_PATROL_PATH)
    {
        // Patrol.
        switch (m_Kind)
        {
        case GCS_FIDGET_SIMPLE:
            line = new CGcsLineFidgetPatrolSimple(m_System, shipID, 0);
            break;
        case GCS_FIDGET_FORMATION_STATUS:
        {
            std::vector<CContentShipBase*> members;
            CollectSystemFormationMembers(&members,
                                          static_cast<CContentShipBase*>(m_Ship)->m_FormationID);
            if (members.size() <= 1)
            {
                if (!AddLine(new CGcsLineFidgetPatrolSimple(m_System, shipID, 0)))
                    m_System = nullptr;
                return;
            }
            if ((rand() * 2) / 32768 != 0)
            {
                AddStatusQuery(members);
                return;
            }
            // The second member asks how many waypoints are left, the leader answers it.
            unsigned int const wingmanID = members[1]->m_SpaceObjID;
            if (!AddLine(new CGcsLineFidgetWaypointQuery(m_System, wingmanID, shipID)) ||
                !AddLine(new CGcsLineFidgetPatrolStatus(m_System, shipID, wingmanID)))
            {
                m_System = nullptr;
            }
            return;
        }
        case GCS_FIDGET_RUMOR:
            line = new CGcsLineFidgetPatrolRumor(m_System, shipID, 0);
            break;
        default:
            return;
        }
    }
    else if (guideType == GUIDE_TYPE_WANDER)
    {
        // Wander.
        switch (m_Kind)
        {
        case GCS_FIDGET_SIMPLE:
            line = new CGcsLineFidgetPatrolSimple(m_System, shipID, 0);
            break;
        case GCS_FIDGET_FORMATION_STATUS:
        {
            std::vector<CContentShipBase*> members;
            CollectSystemFormationMembers(&members,
                                          static_cast<CContentShipBase*>(m_Ship)->m_FormationID);
            if (members.size() > 1)
            {
                AddStatusQuery(members);
                return;
            }
            if (!AddLine(new CGcsLineFidgetPatrolSimple(m_System, shipID, 0)))
                m_System = nullptr;
            return;
        }
        case GCS_FIDGET_RUMOR:
            line = new CGcsLineFidgetPatrolRumor(m_System, shipID, 0);
            break;
        default:
            return;
        }
    }
    else
    {
        return;
    }

    if (!AddLine(line))
        m_System = nullptr;
}

bool CGcsFidgetConversation::IsValid()
{
    // LAB_06ee8870.
    return m_System != nullptr;
}

bool CGcsFidgetConversation::AddStatusQuery(std::vector<CContentShipBase*> const& members)
{
    // E.g. 06ee7c72.
    unsigned int const shipID = m_Ship->m_SpaceObjID;
    if (!AddLine(new CGcsLineFidgetStatusQuery(m_System, shipID, 0)))
    {
        m_System = nullptr;
        return false;
    }
    for (std::vector<CContentShipBase*>::const_iterator it = members.begin() + 1;
         it != members.end(); ++it)
    {
        if (!AddLine(new CGcsLineFidgetStatusReport(m_System, (*it)->m_SpaceObjID, shipID)))
        {
            m_System = nullptr;
            return false;
        }
    }
    return true;
}

CGcsDockConversation::CGcsDockConversation(CGcsDockGrantedEvent const* event)
    : m_System(event->m_System)
    , m_Speaker(event->m_Speaker)
    , m_Listener(event->m_Listener)
    , m_DockIndex(event->m_DockIndex)
    , m_DockType(event->m_DockType)
    , m_Response(event->m_Response)
    , m_WaitedInQueue(event->m_WaitedInQueue)
{
    // FUN_06ee6e60.
    m_Lines.reserve(2);
    unsigned int targetType = 0;
    pub::SpaceObj::GetType(m_Speaker, targetType);

    if (targetType == OBJ_AIRLOCK_GATE)
        return;

    if (targetType == OBJ_JUMP_GATE || targetType == OBJ_TRADELANE_RING ||
        targetType == OBJ_JUMP_HOLE)
    {
        // Only the leader (slot +0x14c 0, or no group) of a SpacePop formation with wingmen
        // speaks.
        CContentSpaceObj* const object = m_System->FindSpaceObj(m_Listener);
        if (object == nullptr)
            return;
        CContentNpcShip* const ship = static_cast<CContentNpcShip*>(object);
        if (!ship->IsSpacePopShip())
            return;
        // FUN_06eeb870 inlined: the vector is freed before any line is built.
        if (!HasFormationWingmen(object))
            return;
        if (ship->m_FormationSlot != 0 && ship->m_FormationID != NO_FORMATION_ID)
            return;

        CGcsLine* line = nullptr;
        if (targetType == OBJ_TRADELANE_RING)
        {
            line = new CGcsLineTradeLaneStart(m_System, m_Listener, 0);
        }
        else
        {
            // Response 4 (granted) opens the gate (after the delay line when the ship
            // waited), any other delays it.
            unsigned int targetSystem = 0;
            unsigned int targetObject = 0;
            pub::SpaceObj::GetJumpTarget(m_Speaker, targetSystem, targetObject);
            if (m_Response == DOCK_HOST_RESPONSE_PROCEED)
            {
                if (m_WaitedInQueue)
                {
                    if (!AddLine(new CGcsLineJumpGateOpenAfterDelay(m_System, m_Listener, 0)))
                    {
                        m_System = nullptr;
                        return;
                    }
                }
                line = new CGcsLineJumpGateOpen(m_System, m_Listener, 0, targetSystem);
            }
            else
            {
                line = new CGcsLineJumpGateDelayed(m_System, m_Listener, 0, targetSystem);
            }
        }
        if (!AddLine(line))
            m_System = nullptr;
        return;
    }

    // Any other target (a dock).
    CContentSpaceObj* const object = m_System->FindSpaceObj(m_Listener);
    if (m_WaitedInQueue)
    {
        if (!AddLine(new CGcsLineDockNowCleared(m_System, m_Speaker, m_Listener, m_DockType)))
            m_System = nullptr;
        return;
    }

    if (object != nullptr && static_cast<CContentNpcShip*>(object)->IsSpacePopShip())
    {
        // A SpacePop ship asks; a formation leader with wingmen first thanks its escort.
        CContentNpcShip* const ship = static_cast<CContentNpcShip*>(object);
        bool const wingmen = HasFormationWingmen(object);
        if (wingmen &&(ship->m_FormationSlot == 0 || ship->m_FormationID == NO_FORMATION_ID))
        {
            if (!AddLine(new CGcsLineThisOurStop(m_System, m_Listener, 0)))
            {
                m_System = nullptr;
                return;
            }
        }
        if (!AddLine(new CGcsLineDockRequest(m_System, m_Listener, m_Speaker, m_DockType)))
        {
            m_System = nullptr;
            return;
        }
    }

    // The dock's answer; 1 and anything above 4 answer nothing.
    CGcsLine* answer = nullptr;
    switch (m_Response)
    {
    case DOCK_HOST_RESPONSE_DENIED_HOSTILE:
        answer = new CGcsLineDockHostile(m_System, m_Speaker, m_Listener);
        break;
    case DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL:
        answer = new CGcsLineDockDenied(m_System, m_Speaker, m_Listener, m_DockType);
        break;
    case DOCK_HOST_RESPONSE_BUSY:
        answer = new CGcsLineDockStandby(m_System, m_Speaker, m_Listener);
        break;
    case DOCK_HOST_RESPONSE_PROCEED:
        answer = new CGcsLineDockGranted(m_System, m_Speaker, m_Listener, m_DockType, m_DockIndex);
        break;
    default:
        return;
    }
    if (!AddLine(answer))
        m_System = nullptr;
}

CGcsDockHailConversation::CGcsDockHailConversation(CGcsObjectEvent const* event)
    : m_System(event->m_System)
    , m_Speaker(event->m_Speaker)
    , m_Listener(event->m_Listener)
{
    // FUN_06ee2000.
    m_Lines.reserve(4);

    // A station without a reputation handle (+8) gets no line; the object is not null-tested.
    int shipRep = 0;
    pub::SpaceObj::GetRep(m_Listener, shipRep);
    CContentSpaceObj* const station = m_System->FindShipOrSolar(m_Speaker);
    if (station->m_ReputationHandle == nullptr)
        return;
    int stationRep = station->m_ReputationHandle->GetReputation();       // FUN_06f33f80
    float attitude = 0.0f;
    pub::Reputation::GetAttitude(stationRep, shipRep, attitude);

    if (!AddLine(new CGcsLineDockHail(m_System, m_Speaker, m_Listener, attitude)))
    {
        m_System = nullptr;
        return;
    }

    // Only a SpacePop ship answers (the object is not null-tested).
    CContentNpcShip* const ship = static_cast<CContentNpcShip*>(m_System->FindSpaceObj(m_Listener));
    if (!ship->IsSpacePopShip())
        return;

    // DAT_06fb6214 (-0.6f): at or below, or unordered, -> the angry answer.
    if (!(attitude > -0.6f))
    {
        if (!AddLine(new CGcsLineHaileeAngry(m_System, m_Listener, m_Speaker)))
            m_System = nullptr;
        return;
    }

    if (!AddLine(new CGcsLineHaileeDataSubmit(m_System, m_Listener, m_Speaker)))
    {
        m_System = nullptr;
        return;
    }
    if (!AddLine(new CGcsLineDockHailReceived(m_System, m_Speaker, m_Listener)))
    {
        m_System = nullptr;
        return;
    }

    switch (ship->GetGuideType())
    {
    case GUIDE_TYPE_TRADE:
    {
        // Trade: home, then what it trades (failing that, where it is going).
        if (!AddLine(new CGcsLineTradeIDHome(m_System, m_Listener, m_Speaker)))
        {
            m_System = nullptr;
            return;
        }
        CGcsLine* const status = new CGcsLineTradeStatus(m_System, m_Listener, m_Speaker);
        if (status->CanPlay())
        {
            m_Lines.insert(m_Lines.end(), 1, status);
            return;
        }
        delete status;
        if (!AddLine(new CGcsLineGoingTo(m_System, m_Listener, m_Speaker)))
            m_System = nullptr;
        return;
    }
    case GUIDE_TYPE_PATROL_PATH:
        // Patrol: home, where it is going, its progress.
        if (!AddLine(new CGcsLinePatrolIDHome(m_System, m_Listener, m_Speaker)) ||
            !AddLine(new CGcsLineGoingTo(m_System, m_Listener, m_Speaker)) ||
            !AddLine(new CGcsLinePatrolStatus(m_System, m_Listener, m_Speaker)))
        {
            m_System = nullptr;
        }
        return;
    case GUIDE_TYPE_WANDER:
        // Wander: home, where it is going.
        if (!AddLine(new CGcsLinePatrolIDHome(m_System, m_Listener, m_Speaker)) ||
            !AddLine(new CGcsLineGoingTo(m_System, m_Listener, m_Speaker)))
        {
            m_System = nullptr;
        }
        return;
    default:
        return;
    }
}

bool CGcsDockHailConversation::IsValid()
{
    // FUN_06ee6e20.
    return m_System != nullptr && m_System->FindShip(m_Listener) != nullptr &&
           m_System->FindShipOrSolar(m_Speaker) != nullptr;
}

bool CGcsDockConversation::IsValid()
{
    // FUN_06ee6e20.
    return m_System != nullptr && m_System->FindShip(m_Listener) != nullptr &&
           m_System->FindShipOrSolar(m_Speaker) != nullptr;
}
