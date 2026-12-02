// Loader for the [CharacterEncounter] RTC scripts and the code of the script object declared
// in RtcScripts.h.
//
// Retail: Content.dll, TU23 (06ed4220-06ed5390).

#include "Bases/RtcScripts.h"

#include "Core/ContentInternal.h"    // OpenContentDataINI (FUN_06f24280)
#include "Core/ContentStaticIds.h"   // TU23's 16 static-init thunks 06ed4220-06ed4400
#include "NPCs/NpcArchetypes.h"           // g_SpecificNpcs (DAT_06fd081c)
#include "Common/FLIDMaker.h"          // CreateID
#include "Common/INIReader.h"         // INI_Reader
#include "Server/Pub.h"      // pub::GetBaseID, pub::GF::*

#include <cstring>
#include <stdlib.h>

// FUN_06ed4420 (06ed4420-06ed446b). +0x00 / +0x04 are left unset, as in retail.
CharacterEncounter::CharacterEncounter()
    : m_Autoplay(false)
    , m_MissionTextID(0)
    , m_NoOfferTextID(0)
    , m_LoadedMissionTextID(0)
    , m_RelocateLocationID(0)
    , m_StartRoomLocationID(0)
    , m_SequenceID(0)
{
}

// FUN_06ed4470 (06ed4470-06ed4494).
char const* CharacterEncounter::FindActionText(int type) const
{
    for (std::vector<CharacterEncounterAction>::const_iterator it = m_Actions.begin();
         it != m_Actions.end(); ++it)
    {
        if (it->type == type)
            return it->text.data;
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
                action.text.length = 0;
                action.text.data[0] = '\0';
                bool actionFlag = true;
                if (reader.IsValue("Location"))
                {
                    FixedString<0x20> baseName;
                    baseName = reader.GetValueString(0);
                    FixedString<0x40> roomName;
                    roomName = reader.GetValueString(1);
                    pub::GetBaseID(m_BaseID, baseName.data);
                    m_LocationID = pub::GF::FindLocation(m_BaseID, roomName.data);
                    actionFlag = false;
                }
                else if (reader.IsValue("action"))
                    action.type = ENCOUNTER_ACTION_ACTION;
                else if (reader.IsValue("walkup"))
                    action.type = ENCOUNTER_ACTION_WALKUP;
                else if (reader.IsValue("greet"))
                    action.type = ENCOUNTER_ACTION_GREET;
                else if (reader.IsValue("offer"))
                    action.type = ENCOUNTER_ACTION_OFFER;
                else if (reader.IsValue("decision"))
                    action.type = ENCOUNTER_ACTION_DECISION;
                else if (reader.IsValue("accept"))
                    action.type = ENCOUNTER_ACTION_ACCEPT;
                else if (reader.IsValue("decline") || reader.IsValue("reject"))
                    action.type = ENCOUNTER_ACTION_DECLINE;
                else
                {
                    actionFlag = false;
                    if (reader.IsValue("autoplay"))
                    {
                        m_Autoplay = true;
                    }
                    else if (reader.IsValue("mission_text_id"))
                    {
                        // Retail reads value 0 twice.
                        m_LoadedMissionTextID = reader.GetValueInt(0);
                        m_MissionTextID = reader.GetValueInt(0);
                    }
                    else if (reader.IsValue("nooffer_text_id"))
                    {
                        m_NoOfferTextID = reader.GetValueInt(0);
                    }
                    else if (reader.IsValue("relocate_player"))
                    {
                        FixedString<0x40> roomName;
                        roomName = reader.GetValueString(0);
                        if (_stricmp(roomName.data, "Spaceflight") == 0)
                        {
                            m_RelocateLocationID = pub::GF::GetSpaceflightLocation();
                        }
                        else
                        {
                            unsigned int roomBaseID = m_BaseID;
                            if (!reader.IsValueEmpty(1))
                                pub::GetBaseID(roomBaseID, reader.GetValueString(1));
                            m_RelocateLocationID = pub::GF::FindLocation(roomBaseID, roomName.data);
                        }
                    }
                    else if (reader.IsValue("start_room"))
                    {
                        FixedString<0x40> roomName;
                        roomName = reader.GetValueString(0);
                        unsigned int roomBaseID = m_BaseID;
                        if (!reader.IsValueEmpty(1))
                            pub::GetBaseID(roomBaseID, reader.GetValueString(1));
                        m_StartRoomLocationID = pub::GF::FindLocation(roomBaseID, roomName.data);
                    }
                }
                if (actionFlag)
                {
                    action.text = reader.GetValueString();
                    m_Actions.push_back(action);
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
                    pub::GF::GetCharacterPlacementByName(m_LocationID, reader.GetValueString(),
                                                         spot) == 0)
                {
                    m_ReservedSpots.push_back(spot);
                }
            } while (reader.ReadValue());
        }
        else if (reader.IsHeader("Char"))
        {
            RTCScriptRole role;
            role.role.length = 0;
            role.role.data[0] = '\0';
            role.character = nullptr;
            role.spot = -1;
            if (reader.ReadValue())
            {
                do
                {
                    if (reader.IsValue("actor"))
                    {
                        // Unless a character is already set, the specific NPC of the same name.
                        role.role = reader.GetValueString();
                        if (role.character == nullptr)
                        {
                            unsigned int const key = CreateID(reader.GetValueString());
                            NpcCharacterDescMap::const_iterator it = g_SpecificNpcs.find(key);
                            if (it != g_SpecificNpcs.end())
                                role.character = &it->second;
                        }
                    }
                    else if (reader.IsValue("spot"))
                    {
                        // The result is not tested.
                        pub::GF::GetCharacterPlacementByName(m_LocationID, reader.GetValueString(),
                                                             role.spot);
                    }
                    else if (reader.IsValue("npc"))
                    {
                        // Replaces any earlier character.
                        unsigned int const key = CreateID(reader.GetValueString());
                        NpcCharacterDescMap::const_iterator it = g_SpecificNpcs.find(key);
                        if (it != g_SpecificNpcs.end())
                            role.character = &it->second;
                    }
                    else if (reader.IsValue("fidget"))
                    {
                        role.fidget = reader.GetValueString();
                    }
                } while (reader.ReadValue());
            }
            m_Roles.push_back(role);
        }
    } while (reader.ReadHeader());
    return opened;
}
