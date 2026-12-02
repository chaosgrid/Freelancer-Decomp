// The contact list element: rows of icon, range and name for the scanner's objects, with scroll
// bar, filter buttons and the formation list mode.
//
// The class is declared in hud_contact_list.h.
//
// Retail: freelancer.exe, Client\Space\HUD_ContactList.cpp.

#include "Space/HUD/hud_contact_list.h"

#include "NeuroNet/Missions/best_path.h"               // BestPath* (FUN_004c4fb0 / 004c4ff0 / 004c5110 / 004c52d0)
#include "Core/player_state.h"  // GetPlayerStarSystemIDRetail (FUN_004c4830), character name
#include "Space/client_gameobj.h"          // CClientGameobj, GameobjWatchList (DAT_0066d33c)
#include "Common/Graphics/client_mesh_load.h"        // Win3DModelCachePreload (FUN_0059e980)
#include "Space/client_objdb.h"            // ClientObjDb_* (FUN_00540fc0 / 00540a00 / 005416c0 ...)
#include "Common/Fonts/font_imp.h"                // FindMenuFontImp (FUN_004177b0)
#include "Common/Fonts/font_string.h"             // FontString::SetFont / SetScale / SetText
#include "Core/game_options.h"            // GetGameOption (FUN_005792b0)
#include "Core/globals.h"                 // GetClientFrameTimeCapped, ShouldSkipLocalServerTick
#include "Core/widescreen.h"   // port-only (widescreen)
#include "Space/HUD/hud_comm.h"                // HUDCommIsWatchedObjectID (FUN_004cc880)
#include "Interface/event_handler.h"    // SpaceCommand, SpaceSendCommand (FUN_0054bcb0)
#include "Space/HUD/hud_status_core.h"         // g_HUDTargetPanel (DAT_00674b04)
#include "Space/HUD/hud_target.h"              // CHUDTarget, HUDReputationColor, HUDIsUnvisitedSolar ...
#include "Space/HUD/hud_waypoint.h"            // GetHUDWaypoint (DAT_00674bc8), HudWaypointSelect*
#include "Common/Fonts/ids_strings.h"             // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Common/mouse.h"           // cursor flag / position (FUN_0041dd90, DAT_00616840)
#include "Interface/ui_sounds.h"            // PlayOrRewindUISoundSlot (FUN_005645c0)
#include "Space/player_group.h"         // RetailU32QueueSize / At (FUN_004c5890 / 004c58b0)
#include "Common/misc_util.h"               // FmtStrSprintf (FUN_0041c970)
#include "NeuroNet/Controls/nn_button_control.h"       // CNNButtonControl::MontageTile (+0x338)
#include "NeuroNet/Controls/nn_montage_draw.h"         // FindButtonMontageTile (FUN_0055a360)
#include "NeuroNet/Controls/nn_text_control.h"         // CNNTextControl (+0x334 Font::String)
#include "NeuroNet/Controls/nn_ui_pulse.h"             // NNUIPulseBlendFromARGB (FUN_00561f20), palette
#include "Space/player_behavior.h"         // GetPlayerObjRW (FUN_0054baf0)
#include "Space/player_spawn.h"            // player waypoints (FUN_004c4690 / 004c46a0)
#include "Space/Cameras/space_camera.h"            // CSpaceCamera
#include "Space/space_letterbox.h"         // IsLetterboxVisible (FUN_0041a3e0)
#include "Interface/UIPage/ui_scroll.h"
#include "Interface/win3d.h"                   // Win3DGetCamera, Win3DTransformByMatrix
#include "x86math.h"                 // Vector, Matrix, CI3DMathEngine

#include "common_archetype.h"
#include "common_cequip.h"
#include "common_cobject.h"
#include "common_csys.h"             // Acquire3DMathEngine (FUN_005b73e0)
#include "common_iface.h"
#include "common_misc.h"             // Geometry::Sphere, SUBOBJ_ID_NONE
#include "common_reputation.h"
#include "common_text.h"             // FmtStr
#include "common_universe.h"         // Universe::get_system, SpatialFill

#include "dacom.h"                   // FDUMP
#include "string_ids.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <wchar.h>

unsigned char g_HUDContactListRefreshRequested = 0;

namespace
{
    // DAT_006748fc -- set while building the list once an entry for the player's target
    // (DAT_00674900) has been pushed; RebuildContacts adds the target itself when it is not.
    unsigned char g_ContactTargetListed = 0;
    // DAT_00674900 -- the CSimple id of the player ship's target, 0 without one.
    unsigned g_ContactTargetID = 0;
    // DAT_00674904 / 08 / 0c -- the player's position at the start of the rebuild.
    Vector g_ContactPlayerPos = {0.0f, 0.0f, 0.0f};
    // DAT_00674948 -- the 3DMathEngine the relayout's cursor ray uses, FUN_005b73e0 on first use.
    CI3DMathEngine* g_ContactListMath = nullptr;
    // .data DAT_006124b8 (initial 0xffffffff) -- the scroll position the rows were last laid out
    // for. Only Draw uses it.
    int g_ContactListLastScroll = -1;

    // .data DAT_00612438 -- the icon mesh of each row kind (kinds 3 and 4 share one string).
    char const* const g_ContactIconPaths[16] = {
        "interface\\HUD\\HUD_contactship.3db",          // 0  ship
        "interface\\HUD\\HUD_contactplanet.3db",        // 1  planet
        "interface\\HUD\\HUD_contactstation.3db",       // 2  station
        "interface\\HUD\\HUD_contactwaypoint.3db",      // 3  best-path waypoint
        "interface\\HUD\\HUD_contactwaypoint.3db",      // 4  player waypoint
        "interface\\HUD\\HUD_contactbattleship.3db",    // 5
        "interface\\HUD\\HUD_contactjumpgate.3db",      // 6
        "interface\\HUD\\HUD_contacttradelane.3db",     // 7
        "interface\\HUD\\HUD_contactfrieghter.3db",     // 8
        "interface\\HUD\\HUD_contacttransport.3db",     // 9
        "interface\\HUD\\HUD_contactnomad.3db",         // 10
        "interface\\HUD\\HUD_contactloot.3db",          // 11
        "interface\\HUD\\HUD_contactweaponplat.3db",    // 12
        "interface\\HUD\\HUD_contactlootabledepot.3db", // 13
        "interface\\HUD\\HUD_contactotherplayers.3db",  // 14 another player
        "interface\\HUD\\HUD_contactgroup.3db",         // 15 a player of the own group
    };
    // .rdata 0x005d7a70 -- the icon of a row whose object is on the comm list.
    char const* const g_ContactChatIconPath = "interface\\HUD\\HUD_chat.3db";
    // .data DAT_00612478 -- the icon tooltip ids of each row kind.
    unsigned const g_ContactTooltipIDs[16] = {
        0x44a, 0x44b, 0x44c, 0x44d, 0x44e, 0x46e, 0x46f, 0x4fa,
        0x502, 0x503, 0x504, 0x520, 0x56c, 0x56d, 0x60e, 0x60f,
    };

    // Constants (addresses of the retail copies).
    float const DEFAULT_RADAR_RANGE = 2500.0f;       // .data 0x00612434 (0x451c4000)
    float const UNLIMITED_RANGE = 1.0e30f;          // 0x7149f2ca stored inline (0x004d05f4)
    float const SPATIAL_QUERY_RADIUS = 14000.0f;     // 0x465ac000 stored inline (0x004d1749)
    float const NEAR_RANGE_SQ = 196000000.0f;        // DAT_005d7968 = 14000^2
    float const REBUILD_SECONDS = 3.0f;             // DAT_005d7964
    float const NAME_REFRESH_SECONDS = 30.0f;        // DAT_005d3e40
    float const LABEL_WIDTH_SCALE = 125.0f;          // .data DAT_00612430
    float const LABEL_WIDTH_FACTOR = 0.00125f;       // DAT_005c8d30
    float const LABEL_SCALE = 0.16f;                // DAT_005d795c
    double const GROUP_NAME_DROP = 0.004;            // DAT_005d7bf0 (double)
    float const ROW_STEP = 0.018f;                  // DAT_005d3ee8
    float const ROW_TOP = -0.00199999847f;          // DAT_005d7bc4 (0xbb031268)
    float const RANGE_ROW_OFFSET = 0.0075f;          // DAT_005d7bc0
    float const NAME_ROW_OFFSET = 0.015f;            // DAT_005d1f04
    float const ICON_ROW_TOP = 0.00100000016f;       // DAT_005d7b90 (0x3a831270)

    // Watchable is IObjRW's third base, at +8 (retail spells `obj ? obj + 8 : 0` out).
    CWatchable const* WatchableOf(IObjRW* obj)
    {
        if (obj == nullptr)
        {
            return nullptr;
        }
        return reinterpret_cast<CWatchable const*>(reinterpret_cast<unsigned char const*>(obj) + 8);
    }

    // The chain retail inlines on the player object: IObjRW + 0xc (the IObjInspectImpl CBase),
    // then CBase::Object (+4). Null for a null object.
    CObject* InlineCObjectOf(IObjRW* rw)
    {
        if (rw == nullptr)
        {
            return nullptr;
        }
        IObjInspectImpl* const impl = static_cast<IObjInspectImpl*>(rw);
        CBase* const base = impl;
        return base->m_Object;
    }

    // (class & 0x503) == 0x503, else null.
    CShip const* AsShip(CObject const* object)
    {
        if (object == nullptr || !IsObjectClass(object, CObject::CLASS_SHIP))
        {
            return nullptr;
        }
        return static_cast<CShip const*>(object);
    }

    // (class & 3) == 3, else null.
    CSimple const* AsSimple(CObject const* object)
    {
        if (object == nullptr || !IsObjectClass(object, CObject::CLASS_SIMPLE))
        {
            return nullptr;
        }
        return static_cast<CSimple const*>(object);
    }

    // A CEqObj (0x103) whose archetype (+0x88) has the nomad byte (+0x80) set.
    bool IsNomadEqObj(CObject const* object)
    {
        if (!IsObjectClass(object, CObject::CLASS_EQ_OBJ))
        {
            return false;
        }
        Archetype::CEqObjArchetype const* const arch = static_cast<Archetype::CEqObjArchetype const*>(object->m_Archetype);
        return arch != nullptr && arch->m_Nomad;
    }

    // CShip::GroupId (+0x1b4), the player group id. Retail reads it with no test of the ship
    // pointer: a null ship faults on [0 + 0x1b4], as it does here.
    unsigned ShipGroupID(CObject const* ship)
    {
        return static_cast<CShip const*>(ship)->m_GroupID;
    }

    // The player ship through the inline chain: a non-ship gives null, which the caller then
    // reads +0x1b4 of.
    CObject const* PlayerShipForGroup(IObjRW* player)
    {
        CObject* const object = InlineCObjectOf(player);
        if (object == nullptr || !IsObjectClass(object, CObject::CLASS_SHIP))
        {
            return nullptr;
        }
        return object;
    }

