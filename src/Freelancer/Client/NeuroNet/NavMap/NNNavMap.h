// The nav map window: the universe view (every system as a star) and the system view (solars,
// zones, trade lanes, patrol paths, waypoints and the best path), with the filter, zoom and
// waypoint buttons along its frame, the info card and the known-bases list.
//
// RTTI NeuroNetNavMap : WinControl, Event::Handler, ButtonMover. The implementation is split over
// NNNavMap*.cpp: lifecycle, build, view, update, input, panels and draw.
//
// Retail: freelancer.exe, Client\nn\NN_NavMap.cpp, class NeuroNetNavMap.

#pragma once

// RTTI .?AVNeuroNetNavMap@@ (0x00611cc4): WinControl @0 (IDataViewOwner @0x7c),
// Event::Handler @0x32c, ButtonMover @0x330. COLs 0x005eb5fc / 0x005eb610 / 0x005eb624 /
// 0x005eb680. Size 0x100c.
//
// vftables: WinControl face 0x005d2f84 (45 slots; scalar deleting dtor FUN_0048e630),
// IDataViewOwner face 0x005d2f74 (WinControl's entries), Event::Handler 0x005d2f6c,
// ButtonMover 0x005d2f60 (ButtonMover's own bodies, no override).
//
// Factory: WINFACTORY<NeuroNetNavMap> "NeuroNetNavMap", static init LAB_0048d700; Create
// FUN_004a2e40 (operator new(0x100c)). Built by the MissionBriefing state (parent
// "BriefingParentWindow") and by NavBar / NN_MainButton.
//
// Member offsets in the comments are retail's. The port holds the lists and vectors in
// current-STL containers, so from +0x3fc on the C++ offsets differ, and it leaves out the
// unused members noted at their places.
//
// Update and its helpers live in NNNavMapUpdate.cpp / NNNavMapView.cpp, Draw in
// NNNavMapDraw.cpp (its zone layers in NNNavMapZones.cpp), MouseEvent / SetProperty in
// NNNavMapInput.cpp. The info card's base sections are FUN_00476080 (NNHelpAppendBaseGoods,
// NNHelp.cpp).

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
// view). Retail operator new(0x84) in FUN_00491f90; destructor FUN_0048dd40, scalar deleting
// FUN_0048eb80. Held by pointer in CNNNavMap::m_Items.
struct NavMapItem
{
    // Inlined in FUN_00491f90.
    NavMapItem();
    // FUN_0048dd40
    ~NavMapItem();

    int Kind;                   // +0x00 FUN_00491f90 argument 1
    int Type;                   // +0x04 argument 2 (bit 2 = a universe-view system)
    CClientMeshHolder Mesh;     // +0x08 "...\SpaceObjects\<name>.3db"
    Vector Position;          // +0x30 arguments 3..5
    float Size;                 // +0x3c argument 6 (the universe view passes a random
                                //       3000..4999): the marker's size -- FUN_00496600 scales
                                //       the mesh by it, FUN_00496d40 picks within it;
                                //       FUN_004a1710 pulses it as restSize + 1000 * wave
    float RestSize;             // +0x40 argument 6 again: the size a star pulses around
    float Heading;              // +0x44 argument 10: the marker's heading in degrees
                                //       (FUN_00491410 the player, FUN_004917c0 moons /
                                //       planets facing the system centre; else 0)
    unsigned char Shown;       // +0x48 1 at creation; universe view: visit bit 0
    int StridName;              // +0x4c argument 8 (ISystem slot 3 / the object's ids_name)
    int IDsInfo;                // +0x50 argument 9
    int Variant;                // +0x54 0. A star (Kind 0): rand() * 7 >> 15, the FUN_004a1710
                                //       tint scheme 0..6. A waypoint marker (Kind 3 / 4,
                                //       FUN_00496e50): the number it shows (0 none, -1 for a
                                //       best-path stop that is not a numbered one)
    int Ordinal;                // +0x58 0; a waypoint marker's slot + 1, then the waypoint's
                                //       autoID (FUN_00496e50)
    // +0x5c -- retail {wchar_t* (msvcrt malloc), capacity}, freed with free by FUN_0048dd40.
    // Update shows it as a Kind 4 item's tool tip when it is non-null and not empty. Nothing
    // in NavMap.cpp writes it (only FUN_00491f90's null); the port's empty string stands for
    // both retail's null and L"", which Update treats alike. TODO: meaning / writer.
    std::wstring TooltipText;
    Universe::ISystem const* System; // +0x64 the universe view's system
    float PulseRate;            // +0x68 universe view: (rand() * 100 >> 15 + 1) * 0.01
    float PulsePhase;           // +0x6c universe view: (rand() * 900 >> 15 + 100) * 0.001;
                                //       FUN_004a1710 advances it by dt * pulseRate, wraps > 1
    unsigned ID;                // +0x70 argument 11
    unsigned char Visit;        // +0x74 argument 12
    FontString* Label;         // +0x78 heap Font::String (operator new(0x34))
    float LabelWidth;           // +0x7c not written by the ctor; FUN_004997d0: the label's
                                //       pixel width (IFont slot 8)
    unsigned char LabelStarred; // +0x80 0; FUN_004997d0: the label text carries the "*"
                                //       prefix (copied from labelCrowded when it changes)
    unsigned char LabelCrowded; // +0x81 0; FUN_00499c20 sets it on a placed label another one
                                //       could not fit beside, FUN_004999d0 clears every one in
                                //       the zoomed view

private:
    NavMapItem(NavMapItem const&) = delete;
    NavMapItem& operator=(NavMapItem const&) = delete;
};

// One trade lane segment of the system view, 0x18 bytes (FUN_004981f0): ring to next ring,
// both already scaled by m_SystemScale.
struct NavMapSegment
{
    Vector Start; // +0x00
    Vector End;   // +0x0c
};

// One trade lane ring of the system view, 0x7c bytes (FUN_004917c0).
struct NavMapRing
{
    FixedString<32> Nickname;  // +0x00 (FUN_00420750); FUN_004981f0 empties it when chained
    Vector Pos;          // +0x24 unscaled
    unsigned ArchetypeID;  // +0x30
    FixedString<32> NextRing;  // +0x34 next_ring (FUN_00420750)
    FixedString<32> PrevRing;  // +0x58 prev_ring (FUN_00417c50, capacity 0x20)
};

