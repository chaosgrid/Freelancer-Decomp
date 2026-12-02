// The death camera: shake, then drift, after the player's ship is destroyed.
//
// Built inline by the controller ctor; the class is declared in space_camera_death.h.
//
// Retail: freelancer.exe, the death camera built by the in-flight controller.

#include "Space/Cameras/space_camera_death.h"

#include "Common/IObjInspectImpl.h"   // IObjInspect -- the watched object's thiscall getters

#include <math.h>
#include <stdlib.h>
#include <string.h>

// Built inline by the controller ctor (0x00549371), slots LAB_00549470 (0x58), LAB_00549450
// (0x60) and LAB_00549620 (0x6c).

namespace
{
    // The four literals the controller writes after the base ctor.
    const float DEATH_DRIFT_SPEED = 1.0f;        // 0x3f800000
    const float DEATH_SHAKE_DURATION = 1.5f;     // 0x3fc00000
    const float DEATH_DRIFT_DAMPING = 0.85f;     // 0x3f59999a
    const float DEATH_MAX_DRIFT_SPEED = 100.0f;   // 0x42c80000

    // The attach slot's override for a live ship: half the speed cap, and the same damping the
    // controller already wrote -- retail rewrites it anyway.
    const float DEATH_SHIP_MAX_DRIFT_SPEED = 50.0f;   // 0x42480000

    // The no-object drift direction: straight along -X.
    const float DEATH_FALLBACK_DIRECTION_X = -1.0f;  // 0xbf800000

    // The shake lives inside a two-second window (.rdata 0x005d55b4).
    const float SHAKE_WINDOW_SECONDS = 2.0f;

    // .rdata 0x005c75e0.
    const float SHAKE_TIME_SCALE = 0.5f;

    // .rdata 0x005d4c88, a DOUBLE. The amplitude is quadratic in the time left.
    const double SHAKE_AMPLITUDE_SCALE = 0.03;

    // .rdata 0x005caeec = 1/32768, one over RAND_MAX+1. Retail scales rand() by this, not by
    // 1/RAND_MAX; on this CRT they differ by one.
    const float RAND_TO_UNIT = 3.0517578125e-05f;

    // The CEqObj type mask the attach slot tests. Both bits must be set.
    const unsigned EQ_OBJ_SHIP_TYPE_MASK = CObject::CLASS_SHIP;

    const int WATCHABLE_OFFSET = 8;

    // An angle uniformly in [-Amplitude, +Amplitude], spelled `frac * (hi - lo) + lo` with
    // lo = -hi held as a float. The angle itself is never stored: it stays on the x87 stack for
    // FCOS / FSIN.
    double RandomShakeAngle(float amplitude)
    {
        const float low = -amplitude;
        const double fraction = (double)rand() * (double)RAND_TO_UNIT;
        return fraction * ((double)amplitude - (double)low) +
               (double)low;
    }

    // The two shake loops: the same three-iteration rotation over a different pair of rows. The
    // cosine is rounded to a float temporary; the sine stays double on the x87 stack.
    //
    // Rows 0 and 2 -- a rotation about Y: row0 = sin*B + A*cos, row2 = cos*B - A*sin.
    void RotateRowsAboutY(Matrix& m, float cosine, double sine)
    {
        for (int i = 0; i < 3; ++i)
        {
            const float a = m.e[0][i];
            const float b = m.e[2][i];
            m.e[0][i] = (float)(sine * (double)b +
                                           (double)a * (double)cosine);
            m.e[2][i] = (float)((double)cosine * (double)b -
                                           (double)a * sine);
        }
    }

    // Rows 0 and 1 -- a rotation about Z, signs mirrored from the loop above:
    // row0 = cos*A - sin*B, row1 = cos*B + A*sin.
    void RotateRowsAboutZ(Matrix& m, float cosine, double sine)
    {
        for (int i = 0; i < 3; ++i)
        {
            const float a = m.e[0][i];
            const float b = m.e[1][i];
            m.e[0][i] = (float)((double)cosine * (double)a -
                                           sine * (double)b);
            m.e[1][i] = (float)((double)cosine * (double)b +
                                           (double)a * sine);
        }
    }

    // Vtable PTR_LAB_005e061c: the GameCamera table with the three death slots swapped in.
    // Slot 0x54 stays GameCamera's own name (LAB_0051b3b0).
}

void DeathCameraConstruct(CDeathCamera* cam)
{
    // Inlined into the controller ctor on retail ESI + 0x60c (0x00549364): no null test in retail.
    cam->CGameCamera::Construct();

    // Four floats and nothing else; the header says what stays uninitialised.
    cam->m_DriftSpeed = DEATH_DRIFT_SPEED;
    cam->m_ShakeDuration = DEATH_SHAKE_DURATION;
    cam->m_DriftDamping = DEATH_DRIFT_DAMPING;
    cam->m_MaxDriftSpeed = DEATH_MAX_DRIFT_SPEED;

    // Retail then sets the vptr to PTR_LAB_005e061c.
}

