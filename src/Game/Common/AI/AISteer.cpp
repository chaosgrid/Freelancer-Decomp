// AI steering frames: the orientation, perpendicular, random-spread and banked frames that turn
// a wanted direction into steering, and the angular throttle for a turn.
//
// Also the CmnAiSteer helpers that CFaceIdea::Update and CDodgeIdea::Update share
// (AISteerInternal.h). See AISteerInternal.h for the subsystem write-up.
//
// Retail: Common.dll.

#include "Common/AISteer.h"
#include "AISteerInternal.h"
#include "X86Math/X86Math.h"
#include "Common/Csys.h"
#include "Common/SystemManager.h"
#include "Math/X87Trig.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

using namespace CmnAiSteer;

// ----------------------------------------------------------------------------
// BuildOrientationBasis -- see AISteerInternal.h for the writeup.
// ----------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // Defined next to ComputeBankedSteeringFrame: the x87 dot and the normalize-or-zero
    // idiom.
    double BankDot(Vector const& a, Vector const& b);
    void BankNormalizeOrZero(Vector& v);

    // The dot-and-clamp the Reference-column fallback runs twice. Retail tests the unrounded
    // dot against 1.0f and the rounded one against -1.0f; a value above 1.0 unrounded
    // rounds to >= 1.0, so this is the clamp of the float image. NaN survives both tests.
    float ClampedFloatDot(Vector const& a, Vector const& b)
    {
        float const d = (float)BankDot(a, b);
        if (d > 1.0f)
            return 1.0f;
        if (d < -1.0f)
            return -1.0f;
        return d;
    }
} // namespace

// Retail: 0x062e1f40
void BuildOrientationBasis(Matrix& out, Matrix const& reference, Vector const& forward, Vector const* upHint)
{
    // The original builds the basis in a zero-filled local and copies it whole into out on
    // every path.
    Matrix result;

    Vector zRaw;
    zRaw = -forward;

    // Double 0.0001; leaves on less only (NaN goes on). The degenerate exit
    // copies the all-zero local.
    double const zRawSq = ((double)zRaw.y * zRaw.y + (double)zRaw.z * zRaw.z) + (double)zRaw.x * zRaw.x;
    if (zRawSq < 0.0001)
    {
        out = result;
        return;
    }

    Vector z = zRaw;
    BankNormalizeOrZero(z);

    // Retail computes and discards dot(Z, column 2 of Reference); both callees are pure.

    if (upHint != nullptr)
    {
        // d stays on the x87 stack, clamped in place; double 0.999. Not-less (and NaN)
        // goes to the fallback.
        double d = BankDot(*upHint, z);
        if (d > 1.0f)
            d = 1.0f;
        else if (d < -1.0f)
            d = -1.0f;
        if (std::fabs(d) < 0.999)
        {
            Vector right;
            VecCross3(&right, upHint, &z);
            BankNormalizeOrZero(right);
            // Not renormalised.
            Vector up;
            VecCross3(&up, &z, &right);

            // Columns [Right | Up | Z].
            result.e[0][0] = right.x; result.e[1][0] = right.y; result.e[2][0] = right.z;
            result.e[0][1] = up.x;    result.e[1][1] = up.y;    result.e[2][1] = up.z;
            result.e[0][2] = z.x;     result.e[1][2] = z.y;     result.e[2][2] = z.z;
            out = result;
            return;
        }
    }

    // Fallback: columns 0 / 1 of Reference and their clamped float dots with Z, D0 first.
    Vector right = MatrixColumn0(reference);
    Vector up = MatrixColumn1(reference);
    float const d0 = ClampedFloatDot(right, z);
    float const d1 = ClampedFloatDot(up, z);

    // The bound is (double)0.9999f; not-less (and NaN) takes the C0 arm.
    if (std::fabs((double)d1) < (double)0.9999f)
    {
        // Normalised with the inline idiom, not VecNormalize3.
        Vector zScaled;
        zScaled.x = d1 * z.x;
        zScaled.y = d1 * z.y;
        zScaled.z = d1 * z.z;
        up -= zScaled;
        BankNormalizeOrZero(up);
        Vector cross;
        VecCross3(&cross, &up, &z);
        VecNormalize3(&cross, &right);
        // Against reference's column 0; NaN keeps. Negate both, then recompute up.
        if (BankDot(right, MatrixColumn0(reference)) < 0.0)
        {
            right *= -1.0f;
            up *= -1.0f;
            VecCross3(&cross, &z, &right);
            VecNormalize3(&cross, &up);
        }
    }
    else
    {
        Vector zScaled;
        zScaled.x = d0 * z.x;
        zScaled.y = d0 * z.y;
        zScaled.z = d0 * z.z;
        right -= zScaled;
        Vector normalized;
        VecNormalize3(&right, &normalized);
        right = normalized;
        Vector cross;
        VecCross3(&cross, &z, &right);
        VecNormalize3(&cross, &up);
        // Against reference's column 1; negate both, no recompute.
        if (BankDot(up, MatrixColumn1(reference)) < 0.0)
        {
            right *= -1.0f;
            up *= -1.0f;
        }
    }

    // Columns [Right | Up | Z].
    result.e[0][0] = right.x; result.e[1][0] = right.y; result.e[2][0] = right.z;
    result.e[0][1] = up.x;    result.e[1][1] = up.y;    result.e[2][1] = up.z;
    result.e[0][2] = z.x;     result.e[1][2] = z.y;     result.e[2][2] = z.z;
    out = result;
}