// One placed label (FUN_0049a2f0): its rect in screen fractions (the width and height grown by
// 1.4) and the item it belongs to.
struct NavMapLabelRect
{
    float x;           // +0x00
    float y;           // +0x04
    float w;           // +0x08 W * 1.4 (DAT_005d2ee8)
    float h;           // +0x0c H * 1.4
    NavMapItem* Item; // +0x10
};

// One row of the known-bases list, 0x18 bytes (FUN_004a2370): the system's id, the base's [Object] position (unscaled) and the indices of its name in m_BaseNames
// and its system's name in m_SystemNames.
struct NavMapBaseEntry
{
    unsigned SystemID; // +0x00 ISystem slot 0
    Vector Pos;      // +0x04 SystemObject::Pos
    int BaseIndex;     // +0x10
    int SystemIndex;   // +0x14
};

// One jump link of the universe view (FUN_004976e0: operator new(0x10)). Held by pointer in
// CNNNavMap::m_JumpLinks; the list is emptied without freeing them (FUN_004975a0,
// FUN_0048e650's second list erase), exactly as retail does.
struct NavMapJumpLink
{
    NavMapItem* From;          // +0x00
    NavMapItem* To;            // +0x04
    unsigned char Forward;     // +0x08 1 at creation (FUN_004976e0, the From->To pair; +0x09 is the To->From one);
                                // never read
    unsigned char BothWays;    // +0x09 set when the reverse pair is added
    int Kind;                   // +0x0c 0; 1 = both ends on the waypoint route, 2 = both on
                                //       the best path (or the player's system)
};

// NavMapItem::Kind. No item of Kind 1 is created, but the type-mask gate of the draw and the
// pick tests Kind 0 and 1 together.
enum NavMapItemKind : int
{
    NAV_MAP_ITEM_SOLAR = 0,     // a system object (BuildSystemItems) or a universe-view star (NAV_star)
    NAV_MAP_ITEM_PLAYER = 2,    // the player marker (AddPlayerMarker, "NNM_SM_INFO_POSITION")
    NAV_MAP_ITEM_WAYPOINT = 3,  // a waypoint marker (FUN_00496e50)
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

// g_NavMapFilterMode (DAT_006720a0): the filter buttons of FUN_004a0220 (SetFilterMode).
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

// g_NavMapZoneFilter (DAT_006720a4): m_AllFilter / m_HostileFilter / m_FriendlyFilter.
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
    NAV_MAP_VIEW_SYSTEM_ZOOMED = 2,  // a system zoomed in (FUN_0049f1a0)
};

