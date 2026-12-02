// The nav map's per-frame work: slot 11 Update and the helpers only it reaches. See nn_navmap.h.
//
// Retail: freelancer.exe, Client\Interface\NeuroNet\NavMap.cpp, class NeuroNetNavMap.

#include "NeuroNet/NavMap/nn_navmap.h"
#include "NeuroNet/Missions/best_path.h"              // BestPath* (FUN_004c4fb0 / 4ff0 / 5530 / 52d0 / 58e0)
#include "Interface/cargo_bar_control.h"      // ToolTipHoverInit / SetCaption
#include "Core/player_state.h" // GetPlayerStarSystemIDRetail / BaseId / LastPosition
#include "Common/Graphics/client_mesh_load.h"       // CClientMeshHolder::LoadFromPath (FUN_0059ec80)
#include "Core/globals.h"                // GetClientFrameTimeCapped (FUN_0042d680)
#include "Space/HUD/hud_element_list.h"       // HUDVectorAngle (FUN_0053eb10)
#include "Common/Fonts/ids_strings.h"            // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Common/mouse.h"          // GetClientSoftwareCursor, GetClientMouseButtons
#include "Network/login_mgr.h"              // g_Server (DAT_0067ecd0)
#include "Interface/ui_sounds.h"           // PlayOrRewindUISoundSlot (FUN_005645c0)
#include "Space/Environment/mission_created_solars.h" // FindMissionCreatedSolar (FUN_00476fe0)
#include "NeuroNet/Economy/nn_inventory.h"           // IsPlayerDockedRetail (FUN_004c4810)
#include "NeuroNet/Controls/nn_text_scratch.h"        // g_NNTextScratchB (DAT_0066fc60), capacity DAT_006119f8
#include "NeuroNet/Controls/nn_tooltip.h"             // FUN_004be2d0 / FUN_004be2f0 / FUN_004be370
#include "NeuroNet/Controls/nn_ui_pulse.h"            // g_NNPaletteCyan / _679b80
#include "Space/player_spawn.h"           // waypoints (FUN_004c4690 / 46a0), GetPlayerConnectionID
#include "Space/Cameras/space_camera.h"           // CSpaceCamera, AsCamera, FUN_0040f8c0 / FUN_0040fb80
#include "Interface/tooltip_hover.h"
#include "Interface/win3d.h"                  // Win3DGetMouseRay / Win3DGetCamera / FUN_00423b90
#include "X86Math/X86Math.h"                // Transform, Vector, Matrix, CI3DMathEngine
#include "Common/Csys.h"            // Acquire3DMathEngine (FUN_005b73e0)
#include "Common/CmnMisc.h"            // Geometry::Sphere
#include "Common/Reputation.h"      // Reputation::Vibe::GetAffiliation / GetName
#include "Server/Pub.h"          // IServer
#include "Common/Text.h"            // FmtStr
#include "Common/Universe.h"
#include "DALib/DALib.h"                  // DALib::g_Engine / g_Data
#include "EngBase/EngBase.h"         // IEngine

#include <io.h>                     // _access
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>                // CharUpperW (FUN_005b74d9)

namespace
{
    // DAT_005c7f68 -- 1/255 as the float 0x3b808081.
    float const NAV_MAP_INV255 = 0.003921568859368563f;
    // DAT_005d1494 -- 0.001f.
    float const NAV_MAP_MILLI = 0.001f;
    // DAT_005d3f50 (double) -- the pulse's swing of +0x3c.
    double const NAV_MAP_PULSE_SWING = 1000.0;
    // DAT_005d3f08 / DAT_005d3f0c.
    float const NAV_MAP_PULSE_ALPHA_SCALE = 64.0f;
    float const NAV_MAP_PULSE_BASE = 191.0f;

    float NavMapByteToUnit(unsigned char value)
    {
        // Times DAT_005c7f68 (1/255), rounded to float once.
        return static_cast<float>(static_cast<double>(value) * NAV_MAP_INV255);
    }

    // DAT_005d3d34 / DAT_005d3d28 / DAT_005d3d24 -- the universe view's system-to-map scale.
    float const NAV_MAP_UNIVERSE_SCALE = 13333.3330078125f; // 0x46505555
    float const NAV_MAP_UNIVERSE_OFFSET = 100000.0f;
    float const NAV_MAP_UNIVERSE_LIFT = 5000.0f;
    // DAT_005d3d38 / DAT_005ca23c.
    float const NAV_MAP_RAD_TO_DEG = 57.2957763671875f; // 0x42652ee0 (not the nearest float)
    float const NAV_MAP_FULL_TURN = 360.0f;

    // DAT_005d3dc8 (double) -- the map plane's depth in front of the camera: a picking ray is
    // scaled to reach it.
    double const NAV_MAP_PLANE_DEPTH = -0.55;
    // DAT_005d3e6c -- the pick circles' margin.
    float const NAV_MAP_PICK_MARGIN = 1.0499999523162842f; // 0x3f866666
    // DAT_005ca220 -- a universe-view system's (Type bit 2) pick circle.
    float const NAV_MAP_SYSTEM_PICK_SCALE = 1.5f;
    // DAT_005d3f10 / DAT_005d1494 -- FUN_0049e890's cursor offsets.
    float const NAV_MAP_RAY_OFFSET_X = 0.0024999999441206455f; // 0x3b23d70a
    float const NAV_MAP_RAY_OFFSET_Y = 0.0010000000474974513f; // 0x3a83126f
    // DAT_005d3e44 -- the object tools close once the cursor moved this far (squared).
    float const NAV_MAP_TOOLS_CLOSE_DIST2 = 0.004999999888241291f; // 0x3ba3d70a
    // DAT_005d011c -- a hover tip's y offset below the cursor.
    float const NAV_MAP_HOVER_DROP = 0.029999999329447746f; // 0x3cf5c28f
    // DAT_005d3e68 / DAT_005d3e64 -- the edge a Kind 2 item (the player) is clamped to.
    float const NAV_MAP_EDGE = 112000.0f;
    // DAT_005c77f4 -- degrees to radians (float).
    float const NAV_MAP_DEG_TO_RAD = 0.01745329238474369f; // 0x3c8efa35
    // DAT_005c9800 / DAT_005d3e4c -- PlaceItems' mesh scale terms.
    float const NAV_MAP_SYSTEM_MESH_SCALE = 1.2000000476837158f; // 0x3f99999a
    float const NAV_MAP_MESH_SCALE = 60.0f;
    // FUN_00496600: the item's depth, an immediate 0xbf0ccccc -- one ulp short of
    // the nearest float to -0.55 (0xbf0ccccd), so it is spelled out.
    float const NAV_MAP_ITEM_DEPTH = -0.54999995231628418f; // 0xbf0ccccc
    // DAT_005c8a5c -- pi as a float.
    float const NAV_MAP_PI = 3.1415927410125732f; // 0x40490fdb
    // DAT_005d2edc -- a view switch's duration.
    float const NAV_MAP_SWITCH_SECONDS = 0.4000000059604645f; // 0x3ecccccd
    // DAT_005d3e40 -- the group-position poll period.
    float const NAV_MAP_GROUP_POLL_SECONDS = 30.0f;
    // 0x41000000 -- m_NoBestPathText's time on screen.
    float const NAV_MAP_NO_BEST_PATH_SECONDS = 8.0f;

    char const g_NavMapSpaceObjectsDir[] = "Interface\\NeuroNet\\NavMap\\NewNavMap\\SpaceObjects\\";
    char const g_NavMapSpaceObjectsMat[] =
        "Interface\\NeuroNet\\NavMap\\NewNavMap\\SpaceObjects\\spaceobjects.mat";

    // The universe / system / waypoint markers' tint (FUN_00496e50):
    // the palette colour's four bytes scaled by DAT_005c7f68 into the holder's user floats.
    void NavMapTintFromPalette(NavMapItem* item, unsigned long rgba)
    {
        unsigned char const* const bytes = reinterpret_cast<unsigned char const*>(&rgba);
        item->mesh.m_UserFloats[0] = NavMapByteToUnit(bytes[0]);
        item->mesh.m_UserFloats[1] = NavMapByteToUnit(bytes[1]);
        item->mesh.m_UserFloats[2] = NavMapByteToUnit(bytes[2]);
        item->mesh.m_UserFloats[4] = NavMapByteToUnit(bytes[3]);
    }

    // FUN_00496600: a Kind 2 item's mesh swapped for Name (the holder
    // released through FUN_0059eee0, then "...\SpaceObjects\" Name ".3db" loaded when the file
    // exists).
    void NavMapReloadItemMesh(NavMapItem* item, char const* name)
    {
        item->mesh.ReleaseWithAnim(); // FUN_0059eee0
        char path[0x104];
        strcpy(path, g_NavMapSpaceObjectsDir);
        strcat(path, name);
        strcat(path, ".3db");
        char fullPath[0x104];
        GetFileSysPath(fullPath, path, DALib::g_Data);
        if (_access(fullPath, 0) == -1)
            return;
        item->mesh.LoadFromPath(path, g_NavMapSpaceObjectsMat, true);
    }

    // The hover tip Update feeds (inlined four times there): the cursor's
    // ray point 0.03 lower, no extents, live; the ToolTip's current tip (FUN_004be2f0, a
    // scratch record built with FUN_004144b0 / FUN_004963a0 and torn down by FUN_00444ee0)
    // keeps its position when it shows the same ids; then FUN_004be370.
    void NavMapPlaceHoverAtCursor(ToolTipHoverInfo* record)
    {
        Vector ray;
        Win3DGetMouseRay(&ray); // FUN_0059da70
        record->m_WorldPos[0] = ray.x;
        record->m_WorldPos[1] = (float)((double)ray.y -
                                                 (double)NAV_MAP_HOVER_DROP);
        record->m_WorldPos[2] = ray.z;
        record->m_HalfExtents[0] = 0.0f;
        record->m_HalfExtents[1] = 0.0f;
        record->m_HalfExtents[2] = 0.0f;
        record->m_Live = 1;
    }

