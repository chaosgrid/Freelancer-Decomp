// The player information sheet: Create, the statistics and faction rows, drawing and the
// click handling. See NNPlayerInfo.h.
//
// Retail: freelancer.exe, class NN_PlayerInfo.

#include "NNPlayerInfo.h"
#include "Common/EqObjArchetype.h"

#include "Core/Player.h"
#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "Space/HUD/HUDTarget.h"
#include "Common/Fonts/IDsRdl.h"
#include "Common/Fonts/IDsStrings.h"
#include "Network/LoginMgr.h"
#include "Common/MiscUtil.h"
#include "NeuroNet/Economy/NNDealer.h"
#include "NNModal.h"
#include "Interface/Controls/TextScratch.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerSpawn.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/Win3D.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/Controls/WireControls.h"
#include "NeuroNet/Chat/ChatInit.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNTextControl.h"

#include "DALib/DALib.h"
#include "Render/IRenderPipeline.h"
#include "RendComp/RendComp.h"

#include "Common/Archetype.h"
#include "Common/Reputation.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Common/CmnMisc.h"
#include "Common/FixedString.h"
#include "Resources/StringIDs.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

CNNPlayerInfoFactory g_NNPlayerInfoFactory("NN_PlayerInfo");

CNNPlayerInfo* g_NNPlayerInfo = nullptr;

// The original also keeps this file's own copies of a header float constant (-0.6f / 0.6f)
// that nothing reads; they are left out.

// Helpers local to this file.
namespace
{
    char const g_InfoWindowMesh[] = "Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp";
    char const g_CloseButtonMesh[] = "Interface\\NeuroNet\\Inventory\\x.3db";
    char const g_UnfriendlyBarMesh[] =
        "Interface\\NeuroNet\\Inventory\\PSTAT_grandienthate.3db";
    char const g_FriendlyBarMesh[] =
        "Interface\\NeuroNet\\Inventory\\PSTAT_grandientlove.3db";

    wchar_t const g_IntFormat[] = L"%d";
    wchar_t const g_TimeFormat[] = L"%.02d:%.02d:%.02d";

    // Create's heading table: the ids of each statistic, 1 for a
    // gap of 0.015, 0 ends it.
    unsigned const g_HeadingIDs[16] = {0x61d, 0x61e, 0x61f, 1,     0x64b, 0x641, 0x646, 0x647,
                                      0x648, 0x649, 1,     0x64a, 0x64c, 0x64d, 0x64e, 0};

    // The "%d" line every statistic of OnPlayerStats writes.
    void SetScratchText(CWinControl* control)
    {
        control->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
    }

    void SetIntText(CWinControl* control, int value)
    {
        _swprintf(g_NNTextScratchB, g_IntFormat, value);
        SetScratchText(control);
    }

    // The player's affiliation as SortFactions and Draw read it: NO_AFFILIATION in single
    // player, else Vibe::GetAffiliation of the player's vibe (its result is not tested; the
    // value stays NO_AFFILIATION when it writes nothing).
    unsigned PlayerAffiliation()
    {
        unsigned affiliation = NO_AFFILIATION;
        if (!SinglePlayer())
        {
            int const playerVibe = GetPlayerRepVibe();
            Reputation::Vibe::GetAffiliation(playerVibe, affiliation, false);
        }
        return affiliation;
    }

    // The head of the quad block Draw uses twice: bar's frame (its orientation, offset plus
    // position); the caller then gives the four corners.
    void BindBarFrame(CWinControl const* bar)
    {
        Transform frame;
        frame.rotation = bar->Placement.rotation;
        frame.translation.x = bar->Offset.x + bar->Placement.translation.x;
        frame.translation.y = bar->Offset.y + bar->Placement.translation.y;
        frame.translation.z = bar->Offset.z + bar->Placement.translation.z;
        Win3DBindModelview(nullptr, &frame);
        Win3DDisable(WIN3D_TEXTURE2D);
        Win3DEnable(WIN3D_BLEND);
        Win3DSetBlendFunc(2, 4);
        Win3DColor4Ub(0, 0, 0, 0x0a);
        Win3DBegin(WIN3D_QUADS);
    }
} // namespace

