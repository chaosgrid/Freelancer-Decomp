// The GCS voice line names and the conversation lines (CGcsLine, CGcsPlayerListLine and the 70
// CGcsLine* classes), declared in Gcs.h and GcsInternal.h. The conversations that speak them are
// in GcsConversations.cpp.
//
// Retail: Content.dll, TU25 (06ed5a70-06eeea30): the lines 06ed6180-06ee1f40 and, between the
// conversations, the scan and fidget lines 06ee5c20-06ee6c30; the name helpers 06eeaf10-06eec4d0
// (the admission functions between them stay in Gcs.cpp).

#include "GcsInternal.h"

#include "Bases/BaseDB.h"             // FindContentBaseInfo (FUN_06eac0c0)
#include "NPCs/ContentShipBase.h"            // CContentShipBase
#include "Common/Archetype.h"         // OBJ_SHIP_MASK
#include "Common/IObjInspect.h"      // TERM_*
#include "Core/ContentPlayerState.h"  // FindContentPlayerState, FindContentPlayerStateByShip (FUN_06f49bc0)
#include "SpaceSupport/ShipFormations.h" // CollectFormationMembers (FUN_06f66220)
#include "Core/RandomIndex.h"
#include "NPCs/FactionProps.h"        // GetFactionProps (FUN_06f50650)
#include "Guides/Guides.h"            // CContentGuide::GetTargets (slot +0x34)
#include "Guides/GuidesInternal.h"    // CTradeGuide slots +0x4c / +0x50
#include "NPCs/NpcNames.h"            // CNpcNameReputation (TU42 name values)
#include "NPCs/ContentNpcShip.h"             // CContentNpcShip
#include "Universe/SystemInfo.h"      // CSystemInfo, SendSpaceComm
#include "Voices.h"             // FindVoiceLineDuration (FUN_06f67780), FindVoiceProperties (FUN_06fa6e50)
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
    format.Clear();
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
    out->Clear();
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
    result.Clear();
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
    result.Clear();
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
    result.Clear();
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
        name.Clear();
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
        name.Clear();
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
    result.Clear();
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
    case pub::AI::CContentCallback::FLEE_REASON_TOUGH:
        return MakeVoiceLineName("gcs_combat_fleereason_tough", "-", voiceID);
    case pub::AI::CContentCallback::FLEE_REASON_DAMAGED:
        return MakeVoiceLineName("gcs_combat_fleereason_damaged", "-", voiceID);
    case pub::AI::CContentCallback::FLEE_REASON_NO_WEAPONS:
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