// x87 terms are kept in double: every sum, square root, clamp and compare
// happens on the FPU stack; only the float stores round.
// Retail: 0x062e3460
bool BuildPerpendicularFrame(Vector const& direction, Matrix* outFrame, float dotThreshold, Vector const* reference)
{
    // Leaves on less only.
    double const lenSqDir = ((double)(direction.x) * direction.x +
                             (double)(direction.y) * direction.y) +
                            (double)(direction.z) * direction.z;
    if (lenSqDir < 1e-05)
        return false;

    // Normalized by the float-rounded length when the unrounded length is above 0.01f;
    // not-greater takes the zero arm.
    Vector negDir{ -direction.x, -direction.y, -direction.z };
    double const negDirLen = std::sqrt(((double)(negDir.x) * negDir.x +
                                        (double)(negDir.y) * negDir.y) +
                                       (double)(negDir.z) * negDir.z);
    if (negDirLen > (double)(0.01f))
        negDir /= (float)(negDirLen);
    else
        negDir = Vector{ 0.0f, 0.0f, 0.0f };

    // reference defaults to (0, 1, 0); the null outFrame test comes after the normalise.
    Vector const column2 = negDir;
    Vector ref{ 0.0f, 1.0f, 0.0f };
    if (reference != nullptr)
        ref = *reference;
    if (outFrame == nullptr)
        return false;

    // Rejects unless dotThreshold > |dot| (NaN rejects).
    double dot = ((double)(negDir.z) * ref.z + (double)(negDir.y) * ref.y) +
                 (double)(ref.x) * negDir.x;
    if (dot > 1.0)
        dot = 1.0;
    else if (dot < -1.0)
        dot = -1.0;
    if (!((double)(dotThreshold) > std::fabs(dot)))
        return false;

    // right = cross(reference, negDir), normalized above 0.01f, zeroed otherwise.
    Vector right;
    right.x = (float)((double)(negDir.z) * ref.y - (double)(negDir.y) * ref.z);
    right.y = (float)((double)(ref.z) * negDir.x - (double)(negDir.z) * ref.x);
    right.z = (float)((double)(negDir.y) * ref.x - (double)(ref.y) * negDir.x);
    double const rightLen = std::sqrt(((double)(right.z) * right.z +
                                       (double)(right.y) * right.y) +
                                      (double)(right.x) * right.x);
    if (rightLen > (double)(0.01f))
        right /= (float)(rightLen);
    else
        right = Vector{ 0.0f, 0.0f, 0.0f };

    // up = cross(negDir, right).
    Vector up;
    up.x = (float)((double)(right.z) * negDir.y - (double)(right.y) * negDir.z);
    up.y = (float)((double)(negDir.z) * right.x - (double)(right.z) * negDir.x);
    up.z = (float)((double)(right.y) * negDir.x - (double)(negDir.y) * right.x);

    // Column 0 = right, column 1 = up, column 2 = negDir (MatrixSetColumn2), in the
    // original's store order.
    outFrame->e[0][0] = right.x;
    outFrame->e[2][0] = right.z;
    outFrame->e[0][1] = up.x;
    outFrame->e[1][0] = right.y;
    outFrame->e[2][1] = up.z;
    outFrame->e[1][1] = up.y;
    MatrixSetColumn2(*outFrame, column2);
    return true;
}