// The two vertex layouts of the map's buffers: FVF 0x42 {position, diffuse} (0x10 bytes) and
// FVF 0x142 {position, diffuse, uv} (0x18 bytes).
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
    // FUN_0048de20
    CNNNavMap();
    // FUN_0048e650 (scalar deleting FUN_0048e630)
    ~CNNNavMap() override;

    // --- WinControl / Win3D overrides ---
    // slot 4 LAB_00492270 (RET 4)
    bool HitTest(Vector const* ray) override;
    // slot 5 LAB_004948a0 (RET 4)
    void SetPosition(Vector const* newPosition) override;
    // slot 9 LAB_0048eba0 (RET 8)
    bool Create(CWin3D* newParent, void* data) override;
    // slot 23 LAB_004945e0 (RET 0xc) -- 0xef01 show, 0xef02 close and delete.
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;

    // --- Event::Handler ---
    // LAB_0049e190 (RET 4) -- 0xf while briefing: tell the MissionBriefing state to continue
    // (FUN_0043d580) and close through slot 23 (0xef02).
    bool OnEvent(unsigned msgID) override;

    // --- Input (NNNavMapInput.cpp) ---
    // slot 19 LAB_00497d30 (RET 4) -- the map's mouse: arm a drag (zoomed in), the info card on
    // a right click, the debug beam or the object tools (FUN_0049ea50) on a release.
    bool MouseEvent(Win3DMouseEvent const* event) override;
    // slot 42 LAB_00493680 (RET 0xc) -- the children's notifications: 0x26 clicks, 0x2c / 0x2d
    // hover over an objective row, 0x3e scroll moves (else a click); 0 for anything else.
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;
    // FUN_004978c0 (RET 4) -- the base of the current system's object whose nickname hashes to
    // ObjectId; 0 when none.
    unsigned ObjectBaseID(unsigned objectID);
    // FUN_00497970 (RET 0x10) -- open the info card (filter mode 6) on the name / info ids.
    void ShowInfoCard(int idsName, int idsInfo, unsigned char visit, unsigned baseID);
    // FUN_0049f2e0 -- ask whether to abort the mission (the yes / no buttons).
    void AskAbortMission();
    // FUN_0049f540 -- abort the first route's mission (IServer::AbortMission) and leave.
    void ConfirmAbortMission();
    // FUN_004980d0 (RET 8) -- the cursor in map-frame fractions (0..1); false outside ScreenRect.
    bool CursorMapFraction(float* outU, float* outV);
    // FUN_0049ea50 -- open the object tools around the cursor for the item / zone under it.
    void ShowObjectTools();
    // FUN_004a2370 -- once (m_BaseListBuilt): every visited base of every visited system.
    void BuildBaseList();
    // FUN_004a2760 (RET 4) -- bubble sort m_BaseEntries by base name (bByBase) or by system name
    // then base name.
    void SortBaseList(unsigned char byBase);
    // FUN_004a2930 -- the fifteen base-list rows from m_BaseListFirstRow and the scroll bar.
    void RefreshBaseList();

    // FUN_00490cd0 -- once (+0x834): the three map meshes, NavMapTextures.ini and the terrain /
    // waypath / trade-lane shapes.
    void LoadMapResources();
    // FUN_00491100 -- once (+0x408): LoadMapResources, then the system (or universe) view, the
    // map rectangles and the filter buttons; ends in Update (slot 11).
    void InitialShow();
    // FUN_004915b0 -- the universe view: one NAV_star item per system, then the jump links.
    void BuildUniverseItems();
    // FUN_00491f90 (RET 0x30) -- create an item and push it on Items; null when the mesh file
    // does not exist.
    NavMapItem* AddItem(int kind, int type, float x, float y, float z, float size,
                         char const* meshName, int stridName, int idsInfo, float heading,
                         unsigned id, unsigned char visit);
    // FUN_004975a0 -- universe view only: rebuild m_JumpLinks from every shown system's
    // connections.
    void BuildJumpLinks();
    // FUN_004976e0 (RET 8) -- add the From -> To link unless it is there; the reverse pair only
    // gets bothWays.
    void AddJumpLink(NavMapItem* from, NavMapItem* to);
    // FUN_0049a8f0 (RET 4) -- the star system best-path waypoint Index names ('S', 'N', or the
    // system of the 'B' base), null when none does.
    Universe::ISystem const* BestPathWaypointSystem(int index);
    // FUN_0049a580 -- the info title / text from the best path (or blanks) and the abort button.
    void RefreshMissionInfo();
    // FUN_0049f0e0 -- hide the zoom / info / waypoint / jump / select buttons and the option
    // bridge; +0x92c = 0.
    void HideObjectTools();
    // FUN_0049f7a0 -- the three objective rows from the player's waypoints or the best path.
    void RefreshObjectives();
    // FUN_004a0220 (RET 4) -- switch the filter mode (DAT_006720a0) and the controls with it.
    void SetFilterMode(int mode);
    // FUN_004a0580 -- rebuild m_MissionZoneIDs from the best path's 'Z' tokens and show / hide
    // the mission filter.
    void RefreshMissionZones();
    // FUN_004a1710 -- the universe stars' pulse: m_PulseTimer / m_PulseIndex, then every shown
    // Kind 0 item's phase, +0x3c and tint by Variant.
    void AnimateItems();
    // FUN_00491e10 (RET 0xc) -- the position of the system object that docks with BaseId
    // (cached in m_CachedObjectID / m_CachedObjectPosition), else a mission-created solar's
    // (uncached), else zero. Returns Out.
    Vector* CachedBasePosition(Vector* out, unsigned baseID, Universe::ISystem const* system);
    // FUN_004917c0 -- the system view: the extents, the item per shown [Object] (lane rings
    // gathered on the way), then the lane segments, the map zones, and no lanes when nothing
    // in the system has been visited.
    void BuildSystemItems();
    // FUN_00491410 -- the player marker (m_PlayerItem) and the ten waypoint meshes (+0x930).
    void AddPlayerMarker();
    // FUN_004981f0 -- chain m_LaneRings from each lane's first ring into m_LaneSegments; the rings
    // are dropped afterwards.
    void BuildLaneSegments();
    // FUN_004a0670 -- m_MapZones in three passes over the system's zones (the second pass sorted
    // by its type bits).
    void BuildMapZones();
    // FUN_00498a80 -- a visited object (not a lane ring or sun) or a visited map zone exists.
    bool HasVisitedContent();
    // Not a retail function: the m_SkipSystemIDs test NavMap.cpp inlines at every use.
    bool IsSkippedSystem(Universe::ISystem const* system) const;
    // FUN_00491be0 (RET 8) -- the player's marker: the universe view's system point, or the
    // system view's position (the docked base's solar) and heading in degrees, scaled by
    // m_SystemScale.
    void PlayerMapPosition(Vector* outPos, float* outHeading);

    // --- The per-frame work (NNNavMapUpdate.cpp / NNNavMapView.cpp) ---
    // slot 11 LAB_00494920 -- see NNNavMapUpdate.cpp. Win3D's face: ButtonMover::Update
    // shares the name, so callers name the Win3D face explicitly.
    void Update() override;
    // FUN_00496600 -- every item's map transform (position, heading, size by view), the edge
    // clamp of Kind 2 items (the off-screen arrow mesh), and the visit-driven bShown.
    void PlaceItems();
    // FUN_00496d40 (RET 8) -- the first shown item whose pick circle holds MapPos (Kind 3 / 4
    // skipped when bSkipWaypoints); null when none.
    NavMapItem* ItemAt(Vector const* mapPos, unsigned char skipWaypoints);
    // FUN_00492410 (RET 4) -- the cursor's point on the map in map units; false when the cursor
    // is outside ScreenRect or the view is not 0 / 1 / 2.
    bool MapPointUnderCursor(Vector* outMapPos);
    // FUN_0049e890 (RET 4) -- the cursor's point on the Win3D camera's near plane (in the map's
    // screen space), false outside ScreenRect.
    bool CursorRayPoint(Vector* outPoint);
    // FUN_004a21f0 (RET 4) -- the reputation id of the group member whose marker holds MapPos
    // in the current system; -1 when none or in single player.
    int GroupMemberAt(Vector const* mapPos);
    // FUN_004963d0 (RET 8) -- the zoomed map mesh (View 2) or the flat one: scale, pan and
    // alpha.
    void SetMapMeshTransform(int view, float alpha);
    // FUN_0049fbf0 -- the grid letters / numbers along the map's edges, following the pan /
    // zoom (and the transition), hidden outside the frame.
    void PlaceGridLabels();
    // FUN_0049f1a0 -- zoom in on (m_ClickU, m_ClickV): a view-2 transition.
    void ZoomToClick();
    // FUN_0049e1d0 -- rebuild the system view (m_ViewMode 1) and its filter row.
    void EnterSystemView();
    // FUN_0049e550 -- rebuild the universe view (m_ViewMode 0) and hide the filter row.
    void EnterUniverseView();
    // FUN_00496e50 -- the waypoint / best-path marker items follow the player's waypoints and
    // the best path; true when a marker moved.
    bool RefreshWaypointItems();
    // FUN_004a0800 (RET 0xc) -- best-path waypoint Index's position and system from its 'S' /
    // 'B' / 'N' tokens (cached by BestPathWaypointHash).
    bool ResolveBestPathWaypoint(int index, Vector* outPos, unsigned* outSystem);
    // FUN_004a1620 -- open / close the side panels with the visibility of their controls.
    void SyncSidePanels();
    // FUN_004a0a70 (RET 4) -- slide the side panels in (bOpen) or out over 0.4 s.
    void SlideSidePanels(unsigned char open);

    // --- The frame's drawing (NNNavMapDraw.cpp) ---
    // slot 13 LAB_004926d0 -- see NNNavMapDraw.cpp. Sets m_DrawnOnce.
    void Draw() override;
    // FUN_00497360 -- the universe view's jump links as gradient bands (FUN_00498470).
    void DrawJumpLinks();
    // FUN_0049fe70 -- the waypoint and best-path routes between their marker items as textured
    // bands (FUN_00498730), once Draw has run and not on the universe view.
    void DrawRouteLines();
    // FUN_004999d0 -- the system objects' name labels (three passes by type), off in filter
    // modes 4 / 6 / 7.
    void DrawLabels();
    // FUN_004997d0 (RET 8) -- make (or refresh on a labelCrowded change) the item's label text
    // and cache its width in labelWidth.
    void EnsureItemLabel(IFont* font, NavMapItem* item);
    // FUN_00499c20 (RET 8) -- place and draw one item's label (or, when it does not fit, mark the
    // labels it overlaps).
    void DrawItemLabel(IFont* font, NavMapItem* item);
    // FUN_0049a2f0 (RET 0x14) -- find a free spot for a W x H label at (*X, *Y), nudging it by up
    // to 14 pixels in eight directions; on success record it in m_LabelRects.
    bool PlaceLabel(float* x, float* y, float w, float h, NavMapItem* item);
    // FUN_0049a1e0 (RET 0x10) -- the label rect (X * 0.9, Y, W * 1.2, H) lies inside the frame
    // and clear of every recorded one.
    bool LabelRectFits(float x, float y, float w, float h);
    // FUN_004a1ce0 -- the group members' markers (NAV_playership.3db) in the current system, in
    // multiplayer.
    void DrawGroupMarkers();

    // --- The zone layers (NNNavMapZones.cpp) ---
    // FUN_0049dcc0 -- the filter-mode shading of the system's zones (the vertex / index arrays
    // BuildZoneShading fills) through the pipeline's vertex / index buffers.
    void DrawZoneShading();
    // FUN_0049c740 -- rebuild Shade* when the view, system or filter changed (or once a
    // second when the count of qualifying zones changed); true when rebuilt.
    bool BuildZoneShading();
    // FUN_0049c260 -- the terrain patches of the visited map zones (the arrays
    // BuildTerrainPatches fills), one textured draw per patch.
    void DrawTerrainPatches();
    // FUN_0049b600 -- rebuild Terrain* when the view or system changed (or once a second when
    // the count of visited terrain zones changed); true when rebuilt.
    bool BuildTerrainPatches();
    // FUN_004992b0 -- the trade lanes (m_LaneSegments) as animated textured bands, one of the 16
    // m_TradeLaneShapes frames every 1/15 s.
    void DrawTradeLanes();
    // FUN_00498bd0 -- rebuild TradeLane* when the view, system or segment count changed; true
    // when rebuilt.
    bool BuildTradeLanes();
    // FUN_0049aa30 -- every zone's outline (sphere / ellipsoid rings, box top, cylinder side)
    // as red bands on the map; only with m_DrawZoneOutlines, which retail never sets (the port
    // sets it from freelancer.ini [Developer] nav_map_zone_outlines).
    void DrawZoneOutlines();

    Matrix const& GetMapRotation() const { return m_MapRotation; }
    float GetZoomScale() const { return m_ZoomScale; }
    Vector const& GetMapSize() const { return m_MapSize; }
    Vector const& GetPanOffset() const { return m_PanOffset; }
    float GetMapExtentX() const { return m_MapExtentX; }
    float GetMapExtentZ() const { return m_MapExtentZ; }