// Retail: 0x004a9100
CWin3D* CNNPlayerInfoFactory::Create(CWin3D* parent, void* payload)
{
    CNNPlayerInfo* const window =
        new CNNPlayerInfo((unsigned char)reinterpret_cast<uintptr_t>(payload));
    window->ClassName = ClassName;
    if (!window->Create(parent, payload))
    {
        delete window;
        return nullptr;
    }
    return window;
}

CNNPlayerInfo::CNNPlayerInfo(unsigned char payloadByte)
    : m_CloseButton(nullptr)
    , m_PlayerStatsTitle(nullptr)
    , m_Scroll(nullptr)
    , m_FactionInfoCard(nullptr)
    , m_CloseInfocardButton(nullptr)
    , m_CloseInfocardText(nullptr)
    , m_FactionsAllocator(payloadByte)
    , m_FactionCount(0)
    , m_FirstRow(0)
    , m_StatsRequestTimer(0.0f)
{
    // The original leaves the control pointers, m_FactionCount and m_StatsRequestTimer unwritten
    // until Create; here they start at zero.
    for (int row = 0; row < 6; ++row)
    {
        m_FactionFrames[row] = nullptr;
        m_FactionNames[row] = nullptr;
        m_UnfriendlyBars[row] = nullptr;
        m_FriendlyBars[row] = nullptr;
    }
    for (int stat = 0; stat < 13; ++stat)
    {
        m_StatValues[stat] = nullptr;
        m_StatHeadings[stat] = nullptr;
    }

    // The "li_p_grp" group gets visit flags 0x41, told to the server.
    FixedString<16> groupName;
    groupName = "li_p_grp";
    SetPlayerVisitFlags(Reputation::GetID(groupName), 0x41, true);

    g_NNPlayerInfo = this;
}

// Retail: 0x004a7870
CNNPlayerInfo::~CNNPlayerInfo()
{
    g_NNPlayerInfo = nullptr;
}