// See AISteerInternal.h.
// Retail: 0x062e2630
Matrix* BuildRandomSpreadFrame(Matrix& out, Matrix const& reference,
                                          float spreadAngle, float bankAngle)
{
    // The scratch matrices start zeroed. Dead in practice for working -- it is always
    // overwritten by the frame copy below -- but kept as in the original.
    Matrix working;
    Matrix frame;
    Matrix result;
    for (int row = 0; row < 3; ++row)
    {
        for (int col = 0; col < 3; ++col)
        {
            working.e[row][col] = 0.0f;
            frame.e[row][col] = 0.0f;
            result.e[row][col] = 0.0f;
        }
    }

    // The math engine is created lazily with no null test.
    Quaternion quat0;
    Acquire3DMathEngine()->MatrixToQuaternion(quat0, reference);

    // The spread quaternion: w = cos(half), k = sin(half) / |randomAxis|, both rounded to
    // float; xyz = randomAxis * k, one float product each.
    Vector const randomAxis = RandomVector(1.0f);
    double const halfAngle = (double)(spreadAngle) * 0.5f;
    Quaternion quat1;
    quat1.w = X87CosF(halfAngle);
    double const axisLen = std::sqrt(((double)(randomAxis.y) * randomAxis.y +
                                      (double)(randomAxis.z) * randomAxis.z) +
                                     (double)(randomAxis.x) * randomAxis.x);
    float const axisScale = (float)(X87Sin(halfAngle) / axisLen);
    quat1.x = randomAxis.x * axisScale;
    quat1.y = randomAxis.y * axisScale;
    quat1.z = randomAxis.z * axisScale;

    Quaternion combined;
    Acquire3DMathEngine()->MulQuat(combined, quat0, quat1);

    Acquire3DMathEngine()->QuaternionToMatrix(frame, combined);

    // Unconditional copy before the branch. working is what BuildOrientationBasis receives as
    // its reference, because the original aims its output at frame's own storage.
    working = frame;

    // The gate is bankAngle itself (NaN takes the world-up arm).
    bool const useReferenceUp = bankAngle > 0.0f;

    // Both branches derive forward the same way: the negated column 2 of frame.
    Vector const forward{ -frame.e[0][2], -frame.e[1][2], -frame.e[2][2] };

    Vector upHint;
    if (useReferenceUp)
    {
        // reference's own column 1.
        upHint = Vector{ reference.e[0][1], reference.e[1][1], reference.e[2][1] };
    }
    else
    {
        upHint = Vector{ 0.0f, 1.0f, 0.0f };
    }

    // The returned basis is copied back over working. Both branches pass a real upHint
    // pointer; null is never passed here.
    BuildOrientationBasis(result, working, forward, &upHint);
    working = result;

    if (useReferenceUp)
    {
        // A random-signed roll of bankAngle applied to each row of working in its local X/Y
        // plane (column 2 untouched).
        //
        // Dead code, kept as in the original: the sign draw is
        // `if (rand() * (1/32768) < 0.0f) bankAngle = -bankAngle`. rand() is never negative,
        // so the roll is always positive. Kept literal rather than "fixed" to 0.5f, since
        // guessing the original's intent would change behaviour.
        double rollAngle = bankAngle;
        double const randFrac = (double)(std::rand()) * 3.0517578e-05f;
        if (randFrac < 0.0)
            rollAngle = -rollAngle;

        // cos is rounded to float, sin stays on the FPU.
        float const cosRoll = X87CosF(rollAngle);
        double const sinRoll = X87Sin(rollAngle);
        for (int row = 0; row < 3; ++row)
        {
            double const col0 = working.e[row][0];
            double const col1 = working.e[row][1];
            working.e[row][0] = (float)(sinRoll * col1 + col0 * cosRoll);
            working.e[row][1] = (float)(cosRoll * col1 - col0 * sinRoll);
        }
    }

    // Every call site consumes the returned &out.
    out = working;
    return &out;
}

// The by-value vector is copied to a local and passed to the lazily created math engine's
// TransformMatrix.
// Retail: 0x062e2c00
Vector TransformVectorByMatrix(Matrix const& m, Vector const& v)
{
    Vector const src = v;
    Vector result;
    Acquire3DMathEngine()->TransformMatrix(result,
                                           m,
                                           src);
    return result;
}

// Helpers local to this file.
namespace
{
    // The projection LimitAxisThrottleForTurn open-codes five times: VecNormalize3 of the
    // source and of the column, ClampedDot3 rounded to float, the source's length times
    // that, and the normalised column scaled by it. This is not VecCosineProject3, which
    // rounds differently.
    Vector LimitProjectOntoColumn(Vector const& source, Vector const& column)
    {
        Vector sourceDir;
        VecNormalize3(&source, &sourceDir);
        Vector columnDir;
        VecNormalize3(&column, &columnDir);
        float const cosine = (float)(ClampedDot3(sourceDir, columnDir));
        double const length = std::sqrt(((double)(source.x) * source.x +
                                         (double)(source.y) * source.y) +
                                        (double)(source.z) * source.z);
        float const scale = (float)(length * cosine);
        Vector projected;
        projected.x = columnDir.x * scale;
        projected.y = columnDir.y * scale;
        projected.z = columnDir.z * scale;
        return projected;
    }

    // LimitAxisThrottleForTurn's two angle blocks: the dot is stored as float;
    // the unrounded dot is tested against 1.0f, the stored float against -1.0f.
    float LimitClampedAcos(Vector const& a, Vector const& b)
    {
        double const dot = ((double)(a.z) * b.z + (double)(a.y) * b.y) +
                           (double)(a.x) * b.x;
        float clamped = (float)(dot);
        if (dot > 1.0)
            clamped = 1.0f;
        else if (clamped < -1.0f)
            clamped = -1.0f;
        return (float)(std::acos((double)(clamped)));
    }
} // namespace

