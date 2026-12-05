// HUD_Targetable_Objects: the in-space overlay that brackets every object the player's scanner
// sees (plus the nav waypoint and the best-path waypoint), tracks the contact nearest the mouse,
// draws the lead-fire markers, the reticle and the four alert icons, and resolves the object
// under the cursor for the "select target" command.
//
// Retail: freelancer.exe, Client\Space\HUD_Targetable_Objects.cpp.

#pragma once

// RTTI .?AUHUD_Targetable_Objects@@ : HUDItem @0, WinControl @0x38 (Win3D @0x38, IDataViewOwner
// @0xb4), Event::Handler @0x364. Size 0x93c (HUDFACTORY Create FUN_004f28a0: operator new(0x93c)).
//   ctor FUN_004e8fe0 (INI_Reader& never read), dtor FUN_004ea7b0 (scalar deleting
//   FUN_004ea6c0).
//   vftables: HUDItem face 0x005d950c (11 slots), WinControl face 0x005d9454 (45 slots),
//             IDataViewOwner face 0x005d9448 (WinControl's defaults), Handler 0x005d9440.
//
// HUDItem-face overrides: 0 FUN_004ea6c0 dtor, 5 LAB_004ead20 SetTarget, 6 LAB_004ec450 Render.
// WinControl-face overrides: 0 LAB_004f3a60 (this-adjusting thunk to the dtor), 9 FUN_004f17c0
// Create. Handler: 0 LAB_004ed910 OnEvent.
//
// DAT_00674b70 holds the live instance (set by the ctor, cleared by the dtor); every retail
// reader calls through it without a null test.

#include "Common/Graphics/MeshHolder.h"
#include "Interface/EventHandler.h"
#include "Common/Fonts/FontString.h"
#include "HUD.h"
#include "Interface/WinControl.h"

#include "Common/Equip.h"
#include "Common/Object.h"  // CObject, Vector

#include <list>
#include <map>
#include <vector>

class INIReader;
class IFont;
struct IObjRW;
struct ICamera;
struct CSpaceCamera;
struct ButtonMontageTile;
class CClientGameobj;
class CNNTextControl;
class CEScanner;   // UtilityEquip.h
struct ScanList;   // UtilityEquip.h
struct CShip;      // Ship.h
struct CSimple;    // Simple.h

// -------------------------------------------------------------------------------------------
// The per-contact record, 0x34 bytes. HUD_Targetable_Objects keeps a std::vector of them at
// +0x370 (one per scanner entry, rebuilt by FUN_004ed180) and two standalone ones: the nav
// waypoint at +0x380 and the best-path waypoint at +0x3b4. Offsets from FUN_004ed180's stores.
// -------------------------------------------------------------------------------------------
struct HUDContactRecord
{
    unsigned typeFlags;         // +0x00 the object's type mask (get_type)
    Vector screen;              // +0x04 projected position (FUN_004ecfd0)
    Vector world;               // +0x10 world position (get_position)
    unsigned objectID;          // +0x1c get_id
    float screenRadius;         // +0x20 the bracket's half size in pixels (FUN_004ecfd0)
    unsigned char hot;         // +0x24 the contact nearest the mouse (FUN_004ed180 tail)
    float distance;             // +0x28 distance to the player (FUN_004ecfd0)
    unsigned char watchListed; // +0x2c the client gameobj's +0xa8 byte (FUN_005416c0 lookup)
    unsigned char onScreen;    // +0x2d FUN_004ecfd0 succeeded
    unsigned char playerShip;  // +0x2e a CShip with +0x2bd (m_IsPlayer) set
    unsigned char valid;       // +0x2f the record holds a waypoint (standalone records only)
    unsigned char isBestPath;  // +0x30 the object is the best-path waypoint's
    unsigned char isWaypoint;  // +0x31 the object is the nav waypoint's
};

static_assert(sizeof(HUDContactRecord) == 0x34, "retail contact record stride 0x34");

// The lead-fire marker FUN_004ebf70 and FUN_004f1dd0 append to the list at +0x910 (node value
// 0x20 bytes): a watcher on the target, the lead position and its projection. Render empties the
// list first (FUN_004f2d50).
struct HUDLeadMarker
{
    BaseWatcher target;         // +0x00
    Vector leadWorld;           // +0x08 CShip::get_tgt_lead_fire_pos
    Vector leadScreen;          // +0x14 ICamera::ProjectVec of leadWorld
};

