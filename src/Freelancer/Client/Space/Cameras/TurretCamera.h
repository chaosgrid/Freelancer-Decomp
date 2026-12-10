// The turret camera, one of the cockpit cameras the in-flight controller owns.
//
// The ini loader reads four keys and nothing else. It has a key handler of its own, unlike the
// rear-view camera which reuses CHUDCamera's.
//
// Retail: freelancer.exe, Client\space\Cockpit.cpp (the turret camera).

#pragma once

#include "GameCam.h"

#include <stddef.h>

// Its own methods are GetName(), Attach(), Activate(), Update() and the key handler OnEvent();
// the rest it shares with the other cockpit cameras.
struct CTurretCamera : CHUDCamera
{
    char const* GetName() override;
    void Attach(IObjRW* object) override;
    bool Activate(int const* viewRect4) override;
    void Deactivate() override;
    void Update(float deltaSeconds) override;
    void DrawScene(unsigned layerFlags, unsigned param2) override;
    bool OnEvent(unsigned msgID) override;


private:
    Vector m_Tether;               // [TurretCamera] tether, default (0, 5, 25)
    float m_Yaw;              // zeroed by the ctor; the current yaw ComputeView() turns by
    float m_TargetYaw;              // zeroed; the yaw it eases towards (wrapped by 2*pi)
    float m_Pitch;              // zeroed; the current pitch
    float m_TargetPitch;              // zeroed; the pitch it eases towards (+/- pi/3)
    float m_YawKeyRate;              // zeroed; the yaw key rate (look left / right)
    float m_PitchKeyRate;              // zeroed; the pitch key rate (look up / down)
    float m_KeyRotateRate;              // 0.75f, no ini key reaches it
    float m_YawRotateSpeed;        // [TurretCamera] yaw_rotate_speed,   default 2.0
    float m_PitchRotateSpeed;      // [TurretCamera] pitch_rotate_speed, default 1.5
    float m_AccelSpeed;            // [TurretCamera] accel_speed,        default 5.0

    // ComputeView()'s mouse-aim clock: frame time summed while mouse flight steers, zeroed when
    // it does not. The constructor never touches it.
    float m_MouseAimTime;

public:

    // Chains to the CHUDCamera constructor, then plants the defaults (m_KeyRotateRate gets
    // 0.75f, which no ini key can change).
    void Construct();

    // The turret view -- the watched ship's orientation turned by the eased yaw (m_Yaw) and
    // pitch (m_Pitch), shaken, and the tether (m_Tether) through it onto the ship's position,
    // into `outView`. The targets (m_TargetYaw / m_TargetPitch) move by the key rates
    // (m_YawKeyRate / m_PitchKeyRate) or, after 0.25s of left-button / locked mouse flight, by
    // the cursor's offset from the surface centre. Answers true (`outView` untouched) when the
    // watcher does not hold a client ship; false otherwise. The last argument is passed by both
    // callers and never read.
    bool ComputeView(Transform* outView, float deltaSeconds, bool attach);

    // Taking the cockpit ini path. Reads [TurretCamera] and warns about
    // the obsolete [Turret] section. Returns false when the file could not be opened.
    bool Load(const char* cockpitINIPath);
};

// The class name, a plain string literal.
const char* TurretCameraGetName();
