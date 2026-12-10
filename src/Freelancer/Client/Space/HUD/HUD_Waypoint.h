// CHUD_Waypoint / [Waypoint]: the waypoint the player flies to, either one of the player's own
// waypoints (the list in PlayerSpawn.h) or a point of the current best path (BestPath.h). The
// point is a client-side Solar ("waypoint" archetype, nickname "waypoint_target<n>") that the
// element spawns, targets, spins and scales, and replaces with the next point once the ship
// gets within 150 m.
//
// Retail: freelancer.exe, class HUD_Waypoint.

#pragma once

#include "HUD.h"
#include "Interface/WinControl.h"

#include "Common/Object.h"

class INIReader;
class Vector;
struct IObjRW;

class CHUD_Waypoint : public CHUDItem, public CWinControl  // retail: HUD_Waypoint
{
public:
    // The reader is not read.
    explicit CHUD_Waypoint(INIReader& reader);
    ~CHUD_Waypoint() override;

    // Keep, advance or drop the waypoint, spin it.
    void Render(CSpaceCamera* camera, float deltaSeconds) override;

    // SetOffset(0, 0, -1), SetPosition(Placement.translation), CWin3D::Create.
    bool Create(CWin3D* newParent, void* data) override;
    // Shown only with the cursor drawn, the HUD options on and a player ship; the child walk
    // only then.
    void Update() override;
    // The show half of Update, then CWin3D's inactive walk.
    void UpdateInactive() override;

    // Make pos the waypoint: user / index / id say which list entry it is. The same entry at
    // (within 2 m) the same place only re-targets it; otherwise the old waypoint Solar is
    // released and a new one is spawned and targeted. Callers: Render, SelectBestPath /
    // SelectPlayerWaypoint, the contact list.
    void SetWaypoint(Vector const* pos, bool user, int index, int id);
    // With a live waypoint: its list and index, true.
    bool GetWaypointEntry(unsigned char* outUser, int* outIndex);
    // A live waypoint within 2 m of Pos on every axis. Called by the
    // contact list.
    bool IsWaypointAt(Vector const* pos);
    // Returns m_Scale.
    float GetScale() const;
    // The waypoint Solar's IObjRW, or null.
    IObjRW* GetWaypointObject() const;
    // Returns m_Active.
    bool IsActive() const;

    BaseWatcher const& GetWaypoint() const { return m_Waypoint; }
    BaseWatcher& GetWaypoint() { return m_Waypoint; }

    // The live CHUD_Waypoint, or null.
    static CHUD_Waypoint* GetInstance();

    // The player's waypoint list was emptied: with a live, active waypoint and a player ship,
    // clear the ship's target (IObjAffect::SetTarget(nullptr, SUBOBJ_ID_NONE, player
    // connection)). Callers: PlayerSpawn.cpp.
    static void OnPlayerWaypointsCleared();

    // 1 when the waypoint has a Solar, else 0 (the instance is not tested for null). Caller:
    // the space draw.
    static int GetObjectCount();
    // Object objectIndex of that list: the waypoint Solar for 0, null otherwise.
    // Caller: the space draw.
    static IObjRW* GetObjectAt(int objectIndex);

    // Make best-path point index the waypoint: target the object its record names, else put
    // the waypoint at the record's position. Render calls it with 0 when a best-path waypoint
    // is lost.
    static void SelectBestPath(int index);

    // Make the player's waypoint index the waypoint: a waypoint on an object targets that
    // object; otherwise SetWaypoint(&Pos, true, index, AutoID). Callers include
    // CHUDTargetableObjects::PickUnderCursor.
    static void SelectPlayerWaypoint(int index);

private:
    BaseWatcher m_Waypoint;          // the waypoint Solar
    int m_SpawnCounter;              // -1; "waypoint_target%d" uses it, then ++
    float m_SpinAngle;               // degrees, += 250 * deltaSeconds in Render
    unsigned char m_User;           // 1: a player waypoint, 0: a best-path point
    int m_Index;                     // the entry's index in its list
    float m_Scale;                   // 1.0; 0 inside 15 m, distance / 100 inside 100 m
    unsigned char m_Reached;        // the "objective_reached" latch
    int m_ID;                        // -1; the player waypoint's AutoID
    // The original has an int here that the constructor zeroes; nothing reads it.
    unsigned char m_Active;         // the waypoint is targeted

private:
    CHUD_Waypoint(CHUD_Waypoint const&) = delete;
    CHUD_Waypoint& operator=(CHUD_Waypoint const&) = delete;
};
