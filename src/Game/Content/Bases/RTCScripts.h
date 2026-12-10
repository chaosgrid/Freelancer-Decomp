// The [CharacterEncounter] RTC script of a bar scene.
//
// This is the object that a mission's Act_AddRTC / Mission_01b / OnBaseEnter start
// (CMissionScript::StartRTCScript) and hand to the base's scene creator
// (CContentBase::CreateBarScene).
//
// Retail: Content.dll.

#pragma once

#include "BaseDB.h"
#include "Common/FixedString.h"

#include <vector>

// CharacterEncounterAction::Type, the key of the [CharacterEncounter] line.
enum CharacterEncounterActionType
{
    ENCOUNTER_ACTION_GREET = 0,     // "greet"
    ENCOUNTER_ACTION_WALKUP = 1,    // "walkup"
    ENCOUNTER_ACTION_ACTION = 2,    // "action"
    ENCOUNTER_ACTION_OFFER = 3,     // "offer"
    ENCOUNTER_ACTION_DECISION = 4,  // "decision"
    ENCOUNTER_ACTION_ACCEPT = 5,    // "accept"
    ENCOUNTER_ACTION_DECLINE = 6    // "decline" / "reject"
};

// CharacterEncounter::Actions element.
struct CharacterEncounterAction
{
    // The key of the [CharacterEncounter] line, a CharacterEncounterActionType.
    int Type;
    FixedString<0x40> Text;     // its value (max 0x40)
};

// The RTC script object: the room, the roles, the reserved spots and the action texts of
// one [CharacterEncounter] script.
struct CharacterEncounter
{
    // [CharacterEncounter] Location: pub::GF::FindLocation(BaseID, room). Not set by the
    // ctor.
    unsigned int LocationID;
    // [CharacterEncounter] Location: pub::GetBaseID(base). Not set by the ctor either; also
    // the default base of relocate_player / start_room.
    unsigned int BaseID;
    bool Autoplay;                                 // autoplay
    std::vector<RTCScriptRole> Roles;              // one per [Char] section
    std::vector<int> ReservedSpots;                 // [Reserve] spot placements
    // mission_text_id (the second GetValueInt(0)); CMissionScript::StartRTCScript re-copies
    // LoadedMissionTextID into it when the player has no live mission.
    int MissionTextID;
    int NoOfferTextID;                              // nooffer_text_id
    int LoadedMissionTextID;                        // mission_text_id (the first read)
    // relocate_player: pub::GF::GetSpaceflightLocation() for "Spaceflight", otherwise
    // FindLocation(base, room).
    unsigned int RelocateLocationID;
    unsigned int StartRoomLocationID;               // start_room: FindLocation(base, room)
    // Set when the script starts; Cnd_RTCDone compares it with RTCDoneMessage::RtcID.
    unsigned int SequenceID;
    std::vector<CharacterEncounterAction> Actions; // greet / walkup / action / ...

    // Autoplay false, the three vectors empty, the text ids, the locations and SequenceID 0.
    CharacterEncounter();

    // OpenContentDataINI, then every [CharacterEncounter] / [Reserve] / [Char] section.
    // Returns whether the file opened.
    bool Load(char const* path);

    // The Text.Data of the first action of type, or null.
    char const* FindActionText(int type) const;
};
