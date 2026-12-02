// The player information sheet ("PLAYER STATUS"): the player's statistics on the right (level,
// worth, missions, kills by ship class, play time, visits) and six rows of the factions the player
// has met on the left, each with its reputation bar; a click on a row replaces the statistics
// with that faction's infocard.
//
// Opened by the NeuroNet main button (panel 0x65, nn_main_button.cpp) through the "NN_PlayerInfo"
// factory. It shares NN_Help's CHAR_infowindow.cmp mesh.
//
// Retail: freelancer.exe, class NN_PlayerInfo (004a7800..004a9230).

#pragma once

// RTTI .?AVNN_PlayerInfo@@ : WinControl. operator_new(0x428) in the factory's Create
// FUN_004a9100, which inlines the ctor. IDataViewOwner face +0x7c: its own copy (0x005d4788) of
// WinControl's two slots.
// WINFACTORY<NN_PlayerInfo> DAT_00672180 "NN_PlayerInfo": static init LAB_004a7820 (ctor
// FUN_004a9090, vftable 0x005d49dc; atexit LAB_004a7840 -> FUN_00579380).
//
// vftable 0x005d4794 -- WinControl's (0x005e5e44) with these overrides:
//   0 FUN_004a7850 scalar deleting dtor (dtor FUN_004a7870), 9 FUN_004a78c0 Create,
//   13 LAB_004a8200 Draw, 23 LAB_00475430 ProcessMessage (the body NN_Help's slot 23 shares by ICF),
//   42 LAB_004a80e0 SetProperty.

#include "Interface/win_factory.h"
#include "Interface/wincontrol_base.h"

#include <stddef.h>
#include <stdint.h>
#include <vector>

class CRichTextWin;
class CUIScroll;

// The REQUEST_PLAYER_STATS block (IClient slot 94, LAB_0053c3d0): this 0x34-byte head, then
// shipKillCount NNPlayerStatsShipKills, then reputationCount PlayerStatsRepEntry (nn_dealer.h).
// The field names are the headings NN_PlayerInfo shows each value under (resources.dll ids).
struct NNPlayerStatsBlock
{
    int totalMissions;          // +0x00 -- ids 0x64b "Total Missions:"
    int randomMissionsAborted;  // +0x04 -- random missions aborted (save key rm_aborted); not shown by NN_PlayerInfo
    int randomMissionsFailed;   // +0x08 -- random missions failed (save key rm_failed); not shown by NN_PlayerInfo
    float totalCashEarned;      // +0x0c -- total cash earned (save key total_cash_earned); not shown by
                                // NN_PlayerInfo
    float totalTimeSeconds;     // +0x10 -- ids 0x646 "Total Time:"
    int systemsVisited;         // +0x14 -- ids 0x647
    int basesVisited;           // +0x18 -- ids 0x648
    int jumpHolesFound;         // +0x1c -- ids 0x649
    int shipKillCount;          // +0x20 -- entries of the first table
    int level;                  // +0x24 -- ids 0x61d "Current Level:"
    int worth;                  // +0x28 -- ids 0x61e "Current Worth:"
    int nextLevelRequirement;   // +0x2c -- ids 0x61f; 0x7fffffff = max level, <= 0 = mission
    int reputationCount;        // +0x30 -- entries of the second table
};
static_assert(sizeof(NNPlayerStatsBlock) == 0x34, "player-stats block head is 0x34 bytes");

// One entry of the block's first table: kills per ship archetype.
struct NNPlayerStatsShipKills
{
    unsigned shipArchID; // +0x00 -- Archetype::GetShip
    int count;           // +0x04
};
static_assert(sizeof(NNPlayerStatsShipKills) == 8, "ship-kill entry is 8 bytes");

struct PlayerStatsRepEntry; // nn_dealer.h

// One faction row (the 8-byte element of the vector at +0x410).
struct NNPlayerInfoFaction
{
    unsigned groupID; // +0x00
    float attitude;   // +0x04
};

class CNNPlayerInfo : public CWinControl
{
public:
    // The ctor FUN_004a9100 inlines (0x004a9143): also the visit flags 0x41 of the "li_p_grp"
    // group (FUN_004c4e00, told to the server) and DAT_006721bc = this. PayloadByte is the
    // factory payload's low byte.
    explicit CNNPlayerInfo(unsigned char payloadByte);
    // FUN_004a7870 -- DAT_006721bc = 0 (no test that it is this one).
    ~CNNPlayerInfo() override;

    // slot 9 FUN_004a78c0 (RET 8) -- the controls (the infocard and its close pair hidden; Worth
    // and the next-level line hidden outside single player), then Win3D's Create.
    bool Create(CWin3D* newParent, void* data) override;
    // slot 13 LAB_004a8200 -- with the HUD option on: fill the six rows from m_FirstRow, join the
    // frame column, WinControl's Draw, a darkening quad over each visible row's reputation bar,
    // then once a second (+0x424) ask the server for fresh stats (IServer slot 73).
    void Draw() override;
    // slot 23 LAB_00475430 (RET 0xc) -- 0xef02 removes the window from its parent and deletes it
    // (every child first); anything else is WinControl's ProcessMessage.
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // slot 42 LAB_004a80e0 (RET 0xc) -- 0x3e from the scroll: m_FirstRow = B. 0x26: the close
    // button closes the NeuroNet screen; the infocard's close button restores the statistics;
    // a faction frame opens that faction's infocard. Everything else returns 0.
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // FUN_004a8820 (thiscall, RET 0xc) -- the statistics texts from Stats and ShipKills, then the
    // faction list rebuilt from Reputations: every group the player has visit bit 0 for (the
    // visit map, FUN_004c4da0) that is not a story faction; sorted, and the scroll's range set.
    void OnPlayerStats(NNPlayerStatsBlock const* stats, NNPlayerStatsShipKills const* shipKills,
                       PlayerStatsRepEntry const* reputations);
    // FUN_004a8750 (thiscall) -- bubble passes over the faction rows until one swaps nothing,
    // ascending by attitude, the player's own affiliation (multiplayer) counted 10 higher.
    void SortFactions();
    // FUN_004a8e80 (thiscall, RET 4) -- the infocard of the faction in Row (not tested against
    // the count): the title becomes its name, the statistics are hidden, the card and its close
    // button shown. Nothing without rows or without an infocard.
    void ShowFactionInfocard(int row);

