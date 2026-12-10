// CHUDTargetableObjects: the in-space overlay that brackets every object the player's scanner
// sees (plus the nav waypoint and the best-path waypoint), tracks the contact nearest the mouse,
// draws the lead-fire markers, the reticle and the four alert icons, and resolves the object
// under the cursor for the "select target" command.
//
// Retail: freelancer.exe, Client\Space\HUD_Targetable_Objects.cpp.

#pragma once

// g_HUDTargetableObjects holds the live instance (set by the constructor, cleared by the
// destructor); in the original every reader calls through it without a null test.

#include "Common/Graphics/MeshHolder.h"
#include "Interface/EventHandler.h"
#include "Common/Fonts/FontString.h"
#include "HUD.h"
#include "Interface/WinControl.h"

#include "Common/Equip.h"
#include "Common/Object.h"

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

// The per-contact record. CHUDTargetableObjects keeps one per scanner entry in m_Contacts
// (rebuilt by RebuildContacts) and two standalone ones: the nav waypoint and the best-path
// waypoint.
struct HUDContactRecord
{
    unsigned TypeFlags;         // the object's type mask (GetType)
    Vector Screen;              // projected position (ProjectContact)
    Vector World;               // world position (GetPosition)
    unsigned ObjectID;          // GetID
    float ScreenRadius;         // the bracket's half size in pixels (ProjectContact)
    unsigned char Hot;         // the contact nearest the mouse (RebuildContacts' tail)
    float Distance;             // distance to the player (ProjectContact)
    unsigned char WatchListed; // the client gameobj's watch-listed byte
    unsigned char OnScreen;    // ProjectContact succeeded
    unsigned char PlayerShip;  // a player's CShip
    unsigned char Valid;       // the record holds a waypoint (standalone records only)
    unsigned char IsBestPath;  // the object is the best-path waypoint's
    unsigned char IsWaypoint;  // the object is the nav waypoint's
};

// The lead-fire marker DrawContactMarkers and CollectLeadMarkers append to m_LeadMarkers: a
// watcher on the target, the lead position and its projection. Render empties the list first.
struct HUDLeadMarker
{
    BaseWatcher Target;
    Vector LeadWorld;           // CShip::GetTgtLeadFirePos
    Vector LeadScreen;          // ICamera::ProjectVec of LeadWorld
};

// The FontString value of the name-label map m_NameLabels; this wrapper only adds
// non-copyability.
struct HUDNameLabel
{
    HUDNameLabel() = default;
    ~HUDNameLabel() = default;

    FontString Text;

private:
    HUDNameLabel(HUDNameLabel const&) = delete;
    HUDNameLabel& operator=(HUDNameLabel const&) = delete;
};

// The result of CameraRayPickTo (starts as {null, -1, 0, 0, 0, 0}, filled from the first
// accepted PhySys hit): the object under a camera ray. CHUDTargetableObjects keeps the last one
// in m_RayHit (the constructor writes the same start values), and PickUnderCursor builds one
// locally.
struct CameraRayHit
{
    CObject* Object;            // GetRoot of the hit part's object; null for no hit
    long Instance;              // the hit part's engine instance (-1 for no hit)
    Vector Point;               // the hit point
    float Distance;             // |Point - camera position|
};

// Casts a ray from the camera's position to *to through the active system
// (PhySys::FindRayCollisions, at most 8 hits) and keeps the first hit whose object and root are
// not ignore and whose part is not a shield part. With skipCloaked, a hit whose root is a fully
// cloaked ship (cloak percentage >= 1.0) is passed over too. Returns out.
// The original keeps it with the space cameras; its only caller is CameraRayPick.
CameraRayHit* CameraRayPickTo(CameraRayHit* out, ICamera* camera, Vector const* to,
                               CObject const* ignore, bool skipCloaked);
// Unprojects the screen point through camera, stretches the direction to 1e7 and picks along it
// with CameraRayPickTo; returns out. Callers: Render, PickUnderCursor.
CameraRayHit* CameraRayPick(CameraRayHit* out, ICamera* camera, float screenX, float screenY,
                             CObject const* ignore, bool skipCloaked);

