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

// The oriented frame of a zone shape (0x3c bytes): a transform followed by three dimensions.
// The box code reads the dimensions as half extents, the cylinder, ring and box clips as their
// own sizes. PathfindManager::UserZone keeps its box in this form (Server.dll's
// pub::AI::SubmitState fills it).
struct ZoneFrame
{
    Transform xform; // +0x00 orientation, +0x24 centre
    float dim[3];    // +0x30

    // FUN_062dba00 (thiscall, RET 8; the dimensions holding half extents): Dst = Src snapped
    // onto the box surface; returns whether Src was outside (PathfindManager.cpp).
    bool ClampPointToBoxSurface(Vector const* src, Vector* dst) const;
    // FUN_0633daa0 (thiscall; the dimensions holding half extents): signed squared distance
    // from Point to the box surface, negative inside (ZoneCull.cpp).
    double BoxSignedDistanceSq(Vector const& point) const;
};
static_assert(offsetof(ZoneFrame, dim) == 0x30, "ZoneFrame::dim offset");
static_assert(sizeof(ZoneFrame) == 0x3c, "ZoneFrame size");

// ============================================================================
// Frustum/sphere culling (Universe::IZone intersection tests)
// ============================================================================

// ?FrustumCull@@YA_NABUFrustum@Geometry@@PBUIZone@Universe@@@Z  RVA 0xdc6d0
COMMON_API bool __cdecl FrustumCull(Geometry::Frustum const& frustum, Universe::IZone const* zone);

// ?SphereCull@@YA_NABUSphere@Geometry@@PBUIZone@Universe@@@Z  RVA 0xdd770
COMMON_API bool __cdecl SphereCull(Geometry::Sphere const& sphere, Universe::IZone const* zone);