// Retail: 0x004a78c0
bool CNNPlayerInfo::Create(CWin3D* newParent, void* data)
{
    SetMesh(g_InfoWindowMesh, 0);
    WinControlHalfExtentsFromMesh(&HalfExtents, &m_MeshHolder);

    {
        Vector const position = {0.405f, 0.239f, 0.0f};
        Vector const half = {0.018f, 0.018f, 0.0f};
        m_CloseButton = CreateButtonControl("PlayerInfoCloseButton", g_CloseButtonMesh, nullptr,
                                          "ui_select_item", nullptr, &position, nullptr, &half, 0, 0,
                                          0, 0, IDS_TIP_CLOSE, 0, 0);
    }
    // ids 0x3a3 "PLAYER STATUS"
    {
        Vector const position = {-0.418f, 0.257f, 0.0f};
        CreateTextControl("PlayerInfoMainTitle", "PageHeader", &position, nullptr, 0.839f, 0.03f,
                          1.65f, IDS_PLAYER_STATUS, FONT_ALIGN_CENTER, 0, 1);
    }
    // ids 0x632 "REPUTATION"
    {
        Vector const position = {-0.405f, 0.21f, 0.0f};
        CreateTextControl("PlayerInfoTitle", "SubHeader", &position, nullptr, 0.35f, 0.03f, 1.65f,
                          IDS_REPUTATION, FONT_ALIGN_CENTER, 0, 1);
    }
    // ids 0x640 "STATS"
    {
        Vector const position = {0.009f, 0.21f, 0.0f};
        m_PlayerStatsTitle = CreateTextControl("PlayerStatsTitle", "SubHeader", &position, nullptr,
                                             0.355f, 0.03f, 1.65f, IDS_STATS, FONT_ALIGN_CENTER, 0, 1);
    }
    // The infocard, created invisible.
    {
        Vector const position = {0.01f, 0.172f, 0.0f};
        m_FactionInfoCard = CreateRichTextWin("FactionInfoCard", 0.384f, 0.34f, &position, true);
        m_FactionInfoCard->Flags &= ~WIN3D_VISIBLE;
    }
    // ids 0x32b "Close the Infocard."
    {
        Vector const position = {0.2f, -0.21f, 0.0f};
        Vector const half = {0.133f, 0.026f, 0.0f};
        m_CloseInfocardButton = CreateWireButtonControl("NavMapCloseInfocardButton",
                                                      "ui_select_item", &position, &half, 0, 0,
                                                      IDS_TIP_CLOSE_THE_INFOCARD, 0, 0);
    }
    // ids 0x3a1 "CLOSE"; both hidden.
    {
        Vector const position = {0.07f, -0.19f, 0.0f};
        m_CloseInfocardText = CreateTextControl("NavMapCloseInfocardText", "ButtonText", &position,
                                              nullptr, 0.262f, 0.03f, 1.9f, IDS_CLOSE, FONT_ALIGN_CENTER, 0, 1);
    }
    m_CloseInfocardButton->HideAndDeactivate();
    m_CloseInfocardText->HideAndDeactivate();

    // Six faction rows.
    char controlName[0x80];
    for (int row = 0; row < 6; ++row)
    {
        // The row's base Y, kept extended for the frame and stored
        // as a float for the rest.
        double const rowY = (double)(-0.01f) -
                            (double)row * (double)0.068f;
        float const rowYf = (float)rowY;

        sprintf(controlName,"PlayerInfoFactionFrame%d", row);
        {
            Vector const position = {-0.231f,               
                                     (float)(rowY + (double)0.149f),
                                     0.0f};
            Vector const half = {0.173f, 0.034f, 0.0f};
            m_FactionFrames[row] = CreateWireButtonControl(controlName,"ui_item_select", &position, &half,
                                                         0, 0, 0, 0, 0);
        }

        sprintf(controlName,"PlayerInfoFactionName%d", row);
        {
            Vector const position = {
                -0.22500001f,                        
                (float)((double)rowYf + (double)0.16f),
                0.0f};
            m_FactionNames[row] = CreateTextControl(controlName,"ItemName", &position, nullptr, 0.358f,
                                                  0.04f, 1.5f, 0, FONT_ALIGN_CENTER, 0, 0);
        }

        // Shared by both bars.
        float const barY =
            (float)((double)rowYf + (double)0.134f);
        Vector const half = {0.061f, 0.014f, 0.0f};
        Vector const zero = {0.0f, 0.0f, 0.0f};

        sprintf(controlName,"PlayerInfoUnfriendlyBar%d", row);
        {
            Vector const position = {-0.292f, barY, 0.0f};
            m_UnfriendlyBars[row] = CreateStaticControl(controlName,g_UnfriendlyBarMesh, &position, nullptr,
                                                      &half, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, &zero);
        }
        // The HUD chrome colour with a third of its alpha, as both of STATIC_PROP_COLOURS's
        // arguments.
        unsigned char colour[4];
        memcpy(colour, g_HUDChromeColorRGBA, sizeof(colour));
        colour[3] = (unsigned char)(colour[3] / 3);
        m_UnfriendlyBars[row]->SetProperty(STATIC_PROP_COLOURS, reinterpret_cast<uintptr_t>(colour),
                                         reinterpret_cast<uintptr_t>(colour));

        sprintf(controlName,"PlayerInfofriendlyBar%d", row);
        {
            Vector const position = {-0.17040001f, barY, 0.0f}; // one ulp below -0.1704f
            m_FriendlyBars[row] = CreateStaticControl(controlName,g_FriendlyBarMesh, &position, nullptr,
                                                    &half, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, &zero);
        }
        m_FriendlyBars[row]->SetProperty(STATIC_PROP_COLOURS, reinterpret_cast<uintptr_t>(colour),
                                       reinterpret_cast<uintptr_t>(colour));
    }

    {
        Vector const position = {-0.045f, 0.176f, 0.0f};
        m_Scroll = CreateUIScroll("PlayerInfoScroll", &position, 0.019f, 0.412f, 0, 5, 6, 0);
    }

    // The heading / value pairs, top down from 0.19. Outside single player the worth and
    // next-level pairs (table entries 1 and 2) are hidden and take no room.
    float y = 0.0f;
    int pair = 0;
    unsigned tableIndex = 0;
    unsigned ids = g_HeadingIDs[0];
    while (ids != 0)
    {
        if (ids == 1)
        {
            y = (float)((double)y + (double)0.015f);
        }
        else
        {
            // Stored once as a float.
            float const pairY = (float)(
                (double)0.19f - (double)y - (double)0.03f);

            sprintf(controlName,"PlayerInfoHeading%d", pair);
            Vector const headingPosition = {0.19f, pairY, 0.0f};
            CWinControl* const heading = CreateTextControl(controlName,"ItemName", &headingPosition,
                                                          nullptr, 0.358f, 0.04f, 1.5f, ids, FONT_ALIGN_START,
                                                          0, 0);
            m_StatHeadings[pair] = heading;

            sprintf(controlName,"PlayerInfoStat%d", pair);
            Vector const statPosition = {0.38f, pairY, 0.0f};
            m_StatValues[pair] = CreateTextControl(controlName,"ItemName", &statPosition, nullptr, 0.188f,
                                                 0.04f, 1.5f, 0, FONT_ALIGN_START, 0, 0);

            if (!SinglePlayer() && (tableIndex == 1 || tableIndex == 2))
            {
                heading->HideAndDeactivate();
                m_StatValues[pair]->HideAndDeactivate();
            }
            else
            {
                y = (float)((double)y + (double)0.03f);
            }
            ++pair;
        }
        ++tableIndex;
        ids = g_HeadingIDs[tableIndex];
    }

    m_Scroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)(-1));
    m_FactionCount = 0;
    SetOffset(0.0f, 0.0f, 0.0f);
    SetPosition(&Placement.translation);
    m_StatsRequestTimer = 1.0f;
    return CWin3D::Create(newParent, data);
}

