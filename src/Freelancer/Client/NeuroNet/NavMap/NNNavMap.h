// The nav map window: the universe view (every system as a star) and the system view (solars,
// zones, trade lanes, patrol paths, waypoints and the best path), with the filter, zoom and
// waypoint buttons along its frame, the info card and the known-bases list.
//
// The implementation is split over NNNavMap*.cpp: lifecycle, build, view, update, input,
// panels and draw.
//
// Retail: freelancer.exe, Client\nn\NN_NavMap.cpp, class NeuroNetNavMap.

#pragma once

// Created by the window factory under the name "NeuroNetNavMap". Built by the MissionBriefing
// state (parent "BriefingParentWindow") and by NavBar / NN_MainButton.
//
// Update and its helpers live in NNNavMapUpdate.cpp / NNNavMapView.cpp, Draw in
// NNNavMapDraw.cpp (its zone layers in NNNavMapZones.cpp), MouseEvent / SetProperty in
// NNNavMapInput.cpp. The info card's base sections are NNHelpAppendBaseGoods (NNHelp.cpp).

#include "Interface/Controls/ButtonMover.h"
#include "Common/Graphics/MeshHolder.h"
#include "Common/Universe.h"
#include "Interface/EventHandler.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Common/Graphics/ShapeDB.h"
#include "Interface/WinControl.h"
#include "Common/FixedString.h"

#include <list>
#include <stddef.h>
#include <stdint.h>
#include <string>
#include <vector>

struct FontString;
struct CI3DMathEngine;
class IFont;
struct IRPDraw;
struct IRPIndexBuffer;
struct IRPVertexBuffer;
class CRichTextWin;
class CUIScroll;

namespace Universe
{
    struct ISystem;
    struct IZone;
}

// One map marker (a system on the universe view, a solar / zone / waypoint on the system
// view). Created by AddItem and held by pointer in CNNNavMap::m_Items.
struct NavMapItem
{
    NavMapItem();
    ~NavMapItem();

    int Kind;                   // AddItem's kind (NavMapItemKind)
    int Type;                   // AddItem's type (bit 2 = a universe-view system)
    CClientMeshHolder Mesh;     // "...\SpaceObjects\<name>.3db"
    Vector Position;            // AddItem's x, y, z
    float Size;                 // AddItem's size (the universe view passes a random
                                // 3000..4999): the marker's size -- PlaceItems scales the mesh
                                // by it, ItemAt picks within it; AnimateItems pulses it as
                                // RestSize + 1000 * wave
    float RestSize;             // AddItem's size again: the size a star pulses around
    float Heading;              // AddItem's heading: the marker's heading in degrees
                                // (AddPlayerMarker the player, BuildSystemItems moons / planets
                                // facing the system centre; else 0)
    unsigned char Shown;        // 1 at creation; universe view: visit bit 0
    int StridName;              // AddItem's stridName (the system's or the object's ids_name)
    int IDsInfo;                // AddItem's idsInfo
    int Variant;                // 0. A star (NAV_MAP_ITEM_SOLAR): rand() * 7 >> 15, the
                                // AnimateItems tint (NavMapStarTint). A waypoint or best-path
                                // marker (RefreshWaypointItems): the number it shows (0 none,
                                // -1 for a best-path stop that is not a numbered one)
    int Ordinal;                // 0; a waypoint marker's slot + 1, then the waypoint's autoID
                                // (RefreshWaypointItems)
    // Update shows it as a NAV_MAP_ITEM_BEST_PATH item's tool tip when it is not empty.
    // Nothing in the nav map writes it (AddItem leaves it empty); the original's null and
    // empty string are treated alike. Its purpose is not known.
    std::wstring TooltipText;
    Universe::ISystem const* System; // the universe view's system
    float PulseRate;            // universe view: (rand() * 100 >> 15 + 1) * 0.01
    float PulsePhase;           // universe view: (rand() * 900 >> 15 + 100) * 0.001;
                                // AnimateItems advances it by dt * PulseRate, wraps > 1
    unsigned ID;                // AddItem's id
    unsigned char Visit;        // AddItem's visit
    FontString* Label;          // heap FontString
    float LabelWidth;           // not written by the constructor; EnsureItemLabel: the label's
                                // pixel width
    unsigned char LabelStarred; // 0; EnsureItemLabel: the label text carries the "*" prefix
                                // (copied from LabelCrowded when it changes)
    unsigned char LabelCrowded; // 0; DrawItemLabel sets it on a placed label another one could
                                // not fit beside, DrawLabels clears every one in the zoomed view

private:
    NavMapItem(NavMapItem const&) = delete;
    NavMapItem& operator=(NavMapItem const&) = delete;
};

// One trade lane segment of the system view (BuildLaneSegments): ring to next ring, both
// already scaled by m_SystemScale.
struct NavMapSegment
{
    Vector Start;
    Vector End;
};

// One trade lane ring of the system view (BuildSystemItems).
struct NavMapRing
{
    FixedString<32> Nickname;  // BuildLaneSegments empties it when chained
    Vector Pos;                // unscaled
    unsigned ArchetypeID;
    FixedString<32> NextRing;  // next_ring
    FixedString<32> PrevRing;  // prev_ring
};

// One placed label (PlaceLabel): its rect in screen fractions (the width and height grown by
// 1.4) and the item it belongs to.
struct NavMapLabelRect
{
    float x;
    float y;
    float w;
    float h;
    NavMapItem* Item;
};

// One row of the known-bases list (BuildBaseList): the system's id, the base's [Object]
// position (unscaled) and the indices of its name in m_BaseNames and its system's name in
// m_SystemNames.
struct NavMapBaseEntry
{
    unsigned SystemID;
    Vector Pos;        // SystemObject::Pos
    int BaseIndex;
    int SystemIndex;
};

