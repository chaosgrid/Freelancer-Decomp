// The GCS voice line names and the conversation lines (CGcsLine, CGcsPlayerListLine and the 70
// CGcsLine* classes), declared in Gcs.h and GcsInternal.h. The conversations that speak them are
// in GcsConversations.cpp.
//
// Retail: Content.dll.

#include "GcsInternal.h"

#include "Bases/BaseDB.h"
#include "NPCs/ContentShipBase.h"
#include "Common/Archetype.h"
#include "Common/IObjInspect.h"
#include "Core/ContentPlayerState.h"
#include "SpaceSupport/ShipFormations.h"
#include "Core/RandomIndex.h"
#include "NPCs/FactionProps.h"
#include "Guides/Guides.h"
#include "Guides/GuidesInternal.h"
#include "NPCs/NpcNames.h"
#include "NPCs/ContentNpcShip.h"
#include "Universe/SystemInfo.h"
#include "Voices.h"
#include "Server/Pub.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>

// One below the string id of the first formation designation, so that a designation's id
// minus this value is its 1-based "gcs_refer_formationdesig_NN" number.
constexpr int FORMATION_DESIG_STRID_BASE = 0x304af;

// =======================================================================================
// Voice line names
// =======================================================================================

// Retail: 0x06eec2b0
void FormatTString64(FixedString<0x40>* out, char const* format, ...)
{
    // vsprintf unbounded as in retail (no caller formats more than 63 characters); the
    // clamped copy is FixedString::operator=.
    char buffer[0x40];
    va_list args;
    va_start(args, format);
    vsprintf(buffer, format, args);
    va_end(args);
    *out = buffer;
}

// Retail: 0x06eeb010
int __cdecl PickVoiceLine(char const* name, char const* suffix, unsigned int voiceID,
                          FixedString<0x40>* out)
{
    // Format "<name>_%02d%s".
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
            // x87 order kept: n as float and as double; the constants are 2^-15,
            // (double)(float)(pi/2), 1.0f and 0.5.
            float const countFloat = (float)count;
            double const countDouble = (double)count;
            double const spread = cos((double)rand() *
                                      (double)(1.0f / 32768.0f) * 1.5707963705062866);
            double const pick = floor(countDouble -
                                      spread * (double)(countFloat - 1.0f) + 0.5);
            FormatTString64(out, format.Data, (int)pick, suffix);
            return 0;
        }
        result = -3;
    }
    out->Clear();
    return result;
}

// Retail: 0x06eeaf10
FixedString<0x40> __cdecl MakeVoiceLineName(char const* name, char const* suffix,
                                        unsigned int voiceID)
{
    // PickVoiceLine returning the result instead of a status; both failure paths leave the
    // zero-initialised local.
    FixedString<0x40> result;
    PickVoiceLine(name, suffix, voiceID, &result);
    return result;
}

// Retail: 0x06eec1f0
FixedString<0x40> MakeTString64(char const* str)
{
    // {0, ""} first, then the clamped copy (FixedString::operator= semantics).
    FixedString<0x40> result;
    result.Clear();
    result = str;
    return result;
}

// Retail: 0x06eeb110
int __cdecl GetBaseMsgIDPrefix(unsigned int baseID, FixedString<0x40>* out)
{
    // Retail's null test of the prefix's chars cannot fire.
    CContentBase* const base = FindContentBaseInfo(&baseID);
    if (base == nullptr)
        return -4;
    *out = base->GetMsgIDPrefix().Data;
    return 0;
}

// Retail: 0x06eeb190
int __cdecl GetFactionMsgIDPrefix(unsigned int factionID, FixedString<0x40>* out)
{
    // GetBaseMsgIDPrefix with GetFactionProps.
    CFactionProps* const props = GetFactionProps(&factionID);
    if (props == nullptr)
        return -4;
    *out = props->GetMsgIDPrefix().Data;
    return 0;
}

// Retail: 0x06eeb210
FixedString<0x40> __cdecl MakeObjectReferenceName(int kind, CContentSpaceObj* object,
                                              char const* suffix)
{
    // For an NPC ship the reputation handle is the NPC's name reputation.
    FixedString<0x40> result;
    result.Clear();
    switch (kind)
    {
    case GCS_OBJECT_REFERENCE_BUSINESS:
    {
        // By guide type (trade a trader; patrol path, wander and patrol guide a patrol; others
        // nothing), plural with formation wingmen, then the faction's legality ("_leg" /
        // "_ill").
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
        unsigned int affiliation = object->ReputationHandle->GetAffiliation();
        CFactionProps* const props = GetFactionProps(&affiliation);
        result.Append(props->Legality == FACTION_LEGALITY_LAWFUL ? "_leg" : "_ill");
        return result;
    }
    case GCS_OBJECT_REFERENCE_FORMATION_DESIG:
    {
        if (static_cast<CContentShipBase*>(object)->IsNpcShip())
        {
            int value = 0;
            if (!static_cast<CNpcNameReputation*>(object->ReputationHandle)
                     ->GetFormationDesig(&value))
                return result;
            FormatTString64(&result, "gcs_refer_formationdesig_%02d",
                            value - FORMATION_DESIG_STRID_BASE);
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
            if (!static_cast<CNpcNameReputation*>(object->ReputationHandle)
                     ->GetFormationDesigNumber(&value))
                return result;
            if (suffix != nullptr)
                FormatTString64(&result, "gcs_misc_number_%d%s", value, suffix);
            else
                FormatTString64(&result, "gcs_misc_number_%d", value);
            return result;
        }
        // A player: unsigned (player id - 1) % 20 + 1; the state is not null-tested.
        unsigned int shipID = object->SpaceObjID;
        CContentPlayerState* const player = FindContentPlayerStateByShip(&shipID);
        FormatTString64(&result, "gcs_misc_number_%d", (player->GetPlayerID() - 1) % 20 + 1);
        return result;
    }
    case GCS_OBJECT_REFERENCE_ROLLED_NUMBER:
    {
        // The NPC's rolled value (the call's result is not read); a player gets 1 (the
        // player lookup is called, its result dropped).
        if (static_cast<CContentShipBase*>(object)->IsNpcShip())
        {
            int value = 0;
            static_cast<CNpcNameReputation*>(object->ReputationHandle)->RollNameValue(&value);
            FormatTString64(&result, "gcs_misc_number_%d-", value);
            return result;
        }
        unsigned int shipID = object->SpaceObjID;
        FindContentPlayerStateByShip(&shipID);
        FormatTString64(&result, "gcs_misc_number_%d-", 1);
        return result;
    }
    default:
        return result;
    }
}

// Retail: 0x06eeb730
FixedString<0x40> __cdecl MakeObjectLocationName(unsigned int spaceObjID)
{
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
        // The GetBaseMsgIDPrefix step (no base -> empty).
        CContentBase* const base = FindContentBaseInfo(&baseID);
        if (base != nullptr)
            result = base->GetMsgIDPrefix().Data;
    }
    result.Append("-");
    return result;
}

// Retail: 0x06eeb870
bool __cdecl HasFormationWingmen(CContentSpaceObj* ship)
{
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, static_cast<CContentShipBase*>(ship)->GetFormationID());
    return members.size() > 1;
}