    void NavMapSubmitHover(ToolTipHoverInfo* record)
    {
        ToolTipHoverInfo current;          // caption null + FUN_004144b0
        current.Reset();        // FUN_004963a0
        if (NNToolTipReadHover(&current) && current.m_IDsAlt == record->m_IDsAlt)
        {
            record->m_WorldPos[0] = current.m_WorldPos[0];
            record->m_WorldPos[1] = current.m_WorldPos[1];
            record->m_WorldPos[2] = current.m_WorldPos[2];
        }
        NNToolTipFeedHover(record); // FUN_004be370
        // FUN_00444ee0 on Current: ~ToolTipHoverInfo.
    }

    // The system name the nav map shows (InitialShow, Update twice): FUN_004347e0 into DAT_0066fc60, CharUpperW, property 0x1d; the hidden
    // systems (and none) show ids 0x62a.
    void NavMapShowSystemName(CWinControl* text, Universe::ISystem const* system,
                              unsigned const* skipSystemIDs)
    {
        bool hidden = system == nullptr;
        if (!hidden)
        {
            unsigned const id = system->GetID();
            for (int index = 0; index < 4; ++index)
            {
                if (skipSystemIDs[index] == id)
                {
                    hidden = true;
                    break;
                }
            }
        }
        if (hidden)
        {
            text->SetProperty(TEXT_PROP_SET_IDS, 0x62a, 0);
            return;
        }
        GetIDsStringWWithRawFallback((unsigned)system->GetStridName(), g_NNTextScratchB,
                                     g_NNTextScratchCapacity);
        CharUpperW(g_NNTextScratchB); // FUN_005b74d9
        text->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
    }
}

// ----------------------------------------------------------------------------------------
// Positions
// ----------------------------------------------------------------------------------------

Vector* NavMapBasePosition(Vector* out, unsigned baseID, unsigned systemID)
{
    // FUN_0048d780 (cdecl) -- FUN_00491e10 without the cache.
    Universe::ISystem const* const system = Universe::GetSystem(systemID);
    if (system != nullptr)
    {
        Universe::SystemObject object;
        object.nickname.length = 0;
        object.nickname.data[0] = '\0';
        object.reputation.length = 0;
        object.reputation.data[0] = '\0';
        object.nextRing.length = 0;
        object.nextRing.data[0] = '\0';
        object.prevRing.length = 0;
        object.prevRing.data[0] = '\0';
        unsigned const count = (unsigned)system->GetObjectCount();
        for (unsigned index = 0; index < count; ++index)
        {
            if (!system->GetSystemObject(index, &object))
                continue;
            if (object.dockWith != baseID)
                continue;
            *out = object.pos;
            return out;
        }

        // A base a mission created.
        Vector pos;
        int idsInfo;
        if (FindMissionCreatedSolar(baseID, &pos, &idsInfo))
        {
            *out = pos;
            return out;
        }
    }
    *out = {0.0f, 0.0f, 0.0f};
    return out;
}

Vector* CNeuroNetNavMap::CachedBasePosition(Vector* out, unsigned baseID,
                                          Universe::ISystem const* system)
{
    // FUN_00491e10.
    if (m_CachedObjectID == baseID)
    {
        *out = m_CachedObjectPosition;
        return out;
    }

    if (system != nullptr)
    {
        Universe::SystemObject object;
        object.nickname.length = 0;
        object.nickname.data[0] = '\0';
        object.reputation.length = 0;
        object.reputation.data[0] = '\0';
        object.nextRing.length = 0;
        object.nextRing.data[0] = '\0';
        object.prevRing.length = 0;
        object.prevRing.data[0] = '\0';
        unsigned const count = (unsigned)system->GetObjectCount();
        for (unsigned index = 0; index < count; ++index)
        {
            if (!system->GetSystemObject(index, &object))
                continue;
            if (object.dockWith != baseID)
                continue;
            m_CachedObjectPosition = object.pos;
            m_CachedObjectID = baseID;
            *out = object.pos;
            return out;
        }

        // A base a mission created -- not cached.
        Vector pos;
        int idsInfo;
        if (FindMissionCreatedSolar(baseID, &pos, &idsInfo))
        {
            *out = pos;
            return out;
        }
    }
    *out = {0.0f, 0.0f, 0.0f};
    return out;
}

void CNeuroNetNavMap::PlayerMapPosition(Vector* outPos, float* outHeading)
{
    // FUN_00491be0.
    if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE)
    {
        // The universe view -- the player's system's map position, not
        // scaled by m_SystemScale.
        *outPos = {0.0f, 0.0f, 0.0f};
        *outHeading = 0.0f;
        for (Universe::ISystem* system = Universe::GetFirstSystem(); system != nullptr;
             system = Universe::GetNextSystem())
        {
            if (system->GetID() != GetPlayerStarSystemIDRetail())
                continue;
            Vector const* const pos = system->GetPos();
            *outPos = *pos;
            outPos->z = (float)((double)outPos->y *
                                               (double)NAV_MAP_UNIVERSE_SCALE -
                                           (double)NAV_MAP_UNIVERSE_OFFSET);
            outPos->y = 0.0f;
            outPos->x = (float)((double)outPos->x *
                                               (double)NAV_MAP_UNIVERSE_SCALE -
                                           (double)NAV_MAP_UNIVERSE_OFFSET);
            outPos->z = (float)((double)outPos->z +
                                           (double)NAV_MAP_UNIVERSE_LIFT);
            return;
        }
        return;
    }

    // The system view -- the player's last position.
    float const* const lastPos = GetPlayerLastPositionRetail();
    *outPos = {lastPos[0], lastPos[1], lastPos[2]};
    *outHeading = 0.0f;

    if (IsPlayerDockedRetail())
    {
        // Docked -- the base's solar (FUN_00491e10). The base is read
        // through IBase slot 0 (its nickname id).
        Universe::IBase const* const base = Universe::GetBase(GetPlayerBaseIDRetail());
        if (base != nullptr)
        {
            Universe::ISystem const* const system =
                Universe::GetSystem(GetPlayerStarSystemIDRetail());
            Vector pos;
            Vector const* const result = CachedBasePosition(&pos, base->m_NicknameID, system);
            *outPos = *result;
        }
    }
    else
    {
        // In space -- the heading from the orientation's third column
        // (m[0][2], m[2][2]) normalised, in degrees, wrapped into [0, 360).
        float const* const orientation = GetPlayerLastOrientationRetail();
        double const a = (double)orientation[2];
        double const b = (double)orientation[8];
        double const invLength = 1.0 / sqrt(b * b + a * a);
        float const x = (float)(a * invLength);
        float const y = (float)(b * invLength);
        double heading =
            -(double)HUDVectorAngle(x, y) * (double)NAV_MAP_RAD_TO_DEG;
        *outHeading = (float)heading;
        // x87: only "less than 0" enters the loop (the compare runs on the
        // unrounded value).
        if (heading < 0.0)
        {
            do
            {
                heading += (double)NAV_MAP_FULL_TURN;
            } while (heading < 0.0);
            *outHeading = (float)heading;
        }
        // x87: greater or equal (not unordered) enters the loop.
        double wrapped = (double)(*outHeading);
        if (wrapped >= (double)NAV_MAP_FULL_TURN)
        {
            do
            {
                wrapped -= (double)NAV_MAP_FULL_TURN;
            } while (wrapped >= (double)NAV_MAP_FULL_TURN);
            *outHeading = (float)wrapped;
        }
    }

    // Scaled by the system's m_NavMapScale.
    double const scale = (double)m_SystemScale;
    outPos->x = (float)(scale * (double)outPos->x);
    outPos->y = (float)(scale * (double)outPos->y);
    outPos->z = (float)(scale * (double)outPos->z);
}

// ----------------------------------------------------------------------------------------
// Item pulse
// ----------------------------------------------------------------------------------------