// One jump link of the universe view (AddJumpLink). Held by pointer in CNNNavMap::m_JumpLinks;
// BuildJumpLinks empties the list without freeing them, as in the original (only the
// destructor frees what is left).
struct NavMapJumpLink
{
    NavMapItem* From;
    NavMapItem* To;
    unsigned char Forward;     // 1 at creation (the From->To pair; BothWays is the To->From
                               // one); never read
    unsigned char BothWays;    // set when the reverse pair is added
    int Kind;                  // NavMapLinkKind
};

// NavMapItem::Kind. No item of kind 1 is created, but the type-mask gate of the draw and the
// pick tests kinds 0 and 1 together.
enum NavMapItemKind : int
{
    NAV_MAP_ITEM_SOLAR = 0,     // a system object (BuildSystemItems) or a universe-view star (NAV_star)
    NAV_MAP_ITEM_PLAYER = 2,    // the player marker (AddPlayerMarker, "NNM_SM_INFO_POSITION")
    NAV_MAP_ITEM_WAYPOINT = 3,  // a waypoint marker (RefreshWaypointItems)
    NAV_MAP_ITEM_BEST_PATH = 4   // a best-path stop marker
};

// NavMapItem::Variant of a universe-view star: the pulse tint picked at random, named by the
// channels the pulse keeps full (the others take the pulse level).
enum NavMapStarTint : int
{
    NAV_MAP_STAR_TINT_RED = 0,
    NAV_MAP_STAR_TINT_GREEN = 1,
    NAV_MAP_STAR_TINT_BLUE = 2,
    NAV_MAP_STAR_TINT_CYAN = 3,      // green and blue
    NAV_MAP_STAR_TINT_MAGENTA = 4,   // red and blue
    NAV_MAP_STAR_TINT_YELLOW = 5,    // red and green
    NAV_MAP_STAR_TINT_GREY = 6,      // all three at the pulse level
};

// NavMapJumpLink::Kind.
enum NavMapLinkKind : int
{
    NAV_MAP_LINK_PLAIN = 0,     // drawn in the blue band colour
    NAV_MAP_LINK_WAYPOINT = 1,  // both ends on the waypoint route
    NAV_MAP_LINK_BEST_PATH = 2   // both ends on the best path (or the player's system)
};

// g_NavMapFilterMode: the filter buttons of SetFilterMode.
enum NavMapFilterMode : int
{
    NAV_MAP_FILTER_PHYSICAL = 0,   // m_PhysicalFilter
    NAV_MAP_FILTER_POLITICAL = 1,  // m_PoliticalFilter
    NAV_MAP_FILTER_PATROL = 2,     // m_PatrolFilter
    NAV_MAP_FILTER_MISSION = 3,    // m_MissionFilter
    NAV_MAP_FILTER_LEGEND = 4,     // m_LegendFilter
    NAV_MAP_FILTER_MINEABLE = 5,   // m_MineableFilter
    NAV_MAP_FILTER_INFO_CARD = 6,   // the info card (ShowInfoCard) hides the filter row
    NAV_MAP_FILTER_BASE_LIST = 7    // m_BaseListFilter
};

// g_NavMapZoneFilter: m_AllFilter / m_HostileFilter / m_FriendlyFilter.
enum NavMapZoneFilter : int
{
    NAV_MAP_ZONE_FILTER_ALL = 0,
    NAV_MAP_ZONE_FILTER_HOSTILE = 1,
    NAV_MAP_ZONE_FILTER_FRIENDLY = 2
};

// CNNNavMap::m_ViewMode / m_TransitionView.
enum NavMapView : int
{
    NAV_MAP_VIEW_UNIVERSE = 0,
    NAV_MAP_VIEW_SYSTEM = 1,
    NAV_MAP_VIEW_SYSTEM_ZOOMED = 2,  // a system zoomed in (ZoomToClick)
};

// The two vertex layouts of the map's buffers: FVF 0x42 {position, diffuse} and FVF 0x142
// {position, diffuse, uv}.
struct NavMapColorVertex
{
    float x;
    float y;
    float z;
    unsigned long Diffuse;
};
struct NavMapTexVertex
{
    float x;
    float y;
    float z;
    unsigned long Diffuse;
    float u;
    float v;
};

// retail: NeuroNetNavMap
class CNNNavMap : public CWinControl, public CEventHandler, public CButtonMover
{
public:
    CNNNavMap();
    ~CNNNavMap() override;

    // --- WinControl / Win3D overrides ---
    bool HitTest(Vector const* ray) override;
    void SetPosition(Vector const* newPosition) override;
    bool Create(CWin3D* newParent, void* data) override;
    // 0xef01 show, 0xef02 close and delete.
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;

    // --- Event::Handler ---
    // 0xf while briefing: tell the MissionBriefing state to continue and close through
    // ProcessMessage (0xef02).
    bool OnEvent(unsigned msgID) override;