// Retail: 0x06eeb590
void __cdecl MakeNumberNames(int number, char const* suffix, std::vector<FixedString<0x40>>* out)
{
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
    // The first (least significant) digit gets suffix; each name is inserted at the front.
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

// Retail: 0x06eec0c0
FixedString<0x40> __cdecl MakeDockApproachName(unsigned int dockType, char const* suffix)
{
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

// Retail: 0x06eec030
FixedString<0x40> __cdecl MakeFleeReasonName(int reason, unsigned int voiceID)
{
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

// Retail: 0x06eeb900
bool __cdecl IsSpaceObjIDMultipleOf5(CContentSpaceObj* object)
{
    return object->SpaceObjID % 5 == 0;
}

// =======================================================================================
// Lines
// =======================================================================================

CGcsLine::CGcsLine(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener)
    : Speaker(inSpeaker)
    , Listener(inListener)
    , VoiceID(0)
    , CostumeID(0)
    , System(inSystem)
    , PermutationIDs(0)
    , CaptionIDs(0)
{
}

// Retail: 0x06ed61d0
CGcsLine::~CGcsLine()
{
    // The text buffer is freed.
}

// Retail: 0x06ed6780
bool CGcsLine::CanPlay()
{
    return PermutationIDs != 0 && System != nullptr && System->FindShipOrSolar(Speaker) != nullptr &&
           !TextIDs.empty();
}

// Retail: 0x06ed6a40
void CGcsLine::Play()
{
    // The texts go into a 16-dword stack array; retail has no bound and no line ctor adds
    // more than eleven texts (CGcsLineScanAnnounce reserves eleven).
    unsigned int texts[16];
    int const textCount = (int)TextIDs.size();
    for (int index = 0; index < textCount; ++index)
        texts[index] = TextIDs[index];
    if (CostumeID != 0)
    {
        Costume commCostume;
        commCostume.PartIDs[0] = 0;
        commCostume.PartIDs[1] = 0;
        commCostume.PartIDs[2] = 0;
        commCostume.PartIDs[3] = 0;
        commCostume.AccessoryCount = 0;
        pub::GF::GetCostumeByID(CostumeID, commCostume);
        SendSpaceComm(System, Speaker, Listener, texts, &textCount, VoiceID, CaptionIDs,
                      &commCostume, PermutationIDs, 0.5f, true);
    }
    else
    {
        SendSpaceComm(System, Speaker, Listener, texts, &textCount, VoiceID, CaptionIDs,
                      nullptr, PermutationIDs, 0.5f, true);
    }

    // Outside single player: a delayed "line done" after duration + 1.25 s.
    if (pub::SinglePlayer())
        return;
    GcsDelayedMessage entry;
    entry.Delay = (float)((double)GetDuration() + 1.25);
    entry.SystemID = System->GetSystemID();
    entry.Speaker = Speaker;
    entry.Listener = Listener;
    entry.LastTextID = TextIDs.back();
    entry.Elapsed = 0.0f;
    g_GcsConversations.AppendDelayedMessage(entry);
}

// Retail: 0x06ed67c0
bool CGcsLine::IsDone(pub::Controller::CommCompleteMessage const* done)
{
    return System->GetSystemID() == done->SystemID && Listener == done->ListenerID &&
           Speaker == done->SpeakerID && TextIDs.back() == done->LastTextID;
}

// Retail: 0x06ed69c0
float CGcsLine::GetDuration()
{
    // The speaker's voice when VoiceID is 0 (into a local, the field keeps 0).
    unsigned int voice = VoiceID;
    if (voice == 0)
        pub::SpaceObj::GetVoiceID(Speaker, voice);
    float sum = 0.0f;
    for (std::vector<unsigned int>::iterator it = TextIDs.begin(); it != TextIDs.end(); ++it)
    {
        // -1.0f = unknown -> 5.0f for the whole line; the sum is rounded to float each step.
        float const duration = FindVoiceLineDuration(&voice, &*it);
        if (duration == -1.0f)
            return 5.0f;
        sum = (float)((double)duration + (double)sum);
    }
    return sum;
}

// Retail: 0x06ed6800
void CGcsLine::AddText(FixedString<0x40> name)
{
    unsigned int const textID = pub::GetNicknameID(name.Data);
    TextIDs.insert(TextIDs.end(), 1, textID);
}

bool CGcsLine::HasVoiceRoles(unsigned int roles)
{
    pub::SpaceObj::GetVoiceID(Speaker, VoiceID);
    VoiceProperties* const voice = FindVoiceProperties(&VoiceID);
    if (voice == nullptr || !voice->SupportsRoles(roles))
    {
        System = nullptr;
        return false;
    }
    return true;
}

void CGcsLine::PushText(char const* name)
{
    unsigned int const textID = pub::GetNicknameID(name);
    TextIDs.insert(TextIDs.end(), 1, textID);
}

void CGcsLine::BuildSingleVoiceLine(unsigned int roles, char const* name)
{
    // rand() / 32768 is always 0 for the CRT's 15-bit rand, kept as in retail.
    if (!HasVoiceRoles(roles))
        return;
    if (rand() / 32768 != 0)
        return;
    BeginText(1);
    PushText(MakeVoiceLineName(MakeTString64(name).Data, "-", VoiceID).Data);
}

// =======================================================================================
// Player list line
// =======================================================================================

// Retail: 0x06ed6180
CGcsPlayerListLine::CGcsPlayerListLine(CSystemInfo* inSystem)
    : CGcsCloneableLine(inSystem, 0, 0)
{
}

// Retail: 0x06ed6710
bool CGcsPlayerListLine::CanPlay()
{
    // The first player whose state has a ship object decides.
    for (std::vector<unsigned int>::iterator it = m_PlayerIDs.begin(); it != m_PlayerIDs.end(); ++it)
    {
        CContentPlayerState* const state = FindContentPlayerState(*it);
        if (state == nullptr || state->GetShipObject() == nullptr)
            continue;
        if (Speaker != 0 && pub::SpaceObj::ExistsAndAlive(Speaker) != 0)
            return false;
        return !TextIDs.empty();
    }
    return false;
}

// Retail: 0x06ed6200
void CGcsPlayerListLine::Play()
{
    // Same unbounded 16-dword text array as CGcsLine::Play.
    unsigned int texts[16];
    int const copyCount = (int)TextIDs.size();
    for (int index = 0; index < copyCount; ++index)
        texts[index] = TextIDs[index];

    // The costume is fetched once.
    Costume commCostume;
    Costume const* commCostumePtr = nullptr;
    if (CostumeID != 0)
    {
        commCostume.PartIDs[0] = 0;
        commCostume.PartIDs[1] = 0;
        commCostume.PartIDs[2] = 0;
        commCostume.PartIDs[3] = 0;
        commCostume.AccessoryCount = 0;
        pub::GF::GetCostumeByID(CostumeID, commCostume);
        commCostumePtr = &commCostume;
    }

    // System is overwritten with each player's system record. lastState is cleared when a
    // state has no ship, but not when it is missing.
    CContentPlayerState* lastState = nullptr;
    for (std::vector<unsigned int>::iterator it = m_PlayerIDs.begin(); it != m_PlayerIDs.end(); ++it)
    {
        lastState = FindContentPlayerState(*it);
        if (lastState == nullptr)
            continue;
        if (lastState->GetShipObject() == nullptr)
        {
            lastState = nullptr;
            continue;
        }
        System = lastState->GetSystemRecord();
        int const textCount = (int)TextIDs.size();
        SendSpaceComm(System, Speaker, lastState->GetShipID(), texts, &textCount, VoiceID,
                      CaptionIDs, commCostumePtr, PermutationIDs, 0.0f, false);
    }

    // Outside single player, with a last player: the delayed "line done" for its ship.
    if (pub::SinglePlayer() || lastState == nullptr)
        return;
    GcsDelayedMessage entry;
    entry.Delay = (float)((double)GetDuration() + 1.25);
    entry.Listener = lastState->GetShipID();
    entry.SystemID = System->GetSystemID();
    entry.Speaker = Speaker;
    entry.LastTextID = TextIDs.back();
    entry.Elapsed = 0.0f;
    g_GcsConversations.AppendDelayedMessage(entry);
}

// Retail: 0x06ed6560
bool CGcsPlayerListLine::IsDone(pub::Controller::CommCompleteMessage const* done)
{
    // The listener's ship lookup is repeated for every player id.
    for (std::vector<unsigned int>::iterator it = m_PlayerIDs.begin(); it != m_PlayerIDs.end(); ++it)
    {
        CContentPlayerState* const state = FindContentPlayerStateByShip(&done->ListenerID);
        if (state != nullptr && state->GetPlayerID() == *it && Speaker == done->SpeakerID &&
            TextIDs.back() == done->LastTextID)
            return true;
    }
    return false;
}

// Retail: 0x06ed65c0
CGcsCloneableLine* CGcsPlayerListLine::Clone()
{
    return new CGcsPlayerListLine(*this);
}

// Helpers local to this file.
namespace
{
    // The faction step of the line ctors: the ship's faction prefix,
    // "gcs_refer_faction_player" when the faction has no record, then "_short".
    FixedString<0x40> MakeShortFactionName(CContentSpaceObj* ship)
    {
        FixedString<0x40> name;
        name.Clear();
        if (GetFactionMsgIDPrefix(ship->ReputationHandle->GetAffiliation(), &name) != 0)
            name = "gcs_refer_faction_player";
        name.Append("_short");
        return name;
    }

    // The singular / plural step of the guide lines: "_p" with formation wingmen, else "_s";
    // the third "%s" is "".
    FixedString<0x40> MakeFormationVoiceLineName(CContentSpaceObj* ship, char const* name,
                                             char const* suffix, unsigned int voiceID)
    {
        bool const plural = HasFormationWingmen(ship);
        FixedString<0x40> format;
        format.Clear();
        FormatTString64(&format, "%s%s%s", name, plural ? "_p" : "_s", "");
        return MakeVoiceLineName(format.Data, suffix, voiceID);
    }

    // The system step of the jump gate lines; the prefix status is ignored.
    FixedString<0x40> MakeSystemPrefixName(unsigned int systemID)
    {
        FixedString<0x40> name;
        name.Clear();
        pub::TranslateSystemToMsgIDPrefix(systemID, name);
        name.Append("-");
        return name;
    }
} // namespace

// The guide of an NPC ship (the callers only reach it for ships whose guide type they
// tested). Declared in GcsInternal.h: the conversations use it too.
CContentGuide* GetShipGuide(CContentSpaceObj* ship)
{
    return static_cast<CContentNpcShip*>(ship)->GetGuide();
}

// ---------------------------------------------------------------------------------------
// Line classes
// ---------------------------------------------------------------------------------------

// Retail: 0x06ed9330
CGcsLineLaunchClearance::CGcsLineLaunchClearance(CSystemInfo* inSystem, unsigned int inSpeaker,
                                                 unsigned int inListener,
                                                 unsigned int terminalType)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    if (!HasVoiceRoles(VOICE_ROLE_DOCKREQUEST_DOCK))
        return;
    // The listener's ship is not null-tested; rand() / 32768 is always 0 (15-bit CRT rand).
    CContentSpaceObj* const ship = System->FindShip(Listener);
    if (rand() / 32768 != 0)
        return;
    BeginText(9);

    PushText(MakeShortFactionName(ship).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, ship, nullptr).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, nullptr).Data);
    PushText("gcs_misc_dash");
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_ROLLED_NUMBER, ship, nullptr).Data);
    PushText("gcs_misc_thisis+");

    // The dock's own place (MakeObjectLocationName): an empty name's id is still added.
    PushText(MakeObjectLocationName(Speaker).Data);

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
    PushText(MakeVoiceLineName(clearance, "-", VoiceID).Data);

    AddText(MakeVoiceLineName(MakeTString64("gcs_misc_wellwish").Data, "-", VoiceID));
}