void CNeuroNetNavMap::AnimateItems()
{
    // FUN_004a1710.
    float const dt = static_cast<float>(GetClientFrameTimeCapped());

    // The highlight timer. x87: the re-arm is skipped when the
    // timer is still greater than 0 (or unordered); <= 0 re-arms it.
    double const remaining = static_cast<double>(m_PulseTimer) - static_cast<double>(dt);
    m_PulseTimer = static_cast<float>(remaining);
    if (remaining <= 0.0)
    {
        int const delay = rand() * 0x7d0 / 0x8000 + 0x64;
        int const itemCount = (int)m_Items.size();
        m_PulseTimer = static_cast<float>(static_cast<double>((unsigned)delay) *
                                            static_cast<double>(NAV_MAP_MILLI) +
                                        static_cast<double>(m_PulseTimer));
        m_PulseIndex = rand() * itemCount * 3 / 0x8000;
    }

    int index = 0;
    for (std::list<NavMapItem*>::iterator it = m_Items.begin(); it != m_Items.end(); ++it, ++index)
    {
        NavMapItem* const item = *it;
        if (item->shown == 0 || item->kind != NAV_MAP_ITEM_SOLAR)
            continue;

        // The phase advances and wraps while it is above 1 (the compare
        // runs on the unrounded sum; only the final value is stored).
        double phase = static_cast<double>(dt) * static_cast<double>(item->pulseRate) +
                       static_cast<double>(item->pulsePhase);
        item->pulsePhase = static_cast<float>(phase);
        if (phase > 1.0)
        {
            do
            {
                phase -= 1.0;
            } while (phase > 1.0);
            item->pulsePhase = static_cast<float>(phase);
        }

        // A triangle wave, 0 -> 1 -> 0 over one phase (x87:
        // only "less than 0.5" keeps the phase itself).
        double tri;
        if (item->pulsePhase < 0.5f)
            tri = static_cast<double>(item->pulsePhase);
        else
            tri = 1.0 - static_cast<double>(item->pulsePhase);
        double const wave = tri + tri;

        item->size =
            static_cast<float>(NAV_MAP_PULSE_SWING * wave + static_cast<double>(item->restSize));

        // Alpha = min(level * 4, 255), 255 for the highlighted item;
        // the tint = level + 191 (truncated to a byte).
        int const level = static_cast<int>(wave * static_cast<double>(NAV_MAP_PULSE_ALPHA_SCALE));
        int alpha = level * 4;
        if (alpha > 0xff)
            alpha = 0xff;
        int const tint =
            static_cast<int>(static_cast<double>(level) + static_cast<double>(NAV_MAP_PULSE_BASE));
        if (m_PulseIndex != index)
            alpha = 0xff;
        unsigned char const tintByte = (unsigned char)tint;
        unsigned char const alphaByte = (unsigned char)alpha;

        float* const colour = item->mesh.m_UserFloats;
        switch (item->variant)
        {
        case 0:
            // Red full, green / blue the tint.
            colour[0] = 1.0f;
            colour[1] = NavMapByteToUnit(tintByte);
            colour[2] = colour[1];
            colour[4] = NavMapByteToUnit(alphaByte);
            break;
        case 1:
            // Green full.
            colour[1] = 1.0f;
            colour[0] = NavMapByteToUnit(tintByte);
            colour[2] = colour[0];
            colour[4] = NavMapByteToUnit(alphaByte);
            break;
        case 2:
            // Blue full.
            colour[2] = 1.0f;
            colour[0] = NavMapByteToUnit(tintByte);
            colour[1] = colour[0];
            colour[4] = NavMapByteToUnit(alphaByte);
            break;
        case 3:
            // Green and blue full.
            colour[1] = 1.0f;
            colour[2] = 1.0f;
            colour[0] = NavMapByteToUnit(tintByte);
            colour[4] = NavMapByteToUnit(alphaByte);
            break;
        case 4:
        {
            // {0xff, tint, 0xff, alpha} packed (FUN_004a1ad0), then every byte
            // scaled back (so red / blue are 255 * (1/255), not a literal 1.0).
            unsigned char const rgba[4] = {0xff, tintByte, 0xff, alphaByte};
            colour[0] = NavMapByteToUnit(rgba[0]);
            colour[1] = NavMapByteToUnit(rgba[1]);
            colour[2] = NavMapByteToUnit(rgba[2]);
            colour[4] = NavMapByteToUnit(rgba[3]);
            break;
        }
        case 5:
        {
            // {0xff, 0xff, tint, alpha} (FUN_004a1ad0).
            unsigned char const rgba[4] = {0xff, 0xff, tintByte, alphaByte};
            colour[0] = NavMapByteToUnit(rgba[0]);
            colour[1] = NavMapByteToUnit(rgba[1]);
            colour[2] = NavMapByteToUnit(rgba[2]);
            colour[4] = NavMapByteToUnit(rgba[3]);
            break;
        }
        case 6:
        {
            // {tint, tint, tint, alpha} (FUN_004a1ab0) through FUN_004a1af0.
            unsigned char const rgba[4] = {tintByte, tintByte, tintByte, alphaByte};
            item->mesh.SetColor(rgba);
            break;
        }
        default:
            // Above 6 -- untouched.
            break;
        }
    }
}

// ----------------------------------------------------------------------------------------
// Group positions (IClient slot 96)
// ----------------------------------------------------------------------------------------

void NavMapSetGroupPositions(void const* data, unsigned int size)
{
    // FUN_0048d8a0 (cdecl).
    g_NavMapGroupPositions.clear();

    // Retail ignores Size and never advances its record pointer inside the loop (0x0048d8dc
    // advances it once, the loop tail 0x0048d991 does not), so the FIRST record is stored Count
    // times. The port walks the records, and so bounds Count by the records Size holds.
    if (size < sizeof(int))
        return;
    int count = 0;
    memcpy(&count, data, sizeof(count));
    unsigned int const maxCount =
        (unsigned int)((size - sizeof(int)) / sizeof(NavMapGroupMember));
    if (count > 0 && (unsigned int)count > maxCount)
        count = (int)maxCount;
    NavMapGroupMember const* record = reinterpret_cast<NavMapGroupMember const*>(
        static_cast<unsigned char const*>(data) + sizeof(int));
    double const NEAR_ORIGIN = 128.0; // DAT_005d2ee0 (double)
    for (int index = 0; index < count; ++index, ++record)
    {
        NavMapGroupMember member;
        if (record->baseID != 0)
        {
            // Docked -- the base's position (FUN_0048d780). The member is kept unless all three
            // components lie within 128 of the origin (an unordered compare keeps it).
            Vector pos;
            NavMapBasePosition(&pos, record->baseID, record->systemID);
            if ((fabs((double)pos.x) < NEAR_ORIGIN) &&
                (fabs((double)pos.y) < NEAR_ORIGIN) &&
                (fabs((double)pos.z) < NEAR_ORIGIN))
                continue;

            member.pos = pos;
            member.baseID = record->baseID;
            member.systemID = record->systemID;
            member.repID = record->repID;
            g_NavMapGroupPositions.push_back(member); // FUN_004a3680(last, 1, &rec)
            continue;
        }

        // In space -- the record's own position under the same 128.0 test.
        if ((fabs((double)record->pos.x) < NEAR_ORIGIN) &&
            (fabs((double)record->pos.y) < NEAR_ORIGIN) &&
            (fabs((double)record->pos.z) < NEAR_ORIGIN))
            continue;

        member.pos = record->pos;
        member.baseID = 0;
        member.systemID = record->systemID;
        member.repID = record->repID;
        g_NavMapGroupPositions.push_back(member);
    }
}

int CNeuroNetNavMap::GroupMemberAt(Vector const* mapPos)
{
    // FUN_004a21f0.
    if (SinglePlayer())
        return -1;
    int const count = (int)g_NavMapGroupPositions.size();

    // The pick radius m_ShipMarkerSize / max(m_ZoomScale / 2, 1) * 1.05, squared.
    double half = (double)m_ZoomScale * 0.5;
    if (half < 1.0)
        half = 1.0;
    double const radius =
        (double)m_ShipMarkerSize / half * (double)NAV_MAP_PICK_MARGIN;
    float const radius2 = (float)(radius * radius);

    for (int index = 0; index < count; ++index)
    {
        NavMapGroupMember const& member = g_NavMapGroupPositions[(size_t)index];
        if (member.systemID != m_CurrentSystem->GetID())
            continue;
        double const dx = (double)mapPos->x - (double)member.pos.x;
        double const dy = (double)mapPos->y - (double)member.pos.y;
        double const dz = (double)mapPos->z - (double)member.pos.z;
        if (dx * dx + dz * dz + dy * dy <= (double)radius2)
            return member.repID;
    }
    return -1;
}

// ----------------------------------------------------------------------------------------
// Picking
// ----------------------------------------------------------------------------------------

Universe::IZone const* NavMapZoneAt(Universe::ISystem const* system, float const* pos,
                                    unsigned char named, unsigned char info,
                                    unsigned char showAll)
{
    // FUN_004a1b50 (cdecl).
    ISpatialPartition* const tree = system->GetZoneTree();
    if (tree == nullptr)
        return nullptr;

    // A 0.1 sphere at Pos into a 0x800-slot result.
    Geometry::Sphere query;
    query.center = {pos[0], pos[1], pos[2]};
    query.radius = 0.1f;
    SpatialQueryResult result; // 0x2008 bytes on the stack, as retail's __chkstk frame
    result.capacity = 0x800;
    result.count = 0;
    if (SpatialFill(tree, &query, &result) == 0)
        return nullptr;

    Universe::IZone const* best = nullptr;
    float bestRadius = 1.0e20f; // 0x60ad78ec
    // Retail hands the caller's float[3] straight in as the Vector.
    Vector point;
    point = {pos[0], pos[1], pos[2]};
    for (unsigned index = 0; index < result.count; ++index)
    {
        Universe::IZone const* const zone =
            static_cast<Universe::IZone const*>(result.items[index]);
        if (named != 0 && zone->GetName() == 0)
            continue;
        if (info != 0 && zone->GetIDsInfo() == 0)
            continue;
        if (showAll == 0)
        {
            // The visit map's flags | the zone's own visit byte.
            unsigned char visitFlags = 0;
            GetPlayerVisitFlagsRetail(zone->GetID(), &visitFlags, 1, 0); // FUN_004c4da0
            unsigned char const visit = (unsigned char)(visitFlags | zone->GetVisit());
            if ((visit & VISIT_SHOWN) == 0)
                continue;
            if (info != 0 && (visit & 8) == 0)
                continue;
        }
        if (!zone->InZoneXZ(point, 0.0f))
            continue;
        // Only a strictly smaller radius wins.
        float const radius = zone->GetRadius();
        if (radius < bestRadius)
        {
            bestRadius = radius;
            best = zone;
        }
    }
    return best;
}

