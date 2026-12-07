// Loading of the [Dialog] section and StartMissionDialog. See MissionDialogs.h.
//
// Retail: Content.dll, TU28 (06ef2070-06ef3630).

#include "MissionDialogs.h"

#include "Core/StaticIDs.h"   // TU28's 16 static-init thunks 06ef2070-06ef2250
#include "Core/ContentInternal.h"     // ID_VALUE_MASK
#include "Core/ContentPlayerState.h" // FindContentPlayerState (FUN_06f49b00), ...ByShip (FUN_06f49bc0)
#include "Universe/SystemInfo.h"         // CSystemInfo (TU58), FindSystemInfo (FUN_06f75f30)
#include "Common/INIReader.h"
#include "Server/Pub.h"      // pub::GetSystemID, pub::GetNicknameId

#include <memory>
#include <utility>

// LAB_06ef2270 (atexit FUN_06ef22a0).
std::map<unsigned int, MissionDialog> g_MissionDialogs;

// FUN_06ef2380. The id of the previous line starts at 0 and carries over from speaker to
// speaker.
void MissionDialog::Load(INIReader* reader)
{
    unsigned int prevLineID = 0;
    while (reader->ReadValue())
    {
        if (reader->IsValue("line"))
        {
            FixedString<0x30> speakerName;
            speakerName.Clear();
            speakerName = reader->GetValueString(0);
            // A new speaker is inserted with an empty vector and found again.
            std::map<FixedString<0x30>, std::vector<MissionDialogLine>, MissionDialogSpeakerLess>::iterator
                it = Speakers.find(speakerName);
            if (it == Speakers.end())
            {
                std::vector<MissionDialogLine> noLines;
                Speakers.insert(std::pair<FixedString<0x30> const, std::vector<MissionDialogLine>>(
                    speakerName, noLines));
                it = Speakers.find(speakerName);
            }
            MissionDialogLine line;
            line.Speaker.Clear();
            line.Target.Clear();
            line.Field_0x69 = 0;
            line.First = 0;
            line.Comm.Field_0x0c = 0;
            line.Speaker = speakerName.Data;
            line.Target = reader->GetValueString(1);
            line.Comm.Key = prevLineID;
            line.Comm.TextID = pub::GetNicknameID(reader->GetValueString(2));
            line.Comm.TargetID = 0;   // retail leaves +0x74 unset until StartMissionDialog
            line.First = (prevLineID & ID_VALUE_MASK) == 0 ? 1 : 0;
            it->second.push_back(line);
            prevLineID = line.Comm.TextID;
        }
        else if (reader->IsValue("system"))
        {
            unsigned int systemID;
            pub::GetSystemID(systemID, reader->GetValueString(0));
            System = FindSystemInfo(&systemID);
        }
    }
}