// Retail: 0x06edf7a0
CGcsLineAck::CGcsLineAck(CSystemInfo* inSystem, unsigned int inSpeaker,
                         unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    if (!HasVoiceRoles(VOICE_ROLE_MISC_CHATTER))
        return;
    if (rand() / 32768 != 0)
        return;
    BeginText(1);
    PushText(MakeVoiceLineName("gcs_misc_ack", "-", VoiceID).Data);
}

// Retail: 0x06ed6dd0
CGcsLineDockRequest::CGcsLineDockRequest(CSystemInfo* inSystem, unsigned int inSpeaker,
                                         unsigned int inListener, unsigned int dockType)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    if (!HasVoiceRoles(VOICE_ROLE_DOCKREQUEST_DOCKER))
        return;
    // The speaker's own ship (not null-tested); the dock's lookup is unused.
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    System->FindShipOrSolar(Listener);
    if (rand() / 32768 != 0)
        return;
    BeginText(10);

    PushText("gcs_misc_thisis+");
    PushText(MakeShortFactionName(ship).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, ship, nullptr).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, nullptr).Data);
    PushText("gcs_misc_dash");
    // Retail repeats GCS_OBJECT_REFERENCE_NUMBER here where the other lines have
    // GCS_OBJECT_REFERENCE_ROLLED_NUMBER.
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, nullptr).Data);
    PushText("gcs_misc_to");
    PushText(MakeObjectLocationName(Listener).Data);
    PushText(MakeVoiceLineName("gcs_dockrequest_request", "+", VoiceID).Data);
    AddText(MakeDockApproachName(dockType, "-"));
}

// Retail: 0x06ed72e0
CGcsLineDockHostile::CGcsLineDockHostile(CSystemInfo* inSystem, unsigned int inSpeaker,
                                         unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    if (!HasVoiceRoles(VOICE_ROLE_DOCKREQUEST_DOCK))
        return;
    if (rand() / 32768 != 0)
        return;
    BeginText(1);
    PushText(MakeVoiceLineName("gcs_dockrequest_responsehostile", "-", VoiceID).Data);
}

// Retail: 0x06ed74d0
CGcsLineDockGranted::CGcsLineDockGranted(CSystemInfo* inSystem, unsigned int inSpeaker,
                                         unsigned int inListener, unsigned int dockType,
                                         int dockIndex)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // The ship's lookup is unused. No rand() test.
    if (!HasVoiceRoles(VOICE_ROLE_DOCKREQUEST_DOCK))
        return;
    System->FindShip(Listener);
    if (dockType == TERM_RING)
    {
        // Landing.
        BeginText(6);
        PushText(MakeVoiceLineName("gcs_misc_ack", "-", VoiceID).Data);
        PushText("gcs_dockrequest_yourrequest+");
        PushText("gcs_dockrequest_toland");
        PushText(MakeVoiceLineName("gcs_dockrequest_granted", "-", VoiceID).Data);
        PushText(MakeVoiceLineName("gcs_dockrequest_proceed", "+", VoiceID).Data);
        PushText("gcs_dockrequest_toland-");
        return;
    }
    if (dockIndex <= 0x14)
    {
        // A terminal up to 20, its number (DockIndex + 1) at the end.
        BeginText(7);
        PushText(MakeVoiceLineName("gcs_misc_ack", "-", VoiceID).Data);
        PushText("gcs_dockrequest_yourrequest+");
        PushText(MakeDockApproachName(dockType, "").Data);
        PushText(MakeVoiceLineName("gcs_dockrequest_granted", "-", VoiceID).Data);
        PushText(MakeVoiceLineName("gcs_dockrequest_proceed", "+", VoiceID).Data);
        PushText(MakeDockApproachName(dockType, "_number").Data);
        FixedString<0x40> number;
        number.Clear();
        FormatTString64(&number, "gcs_misc_number_%d%s", dockIndex + 1, "-");
        PushText(number.Data);
        return;
    }
    // A terminal above 20, its number digit by digit (two digits).
    BeginText(8);
    PushText(MakeVoiceLineName("gcs_misc_ack", "-", VoiceID).Data);
    PushText("gcs_dockrequest_yourrequest+");
    PushText(MakeDockApproachName(dockType, "").Data);
    AddText(MakeVoiceLineName(MakeTString64("gcs_dockrequest_granted").Data, "-", VoiceID));
    AddText(MakeVoiceLineName(MakeTString64("gcs_dockrequest_proceed").Data, "+", VoiceID));
    AddText(MakeDockApproachName(dockType, "_number"));
    // The first two names are read without a size test (DockIndex + 1 > 21 has two digits
    // or more).
    std::vector<FixedString<0x40>> digits;
    MakeNumberNames(dockIndex + 1, "-", &digits);
    AddText(digits[0]);
    AddText(digits[1]);
}

// Retail: 0x06ed7dc0
CGcsLineDockStandby::CGcsLineDockStandby(CSystemInfo* inSystem, unsigned int inSpeaker,
                                         unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    if (!HasVoiceRoles(VOICE_ROLE_DOCKREQUEST_DOCK))
        return;
    if (rand() / 32768 != 0)
        return;
    BeginText(4);
    PushText(MakeVoiceLineName("gcs_misc_ack", "-", VoiceID).Data);
    PushText(MakeVoiceLineName("gcs_dockrequest_standby", "-", VoiceID).Data);
    PushText(MakeVoiceLineName("gcs_dockrequest_delayedreason", "-", VoiceID).Data);
    PushText(MakeVoiceLineName("gcs_dockrequest_willbecleared", "-", VoiceID).Data);
}

