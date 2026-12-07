// Loader for the [CharacterEncounter] RTC scripts and the code of the script object declared
// in RTCScripts.h.
//
// Retail: Content.dll, TU23 (06ed4220-06ed5390).

#include "RTCScripts.h"

#include "Core/ContentInternal.h"    // OpenContentDataINI (FUN_06f24280)
#include "Core/StaticIDs.h"   // TU23's 16 static-init thunks 06ed4220-06ed4400
#include "NPCs/NpcArchetypes.h"           // g_SpecificNpcs (DAT_06fd081c)
#include "Common/FLIDMaker.h"          // CreateID
#include "Common/INIReader.h"         // INI_Reader
#include "Server/Pub.h"      // pub::GetBaseID, pub::GF::*

#include <cstring>
#include <stdlib.h>

// FUN_06ed4420 (06ed4420-06ed446b). +0x00 / +0x04 are left unset, as in retail.
CharacterEncounter::CharacterEncounter()
    : Autoplay(false)
    , MissionTextID(0)
    , NoOfferTextID(0)
    , LoadedMissionTextID(0)
    , RelocateLocationID(0)
    , StartRoomLocationID(0)
    , SequenceID(0)
{
}

// FUN_06ed4470 (06ed4470-06ed4494).
char const* CharacterEncounter::FindActionText(int type) const
{
    for (std::vector<CharacterEncounterAction>::const_iterator it = Actions.begin();
         it != Actions.end(); ++it)
    {
        if (it->Type == type)
            return it->Text.Data;
    }
    return nullptr;
}

// FUN_06ed44a0 (06ed44a0-06ed5075, thiscall, RET 4).
bool CharacterEncounter::Load(char const* path)
{
    INIReader reader;
    bool const opened = OpenContentDataINI(path, &reader);
    if (!opened || !reader.ReadHeader())
        return opened;
    do
    {
        if (reader.IsHeader("CharacterEncounter"))
        {
            if (!reader.ReadValue())
                continue;
            do
            {
                // The action record's text is emptied on every line; its type is written
                // only by the action keys below.
                CharacterEncounterAction action;
                action.Text.Clear();
                bool actionFlag = true;
                if (reader.IsValue("Location"))
                {
                    FixedString<0x20> baseName;
                    baseName = reader.GetValueString(0);
                    FixedString<0x40> roomName;
                    roomName = reader.GetValueString(1);
                    pub::GetBaseID(BaseID, baseName.Data);
                    LocationID = pub::GF::FindLocation(BaseID, roomName.Data);
                    actionFlag = false;
                }
                else if (reader.IsValue("action"))
                    action.Type = ENCOUNTER_ACTION_ACTION;
                else if (reader.IsValue("walkup"))
                    action.Type = ENCOUNTER_ACTION_WALKUP;
                else if (reader.IsValue("greet"))
                    action.Type = ENCOUNTER_ACTION_GREET;
                else if (reader.IsValue("offer"))
                    action.Type = ENCOUNTER_ACTION_OFFER;
                else if (reader.IsValue("decision"))
                    action.Type = ENCOUNTER_ACTION_DECISION;
                else if (reader.IsValue("accept"))
                    action.Type = ENCOUNTER_ACTION_ACCEPT;
                else if (reader.IsValue("decline") || reader.IsValue("reject"))
                    action.Type = ENCOUNTER_ACTION_DECLINE;
                else
                {
                    actionFlag = false;
                    if (reader.IsValue("autoplay"))
                    {
                        Autoplay = true;
                    }
                    else if (reader.IsValue("mission_text_id"))
                    {
                        // Retail reads value 0 twice.
                        LoadedMissionTextID = reader.GetValueInt(0);
                        MissionTextID = reader.GetValueInt(0);
                    }
                    else if (reader.IsValue("nooffer_text_id"))
                    {
                        NoOfferTextID = reader.GetValueInt(0);
                    }
                    else if (reader.IsValue("relocate_player"))
                    {
                        FixedString<0x40> roomName;
                        roomName = reader.GetValueString(0);
                        if (_stricmp(roomName.Data, "Spaceflight") == 0)
                        {
                            RelocateLocationID = pub::GF::GetSpaceflightLocation();
                        }
                        else
                        {
                            unsigned int roomBaseID = BaseID;
                            if (!reader.IsValueEmpty(1))
                                pub::GetBaseID(roomBaseID, reader.GetValueString(1));
                            RelocateLocationID = pub::GF::FindLocation(roomBaseID, roomName.Data);
                        }
                    }
                    else if (reader.IsValue("start_room"))
                    {
                        FixedString<0x40> roomName;
                        roomName = reader.GetValueString(0);
                        unsigned int roomBaseID = BaseID;
                        if (!reader.IsValueEmpty(1))
                            pub::GetBaseID(roomBaseID, reader.GetValueString(1));
                        StartRoomLocationID = pub::GF::FindLocation(roomBaseID, roomName.Data);
                    }
                }
                if (actionFlag)
                {
                    action.Text = reader.GetValueString();
                    Actions.push_back(action);
                }
            } while (reader.ReadValue());
        }
        else if (reader.IsHeader("Reserve"))
        {
            if (!reader.ReadValue())
                continue;
            int spot;
            do
            {
                if (reader.IsValue("spot") &&
                    pub::GF::GetCharacterPlacementByName(LocationID, reader.GetValueString(),
                                                         spot) == 0)
                {
                    ReservedSpots.push_back(spot);
                }
            } while (reader.ReadValue());
        }
        else if (reader.IsHeader("Char"))
        {
            RTCScriptRole role;
            role.Role.Clear();
            role.Character = nullptr;
            role.Spot = -1;
            if (reader.ReadValue())
            {
                do
                {
                    if (reader.IsValue("actor"))
                    {
                        // Unless a character is already set, the specific NPC of the same name.
                        role.Role = reader.GetValueString();
                        if (role.Character == nullptr)
                        {
                            unsigned int const key = CreateID(reader.GetValueString());
                            NpcCharacterDescMap::const_iterator it = g_SpecificNpcs.find(key);
                            if (it != g_SpecificNpcs.end())
                                role.Character = &it->second;
                        }
                    }
                    else if (reader.IsValue("spot"))
                    {
                        // The result is not tested.
                        pub::GF::GetCharacterPlacementByName(LocationID, reader.GetValueString(),
                                                             role.Spot);
                    }
                    else if (reader.IsValue("npc"))
                    {
                        // Replaces any earlier character.
                        unsigned int const key = CreateID(reader.GetValueString());
                        NpcCharacterDescMap::const_iterator it = g_SpecificNpcs.find(key);
                        if (it != g_SpecificNpcs.end())
                            role.Character = &it->second;
                    }
                    else if (reader.IsValue("fidget"))
                    {
                        role.Fidget = reader.GetValueString();
                    }
                } while (reader.ReadValue());
            }
            Roles.push_back(role);
        }
    } while (reader.ReadHeader());
    return opened;
}
