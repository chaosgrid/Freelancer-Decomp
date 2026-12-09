// Geometry::Sphere and Geometry::Frustum, the culling helpers FrustumCull and SphereCull, and
// ZoneFrame, the oriented frame of the zone shapes and the AI user zone's box.
//
// Retail: Common.dll.

#pragma once

#include "Common/Exports.h"
#include "Math/Math3D.h"

#include <cstddef>

namespace Universe { struct IZone; }  // FrustumCull / SphereCull

struct CullPlane;  // Common's zone culling plane (Geometry::Frustum::GetPlane)
// Geometry::Sphere / Geometry::Frustum -- the argument types of SphereCull / FrustumCull
// (exported) and of the zone spatial partition queries. Server.dll pub::System::InZones builds
// both on its stack (FUN_06cfb640 / FUN_06cfb760), so they are public.
namespace Geometry
{
    struct Sphere
    {
        Vector center;
        float radius;
    };

    struct Frustum
    {
        Transform xform;
        float angleX;
        float angleY;
        float distance;

        // Side index (0 near, 1 far, 2 to 5 the sides) as a plane; Common's
        // zone culling only (ZoneCull.cpp).
        CullPlane GetPlane(unsigned index) const;
    };
}

// The oriented frame of a zone shape (0x3c bytes): a transform followed by three dimensions.
// The box code reads the dimensions as half extents, the cylinder, ring and box clips as their
// own sizes. PathfindManager::UserZone keeps its box in this form (Server.dll's
// pub::AI::SubmitState fills it).
struct ZoneFrame
{
    Transform xform; // +0x00 orientation, +0x24 centre
    float dim[3];

    // FUN_062dba00 (thiscall, RET 8; the dimensions holding half extents): Dst = Src snapped
    // onto the box surface; returns whether Src was outside (PathfindManager.cpp).
    bool ClampPointToBoxSurface(Vector const* src, Vector* dst) const;
    // FUN_0633daa0 (thiscall; the dimensions holding half extents): signed squared distance
    // from Point to the box surface, negative inside (ZoneCull.cpp).
    double BoxSignedDistanceSq(Vector const& point) const;
};

// ============================================================================
// Frustum/sphere culling (Universe::IZone intersection tests)
// ============================================================================

COMMON_API bool __cdecl FrustumCull(Geometry::Frustum const& frustum, Universe::IZone const* zone);

COMMON_API bool __cdecl SphereCull(Geometry::Sphere const& sphere, Universe::IZone const* zone);