// Retail: 0x06ed80d0
CGcsLineDockDenied::CGcsLineDockDenied(CSystemInfo* inSystem, unsigned int inSpeaker,
                                       unsigned int inListener, unsigned int dockType)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    if (!HasVoiceRoles(VOICE_ROLE_DOCKREQUEST_DOCK))
        return;
    if (rand() / 32768 != 0)
        return;
    BeginText(5);
    PushText(MakeVoiceLineName("gcs_misc_ack", "-", VoiceID).Data);
    PushText("gcs_dockrequest_yourrequest+");
    PushText(MakeDockApproachName(dockType, "").Data);
    PushText(MakeVoiceLineName("gcs_dockrequest_denied", "-", VoiceID).Data);
    PushText(MakeVoiceLineName("gcs_dockrequest_nofit", "-", VoiceID).Data);
}

// Retail: 0x06ed8450
CGcsLineDockNowCleared::CGcsLineDockNowCleared(CSystemInfo* inSystem, unsigned int inSpeaker,
                                               unsigned int inListener, unsigned int dockType)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // The ship is not null-tested.
    if (!HasVoiceRoles(VOICE_ROLE_DOCKREQUEST_DOCK))
        return;
    CContentSpaceObj* const ship = System->FindShip(Listener);
    if (rand() / 32768 != 0)
        return;
    BeginText(7);
    PushText(MakeShortFactionName(ship).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, ship, nullptr).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, nullptr).Data);
    PushText("gcs_misc_dash");
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_ROLLED_NUMBER, ship, nullptr).Data);
    PushText(MakeVoiceLineName("gcs_dockrequest_nowcleared", "+", VoiceID).Data);
    AddText(MakeDockApproachName(dockType, "-"));
}

// Retail: 0x06ed8810
CGcsLineJumpGateOpen::CGcsLineJumpGateOpen(CSystemInfo* inSystem, unsigned int inSpeaker,
                                           unsigned int inListener, unsigned int targetSystem)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    if (!HasVoiceRoles(VOICE_ROLE_DOCKREQUEST_DOCKER))
        return;
    if (rand() / 32768 != 0)
        return;
    BeginText(3);
    PushText(MakeVoiceLineName("gcs_dockrequest_jumpgateopen", "-", VoiceID).Data);
    PushText(MakeVoiceLineName("gcs_dockrequest_goingto", "+", VoiceID).Data);
    PushText(MakeSystemPrefixName(targetSystem).Data);
}

// Retail: 0x06ed8ac0
CGcsLineJumpGateDelayed::CGcsLineJumpGateDelayed(CSystemInfo* inSystem, unsigned int inSpeaker,
                                                 unsigned int inListener,
                                                 unsigned int targetSystem)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    if (!HasVoiceRoles(VOICE_ROLE_DOCKREQUEST_DOCKER))
        return;
    if (rand() / 32768 != 0)
        return;
    BeginText(2);
    PushText(MakeVoiceLineName("gcs_dockrequest_jumpgatedelayed", "-", VoiceID).Data);
    PushText(MakeSystemPrefixName(targetSystem).Data);
}

// Retail: 0x06ed8d20
CGcsLineJumpGateOpenAfterDelay::CGcsLineJumpGateOpenAfterDelay(CSystemInfo* inSystem,
                                                               unsigned int inSpeaker,
                                                               unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    BuildSingleVoiceLine(VOICE_ROLE_DOCKREQUEST_DOCKER, "gcs_dockrequest_jumpgateopenafterdelay");
}

// Retail: 0x06ed8f10
CGcsLineTradeLaneStart::CGcsLineTradeLaneStart(CSystemInfo* inSystem, unsigned int inSpeaker,
                                               unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    BuildSingleVoiceLine(VOICE_ROLE_DOCKREQUEST_DOCKER, "gcs_dockrequest_tradelanestart");
}

// Retail: 0x06ed9100
CGcsLineThisOurStop::CGcsLineThisOurStop(CSystemInfo* inSystem, unsigned int inSpeaker,
                                         unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    if (!HasVoiceRoles(VOICE_ROLE_DOCKREQUEST_DOCKER))
        return;
    if (rand() / 32768 != 0)
        return;
    BeginText(2);
    PushText(MakeVoiceLineName("gcs_dockrequest_thisourstop", "-", VoiceID).Data);
    PushText(MakeVoiceLineName("gcs_dockrequest_thankshelp", "-", VoiceID).Data);
}

// Retail: 0x06ed97e0
CGcsLineDockHail::CGcsLineDockHail(CSystemInfo* inSystem, unsigned int inSpeaker,
                                   unsigned int inListener, float attitude)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // The ship is not null-tested.
    if (!HasVoiceRoles(VOICE_ROLE_HAIL_DOCK))
        return;
    CContentShipBase* const ship = static_cast<CContentShipBase*>(System->FindShip(Listener));

    // An attitude at or below -0.6, or unordered, refuses; no rand() test on that side.
    if (!(attitude > -0.6f))
    {
        BeginText(4);
        PushText("gcs_dockhail_dock_incoming+");
        FixedString<0x40> shipPrefix;
        shipPrefix.Clear();
        pub::TranslateShipToMsgIDPrefix(ship->GetShipArchID(), shipPrefix);
        AddText(shipPrefix);
        AddText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_BUSINESS, ship, nullptr));
        AddText(MakeVoiceLineName(MakeTString64("gcs_dhail_nopermission").Data, "-", VoiceID));
        return;
    }

    int const pick = RandomIndex(2);
    if (pick == 1)
    {
        BeginText(7);
        PushText("gcs_dockhail_dock_incoming+");
        FixedString<0x40> shipPrefix;
        shipPrefix.Clear();
        pub::TranslateShipToMsgIDPrefix(ship->GetShipArchID(), shipPrefix);
        PushText(shipPrefix.Data);
        PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_BUSINESS, ship, nullptr).Data);
        PushText("gcs_misc_thisis+");
        PushText(MakeObjectLocationName(Speaker).Data);
        PushText(MakeVoiceLineName("gcs_dockhail_dock_hailmethod", "-", VoiceID).Data);
        PushText(MakeVoiceLineName("gcs_dockhail_dock_idreq", "-", VoiceID).Data);
        return;
    }
    if (pick != 0)
        return;
    BeginText(6);
    PushText("gcs_misc_thisis+");
    PushText(MakeObjectLocationName(Speaker).Data);
    PushText("gcs_misc_to");
    FixedString<0x40> shipPrefix;
    shipPrefix.Clear();
    pub::TranslateShipToMsgIDPrefix(ship->GetShipArchID(), shipPrefix);
    PushText(shipPrefix.Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_BUSINESS, ship, nullptr).Data);
    PushText(MakeVoiceLineName("gcs_dockhail_dock_idreq", "-", VoiceID).Data);
}

// Retail: 0x06ed9f70
CGcsLineDockHailReceived::CGcsLineDockHailReceived(CSystemInfo* inSystem, unsigned int inSpeaker,
                                                   unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // The ship is not null-tested; no rand() test.
    if (!HasVoiceRoles(VOICE_ROLE_HAIL_DOCK))
        return;
    CContentSpaceObj* const ship = System->FindShip(Listener);
    BeginText(5);
    PushText(MakeVoiceLineName("gcs_dockhail_dock_transreceived", "+", VoiceID).Data);
    PushText(MakeShortFactionName(ship).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, ship, nullptr).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, "-").Data);
    PushText(MakeVoiceLineName("gcs_dockhail_dock_whereheaded", "+", VoiceID).Data);
}

// Retail: 0x06eda290
CGcsLineHaileeDataSubmit::CGcsLineHaileeDataSubmit(CSystemInfo* inSystem, unsigned int inSpeaker,
                                                   unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // The speaker's own ship.
    if (!HasVoiceRoles(VOICE_ROLE_HAIL_HAILEE))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    if (rand() / 32768 != 0)
        return;
    BeginText(5);
    PushText("gcs_misc_thisis+");
    // Retail calls GetFactionProps directly here; same outcome as GetFactionMsgIDPrefix.
    PushText(MakeShortFactionName(ship).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, ship, nullptr).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, "-").Data);
    PushText(MakeVoiceLineName("gcs_dockhail_hailee_datasubmit", "-", VoiceID).Data);
}

// Retail: 0x06eda5a0
CGcsLineHaileeAngry::CGcsLineHaileeAngry(CSystemInfo* inSystem, unsigned int inSpeaker,
                                         unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    BuildSingleVoiceLine(VOICE_ROLE_HAIL_HAILEE, "gcs_dhail_angry_response");
}