private:
    // --- Members (retail offsets) ---
    CClientMeshHolder m_ZoomedMapMesh;    // +0x350 zoomedmap_liberty.3db, rotation * 1.5
    CClientMeshHolder m_ZoomedViewMapMesh;   // +0x378 zoomedmap_liberty.3db
    CClientMeshHolder m_PrettyMapMesh;    // +0x3a0 NAV_prettymap.3db, [0] * 1.175, [4] * 1.5
    Vector m_MapLabelOrigin;            // +0x3c8 SetPosition: position + (0.2, -0.25, 0); [2] is label depth
    Matrix m_MapRotation;                 // +0x3d4 ctor 3x3 identity rotation for BindMapModelview
    float m_ZoomScale;                    // +0x3f8 ctor 1.0f; the map's zoom (m_MapExtentX /
                                        //        (m_ZoomDistance + m_PanOffset z) at the end of a
                                        //        transition, 8.6 zoomed in)
    // +0x3fc -- retail VC6 std::list<NavMapItem*> (allocator byte, head +0x400, size +0x404).
    std::list<NavMapItem*> m_Items;
    unsigned char m_InitialShowDone;     // +0x408 FUN_00491100's latch
    float m_MapOrigin[3];                 // +0x40c ctor {-0.234, -0.234, 0}
    Vector m_MapSize;                   // +0x418 ctor {0.468, 0.468, 0}
    Vector m_ScreenRectMin;             // +0x424 ctor zero; Update: the map frame's top-left in
                                        //        pixels (Win3D camera projection, floored)
    Vector m_ScreenRectSize;            // +0x430 ctor {1, 1, 0}; Update: its size in pixels
    float m_MapCorner0[3];                // +0x43c InitialShow: m_MapOrigin
    float m_MapCorner1[3];                // +0x448 InitialShow: m_MapOrigin + (m_MapSize.x, 0, 0)
    float m_MapCorner2[3];                // +0x454 InitialShow: m_MapOrigin + m_MapSize
    float m_MapCorner3[3];                // +0x460 InitialShow: m_MapOrigin + (0, m_MapSize.y, 0)
    Vector m_PanOffset;                 // +0x46c InitialShow: zero. The map's pan in map-frame
                                        //        units (x / y; Update's drag, clamped to half
                                        //        m_MapSize) and, during a zoom, the distance
                                        //        offset (z)
    unsigned char m_Transition;          // +0x478 ctor 0; a view transition runs
    float m_TransitionEase;               // +0x47c Update: 0.5 - 0.5 cos(pi t / T)
    float m_TransitionTime;               // +0x480 t; ProcessMessage show: = TransitionDuration
    float m_TransitionDuration;           // +0x484 T (0.4 s a view switch, 1.5 s a zoom)
    Vector m_TransitionDelta;           // +0x488 FUN_0049f1a0: the pan (and distance) to add
    Vector m_TransitionStart;           // +0x494 FUN_0049f1a0: m_PanOffset at the start
    float m_ZoomDistance;                 // +0x4a0 ctor 1.0f; FUN_0049f1a0: m_MapExtentX / m_ZoomScale
    int m_TransitionView;                 // +0x4a4 the view the transition ends in (0 / 1 / 2)
    float m_MapExtentX;                   // +0x4a8 ctor / universe view 112000.0f; the map's half
                                        //        width in map units
    float m_MapExtentZ;                   // +0x4ac ctor / universe view 112000.0f; half height
    unsigned m_SolarTypeMask;             // +0x4b0 ctor 0x2020bdff -- FUN_004917c0 adds a system
                                        //        object only when its solar objectType has a
                                        //        bit in here (0x20000000 alone never)
    NavMapItem* m_PlayerItem;            // +0x4b4 ctor 0; FUN_00491410's player marker
    // +0x4b8 / +0x644 -- the waypoint (Kind 3) and best-path (Kind 4) marker items of
    // FUN_00496e50, one slot per waypoint; ctor / dtor / the view rebuilds zero them (the items
    // themselves live in Items).
    NavMapItem* m_WaypointItems[0x63];
    NavMapItem* m_BestPathItems[0x63];
    int m_ViewMode;                       // +0x7d0 ctor 1: 0 the universe, 1 a system, 2 a system
                                        //        zoomed in (FUN_0049f1a0)
    unsigned char m_MouseDown;           // +0x7d4 ctor 0; MouseEvent arms a drag
    unsigned char m_Dragging;            // +0x7d5 ctor 0; the cursor moved > 4 px since then
    int m_DragMouseX;                     // +0x7d8 the cursor when the drag last moved
    int m_DragMouseY;                     // +0x7dc
    Universe::ISystem const* m_CurrentSystem; // +0x7e0 ctor 0
    float m_ShipMarkerSize;               // +0x7e4 ctor 5000.0f; the player marker's size
                                        //        (FUN_00491410) and a group member's pick radius
                                        //        (FUN_004a21f0)
    float m_WaypointMarkerSize;           // +0x7e8 ctor 4500.0f; FUN_00496e50's markers use twice
                                        //        this
    CWinControl* m_UniverseButton;         // +0x7ec "NavMapUniverseButton"
    CWinControl* m_LabelButton;            // +0x7f0 "NavMapLabelButton"
    CWinControl* m_SetWaypointButton;      // +0x7f4 "NavMapSetWaypointButton"
    CWinControl* m_BestPathButton;         // +0x7f8 "NavMapBestPathButton"
    CWinControl* m_JumpGateButton;         // +0x7fc "NavMapJumpGateButton"
    CWinControl* m_SelectObjectButton;     // +0x800 "NavMapSelectObjectButton"
    CWinControl* m_ShipButton;             // +0x804 "NavMapShipButton"
    CWinControl* m_CloseButton;            // +0x808 "NavMapCloseButton"
    // +0x80c -- retail VC6 std::list<NavMapJumpLink*> (head +0x810, size +0x814).
    std::list<NavMapJumpLink*> m_JumpLinks;
    unsigned char m_DebugTeleportMode;   // +0x818 ctor 0; shows "NavMapDebugText" ("TELEPORT TO?") when set.
                                        //        MouseEvent: while set, a release
                                        //        in a system view beams the player ship to the
                                        //        cursor and clears it. Retail stores only 0
                                        //        (ctor, show handler 0x00494627, the beam);
                                        //        the port's show handler stores
                                        //        [Developer] nav_map_teleport
    Vector m_MeshPosition;              // +0x81c ctor {0, 0, -0.71}: the three map meshes
    Vector m_ZoomedMeshPosition;        // +0x828 ctor {0, 0, -0.55}: m_ZoomedViewMapMesh origin in zoomed view
    unsigned char m_ResourcesLoaded;     // +0x834 FUN_00490cd0's latch
    unsigned m_CachedObjectID;            // +0x838 ctor -1; FUN_00491e10's cache key
    Vector m_CachedObjectPosition;      // +0x83c FUN_00491e10's cached position
    // +0x848 -- the trade lane segments FUN_004981f0 chains out of m_LaneRings (VC6 vector of
    // 0x18-byte records, erase FUN_004a2fd0, insert FUN_004a3680).
    std::vector<NavMapSegment> m_LaneSegments;
    // +0x858 -- the system's trade lane rings, gathered by FUN_004917c0 and consumed (emptied)
    // by FUN_004981f0 (VC6 vector of 0x7c-byte records, insert FUN_004a3020).
    std::vector<NavMapRing> m_LaneRings;
    // +0x868 -- the label rects placed this frame (VC6 vector of 0x14-byte records: FUN_004999d0
    // clears it, FUN_0049a2f0 appends through FUN_00477510, FUN_0049a1e0 / FUN_00499c20 read it).
    std::vector<NavMapLabelRect> m_LabelRects;
    // +0x878 ctor 0 -- the system Update switches to (from the universe view through a zoom
    // on its star, else at once); kept until it is the current one. Written by SetProperty
    // (the ship / jump gate buttons, an objective row).
    Universe::ISystem const* m_PendingSystem;
    unsigned char m_SystemViewPending;   // +0x87c ctor 0; InitialShow 1: Update builds the system
                                        //        view once Draw has run
    unsigned char m_DrawnOnce;           // +0x87d ctor 0; InitialShow 0; Draw sets it
    unsigned char m_DebugShowAll;        // +0x87e ctor 0; bypasses visit checks for stars, objects, and zones
    ShapeDB m_Shapes;                    // +0x880 NavMapTextures.ini (retail 0x18 bytes)
    unsigned char m_DrawZoneOutlines;    // +0x898 DrawZoneOutlines (FUN_0049aa30) draws only
                                        //        with it set; retail's only store is the
                                        //        ctor's zero (0048e337), so the stock game
                                        //        never draws the outlines; the port's ctor
                                        //        stores [Developer] nav_map_zone_outlines
    CClientMeshHolder m_GroupMarkerMesh;  // +0x89c NAV_playership.3db, loaded by FUN_004a1ce0
    // The original has a byte here (+0x8c4) that the constructor zeroes; nothing reads it.
    CWinControl* m_SystemNameText;         // +0x8c8 "NavMapSystemName"
    CWinControl* m_DebugText;              // +0x8cc "NavMapDebugText"
    CWinControl* m_NoBestPathText;         // +0x8d0 "NavMapNoBestPathText"
    unsigned char m_ViewSwitch;          // +0x8d4 ctor 0; the transition switches between the
                                        //        universe and a system (text fades, no pan)
    CWinControl* m_PhysicalFilter;         // +0x8d8 "NavMapPhysicalFilter"
    CWinControl* m_PoliticalFilter;        // +0x8dc "NavMapPoliticalFilter"
    CWinControl* m_InZoomButton;           // +0x8e0 "NavMapInZoom"
    CWinControl* m_OutZoomButton;          // +0x8e4 "NavMapOutZoom"
    CWinControl* m_InfoButton;             // +0x8e8 "NavMapInfo"
    CWinControl* m_ClearWaypointButton;    // +0x8ec "NavMapClearWaypointButton"
    CWinControl* m_InfoTitle;              // +0x8f0 "NavMapInfoTitle"
    CRichTextWin* m_InfoText;              // +0x8f4 "NavMapInfoText"
    // The original has an int here (+0x8f8) that nothing writes or reads.
    CWinControl* m_ClearAllWaypointsButton; // +0x8fc "NavMapClearAllWaypointsButton"
    CWinControl* m_ClearAllWaypointsText;  // +0x900 "NavMapClearAllWaypointsText"
    CWinControl* m_AbortMissionButton;     // +0x904 "NavMapAbortMissionButton"
    CWinControl* m_AbortMissionText;       // +0x908 "NavMapAbortMissionText"
    // +0x90c..+0x92b -- the map click the object tools opened on (MouseEvent): the picked point in map units, the cursor's ray point then, and the click in
    // map-frame fractions (Update also sets the two fractions from g_NavMapRequestedPos).
    Vector m_ClickMapPos;               // +0x90c
    Vector m_ClickRayPos;                 // +0x918
    float m_ClickU;                       // +0x924
    float m_ClickV;                       // +0x928
    unsigned char m_ObjectToolsShown;    // +0x92c ctor 0; FUN_0049f0e0 0
    // +0x930 FUN_005b7fba(10, 0x28, FUN_0048e600): the digits 0..9 FUN_00491410 loads, drawn
    // over the waypoint markers by Draw.
    CClientMeshHolder m_DigitMeshes[10];
    CWinControl* m_AbortYesButton;         // +0xac0 "NavMapAbortYesButton"
    CWinControl* m_AbortYesText;           // +0xac4 "NavMapAbortYesText"
    CWinControl* m_AbortNoButton;          // +0xac8 "NavMapAbortNoButton"
    CWinControl* m_AbortNoText;            // +0xacc "NavMapAbortNoText"
    CWinControl* m_OptionBridge;           // +0xad0 "NavMapOptionBridge"
    CWinControl* m_MissionObjective[3];    // +0xad4 "NavMapMissionObjective1..3"
    CUIScroll* m_ObjectiveScroll;          // +0xae0 "NavMapMissionObjectiveScroll"
    CWinControl* m_ObjectiveText[3];       // +0xae4 "NavMapMissionObjectiveText1..3"
    int m_HoveredObjective;               // +0xaf0 ctor -1; SetProperty 0x2c / 0x2d: the objective
                                        //        row under the cursor (Draw draws it last)
    int m_ObjectiveFirstRow;              // +0xaf4 ctor 0; the first objective shown
    CWinControl* m_FactionLabels[4];       // +0xaf8 Liberty / Bretonia / Kusari / Rheinland
    CWinControl* m_GridLetters[8];         // +0xb08 "NavMapGridLetter%c" A..H
    CWinControl* m_GridNumbers[8];         // +0xb28 "NavMapGridNumber%d" 1..8
    unsigned char m_OutlineObjectOrNebulaZonesOnly; // +0xb48 ctor 0 (0048e34f), never set;
                                            //        DrawZoneOutlines (0049ad50) skips zones
                                            //        without an object-zone or nebula
                                            //        property bit (0xffc0) while it is set
    CWinControl* m_PatrolFilter;           // +0xb4c "NavMapPatrolFilter"
    CWinControl* m_MissionFilter;          // +0xb50 "NavMapMissionFilter"
    CWinControl* m_FilterTitle;            // +0xb54 "NavMapFilterTitle"
    // +0xb58 -- retail VC6 vector<unsigned>: the zone ids of the best path's 'Z' tokens
    // (FUN_004a0580).
    std::vector<unsigned> m_MissionZoneIDs;
    TexShape* m_TerrainShapes[9];        // +0xb68 the DAT_00611c60 names
    // +0xb8c -- the zones FUN_004a0670 picks for the map, in three passes (VC6 vector of
    // IZone pointers, erase FUN_005995c0, insert FUN_00537260).
    std::vector<Universe::IZone const*> m_MapZones;
    // +0xb9c..+0xbac -- FUN_004a0800's cache: the waypoint's BestPathWaypointHash and what it
    // resolved to.
    unsigned m_CachedWaypointHash;        // +0xb9c ctor 0
    Vector m_CachedWaypointPos;         // +0xba0
    unsigned m_CachedWaypointSystem;      // +0xbac
    float m_BlinkTimer;                   // +0xbb0 ctor 0; Update: wraps every second
    unsigned char m_Blink;               // +0xbb4 ctor 0; toggled on each wrap
    CWinControl* m_RightWindow;            // +0xbb8 "NavMapRightWindow"
    CWinControl* m_LeftWindow;             // +0xbbc "NavMapLeftWindow"
    unsigned char m_SidePanelsOpen;      // +0xbc0 ctor 0; FUN_004a0a70; HitTest's two extra boxes
    float m_PulseTimer;                   // +0xbc4 ctor 0; FUN_004a1710 counts it down, then
                                        //        re-arms it to 0.1..2.099 s
    int m_PulseIndex;                     // +0xbc8 ctor -1; FUN_004a1710: the item (list index)
                                        //        whose alpha pulses until the next re-arm
                                        //        (every other star is opaque)
    unsigned char m_BestPathObjectives;  // +0xbcc ctor 1: objectives from the best path (0 =
                                        //        the player's waypoints)
    TexShape* m_WaypathShape;            // +0xbd0 "nav_waypathtexture"
    TexShape* m_TradeLaneShapes[16];     // +0xbd4 "TLRanimated_01".."_16"
    CWinControl* m_LegendFilter;           // +0xc14 "NavMapLegendFilter"
    CWinControl* m_BaseListFilter;         // +0xc18 "NavMapBaseListFilter"
    CClientMeshHolder m_LegendMesh;       // +0xc1c NAV_legend.3db, loaded by Draw in mode 4
    CWinControl* m_LegendLabels[5];        // +0xc44 Hostile / Friendly / Neutral / PlayerShip /
                                        //        MissionWaypoints
    CWinControl* m_MineableFilter;         // +0xc58 "NavMapmineableFilter"
    CWinControl* m_AllFilter;              // +0xc5c "NavMapAllFilter"
    CWinControl* m_HostileFilter;          // +0xc60 "NavMapHostileFilter"
    CWinControl* m_FriendlyFilter;         // +0xc64 "NavMapFriendlyFilter"
    unsigned char m_ItemClamped;         // +0xc68 ctor 0; FUN_00496600's scratch: the last
                                        //        Kind 2 item was clamped to the map edge
    float m_NoBestPathTimer;              // +0xc6c ctor 0; Update: m_NoBestPathText stays 8 s
    float m_GroupPollTimer;               // +0xc70 ctor 0; Update: group positions every 30 s
    int m_TradeLaneFrame;                 // +0xc74 ctor 0; FUN_004992b0: the m_TradeLaneShapes
                                        //        frame, 0..15
    float m_TradeLaneFrameTimer;          // +0xc78 ctor 0; FUN_004992b0 steps the frame each
                                        //        1/15 s (DAT_005d3d30)
    int m_LastWaypointCount;              // +0xc7c ctor -1; FUN_00496e50's last
                                        //        GetPlayerWaypointCountRetail
    CSpaceCamera m_Camera;                // +0xc80 FUN_0040f150 (0xc0 bytes)
    // +0xd40..+0xd68 -- FUN_00498bd0's trade lane mesh (8 vertices / 12 indices a segment,
    // FVF 0x142 {pos, diffuse, uv}, 0x18 bytes a vertex) and the view it was built for;
    // FUN_004992b0 draws it through g_NavMapBufferHandles[2].
    NavMapTexVertex* m_TradeLaneVertices; // +0xd40 operator new(0x6000)
    unsigned short* m_TradeLaneIndices;   // +0xd44 operator new(0x1800)
    int m_TradeLaneVertexCount;           // +0xd48 ctor 0
    int m_TradeLaneIndexCount;            // +0xd4c ctor 0
    unsigned m_TradeLaneVBOffset;         // +0xd50 CopyVertices' out offset (FUN_004992b0)
    Vector m_TradeLaneCachePan;         // +0xd54 ctor zero; m_PanOffset when built
    float m_TradeLaneCacheZoom;           // +0xd60 ctor -1.0f; m_ZoomScale when built
    unsigned m_TradeLaneCacheSystem;      // +0xd64 ctor 0; the system's id when built
    int m_TradeLaneCacheSegments;         // +0xd68 ctor 0; m_LaneSegments' count when built
    // +0xd6c..+0xedc -- FUN_0049b600's terrain patches (33 vertices / 96 indices a zone, FVF
    // 0x142, 0x18 bytes a vertex), grouped into patches by terrain shape; FUN_0049c260 draws
    // them through g_NavMapBufferHandles[0].
    NavMapTexVertex* m_TerrainVertices;  // +0xd6c operator new(0x9000)
    unsigned short* m_TerrainIndices;     // +0xd70 operator new(0x2400)
    int m_TerrainVertexCount;             // +0xd74 ctor 0
    int m_TerrainMinIndex[16];            // +0xd78 a patch's first vertex
    int m_TerrainNumVertices[16];         // +0xdb8 its vertex count
    int m_TerrainStartIndex[16];          // +0xdf8 its first index
    int m_TerrainPatchIndexCount[16];     // +0xe38 its index count
    int m_TerrainPatchShape[16];          // +0xe78 its m_TerrainShapes index
    int m_TerrainPatchCount;              // +0xeb8
    int m_TerrainIndexCount;              // +0xebc ctor 0
    float m_TerrainRecheckTimer;          // +0xec0 ctor / FUN_004a0670 1.0f (DAT_005d2ecc)
    int m_TerrainZoneCount;               // +0xec4 ctor / FUN_004a0670 0; visited terrain zones
                                        //        counted at the last recheck
    unsigned m_TerrainVBOffset;           // +0xec8 CopyVertices' out offset (FUN_0049c260)
    float m_TerrainCachePan[3];           // +0xecc ctor zero
    float m_TerrainCacheZoom;             // +0xed8 ctor -1.0f
    unsigned m_TerrainCacheSystem;        // +0xedc ctor 0
    // +0xee0..+0xf14 -- FUN_0049c740's zone shading (up to 6000 vertices, FVF 0x42 {pos,
    // diffuse}, 0x10 bytes a vertex) and the view / filter it was built for; FUN_0049dcc0
    // draws it through g_NavMapBufferHandles[1].
    NavMapColorVertex* m_ShadeVertices;  // +0xee0 operator new(0x17700)
    unsigned short* m_ShadeIndices;       // +0xee4 operator new(0x8ca0)
    int m_ShadeVertexCount;               // +0xee8 ctor 0
    int m_ShadeIndexCount;                // +0xeec ctor 0
    float m_ShadeCachePan[3];             // +0xef0 ctor zero
    float m_ShadeCacheZoom;               // +0xefc ctor -1.0f
    unsigned m_ShadeCacheSystem;          // +0xf00 ctor 0
    int m_ShadeCacheZoneFilter;           // +0xf04 ctor -1; g_NavMapZoneFilter when built
    int m_ShadeCacheFilterMode;           // +0xf08 ctor -1; g_NavMapFilterMode when built
    float m_ShadeRecheckTimer;            // +0xf0c ctor / FUN_004a0580 1.0f (DAT_005d2ed0)
    int m_ShadeZoneCount;                 // +0xf10 ctor 0; qualifying zones at the last recheck
    unsigned m_ShadeVBOffset;             // +0xf14 CopyVertices' out offset (FUN_0049dcc0)
    CWinControl* m_MissionBriefingText;    // +0xf18 "m_MissionBriefingText" (briefing only)
    CWinControl* m_ContinueButton;         // +0xf1c "NavMapContinueButton" (briefing only)
    CWinControl* m_ContinueText;           // +0xf20 "NavMapContinueText" (briefing only)
    unsigned char m_Briefing;            // +0xf24 Create: FUN_0043d570
    unsigned m_SkipSystemIDs[4];          // +0xf28 St02 / St03 / St03b / St02c
    CRichTextWin* m_InfoCard;              // +0xf38 "NavMapInfoCard"
    CWinControl* m_CloseInfocardButton;    // +0xf3c "NavMapCloseInfocardButton"
    CWinControl* m_CloseInfocardText;      // +0xf40 "NavMapCloseInfocardText"
    int m_FilterModeBeforeInfoCard;       // +0xf44 ctor 0; the filter mode ShowInfoCard saves
                                        //        before the info card (mode 6) opens
    float m_SystemScale;                  // +0xf48 ctor / universe view 1.0f; the navMapScale
    CWinControl* m_BaseTexts[15];          // +0xf4c "NavMapBaseText%d"
    CWinControl* m_BaseSystemTexts[15];    // +0xf88 "NavMapBaseSystemText%d"
    CUIScroll* m_BaseListScroll;           // +0xfc4 "NavMapBaseListScroll"
    CWinControl* m_BaseTitleText;          // +0xfc8 "NavMapBaseTitleText"
    CWinControl* m_SystemTitleText;        // +0xfcc "NavMapSystemTitleText"
    unsigned char m_BaseListByBase;      // +0xfd0 ctor 1; FUN_004a2760's order (1 by base name,
                                        //        0 by system then base) -- Draw colours the
                                        //        sorted column's title
    // +0xfd4 -- retail VC6 vector of 0x18-byte NavMapBaseEntry (erase FUN_004a2fd0, insert
    // FUN_004a3680), filled by FUN_004a2370.
    std::vector<NavMapBaseEntry> m_BaseEntries;
    // +0xfe4 / +0xff4 -- retail VC6 vectors of 8-byte wide strings ({wchar_t*, capacity},
    // element dtor FUN_004a3f50, copy FUN_004a3ec0, erase FUN_004a3240, insert FUN_004a3360):
    // the base names and the system names FUN_004a2370 collects, indexed by an entry's
    // baseIndex / systemIndex.
    std::vector<std::wstring> m_BaseNames;
    std::vector<std::wstring> m_SystemNames;
    unsigned char m_BaseListBuilt;       // +0x1004 ctor 0; FUN_004a2370's latch
    int m_BaseListFirstRow;               // +0x1008 ctor 0; the scroll bar's row (0x3e)