// ---------------------------------------------------------------------------
// command is one Vector passed by value; the function returns &out.
//
// obj is an IObjInspect (the caller passes the idea's own bound object), not a
// SystemManager::ExternalIface; it reads GetAngularVelocity(), GetTransform() (only the
// rotation is copied), GetAxisThrottle, GetTimeToAccelerateAngularly,
// GetAngularDistanceTravelled and GetProjectedAxisThrottleXY.
//
// What it computes. command is decomposed into its three projections on
// the object's own orientation columns (p0/p1/p2). The column-0/column-1 pair
// -- the pitch/yaw plane -- is scaled by a ratio derived from how far the
// object still has to turn (the angle between its column 2 and the target
// frame's column 2) versus referenceAngle, then clamped down twice: once by the
// throttle the object can actually deliver in that plane, once by
// GetProjectedAxisThrottleXY. The column-2 part is scaled independently by
// a bank/roll factor derived from the column-1 angle. out = plane*ratio + p2*zFactor.
//
// Constants: 0.01 (double) and 0.01f, 0.001 (double) and 0.001f, 0.98 (double), 0.4f,
// 0.3926991f (pi/8), 2.5464792f (8/pi), 0.5f, 1.5707964 (pi/2, double), 1.0f, -1.0f, 0.0f.
// Retail: 0x062e2c70
Vector* LimitAxisThrottleForTurn(Vector& out, IObjInspect const* obj, Vector command,
                                            Matrix const* targetFrame, float turnAngle,
                                            float referenceAngle, bool bankBlend)
{
    if (obj == nullptr)
    {
        out = command;
        return &out;
    }

    // Only the 3x3 rotation is copied out, not the 12-dword Transform.
    Matrix const frame = obj->GetTransform().rotation;

    Vector const col0 = MatrixColumn0(frame);
    Vector const col1 = MatrixColumn1(frame);
    Vector const col2 = MatrixColumn2(frame);

    Vector p0 = LimitProjectOntoColumn(command, col0);
    Vector p1 = LimitProjectOntoColumn(command, col1);
    Vector p2 = LimitProjectOntoColumn(command, col2);

    // Angle between target column k and own column k (k = 2, then 1).
    float const angleZ = LimitClampedAcos(MatrixColumn2(*targetFrame), col2);
    float const angleY = LimitClampedAcos(MatrixColumn1(*targetFrame), col1);

    // The math engine is created lazily with no null test.
    Vector const angularVelocity = obj->GetAngularVelocity();
    Vector localAngularVelocity;
    Acquire3DMathEngine()->TransposeTransform(localAngularVelocity, frame, angularVelocity);

    // The unrounded value is tested; only less stores 0.
    double const angularSpeedXYD = std::sqrt((double)(localAngularVelocity.x) * localAngularVelocity.x +
                                             (double)(localAngularVelocity.y) * localAngularVelocity.y);
    float angularSpeedXY = (float)(angularSpeedXYD);
    if (angularSpeedXYD < (double)(0.01f))
        angularSpeedXY = 0.0f;

    float const angleForCall = (turnAngle < 0.0f) ? 0.0f : turnAngle;
    float const speedForTime = ((double)(angularSpeedXY) < 0.001) ? 0.0f : angularSpeedXY;
    float const timeToTurn = obj->GetTimeToAccelerateAngularly(0.0f, 0.0f, speedForTime, angleForCall);

    // Less-or-equal gives 0; greater and unordered call GetAngularDistanceTravelled.
    double reach;
    if (timeToTurn < 0.0f || timeToTurn == 0.0f)
    {
        reach = 0.0;
    }
    else
    {
        float const speedForDistance = ((double)(angularSpeedXY) < 0.001) ? 0.0f : angularSpeedXY;
        reach = obj->GetAngularDistanceTravelled(0.0f, 0.0f, speedForDistance, timeToTurn);
    }

    double gate = reach * 0.98;
    if (gate < (double)(0.001f))
        gate = (double)(0.001f);

    float planeLimit = 1.0f;
    if ((double)(angleZ) < gate)
    {
        if (turnAngle == 0.0f)
            planeLimit = 0.0f;
        else
            planeLimit = obj->GetProjectedAxisThrottleXY(turnAngle);
    }

    float ratio = 1.0f;
    if (angleZ < referenceAngle)
        ratio = (float)((double)(angleZ) / referenceAngle);

    Vector axisThrottle{ 0.0f, 0.0f, 0.0f };
    obj->GetAxisThrottle(axisThrottle);

    Vector const q0 = LimitProjectOntoColumn(axisThrottle, col0);
    Vector const q1 = LimitProjectOntoColumn(axisThrottle, col1);

    // Float adds.
    Vector commandPlane;
    commandPlane.x = p0.x + p1.x;
    commandPlane.y = p0.y + p1.y;
    commandPlane.z = p0.z + p1.z;
    Vector throttlePlane;
    throttlePlane.x = q0.x + q1.x;
    throttlePlane.y = q0.y + q1.y;
    throttlePlane.z = q0.z + q1.z;

    // The two lengths sum in different orders.
    double const throttlePlaneLen = std::sqrt(((double)(throttlePlane.x) * throttlePlane.x +
                                               (double)(throttlePlane.y) * throttlePlane.y) +
                                              (double)(throttlePlane.z) * throttlePlane.z);
    double const commandPlaneLen = std::sqrt(((double)(commandPlane.z) * commandPlane.z +
                                              (double)(commandPlane.y) * commandPlane.y) +
                                             (double)(commandPlane.x) * commandPlane.x);
    if (commandPlaneLen + 0.4f > throttlePlaneLen)
    {
        double const limit = throttlePlaneLen + 0.4f;
        if ((double)(ratio) > limit)
            ratio = (float)(limit);
    }

    if (ratio > planeLimit)
        ratio = planeLimit;

    // p2 is re-normalised (VecNormalize3) when its squared length exceeds 0.01. A NaN
    // angleY takes 1.0f.
    float zFactor = 1.0f;
    if (bankBlend)
    {
        double const p2LenSq = ((double)(p2.x) * p2.x + (double)(p2.y) * p2.y) +
                               (double)(p2.z) * p2.z;
        if (p2LenSq > 0.01)
        {
            Vector normalized;
            VecNormalize3(&p2, &normalized);
            p2 = normalized;
        }

        if (angleY < 0.39269909f)
        {
            double const t = (double)(angleY) * 2.54647923f;
            zFactor = (float)(t * t * 0.5f);
        }
        else
        {
            zFactor = 0.5f;
            if (!((double)(angleY) < 1.5707963705062866))
                zFactor = 1.0f;
        }
    }

    // Each step a float op; the original also builds a dead zero vector here.
    Vector bankPart;
    bankPart.x = p2.x * zFactor;
    bankPart.y = p2.y * zFactor;
    bankPart.z = p2.z * zFactor;
    Vector plane;
    plane.x = p0.x + p1.x;
    plane.y = p0.y + p1.y;
    plane.z = p0.z + p1.z;
    Vector planePart;
    planePart.x = plane.x * ratio;
    planePart.y = plane.y * ratio;
    planePart.z = plane.z * ratio;
    out.x = planePart.x + bankPart.x;
    out.y = planePart.y + bankPart.y;
    out.z = planePart.z + bankPart.z;
    return &out;
}