// Retail: 0x06eda790
CGcsLineGoingTo::CGcsLineGoingTo(CSystemInfo* inSystem, unsigned int inSpeaker,
                                 unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // The speaker's ship.
    if (!HasVoiceRoles(VOICE_ROLE_HAIL_HAILEE))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    if (rand() / 32768 != 0)
        return;
    BeginText(2);
    PushText(MakeFormationVoiceLineName(ship, "gcs_misc_goingto", "+", VoiceID).Data);
    // The guide's second target (GetTargets), its place.
    unsigned int targetID1 = 0;
    unsigned int targetID2 = 0;
    CContentBase* targetBase1 = nullptr;
    CContentBase* targetBase2 = nullptr;
    GetShipGuide(ship)->GetTargets(&targetID1, &targetID2, &targetBase1, &targetBase2);
    PushText(MakeObjectLocationName(targetID2).Data);
}

// Retail: 0x06edab00
CGcsLinePatrolIDHome::CGcsLinePatrolIDHome(CSystemInfo* inSystem, unsigned int inSpeaker,
                                           unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // The speaker's ship.
    if (!HasVoiceRoles(VOICE_ROLE_HAIL_HAILEE))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    if (rand() / 32768 != 0)
        return;
    BeginText(2);
    PushText(MakeFormationVoiceLineName(ship, "gcs_patrol_idhome", "+", VoiceID).Data);
    // The guide's first target (GetTargets), its place.
    unsigned int targetID1 = 0;
    unsigned int targetID2 = 0;
    CContentBase* targetBase1 = nullptr;
    CContentBase* targetBase2 = nullptr;
    GetShipGuide(ship)->GetTargets(&targetID1, &targetID2, &targetBase1, &targetBase2);
    PushText(MakeObjectLocationName(targetID1).Data);
}

// Retail: 0x06edae70
CGcsLinePatrolStatus::CGcsLinePatrolStatus(CSystemInfo* inSystem, unsigned int inSpeaker,
                                           unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    if (!HasVoiceRoles(VOICE_ROLE_HAIL_HAILEE))
        return;
    // The ship is not null-tested; callers only get here for GUIDE_TYPE_PATROL_PATH. No
    // rand() test in either branch.
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    int const pointsToGo = static_cast<CPatrolGuide*>(GetShipGuide(ship))->GetPathPointsToGo();
    if (pointsToGo == 0)
    {
        BeginText(1);
        PushText(MakeFormationVoiceLineName(ship, "gcs_patrol_finished", "-", VoiceID).Data);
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
    PushText(number.Data);
    PushText(pointsToGo == 1 ? "gcs_patrol_morewptogo-" : "gcs_patrol_morewpstogo-");
}

// Retail: 0x06edb260
CGcsLineTradeStatus::CGcsLineTradeStatus(CSystemInfo* inSystem, unsigned int inSpeaker,
                                         unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // The speaker's ship.
    if (!HasVoiceRoles(VOICE_ROLE_HAIL_HAILEE))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    if (rand() / 32768 != 0)
        return;
    BeginText(4);

    // The trade guide's trade good, else its return good.
    CTradeGuide* const guide = static_cast<CTradeGuide*>(GetShipGuide(ship));
    unsigned int const tradeGood = guide->GetTradeGood();
    char const* preposition = nullptr;
    FixedString<0x40> goodPrefix;
    if (tradeGood != 0)
    {
        PushText(MakeFormationVoiceLineName(ship, "gcs_trade_carrying", "+", VoiceID).Data);
        goodPrefix.Clear();
        pub::TranslateGoodToMsgIDPrefix(tradeGood, goodPrefix);
        PushText(goodPrefix.Data);
        preposition = "gcs_misc_to";
    }
    else
    {
        unsigned int const returnGood = guide->GetReturnGood();
        if (returnGood == 0)
        {
            System = nullptr;
            return;
        }
        PushText(MakeFormationVoiceLineName(ship, "gcs_trade_wanttoget", "+", VoiceID).Data);
        goodPrefix.Clear();
        pub::TranslateGoodToMsgIDPrefix(returnGood, goodPrefix);
        PushText(goodPrefix.Data);
        preposition = "gcs_misc_from";
    }
    PushText(preposition);

    // The guide's second target (GetTargets).
    unsigned int targetID1 = 0;
    unsigned int targetID2 = 0;
    CContentBase* targetBase1 = nullptr;
    CContentBase* targetBase2 = nullptr;
    GetShipGuide(ship)->GetTargets(&targetID1, &targetID2, &targetBase1, &targetBase2);
    AddText(MakeObjectLocationName(targetID2));
}

// Retail: 0x06edb720
CGcsLineTradeIDHome::CGcsLineTradeIDHome(CSystemInfo* inSystem, unsigned int inSpeaker,
                                         unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // The speaker's ship.
    if (!HasVoiceRoles(VOICE_ROLE_HAIL_HAILEE))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    if (rand() / 32768 != 0)
        return;
    BeginText(2);
    PushText(MakeFormationVoiceLineName(ship, "gcs_trade_idhome", "+", VoiceID).Data);
    // The guide's first target (GetTargets), its place.
    unsigned int targetID1 = 0;
    unsigned int targetID2 = 0;
    CContentBase* targetBase1 = nullptr;
    CContentBase* targetBase2 = nullptr;
    GetShipGuide(ship)->GetTargets(&targetID1, &targetID2, &targetBase1, &targetBase2);
    PushText(MakeObjectLocationName(targetID1).Data);
}

// Retail: 0x06ee11c0
CGcsLinePlayerHailBlowOff::CGcsLinePlayerHailBlowOff(CSystemInfo* inSystem,
                                                     unsigned int inSpeaker,
                                                     unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    if (!HasVoiceRoles(VOICE_ROLE_HAIL_HAILEE))
        return;
    if (rand() / 32768 != 0)
        return;
    BeginText(1);
    PushText(MakeVoiceLineName(MakeTString64("gcs_phail_blowoff").Data, "-", VoiceID).Data);
}

// Retail: 0x06ee13b0
CGcsLinePlayerHailCombatBlowOff::CGcsLinePlayerHailCombatBlowOff(CSystemInfo* inSystem,
                                                                 unsigned int inSpeaker,
                                                                 unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // CGcsLinePlayerHailBlowOff with its own name.
    if (!HasVoiceRoles(VOICE_ROLE_HAIL_HAILEE))
        return;
    if (rand() / 32768 != 0)
        return;
    BeginText(1);
    PushText(MakeVoiceLineName(MakeTString64("gcs_phail_combatblowoff").Data, "-", VoiceID).Data);
}

// Retail: 0x06ee15a0
CGcsLinePlayerHailIdentify::CGcsLinePlayerHailIdentify(CSystemInfo* inSystem,
                                                       unsigned int inSpeaker,
                                                       unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // The ship is not null-tested.
    if (!HasVoiceRoles(VOICE_ROLE_HAIL_HAILEE))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    if (rand() / 32768 != 0)
        return;
    BeginText(4);
    PushText("gcs_misc_thisis+");
    // Retail calls GetFactionProps directly here; same outcome.
    PushText(MakeShortFactionName(ship).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, ship, nullptr).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, "-").Data);
}

// ---------------------------------------------------------------------------------------
// Combat lines (CGcsCombatConversation)
// ---------------------------------------------------------------------------------------

// The voice test of CGcsLineCombatScream / CGcsLineCombatTakingDamage:
// VOICE_ROLE_COMBAT_LEV_1 for a ship, VOICE_ROLE_COMBAT_DOCK for anything else. GetType's
// status is not tested; retail leaves the local uninitialised on failure, the port uses 0.
bool CGcsLine::HasCombatVoiceRoles()
{
    pub::SpaceObj::GetVoiceID(Speaker, VoiceID);
    VoiceProperties* const voice = FindVoiceProperties(&VoiceID);
    unsigned int type = 0;
    pub::SpaceObj::GetType(Speaker, type);
    unsigned int const roles = (type & OBJ_SHIP_MASK) != 0 ? VOICE_ROLE_COMBAT_LEV_1
                                                         : VOICE_ROLE_COMBAT_DOCK;
    if (voice == nullptr || !voice->SupportsRoles(roles))
    {
        System = nullptr;
        return false;
    }
    return true;
}

