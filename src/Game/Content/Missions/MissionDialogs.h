// Mission dialogs: a mission ini's [Dialog] section as spoken comm lines between ship objects.
//
// The section (read by the mission object's LoadMission, FUN_06f172f0) becomes one
// MissionDialog in the global map g_MissionDialogs (DAT_06fcf260) under CreateID of its
// nickname. Act_StartDialog starts one through StartMissionDialog: every speaker object gets
// its lines as pending comms (CContentSpaceObj +0x108, one sent when the line before it ends),
// and the first line is sent at once. The TU21 script mission's EndMission empties the map.
// No RTTI in Content; the names are the port's.
//
// Retail: Content.dll, TU28 (06ef2070-06ef3630).

#pragma once

#include "NPCs/ContentSpaceObj.h"            // SpaceObjPendingComm (the +0x6c part of a line)
#include "Common/FixedString.h"

#include <cstring>
#include <map>
#include <vector>

class INIReader;
struct CSystemInfo;

// One "line = speaker, target, line nickname" value of a [Dialog] section: the 0x7c-byte
// element of a speaker's vector (appended by FUN_06ef3190 in the loader FUN_06ef2380).
struct MissionDialogLine
{
    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    FixedString<0x30> Speaker;                        // +0x00 value 0 (the speaker's map key)
    FixedString<0x30> Target;                         // +0x34 value 1 (empty when absent)
    // +0x68: the first line of the section (the id before it, masked with 0x3fffffff, is 0);
    // StartMissionDialog sends this line at once.
    unsigned char First;
    // The original has a byte here (+0x69) that the loader zeroes; nothing reads it.
    // +0x6c: the pending comm the speaker gets: Key = the id of the line before this one in the
    // section (0 for the first), TextId = pub::GetNicknameId of value 2, TargetId = the target's
    // SpaceObj id (written by StartMissionDialog).
    SpaceObjPendingComm Comm;
};

// The speaker map's order: the key chars compared byte by byte, unsigned (FUN_06ef2db0 /
// FUN_06ef2ae0) = strcmp < 0.
struct MissionDialogSpeakerLess
{
    bool operator()(FixedString<0x30> const& a, FixedString<0x30> const& b) const
    {
        return strcmp(a.Data, b.Data) < 0;
    }
};

// The value of a g_MissionDialogs node (0x1c bytes at node +0x10).
struct MissionDialog
{
    // FUN_06ef2380: the rest of a [Dialog] section. "line" values go to the speaker's
    // vector (the speaker added on first use), each one keyed on the id of the line before it;
    // "system" sets System (FindSystemInfo of pub::GetSystemID); other values are skipped.
    void Load(INIReader* reader);
    // FUN_06ef2610: false when the player is in another system than the dialog's.
    // Without a system nothing happens (true). Otherwise every speaker (by name: a mission
    // object, or "Player") gets its lines as pending comms, each line's target is resolved,
    // and the first line is sent from its speaker (duration 1.0f when it goes to a player's
    // ship, else 0.5f). False when any speaker or target was not found.
    bool Start(unsigned int const* playerID);

    unsigned int ControllerID;                    // +0x00 the mission's controller (FindObjectIDByName)
    // +0x04: speaker name -> its lines in section order (ctor FUN_06f20af0 / copy FUN_06f209f0).
    std::map<FixedString<0x30>, std::vector<MissionDialogLine>, MissionDialogSpeakerLess> Speakers;
    CSystemInfo* System;                          // +0x18 "system" (null when absent)
};

// DAT_06fcf260: dialog nickname id -> dialog (ctor FUN_06ef2a70 from the TU28 initializer
// LAB_06ef2270, atexit FUN_06ef22a0). Inserted by LoadMission (FUN_06f1f2a0, unique: a duplicate
// id keeps the first dialog); erased whole by the TU21 EndMission.
extern std::map<unsigned int, MissionDialog> g_MissionDialogs;

// FUN_06ef2a10 (cdecl; caller Act_StartDialog): Start of the dialog *DialogId, false when
// there is none.
bool __cdecl StartMissionDialog(unsigned int const* dialogID, unsigned int const* playerID);