    // The same-group test every "other player" row makes: kind 0xf when Ship is in a group
    // (+0x1b4 != 0) and the player ship's group is the same, 0xe otherwise.
    int OtherPlayerKind(CObject const* ship)
    {
        unsigned const group = ShipGroupID(ship);
        if (group != 0)
        {
            IObjRW* const player = GetPlayerObjRW(); // FUN_0054baf0
            if (player != nullptr && ShipGroupID(PlayerShipForGroup(player)) == group)
            {
                return CONTACT_GROUP_MEMBER;
            }
        }
        return CONTACT_OTHER_PLAYER;
    }

    bool IsShortNameShown(unsigned shortName)
    {
        return shortName != 0 && shortName != 0xffffffff && shortName != 0x30386 &&
               shortName != 0x303b8;
    }

    // FUN_004347e0 into Buf; a zero result leaves an empty string (retail clears it at each
    // call site).
    void IDsInto(unsigned ids, wchar_t* buf, int chars)
    {
        if (GetIDsStringWWithRawFallback(ids, buf, chars) == 0)
        {
            buf[0] = 0;
        }
    }

    // FUN_004d4120 (cdecl) -- Entry stands for the object TargetId, or for the waypoint the
    // HUD waypoint (DAT_00674bc8) sits on; bByObject also accepts a waypoint whose record names
    // TargetId.
    bool IsEntryTarget(HUDContactEntry const* entry, unsigned targetID, bool byObject)
    {
        if (entry->Object() != nullptr && entry->m_ID == targetID)
        {
            return true;
        }
        if (entry->m_Kind == CONTACT_PLAYER_WAYPOINT)
        {
            int const index = entry->m_Index;
            if (index >= GetPlayerWaypointCountRetail())          // FUN_004c4690, JGE
            {
                return false;
            }
            PlayerWaypointRecord* const record = GetPlayerWaypointRetail(index); // FUN_004c46a0
            if (GetHUDWaypoint()->IsWaypointAt(&record->pos))     // FUN_004f4b90
            {
                return true;
            }
            return byObject && record->objectID != 0 && record->objectID == targetID;
        }
        if (entry->m_Kind != CONTACT_BEST_PATH_WAYPOINT)
            return false;

        int const index = entry->m_Index;
        if (index >= BestPathGetWaypointCount())              // FUN_004c4fb0, JGE
        {
            return false;
        }
        BestPathWaypoint* const waypoint = BestPathGetWaypoint(index); // FUN_004c4ff0
        Vector pos;
        unsigned system = 0;
        if (waypoint->ResolvePosition(&pos, &system) && // FUN_004c52d0
            GetHUDWaypoint()->IsWaypointAt(&pos))
        {
            return true;
        }
        // 0x004d41ee: the object is resolved before bByObject is looked at.
        IObjRW* const object = waypoint->ResolveObject(); // FUN_004c5110
        return byObject && object != nullptr && object->GetID() == targetID;
    }

    // FUN_00540990 (retail Client\...\ObjDB) -- a Gameobj that belongs in the large-solar
    // vector: CObject radius above DAT_00613ec4 = 200 (NaN is false) and get_type bit 7 clear.
    bool IsLargeSolarCandidate(CClientGameobj* gameobj)
    {
        if (!(gameobj->Cobject()->m_Radius > 200.0f))
        {
            return false;
        }
        unsigned type = 0;
        gameobj->GetType(type);
        return (type & OBJ_TRADELANE_RING) == 0;
    }

    // The zeroed command record, id 0x1c "select target", sent through FUN_0054bcb0.
    void SendSelectTarget(unsigned objectID)
    {
        SpaceCommand command = {};
        command.id = USER_SET_TARGET;
        command.objectID = objectID;
        command.subObjectID = SUBOBJ_ID_NONE;
        command.byte26 = 1;
        SpaceSendCommand(&command);
    }

    // The cursor ray Draw builds for the hover test: the cursor pixel (DAT_00616840 / 44) onto
    // the near plane of the Win3D camera DAT_0067dbf8, turned by a copy of its orientation
    // DAT_0067dbfc -- through FUN_00423b90 in the refresh pass, through this TU's lazy
    // 3DMathEngine in the layout pass -- then normalised.
    void ContactCursorRay(Vector* outRay, bool throughEngine)
    {
        CSpaceCamera* const cam = Win3DGetCamera();
        int cursorX = 0;
        int cursorY = 0;
        GetClientSoftwareCursor(&cursorX, &cursorY, nullptr);
        Vector local;
        local.x = (float)(((double)cursorX - cam->m_ScreenCenterX) /
                                     cam->m_XScale * cam->m_ZNear);
        local.y = (float)(((double)cursorY - cam->m_ScreenCenterY) /
                                     cam->m_YScale * cam->m_ZNear);
        local.z = -cam->m_ZNear;
        Matrix orientation;
        orientation = cam->m_World;
        Vector world;
        if (throughEngine)
        {
            if (g_ContactListMath == nullptr)
            {
                g_ContactListMath = Acquire3DMathEngine();   // FUN_005b73e0
            }
            g_ContactListMath->TransformMatrix(world, orientation, local);
        }
        else
        {
            Win3DTransformByMatrix(world, orientation, local); // FUN_00423b90
        }
        double const inv = 1.0 / sqrt((double)world.x * world.x +
                                      (double)world.y * world.y +
                                      (double)world.z * world.z);
        outRay->x = (float)(world.x * inv);
        outRay->y = (float)(world.y * inv);
        outRay->z = (float)(world.z * inv);
    }

    // The label both name paths of the layout pass build: the client object's Font::String
    // (+0x48) flagged, given Font, scaled, Name cut from the end until its measured width is at
    // most surface width * 125 * 0.00125, then set.
    FontString* ApplyRowLabel(CClientGameobj* gameobj, IFont* font, wchar_t* name)
    {
        gameobj->SetFlag3(true);
        FontString* const label = gameobj->GetFontString48();
        label->SetFont(font);
        label->SetScale(LABEL_SCALE, -1.0f);
        IFont* const measure = label->m_FontIface;
        int size[2] = {0, 0};
        measure->MeasureString(size, name, -1);
        // Port-only Hor+: the list is interface, sized by height; its limit follows the width
        // of a 4:3 surface of this height (retail: the surface width).
        float const limit = (float)(
            WidescreenEquivalentSurfaceWidth() * LABEL_WIDTH_SCALE * LABEL_WIDTH_FACTOR);
        // Width is loaded as unsigned (FILD qword {W, 0}); the loop leaves once it is not above
        // the limit or the compare is unordered.
        while ((double)(unsigned)size[0] > limit)
        {
            int const last = (int)wcslen(name) - 1;
            if (last <= 0)
            {
                break;
            }
            name[last] = 0;
            measure->MeasureString(size, name, last);
        }
        label->SetText(name);
        return label;
    }

    // The swap Draw inlines around WinControl::Draw: every row with a label lends it to its name
    // text (FUN_0058a5d0 / FUN_0058a5e0), the second pass puts the text's own Font::String back.
    void SwapRowLabels(CHUD_ContactList* self)
    {
        for (int row = 0; row < 8; ++row)
        {
            FontString* const label = self->m_RowLabels[row];
            if (label == nullptr)
            {
                continue;
            }
            CNNTextControl* const text = self->m_NameTexts[row];
            self->m_RowLabels[row] = text->GetFontString();
            text->m_FontString = label;
        }
    }
}

// -------------------------------------------------------------------------------------------
// HUDContactEntry
// -------------------------------------------------------------------------------------------

HUDContactEntry::HUDContactEntry(int inKind, IObjRW* obj, float inDistance, unsigned inID,
                                   int inIndex)
    : m_Kind(inKind)
    , m_Distance(inDistance)
    , m_ID(inID)
    , m_Index(inIndex)
    , m_WatchListed(0)
{
    // FUN_004cf030. The watcher takes Obj (+8), set_pointer only when it differs.
    m_Watcher.Set(WatchableOf(obj));

    IObjRW* const watched = Object();
    if (watched != nullptr)
    {
        m_ID = watched->GetID();
        if (g_ContactTargetID == m_ID)
        {
            g_ContactTargetListed = 1;
        }
        // Not the player -- distance from the player to the surface of the physical sphere,
        // z / y / x squared in that order, clamped at 0.
        if (watched != GetPlayerObjRW())
        {
            Vector center;
            float const radius = watched->Cobject()->GetPhysicalRadiusR(center);
            double const dx = (double)center.x - g_ContactPlayerPos.x;
            double const dy = (double)center.y - g_ContactPlayerPos.y;
            double const dz = (double)center.z - g_ContactPlayerPos.z;
            m_Distance = (float)(sqrt(dz * dz + dy * dy + dx * dx) - radius);
            if (m_Distance < 0.0f)
            {
                m_Distance = 0.0f;
            }
        }
    }
    else if (m_Kind == CONTACT_PLAYER_WAYPOINT)
    {
        // A player waypoint.
        if (m_Index >= GetPlayerWaypointCountRetail())
        {
            m_Distance = 0.0f;
        }
        else
        {
            PlayerWaypointRecord* const record = GetPlayerWaypointRetail(m_Index);
            double const dx = (double)record->pos.x - g_ContactPlayerPos.x;
            double const dy = (double)record->pos.y - g_ContactPlayerPos.y;
            double const dz = (double)record->pos.z - g_ContactPlayerPos.z;
            m_Distance = (float)sqrt(dz * dz + dy * dy + dx * dx);
            if (record->objectID != 0)
            {
                // On an object -- the distance truncated (ftol) and the object's physical radius
                // taken off.
                CClientGameobj* const gameobj = ClientObjDB_FindObject(record->objectID, 0);
                if (gameobj != nullptr)
                {
                    m_Distance = (float)(int)m_Distance;
                    Vector center;
                    float const radius = gameobj->Cobject()->GetPhysicalRadiusR(center);
                    m_Distance = (float)((double)m_Distance - radius);
                }
            }
        }
        if (g_ContactTargetListed == 0 && IsEntryTarget(this, g_ContactTargetID, true))
        {
            g_ContactTargetListed = 1;
        }
    }
    else if (m_Kind == CONTACT_BEST_PATH_WAYPOINT)
    {
        // A best-path waypoint; the latch first.
        if (g_ContactTargetListed == 0 && IsEntryTarget(this, g_ContactTargetID, true))
        {
            g_ContactTargetListed = 1;
        }
        if (m_Index >= BestPathGetWaypointCount())
        {
            m_Distance = 0.0f;
        }
        else
        {
            BestPathWaypoint* const waypoint = BestPathGetWaypoint(m_Index);
            Vector pos;
            unsigned system = 0;
            // No position, or not in the player's system -- 0, and the final clamp is skipped.
            if (!waypoint->ResolvePosition(&pos, &system))
            {
                m_Distance = 0.0f;
                return;
            }
            if (system != Universe::GetSystem(GetPlayerStarSystemIDRetail())->GetID())
            {
                m_Distance = 0.0f;
                return;
            }
            // Retail stores the differences as floats; z is multiplied by its unrounded self,
            // y and x are squared as floats.
            double const dx = (double)pos.x - g_ContactPlayerPos.x;
            double const dy = (double)pos.y - g_ContactPlayerPos.y;
            double const dz = (double)pos.z - g_ContactPlayerPos.z;
            float const dxF = (float)dx;
            float const dyF = (float)dy;
            float const dzF = (float)dz;
            m_Distance = (float)sqrt(dz * dzF + (double)dyF * dyF +
                                               (double)dxF * dxF);
            IObjRW* const resolved = waypoint->ResolveObject();
            if (resolved != nullptr)
            {
                m_Distance = (float)(int)m_Distance;
                Vector center;
                float const radius = resolved->Cobject()->GetPhysicalRadiusR(center);
                m_Distance = (float)((double)m_Distance - radius);
            }
        }
    }

    // Only an ordered "below zero" is clamped (NaN stays).
    if (m_Distance < 0.0f)
    {
        m_Distance = 0.0f;
    }
}

