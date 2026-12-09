// The player's weapon groups: a group is an id and a list of launcher hardpoint names.
//
// The server keeps the groups as text, one "wg = %d, %s\n" line per hardpoint and then "\n"
// (SendToServer, IServer::SetWeaponGroup), and hands the text back through the client callback
// LAB_0053c310 (ReadFromServer). Callers in retail: HUD_Status (SetShip, FindGroupIndex,
// StoreActive, GetGroupEquipIDs, Activate, GetCurrent, SetCurrent), that callback and the
// NeuroNet inventory (Clear, AddHardpoint, RemoveHardpoint).
//
// Retail: freelancer.exe, the static object DAT_00674c0c (0x2c bytes, no vftable; XC
// LAB_004f5380, ctor FUN_004f53b0).

#pragma once

#include "Common/Watchable.h"

#include <string>
#include <vector>

// atexit(LAB_004f53a0 -> dtor FUN_004f5410). The client callback LAB_0053c310 (ReadFromServer)
// has vftable 0x005e67e0.

struct CObject;
struct IObjRW;

// One group (retail operator new(0x14); dtor FUN_004e5620, scalar deleting dtor FUN_004f6150).
struct WeaponGroup
{
    std::vector<std::string> Hardpoints; // +0x00 (retail VC6 vector of 0x10-byte strings)
    int ID;
};

class WeaponGroups
{
public:
    // FUN_004f53b0 -- everything zero / empty.
    WeaponGroups();
    // Delete every group, then the members (text, list, watcher).
    ~WeaponGroups();

    // Watch Ship's Watchable (IObjRW + 8; null stays null).
    void SetShip(IObjRW* newShip);

    // The index in Groups of the group with this id, -1 if none.
    int FindGroupIndex(int id) const;

    // Make group Id (created when missing, emptied otherwise) hold the
    // hardpoints of the watched ship's active launchers, then SendToServer.
    void StoreActive(int id);

    // The equipment ids of the watched ship's launchers named in group Id into
    // OutIds; returns how many. At most MaxIds are stored (retail tests MaxIds only after a name mismatch).
    int GetGroupEquipIDs(int id, unsigned short* outIDs, int maxIDs);

    // Toggle (command 0x19) every launcher whose active state differs from its
    // membership in group Id, re-aiming the guns that end up active; with no such group every
    // active launcher is toggled off.
    void Activate(int id);

    // Rebuild Text and send it with IServer::SetWeaponGroup.
    void SendToServer();

    // Replace the groups with the ones parsed out of the server's text.
    void ReadFromServer(char const* data, int size);

    // FUN_004f6170 / FUN_004f6180.
    int GetCurrent() const;
    void SetCurrent(int group);

    // Delete every group, then SendToServer.
    void Clear();

    // Append Hardpoint to group Id unless the group is missing or already
    // names it (DACOM stricmp); SendToServer only when appended.
    void AddHardpoint(int id, char const* hardpoint);

    // Drop Hardpoint from the groups whose ids are 0 .. Groups.size()-1, then
    // SendToServer.
    void RemoveHardpoint(char const* hardpoint);

private:
    BaseWatcher m_Ship;                  // +0x00 the ship whose launchers are grouped
    std::vector<WeaponGroup*> m_Groups; // +0x08 (retail VC6 vector)
    std::string m_Text;                  // +0x18 the last text sent
    int m_Current;

    // The chain retail inlines four times: watched, watched - 8 (IObjRW), + 0xc
    // (IObjInspectImpl's CBase), CBase::Object -- a null anywhere gives null.
    CObject* GetShipObject() const;

    // Delete every group and empty Groups (inlined twice in retail).
    void DeleteGroups();

    WeaponGroups(WeaponGroups const&) = delete;
    WeaponGroups& operator=(WeaponGroups const&) = delete;
};

extern WeaponGroups g_WeaponGroups;