    // --- Input (NNNavMapInput.cpp) ---
    // The map's mouse: arm a drag (zoomed in), the info card on a right click, the debug beam
    // or the object tools (ShowObjectTools) on a release.
    bool MouseEvent(Win3DMouseEvent const* event) override;
    // The children's notifications: 0x26 clicks, 0x2c / 0x2d
    // hover over an objective row, 0x3e scroll moves (else a click); 0 for anything else.
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;
    // The base of the current system's object whose nickname hashes to
    // objectID; 0 when none.
    unsigned ObjectBaseID(unsigned objectID);
    // Open the info card (NAV_MAP_FILTER_INFO_CARD) on the name / info ids.
    void ShowInfoCard(int idsName, int idsInfo, unsigned char visit, unsigned baseID);
    // Ask whether to abort the mission (the yes / no buttons).
    void AskAbortMission();
    // Abort the first route's mission (IServer::AbortMission) and leave.
    void ConfirmAbortMission();
    // The cursor in map-frame fractions (0..1); false outside the screen rect.
    bool CursorMapFraction(float* outU, float* outV);
    // Open the object tools around the cursor for the item / zone under it.
    void ShowObjectTools();
    // Once (m_BaseListBuilt): every visited base of every visited system.
    void BuildBaseList();
    // Bubble sort m_BaseEntries by base name (byBase) or by system name
    // then base name.
    void SortBaseList(unsigned char byBase);
    // The fifteen base-list rows from m_BaseListFirstRow and the scroll bar.
    void RefreshBaseList();

    // Once (m_ResourcesLoaded): the three map meshes, NavMapTextures.ini and the terrain /
    // waypath / trade-lane shapes.
    void LoadMapResources();
    // Once (m_InitialShowDone): LoadMapResources, then the system (or universe) view, the
    // map rectangles and the filter buttons; ends in Update.
    void InitialShow();
    // The universe view: one NAV_star item per system, then the jump links.
    void BuildUniverseItems();
    // Create an item and push it on m_Items; null when the mesh file
    // does not exist.
    NavMapItem* AddItem(int kind, int type, float x, float y, float z, float size,
                         char const* meshName, int stridName, int idsInfo, float heading,
                         unsigned id, unsigned char visit);
    // Universe view only: rebuild m_JumpLinks from every shown system's
    // connections.
    void BuildJumpLinks();
    // Add the from -> to link unless it is there; the reverse pair only
    // gets BothWays.
    void AddJumpLink(NavMapItem* from, NavMapItem* to);
    // The star system best-path waypoint index names ('S', 'N', or the
    // system of the 'B' base), null when none does.
    Universe::ISystem const* BestPathWaypointSystem(int index);
    // The info title / text from the best path (or blanks) and the abort button.
    void RefreshMissionInfo();
    // Hide the zoom / info / waypoint / jump / select buttons and the option
    // bridge; m_ObjectToolsShown = 0.
    void HideObjectTools();
    // The three objective rows from the player's waypoints or the best path.
    void RefreshObjectives();
    // Switch the filter mode (g_NavMapFilterMode) and the controls with it.
    void SetFilterMode(int mode);
    // Rebuild m_MissionZoneIDs from the best path's 'Z' tokens and show / hide
    // the mission filter.
    void RefreshMissionZones();
    // The universe stars' pulse: m_PulseTimer / m_PulseIndex, then every shown
    // NAV_MAP_ITEM_SOLAR item's phase, Size and tint by Variant.
    void AnimateItems();
    // The position of the system object that docks with baseID
    // (cached in m_CachedObjectID / m_CachedObjectPosition), else a mission-created solar's
    // (uncached), else zero. Returns out.
    Vector* CachedBasePosition(Vector* out, unsigned baseID, Universe::ISystem const* system);
    // The system view: the extents, the item per shown [Object] (lane rings
    // gathered on the way), then the lane segments, the map zones, and no lanes when nothing
    // in the system has been visited.
    void BuildSystemItems();
    // The player marker (m_PlayerItem) and the ten digit meshes (m_DigitMeshes).
    void AddPlayerMarker();
    // Chain m_LaneRings from each lane's first ring into m_LaneSegments; the rings
    // are dropped afterwards.
    void BuildLaneSegments();
    // m_MapZones in three passes over the system's zones (the second pass sorted
    // by its type bits).
    void BuildMapZones();
    // A visited object (not a lane ring or sun) or a visited map zone exists.
    bool HasVisitedContent();
    // The m_SkipSystemIDs test.
    bool IsSkippedSystem(Universe::ISystem const* system) const;
    // The player's marker: the universe view's system point, or the
    // system view's position (the docked base's solar) and heading in degrees, scaled by
    // m_SystemScale.
    void PlayerMapPosition(Vector* outPos, float* outHeading);

    // --- The per-frame work (NNNavMapUpdate.cpp / NNNavMapView.cpp) ---
    // See NNNavMapUpdate.cpp. Win3D's face: ButtonMover::Update
    // shares the name, so callers name the Win3D face explicitly.
    void Update() override;
    // Every item's map transform (position, heading, size by view), the edge
    // clamp of NAV_MAP_ITEM_PLAYER items (the off-screen arrow mesh), and the visit-driven Shown.
    void PlaceItems();
    // The first shown item whose pick circle holds mapPos (waypoint and best-path markers
    // skipped when skipWaypoints); null when none.
    NavMapItem* ItemAt(Vector const* mapPos, unsigned char skipWaypoints);
    // The cursor's point on the map in map units; false when the cursor
    // is outside the screen rect or the view is not a NavMapView.
    bool MapPointUnderCursor(Vector* outMapPos);
    // The cursor's point on the Win3D camera's near plane (in the map's screen space), false
    // outside the screen rect.
    bool CursorRayPoint(Vector* outPoint);
    // The reputation id of the group member whose marker holds mapPos
    // in the current system; -1 when none or in single player.
    int GroupMemberAt(Vector const* mapPos);
    // The zoomed map mesh (NAV_MAP_VIEW_SYSTEM_ZOOMED) or the flat one: scale, pan and
    // alpha.
    void SetMapMeshTransform(int view, float alpha);
    // The grid letters / numbers along the map's edges, following the pan /
    // zoom (and the transition), hidden outside the frame.
    void PlaceGridLabels();
    // Zoom in on (m_ClickU, m_ClickV): a transition to NAV_MAP_VIEW_SYSTEM_ZOOMED.
    void ZoomToClick();
    // Rebuild the system view (NAV_MAP_VIEW_SYSTEM) and its filter row.
    void EnterSystemView();
    // Rebuild the universe view (NAV_MAP_VIEW_UNIVERSE) and hide the filter row.
    void EnterUniverseView();
    // The waypoint / best-path marker items follow the player's waypoints and
    // the best path; true when a marker moved.
    bool RefreshWaypointItems();
    // Best-path waypoint index's position and system from its 'S' /
    // 'B' / 'N' tokens (cached by BestPathWaypointHash).
    bool ResolveBestPathWaypoint(int index, Vector* outPos, unsigned* outSystem);
    // Open / close the side panels with the visibility of their controls.
    void SyncSidePanels();
    // Slide the side panels in (open) or out over 0.4 s.
    void SlideSidePanels(unsigned char open);

