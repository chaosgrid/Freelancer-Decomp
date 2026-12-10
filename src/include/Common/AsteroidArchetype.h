// The asteroid archetypes: CAsteroidArchetype and CDynamicAsteroidArchetype.
//
// Retail: Common.dll, classes Archetype::Asteroid and Archetype::DynamicAsteroid.

#pragma once

#include "Common/Archetype.h"

namespace Archetype
{
    // Archetype of an asteroid: the root archetype plus a detection radius, an explosion offset
    // and a recharge time.
    struct COMMON_API CAsteroidArchetype : public CRootArchetype  // retail: Asteroid
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CAsteroidArchetype& operator=(CAsteroidArchetype const&) = default;

        explicit CAsteroidArchetype(ICliObj* companion = nullptr);

        virtual bool Read(INIReader& reader);  // retail: read
        virtual AClassType GetClassType() const;  // retail: get_class_type


        float GetDetectRadius() const { return DetectRadius; }  // retail: get_detect_radius
        float GetRechargeTime() const { return RechargeTime; }  // retail: get_recharge_time
        float GetOffsetDist() const { return ExplosionOffset; }  // retail: get_offset_dist

        float DetectRadius;       // default 25
        float ExplosionOffset;    // default 0
        float RechargeTime;       // default 1000
    };

    // Archetype of a dynamic asteroid: the root archetype with ObjectType OBJ_DYNAMIC_ASTEROID
    // and no fields of its own.
    struct COMMON_API CDynamicAsteroidArchetype : public CRootArchetype  // retail: DynamicAsteroid
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CDynamicAsteroidArchetype& operator=(CDynamicAsteroidArchetype const&) = default;

        explicit CDynamicAsteroidArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual AClassType GetClassType() const;  // retail: get_class_type
    };
}
