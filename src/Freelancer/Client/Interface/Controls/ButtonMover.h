// CButtonMover and CButtonScaler: two small timed animators a UI class inherits to slide
// (CButtonMover) or scale (CButtonScaler) a set of WinControls over a fixed duration. Shared by
// CNNMainButton, CNavBar, CHUDTargetBase, CHUDTarget and CHUD_Status.
//
// Retail: freelancer.exe, classes ButtonMover and ButtonScaler.

#pragma once

// Neither class has a destructor of its own; the derived destructors free the vector.
//
// The two classes' virtuals carry distinct names (OnMove* / OnScale*) because CHUDTarget and
// CHUD_Status inherit both and override each with a different body; one shared name would force
// a single override for both.

#include <vector>

#include "Math/Math3D.h"

class CWinControl;

// One CButtonMover entry: a control and its start and end positions.
struct ButtonMoveEntry
{
    Vector Start;
    Vector End;
    CWinControl* Control;
};

// One CButtonScaler entry: a control and its start and end scales.
struct ButtonScaleEntry
{
    float From;
    float To;
    CWinControl* Control;
};

class CButtonMover  // retail: ButtonMover
{
public:
    // Empty list, inactive; m_Elapsed and m_Duration are left unwritten.
    CButtonMover();

    // Called by Update / Finish when the move completes.
    virtual void OnMoveFinished();
    // Per-control hook with the interpolated position; false lets Update apply it through the
    // control's SetProperty(WIN_PROP_OFFSET, position, 0).
    virtual bool OnMoveStep(CWinControl* control, Vector const* position);

    // Append {Start, End, Control}.
    void AddButton(CWinControl* control, Vector const* start, Vector const* end);
    // Also clears the list, so callers Start first and AddButton after.
    void Start(float seconds);
    // Advance by the frame time and move every control.
    void Update();
    // Whether a move is running.
    bool IsActive() const { return m_Active; }
    // When active: stop and put every control at its End, then OnMoveFinished.
    void Finish();
    // Port-only (WidescreenHUDShiftScope.cpp): how far the running move is, 0..1; 1 when idle.
    float GetProgress() const { return m_Active && m_Duration > 0.0f ? m_Elapsed / m_Duration : 1.0f; }

protected:
    // The original has no destructor; derived destructors free the list.
    ~CButtonMover() {}

    std::vector<ButtonMoveEntry> m_Entries;
    float m_Elapsed;
    bool m_Active;
    float m_Duration;
};

class CButtonScaler  // retail: ButtonScaler
{
public:
    // Empty list, inactive.
    CButtonScaler();

    // Called by Update when the scale completes.
    virtual void OnScaleFinished();
    // Per-control hook with the interpolated scale; false lets Update rescale the control's
    // engine instance.
    virtual bool OnScaleStep(CWinControl* control, float const* scale);

    // Append {From, To, Control}.
    void AddButton(CWinControl* control, float from, float to);
    // Also clears the list.
    void Start(float seconds);
    // Advance by the frame time and rescale every control.
    void Update();
    // Whether a scale is running.
    bool IsActive() const { return m_Active; }

protected:
    ~CButtonScaler() {}

    std::vector<ButtonScaleEntry> m_Entries;
    float m_Elapsed;
    bool m_Active;
    float m_Duration;
};