HUDContactEntry::HUDContactEntry(HUDContactEntry const& other)
    : m_Kind(other.m_Kind)
    , m_Distance(other.m_Distance)
    , m_ID(other.m_ID)
    , m_Index(other.m_Index)
    , m_WatchListed(other.m_WatchListed)
{
    // FUN_004d49b0: a fresh watcher on what the other one watches.
    m_Watcher.Set(other.m_Watcher.Target());
}

IObjRW* HUDContactEntry::Object() const
{
    return WatchedObject(m_Watcher);
}

// -------------------------------------------------------------------------------------------
// HUD_ContactList
// -------------------------------------------------------------------------------------------

static_assert(offsetof(CHUD_ContactList, m_Tiles) == 0x368, "CHUD_ContactList +0x368 tiles");
static_assert(offsetof(CHUD_ContactList, m_Icons) == 0x3ac, "CHUD_ContactList +0x3ac icons");
static_assert(offsetof(CHUD_ContactList, m_Scroll) == 0x40c, "CHUD_ContactList +0x40c scroll");
static_assert(sizeof(HUDContactEntry) == 0x1c, "retail contact entry is 0x1c bytes");

CHUD_ContactList::CHUD_ContactList(INIReader& /*Reader*/)
{
    // FUN_004cf390. Create(0, 0) is a direct (non-virtual) call. m_RowLabels is not written by
    // the ctor (Draw zeroes it before any read).
    CHUDItem::m_Name = "ContactList";
    CHUD_ContactList::Create(nullptr, nullptr);
    CWin3D::SetName("HUD_ContactList");
    m_ClassName = "HUD_ContactList";

    m_ScrollPos = 0;
    m_RebuildTimer = REBUILD_SECONDS;
    m_FilterMode = CONTACT_FILTER_IMPORTANT;
    m_Dirty = 0;
    m_LastPanelMode = -1;
    m_Scanner = nullptr;

    // The player ship's scanner. Retail runs FindFirst on `EAX + 0xe4` with EAX null for a
    // player that is not a ship (faults here too).
    IObjRW* const player = GetPlayerObjRW(); // FUN_0054baf0
    if (player != nullptr)
    {
        CShip const* const ship = AsShip(player->Cobject());       // slot +0x150
        m_Scanner = const_cast<CEquip*>(ship->m_EquipManager.FindFirst(EQUIP_TYPE_SCANNER));
    }

    m_HUDSmallFont = FindMenuFontImp("HudSmall");
    m_PlayerNameFont = FindMenuFontImp("PlayerName");
    m_NameRefreshTimer = 0.0f;
    g_HUDContactListRefreshRequested = 0;
}

CHUD_ContactList::~CHUD_ContactList()
{
    // FUN_004cf5d0: only the member and base destructors.
}

bool CHUD_ContactList::Create(CWin3D* newParent, void* data)
{
    // FUN_004cf6a0 (this = the WinControl face).

    // Preload the 16 icon meshes into the Win3D model cache; the result is not looked at.
    for (int index = 0; index < 16; ++index)
        Win3DModelCachePreload(g_ContactIconPaths[index], nullptr);

    // The formation-list title, hidden.
    Vector const titlePos = {-0.189f, 0.043f, 0.0f};   // 0xbe418937, 0x3d3020c5
    m_FormationTitle = CreateTextControl("FormationTitle", "PageHeader", &titlePos, nullptr, 0.269f,
                                       0.015f, 1.7f, IDS_FORMATION, 1, 0, 1);
    m_FormationTitle->m_Flags = (unsigned char)(m_FormationTitle->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));

    for (int index = 0; index < 8; ++index)
    {
        char controlName[0x100];
        _snprintf(controlName, 0x100, "ContactListRangeText%d", index);
        // The row's top stays unrounded for the range text and is rounded to float for the
        // name text.
        double const rowTop = (double)ROW_TOP -
                              (double)index * (double)ROW_STEP;
        float const rowTopF = (float)rowTop;
        Vector const rangePos = {-0.126f, (float)(rowTop + RANGE_ROW_OFFSET), 0.0f};
        m_RangeTexts[index] = CreateTextControl(controlName, "HudSmall", &rangePos, nullptr, 0.043f,
                                              0.015f, 0.9f, 0, 1, 0, 0);
        m_RangeTexts[index]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);

        _snprintf(controlName, 0x100, "ContactListNameText%d", index);
        Vector const namePos = {-0.107f,
                                (float)((double)rowTopF + NAME_ROW_OFFSET),
                                0.0f};
        m_NameTexts[index] = CreateTextControl(controlName, "HudSmall", &namePos, nullptr, LABEL_SCALE,
                                             ROW_STEP, 0.9f, 0, 0, 0, 1);
        m_NameTexts[index]->m_HomeOffset = namePos;
        m_NameTexts[index]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
        m_NameTexts[index]->SetMaxLines(1); // FUN_0058b770
    }

    Vector const iconHalf = {0.006f, 0.006f, 0.0f};    // 0x3bc49ba6
    for (int index = 0; index < 8; ++index)
    {
        char controlName[0x100];
        _snprintf(controlName, 0x100, "ContactListIcon%d", index);
        Vector const iconPos = {
            -0.17f,
            (float)((double)ICON_ROW_TOP -
                               (double)index * (double)ROW_STEP),
            0.0f};
        m_Icons[index] = CreateButtonControl(controlName, "Interface\\hud\\HUD_contactwaypoint.3db",
                                           nullptr, "ui_select_item", nullptr, &iconPos, nullptr,
                                           &iconHalf, 0, 1, 0, 0, IDS_BLANK, 0, 0);
    }

    Vector const filterHalf = {0.014f, 0.014f, 0.0f};  // 0x3c656042
    Vector const importantPos = {-0.128f, 0.024f, 0.0f};
    m_ImportantButton = CreateButtonControl("ImportantFilterButton",
                                          "interface\\HUD\\HUD_contactimportant.3db", nullptr,
                                          "ui_filter_select", nullptr, &importantPos, nullptr,
                                          &filterHalf, 0, 1, 0, 0, IDS_TIP_IMPORTANT, 0, 0);
    Vector const shipsPos = {-0.094f, 0.024f, 0.0f};
    m_ShipsButton = CreateButtonControl("ShipsFilterButton", "interface\\HUD\\HUD_contactship.3db",
                                      nullptr, "ui_filter_select", nullptr, &shipsPos, nullptr,
                                      &filterHalf, 0, 1, 0, 0, IDS_TIP_SHIPS, 0, 0);
    Vector const solarPos = {-0.06f, 0.024f, 0.0f};
    m_SolarButton = CreateButtonControl("SolarFilterButton",
                                      "interface\\HUD\\HUD_contactstation.3db", nullptr,
                                      "ui_filter_select", nullptr, &solarPos, nullptr, &filterHalf,
                                      0, 1, 0, 0, IDS_TIP_SOLARS, 0, 0);
    Vector const lootPos = {-0.026f, 0.024f, 0.0f};
    m_LootButton = CreateButtonControl("LootFilterButton", "interface\\HUD\\HUD_contactloot.3db",
                                     nullptr, "ui_filter_select", nullptr, &lootPos, nullptr,
                                     &filterHalf, 0, 1, 0, 0, IDS_TIP_LOOT, 0, 0);
    Vector const allPos = {0.008f, 0.024f, 0.0f};
    m_AllButton = CreateButtonControl("AllFilterButton", "interface\\HUD\\HUD_contactall.3db",
                                    nullptr, "ui_filter_select", nullptr, &allPos, nullptr,
                                    &filterHalf, 0, 1, 0, 0, IDS_TIP_ALL, 0, 0);

    // The "all" button is hidden in single player.
    m_AllButton->SetProperty(WIN_PROP_HIDE, SinglePlayer() ? 1u : 0u, 0);

    // The scroll bar (range 0..5, page 8, vertical).
    Vector const scrollPos3 = {-0.267f, -0.234f, -1.0f};
    m_Scroll = CreateUIScroll("ContactListScroll", &scrollPos3, 0.016f, 0.118f, 0, 5, 8, 0);

    SetOffset(-0.323f, -0.241f, -1.0f);
    SetPosition(&m_Position);
    SetHiddenWithChildren(true);

    // Previous / next contact.
    RegisterEvent(USER_NEXT_TARGET);
    RegisterEvent(USER_PREV_TARGET);

    for (int kind = 0; kind < 16; ++kind)
    {
        m_Tiles[kind] = FindButtonMontageTile(std::string(g_ContactIconPaths[kind]));
    }
    m_ChatTile = FindButtonMontageTile(std::string(g_ContactChatIconPath));

    return CWin3D::Create(newParent, data);
}

