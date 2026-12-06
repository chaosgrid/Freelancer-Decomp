// HUD_ContactList / [ContactList]: the contact list the target panel swaps in (HUD_Target mode
// 0) and the formation list (mode 2): up to eight rows of icon / range / name, a scroll bar and
// five filter buttons (important, ships, solars, loot, all).
//
// Retail: freelancer.exe, Client\Space\HUD_ContactList.cpp.

#pragma once

// RTTI HUD_ContactList : HUDItem @0, WinControl @0x38 (IDataViewOwner @0xb4), Event::Handler
// @0x364. Size 0x478 (operator new at 0x004d46b6).
// vftables:
//   HUDItem face 0x005d7a5c (11 slots) -- overrides 0 FUN_004cf5b0 (scalar deleting dtor around
//     FUN_004cf5d0) and 6 FUN_004d0170 Render.
//   WinControl face 0x005d79a4 (45 slots) -- overrides 0 LAB_004d4aa0 (thunk, ECX -= 0x38, into
//     FUN_004cf5b0), 9 FUN_004cf6a0 Create, 11 LAB_004d3db0 Update, 12 LAB_004d3dd0
//     UpdateInactive, 13 LAB_004d24b0 Draw, 42 LAB_004cfdf0 SetProperty; every other slot is
//     WinControl's 0x005e5e44 entry.
//   Handler 0x005d798c -- LAB_004d3e30 OnEvent.
//
// Factory: the static HUDFACTORY<HUD_ContactList> DAT_00674910 ("ContactList"; XC entry
// LAB_004cefe0 runs the ctor FUN_004d4630 and registers LAB_004cf000 with atexit ->
// FUN_004cf010, the unlink), vftable whose Create FUN_004d46a0 is operator new(0x478) +
// FUN_004cf390.

#include "Interface/EventHandler.h"
#include "HUD.h"
#include "Interface/WinControl.h"

#include <list>
#include <stdint.h>

class CEquip;
struct CShip;
struct CSimple;
class CClientGameobj;
class INIReader;
class IFont;
class CNNButtonControl;
class CNNTextControl;
class CUIScroll;
struct ButtonMontageTile;
struct FontString;
struct IObjRW;

// DAT_0067494c -- "rebuild the contact list on the next Draw". Raised by
// BestPathObjectivesChanged (FUN_004bcbf0), cleared by the ctor and by Draw when it consumes it.
extern unsigned char g_HUDContactListRefreshRequested;

// HUDContactEntry::Kind, the row's icon and tooltip: named after the icon mesh of each index
// (DAT_00612438, g_ContactIconPaths).
enum ContactKind : int
{
    CONTACT_SHIP = 0,
    CONTACT_PLANET = 1,
    CONTACT_STATION = 2,
    CONTACT_BEST_PATH_WAYPOINT = 3,
    CONTACT_PLAYER_WAYPOINT = 4,
    CONTACT_BATTLESHIP = 5,
    CONTACT_JUMP_GATE = 6,
    CONTACT_TRADE_LANE = 7,
    CONTACT_FREIGHTER = 8,
    CONTACT_TRANSPORT = 9,
    CONTACT_NOMAD = 0xa,
    CONTACT_LOOT = 0xb,
    CONTACT_WEAPON_PLATFORM = 0xc,
    CONTACT_LOOTABLE_DEPOT = 0xd,
    CONTACT_OTHER_PLAYER = 0xe,
    CONTACT_GROUP_MEMBER = 0xf,  // another player in the player's group
};

// HUD_ContactList::m_FilterMode, one per filter button.
enum ContactFilter : int
{
    CONTACT_FILTER_IMPORTANT = 0,  // "ImportantFilterButton"
    CONTACT_FILTER_SHIPS = 1,      // "ShipsFilterButton"
    CONTACT_FILTER_SOLARS = 2,     // "SolarFilterButton"
    CONTACT_FILTER_LOOT = 3,       // "LootFilterButton"
    CONTACT_FILTER_ALL = 4,        // "AllFilterButton"
};

