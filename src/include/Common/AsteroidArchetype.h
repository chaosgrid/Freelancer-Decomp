// The asteroid archetypes: CAsteroidArchetype and CDynamicAsteroidArchetype.
//
// Retail: Common.dll, classes Archetype::Asteroid and Archetype::DynamicAsteroid.

#pragma once

#include "Common/Archetype.h"

namespace Archetype
{
    // Root + 3 floats. listing LoadAsteroids operator_new(0x68). Not Equipment.
    struct COMMON_API CAsteroidArchetype : public CRootArchetype  // retail: Asteroid
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CAsteroidArchetype& operator=(CAsteroidArchetype const&) = default;

        explicit CAsteroidArchetype(ICliObj* companion = nullptr);

        virtual bool Read(INIReader& reader);  // retail: read
        virtual AClassType GetClassType() const;  // retail: get_class_type


        float GetDetectRadius() const { return m_DetectRadius; }  // retail: get_detect_radius
        float GetRechargeTime() const { return m_RechargeTime; }  // retail: get_recharge_time
        float GetOffsetDist() const { return m_ExplosionOffset; }  // retail: get_offset_dist

        float m_DetectRadius;       // +0x5C default 25
        float m_ExplosionOffset;    // +0x60 default 0
        float m_RechargeTime;       // +0x64 default 1000
    };

    // Root only. ctor 0x9a090 sets m_ObjectType 0x40000000. sizeof 0x5C.
    struct COMMON_API CDynamicAsteroidArchetype : public CRootArchetype  // retail: DynamicAsteroid
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CDynamicAsteroidArchetype& operator=(CDynamicAsteroidArchetype const&) = default;

        explicit CDynamicAsteroidArchetype(ICliObj* companion = nullptr);
        // 0x9a0b0: `return Root::read(Reader) != false`.
        virtual bool Read(INIReader& reader);  // retail: read
        virtual AClassType GetClassType() const;  // retail: get_class_type
    };
}