// Helpers local to this file.
namespace
{
    // The result is returned unrounded.
    // Retail: 0x062c47a0
    double BankDot(Vector const& a, Vector const& b)
    {
        return ((double)(a.z) * b.z + (double)(a.y) * b.y) +
               (double)(a.x) * b.x;
    }

    // The normalize-or-zero idiom ComputeBankedSteeringFrame inlines six times: a length
    // greater than 0.01f divides by the float-rounded length, not-greater (and unordered)
    // zeroes.
    void BankNormalizeOrZero(Vector& v)
    {
        double const length = std::sqrt(((double)(v.x) * v.x + (double)(v.y) * v.y) +
                                        (double)(v.z) * v.z);
        if (length > (double)(0.01f))
            v /= (float)(length);
        else
            v = Vector{ 0.0f, 0.0f, 0.0f };
    }
} // namespace

// Every x87 sum, product, FSQRT / FCOS / FSIN and compare is kept in double;
// a value is rounded to float only where retail stores a float.
// Retail: 0x062e37e0
bool ComputeBankedSteeringFrame(AITarget* elem, Vector const& targetDir, Matrix& workingFrame, Vector& bankVector, unsigned char mode)
{
    // AITarget::GetFlags inlined; OBJ_FIGHTER | OBJ_FREIGHTER required.
    if ((elem->GetFlags() & (OBJ_FIGHTER | OBJ_FREIGHTER)) == 0)
        return false;

    bool steered = false;

    Vector const frameForward = MatrixColumn2(workingFrame);
    Vector const ifaceForward = MatrixColumn2(elem->Iface->GetTransform().rotation);

    // mode != 0: against 0.98f; greater, equal or unordered returns false, else
    // bankVector is taken into the iface's local frame (TransposeTransform).
    Vector bankLocal;
    if (mode != 0)
    {
        double const aligned = ((double)(frameForward.x) * ifaceForward.x +
                                (double)(frameForward.z) * ifaceForward.z) +
                               (double)(frameForward.y) * ifaceForward.y;
        if (!(aligned < (double)(0.98f)))
            return false;
        Transform const& xform = elem->Iface->GetTransform();
        Vector local;
        Acquire3DMathEngine()->TransposeTransform(local, xform.rotation, bankVector);
        bankLocal = local;
    }
    else
    {
        bankLocal = bankVector;
    }

    Matrix newFrame = workingFrame;

    // Retail re-reads the iface transform for every column it uses.
    Vector const ifaceForward2 = MatrixColumn2(elem->Iface->GetTransform().rotation);
    float const absTargetAlign = (float)(std::fabs(
        ((double)(ifaceForward2.x) * targetDir.x + (double)(ifaceForward2.z) * targetDir.z) +
        (double)(ifaceForward2.y) * targetDir.y));
    Vector const ifaceUp = MatrixColumn1(elem->Iface->GetTransform().rotation);

    // Against 0.999f; greater goes to the tail. An up-dot that is not less than 0
    // (including unordered) steers; less asks IsPlayer.
    bool steer = false;
    if (!(absTargetAlign > 0.999f))
    {
        double const upDot = ((double)(ifaceUp.x) * targetDir.x + (double)(ifaceUp.z) * targetDir.z) +
                             (double)(ifaceUp.y) * targetDir.y;
        steer = !(upDot < 0.0) || elem->Iface->IsPlayer();
    }

    if (steer)
    {
        // rollDirSign is seeded with bankLocal.y; it survives into the blend when the angle
        // test below sets the sign flag.
        steered = true;
        float rollDirSign = bankLocal.y;
        float rollScale = 0.0f;

        // Threshold 0.707f; the negation is exact.
        Vector const ifaceForward3 = MatrixColumn2(elem->Iface->GetTransform().rotation);
        Vector const negForward3{ -ifaceForward3.x, -ifaceForward3.y, -ifaceForward3.z };
        Matrix perpFrame;
        if (BuildPerpendicularFrame(negForward3, &perpFrame, 0.707f, &targetDir))
        {
            Vector const perpRight = MatrixColumn0(perpFrame);
            Transform const& xform = elem->Iface->GetTransform();
            Vector localRight;
            Acquire3DMathEngine()->TransposeTransform(localRight, xform.rotation, perpRight);

            Vector rollAxis{ -bankLocal.y, bankLocal.x, 0.0f };
            BankNormalizeOrZero(rollAxis);

            // Clamped on the FPU, unrounded.
            double dot = BankDot(localRight, rollAxis);
            if (dot > 1.0)
                dot = 1.0;
            else if (dot < -1.0)
                dot = -1.0;

            // The unrounded value is tested against -1.0, then the stored float against 1.0.
            double const bankLength = std::sqrt(((double)(bankLocal.z) * bankLocal.z +
                                                 (double)(bankLocal.x) * bankLocal.x) +
                                                (double)(bankLocal.y) * bankLocal.y);
            double const scaled = -dot * bankLength;
            rollScale = (float)(scaled);
            if (scaled < -1.0)
                rollScale = -1.0f;
            if ((double)(rollScale) > 1.0)
                rollScale = 1.0f;
        }

        // When |rollScale| > 0.01f: |GetThrottle| floored to 0.4f, times GetMaxBankAngle and
        // |rollScale| on the FPU.
        bool rollSignSet = false;
        float bankAngle = 0.0f;
        double const absRollScale = std::fabs((double)(rollScale));
        if (absRollScale > (double)(0.01f))
        {
            bankAngle = 0.0f;
            elem->Iface->GetThrottle(bankAngle);
            bankAngle = std::fabs(bankAngle);
            if (bankAngle < 0.4f)
                bankAngle = 0.4f;
            double const maxBank = elem->Iface->GetMaxBankAngle();
            bankAngle = (float)(maxBank * bankAngle * absRollScale);
            if (rollScale < 0.0f)
                bankAngle = -bankAngle;
        }

        float const cosAbsBank = X87CosF(std::fabs((double)(bankAngle)));

        // Against (double)0.9999f.
        Vector const ifaceForward4 = MatrixColumn2(elem->Iface->GetTransform().rotation);
        double const absForwardDot = std::fabs(
            ((double)(ifaceForward4.z) * targetDir.z + (double)(ifaceForward4.y) * targetDir.y) +
            (double)(ifaceForward4.x) * targetDir.x);
        if (absForwardDot < (double)(0.9999f) && absRollScale > (double)(0.01f))
        {
            // Right = cross(F, T).
            Vector const f5 = MatrixColumn2(elem->Iface->GetTransform().rotation);
            Vector right;
            right.x = (float)((double)(f5.z) * targetDir.y - (double)(f5.y) * targetDir.z);
            right.y = (float)((double)(f5.x) * targetDir.z - (double)(f5.z) * targetDir.x);
            right.z = (float)((double)(f5.y) * targetDir.x - (double)(f5.x) * targetDir.y);

            BankNormalizeOrZero(right);

            // The original normalizes right a second time into a separate local.
            Vector const ifaceRight = MatrixColumn0(elem->Iface->GetTransform().rotation);
            Vector rightAgain = right;
            BankNormalizeOrZero(rightAgain);

            // Unrounded dot tested against 1.0f, the stored float against -1.0f.
            double const angleDot = BankDot(rightAgain, ifaceRight);
            float angleCos = (float)(angleDot);
            if (angleDot > 1.0)
                angleCos = 1.0f;
            else if (angleCos < -1.0f)
                angleCos = -1.0f;

            newFrame.e[0][0] = right.x;
            newFrame.e[1][0] = right.y;
            newFrame.e[2][0] = right.z;

            // Up = cross(Right, F).
            Vector const f6 = MatrixColumn2(elem->Iface->GetTransform().rotation);
            Vector up;
            up.x = (float)((double)(right.z) * f6.y - (double)(right.y) * f6.z);
            up.y = (float)((double)(right.x) * f6.z - (double)(right.z) * f6.x);
            up.z = (float)((double)(right.y) * f6.x - (double)(right.x) * f6.y);
            BankNormalizeOrZero(up);

            newFrame.e[0][1] = up.x;
            newFrame.e[1][1] = up.y;
            newFrame.e[2][1] = up.z;
            Vector const f7 = MatrixColumn2(elem->Iface->GetTransform().rotation);
            newFrame.e[0][2] = f7.x;
            newFrame.e[1][2] = f7.y;
            newFrame.e[2][2] = f7.z;

            // cos / sin of bankAngle stay on the FPU; old1 is read before column 1 is stored.
            double const cosBank = X87Cos((double)(bankAngle));
            double const sinBank = X87Sin((double)(bankAngle));
            for (int row = 0; row < 3; ++row)
            {
                double const old0 = newFrame.e[row][0];
                double const old1 = newFrame.e[row][1];
                newFrame.e[row][0] = (float)(old0 * cosBank + sinBank * old1);
                newFrame.e[row][1] = (float)(cosBank * old1 - old0 * sinBank);
            }

            // Clamped as angleCos above.
            Vector const ifaceRight2 = MatrixColumn0(elem->Iface->GetTransform().rotation);
            Vector const newRight = MatrixColumn0(newFrame);
            double const rotDot = BankDot(newRight, ifaceRight2);
            float rotCos = (float)(rotDot);
            if (rotDot > 1.0)
                rotCos = 1.0f;
            else if (rotCos < -1.0f)
                rotCos = -1.0f;
            float const rotatedAngle = (float)(std::acos((double)(rotCos)));

            // Not-less (including unordered) goes straight to the angle test.
            float signProbe = 0.0f;
            bool angleTest = true;
            Vector const ifaceUp2 = MatrixColumn1(elem->Iface->GetTransform().rotation);
            double const absUpDot = std::fabs(
                ((double)(ifaceUp2.z) * targetDir.z + (double)(ifaceUp2.y) * targetDir.y) +
                (double)(ifaceUp2.x) * targetDir.x);
            if (absUpDot < (double)(0.9999f))
            {
                Vector const u3 = MatrixColumn1(elem->Iface->GetTransform().rotation);
                Vector upCross;
                upCross.x = (float)((double)(u3.y) * targetDir.z - (double)(u3.z) * targetDir.y);
                upCross.y = (float)((double)(u3.z) * targetDir.x - (double)(u3.x) * targetDir.z);
                upCross.z = (float)((double)(u3.x) * targetDir.y - (double)(u3.y) * targetDir.x);

                Vector const f8 = MatrixColumn2(elem->Iface->GetTransform().rotation);
                double const signDot = ((double)(f8.z) * upCross.z + (double)(f8.y) * upCross.y) +
                                       (double)(f8.x) * upCross.x;
                signProbe = (float)(signDot);

                // The positive test uses the unrounded signDot, the negative test the stored
                // signProbe. Anything else falls to the angle test.
                if (signDot > 0.0 && rollScale > 0.0f)
                {
                    rollSignSet = true;
                    rollDirSign = 1.0f;
                    angleTest = false;
                }
                else if (signProbe < 0.0f && rollScale < 0.0f)
                {
                    rollSignSet = true;
                    rollDirSign = -1.0f;
                    angleTest = false;
                }
            }

            if (angleTest)
            {
                // Greater sets the flag and keeps the seeded rollDirSign; otherwise the flag
                // stays clear.
                if (angleCos > cosAbsBank)
                {
                    rollSignSet = true;
                }
                else
                {
                    rollDirSign = -1.0f;
                    if (!(signProbe > 0.0f))
                        rollDirSign = 1.0f;
                }
            }

            // The 3-argument GetAngularDistanceTravelled; 0.3141592741012573 is a double.
            float const angularSpeed = elem->Iface->GetAngularSpeedZ(1.0f);
            double const denom =
                (double)(elem->Iface->GetAngularDistanceTravelled(0.0f, angularSpeed, 1000.0f)) +
                0.3141592741012573;

            // Unordered gives 1.0.
            double blend;
            if (!((double)(rotatedAngle) < denom))
            {
                blend = 1.0;
            }
            else
            {
                blend = (double)(rotatedAngle) / denom;
                blend = blend * blend;
                if (blend < (double)(0.005f))
                    blend = 0.0;
            }
            double const signedValue = blend * rollDirSign;
            bankLocal.z = rollSignSet ? (float)(signedValue) : (float)(-signedValue);
        }
        else
        {
            // BuildPerpendicularFrame's result is ignored.
            Vector const ifaceRightF = MatrixColumn0(elem->Iface->GetTransform().rotation);
            bankLocal.z = (float)(-BankDot(ifaceRightF, targetDir));
            Vector const ifaceForwardF = MatrixColumn2(elem->Iface->GetTransform().rotation);
            Vector const negForwardF{ -ifaceForwardF.x, -ifaceForwardF.y, -ifaceForwardF.z };
            BuildPerpendicularFrame(negForwardF, &newFrame, 0.707f, &targetDir);
        }
    }

    // workingFrame is still the caller's, unmodified, at this point.
    Vector const tailForward = MatrixColumn2(workingFrame);
    Vector const negTailForward{ -tailForward.x, -tailForward.y, -tailForward.z };
    Transform const& tailXform = elem->Iface->GetTransform();
    Vector const tailUp = MatrixColumn1(newFrame);
    Matrix finalFrame;
    BuildOrientationBasis(finalFrame, tailXform.rotation, negTailForward, &tailUp);
    workingFrame = finalFrame;

    bankVector = TransformVectorByMatrix(elem->Iface->GetTransform().rotation, bankLocal);

    return steered;
}

