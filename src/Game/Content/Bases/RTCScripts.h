// The [CharacterEncounter] RTC script of a bar scene.
//
// This is the object that a mission's Act_AddRTC / Mission_01b / OnBaseEnter start
// (FMissionScript::StartRtcScript, FUN_06eb8a20) and hand to the base's scene creator
// (FUN_06ea9640).
//
// Retail: Content.dll, TU23 (06ed4220-06ed5390).

#pragma once

#include "BaseDB.h"          // RTCScriptRole
#include "Common/FixedString.h"  // TString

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

// CharacterEncounter::Actions element (0x48 bytes; VC6 vector<>::insert FUN_06ed5080).
struct CharacterEncounterAction
{
    // +0x00 the key of the [CharacterEncounter] line: greet 0, walkup 1, action 2, offer 3,
    // decision 4, accept 5, decline / reject 6.
    int type;
    FixedString<0x40> text;     // +0x04 its value (FUN_06ea9f40, max 0x40)
};

// The 0x54-byte RTC script object (operator new 0x54 at 06eb8a3e). Ctor FUN_06ed4420, loader
// FUN_06ed44a0, member-wise teardown FUN_06eb8c40 (the implicit destructor here).
struct CharacterEncounter
{
    // +0x00 [CharacterEncounter] Location: pub::GF::FindLocation(BaseId, room). Not set by
    // the ctor (06ed4420 starts at +0x08).
    unsigned int m_LocationID;
    // +0x04 [CharacterEncounter] Location: pub::GetBaseID(base). Not set by the ctor either;
    // also the default base of relocate_player / start_room.
    unsigned int m_BaseID;
    bool m_Autoplay;                                 // +0x08 autoplay
    std::vector<RTCScriptRole> m_Roles;              // +0x0c one per [Char] section
    std::vector<int> m_ReservedSpots;                 // +0x1c [Reserve] spot placements
    // +0x2c mission_text_id (the second get_value_int(0)); FUN_06eb8a20 re-copies +0x34 into
    // it when the player has no live mission.
    int m_MissionTextID;
    int m_NoOfferTextID;                              // +0x30 nooffer_text_id
    int m_LoadedMissionTextID;                        // +0x34 mission_text_id (the first read)
    // +0x38 relocate_player: pub::GF::GetSpaceflightLocation() for "Spaceflight", otherwise
    // FindLocation(base, room).
    unsigned int m_RelocateLocationID;
    unsigned int m_StartRoomLocationID;               // +0x3c start_room: FindLocation(base, room)
    // +0x40 = FUN_06efeb00(); Cnd_RTCDone compares it with RTCDoneMessage::rtcID.
    unsigned int m_SequenceID;
    std::vector<CharacterEncounterAction> m_Actions; // +0x44 greet / walkup / action / ...

    // FUN_06ed4420 (thiscall): +0x08 = 0, the three vectors empty, +0x2c..+0x40 = 0.
    CharacterEncounter();

    // FUN_06ed44a0 (thiscall, RET 4): FUN_06f24280 (OpenContentDataINI) then every
    // [CharacterEncounter] / [Reserve] / [Char] section. Returns whether the file opened.
    bool Load(char const* path);

    // FUN_06ed4470 (thiscall, RET 4): the Text.Data of the first action of Type, or null.
    char const* FindActionText(int type) const;
};
