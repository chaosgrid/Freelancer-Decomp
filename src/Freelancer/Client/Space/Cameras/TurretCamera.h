// The turret camera: the object at retail in-flight-controller + 0x3c8, vtable .rdata
// 0x005dbcc4, ctor 0x0051a210, retail size 0x138 (the gap to the rear-view camera at retail
// + 0x500); the port's is 0x134.
//
// The ini loader reads four keys and nothing else. Its secondary input vptr is 0x005dbcb8, whose
// single method is 0x0051ac20, its own unlike the rear-view camera which reuses HUDCamera's.
//
// Retail: freelancer.exe, Client\space\Cockpit.cpp (the turret camera).

#pragma once

#include "GameCam.h"

#include <stddef.h>

// Its own vtable slots are 0x54 (the name), 0x58 (0x0051a6a0, the attach), 0x64 (0x0051a640) and
// 0x6c (0x0051a730); the rest it shares with the other cockpit cameras.
struct CTurretCamera : CHUDCamera
{
    char const* GetName() override;
    void Attach(IObjRW* object) override;
    bool Activate(int const* viewRect4) override;
    void Deactivate() override;
    void Update(float deltaSeconds) override;
    void DrawScene(unsigned layerFlags, unsigned param2) override;
    bool OnEvent(unsigned msgID) override;


    Vector m_Tether;               // +0xfc (retail +0x100)  [TurretCamera] tether, default (0, 5, 25)
    float m_Yaw;              // +0x108 (retail +0x10c)  zeroed by the ctor; the current yaw FUN_0051a7d0 turns by
    float m_TargetYaw;              // +0x10c (retail +0x110)  zeroed; the yaw it eases towards (wrapped by 2*pi)
    float m_Pitch;              // +0x110 (retail +0x114)  zeroed; the current pitch
    float m_TargetPitch;              // +0x114 (retail +0x118)  zeroed; the pitch it eases towards (+/- pi/3)
    float m_YawKeyRate;              // +0x118 (retail +0x11c)  zeroed; the yaw key rate (event 0x32 / 0x33)
    float m_PitchKeyRate;              // +0x11c (retail +0x120)  zeroed; the pitch key rate (event 0x34 / 0x35)
    float m_KeyRotateRate;              // +0x120 (retail +0x124)  0.75f, no ini key reaches it
    float m_YawRotateSpeed;        // +0x124 (retail +0x128)  [TurretCamera] yaw_rotate_speed,   default 2.0
    float m_PitchRotateSpeed;      // +0x128 (retail +0x12c)  [TurretCamera] pitch_rotate_speed, default 1.5
    float m_AccelSpeed;            // +0x12c (retail +0x130)  [TurretCamera] accel_speed,        default 5.0
    float m_MouseAimTime;          // +0x130 (retail +0x134)  FUN_0051a7d0's mouse-aim clock
                                 //         (frame time summed while mouse flight steers; zeroed
                                 //         when it does not). The retail ctor never touches it.

    // FUN_0051a210. Chains to the HUDCamera ctor, then plants the defaults (m_KeyRotateRate gets
    // 0.75f, which no ini key can change).
    void Construct();

    // FUN_0051a7d0: the turret view -- the watched ship's orientation turned by
    // the eased yaw (m_Yaw) and pitch (m_Pitch), shaken, and the tether (m_Tether) through it onto
    // the ship's position, into Out12 = {3x3, position}. The targets (m_TargetYaw / m_TargetPitch)
    // move by the key rates (m_YawKeyRate / m_PitchKeyRate) or, after 0.25s of left-button /
    // locked mouse flight, by the cursor's offset from the surface centre. Answers true (Out12 untouched) when the watcher does not hold
    // a client ship; false otherwise. The last argument is passed by both callers and never read.
    bool ComputeView(Transform* outView, float deltaSeconds, bool attach);

    // FUN_0051a2b0, taking the cockpit ini path. Reads [TurretCamera] and warns about
    // the obsolete [Turret] section. Returns false when the file could not be opened.
    bool Load(const char* cockpitINIPath);
};

// The rear-view camera sits at retail controller + 0x500 and this one at + 0x3c8.
static_assert(sizeof(CTurretCamera) == 0x134, "CTurretCamera must be 0x134 (retail 0x138)");
static_assert(offsetof(CTurretCamera, m_Tether) == 0xfc, "TC +0xfc");
static_assert(offsetof(CTurretCamera, m_KeyRotateRate) == 0x120, "TC +0x120");
static_assert(offsetof(CTurretCamera, m_YawRotateSpeed) == 0x124, "TC +0x124");
static_assert(offsetof(CTurretCamera, m_PitchRotateSpeed) == 0x128, "TC +0x128");
static_assert(offsetof(CTurretCamera, m_AccelSpeed) == 0x12c, "TC +0x12c");

// Slot 0x54 (0x0051a2a0): the class name, a plain .rdata literal.
const char* TurretCameraGetName();
