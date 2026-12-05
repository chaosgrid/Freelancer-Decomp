// Private to HUDTargetableObjects.cpp and its parts (Pick, OffScreen, Alerts) and
// HUDHazardWarning.cpp: the constants, helpers and variables more than one of them uses.
//
// Retail: freelancer.exe, Client\Space\HUD_Targetable_Objects.cpp, class HUD_Targetable_Objects.

#pragma once

class CClientGameobj;
struct CObject;
struct HUDContactRecord;
struct IObjRW;

// The inlined `+0xc (the CBase face) -> +4 (CBase::Object)` chain on an IObjRW / gameobj.
CObject* CObjectOfObjRW(IObjRW* objRW);

CObject* CObjectOfGameobj(CClientGameobj* gameobj);

// .data 0x00612434 -- the radar range assumed without a scanner (only read).
constexpr float DEFAULT_RADAR_RANGE = 2500.0f;

// DAT_00674b74 -- an object id the Render tree forces as the pick (written by
// DrawOffScreenContact; cleared by DrawTargetReticle, DrawWaypointArrow and
// DrawOffScreenContact). Read by PickUnderCursor only.
extern unsigned g_HUDPickOverrideID;

// DAT_00674b78 -- the waypoint record the Render tree found under the cursor (written by
// DrawWaypointArrow and DrawOffScreenContact; cleared by Render and DrawOffScreenContact).
// Read by PickUnderCursor only.
extern HUDContactRecord const* g_HUDHoverRecord;

// The test every alert timer uses: only an ordered "below" stops; above, equal or unordered
// goes on.
bool NotBelow(double value, float limit);

// The player's CObject, kept only when the class has all of Mask (the inlined player-ship
// lookups).
CObject* PlayerObjectOfClass(IObjRW* player, unsigned mask);

// FUN_00489e80(Id, 0).
void QueueHazardVoiceLine(unsigned voiceID);
