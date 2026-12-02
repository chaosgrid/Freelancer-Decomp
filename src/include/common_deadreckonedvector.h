// CDeadReckonedVector, the network dead reckoning of a remote object's position: a quadratic
// fitted through the last three samples, blended into the previous track.
//
// Implemented in Physics/common_deadreckonedvector.cpp. Retail emits the inline members into
// Common.dll and Server.dll alike; SHARED_INLINE_API reproduces that.
//
// Retail: Common.dll, class CDeadReckonedVector.

#pragma once

#include "common_exports.h"
#include "common_csys.h"

#include <cstddef>

// CDeadReckonedVector: network dead reckoning for position interpolation.
//
// Retail (Common.dll) fits a quadratic P(t) = Base + Velocity*t + 0.5*Accel*t^2
// through its last 3 position samples (unevenly spaced in time), then, so a
// freshly-arrived sample doesn't make the visual position pop, blends from the
// previously-rendered position/velocity into that new quadratic over a short
// "converge" window via a second quadratic (m_Velocity2/m_Acceleration2) anchored
// at m_BlendBasePosition. AddSample 0x06290af0, ProjectVelocity 0x062916e0,
// GetProjectedPosition 0x062917b0, Doit 0x062917c0.
//
// Exports: retail made this class dllexport in every module that compiled it, so its
// inline members are emitted into and exported from each module at its own address:
//
//   member                        Common.dll            Server.dll
//   CalcError                     .text:062830c0 ord 1252  .text:06ce1f40 ord 69
//   GetSample                     .text:062830f0 ord 1650  .text:06ce1f70 ord 257
//   NormalizeProjectedPosition    .text:06283100 ord 1859  .text:06ce1f80 ord 347
//   NormalizeTrackedPosition      .text:06283150 ord 1860  .text:06ce1fd0 ord 348
//   copy ctor (implicit)          .text:062831a0 ord 93    .text:06ce2020 ord 5
//   operator= (implicit)          .text:06283300 ord 731   .text:06ce2180 ord 25
//   ??_7 (1 slot, deleting dtor)  .rdata:0639b98c ord 981  .rdata:06d64f10 ord 36
//
// The copy constructor and operator= are the compiler's memberwise ones, left implicit.
// Every other member has its only body in Common.dll; Server.dll imports the destructor
// (??1CDeadReckonedVector@@UAE@XZ, ordinal 0x211). SHARED_INLINE_API reproduces this:
// dllexport in Common.dll and Server.dll, dllimport elsewhere; Server.dll's own ??_7 slot 0
// is a local deleting destructor (retail .text:06ce2320).
//
// Retail mangles every accessor QAE (non-const): ?CalcError@...@@QAENABVVector@@@Z,
// ?GetSample@...@@QAEABVVector@@H@Z, ?ConvergeTime@...@@QAENXZ,
// ?GetProjectedPosition@...@@QAEABVVector@@XZ, ?ProjectVelocity@...@@QAE?AVVector@@N@Z.
class SHARED_INLINE_API CDeadReckonedVector
{
public:
    CDeadReckonedVector();
    virtual ~CDeadReckonedVector();

    void AddSample(Vector const& pos, double timestamp);

    // .text:062830c0 (Common) / .text:06ce1f40 (Server). Everything stays on the x87 stack:
    // the differences are unrounded, summed as (Dx^2 + Dz^2) + Dy^2, and the FSQRT result is
    // returned in ST0.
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

    // .text:062830f0 / .text:06ce1f70: LEA EAX,[this + Index*0xc + 0x8] -- no
    // bounds check.
    Vector const& GetSample(int index)
    {
        return m_Samples[index];
    }

    // .text:06283100 / 06ce1f80 and .text:06283150 / 06ce1fd0: the same body on different
    // fields. Len = sqrt((x*x + y*y) + z*z) stays on the x87 stack; the divide runs only when
    // Len is strictly greater than 1e-5f (not on unordered), and the reciprocal stays
    // unrounded until each component's FSTP.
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