bool CNeuroNetNavMap::MapPointUnderCursor(Vector* outMapPos)
{
    // FUN_00492410. The cursor inside ScreenRect (x kept in double, y rounded to float). x87:
    // a negative (or unordered) offset is rejected, as is one at or past the size: the rect is
    // [0, size).
    int mouseX = 0;
    int mouseY = 0;
    GetClientSoftwareCursor(&mouseX, &mouseY, nullptr); // DAT_00616840 / DAT_00616844
    float const screenX = (float)mouseX;
    float const screenY = (float)mouseY;
    double const dx = (double)mouseX - (double)m_ScreenRectMin.x;
    float const dy = (float)((double)mouseY -
                                        (double)m_ScreenRectMin.y);
    if (!(dx >= 0.0) || !(dy >= 0.0f))
        return false;
    if (!(dx < (double)m_ScreenRectSize.x) || !(dy < m_ScreenRectSize.y))
        return false;

    if (m_ViewMode == NAV_MAP_VIEW_SYSTEM || m_ViewMode == NAV_MAP_VIEW_UNIVERSE)
    {
        // The camera ray to the map plane, then the map-frame fractions to
        // map units.
        Vector ray;
        AsCamera(&m_Camera)->Unproject(&ray, screenX, screenY);
        double const k = NAV_MAP_PLANE_DEPTH / (double)ray.z;
        double const a = (double)ray.x * k;
        double const b = (double)ray.y * k;
        float const v = (float)(-(b / ((double)m_MapSize.y * 0.5)));
        outMapPos->x = (float)(a / ((double)m_MapSize.x * 0.5) *
                                          (double)m_MapExtentX);
        outMapPos->y = 0.0f;
        outMapPos->z = (float)((double)v *
                                          (double)m_MapExtentZ);
        return true;
    }
    if (m_ViewMode != NAV_MAP_VIEW_SYSTEM_ZOOMED)
        return false;

    // Zoomed in -- the ray's point as fractions of the zoomed frame, less
    // the pan, back to map units.
    Vector ray;
    AsCamera(&m_Camera)->Unproject(&ray, screenX, screenY);
    double const k = NAV_MAP_PLANE_DEPTH / (double)ray.z;
    double const a = (double)ray.x * k;
    float const b = (float)((double)ray.y * k);
    double const u = a / ((double)m_MapSize.x * 0.5) * 0.5 + 0.5;
    double const v = -1.0 / ((double)m_MapSize.y * 0.5) * (double)b *
                         0.5 +
                     0.5;
    double const invZoom = 1.0 / (double)m_ZoomScale;
    float const zoomedX = (float)((double)m_MapSize.x * invZoom);
    float const zoomedY = (float)((double)m_MapSize.y * invZoom);
    float const fracX = (float)(u * (double)zoomedX);
    float const halfZoomedY = (float)((double)zoomedY * 0.5);
    double const localX = (double)fracX - (double)zoomedX * 0.5;
    float const localY = (float)(v * (double)zoomedY -
                                            (double)halfZoomedY);
    float const negPanY = -m_PanOffset.y;
    double const pannedX = localX - (double)m_PanOffset.x;
    double const pannedY = (double)localY - (double)negPanY;
    float const halfY = (float)((double)m_MapSize.y * 0.5);
    float const sumX = (float)((double)m_MapSize.x * 0.5 + pannedX);
    double const sumY = (double)halfY + pannedY;
    double const fracY = sumY / (double)m_MapSize.y;
    outMapPos->x = (float)(
        (((double)sumX / (double)m_MapSize.x) * 2.0 - 1.0) *
        (double)m_MapExtentX);
    outMapPos->y = 0.0f;
    outMapPos->z = (float)((fracY * 2.0 - 1.0) * (double)m_MapExtentZ);
    return true;
}

bool CNeuroNetNavMap::CursorRayPoint(Vector* outPoint)
{
    // FUN_0049e890 -- the same ScreenRect test as FUN_00492410.
    int mouseX = 0;
    int mouseY = 0;
    GetClientSoftwareCursor(&mouseX, &mouseY, nullptr);
    float const screenX = (float)mouseX;
    float const screenY = (float)mouseY;
    double const dx = (double)mouseX - (double)m_ScreenRectMin.x;
    float const dy = (float)((double)mouseY -
                                        (double)m_ScreenRectMin.y);
    if (!(dx >= 0.0) || !(dy >= 0.0f))
        return false;
    if (!(dx < (double)m_ScreenRectSize.x) || !(dy < m_ScreenRectSize.y))
        return false;

    // The cursor on the Win3D camera's near plane, turned by the camera
    // (a copy of its orientation, FUN_00423b90).
    CSpaceCamera const* const cam = Win3DGetCamera(); // DAT_0067dbf8
    Vector local;
    local.x = (float)(((double)screenX -
                                  (double)cam->m_ScreenCenterX) /
                                 (double)cam->m_XScale *
                                 (double)cam->m_ZNear);
    local.y = (float)(((double)screenY -
                                  (double)cam->m_ScreenCenterY) /
                                 (double)cam->m_YScale *
                                 (double)cam->m_ZNear);
    local.z = -cam->m_ZNear;
    Matrix orientation;
    orientation = cam->m_World;
    Vector turned;
    Win3DTransformByMatrix(turned, orientation, local);

    // Scaled onto this control's depth (Offset z + Position z), moved by
    // (0.0025, -0.001) and made relative to Offset + Position in x / y; z is the scaled ray's
    // own and then 0.
    double const k = ((double)m_Offset.z + (double)m_Position.z) /
                     (double)turned.z;
    float const x = (float)((double)turned.x * k);
    float const y = (float)((double)turned.y * k);
    double const z = k * (double)turned.z;
    double const originX = (double)m_Position.x + (double)m_Offset.x;
    float const originY = (float)((double)m_Offset.y +
                                             (double)m_Position.y);
    outPoint->x = (float)((double)x +
                                     (double)NAV_MAP_RAY_OFFSET_X);
    outPoint->y = (float)((double)y -
                                     (double)NAV_MAP_RAY_OFFSET_Y);
    outPoint->z = (float)z;
    outPoint->x = (float)((double)outPoint->x - originX);
    outPoint->y = (float)((double)outPoint->y -
                                     (double)originY);
    outPoint->z = 0.0f;
    return true;
}

NavMapItem* CNeuroNetNavMap::ItemAt(Vector const* mapPos, unsigned char skipWaypoints)
{
    // FUN_00496d40.
    for (std::list<NavMapItem*>::iterator it = m_Items.begin(); it != m_Items.end(); ++it)
    {
        NavMapItem* const item = *it;
        if (skipWaypoints != 0 && (item->kind == NAV_MAP_ITEM_WAYPOINT || item->kind == NAV_MAP_ITEM_BEST_PATH))
            continue;
        if (item->shown == 0)
            continue;

        // The distance in the XZ plane, squared.
        double const dx = (double)mapPos->x - (double)item->position.x;
        double const dz = (double)mapPos->z - (double)item->position.z;
        double const dist2 = dz * dz + dx * dx;

        // The pick radius -- a universe-view system's is 1.5 x; the markers
        // (Kind 2 / 3 / 4) shrink with the zoom (over max(m_ZoomScale / 2, 1)), the rest follow
        // m_SystemScale; then the 1.05 margin.
        double radius = (double)item->size;
        if ((item->type & OBJ_SUN) != 0)
            radius *= (double)NAV_MAP_SYSTEM_PICK_SCALE;
        if (item->kind == NAV_MAP_ITEM_PLAYER || item->kind == NAV_MAP_ITEM_WAYPOINT || item->kind == NAV_MAP_ITEM_BEST_PATH)
        {
            double half = (double)m_ZoomScale * 0.5;
            if (half < 1.0)
                half = 1.0;
            radius /= half;
        }
        else
        {
            radius *= (double)m_SystemScale;
        }
        radius *= (double)NAV_MAP_PICK_MARGIN;

        if (dist2 <= radius * radius)
            return item;
    }
    return nullptr;
}

// ----------------------------------------------------------------------------------------
// Waypoint markers
// ----------------------------------------------------------------------------------------

bool CNeuroNetNavMap::ResolveBestPathWaypoint(int index, Vector* outPos, unsigned* outSystem)
{
    // FUN_004a0800. The cached answer while the waypoint's hash matches.
    unsigned const hash = BestPathWaypointHash(index); // FUN_004c5530
    if (hash == m_CachedWaypointHash)
    {
        *outPos = m_CachedWaypointPos;
        *outSystem = m_CachedWaypointSystem;
        return true;
    }

    // The record is used without a null test, as in retail.
    FmtStr::Val const* token = BestPathGetWaypoint(index)->m_Marker.m_Head; // FUN_004c4ff0
    unsigned char systemKnown = 0;
    for (; token != nullptr; token = token->m_Next)
    {
        unsigned short const tag = token->m_TypeTag;
        if (tag == FmtStr::TAG_SYSTEM)
        {
            // 'S' -- the star system.
            *outSystem = token->value;
            systemKnown = 1;
            continue;
        }
        if (tag == FmtStr::TAG_NAV_MARKER)
        {
            // 'N' -- a nav marker: {system, ?, position}.
            FmtStr::NavMarker const* const marker = token->marker;
            *outSystem = marker->systemID;
            *outPos = marker->position;
            m_CachedWaypointPos = marker->position;
            m_CachedWaypointSystem = *outSystem;
            m_CachedWaypointHash = hash;
            return true;
        }
        if (tag != FmtStr::TAG_BASE)
            continue;

        // 'B' -- the base: the system object docking with it, searched in
        // the 'S' system (when one came first) and then, as retail's iterator runs on, in every
        // system after the first.
        unsigned const baseID = token->value;
        Universe::ISystem const* system = Universe::GetFirstSystem();
        if (systemKnown != 0)
            system = Universe::GetSystem(*outSystem);
        while (system != nullptr)
        {
            Universe::SystemObject object;
            object.nickname.length = 0;
            object.nickname.data[0] = '\0';
            object.reputation.length = 0;
            object.reputation.data[0] = '\0';
            object.nextRing.length = 0;
            object.nextRing.data[0] = '\0';
            object.prevRing.length = 0;
            object.prevRing.data[0] = '\0';
            unsigned const count = (unsigned)system->GetObjectCount();
            for (unsigned slot = 0; slot < count; ++slot)
            {
                if (!system->GetSystemObject(slot, &object))
                    continue;
                if (object.dockWith != baseID)
                    continue;
                *outPos = object.pos;
                *outSystem = system->GetID();
                m_CachedWaypointPos = *outPos;
                m_CachedWaypointSystem = *outSystem;
                m_CachedWaypointHash = hash;
                return true;
            }
            system = Universe::GetNextSystem();
        }
    }
    return false;
}