private:
    // Update's phases (LAB_00494920 runs them inline; NNNavMapUpdate.cpp).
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
    // The system name, faction and grid labels tinted with the palette colour at Alpha.
    void TintTexts(unsigned char alpha, uintptr_t flag);

    CNNNavMap(CNNNavMap const&) = delete;
    CNNNavMap& operator=(CNNNavMap const&) = delete;
};

// --- NavMap.cpp globals (retail .bss/.data) ---
extern int g_NavMapFilterMode;              // DAT_006720a0 -- 0..7 (the FUN_004a0220 modes)
extern int g_NavMapZoneFilter;              // DAT_006720a4 -- 0 all / 1 hostile / 2 friendly
extern unsigned char g_NavMapNoBestPath;   // DAT_006720a8 -- ctor 0; IClient slot 93
                                            // stores the best-path answer's byte;
                                            // Update shows m_NoBestPathText 8 s and clears it
extern unsigned g_NavMapRequestedSystem;    // DAT_006720c4 -- the system InitialShow opens
extern Vector g_NavMapRequestedPos;       // DAT_00672084..8c -- FUN_004a2aa0's focus point
extern unsigned char g_NavMapRequestedPosFlag; // DAT_006720c8 -- set with it; Update consumes it
extern float g_NavMapScreenRectOffset[3];      // DAT_0067203c..44 -- LAB_00494900 {0.005, 0.048,
                                            // 0}; Update reads [0] / [1]. TODO: meaning
