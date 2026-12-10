// The player information sheet ("PLAYER STATUS"): the player's statistics on the right (level,
// worth, missions, kills by ship class, play time, visits) and six rows of the factions the player
// has met on the left, each with its reputation bar; a click on a row replaces the statistics
// with that faction's infocard.
//
// Opened by the NeuroNet main button (panel USER_PLAYER_STATS, NNMainButton.cpp) through the
// "NN_PlayerInfo" factory. It shares CNNHelp's CHAR_infowindow.cmp mesh.
//
// Retail: freelancer.exe, class NN_PlayerInfo.

#pragma once

#include "Interface/WinFactory.h"
#include "Interface/WinControl.h"

#include <stddef.h>
#include <stdint.h>
#include <vector>

class CRichTextWin;
class CUIScroll;

// The REQUEST_PLAYER_STATS block: this 0x34-byte head, then ShipKillCount
// NNPlayerStatsShipKills, then ReputationCount PlayerStatsRepEntry (NNDealer.h).
// The field names are the headings CNNPlayerInfo shows each value under (resources.dll ids).
struct NNPlayerStatsBlock
{
    int TotalMissions;          // +0x00 -- ids 0x64b "Total Missions:"
    int RandomMissionsAborted;  // +0x04 -- random missions aborted (save key rm_aborted); not shown by CNNPlayerInfo
    int RandomMissionsFailed;   // +0x08 -- random missions failed (save key rm_failed); not shown by CNNPlayerInfo
    // +0x0c -- total cash earned (save key total_cash_earned); not shown by CNNPlayerInfo
    float TotalCashEarned;
    float TotalTimeSeconds;     // +0x10 -- ids 0x646 "Total Time:"
    int SystemsVisited;         // +0x14 -- ids 0x647
    int BasesVisited;           // +0x18 -- ids 0x648
    int JumpHolesFound;         // +0x1c -- ids 0x649
    int ShipKillCount;          // +0x20 -- entries of the first table
    int Level;                  // +0x24 -- ids 0x61d "Current Level:"
    int Worth;                  // +0x28 -- ids 0x61e "Current Worth:"
    int NextLevelRequirement;   // +0x2c -- ids 0x61f; 0x7fffffff = max level, <= 0 = mission
    int ReputationCount;        // +0x30 -- entries of the second table
};
static_assert(sizeof(NNPlayerStatsBlock) == 0x34, "player-stats block head is 0x34 bytes");

// One entry of the block's first table: kills per ship archetype.
struct NNPlayerStatsShipKills
{
    unsigned ShipArchID; // +0x00 -- Archetype::GetShip
    int Count;           // +0x04
};
static_assert(sizeof(NNPlayerStatsShipKills) == 8, "ship-kill entry is 8 bytes");

struct PlayerStatsRepEntry; // NNDealer.h

// One faction row (an element of CNNPlayerInfo::m_Factions).
struct NNPlayerInfoFaction
{
    unsigned GroupID;
    float Attitude;
};

class CNNPlayerInfo : public CWinControl
{
public:
    // Also gives the "li_p_grp" group the visit flags 0x41 (told to the server) and sets
    // g_NNPlayerInfo. payloadByte is the factory payload's low byte.
    explicit CNNPlayerInfo(unsigned char payloadByte);
    // Clears g_NNPlayerInfo (no test that it is this one).
    ~CNNPlayerInfo() override;

    // The controls (the infocard and its close pair hidden; Worth
    // and the next-level line hidden outside single player), then CWin3D's Create.
    bool Create(CWin3D* newParent, void* data) override;
    // With the HUD option on: fill the six rows from m_FirstRow, join the
    // frame column, CWinControl's Draw, a darkening quad over each visible row's reputation bar,
    // then once a second (m_StatsRequestTimer) ask the server for fresh stats.
    void Draw() override;
    // WIN_MSG_HIDE removes the window from its parent and deletes it
    // (every child first); anything else is CWinControl's ProcessMessage.
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // WIN_NOTIFY_SCROLL_VALUE from the scroll: m_FirstRow = b. WIN_NOTIFY_CLICK: the close
    // button closes the main button's panel; the infocard's close button restores the
    // statistics; a faction frame opens that faction's infocard. Everything else returns 0.
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // The statistics texts from stats and shipKills, then the faction list rebuilt from
    // reputations: every group the player has visit bit 0 for (the visit map) that is not a
    // story faction; sorted, and the scroll's range set.
    void OnPlayerStats(NNPlayerStatsBlock const* stats, NNPlayerStatsShipKills const* shipKills,
                       PlayerStatsRepEntry const* reputations);
    // Bubble passes over the faction rows until one swaps nothing,
    // ascending by attitude, the player's own affiliation (multiplayer) counted 10 higher.
    void SortFactions();
    // The infocard of the faction in row (not tested against
    // the count): the title becomes its name, the statistics are hidden, the card and its close
    // button shown. Nothing without rows or without an infocard.
    void ShowFactionInfocard(int row);

private:
    CWinControl* m_CloseButton;                 // "PlayerInfoCloseButton"
    CWinControl* m_PlayerStatsTitle;            // "m_PlayerStatsTitle"
    CWinControl* m_FactionFrames[6];            // "PlayerInfoFactionFrame%d"
    CWinControl* m_FactionNames[6];             // "PlayerInfoFactionName%d"
    CWinControl* m_UnfriendlyBars[6];           // "PlayerInfoUnfriendlyBar%d"
    CWinControl* m_FriendlyBars[6];             // "PlayerInfofriendlyBar%d"
    CUIScroll* m_Scroll;                        // "PlayerInfoScroll"
    CWinControl* m_StatValues[13];              // "PlayerInfoStat%d"
    CWinControl* m_StatHeadings[13];            // "PlayerInfoHeading%d"
    CRichTextWin* m_FactionInfoCard;            // "m_FactionInfoCard"
    CWinControl* m_CloseInfocardButton;         // "NavMapCloseInfocardButton"
    CWinControl* m_CloseInfocardText;           // "NavMapCloseInfocardText"
    // The factory payload's low byte, kept in the original's std::vector allocator byte; never
    // read.
    unsigned char m_FactionsAllocator;
    std::vector<NNPlayerInfoFaction> m_Factions;
    int m_FactionCount;                        // kept next to the vector, as in the original
    int m_FirstRow;                            // the scroll's value
    float m_StatsRequestTimer;

private:
    CNNPlayerInfo(CNNPlayerInfo const&) = delete;
    CNNPlayerInfo& operator=(CNNPlayerInfo const&) = delete;
};

// The "NN_PlayerInfo" window factory. Its Create is not the generic CWinfactory<T>::Create: the
// constructor takes the payload's low byte.
class CNNPlayerInfoFactory : public CWinFactory
{
public:
    explicit CNNPlayerInfoFactory(char const* name)
        : CWinFactory(name)
    {
    }

    CWin3D* Create(CWin3D* parent, void* payload) override;
};

// The open CNNPlayerInfo, or null. Written by its constructor and destructor; read only by
// NNPlayerInfoOnPlayerStats.
extern CNNPlayerInfo* g_NNPlayerInfo;

// REQUEST_PLAYER_STATS arrived (with the block, its ship-kill table and its reputation table):
// an open CNNPlayerInfo takes all three (OnPlayerStats); otherwise
// CNNDealer::ApplyPlayerStatsFeeling gets the reputation count and table.
void NNPlayerInfoOnPlayerStats(unsigned char const* stats, void const* shipKills,
                               void const* reputations);