// The Font::String value of the name-label map at +0x8fc: retail's map node carries a bare
// Font::String (ctor FUN_004144b0); this wrapper only adds non-copyability.
struct HUDNameLabel
{
    HUDNameLabel() = default;
    ~HUDNameLabel() = default;

    FontString text;

private:
    HUDNameLabel(HUDNameLabel const&) = delete;
    HUDNameLabel& operator=(HUDNameLabel const&) = delete;
};

// FUN_0051ddd0's 0x18-byte result (starts as {0, -1, 0, 0, 0, 0}, filled from the first accepted
// PhySys hit): the object under a camera ray. HUD_Targetable_Objects keeps the last one at
// +0x3f0 (the ctor writes the same start values), and FUN_004ed9f0 builds one on its stack.
struct CameraRayHit
{
    CObject* object;            // +0x00 GetRoot of the hit part's object; null for no hit
    long instance;              // +0x04 the hit part's engine instance (-1 for no hit)
    Vector point;               // +0x08 the hit point
    float distance;             // +0x14 |Point - camera position|
};

static_assert(sizeof(CameraRayHit) == 0x18, "FUN_0051dd20 result is 0x18 bytes");

// FUN_0051ddd0 (cdecl, returns Out) -- cast a ray from the camera's position to *To through the
// active system (PhySys::FindRayCollisions, at most 8 hits) and keep the first hit whose object
// and root are not Ignore and whose part (the hit's +0x1c word) is not a shield part. With
// bSkipCloaked, a hit whose root is a fully cloaked ship (m_CloakPercent >= 1.0) is passed over
// too.
// Retail keeps it with the space cameras; its only caller is FUN_0051dd20.
CameraRayHit* CameraRayPickTo(CameraRayHit* out, ICamera* camera, Vector const* to,
                               CObject const* ignore, bool skipCloaked);
// FUN_0051dd20 (cdecl, returns Out) -- unproject the screen point through Camera, stretch the
// direction to 1e7 and pick along it with FUN_0051ddd0. Callers: Render, PickUnderCursor.
CameraRayHit* CameraRayPick(CameraRayHit* out, ICamera* camera, float screenX, float screenY,
                             CObject const* ignore, bool skipCloaked);

// The four float rectangles the ctor measures from the bar meshes (FUN_0059f0d0 extents:
// maxX, minX, maxY, minY, maxZ, minZ).
struct HUDMeshRect
{
    float left;                 // +0x0 minX
    float bottom;               // +0x4 minY (health / shield bars: minZ)
    float width;                // +0x8 maxX - minX
    float top;                  // +0xc maxY (bars: maxZ); the reticle keeps its height here
};

class CHUDTargetableObjects : public CHUDItem, public CWinControl, public CEventHandler
{
public:
    // FUN_004e8fe0 -- built by HUDFACTORY<CHUDTargetableObjects>::Create (FUN_004f28a0), which
    // passes the reader of the (empty) [Targetable_Objects] section; the ctor never reads it.
    explicit CHUDTargetableObjects(INIReader& reader);
    // FUN_004ea7b0
    ~CHUDTargetableObjects() override;

    // --- HUDItem face ---
    // slot 5 LAB_004ead20 -- FUN_004c81a0, then the watched ship's scanner (FindFirst(0x80000)
    // + CEScanner::cast) into +0x368.
    void SetTarget(IObjRW* target) override;
    // slot 6 LAB_004ec450
    void Render(CSpaceCamera* camera, float deltaSeconds) override;

    // --- WinControl face ---
    // slot 9 FUN_004f17c0 -- SetPosition(own position), Win3D::Create, and on success
    // RegisterEvent(6) on the handler face.
    bool Create(CWin3D* newParent, void* data) override;

    // --- Event::Handler face ---
    // slot 0 LAB_004ed910
    bool OnEvent(unsigned msgID) override;

    // FUN_004f1da0 -- copy the aim point at +0x91c into Out; returns Out.
    Vector* GetAimPoint(Vector* out) const;

