// ButtonMover and ButtonScaler: the timed slide and scale animators. Declared in
// ButtonMover.h.
//
// Retail: freelancer.exe, classes ButtonMover and ButtonScaler.

#include "ButtonMover.h"

#include "Common/Csys.h"
#include "Core/FrameTimer.h"
#include "Interface/WinControl.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "X86Math/X86Math.h"

#include <math.h>

// Helpers local to this file.
namespace
{
    // DAT_005c8a5c -- pi (0x40490fdb).
    float const PI = 3.14159274f;

    // DAT_00679b10 -- ButtonScaler::Update's lazily acquired 3DMathEngine (FUN_005b73e0).
    CI3DMathEngine* g_ButtonScalerMath = nullptr;
} // namespace

// ---------------------------------------------------------------------------------------------
// ButtonMover
// ---------------------------------------------------------------------------------------------

// FUN_0055dec0 -- +0x14 / +0x1c stay unwritten.
CButtonMover::CButtonMover()
    : m_Active(false)
{
}

// LAB_00401e90.
void CButtonMover::OnMoveFinished()
{
}

// LAB_0043d8a0.
bool CButtonMover::OnMoveStep(CWinControl* /*Control*/, Vector const*)
{
    return false;
}

// FUN_0055dee0 (an inlined vector insert-at-end).
void CButtonMover::AddButton(CWinControl* control, Vector const* start, Vector const* end)
{
    ButtonMoveEntry entry;
    entry.start = *start;
    entry.end = *end;
    entry.control = control;
    m_Entries.push_back(entry);
}

// FUN_0055e120.
void CButtonMover::Start(float seconds)
{
    m_Duration = seconds;
    m_Active = true;
    m_Elapsed = 0.0f;
    m_Entries.erase(m_Entries.begin(), m_Entries.end());
}

// FUN_0055e170
void CButtonMover::Update()
{
    if (!m_Active)
    {
        return;
    }

    // The snap is taken when the unrounded double sum is not below the duration.
    double const sum = GetClientFrameTimeCapped() + (double)m_Elapsed;
    m_Elapsed = (float)sum;
    if (!(sum < (double)m_Duration))
    {
        m_Elapsed = m_Duration;
        m_Active = false;
    }

    float const t = m_Elapsed / m_Duration;

    int const count = (int)m_Entries.size();
    for (int index = 0; index < count; ++index)
    {
        ButtonMoveEntry const& entry = m_Entries[index];
        float const dz = entry.end.z - entry.start.z;
        float const dxT = (entry.end.x - entry.start.x) * t;
        float const dyT = (entry.end.y - entry.start.y) * t;
        Vector position;
        position.x = dxT + entry.start.x;
        position.y = dyT + entry.start.y;
        position.z = dz * t + entry.start.z;
        if (!OnMoveStep(entry.control, &position))
        {
            // Property 6 sets the control's position.
            entry.control->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&position), 0);
        }
    }

    if (!m_Active)
    {
        OnMoveFinished();
    }
}

// FUN_0055e290.
void CButtonMover::Finish()
{
    if (!m_Active)
    {
        return;
    }
    m_Active = false;

    int const count = (int)m_Entries.size();
    for (int index = 0; index < count; ++index)
    {
        ButtonMoveEntry const& entry = m_Entries[index];
        Vector position;
        position = entry.end;
        if (!OnMoveStep(entry.control, &position))
        {
            entry.control->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&position), 0);
        }
    }

    OnMoveFinished();
}

// ---------------------------------------------------------------------------------------------
// ButtonScaler
// ---------------------------------------------------------------------------------------------

// FUN_0055e340.
CButtonScaler::CButtonScaler()
    : m_Active(false)
{
}

// LAB_00401e90.
void CButtonScaler::OnScaleFinished()
{
}

// LAB_0043d8a0.
bool CButtonScaler::OnScaleStep(CWinControl* /*Control*/, float const* /*Scale*/)
{
    return false;
}

// FUN_0055e360.
void CButtonScaler::AddButton(CWinControl* control, float from, float to)
{
    ButtonScaleEntry entry;
    entry.from = from;
    entry.to = to;
    entry.control = control;
    m_Entries.push_back(entry);
}

// FUN_0055e590.
void CButtonScaler::Start(float seconds)
{
    m_Duration = seconds;
    m_Active = true;
    m_Elapsed = 0.0f;
    m_Entries.erase(m_Entries.begin(), m_Entries.end());
}

// FUN_0055e5e0
void CButtonScaler::Update()
{
    if (!m_Active)
    {
        return;
    }

    double const sum = GetClientFrameTimeCapped() + (double)m_Elapsed;
    m_Elapsed = (float)sum;
    if (!(sum < (double)m_Duration))
    {
        m_Elapsed = m_Duration;
        m_Active = false;
    }

    // Cosine ease (DAT_005c75dc 1.0, DAT_005c75e0 0.5).
    double const phase = (double)(m_Elapsed / m_Duration) * PI;
    float const s = (float)(1.0 - (cos(phase) + 1.0) * 0.5);

    int const count = (int)m_Entries.size();
    for (int index = 0; index < count; ++index)
    {
        ButtonScaleEntry const& entry = m_Entries[index];
        float scale = (entry.to - entry.from) * s + entry.from;
        if (entry.control == nullptr)
        {
            continue;
        }
        if (OnScaleStep(entry.control, &scale))
        {
            continue;
        }

        // Identity rotation, translation copied from the instance's current transform (+0x24),
        // the rotation scaled by the math engine, then SetInstanceMatrix + UpdateInstance.
        const InstanceIndex instance = entry.control->GetMeshHolder().GetEngineInstance();
        Transform xform;
        MatrixSetIdentity(xform.rotation);
        const Transform* const current = DALib::g_Engine->GetInstanceTransform(instance);
        xform.translation = current->translation;

        if (g_ButtonScalerMath == nullptr)
        {
            g_ButtonScalerMath = Acquire3DMathEngine();
        }
        g_ButtonScalerMath->Scale(xform.rotation, xform.rotation, scale);

        DALib::g_Engine->SetInstanceMatrix(instance, &xform);
        DALib::g_Engine->UpdateInstance(instance, 0, nullptr);
    }

    if (!m_Active)
    {
        OnScaleFinished();
    }
}