// Retail: 0x06edba90
CGcsLineCombatDeathSympathy::CGcsLineCombatDeathSympathy(CSystemInfo* inSystem,
                                                         unsigned int inSpeaker,
                                                         unsigned int unused)
    : CGcsLine(inSystem, inSpeaker, 0)
{
    // Listener = 0 (the third argument is never read).
    (void)unused;
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_deathsympathy");
}

// Retail: 0x06edbc80
CGcsLineCombatTakingLead::CGcsLineCombatTakingLead(CSystemInfo* inSystem, unsigned int inSpeaker,
                                                   unsigned int unused)
    : CGcsLine(inSystem, inSpeaker, 0)
{
    // Listener = 0 (the third argument is never read); the ship is not null-tested.
    (void)unused;
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_LEV_2))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    if (rand() / 32768 != 0)
        return;
    BeginText(6);
    PushText("gcs_misc_thisis+");
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, ship, nullptr).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, nullptr).Data);
    PushText("gcs_misc_dash");
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_ROLLED_NUMBER, ship, nullptr).Data);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_takinglead").Data, "-", VoiceID).Data);
}

// Retail: 0x06edbf60
CGcsLineCombatScream::CGcsLineCombatScream(CSystemInfo* inSystem, unsigned int inSpeaker,
                                           unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    if (!HasCombatVoiceRoles())
        return;
    if (rand() / 32768 != 0)
        return;
    BeginText(1);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_scream").Data, "-", VoiceID).Data);
}

// Retail: 0x06edc180
CGcsLineCombatBrag::CGcsLineCombatBrag(CSystemInfo* inSystem, unsigned int inSpeaker,
                                       unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_brag");
}

// Retail: 0x06edc370
CGcsLineCombatTakingDamage::CGcsLineCombatTakingDamage(CSystemInfo* inSystem,
                                                       unsigned int inSpeaker,
                                                       unsigned int inListener, float health)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    if (!HasCombatVoiceRoles())
        return;
    if (rand() / 32768 != 0)
        return;
    BeginText(1);
    // 0.49 in double; unordered is not "below".
    char const* const name = (double)health < 0.49
                                 ? "gcs_combat_taking_damage_worst"
                                 : "gcs_combat_taking_damage";
    PushText(MakeVoiceLineName(MakeTString64(name).Data, "-", VoiceID).Data);
}

// Retail: 0x06edc5d0
CGcsLineCombatInflictingDamage::CGcsLineCombatInflictingDamage(CSystemInfo* inSystem,
                                                               unsigned int inSpeaker,
                                                               unsigned int inListener,
                                                               float health)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_LEV_1))
        return;
    if (rand() / 32768 != 0)
        return;
    BeginText(1);
    // 0.33 in double; unordered is not "below".
    char const* const name = (double)health < 0.33
                                 ? "gcs_combat_inflicting_damage_worst"
                                 : "gcs_combat_inflicting_damage";
    PushText(MakeVoiceLineName(MakeTString64(name).Data, "-", VoiceID).Data);
}

// Retail: 0x06edc800
CGcsLineCombatInSights::CGcsLineCombatInSights(CSystemInfo* inSystem, unsigned int inSpeaker,
                                               unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_insights");
}

// Retail: 0x06edc9f0
CGcsLineCombatHasInSights::CGcsLineCombatHasInSights(CSystemInfo* inSystem,
                                                     unsigned int inSpeaker,
                                                     unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_hasinsights");
}

// Retail: 0x06edcbe0
CGcsLineCombatRejoiningForm::CGcsLineCombatRejoiningForm(CSystemInfo* inSystem,
                                                         unsigned int inSpeaker,
                                                         unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_rejoiningform");
}

// Retail: 0x06edcdd0
CGcsLineCombatOrderDisengage::CGcsLineCombatOrderDisengage(CSystemInfo* inSystem,
                                                           unsigned int inSpeaker,
                                                           unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_LEV_1))
        return;
    if (rand() / 32768 != 0)
        return;
    BeginText(2);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_order_disengage").Data, "-",
                               VoiceID).Data);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_announce_allclear").Data, "-",
                               VoiceID).Data);
}

// Retail: 0x06edd000
CGcsLineCombatAllClear::CGcsLineCombatAllClear(CSystemInfo* inSystem, unsigned int inSpeaker,
                                               unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_announce_allclear");
}

// Retail: 0x06edd1f0
CGcsLineCombatResumeTrade::CGcsLineCombatResumeTrade(CSystemInfo* inSystem,
                                                     unsigned int inSpeaker,
                                                     unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // The ship is not null-tested.
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_LEV_3))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    if (rand() / 32768 != 0)
        return;
    BeginText(3);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_resume_trade").Data, "+",
                               VoiceID).Data);
    PushText("gcs_misc_to");
    // The guide's first target (GetTargets), its place.
    unsigned int targetID1 = 0;
    unsigned int targetID2 = 0;
    CContentBase* targetBase1 = nullptr;
    CContentBase* targetBase2 = nullptr;
    GetShipGuide(ship)->GetTargets(&targetID1, &targetID2, &targetBase1, &targetBase2);
    PushText(MakeObjectLocationName(targetID1).Data);
}

// Retail: 0x06edd500
CGcsLineCombatResumePatrol::CGcsLineCombatResumePatrol(CSystemInfo* inSystem,
                                                       unsigned int inSpeaker,
                                                       unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_2, "gcs_combat_resume_patrol");
}

// Retail: 0x06edd6f0
CGcsLineCombatEngaging::CGcsLineCombatEngaging(CSystemInfo* inSystem, unsigned int inSpeaker,
                                               unsigned int inTarget)
    : CGcsLine(inSystem, inSpeaker, 0)
{
    // The listener is 0 and inTarget is read only for the target's ship: the comm goes to
    // receiver 0 and the client plays it as chatter on channel B (no talking head).
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_LEV_2))
        return;
    // The speaker's ship lookup is unused.
    System->FindShip(Speaker);
    CContentSpaceObj* const target = System->FindShip(inTarget);
    if (target == nullptr)
    {
        System = nullptr;
        return;
    }
    if (rand() / 32768 != 0)
        return;
    BeginText(4);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_engaging").Data, "+", VoiceID).Data);
    PushText(MakeShortFactionName(target).Data);
    if (TextIDs.back() == 0)
    {
        System = nullptr;
        return;
    }
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, target, nullptr).Data);
    if (TextIDs.back() == 0)
    {
        System = nullptr;
        return;
    }
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, target, "-").Data);
    if (TextIDs.back() == 0)
        System = nullptr;
}

// Retail: 0x06edda20
CGcsLineCombatNoEngaging::CGcsLineCombatNoEngaging(CSystemInfo* inSystem,
                                                   unsigned int inSpeaker,
                                                   unsigned int inListener, int reason)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_LEV_2))
        return;
    if (rand() / 32768 != 0)
        return;
    BeginText(2);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_noengaging").Data, "+", VoiceID).Data);
    PushText(reason == pub::AI::CContentCallback::CSN_NO_ENGAGE
                 ? "gcs_combat_noengagereason_tootough_01-"
                 : "gcs_combat_noengagereason_toofar_01-");
}

// Retail: 0x06eddc10
CGcsLineCombatAskEngage::CGcsLineCombatAskEngage(CSystemInfo* inSystem, unsigned int inSpeaker,
                                                 unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_2, "gcs_combat_askengage");
}

// Retail: 0x06edde00
CGcsLineCombatOrderEngage::CGcsLineCombatOrderEngage(CSystemInfo* inSystem,
                                                     unsigned int inSpeaker,
                                                     unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_order_engage");
}

// Retail: 0x06eddff0
CGcsLineCombatOrderNoEngage::CGcsLineCombatOrderNoEngage(CSystemInfo* inSystem,
                                                         unsigned int inSpeaker,
                                                         unsigned int inListener, int reason)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // CGcsLineCombatNoEngaging with "gcs_combat_order_noengage" and "-".
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_LEV_2))
        return;
    if (rand() / 32768 != 0)
        return;
    BeginText(2);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_order_noengage").Data, "-",
                               VoiceID).Data);
    PushText(reason == pub::AI::CContentCallback::CSN_NO_ENGAGE
                 ? "gcs_combat_noengagereason_tootough_01-"
                 : "gcs_combat_noengagereason_toofar_01-");
}