// The four float rectangles the constructor measures from the bar meshes (QueryAABB extents:
// maxX, minX, maxY, minY, maxZ, minZ).
struct HUDMeshRect
{
    float Left;                 // minX
    float Bottom;               // minY (health / shield bars: minZ)
    float Width;                // maxX - minX
    float Top;                  // maxY (bars: maxZ); the reticle keeps its height here
};

// The in-space overlay of the scanner's contacts, the waypoints, the lead-fire markers, the
// reticle and the alerts, and the cursor pick for the "select target" command.
class CHUDTargetableObjects : public CHUDItem, public CWinControl, public CEventHandler
{
public:
    // Built by CHudfactory<CHUDTargetableObjects>::Create, which passes the reader of the
    // (empty) [Targetable_Objects] section; the constructor never reads it.
    explicit CHUDTargetableObjects(INIReader& reader);
    ~CHUDTargetableObjects() override;

    // --- HUDItem face ---
    // CHUDItem::SetTarget, then the watched ship's scanner (FindFirst(EQUIP_TYPE_SCANNER)
    // + CEScanner::Cast) into m_Scanner.
    void SetTarget(IObjRW* target) override;
    void Render(CSpaceCamera* camera, float deltaSeconds) override;

    // --- WinControl face ---
    // SetPosition(own position), CWin3D::Create, and on success
    // RegisterEvent(USER_BUTTON0) on the handler face.
    bool Create(CWin3D* newParent, void* data) override;

    // --- Event::Handler face ---
    bool OnEvent(unsigned msgID) override;

    // Copy m_AimPoint into out; returns out.
    Vector* GetAimPoint(Vector* out) const;

    // HUDTargetableObjectsHideAlertsInLetterbox's body on this instance: hide and deactivate
    // the four alerts.
    void HideAlerts();

private:
    // Project world through the listener camera; with the point beyond the near plane and on
    // the surface, fill outScreen / outScreenRadius. The distance to the player is always
    // written. True when on screen.
    static bool ProjectContact(Vector const* world, float radius, Vector* outScreen,
                               float* outScreenRadius, float* outDistance);
    void RebuildContacts();
    // What a click would select: fills m_PickID / m_PickSubObjID. A click on the nav or
    // best-path waypoint's bracket selects that waypoint unless quiet (then the result is
    // false); otherwise the bracketed contact, else the camera ray's object, else the pickable
    // client object nearest the cursor, with a hostile contact under the cursor taking over when
    // it is nearer ("hostile pick assistance").
    // Callers: OnEvent (once with quiet true, once with quiet false).
    bool PickUnderCursor(bool quiet);
    // The id and sub-object a camera ray hit selects: a
    // simple within the scanner's radar range of the player's ship (a moon, planet or sun
    // always, others within 45 radii), a solar's parent for a solar with one; the
    // sub-object from CEqObj::InstToSubobjID, SUBOBJ_ID_ROOT reported as SUBOBJ_ID_NONE.
    void PickRayTarget(CameraRayHit const* hit, unsigned* outID, unsigned short* outSubObjID);
    // The client object of ObjDB bucket 2 that is a trade lane ring, whose doubled bracket holds
    // the cursor and which is nearest the player; null unless that distance is under 11000.
    CClientGameobj* FindPickableNearCursor();
    // The nearest on-screen fighter contact that is hostile to the player
    // (GetAttitudeClass == -1) and whose bracket circle holds the cursor.
    IObjRW* FindHostileContactNearCursor();