extern unsigned char g_NavMapRouteChanged; // DAT_006720c9 -- FUN_004bcbf0 1, RefreshObjectives 0
extern unsigned char g_NavMapShowLabels;   // DAT_00611c5c -- .data 1; m_LabelButton's toggle
// DAT_0067209c -- the CI3DMathEngine every NavMap.cpp function acquires on first use
// (FUN_005b73e0).
extern CI3DMathEngine* g_NavMapMath;

// Not a retail function: the sequence NavMap.cpp inlines wherever it rescales a mesh instance
// (the tool buttons * 1.7, the waypoint markers * 0.6) -- copy the instance transform, scale
// its rotation through CI3DMathEngine::Scale, write it back.
void NavMapScaleMeshRotation(CMeshHolder* holder, float factor);

// FUN_0048d780 (cdecl) -- FUN_00491e10 without the cache, the system looked up by id. Returns
// Out.
Vector* NavMapBasePosition(Vector* out, unsigned baseID, unsigned systemID);

// FUN_004a1b50 (cdecl) -- the smallest zone of System's zone tree (ISystem slot 7, a 0.1 query
// sphere at Pos) that holds Pos in its XZ plane (IZone slot 0x38): with bNamed only zones with
// an ids_name, with bInfo only ones with an ids_info; unless bShowAll, only visited ones (the
// visit map | the zone's own visit byte, bit 0; with bInfo also bit 3). Null when none.
// Callers: CNNNavMap::Update, MouseEvent.
Universe::IZone const* NavMapZoneAt(Universe::ISystem const* system, Vector const* pos,
                                    unsigned char named, unsigned char info,
                                    unsigned char showAll);