bool CNeuroNetNavMap::RefreshWaypointItems()
{
    // FUN_00496e50.
    unsigned char moved = 0;

    // One marker per player waypoint (created on first use).
    int const waypointCount = GetPlayerWaypointCountRetail(); // FUN_004c4690
    for (int index = 0; index < waypointCount; ++index)
    {
        if (m_WaypointItems[index] == nullptr)
        {
            // No null test of the new item, as in retail.
            NavMapItem* const item =
                AddItem(NAV_MAP_ITEM_WAYPOINT, 0, 0.0f, 0.0f, 0.0f,
                        (float)((double)m_WaypointMarkerSize +
                                           (double)m_WaypointMarkerSize),
                        "NAV_waypointdiamond", 0x219b, 0, 0.0f, 0, 0);
            m_WaypointItems[index] = item;
            item->variant = index + 1;
            item->ordinal = index + 1;
            item->shown = 1;
            NavMapTintFromPalette(item, g_NNPaletteViolet);
        }

        NavMapItem* const item = m_WaypointItems[index];
        PlayerWaypointRecord const* const record = GetPlayerWaypointRetail(index); // FUN_004c46a0
        // The record's +0x0c is compared with the current system's id.
        if (record == nullptr || record->systemID != m_CurrentSystem->GetID())
        {
            item->shown = 0;
            continue;
        }

        // The first and the last waypoint show their id; the markers
        // between show none.
        int number = record->autoID;
        if (index > 0 && index < waypointCount - 1)
            number = 0;
        item->shown = 1;
        item->ordinal = record->autoID;
        double const scale = (double)m_SystemScale;
        Vector const pos = {(float)(scale * (double)record->pos.x),
                            (float)(scale * (double)record->pos.y),
                            (float)(scale * (double)record->pos.z)};
        // x87: any component not equal (or unordered) moves the marker.
        if ((item->position.x == pos.x) && (item->position.y == pos.y) &&
            (item->position.z == pos.z) && item->variant == number)
            continue;

        item->position = pos;
        item->variant = number;
        moved = 1;
    }
    for (int index = waypointCount; index < 0x63; ++index)
    {
        if (m_WaypointItems[index] != nullptr)
            m_WaypointItems[index]->shown = 0;
    }

    // One marker per best-path waypoint.
    unsigned char pathChanged = 0;
    int const pathCount = BestPathGetWaypointCount(); // FUN_004c4fb0
    int nextNumber = 1;
    for (int index = 0; index < pathCount; ++index)
    {
        if (m_BestPathItems[index] == nullptr)
        {
            NavMapItem* const item =
                AddItem(NAV_MAP_ITEM_BEST_PATH, 0, 0.0f, 0.0f, 0.0f,
                        (float)((double)m_WaypointMarkerSize +
                                           (double)m_WaypointMarkerSize),
                        "NAV_waypointdiamond", 0x219b, 0, 0.0f, 0, 0);
            m_BestPathItems[index] = item;
            item->shown = 0;
            pathChanged = 1;
            NavMapTintFromPalette(item, g_NNPaletteViolet);
        }

        NavMapItem* const item = m_BestPathItems[index];
        // The record's kind (low nibble of +0x18): 0xa numbered stops,
        // 9 no number, anything else -1. No null test of the record, as in retail.
        BestPathWaypoint* const waypoint = BestPathGetWaypoint(index); // FUN_004c4ff0
        unsigned const recordKind = waypoint->m_ObjectiveState & OBJECTIVE_STATE_MASK;
        if (recordKind == OBJECTIVE_STATE_NUMBERED)
            item->variant = nextNumber++;
        else if (recordKind == OBJECTIVE_STATE_NO_NUMBER)
            item->variant = 0;
        else
            item->variant = -1;

        // The record's own position (FUN_004c52d0), else FUN_004a0800.
        Vector pos;
        unsigned systemID = 0;
        bool resolvedFlag = waypoint->ResolvePosition(&pos, &systemID);
        if (!resolvedFlag)
        {
            Vector resolved;
            resolvedFlag = ResolveBestPathWaypoint(index, &resolved, &systemID);
            pos = resolved;
        }
        if (!resolvedFlag)
        {
            item->shown = 0;
            continue;
        }
        if (systemID != m_CurrentSystem->GetID())
        {
            item->shown = 0;
            continue;
        }

        item->shown = 1;
        double const scale = (double)m_SystemScale;
        float const scaled[3] = {(float)((double)pos.x * scale),
                                 (float)((double)pos.y * scale),
                                 (float)((double)pos.z * scale)};
        if ((item->position.x == scaled[0]) && (item->position.y == scaled[1]) &&
            (item->position.z == scaled[2]))
            continue;

        item->position = {scaled[0], scaled[1], scaled[2]};
        moved = 1;
        pathChanged = 1;
    }
    for (int index = pathCount; index < 0x63; ++index)
    {
        if (m_BestPathItems[index] != nullptr)
            m_BestPathItems[index]->shown = 0;
    }

    if (pathChanged != 0)
        RefreshMissionZones(); // FUN_004a0580

    // The objectives follow the waypoints while there are some and no best
    // path with a text, else the best path.
    if (GetPlayerWaypointCountRetail() == 0 || !BestPathHasText())
    {
        if (GetPlayerWaypointCountRetail() != 0 && m_BestPathObjectives != 0)
        {
            m_BestPathObjectives = 0;
            RefreshObjectives(); // FUN_0049f7a0
        }
        else if (BestPathHasText() && m_BestPathObjectives == 0)
        {
            m_BestPathObjectives = 1;
            RefreshObjectives();
        }
    }

    if (g_NavMapRouteChanged != 0)
    {
        RefreshObjectives();
        RefreshMissionInfo(); // FUN_0049a580
    }

    // The clear-all button with the waypoint count.
    if (GetPlayerWaypointCountRetail() == m_LastWaypointCount)
        return moved != 0;

    m_LastWaypointCount = GetPlayerWaypointCountRetail();
    unsigned const hide =
        (GetPlayerWaypointCountRetail() == 0 || m_BestPathObjectives != 0) ? 1u : 0u;
    m_ClearAllWaypointsButton->SetProperty(WIN_PROP_HIDE, hide, 0);
    m_ClearAllWaypointsText->SetProperty(WIN_PROP_HIDE, hide, 0);
    RefreshObjectives();
    BuildJumpLinks(); // FUN_004975a0
    return moved != 0;
}

// ----------------------------------------------------------------------------------------
// Item placement
// ----------------------------------------------------------------------------------------