    // --- the Render tree ---
    // The contact brackets (DrawContactBracket) in each contact's colour, and a lead marker for
    // each contact the player's ship can lead-fire at.
    void DrawContactMarkers();
    // One contact's bracket as 2-wide lines around record's screen square: corner cuts for a
    // hostile, corner angles otherwise, the side bars between the cuts for a watch-listed
    // hostile, and side marks for a player ship (blue when watch-listed) or a watch-listed
    // object. color points at RGBA bytes. Nothing for a zero bracket radius. Sole caller:
    // DrawContactMarkers.
    static void DrawContactBracket(HUDContactRecord const* record, unsigned long const* color,
                                   bool hostile, bool watchListed);
    // The waypoint and best-path markers with their labels, every scanned
    // contact's reticle / off-screen arrow and player-ship name label, then the ship's target
    // when the scan did not already draw it.
    void DrawTargetReticle();
    // A diamond of 2-wide lines through the four edge midpoints of record's screen square, in
    // the colour of the RGBA bytes at color; the third argument is not read. Caller:
    // DrawTargetReticle (nav waypoint, best path).
    static void DrawWaypointMarker(HUDContactRecord const* record, unsigned long const* color,
                                   int unused);
    // The edge arrow of an off-screen waypoint record, and the pick of that record when the
    // cursor is over the arrow (g_HUDHoverRecord / g_HUDPickOverrideID).
    void DrawWaypointArrow(HUDContactRecord const* record);
    // The reticle of an on-screen target (object / record):
    // corner tiles (or the waypoint tile), the hat, the health / shield bars, the caption, the
    // range and toughness read-outs, and the lead-fire marker.
    void DrawOnScreenTarget(IObjRW* object, HUDContactRecord const* record);
    // DrawOnScreenTarget's phases: the bars, the name caption, a ship's toughness, the
    // lead-fire marker.
    void DrawReticleBars(Transform const& reticle, bool healthBar, bool shieldActive, float health,
                         float shieldFraction);
    void DrawTargetCaption(HUDContactRecord const* record, CSimple const* simple, CShip const* ship,
                           bool playerOwned, HUDWideText& caption, Vector const& p, float scale,
                           double reticleHeight, bool waypointObject);
    void DrawShipToughness(IObjRW* object, Vector const& p, float scale, double reticleHeight,
                           double reticleWidth);
    void AddLeadMarker(IObjRW* object, IObjRW* player);
    // The range read-out at point: distance less radius
    // (when radius > 0, not below 0) as "%d M" up to 2000, else "%d.%d K"; m_ReticleRangeText
    // placed (WIN_PROP_POSITION) and drawn. unused1 (always the zero vector) and unused3
    // (the record) are not read.
    void DrawRangeLabel(void const* unused1, float radius, HUDContactRecord const* unused3,
                        int distance, Vector const* point);
    // The edge arrow of an off-screen contact; isTarget for
    // the player's target.
    void DrawOffScreenContact(IObjRW* object, HUDContactRecord const* record, bool isTarget);
    // DrawOffScreenContact's bars of the target.
    void DrawOffScreenTargetBars(IObjRW* object, Transform const& arrowXform);
    // A lead marker for every fully on-screen object of ObjDB bucket 9 with a
    // collision state that the player's ship can lead-fire at.
    void CollectLeadMarkers();
    // A small cross on each lead marker.
    void DrawLeadMarkers();
    // The aim point m_AimPoint.
    void UpdateAimPoint();
    // The missile alert: blinks while a missile targets the player's ship, faster the nearer it
    // is; the first sighting queues "incoming_missile" / "incoming_torpedo".
    void UpdateMissileAlert();
    // The trail alert: blinks while a ship trails the player's ship within 500.
    void UpdateTrailAlert();
    // The lag alert (multiplayer only): lit above 600 ms ping, blinking red above 1200 ms.
    void UpdateLagAlert();