    // Offsets are past the vptr the virtual destructor introduces.
    Vector m_Samples[3];            // +0x08 raw samples: [0]=newest, [1]=middle, [2]=oldest
    double m_Timestamps[3];         // +0x30 (compiler-padded to 8-byte align) timestamps, same order
    Vector m_BasePosition;          // +0x48 Samples[0] as of the last AddSample; target quadratic's t=0 anchor
    Vector m_BlendBasePosition;     // +0x54 m_ProjectedPosition as of the last AddSample; corrective quadratic's t=0 anchor
    Vector m_ProjectedPosition;     // +0x60 rendered/output position (what GetProjectedPosition returns)
    Vector m_TrackedPosition;       // +0x6c raw target-quadratic position, kept current every Doit
    Vector m_Velocity;              // +0x78 target quadratic's linear coefficient (evaluated at m_BasePosition)
    Vector m_Velocity2;             // +0x84 corrective quadratic's linear coefficient (evaluated at m_BlendBasePosition)
    Vector m_ConvergedVelocity;     // +0x90 last "0.5*Accel*t^2 + Velocity" reading; feeds the m_SampleCount==0 fallback
    Vector m_Acceleration;          // +0x9c target quadratic's quadratic coefficient
    Vector m_Acceleration2;         // +0xa8 corrective quadratic's quadratic coefficient
    int m_SampleCount;              // +0xb4 total samples ever added (unbounded; gates AddSample's 0/1/2+ cases)
    double m_ConvergeWindow;        // +0xb8 current blend duration (ConvergeTime() getter); dt between the 2 newest samples, sometimes capped by m_MaxCorrectiveTime
    double m_ElapsedTime;           // +0xc0 time accumulated via Doit since the last AddSample
    double m_MaxCorrectiveTime;     // +0xc8 cap on m_ConvergeWindow in the degenerate/reversal fallback path; default 0.25
};

static_assert(sizeof(CDeadReckonedVector) == 0xd0, "CDeadReckonedVector sizeof 0xd0");
static_assert(offsetof(CDeadReckonedVector, m_Samples) == 0x08, "CDeadReckonedVector+0x08 samples");
static_assert(offsetof(CDeadReckonedVector, m_Timestamps) == 0x30, "CDeadReckonedVector+0x30 timestamps");
static_assert(offsetof(CDeadReckonedVector, m_BasePosition) == 0x48, "CDeadReckonedVector+0x48 base pos");
static_assert(offsetof(CDeadReckonedVector, m_BlendBasePosition) == 0x54, "CDeadReckonedVector+0x54 blend base pos");
static_assert(offsetof(CDeadReckonedVector, m_ProjectedPosition) == 0x60, "CDeadReckonedVector+0x60 projected pos");
static_assert(offsetof(CDeadReckonedVector, m_TrackedPosition) == 0x6c, "CDeadReckonedVector+0x6c tracked pos");
static_assert(offsetof(CDeadReckonedVector, m_Velocity) == 0x78, "CDeadReckonedVector+0x78 velocity");
static_assert(offsetof(CDeadReckonedVector, m_Velocity2) == 0x84, "CDeadReckonedVector+0x84 velocity2");
static_assert(offsetof(CDeadReckonedVector, m_ConvergedVelocity) == 0x90, "CDeadReckonedVector+0x90 converged velocity");
static_assert(offsetof(CDeadReckonedVector, m_Acceleration) == 0x9c, "CDeadReckonedVector+0x9c accel");
static_assert(offsetof(CDeadReckonedVector, m_Acceleration2) == 0xa8, "CDeadReckonedVector+0xa8 accel2");
static_assert(offsetof(CDeadReckonedVector, m_SampleCount) == 0xb4, "CDeadReckonedVector+0xb4 sample count");
static_assert(offsetof(CDeadReckonedVector, m_ConvergeWindow) == 0xb8, "CDeadReckonedVector+0xb8 converge window");
static_assert(offsetof(CDeadReckonedVector, m_ElapsedTime) == 0xc0, "CDeadReckonedVector+0xc0 elapsed time");
static_assert(offsetof(CDeadReckonedVector, m_MaxCorrectiveTime) == 0xc8, "CDeadReckonedVector+0xc8 max corrective time");