// FUN_004a2a80 (cdecl) -- with a pending g_NavMapRequestedSystem, post command 0x63
// (FUN_005763b0). Tail-called by NN_MainButton's update.
void NavMapPostPendingOpen();

// One group member's map position (0x18 bytes), IClient slot 96 REQUEST_GROUP_POSITIONS.
struct NavMapGroupMember
{
    Vector Pos;      // +0x00 the record's own, or the docked base's (FUN_0048d780)
    unsigned BaseID;   // +0x0c the base it is docked at (0 in space)
    unsigned SystemID; // +0x10
    int RepID;         // +0x14 its reputation id (Reputation::Vibe::GetName)
};
static_assert(sizeof(NavMapGroupMember) == 0x18, "server record size");

// DAT_00672048 -- the group members' positions (VC6 vector: allocator byte, first +0x04,
// last +0x08, end +0x0c; static init LAB_0048d730, atexit LAB_0048d760 frees it).
extern std::vector<NavMapGroupMember> g_NavMapGroupPositions;

// FUN_0048d8a0 (cdecl) -- replace g_NavMapGroupPositions from the server's list: {int Count,
// Count x NavMapGroupMember}. A docked member's position is its base's; a member whose position
// lies within 128 of the origin on all three axes is dropped. Retail never advances its source
// pointer and stores the FIRST record Count times; the port stores each record, at most as many
// as Size holds. Called by IClient slot 96 (LAB_0053c410), which in retail does not pass Size on.
void NavMapSetGroupPositions(void const* data, unsigned int size);

// FUN_004a2aa0 (cdecl) -- find Id and make it the nav map's pending focus. bZone: a zone of any
// system with that id (g_NavMapRequestedPos = its position). Otherwise a system with that id
// (system only), else a system [Object] whose nickname hashes to Id (its position). A hit sets
// g_NavMapRequestedSystem (and, with a position, g_NavMapRequestedPos /
// g_NavMapRequestedPosFlag). Callers: 0x00455225 (unidentified), CNNCommodityByBase.
void NavMapRequestFocus(unsigned id, unsigned char zone);