    CEScanner* m_Scanner;
    ScanList* m_ScanEntries;                       // m_Scanner's scan list (RebuildContacts)
    std::vector<HUDContactRecord> m_Contacts;
    HUDContactRecord m_WaypointRecord;            // nav waypoint
    HUDContactRecord m_BestPathRecord;            // best-path waypoint
    int m_HotIndex;                                // the contact under the mouse, -1 none
    float m_HotScreenRadius;                       // its bracket radius (1e8 when none)
    CameraRayHit m_RayHit;                        // CameraRayPick under the mouse
    CSimple* m_RayObject;                          // unscanned object under the mouse
    CNNTextControl* m_ReticleRangeText;             // TextControl
    CWinControl* m_MissileAlert;                    // StaticControl
    CWinControl* m_TrailAlert;
    CWinControl* m_RadiationAlert;
    CWinControl* m_LagAlert;
    float m_MissileBlinkTimer;
    float m_MissileBlinkPeriod;                    // 0.1f; sqrt(nearest) * 0.001, >= 0.1
    unsigned char m_MissileBlinkOn;
    float m_TrailBlinkTimer;
    float m_TrailBlinkPeriod;
    unsigned char m_TrailBlinkOn;
    float m_RadiationBlinkTimer;                   // 0.7f (Render)
    unsigned char m_RadiationBlinkOn;
    float m_LagTimer;
    unsigned char m_LagBlinkOn;
    unsigned short m_PickSubObjID;                 // SUBOBJ_ID_NONE
    unsigned m_PickID;
    unsigned char m_MissileWarned;                // 0; the missile voice line was queued
    CClientMeshHolder m_TargetArrow;               // hud_targetarrow.3db
    CClientMeshHolder m_TargetArrowHat;            // hud_targetarrowhat.3db
    CClientMeshHolder m_TargetArrowPlayer;         // hud_targetarrowplayer.3db
    CClientMeshHolder m_TargetHealth;              // hud_targethealth.3db
    CClientMeshHolder m_TargetShields;             // hud_targetshields.3db
    CClientMeshHolder m_TargetArrowQuotes;         // hud_targetarrowquotes.3db
    CClientMeshHolder m_NonselectedArrow;          // hud_nonselectedarrow.3db
    CClientMeshHolder m_NonselectedArrowHat;       // hud_nonselectedarrowhat.3db
    CClientMeshHolder m_NonselectedArrowQuotes;    // hud_nonselectedarrowquotes.3db
    CClientMeshHolder m_NonselectedPlayerArrow;    // hud_nonselectedplayerarrow.3db
    CClientMeshHolder m_LootArrow;                 // hud_lootarrow.3db
    HUDMeshRect m_HealthBarRect;                  // hud_targethealth extents
    HUDMeshRect m_ShieldBarRect;                  // hud_targetshields extents
    CClientMeshHolder m_Reticle;                   // hud_reticle.3db
    CClientMeshHolder m_ReticleQuotes;             // hud_reticle_quotes.3db
    CClientMeshHolder m_ReticleArrows;             // hud_reticle_arrows.3db
    CClientMeshHolder m_ReticleHealth;             // hud_reticle_health.3db
    CClientMeshHolder m_ReticleShields;            // hud_reticle_shields.3db
    CClientMeshHolder m_WaypointReticle;           // hud_waypointreticle.3db
    CClientMeshHolder m_SelectedWaypoint;          // hud_selectedwaypoint.3db
    CClientMeshHolder m_NonselectedWaypoint;       // hud_nonselectedwaypoint.3db
    float m_WaypointReticleWidth;                  // maxX - minX
    float m_WaypointReticleHeight;                 // maxY - minY
    HUDMeshRect m_ReticleRect;                    // minX, minY, width, height
    HUDMeshRect m_ReticleHealthRect;              // minX, minY, width, maxY
    HUDMeshRect m_ReticleShieldsRect;
    ButtonMontageTile* m_CurrentTargetCorner;     // FindButtonMontageTile tiles
    ButtonMontageTile* m_CurrentTargetArrow;
    ButtonMontageTile* m_CurrentTargetArrowOutline;
    ButtonMontageTile* m_CurrentTargetArrowHat;
    ButtonMontageTile* m_CurrentTargetHat;
    ButtonMontageTile* m_WaypointTarget;
    ButtonMontageTile* m_WaypointArrow;
    ButtonMontageTile* m_LootArrowTile;
    ButtonMontageTile* m_NSTargetArrow;
    ButtonMontageTile* m_NSTargetHat;
    ButtonMontageTile* m_PlayerArrow;
    ButtonMontageTile* m_NSArrowBackground;
    ButtonMontageTile* m_LootArrowBackground;
    ButtonMontageTile* m_WaypointArrowBackground;
    ButtonMontageTile* m_PlayerArrowBackground;
    FontString m_WaypointLabel;                   // IDS_WAYPOINT
    FontString m_BestPathLabel;                   // IDS_MISSION_WAYPOINT
    // The target caption cache DrawTargetCaption keeps: the CSimple id the caption was built
    // for, its loot units (1 for non-loot) and its visited flag; a caption that fails to build
    // resets them to 0 / -1 / -1. The timer runs only for trade lane rings and drops the id
    // after 10 s, forcing a rebuild.
    unsigned m_NameCacheSimpleID;
    int m_NameCacheLootUnits;                         // loot units, -1 at first
    int m_NameCacheVisited;                         // visited (1) / unvisited (0), -1 at first
    float m_NameCacheTimer;
    FontString m_TargetNameText;                  // caption, HudSmall
    FontString m_TargetInfoText;                  // caption of a player-owned ship, PlayerName
    int m_TargetInfoKey;                           // the toughness m_RangeText shows, -1 at first
    FontString m_RangeText;                       // the target's toughness ("%d")
    IFont* m_SmallFont;                            // "HudSmall"
    IFont* m_PlayerNameFont;                       // "PlayerName"
    std::map<unsigned, HUDNameLabel> m_NameLabels; // keyed by the ship's id
    std::list<HUDLeadMarker> m_LeadMarkers;
    Vector m_AimPoint;                             // written by UpdateAimPoint
    unsigned char m_FireAttitudeFlag;
    int m_FireAttitude;                            // -1 hostile / 0 neutral / 1 friendly
    unsigned m_LastTargetID;
    float m_SelectPulse;                           // seconds since the target changed
    unsigned char m_PickPending;                  // OnEvent's deferred pick
};

