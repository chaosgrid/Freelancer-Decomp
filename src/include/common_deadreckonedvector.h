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
// "converge" window via a second quadratic (Velocity2/Acceleration2) anchored
// at BlendBasePosition. AddSample 0x06290af0, ProjectVelocity 0x062916e0,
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

    void AddSample(Vector const& Pos, double Timestamp);

    // .text:062830c0 (Common) / .text:06ce1f40 (Server). Everything stays on the x87 stack:
    // the differences are unrounded, summed as (Dx^2 + Dz^2) + Dy^2, and the FSQRT result is
    // returned in ST0.
    double CalcError(Vector const& Pos)
    {
        double const Dx = (double)Pos.x - TrackedPosition.x;
        double const Dy = (double)Pos.y - TrackedPosition.y;
        double const Dz = (double)Pos.z - TrackedPosition.z;
        return sqrt((Dx * Dx + Dz * Dz) + Dy * Dy);
    }

    double ConvergeTime();
    void Doit(double Dt);
    Vector const& GetProjectedPosition();

    // .text:062830f0 / .text:06ce1f70: LEA EAX,[this + Index*0xc + 0x8] -- no
    // bounds check.
    Vector const& GetSample(int Index)
    {
        return Samples[Index];
    }

    // .text:06283100 / 06ce1f80 and .text:06283150 / 06ce1fd0: the same body on different
    // fields. Len = sqrt((x*x + y*y) + z*z) stays on the x87 stack; the divide runs only when
    // Len is strictly greater than 1e-5f (not on unordered), and the reciprocal stays
    // unrounded until each component's FSTP.
    void NormalizeProjectedPosition()
    {
        double const X = ProjectedPosition.x;
        double const Y = ProjectedPosition.y;
        double const Z = ProjectedPosition.z;
        double const Len = sqrt((X * X + Y * Y) + Z * Z);
        if (Len > 1e-05f)
        {
            double const InvLen = 1.0 / Len;
            ProjectedPosition.x = (float)(InvLen * X);
            ProjectedPosition.y = (float)(InvLen * Y);
            ProjectedPosition.z = (float)(InvLen * Z);
        }
    }

    void NormalizeTrackedPosition()
    {
        double const X = TrackedPosition.x;
        double const Y = TrackedPosition.y;
        double const Z = TrackedPosition.z;
        double const Len = sqrt((X * X + Y * Y) + Z * Z);
        if (Len > 1e-05f)
        {
            double const InvLen = 1.0 / Len;
            TrackedPosition.x = (float)(InvLen * X);
            TrackedPosition.y = (float)(InvLen * Y);
            TrackedPosition.z = (float)(InvLen * Z);
        }
    }

    Vector ProjectVelocity(double Dt);
    void Reset();
    void SetMaxCorrectiveConvergeTime(double Time);

    // Offsets are past the vptr the virtual destructor introduces.
    Vector Samples[3];            // +0x08 raw samples: [0]=newest, [1]=middle, [2]=oldest
    double Timestamps[3];         // +0x30 (compiler-padded to 8-byte align) timestamps, same order
    Vector BasePosition;          // +0x48 Samples[0] as of the last AddSample; target quadratic's t=0 anchor
    Vector BlendBasePosition;     // +0x54 ProjectedPosition as of the last AddSample; corrective quadratic's t=0 anchor
    Vector ProjectedPosition;     // +0x60 rendered/output position (what GetProjectedPosition returns)
    Vector TrackedPosition;       // +0x6c raw target-quadratic position, kept current every Doit
    Vector Velocity;              // +0x78 target quadratic's linear coefficient (evaluated at BasePosition)
    Vector Velocity2;             // +0x84 corrective quadratic's linear coefficient (evaluated at BlendBasePosition)
    Vector ConvergedVelocity;     // +0x90 last "0.5*Accel*t^2 + Velocity" reading; feeds the SampleCount==0 fallback
    Vector Acceleration;          // +0x9c target quadratic's quadratic coefficient
    Vector Acceleration2;         // +0xa8 corrective quadratic's quadratic coefficient
    int SampleCount;              // +0xb4 total samples ever added (unbounded; gates AddSample's 0/1/2+ cases)
    double ConvergeWindow;        // +0xb8 current blend duration (ConvergeTime() getter); dt between the 2 newest samples, sometimes capped by MaxCorrectiveTime
    double ElapsedTime;           // +0xc0 time accumulated via Doit since the last AddSample
    double MaxCorrectiveTime;     // +0xc8 cap on ConvergeWindow in the degenerate/reversal fallback path; default 0.25
};

static_assert(sizeof(CDeadReckonedVector) == 0xd0, "CDeadReckonedVector sizeof 0xd0");
static_assert(offsetof(CDeadReckonedVector, Samples) == 0x08, "CDeadReckonedVector+0x08 samples");
static_assert(offsetof(CDeadReckonedVector, Timestamps) == 0x30, "CDeadReckonedVector+0x30 timestamps");
static_assert(offsetof(CDeadReckonedVector, BasePosition) == 0x48, "CDeadReckonedVector+0x48 base pos");
static_assert(offsetof(CDeadReckonedVector, BlendBasePosition) == 0x54, "CDeadReckonedVector+0x54 blend base pos");
static_assert(offsetof(CDeadReckonedVector, ProjectedPosition) == 0x60, "CDeadReckonedVector+0x60 projected pos");
static_assert(offsetof(CDeadReckonedVector, TrackedPosition) == 0x6c, "CDeadReckonedVector+0x6c tracked pos");
static_assert(offsetof(CDeadReckonedVector, Velocity) == 0x78, "CDeadReckonedVector+0x78 velocity");
static_assert(offsetof(CDeadReckonedVector, Velocity2) == 0x84, "CDeadReckonedVector+0x84 velocity2");
static_assert(offsetof(CDeadReckonedVector, ConvergedVelocity) == 0x90, "CDeadReckonedVector+0x90 converged velocity");
static_assert(offsetof(CDeadReckonedVector, Acceleration) == 0x9c, "CDeadReckonedVector+0x9c accel");
static_assert(offsetof(CDeadReckonedVector, Acceleration2) == 0xa8, "CDeadReckonedVector+0xa8 accel2");
static_assert(offsetof(CDeadReckonedVector, SampleCount) == 0xb4, "CDeadReckonedVector+0xb4 sample count");
static_assert(offsetof(CDeadReckonedVector, ConvergeWindow) == 0xb8, "CDeadReckonedVector+0xb8 converge window");
static_assert(offsetof(CDeadReckonedVector, ElapsedTime) == 0xc0, "CDeadReckonedVector+0xc0 elapsed time");
static_assert(offsetof(CDeadReckonedVector, MaxCorrectiveTime) == 0xc8, "CDeadReckonedVector+0xc8 max corrective time");