void CHUD_ContactList::Render(CSpaceCamera* /*Camera*/, float /*DeltaSeconds*/)
{
    // FUN_004d0170 (this = the HUDItem face).
    int const mode = g_HUDTargetPanel->GetMode(false); // FUN_004e5470
    if (mode != TARGET_PANEL_CONTACT_LIST && mode != TARGET_PANEL_FORMATION)
    {
        m_LastPanelMode = -1;
        m_Flags = (unsigned char)(m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        return;
    }
    m_Flags = (unsigned char)(m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    if (mode == m_LastPanelMode)
    {
        return;
    }
    m_LastPanelMode = mode;
    m_Dirty = 1;
    if (mode == TARGET_PANEL_FORMATION)
    {
        // The formation list -- no filter buttons, the title shown.
        m_ImportantButton->m_Flags = (unsigned char)(m_ImportantButton->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        m_ShipsButton->m_Flags = (unsigned char)(m_ShipsButton->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        m_SolarButton->m_Flags = (unsigned char)(m_SolarButton->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        m_AllButton->m_Flags = (unsigned char)(m_AllButton->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        m_LootButton->m_Flags = (unsigned char)(m_LootButton->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        m_FormationTitle->m_Flags = (unsigned char)(m_FormationTitle->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
        return;
    }
    m_ImportantButton->m_Flags = (unsigned char)(m_ImportantButton->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    m_ShipsButton->m_Flags = (unsigned char)(m_ShipsButton->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    m_SolarButton->m_Flags = (unsigned char)(m_SolarButton->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    m_LootButton->m_Flags = (unsigned char)(m_LootButton->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    m_AllButton->m_Flags = (unsigned char)(m_AllButton->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    m_FormationTitle->m_Flags = (unsigned char)(m_FormationTitle->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
}

void CHUD_ContactList::Update()
{
    // LAB_004d3db0 (this = the WinControl face).
    if (!HUDIsMousePickBlocked())                // FUN_0045a740
    {
        CWin3D::Update();
    }
}

void CHUD_ContactList::UpdateInactive()
{
    // LAB_004d3dd0 (this = the WinControl face).
    int const mode = g_HUDTargetPanel->GetMode(false);
    if ((mode == TARGET_PANEL_CONTACT_LIST || mode == TARGET_PANEL_FORMATION) && GetClientMouseCursorDrawFlag() != 0 &&
        GetPlayerObjRW() != nullptr && !IsLetterboxVisible())
    {
        SetHiddenWithChildren(false);
    }
    CWin3D::UpdateInactive();
}

intptr_t CHUD_ContactList::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_004cfdf0 (this = the WinControl face). Nothing goes on to WinControl's handler.
    if (msg == WIN_NOTIFY_CLICK)
    {
        // A click -- a filter button, or a row.
        if (HUDIsMousePickBlocked())
        {
            return 0;
        }
        if (a == reinterpret_cast<uintptr_t>(m_ImportantButton))
        {
            m_FilterMode = CONTACT_FILTER_IMPORTANT;
            m_Dirty = 1;
            return 1;
        }
        if (a == reinterpret_cast<uintptr_t>(m_ShipsButton))
        {
            m_FilterMode = CONTACT_FILTER_SHIPS;
            m_Dirty = 1;
            return 1;
        }
        if (a == reinterpret_cast<uintptr_t>(m_SolarButton))
        {
            m_FilterMode = CONTACT_FILTER_SOLARS;
            m_Dirty = 1;
            return 1;
        }
        if (a == reinterpret_cast<uintptr_t>(m_AllButton))
        {
            m_FilterMode = CONTACT_FILTER_ALL;
            m_Dirty = 1;
            return 1;
        }
        if (a == reinterpret_cast<uintptr_t>(m_LootButton))
        {
            m_FilterMode = CONTACT_FILTER_LOOT;
            m_Dirty = 1;
            return 1;
        }
        for (int row = 0; row < 8; ++row)
        {
            if (a == reinterpret_cast<uintptr_t>(m_Icons[row]) ||
                a == reinterpret_cast<uintptr_t>(m_RangeTexts[row]) ||
                a == reinterpret_cast<uintptr_t>(m_NameTexts[row]))
            {
                SelectEntry((int)m_ScrollPos + row);
                PlayOrRewindUISoundSlot(UI_SOUND_SELECT_ITEM);      // FUN_005645c0(0)
                return 1;
            }
        }
        return 0;
    }
    if (msg == WIN_NOTIFY_DOUBLE_CLICK)
    {
        // A double click on a row -- select it and open the target view (HUD_Target mode 1).
        // No pick test here.
        for (int row = 0; row < 8; ++row)
        {
            if (a != reinterpret_cast<uintptr_t>(m_Icons[row]) &&
                a != reinterpret_cast<uintptr_t>(m_RangeTexts[row]) &&
                a != reinterpret_cast<uintptr_t>(m_NameTexts[row]))
                continue;

            SelectEntry((int)m_ScrollPos + row);
            g_HUDTargetPanel->SetMode(TARGET_PANEL_TARGET); // FUN_004e5460
            PlayOrRewindUISoundSlot(UI_SOUND_SELECT_ITEM);
            return 1;
        }
        return 0;
    }
    if (msg == WIN_NOTIFY_SCROLL_VALUE)
    {
        if (!HUDIsMousePickBlocked() && a == reinterpret_cast<uintptr_t>(m_Scroll))
        {
            m_ScrollPos = (unsigned)b;
        }
        return 0;
    }
    return 0;
}

void CHUD_ContactList::SelectEntry(int index)
{
    // FUN_004cffa0 (this = the HUDItem face).
    int const count = (int)m_Contacts.size();
    if (count <= 0 || index >= count)
    {
        return;
    }
    std::list<HUDContactEntry>::iterator it = m_Contacts.begin();
    while (index != 0)
    {
        ++it;
        --index;
        if (it == m_Contacts.end())
        {
            return;
        }
    }
    HUDContactEntry& entry = *it;
    if (entry.m_Kind == CONTACT_PLAYER_WAYPOINT)
    {
        // FUN_004ceeb0 inlined.
        HUDWaypointSelectPlayerWaypoint(entry.m_Index);
        return;
    }
    if (entry.m_Kind == CONTACT_BEST_PATH_WAYPOINT)
    {
        // FUN_004cef30 inlined.
        HUDWaypointSelectBestPath(entry.m_Index);
        return;
    }
    // Target the object, unless it is the player.
    IObjRW* const player = GetPlayerObjRW();
    if (player != nullptr && player->GetID() == entry.m_ID)
    {
        return;
    }
    SendSelectTarget(entry.m_ID);
}

bool CHUD_ContactList::OnEvent(unsigned msgID)
{
    // LAB_004d3e30 (this = the handler face).
    if (HUDIsMousePickBlocked())
    {
        return false;
    }
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr || static_cast<CClientGameobj*>(player)->m_ManagerKind != ClientGameobjKind::SHIP)
    {
        return false;
    }
    CShip const* const ship = AsShip(InlineCObjectOf(player));
    if (ship == nullptr)
    {
        return false;
    }
    int const count = (int)m_Contacts.size();
    if (count == 0)
    {
        return false;
    }

    // The row the player's target is on.
    IObjRW* const target = ship->GetTarget();
    if (target != nullptr)
    {
        unsigned const targetID = target->GetID();
        int found = 0;
        std::list<HUDContactEntry>::iterator it = m_Contacts.begin();
        for (; it != m_Contacts.end(); ++it, ++found)
        {
            if (IsEntryTarget(&*it, targetID, true))
            {
                break;
            }
        }
        if (it != m_Contacts.end())
        {
            if (msgID == USER_PREV_TARGET)
            {
                // The previous row, wrapping; a row that is the player is stepped over once
                // more.
                int row = found - 1;
                if (row < 0)
                {
                    row = count - 1;
                }
                std::list<HUDContactEntry>::iterator walk = m_Contacts.begin();
                for (int step = row; step != 0 && walk != m_Contacts.end(); --step)
                {
                    ++walk;
                }
                if (walk->m_ID == player->GetID())
                {
                    --row;
                    if (row < 0)
                    {
                        row = count - 1;
                    }
                }
                SelectEntry(row);
                return true;
            }
            if (msgID != USER_NEXT_TARGET)
                return false;

            // The next row, the same way.
            int row = found + 1;
            if (row >= count)
            {
                row = 0;
            }
            std::list<HUDContactEntry>::iterator walk = m_Contacts.begin();
            for (int step = row; step != 0 && walk != m_Contacts.end(); --step)
            {
                ++walk;
            }
            if (walk->m_ID == player->GetID())
            {
                ++row;
                if (row >= count)
                {
                    row = 0;
                }
            }
            SelectEntry(row);
            return true;
        }
    }

    // No target, or not listed -- the first row.
    SelectEntry(0);
    return true;
}

int CHUD_ContactList::ClassifyContact(CSimple const* object)
{
    // FUN_004d3fd0.
    if (object == nullptr)
    {
        return -1;
    }
    unsigned const typeBits = object->m_TypeBits;
    if (IsObjectClass(object, CObject::CLASS_SHIP))
    {
        CShip const* const ship = static_cast<CShip const*>(object);
        if (ship->m_IsPlayer != 0)
        {
            return OtherPlayerKind(ship);
        }
        if ((typeBits & (OBJ_FREIGHTER | OBJ_MINING)) != 0)
        {
            return CONTACT_FREIGHTER;
        }
        if (IsNomadEqObj(object))
        {
            return CONTACT_NOMAD;
        }
        if ((typeBits & OBJ_TRANSPORT) != 0)
        {
            return CONTACT_TRANSPORT;
        }
        return (typeBits & OBJ_CAPITAL) != 0 ? CONTACT_BATTLESHIP : CONTACT_SHIP;
    }
    if ((typeBits & OBJ_TRADELANE_RING) != 0)
    {
        return CONTACT_TRADE_LANE;
    }
    if ((typeBits & (OBJ_MOON | OBJ_PLANET)) != 0)
    {
        return CONTACT_PLANET;
    }
    if ((typeBits & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) != 0)
    {
        return CONTACT_JUMP_GATE;
    }
    if ((typeBits & (OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_TRADELANE_RING | OBJ_STATION | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE | OBJ_CAPITAL | OBJ_MINING)) != 0)
    {
        return CONTACT_STATION;
    }
    if ((typeBits & (OBJ_SATELLITE | OBJ_WEAPONS_PLATFORM | OBJ_MISSION_SATELLITE)) != 0)
    {
        return CONTACT_WEAPON_PLATFORM;
    }
    if ((typeBits & OBJ_DESTROYABLE_DEPOT) != 0)
    {
        return CONTACT_LOOTABLE_DEPOT;
    }
    return (typeBits & OBJ_LOOT) != 0 ? CONTACT_LOOT : -1;
}

void CHUD_ContactList::AddShipEntry(CShip const* ship, CClientGameobj* gameobj)
{
    // FUN_004d0250.
    unsigned const typeBits = ship->m_TypeBits;
    if (gameobj == nullptr)
    {
        return;
    }
    int kind = CONTACT_SHIP;
    if (ship->m_IsPlayer != 0)
    {
        kind = OtherPlayerKind(ship);
    }
    else if ((typeBits & (OBJ_FREIGHTER | OBJ_MINING)) != 0)
    {
        kind = CONTACT_FREIGHTER;
    }
    else if (IsNomadEqObj(ship))
    {
        kind = CONTACT_NOMAD;
    }
    else if ((typeBits & OBJ_TRANSPORT) != 0)
    {
        kind = CONTACT_TRANSPORT;
    }
    else if ((typeBits & OBJ_CAPITAL) != 0)
    {
        kind = CONTACT_BATTLESHIP;
    }
    m_Contacts.push_back(HUDContactEntry(kind, gameobj, 0.0f, 0, 0));
}

void CHUD_ContactList::RebuildContacts()
{
    // FUN_004d0490 (this = the HUDItem face).
    if (ShouldSkipLocalServerTick())                 // FUN_0042d740
    {
        return;
    }
    m_Contacts.clear();

    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        return;
    }
    CShip const* const playerShip = AsShip(InlineCObjectOf(player));
    if (playerShip == nullptr)
    {
        return;
    }

    g_ContactPlayerPos = player->GetPosition();
    Vector const playerPos = g_ContactPlayerPos;
    g_ContactTargetID = 0;
    g_ContactTargetListed = 0;
    unsigned excludeID = 0;

    // With the "important" / "all" filter, the target's id and the id of the first best-path
    // point's object (which is left out of the list).
    if (m_FilterMode == CONTACT_FILTER_IMPORTANT || m_FilterMode == CONTACT_FILTER_ALL)
    {
        IObjRW* const target = playerShip->GetTarget();
        if (target != nullptr)
        {
            CSimple const* const targetSimple = AsSimple(target->Cobject());
            g_ContactTargetID = targetSimple->m_ID;    // no test of the narrowing, as retail
        }
        if (BestPathGetWaypointCount() > 0)
        {
            BestPathWaypoint* const first = BestPathGetWaypoint(0);
            if (first != nullptr)
            {
                IObjRW* const resolved = first->ResolveObject();
                if (resolved != nullptr)
                {
                    excludeID = resolved->GetID();
                }
            }
        }
    }

    // The scanner's range; under 2500 it limits the search.
    float range = DEFAULT_RADAR_RANGE;
    if (m_Scanner != nullptr)
    {
        range = static_cast<CEScanner const*>(m_Scanner)->GetRadarRange();
    }
    bool limited = false;
    float rangeLimit = UNLIMITED_RANGE;
    if (range < DEFAULT_RADAR_RANGE)                  // ordered compare
    {
        rangeLimit = range;
        limited = true;
    }
    float const rangeSq = (float)((double)range * range);

    int const panelMode = g_HUDTargetPanel->GetMode(false);
    if (panelMode == TARGET_PANEL_FORMATION)
    {
        // The formation list.
        if (SinglePlayer())
        {
            // The ship's formation leader, then the leader's followers.
            IObjRW* const leader =
                WatchedObject(playerShip->m_FormationLeader);
            if (leader != nullptr)
            {
                CShip const* const leaderShip = AsShip(leader->Cobject());
                if (leaderShip != nullptr)
                {
                    AddShipEntry(leaderShip, ClientObjDB_FindObject(leader->GetID(), (int)ClientGameobjKind::SHIP));
                    int const followerCount = (int)leaderShip->m_FormationFollowers.size();
                    for (int follower = 0; follower < followerCount; ++follower)
                    {
                        // The 8-byte watchers of the follower array (CShip's ObjRWWatcher).
                        IObjRW* const followerRw = leaderShip->m_FormationFollowers[follower].Get();
                        if (followerRw == nullptr)
                        {
                            continue;
                        }
                        CClientGameobj* const gameobj =
                            ClientObjDB_FindObject(followerRw->GetID(), (int)ClientGameobjKind::SHIP);
                        if (gameobj == nullptr)
                        {
                            continue;
                        }
                        CShip const* const followerShip = AsShip(gameobj->Cobject());
                        if (followerShip != nullptr)
                        {
                            AddShipEntry(followerShip, gameobj);
                        }
                    }
                }
            }
        }
        else
        {
            // Multiplayer: the group member ids (FUN_004c5890 / FUN_004c58b0). Without a
            // formation leader the list is shown only when the player heads the group.
            int const memberCount = (int)RetailU32QueueSize();
            bool show = true;
            if (WatchedObject(playerShip->m_FormationLeader) ==
                nullptr)
            {
                show = memberCount != 0 && RetailU32QueueAt(0) == playerShip->m_ID;
            }
            if (show)
            {
                for (int member = 0; member < memberCount; ++member)
                {
                    unsigned const memberID = RetailU32QueueAt((unsigned)member);
                    if (memberID == 0)
                    {
                        continue;
                    }
                    CClientGameobj* const gameobj = ClientObjDB_FindObject(memberID, 1);
                    if (gameobj == nullptr)
                    {
                        continue;
                    }
                    CShip const* const memberShip = AsShip(gameobj->Cobject());
                    if (memberShip != nullptr)
                    {
                        AddShipEntry(memberShip, gameobj);
                    }
                }
            }
        }
    }
    else
    {
        // Ships (filters important, ships, all).
        if (m_FilterMode == CONTACT_FILTER_IMPORTANT || m_FilterMode == CONTACT_FILTER_SHIPS ||
            m_FilterMode == CONTACT_FILTER_ALL)
        {
            int const shipKind = (int)ClientGameobjKind::SHIP;
            for (CClientGameobj* gameobj = ClientObjDB_GetKindHead(&shipKind); gameobj != nullptr;
                 gameobj = gameobj->m_ListNext)
            {
                CShip const* const ship = AsShip(gameobj->Cobject());
                if (ship == nullptr)
                {
                    continue;
                }
                // Only a cloak factor at or above 1 (ordered) is skipped.
                if (ship->m_CloakPercent >= 1.0f)
                {
                    continue;
                }
                if (ship->m_ID == excludeID)
                {
                    continue;
                }
                // Within scanner range (y, z, x squared, FUN_00422b80's float differences), or
                // else another player's ship at any range.
                float const dx = (float)((double)ship->m_WorldPosition.x - playerPos.x);
                float const dy = (float)((double)ship->m_WorldPosition.y - playerPos.y);
                float const dz = (float)((double)ship->m_WorldPosition.z - playerPos.z);
                IObjRW* const gameobjRw = gameobj;
                bool inRange = false;
                if (gameobjRw != player)
                {
                    double const distSq = (double)dy * dy + (double)dz * dz +
                                          (double)dx * dx;
                    inRange = distSq < rangeSq;
                }
                if (!inRange && (ship->m_IsPlayer == 0 || gameobjRw == player))
                {
                    continue;
                }

                int const attitude = gameobj->GetCachedAttitude();   // FUN_0053a960
                if (ship->m_IsPlayer == 0)
                {
                    // An NPC needs a faction.
                    int const vibe = (int)ship->m_VibeID;
                    unsigned group = 0;
                    if (Reputation::Vibe::GetAffiliation(vibe, group, false) != 0 ||
                        group == 0xffffffff)
                    {
                        continue;
                    }
                }
                unsigned const typeBits = ship->m_TypeBits;
                if (ship->m_IsPlayer != 0)
                {
                    // Other players, with "important" / "all" only.
                    if (m_FilterMode != CONTACT_FILTER_IMPORTANT && m_FilterMode != CONTACT_FILTER_ALL)
                    {
                        continue;
                    }
                    m_Contacts.push_back(HUDContactEntry(OtherPlayerKind(ship), gameobjRw, 0.0f, 0, 0));
                    continue;
                }
                int kind = CONTACT_SHIP;
                if ((typeBits & (OBJ_FREIGHTER | OBJ_MINING)) != 0)
                {
                    kind = CONTACT_FREIGHTER;
                }
                else if ((typeBits & OBJ_TRANSPORT) != 0)
                {
                    kind = CONTACT_TRANSPORT;
                }
                else if ((typeBits & OBJ_CAPITAL) != 0)
                {
                    kind = CONTACT_BATTLESHIP;
                }
                else if (IsNomadEqObj(ship))
                {
                    kind = CONTACT_NOMAD;
                }
                // A hostile always, any other attitude with the "ships" or "all" filter.
                if (attitude == -1 || m_FilterMode == CONTACT_FILTER_SHIPS || m_FilterMode == CONTACT_FILTER_ALL)
                {
                    m_Contacts.push_back(HUDContactEntry(kind, gameobjRw, 0.0f, 0, 0));
                }
            }
        }

        // Loot (filters loot, all).
        if (m_FilterMode == CONTACT_FILTER_LOOT || m_FilterMode == CONTACT_FILTER_ALL)
        {
            int const lootKind = (int)ClientGameobjKind::LOOT;
            for (CClientGameobj* gameobj = ClientObjDB_GetKindHead(&lootKind); gameobj != nullptr;
                 gameobj = gameobj->m_ListNext)
            {
                if (gameobj->GetID() == excludeID)
                {
                    continue;
                }
                if (limited)
                {
                    // |distance to the physical sphere| against the scanner range (x, y, z).
                    Vector center;
                    float const radius = gameobj->Cobject()->GetPhysicalRadiusR(center);
                    float const dx = (float)((double)center.x - playerPos.x);
                    float const dy = (float)((double)center.y - playerPos.y);
                    float const dz = (float)((double)center.z - playerPos.z);
                    double const gap = fabs(sqrt((double)dx * dx + (double)dy * dy +
                                                 (double)dz * dz) - radius);
                    if (gap > rangeLimit)
                    {
                        continue;
                    }
                }
                else
                {
                    Vector const& pos = gameobj->GetPosition();
                    float const dx = (float)((double)pos.x - playerPos.x);
                    float const dy = (float)((double)pos.y - playerPos.y);
                    float const dz = (float)((double)pos.z - playerPos.z);
                    double const distSq = (double)dx * dx + (double)dy * dy +
                                          (double)dz * dz;
                    if (distSq > NEAR_RANGE_SQ)
                    {
                        continue;
                    }
                }
                m_Contacts.push_back(HUDContactEntry(CONTACT_LOOT, gameobj, 0.0f, 0, 0));
            }
        }

        // Solars and everything else near (every filter but "ships").
        if (m_FilterMode == CONTACT_FILTER_IMPORTANT || m_FilterMode == CONTACT_FILTER_SOLARS ||
            m_FilterMode == CONTACT_FILTER_ALL || m_FilterMode == CONTACT_FILTER_LOOT)
        {
            bool const solarsShown = m_FilterMode == CONTACT_FILTER_SOLARS || m_FilterMode == CONTACT_FILTER_ALL;

            // The large solars.
            size_t largeIt = 0;
            for (CClientGameobj* gameobj = ClientObjDB_LargeSolarFirst(&largeIt); gameobj != nullptr;
                 gameobj = ClientObjDB_LargeSolarNext(&largeIt))
            {
                CObject* const object = InlineCObjectOf(gameobj);
                CEqObj const* eqObj = nullptr;
                CSolar const* solar = nullptr;
                if (object != nullptr && IsObjectClass(object, CObject::CLASS_EQ_OBJ))
                {
                    eqObj = static_cast<CEqObj const*>(object);
                    if (eqObj->m_CloakPercent >= 1.0f)
                    {
                        continue;
                    }
                    if (IsObjectClass(object, CObject::CLASS_SOLAR))
                    {
                        solar = static_cast<CSolar const*>(object);
                        if (!solar->GetParentNickname().IsEmpty())
                        {
                            continue;
                        }
                    }
                }
                // The id is read through the solar pointer, null for a large entry that is not
                // a solar (retail faults there too).
                if (solar->m_ID == excludeID)
                {
                    continue;
                }
                unsigned char nearFlag = 0;
                if (limited)
                {
                    Vector center;
                    float const radius = gameobj->Cobject()->GetPhysicalRadiusR(center);
                    float const dx = (float)((double)center.x - playerPos.x);
                    float const dy = (float)((double)center.y - playerPos.y);
                    float const dz = (float)((double)center.z - playerPos.z);
                    double const gap = fabs(sqrt((double)dx * dx + (double)dy * dy +
                                                 (double)dz * dz) - radius);
                    if (gap > rangeLimit)
                    {
                        continue;
                    }
                }
                int const attitude = gameobj->GetCachedAttitude();
                float const dx = (float)((double)eqObj->m_WorldPosition.x - playerPos.x);
                float const dy = (float)((double)eqObj->m_WorldPosition.y - playerPos.y);
                float const dz = (float)((double)eqObj->m_WorldPosition.z - playerPos.z);
                double const distSq = (double)dx * dx + (double)dy * dy +
                                      (double)dz * dz;
                // A hostile close by is shown under "important".
                if (attitude == -1 && m_FilterMode == CONTACT_FILTER_IMPORTANT && distSq < NEAR_RANGE_SQ)
                {
                    nearFlag = 1;
                }
                bool const shown = solarsShown || nearFlag != 0;
                unsigned const typeBits = eqObj->m_TypeBits;
                if ((typeBits & (OBJ_MOON | OBJ_PLANET | OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_TRADELANE_RING | OBJ_STATION | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE | OBJ_CAPITAL | OBJ_MINING)) != 0)
                {
                    if (HUDIsUnvisitedSolar(eqObj))  // FUN_004d4c70
                    {
                        continue;
                    }
                    if ((typeBits & OBJ_TRADELANE_RING) != 0)
                    {
                        if (!(distSq < NEAR_RANGE_SQ) || !shown)
                        {
                            continue;
                        }
                        m_Contacts.push_back(HUDContactEntry(CONTACT_TRADE_LANE, gameobj, 0.0f, 0, 0));
                    }
                    else if ((typeBits & (OBJ_MOON | OBJ_PLANET)) != 0)
                    {
                        if (shown)
                        {
                            m_Contacts.push_back(HUDContactEntry(CONTACT_PLANET, gameobj, 0.0f, 0, 0));
                        }
                    }
                    else if ((typeBits & OBJ_CAPITAL) != 0)
                    {
                        continue;
                    }
                    else if ((typeBits & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) != 0)
                    {
                        if (shown)
                        {
                            m_Contacts.push_back(HUDContactEntry(CONTACT_JUMP_GATE, gameobj, 0.0f, 0, 0));
                        }
                    }
                    else if (shown)
                    {
                        m_Contacts.push_back(HUDContactEntry(CONTACT_STATION, gameobj, 0.0f, 0, 0));
                    }
                    continue;
                }
                if (!(distSq < NEAR_RANGE_SQ))
                {
                    continue;
                }
                if (IsNomadEqObj(eqObj) && m_FilterMode != CONTACT_FILTER_LOOT)
                {
                    if (attitude == -1 || solarsShown)
                    {
                        m_Contacts.push_back(HUDContactEntry(CONTACT_NOMAD, gameobj, 0.0f, 0, 0));
                    }
                    continue;
                }
                if ((typeBits & (OBJ_SATELLITE | OBJ_WEAPONS_PLATFORM | OBJ_MISSION_SATELLITE)) != 0)
                {
                    if (!HUDIsUnvisitedSolar(eqObj) && shown)
                    {
                        m_Contacts.push_back(HUDContactEntry(CONTACT_WEAPON_PLATFORM, gameobj, 0.0f, 0, 0));
                    }
                    continue;
                }
                if ((typeBits & OBJ_DESTROYABLE_DEPOT) == 0)
                    continue;

                if (!HUDIsUnvisitedSolar(eqObj) && shown)
                {
                    m_Contacts.push_back(HUDContactEntry(CONTACT_LOOTABLE_DEPOT, gameobj, 0.0f, 0, 0));
                }
            }

            // Everything within 14000 of the player in the object DB's spatial bucket (mask
            // 0xfdff), large solars left out.
            ISpatialPartition* const spatial =
                GetClientObjDB()->GetBucket(OBJ_SOLAR_NO_WAYPOINT_MASK);
            Geometry::Sphere query;
            query.center = playerPos;
            query.radius = SPATIAL_QUERY_RADIUS;
            SpatialQueryResult result;              // retail: 0x2008 bytes of its stack frame
            result.capacity = 0x800;
            result.count = 0;
            if (SpatialFill(spatial, &query, &result) != 0 && result.count != 0)
            {
                for (unsigned item = 0; item < result.count; ++item)
                {
                    CClientGameobj* const gameobj = static_cast<CClientGameobj*>(result.items[item]);
                    if (IsLargeSolarCandidate(gameobj))
                    {
                        continue;
                    }
                    if (gameobj->GetID() == excludeID)
                    {
                        continue;
                    }
                    CObject const* const object = gameobj->Cobject();
                    CEqObj const* eqObj = nullptr;
                    if (object != nullptr && IsObjectClass(object, CObject::CLASS_EQ_OBJ))
                    {
                        if (static_cast<CEqObj const*>(object)->m_CloakPercent >= 1.0f)
                        {
                            continue;
                        }
                        eqObj = static_cast<CEqObj const*>(object);
                    }
                    CSimple const* const simple = AsSimple(gameobj->Cobject());
                    if (simple == nullptr)
                    {
                        continue;
                    }
                    if (eqObj != nullptr && IsObjectClass(eqObj, CObject::CLASS_SOLAR) &&
                        !static_cast<CSolar const*>(eqObj)->GetParentNickname().IsEmpty())
                    {
                        continue;
                    }
                    if (limited)
                    {
                        // The differences stay on the FPU stack here (no float stores).
                        Vector center;
                        float const radius = gameobj->Cobject()->GetPhysicalRadiusR(center);
                        double const dx = (double)center.x - playerPos.x;
                        double const dy = (double)center.y - playerPos.y;
                        double const dz = (double)center.z - playerPos.z;
                        double const gap = fabs(sqrt(dx * dx + dy * dy + dz * dz) - radius);
                        if (gap > rangeLimit)
                        {
                            continue;
                        }
                    }
                    int const attitude = gameobj->GetCachedAttitude();
                    double const dx = (double)simple->m_WorldPosition.x - playerPos.x;
                    double const dy = (double)simple->m_WorldPosition.y - playerPos.y;
                    double const dz = (double)simple->m_WorldPosition.z - playerPos.z;
                    double const distSq = dx * dx + dy * dy + dz * dz;
                    unsigned char nearFlag = 0;
                    if (attitude == -1 && m_FilterMode == CONTACT_FILTER_IMPORTANT && distSq < NEAR_RANGE_SQ)
                    {
                        nearFlag = 1;
                    }
                    bool const shown = solarsShown || nearFlag != 0;
                    unsigned const typeBits = simple->m_TypeBits;
                    if ((typeBits & (OBJ_MOON | OBJ_PLANET | OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_TRADELANE_RING | OBJ_STATION | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE | OBJ_CAPITAL | OBJ_MINING)) != 0)
                    {
                        if (HUDIsUnvisitedSolar(simple))
                        {
                            continue;
                        }
                        if ((typeBits & OBJ_TRADELANE_RING) != 0)
                        {
                            if (!(distSq < NEAR_RANGE_SQ) || !shown)
                            {
                                continue;
                            }
                            m_Contacts.push_back(HUDContactEntry(CONTACT_TRADE_LANE, gameobj, 0.0f, 0, 0));
                        }
                        else if ((typeBits & (OBJ_MOON | OBJ_PLANET)) != 0)
                        {
                            if (shown)
                            {
                                m_Contacts.push_back(HUDContactEntry(CONTACT_PLANET, gameobj, 0.0f, 0, 0));
                            }
                        }
                        else if ((typeBits & OBJ_CAPITAL) != 0)
                        {
                            continue;
                        }
                        else if ((typeBits & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) != 0)
                        {
                            if (shown)
                            {
                                m_Contacts.push_back(HUDContactEntry(CONTACT_JUMP_GATE, gameobj, 0.0f, 0, 0));
                            }
                        }
                        else if (shown)
                        {
                            m_Contacts.push_back(HUDContactEntry(CONTACT_STATION, gameobj, 0.0f, 0, 0));
                        }
                        continue;
                    }
                    if (!(distSq < NEAR_RANGE_SQ))
                    {
                        continue;
                    }
                    if (IsNomadEqObj(simple) && m_FilterMode != CONTACT_FILTER_LOOT)
                    {
                        if (attitude == -1 || solarsShown)
                        {
                            m_Contacts.push_back(HUDContactEntry(CONTACT_NOMAD, gameobj, 0.0f, 0, 0));
                        }
                        continue;
                    }
                    if ((typeBits & (OBJ_SATELLITE | OBJ_WEAPONS_PLATFORM | OBJ_MISSION_SATELLITE)) != 0)
                    {
                        if (!HUDIsUnvisitedSolar(simple) && shown)
                        {
                            m_Contacts.push_back(HUDContactEntry(CONTACT_WEAPON_PLATFORM, gameobj, 0.0f, 0, 0));
                        }
                        continue;
                    }
                    if ((typeBits & OBJ_DESTROYABLE_DEPOT) == 0)
                        continue;

                    // Here the loot and "all" filters show it (the large-solar pass above
                    // uses solars / all).
                    if (!HUDIsUnvisitedSolar(simple) &&
                        (m_FilterMode == CONTACT_FILTER_LOOT || m_FilterMode == CONTACT_FILTER_ALL || nearFlag != 0))
                    {
                        m_Contacts.push_back(HUDContactEntry(CONTACT_LOOTABLE_DEPOT, gameobj, 0.0f, 0, 0));
                    }
                }
            }
        }

        // The waypoints (filters important, all).
        if (m_FilterMode == CONTACT_FILTER_IMPORTANT || m_FilterMode == CONTACT_FILTER_ALL)
        {
            // The first player waypoint in the current system.
            int const waypointCount = GetPlayerWaypointCountRetail();
            for (int waypoint = 0; waypoint < waypointCount; ++waypoint)
            {
                PlayerWaypointRecord* const record = GetPlayerWaypointRetail(waypoint);
                if (record != nullptr && record->systemID == GetPlayerStarSystemIDRetail())
                {
                    m_Contacts.push_back(HUDContactEntry(CONTACT_PLAYER_WAYPOINT, nullptr, 0.0f, 0, waypoint));
                    break;
                }
            }
            // The first best-path point: on an object, or at a position in this system.
            int pathCount = BestPathGetWaypointCount();
            if (pathCount > 1)
            {
                pathCount = 1;
            }
            Universe::ISystem const* const system =
                Universe::GetSystem(GetPlayerStarSystemIDRetail());
            for (int point = 0; point < pathCount; ++point)
            {
                BestPathWaypoint* const waypoint = BestPathGetWaypoint(point);
                if (waypoint->ResolveObject() != nullptr)
                {
                    m_Contacts.push_back(HUDContactEntry(CONTACT_BEST_PATH_WAYPOINT, nullptr, 0.0f, 0, point));
                    continue;
                }
                Vector pos;
                unsigned pointSystem = 0;
                if (waypoint->ResolvePosition(&pos, &pointSystem) &&
                    pointSystem == system->GetID())
                {
                    m_Contacts.push_back(HUDContactEntry(CONTACT_BEST_PATH_WAYPOINT, nullptr, 0.0f, 0, point));
                }
            }
        }
    }

    // The client watch list (DAT_0066d33c) -- rows the filter allows; one already listed only
    // gets its watch-list byte.
    unsigned char deadWatcher = 0;
    std::list<BaseWatcher> const& watchList = GameobjWatchList();
    for (std::list<BaseWatcher>::const_iterator watchIt = watchList.begin(); watchIt != watchList.end();
         ++watchIt)
    {
        IObjRW* const watched = WatchedObject(*watchIt);
        if (watched == nullptr)
        {
            deadWatcher = 1;
            continue;
        }
        CSimple const* const simple = AsSimple(watched->Cobject());
        if (simple == nullptr || simple->m_ID == excludeID)
        {
            continue;
        }
        int const kind = ClassifyContact(simple);
        if (kind < 0)
        {
            continue;
        }
        bool allowed = true;
        if (m_FilterMode == CONTACT_FILTER_LOOT)
        {
            allowed = kind == CONTACT_LOOT;
        }
        else if (m_FilterMode == CONTACT_FILTER_SHIPS)
        {
            allowed = kind == CONTACT_SHIP || kind == CONTACT_BATTLESHIP ||
                       kind == CONTACT_FREIGHTER || kind == CONTACT_TRANSPORT ||
                       kind == CONTACT_NOMAD;
        }
        else if (m_FilterMode == CONTACT_FILTER_SOLARS)
        {
            allowed = kind == CONTACT_PLANET || kind == CONTACT_STATION ||
                       kind == CONTACT_JUMP_GATE || kind == CONTACT_TRADE_LANE ||
                       kind == CONTACT_WEAPON_PLATFORM || kind == CONTACT_LOOTABLE_DEPOT;
        }
        if (!allowed)
        {
            continue;
        }
        bool listed = false;
        for (std::list<HUDContactEntry>::iterator it = m_Contacts.begin(); it != m_Contacts.end(); ++it)
        {
            if (it->Object() == watched)
            {
                it->m_WatchListed = 1;
                listed = true;
                break;
            }
        }
        if (!listed)
        {
            m_Contacts.push_back(HUDContactEntry(kind, watched, 0.0f, 0, 0));
            m_Contacts.back().m_WatchListed = 1;
        }
    }
    if (deadWatcher != 0)
    {
        GameobjWatchListRemove(nullptr);             // FUN_0045a990(0)
    }

    // The player's target when nothing above listed it.
    if (g_HUDTargetPanel->GetMode(false) != TARGET_PANEL_FORMATION &&
        (m_FilterMode == CONTACT_FILTER_IMPORTANT || m_FilterMode == CONTACT_FILTER_ALL))
    {
        IObjRW* const target = playerShip->GetTarget();
        if (target != nullptr && g_ContactTargetListed == 0)
        {
            CSimple const* const simple = AsSimple(target->Cobject());
            int const kind = ClassifyContact(simple);
            if (kind >= 0)
            {
                CClientGameobj* const gameobj = ClientObjDB_FindObject(simple->m_ID, 0);
                if (gameobj != nullptr)
                {
                    m_Contacts.push_back(HUDContactEntry(kind, gameobj, 0.0f, 0, 0));
                }
            }
        }
    }

    // Outside the formation list, nearest first. FUN_004d4340 is VC6 list::sort: stable
    // ascending, as std::list::sort is.
    if (g_HUDTargetPanel->GetMode(false) != TARGET_PANEL_FORMATION)
    {
        m_Contacts.sort([](HUDContactEntry const& left, HUDContactEntry const& right)
                      { return left.m_Distance < right.m_Distance; });
    }
}

void CHUD_ContactList::Draw()
{
    // LAB_004d24b0 (this = the WinControl face).
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0 || GetGameOption(GAME_OPT_HUD) == 0 ||
        GetClientMouseCursorDrawFlag() == 0 || GetPlayerObjRW() == nullptr || IsLetterboxVisible())
    {
        return;
    }
    if (g_HUDContactListRefreshRequested != 0)
    {
        m_Dirty = 1;
        g_HUDContactListRefreshRequested = 0;
    }

    m_NameRefreshTimer = (float)(GetClientFrameTimeCapped() + m_NameRefreshTimer);
    for (int row = 0; row < 8; ++row)
    {
        m_RowLabels[row] = nullptr;
    }

    // The selected filter button is highlighted.
    m_ImportantButton->SetProperty(WIN_PROP_LIT, m_FilterMode == CONTACT_FILTER_IMPORTANT ? 1 : 0, 0);
    m_ShipsButton->SetProperty(WIN_PROP_LIT, m_FilterMode == CONTACT_FILTER_SHIPS ? 1 : 0, 0);
    m_SolarButton->SetProperty(WIN_PROP_LIT, m_FilterMode == CONTACT_FILTER_SOLARS ? 1 : 0, 0);
    m_AllButton->SetProperty(WIN_PROP_LIT, m_FilterMode == CONTACT_FILTER_ALL ? 1 : 0, 0);
    m_LootButton->SetProperty(WIN_PROP_LIT, m_FilterMode == CONTACT_FILTER_LOOT ? 1 : 0, 0);

    // Rebuild every 3 s, or when dirty. The sum stays unrounded for the compare and the
    // subtraction; a NaN falls to the dirty test.
    bool rebuilt = false;
    double const timer = GetClientFrameTimeCapped() + m_RebuildTimer;
    m_RebuildTimer = (float)timer;
    if (timer >= REBUILD_SECONDS || m_Dirty != 0)
    {
        double const left = timer - REBUILD_SECONDS;
        m_RebuildTimer = (float)left;
        if (left < 0.0)
        {
            m_RebuildTimer = 0.0f;
        }
        RebuildContacts();
        m_Dirty = 0;
        rebuilt = true;
    }

    unsigned playerTargetID = 0;
    IObjRW* const player = GetPlayerObjRW();
    if (player != nullptr)
    {
        CShip const* const ship = AsShip(player->Cobject());
        if (ship != nullptr)
        {
            IObjRW* const target = ship->GetTarget();
            if (target != nullptr)
            {
                playerTargetID = target->GetID();
            }
        }
    }

    // The first visible row, clamped (unsigned) to Count - 8.
    unsigned const count = (unsigned)m_Contacts.size();
    unsigned maxTop = 0;
    if (count > 8)
    {
        maxTop = count - 8;
    }
    if (m_ScrollPos > maxTop)
    {
        m_ScrollPos = maxTop;
    }
    std::list<HUDContactEntry>::iterator it = m_Contacts.begin();
    for (unsigned step = 0; step != m_ScrollPos; ++step)
    {
        if (it == m_Contacts.end())
        {
            break;
        }
        ++it;
    }

    if (g_ContactListLastScroll == (int)m_ScrollPos && !rebuilt)
    {
        // The same rows as last time -- labels, icons and colours only.
        int row = 0;
        while (it != m_Contacts.end())
        {
            HUDContactEntry& entry = *it;
            IObjRW* const obj = entry.Object();
            if (obj == nullptr)
            {
                if (entry.m_Kind != CONTACT_PLAYER_WAYPOINT && entry.m_Kind != CONTACT_BEST_PATH_WAYPOINT)
                {
                    m_Dirty = 1;
                    ++it;
                    continue;
                }
            }
            else
            {
                CClientGameobj* const gameobj = static_cast<CClientGameobj*>(obj);
                if (gameobj->GetFlag3IfSurfaceWidthUnchanged())   // FUN_0053a9f0
                {
                    m_RowLabels[row] = gameobj->GetFontString48();  // FUN_0053a9e0
                }
            }

            unsigned char const target =
                IsEntryTarget(&entry, playerTargetID, m_FilterMode != CONTACT_FILTER_ALL) ? 1 : 0;
            char const* path = g_ContactIconPaths[entry.m_Kind];
            ButtonMontageTile* tile = m_Tiles[entry.m_Kind];
            if (obj != nullptr && HUDCommIsWatchedObjectID(obj->GetID()))
            {
                tile = m_ChatTile;
                path = g_ContactChatIconPath;
            }
            char meshPath[0x100];
            m_Icons[row]->SetProperty(WIN_PROP_GET_MESH_PATH, reinterpret_cast<uintptr_t>(meshPath), 0x100);
            if (strcmp(meshPath, path) != 0)
            {
                m_Icons[row]->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(path), 0);
                m_Icons[row]->m_MontageTile = tile;
            }

            // Waypoints violet, the rest by reputation; a white NPC ship with no faction marks
            // the list dirty and is not shown.
            unsigned long colour = g_NNPaletteCyan;
            if (entry.m_Kind == CONTACT_PLAYER_WAYPOINT || entry.m_Kind == CONTACT_BEST_PATH_WAYPOINT)
            {
                colour = g_NNPaletteViolet;
            }
            else
            {
                unsigned long repColour = 0;
                HUDReputationColor(&repColour, player, entry.Object());   // FUN_0045a4e0
                colour = repColour;
                if ((colour & 0xffffff) == (g_NNPaletteWhite & 0xffffff))
                {
                    CShip const* const ship = AsShip(obj->Cobject());
                    if (ship != nullptr && ship->m_IsPlayer == 0)
                    {
                        int const vibe = (int)ship->m_VibeID;
                        unsigned group = 0;
                        if (Reputation::Vibe::GetAffiliation(vibe, group, false) != 0 ||
                            group == 0xffffffff)
                        {
                            m_Dirty = 1;
                            ++it;
                            continue;
                        }
                    }
                }
            }
            if (target != 0)
            {
                colour = g_NNPaletteAmber;
            }
            else
            {
                Vector ray;
                ContactCursorRay(&ray, false);
                if ((m_Icons[row]->HitTest(&ray) || m_RangeTexts[row]->HitTest(&ray) ||
                     m_NameTexts[row]->HitTest(&ray)) &&
                    !HUDIsMousePickBlocked())
                {
                    unsigned long pulsed = 0;
                    NNUIPulseBlendFromARGB(&pulsed, colour);   // FUN_00561f20
                    colour = pulsed;
                }
            }
            m_Icons[row]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
            m_RangeTexts[row]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
            m_NameTexts[row]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
            ++row;
            if (row >= 8)
            {
                break;
            }
            ++it;
        }

        SwapRowLabels(this);
        CWinControl::Draw();                          // FUN_005a0760
        SwapRowLabels(this);
        PostDraw();                                  // slot 39 (+0x9c)
        return;
    }

    // Lay the rows out again.
    g_ContactListLastScroll = (int)m_ScrollPos;
    bool refreshNames = false;
    if (m_NameRefreshTimer > NAME_REFRESH_SECONDS)
    {
        m_NameRefreshTimer = 0.0f;
        refreshNames = true;
    }

    int row = 0;
    while (it != m_Contacts.end())
    {
        m_Icons[row]->m_Flags = (unsigned char)(m_Icons[row]->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
        m_RangeTexts[row]->m_Flags = (unsigned char)(m_RangeTexts[row]->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
        m_NameTexts[row]->m_Flags = (unsigned char)(m_NameTexts[row]->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);

        HUDContactEntry& entry = *it;
        IObjRW* const obj = entry.Object();
        if (obj == nullptr && entry.m_Kind != CONTACT_PLAYER_WAYPOINT &&
            entry.m_Kind != CONTACT_BEST_PATH_WAYPOINT)
        {
            m_Dirty = 1;
            ++it;
            continue;
        }
        CClientGameobj* const gameobj = static_cast<CClientGameobj*>(obj);

        // The range text -- metres under 2000, "N.NK" under 10000, "NK" under 99999, else
        // ids 0x3ce. FUN_00402180 is _vsnprintf into 0x2000 chars.
        int const metres = (int)entry.m_Distance;
        char rangeText[0x2000];
        CNNTextControl* const rangeControl = m_RangeTexts[row];
        if (metres < 2000)
        {
            _snprintf(rangeText, 0x2000, "%d", metres);
            rangeControl->SetNumberText(rangeText);      // FUN_0058a580
        }
        else if (metres < 10000)
        {
            _snprintf(rangeText, 0x2000, "%d.%dK", metres / 1000, (metres % 1000) / 100);
            rangeControl->SetNumberText(rangeText);
        }
        else if (metres < 99999)
        {
            _snprintf(rangeText, 0x2000, "%dK", metres / 1000);
            rangeControl->SetNumberText(rangeText);
        }
        else
        {
            m_RangeTexts[row]->SetProperty(TEXT_PROP_SET_IDS, 0x3ce, 0);
        }

        // The name.
        wchar_t name[0x100];
        name[0] = 0;
        unsigned char named = 0;
        bool skipRow = false;
        CShip const* labelShip = nullptr;  // the ship label path
        bool simpleLabel = false;         // the HudSmall label path
        if (obj == nullptr)
        {
            if (entry.m_Kind == CONTACT_PLAYER_WAYPOINT)
            {
                // "waypoint N" (ids 0x444 as the format), or ids 0x442.
                if (entry.m_Index < GetPlayerWaypointCountRetail())
                {
                    PlayerWaypointRecord* const record = GetPlayerWaypointRetail(entry.m_Index);
                    wchar_t format[0x40];
                    GetIDsStringWWithRawFallback(IDS_CONTACT_PLAYER_WAYPOINT_N, format, 0x40);
                    swprintf(name, 0x100, format, record->autoID);
                }
                else
                {
                    GetIDsStringWWithRawFallback(IDS_WAYPOINT, name, 0xff);
                }
            }
            else if (entry.m_Kind == CONTACT_BEST_PATH_WAYPOINT)
            {
                GetIDsStringWWithRawFallback(IDS_MISSION_WAYPOINT, name, 0xff);
            }
            else
            {
                wcscat(name, L"???");                    // DAT_005d0214
            }
        }
        else if (gameobj->GetFlag3IfSurfaceWidthUnchanged() &&
                 !(refreshNames && entry.m_Kind == CONTACT_TRADE_LANE))
        {
            // The object's label is still good (retail still appends "???").
            m_RowLabels[row] = gameobj->GetFontString48();
            wcscat(name, L"???");
        }
        else
        {
            CObject const* const object = obj->Cobject();
            CShip const* const ship = AsShip(object);
            if (ship != nullptr)
            {
                // A ship. Retail calls cobject() a second time to narrow it to a CSimple.
                CSimple const* const simple = AsSimple(obj->Cobject());
                int const vibe = (int)ship->m_VibeID;
                bool ownPlayer = false;
                if (ship->m_IsPlayer == 0 && entry.m_WatchListed == 0)
                {
                    // An NPC -- faction short name, then the pilot's FmtStr name, or else the
                    // ship type's name.
                    unsigned shortName = 0;
                    unsigned group = 0;
                    if (Reputation::Vibe::GetAffiliation(vibe, group, false) == 0)
                    {
                        shortName = Reputation::GetShortName(group);
                    }
                    FmtStr nameA;
                    FmtStr nameB;
                    wchar_t const* display = nullptr;
                    if (Reputation::Vibe::GetName(vibe, nameA, nameB, display) == 0 &&
                        nameA.m_MadLibID == 0 && nameB.m_MadLibID != 0)
                    {
                        if (IsShortNameShown(shortName))
                        {
                            wchar_t faction[0x80];
                            IDsInto(shortName, faction, 0x80);
                            wcscat(name, faction);
                            wcscat(name, L" - "); // DAT_005d01f4
                        }
                        wchar_t pilot[0xff];
                        FmtStrSprintf(&nameB, pilot, 0xff);
                        wcscat(name, pilot);
                        named = 1;
                    }
                    else
                    {
                        if (IsShortNameShown(shortName))
                        {
                            wchar_t faction[0x80];
                            IDsInto(shortName, faction, 0x80);
                            wcscat(name, faction);
                            if (wcslen(name) == 1 && name[0] == L' ')
                            {
                                name[0] = 0;
                            }
                            else
                            {
                                named = 1;
                            }
                        }
                        if (simple != nullptr)
                        {
                            if (named != 0)
                            {
                                wcscat(name, L" - ");
                            }
                            wchar_t typeName[0x80];
                            IDsInto(GetObjectIDsName(simple), typeName, 0x80); // FUN_005472a0
                            wcscat(name, typeName);
                        }
                    }
                }
                else
                {
                    // A player (or a watched NPC).
                    if (entry.m_WatchListed != 0)
                    {
                        unsigned group = 0;
                        if (Reputation::Vibe::GetAffiliation(vibe, group, false) == 0)
                        {
                            unsigned const shortName = Reputation::GetShortName(group);
                            if (IsShortNameShown(shortName))
                            {
                                wchar_t faction[0x80];
                                IDsInto(shortName, faction, 0x80);
                                wcscat(name, faction);
                                if (wcslen(name) == 1 && name[0] == L' ')
                                {
                                    name[0] = 0;
                                }
                                else
                                {
                                    wcscat(name, L" - ");
                                    named = 1;
                                }
                            }
                        }
                    }
                    if (player != nullptr && entry.m_ID == player->GetID())
                    {
                        wcscat(name, GetPlayerCharacterNameRetail());   // DAT_006732f0
                        ownPlayer = true;
                    }
                    else
                    {
                        FmtStr nameA;
                        FmtStr nameB;
                        wchar_t const* display = nullptr;
                        if (Reputation::Vibe::GetName(vibe, nameA, nameB, display) == 0)
                        {
                            wcscat(name, display);
                            named = 1;
                        }
                    }
                }
                if (ownPlayer || named != 0)
                {
                    labelShip = ship;
                }
            }

            if (labelShip == nullptr)
            {
                // Not a ship, or a ship without a name.
                int const kind = entry.m_Kind;
                if (kind == CONTACT_SHIP || kind == CONTACT_FREIGHTER || kind == CONTACT_TRANSPORT)
                {
                    skipRow = true;
                }
                else
                {
                    CSimple const* const simple = AsSimple(obj->Cobject());
                    if (simple == nullptr)
                    {
                        if (named == 0)
                        {
                            wcscat(name, L"???");
                        }
                    }
                    else if (kind == CONTACT_NOMAD && (simple->m_TypeBits & OBJ_SHIP_MASK) != 0)
                    {
                        skipRow = true;
                    }
                    else if (HUDIsUnvisitedSolar(simple))
                    {
                        // An unvisited solar shows its type only.
                        wchar_t typeName[0x80];
                        IDsInto(HUDObjectTypeIDs(simple), typeName, 0x80); // FUN_004d4d50
                        wcscat(name, typeName);
                    }
                    else
                    {
                        if ((simple->m_TypeBits & OBJ_TRADELANE_RING) != 0)
                        {
                            // A trade lane ring -- the location caption.
                            HUDWideText caption;
                            caption.m_Text = nullptr;
                            caption.m_Capacity = 0;
                            if (HUDBuildObjectCaption(simple, &caption, CAPTION_LOCATION, false)) // FUN_004e8100
                            {
                                wcscpy(name, caption.m_Text);
                            }
                            else
                            {
                                wchar_t idsName[0x80];
                                IDsInto(GetObjectIDsName(simple), idsName, 0x80);
                                wcscat(name, idsName);
                            }
                            if (caption.m_Text != nullptr)
                            {
                                free(caption.m_Text);
                                caption.m_Text = nullptr;
                                caption.m_Capacity = 0;
                            }
                        }
                        else
                        {
                            wchar_t idsName[0x80];
                            IDsInto(GetObjectIDsName(simple), idsName, 0x80);
                            wcscat(name, idsName);
                        }
                        simpleLabel = true;
                    }
                }
            }
        }
        if (skipRow)
        {
            ++it;
            continue;
        }
        if (labelShip != nullptr)
        {
            m_RowLabels[row] = ApplyRowLabel(gameobj, labelShip->m_IsPlayer != 0 ? m_PlayerNameFont
                                                                               : m_HUDSmallFont,
                                           name);
        }
        else if (simpleLabel)
        {
            m_RowLabels[row] = ApplyRowLabel(gameobj, m_HUDSmallFont, name);
        }

        // The name text -- other players' names in PlayerName, dropped a little; everything
        // else in HudSmall at the rest offset.
        CNNTextControl* const nameText = m_NameTexts[row];
        if (entry.m_Kind == CONTACT_OTHER_PLAYER || entry.m_Kind == CONTACT_GROUP_MEMBER)
        {
            if (m_RowLabels[row] == nullptr)
            {
                nameText->SetFont(m_PlayerNameFont);        // FUN_0058a740
            }
            nameText->m_Offset = nameText->m_HomeOffset;
            nameText->m_Offset.y =
                (float)((double)nameText->m_Offset.y - GROUP_NAME_DROP);
        }
        else
        {
            if (m_RowLabels[row] == nullptr)
            {
                nameText->SetFont(m_HUDSmallFont);
            }
            nameText->m_Offset = nameText->m_HomeOffset;
        }
        nameText->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&nameText->m_Offset), 0);
        if (m_RowLabels[row] == nullptr)
        {
            m_NameTexts[row]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(name), 0);
        }

        unsigned char const target = IsEntryTarget(&entry, playerTargetID, m_FilterMode != CONTACT_FILTER_ALL) ? 1 : 0;
        ButtonMontageTile* tile = m_Tiles[entry.m_Kind];
        char const* path = g_ContactIconPaths[entry.m_Kind];
        if (obj != nullptr && HUDCommIsWatchedObjectID(obj->GetID()))
        {
            tile = m_ChatTile;
            path = g_ContactChatIconPath;
        }
        char meshPath[0x100];
        m_Icons[row]->SetProperty(WIN_PROP_GET_MESH_PATH, reinterpret_cast<uintptr_t>(meshPath), 0x100);
        if (strcmp(meshPath, path) != 0)
        {
            m_Icons[row]->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(path), 0);
            m_Icons[row]->m_MontageTile = tile;
        }

        // The colour (no faction test in this pass).
        unsigned long colour = g_NNPaletteCyan;
        if (entry.m_Kind == CONTACT_PLAYER_WAYPOINT || entry.m_Kind == CONTACT_BEST_PATH_WAYPOINT)
        {
            colour = g_NNPaletteViolet;
        }
        else
        {
            unsigned long repColour = 0;
            HUDReputationColor(&repColour, player, entry.Object());
            colour = repColour;
        }
        if (target != 0)
        {
            colour = g_NNPaletteAmber;
        }
        else
        {
            Vector ray;
            ContactCursorRay(&ray, true);
            if ((m_Icons[row]->HitTest(&ray) || m_RangeTexts[row]->HitTest(&ray) ||
                 m_NameTexts[row]->HitTest(&ray)) &&
                !HUDIsMousePickBlocked())
            {
                unsigned long pulsed = 0;
                NNUIPulseBlendFromARGB(&pulsed, colour);
                colour = pulsed;
            }
        }
        m_Icons[row]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
        m_RangeTexts[row]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
        m_NameTexts[row]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
        m_Icons[row]->SetProperty(WIN_PROP_TOOL_TIP, g_ContactTooltipIDs[entry.m_Kind], 0);
        ++row;
        if (row >= 8)
        {
            break;
        }
        ++it;
    }

    // The rows past the end are hidden.
    for (int hidden = row; hidden < 8; ++hidden)
    {
        m_RangeTexts[hidden]->m_Flags = (unsigned char)(m_RangeTexts[hidden]->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        m_NameTexts[hidden]->m_Flags = (unsigned char)(m_NameTexts[hidden]->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        m_Icons[hidden]->m_Flags = (unsigned char)(m_Icons[hidden]->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
    }

    m_Scroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)((int)m_Contacts.size() - 1));

    SwapRowLabels(this);
    CWinControl::Draw();
    SwapRowLabels(this);
    PostDraw();
}

namespace
{
    // DAT_00674910; see the header for the factory's retail functions.
    CHudfactory<CHUD_ContactList> g_HUDContactListFactory("ContactList");
}
