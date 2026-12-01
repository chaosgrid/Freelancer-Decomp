// The nav map's per-frame work: slot 11 Update and the helpers only it reaches. See nn_navmap.h.
//
// Retail: freelancer.exe, Client\Interface\NeuroNet\NavMap.cpp, class NeuroNetNavMap.

#include "NeuroNet/NavMap/nn_navmap.h"
#include "NeuroNet/Missions/best_path.h"              // BestPath* (FUN_004c4fb0 / 4ff0 / 5530 / 52d0 / 58e0)
#include "Interface/cargo_bar_control.h"      // ToolTipHoverInit / SetCaption
#include "Core/player_state.h" // GetPlayerStarSystemIdRetail / BaseId / LastPosition
#include "Common/Graphics/client_mesh_load.h"       // FClientMeshHolder::LoadFromPath (FUN_0059ec80)
#include "Core/globals.h"                // GetClientFrameTimeCapped (FUN_0042d680)
#include "Space/HUD/hud_element_list.h"       // HudVectorAngle (FUN_0053eb10)
#include "Common/Fonts/ids_strings.h"            // GetIdsStringWWithRawFallback (FUN_004347e0)
#include "Common/mouse.h"          // GetClientSoftwareCursor, GetClientMouseButtons
#include "Network/login_mgr.h"              // G_Server (DAT_0067ecd0)
#include "Interface/ui_sounds.h"           // PlayOrRewindUiSoundSlot (FUN_005645c0)
#include "Space/Environment/mission_created_solars.h" // FindMissionCreatedSolar (FUN_00476fe0)
#include "NeuroNet/Economy/nn_inventory.h"           // IsPlayerDockedRetail (FUN_004c4810)
#include "NeuroNet/Controls/nn_text_scratch.h"        // G_NnTextScratchB (DAT_0066fc60), capacity DAT_006119f8
#include "NeuroNet/Controls/nn_tooltip.h"             // FUN_004be2d0 / FUN_004be2f0 / FUN_004be370
#include "NeuroNet/Controls/nn_ui_pulse.h"            // G_NnPaletteCyan / _679b80
#include "Space/player_spawn.h"           // waypoints (FUN_004c4690 / 46a0), GetPlayerConnectionId
#include "Space/Cameras/space_camera.h"           // FSpaceCamera, AsCamera, FUN_0040f8c0 / FUN_0040fb80
#include "Interface/tooltip_hover.h"
#include "Interface/win3d.h"                  // Win3DGetMouseRay / Win3DGetCamera / FUN_00423b90
#include "x86math.h"                // Transform, Vector, Matrix, I3DMathEngine
#include "common_csys.h"            // Acquire3DMathEngine (FUN_005b73e0)
#include "common_misc.h"            // Geometry::Sphere
#include "common_reputation.h"      // Reputation::Vibe::GetAffiliation / GetName
#include "server_pub.h"          // IServer
#include "common_text.h"            // FmtStr
#include "common_universe.h"
#include "DALib.h"                  // DALib::g_Engine / g_Data
#include "engine/engbase.h"         // IEngine

#include <io.h>                     // _access
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>                // CharUpperW (FUN_005b74d9)

namespace
{
    // DAT_005c7f68 -- 1/255 as the float 0x3b808081.
    float const kNavMapInv255 = 0.003921568859368563f;
    // DAT_005d1494 -- 0.001f.
    float const kNavMapMilli = 0.001f;
    // DAT_005d3f50 (double) -- the pulse's swing of +0x3c.
    double const kNavMapPulseSwing = 1000.0;
    // DAT_005d3f08 / DAT_005d3f0c.
    float const kNavMapPulseAlphaScale = 64.0f;
    float const kNavMapPulseBase = 191.0f;

    float NavMapByteToUnit(unsigned char Value)
    {
        // Times DAT_005c7f68 (1/255), rounded to float once.
        return static_cast<float>(static_cast<double>(Value) * kNavMapInv255);
    }

    // DAT_005d3d34 / DAT_005d3d28 / DAT_005d3d24 -- the universe view's system-to-map scale.
    float const kNavMapUniverseScale = 13333.3330078125f; // 0x46505555
    float const kNavMapUniverseOffset = 100000.0f;
    float const kNavMapUniverseLift = 5000.0f;
    // DAT_005d3d38 / DAT_005ca23c.
    float const kNavMapRadToDeg = 57.2957763671875f; // 0x42652ee0 (not the nearest float)
    float const kNavMapFullTurn = 360.0f;

    // DAT_005d3dc8 (double) -- the map plane's depth in front of the camera: a picking ray is
    // scaled to reach it.
    double const kNavMapPlaneDepth = -0.55;
    // DAT_005d3e6c -- the pick circles' margin.
    float const kNavMapPickMargin = 1.0499999523162842f; // 0x3f866666
    // DAT_005ca220 -- a universe-view system's (Type bit 2) pick circle.
    float const kNavMapSystemPickScale = 1.5f;
    // DAT_005d3f10 / DAT_005d1494 -- FUN_0049e890's cursor offsets.
    float const kNavMapRayOffsetX = 0.0024999999441206455f; // 0x3b23d70a
    float const kNavMapRayOffsetY = 0.0010000000474974513f; // 0x3a83126f
    // DAT_005d3e44 -- the object tools close once the cursor moved this far (squared).
    float const kNavMapToolsCloseDist2 = 0.004999999888241291f; // 0x3ba3d70a
    // DAT_005d011c -- a hover tip's y offset below the cursor.
    float const kNavMapHoverDrop = 0.029999999329447746f; // 0x3cf5c28f
    // DAT_005d3e68 / DAT_005d3e64 -- the edge a Kind 2 item (the player) is clamped to.
    float const kNavMapEdge = 112000.0f;
    // DAT_005c77f4 -- degrees to radians (float).
    float const kNavMapDegToRad = 0.01745329238474369f; // 0x3c8efa35
    // DAT_005c9800 / DAT_005d3e4c -- PlaceItems' mesh scale terms.
    float const kNavMapSystemMeshScale = 1.2000000476837158f; // 0x3f99999a
    float const kNavMapMeshScale = 60.0f;
    // FUN_00496600: the item's depth, an immediate 0xbf0ccccc -- one ulp short of
    // the nearest float to -0.55 (0xbf0ccccd), so it is spelled out.
    float const kNavMapItemDepth = -0.54999995231628418f; // 0xbf0ccccc
    // DAT_005c8a5c -- pi as a float.
    float const kNavMapPi = 3.1415927410125732f; // 0x40490fdb
    // DAT_005d2edc -- a view switch's duration.
    float const kNavMapSwitchSeconds = 0.4000000059604645f; // 0x3ecccccd
    // DAT_005d3e40 -- the group-position poll period.
    float const kNavMapGroupPollSeconds = 30.0f;
    // 0x41000000 -- NoBestPathText's time on screen.
    float const kNavMapNoBestPathSeconds = 8.0f;

    char const kNavMapSpaceObjectsDir[] = "Interface\\NeuroNet\\NavMap\\NewNavMap\\SpaceObjects\\";
    char const kNavMapSpaceObjectsMat[] =
        "Interface\\NeuroNet\\NavMap\\NewNavMap\\SpaceObjects\\spaceobjects.mat";

    // The universe / system / waypoint markers' tint (FUN_00496e50):
    // the palette colour's four bytes scaled by DAT_005c7f68 into the holder's user floats.
    void NavMapTintFromPalette(FNavMapItem* Item, unsigned long Rgba)
    {
        unsigned char const* const Bytes = reinterpret_cast<unsigned char const*>(&Rgba);
        Item->Mesh.UserFloats[0] = NavMapByteToUnit(Bytes[0]);
        Item->Mesh.UserFloats[1] = NavMapByteToUnit(Bytes[1]);
        Item->Mesh.UserFloats[2] = NavMapByteToUnit(Bytes[2]);
        Item->Mesh.UserFloats[4] = NavMapByteToUnit(Bytes[3]);
    }

    // FUN_00496600: a Kind 2 item's mesh swapped for Name (the holder
    // released through FUN_0059eee0, then "...\SpaceObjects\" Name ".3db" loaded when the file
    // exists).
    void NavMapReloadItemMesh(FNavMapItem* Item, char const* Name)
    {
        Item->Mesh.ReleaseWithAnim(); // FUN_0059eee0
        char Path[0x104];
        strcpy(Path, kNavMapSpaceObjectsDir);
        strcat(Path, Name);
        strcat(Path, ".3db");
        char FullPath[0x104];
        GetFileSysPath(FullPath, Path, DALib::g_Data);
        if (_access(FullPath, 0) == -1)
            return;
        Item->Mesh.LoadFromPath(Path, kNavMapSpaceObjectsMat, true);
    }

    // The hover tip Update feeds (inlined four times there): the cursor's
    // ray point 0.03 lower, no extents, live; the ToolTip's current tip (FUN_004be2f0, a
    // scratch record built with FUN_004144b0 / FUN_004963a0 and torn down by FUN_00444ee0)
    // keeps its position when it shows the same ids; then FUN_004be370.
    void NavMapPlaceHoverAtCursor(FToolTipHoverInfo* Record)
    {
        Vector Ray;
        Win3DGetMouseRay(&Ray); // FUN_0059da70
        Record->WorldPos[0] = Ray.x;
        Record->WorldPos[1] = (float)((double)Ray.y -
                                                 (double)kNavMapHoverDrop);
        Record->WorldPos[2] = Ray.z;
        Record->HalfExtents[0] = 0.0f;
        Record->HalfExtents[1] = 0.0f;
        Record->HalfExtents[2] = 0.0f;
        Record->bLive = 1;
    }

