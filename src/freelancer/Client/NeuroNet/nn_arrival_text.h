// The arrival caption: a "<BASE>, <SYSTEM>" or "<SYSTEM> <region>" text that types itself out
// when the player arrives (the ship's jump state 5, the space init, a base entry), holds for a
// while and fades away.
//
// One instance at a time: the constructor stores it in g_NNArrivalText (nn_modal.h) and the
// destructor clears it. The code and the factory are in nn_modal.cpp.
//
// Retail: freelancer.exe, class NN_ArrivalText.

#pragma once

// WINFACTORY<NN_ArrivalText> DAT_0066d35c: static init LAB_0045ab60, Create FUN_0045b530
// (operator_new(0x33c)).
//
// vftable 0x005ce85c (45 slots), scalar deleting dtor FUN_0045ab90. IDataViewOwner face at +0x7c:
// WinControl's.
//
// Layout:
//   +0x000 WinControl (0x32c)
//   +0x32c "ArrivalText" TextControl (Create)
//   +0x330 float hold time once the caption is fully typed (Create: 2.0f)
//   +0x334 float delay before the caption shows (Create: 4.0f; the Show* methods reset it)
//   +0x338 byte: the caption waits for the letterbox to go away (ctor 0; FUN_0045aff0 sets it)
//   size 0x33c

#include "Interface/wincontrol_base.h"

#include <stddef.h>

class CNNTextControl;

class CNNArrivalText : public CWinControl
{
public:
    // Inlined into FUN_0045b530. +0x32c..+0x334 are left to Create.
    CNNArrivalText();
    // FUN_0045abb0.
    ~CNNArrivalText() override;

    // slot 9 FUN_0045abd0 (RET 8)
    bool Create(CWin3D* newParent, void* data) override;
    // slot 11 LAB_0045acc0
    void Update() override;

    // FUN_0045ae90 (thiscall, RET 4) -- docked only: "<base>, <system>" (ids 0x55c) with the
    // delay set so the caption finishes typing m_HoldTime before ArrivalTime runs out.
    void ShowBaseArrival(float arrivalTime);
    // FUN_0045aff0 (thiscall, RET 4) -- the system caption: ids 0x55e with the region the
    // system's strid_name falls in, or ids 0x55d alone; waits for the letterbox.
    void ShowSystemArrival(bool resetDelay);
    // FUN_0045b1c0 (thiscall, RET 4) -- "<NameIds>, <system>" (ids 0x55c), delay 2.0f.
    void ShowNamedArrival(unsigned nameIDs);
    // FUN_0045b2c0 (thiscall) -- bit 1 of the caption's Win3D flags (it is showing).
    bool IsCaptionVisible() const;

    CNNTextControl* m_Caption;      // +0x32c
    float m_HoldTime;              // +0x330
    float m_Delay;                 // +0x334
    unsigned char m_WaitForLetterbox; // +0x338
    unsigned char Pad339[3];     // +0x339

    // The teardown retail inlines in Update and in FUN_0045b380 / FUN_0045b3c0: FUN_0043d2a0 on
    // every child, slot 10 Destroy, then delete. `this` is gone afterwards.
    void DestroySelf();

private:
    CNNArrivalText(CNNArrivalText const&) = delete;
    CNNArrivalText& operator=(CNNArrivalText const&) = delete;
};

static_assert(sizeof(CNNArrivalText) == 0x33c, "retail NN_ArrivalText is 0x33c bytes (0x0045b548)");
static_assert(offsetof(CNNArrivalText, m_Caption) == 0x32c, "NN_ArrivalText +0x32c caption");
static_assert(offsetof(CNNArrivalText, m_HoldTime) == 0x330, "NN_ArrivalText +0x330 hold");
static_assert(offsetof(CNNArrivalText, m_Delay) == 0x334, "NN_ArrivalText +0x334 delay");
static_assert(offsetof(CNNArrivalText, m_WaitForLetterbox) == 0x338, "NN_ArrivalText +0x338");

// The cdecl entry points. Each "ensure" makes the window through the WinFactory
// (FUN_0059db20("NN_ArrivalText", "NN_ArrivalText", 0, 0)) when DAT_0066d398 is null and gives up
// when it still is.
// FUN_0045b2d0 -- ensure, then ShowBaseArrival(ArrivalTime).
void NNArrivalTextShowBase(float arrivalTime);
// FUN_0045b340 -- ensure, then ShowNamedArrival(NameIds). Caller FUN_00514bf0.
void NNArrivalTextShowNamed(unsigned nameIDs);
// FUN_0045b380 -- tear the window down when there is one.
void NNArrivalTextDestroy();
// FUN_0045b3c0 -- a pending caption (delay above 0) has its delay cut to at most 1.0f; one whose
// delay has run out is torn down.
void NNArrivalTextHurry();
// FUN_0045b430 -- ensure, then Delay = DelayBits (copied as a dword), no letterbox wait, and the
// caption's property 0x1e with Arg.
void NNArrivalTextShowRaw(float delay, uintptr_t arg);
// FUN_0045b490 -- ensure, then ShowSystemArrival(true). Caller: the space init.
void NNArrivalTextShowSystemNow();