void CDeathCamera::Attach(IObjRW* object)
{
    // No null test on `this` in retail.
    CWatchable const* const target =
        (object != nullptr) ? static_cast<CWatchable const*>(object) : nullptr;

    if (target != this->m_Watched.Target())
        this->m_Watched.Set(target);

    // With nothing watched, everything is zeroed and the drift points along -X. Retail tests the
    // stored pointer AND the pointer minus eight (inlined Watchable::get()).
    unsigned char* const watched =
        const_cast<unsigned char*>(
            reinterpret_cast<const unsigned char*>(this->m_Watched.Target()));
    if (watched == nullptr || (watched - WATCHABLE_OFFSET) == nullptr)
    {
        m_BasePosition = {0.0f, 0.0f, 0.0f};
        m_DriftDirection = {DEATH_FALLBACK_DIRECTION_X, 0.0f, 0.0f};
        return;
    }

    IObjRW* const watchee = reinterpret_cast<IObjRW*>(watched - WATCHABLE_OFFSET);

    // A live SHIP gets a lower speed cap: the IObjRW's CObject, its class
    // masked with 0x503, and a non-null CShip::AtmosphereSolar (read before the class test).
    // Any link missing leaves the controller's 100.0f.
    CShip const* const eqObj =
        static_cast<CShip const*>(static_cast<IObjInspectImpl*>(watchee)->m_Object);
    if (eqObj != nullptr)
    {
        const unsigned typeWord = (unsigned)eqObj->m_ObjectClass;
        CSolar const* const atmosphereSolar = eqObj->GetAtmosphereSolar();
        if ((typeWord & EQ_OBJ_SHIP_TYPE_MASK) == EQ_OBJ_SHIP_TYPE_MASK && atmosphereSolar != nullptr)
        {
            m_MaxDriftSpeed = DEATH_SHIP_MAX_DRIFT_SPEED;
            m_DriftDamping = DEATH_DRIFT_DAMPING;
        }
    }

    IObjInspect* const inspect = watchee;
    const Vector& world = inspect->GetPosition();
    m_BasePosition = world;

    const Vector velocity = inspect->GetVelocity();
    m_DriftDirection = velocity;

    // The drift is CLAMPED, not normalised: a slow wreck drifts slowly, a fast one is capped.
    // The length stays double; only strictly above the cap is clamped (equal/unordered are not).
    const double x = m_DriftDirection.x;
    const double y = m_DriftDirection.y;
    const double z = m_DriftDirection.z;
    const double length = sqrt((x * x + y * y) + z * z);
    if (!(length > (double)m_MaxDriftSpeed))
        return;

    // inv*y and inv*z are rounded through float temporaries; inv*x is not.
    const double inv = 1.0 / length;
    const double cap = m_MaxDriftSpeed;
    const float invY = (float)(inv * y);
    const float invZ = (float)(inv * z);
    m_DriftDirection.x = (float)(inv * x * cap);
    m_DriftDirection.y = (float)((double)invY * cap);
    m_DriftDirection.z = (float)((double)invZ * cap);
}

bool CDeathCamera::IsFinished()
{
    // No null test on `this`. Exact equality with 0.0 only (NaN is false).
    return m_ShakeTimer == 0.0f;
}

void CDeathCamera::Update(float deltaSeconds)
{
    // No null test on `this`. Retail asks its own slot 0x60 first; a finished camera does
    // nothing, not even copy its orientation out.
    if (CDeathCamera::IsFinished())
        return;

    // The timer runs down and is clamped at zero, which keeps the equality test above
    // reachable. The UNROUNDED difference is what is compared with zero.
    if (m_ShakeTimer > 0.0f)
    {
        const double left = (double)m_ShakeTimer - (double)deltaSeconds;
        m_ShakeTimer = (float)left;
        if (left < 0.0)
            m_ShakeTimer = 0.0f;
    }

    // Elapsed death time, kept double. The shake only happens while it is strictly below 2s.
    const double elapsed =
        (double)m_ShakeDuration - (double)m_ShakeTimer;
    if (elapsed < (double)SHAKE_WINDOW_SECONDS)
    {
        // Amplitude falls off with the SQUARE of the time left in the window; rounded to float
        // only at the end.
        const double scaled = ((double)SHAKE_WINDOW_SECONDS - elapsed) *
                              (double)SHAKE_TIME_SCALE;
        const float amplitude = (float)(scaled * scaled * SHAKE_AMPLITUDE_SCALE);

        // Two rand() draws in this order: the second happens after the first rotation is applied.
        const double angleY = RandomShakeAngle(amplitude);
        RotateRowsAboutY(m_ShakeOrientation, (float)cos(angleY), sin(angleY));

        const double angleZ = RandomShakeAngle(amplitude);
        RotateRowsAboutZ(m_ShakeOrientation, (float)cos(angleZ), sin(angleZ));
    }

    CSpaceCamera* const base = this;

    base->m_World = m_ShakeOrientation;

    // The drift decays; the UNROUNDED result is compared with zero.
    const double speed = (double)m_DriftSpeed -
                         (double)deltaSeconds * (double)m_DriftDamping;
    m_DriftSpeed = (float)speed;
    base->m_ViewDirty = 1;
    if (speed < 0.0)
        m_DriftSpeed = 0.0f;

    // One step along the drift direction with the speed AFTER the decay (reloaded from memory).
    // step*dir.y and step*dir.z are rounded through float temporaries, step*dir.x is not. The
    // accumulator -- not the base position -- becomes the world position.
    const double step = (double)deltaSeconds * (double)m_DriftSpeed;
    const float stepY = (float)(step * (double)m_DriftDirection.y);
    const float stepZ = (float)(step * (double)m_DriftDirection.z);
    m_DriftPosition.x = (float)(step * (double)m_DriftDirection.x +
                                               (double)m_DriftPosition.x);
    m_DriftPosition.y = (float)((double)stepY +
                                               (double)m_DriftPosition.y);
    m_DriftPosition.z = (float)((double)stepZ +
                                               (double)m_DriftPosition.z);

    base->m_WorldPos = m_DriftPosition;
    base->m_ViewDirty = 1;
}