    // FUN_004ec400's body on this instance: clear the low two bits of +0x6c on the four alerts.
    void HideAlerts();

private:
    // FUN_004ecfd0 (retail thiscall, but the body never reads this) -- project World through the
    // listener camera (FUN_0040f130); with the point beyond the near plane and on the surface,
    // fill Screen / screenRadius. Distance to the player is always written. True when on screen.
    static bool ProjectContact(Vector const* world, float radius, Vector* outScreen,
                               float* outScreenRadius, float* outDistance);
    // FUN_004ed180
    void RebuildContacts();
    // FUN_004ed9f0 -- what a click would select: fills m_PickID / m_PickSubObjID
    // (+0x448 / +0x446). A click on the nav or best-path waypoint's bracket selects that waypoint
    // unless bQuiet (then the result is false); otherwise the bracketed contact, else the camera
    // ray's object, else the pickable client object nearest the cursor, with a hostile contact
    // under the cursor taking over when it is nearer ("hostile pick assistance").
    // Callers: OnEvent (once with bQuiet 1, once with bQuiet 0).
    bool PickUnderCursor(bool quiet);
    // FUN_004edeb0 -- the id and sub-object a camera ray hit selects: a
    // simple within the scanner's radar range of the player's ship (an object with none of the
    // type bits 7 always, others within 45 radii), a solar's parent for a solar with one; the
    // sub-object from CEqObj::inst_to_subobj_id, SUBOBJ_ID_ROOT reported as SUBOBJ_ID_NONE.
    void PickRayTarget(CameraRayHit const* hit, unsigned* outID, unsigned short* outSubObjID);
    // FUN_004ee100 -- the client object of ObjDB bucket 2 that is a simple whose CSimple+0xe0 low
    // byte has bit 7, whose doubled bracket holds the cursor and which is nearest the player; null
    // unless that distance is under 11000.
    CClientGameobj* FindPickableNearCursor();
    // FUN_004f1c20 -- the nearest on-screen contact of type 0x10000 that is hostile
    // to the player (FUN_0045a490 == -1) and whose bracket circle holds the cursor.
    IObjRW* FindHostileContactNearCursor();

    // --- the Render tree (LAB_004ec450) ---
    // FUN_004ebf70 -- the contact brackets (FUN_004eada0) in each contact's colour, and a lead
    // marker for each contact the player's ship can lead-fire at.
    void DrawContactMarkers();
    // FUN_004eada0 (retail thiscall, but the body never reads this) -- one contact's bracket as
    // 2-wide lines (FUN_005a2940) around Record's screen square: corner cuts for a hostile,
    // corner angles otherwise, the side bars between the cuts for a watch-listed hostile, and
    // side marks for a player ship (blue when watch-listed) or a watch-listed object. Color
    // points at RGBA bytes. Nothing for a zero bracket radius. Sole caller: DrawContactMarkers.
    static void DrawContactBracket(HUDContactRecord const* record, unsigned long const* color,
                                   bool hostile, bool watchListed);
    // FUN_004ee260 -- the waypoint and best-path markers with their labels, every scanned
    // contact's reticle / off-screen arrow and player-ship name label, then the ship's target
    // when the scan did not already draw it.
    void DrawTargetReticle();
    // FUN_004ebde0 (retail thiscall; this and the third argument are never read) -- a diamond of
    // 2-wide lines through the four edge midpoints of Record's screen square, in the colour of
    // the RGBA bytes at Color. Caller: DrawTargetReticle (nav waypoint, best path).
    static void DrawWaypointMarker(HUDContactRecord const* record, unsigned long const* color,
                                   int unused);
    // FUN_004f0620 -- the edge arrow of an off-screen waypoint record, and the
    // pick of that record when the cursor is over the arrow (DAT_00674b78 / DAT_00674b74).
    void DrawWaypointArrow(HUDContactRecord const* record);
    // FUN_004ef030 -- the reticle of an on-screen target (Object / Record):
    // corner tiles (or the waypoint tile), the hat, the health / shield bars, the caption, the
    // range and toughness read-outs, and the lead-fire marker.
    void DrawOnScreenTarget(IObjRW* object, HUDContactRecord const* record);
    // DrawOnScreenTarget's phases (FUN_004ef030 runs them inline): the bars, the name caption,
    // a ship's toughness, the lead-fire marker.
    void DrawReticleBars(Transform const& reticle, bool healthBar, bool shieldActive, float health,
                         float shieldFraction);
    void DrawTargetCaption(HUDContactRecord const* record, CSimple const* simple, CShip const* ship,
                           bool playerOwned, HUDWideText& caption, Vector const& p, float scale,
                           double reticleHeight, bool waypointObject);
    void DrawShipToughness(IObjRW* object, Vector const& p, float scale, double reticleHeight,
                           double reticleWidth);
    void AddLeadMarker(IObjRW* object, IObjRW* player);
    // FUN_004eef50 -- the range read-out at Point: Distance less Radius
    // (when Radius > 0, not below 0) as "%d M" up to 2000, else "%d.%d K"; the text control
    // (+0x40c) placed (SetProperty 5) and drawn. Unused1 (always &DAT_00674b54) and Unused3
    // (the record) are not read.
    void DrawRangeLabel(void const* unused1, float radius, HUDContactRecord const* unused3,
                        int distance, Vector const* point);
    // FUN_004f0900 -- the edge arrow of an off-screen contact; bIsTarget for
    // the player's target.
    void DrawOffScreenContact(IObjRW* object, HUDContactRecord const* record, bool isTarget);
    // DrawOffScreenContact's bars of the target (FUN_004f0900 runs them inline).
    void DrawOffScreenTargetBars(IObjRW* object, Transform const& arrowXform);
    // FUN_004f1dd0 -- a lead marker for every fully on-screen object of ObjDB bucket 9 with a
    // collision state that the player's ship can lead-fire at.
    void CollectLeadMarkers();
    // FUN_004f2070 -- a small cross on each lead marker (FUN_005a2940).
    void DrawLeadMarkers();
    // FUN_004f2220 -- the aim point at +0x91c.
    void UpdateAimPoint();
    // FUN_004f18d0 -- the missile alert: blinks while a missile targets the player's ship, faster
    // the nearer it is; the first sighting queues "incoming_missile" / "incoming_torpedo".
    void UpdateMissileAlert();
    // FUN_004f1800 -- the trail alert: blinks while a ship trails the player's ship within 500.
    void UpdateTrailAlert();
    // FUN_004f1b40 -- the lag alert (multiplayer only): lit above 600 ms ping, blinking red
    // above 1200 ms.
    void UpdateLagAlert();

