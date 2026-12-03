// Geometry::Sphere and Geometry::Frustum and the culling helpers FrustumCull and SphereCull.
//
// Retail: Common.dll.

#pragma once

#include "Common/Exports.h"
#include "Math/Math3D.h"

namespace Universe { struct IZone; }  // FrustumCull / SphereCull

struct CullPlane;  // Common's zone culling plane (Geometry::Frustum::GetPlane)
// Geometry::Sphere / Geometry::Frustum -- the argument types of SphereCull / FrustumCull
// (exported) and of the zone spatial partition queries. Server.dll pub::System::InZones builds
// both on its stack (FUN_06cfb640 / FUN_06cfb760), so they are public.
namespace Geometry
{
    struct Sphere
    {
        Vector center; // +0x00
        float radius;  // +0x0C
    };
    static_assert(sizeof(Sphere) == 0x10, "Geometry::Sphere size is 0x10");

    struct Frustum
    {
        Transform xform; // +0x00
        float angleX;    // +0x30
        float angleY;    // +0x34
        float distance;  // +0x38

        // FUN_0633cc20: side index (0 near, 1 far, 2 to 5 the sides) as a plane; Common's
        // zone culling only (ZoneCull.cpp).
        CullPlane GetPlane(unsigned index) const;
    };
    static_assert(sizeof(Frustum) == 0x3C, "Geometry::Frustum size is 0x3C");
}

// ============================================================================
// Frustum/sphere culling (Universe::IZone intersection tests)
// ============================================================================

// ?FrustumCull@@YA_NABUFrustum@Geometry@@PBUIZone@Universe@@@Z  RVA 0xdc6d0
COMMON_API bool __cdecl FrustumCull(Geometry::Frustum const& frustum, Universe::IZone const* zone);

// ?SphereCull@@YA_NABUSphere@Geometry@@PBUIZone@Universe@@@Z  RVA 0xdd770
COMMON_API bool __cdecl SphereCull(Geometry::Sphere const& sphere, Universe::IZone const* zone);