// Retail: 0x004a80e0
intptr_t CNNPlayerInfo::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    if (msg == WIN_NOTIFY_SCROLL_VALUE)
    {
        if (a != reinterpret_cast<uintptr_t>(m_Scroll))
            return 0;
        m_FirstRow = (int)b;
        return 1;
    }
    if (msg != WIN_NOTIFY_CLICK)
        return 0;

    if (a == reinterpret_cast<uintptr_t>(m_CloseButton))
    {
        NNMainButtonOnModalOpen();
        return 1;
    }

    if (a == reinterpret_cast<uintptr_t>(m_CloseInfocardButton))
    {
        // Every statistic shown again (outside single player not the worth and next-level
        // pairs).
        m_FactionInfoCard->Flags &= ~WIN3D_VISIBLE;
        m_CloseInfocardButton->HideAndDeactivate();
        m_CloseInfocardText->HideAndDeactivate();
        for (int stat = 0; stat < 13; ++stat)
        {
            if (SinglePlayer() || (stat != 1 && stat != 2))
            {
                m_StatValues[stat]->ShowAndActivate();
                m_StatHeadings[stat]->ShowAndActivate();
            }
        }
        m_PlayerStatsTitle->SetProperty(TEXT_PROP_SET_IDS, 0x640, 0);
        return 1;
    }

    for (int row = 0; row < 6; ++row)
    {
        if (a == reinterpret_cast<uintptr_t>(m_FactionFrames[row]))
        {
            ShowFactionInfocard(m_FirstRow + row);
            return 1;
        }
    }
    return 0;
}

// Retail: 0x00475430
bool CNNPlayerInfo::ProcessMessage(unsigned msg, unsigned a, unsigned b)
{
    // The original shares this body with CNNHelp::ProcessMessage.
    if (msg != WIN_MSG_HIDE)
        return CWinControl::ProcessMessage(msg, a, b);

    // No parent test.
    CWin3D::Reparent(this, nullptr);
    CWin3D::DeleteTree(this);
    return true;
}