// One row source of the list (retail element 0x1c bytes in a VC6 std::list node of 0x24).
struct HUDContactEntry
{
    // FUN_004cf030 -- the watcher takes Obj; the "is the player's target listed" latch
    // (DAT_006748fc) depends on the kind, see the .cpp.
    HUDContactEntry(int inKind, IObjRW* obj, float inDistance, unsigned inID, int inIndex);
    // FUN_004d49b0 (list node copy-construct; also inlined at 0x004d2267 / 0x004d23ec): a fresh
    // watcher on the other's target (FUN_004d4a40) plus a field copy.
    HUDContactEntry(HUDContactEntry const& other);
    // Implicit dtor = FUN_004d0470, the watcher's release (~BaseWatcher) only.

    // Watcher.target() - 8, or null: the IObjRW the row stands for.
    IObjRW* Object() const;

    int m_Kind;                    // +0x00 ContactKind (icon / tooltip row)
    BaseWatcher m_Watcher;         // +0x04
    float m_Distance;              // +0x0c sort key, the range text
    unsigned m_ID;                 // +0x10 the watched object's get_id
    int m_Index;                   // +0x14 waypoint / best-path index (kinds 4 / 3)
    unsigned char m_WatchListed;  // +0x18 the object is on the client watch list

private:
    HUDContactEntry& operator=(HUDContactEntry const&) = delete;
};

// retail: HUD_ContactList
class CHUD_ContactList : public CHUDItem, public CWinControl, public CEventHandler
{
public:
    // FUN_004cf390 (thiscall, RET 4) -- the reader is not read.
    explicit CHUD_ContactList(INIReader& reader);
    // FUN_004cf5d0 (scalar deleting FUN_004cf5b0; WinControl-face thunk LAB_004d4aa0)
    ~CHUD_ContactList() override;

    // HUDItem slot 6 FUN_004d0170 (RET 8) -- follow the target panel's mode: shown in modes 0
    // and 2; a mode change swaps the filter buttons for the formation title.
    void Render(CSpaceCamera* camera, float deltaSeconds) override;

    // WinControl slot 9 FUN_004cf6a0 (RET 8) -- build the rows, the filter buttons and the scroll
    // bar; look the icon tiles up.
    bool Create(CWin3D* newParent, void* data) override;
    // WinControl slot 11 LAB_004d3db0 -- Win3D's child walk unless the mouse pick is blocked.
    void Update() override;
    // WinControl slot 12 LAB_004d3dd0 -- show the window when it should be up, then Win3D's
    // inactive child walk.
    void UpdateInactive() override;
    // WinControl slot 13 LAB_004d24b0 -- rebuild every 3 s (or when dirty), then refresh or lay
    // out the visible rows and draw.
    void Draw() override;
    // WinControl slot 42 LAB_004cfdf0 (RET 0xc) -- 0x26 click, 0x27 double click, 0x3e scroll.
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // Event::Handler slot 0 LAB_004d3e30 (RET 4) -- 0x1d next / 0x1e previous contact.
    bool OnEvent(unsigned msgID) override;

