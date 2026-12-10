// MotorData and the explosion records: ExplosionEffect, ExplosionDebrisType and Explosion.
//
// Retail: Common.dll, classes Archetype::MotorData and Archetype::Explosion.

#pragma once

#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"

namespace Archetype
{
    // One [Motor] entry of the equipment INI: delay, acceleration and lifetime. Not a
    // CRootArchetype.
    struct MotorData
    {
    public:
        MotorData();
        // Virtual in the original, which has no virtual destructor; VtableUnused stands in for
        // the table pointer.
        bool Read(INIReader& reader);
        void Redefine(MotorData const& other);

        unsigned VtableUnused;
        IDString Nickname;
        float Delay;              // default 0
        float Accel;              // default 15
        float Lifetime;           // default 1.5
    };

    // One "effect" entry: the effect ID and an optional strength (default -1).
    struct ExplosionEffect
    {
        IDString FX;
        float Strength;
    };

    // One "debris_type" entry: the debris ID and an optional integer count stored as a float.
    struct ExplosionDebrisType
    {
        IDString Debris;
        float Count;
    };

    // One [Explosion] entry of the explosion INI, kept by nickname. Not a CRootArchetype.
    struct COMMON_API Explosion
    {
    public:
        // Copies the nickname, then stores the same defaults as Reset, with empty containers.
        explicit Explosion(IDString const& inNickname);
        // User-declared so that no implicit move members are generated and exported: VC6 had
        // none, and retail exports exactly the memberwise copy ctor, dtor and this.
        Explosion& operator=(Explosion const&) = default;
        void Reset();  // retail: reset

        // Process values, from the "process" key's tokens (Explosion::read).
        enum : unsigned
        {
            PROCESS_SHATTER = 0,
            PROCESS_DISAPPEAR = 1,
            PROCESS_NONE = 2,
        };
        bool Read(INIReader& reader);  // retail: read

        IDString Nickname;
        float Radius;
        float Impulse;
        float HullDamage;
        float EnergyDamage;
        unsigned Process;                            // default PROCESS_DISAPPEAR
        float Lifetime;
        float LifetimeMax;                           // default 10000
        std::vector<ExplosionEffect> Effects;
        int NumChildPieces;
        float DebrisImpulse;                         // default 5
        float InnardsDebrisStartTime;                // default -1
        float InnardsDebrisNum;
        float InnardsDebrisRadius;
        std::vector<unsigned> InnardsDebrisObjects;  // CreateID values
        std::vector<ExplosionDebrisType> DebrisTypes;
    };
}