bool CGcsLine::IsDone(pub::Controller::CommCompleteMessage const* done)
{
    // LAB_06ed67c0.
    return m_System->m_SystemID == done->systemID && m_Listener == done->listenerID &&
           m_Speaker == done->speakerID && m_TextIDs.back() == done->lastTextID;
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
    BeginText(1);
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

bool CGcsPlayerListLine::IsDone(pub::Controller::CommCompleteMessage const* done)
{
    // FUN_06ed6560. The listener's ship lookup is repeated for every player id.
    for (std::vector<unsigned int>::iterator it = m_PlayerIDs.begin(); it != m_PlayerIDs.end(); ++it)
    {
        CContentPlayerState* const state = FindContentPlayerStateByShip(&done->listenerID);
        if (state != nullptr && state->m_PlayerID == *it && m_Speaker == done->speakerID &&
            m_TextIDs.back() == done->lastTextID)
            return true;
    }
    return false;
}

CGcsCloneableLine* CGcsPlayerListLine::Clone()
{
    // FUN_06ed65c0.
    return new CGcsPlayerListLine(*this);
}

// Helpers local to this file.
namespace
{
    // The inline faction step of the line ctors (e.g. 06ed9466): the ship's faction prefix,
    // "gcs_refer_faction_player" when the faction has no record, then "_short".
    FixedString<0x40> MakeShortFactionName(CContentSpaceObj* ship)
    {
        FixedString<0x40> name;
        name.Clear();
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
        format.Clear();
        FormatTString64(&format, "%s%s%s", name, plural ? "_p" : "_s", "");
        return MakeVoiceLineName(format.data, suffix, voiceID);
    }

    // The inline system step of the jump gate lines (e.g. 06ed8a0f); the prefix status is
    // ignored.
    FixedString<0x40> MakeSystemPrefixName(unsigned int systemID)
    {
        FixedString<0x40> name;
        name.Clear();
        pub::TranslateSystemToMsgIDPrefix(systemID, name);
        name.Append("-");
        return name;
    }
} // namespace

// The guide of an NPC ship (FUN_06f34ca0; the callers only reach it for ships whose guide type
// they tested). Declared in GcsInternal.h: the conversations use it too.
CContentGuide* GetShipGuide(CContentSpaceObj* ship)
{
    return static_cast<CContentNpcShip*>(ship)->GetGuide();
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
    BeginText(9);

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
    BeginText(1);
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
    BeginText(10);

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
    BeginText(1);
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
        BeginText(6);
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
        BeginText(7);
        PushText(MakeVoiceLineName("gcs_misc_ack", "-", m_VoiceID).data);
        PushText("gcs_dockrequest_yourrequest+");
        PushText(MakeDockApproachName(dockType, "").data);          // DAT_06fb572c ""
        PushText(MakeVoiceLineName("gcs_dockrequest_granted", "-", m_VoiceID).data);
        PushText(MakeVoiceLineName("gcs_dockrequest_proceed", "+", m_VoiceID).data);
        PushText(MakeDockApproachName(dockType, "_number").data);
        FixedString<0x40> number;
        number.Clear();
        FormatTString64(&number, "gcs_misc_number_%d%s", dockIndex + 1, "-");
        PushText(number.data);
        return;
    }
    // A terminal above 20, its number digit by digit (two digits).
    BeginText(8);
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
    BeginText(4);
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
    BeginText(5);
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
    BeginText(7);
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
    BeginText(3);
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
    BeginText(2);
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
    BeginText(2);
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
        BeginText(4);                                                 // reserve: FUN_06eec150
        PushText("gcs_dockhail_dock_incoming+");
        FixedString<0x40> shipPrefix;
        shipPrefix.Clear();
        pub::TranslateShipToMsgIDPrefix(ship->m_ShipArchID, shipPrefix);
        AddText(shipPrefix);
        AddText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_BUSINESS, ship, nullptr));
        AddText(MakeVoiceLineName(MakeTString64("gcs_dhail_nopermission").data, "-", m_VoiceID));
        return;
    }

    int const pick = RandomIndex(2);
    if (pick == 1)
    {
        BeginText(7);
        PushText("gcs_dockhail_dock_incoming+");
        FixedString<0x40> shipPrefix;
        shipPrefix.Clear();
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
    BeginText(6);
    PushText("gcs_misc_thisis+");
    PushText(MakeObjectLocationName(m_Speaker).data);                 // FUN_06eeb730 inlined
    PushText("gcs_misc_to");
    FixedString<0x40> shipPrefix;
    shipPrefix.Clear();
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
    BeginText(5);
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
    BeginText(5);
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
    BeginText(2);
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
    BeginText(2);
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
        BeginText(1);
        PushText(MakeFormationVoiceLineName(ship, "gcs_patrol_finished", "-", m_VoiceID).data);
        return;
    }
    BeginText(3);
    char const* have = nullptr;
    if (HasFormationWingmen(ship))
        have = pointsToGo == 1 ? "gcs_patrol_wehaveonly+" : "gcs_patrol_wehave+";
    else
        have = pointsToGo == 1 ? "gcs_patrol_ihaveonly+" : "gcs_patrol_ihave+";
    PushText(have);
    FixedString<0x40> number;
    number.Clear();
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
    BeginText(4);

    // The trade guide's slot +0x4c (trade good), else slot +0x50 (return good).
    CTradeGuide* const guide = static_cast<CTradeGuide*>(GetShipGuide(ship));
    unsigned int const tradeGood = guide->GetTradeGood();
    char const* preposition = nullptr;
    FixedString<0x40> goodPrefix;
    if (tradeGood != 0)
    {
        PushText(MakeFormationVoiceLineName(ship, "gcs_trade_carrying", "+", m_VoiceID).data);
        goodPrefix.Clear();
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
        goodPrefix.Clear();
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
    BeginText(2);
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
    BeginText(1);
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
    BeginText(1);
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
    BeginText(4);
    PushText("gcs_misc_thisis+");
    // Retail calls GetFactionProps directly here; same outcome.
    PushText(MakeShortFactionName(ship).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, ship, nullptr).data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, "-").data);
}

// ---------------------------------------------------------------------------------------
// Combat lines (CGcsCombatConversation)
// ---------------------------------------------------------------------------------------

// Helpers local to this file.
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
} // namespace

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
    BeginText(6);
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
    BeginText(1);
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
    BeginText(1);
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
    BeginText(1);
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
    BeginText(2);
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
    BeginText(3);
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
    BeginText(4);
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
    BeginText(2);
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
    BeginText(2);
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
    BeginText(4);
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
    BeginText(2);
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
    BeginText(9);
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
    BeginText(4);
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
    BeginText(2);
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
    BeginText(4);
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
    int const pick = RandomIndex(2);
    if (pick == 1)
    {
        BeginText(4);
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
    BeginText(1);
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
    BeginText(11);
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
    BeginText(3);
    PushText(MakeVoiceLineName(MakeTString64("gcs_fidget_trade_ihear").data, "+", m_VoiceID).data);
    // The prefix status is ignored.
    FixedString<0x40> goodPrefix;
    goodPrefix.Clear();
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
    BeginText(8);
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
    BeginText(6);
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
    BeginText(7);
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
        BeginText(1);
        PushText(MakeFormationVoiceLineName(ship, "gcs_patrol_finished", "-", m_VoiceID).data);
        return;
    }
    if (rand() / 32768 != 0)
        return;
    BeginText(3);
    PushText(pointsToGo == 1 ? "gcs_patrol_wehaveonly+" : "gcs_patrol_wehave+");
    FixedString<0x40> number;
    number.Clear();
    FormatTString64(&number, "gcs_misc_number_%d%s", pointsToGo, "");
    PushText(number.data);
    PushText(pointsToGo == 1 ? "gcs_patrol_morewptogo-" : "gcs_patrol_morewpstogo-");
}