// Retail: 0x06ede1e0
CGcsLineCombatEnemySighted::CGcsLineCombatEnemySighted(CSystemInfo* inSystem,
                                                       unsigned int inSpeaker,
                                                       unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_announce_enemysighted");
}

// Retail: 0x06ede3d0
CGcsLineCombatAskForHelp::CGcsLineCombatAskForHelp(CSystemInfo* inSystem,
                                                   unsigned int inSpeaker,
                                                   unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // The listener's ship is not null-tested.
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_LEV_2))
        return;
    CContentSpaceObj* const ship = System->FindShip(Listener);
    if (rand() / 32768 != 0)
        return;
    BeginText(4);
    // Retail calls GetFactionProps directly here; same outcome.
    PushText(MakeShortFactionName(ship).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, ship, nullptr).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, "-").Data);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_askforhelp").Data, "-", VoiceID).Data);
}

// Retail: 0x06ede6c0
CGcsLineCombatComingIn::CGcsLineCombatComingIn(CSystemInfo* inSystem, unsigned int inSpeaker,
                                               unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // The ship is not null-tested.
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_LEV_2))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    if (rand() / 32768 != 0)
        return;
    BeginText(2);
    PushText(MakeVoiceLineName(MakeTString64("gcs_misc_ack").Data, "-", VoiceID).Data);
    PushText(MakeFormationVoiceLineName(ship, "gcs_combat_comingin", "-", VoiceID).Data);
}

// Retail: 0x06ede9b0
CGcsLineCombatOfferHelp::CGcsLineCombatOfferHelp(CSystemInfo* inSystem, unsigned int inSpeaker,
                                                 unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // Neither ship is null-tested.
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_LEV_2))
        return;
    CContentSpaceObj* const speakerShip = System->FindShip(Speaker);
    CContentSpaceObj* const listenerShip = System->FindShip(Listener);
    if (rand() / 32768 != 0)
        return;
    BeginText(9);
    PushText("gcs_misc_thisis+");
    PushText(MakeShortFactionName(speakerShip).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, speakerShip, nullptr).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, speakerShip, nullptr).Data);
    PushText("gcs_misc_to");
    PushText(MakeShortFactionName(listenerShip).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, listenerShip, nullptr).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, listenerShip, "-").Data);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_offerhelp").Data, "-", VoiceID).Data);
}

// Retail: 0x06ededd0
CGcsLineCombatRetreatTowards::CGcsLineCombatRetreatTowards(CSystemInfo* inSystem,
                                                           unsigned int inSpeaker,
                                                           unsigned int inListener, int reason)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // The ship is not null-tested.
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_LEV_3))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    // The caller tests no guide type: a leader whose guide is done, or that never had one, has
    // no place to retreat towards, and the line is not played.
    CContentGuide* const guide = GetShipGuide(ship);
    if (guide == nullptr)
    {
        System = nullptr;
        return;
    }
    if (rand() / 32768 != 0)
        return;
    BeginText(4);
    PushText(MakeVoiceLineName(MakeTString64("gcs_misc_attentionallwingmen").Data, "+",
                               VoiceID).Data);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_order_retreattowards").Data, "+",
                               VoiceID).Data);
    // The guide's first target (GetTargets), its place.
    unsigned int targetID1 = 0;
    unsigned int targetID2 = 0;
    CContentBase* targetBase1 = nullptr;
    CContentBase* targetBase2 = nullptr;
    guide->GetTargets(&targetID1, &targetID2, &targetBase1, &targetBase2);
    PushText(MakeObjectLocationName(targetID1).Data);
    PushText(MakeFleeReasonName(reason, VoiceID).Data);
}

// Retail: 0x06edf160
CGcsLineCombatAnnounceFlee::CGcsLineCombatAnnounceFlee(CSystemInfo* inSystem,
                                                       unsigned int inSpeaker,
                                                       unsigned int inListener, int reason)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_LEV_2))
        return;
    if (rand() / 32768 != 0)
        return;
    BeginText(2);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_announce_flee").Data, "-",
                               VoiceID).Data);
    PushText(MakeFleeReasonName(reason, VoiceID).Data);
}

// Retail: 0x06edf3c0
CGcsLineCombatFriendlyFire::CGcsLineCombatFriendlyFire(CSystemInfo* inSystem,
                                                       unsigned int inSpeaker,
                                                       unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_announce_ff");
}

// Retail: 0x06edf5b0
CGcsLineCombatDrift::CGcsLineCombatDrift(CSystemInfo* inSystem, unsigned int inSpeaker,
                                         unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    BuildSingleVoiceLine(VOICE_ROLE_COMBAT_LEV_1, "gcs_combat_announce_combatdrift");
}

// Retail: 0x06ee1830
CGcsLineStationAllClear::CGcsLineStationAllClear(CSystemInfo* inSystem, unsigned int inSpeaker,
                                                 unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_DOCK))
        return;
    if (rand() / 32768 != 0)
        return;
    BeginText(4);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_attentionallunits").Data, "-",
                               VoiceID).Data);
    PushText("gcs_misc_thisis+");
    PushText(MakeObjectLocationName(Speaker).Data);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_announce_allclear").Data, "-",
                               VoiceID).Data);
}

// Retail: 0x06ee1b50
CGcsLineStationEngage::CGcsLineStationEngage(CSystemInfo* inSystem, unsigned int inSpeaker,
                                             unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    if (!HasVoiceRoles(VOICE_ROLE_COMBAT_DOCK))
        return;
    // An empty place ends the ctor with System kept and no text.
    FixedString<0x40> const place = MakeObjectLocationName(Speaker);
    if (place.Length == 0)
        return;
    int const pick = RandomIndex(2);
    if (pick == 1)
    {
        BeginText(4);
        PushText(MakeVoiceLineName(MakeTString64("gcs_combat_attentionallunits").Data, "-",
                                   VoiceID).Data);
        PushText("gcs_misc_thisis+");
        PushText(place.Data);
        PushText(MakeVoiceLineName(MakeTString64("gcs_combat_announce_engage").Data, "-",
                                   VoiceID).Data);
        return;
    }
    if (pick != 0)
        return;
    BeginText(1);
    PushText(MakeVoiceLineName(MakeTString64("gcs_combat_manturrets").Data, "-", VoiceID).Data);
}

// ---------------------------------------------------------------------------------------
// Scan lines (CGcsScanConversation)
// ---------------------------------------------------------------------------------------

// Retail: 0x06ee5c20
CGcsLineScanAnnounce::CGcsLineScanAnnounce(CSystemInfo* inSystem, unsigned int inSpeaker,
                                           unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // Neither ship is null-tested.
    if (!HasVoiceRoles(VOICE_ROLE_SCAN))
        return;
    CContentSpaceObj* const speakerShip = System->FindShip(Speaker);
    CContentSpaceObj* const listenerShip = System->FindShip(Listener);
    if (rand() / 32768 != 0)
        return;
    BeginText(11);
    PushText("gcs_misc_thisis+");
    PushText(MakeShortFactionName(speakerShip).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, speakerShip, nullptr).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, speakerShip, nullptr).Data);
    PushText("gcs_misc_to");
    PushText(MakeShortFactionName(listenerShip).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, listenerShip, nullptr).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, listenerShip, nullptr).Data);
    PushText("gcs_misc_dash");
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_ROLLED_NUMBER, listenerShip, nullptr).Data);
    PushText(MakeVoiceLineName(MakeTString64("gcs_scan_announce").Data, "-", VoiceID).Data);
}

// Retail: 0x06ee6090
CGcsLineScanNothingFound::CGcsLineScanNothingFound(CSystemInfo* inSystem,
                                                   unsigned int inSpeaker,
                                                   unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    BuildSingleVoiceLine(VOICE_ROLE_SCAN, "gcs_scan_nothingfound");
}

// Retail: 0x06ee6280
CGcsLineScanOrderDrop::CGcsLineScanOrderDrop(CSystemInfo* inSystem, unsigned int inSpeaker,
                                             unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    BuildSingleVoiceLine(VOICE_ROLE_SCAN, "gcs_scan_orderdrop");
}

// Retail: 0x06ee6470
CGcsLineScanRefuse::CGcsLineScanRefuse(CSystemInfo* inSystem, unsigned int inSpeaker,
                                       unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    BuildSingleVoiceLine(VOICE_ROLE_SCAN, "gcs_scan_refuse");
}