// Retail: 0x004a8200
void CNNPlayerInfo::Draw()
{
    if (GetGameOption(GAME_OPT_HUD) == 0)
        return;

    unsigned const affiliation = PlayerAffiliation();

    for (int row = 0; row < 6; ++row)
    {
        int const index = m_FirstRow + row;
        if (index >= m_FactionCount)
        {
            m_FactionNames[row]->HideAndDeactivate();
            m_FactionFrames[row]->HideAndDeactivate();
            m_UnfriendlyBars[row]->HideAndDeactivate();
            m_FriendlyBars[row]->HideAndDeactivate();
            continue;
        }
        m_FactionNames[row]->ShowAndActivate();
        m_FactionFrames[row]->ShowAndActivate();
        m_UnfriendlyBars[row]->ShowAndActivate();
        m_FriendlyBars[row]->ShowAndActivate();

        NNPlayerInfoFaction const& faction = m_Factions.data()[index];

        m_FactionNames[row]->SetProperty(TEXT_PROP_SET_IDS, Reputation::GetName(faction.GroupID), 0);

        // The colour by attitude, pulsed for the player's own group.
        unsigned long colour = 0;
        NNReputationColorARGB(&colour, faction.Attitude);
        if (affiliation == faction.GroupID)
        {
            unsigned long pulsed = 0;
            NNUIPulseBlendFromARGB(&pulsed, colour);
            colour = pulsed;
        }
        m_FactionNames[row]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);

        // The frame's caption: 0x634 "FRIENDLY", 0x636 "HOSTILE", 0x635 "NEUTRAL".
        int const band = HUDReputationBand(faction.Attitude);
        unsigned captionIDs = 0x635;
        if (band == 4)
            captionIDs = 0x634;
        else if (band == 0)
            captionIDs = 0x636;
        m_FactionFrames[row]->SetProperty(WIN_PROP_TOOL_TIP, captionIDs, 0);
    }

    CWireStaticControl::JoinColumn(m_FactionFrames, 6);
    CWinControl::Draw();

    // Each visible row's bar is darkened past its attitude.
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    for (int row = 0; row < 6; ++row)
    {
        int const index = m_FirstRow + row;
        if (index >= m_FactionCount)
            continue;
        NNPlayerInfoFaction const& faction = m_Factions.data()[index];

        // The unfriendly bar only when the attitude is below 0.0f; unordered
        // takes the friendly one.
        CWinControl* bar = nullptr;
        if (faction.Attitude < 0.0f)
        {
            // The quad from X to the left end.
            bar = m_UnfriendlyBars[row];
            float const halfX = bar->HalfExtents.x;
            float const halfY = bar->HalfExtents.y;
            float const x = (float)(
                (double)halfX +
                (double)(halfX + halfX) * (double)faction.Attitude);
            pipe->SetRenderState(D3DRS_ZENABLE, 1);
            pipe->SetRenderState(D3DRS_ZFUNC, 8);
            pipe->SetRenderState(D3DRS_ZWRITEENABLE, 1);
            BindBarFrame(bar);
            Win3DVertex3f(x, halfY, 0.001f);
            Win3DVertex3f(x, -halfY, 0.001f);
            Win3DVertex3f(-halfX, -halfY, 0.001f);
            Win3DVertex3f(-halfX, halfY, 0.001f);
            Win3DEnd();
        }
        else
        {
            // The quad from -X to the right end.
            bar = m_FriendlyBars[row];
            float const halfX = bar->HalfExtents.x;
            float const halfY = bar->HalfExtents.y;
            float const x = (float)(
                (double)halfX -
                (double)(halfX + halfX) * (double)faction.Attitude);
            pipe->SetRenderState(D3DRS_ZENABLE, 1);
            pipe->SetRenderState(D3DRS_ZFUNC, 8);
            pipe->SetRenderState(D3DRS_ZWRITEENABLE, 1);
            BindBarFrame(bar);
            Win3DVertex3f(-x, halfY, 0.001f);
            Win3DVertex3f(-x, -halfY, 0.001f);
            Win3DVertex3f(halfX, -halfY, 0.001f);
            Win3DVertex3f(halfX, halfY, 0.001f);
            Win3DEnd();
        }

        pipe->SetRenderState(D3DRS_ZFUNC, 4);
        DALib::g_Renderer->RenderInstance(Win3DGetCamera(), bar->GetMeshHolder().EngineInstance, 1.0f, 0,
                               nullptr, nullptr);
    }

    // The sum is stored as a float but the compare uses the extended sum; once a second the
    // server is asked for the stats (RequestPlayerStats with a zero dword).
    double const timer =
        GetClientFrameTimeCapped() + (double)m_StatsRequestTimer;
    m_StatsRequestTimer = (float)timer;
    if (!(timer > 1.0))
        return;

    m_StatsRequestTimer = (float)(timer - 1.0);
    unsigned request = 0;
    g_Server->RequestPlayerStats(GetPlayerConnectionID(),
                                 reinterpret_cast<unsigned char*>(&request), 4);
}

