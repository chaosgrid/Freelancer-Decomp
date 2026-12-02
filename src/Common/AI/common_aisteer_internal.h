// Helpers shared by the AI steering source files, in namespace CmnAiSteer: the fast-length idiom
// and small vector helpers.
//
// Used by common_obstacleavoidance.cpp, common_aiintercept.cpp, common_aifirecontrol.cpp,
// common_airaycast.cpp, common_aisteer.cpp and the face, dodge and spline-move ideas. The small
// ones are inline, the rest are defined in common_aisteer.cpp. Consumers write
// `using namespace CmnAiSteer;` after their includes.
//
// VectorLengthX87 (retail FUN_06347e60) is shared by common_obstacleavoidance.cpp and
// common_sysmgr_timertable.cpp and sits in an anonymous namespace.
//
// Port-only: none of these is an export of retail's Common.dll.

#pragma once

#include "common_ini.h"           // Vector
#include "common_csys.h"          // Matrix
#include "common_iface.h"         // IObjInspect
#include "common_systemmanager.h" // SystemManager
#include "bit_cast.h"  // BitCast

#include <cmath>
#include <cstring>

namespace CmnAiSteer
{
    // The fast-length idiom ObstacleAvoidance::Update inlines four times (e.g. 062de596):
    // the squared length LenSq stays on the x87 stack, only its float image feeds
    // the 0x5f3759df guess, and the one Newton step plus the final multiply run on the
    // unrounded value: ((1.5f - y*y*LenSq*0.5f) * y) * LenSq == ~sqrt(LenSq).
    inline double InlineFastLength(double lenSq)
    {
        float const lenSqImage = (float)lenSq;
        int bits = BitCast<int>(lenSqImage);
        bits = 0x5f3759df - (bits >> 1);
        float const guess = BitCast<float>(bits);
        double const refined = (1.5f - (double)guess * guess * lenSq * 0.5f) * guess;
        return refined * lenSq;
    }

    inline Vector Sub(Vector const& a, Vector const& b) { return Vector{ a.x - b.x, a.y - b.y, a.z - b.z }; }
    inline Vector Add(Vector const& a, Vector const& b) { return Vector{ a.x + b.x, a.y + b.y, a.z + b.z }; }
    inline Vector Scale(Vector const& a, float s) { return Vector{ a.x * s, a.y * s, a.z * s }; }
    inline float LenSq(Vector const& a) { return a.x * a.x + a.y * a.y + a.z * a.z; }

    // FUN_062c47a0 as retail computes it: (A.z*B.z + A.y*B.y) + A.x*B.x on the x87
    // stack, returned in ST0 unrounded.
    inline double DotZyx(Vector const& a, Vector const& b)
    {
        return ((double)a.z * b.z + (double)a.y * b.y) + (double)a.x * b.x;
    }

    // [-1, 1] clamp of an unrounded x87 cosine, the shape the heading-cone predicates
    // share; NaN survives both tests.
    inline double ClampCos11(double v)
    {
        if (v > 1.0f)
            return 1.0f;
        if (v < -1.0f)
            return -1.0f;
        return v;
    }

    // FaceIdea::Update / DodgeIdea::Update plumbing.
    void RefreshCachedIfacePosition(SystemManager* sys);
    Vector CachedIfacePosition(SystemManager* sys);
    Matrix const* IfaceOrientation(SystemManager* sys);

    // FUN_062e3730, cdecl (Out, Reference, RelDir, UpHint).
    void SteeringFrameFromRelativeDir(Matrix& out, Matrix const& reference, Vector const& relDir, Vector const& upHint);

    // The owner object PathfindManager's ctor and ObstacleAvoidance::AttachOwner query: the
    // watched object behind IBehaviorManager+0xF0 (Watchable - 8), 0 when nothing is
    // watched. Retail re-reads it before every call and dereferences it without a further
    // test.
    inline IObjRW* PathfindOwnerObject(IBehaviorManager const* owner)
    {
        return ObjRwFromWatchable(owner->m_WatchablePtr);
    }
}

namespace
{
    // FUN_06347e60 as retail leaves it in ST0: sqrt((x*x + y*y) + z*z), never rounded.
    double VectorLengthX87(Vector const& v)
    {
        return std::sqrt(((double)(v.x) * v.x + (double)(v.y) * v.y) +
                         (double)(v.z) * v.z);
    }
}