    // Instance state (offsets from the ctor and the functions that read them).
    CEScanner* m_Scanner;                          // +0x368 LAB_004ead20
    ScanList* m_ScanEntries;                       // +0x36c Scanner + 0x24 (FUN_004ed180)
    std::vector<HUDContactRecord> m_Contacts;     // +0x370
    HUDContactRecord m_WaypointRecord;            // +0x380 nav waypoint (FUN_004c46a0)
    HUDContactRecord m_BestPathRecord;            // +0x3b4 best-path waypoint (FUN_004c4ff0)
    int m_HotIndex;                                // +0x3e8 the contact under the mouse, -1 none
    float m_HotScreenRadius;                       // +0x3ec its bracket radius (1e8 when none)
    CameraRayHit m_RayHit;                        // +0x3f0 FUN_0051dd20 under the mouse
    CSimple* m_RayObject;                          // +0x408 unscanned object under the mouse
    CNNTextControl* m_ReticleRangeText;             // +0x40c TextControl
    CWinControl* m_MissileAlert;                    // +0x410 StaticControl
    CWinControl* m_TrailAlert;                      // +0x414
    CWinControl* m_RadiationAlert;                  // +0x418
    CWinControl* m_LagAlert;                        // +0x41c
    float m_MissileBlinkTimer;                     // +0x420 0.1f (FUN_004f18d0)
    float m_MissileBlinkPeriod;                    // +0x424 0.1f; sqrt(nearest) * 0.001, >= 0.1
    unsigned char m_MissileBlinkOn;               // +0x428 1
    float m_TrailBlinkTimer;                       // +0x42c 0.5f (FUN_004f1800)
    float m_TrailBlinkPeriod;                      // +0x430 0.5f
    unsigned char m_TrailBlinkOn;                 // +0x434 1
    float m_RadiationBlinkTimer;                   // +0x438 0.7f (Render)
    unsigned char m_RadiationBlinkOn;             // +0x43c 1
    float m_LagTimer;                              // +0x440 1.0f (FUN_004f1b40)
    unsigned char m_LagBlinkOn;                   // +0x444 0
    unsigned short m_PickSubObjID;                 // +0x446 SUBOBJ_ID_NONE
    unsigned m_PickID;                             // +0x448 0
    unsigned char m_MissileWarned;                // +0x44c 0; the missile voice line was queued
    CClientMeshHolder m_TargetArrow;               // +0x450 hud_targetarrow.3db
    CClientMeshHolder m_TargetArrowHat;            // +0x478 hud_targetarrowhat.3db
    CClientMeshHolder m_TargetArrowPlayer;         // +0x4a0 hud_targetarrowplayer.3db
    CClientMeshHolder m_TargetHealth;              // +0x4c8 hud_targethealth.3db
    CClientMeshHolder m_TargetShields;             // +0x4f0 hud_targetshields.3db
    CClientMeshHolder m_TargetArrowQuotes;         // +0x518 hud_targetarrowquotes.3db
    CClientMeshHolder m_NonselectedArrow;          // +0x540 hud_nonselectedarrow.3db
    CClientMeshHolder m_NonselectedArrowHat;       // +0x568 hud_nonselectedarrowhat.3db
    CClientMeshHolder m_NonselectedArrowQuotes;    // +0x590 hud_nonselectedarrowquotes.3db
    CClientMeshHolder m_NonselectedPlayerArrow;    // +0x5b8 hud_nonselectedplayerarrow.3db
    CClientMeshHolder m_LootArrow;                 // +0x5e0 hud_lootarrow.3db
    HUDMeshRect m_HealthBarRect;                  // +0x608 hud_targethealth extents
    HUDMeshRect m_ShieldBarRect;                  // +0x618 hud_targetshields extents
    CClientMeshHolder m_Reticle;                   // +0x628 hud_reticle.3db
    CClientMeshHolder m_ReticleQuotes;             // +0x650 hud_reticle_quotes.3db
    CClientMeshHolder m_ReticleArrows;             // +0x678 hud_reticle_arrows.3db
    CClientMeshHolder m_ReticleHealth;             // +0x6a0 hud_reticle_health.3db
    CClientMeshHolder m_ReticleShields;            // +0x6c8 hud_reticle_shields.3db
    CClientMeshHolder m_WaypointReticle;           // +0x6f0 hud_waypointreticle.3db
    CClientMeshHolder m_SelectedWaypoint;          // +0x718 hud_selectedwaypoint.3db
    CClientMeshHolder m_NonselectedWaypoint;       // +0x740 hud_nonselectedwaypoint.3db
    float m_WaypointReticleWidth;                  // +0x768 maxX - minX
    float m_WaypointReticleHeight;                 // +0x76c maxY - minY
    HUDMeshRect m_ReticleRect;                    // +0x770 minX, minY, width, height
    HUDMeshRect m_ReticleHealthRect;              // +0x780 minX, minY, width, maxY
    HUDMeshRect m_ReticleShieldsRect;             // +0x790
    ButtonMontageTile* m_CurrentTargetCorner;     // +0x7a0 FUN_0055a360 tiles
    ButtonMontageTile* m_CurrentTargetArrow;      // +0x7a4
    ButtonMontageTile* m_CurrentTargetArrowOutline; // +0x7a8
    ButtonMontageTile* m_CurrentTargetArrowHat;   // +0x7ac
    ButtonMontageTile* m_CurrentTargetHat;        // +0x7b0
    ButtonMontageTile* m_WaypointTarget;          // +0x7b4
    ButtonMontageTile* m_WaypointArrow;           // +0x7b8
    ButtonMontageTile* m_LootArrowTile;           // +0x7bc
    ButtonMontageTile* m_NSTargetArrow;           // +0x7c0
    ButtonMontageTile* m_NSTargetHat;             // +0x7c4
    ButtonMontageTile* m_PlayerArrow;             // +0x7c8
    ButtonMontageTile* m_NSArrowBackground;       // +0x7cc
    ButtonMontageTile* m_LootArrowBackground;     // +0x7d0
    ButtonMontageTile* m_WaypointArrowBackground; // +0x7d4
    ButtonMontageTile* m_PlayerArrowBackground;   // +0x7d8
    FontString m_WaypointLabel;                   // +0x7dc IDS 0x442
    FontString m_BestPathLabel;                   // +0x810 IDS 0x443
    // The target caption cache FUN_004ef030 keeps: the CSimple id
    // (+0xb0) the caption was built for, its loot units (1 for non-loot) and its visited flag;
    // a caption that fails to build resets them to 0 / -1 / -1. The timer (float) runs only for
    // m_TypeBits 0x80 objects and drops the id after 10 s, forcing a rebuild.
    unsigned m_NameCacheSimpleID;                  // +0x844 0
    int m_NameCacheLootUnits;                         // +0x848 -1 loot units
    int m_NameCacheVisited;                         // +0x84c -1 visited (1) / unvisited (0)
    float m_NameCacheTimer;                        // +0x850 0
    FontString m_TargetNameText;                  // +0x854 caption, HudSmall
    FontString m_TargetInfoText;                  // +0x888 caption of a player-owned ship, PlayerName
    int m_TargetInfoKey;                           // +0x8bc -1 the toughness m_RangeText shows
    FontString m_RangeText;                       // +0x8c0 the target's toughness ("%d")
    IFont* m_SmallFont;                            // +0x8f4 "HudSmall"
    IFont* m_PlayerNameFont;                       // +0x8f8 "PlayerName"
    std::map<unsigned, HUDNameLabel> m_NameLabels; // +0x8fc keyed by CShip +0xb0
    std::list<HUDLeadMarker> m_LeadMarkers;       // +0x910 FUN_004ebf70 / FUN_004f1dd0
    Vector m_AimPoint;                             // +0x91c written by FUN_004f2220
    unsigned char m_FireAttitudeFlag;                 // +0x928
    int m_FireAttitude;                            // +0x92c -1 hostile / 0 neutral / 1 friendly
    unsigned m_LastTargetID;                       // +0x930
    float m_SelectPulse;                           // +0x934 seconds since the target changed
    unsigned char m_PickPending;                  // +0x938 OnEvent's deferred pick
};

