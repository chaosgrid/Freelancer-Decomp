// The player's weapon groups: a group is an id and a list of launcher hardpoint names.
//
// The server keeps the groups as text, one "wg = %d, %s\n" line per hardpoint and then "\n"
// (SendToServer, IServer::SetWeaponGroup), and hands the text back through the client callback
// LAB_0053c310 (ReadFromServer). Callers in retail: HUD_Status (SetShip, FindGroupIndex,
// StoreActive, GetGroupEquipIds, Activate, GetCurrent, SetCurrent), that callback and the
// NeuroNet inventory (Clear, AddHardpoint, RemoveHardpoint).
//
// Retail: freelancer.exe, the static object DAT_00674c0c (0x2c bytes, no vftable; XC
// LAB_004f5380, ctor FUN_004f53b0).

#pragma once

#include "common_goods.h"

#include <string>
#include <vector>

// atexit(LAB_004f53a0 -> dtor FUN_004f5410). The client callback LAB_0053c310 (ReadFromServer)
// has vftable 0x005e67e0.

struct CObject;
struct IObjRW;

// One group (retail operator new(0x14); dtor FUN_004e5620, scalar deleting dtor FUN_004f6150).
struct FWeaponGroup
{
    std::vector<std::string> Hardpoints; // +0x00 (retail VC6 vector of 0x10-byte strings)
    int Id;                              // +0x10
};

class FWeaponGroups
{
public:
    // FUN_004f53b0 -- everything zero / empty.
    FWeaponGroups();
    // FUN_004f5410 -- delete every group, then the members (text, list, watcher).
    ~FWeaponGroups();

    // FUN_004f5520 -- watch Ship's Watchable (IObjRW + 8; null stays null).
    void SetShip(IObjRW* NewShip);

    // FUN_004f5540 -- the index in Groups of the group with this id, -1 if none.
    int FindGroupIndex(int Id) const;

    // FUN_004f5580 -- make group Id (created when missing, emptied otherwise) hold the
    // hardpoints of the watched ship's active launchers, then SendToServer.
    void StoreActive(int Id);

    // FUN_004f5790 -- the equipment ids of the watched ship's launchers named in group Id into
    // OutIds; returns how many. At most MaxIds are stored (retail tests MaxIds only after a name mismatch).
    int GetGroupEquipIds(int Id, unsigned short* OutIds, int MaxIds);

    // FUN_004f5920 -- toggle (command 0x19) every launcher whose active state differs from its
    // membership in group Id, re-aiming the guns that end up active; with no such group every
    // active launcher is toggled off.
    void Activate(int Id);

    // FUN_004f5c20 -- rebuild Text and send it with IServer::SetWeaponGroup.
    void SendToServer();

    // FUN_004f5e50 -- replace the groups with the ones parsed out of the server's text.
    void ReadFromServer(char const* Data, int Size);

    // FUN_004f6170 / FUN_004f6180.
    int GetCurrent() const;
    void SetCurrent(int Group);

    // FUN_004f6190 -- delete every group, then SendToServer.
    void Clear();

    // FUN_004f6200 -- append Hardpoint to group Id unless the group is missing or already
    // names it (DACOM stricmp); SendToServer only when appended.
    void AddHardpoint(int Id, char const* Hardpoint);

    // FUN_004f6380 -- drop Hardpoint from the groups whose ids are 0 .. Groups.size()-1, then
    // SendToServer.
    void RemoveHardpoint(char const* Hardpoint);

    BaseWatcher Ship;                  // +0x00 the ship whose launchers are grouped
    std::vector<FWeaponGroup*> Groups; // +0x08 (retail VC6 vector)
    std::string Text;                  // +0x18 the last text sent
    int Current;                       // +0x28

private:
    // The chain retail inlines four times: watched, watched - 8 (IObjRW), + 0xc
    // (IObjInspectImpl's CBase), CBase::Object -- a null anywhere gives null.
    CObject* GetShipObject() const;

    // Delete every group and empty Groups (inlined twice in retail).
    void DeleteGroups();

    FWeaponGroups(FWeaponGroups const&) = delete;
    FWeaponGroups& operator=(FWeaponGroups const&) = delete;
};

// DAT_00674c0c
extern FWeaponGroups G_WeaponGroups;
