// The arrival caption: a "<BASE>, <SYSTEM>" or "<SYSTEM> <region>" text that types itself out
// when the player arrives (the ship's jump state 5, the space init, a base entry), holds for a
// while and fades away.
//
// One instance at a time: the constructor stores it in g_NNArrivalText (NNModal.h) and the
// destructor clears it. The code and the factory are in NNArrivalText.cpp.
//
// Retail: freelancer.exe, class NN_ArrivalText.

#pragma once

#include "Interface/WinControl.h"

#include <stddef.h>

class CNNTextControl;

class CNNArrivalText : public CWinControl
{
public:
    // m_Caption, m_HoldTime and Delay are left to Create.
    CNNArrivalText();
    ~CNNArrivalText() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;

    // Docked only: "<base>, <system>" (ids 0x55c) with the
    // delay set so the caption finishes typing m_HoldTime before arrivalTime runs out.
    void ShowBaseArrival(float arrivalTime);
    // The system caption: ids 0x55e with the region the
    // system's strid_name falls in, or ids 0x55d alone; waits for the letterbox.
    void ShowSystemArrival(bool resetDelay);
    // "<nameIDs>, <system>" (ids 0x55c), delay 2.0f.
    void ShowNamedArrival(unsigned nameIDs);
    // Whether the caption has WIN3D_VISIBLE set (it is showing).
    bool IsCaptionVisible() const;

    CNNTextControl* GetCaption() const { return m_Caption; }
    void SetWaitForLetterbox(unsigned char value) { m_WaitForLetterbox = value; }

private:
    // The "ArrivalText" text control.
    CNNTextControl* m_Caption;
    // Hold time once the caption is fully typed (Create: 2.0f).
    float m_HoldTime;
public:
    // Delay before the caption shows (Create: 4.0f; the Show* methods reset it).
    float Delay;
private:
    // The caption waits for the letterbox to go away (ShowSystemArrival sets it).
    unsigned char m_WaitForLetterbox;

    // The teardown used by Update, NNArrivalTextDestroy and NNArrivalTextHurry: the window's
    // subtree is destroyed and deleted. `this` is gone afterwards.
public:
    void DestroySelf();

private:
    CNNArrivalText(CNNArrivalText const&) = delete;
    CNNArrivalText& operator=(CNNArrivalText const&) = delete;
};

// The entry points. Each "ensure" makes the window through the WinFactory when
// g_NNArrivalText is null and gives up when it still is.
// Ensure, then ShowBaseArrival(arrivalTime).
void NNArrivalTextShowBase(float arrivalTime);
// Ensure, then ShowNamedArrival(nameIDs).
void NNArrivalTextShowNamed(unsigned nameIDs);
// Tear the window down when there is one.
void NNArrivalTextDestroy();
// A pending caption (delay above 0) has its delay cut to at most 1.0f; one whose
// delay has run out is torn down.
void NNArrivalTextHurry();
// Ensure, then Delay = delay, no letterbox wait, and the caption's TEXT_PROP_SET_IDS with arg.
void NNArrivalTextShowRaw(float delay, uintptr_t arg);
// Ensure, then ShowSystemArrival(true). Caller: the space init.
void NNArrivalTextShowSystemNow();