    void NavMapSubmitHover(FToolTipHoverInfo* Record)
    {
        FToolTipHoverInfo Current;          // caption null + FUN_004144b0
        Current.Reset();        // FUN_004963a0
        if (NnToolTipReadHover(&Current) && Current.IdsAlt == Record->IdsAlt)
        {
            Record->WorldPos[0] = Current.WorldPos[0];
            Record->WorldPos[1] = Current.WorldPos[1];
            Record->WorldPos[2] = Current.WorldPos[2];
        }
        NnToolTipFeedHover(Record); // FUN_004be370
        // FUN_00444ee0 on Current: ~FToolTipHoverInfo.
    }

    // The system name the nav map shows (InitialShow, Update twice): FUN_004347e0 into DAT_0066fc60, CharUpperW, property 0x1d; the hidden
    // systems (and none) show ids 0x62a.
    void NavMapShowSystemName(WinControl* Text, Universe::ISystem const* System,
                              unsigned const* SkipSystemIds)
    {
        bool bHidden = System == nullptr;
        if (!bHidden)
        {
            unsigned const Id = System->GetId();
            for (int Index = 0; Index < 4; ++Index)
            {
                if (SkipSystemIds[Index] == Id)
                {
                    bHidden = true;
                    break;
                }
            }
        }
        if (bHidden)
        {
            Text->SetProperty(kTextPropSetIds, 0x62a, 0);
            return;
        }
        GetIdsStringWWithRawFallback((unsigned)System->GetStridName(), G_NnTextScratchB,
                                     G_NnTextScratchCapacity);
        CharUpperW(G_NnTextScratchB); // FUN_005b74d9
        Text->SetProperty(kTextPropSetText, reinterpret_cast<uintptr_t>(G_NnTextScratchB), 0);
    }
}

// ----------------------------------------------------------------------------------------
// Positions
// ----------------------------------------------------------------------------------------

Vector* NavMapBasePosition(Vector* Out, unsigned BaseId, unsigned SystemId)
{
    // FUN_0048d780 (cdecl) -- FUN_00491e10 without the cache.
    Universe::ISystem const* const System = Universe::get_system(SystemId);
    if (System != nullptr)
    {
        Universe::FSystemObject Object;
        Object.Nickname.Length = 0;
        Object.Nickname.Data[0] = '\0';
        Object.Reputation.Length = 0;
        Object.Reputation.Data[0] = '\0';
        Object.NextRing.Length = 0;
        Object.NextRing.Data[0] = '\0';
        Object.PrevRing.Length = 0;
        Object.PrevRing.Data[0] = '\0';
        unsigned const Count = (unsigned)System->GetObjectCount();
        for (unsigned Index = 0; Index < Count; ++Index)
        {
            if (!System->GetSystemObject(Index, &Object))
                continue;
            if (Object.DockWith != BaseId)
                continue;
            *Out = Object.Pos;
            return Out;
        }

        // A base a mission created.
        Vector Pos;
        int IdsInfo;
        if (FindMissionCreatedSolar(BaseId, &Pos, &IdsInfo))
        {
            *Out = Pos;
            return Out;
        }
    }
    *Out = {0.0f, 0.0f, 0.0f};
    return Out;
}

Vector* NeuroNetNavMap::CachedBasePosition(Vector* Out, unsigned BaseId,
                                          Universe::ISystem const* System)
{
    // FUN_00491e10.
    if (CachedObjectId == BaseId)
    {
        *Out = CachedObjectPosition;
        return Out;
    }

    if (System != nullptr)
    {
        Universe::FSystemObject Object;
        Object.Nickname.Length = 0;
        Object.Nickname.Data[0] = '\0';
        Object.Reputation.Length = 0;
        Object.Reputation.Data[0] = '\0';
        Object.NextRing.Length = 0;
        Object.NextRing.Data[0] = '\0';
        Object.PrevRing.Length = 0;
        Object.PrevRing.Data[0] = '\0';
        unsigned const Count = (unsigned)System->GetObjectCount();
        for (unsigned Index = 0; Index < Count; ++Index)
        {
            if (!System->GetSystemObject(Index, &Object))
                continue;
            if (Object.DockWith != BaseId)
                continue;
            CachedObjectPosition = Object.Pos;
            CachedObjectId = BaseId;
            *Out = Object.Pos;
            return Out;
        }

        // A base a mission created -- not cached.
        Vector Pos;
        int IdsInfo;
        if (FindMissionCreatedSolar(BaseId, &Pos, &IdsInfo))
        {
            *Out = Pos;
            return Out;
        }
    }
    *Out = {0.0f, 0.0f, 0.0f};
    return Out;
}

void NeuroNetNavMap::PlayerMapPosition(Vector* OutPos, float* OutHeading)
{
    // FUN_00491be0.
    if (ViewMode == kNavMapViewUniverse)
    {
        // The universe view -- the player's system's map position, not
        // scaled by SystemScale.
        *OutPos = {0.0f, 0.0f, 0.0f};
        *OutHeading = 0.0f;
        for (Universe::ISystem* System = Universe::GetFirstSystem(); System != nullptr;
             System = Universe::GetNextSystem())
        {
            if (System->GetId() != GetPlayerStarSystemIdRetail())
                continue;
            Vector const* const Pos = System->GetPos();
            *OutPos = *Pos;
            OutPos->z = (float)((double)OutPos->y *
                                               (double)kNavMapUniverseScale -
                                           (double)kNavMapUniverseOffset);
            OutPos->y = 0.0f;
            OutPos->x = (float)((double)OutPos->x *
                                               (double)kNavMapUniverseScale -
                                           (double)kNavMapUniverseOffset);
            OutPos->z = (float)((double)OutPos->z +
                                           (double)kNavMapUniverseLift);
            return;
        }
        return;
    }

    // The system view -- the player's last position.
    float const* const LastPos = GetPlayerLastPositionRetail();
    *OutPos = {LastPos[0], LastPos[1], LastPos[2]};
    *OutHeading = 0.0f;

    if (IsPlayerDockedRetail())
    {
        // Docked -- the base's solar (FUN_00491e10). The base is read
        // through IBase slot 0 (its nickname id).
        Universe::IBase const* const Base = Universe::get_base(GetPlayerBaseIdRetail());
        if (Base != nullptr)
        {
            Universe::ISystem const* const System =
                Universe::get_system(GetPlayerStarSystemIdRetail());
            Vector Pos;
            Vector const* const Result = CachedBasePosition(&Pos, Base->NicknameId, System);
            *OutPos = *Result;
        }
    }
    else
    {
        // In space -- the heading from the orientation's third column
        // (m[0][2], m[2][2]) normalised, in degrees, wrapped into [0, 360).
        float const* const Orientation = GetPlayerLastOrientationRetail();
        double const A = (double)Orientation[2];
        double const B = (double)Orientation[8];
        double const InvLength = 1.0 / sqrt(B * B + A * A);
        float const X = (float)(A * InvLength);
        float const Y = (float)(B * InvLength);
        double Heading =
            -(double)HudVectorAngle(X, Y) * (double)kNavMapRadToDeg;
        *OutHeading = (float)Heading;
        // x87: only "less than 0" enters the loop (the compare runs on the
        // unrounded value).
        if (Heading < 0.0)
        {
            do
            {
                Heading += (double)kNavMapFullTurn;
            } while (Heading < 0.0);
            *OutHeading = (float)Heading;
        }
        // x87: greater or equal (not unordered) enters the loop.
        double Wrapped = (double)(*OutHeading);
        if (Wrapped >= (double)kNavMapFullTurn)
        {
            do
            {
                Wrapped -= (double)kNavMapFullTurn;
            } while (Wrapped >= (double)kNavMapFullTurn);
            *OutHeading = (float)Wrapped;
        }
    }

    // Scaled by the system's NavMapScale.
    double const Scale = (double)SystemScale;
    OutPos->x = (float)(Scale * (double)OutPos->x);
    OutPos->y = (float)(Scale * (double)OutPos->y);
    OutPos->z = (float)(Scale * (double)OutPos->z);
}

// ----------------------------------------------------------------------------------------
// Item pulse
// ----------------------------------------------------------------------------------------