// Retail: 0x06ee6660
CGcsLineScanComply::CGcsLineScanComply(CSystemInfo* inSystem, unsigned int inSpeaker,
                                       unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    BuildSingleVoiceLine(VOICE_ROLE_SCAN, "gcs_scan_comply");
}

// Retail: 0x06ee6850
CGcsLineScanAngry::CGcsLineScanAngry(CSystemInfo* inSystem, unsigned int inSpeaker,
                                     unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    BuildSingleVoiceLine(VOICE_ROLE_SCAN, "gcs_scan_angry");
}

// Retail: 0x06ee6a40
CGcsLineScanHappy::CGcsLineScanHappy(CSystemInfo* inSystem, unsigned int inSpeaker,
                                     unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    BuildSingleVoiceLine(VOICE_ROLE_SCAN, "gcs_scan_happy");
}

// Retail: 0x06ee6c30
CGcsLineScanLootDestroyed::CGcsLineScanLootDestroyed(CSystemInfo* inSystem,
                                                     unsigned int inSpeaker,
                                                     unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    BuildSingleVoiceLine(VOICE_ROLE_SCAN, "gcs_scan_lootdestroyed");
}

// ---------------------------------------------------------------------------------------
// Fidget lines (CGcsFidgetConversation)
// ---------------------------------------------------------------------------------------

// Retail: 0x06edf950
CGcsLineFidgetTradeRumor::CGcsLineFidgetTradeRumor(CSystemInfo* inSystem, unsigned int inSpeaker,
                                                   unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    BuildSingleVoiceLine(VOICE_ROLE_FIDGET, "gcs_fidget_traderumor");
}

// Retail: 0x06edfb40
CGcsLineFidgetTradeIHear::CGcsLineFidgetTradeIHear(CSystemInfo* inSystem, unsigned int inSpeaker,
                                                   unsigned int inListener, unsigned int good)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    if (!HasVoiceRoles(VOICE_ROLE_FIDGET))
        return;
    if (rand() / 32768 != 0)
        return;
    BeginText(3);
    PushText(MakeVoiceLineName(MakeTString64("gcs_fidget_trade_ihear").Data, "+", VoiceID).Data);
    // The prefix status is ignored.
    FixedString<0x40> goodPrefix;
    goodPrefix.Clear();
    pub::TranslateGoodToMsgIDPrefix(good, goodPrefix);
    PushText(goodPrefix.Data);
    PushText(MakeVoiceLineName(MakeTString64("gcs_fidget_talkcargo").Data, "-", VoiceID).Data);
}

// Retail: 0x06edfde0
CGcsLineFidgetTradeSimple::CGcsLineFidgetTradeSimple(CSystemInfo* inSystem,
                                                     unsigned int inSpeaker,
                                                     unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    BuildSingleVoiceLine(VOICE_ROLE_FIDGET, "gcs_fidget_trade_simple");
}

// Retail: 0x06edffd0
CGcsLineFidgetStatusQuery::CGcsLineFidgetStatusQuery(CSystemInfo* inSystem,
                                                     unsigned int inSpeaker,
                                                     unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // The ship is not null-tested.
    if (!HasVoiceRoles(VOICE_ROLE_FIDGET))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    if (rand() / 32768 != 0)
        return;
    BeginText(8);
    PushText(MakeVoiceLineName(MakeTString64("gcs_misc_attentionallwingmen").Data, "+", VoiceID)
                 .Data);
    PushText("gcs_misc_thisis+");
    PushText(MakeShortFactionName(ship).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, ship, nullptr).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, nullptr).Data);
    PushText("gcs_misc_dash");
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_ROLLED_NUMBER, ship, nullptr).Data);
    PushText(MakeVoiceLineName(MakeTString64("gcs_fidget_whatstatus").Data, "-", VoiceID).Data);
}

// Retail: 0x06ee0390
CGcsLineFidgetStatusReport::CGcsLineFidgetStatusReport(CSystemInfo* inSystem,
                                                       unsigned int inSpeaker,
                                                       unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // The ship is not null-tested.
    if (!HasVoiceRoles(VOICE_ROLE_FIDGET))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    if (rand() / 32768 != 0)
        return;
    BeginText(6);
    PushText("gcs_misc_thisis+");
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, ship, nullptr).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, nullptr).Data);
    PushText("gcs_misc_dash");
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_ROLLED_NUMBER, ship, nullptr).Data);
    // The health (status not tested; GetRelativeHealth writes 0 first, so a failure gives 0).
    float health = 0.0f;
    pub::SpaceObj::GetRelativeHealth(ship->SpaceObjID, health);
    // 0.3 / 0.75 / 1.0 in double; unordered falls through to "none".
    char const* name = "gcs_fidget_saystatus_damagenone";
    if ((double)health < 0.3)
        name = "gcs_fidget_saystatus_damagelarge";
    else if ((double)health < 0.75)
        name = "gcs_fidget_saystatus_damagemedium";
    else if ((double)health < 1.0)
        name = "gcs_fidget_saystatus_damagesmall";
    PushText(MakeVoiceLineName(name, "-", VoiceID).Data);
}

// Retail: 0x06ee06d0
CGcsLineFidgetPatrolRumor::CGcsLineFidgetPatrolRumor(CSystemInfo* inSystem,
                                                     unsigned int inSpeaker,
                                                     unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    BuildSingleVoiceLine(VOICE_ROLE_FIDGET, "gcs_fidget_patrolrumor");
}

// Retail: 0x06ee08c0
CGcsLineFidgetPatrolSimple::CGcsLineFidgetPatrolSimple(CSystemInfo* inSystem,
                                                       unsigned int inSpeaker,
                                                       unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    BuildSingleVoiceLine(VOICE_ROLE_FIDGET, "gcs_fidget_patrolsimple");
}

// Retail: 0x06ee0ab0
CGcsLineFidgetWaypointQuery::CGcsLineFidgetWaypointQuery(CSystemInfo* inSystem,
                                                         unsigned int inSpeaker,
                                                         unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // Retail looks the ship up (not null-tested) between GetVoiceID and the voice record;
    // both are plain lookups, so the port asks after the voice test.
    if (!HasVoiceRoles(VOICE_ROLE_FIDGET))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    if (rand() / 32768 != 0)
        return;
    BeginText(7);
    PushText("gcs_misc_thisis+");
    PushText(MakeShortFactionName(ship).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_FORMATION_DESIG, ship, nullptr).Data);
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_NUMBER, ship, nullptr).Data);
    PushText("gcs_misc_dash");
    PushText(MakeObjectReferenceName(GCS_OBJECT_REFERENCE_ROLLED_NUMBER, ship, nullptr).Data);
    PushText(MakeVoiceLineName(MakeTString64("gcs_fidget_patrol_wpremainquery").Data, "-",
                               VoiceID)
                 .Data);
}

// Retail: 0x06ee0e10
CGcsLineFidgetPatrolStatus::CGcsLineFidgetPatrolStatus(CSystemInfo* inSystem,
                                                       unsigned int inSpeaker,
                                                       unsigned int inListener)
    : CGcsLine(inSystem, inSpeaker, inListener)
{
    // The ship lookup is moved after the voice test as in CGcsLineFidgetWaypointQuery.
    if (!HasVoiceRoles(VOICE_ROLE_FIDGET))
        return;
    CContentSpaceObj* const ship = System->FindShip(Speaker);
    int const pointsToGo = static_cast<CPatrolGuide*>(GetShipGuide(ship))->GetPathPointsToGo();
    if (pointsToGo == 0)
    {
        // No rand() test on this branch.
        BeginText(1);
        PushText(MakeFormationVoiceLineName(ship, "gcs_patrol_finished", "-", VoiceID).Data);
        return;
    }
    if (rand() / 32768 != 0)
        return;
    BeginText(3);
    PushText(pointsToGo == 1 ? "gcs_patrol_wehaveonly+" : "gcs_patrol_wehave+");
    FixedString<0x40> number;
    number.Clear();
    FormatTString64(&number, "gcs_misc_number_%d%s", pointsToGo, "");
    PushText(number.Data);
    PushText(pointsToGo == 1 ? "gcs_patrol_morewptogo-" : "gcs_patrol_morewpstogo-");
}