    CWinControl* m_CloseButton;                 // +0x32c "PlayerInfoCloseButton"
    CWinControl* m_PlayerStatsTitle;            // +0x330 "m_PlayerStatsTitle"
    CWinControl* m_FactionFrames[6];            // +0x334 "PlayerInfoFactionFrame%d"
    CWinControl* m_FactionNames[6];             // +0x34c "PlayerInfoFactionName%d"
    CWinControl* m_UnfriendlyBars[6];           // +0x364 "PlayerInfoUnfriendlyBar%d"
    CWinControl* m_FriendlyBars[6];             // +0x37c "PlayerInfofriendlyBar%d"
    CUIScroll* m_Scroll;                        // +0x394 "PlayerInfoScroll"
    CWinControl* m_StatValues[13];              // +0x398 "PlayerInfoStat%d"
    CWinControl* m_StatHeadings[13];            // +0x3cc "PlayerInfoHeading%d"
    CRichTextWin* m_FactionInfoCard;            // +0x400 "m_FactionInfoCard"
    CWinControl* m_CloseInfocardButton;         // +0x404 "NavMapCloseInfocardButton"
    CWinControl* m_CloseInfocardText;           // +0x408 "NavMapCloseInfocardText"
    unsigned char m_FactionsAllocator;         // +0x40c the VC6 std::vector allocator byte of Factions (retail
                                             // +0x40c..+0x41b); never read
    std::vector<NNPlayerInfoFaction> m_Factions; // +0x410 (retail begin / end / capacity)
    int m_FactionCount;                        // +0x41c -- kept next to the vector, as retail does
    int m_FirstRow;                            // +0x420 -- the scroll's value
    float m_StatsRequestTimer;                 // +0x424

private:
    CNNPlayerInfo(CNNPlayerInfo const&) = delete;
    CNNPlayerInfo& operator=(CNNPlayerInfo const&) = delete;
};

// Retail's offsets up to the vector; the port's std::vector is not retail's 12 bytes (no retail
// ABI), so the fields after it and the class size are not asserted.
static_assert(offsetof(CNNPlayerInfo, m_CloseButton) == 0x32c, "NN_PlayerInfo +0x32c");
static_assert(offsetof(CNNPlayerInfo, m_PlayerStatsTitle) == 0x330, "NN_PlayerInfo +0x330");
static_assert(offsetof(CNNPlayerInfo, m_FactionFrames) == 0x334, "NN_PlayerInfo +0x334");
static_assert(offsetof(CNNPlayerInfo, m_FactionNames) == 0x34c, "NN_PlayerInfo +0x34c");
static_assert(offsetof(CNNPlayerInfo, m_UnfriendlyBars) == 0x364, "NN_PlayerInfo +0x364");
static_assert(offsetof(CNNPlayerInfo, m_FriendlyBars) == 0x37c, "NN_PlayerInfo +0x37c");
static_assert(offsetof(CNNPlayerInfo, m_Scroll) == 0x394, "NN_PlayerInfo +0x394");
static_assert(offsetof(CNNPlayerInfo, m_StatValues) == 0x398, "NN_PlayerInfo +0x398");
static_assert(offsetof(CNNPlayerInfo, m_StatHeadings) == 0x3cc, "NN_PlayerInfo +0x3cc");
static_assert(offsetof(CNNPlayerInfo, m_FactionInfoCard) == 0x400, "NN_PlayerInfo +0x400");
static_assert(offsetof(CNNPlayerInfo, m_CloseInfocardText) == 0x408, "NN_PlayerInfo +0x408");
static_assert(offsetof(CNNPlayerInfo, m_FactionsAllocator) == 0x40c, "NN_PlayerInfo +0x40c");

// WINFACTORY<NN_PlayerInfo> (DAT_00672180). Its one slot FUN_004a9100 is not the generic
// WINFACTORY<T>::Create: the ctor takes the payload's low byte.
class CNNPlayerInfoFactory : public CWinFactory
{
public:
    explicit CNNPlayerInfoFactory(char const* name)
        : CWinFactory(name)
    {
    }

    // FUN_004a9100 (RET 8).
    CWin3D* Create(CWin3D* parent, void* payload) override;
};

// DAT_006721bc -- the open NN_PlayerInfo, or null. Written by its ctor (0x004a91d6) and dtor
// (0x004a7883); read only by FUN_004a8e40.
extern CNNPlayerInfo* g_NNPlayerInfo;

// FUN_004a8e40 (cdecl, 3 args) -- REQUEST_PLAYER_STATS arrived (IClient slot 94, LAB_0053c3d0,
// with the block, its ship-kill table and its reputation table): an open NN_PlayerInfo takes
// all three (FUN_004a8820); otherwise NN_Dealer's FUN_00483f30 gets ([Stats+0x30], the
// reputation table).
void NNPlayerInfoOnPlayerStats(unsigned char const* stats, void const* shipKills,
                               void const* reputations);
