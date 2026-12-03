// The player's weapon groups: group and hardpoint bookkeeping, and the text exchange with the
// server.
//
// The class is declared in WeaponGroups.h.
//
// Retail: freelancer.exe, the weapon groups object (DAT_00674c0c).

#include "WeaponGroups.h"

#include "Interface/EventHandler.h" // SpaceCommand, SpaceSendCommand (FUN_0054bcb0)
#include "HUD.h"     // USER_ACTIVATE_ITEM
#include "Network/LoginMgr.h"            // g_Server (DAT_0067ecd0)
#include "Space/PlayerSpawn.h"         // GetPlayerConnectionID (DAT_00673344)

#include "Common/Equip.h"
#include "Common/ELauncher.h"
#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Server/Pub.h"
#include "Server/IServer.h"

#include <cstdio>
#include <cstring>
#include <string.h>

WeaponGroups g_WeaponGroups;

namespace
{
    // The toggle record (command 0x19), through FUN_0054bcb0.
    void SendToggleCommand(unsigned short equipID)
    {
        SpaceCommand command;
        memset(&command, 0, sizeof(command));
        command.postedFlag = 1;
        command.id = USER_ACTIVATE_ITEM;
        command.objectID = equipID;
        command.subObjectID = 2;
        SpaceSendCommand(&command);
    }

    // SendToServer's line buffer (004f5c20: 0x1f0 bytes at esp+0x28).
    const size_t WEAPON_GROUP_LINE_SIZE = 0x1f0;

    // True when SendToServer's line "wg = %d, %s\n" for Id and a name of NameLength characters,
    // with its terminator, fits that buffer.
    bool WeaponGroupLineFits(int id, size_t nameLength)
    {
        char number[16];
        int const numberLength = sprintf(number, "%d", id);
        return 5 + (size_t)numberLength + 2 + nameLength + 1 + 1 <= WEAPON_GROUP_LINE_SIZE;
    }
}

WeaponGroups::WeaponGroups()
    : m_Current(0)
{
    // FUN_004f53b0.
}

WeaponGroups::~WeaponGroups()
{
    // FUN_004f5410; then the member destructors.
    DeleteGroups();
}

void WeaponGroups::DeleteGroups()
{
    int const count = (int)m_Groups.size();
    for (int index = 0; index < count; ++index)
    {
        WeaponGroup* const group = m_Groups[index];
        if (group != nullptr)
        {
            delete group;
        }
    }
    m_Groups.erase(m_Groups.begin(), m_Groups.end());
}

CObject* WeaponGroups::GetShipObject() const
{
    CWatchable const* const watched = m_Ship.Target();
    if (watched == nullptr)
    {
        return nullptr;
    }
    IObjRW* const rw = ObjRwFromWatchable(watched);
    if (rw == nullptr)
    {
        return nullptr;
    }
    CBase* const base = static_cast<IObjInspectImpl*>(rw);
    if (base == nullptr)
    {
        return nullptr;
    }
    return base->m_Object;
}

void WeaponGroups::SetShip(IObjRW* newShip)
{
    // FUN_004f5520.
    CWatchable const* const watched = (newShip == nullptr)
        ? nullptr
        : reinterpret_cast<CWatchable const*>(reinterpret_cast<unsigned char const*>(newShip) + 8);
    m_Ship.Set(watched);
}

int WeaponGroups::FindGroupIndex(int id) const
{
    // FUN_004f5540.
    int const count = (int)m_Groups.size();
    for (int index = 0; index < count; ++index)
    {
        if (m_Groups[index]->id == id)
        {
            return index;
        }
    }
    return -1;
}

