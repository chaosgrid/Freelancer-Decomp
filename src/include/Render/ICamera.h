// ICamera, the camera interface the render modules read (view transform, sphere test), and
// SphereClass, the answers of its sphere test.
//
// Retail: interface "1.11_ICamera".

#pragma once

#include "DACOM/DACOM.h"
#include "Math/Math3D.h"

// The answers of ICamera::ClassifySphere (CSpaceCamera answers SPHERE_OUTSIDE, SPHERE_STRADDLING
// and SPHERE_INSIDE; the room camera also SPHERE_TOO_SMALL).
enum SphereClass
{
    SPHERE_OUTSIDE = 1,
    SPHERE_TOO_SMALL = 2,    // inside the frustum but too small on screen
    SPHERE_STRADDLING = 3,  // crosses a frustum plane
    SPHERE_INSIDE = 4,
};

// "1.11_ICamera": the client camera. Two classes in freelancer.exe implement it: CSpaceCamera
// (src/Freelancer/Client/Space/Cameras/SpaceCamera.h), whose method bodies give the names below,
// and the room camera, whose members are laid out differently and of which only GetPosition,
// GetOrientation and GetViewTransform are settled, from the sound mixer's calls.
//
// The declaration lives here because Common.dll's GetProjectedBoundingSphere/Box take one, and
// this header is where the forward declaration already was.
//
// GetViewport is named from CSpaceCamera alone: in its place the room camera returns the same
// member that CSpaceCamera returns from GetOrientation. Nothing calls GetViewport on the room
// camera; whether the room camera implements this interface there is not known.
struct ICamera : IDAComponent
{
    virtual const Vector* DACOM_API GetPosition() = 0;
    // Nine floats, row-major axes; the sound mixer passes it to
    // ISoundManager::SetOrientationFromMatrix. Callers that need the position as well take both
    // through GetTransform below.
    virtual const Matrix* DACOM_API GetOrientation() = 0;
    // The ViewRect (left, top, right, bottom), inclusive edges.
    virtual int const* DACOM_API GetViewport() = 0;
    virtual float DACOM_API GetHalfFovXDeg() = 0;
    virtual float DACOM_API GetFovYDeg() = 0;
    virtual float DACOM_API GetZNear() = 0;
    virtual float DACOM_API GetZFar() = 0;
    virtual float DACOM_API GetAspect() = 0;
    // Every implementer returns an x87 quotient or product without rounding it to float, so the
    // value the caller sees is wider than a float: double here.
    virtual double DACOM_API GetXScaleOverNear() = 0;
    virtual double DACOM_API GetYScaleOverNear() = 0;
    // Projects the world point to screen x, y and depth.
    virtual int DACOM_API Project(float* outX, float* outY, float* outZ,
                                  const Vector* world) = 0;
    // The world direction through the screen point.
    virtual void DACOM_API Unproject(Vector* outWorld3, float screenX, float screenY) = 0;
    // Sphere against the frustum; answers a SphereClass.
    virtual int DACOM_API ClassifySphere(const Vector* center, float radius) = 0;
    // The packed view transform, rebuilt lazily; the room camera builds the same 12 floats.
    virtual const Transform* DACOM_API GetViewTransform() = 0;
    // Project into one vector: calls Project and returns its result, which the HUD target code
    // tests.
    virtual int DACOM_API ProjectVec(Vector* out3, const Vector* world) = 0;
    // The camera velocity.
    virtual void GetVelocity(Vector* out3) = 0;
    // CSpaceCamera sets "fovx", "fovy", "znear" or "zfar". The room camera has SetPosition(Vector*)
    // in this place.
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