namespace CmnAiSteer
{
    // The own ship's position cache: the original inlines AITarget::RefreshPos on
    // SelfTarget.
    Vector CachedIfacePosition(SystemManager* sys)
    {
        sys->SelfTarget.RefreshPos();
        return sys->SelfTarget.CachedPos;
    }

    // The rotation of SelfTarget.Iface's GetTransform(). No null test, as in the original.
    Matrix const* IfaceOrientation(SystemManager* sys)
    {
        return &sys->SelfTarget.Iface->GetTransform().rotation;
    }

    // The same argument order as BuildOrientationBasis. The original returns out; the three
    // call sites only use it to copy out, so the port returns nothing.
    // Retail: 0x062e3730
    void SteeringFrameFromRelativeDir(Matrix& out, Matrix const& reference, Vector const& relDir, Vector const& upHint)
    {
        Vector hint = upHint;
        Matrix frame;
        Matrix basis;
        if (BuildPerpendicularFrame(relDir, &frame, 0.999f, &hint))
        {
            // Column 1 of frame becomes the up hint.
            hint.x = frame.e[0][1];
            hint.y = frame.e[1][1];
            hint.z = frame.e[2][1];
            BuildOrientationBasis(basis, reference, relDir, &hint);
        }
        else
        {
            BuildOrientationBasis(basis, reference, relDir, nullptr);
        }
        out = basis;
    }
}

