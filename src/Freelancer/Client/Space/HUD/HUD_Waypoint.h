// HUD_Waypoint / [Waypoint]: the waypoint the player flies to, either one of the player's own
// waypoints (the list DAT_00672978, PlayerSpawn.h) or a point of the current best path
// (DAT_00672950, BestPath.h). The point is a client-side Solar ("waypoint" archetype, nickname
// "waypoint_target<n>") that the element spawns, targets through command 0x1c, spins and scales,
// and replaces with the next point once the ship gets within 150 m.
//
// Retail: freelancer.exe, class HUD_Waypoint.

#pragma once

// RTTI HUD_Waypoint : HUDItem @0, WinControl @0x38 (IDataViewOwner @0xb4). Size 0x390
// (HUDFACTORY Create FUN_004f4da0 = operator new(0x390) + FUN_004f3af0).
// vftables:
//   HUDItem face 0x005d9784 -- overrides 0 FUN_004f3cb0 (scalar deleting dtor around
//     FUN_004f3cd0) and 6 LAB_004f3de0 Render.
//   WinControl face 0x005d96cc -- overrides 0 LAB_004f4e10 (thunk, ECX -= 0x38), 9 LAB_004f3d70
//     Create (shared with HUD_DamageIndicator), 11 LAB_004f4c50 Update, 12 FUN_004d6140
//     UpdateInactive (ICF with HUD_CruiseProgress::UpdateInactive).
//
// Factory: the static HUDFACTORY<HUD_Waypoint> DAT_00674b88 ("Waypoint"; XC entry
// LAB_004f3ac0, ctor FUN_004f4d30, atexit LAB_004f3ae0 -> FUN_004cf010), vftable 0x005d97e0.
//
// DAT_00674bc8 is the live instance (set by the ctor, cleared by the dtor). It is read by
// FUN_004f4cd0, HUD_Comm's FUN_004cef30 and the other getters' callers.

#include "HUD.h"
#include "Interface/WinControl.h"

#include "Common/Object.h"

class INIReader;
class Vector;
struct IObjRW;

class CHUD_Waypoint : public CHUDItem, public CWinControl  // retail: HUD_Waypoint
{
public:
    // FUN_004f3af0 (thiscall, RET 4) -- the reader is not read.
    explicit CHUD_Waypoint(INIReader& reader);
    // FUN_004f3cd0 (scalar deleting FUN_004f3cb0; WinControl-face thunk LAB_004f4e10)
    ~CHUD_Waypoint() override;

    // HUDItem slot 6 LAB_004f3de0 (RET 8) -- keep, advance or drop the waypoint, spin it.
    void Render(CSpaceCamera* camera, float deltaSeconds) override;

    // WinControl slot 9 LAB_004f3d70 (RET 8) -- SetOffset(0, 0, -1), SetPosition(Position),
    // Win3D::Create.
    bool Create(CWin3D* newParent, void* data) override;
    // WinControl slot 11 LAB_004f4c50 -- shown only with the cursor drawn, the HUD options on
    // and a player ship; the child walk only then.
    void Update() override;
    // WinControl slot 12 FUN_004d6140 -- the show half of Update, then Win3D's inactive walk.
    void UpdateInactive() override;

    // FUN_004f42e0 (thiscall, RET 0x10) -- make Pos the waypoint: bUser / Index / Id say which
    // list entry it is. The same entry at (within 2 m) the same place only re-targets it;
    // otherwise the old waypoint Solar is released and a new one is spawned and targeted.
    // Callers: Render, SelectBestPath / SelectPlayerWaypoint (FUN_004cef30 /
    // FUN_004ceeb0), the contact list.
    void SetWaypoint(Vector const* pos, bool user, int index, int id);
    // FUN_004f42a0 (thiscall) -- with a live waypoint: its list and index, true.
    bool GetWaypointEntry(unsigned char* outUser, int* outIndex);
    // FUN_004f4b90 (thiscall) -- a live waypoint within 2 m of Pos on every axis. Called by the
    // contact list.
    bool IsWaypointAt(Vector const* pos);
    // FUN_004f4ca0 -- returns Scale.
    float GetScale() const;
    // FUN_004f4cb0 -- the waypoint Solar's IObjRW, or null.
    IObjRW* GetWaypointObject() const;
    // FUN_004f4d20 -- returns bActive.
    bool IsActive() const;

    BaseWatcher const& GetWaypoint() const { return m_Waypoint; }
    BaseWatcher& GetWaypoint() { return m_Waypoint; }

    // DAT_00674bc8 -- the live HUD_Waypoint, or null.
    static CHUD_Waypoint* GetInstance();

    // FUN_004f4cd0 (cdecl) -- the player's waypoint list was emptied: with a live, active waypoint
    // and a player ship, clear the ship's target (IObjAffect::set_target(0, SUBOBJ_ID_NONE,
    // player connection)). Callers: FUN_004c46c0 (PlayerSpawn.cpp) and 0x004c4aaa.
    static void OnPlayerWaypointsCleared();

    // FUN_004c83c0 (cdecl) -- 1 when the waypoint has a Solar, else 0 (DAT_00674bc8 is not
    // tested). Caller: the space draw.
    static int GetObjectCount();
    // FUN_004c83e0 (cdecl) -- object Index of that list: the waypoint Solar for 0, null otherwise.
    // Caller: the space draw.
    static IObjRW* GetObjectAt(int objectIndex);

    // FUN_004cef30 (cdecl) -- make best-path point Index the waypoint: target the object its
    // record names, else put the waypoint at the record's position. Retail keeps it with HUD_Comm;
    // Render calls it with 0 when a best-path waypoint is lost.
    static void SelectBestPath(int index);

    // FUN_004ceeb0 (cdecl) -- make the player's waypoint Index the waypoint: a waypoint on an object
    // sends "select target" (0x1c) for it; otherwise HUD_Waypoint::SetWaypoint(&Pos, true, Index,
    // autoID). Retail keeps it with HUD_Comm. Callers: 0x00494017,
    // HUD_Targetable_Objects::PickUnderCursor.
    static void SelectPlayerWaypoint(int index);

private:
    // Member offsets in the comments are the original's; the port leaves out the unused member noted below.
    BaseWatcher m_Waypoint;          // +0x364 the waypoint Solar (its Watchable, IObjRW + 8)
    int m_SpawnCounter;              // +0x36c -1; "waypoint_target%d" uses it, then ++
    float m_SpinAngle;               // +0x370 degrees, += 250 * Dt in Render
    unsigned char m_User;           // +0x374 1: a player waypoint, 0: a best-path point
    int m_Index;                     // +0x378 the entry's index in its list
    float m_Scale;                   // +0x37c 1.0; 0 inside 15 m, Dist / 100 inside 100 m
    unsigned char m_Reached;        // +0x380 the "objective_reached" latch
    int m_ID;                        // +0x384 -1; the player waypoint's autoID
    // The original has an int here (+0x388) that the constructor zeroes; nothing reads it.
    unsigned char m_Active;         // +0x38c the waypoint is targeted

private:
    CHUD_Waypoint(CHUD_Waypoint const&) = delete;
    CHUD_Waypoint& operator=(CHUD_Waypoint const&) = delete;
};