// DAT_00674b70 -- the live element (see the header comment).
extern CHUDTargetableObjects* g_HUDTargetableObjects;

// FUN_004ec400 (cdecl) -- with DAT_00674b70 set and the letterbox up (FUN_0041a3e0), clear the
// low two bits of Win3D +0x6c on the four alert controls. Caller: the space frame.
void HUDTargetableObjectsHideAlertsInLetterbox();

// FUN_004eeea0 (cdecl) -- the colour of an off-screen / on-screen target marker into *OutArgb,
// returned: the idle cyan (DAT_00679bb0) when Object's get_type fails;
// type bit 0x200 violet (DAT_00679b80), 0x10000000 white, 0x5000000 red (DAT_00679ba8);
// otherwise, with the player in ObjDB bucket 1, its reputation colour (FUN_0045a4e0), else the
// idle cyan. Callers: DrawOnScreenTarget, DrawOffScreenContact.
unsigned long* HUDTargetMarkerColor(unsigned long* outARGB, IObjRW* object);

// FUN_004d4220 (cdecl) -- ObjectId is the object the HUD waypoint points at: with player
// waypoints, the first one's position is the live waypoint (FUN_004f4b90 on DAT_00674bc8,
// not null-tested) or its non-zero +0x10 id is ObjectId; failing that, with a best path, its
// first point's resolved position (FUN_004c52d0) is the live waypoint, or its resolved object
// (FUN_004c5110) has ObjectId. Callers: DrawOnScreenTarget, DrawOffScreenContact.
bool HUDIsWaypointObjectID(unsigned objectID);