    // --- The frame's drawing (NNNavMapDraw.cpp) ---
    // See NNNavMapDraw.cpp. Sets m_DrawnOnce.
    void Draw() override;
    // The universe view's jump links as gradient bands (NavMapDrawBand).
    void DrawJumpLinks();
    // The waypoint and best-path routes between their marker items as textured bands
    // (NavMapDrawTexturedBand), once Draw has run and not on the universe view.
    void DrawRouteLines();
    // The system objects' name labels (three passes by type), off in the legend, info-card
    // and base-list modes.
    void DrawLabels();
    // Make (or refresh on a LabelCrowded change) the item's label text
    // and cache its width in LabelWidth.
    void EnsureItemLabel(IFont* font, NavMapItem* item);
    // Place and draw one item's label (or, when it does not fit, mark the
    // labels it overlaps).
    void DrawItemLabel(IFont* font, NavMapItem* item);
    // Find a free spot for a w x h label at (*x, *y), nudging it by up
    // to 14 pixels in eight directions; on success record it in m_LabelRects.
    bool PlaceLabel(float* x, float* y, float w, float h, NavMapItem* item);
    // The label rect (x * 0.9, y, w * 1.2, h) lies inside the frame
    // and clear of every recorded one.
    bool LabelRectFits(float x, float y, float w, float h);
    // The group members' markers (NAV_playership.3db) in the current system, in
    // multiplayer.
    void DrawGroupMarkers();

    // --- The zone layers (NNNavMapZones.cpp) ---
    // The filter-mode shading of the system's zones (the vertex / index arrays
    // BuildZoneShading fills) through the pipeline's vertex / index buffers.
    void DrawZoneShading();
    // Rebuild m_Shade* when the view, system or filter changed (or once a
    // second when the count of qualifying zones changed); true when rebuilt.
    bool BuildZoneShading();
    // The terrain patches of the visited map zones (the arrays
    // BuildTerrainPatches fills), one textured draw per patch.
    void DrawTerrainPatches();
    // Rebuild m_Terrain* when the view or system changed (or once a second when
    // the count of visited terrain zones changed); true when rebuilt.
    bool BuildTerrainPatches();
    // The trade lanes (m_LaneSegments) as animated textured bands, one of the 16
    // m_TradeLaneShapes frames every 1/15 s.
    void DrawTradeLanes();
    // Rebuild m_TradeLane* when the view, system or segment count changed; true
    // when rebuilt.
    bool BuildTradeLanes();
    // Every zone's outline (sphere / ellipsoid rings, box top, cylinder side)
    // as red bands on the map; only with m_DrawZoneOutlines, which the original never sets
    // (here it comes from freelancer.ini [Developer] nav_map_zone_outlines).
    void DrawZoneOutlines();

