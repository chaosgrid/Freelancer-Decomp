// Implementation of the GCS handler set, conversation manager and admission tables declared
// in Gcs.h.
//
// Retail: Content.dll, TU25 (06ed5a70-06eeea30).

// The std::map / std::list / std::vector instantiations retail emits for these members
// (map find FUN_06eeca70 / FUN_06f7b0f0, insert
// FUN_06f931c0 / FUN_06f21210 / FUN_06f7c9e0, operator[] FUN_06eec550 / FUN_06eec720,
// erase FUN_06f20e00 / FUN_06eecae0 / FUN_06eecec0, list erase FUN_06ecfe80, list insert
// FUN_06f1e440, vector insert FUN_06eedcc0 / FUN_06eee010 / FUN_06eee050, ctors
// FUN_06eec4e0 / FUN_06eec680 / FUN_06eec860) are the std containers of Gcs.h.

#include "Comms/Gcs.h"

#include "Bases/BaseDB.h"             // FindContentBaseInfo (FUN_06eac0c0)
#include "NPCs/ShipBase.h"       // CContentShipBase
#include "Core/ContentInternal.h"    // g_ContentNextUniqueID, g_SpaceSupportControllerID, game time
#include "Core/ContentPlayerState.h" // FindContentPlayerStateByShip (FUN_06f49bc0)
#include "SpaceSupport/DockQueues.h"         // CGcsLaunchEvent, CollectFormationMembers (FUN_06f66220)
#include "Core/ContentSort.h"        // ContentSort (the VC6 std::sort of FUN_06f66440)
#include "Core/ContentStaticIds.h"   // TU25's 16 static ids (06ed5a70-06ed5c50)
#include "NPCs/FactionProps.h"       // GetFactionProps (FUN_06f50650)
#include "Guides/Guides.h"             // CContentGuide::GetTargets (slot +0x34)
#include "Guides/GuidesInternal.h"     // CTradeGuide slots +0x4c / +0x50
#include "NPCs/NpcNames.h"           // CNpcNameReputation (TU42 name values)
#include "NPCs/NpcShip.h"            // CContentNpcShip
#include "RandomMissions/RandomMissionGen.h"   // FindVoiceProperties (FUN_06fa6e50)
#include "RandomMissions/RandomMissionOffer.h" // CRmConversationBase (FUN_06ee9140's argument)
#include "Universe/SystemInfo.h"         // FindSystemInfo (FUN_06f75f30), CSystemInfo, SendSpaceComm
#include "Comms/Voices.h"             // FindVoiceLineDuration (FUN_06f67780)
#include "server_pub.h"
#include "server_controller.h"   // pub::SetTimer, pub::Controller

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

// TU25's static initializers run in this order after the 16 ids of ContentStaticIds.h
// (06ed5a70-06ed5c50); the atexit destructors run in reverse.
namespace
{
    // 06ed5c70: DAT_06fcf158, recent comms per category (ctor FUN_06eec6b0, atexit 06ed5ca0:
    // guard bit 1 of DAT_06fcf154, _Tidy with the node lists destroyed).
    std::map<int, std::list<GcsRecentComm>> g_GcsRecentComms;
    // 06ed5d90: DAT_06fcf140, minimum interval per category (ctor FUN_06eec860, atexit
    // 06ed5dc0: guard bit 1 of DAT_06fcf13c, _Tidy FUN_06ed5de0).
    std::map<int, float> g_GcsCategoryIntervals;
    // 06ed5ea0: DAT_06fcf128, chance per category (ctor FUN_06eec860, atexit 06ed5ed0: bit 1
    // of DAT_06fcf124, FUN_06ed5de0).
    std::map<int, float> g_GcsCategoryChances;
    // 06ed5ef0: DAT_06fcf110, categories open to non-SpacePop listeners (ctor FUN_06eec860,
    // atexit 06ed5f20: bit 2 of DAT_06fcf124, _Tidy FUN_06ed5f40).
    std::map<int, bool> g_GcsListenerCategories;
    // 06ed6000: DAT_06fcf0fc, the same for speakers (ctor FUN_06eec860, atexit 06ed6030: bit 1
    // of DAT_06fcf0f8, FUN_06ed5f40).
    std::map<int, bool> g_GcsSpeakerCategories;

    // 06ed6050: the recent-hail timer id, DAT_06fce76c++.
    unsigned int const GCS_DOCK_HAIL_TIMER_ID = g_ContentNextUniqueID++;

    // 06ed6070: DAT_06fcf0e0 (ctor FUN_06eec860, atexit FUN_06ed60a0 frees the nodes only;
    // the handlers belong to g_GcsHandlers).
    std::map<int, CGcsHandler*> g_GcsHandlerMap;

    // DAT_06fce360 (.data bytes 00 00 00 00 00 00 28 40): 12.0; FUN_06eeba30 sets it.
    double g_GcsDefaultInterval = 12.0;
}

// TU53's static initializers (they run after TU25's in retail).
// 06f5c980: FUN_06ee8a70 + atexit 06f5c9a0 (FUN_06ee8af0).
CGcsConversationManager g_GcsConversations;
CGcsConversationManager* g_GcsConversationManager = nullptr;
// 06f5c9c0: FUN_06f5ca00 + atexit 06f5c9e0 (FUN_06ee9690).
CGcsHandlerSet g_GcsHandlers;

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