void CNeuroNetNavMap::PlaceItems()
{
    // FUN_00496600. The zoomed frame -- its size (m_MapSize * m_ZoomScale)
    // and its corner (the pan scaled, less the half size scaled), with retail's float stores.
    double const zoom = (double)m_ZoomScale;
    float const zoomLess1 = (float)(zoom - 1.0);
    float const negHalfX = (float)(-((double)m_MapSize.x * 0.5));
    float const negHalfY = (float)(-((double)m_MapSize.y * 0.5));
    float const halfZ = (float)((double)m_MapSize.z * 0.5);
    float const negHalfZ = -halfZ;
    float const growX = (float)((double)m_MapSize.x * 0.5 *
                                           (double)zoomLess1);
    double const growY = (double)m_MapSize.y * 0.5 * (double)zoomLess1;
    double const growZ = (double)halfZ * (double)zoomLess1;
    float const cornerX0 = (float)((double)negHalfX -
                                              (double)growX);
    float const cornerY0 = (float)((double)negHalfY - growY);
    double const cornerZ0 = (double)negHalfZ - growZ;
    float const panY = (float)((double)m_PanOffset.y * zoom);
    float const panZ = (float)((double)m_PanOffset.z * zoom);
    float const originX = (float)((double)m_PanOffset.x * zoom +
                                             (double)cornerX0);
    float const originY = (float)((double)panY +
                                             (double)cornerY0);
    float const originZ = (float)((double)panZ + cornerZ0);
    float const frameX = (float)((double)m_MapSize.x * zoom);
    float const frameY = (float)((double)m_MapSize.y * zoom);
    float const frameZ = (float)((double)m_MapSize.z * zoom);

    IEngine* const engine = DALib::g_Engine;
    for (std::list<NavMapItem*>::iterator it = m_Items.begin(); it != m_Items.end(); ++it)
    {
        NavMapItem* const item = *it;
        int const kind = item->kind;
        int const type = item->type;
        // Stars and objects only with a type the mask lets through.
        if ((kind == NAV_MAP_ITEM_SOLAR || kind == 1) && (m_SolarTypeMask & (unsigned)type) == 0)
            continue;

        if (kind == NAV_MAP_ITEM_PLAYER)
        {
            // The player marker pinned to the map's edge, pointing out.
            unsigned char const wasClamped = m_ItemClamped;
            m_ItemClamped = 0;
            if (item->position.x > NAV_MAP_EDGE)
            {
                item->position.x = NAV_MAP_EDGE;
                m_ItemClamped = 1;
                item->heading = 0.0f;
            }
            if (item->position.x < -NAV_MAP_EDGE)
            {
                item->position.x = -NAV_MAP_EDGE;
                m_ItemClamped = 1;
                item->heading = 180.0f;
            }
            if (item->position.z > NAV_MAP_EDGE)
            {
                item->position.z = NAV_MAP_EDGE;
                m_ItemClamped = 1;
                item->heading = 270.0f;
            }
            if (item->position.z < -NAV_MAP_EDGE)
            {
                item->position.z = -NAV_MAP_EDGE;
                m_ItemClamped = 1;
                item->heading = 90.0f;
            }
            // The mesh follows the change -- the off-screen arrow, or the
            // position marker back.
            if (wasClamped != m_ItemClamped)
            {
                if (m_ItemClamped != 0)
                    NavMapReloadItemMesh(item, "NAV_offscreenarrow");
                else
                    NavMapReloadItemMesh(item, "NNM_SM_INFO_POSITION");
            }
        }
        else
        {
            // The rest clamped to the extents.
            if (item->position.x > m_MapExtentX)
                item->position.x = m_MapExtentX;
            if (-m_MapExtentX > item->position.x)
                item->position.x = -m_MapExtentX;
            if (item->position.z > m_MapExtentZ)
                item->position.z = m_MapExtentZ;
            if (-m_MapExtentZ > item->position.z)
                item->position.z = -m_MapExtentZ;
        }

        // The item's place in the zoomed frame (z at the map plane).
        float const twiceExtZ = (float)((double)m_MapExtentZ +
                                                   (double)m_MapExtentZ);
        double const u = ((double)item->position.x + (double)m_MapExtentX) /
                         ((double)m_MapExtentX + (double)m_MapExtentX);
        double const v = ((double)m_MapExtentZ + (double)item->position.z) /
                         (double)twiceExtZ;
        Vector place;
        place.x = (float)((double)originX + u * (double)frameX);
        place.y = (float)((double)originY +
                                      (1.0 - v) * (double)frameY);
        place.z = (float)((double)originZ + (double)frameZ);

        // The size -- the markers (Kind 2 / 3 / 4) shrink with the zoom
        // (during a zoom from the start distance to the end one), the rest follow m_SystemScale.
        double size = (double)item->size;
        if (kind == NAV_MAP_ITEM_PLAYER || kind == NAV_MAP_ITEM_WAYPOINT || kind == NAV_MAP_ITEM_BEST_PATH)
        {
            if (m_Transition != 0 && m_ViewSwitch == 0)
            {
                double halfFrom = (double)m_MapExtentX /
                                  (double)m_ZoomDistance * 0.5;
                if (halfFrom < 1.0)
                    halfFrom = 1.0;
                double const sizeFrom = size / halfFrom;
                double halfTo = (double)m_MapExtentX /
                                ((double)m_TransitionDelta.z +
                                 (double)m_ZoomDistance) *
                                0.5;
                if (halfTo < 1.0)
                    halfTo = 1.0;
                size = (size / halfTo - sizeFrom) * (double)m_TransitionEase + sizeFrom;
            }
            else
            {
                double half = zoom * 0.5;
                if (half < 1.0)
                    half = 1.0;
                size = size / half;
            }
        }
        else
        {
            size *= (double)m_SystemScale;
        }
        size = size / (double)twiceExtZ * (double)frameX;
        if ((type & OBJ_SUN) != 0)
            size *= (double)NAV_MAP_SYSTEM_MESH_SCALE;
        float const meshScale = (float)(size * (double)NAV_MAP_MESH_SCALE);
        place.z = NAV_MAP_ITEM_DEPTH; // overwrites the frame z computed above, as retail does

        // The rotation about z by Heading (cos of the unrounded angle, sin
        // of the float one), scaled through CI3DMathEngine::Scale, written back; then the
        // position and UpdateInstance.
        double const radians = (double)item->heading *
                               (double)NAV_MAP_DEG_TO_RAD;
        float const radiansF = (float)radians;
        Transform xform;
        xform = *engine->GetInstanceTransform(item->mesh.m_EngineInstance);
        double const cosValue = cos(radians);
        double const sinValue = sin((double)radiansF);
        xform.rotation.e[0][2] = 0.0f;
        xform.rotation.e[1][2] = 0.0f;
        xform.rotation.e[2][0] = 0.0f;
        xform.rotation.e[2][1] = 0.0f;
        xform.rotation.e[2][2] = 1.0f;
        xform.rotation.e[0][0] = (float)cosValue;
        xform.rotation.e[0][1] = (float)(-sinValue);
        xform.rotation.e[1][0] = (float)sinValue;
        xform.rotation.e[1][1] = (float)cosValue;
        if (g_NavMapMath == nullptr)
            g_NavMapMath = Acquire3DMathEngine(); // FUN_005b73e0
        g_NavMapMath->Scale(xform.rotation, xform.rotation, meshScale);
        engine->SetInstanceMatrix(item->mesh.m_EngineInstance, &xform);
        engine->SetInstancePosition(item->mesh.m_EngineInstance, &place);
        engine->UpdateInstance(item->mesh.m_EngineInstance, 0, nullptr);

        // An object with an id takes the visit map's flags; bit 0 shows it
        // (or m_DebugShowAll every one).
        if (item->id == 0)
            continue;

        unsigned char visitFlags = 0;
        GetPlayerVisitFlagsRetail(item->id, &visitFlags, 0, 0); // FUN_004c4da0
        item->visit = (unsigned char)(item->visit | visitFlags);
        item->shown = (unsigned char)(item->visit & VISIT_SHOWN);
        if (m_DebugShowAll != 0)
            item->shown = 1;
    }
}

// ----------------------------------------------------------------------------------------
// Update (slot 11)
// ----------------------------------------------------------------------------------------

namespace
{
    // Update's text colour writes (inlined several times): DAT_00679bb0 with
    // Alpha as its top byte, property 0x33 with bFlag, on the system name and the four faction
    // labels, then -- from a second copy of the same colour -- on the sixteen grid labels.
    void NavMapTintTexts(CNeuroNetNavMap* map, unsigned char alpha, uintptr_t flag)
    {
        unsigned long colour = g_NNPaletteCyan;
        reinterpret_cast<unsigned char*>(&colour)[3] = alpha;
        map->m_SystemNameText->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), flag);
        for (int index = 0; index < 4; ++index)
            map->m_FactionLabels[index]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour),
                                                   flag);
        unsigned long gridColour = g_NNPaletteCyan;
        reinterpret_cast<unsigned char*>(&gridColour)[3] = alpha;
        for (int index = 0; index < 8; ++index)
            map->m_GridLetters[index]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&gridColour),
                                                 flag);
        for (int index = 0; index < 8; ++index)
            map->m_GridNumbers[index]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&gridColour),
                                                 flag);
    }

    // DAT_00679bb0's own alpha byte (the colour copied unchanged at the end of a switch).
    unsigned char NavMapPaletteAlpha()
    {
        return reinterpret_cast<unsigned char const*>(&g_NNPaletteCyan)[3];
    }

    // The fade's alpha: ftol((1 - Ease) * the palette's alpha byte).
    unsigned char NavMapFadeAlpha(float ease)
    {
        int const paletteAlpha = NavMapPaletteAlpha();
        return (unsigned char)(
            (int)((1.0 - (double)ease) * (double)paletteAlpha));
    }
}