// The factory is HUDFACTORY<CHUDTargetableObjects> (HUD.h): Create FUN_004f28a0 is
// operator new(0x93c) + FUN_004e8fe0. Its static instance ("Targetable_Objects", built by
// FUN_004f2830) lives in HUDTargetableObjects.cpp.

// DAT_00674bcc -- the player's hazard-warning state (static initialiser LAB_004f5310:
// {0, 0, 2.0f}). FUN_004f4f50 runs on it once per HUD-camera frame through FUN_004f5330.
struct HUDHazardWarning
{
    unsigned m_MineID;    // +0x0 the id of the last scanned mine within 2000 m, 0 when none
    unsigned m_ZoneFlags; // +0x4 the zone mask of the last zone sample
    float m_Timer;        // +0x8 seconds since the last zone sample

    // FUN_004f4f50.
    void Update(float deltaSeconds);
};

// FUN_004f5330 (cdecl) -- DAT_00674bcc.Update(DeltaSeconds). Caller: HUDCamera.
void UpdateHUDHazardWarning(float deltaSeconds);

// FUN_004f5340 -- DAT_00674c08: set by FUN_004f4f50 while the ship (with CShip retail +0x218 clear)
// sits in a zone with mask bit 0x40000 (the "radiation_damage_detected" zone). Reader:
// CHUDTargetableObjects::Render.
bool IsHUDRadiationZoneWarningOn();