// See AISteer.h for the steps.
// Retail: 0x062e28f0
Vector TurnHelper::GetAngularThrottle(Matrix const& a, Matrix const& b, float* outAngle)
{
    // Transpose via the Matrix 9-float constructor.
    Matrix const transposedA(a.e[0][0], a.e[1][0], a.e[2][0],
                              a.e[0][1], a.e[1][1], a.e[2][1],
                              a.e[0][2], a.e[1][2], a.e[2][2]);

    // The math engine is created lazily with no null test.
    Matrix relativeMat;
    Acquire3DMathEngine()->MulMatrix(relativeMat, b, transposedA);

    Quaternion quat;
    Acquire3DMathEngine()->MatrixToQuaternion(quat, relativeMat);

    // Retail tests -1 first, then 1.
    float clampedW = quat.w;
    if (quat.w < -1.0f)
        clampedW = -1.0f;
    else if (quat.w > 1.0f)
        clampedW = 1.0f;
    float angle2 = (float)(std::acos((double)(clampedW)) * 2.0);

    // asin z is stored rounded but its unrounded value feeds the length.
    Vector axis;
    axis.x = (float)(std::asin((double)(quat.x)));
    axis.y = (float)(std::asin((double)(quat.y)));
    double const asinZ = std::asin((double)(quat.z));
    axis.z = (float)(asinZ);
    double const axisLenSq = (asinZ * axis.z + (double)(axis.x) * axis.x) +
                             (double)(axis.y) * axis.y;
    if (axisLenSq > (double)(9.99999975e-06f))
    {
        double const inv = 1.0 / std::sqrt(axisLenSq);
        axis.x = (float)(axis.x * inv);
        axis.y = (float)(axis.y * inv);
        axis.z = (float)(inv * axis.z);
    }

    Vector localAxis;
    Acquire3DMathEngine()->TransposeTransform(localAxis, a, axis);

    // Scale x/y so the larger of the two is 1.
    Vector scaled = localAxis;
    double const absX = std::fabs((double)(localAxis.x));
    double const absY = std::fabs((double)(localAxis.y));
    double const maxXY = (absX > absY) ? absX : absY;
    if (maxXY > 0.001)
    {
        double const invMax = 1.0 / maxXY;
        scaled.x = (float)(localAxis.x * invMax);
        scaled.y = (float)(invMax * localAxis.y);
    }

    // |z| above 0.1 snaps z to +/-1.
    if (std::fabs((double)(localAxis.z)) > 0.1)
    {
        scaled.z = 1.0f;
        if (!((double)(localAxis.z) > 0.0))
            scaled.z = -1.0f;
    }

    Vector worldThrottle;
    Acquire3DMathEngine()->TransformMatrix(worldThrottle, a, scaled);

    float const pi = 3.14159274f;
    float const twoPi = 6.28318548f;
    if (angle2 > pi)
    {
        worldThrottle.x = -worldThrottle.x;
        worldThrottle.y = -worldThrottle.y;
        worldThrottle.z = -worldThrottle.z;
        angle2 = twoPi - angle2;
    }
    else if (angle2 < -pi)
    {
        worldThrottle.x = -worldThrottle.x;
        worldThrottle.y = -worldThrottle.y;
        worldThrottle.z = -worldThrottle.z;
        angle2 = angle2 + twoPi;
    }

    // Optional angle out-param.
    if (outAngle != nullptr)
        *outAngle = angle2;

    return worldThrottle;
}
