// ICamera, the camera interface the render modules read (view transform, sphere test), and
// SphereClass, the answers of its sphere test.
//
// Retail: interface "1.11_ICamera".

#pragma once

#include "DACOM/DACOM.h"
#include "Math/Math3D.h" // Transform, Vector

// The answers of ICamera::ClassifySphere (FSpaceCamera FUN_0040ffe0 answers 1, 3 and 4; the
// room camera LAB_00556780 also 2).
enum SphereClass
{
    SPHERE_OUTSIDE = 1,
    SPHERE_TOO_SMALL = 2,    // inside the frustum but too small on screen
    SPHERE_STRADDLING = 3,  // crosses a frustum plane
    SPHERE_INSIDE = 4,
};

// "1.11_ICamera" -- the client camera. Two classes in freelancer.exe implement it:
//   * the 20-slot table PTR_LAB_005c8944 (0x005c8944..0x005c8990), which is the one
//     src/Freelancer/Client/Space/Cameras/SpaceCamera.h models as FSpaceCamera, and whose slot roles are
//     recovered one by one from their own bodies -- that is where the names below come from;
//   * the 22-slot table 0x005e12a4 (and its sibling 0x005e1304), whose slot 0 LAB_00558600 is
//     the QueryInterface that strcmps "1.11_ICamera". Its field layout is different, and only
//     slots 3, 4 and 16 are settled there, from the sound mixer's call sites at 0042816e and
//     004281a2.
//
// The declaration lives here because Common.dll's get_projected_bounding_sphere/box below take
// one, and this header is where the forward declaration already was.
//
// TODO: slot 5 is the one place the two classes look inconsistent. FSpaceCamera's slot 5 is
// LAB_0040f470 (`this + 0xac`, the ViewRect) while the 22-slot class puts LAB_0040f380
// (`this + 0x04`) there -- and LAB_0040f380 is FSpaceCamera's slot 4. Either it is a shared
// `return this + 4` stub landing on a different field, or one of the two tables is not this
// interface. Nothing in the tree calls slot 5 on the 22-slot class, so the name below is
// asserted from FSpaceCamera alone.
struct ICamera : IDAComponent
{
    // 3 +0x0C -- LAB_0040f370 `this + 0x28`; the other class LAB_00556a80 `this + 0x80`.
    virtual const Vector* DACOM_API GetPosition() = 0;
    // 4 +0x10 -- LAB_0040f380 `this + 0x04`; the other class LAB_00556a90 `this + 0x5C`.
    // Nine floats, row-major axes. The sound mixer feeds this straight into
    // ISoundManager::SetOrientationFromMatrix, which is what proves it is the 3x3. Callers that
    // need the position as well take both through GetTransform below.
    virtual const Matrix* DACOM_API GetOrientation() = 0;
    // 5 +0x14 -- LAB_0040f470, the ViewRect (left, top, right, bottom), inclusive edges.
    virtual int const* DACOM_API GetViewport() = 0;
    virtual float DACOM_API GetHalfFovXDeg() = 0;      // 6  +0x18 LAB_0040f480
    virtual float DACOM_API GetFovYDeg() = 0;          // 7  +0x1C LAB_0040f490
    virtual float DACOM_API GetZNear() = 0;            // 8  +0x20 LAB_0040f4a0
    virtual float DACOM_API GetZFar() = 0;             // 9  +0x24 LAB_0040f4b0
    virtual float DACOM_API GetAspect() = 0;           // 10 +0x28 LAB_0040f4c0
    // 11 / 12: every implementer returns an x87 quotient or product that no FSTP rounds
    // (LAB_0040f4d0 / LAB_0040f4e0 FLD / FDIV / RET 4, room camera LAB_00556680 / 00556690,
    // flmaterials LAB_066fdd40 / FUN_066fdd80 FMUL after the inner call), so the value the
    // caller sees is wider than a float: double here (project /arch:IA32 convention).
    virtual double DACOM_API GetXScaleOverNear() = 0;  // 11 +0x2C LAB_0040f4d0
    virtual double DACOM_API GetYScaleOverNear() = 0;  // 12 +0x30 LAB_0040f4e0
    // 13 +0x34  0x0040ff50 — Project(out x, out y, out z, world point). RET 0x14.
    virtual int DACOM_API Project(float* outX, float* outY, float* outZ,
                                  const Vector* world) = 0;
    // 14 +0x38  0x0040f520 — Unproject(out dir, screenX, screenY). RET 0x10.
    virtual void DACOM_API Unproject(Vector* outWorld3, float screenX, float screenY) = 0;
    // 15 +0x3C  0x0040ffe0 — sphere-vs-frustum (1=out, 3=straddle, 4=in). RET 0xC.
    virtual int DACOM_API ClassifySphere(const Vector* center, float radius) = 0;
    // 16 +0x40 -- LAB_0040f390, the packed view transform, rebuilt lazily; the other class's
    // LAB_00556aa0 builds the same 12 floats.
    virtual const Transform* DACOM_API GetViewTransform() = 0;
    // 17 +0x44  0x0040f4f0 — project-to-vector (out3, world). RET 0xC. The body tail-calls
    // slot 13 Project and returns its result; HUD_Target tests it (0x004e3f60, 0x004e507f).
    virtual int DACOM_API ProjectVec(Vector* out3, const Vector* world) = 0;
    // 18 +0x48  0x0040f5d0 — velocity out-vector. Retail __thiscall, one stack arg, RET 0x4.
    virtual void GetVelocity(Vector* out3) = 0;
    // 19 +0x4C  0x0040f5f0 — SpaceCamera "fovx"/"fovy"/"znear"/"zfar". Retail __thiscall,
    // two stack args, RET 0x8 (this in ECX). Room camera's same slot is SetPosition(Vector*)
    // (FUN_00556b70, stdcall RET 0x8) — different body, same cleanup width.
    virtual int SetProperty(char const* key, char const* value) = 0;

    // A copy of the camera's placement: GetOrientation, then GetPosition.
    Transform GetTransform()
    {
        Transform transform;
        transform.rotation = *GetOrientation();
        transform.translation = *GetPosition();
        return transform;
    }
};