    Matrix const& GetMapRotation() const { return m_MapRotation; }
    float GetZoomScale() const { return m_ZoomScale; }
    Vector const& GetMapSize() const { return m_MapSize; }
    Vector const& GetPanOffset() const { return m_PanOffset; }
    float GetMapExtentX() const { return m_MapExtentX; }
    float GetMapExtentZ() const { return m_MapExtentZ; }

private:
    // --- Members ---
    CClientMeshHolder m_ZoomedMapMesh;      // zoomedmap_liberty.3db, rotation * 1.5
    CClientMeshHolder m_ZoomedViewMapMesh;  // zoomedmap_liberty.3db
    CClientMeshHolder m_PrettyMapMesh;      // NAV_prettymap.3db, [0] * 1.175, [4] * 1.5
    Vector m_MapLabelOrigin;                // SetPosition: position + (0.2, -0.25, 0); z is label depth
    Matrix m_MapRotation;                   // ctor 3x3 identity rotation for BindMapModelview
    float m_ZoomScale;                      // ctor 1.0f; the map's zoom (m_MapExtentX /
                                            // (m_ZoomDistance + m_PanOffset.z) at the end of a
                                            // transition, 8.6 zoomed in)
    std::list<NavMapItem*> m_Items;
    unsigned char m_InitialShowDone;        // InitialShow's latch
    float m_MapOrigin[3];                   // ctor {-0.234, -0.234, 0}
    Vector m_MapSize;                       // ctor {0.468, 0.468, 0}
    Vector m_ScreenRectMin;                 // ctor zero; Update: the map frame's top-left in
                                            // pixels (Win3D camera projection, floored)
    Vector m_ScreenRectSize;                // ctor {1, 1, 0}; Update: its size in pixels
    float m_MapCorner0[3];                  // InitialShow: m_MapOrigin
    float m_MapCorner1[3];                  // InitialShow: m_MapOrigin + (m_MapSize.x, 0, 0)
    float m_MapCorner2[3];                  // InitialShow: m_MapOrigin + m_MapSize
    float m_MapCorner3[3];                  // InitialShow: m_MapOrigin + (0, m_MapSize.y, 0)
    Vector m_PanOffset;                     // InitialShow: zero. The map's pan in map-frame
                                            // units (x / y; Update's drag, clamped to half
                                            // m_MapSize) and, during a zoom, the distance
                                            // offset (z)
    unsigned char m_Transition;             // ctor 0; a view transition runs
    float m_TransitionEase;                 // Update: 0.5 - 0.5 cos(pi t / T)
    float m_TransitionTime;                 // t; ProcessMessage show: = m_TransitionDuration
    float m_TransitionDuration;             // T (0.4 s a view switch, 1.5 s a zoom)
    Vector m_TransitionDelta;               // ZoomToClick: the pan (and distance) to add
    Vector m_TransitionStart;               // ZoomToClick: m_PanOffset at the start
    float m_ZoomDistance;                   // ctor 1.0f; ZoomToClick: m_MapExtentX / m_ZoomScale
    int m_TransitionView;                   // the NavMapView the transition ends in
    float m_MapExtentX;                     // ctor / universe view 112000.0f; the map's half
                                            // width in map units
    float m_MapExtentZ;                     // ctor / universe view 112000.0f; half height
    unsigned m_SolarTypeMask;               // ctor 0x2020bdff -- BuildSystemItems adds a system
                                            // object only when its solar objectType has a
                                            // bit in here (0x20000000 alone never)
    NavMapItem* m_PlayerItem;               // ctor 0; AddPlayerMarker's player marker
    // The waypoint and best-path marker items of RefreshWaypointItems, one slot per waypoint;
    // ctor / dtor / the view rebuilds zero them (the items themselves live in m_Items).
    NavMapItem* m_WaypointItems[0x63];
    NavMapItem* m_BestPathItems[0x63];
    int m_ViewMode;                         // NavMapView; ctor NAV_MAP_VIEW_SYSTEM
    unsigned char m_MouseDown;              // ctor 0; MouseEvent arms a drag
    unsigned char m_Dragging;               // ctor 0; the cursor moved > 4 px since then
    int m_DragMouseX;                       // the cursor when the drag last moved
    int m_DragMouseY;
    Universe::ISystem const* m_CurrentSystem; // ctor 0
    float m_ShipMarkerSize;                 // ctor 5000.0f; the player marker's size
                                            // (AddPlayerMarker) and a group member's pick radius
                                            // (GroupMemberAt)
    float m_WaypointMarkerSize;             // ctor 4500.0f; RefreshWaypointItems' markers use
                                            // twice this
    CWinControl* m_UniverseButton;          // "NavMapUniverseButton"
    CWinControl* m_LabelButton;             // "NavMapLabelButton"
    CWinControl* m_SetWaypointButton;       // "NavMapSetWaypointButton"
    CWinControl* m_BestPathButton;          // "NavMapBestPathButton"
    CWinControl* m_JumpGateButton;          // "NavMapJumpGateButton"
    CWinControl* m_SelectObjectButton;      // "NavMapSelectObjectButton"
    CWinControl* m_ShipButton;              // "NavMapShipButton"
    CWinControl* m_CloseButton;             // "NavMapCloseButton"
    std::list<NavMapJumpLink*> m_JumpLinks;
    // ctor 0; shows "NavMapDebugText" ("TELEPORT TO?") when set. MouseEvent: while set, a
    // release in a system view beams the player ship to the cursor and clears it. The
    // original stores only 0 (ctor, show handler, the beam); here the show handler stores
    // [Developer] nav_map_teleport.
    unsigned char m_DebugTeleportMode;
    Vector m_MeshPosition;                  // ctor {0, 0, -0.71}: the three map meshes
    Vector m_ZoomedMeshPosition;            // ctor {0, 0, -0.55}: m_ZoomedViewMapMesh origin in zoomed view
    unsigned char m_ResourcesLoaded;        // LoadMapResources' latch
    unsigned m_CachedObjectID;              // ctor -1; CachedBasePosition's cache key
    Vector m_CachedObjectPosition;          // CachedBasePosition's cached position
    // The trade lane segments BuildLaneSegments chains out of m_LaneRings.
    std::vector<NavMapSegment> m_LaneSegments;
    // The system's trade lane rings, gathered by BuildSystemItems and consumed (emptied) by
    // BuildLaneSegments.
    std::vector<NavMapRing> m_LaneRings;
    // The label rects placed this frame: DrawLabels clears it, PlaceLabel appends,
    // LabelRectFits / DrawItemLabel read it.
    std::vector<NavMapLabelRect> m_LabelRects;
    // ctor 0 -- the system Update switches to (from the universe view through a zoom on its
    // star, else at once); kept until it is the current one. Written by SetProperty (the
    // ship / jump gate buttons, an objective row).
    Universe::ISystem const* m_PendingSystem;
    unsigned char m_SystemViewPending;      // ctor 0; InitialShow 1: Update builds the system
                                            // view once Draw has run
    unsigned char m_DrawnOnce;              // ctor 0; InitialShow 0; Draw sets it
    unsigned char m_DebugShowAll;           // ctor 0; bypasses visit checks for stars, objects, and zones
    ShapeDB m_Shapes;                       // NavMapTextures.ini
    // DrawZoneOutlines draws only with it set; the original only stores the ctor's zero, so
    // the stock game never draws the outlines; here the ctor stores [Developer]
    // nav_map_zone_outlines.
    unsigned char m_DrawZoneOutlines;
    CClientMeshHolder m_GroupMarkerMesh;    // NAV_playership.3db, loaded by DrawGroupMarkers
    // The original has a byte here that the constructor zeroes; nothing reads it.
    CWinControl* m_SystemNameText;          // "NavMapSystemName"
    CWinControl* m_DebugText;               // "NavMapDebugText"
    CWinControl* m_NoBestPathText;          // "NavMapNoBestPathText"
    unsigned char m_ViewSwitch;             // ctor 0; the transition switches between the
                                            // universe and a system (text fades, no pan)
    CWinControl* m_PhysicalFilter;          // "NavMapPhysicalFilter"
    CWinControl* m_PoliticalFilter;         // "NavMapPoliticalFilter"
    CWinControl* m_InZoomButton;            // "NavMapInZoom"
    CWinControl* m_OutZoomButton;           // "NavMapOutZoom"
    CWinControl* m_InfoButton;              // "NavMapInfo"
    CWinControl* m_ClearWaypointButton;     // "NavMapClearWaypointButton"
    CWinControl* m_InfoTitle;               // "NavMapInfoTitle"
    CRichTextWin* m_InfoText;               // "NavMapInfoText"
    // The original has an int here that nothing writes or reads.
    CWinControl* m_ClearAllWaypointsButton; // "NavMapClearAllWaypointsButton"
    CWinControl* m_ClearAllWaypointsText;   // "NavMapClearAllWaypointsText"
    CWinControl* m_AbortMissionButton;      // "NavMapAbortMissionButton"
    CWinControl* m_AbortMissionText;        // "NavMapAbortMissionText"
    // The map click the object tools opened on (MouseEvent): the picked point in map units,
    // the cursor's ray point then, and the click in map-frame fractions (Update also sets the
    // two fractions from g_NavMapRequestedPos).
    Vector m_ClickMapPos;
    Vector m_ClickRayPos;
    float m_ClickU;
    float m_ClickV;
    unsigned char m_ObjectToolsShown;       // ctor 0; HideObjectTools 0
    // The digits 0..9 AddPlayerMarker loads, drawn over the waypoint markers by Draw.
    CClientMeshHolder m_DigitMeshes[10];
    CWinControl* m_AbortYesButton;          // "NavMapAbortYesButton"
    CWinControl* m_AbortYesText;            // "NavMapAbortYesText"
    CWinControl* m_AbortNoButton;           // "NavMapAbortNoButton"
    CWinControl* m_AbortNoText;             // "NavMapAbortNoText"
    CWinControl* m_OptionBridge;            // "NavMapOptionBridge"
    CWinControl* m_MissionObjective[3];     // "NavMapMissionObjective1..3"
    CUIScroll* m_ObjectiveScroll;           // "NavMapMissionObjectiveScroll"
    CWinControl* m_ObjectiveText[3];        // "NavMapMissionObjectiveText1..3"
    int m_HoveredObjective;                 // ctor -1; SetProperty highlight / unhighlight: the
                                            // objective row under the cursor (Draw draws it last)
    int m_ObjectiveFirstRow;                // ctor 0; the first objective shown
    CWinControl* m_FactionLabels[4];        // Liberty / Bretonia / Kusari / Rheinland
    CWinControl* m_GridLetters[8];          // "NavMapGridLetter%c" A..H
    CWinControl* m_GridNumbers[8];          // "NavMapGridNumber%d" 1..8
    // ctor 0, never set; DrawZoneOutlines skips zones without an object-zone or nebula
    // property bit while it is set.
    unsigned char m_OutlineObjectOrNebulaZonesOnly;
    CWinControl* m_PatrolFilter;            // "NavMapPatrolFilter"
    CWinControl* m_MissionFilter;           // "NavMapMissionFilter"
    CWinControl* m_FilterTitle;             // "NavMapFilterTitle"
    // The zone ids of the best path's 'Z' tokens (RefreshMissionZones).
    std::vector<unsigned> m_MissionZoneIDs;
    TexShape* m_TerrainShapes[9];           // the terrain shape names
    // The zones BuildMapZones picks for the map, in three passes.
    std::vector<Universe::IZone const*> m_MapZones;
    // ResolveBestPathWaypoint's cache: the waypoint's BestPathWaypointHash and what it
    // resolved to.
    unsigned m_CachedWaypointHash;          // ctor 0
    Vector m_CachedWaypointPos;
    unsigned m_CachedWaypointSystem;
    float m_BlinkTimer;                     // ctor 0; Update: wraps every second
    unsigned char m_Blink;                  // ctor 0; toggled on each wrap
    CWinControl* m_RightWindow;             // "NavMapRightWindow"
    CWinControl* m_LeftWindow;              // "NavMapLeftWindow"
    unsigned char m_SidePanelsOpen;         // ctor 0; SlideSidePanels; HitTest's two extra boxes
    float m_PulseTimer;                     // ctor 0; AnimateItems counts it down, then
                                            // re-arms it to 0.1..2.099 s
    int m_PulseIndex;                       // ctor -1; AnimateItems: the item (list index)
                                            // whose alpha pulses until the next re-arm
                                            // (every other star is opaque)
    unsigned char m_BestPathObjectives;     // ctor 1: objectives from the best path (0 =
                                            // the player's waypoints)
    TexShape* m_WaypathShape;               // "nav_waypathtexture"
    TexShape* m_TradeLaneShapes[16];        // "TLRanimated_01".."_16"
    CWinControl* m_LegendFilter;            // "NavMapLegendFilter"
    CWinControl* m_BaseListFilter;          // "NavMapBaseListFilter"
    CClientMeshHolder m_LegendMesh;         // NAV_legend.3db, loaded by Draw in the legend mode
    CWinControl* m_LegendLabels[5];         // Hostile / Friendly / Neutral / PlayerShip /
                                            // MissionWaypoints
    CWinControl* m_MineableFilter;          // "NavMapmineableFilter"
    CWinControl* m_AllFilter;               // "NavMapAllFilter"
    CWinControl* m_HostileFilter;           // "NavMapHostileFilter"
    CWinControl* m_FriendlyFilter;          // "NavMapFriendlyFilter"
    unsigned char m_ItemClamped;            // ctor 0; PlaceItems' scratch: the last
                                            // NAV_MAP_ITEM_PLAYER item was clamped to the map edge
    float m_NoBestPathTimer;                // ctor 0; Update: m_NoBestPathText stays 8 s
    float m_GroupPollTimer;                 // ctor 0; Update: group positions every 30 s
    int m_TradeLaneFrame;                   // ctor 0; DrawTradeLanes: the m_TradeLaneShapes
                                            // frame, 0..15
    float m_TradeLaneFrameTimer;            // ctor 0; DrawTradeLanes steps the frame each 1/15 s
    int m_LastWaypointCount;                // ctor -1; RefreshWaypointItems' last
                                            // GetPlayerWaypointCount
    CSpaceCamera m_Camera;
    // BuildTradeLanes' trade lane mesh (8 vertices / 12 indices a segment, FVF 0x142
    // {pos, diffuse, uv}) and the view it was built for; DrawTradeLanes draws it through
    // g_NavMapBufferHandles[2].
    NavMapTexVertex* m_TradeLaneVertices;   // 0x400 vertices
    unsigned short* m_TradeLaneIndices;     // 0xc00 indices
    int m_TradeLaneVertexCount;             // ctor 0
    int m_TradeLaneIndexCount;              // ctor 0
    unsigned m_TradeLaneVBOffset;           // CopyVertices' out offset (DrawTradeLanes)
    Vector m_TradeLaneCachePan;             // ctor zero; m_PanOffset when built
    float m_TradeLaneCacheZoom;             // ctor -1.0f; m_ZoomScale when built
    unsigned m_TradeLaneCacheSystem;        // ctor 0; the system's id when built
    int m_TradeLaneCacheSegments;           // ctor 0; m_LaneSegments' count when built
    // BuildTerrainPatches' terrain patches (33 vertices / 96 indices a zone, FVF 0x142),
    // grouped into patches by terrain shape; DrawTerrainPatches draws them through
    // g_NavMapBufferHandles[0].
    NavMapTexVertex* m_TerrainVertices;     // 0x600 vertices
    unsigned short* m_TerrainIndices;       // 0x1200 indices
    int m_TerrainVertexCount;               // ctor 0
    int m_TerrainMinIndex[16];              // a patch's first vertex
    int m_TerrainNumVertices[16];           // its vertex count
    int m_TerrainStartIndex[16];            // its first index
    int m_TerrainPatchIndexCount[16];       // its index count
    int m_TerrainPatchShape[16];            // its m_TerrainShapes index
    int m_TerrainPatchCount;
    int m_TerrainIndexCount;                // ctor 0
    float m_TerrainRecheckTimer;            // ctor / BuildMapZones 1.0f
    int m_TerrainZoneCount;                 // ctor / BuildMapZones 0; visited terrain zones
                                            // counted at the last recheck
    unsigned m_TerrainVBOffset;             // CopyVertices' out offset (DrawTerrainPatches)
    float m_TerrainCachePan[3];             // ctor zero
    float m_TerrainCacheZoom;               // ctor -1.0f
    unsigned m_TerrainCacheSystem;          // ctor 0
    // BuildZoneShading's zone shading (up to 6000 vertices, FVF 0x42 {pos, diffuse}) and the
    // view / filter it was built for; DrawZoneShading draws it through
    // g_NavMapBufferHandles[1].
    NavMapColorVertex* m_ShadeVertices;     // 6000 vertices
    unsigned short* m_ShadeIndices;         // 0x4650 indices
    int m_ShadeVertexCount;                 // ctor 0
    int m_ShadeIndexCount;                  // ctor 0
    float m_ShadeCachePan[3];               // ctor zero
    float m_ShadeCacheZoom;                 // ctor -1.0f
    unsigned m_ShadeCacheSystem;            // ctor 0
    int m_ShadeCacheZoneFilter;             // ctor -1; g_NavMapZoneFilter when built
    int m_ShadeCacheFilterMode;             // ctor -1; g_NavMapFilterMode when built
    float m_ShadeRecheckTimer;              // ctor / RefreshMissionZones 1.0f
    int m_ShadeZoneCount;                   // ctor 0; qualifying zones at the last recheck
    unsigned m_ShadeVBOffset;               // CopyVertices' out offset (DrawZoneShading)
    CWinControl* m_MissionBriefingText;     // "MissionBriefingText" (briefing only)
    CWinControl* m_ContinueButton;          // "NavMapContinueButton" (briefing only)
    CWinControl* m_ContinueText;            // "NavMapContinueText" (briefing only)
    unsigned char m_Briefing;               // Create: the MissionBriefing state is active
    unsigned m_SkipSystemIDs[4];            // St02 / St03 / St03b / St02c
    CRichTextWin* m_InfoCard;               // "NavMapInfoCard"
    CWinControl* m_CloseInfocardButton;     // "NavMapCloseInfocardButton"
    CWinControl* m_CloseInfocardText;       // "NavMapCloseInfocardText"
    int m_FilterModeBeforeInfoCard;         // ctor 0; the filter mode ShowInfoCard saves
                                            // before the info card opens
    float m_SystemScale;                    // ctor / universe view 1.0f; the navMapScale
    CWinControl* m_BaseTexts[15];           // "NavMapBaseText%d"
    CWinControl* m_BaseSystemTexts[15];     // "NavMapBaseSystemText%d"
    CUIScroll* m_BaseListScroll;            // "NavMapBaseListScroll"
    CWinControl* m_BaseTitleText;           // "NavMapBaseTitleText"
    CWinControl* m_SystemTitleText;         // "NavMapSystemTitleText"
    unsigned char m_BaseListByBase;         // ctor 1; SortBaseList's order (1 by base name,
                                            // 0 by system then base) -- Draw colours the
                                            // sorted column's title
    // The known-bases rows BuildBaseList fills.
    std::vector<NavMapBaseEntry> m_BaseEntries;
    // The base names and the system names BuildBaseList collects, indexed by an entry's
    // BaseIndex / SystemIndex.
    std::vector<std::wstring> m_BaseNames;
    std::vector<std::wstring> m_SystemNames;
    unsigned char m_BaseListBuilt;          // ctor 0; BuildBaseList's latch
    int m_BaseListFirstRow;                 // ctor 0; the scroll bar's row (WIN_NOTIFY_SCROLL_VALUE)

private:
    // Update's phases (Update runs them in turn; NNNavMapUpdate.cpp).
    void UpdateHoverTip();
    bool UpdateDrag();
    void UpdateScreenRect();
    bool UpdateMarkers();
    bool UpdateTransition(float frameTime, unsigned char* rebuild);
    void UpdateTimers();