void AppendTString64(FixedString<0x40>* str, char const* tail)
{
    // FUN_06eec250.
    if (tail == nullptr)
        return;
    unsigned int const room = 0x40 - str->length;
    unsigned int count = (unsigned int)strlen(tail);
    if (count >= room)
        count = room - 1;
    memcpy(str->data + str->length, tail, count);
    str->data[str->length + count] = '\0';
    str->length += count;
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
        AppendTString64(&result, props->m_Legality == FACTION_LEGALITY_LAWFUL ? "_leg" : "_ill");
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
    AppendTString64(&result, "-");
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
                AppendTString64(&name, suffix);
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
        AppendTString64(&name, "_short");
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
        AppendTString64(&name, "-");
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

// =======================================================================================
// Events
// =======================================================================================

int CGcsDockHailEvent::GetType() const
{
    // LAB_06ee9e10.
    return GCS_EVENT_DOCK_HAIL;
}

int CGcsPlayerObjectEvent::GetType() const
{
    // LAB_06ee99a0.
    return GCS_EVENT_PLAYER_HAIL;
}

int CGcsCombatEvent::GetType() const
{
    // FUN_06eea860 (ICF-shared, slot 0 of 06fb74c4..06fb74d4).
    return m_Type;
}

int CGcsScanEvent::GetType() const
{
    // FUN_06f33f80 (ICF-shared, slot 0 of 06fb857c).
    return m_Type;
}

int CGcsFidgetEvent::GetType() const
{
    // LAB_06eea870.
    return GCS_EVENT_FIDGET;
}

// =======================================================================================
// Conversation manager
// =======================================================================================

CGcsConversationManagerInstance::CGcsConversationManagerInstance()
{
    // Inlined at 06ee8a8b: DAT_06fcf1b0 = the derived this.
    g_GcsConversationManager = static_cast<CGcsConversationManager*>(this);
}

CGcsConversationManagerInstance::~CGcsConversationManagerInstance()
{
    // FUN_06eec4d0 (inlined at 06ee8bbe).
    g_GcsConversationManager = nullptr;
}

CGcsConversationManager::CGcsConversationManager()
{
    // FUN_06ee8a70: base first, then the members (in-class initialisers).
}

CGcsConversationManager::~CGcsConversationManager()
{
    // FUN_06ee8af0.
    std::list<CGcsConversation*>::iterator it = m_Conversations.begin();
    while (it != m_Conversations.end())
    {
        if (*it != nullptr)
            delete *it;
        it = m_Conversations.erase(it);
    }
    // Then m_DelayedMessages, Conversations and the base (clears DAT_06fcf1b0), in that order.
}

void CGcsConversationManager::QueueMessage(unsigned int const* a, unsigned int const* b,
                                           unsigned int const* c, unsigned int const* d,
                                           float const* delay)
{
    // LAB_06ee91b0.
    GcsDelayedMessage entry;
    entry.systemID = *a;
    entry.speaker = *b;
    entry.listener = *c;
    entry.lastTextID = *d;
    entry.elapsed = 0.0f;
    entry.delay = *delay;
    m_DelayedMessages.insert(m_DelayedMessages.end(), 1, entry);
}

bool CGcsConversationManager::Add(CRmConversationBase* conversation)
{
    // FUN_06ee9140. The clone is not null-tested.
    if (!m_Enabled)
        return false;
    CRmConversationBase* const clone = conversation->Clone();
    if (!clone->IsValid())
    {
        delete clone;
        return false;
    }
    clone->Start();
    m_Conversations.push_back(clone);
    return true;
}

void CGcsConversationManager::OnMessage(unsigned int const* parms)
{
    // FUN_06ee8bd0.
    if (!m_Enabled)
        return;
    for (std::list<CGcsConversation*>::iterator it = m_Conversations.begin();
         it != m_Conversations.end(); ++it)
    {
        if (!(*it)->OnMessage(parms))
            continue;
        if ((*it)->IsFinished())
        {
            if (*it != nullptr)
                delete *it;
            m_Conversations.erase(it);
        }
        return;
    }
}

void CGcsConversationManager::Update(float deltaTime)
{
    // FUN_06ee8c50.
    if (pub::SinglePlayer())
        return;

    std::vector<GcsSentMessage> due;
    std::vector<GcsDelayedMessage>::iterator it = m_DelayedMessages.begin();
    while (it != m_DelayedMessages.end())
    {
        // Retail compares the unrounded double sum, not the stored float.
        double const sum = (double)deltaTime + (double)it->elapsed;
        it->elapsed = (float)sum;
        if (sum < (double)it->delay)
        {
            ++it;
            continue;
        }
        // Retail leaves the fifth word unwritten; the port zeroes it.
        GcsSentMessage message;
        message.words[0] = it->listener;
        message.words[1] = it->systemID;
        message.words[2] = it->speaker;
        message.words[3] = it->lastTextID;
        message.words[4] = 0;
        due.insert(due.end(), 1, message);
        it = m_DelayedMessages.erase(it);
    }

    for (std::vector<GcsSentMessage>::iterator send = due.begin(); send != due.end(); ++send)
        pub::Controller::_SendMessage(g_SpaceSupportControllerID, pub::Controller::Message::COMM_COMPLETE,
                                      &*send);
}

float CGcsConversationManager::QueueConversation(CGcsEvent const* event)
{
    // FUN_06ee8d70. The result is 0.0f (DAT_06fb444c) whenever no conversation is queued.
    if (!m_Enabled)
        return 0.0f;

    int const type = event->GetType();
    CGcsConversation* conversation = nullptr;
    switch (type)
    {
    case GCS_EVENT_DOCK_HAIL:
    case GCS_EVENT_DOCK_GRANTED:
    case GCS_EVENT_LAUNCH:
    {
        // Type 2 records both objects, types 1 and 3 the speaker only.
        CGcsObjectEvent const* objectEvent = static_cast<CGcsObjectEvent const*>(event);
        if (!IsGcsCommAllowed(type, objectEvent->m_System, objectEvent->m_Speaker,
                              objectEvent->m_Listener))
            return 0.0f;
        RecordGcsComm(type, objectEvent->m_System, objectEvent->m_Speaker,
                      type == GCS_EVENT_DOCK_GRANTED ? objectEvent->m_Listener : 0);
        if (type == GCS_EVENT_LAUNCH)
        {
            conversation =
                new CGcsLaunchConversation(static_cast<CGcsLaunchEvent const*>(event));
        }
        else if (type == GCS_EVENT_DOCK_GRANTED)
        {
            conversation =
                new CGcsDockConversation(static_cast<CGcsDockGrantedEvent const*>(event));
        }
        else
        {
            conversation = new CGcsDockHailConversation(objectEvent);
        }
        break;
    }
    case GCS_EVENT_PLAYER_HAIL:
        // No admission test.
        conversation = new CGcsPlayerHailConversation(
            static_cast<CGcsPlayerObjectEvent const*>(event));
        break;
    case GCS_EVENT_DAMAGED:
    case GCS_EVENT_KILLED:
    case GCS_EVENT_IN_SIGHTS:
    case GCS_EVENT_ENGAGE:
    case GCS_EVENT_COMBAT_OVER:
    case GCS_EVENT_NO_ENGAGE:
    case GCS_EVENT_HELP:
    case GCS_EVENT_DRIFT:
    case GCS_EVENT_FLEE:
    case GCS_EVENT_FRIENDLY_FIRE:
    case GCS_EVENT_LEADER_CHANGED:
        // No admission test here (CGcsCombatHandler tests and records before queueing).
        conversation =
            new CGcsCombatConversation(static_cast<CGcsCombatEvent const*>(event));
        break;
    case GCS_EVENT_SCAN_ANNOUNCE:
    case GCS_EVENT_SCAN_NOTHING_FOUND:
    case GCS_EVENT_SCAN_CONTRABAND:
    case GCS_EVENT_SCAN_JETTISONED:
    case GCS_EVENT_SCAN_RESPONSE:
    case GCS_EVENT_SCAN_HOSTILE:
    case GCS_EVENT_SCAN_UNUSED_17:
    case GCS_EVENT_SCAN_LOOT_TAKEN:
        conversation = new CGcsScanConversation(static_cast<CGcsScanEvent const*>(event));
        break;
    case GCS_EVENT_FIDGET:
        conversation = new CGcsFidgetConversation(static_cast<CGcsFidgetEvent const*>(event));
        break;
    default:
        // Type 4 and anything outside 1..0x19.
        return 0.0f;
    }

    if (!conversation->IsValid())
    {
        delete conversation;
        return 0.0f;
    }
    conversation->Start();
    m_Conversations.push_back(conversation);
    if (type == GCS_EVENT_KILLED)
    {
        // The first line's duration (slot +0x10) is the result instead of 1.0.
        return m_Conversations.back()->m_Lines.front()->GetDuration();
    }
    return 1.0f;
}

// =======================================================================================
// Handlers
// =======================================================================================

CGcsHandler* __cdecl GetGcsHandler(int const* type)
{
    // FUN_06ee93f0: find, else create and insert. Retail reads the value back through a
    // second insert of {*Type, 0}, which returns the existing node.
    switch (*type)
    {
    case GCS_HANDLER_DOCK_HAIL:
    case GCS_HANDLER_COMBAT:
    case GCS_HANDLER_FIDGET:
        break;
    default:
        return nullptr;
    }

    std::map<int, CGcsHandler*>::iterator it = g_GcsHandlerMap.find(*type);
    if (it != g_GcsHandlerMap.end())
        return it->second;

    CGcsHandler* handler = nullptr;
    if (*type == GCS_HANDLER_FIDGET)
        handler = new CGcsFidgetHandler();
    else if (*type == GCS_HANDLER_COMBAT)
        handler = new CGcsCombatHandler();
    else
        handler = new CGcsDockHailHandler();
    g_GcsHandlerMap.insert(std::make_pair(*type, static_cast<CGcsHandler*>(nullptr)))
        .first->second = handler;
    return handler;
}

CGcsHandlerSet::~CGcsHandlerSet()
{
    // FUN_06ee9690.
    while (!m_Handlers.empty())
    {
        if (m_Handlers.front() != nullptr)
            delete m_Handlers.front();
        m_Handlers.erase(m_Handlers.begin());
    }
}

void CGcsHandlerSet::HandleMessage(pub::Controller::Message messageID, void const* parms)
{
    // FUN_06ee9900.
    if (messageID != pub::Controller::Message::HAIL)
    {
        for (std::vector<CGcsHandler*>::iterator it = m_Handlers.begin(); it != m_Handlers.end();
             ++it)
        {
            (*it)->HandleMessage(messageID, parms);
        }
        return;
    }

    // Parms {ship, object, system}.
    unsigned int const* words = static_cast<unsigned int const*>(parms);
    CGcsPlayerObjectEvent event;
    event.m_System = FindSystemInfo(&words[2]);
    event.m_Player = FindContentPlayerStateByShip(&words[0]);
    // Retail calls FindSpaceObj on the record without a test (06ee996b); the system id comes
    // from the client, so the port drops a hail for a system without a record.
    if (event.m_System == nullptr)
        return;
    event.m_Object = event.m_System->FindSpaceObj(words[1]);
    if (event.m_Player != nullptr && event.m_Object != nullptr)
        g_GcsConversations.QueueConversation(&event);
}

void CGcsHandlerSet::AddHandler(int const* type)
{
    // FUN_06ee9740.
    CGcsHandler* const handler = GetGcsHandler(type);
    m_Handlers.insert(m_Handlers.end(), 1, handler);
}

// ---------------------------------------------------------------------------------------
// Dock hail handler
// ---------------------------------------------------------------------------------------

CGcsDockHailHandler::~CGcsDockHailHandler()
{
    // FUN_06ee9aa0: OnSystemUnloaded(&DAT_06fb6210 (0)).
    unsigned int const allSystems = 0;
    OnSystemUnloaded(&allSystems);
}

int CGcsDockHailHandler::GetType() const
{
    // LAB_06ea1450.
    return GCS_HANDLER_DOCK_HAIL;
}

void CGcsDockHailHandler::SuppressHail(unsigned int const* ship, void* const* phantom,
                                       int delay)
{
    // FUN_06ee9b70.
    m_RecentHails.push_back(std::make_pair(*phantom, *ship));
    pub::Controller::TimerExpired timer;
    timer.param1 = GCS_DOCK_HAIL_TIMER_ID;
    timer.param2 = (unsigned int)reinterpret_cast<std::uintptr_t>(&m_RecentHails.back());
    pub::SetTimer(g_SpaceSupportControllerID, timer, (float)delay);
}

void CGcsDockHailHandler::HandleMessage(pub::Controller::Message messageID, void const* parms)
{
    using pub::Controller::Message;
    // LAB_06ee9c10.
    switch (messageID)
    {
    case Message::TIMER_EXPIRED:
    {
        // Our timer drops the oldest recent hail (not the entry its param2 points to).
        pub::Controller::TimerExpired const* timer =
            static_cast<pub::Controller::TimerExpired const*>(parms);
        if (timer->param1 == GCS_DOCK_HAIL_TIMER_ID)
            m_RecentHails.erase(m_RecentHails.begin());
        return;
    }
    case Message::SYSTEM_LOADED:
        OnSystemLoaded(static_cast<unsigned int const*>(parms));
        return;
    case Message::SYSTEM_UNLOADED:
        OnSystemUnloaded(static_cast<unsigned int const*>(parms));
        return;
    case Message::PHANTOM_ENTER:
        break;
    default:
        return;
    }

    // A ship touched a phantom.
    GcsPhantomTouch const* touch = static_cast<GcsPhantomTouch const*>(parms);
    std::map<unsigned int, std::map<void*, unsigned int>>::iterator systemIt =
        m_Phantoms.find(touch->system);
    if (systemIt == m_Phantoms.end())
        return;

    // A recent hail of this ship by this phantom (or by any) wins.
    for (std::list<std::pair<void*, unsigned int>>::iterator it = m_RecentHails.begin();
         it != m_RecentHails.end(); ++it)
    {
        if ((it->first == touch->phantom || it->first == nullptr) && it->second == touch->ship)
            return;
    }

    std::map<void*, unsigned int>::iterator phantomIt = systemIt->second.find(touch->phantom);
    if (phantomIt == systemIt->second.end())
        return;

    // Remembered for 30 s.
    m_RecentHails.push_back(std::make_pair(touch->phantom, touch->ship));
    pub::Controller::TimerExpired timer;
    timer.param1 = GCS_DOCK_HAIL_TIMER_ID;
    timer.param2 = (unsigned int)reinterpret_cast<std::uintptr_t>(&m_RecentHails.back());
    pub::SetTimer(g_SpaceSupportControllerID, timer, 30.0f);

    // Only a SpacePop NPC ship outside a formation group is hailed (the system record is
    // not null-tested).
    CGcsDockHailEvent event;
    event.m_System = FindSystemInfo(&touch->system);
    CContentSpaceObj* const object = event.m_System->FindSpaceObj(touch->ship);
    if (object == nullptr)
        return;
    CContentNpcShip* const ship = static_cast<CContentNpcShip*>(object);
    if (ship->m_FormationSlot != 0 && ship->m_FormationID != NO_FORMATION_ID)
        return;
    if (!ship->IsSpacePopShip())
        return;
    event.m_Speaker = phantomIt->second;
    event.m_Listener = touch->ship;
    g_GcsConversations.QueueConversation(&event);
}

void CGcsDockHailHandler::OnSystemLoaded(unsigned int const* systemID)
{
    // FUN_06ee9e20: every station / docking object of the system (pub::System::ScanObjects,
    // 0x40 at most, radius -1, mask 0x200100).
    unsigned int objects[0x40];
    unsigned int count = 0;
    Vector center;
    center = {0.0f, 0.0f, 0.0f};
    pub::System::ScanObjects(*systemID, objects, 0x40, center, -1.0f, OBJ_STATION | OBJ_CAPITAL, count);
    FindSystemInfo(systemID);   // result unused

    for (unsigned int index = 0; index < count; ++index)
    {
        // The docking target's base record must have voice data (CommReferrable slot 0).
        unsigned int type = 0;
        pub::SpaceObj::GetType(objects[index], type);
        if ((type & (OBJ_STATION | OBJ_CAPITAL)) == 0 || (type & OBJ_PLANET) != 0)
            continue;
        unsigned int baseID = 0;
        pub::SpaceObj::GetDockingTarget(objects[index], baseID);
        CContentBase* const base = FindContentBaseInfo(&baseID);
        if (base == nullptr || !base->HasVoiceInfo())
            continue;

        Vector position;
        Matrix orientation;
        pub::SpaceObj::GetLocation(objects[index], position, orientation);
        void* phantom = nullptr;
        pub::Phantom::Create(*systemID, 2500.0f, position, OBJ_SHIP_MASK, phantom);
        pub::Phantom::SetActive(phantom, true);

        // An existing key gets the new object.
        m_Phantoms[*systemID].insert(std::make_pair(phantom, 0u)).first->second = objects[index];
    }
}

void CGcsDockHailHandler::OnSystemUnloaded(unsigned int const* systemID)
{
    // FUN_06eea080.
    if (*systemID != 0)
    {
        // The system's (empty) entry stays.
        std::map<unsigned int, std::map<void*, unsigned int>>::iterator systemIt =
            m_Phantoms.find(*systemID);
        if (systemIt == m_Phantoms.end())
            return;
        std::map<void*, unsigned int>::iterator it = systemIt->second.begin();
        while (it != systemIt->second.end())
        {
            pub::Phantom::Destroy(it->first);
            it = systemIt->second.erase(it);
        }
        return;
    }

    // Every system.
    std::map<unsigned int, std::map<void*, unsigned int>>::iterator systemIt = m_Phantoms.begin();
    while (systemIt != m_Phantoms.end())
    {
        std::map<void*, unsigned int>::iterator it = systemIt->second.begin();
        while (it != systemIt->second.end())
        {
            pub::Phantom::Destroy(it->first);
            it = systemIt->second.erase(it);
        }
        systemIt = m_Phantoms.erase(systemIt);
    }
}

// ---------------------------------------------------------------------------------------
// Handlers 1 and 2
// ---------------------------------------------------------------------------------------

void CGcsCombatHandler::HandleMessage(pub::Controller::Message messageID, void const* parms)
{
    using pub::Controller::Message;
    // LAB_06eea160. Every other message id does nothing.
    unsigned int const* const words = static_cast<unsigned int const*>(parms);
    switch (messageID)
    {
    case Message::DEATH_FUSE_LIT:
    {
        // {system, ship, ?, out float}: a ship died -- the victim's side speaks (type 7,
        // A = 0); the conversation's result goes to word 3 of the sender's block.
        CSystemInfo* const system = FindSystemInfo(&words[0]);
        if (system->FindShip(words[1]) == nullptr)
            return;
        if (!IsGcsCommAllowed(GCS_EVENT_KILLED, system, 0, words[1]))
            return;
        CGcsCombatEvent event;
        event.m_System = system;
        event.m_ObjectA = 0;
        event.m_ObjectB = words[1];
        event.m_Type = GCS_EVENT_KILLED;
        float const duration = g_GcsConversations.QueueConversation(&event);
        *reinterpret_cast<float*>(const_cast<unsigned int*>(&words[3])) = duration;
        RecordGcsComm(GCS_EVENT_KILLED, system, 0, words[1]);
        return;
    }
    case Message::OBJECT_DAMAGED:
    {
        // {victim, system, attacker, ?, ?, kind, amount}: only an amount above 0 (ordered).
        float const amount = *reinterpret_cast<float const*>(&words[6]);
        if (!(amount > 0.0f))
            return;
        DamageCause const kind = (DamageCause)words[5];
        if (kind < DamageCause::GUN || (kind > DamageCause::MISSILE_TORPEDO && kind != DamageCause::MINE))
            return;
        CSystemInfo* const system = FindSystemInfo(&words[1]);
        unsigned int victimType = 0;
        if (pub::SpaceObj::GetType(words[0], victimType) != 0)
            return;
        if (!IsGcsCommAllowed(GCS_EVENT_DAMAGED, system, words[2], words[0]))
            return;
        // Relative health (status not tested; a failure gives 0) below DAT_06fb5810 (1.0);
        // unordered fails.
        float health = 0.0f;
        pub::SpaceObj::GetRelativeHealth(words[0], health);
        if (!(health < 1.0f))
            return;
        RecordGcsComm(GCS_EVENT_DAMAGED, system, words[2], words[0]);
        CGcsCombatDamageEvent event;
        event.m_System = system;
        event.m_ObjectA = words[2];
        event.m_ObjectB = words[0];
        event.m_Type = GCS_EVENT_DAMAGED;
        event.m_Health = health;
        g_GcsConversations.QueueConversation(&event);
        return;
    }
    case Message::OBJECT_DESTROYED:
    {
        // {victim, killer, system, ?, flag}: with flag 1 the killer brags (type 7, B = 0) --
        // unless it is a player whose group feelings towards the NPC victim's faction are at
        // least -0.2 (DAT_06fb6218).
        if (words[4] != 1)
            return;
        CSystemInfo* const system = FindSystemInfo(&words[2]);
        CContentSpaceObj* const killer = system->FindShip(words[1]);
        CContentSpaceObj* const victim = system->FindShip(words[0]);
        if (killer == nullptr)
            return;
        if (victim != nullptr)
        {
            unsigned int killerID = killer->m_SpaceObjID;
            unsigned int victimID = victim->m_SpaceObjID;
            if (FindContentPlayerStateByShip(&killerID) != nullptr &&
                FindContentPlayerStateByShip(&victimID) == nullptr)
            {
                float feelings = 0.0f;
                unsigned int const victimGroup = victim->m_ReputationHandle->GetAffiliation();
                int const killerRep = killer->m_ReputationHandle->GetReputation();
                pub::Reputation::GetGroupFeelingsTowards(killerRep, victimGroup, feelings);
                if (feelings >= -0.2f)
                    return;
            }
        }
        if (!IsGcsCommAllowed(GCS_EVENT_KILLED, system, words[1], words[0]))
            return;
        CGcsCombatEvent event;
        event.m_System = system;
        event.m_ObjectA = words[1];
        event.m_ObjectB = 0;
        event.m_Type = GCS_EVENT_KILLED;
        g_GcsConversations.QueueConversation(&event);
        RecordGcsComm(GCS_EVENT_KILLED, system, words[1], words[0]);
        return;
    }
    case Message::COMBAT_STATE:
    {
        // {kind, A, B, system}: 0 engage (9), 1 / 2 no engage (0xb), 3 / 4 combat over
        // (0xa); anything else nothing.
        CSystemInfo* const system = FindSystemInfo(&words[3]);
        switch (words[0])
        {
        case pub::AI::CContentCallback::CSN_ENGAGE:
        {
            if (!IsGcsCommAllowed(GCS_EVENT_ENGAGE, system, words[1], words[2]))
                return;
            RecordGcsComm(GCS_EVENT_ENGAGE, system, words[1], words[2]);
            CGcsCombatEvent event;
            event.m_System = system;
            event.m_ObjectA = words[1];
            event.m_ObjectB = words[2];
            event.m_Type = GCS_EVENT_ENGAGE;
            g_GcsConversations.QueueConversation(&event);
            return;
        }
        case 1:
        case pub::AI::CContentCallback::CSN_NO_ENGAGE:
        {
            // Only a ship (type & 0x7f0000; GetType's status not tested, a failure gives 0).
            if (!IsGcsCommAllowed(GCS_EVENT_NO_ENGAGE, system, words[1], words[2]))
                return;
            unsigned int type = 0;
            pub::SpaceObj::GetType(words[1], type);
            if ((type & OBJ_SHIP_MASK) == 0)
                return;
            RecordGcsComm(GCS_EVENT_NO_ENGAGE, system, words[1], words[2]);
            CGcsCombatNoEngageEvent event;
            event.m_System = system;
            event.m_ObjectA = words[1];
            event.m_ObjectB = words[2];
            event.m_Type = GCS_EVENT_NO_ENGAGE;
            event.m_Reason = (int)words[0];
            g_GcsConversations.QueueConversation(&event);
            return;
        }
        case 3:
        case pub::AI::CContentCallback::CSN_COMBAT_OVER:
        {
            if (!IsGcsCommAllowed(GCS_EVENT_COMBAT_OVER, system, words[1], words[2]))
                return;
            RecordGcsComm(GCS_EVENT_COMBAT_OVER, system, words[1], words[2]);
            CGcsCombatOverEvent event;
            event.m_System = system;
            event.m_ObjectA = words[1];
            event.m_ObjectB = words[2];
            event.m_Type = GCS_EVENT_COMBAT_OVER;
            event.m_Reason = (int)words[0];
            g_GcsConversations.QueueConversation(&event);
            return;
        }
        default:
            return;
        }
    }
    case Message::COMBAT_DRIFT:
    {
        // {ship, system}: combat drift (0xd).
        CSystemInfo* const system = FindSystemInfo(&words[1]);
        if (!IsGcsCommAllowed(GCS_EVENT_DRIFT, system, words[0], 0))
            return;
        RecordGcsComm(GCS_EVENT_DRIFT, system, words[0], 0);
        CGcsCombatEvent event;
        event.m_System = system;
        event.m_ObjectA = words[0];
        event.m_ObjectB = 0;
        event.m_Type = GCS_EVENT_DRIFT;
        g_GcsConversations.QueueConversation(&event);
        return;
    }
    case Message::NPC_TURNED_HOSTILE:
    case Message::SHIP_IN_SIGHTS:
    {
        // {A, B, system}: 0x1003 help (0xc, sender FUN_06f70580) / 0x100e in sights (8,
        // ship_in_sights_event 06f34000).
        int const type =
            messageID == Message::NPC_TURNED_HOSTILE ? GCS_EVENT_HELP : GCS_EVENT_IN_SIGHTS;
        CSystemInfo* const system = FindSystemInfo(&words[2]);
        if (!IsGcsCommAllowed(type, system, words[0], words[1]))
            return;
        RecordGcsComm(type, system, words[0], words[1]);
        CGcsCombatEvent event;
        event.m_System = system;
        event.m_ObjectA = words[0];
        event.m_ObjectB = words[1];
        event.m_Type = type;
        g_GcsConversations.QueueConversation(&event);
        return;
    }
    case Message::FLEE_REQUEST:
    {
        // {ship, reason, system}: flight (0xe), sender request_flee_destination 06f34ce0.
        CSystemInfo* const system = FindSystemInfo(&words[2]);
        if (!IsGcsCommAllowed(GCS_EVENT_FLEE, system, words[0], 0))
            return;
        RecordGcsComm(GCS_EVENT_FLEE, system, words[0], 0);
        CGcsCombatFleeEvent event;
        event.m_System = system;
        event.m_ObjectA = words[0];
        event.m_ObjectB = 0;
        event.m_Type = GCS_EVENT_FLEE;
        event.m_Reason = (int)words[1];
        g_GcsConversations.QueueConversation(&event);
        return;
    }
    case Message::DAMAGE_REPUTATION:
    {
        // {0, A, B, system}: friendly fire (0xf), sender FUN_06f6ff90; a non-zero word 0 does
        // nothing.
        if (words[0] != 0)
            return;
        CSystemInfo* const system = FindSystemInfo(&words[3]);
        if (!IsGcsCommAllowed(GCS_EVENT_FRIENDLY_FIRE, system, words[1], words[2]))
            return;
        RecordGcsComm(GCS_EVENT_FRIENDLY_FIRE, system, words[1], words[2]);
        CGcsCombatEvent event;
        event.m_System = system;
        event.m_ObjectA = words[1];
        event.m_ObjectB = words[2];
        event.m_Type = GCS_EVENT_FRIENDLY_FIRE;
        g_GcsConversations.QueueConversation(&event);
        return;
    }
    case Message::FORMATION_LEADER_CHANGED:
    {
        // {new leader, old leader} as ship objects (sender 06f5e7eb): a SpacePop ship with
        // wingmen takes the lead (0x10).
        CContentShipBase* const* const ships = static_cast<CContentShipBase* const*>(parms);
        CSystemInfo* const system = ships[0]->GetSystem();
        if (!static_cast<CContentNpcShip*>(ships[0])->IsSpacePopShip())
            return;
        if (!HasFormationWingmen(ships[0]))
            return;
        if (!IsGcsCommAllowed(GCS_EVENT_LEADER_CHANGED, system, ships[0]->m_SpaceObjID, ships[1]->m_SpaceObjID))
            return;
        RecordGcsComm(GCS_EVENT_LEADER_CHANGED, system, ships[0]->m_SpaceObjID, ships[1]->m_SpaceObjID);
        CGcsCombatEvent event;
        event.m_System = system;
        event.m_ObjectA = ships[0]->m_SpaceObjID;
        event.m_ObjectB = ships[1]->m_SpaceObjID;
        event.m_Type = GCS_EVENT_LEADER_CHANGED;
        g_GcsConversations.QueueConversation(&event);
        return;
    }
    default:
        return;
    }
}

int CGcsCombatHandler::GetType() const
{
    // LAB_06ee9e10.
    return GCS_HANDLER_COMBAT;
}

namespace
{
    // The squared length the fidget handler sums on the x87 stack: z*z + y*y + x*x of a
    // float difference, in double and in that order.
    double FidgetLengthSquared(Vector const& difference)
    {
        return (double)difference.z * difference.z +
               (double)difference.y * difference.y +
               (double)difference.x * difference.x;
    }

    // rand() * DAT_06fb4448 (2^-15) in double, compared below the float Chance.
    bool IsRandBelow(float chance)
    {
        double const roll = (double)rand() * (1.0 / 32768.0);
        return roll < (double)chance;
    }
}

// DAT_06fcf0dc (static initializer 06eea880: 0x4abebc20).
float g_GcsFidgetRangeSquared = 6250000.0f;

void CGcsFidgetHandler::HandleMessage(pub::Controller::Message messageID, void const* parms)
{
    // LAB_06eea890. Parms is never read.
    (void)parms;
    if (messageID != pub::Controller::Message::HEARTBEAT)
        return;

    // The players handled this tick.
    std::vector<CContentPlayerState*> handled;
    std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& players =
        GetContentPlayerStates();
    for (std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator playerIt =
             players.begin();
         playerIt != players.end(); ++playerIt)
    {
        CContentPlayerState* const player = playerIt->second.get();
        if (player->m_ShipObject == nullptr)
            continue;
        if (std::find(handled.begin(), handled.end(), player) != handled.end())
            continue;
        if (!IsRandBelow(0.0083333338f)) // DAT_06fb6230 (1/120)
            continue;
        CContentPlayerShip* const playerShip = player->m_ShipObject;
        if (!IsGcsCommAllowed(GCS_EVENT_FIDGET, playerShip->GetSystem(), 0, playerShip->m_SpaceObjID))
            continue;

        // A local copy of the system's space objects.
        CSystemInfo* const system = playerShip->GetSystem();
        std::list<CContentSpaceObj*> objects;
        objects = system->m_SpaceObjs;

        // The candidates: SpacePop ships that lead their formation (+0x14c == 0) or fly
        // without one (+0x154 == -1) and are not busy.
        std::vector<CContentShipBase*> candidates;
        candidates.reserve(objects.size());
        for (std::list<CContentSpaceObj*>::iterator objIt = objects.begin(); objIt != objects.end();
             ++objIt)
        {
            if (!static_cast<CContentNpcShip*>(*objIt)->IsSpacePopShip())
                continue;
            CContentShipBase* const candidate = static_cast<CContentShipBase*>(*objIt);
            if (candidate->m_FormationSlot != 0 && candidate->m_FormationID != NO_FORMATION_ID)
                continue;
            if (candidate->IsInCombat())
                continue;
            candidates.insert(candidates.end(), 1, candidate);
        }

        Vector playerPosition;
        playerShip->GetPosition(&playerPosition);
        CContentShipBase* speaker = nullptr;
        // Random candidates until one speaks or none is left.
        while (!candidates.empty())
        {
            int const count = (int)candidates.size();
            int const index = (rand() * count) / 32768;
            std::vector<CContentShipBase*>::iterator pick = candidates.begin() + index;
            Vector pickPosition;
            (*pick)->GetPosition(&pickPosition);
            // Within 2500 m of the player; the difference is FUN_06eeaee0 (SubtractVectors).
            if (FidgetLengthSquared(SubtractVectors(playerPosition, pickPosition)) <
                (double)g_GcsFidgetRangeSquared)
            {
                // No member of its formation is busy. The members are freed before the flag
                // is tested and before the players walk below.
                bool busy = false;
                {
                    std::vector<CContentShipBase*> members;
                    CollectFormationMembers(&members, (*pick)->m_FormationID);
                    for (std::vector<CContentShipBase*>::iterator member = members.begin();
                         member != members.end(); ++member)
                    {
                        if ((*member)->IsInCombat())
                        {
                            busy = true;
                            break;
                        }
                    }
                }
                if (!busy)
                {
                    // It speaks; every player whose ship is within 2500 m of it counts as
                    // handled (retail's redundant second find at 06eeace8 is not reproduced).
                    speaker = *pick;
                    for (std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator
                             otherIt = players.begin();
                         otherIt != players.end(); ++otherIt)
                    {
                        CContentPlayerState* const other = otherIt->second.get();
                        if (std::find(handled.begin(), handled.end(), other) != handled.end())
                            continue;
                        if (other->m_ShipObject == nullptr)
                            continue;
                        Vector otherPosition;
                        other->m_ShipObject->GetPosition(&otherPosition);
                        // Here retail inlines the difference, rounding each component to
                        // float.
                        Vector difference;
                        difference.x = otherPosition.x - pickPosition.x;
                        difference.y = otherPosition.y - pickPosition.y;
                        difference.z = otherPosition.z - pickPosition.z;
                        if (!(FidgetLengthSquared(difference) <
                              (double)g_GcsFidgetRangeSquared))
                            continue;
                        handled.insert(handled.end(), 1, other);
                    }
                    break;
                }
            }
            // Too far or busy: the pick is erased.
            candidates.erase(pick);
        }

        if (speaker == nullptr)
            continue;

        RecordGcsComm(GCS_EVENT_FIDGET, playerShip->GetSystem(), speaker->m_SpaceObjID, playerShip->m_SpaceObjID);
        // Kind 2 below DAT_06fb6234 (1/30), else 1 below DAT_06fb6238 (0.2) of a second roll,
        // else 0. The result is dropped.
        CGcsFidgetEvent event;
        event.m_System = system;
        event.m_Ship = speaker;
        event.m_Kind = GCS_FIDGET_SIMPLE;
        if (IsRandBelow(0.033333335f))
        {
            event.m_Kind = GCS_FIDGET_RUMOR;
        }
        else
        {
            event.m_Kind = GCS_FIDGET_FORMATION_STATUS;
            if (!IsRandBelow(0.2f))
                event.m_Kind = GCS_FIDGET_SIMPLE;
        }
        g_GcsConversations.QueueConversation(&event);
    }
}

int CGcsFidgetHandler::GetType() const
{
    // LAB_06ee9660.
    return GCS_HANDLER_FIDGET;
}

// =======================================================================================
// Admission
// =======================================================================================

void __cdecl SetGcsDefaultInterval(double interval)
{
    // FUN_06eeba30.
    g_GcsDefaultInterval = interval;
}

void __cdecl SetGcsCategoryInterval(int category, float interval)
{
    // FUN_06eeba50: an existing key is kept.
    g_GcsCategoryIntervals.insert(std::make_pair(category, interval));
}

void __cdecl SetGcsCategoryChance(int category, float chance)
{
    // FUN_06eebb00.
    g_GcsCategoryChances.insert(std::make_pair(category, chance));
}

void __cdecl EnableGcsSpeakerCategory(int category)
{
    // FUN_06eebbb0.
    g_GcsSpeakerCategories.insert(std::make_pair(category, true));
}

void __cdecl EnableGcsListenerCategory(int category)
{
    // FUN_06eebc60.
    g_GcsListenerCategories.insert(std::make_pair(category, true));
}

bool __cdecl IsGcsCommAllowed(int category, CSystemInfo* system, unsigned int speaker,
                              unsigned int listener)
{
    // FUN_06eebd10. DAT_06fce368 == 0 (gcs_clamp on) refuses everything.
    if (ContentIsGcsClampEnabled())
        return false;

    // A speaker / listener that is not a SpacePop ship needs its category opened by
    // EnableGcsSpeakerCategory / EnableGcsListenerCategory.
    CContentSpaceObj* object = system->FindSpaceObj(speaker);
    if (object != nullptr && !static_cast<CContentNpcShip*>(object)->IsSpacePopShip() &&
        g_GcsSpeakerCategories.find(category) == g_GcsSpeakerCategories.end())
    {
        return false;
    }
    object = system->FindSpaceObj(listener);
    if (object != nullptr && !static_cast<CContentNpcShip*>(object)->IsSpacePopShip() &&
        g_GcsListenerCategories.find(category) == g_GcsListenerCategories.end())
    {
        return false;
    }

    // Categories 1..4 need the speaker (ship or solar NPC) with slot 1 false; a player
    // listener is then always allowed.
    if (category > 0 && category <= 4)
    {
        CContentSpaceObj* const speakerObject = system->FindShipOrSolar(speaker);
        if (speakerObject == nullptr)
            return false;
        if (CSolarNpc* const solarSpeaker = dynamic_cast<CSolarNpc*>(speakerObject))
        {
            if (solarSpeaker->IsInCombat())
                return false;
        }
        else if (static_cast<CContentShipBase*>(speakerObject)->IsNpcShip())
            return false;
        if (FindContentPlayerStateByShip(&listener) != nullptr)
            return true;
    }

    double const now = GetContentGameTime();
    Vector position;
    Matrix orientation;
    if (pub::SpaceObj::GetLocation(speaker != 0 ? speaker : listener, position, orientation) != 0)
        return false;

    // The newest remembered comm of the category within 10 km (squared distance below
    // DAT_06fb622c = 1e8).
    std::list<GcsRecentComm>& recent = g_GcsRecentComms[category];
    std::list<GcsRecentComm>::iterator nearObject = recent.begin();
    for (; nearObject != recent.end(); ++nearObject)
    {
        float const deltaX = nearObject->position.x - position.x;
        float const deltaY = nearObject->position.y - position.y;
        float const deltaZ = nearObject->position.z - position.z;
        double const lengthSquared = (double)deltaZ * deltaZ +
                                     (double)deltaY * deltaY +
                                     (double)deltaX * deltaX;
        if (lengthSquared < 100000000.0)
            break;
    }

    float chance = 1.0f;
    if (nearObject != recent.end())
    {
        // Too soon after it (interval strictly above the time since) refuses.
        double const recentTime = (double)nearObject->time;
        std::map<int, float>::iterator interval = g_GcsCategoryIntervals.find(category);
        float const minInterval = interval != g_GcsCategoryIntervals.end()
                                      ? interval->second
                                      : (float)g_GcsDefaultInterval;
        double const since = GetContentTimeDistance(&now, &recentTime);
        if ((double)minInterval > since)
            return false;
    }
    else
    {
        // An interval of exactly -1 (DAT_06fb6220) turns the category off.
        std::map<int, float>::iterator interval = g_GcsCategoryIntervals.find(category);
        double const minInterval = interval != g_GcsCategoryIntervals.end()
                                       ? (double)interval->second
                                       : g_GcsDefaultInterval;
        if (minInterval == -1.0)
            return false;
    }

    // rand() * 2^-15 below the category's chance (default 1.0).
    std::map<int, float>::iterator chanceIt = g_GcsCategoryChances.find(category);
    if (chanceIt != g_GcsCategoryChances.end())
        chance = chanceIt->second;
    double const roll = (double)rand() * (double)(1.0f / 32768.0f);
    return roll < (double)chance;
}

void __cdecl RecordGcsComm(int category, CSystemInfo* system, unsigned int speaker,
                           unsigned int listener)
{
    // FUN_06eeb920. The position starts at -0.1 (0xbdcccccd) and keeps it when GetLocation
    // fails (the result is not tested).
    GcsRecentComm comm;
    comm.system = system;
    comm.time = (float)GetContentGameTime();
    comm.position = {-0.1f, -0.1f, -0.1f};
    comm.speaker = speaker;
    comm.listener = listener;
    comm.Field_0x1c = -1;
    Matrix orientation;
    pub::SpaceObj::GetLocation(speaker != 0 ? speaker : listener, comm.position, orientation);

    // At most 10 per category, newest at the front.
    std::list<GcsRecentComm>& recent = g_GcsRecentComms[category];
    if (recent.size() == 10)
        recent.pop_back();
    recent.push_front(comm);
}