void WeaponGroups::StoreActive(int id)
{
    // FUN_004f5580. The group, or a new one appended.
    WeaponGroup* group = nullptr;
    int const count = (int)m_Groups.size();
    for (int index = 0; index < count; ++index)
    {
        if (m_Groups[index]->id == id)
        {
            group = m_Groups[index];
            break;
        }
    }
    if (group != nullptr)
    {
        group->hardpoints.erase(group->hardpoints.begin(), group->hardpoints.end());
    }
    else
    {
        group = new WeaponGroup;
        group->id = id;
        m_Groups.insert(m_Groups.end(), group);
    }

    // The watched CEqObj's launchers (mask 0xe0); the hardpoint is read before IsActive; an
    // active one's name is appended.
    CObject* const object = GetShipObject();
    if (object != nullptr && IsObjectClass(object, CObject::CLASS_EQ_OBJ))
    {
        CEqObj* const eqObj = static_cast<CEqObj*>(object);
        EquipTraverser walk(EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER | EQUIP_TYPE_GUN);
        CEquip* equip = eqObj->m_EquipManager.Traverse(walk);
        while (equip != nullptr)
        {
            char const* const hardpoint =
                static_cast<CExternalEquip*>(equip)->GetParentHPName().m_Value;
            if (equip->IsActive())
            {
                group->hardpoints.insert(group->hardpoints.end(), 1,
                                         std::string(hardpoint, std::strlen(hardpoint)));
            }
            equip = eqObj->m_EquipManager.Traverse(walk);
        }
    }

    // Every exit sends.
    SendToServer();
}

int WeaponGroups::GetGroupEquipIDs(int id, unsigned short* outIDs, int maxIDs)
{
    // FUN_004f5790.
    int const index = FindGroupIndex(id);
    if (index == -1)
    {
        return 0;
    }
    WeaponGroup const* const group = m_Groups[index];
    int const nameCount = (int)group->hardpoints.size();

    int found = 0;
    CObject* const object = GetShipObject();
    if (object == nullptr || !IsObjectClass(object, CObject::CLASS_EQ_OBJ))
    {
        return found;
    }
    CEqObj* const eqObj = static_cast<CEqObj*>(object);
    EquipTraverser walk(EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER | EQUIP_TYPE_GUN);
    CEquip* equip = eqObj->m_EquipManager.Traverse(walk);
    while (equip != nullptr)
    {
        char const* const hardpoint =
            static_cast<CExternalEquip*>(equip)->GetParentHPName().m_Value;
        // The first matching name stores the id; a mismatch with the output already full moves
        // on to the next launcher (the port also bounds a match; retail does not).
        for (int nameIndex = 0; nameIndex < nameCount; ++nameIndex)
        {
            if (_stricmp(group->hardpoints[nameIndex].c_str(), hardpoint) == 0) // DACOM stricmp
            {
                // Retail (0x004f58e8) stores a match without testing Found against MaxIds (only a
                // mismatch tests it, 0x004f58c8); the port stores at most MaxIds.
                if (found < maxIDs)
                {
                    outIDs[found] = equip->m_ID;
                    ++found;
                }
                break;
            }
            if (found >= maxIDs)
            {
                break;
            }
        }
        equip = eqObj->m_EquipManager.Traverse(walk);
    }
    return found;
}