    // "Clear all" hidden while there is no waypoint or the objectives follow the best path, then
    // the objectives and the jump links again.
    void RefreshWaypointButtons();
    // The item's visit bits and shown flag refreshed from the visit map, then its info card.
    void ShowItemInfoCard(NavMapItem* item);
    // The named-info zone at the last click, its info card; false when there is none.
    bool ShowZoneInfoCard();
    // The system name, faction and grid labels tinted with the palette colour at alpha.
    void TintTexts(unsigned char alpha, uintptr_t flag);

    CNNNavMap(CNNNavMap const&) = delete;
    CNNNavMap& operator=(CNNNavMap const&) = delete;
};

// --- Globals ---
extern int g_NavMapFilterMode;              // NavMapFilterMode (SetFilterMode)
extern int g_NavMapZoneFilter;              // NavMapZoneFilter
extern unsigned char g_NavMapNoBestPath;    // 0 at start; the client's best-path answer stores
                                            // its byte; Update shows m_NoBestPathText 8 s and
                                            // clears it
extern unsigned g_NavMapRequestedSystem;    // the system InitialShow opens
extern Vector g_NavMapRequestedPos;         // NavMapRequestFocus's focus point
extern unsigned char g_NavMapRequestedPosFlag; // set with it; Update consumes it
// {0.005, 0.048, 0}: the shift of the map's viewport against the window. UpdateScreenRect adds
// [0] / [1] to both map corners before it projects them; nothing writes it.
extern float g_NavMapScreenRectOffset[3];
extern unsigned char g_NavMapRouteChanged;  // BestPath.cpp sets it, RefreshObjectives clears it
extern unsigned char g_NavMapShowLabels;    // 1 at start; m_LabelButton's toggle
// The CI3DMathEngine every nav map function acquires on first use.
extern CI3DMathEngine* g_NavMapMath;