// FUN_06ef2610. Speaker, TargetId and TextId are those of the last first line seen.
bool MissionDialog::Start(unsigned int const* playerID)
{
    bool result = true;
    CContentPlayerState* playerState = FindContentPlayerState(*playerID);
    if (playerState != nullptr)
    {
        CSystemInfo* playerSystem = playerState->GetSystemRecord();
        if (playerSystem != nullptr && System != nullptr && playerSystem->GetSystemID() != System->GetSystemID())
            return false;
    }
    if (System == nullptr)
        return result;

    CContentSpaceObj* speaker = nullptr;
    unsigned int targetID = 0;
    unsigned int textID = 0;
    std::map<FixedString<0x30>, std::vector<MissionDialogLine>, MissionDialogSpeakerLess>::iterator
        it = Speakers.begin();
    for (; it != Speakers.end(); ++it)
    {
        std::vector<SpaceObjPendingComm> comms;
        std::vector<MissionDialogLine>::iterator lineIt = it->second.begin();
        for (; lineIt != it->second.end(); ++lineIt)
        {
            MissionDialogLine& line = *lineIt;
            // The target. "Player" is the ship of the player whose ship has the resolved id,
            // else of the mission's player; any other name must be a ship or solar of the
            // system. A miss clears bResult; the line keeps its old target id and its
            // first-line part is skipped.
            unsigned int lineTargetID = System->FindObjectIDByName(&line.Target, ControllerID);
            bool targetFound = false;
            if (line.Target == "Player")
            {
                CContentPlayerState* targetPlayer = FindContentPlayerStateByShip(&lineTargetID);
                if (targetPlayer == nullptr)
                    targetPlayer = FindContentPlayerState(*playerID);
                if (targetPlayer != nullptr && targetPlayer->GetShipObject() != nullptr)
                {
                    lineTargetID = targetPlayer->GetShipObject()->GetSpaceObjID();
                    targetFound = true;
                }
            }
            else
            {
                targetFound = System->FindShipOrSolar(lineTargetID) != nullptr;
            }

            if (!targetFound)
            {
                result = false;
            }
            else
            {
                line.Comm.TargetID = lineTargetID;
                if (line.First != 0)
                {
                    // Retail builds an unread TString copy of the speaker's name here; not
                    // reproduced. A missing player state keeps the previous Speaker; a player
                    // without a ship, or a missing object, sets it null. Both clear bResult.
                    unsigned int speakerID = System->FindObjectIDByName(&line.Speaker, ControllerID);
                    if (line.Speaker == "Player")
                    {
                        CContentPlayerState* speakerPlayer = FindContentPlayerStateByShip(&speakerID);
                        if (speakerPlayer == nullptr)
                            speakerPlayer = FindContentPlayerState(*playerID);
                        if (speakerPlayer == nullptr)
                        {
                            result = false;
                        }
                        else
                        {
                            speaker = speakerPlayer->GetShipObject();
                            if (speaker == nullptr)
                                result = false;
                        }
                    }
                    else
                    {
                        speaker = System->FindShipOrSolar(speakerID);
                        if (speaker == nullptr)
                            result = false;
                    }
                    targetID = line.Comm.TargetID;
                    textID = line.Comm.TextID;
                }
            }
            comms.push_back(line.Comm);
        }

        // The speaker object of this map entry (same resolution as the target) gets the
        // comms (+0x108); a miss clears bResult.
        unsigned int ownerID = System->FindObjectIDByName(&it->first, ControllerID);
        CContentSpaceObj* owner = nullptr;
        if (it->first == "Player")
        {
            CContentPlayerState* ownerPlayer = FindContentPlayerStateByShip(&ownerID);
            if (ownerPlayer == nullptr)
                ownerPlayer = FindContentPlayerState(*playerID);
            if (ownerPlayer != nullptr && ownerPlayer->GetShipObject() != nullptr)
                owner = ownerPlayer->GetShipObject();
        }
        else
        {
            owner = System->FindShipOrSolar(ownerID);
        }
        if (owner != nullptr)
            owner->SetPendingComms(comms);
        else
            result = false;
    }

    // The first line from its speaker; 1.0f when the target is a player's ship (player map
    // DAT_06fd0bbc), else 0.5f.
    if (speaker == nullptr)
        return result;
    float duration = 0.5f;
    std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& players = GetContentPlayerStates();
    std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator playerIt = players.begin();
    for (; playerIt != players.end(); ++playerIt)
    {
        if (targetID == playerIt->second->GetShipID())
        {
            duration = 1.0f;
            break;
        }
    }
    System->SendComm(speaker->GetSpaceObjID(), targetID, textID, 0, 0, nullptr, duration);
    return result;
}

// FUN_06ef2a10.
bool __cdecl StartMissionDialog(unsigned int const* dialogID, unsigned int const* playerID)
{
    std::map<unsigned int, MissionDialog>::iterator it = g_MissionDialogs.find(*dialogID);
    if (it == g_MissionDialogs.end())
        return false;
    return it->second.Start(playerID);
}
