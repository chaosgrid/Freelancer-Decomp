// The tool tip: the small caption window that follows the cursor over a control and appears after
// a short delay (a CTextWin singleton).
//
// CNNButtonControl and wire button hovers feed it; the rollover window (NNRolloverControl.h)
// takes over the hovered record for longer descriptions.
//
// Retail: freelancer.exe, class ToolTip.

#pragma once

// Built by the "ToolTip" WinFactory (CToolTipFactory) and kept as a singleton. Feed path: a
// control's ShowToolTip -> NNToolTipFeedHover -> UpdateFromHover -> ApplyHover.

#include "Common/Fonts/IDsStrings.h"
#include "TextWin.h"
#include "Common/Fonts/FontString.h"
#include "ToolTipHoverInfo.h"
#include "Interface/WinFactory.h"

#include <stddef.h>

class CNNToolTipControl : public CTextWin
{
public:
    CNNToolTipControl();
    ~CNNToolTipControl() override;

    // Style and default scalars.
    void InitToolTipDefaults();

    // Never picked.
    bool HitTest(Vector const* ray) override;

    // CTextWin's setup, hidden, sub-layer 7.
    bool Create(CWin3D* newParent, void* data) override;

    // The hover a control feeds this frame.
    void UpdateFromHover(ToolTipHoverInfo const* info);

    // Copy hover into live fields + resolve caption + KeyMap append.
    void ApplyHover(ToolTipHoverInfo const* info);

    // Per-frame delay timers; param is delta seconds.
    void TickToolTip(double deltaSeconds);

    // Clear sticky-visible + hover flag.
    void HideNow();

    // Gates + background quads + FontStringDrawOrigin::DrawChildren.
    void Draw() override;

    // The body of NNToolTipReadHover: the live hover's ids, position, half extents and live
    // byte into out; nothing else of out is written.
    void ReadHover(ToolTipHoverInfo* out) const;

    unsigned char BFedThisFrame() const { return m_FedThisFrame; }

private:
    // Re-anchors the tooltip under the cursor ray cached by the Win3D input handler and clamps
    // it to the viewport.
    void RepositionAfterCaption(ToolTipHoverInfo const* info);

    // An embedded hover record. ApplyHover copies only IDs, IDsAlt, WorldPos, HalfExtents and
    // Live into it; its caption, Text string and AuxField are never written after
    // construction.
    ToolTipHoverInfo m_Hover;
    unsigned char m_Built;       // TickToolTip: WIN3D_VISIBLE of the last tick
    // Set to 1 only by TickToolTip while a mouse button is down; UpdateFromHover then hides a
    // repeated hover and clears it on a new one.
    unsigned char m_HasText;
    unsigned char m_FedThisFrame;
    float m_DelayRemain;
    float m_DelayAccum;
    float m_DelayThreshold;       // 0.25f
    float m_OffsetX;              // 4.0f
    float m_OffsetY;              // -42.0f
};

// TickToolTip on the singleton when there is one.
void NNToolTipTickGlobal(double deltaSeconds);

void NNToolTipHideGlobal();

// The singleton's m_FedThisFrame (set by UpdateFromHover when a hover is fed, cleared by
// TickToolTip), false without a singleton. Callers: the nav map and CHUDTargetableObjects'
// Render.
bool NNToolTipWasFedThisFrame();

// With a singleton, its live hover into *out (CNNToolTipControl::ReadHover) and true; false
// (out untouched) without one. Caller: CNNNavMap::Update.
bool NNToolTipReadHover(ToolTipHoverInfo* out);

CNNToolTipControl* GetNNToolTipSingleton();

// The "ToolTip" WinFactory; client start-up reaches its Create by name.
class CToolTipFactory : public CWinFactory
{
public:
    explicit CToolTipFactory(char const* name)
        : CWinFactory(name)
    {
    }

    // Also installs the singleton.
    CWin3D* Create(CWin3D* parent, void* payload) override;
};