// The sequence the nav map uses wherever it rescales a mesh instance (the tool buttons * 1.7,
// the waypoint markers * 0.6) -- copy the instance transform, scale its rotation through
// CI3DMathEngine::Scale, write it back.
void NavMapScaleMeshRotation(CMeshHolder* holder, float factor);

// CNNNavMap::CachedBasePosition without the cache, the system looked up by id. Returns out.
Vector* NavMapBasePosition(Vector* out, unsigned baseID, unsigned systemID);

// The smallest zone of system's zone tree (a 0.1 query sphere at pos) that holds pos in its
// XZ plane: with named only zones with an ids_name, with info only ones with an ids_info;
// unless showAll, only visited ones (the visit map | the zone's own visit byte, bit 0; with
// info also bit 3). Null when none.
// Callers: CNNNavMap::Update, MouseEvent.
Universe::IZone const* NavMapZoneAt(Universe::ISystem const* system, Vector const* pos,
                                    unsigned char named, unsigned char info,
                                    unsigned char showAll);

// With a pending g_NavMapRequestedSystem, post command 0x63. Called at the end of
// NN_MainButton's update.
void NavMapPostPendingOpen();

// One group member's map position (0x18 bytes), the client's REQUEST_GROUP_POSITIONS answer.
struct NavMapGroupMember
{
    Vector Pos;        // +0x00 the record's own, or the docked base's (NavMapBasePosition)
    unsigned BaseID;   // +0x0c the base it is docked at (0 in space)
    unsigned SystemID; // +0x10
    int RepID;         // +0x14 its reputation id (Reputation::Vibe::GetName)
};
static_assert(sizeof(NavMapGroupMember) == 0x18, "server record size");

// The group members' positions.
extern std::vector<NavMapGroupMember> g_NavMapGroupPositions;

// Replace g_NavMapGroupPositions from the server's list: {int Count, Count x
// NavMapGroupMember}. A docked member's position is its base's; a member whose position lies
// within 128 of the origin on all three axes is dropped. The original never advances its
// source pointer and stores the first record Count times; here each record is stored, at most
// as many as size holds. Called by the client's group-positions answer, which in the original
// does not pass the size on.
void NavMapSetGroupPositions(void const* data, unsigned int size);

// Find id and make it the nav map's pending focus. zone: a zone of any system with that id
// (g_NavMapRequestedPos = its position). Otherwise a system with that id (system only), else
// a system [Object] whose nickname hashes to id (its position). A hit sets
// g_NavMapRequestedSystem (and, with a position, g_NavMapRequestedPos /
// g_NavMapRequestedPosFlag). Callers: CNNCommodityByBase and one other caller.
void NavMapRequestFocus(unsigned id, unsigned char zone);
