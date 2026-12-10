// CDeadReckonedVector, the network dead reckoning of a remote object's position: a quadratic
// fitted through the last three samples, blended into the previous track.
//
// Implemented in Physics/DeadReckonedVector.cpp. Retail emits the inline members into
// Common.dll and Server.dll alike; SHARED_INLINE_API reproduces that.
//
// Retail: Common.dll, class CDeadReckonedVector.

#pragma once

#include "Exports.h"
#include "Csys.h"

#include <cmath>
#include <cstddef>

// CDeadReckonedVector: network dead reckoning for position interpolation.
//
// It fits a quadratic P(t) = Base + Velocity*t + 0.5*Accel*t^2 through its last 3 position
// samples (unevenly spaced in time), then, so a freshly-arrived sample doesn't make the visual
// position pop, blends from the previously-rendered position/velocity into that new quadratic
// over a short "converge" window via a second quadratic (m_BlendVelocity/m_BlendAcceleration)
// anchored at m_BlendBasePosition.
//
// Exports: the original makes this class dllexport in every module that compiles it, so its
// inline members (CalcError, GetSample, the two Normalize members, the copy constructor,
// operator= and the vtable) are emitted into and exported from Common.dll and Server.dll
// alike. The copy constructor and operator= are the compiler's memberwise ones, left
// implicit. Every other member has its only body in Common.dll; Server.dll imports the
// destructor. SHARED_INLINE_API reproduces this: dllexport in Common.dll and Server.dll,
// dllimport elsewhere; Server.dll has its own local deleting destructor.
//
// Every accessor is non-const in the original's exports, so they stay non-const here.
class SHARED_INLINE_API CDeadReckonedVector
{
public:
    CDeadReckonedVector();
    virtual ~CDeadReckonedVector();

    void AddSample(Vector const& pos, double timestamp);

    // Nothing is rounded: the differences are summed as (dx^2 + dz^2) + dy^2, and the root is
    // returned as a double.
    double CalcError(Vector const& pos)
    {
        double const dx = (double)pos.x - m_TrackedPosition.x;
        double const dy = (double)pos.y - m_TrackedPosition.y;
        double const dz = (double)pos.z - m_TrackedPosition.z;
        return sqrt((dx * dx + dz * dz) + dy * dy);
    }

    double ConvergeTime();
    void Doit(double dt);
    Vector const& GetProjectedPosition();

    // No bounds check.
    Vector const& GetSample(int index)
    {
        return m_Samples[index];
    }

    // NormalizeProjectedPosition and NormalizeTrackedPosition: the same body on different
    // fields. len = sqrt((x*x + y*y) + z*z) stays unrounded; the divide runs only when len is
    // strictly greater than 1e-5f (not on unordered), and the reciprocal stays unrounded until
    // each component's store.
    void NormalizeProjectedPosition()
    {
        double const x = m_ProjectedPosition.x;
        double const y = m_ProjectedPosition.y;
        double const z = m_ProjectedPosition.z;
        double const len = sqrt((x * x + y * y) + z * z);
        if (!(len > 1e-05f))
            return;

        double const invLen = 1.0 / len;
        m_ProjectedPosition.x = (float)(invLen * x);
        m_ProjectedPosition.y = (float)(invLen * y);
        m_ProjectedPosition.z = (float)(invLen * z);
    }

    void NormalizeTrackedPosition()
    {
        double const x = m_TrackedPosition.x;
        double const y = m_TrackedPosition.y;
        double const z = m_TrackedPosition.z;
        double const len = sqrt((x * x + y * y) + z * z);
        if (!(len > 1e-05f))
            return;

        double const invLen = 1.0 / len;
        m_TrackedPosition.x = (float)(invLen * x);
        m_TrackedPosition.y = (float)(invLen * y);
        m_TrackedPosition.z = (float)(invLen * z);
    }

    Vector ProjectVelocity(double dt);
    void Reset();
    void SetMaxCorrectiveConvergeTime(double time);

public:
    const Vector& GetTrackedPosition() const { return m_TrackedPosition; }
    const Vector& GetVelocity() const { return m_Velocity; }
    const Vector& GetAcceleration() const { return m_Acceleration; }

private:
    Vector m_Samples[3];            // raw samples: [0]=newest, [1]=middle, [2]=oldest
    double m_Timestamps[3];         // timestamps, same order
    // m_Samples[0] as of the last AddSample; the target quadratic's t=0 anchor.
    Vector m_BasePosition;
    // m_ProjectedPosition as of the last AddSample; the corrective quadratic's t=0 anchor.
    Vector m_BlendBasePosition;
    Vector m_ProjectedPosition;     // rendered/output position (what GetProjectedPosition returns)
    Vector m_TrackedPosition;       // raw target-quadratic position, kept current every Doit
    // The target quadratic's linear coefficient (evaluated at m_BasePosition).
    Vector m_Velocity;
    // The corrective quadratic's linear coefficient (evaluated at m_BlendBasePosition).
    Vector m_BlendVelocity;
    // The last "0.5*Accel*t^2 + Velocity" reading; feeds the m_SampleCount==0 fallback.
    Vector m_ConvergedVelocity;
    Vector m_Acceleration;          // target quadratic's quadratic coefficient
    Vector m_BlendAcceleration;         // corrective quadratic's quadratic coefficient
    // Total samples ever added (unbounded; gates AddSample's 0/1/2+ cases).
    int m_SampleCount;
    // The current blend duration (ConvergeTime() getter); dt between the 2 newest samples,
    // sometimes capped by m_MaxCorrectiveTime.
    double m_ConvergeWindow;
    double m_ElapsedTime;           // time accumulated via Doit since the last AddSample
    // The cap on m_ConvergeWindow in the degenerate/reversal fallback path; default 0.25.
    double m_MaxCorrectiveTime;
};