void WeaponGroups::Activate(int id)
{
    // FUN_004f5920.
    int const index = FindGroupIndex(id);
    CObject* const object = GetShipObject();
    if (object == nullptr || !IsObjectClass(object, CObject::CLASS_EQ_OBJ))
    {
        return;
    }
    CEqObj* const eqObj = static_cast<CEqObj*>(object);
    EquipTraverser walk(EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER | EQUIP_TYPE_GUN);

    if (index == -1)
    {
        // No such group -- toggle every active launcher off. The hardpoint is fetched and not
        // used.
        CEquip* equip = eqObj->m_EquipManager.Traverse(walk);
        while (equip != nullptr)
        {
            static_cast<CExternalEquip*>(equip)->GetParentHPName();
            if (equip->IsActive())
            {
                SendToggleCommand(equip->m_ID);
            }
            equip = eqObj->m_EquipManager.Traverse(walk);
        }
        return;
    }

    WeaponGroup const* const group = m_Groups[index];
    int const nameCount = (int)group->hardpoints.size();
    CEquip* equip = eqObj->m_EquipManager.Traverse(walk);
    while (equip != nullptr)
    {
        char const* const hardpoint =
            static_cast<CExternalEquip*>(equip)->GetParentHPName().m_Value;
        bool const wasActive = equip->IsActive();
        bool inGroup = false;
        for (int nameIndex = 0; nameIndex < nameCount; ++nameIndex)
        {
            if (_stricmp(group->hardpoints[nameIndex].c_str(), hardpoint) == 0) // DACOM stricmp
            {
                inGroup = true;
                break;
            }
        }
        if (wasActive != inGroup)
        {
            SendToggleCommand(equip->m_ID);

            // The watched ship, not tested for null before use; a launcher that is active now
            // and is a gun is aimed at the ship's target (IObjAffect slot 17).
            CShip* shipObject = nullptr;
            CObject* const watched = GetShipObject();
            if (watched != nullptr &&
                IsObjectClass(watched, CObject::CLASS_SHIP))
            {
                shipObject = static_cast<CShip*>(watched);
            }
            if (equip->IsActive() && CEGun::Cast(equip) != nullptr && m_Ship.Target() != nullptr)
            {
                IObjRW* const rw = WatchedObject(m_Ship);
                if (rw != nullptr)
                {
                    unsigned equipID = equip->m_ID; // retail widens it into a dword local
                    IObjAffect* const affect = static_cast<IObjAffect*>(rw);
                    unsigned short const subTarget = shipObject->GetSubTarget();
                    IObjRW* const target = shipObject->GetTarget();
                    affect->SetGunTarget(reinterpret_cast<unsigned short const*>(&equipID), target,
                                    subTarget, (int)GetPlayerConnectionID());
                }
            }
        }
        equip = eqObj->m_EquipManager.Traverse(walk);
    }
}

void WeaponGroups::SendToServer()
{
    // FUN_004f5c20.
    m_Text.erase(0, std::string::npos);

    // One line per hardpoint, groups in list order.
    int const count = (int)m_Groups.size();
    for (int index = 0; index < count; ++index)
    {
        WeaponGroup const* const group = m_Groups[index];
        int const nameCount = (int)group->hardpoints.size();
        for (int nameIndex = 0; nameIndex < nameCount; ++nameIndex)
        {
            char line[WEAPON_GROUP_LINE_SIZE];
            sprintf(line, "wg = %d, %s\n", group->id, group->hardpoints[nameIndex].c_str());
            m_Text.append(line, std::strlen(line));
        }
    }
    m_Text.append("\n", 1); // DAT_005cb7d0

    // IServer slot 70 with the player connection and strlen(CStr()).
    char const* const data = m_Text.c_str();
    g_Server->SetWeaponGroup(GetPlayerConnectionID(),
                             reinterpret_cast<unsigned char*>(const_cast<char*>(data)),
                             (int)std::strlen(data));
}

