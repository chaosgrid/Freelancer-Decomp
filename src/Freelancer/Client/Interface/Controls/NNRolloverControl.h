// The rollover text: the longer description window that appears for a hovered control, whose
// text is looked up through interface\Rollover.ini from the hover's alternate ids.
//
// A CTextWin singleton. CNNToolTipControl (NNToolTipControl.h) feeds it the hovered control's
// record.
//
// Retail: freelancer.exe, class Rollover.

#pragma once

// Built by the "Rollover" WinFactory (CRolloverFactory) during client start-up and kept as a
// singleton.

#include "TextWin.h"
#include "ToolTipHoverInfo.h"
#include "Interface/WinFactory.h"

#include <map>

class CNNRolloverControl : public CTextWin
{
public:
    // Ends in InitRolloverDefaults.
    CNNRolloverControl();
    ~CNNRolloverControl() override;

    // Always false.
    bool HitTest(Vector const* ray) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Draw() override;
    // WIN_MSG_HIDE hides the rollover.
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;

    // The defaults the constructor ends with.
    void InitRolloverDefaults();

    // Interface\Rollover.ini [RolloverTable] map = key, value into m_Table.
    void LoadRolloverTable();

    // Runs down the hold and grace times and tracks how long the cursor has rested.
    void TickRollover(double deltaSeconds);

    // The ToolTip's hover mapped through the table.
    void FeedHover(ToolTipHoverInfo const* info);

    // Show a record for holdSeconds at the environment's anchor.
    void ShowHover(ToolTipHoverInfo const* info, float holdSeconds);

    // The same with an explicit anchor X.
    void ShowHoverAt(ToolTipHoverInfo const* info, float holdSeconds, float anchorX);

    // NNRolloverHideGlobal's body on the singleton.
    void HideRollover();

private:
    ToolTipHoverInfo m_Entry;
    std::map<int, int> m_Table;
    float m_HoldSeconds;
    Vector m_Anchor;
    unsigned char m_WasVisible;
    float m_HiddenGrace;
    float m_CursorStillSeconds;
    float m_AnchorXSpace;           // outside the intro menu, -0.51f
    float m_AnchorXIntro;           // in the intro menu, 0.2f
};

// The "Rollover" WinFactory; its Create builds the singleton.
class CRolloverFactory : public CWinFactory
{
public:
    explicit CRolloverFactory(char const* name)
        : CWinFactory(name)
    {
    }

    CWin3D* Create(CWin3D* parent, void* payload) override;
};

// Ticks the singleton when there is one.
void NNRolloverTickGlobal(double deltaSeconds);
// FeedHover on the singleton when there is one. Caller: CNNToolTipControl.
void NNRolloverFeedHoverGlobal(ToolTipHoverInfo const* info);
// ShowHover on the singleton when there is one.
void NNRolloverShowHoverGlobal(ToolTipHoverInfo const* info, float holdSeconds);
// With the singleton: a record {ids, ids, empty caption} through ShowHover. Caller: CNavBar.
void NNRolloverShowIDsGlobal(int ids, float holdSeconds);
// ShowHoverAt on the singleton when there is one. Caller: CNNPreferences.
void NNRolloverShowHoverAtGlobal(ToolTipHoverInfo const* info, float holdSeconds,
                                 float anchorX);
// With the singleton: a record {ids, ids, empty caption} through ShowHoverAt. Caller:
// CNNPreferences::SetProperty (0x68c, 0, 0.2f).
void NNRolloverShowIDsAtGlobal(int ids, float holdSeconds, float anchorX);
// With the singleton up, its hold time = 0 and WIN3D_VISIBLE cleared. Caller: the pause menu's
// Create.
void NNRolloverHideGlobal();
// The singleton's Destroy, then, re-read, delete. Caller: the client shutdown.
void NNRolloverDestroyGlobal();
