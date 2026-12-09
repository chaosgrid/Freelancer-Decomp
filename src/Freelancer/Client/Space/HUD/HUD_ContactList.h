// CHUD_ContactList / [ContactList]: the contact list the target panel swaps in
// (TARGET_PANEL_CONTACT_LIST) and the formation list (TARGET_PANEL_FORMATION): up to eight rows
// of icon / range / name, a scroll bar and five filter buttons (important, ships, solars, loot,
// all).
//
// Retail: freelancer.exe, Client\Space\HUD_ContactList.cpp.

#pragma once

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

// "Rebuild the contact list on the next Draw()". Raised by BestPathObjectivesChanged(),
// cleared by the constructor and by Draw() when it consumes it.
extern unsigned char g_HUDContactListRefreshRequested;

// HUDContactEntry::Kind, the row's icon and tooltip: named after the icon mesh of each index
// (g_ContactIconPaths).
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

// CHUD_ContactList::m_FilterMode, one per filter button.
enum ContactFilter : int
{
    CONTACT_FILTER_IMPORTANT = 0,  // "ImportantFilterButton"
    CONTACT_FILTER_SHIPS = 1,      // "ShipsFilterButton"
    CONTACT_FILTER_SOLARS = 2,     // "SolarFilterButton"
    CONTACT_FILTER_LOOT = 3,       // "LootFilterButton"
    CONTACT_FILTER_ALL = 4,        // "AllFilterButton"
};

// One row source of the list.
struct HUDContactEntry
{
    // The watcher takes obj; the "is the player's target listed" latch depends on the kind,
    // see the .cpp.
    HUDContactEntry(int inKind, IObjRW* obj, float inDistance, unsigned inID, int inIndex);
    // A fresh watcher on the other's target plus a field copy.
    HUDContactEntry(HUDContactEntry const& other);
    // The implicit destructor only releases the watcher.

    // The IObjRW the watcher watches, or null: the object the row stands for.
    IObjRW* Object() const;

    int Kind;                    // ContactKind (icon / tooltip row)
    BaseWatcher Watcher;
    float Distance;              // sort key, the range text
    unsigned ID;                 // the watched object's GetID()
    // Waypoint / best-path index (CONTACT_PLAYER_WAYPOINT / CONTACT_BEST_PATH_WAYPOINT).
    int Index;
    unsigned char WatchListed;  // the object is on the client watch list

private:
    HUDContactEntry& operator=(HUDContactEntry const&) = delete;
};

// retail: HUD_ContactList
class CHUD_ContactList : public CHUDItem, public CWinControl, public CEventHandler
{
public:
    // The reader is not read.
    explicit CHUD_ContactList(INIReader& reader);
    ~CHUD_ContactList() override;

    // Follow the target panel's mode: shown in TARGET_PANEL_CONTACT_LIST and
    // TARGET_PANEL_FORMATION; a mode change swaps the filter buttons for the formation title.
    void Render(CSpaceCamera* camera, float deltaSeconds) override;

    // Build the rows, the filter buttons and the scroll bar; look the icon tiles up.
    bool Create(CWin3D* newParent, void* data) override;
    // CWin3D's child walk unless the mouse pick is blocked.
    void Update() override;
    // Show the window when it should be up, then CWin3D's inactive child walk.
    void UpdateInactive() override;
    // Rebuild every 3 s (or when dirty), then refresh or lay out the visible rows and draw.
    void Draw() override;
    // WIN_NOTIFY_CLICK, WIN_NOTIFY_DOUBLE_CLICK and WIN_NOTIFY_SCROLL_VALUE.
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // USER_NEXT_TARGET / USER_PREV_TARGET: the next / previous contact.
    bool OnEvent(unsigned msgID) override;

    // Select row index of the list.
    void SelectEntry(int index);
    // Rebuild m_Contacts.
    void RebuildContacts();
    // The row kind of an object, -1 for none. `this` is not read.
    int ClassifyContact(CSimple const* object);
    // Push a ship row for ship / its client object gameobj.
    void AddShipEntry(CShip const* ship, CClientGameobj* gameobj);

private:
    ButtonMontageTile* m_Tiles[16];     // per-kind icon tile
    ButtonMontageTile* m_ChatTile;      // "interface\HUD\HUD_chat.3db"
    CNNButtonControl* m_Icons[8];         // "ContactListIcon%d"
    CNNTextControl* m_RangeTexts[8];      // "ContactListRangeText%d"
    CNNTextControl* m_NameTexts[8];       // "ContactListNameText%d"
    CUIScroll* m_Scroll;                  // "ContactListScroll"
    std::list<HUDContactEntry> m_Contacts;
    unsigned m_ScrollPos;                // ctor 0; first visible row
    float m_RebuildTimer;                // ctor 3.0f
    CWinControl* m_ImportantButton;       // "ImportantFilterButton"
    CWinControl* m_ShipsButton;           // "ShipsFilterButton"
    CWinControl* m_SolarButton;           // "SolarFilterButton"
    CWinControl* m_LootButton;            // "LootFilterButton"
    CWinControl* m_AllButton;             // "AllFilterButton"
    int m_FilterMode;                    // ContactFilter
    unsigned char m_Dirty;              // rebuild on the next Draw()
    CEquip* m_Scanner;                   // the player ship's scanner (EQUIP_TYPE_SCANNER)
    int m_LastPanelMode;                 // ctor -1; the target panel's last mode
    CWinControl* m_FormationTitle;        // "FormationTitle"
    IFont* m_HUDSmallFont;               // "HudSmall"
    IFont* m_PlayerNameFont;             // "PlayerName"
    // A row's own label (the client object's FontString), swapped into the name text around
    // the draw; zeroed at the top of every Draw().
    FontString* m_RowLabels[8];
    float m_NameRefreshTimer;            // ctor 0; > 30 s re-words the names

private:
    // RebuildContacts()' phases.
    void AddFormationContacts(CShip const* playerShip);
    void AddShipContacts(IObjRW* player, Vector const& playerPos, float rangeSq, unsigned excludeID);
    void AddLootContacts(Vector const& playerPos, bool limited, float rangeLimit, unsigned excludeID);
    void AddSolarContacts(Vector const& playerPos, bool limited, float rangeLimit, unsigned excludeID);
    void AddWaypointContacts();
    void AddWatchListContacts(unsigned excludeID);
    // Draw()'s rows.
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
