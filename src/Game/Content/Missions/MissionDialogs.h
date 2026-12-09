// Mission dialogs: a mission ini's [Dialog] section as spoken comm lines between ship objects.
//
// The section (read by CMissionObject::LoadMission) becomes one MissionDialog in the global
// map g_MissionDialogs under CreateID of its nickname. Act_StartDialog starts one through
// StartMissionDialog: every speaker object gets its lines as pending comms
// (CContentSpaceObj::PendingComms, one sent when the line before it ends), and the first line
// is sent at once. CMissionScript::EndMission empties the map.
//
// Retail: Content.dll.

#pragma once

#include "NPCs/ContentSpaceObj.h"
#include "Common/FixedString.h"

#include <cstring>
#include <map>
#include <vector>

class INIReader;
struct CSystemInfo;

// One "line = speaker, target, line nickname" value of a [Dialog] section, an element of its
// speaker's vector (appended by MissionDialog::Load).
struct MissionDialogLine
{
    FixedString<0x30> Speaker;                        // value 0 (the speaker's map key)
    FixedString<0x30> Target;                         // value 1 (empty when absent)
    // The first line of the section (the id before it, masked with ID_VALUE_MASK, is 0);
    // StartMissionDialog sends this line at once.
    unsigned char First;
    // The original has a byte here that the loader zeroes; nothing reads it.
    // The pending comm the speaker gets: Key = the id of the line before this one in the
    // section (0 for the first), TextID = pub::GetNicknameID of value 2, TargetID = the target's
    // SpaceObj id (written by StartMissionDialog).
    SpaceObjPendingComm Comm;
};

// The speaker map's order: the key chars compared byte by byte, unsigned (strcmp < 0).
struct MissionDialogSpeakerLess
{
    bool operator()(FixedString<0x30> const& a, FixedString<0x30> const& b) const
    {
        return strcmp(a.Data, b.Data) < 0;
    }
};

// One dialog: the value of a g_MissionDialogs entry.
struct MissionDialog
{
    // The rest of a [Dialog] section. "line" values go to the speaker's
    // vector (the speaker added on first use), each one keyed on the id of the line before it;
    // "system" sets System (FindSystemInfo of pub::GetSystemID); other values are skipped.
    void Load(INIReader* reader);
    // False when the player is in another system than the dialog's.
    // Without a system nothing happens (true). Otherwise every speaker (by name: a mission
    // object, or "Player") gets its lines as pending comms, each line's target is resolved,
    // and the first line is sent from its speaker (duration 1.0f when it goes to a player's
    // ship, else 0.5f). False when any speaker or target was not found.
    bool Start(unsigned int const* playerID);

    unsigned int ControllerID;                    // the mission's controller, for FindObjectIDByName
    // Speaker name -> its lines in section order.
    std::map<FixedString<0x30>, std::vector<MissionDialogLine>, MissionDialogSpeakerLess> Speakers;
    CSystemInfo* System;                          // "system" (null when absent)
};

// Dialog nickname id -> dialog. Inserted by CMissionObject::LoadMission (a duplicate id keeps
// the first dialog); erased whole by CMissionScript::EndMission.
extern std::map<unsigned int, MissionDialog> g_MissionDialogs;

// Start of the dialog *dialogID, false when there is none.
bool __cdecl StartMissionDialog(unsigned int const* dialogID, unsigned int const* playerID);