void CNeuroNetNavMap::Update()
{
    // LAB_00494920. Retail keeps the hover record(s) below in an SEH frame; the
    // port tears them down explicitly on its only (non-throwing) path.
    CWin3D::Update();       // FUN_005a17b0
    CButtonMover::Update(); // FUN_0055e170 (+0x330)
    SyncSidePanels();      // FUN_004a1620

    // The ship button shows unless the player's own system is open (not
    // the universe) or a transition runs; SetProperty(1, hide) only on a change of the visible
    // bit.
    unsigned const shownSystem = m_CurrentSystem->GetID();
    unsigned char shipButton = 1;
    if (shownSystem == GetPlayerStarSystemIDRetail() && m_ViewMode != NAV_MAP_VIEW_UNIVERSE)
        shipButton = 0;
    if (m_Transition != 0)
        shipButton = 0;
    if (shipButton != (unsigned char)m_ShipButton->HasFlag(WIN3D_VISIBLE))
        m_ShipButton->SetProperty(WIN_PROP_HIDE, shipButton == 0 ? 1u : 0u, 0);

    // The object tools close once the cursor moved away from where they opened (squared
    // distance strictly over 0.005; unordered does not close).
    if (m_ObjectToolsShown != 0)
    {
        Vector ray;
        if (CursorRayPoint(&ray))
        {
            float const dx = (float)((double)ray.x -
                                                (double)m_ClickRayPos.x);
            float const dy = (float)((double)ray.y -
                                                (double)m_ClickRayPos.y);
            ray.z = (float)((double)ray.z -
                                        (double)m_ClickRayPos.z);
            if ((double)dy * (double)dy +
                    (double)dx * (double)dx >
                (double)NAV_MAP_TOOLS_CLOSE_DIST2)
            {
                m_ObjectToolsShown = 0;
                HideObjectTools(); // FUN_0049f0e0
            }
        }
    }

    // The map frame's corners from m_MapOrigin / m_MapSize.
    m_MapCorner0[0] = m_MapOrigin[0];
    m_MapCorner0[1] = m_MapOrigin[1];
    m_MapCorner0[2] = m_MapOrigin[2];
    m_MapCorner1[0] = m_MapOrigin[0];
    m_MapCorner1[1] = m_MapOrigin[1];
    m_MapCorner1[2] = m_MapOrigin[2];
    m_MapCorner1[0] = (float)((double)m_MapSize.x +
                                       (double)m_MapCorner1[0]);
    m_MapCorner2[0] = m_MapOrigin[0];
    m_MapCorner2[1] = m_MapOrigin[1];
    m_MapCorner2[2] = m_MapOrigin[2];
    {
        // FUN_00422b80: the Vector built from the three rounded sums, then copied in.
        float const x = (float)((double)m_MapCorner2[0] +
                                           (double)m_MapSize.x);
        float const y = (float)((double)m_MapCorner2[1] +
                                           (double)m_MapSize.y);
        float const z = (float)((double)m_MapCorner2[2] +
                                           (double)m_MapSize.z);
        m_MapCorner2[0] = x;
        m_MapCorner2[1] = y;
        m_MapCorner2[2] = z;
    }
    m_MapCorner3[0] = m_MapOrigin[0];
    m_MapCorner3[1] = m_MapOrigin[1];
    m_MapCorner3[2] = m_MapOrigin[2];
    m_MapCorner3[1] = (float)((double)m_MapSize.y +
                                       (double)m_MapCorner3[1]);

    // The first frame after Draw builds the system view; a requested focus
    // point (FUN_004a2aa0) is scaled into the map and zoomed on.
    if (m_SystemViewPending != 0 && m_DrawnOnce != 0)
    {
        m_SystemViewPending = 0;
        BuildSystemItems(); // FUN_004917c0
        AddPlayerMarker();  // FUN_00491410
        PlaceItems();       // FUN_00496600
        if (g_NavMapRequestedPosFlag != 0)
        {
            g_NavMapRequestedPosFlag = 0;
            double const scale = (double)m_SystemScale;
            g_NavMapRequestedPos.x =
                (float)((double)g_NavMapRequestedPos.x * scale);
            g_NavMapRequestedPos.y =
                (float)((double)g_NavMapRequestedPos.y * scale);
            g_NavMapRequestedPos.z =
                (float)(scale * (double)g_NavMapRequestedPos.z);
            m_ClickU = (float)(
                ((double)g_NavMapRequestedPos.x + (double)m_MapExtentX) /
                ((double)m_MapExtentX + (double)m_MapExtentX));
            m_ClickV = (float)(
                ((double)g_NavMapRequestedPos.z + (double)m_MapExtentZ) /
                ((double)m_MapExtentZ + (double)m_MapExtentZ));
            ZoomToClick(); // FUN_0049f1a0
        }
    }

    // A pending system (set by MouseEvent / SetProperty) once no transition
    // runs.
    if (m_Transition == 0 && m_PendingSystem != nullptr)
    {
        Universe::ISystem const* const pending = m_PendingSystem;
        if (pending == m_CurrentSystem && (m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED || m_ViewMode == NAV_MAP_VIEW_SYSTEM))
        {
            // It is open -- done.
            m_PendingSystem = nullptr;
        }
        else if (m_ViewMode != NAV_MAP_VIEW_SYSTEM && m_ViewMode != NAV_MAP_VIEW_SYSTEM_ZOOMED)
        {
            // The universe view zooms into its star first (sound 8); no
            // star, no switch.
            for (std::list<NavMapItem*>::iterator it = m_Items.begin(); it != m_Items.end(); ++it)
            {
                NavMapItem* const item = *it;
                if (item->system != pending)
                    continue;
                m_CurrentSystem = item->system;
                m_ViewSwitch = 1;
                m_Transition = 1;
                m_TransitionView = NAV_MAP_VIEW_SYSTEM;
                m_TransitionTime = 0.0f;
                m_TransitionDuration = NAV_MAP_SWITCH_SECONDS;
                PlayOrRewindUISoundSlot(UI_SOUND_NAV_MAP_FADE); // FUN_005645c0(8)
                break;
            }
        }
        else
        {
            // From a system straight to the other one.
            SetFilterMode(NAV_MAP_FILTER_PHYSICAL); // FUN_004a0220
            m_CurrentSystem = m_PendingSystem;
            NavMapShowSystemName(m_SystemNameText, m_CurrentSystem, m_SkipSystemIDs);
            m_ZoomScale = 1.0f;
            m_ViewSwitch = 0;
            m_Transition = 0;
            EnterSystemView(); // FUN_0049e1d0
            m_TransitionView = m_ViewMode;
        }
    }

    unsigned char rebuild = 0;
    float const frameTime = (float)GetClientFrameTimeCapped(); // FUN_0042d680

    // The hover tip -- skipped when the ToolTip was fed this frame or the
    // info card / base list / known-objects filter mode (4 / 6 / 7) is up.
    if (!NNToolTipWasFedThisFrame() && g_NavMapFilterMode != NAV_MAP_FILTER_LEGEND && g_NavMapFilterMode != NAV_MAP_FILTER_INFO_CARD &&
        g_NavMapFilterMode != NAV_MAP_FILTER_BASE_LIST)
    {
        Vector mapPos;
        if (MapPointUnderCursor(&mapPos))
        {
            NavMapItem* const item = ItemAt(&mapPos, 0);
            if (item != nullptr)
            {
                ToolTipHoverInfo record;
                ToolTipHoverInit(&record); // FUN_004144b0 + FUN_00413df0(0, -1), -1 / 0 / 0
                if (item->kind == NAV_MAP_ITEM_BEST_PATH && item->tooltipText.c_str()[0] != L'\0')
                {
                    // A best-path marker with its own text (wcscmp against
                    // L"" at DAT_005c8ce0) shows that text, always fed.
                    ToolTipHoverSetCaption(&record, item->tooltipText.c_str());
                    NavMapPlaceHoverAtCursor(&record);
                    NavMapSubmitHover(&record);
                }
                else
                {
                    // The item's name, keyed by the item; fed only with a
                    // name.
                    record.m_IDsAlt = item->stridName;
                    record.m_IDs = (int)reinterpret_cast<intptr_t>(item);
                    NavMapPlaceHoverAtCursor(&record);
                    if (record.m_IDsAlt != 0)
                        NavMapSubmitHover(&record);
                }
                // The record's dtor: ~ToolTipHoverInfo.
            }
            else if (m_ViewMode != NAV_MAP_VIEW_UNIVERSE)
            {
                int rep = GroupMemberAt(&mapPos); // FUN_004a21f0
                if (rep != -1)
                {
                    // A group member -- named (Reputation::Vibe::GetName's
                    // display name) unless it has an affiliation.
                    ToolTipHoverInfo record;
                    ToolTipHoverInit(&record);
                    // Only read when GetAffiliation returns 0 (it then wrote it).
                    unsigned affiliation = 0;
                    if (Reputation::Vibe::GetAffiliation(rep, affiliation, false) != 0 ||
                        affiliation == NO_AFFILIATION)
                    {
                        FmtStr name1; // [esp+0xd4]
                        FmtStr name2; // [esp+0xbc]
                        wchar_t const* display = nullptr;
                        if (Reputation::Vibe::GetName(rep, name1, name2, display) == 0)
                        {
                            if (display != nullptr)
                            {
                                ToolTipHoverSetCaption(&record, display);
                            }
                            else if (record.m_CaptionW != nullptr && record.m_CaptionW[0] != L'\0')
                            {
                                record.m_CaptionW[0] = L'\0'; // FUN_00414280
                            }
                            record.m_IDs = rep + 1;
                            NavMapPlaceHoverAtCursor(&record);
                            NavMapSubmitHover(&record);
                        }
                    }
                    // The record's dtor: ~ToolTipHoverInfo.
                }
                else
                {
                    // The smallest named, visited zone under the cursor
                    // (map units back to system units).
                    float const invScale =
                        (float)(1.0 / (double)m_SystemScale);
                    Vector pos;
                    pos.x = (float)((double)mapPos.x *
                                                (double)invScale);
                    pos.y = (float)((double)invScale *
                                                (double)mapPos.y);
                    pos.z = (float)((double)invScale *
                                                (double)mapPos.z);
                    Universe::IZone const* const zone =
                        NavMapZoneAt(m_CurrentSystem, &pos.x, 1, 0, m_DebugShowAll); // FUN_004a1b50
                    if (zone != nullptr)
                    {
                        ToolTipHoverInfo record;
                        ToolTipHoverInit(&record);
                        record.m_IDsAlt = zone->GetName(); // IZone +0x84
                        record.m_IDs = (int)reinterpret_cast<intptr_t>(zone);
                        NavMapPlaceHoverAtCursor(&record);
                        if (record.m_IDsAlt != 0)
                            NavMapSubmitHover(&record);
                    }
                }
            }
        }
    }

    // The drag. A press (MouseEvent) arms it; with the left button still
    // down and no transition it starts after more than 4 px (Manhattan) and pans the map by
    // twice the cursor's move over the frame's pixel size, clamped to half m_MapSize.
    if (m_MouseDown != 0)
    {
        int mouseX = 0;
        int mouseY = 0;
        GetClientSoftwareCursor(&mouseX, &mouseY, nullptr);
        if (m_Transition == 0 && (GetClientMouseButtons() & 1) != 0)
        {
            if (m_Dragging == 0 && abs(m_DragMouseY - mouseY) + abs(m_DragMouseX - mouseX) > 4)
                m_Dragging = 1;
        }
        else
        {
            m_MouseDown = 0;
            m_Dragging = 0;
        }
        if (m_Dragging != 0)
        {
            double const moveX = (double)(mouseX - m_DragMouseX) * 2.0 /
                                 (double)m_ScreenRectSize.x;
            double const moveY = (double)(m_DragMouseY - mouseY) * 2.0 /
                                 (double)m_ScreenRectSize.y;
            float const panScale = (float)(
                (double)m_MapSize.x /
                ((double)m_ZoomScale + (double)m_ZoomScale));
            float const panX = (float)(moveX * (double)panScale);
            double const panY = moveY * (double)panScale;
            double const panZ = (double)panScale * 0.0;
            m_PanOffset.x = (float)((double)panX +
                                              (double)m_PanOffset.x);
            m_PanOffset.y = (float)(panY + (double)m_PanOffset.y);
            m_PanOffset.z = (float)(panZ + (double)m_PanOffset.z);

            // Each bound only when strictly passed;
            // the upper one is tested only when the lower one was not.
            float const halfX = (float)((double)m_MapSize.x * 0.5);
            float const halfY = (float)((double)m_MapSize.y * 0.5);
            if (-halfX > m_PanOffset.x)
                m_PanOffset.x = -halfX;
            else if (m_PanOffset.x > halfX)
                m_PanOffset.x = halfX;
            if (-halfY > m_PanOffset.y)
                m_PanOffset.y = -halfY;
            else if (m_PanOffset.y > halfY)
                m_PanOffset.y = halfY;

            SetMapMeshTransform(m_ViewMode, 1.0f); // FUN_004963d0
            m_DragMouseX = mouseX;
            m_DragMouseY = mouseY;
            rebuild = 1;
            PlaceGridLabels(); // FUN_0049fbf0
        }
    }

    // ScreenRect -- the frame's two corners (with g_NavMapScreenRectOffset's
    // offset, at z -1.25) through the Win3D camera, floored; then this map's own camera takes
    // the Win3D camera's near / far / half fov and ScreenRect as its viewport.
    CSpaceCamera* const sceneCamera = Win3DGetCamera(); // DAT_0067dbf8
    Vector corner;
    corner.x = (float)((double)g_NavMapScreenRectOffset[0] +
                                   (double)m_MapCorner0[0]);
    corner.y = (float)((double)g_NavMapScreenRectOffset[1] +
                                   (double)m_MapCorner2[1]);
    corner.z = -1.25f;
    AsCamera(sceneCamera)->Project(&m_ScreenRectMin.x, &m_ScreenRectMin.y, &m_ScreenRectMin.z,
                                   &corner);
    m_ScreenRectMin.x = (float)floor((double)m_ScreenRectMin.x);
    m_ScreenRectMin.y = (float)floor((double)m_ScreenRectMin.y);
    corner.x = (float)((double)g_NavMapScreenRectOffset[0] +
                                   (double)m_MapCorner2[0]);
    corner.y = (float)((double)g_NavMapScreenRectOffset[1] +
                                   (double)m_MapCorner0[1]);
    Vector farObject;
    AsCamera(sceneCamera)->Project(&farObject.x, &farObject.y, &farObject.z, &corner);
    farObject.x = (float)floor((double)farObject.x);
    farObject.y = (float)floor((double)farObject.y);
    m_ScreenRectSize.x = (float)((double)farObject.x -
                                           (double)m_ScreenRectMin.x);
    m_ScreenRectSize.y = (float)((double)farObject.y -
                                           (double)m_ScreenRectMin.y);
    m_ScreenRectSize.z = (float)((double)farObject.z -
                                           (double)m_ScreenRectMin.z);
    int viewport[4];
    viewport[0] = (int)m_ScreenRectMin.x; // ftol
    viewport[1] = (int)m_ScreenRectMin.y;
    viewport[2] = (int)((double)m_ScreenRectSize.x +
                                   (double)m_ScreenRectMin.x);
    viewport[3] = (int)((double)m_ScreenRectSize.y +
                                   (double)m_ScreenRectMin.y);
    m_Camera.m_ZNear = sceneCamera->m_ZNear; // FUN_0040fb60: the two stores
    m_Camera.m_ZFar = sceneCamera->m_ZFar;
    m_Camera.SetHalfFovX(sceneCamera->m_HalfFovXDeg); // FUN_0040f8c0
    m_Camera.SetViewportEx(viewport, 1);           // FUN_0040fb80

    // The system view follows the player (marker position / heading) and
    // the waypoints; the universe view pulses its stars.
    if (m_ViewMode != NAV_MAP_VIEW_UNIVERSE)
    {
        if (m_PlayerItem != nullptr)
        {
            Vector pos;
            float heading = 0.0f;
            PlayerMapPosition(&pos, &heading); // FUN_00491be0
            // x87: any difference (or unordered) moves the marker.
            if (!(pos.x == m_PlayerItem->position.x) || !(pos.y == m_PlayerItem->position.y) ||
                !(pos.z == m_PlayerItem->position.z) || !(m_PlayerItem->heading == heading))
            {
                m_PlayerItem->position = pos;
                m_PlayerItem->heading = heading;
                rebuild = 1;
            }
        }
        if (RefreshWaypointItems()) // FUN_00496e50
            rebuild = 1;
    }
    else
    {
        AnimateItems(); // FUN_004a1710
        rebuild = 1;
    }

    // The blink flag toggles once per whole second.
    {
        double blink = GetClientFrameTimeCapped() + (double)m_BlinkTimer;
        m_BlinkTimer = (float)blink;
        if (blink > 1.0)
        {
            unsigned char newBlink = m_Blink;
            do
            {
                blink -= 1.0;
                newBlink = newBlink == 0 ? 1 : 0;
            } while (blink > 1.0);
            m_BlinkTimer = (float)blink;
            m_Blink = newBlink;
        }
    }

    // The transition.
    if (m_Transition != 0)
    {
        double const time = (double)frameTime + (double)m_TransitionTime;
        m_TransitionTime = (float)time;
        // x87: still running while less (or unordered).
        if (time >= (double)m_TransitionDuration)
        {
            // It ended.
            int const view = m_TransitionView;
            m_TransitionTime = m_TransitionDuration;
            m_Transition = 0;
            if (view == NAV_MAP_VIEW_UNIVERSE)
            {
                m_ViewSwitch = 0;
                if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE)
                {
                    // Back on the universe -- the texts opaque again.
                    NavMapTintTexts(this, NavMapPaletteAlpha(), 0);
                    RefreshMissionInfo(); // FUN_0049a580
                    return;
                }
                // Out of a system -- the universe view, faded back in.
                m_ZoomScale = 1.0f;
                EnterUniverseView(); // FUN_0049e550
                m_ViewSwitch = 1;
                m_Transition = 1;
                m_TransitionView = NAV_MAP_VIEW_UNIVERSE;
                m_TransitionTime = 0.0f;
                m_TransitionDuration = NAV_MAP_SWITCH_SECONDS;
                return;
            }
            if (view == NAV_MAP_VIEW_SYSTEM && m_ViewMode != NAV_MAP_VIEW_SYSTEM_ZOOMED)
            {
                m_ViewSwitch = 0;
                if (m_ViewMode == NAV_MAP_VIEW_SYSTEM)
                {
                    NavMapTintTexts(this, NavMapPaletteAlpha(), 0);
                    RefreshMissionInfo();
                    return;
                }
                // Into the system -- its view, its name, faded back in.
                EnterSystemView(); // FUN_0049e1d0
                NavMapShowSystemName(m_SystemNameText, m_CurrentSystem, m_SkipSystemIDs);
                m_ViewSwitch = 1;
                m_Transition = 1;
                m_TransitionView = NAV_MAP_VIEW_SYSTEM;
                m_TransitionTime = 0.0f;
                m_TransitionDuration = NAV_MAP_SWITCH_SECONDS;
                return;
            }
            // A zoom ended -- the view is the target one; both zoomed map
            // meshes opaque.
            m_ViewMode = view;
            m_ZoomedMapMesh.m_UserFloats[0] = 1.0f;
            m_ZoomedMapMesh.m_UserFloats[1] = 1.0f;
            m_ZoomedMapMesh.m_UserFloats[2] = 1.0f;
            m_ZoomedMapMesh.m_UserFloats[4] = 1.0f;
            m_ZoomedMapMesh2.m_UserFloats[0] = 1.0f;
            m_ZoomedMapMesh2.m_UserFloats[1] = 1.0f;
            m_ZoomedMapMesh2.m_UserFloats[2] = 1.0f;
            m_ZoomedMapMesh2.m_UserFloats[4] = 1.0f;
        }

        // Ease = 1 - (cos(pi t / T) + 1) / 2.
        float const ease = (float)(
            1.0 - (cos((double)m_TransitionTime /
                       (double)m_TransitionDuration * (double)NAV_MAP_PI) +
                   1.0) *
                      0.5);
        m_TransitionEase = ease;
        if (m_ViewSwitch != 0)
        {
            // A view switch fades the texts (out, then -- on the way into
            // the target view -- back in); nothing moves.
            if (m_TransitionView == m_ViewMode)
                m_TransitionEase = (float)(1.0 - (double)ease);
            NavMapTintTexts(this, NavMapFadeAlpha(m_TransitionEase), 1);
        }
        else
        {
            // A zoom pans / scales towards the target.
            m_PanOffset.x = (float)((double)ease *
                                              (double)m_TransitionDelta.x);
            m_PanOffset.y = (float)((double)ease *
                                              (double)m_TransitionDelta.y);
            m_PanOffset.z = (float)((double)ease *
                                              (double)m_TransitionDelta.z);
            rebuild = 1;
            double const distance =
                (double)m_ZoomDistance + (double)m_PanOffset.z;
            m_PanOffset.z = 0.0f;
            m_ZoomScale = (float)((double)m_MapExtentX / distance);
            m_PanOffset.x = (float)((double)m_PanOffset.x +
                                              (double)m_TransitionStart.x);
            m_PanOffset.y = (float)((double)m_PanOffset.y +
                                              (double)m_TransitionStart.y);
            m_PanOffset.z = (float)((double)m_PanOffset.z +
                                              (double)m_TransitionStart.z);
            if (m_TransitionView != NAV_MAP_VIEW_UNIVERSE)
            {
                if (m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED)
                {
                    SetMapMeshTransform(m_ViewMode, (float)(1.0 - (double)ease));
                    SetMapMeshTransform(m_TransitionView, ease);
                }
                else if (m_ViewMode == NAV_MAP_VIEW_SYSTEM)
                {
                    SetMapMeshTransform(m_TransitionView, ease);
                    SetMapMeshTransform(m_ViewMode, 1.0f);
                }
            }
            PlaceGridLabels(); // FUN_0049fbf0
        }
    }

    // IClient slot 93's "no best path" answer shows m_NoBestPathText for 8 s.
    if (g_NavMapNoBestPath != 0)
    {
        g_NavMapNoBestPath = 0;
        m_NoBestPathText->Show();
        m_NoBestPathTimer = NAV_MAP_NO_BEST_PATH_SECONDS;
    }
    if (m_NoBestPathTimer > 0.0f)
    {
        double const left = (double)m_NoBestPathTimer - GetClientFrameTimeCapped();
        m_NoBestPathTimer = (float)left;
        // x87: hidden once less or equal (not while greater or unordered).
        if (left <= 0.0)
        {
            m_NoBestPathText->Hide();
            m_NoBestPathTimer = 0.0f;
        }
    }

    // In multiplayer the group's positions are asked for every 30 s
    // (IServer +0x12c with one zero dword).
    {
        double const poll = GetClientFrameTimeCapped() + (double)m_GroupPollTimer;
        m_GroupPollTimer = (float)poll;
        if (poll > (double)NAV_MAP_GROUP_POLL_SECONDS)
        {
            m_GroupPollTimer =
                (float)(poll - (double)NAV_MAP_GROUP_POLL_SECONDS);
            if (!SinglePlayer())
            {
                unsigned zero = 0;
                g_Server->RequestGroupPositions(GetPlayerConnectionID(),
                                                reinterpret_cast<unsigned char*>(&zero), 4);
            }
        }
    }

    if (rebuild != 0)
        PlaceItems();
}