// The live element (see the comment at the top).
extern CHUDTargetableObjects* g_HUDTargetableObjects;

// With g_HUDTargetableObjects set and the letterbox up, hide and deactivate the four alert
// controls. Caller: the space frame.
void HUDTargetableObjectsHideAlertsInLetterbox();

// The colour of an off-screen / on-screen target marker into *outARGB, returned: the idle cyan
// when object's GetType fails; a waypoint violet, loot white, a guided munition or mine red;
// otherwise, with the player in ObjDB bucket 1, its reputation colour (HUDReputationColor),
// else the idle cyan. Callers: DrawOnScreenTarget, DrawOffScreenContact.
unsigned long* HUDTargetMarkerColor(unsigned long* outARGB, IObjRW* object);

// objectID is the object the HUD waypoint points at: with player waypoints, the first one's
// position is the live waypoint (CHUD_Waypoint::IsWaypointAt, the instance not null-tested) or
// its non-zero object id is objectID; failing that, with a best path, its first point's resolved
// position is the live waypoint, or its resolved object has objectID. Callers:
// DrawOnScreenTarget, DrawOffScreenContact.
bool HUDIsWaypointObjectID(unsigned objectID);

// The factory is CHudfactory<CHUDTargetableObjects> (HUD.h); its static instance
// ("Targetable_Objects") lives in HUDTargetableObjects.cpp.

// The player's hazard-warning state (starts as {0, 0, 2.0f}). Update runs on it once per
// HUD-camera frame through UpdateHUDHazardWarning.
struct HUDHazardWarning
{
    unsigned AnomalyID; // the id of the last scanned jump hole within 2000 m, 0 when none
    unsigned ZoneFlags; // the zone mask of the last zone sample
    float Timer;        // seconds since the last zone sample

    void Update(float deltaSeconds);
};

// Runs the hazard-warning state's Update(deltaSeconds). Caller: HUDCamera.
void UpdateHUDHazardWarning(float deltaSeconds);

// Set by HUDHazardWarning::Update while the ship, outside an atmosphere, sits in a zone with
// Universe::ZONE_PROP_DAMAGE (the "radiation_damage_detected" zone). Reader:
// CHUDTargetableObjects::Render.
bool IsHUDRadiationZoneWarningOn();