void NeuroNetNavMap::AnimateItems()
{
    // FUN_004a1710.
    float const Dt = static_cast<float>(GetClientFrameTimeCapped());

    // The highlight timer. x87: the re-arm is skipped when the
    // timer is still greater than 0 (or unordered); <= 0 re-arms it.
    double const Remaining = static_cast<double>(PulseTimer) - static_cast<double>(Dt);
    PulseTimer = static_cast<float>(Remaining);
    if (Remaining <= 0.0)
    {
        int const Delay = rand() * 0x7d0 / 0x8000 + 0x64;
        int const ItemCount = (int)Items.size();
        PulseTimer = static_cast<float>(static_cast<double>((unsigned)Delay) *
                                            static_cast<double>(kNavMapMilli) +
                                        static_cast<double>(PulseTimer));
        PulseIndex = rand() * ItemCount * 3 / 0x8000;
    }

    int Index = 0;
    for (std::list<FNavMapItem*>::iterator It = Items.begin(); It != Items.end(); ++It, ++Index)
    {
        FNavMapItem* const Item = *It;
        if (Item->bShown == 0 || Item->Kind != kNavMapItemSolar)
            continue;

        // The phase advances and wraps while it is above 1 (the compare
        // runs on the unrounded sum; only the final value is stored).
        double Phase = static_cast<double>(Dt) * static_cast<double>(Item->PulseRate) +
                       static_cast<double>(Item->PulsePhase);
        Item->PulsePhase = static_cast<float>(Phase);
        if (Phase > 1.0)
        {
            do
            {
                Phase -= 1.0;
            } while (Phase > 1.0);
            Item->PulsePhase = static_cast<float>(Phase);
        }

        // A triangle wave, 0 -> 1 -> 0 over one phase (x87:
        // only "less than 0.5" keeps the phase itself).
        double Tri;
        if (Item->PulsePhase < 0.5f)
            Tri = static_cast<double>(Item->PulsePhase);
        else
            Tri = 1.0 - static_cast<double>(Item->PulsePhase);
        double const Wave = Tri + Tri;

        Item->Size =
            static_cast<float>(kNavMapPulseSwing * Wave + static_cast<double>(Item->RestSize));

        // Alpha = min(level * 4, 255), 255 for the highlighted item;
        // the tint = level + 191 (truncated to a byte).
        int const Level = static_cast<int>(Wave * static_cast<double>(kNavMapPulseAlphaScale));
        int Alpha = Level * 4;
        if (Alpha > 0xff)
            Alpha = 0xff;
        int const Tint =
            static_cast<int>(static_cast<double>(Level) + static_cast<double>(kNavMapPulseBase));
        if (PulseIndex != Index)
            Alpha = 0xff;
        unsigned char const TintByte = (unsigned char)Tint;
        unsigned char const AlphaByte = (unsigned char)Alpha;

        float* const Colour = Item->Mesh.UserFloats;
        switch (Item->Variant)
        {
        case 0:
            // Red full, green / blue the tint.
            Colour[0] = 1.0f;
            Colour[1] = NavMapByteToUnit(TintByte);
            Colour[2] = Colour[1];
            Colour[4] = NavMapByteToUnit(AlphaByte);
            break;
        case 1:
            // Green full.
            Colour[1] = 1.0f;
            Colour[0] = NavMapByteToUnit(TintByte);
            Colour[2] = Colour[0];
            Colour[4] = NavMapByteToUnit(AlphaByte);
            break;
        case 2:
            // Blue full.
            Colour[2] = 1.0f;
            Colour[0] = NavMapByteToUnit(TintByte);
            Colour[1] = Colour[0];
            Colour[4] = NavMapByteToUnit(AlphaByte);
            break;
        case 3:
            // Green and blue full.
            Colour[1] = 1.0f;
            Colour[2] = 1.0f;
            Colour[0] = NavMapByteToUnit(TintByte);
            Colour[4] = NavMapByteToUnit(AlphaByte);
            break;
        case 4:
        {
            // {0xff, tint, 0xff, alpha} packed (FUN_004a1ad0), then every byte
            // scaled back (so red / blue are 255 * (1/255), not a literal 1.0).
            unsigned char const Rgba[4] = {0xff, TintByte, 0xff, AlphaByte};
            Colour[0] = NavMapByteToUnit(Rgba[0]);
            Colour[1] = NavMapByteToUnit(Rgba[1]);
            Colour[2] = NavMapByteToUnit(Rgba[2]);
            Colour[4] = NavMapByteToUnit(Rgba[3]);
            break;
        }
        case 5:
        {
            // {0xff, 0xff, tint, alpha} (FUN_004a1ad0).
            unsigned char const Rgba[4] = {0xff, 0xff, TintByte, AlphaByte};
            Colour[0] = NavMapByteToUnit(Rgba[0]);
            Colour[1] = NavMapByteToUnit(Rgba[1]);
            Colour[2] = NavMapByteToUnit(Rgba[2]);
            Colour[4] = NavMapByteToUnit(Rgba[3]);
            break;
        }
        case 6:
        {
            // {tint, tint, tint, alpha} (FUN_004a1ab0) through FUN_004a1af0.
            unsigned char const Rgba[4] = {TintByte, TintByte, TintByte, AlphaByte};
            Item->Mesh.SetColor(Rgba);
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

void NavMapSetGroupPositions(void const* Data, unsigned int Size)
{
    // FUN_0048d8a0 (cdecl).
    G_NavMapGroupPositions.clear();

    // Retail ignores Size and never advances its record pointer inside the loop (0x0048d8dc
    // advances it once, the loop tail 0x0048d991 does not), so the FIRST record is stored Count
    // times. The port walks the records, and so bounds Count by the records Size holds.
    if (Size < sizeof(int))
        return;
    int Count = 0;
    memcpy(&Count, Data, sizeof(Count));
    unsigned int const MaxCount =
        (unsigned int)((Size - sizeof(int)) / sizeof(FNavMapGroupMember));
    if (Count > 0 && (unsigned int)Count > MaxCount)
        Count = (int)MaxCount;
    FNavMapGroupMember const* Record = reinterpret_cast<FNavMapGroupMember const*>(
        static_cast<unsigned char const*>(Data) + sizeof(int));
    double const kNearOrigin = 128.0; // DAT_005d2ee0 (double)
    for (int Index = 0; Index < Count; ++Index, ++Record)
    {
        FNavMapGroupMember Member;
        if (Record->BaseId != 0)
        {
            // Docked -- the base's position (FUN_0048d780). The member is kept unless all three
            // components lie within 128 of the origin (an unordered compare keeps it).
            Vector Pos;
            NavMapBasePosition(&Pos, Record->BaseId, Record->SystemId);
            if ((fabs((double)Pos.x) < kNearOrigin) &&
                (fabs((double)Pos.y) < kNearOrigin) &&
                (fabs((double)Pos.z) < kNearOrigin))
                continue;

            Member.Pos = Pos;
            Member.BaseId = Record->BaseId;
            Member.SystemId = Record->SystemId;
            Member.RepId = Record->RepId;
            G_NavMapGroupPositions.push_back(Member); // FUN_004a3680(last, 1, &rec)
            continue;
        }

        // In space -- the record's own position under the same 128.0 test.
        if ((fabs((double)Record->Pos.x) < kNearOrigin) &&
            (fabs((double)Record->Pos.y) < kNearOrigin) &&
            (fabs((double)Record->Pos.z) < kNearOrigin))
            continue;

        Member.Pos = Record->Pos;
        Member.BaseId = 0;
        Member.SystemId = Record->SystemId;
        Member.RepId = Record->RepId;
        G_NavMapGroupPositions.push_back(Member);
    }
}

int NeuroNetNavMap::GroupMemberAt(Vector const* MapPos)
{
    // FUN_004a21f0.
    if (SinglePlayer())
        return -1;
    int const Count = (int)G_NavMapGroupPositions.size();

    // The pick radius ShipMarkerSize / max(ZoomScale / 2, 1) * 1.05, squared.
    double Half = (double)ZoomScale * 0.5;
    if (Half < 1.0)
        Half = 1.0;
    double const Radius =
        (double)ShipMarkerSize / Half * (double)kNavMapPickMargin;
    float const Radius2 = (float)(Radius * Radius);

    for (int Index = 0; Index < Count; ++Index)
    {
        FNavMapGroupMember const& Member = G_NavMapGroupPositions[(size_t)Index];
        if (Member.SystemId != CurrentSystem->GetId())
            continue;
        double const Dx = (double)MapPos->x - (double)Member.Pos.x;
        double const Dy = (double)MapPos->y - (double)Member.Pos.y;
        double const Dz = (double)MapPos->z - (double)Member.Pos.z;
        if (Dx * Dx + Dz * Dz + Dy * Dy <= (double)Radius2)
            return Member.RepId;
    }
    return -1;
}

// ----------------------------------------------------------------------------------------
// Picking
// ----------------------------------------------------------------------------------------

Universe::IZone const* NavMapZoneAt(Universe::ISystem const* System, float const* Pos,
                                    unsigned char bNamed, unsigned char bInfo,
                                    unsigned char bShowAll)
{
    // FUN_004a1b50 (cdecl).
    ISpatialPartition* const Tree = System->GetZoneTree();
    if (Tree == nullptr)
        return nullptr;

    // A 0.1 sphere at Pos into a 0x800-slot result.
    Geometry::Sphere Query;
    Query.Center = {Pos[0], Pos[1], Pos[2]};
    Query.Radius = 0.1f;
    FSpatialQueryResult Result; // 0x2008 bytes on the stack, as retail's __chkstk frame
    Result.Capacity = 0x800;
    Result.Count = 0;
    if (SpatialFill(Tree, &Query, &Result) == 0)
        return nullptr;

    Universe::IZone const* Best = nullptr;
    float BestRadius = 1.0e20f; // 0x60ad78ec
    // Retail hands the caller's float[3] straight in as the Vector.
    Vector Point;
    Point = {Pos[0], Pos[1], Pos[2]};
    for (unsigned Index = 0; Index < Result.Count; ++Index)
    {
        Universe::IZone const* const Zone =
            static_cast<Universe::IZone const*>(Result.Items[Index]);
        if (bNamed != 0 && Zone->GetName() == 0)
            continue;
        if (bInfo != 0 && Zone->GetIdsInfo() == 0)
            continue;
        if (bShowAll == 0)
        {
            // The visit map's flags | the zone's own visit byte.
            unsigned char VisitFlags = 0;
            GetPlayerVisitFlagsRetail(Zone->GetId(), &VisitFlags, 1, 0); // FUN_004c4da0
            unsigned char const Visit = (unsigned char)(VisitFlags | Zone->GetVisit());
            if ((Visit & kVisitShown) == 0)
                continue;
            if (bInfo != 0 && (Visit & 8) == 0)
                continue;
        }
        if (!Zone->InZoneXZ(Point, 0.0f))
            continue;
        // Only a strictly smaller radius wins.
        float const Radius = Zone->GetRadius();
        if (Radius < BestRadius)
        {
            BestRadius = Radius;
            Best = Zone;
        }
    }
    return Best;
}

bool NeuroNetNavMap::MapPointUnderCursor(Vector* OutMapPos)
{
    // FUN_00492410. The cursor inside ScreenRect (x kept in double, y rounded to float). x87:
    // a negative (or unordered) offset is rejected, as is one at or past the size: the rect is
    // [0, size).
    int MouseX = 0;
    int MouseY = 0;
    GetClientSoftwareCursor(&MouseX, &MouseY, nullptr); // DAT_00616840 / DAT_00616844
    float const ScreenX = (float)MouseX;
    float const ScreenY = (float)MouseY;
    double const Dx = (double)MouseX - (double)ScreenRectMin.x;
    float const Dy = (float)((double)MouseY -
                                        (double)ScreenRectMin.y);
    if (!(Dx >= 0.0) || !(Dy >= 0.0f))
        return false;
    if (!(Dx < (double)ScreenRectSize.x) || !(Dy < ScreenRectSize.y))
        return false;

    if (ViewMode == kNavMapViewSystem || ViewMode == kNavMapViewUniverse)
    {
        // The camera ray to the map plane, then the map-frame fractions to
        // map units.
        Vector Ray;
        AsCamera(&Camera)->Unproject(&Ray, ScreenX, ScreenY);
        double const K = kNavMapPlaneDepth / (double)Ray.z;
        double const A = (double)Ray.x * K;
        double const B = (double)Ray.y * K;
        float const V = (float)(-(B / ((double)MapSize.y * 0.5)));
        OutMapPos->x = (float)(A / ((double)MapSize.x * 0.5) *
                                          (double)MapExtentX);
        OutMapPos->y = 0.0f;
        OutMapPos->z = (float)((double)V *
                                          (double)MapExtentZ);
        return true;
    }
    if (ViewMode != kNavMapViewSystemZoomed)
        return false;

    // Zoomed in -- the ray's point as fractions of the zoomed frame, less
    // the pan, back to map units.
    Vector Ray;
    AsCamera(&Camera)->Unproject(&Ray, ScreenX, ScreenY);
    double const K = kNavMapPlaneDepth / (double)Ray.z;
    double const A = (double)Ray.x * K;
    float const B = (float)((double)Ray.y * K);
    double const U = A / ((double)MapSize.x * 0.5) * 0.5 + 0.5;
    double const V = -1.0 / ((double)MapSize.y * 0.5) * (double)B *
                         0.5 +
                     0.5;
    double const InvZoom = 1.0 / (double)ZoomScale;
    float const ZoomedX = (float)((double)MapSize.x * InvZoom);
    float const ZoomedY = (float)((double)MapSize.y * InvZoom);
    float const FracX = (float)(U * (double)ZoomedX);
    float const HalfZoomedY = (float)((double)ZoomedY * 0.5);
    double const LocalX = (double)FracX - (double)ZoomedX * 0.5;
    float const LocalY = (float)(V * (double)ZoomedY -
                                            (double)HalfZoomedY);
    float const NegPanY = -PanOffset.y;
    double const PannedX = LocalX - (double)PanOffset.x;
    double const PannedY = (double)LocalY - (double)NegPanY;
    float const HalfY = (float)((double)MapSize.y * 0.5);
    float const SumX = (float)((double)MapSize.x * 0.5 + PannedX);
    double const SumY = (double)HalfY + PannedY;
    double const FracY = SumY / (double)MapSize.y;
    OutMapPos->x = (float)(
        (((double)SumX / (double)MapSize.x) * 2.0 - 1.0) *
        (double)MapExtentX);
    OutMapPos->y = 0.0f;
    OutMapPos->z = (float)((FracY * 2.0 - 1.0) * (double)MapExtentZ);
    return true;
}

bool NeuroNetNavMap::CursorRayPoint(Vector* OutPoint)
{
    // FUN_0049e890 -- the same ScreenRect test as FUN_00492410.
    int MouseX = 0;
    int MouseY = 0;
    GetClientSoftwareCursor(&MouseX, &MouseY, nullptr);
    float const ScreenX = (float)MouseX;
    float const ScreenY = (float)MouseY;
    double const Dx = (double)MouseX - (double)ScreenRectMin.x;
    float const Dy = (float)((double)MouseY -
                                        (double)ScreenRectMin.y);
    if (!(Dx >= 0.0) || !(Dy >= 0.0f))
        return false;
    if (!(Dx < (double)ScreenRectSize.x) || !(Dy < ScreenRectSize.y))
        return false;

    // The cursor on the Win3D camera's near plane, turned by the camera
    // (a copy of its orientation, FUN_00423b90).
    FSpaceCamera const* const Cam = Win3DGetCamera(); // DAT_0067dbf8
    Vector Local;
    Local.x = (float)(((double)ScreenX -
                                  (double)Cam->ScreenCenterX) /
                                 (double)Cam->XScale *
                                 (double)Cam->ZNear);
    Local.y = (float)(((double)ScreenY -
                                  (double)Cam->ScreenCenterY) /
                                 (double)Cam->YScale *
                                 (double)Cam->ZNear);
    Local.z = -Cam->ZNear;
    Matrix Orientation;
    Orientation = Cam->World;
    Vector Turned;
    Win3DTransformByMatrix(Turned, Orientation, Local);

    // Scaled onto this control's depth (Offset z + Position z), moved by
    // (0.0025, -0.001) and made relative to Offset + Position in x / y; z is the scaled ray's
    // own and then 0.
    double const K = ((double)Offset.z + (double)Position.z) /
                     (double)Turned.z;
    float const X = (float)((double)Turned.x * K);
    float const Y = (float)((double)Turned.y * K);
    double const Z = K * (double)Turned.z;
    double const OriginX = (double)Position.x + (double)Offset.x;
    float const OriginY = (float)((double)Offset.y +
                                             (double)Position.y);
    OutPoint->x = (float)((double)X +
                                     (double)kNavMapRayOffsetX);
    OutPoint->y = (float)((double)Y -
                                     (double)kNavMapRayOffsetY);
    OutPoint->z = (float)Z;
    OutPoint->x = (float)((double)OutPoint->x - OriginX);
    OutPoint->y = (float)((double)OutPoint->y -
                                     (double)OriginY);
    OutPoint->z = 0.0f;
    return true;
}

FNavMapItem* NeuroNetNavMap::ItemAt(Vector const* MapPos, unsigned char bSkipWaypoints)
{
    // FUN_00496d40.
    for (std::list<FNavMapItem*>::iterator It = Items.begin(); It != Items.end(); ++It)
    {
        FNavMapItem* const Item = *It;
        if (bSkipWaypoints != 0 && (Item->Kind == kNavMapItemWaypoint || Item->Kind == kNavMapItemBestPath))
            continue;
        if (Item->bShown == 0)
            continue;

        // The distance in the XZ plane, squared.
        double const Dx = (double)MapPos->x - (double)Item->Position.x;
        double const Dz = (double)MapPos->z - (double)Item->Position.z;
        double const Dist2 = Dz * Dz + Dx * Dx;

        // The pick radius -- a universe-view system's is 1.5 x; the markers
        // (Kind 2 / 3 / 4) shrink with the zoom (over max(ZoomScale / 2, 1)), the rest follow
        // SystemScale; then the 1.05 margin.
        double Radius = (double)Item->Size;
        if ((Item->Type & OBJ_SUN) != 0)
            Radius *= (double)kNavMapSystemPickScale;
        if (Item->Kind == kNavMapItemPlayer || Item->Kind == kNavMapItemWaypoint || Item->Kind == kNavMapItemBestPath)
        {
            double Half = (double)ZoomScale * 0.5;
            if (Half < 1.0)
                Half = 1.0;
            Radius /= Half;
        }
        else
        {
            Radius *= (double)SystemScale;
        }
        Radius *= (double)kNavMapPickMargin;

        if (Dist2 <= Radius * Radius)
            return Item;
    }
    return nullptr;
}

// ----------------------------------------------------------------------------------------
// Waypoint markers
// ----------------------------------------------------------------------------------------

bool NeuroNetNavMap::ResolveBestPathWaypoint(int Index, Vector* OutPos, unsigned* OutSystem)
{
    // FUN_004a0800. The cached answer while the waypoint's hash matches.
    unsigned const Hash = BestPathWaypointHash(Index); // FUN_004c5530
    if (Hash == CachedWaypointHash)
    {
        *OutPos = CachedWaypointPos;
        *OutSystem = CachedWaypointSystem;
        return true;
    }

    // The record is used without a null test, as in retail.
    FmtStr::Val const* Token = BestPathGetWaypoint(Index)->Marker.Head; // FUN_004c4ff0
    unsigned char bSystemKnown = 0;
    for (; Token != nullptr; Token = Token->Next)
    {
        unsigned short const Tag = Token->TypeTag;
        if (Tag == FmtStr::TagSystem)
        {
            // 'S' -- the star system.
            *OutSystem = Token->Value;
            bSystemKnown = 1;
            continue;
        }
        if (Tag == FmtStr::TagNavMarker)
        {
            // 'N' -- a nav marker: {system, ?, position}.
            FmtStr::NavMarker const* const Marker = Token->Marker;
            *OutSystem = Marker->SystemId;
            *OutPos = Marker->Position;
            CachedWaypointPos = Marker->Position;
            CachedWaypointSystem = *OutSystem;
            CachedWaypointHash = Hash;
            return true;
        }
        if (Tag != FmtStr::TagBase)
            continue;

        // 'B' -- the base: the system object docking with it, searched in
        // the 'S' system (when one came first) and then, as retail's iterator runs on, in every
        // system after the first.
        unsigned const BaseId = Token->Value;
        Universe::ISystem const* System = Universe::GetFirstSystem();
        if (bSystemKnown != 0)
            System = Universe::get_system(*OutSystem);
        while (System != nullptr)
        {
            Universe::FSystemObject Object;
            Object.Nickname.Length = 0;
            Object.Nickname.Data[0] = '\0';
            Object.Reputation.Length = 0;
            Object.Reputation.Data[0] = '\0';
            Object.NextRing.Length = 0;
            Object.NextRing.Data[0] = '\0';
            Object.PrevRing.Length = 0;
            Object.PrevRing.Data[0] = '\0';
            unsigned const Count = (unsigned)System->GetObjectCount();
            for (unsigned Slot = 0; Slot < Count; ++Slot)
            {
                if (!System->GetSystemObject(Slot, &Object))
                    continue;
                if (Object.DockWith != BaseId)
                    continue;
                *OutPos = Object.Pos;
                *OutSystem = System->GetId();
                CachedWaypointPos = *OutPos;
                CachedWaypointSystem = *OutSystem;
                CachedWaypointHash = Hash;
                return true;
            }
            System = Universe::GetNextSystem();
        }
    }
    return false;
}

bool NeuroNetNavMap::RefreshWaypointItems()
{
    // FUN_00496e50.
    unsigned char bMoved = 0;

    // One marker per player waypoint (created on first use).
    int const WaypointCount = GetPlayerWaypointCountRetail(); // FUN_004c4690
    for (int Index = 0; Index < WaypointCount; ++Index)
    {
        if (WaypointItems[Index] == nullptr)
        {
            // No null test of the new item, as in retail.
            FNavMapItem* const Item =
                AddItem(kNavMapItemWaypoint, 0, 0.0f, 0.0f, 0.0f,
                        (float)((double)WaypointMarkerSize +
                                           (double)WaypointMarkerSize),
                        "NAV_waypointdiamond", 0x219b, 0, 0.0f, 0, 0);
            WaypointItems[Index] = Item;
            Item->Variant = Index + 1;
            Item->Ordinal = Index + 1;
            Item->bShown = 1;
            NavMapTintFromPalette(Item, G_NnPaletteViolet);
        }

        FNavMapItem* const Item = WaypointItems[Index];
        FPlayerWaypointRecord const* const Record = GetPlayerWaypointRetail(Index); // FUN_004c46a0
        // The record's +0x0c is compared with the current system's id.
        if (Record == nullptr || Record->SystemId != CurrentSystem->GetId())
        {
            Item->bShown = 0;
            continue;
        }

        // The first and the last waypoint show their id; the markers
        // between show none.
        int Number = Record->AutoId;
        if (Index > 0 && Index < WaypointCount - 1)
            Number = 0;
        Item->bShown = 1;
        Item->Ordinal = Record->AutoId;
        double const Scale = (double)SystemScale;
        Vector const Pos = {(float)(Scale * (double)Record->Pos.x),
                            (float)(Scale * (double)Record->Pos.y),
                            (float)(Scale * (double)Record->Pos.z)};
        // x87: any component not equal (or unordered) moves the marker.
        if ((Item->Position.x == Pos.x) && (Item->Position.y == Pos.y) &&
            (Item->Position.z == Pos.z) && Item->Variant == Number)
            continue;

        Item->Position = Pos;
        Item->Variant = Number;
        bMoved = 1;
    }
    for (int Index = WaypointCount; Index < 0x63; ++Index)
    {
        if (WaypointItems[Index] != nullptr)
            WaypointItems[Index]->bShown = 0;
    }

    // One marker per best-path waypoint.
    unsigned char bPathChanged = 0;
    int const PathCount = BestPathGetWaypointCount(); // FUN_004c4fb0
    int NextNumber = 1;
    for (int Index = 0; Index < PathCount; ++Index)
    {
        if (BestPathItems[Index] == nullptr)
        {
            FNavMapItem* const Item =
                AddItem(kNavMapItemBestPath, 0, 0.0f, 0.0f, 0.0f,
                        (float)((double)WaypointMarkerSize +
                                           (double)WaypointMarkerSize),
                        "NAV_waypointdiamond", 0x219b, 0, 0.0f, 0, 0);
            BestPathItems[Index] = Item;
            Item->bShown = 0;
            bPathChanged = 1;
            NavMapTintFromPalette(Item, G_NnPaletteViolet);
        }

        FNavMapItem* const Item = BestPathItems[Index];
        // The record's kind (low nibble of +0x18): 0xa numbered stops,
        // 9 no number, anything else -1. No null test of the record, as in retail.
        FBestPathWaypoint* const Waypoint = BestPathGetWaypoint(Index); // FUN_004c4ff0
        unsigned const RecordKind = Waypoint->ObjectiveState & kObjectiveStateMask;
        if (RecordKind == kObjectiveStateNumbered)
            Item->Variant = NextNumber++;
        else if (RecordKind == kObjectiveStateNoNumber)
            Item->Variant = 0;
        else
            Item->Variant = -1;

        // The record's own position (FUN_004c52d0), else FUN_004a0800.
        Vector Pos;
        unsigned SystemId = 0;
        bool bResolved = Waypoint->ResolvePosition(&Pos, &SystemId);
        if (!bResolved)
        {
            Vector Resolved;
            bResolved = ResolveBestPathWaypoint(Index, &Resolved, &SystemId);
            Pos = Resolved;
        }
        if (!bResolved)
        {
            Item->bShown = 0;
            continue;
        }
        if (SystemId != CurrentSystem->GetId())
        {
            Item->bShown = 0;
            continue;
        }

        Item->bShown = 1;
        double const Scale = (double)SystemScale;
        float const Scaled[3] = {(float)((double)Pos.x * Scale),
                                 (float)((double)Pos.y * Scale),
                                 (float)((double)Pos.z * Scale)};
        if ((Item->Position.x == Scaled[0]) && (Item->Position.y == Scaled[1]) &&
            (Item->Position.z == Scaled[2]))
            continue;

        Item->Position = {Scaled[0], Scaled[1], Scaled[2]};
        bMoved = 1;
        bPathChanged = 1;
    }
    for (int Index = PathCount; Index < 0x63; ++Index)
    {
        if (BestPathItems[Index] != nullptr)
            BestPathItems[Index]->bShown = 0;
    }

    if (bPathChanged != 0)
        RefreshMissionZones(); // FUN_004a0580

    // The objectives follow the waypoints while there are some and no best
    // path with a text, else the best path.
    if (GetPlayerWaypointCountRetail() == 0 || !BestPathHasText())
    {
        if (GetPlayerWaypointCountRetail() != 0 && bBestPathObjectives != 0)
        {
            bBestPathObjectives = 0;
            RefreshObjectives(); // FUN_0049f7a0
        }
        else if (BestPathHasText() && bBestPathObjectives == 0)
        {
            bBestPathObjectives = 1;
            RefreshObjectives();
        }
    }

    if (G_bNavMapRouteChanged != 0)
    {
        RefreshObjectives();
        RefreshMissionInfo(); // FUN_0049a580
    }

    // The clear-all button with the waypoint count.
    if (GetPlayerWaypointCountRetail() == LastWaypointCount)
        return bMoved != 0;

    LastWaypointCount = GetPlayerWaypointCountRetail();
    unsigned const bHide =
        (GetPlayerWaypointCountRetail() == 0 || bBestPathObjectives != 0) ? 1u : 0u;
    ClearAllWaypointsButton->SetProperty(kWinPropHide, bHide, 0);
    ClearAllWaypointsText->SetProperty(kWinPropHide, bHide, 0);
    RefreshObjectives();
    BuildJumpLinks(); // FUN_004975a0
    return bMoved != 0;
}

// ----------------------------------------------------------------------------------------
// Item placement
// ----------------------------------------------------------------------------------------

void NeuroNetNavMap::PlaceItems()
{
    // FUN_00496600. The zoomed frame -- its size (MapSize * ZoomScale)
    // and its corner (the pan scaled, less the half size scaled), with retail's float stores.
    double const Zoom = (double)ZoomScale;
    float const ZoomLess1 = (float)(Zoom - 1.0);
    float const NegHalfX = (float)(-((double)MapSize.x * 0.5));
    float const NegHalfY = (float)(-((double)MapSize.y * 0.5));
    float const HalfZ = (float)((double)MapSize.z * 0.5);
    float const NegHalfZ = -HalfZ;
    float const GrowX = (float)((double)MapSize.x * 0.5 *
                                           (double)ZoomLess1);
    double const GrowY = (double)MapSize.y * 0.5 * (double)ZoomLess1;
    double const GrowZ = (double)HalfZ * (double)ZoomLess1;
    float const CornerX0 = (float)((double)NegHalfX -
                                              (double)GrowX);
    float const CornerY0 = (float)((double)NegHalfY - GrowY);
    double const CornerZ0 = (double)NegHalfZ - GrowZ;
    float const PanY = (float)((double)PanOffset.y * Zoom);
    float const PanZ = (float)((double)PanOffset.z * Zoom);
    float const OriginX = (float)((double)PanOffset.x * Zoom +
                                             (double)CornerX0);
    float const OriginY = (float)((double)PanY +
                                             (double)CornerY0);
    float const OriginZ = (float)((double)PanZ + CornerZ0);
    float const FrameX = (float)((double)MapSize.x * Zoom);
    float const FrameY = (float)((double)MapSize.y * Zoom);
    float const FrameZ = (float)((double)MapSize.z * Zoom);

    IEngine* const Engine = DALib::g_Engine;
    for (std::list<FNavMapItem*>::iterator It = Items.begin(); It != Items.end(); ++It)
    {
        FNavMapItem* const Item = *It;
        int const Kind = Item->Kind;
        int const Type = Item->Type;
        // Stars and objects only with a type the mask lets through.
        if ((Kind == kNavMapItemSolar || Kind == 1) && (SolarTypeMask & (unsigned)Type) == 0)
            continue;

        if (Kind == kNavMapItemPlayer)
        {
            // The player marker pinned to the map's edge, pointing out.
            unsigned char const bWasClamped = bItemClamped;
            bItemClamped = 0;
            if (Item->Position.x > kNavMapEdge)
            {
                Item->Position.x = kNavMapEdge;
                bItemClamped = 1;
                Item->Heading = 0.0f;
            }
            if (Item->Position.x < -kNavMapEdge)
            {
                Item->Position.x = -kNavMapEdge;
                bItemClamped = 1;
                Item->Heading = 180.0f;
            }
            if (Item->Position.z > kNavMapEdge)
            {
                Item->Position.z = kNavMapEdge;
                bItemClamped = 1;
                Item->Heading = 270.0f;
            }
            if (Item->Position.z < -kNavMapEdge)
            {
                Item->Position.z = -kNavMapEdge;
                bItemClamped = 1;
                Item->Heading = 90.0f;
            }
            // The mesh follows the change -- the off-screen arrow, or the
            // position marker back.
            if (bWasClamped != bItemClamped)
            {
                if (bItemClamped != 0)
                    NavMapReloadItemMesh(Item, "NAV_offscreenarrow");
                else
                    NavMapReloadItemMesh(Item, "NNM_SM_INFO_POSITION");
            }
        }
        else
        {
            // The rest clamped to the extents.
            if (Item->Position.x > MapExtentX)
                Item->Position.x = MapExtentX;
            if (-MapExtentX > Item->Position.x)
                Item->Position.x = -MapExtentX;
            if (Item->Position.z > MapExtentZ)
                Item->Position.z = MapExtentZ;
            if (-MapExtentZ > Item->Position.z)
                Item->Position.z = -MapExtentZ;
        }

        // The item's place in the zoomed frame (z at the map plane).
        float const TwiceExtZ = (float)((double)MapExtentZ +
                                                   (double)MapExtentZ);
        double const U = ((double)Item->Position.x + (double)MapExtentX) /
                         ((double)MapExtentX + (double)MapExtentX);
        double const V = ((double)MapExtentZ + (double)Item->Position.z) /
                         (double)TwiceExtZ;
        Vector Place;
        Place.x = (float)((double)OriginX + U * (double)FrameX);
        Place.y = (float)((double)OriginY +
                                      (1.0 - V) * (double)FrameY);
        Place.z = (float)((double)OriginZ + (double)FrameZ);

        // The size -- the markers (Kind 2 / 3 / 4) shrink with the zoom
        // (during a zoom from the start distance to the end one), the rest follow SystemScale.
        double Size = (double)Item->Size;
        if (Kind == kNavMapItemPlayer || Kind == kNavMapItemWaypoint || Kind == kNavMapItemBestPath)
        {
            if (bTransition != 0 && bViewSwitch == 0)
            {
                double HalfFrom = (double)MapExtentX /
                                  (double)ZoomDistance * 0.5;
                if (HalfFrom < 1.0)
                    HalfFrom = 1.0;
                double const SizeFrom = Size / HalfFrom;
                double HalfTo = (double)MapExtentX /
                                ((double)TransitionDelta.z +
                                 (double)ZoomDistance) *
                                0.5;
                if (HalfTo < 1.0)
                    HalfTo = 1.0;
                Size = (Size / HalfTo - SizeFrom) * (double)TransitionEase + SizeFrom;
            }
            else
            {
                double Half = Zoom * 0.5;
                if (Half < 1.0)
                    Half = 1.0;
                Size = Size / Half;
            }
        }
        else
        {
            Size *= (double)SystemScale;
        }
        Size = Size / (double)TwiceExtZ * (double)FrameX;
        if ((Type & OBJ_SUN) != 0)
            Size *= (double)kNavMapSystemMeshScale;
        float const MeshScale = (float)(Size * (double)kNavMapMeshScale);
        Place.z = kNavMapItemDepth; // overwrites the frame z computed above, as retail does

        // The rotation about z by Heading (cos of the unrounded angle, sin
        // of the float one), scaled through I3DMathEngine::Scale, written back; then the
        // position and UpdateInstance.
        double const Radians = (double)Item->Heading *
                               (double)kNavMapDegToRad;
        float const RadiansF = (float)Radians;
        Transform Xform;
        Xform = *Engine->GetInstanceTransform(Item->Mesh.EngineInstance);
        double const Cos = cos(Radians);
        double const Sin = sin((double)RadiansF);
        Xform.Rotation.E[0][2] = 0.0f;
        Xform.Rotation.E[1][2] = 0.0f;
        Xform.Rotation.E[2][0] = 0.0f;
        Xform.Rotation.E[2][1] = 0.0f;
        Xform.Rotation.E[2][2] = 1.0f;
        Xform.Rotation.E[0][0] = (float)Cos;
        Xform.Rotation.E[0][1] = (float)(-Sin);
        Xform.Rotation.E[1][0] = (float)Sin;
        Xform.Rotation.E[1][1] = (float)Cos;
        if (G_NavMapMath == nullptr)
            G_NavMapMath = Acquire3DMathEngine(); // FUN_005b73e0
        G_NavMapMath->Scale(Xform.Rotation, Xform.Rotation, MeshScale);
        Engine->SetInstanceMatrix(Item->Mesh.EngineInstance, &Xform);
        Engine->SetInstancePosition(Item->Mesh.EngineInstance, &Place);
        Engine->UpdateInstance(Item->Mesh.EngineInstance, 0, nullptr);

        // An object with an id takes the visit map's flags; bit 0 shows it
        // (or bDebugShowAll every one).
        if (Item->Id == 0)
            continue;

        unsigned char VisitFlags = 0;
        GetPlayerVisitFlagsRetail(Item->Id, &VisitFlags, 0, 0); // FUN_004c4da0
        Item->Visit = (unsigned char)(Item->Visit | VisitFlags);
        Item->bShown = (unsigned char)(Item->Visit & kVisitShown);
        if (bDebugShowAll != 0)
            Item->bShown = 1;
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
    void NavMapTintTexts(NeuroNetNavMap* Map, unsigned char Alpha, uintptr_t bFlag)
    {
        unsigned long Colour = G_NnPaletteCyan;
        reinterpret_cast<unsigned char*>(&Colour)[3] = Alpha;
        Map->SystemNameText->SetProperty(kWinPropColour, reinterpret_cast<uintptr_t>(&Colour), bFlag);
        for (int Index = 0; Index < 4; ++Index)
            Map->FactionLabels[Index]->SetProperty(kWinPropColour, reinterpret_cast<uintptr_t>(&Colour),
                                                   bFlag);
        unsigned long GridColour = G_NnPaletteCyan;
        reinterpret_cast<unsigned char*>(&GridColour)[3] = Alpha;
        for (int Index = 0; Index < 8; ++Index)
            Map->GridLetters[Index]->SetProperty(kWinPropColour, reinterpret_cast<uintptr_t>(&GridColour),
                                                 bFlag);
        for (int Index = 0; Index < 8; ++Index)
            Map->GridNumbers[Index]->SetProperty(kWinPropColour, reinterpret_cast<uintptr_t>(&GridColour),
                                                 bFlag);
    }

    // DAT_00679bb0's own alpha byte (the colour copied unchanged at the end of a switch).
    unsigned char NavMapPaletteAlpha()
    {
        return reinterpret_cast<unsigned char const*>(&G_NnPaletteCyan)[3];
    }

    // The fade's alpha: ftol((1 - Ease) * the palette's alpha byte).
    unsigned char NavMapFadeAlpha(float Ease)
    {
        int const PaletteAlpha = NavMapPaletteAlpha();
        return (unsigned char)(
            (int)((1.0 - (double)Ease) * (double)PaletteAlpha));
    }
}

void NeuroNetNavMap::Update()
{
    // LAB_00494920. Retail keeps the hover record(s) below in an SEH frame; the
    // port tears them down explicitly on its only (non-throwing) path.
    Win3D::Update();       // FUN_005a17b0
    ButtonMover::Update(); // FUN_0055e170 (+0x330)
    SyncSidePanels();      // FUN_004a1620

    // The ship button shows unless the player's own system is open (not
    // the universe) or a transition runs; SetProperty(1, hide) only on a change of the visible
    // bit.
    unsigned const ShownSystem = CurrentSystem->GetId();
    unsigned char bShipButton = 1;
    if (ShownSystem == GetPlayerStarSystemIdRetail() && ViewMode != kNavMapViewUniverse)
        bShipButton = 0;
    if (bTransition != 0)
        bShipButton = 0;
    if (bShipButton != (unsigned char)((ShipButton->Flags >> 1) & 1))
        ShipButton->SetProperty(kWinPropHide, bShipButton == 0 ? 1u : 0u, 0);

    // The object tools close once the cursor moved away from where they opened (squared
    // distance strictly over 0.005; unordered does not close).
    if (bObjectToolsShown != 0)
    {
        Vector Ray;
        if (CursorRayPoint(&Ray))
        {
            float const Dx = (float)((double)Ray.x -
                                                (double)ClickRayPos.x);
            float const Dy = (float)((double)Ray.y -
                                                (double)ClickRayPos.y);
            Ray.z = (float)((double)Ray.z -
                                        (double)ClickRayPos.z);
            if ((double)Dy * (double)Dy +
                    (double)Dx * (double)Dx >
                (double)kNavMapToolsCloseDist2)
            {
                bObjectToolsShown = 0;
                HideObjectTools(); // FUN_0049f0e0
            }
        }
    }

    // The map frame's corners from MapOrigin / MapSize.
    MapCorner0[0] = MapOrigin[0];
    MapCorner0[1] = MapOrigin[1];
    MapCorner0[2] = MapOrigin[2];
    MapCorner1[0] = MapOrigin[0];
    MapCorner1[1] = MapOrigin[1];
    MapCorner1[2] = MapOrigin[2];
    MapCorner1[0] = (float)((double)MapSize.x +
                                       (double)MapCorner1[0]);
    MapCorner2[0] = MapOrigin[0];
    MapCorner2[1] = MapOrigin[1];
    MapCorner2[2] = MapOrigin[2];
    {
        // FUN_00422b80: the Vector built from the three rounded sums, then copied in.
        float const X = (float)((double)MapCorner2[0] +
                                           (double)MapSize.x);
        float const Y = (float)((double)MapCorner2[1] +
                                           (double)MapSize.y);
        float const Z = (float)((double)MapCorner2[2] +
                                           (double)MapSize.z);
        MapCorner2[0] = X;
        MapCorner2[1] = Y;
        MapCorner2[2] = Z;
    }
    MapCorner3[0] = MapOrigin[0];
    MapCorner3[1] = MapOrigin[1];
    MapCorner3[2] = MapOrigin[2];
    MapCorner3[1] = (float)((double)MapSize.y +
                                       (double)MapCorner3[1]);

    // The first frame after Draw builds the system view; a requested focus
    // point (FUN_004a2aa0) is scaled into the map and zoomed on.
    if (bSystemViewPending != 0 && bDrawnOnce != 0)
    {
        bSystemViewPending = 0;
        BuildSystemItems(); // FUN_004917c0
        AddPlayerMarker();  // FUN_00491410
        PlaceItems();       // FUN_00496600
        if (G_bNavMapRequestedPos != 0)
        {
            G_bNavMapRequestedPos = 0;
            double const Scale = (double)SystemScale;
            G_NavMapRequestedPos.x =
                (float)((double)G_NavMapRequestedPos.x * Scale);
            G_NavMapRequestedPos.y =
                (float)((double)G_NavMapRequestedPos.y * Scale);
            G_NavMapRequestedPos.z =
                (float)(Scale * (double)G_NavMapRequestedPos.z);
            ClickU = (float)(
                ((double)G_NavMapRequestedPos.x + (double)MapExtentX) /
                ((double)MapExtentX + (double)MapExtentX));
            ClickV = (float)(
                ((double)G_NavMapRequestedPos.z + (double)MapExtentZ) /
                ((double)MapExtentZ + (double)MapExtentZ));
            ZoomToClick(); // FUN_0049f1a0
        }
    }

    // A pending system (set by MouseEvent / SetProperty) once no transition
    // runs.
    if (bTransition == 0 && PendingSystem != nullptr)
    {
        Universe::ISystem const* const Pending = PendingSystem;
        if (Pending == CurrentSystem && (ViewMode == kNavMapViewSystemZoomed || ViewMode == kNavMapViewSystem))
        {
            // It is open -- done.
            PendingSystem = nullptr;
        }
        else if (ViewMode != kNavMapViewSystem && ViewMode != kNavMapViewSystemZoomed)
        {
            // The universe view zooms into its star first (sound 8); no
            // star, no switch.
            for (std::list<FNavMapItem*>::iterator It = Items.begin(); It != Items.end(); ++It)
            {
                FNavMapItem* const Item = *It;
                if (Item->System != Pending)
                    continue;
                CurrentSystem = Item->System;
                bViewSwitch = 1;
                bTransition = 1;
                TransitionView = kNavMapViewSystem;
                TransitionTime = 0.0f;
                TransitionDuration = kNavMapSwitchSeconds;
                PlayOrRewindUiSoundSlot(kUiSoundNavMapFade); // FUN_005645c0(8)
                break;
            }
        }
        else
        {
            // From a system straight to the other one.
            SetFilterMode(kNavMapFilterPhysical); // FUN_004a0220
            CurrentSystem = PendingSystem;
            NavMapShowSystemName(SystemNameText, CurrentSystem, SkipSystemIds);
            ZoomScale = 1.0f;
            bViewSwitch = 0;
            bTransition = 0;
            EnterSystemView(); // FUN_0049e1d0
            TransitionView = ViewMode;
        }
    }

    unsigned char bRebuild = 0;
    float const FrameTime = (float)GetClientFrameTimeCapped(); // FUN_0042d680

    // The hover tip -- skipped when the ToolTip was fed this frame or the
    // info card / base list / known-objects filter mode (4 / 6 / 7) is up.
    if (!NnToolTipWasFedThisFrame() && G_NavMapFilterMode != kNavMapFilterLegend && G_NavMapFilterMode != kNavMapFilterInfoCard &&
        G_NavMapFilterMode != kNavMapFilterBaseList)
    {
        Vector MapPos;
        if (MapPointUnderCursor(&MapPos))
        {
            FNavMapItem* const Item = ItemAt(&MapPos, 0);
            if (Item != nullptr)
            {
                FToolTipHoverInfo Record;
                ToolTipHoverInit(&Record); // FUN_004144b0 + FUN_00413df0(0, -1), -1 / 0 / 0
                if (Item->Kind == kNavMapItemBestPath && Item->TooltipText.c_str()[0] != L'\0')
                {
                    // A best-path marker with its own text (wcscmp against
                    // L"" at DAT_005c8ce0) shows that text, always fed.
                    ToolTipHoverSetCaption(&Record, Item->TooltipText.c_str());
                    NavMapPlaceHoverAtCursor(&Record);
                    NavMapSubmitHover(&Record);
                }
                else
                {
                    // The item's name, keyed by the item; fed only with a
                    // name.
                    Record.IdsAlt = Item->StridName;
                    Record.Ids = (int)reinterpret_cast<intptr_t>(Item);
                    NavMapPlaceHoverAtCursor(&Record);
                    if (Record.IdsAlt != 0)
                        NavMapSubmitHover(&Record);
                }
                // The record's dtor: ~FToolTipHoverInfo.
            }
            else if (ViewMode != kNavMapViewUniverse)
            {
                int Rep = GroupMemberAt(&MapPos); // FUN_004a21f0
                if (Rep != -1)
                {
                    // A group member -- named (Reputation::Vibe::GetName's
                    // display name) unless it has an affiliation.
                    FToolTipHoverInfo Record;
                    ToolTipHoverInit(&Record);
                    // Only read when GetAffiliation returns 0 (it then wrote it).
                    unsigned Affiliation = 0;
                    if (Reputation::Vibe::GetAffiliation(Rep, Affiliation, false) != 0 ||
                        Affiliation == kNoAffiliation)
                    {
                        FmtStr Name1; // [esp+0xd4]
                        FmtStr Name2; // [esp+0xbc]
                        wchar_t const* Display = nullptr;
                        if (Reputation::Vibe::GetName(Rep, Name1, Name2, Display) == 0)
                        {
                            if (Display != nullptr)
                            {
                                ToolTipHoverSetCaption(&Record, Display);
                            }
                            else if (Record.CaptionW != nullptr && Record.CaptionW[0] != L'\0')
                            {
                                Record.CaptionW[0] = L'\0'; // FUN_00414280
                            }
                            Record.Ids = Rep + 1;
                            NavMapPlaceHoverAtCursor(&Record);
                            NavMapSubmitHover(&Record);
                        }
                    }
                    // The record's dtor: ~FToolTipHoverInfo.
                }
                else
                {
                    // The smallest named, visited zone under the cursor
                    // (map units back to system units).
                    float const InvScale =
                        (float)(1.0 / (double)SystemScale);
                    Vector Pos;
                    Pos.x = (float)((double)MapPos.x *
                                                (double)InvScale);
                    Pos.y = (float)((double)InvScale *
                                                (double)MapPos.y);
                    Pos.z = (float)((double)InvScale *
                                                (double)MapPos.z);
                    Universe::IZone const* const Zone =
                        NavMapZoneAt(CurrentSystem, &Pos.x, 1, 0, bDebugShowAll); // FUN_004a1b50
                    if (Zone != nullptr)
                    {
                        FToolTipHoverInfo Record;
                        ToolTipHoverInit(&Record);
                        Record.IdsAlt = Zone->GetName(); // IZone +0x84
                        Record.Ids = (int)reinterpret_cast<intptr_t>(Zone);
                        NavMapPlaceHoverAtCursor(&Record);
                        if (Record.IdsAlt != 0)
                            NavMapSubmitHover(&Record);
                    }
                }
            }
        }
    }

    // The drag. A press (MouseEvent) arms it; with the left button still
    // down and no transition it starts after more than 4 px (Manhattan) and pans the map by
    // twice the cursor's move over the frame's pixel size, clamped to half MapSize.
    if (bMouseDown != 0)
    {
        int MouseX = 0;
        int MouseY = 0;
        GetClientSoftwareCursor(&MouseX, &MouseY, nullptr);
        if (bTransition == 0 && (GetClientMouseButtons() & 1) != 0)
        {
            if (bDragging == 0 && abs(DragMouseY - MouseY) + abs(DragMouseX - MouseX) > 4)
                bDragging = 1;
        }
        else
        {
            bMouseDown = 0;
            bDragging = 0;
        }
        if (bDragging != 0)
        {
            double const MoveX = (double)(MouseX - DragMouseX) * 2.0 /
                                 (double)ScreenRectSize.x;
            double const MoveY = (double)(DragMouseY - MouseY) * 2.0 /
                                 (double)ScreenRectSize.y;
            float const PanScale = (float)(
                (double)MapSize.x /
                ((double)ZoomScale + (double)ZoomScale));
            float const PanX = (float)(MoveX * (double)PanScale);
            double const PanY = MoveY * (double)PanScale;
            double const PanZ = (double)PanScale * 0.0;
            PanOffset.x = (float)((double)PanX +
                                              (double)PanOffset.x);
            PanOffset.y = (float)(PanY + (double)PanOffset.y);
            PanOffset.z = (float)(PanZ + (double)PanOffset.z);

            // Each bound only when strictly passed;
            // the upper one is tested only when the lower one was not.
            float const HalfX = (float)((double)MapSize.x * 0.5);
            float const HalfY = (float)((double)MapSize.y * 0.5);
            if (-HalfX > PanOffset.x)
                PanOffset.x = -HalfX;
            else if (PanOffset.x > HalfX)
                PanOffset.x = HalfX;
            if (-HalfY > PanOffset.y)
                PanOffset.y = -HalfY;
            else if (PanOffset.y > HalfY)
                PanOffset.y = HalfY;

            SetMapMeshTransform(ViewMode, 1.0f); // FUN_004963d0
            DragMouseX = MouseX;
            DragMouseY = MouseY;
            bRebuild = 1;
            PlaceGridLabels(); // FUN_0049fbf0
        }
    }

    // ScreenRect -- the frame's two corners (with G_NavMapScreenRectOffset's
    // offset, at z -1.25) through the Win3D camera, floored; then this map's own camera takes
    // the Win3D camera's near / far / half fov and ScreenRect as its viewport.
    FSpaceCamera* const SceneCamera = Win3DGetCamera(); // DAT_0067dbf8
    Vector Corner;
    Corner.x = (float)((double)G_NavMapScreenRectOffset[0] +
                                   (double)MapCorner0[0]);
    Corner.y = (float)((double)G_NavMapScreenRectOffset[1] +
                                   (double)MapCorner2[1]);
    Corner.z = -1.25f;
    AsCamera(SceneCamera)->Project(&ScreenRectMin.x, &ScreenRectMin.y, &ScreenRectMin.z,
                                   &Corner);
    ScreenRectMin.x = (float)floor((double)ScreenRectMin.x);
    ScreenRectMin.y = (float)floor((double)ScreenRectMin.y);
    Corner.x = (float)((double)G_NavMapScreenRectOffset[0] +
                                   (double)MapCorner2[0]);
    Corner.y = (float)((double)G_NavMapScreenRectOffset[1] +
                                   (double)MapCorner0[1]);
    Vector Far;
    AsCamera(SceneCamera)->Project(&Far.x, &Far.y, &Far.z, &Corner);
    Far.x = (float)floor((double)Far.x);
    Far.y = (float)floor((double)Far.y);
    ScreenRectSize.x = (float)((double)Far.x -
                                           (double)ScreenRectMin.x);
    ScreenRectSize.y = (float)((double)Far.y -
                                           (double)ScreenRectMin.y);
    ScreenRectSize.z = (float)((double)Far.z -
                                           (double)ScreenRectMin.z);
    int Viewport[4];
    Viewport[0] = (int)ScreenRectMin.x; // ftol
    Viewport[1] = (int)ScreenRectMin.y;
    Viewport[2] = (int)((double)ScreenRectSize.x +
                                   (double)ScreenRectMin.x);
    Viewport[3] = (int)((double)ScreenRectSize.y +
                                   (double)ScreenRectMin.y);
    Camera.ZNear = SceneCamera->ZNear; // FUN_0040fb60: the two stores
    Camera.ZFar = SceneCamera->ZFar;
    Camera.SetHalfFovX(SceneCamera->HalfFovXDeg); // FUN_0040f8c0
    Camera.SetViewportEx(Viewport, 1);           // FUN_0040fb80

    // The system view follows the player (marker position / heading) and
    // the waypoints; the universe view pulses its stars.
    if (ViewMode != kNavMapViewUniverse)
    {
        if (PlayerItem != nullptr)
        {
            Vector Pos;
            float Heading = 0.0f;
            PlayerMapPosition(&Pos, &Heading); // FUN_00491be0
            // x87: any difference (or unordered) moves the marker.
            if (!(Pos.x == PlayerItem->Position.x) || !(Pos.y == PlayerItem->Position.y) ||
                !(Pos.z == PlayerItem->Position.z) || !(PlayerItem->Heading == Heading))
            {
                PlayerItem->Position = Pos;
                PlayerItem->Heading = Heading;
                bRebuild = 1;
            }
        }
        if (RefreshWaypointItems()) // FUN_00496e50
            bRebuild = 1;
    }
    else
    {
        AnimateItems(); // FUN_004a1710
        bRebuild = 1;
    }

    // The blink flag toggles once per whole second.
    {
        double Blink = GetClientFrameTimeCapped() + (double)BlinkTimer;
        BlinkTimer = (float)Blink;
        if (Blink > 1.0)
        {
            unsigned char bNewBlink = bBlink;
            do
            {
                Blink -= 1.0;
                bNewBlink = bNewBlink == 0 ? 1 : 0;
            } while (Blink > 1.0);
            BlinkTimer = (float)Blink;
            bBlink = bNewBlink;
        }
    }

    // The transition.
    if (bTransition != 0)
    {
        double const Time = (double)FrameTime + (double)TransitionTime;
        TransitionTime = (float)Time;
        // x87: still running while less (or unordered).
        if (Time >= (double)TransitionDuration)
        {
            // It ended.
            int const View = TransitionView;
            TransitionTime = TransitionDuration;
            bTransition = 0;
            if (View == kNavMapViewUniverse)
            {
                bViewSwitch = 0;
                if (ViewMode == kNavMapViewUniverse)
                {
                    // Back on the universe -- the texts opaque again.
                    NavMapTintTexts(this, NavMapPaletteAlpha(), 0);
                    RefreshMissionInfo(); // FUN_0049a580
                    return;
                }
                // Out of a system -- the universe view, faded back in.
                ZoomScale = 1.0f;
                EnterUniverseView(); // FUN_0049e550
                bViewSwitch = 1;
                bTransition = 1;
                TransitionView = kNavMapViewUniverse;
                TransitionTime = 0.0f;
                TransitionDuration = kNavMapSwitchSeconds;
                return;
            }
            if (View == kNavMapViewSystem && ViewMode != kNavMapViewSystemZoomed)
            {
                bViewSwitch = 0;
                if (ViewMode == kNavMapViewSystem)
                {
                    NavMapTintTexts(this, NavMapPaletteAlpha(), 0);
                    RefreshMissionInfo();
                    return;
                }
                // Into the system -- its view, its name, faded back in.
                EnterSystemView(); // FUN_0049e1d0
                NavMapShowSystemName(SystemNameText, CurrentSystem, SkipSystemIds);
                bViewSwitch = 1;
                bTransition = 1;
                TransitionView = kNavMapViewSystem;
                TransitionTime = 0.0f;
                TransitionDuration = kNavMapSwitchSeconds;
                return;
            }
            // A zoom ended -- the view is the target one; both zoomed map
            // meshes opaque.
            ViewMode = View;
            ZoomedMapMesh.UserFloats[0] = 1.0f;
            ZoomedMapMesh.UserFloats[1] = 1.0f;
            ZoomedMapMesh.UserFloats[2] = 1.0f;
            ZoomedMapMesh.UserFloats[4] = 1.0f;
            ZoomedMapMesh2.UserFloats[0] = 1.0f;
            ZoomedMapMesh2.UserFloats[1] = 1.0f;
            ZoomedMapMesh2.UserFloats[2] = 1.0f;
            ZoomedMapMesh2.UserFloats[4] = 1.0f;
        }

        // Ease = 1 - (cos(pi t / T) + 1) / 2.
        float const Ease = (float)(
            1.0 - (cos((double)TransitionTime /
                       (double)TransitionDuration * (double)kNavMapPi) +
                   1.0) *
                      0.5);
        TransitionEase = Ease;
        if (bViewSwitch != 0)
        {
            // A view switch fades the texts (out, then -- on the way into
            // the target view -- back in); nothing moves.
            if (TransitionView == ViewMode)
                TransitionEase = (float)(1.0 - (double)Ease);
            NavMapTintTexts(this, NavMapFadeAlpha(TransitionEase), 1);
        }
        else
        {
            // A zoom pans / scales towards the target.
            PanOffset.x = (float)((double)Ease *
                                              (double)TransitionDelta.x);
            PanOffset.y = (float)((double)Ease *
                                              (double)TransitionDelta.y);
            PanOffset.z = (float)((double)Ease *
                                              (double)TransitionDelta.z);
            bRebuild = 1;
            double const Distance =
                (double)ZoomDistance + (double)PanOffset.z;
            PanOffset.z = 0.0f;
            ZoomScale = (float)((double)MapExtentX / Distance);
            PanOffset.x = (float)((double)PanOffset.x +
                                              (double)TransitionStart.x);
            PanOffset.y = (float)((double)PanOffset.y +
                                              (double)TransitionStart.y);
            PanOffset.z = (float)((double)PanOffset.z +
                                              (double)TransitionStart.z);
            if (TransitionView != kNavMapViewUniverse)
            {
                if (ViewMode == kNavMapViewSystemZoomed)
                {
                    SetMapMeshTransform(ViewMode, (float)(1.0 - (double)Ease));
                    SetMapMeshTransform(TransitionView, Ease);
                }
                else if (ViewMode == kNavMapViewSystem)
                {
                    SetMapMeshTransform(TransitionView, Ease);
                    SetMapMeshTransform(ViewMode, 1.0f);
                }
            }
            PlaceGridLabels(); // FUN_0049fbf0
        }
    }

    // IClient slot 93's "no best path" answer shows NoBestPathText for 8 s.
    if (G_bNavMapNoBestPath != 0)
    {
        G_bNavMapNoBestPath = 0;
        NoBestPathText->Show();
        NoBestPathTimer = kNavMapNoBestPathSeconds;
    }
    if (NoBestPathTimer > 0.0f)
    {
        double const Left = (double)NoBestPathTimer - GetClientFrameTimeCapped();
        NoBestPathTimer = (float)Left;
        // x87: hidden once less or equal (not while greater or unordered).
        if (Left <= 0.0)
        {
            NoBestPathText->Hide();
            NoBestPathTimer = 0.0f;
        }
    }

    // In multiplayer the group's positions are asked for every 30 s
    // (IServer +0x12c with one zero dword).
    {
        double const Poll = GetClientFrameTimeCapped() + (double)GroupPollTimer;
        GroupPollTimer = (float)Poll;
        if (Poll > (double)kNavMapGroupPollSeconds)
        {
            GroupPollTimer =
                (float)(Poll - (double)kNavMapGroupPollSeconds);
            if (!SinglePlayer())
            {
                unsigned Zero = 0;
                G_Server->RequestGroupPositions(GetPlayerConnectionId(),
                                                reinterpret_cast<unsigned char*>(&Zero), 4);
            }
        }
    }

    if (bRebuild != 0)
        PlaceItems();
}