    // FUN_004cffa0 (thiscall on the HUDItem face, RET 4) -- select row Index of the list.
    void SelectEntry(int index);
    // FUN_004d0490 (thiscall on the HUDItem face) -- rebuild Contacts.
    void RebuildContacts();
    // FUN_004d3fd0 (`this` is not read) -- the row kind of an object, -1 for none.
    int ClassifyContact(CSimple const* object);
    // FUN_004d0250 (thiscall, RET 8) -- push a ship row for Ship / its client object Gameobj.
    void AddShipEntry(CShip const* ship, CClientGameobj* gameobj);

private:
    ButtonMontageTile* m_Tiles[16];     // +0x368 (WinControl +0x330) per-kind icon tile
    ButtonMontageTile* m_ChatTile;      // +0x3a8 (+0x370) "interface\HUD\HUD_chat.3db"
    CNNButtonControl* m_Icons[8];         // +0x3ac (+0x374) "ContactListIcon%d"
    CNNTextControl* m_RangeTexts[8];      // +0x3cc (+0x394) "ContactListRangeText%d"
    CNNTextControl* m_NameTexts[8];       // +0x3ec (+0x3b4) "ContactListNameText%d"
    CUIScroll* m_Scroll;                  // +0x40c (+0x3d4) "ContactListScroll"
    // +0x410 (+0x3d8) -- retail VC6 std::list<entry> (allocator byte, head +0x414, size
    // +0x418, 0xc bytes). The port's std::list has another size, so the offsets below are the
    // retail ones, not this build's.
    std::list<HUDContactEntry> m_Contacts;
    unsigned m_ScrollPos;                // +0x41c (+0x3e4) ctor 0; first visible row
    float m_RebuildTimer;                // +0x420 (+0x3e8) ctor 3.0f
    CWinControl* m_ImportantButton;       // +0x424 (+0x3ec) "ImportantFilterButton"
    CWinControl* m_ShipsButton;           // +0x428 (+0x3f0) "ShipsFilterButton"
    CWinControl* m_SolarButton;           // +0x42c (+0x3f4) "SolarFilterButton"
    CWinControl* m_LootButton;            // +0x430 (+0x3f8) "LootFilterButton"
    CWinControl* m_AllButton;             // +0x434 (+0x3fc) "AllFilterButton"
    int m_FilterMode;                    // +0x438 (+0x400) ContactFilter
    unsigned char m_Dirty;              // +0x43c (+0x404) rebuild on the next Draw
    CEquip* m_Scanner;                   // +0x440 (+0x408) the player ship's scanner (type 0x80000)
    int m_LastPanelMode;                 // +0x444 (+0x40c) ctor -1; the target panel's last mode
    CWinControl* m_FormationTitle;        // +0x448 (+0x410) "m_FormationTitle"
    IFont* m_HUDSmallFont;               // +0x44c (+0x414) "HudSmall"
    IFont* m_PlayerNameFont;             // +0x450 (+0x418) "PlayerName"
    // +0x454 (+0x41c) -- a row's own label (the client object's Font::String +0x48), swapped
    // into the name text around the draw; zeroed at the top of every Draw.
    FontString* m_RowLabels[8];
    float m_NameRefreshTimer;            // +0x474 (+0x43c) ctor 0; > 30 s re-words the names

private:
    // RebuildContacts' phases (FUN_004d0490 runs them inline).
    void AddFormationContacts(CShip const* playerShip);
    void AddShipContacts(IObjRW* player, Vector const& playerPos, float rangeSq, unsigned excludeID);
    void AddLootContacts(Vector const& playerPos, bool limited, float rangeLimit, unsigned excludeID);
    void AddSolarContacts(Vector const& playerPos, bool limited, float rangeLimit, unsigned excludeID);
    void AddWaypointContacts();
    void AddWatchListContacts(unsigned excludeID);
    // Draw's rows (LAB_004d24b0 runs them inline).
    bool RefreshRow(int row, HUDContactEntry& entry, IObjRW* player, unsigned playerTargetID);
    bool LayOutRow(int row, HUDContactEntry& entry, IObjRW* player, unsigned playerTargetID,
                   bool refreshNames);
    void SetRowRange(int row, HUDContactEntry const& entry);
    bool SetRowName(int row, HUDContactEntry const& entry, IObjRW* obj, IObjRW* player, bool refreshNames,
                    wchar_t* name);

    // Every row with a label lends it to its name text; called again, the texts get their own back.
    void SwapRowLabels();

    CHUD_ContactList(CHUD_ContactList const&) = delete;
    CHUD_ContactList& operator=(CHUD_ContactList const&) = delete;
};