// Retail: 0x004a8750
void CNNPlayerInfo::SortFactions()
{
    unsigned const affiliation = PlayerAffiliation();

    // Bubble sort; the affiliation's key is 10.0f higher, compared in x87 extended precision. A pair swaps only when the first is greater (not when equal or unordered).
    bool sorted = false;
    while (!sorted)
    {
        sorted = true;
        for (int pair = 0; pair < m_FactionCount - 1; ++pair)
        {
            NNPlayerInfoFaction* const first = &m_Factions.data()[pair];
            NNPlayerInfoFaction* const second = &m_Factions.data()[pair + 1];
            double firstKey = (double)first->Attitude;
            double secondKey = (double)second->Attitude;
            if (first->GroupID == affiliation)
                firstKey += (double)10.0f;
            if (second->GroupID == affiliation)
                secondKey += (double)10.0f;
            if (!(firstKey > secondKey))
                continue;

            NNPlayerInfoFaction const saved = *first;
            *first = *second;
            *second = saved;
            sorted = false;
        }
    }
}

// Retail: 0x004a8820
void CNNPlayerInfo::OnPlayerStats(NNPlayerStatsBlock const* stats,
                                 NNPlayerStatsShipKills const* shipKills,
                                 PlayerStatsRepEntry const* reputations)
{
    SetIntText(m_StatValues[6], stats->SystemsVisited);
    SetIntText(m_StatValues[7], stats->BasesVisited);
    SetIntText(m_StatValues[8], stats->JumpHolesFound);

    {
        int const totalSeconds = (int)stats->TotalTimeSeconds;
        int const seconds = totalSeconds % 60;
        int const totalMinutes = totalSeconds / 60;
        int const minutes = totalMinutes % 60;
        int const hours = totalMinutes / 60;
        _swprintf(g_NNTextScratchB, g_TimeFormat, hours, minutes, seconds);
        SetScratchText(m_StatValues[5]);
    }

    // Kills by the ship's type bits; a ship archetype that does not resolve
    // counts nowhere.
    int freighters = 0;
    int transports = 0;
    int battleships = 0;
    int fighters = 0;
    for (int entry = 0; entry < stats->ShipKillCount; ++entry)
    {
        NNPlayerStatsShipKills const& kills = shipKills[entry];
        Archetype::CShipArchetype const* const shipArch = Archetype::GetShip(kills.ShipArchID);
        if (shipArch == nullptr)
            continue;
        unsigned const type = shipArch->ObjectType;
        if ((type & OBJ_FREIGHTER) != 0)
            freighters += kills.Count;
        else if ((type & OBJ_TRANSPORT) != 0)
            transports += kills.Count;
        else if ((type & (OBJ_CRUISER | OBJ_CAPITAL)) != 0)
            battleships += kills.Count;
        else
            fighters += kills.Count;
    }

    SetIntText(m_StatValues[9], fighters);
    SetIntText(m_StatValues[10], freighters);
    SetIntText(m_StatValues[11], transports);
    SetIntText(m_StatValues[12], battleships);
    SetIntText(m_StatValues[4], battleships + transports + freighters + fighters);

    SetIntText(m_StatValues[3], stats->TotalMissions);
    SetIntText(m_StatValues[0], stats->Level);
    FormatGroupedNumber(g_NNTextScratchB, stats->Worth, -1);
    SetScratchText(m_StatValues[1]);

    // ids 0x3e4 "Max Level" / 0x620 "Mission".
    int const requirement = stats->NextLevelRequirement;
    if (requirement == 0x7fffffff)
        GetIDsStringWWithRawFallback(IDS_MAX_LEVEL, g_NNTextScratchB, g_NNTextScratchCapacity);
    else if (requirement > 0)
        FormatGroupedNumber(g_NNTextScratchB, requirement, -1);
    else
        GetIDsStringWWithRawFallback(IDS_PLAYER_INFO_MISSION, g_NNTextScratchB, g_NNTextScratchCapacity);
    SetScratchText(m_StatValues[2]);

    // The faction list: each visited group (visit flags bit 0) that is no story faction.
    m_Factions.clear();
    m_FactionCount = 0;
    for (int entry = 0; entry < stats->ReputationCount; ++entry)
    {
        PlayerStatsRepEntry const& rep = reputations[entry];
        unsigned char visitFlags = 0;
        if (!GetPlayerVisitFlags(rep.GroupID, &visitFlags, 0, 1))
            continue;
        if ((visitFlags & 1) == 0)
            continue;
        if (Reputation::IsStoryFaction(rep.GroupID))
            continue;
        NNPlayerInfoFaction faction;
        faction.GroupID = rep.GroupID;
        faction.Attitude = rep.Feeling;
        m_Factions.push_back(faction);
        ++m_FactionCount;
    }

    SortFactions();
    m_Scroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)(m_FactionCount - 1));
}