void WeaponGroups::ReadFromServer(char const* data, int size)
{
    // FUN_004f5e50.
    DeleteGroups();

    // Lines "<digits> , <name>" -- every compare is unsigned; a control character (< 0x20)
    // where a digit or a comma is expected ends the parse, and one inside a name ends that name
    // (the control run after it is skipped).
    unsigned char const* cursor = reinterpret_cast<unsigned char const*>(data);
    int left = size;
    while (left > 0)
    {
        // To the first digit.
        while (left > 0)
        {
            unsigned char const charValue = *cursor;
            if (charValue >= '0' && charValue <= '9')
            {
                break;
            }
            if (charValue < 0x20)
            {
                return;
            }
            ++cursor;
            --left;
        }

        int id = 0;
        bool stoppedOnDigitEnd = false;
        while (left > 0)
        {
            unsigned char const charValue = *cursor;
            if (charValue < '0' || charValue > '9')
            {
                stoppedOnDigitEnd = true;
                break;
            }
            id = id * 10 + (charValue - '0');
            ++cursor;
            --left;
        }

        if (stoppedOnDigitEnd)
        {
            // To the comma.
            bool atComma = false;
            while (left > 0)
            {
                unsigned char const charValue = *cursor;
                if (charValue == ',')
                {
                    atComma = true;
                    break;
                }
                if (charValue < 0x20)
                {
                    return;
                }
                ++cursor;
                --left;
            }
            if (atComma)
            {
                // Past the commas and spaces.
                while (left > 0)
                {
                    unsigned char const charValue = *cursor;
                    if (charValue != ',' && charValue != ' ')
                    {
                        break;
                    }
                    ++cursor;
                    --left;
                }
            }
        }

        // The name, spaces dropped, up to a control character; then past the control run.
        std::string name;
        while (left > 0)
        {
            unsigned char const charValue = *cursor;
            if (charValue < 0x20)
            {
                // Retail's first loop stops at once here (the character is <= 0x20); the
                // second skips while below 0x20.
                while (left > 0 && *cursor > 0x20)
                {
                    ++cursor;
                    --left;
                }
                while (left > 0 && *cursor < 0x20)
                {
                    ++cursor;
                    --left;
                }
                break;
            }
            if (charValue != ' ')
            {
                name.append(1, (char)charValue);
            }
            ++cursor;
            --left;
        }

        // The group with this id (appended when missing) gets the name (a copy through
        // CStr()). Retail stores the name whatever its length (004f604d..004f60c1), and
        // SendToServer formats every stored name into its 0x1f0-byte line with no length test
        // (004f5d03); the port does not store a name whose line would not fit there.
        WeaponGroup* group = nullptr;
        int const count = (int)m_Groups.size();
        for (int index = 0; index < count; ++index)
        {
            if (m_Groups[index]->id == id)
            {
                group = m_Groups[index];
                break;
            }
        }
        if (group == nullptr)
        {
            group = new WeaponGroup;
            group->id = id;
            m_Groups.insert(m_Groups.end(), group);
        }
        if (WeaponGroupLineFits(id, name.size()))
        {
            char const* const nameText = name.c_str();
            group->hardpoints.insert(group->hardpoints.end(), 1,
                                     std::string(nameText, std::strlen(nameText)));
        }
    }
}

int WeaponGroups::GetCurrent() const
{
    // FUN_004f6170.
    return m_Current;
}

void WeaponGroups::SetCurrent(int group)
{
    // FUN_004f6180.
    m_Current = group;
}

void WeaponGroups::Clear()
{
    // FUN_004f6190.
    DeleteGroups();
    SendToServer();
}

void WeaponGroups::AddHardpoint(int id, char const* hardpoint)
{
    // FUN_004f6200.
    int const index = FindGroupIndex(id);
    if (index == -1)
    {
        return;
    }
    WeaponGroup* const group = m_Groups[index];
    int const nameCount = (int)group->hardpoints.size();
    for (int nameIndex = 0; nameIndex < nameCount; ++nameIndex)
    {
        if (_stricmp(group->hardpoints[nameIndex].c_str(), hardpoint) == 0) // DACOM stricmp
        {
            return;
        }
    }
    group->hardpoints.insert(group->hardpoints.end(), 1,
                             std::string(hardpoint, std::strlen(hardpoint)));
    SendToServer();
}

void WeaponGroups::RemoveHardpoint(char const* hardpoint)
{
    // FUN_004f6380. The group count is read once; ids 0 .. Count - 1 are looked up afresh.
    int const count = (int)m_Groups.size();
    for (int groupID = 0; groupID < count; ++groupID)
    {
        int const index = FindGroupIndex(groupID);
        if (index == -1)
        {
            continue;
        }
        WeaponGroup* const group = m_Groups[index];
        int nameCount = (int)group->hardpoints.size();
        for (int nameIndex = 0; nameIndex < nameCount; ++nameIndex)
        {
            if (_stricmp(group->hardpoints[nameIndex].c_str(), hardpoint) != 0) // DACOM stricmp
                continue;

            // The same index is looked at again.
            group->hardpoints.erase(group->hardpoints.begin() + nameIndex);
            --nameCount;
            --nameIndex;
        }
    }
    SendToServer();
}