// Retail: 0x004a8e80
void CNNPlayerInfo::ShowFactionInfocard(int row)
{
    if (m_Factions.empty())
        return;
    // row is not tested against the count.
    unsigned const groupID = m_Factions.data()[row].GroupID;
    unsigned const infoCard = Reputation::GetInfoCard(groupID);
    if (infoCard == 0)
        return;

    m_PlayerStatsTitle->SetProperty(TEXT_PROP_SET_IDS, Reputation::GetName(groupID), 0);

    for (int stat = 0; stat < 13; ++stat)
    {
        m_StatValues[stat]->HideAndDeactivate();
        m_StatHeadings[stat]->HideAndDeactivate();
    }
    m_FactionInfoCard->Flags |= WIN3D_VISIBLE;
    m_CloseInfocardButton->ShowAndActivate();
    m_CloseInfocardText->ShowAndActivate();

    RenderDisplayList card;
    {
        CStyleNode style(TEXT_STYLE_BODY);
        RdlAppendNode(card, style.Clone());
    }
    LoadIDsIntoRdl(infoCard, card);
    m_FactionInfoCard->ClearContent();
    m_FactionInfoCard->AppendContent(card);
    m_FactionInfoCard->SetScrollOrigin(0, 0);
}

// Retail: 0x004a8e40
void NNPlayerInfoOnPlayerStats(unsigned char const* stats, void const* shipKills,
                               void const* reputations)
{
    NNPlayerStatsBlock const* const block = reinterpret_cast<NNPlayerStatsBlock const*>(stats);
    PlayerStatsRepEntry const* const repTable =
        static_cast<PlayerStatsRepEntry const*>(reputations);

    if (g_NNPlayerInfo != nullptr)
    {
        g_NNPlayerInfo->OnPlayerStats(block,
                                      static_cast<NNPlayerStatsShipKills const*>(shipKills),
                                      repTable);
        return;
    }
    // No open window: the dealer takes the reputation count and table.
    CNNDealer::ApplyPlayerStatsFeeling(block->ReputationCount, repTable);
}
