// MotorData and the explosion records: ExplosionEffect, ExplosionDebrisType and Explosion.
//
// Retail: Common.dll, classes Archetype::MotorData and Archetype::Explosion.

#pragma once

#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"

namespace Archetype
{
    // Not Root. LoadEquipment [Motor] operator_new(0x14). Vtable slot 0 = read, not dtor.
    struct MotorData
    {
    public:
        MotorData();
        // Retail vtable 063a1ecc: slot 0 read (062f7b00), slot 1 redefine (062f7ba0).
        bool Read(INIReader& reader);
        void Redefine(MotorData const& other);

        unsigned m_VtableUnused;    // +0x00
        IDString m_Nickname;       // +0x04
        float m_Delay;              // +0x08 default 0
        float m_Accel;              // +0x0C default 15
        float m_Lifetime;           // +0x10 default 1.5
    };

    // effect = CreateID + optional strength (default -1). Retail VC6 list at Explosion+0x20.
    struct ExplosionEffect
    {
        IDString fx;
        float strength;
    };

    // debris_type = CreateID + optional int stored as float. Retail vector at +0x50, stride 8.
    struct ExplosionDebrisType
    {
        IDString debris;
        float count;
    };

    // Not Root. Retail sizeof 0x60 inline in map node DAT_063fcf40. Port: heap + MSVC vectors.
    // ctor 0xab730 / read 0xab7c0 / reset 0xabb30. process table DAT_063ed218.
    struct COMMON_API Explosion
    {
    public:
        // 0xab730 (??0Explosion@Archetype@@QAE@ABUID_String@@@Z): copies the
        // nickname, then the same defaults reset() stores, with empty containers.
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

        IDString m_Nickname;                          // +0x00
        float m_Radius;                                // +0x04
        float m_Impulse;                               // +0x08
        float m_HullDamage;                            // +0x0C
        float m_EnergyDamage;                          // +0x10
        unsigned m_Process;                            // +0x14 default PROCESS_DISAPPEAR
        float m_Lifetime;                              // +0x18
        float m_LifetimeMax;                           // +0x1C default 10000
        std::vector<ExplosionEffect> m_Effects;       // retail list +0x20
        int m_NumChildPieces;                          // +0x2C
        float m_DebrisImpulse;                         // +0x30 default 5
        float m_InnardsDebrisStartTime;                // +0x34 default -1
        float m_InnardsDebrisNum;                      // +0x38
        float m_InnardsDebrisRadius;                   // +0x3C
        std::vector<unsigned> m_InnardsDebrisObjects;  // retail vector +0x40 of CreateID
        std::vector<ExplosionDebrisType> m_DebrisTypes; // retail vector +0x50
    };

    static_assert(sizeof(MotorData) == 0x14, "MotorData sizeof 0x14");
    static_assert(offsetof(MotorData, m_Nickname) == 0x04, "Motor+0x04 nickname");
    static_assert(offsetof(MotorData, m_Delay) == 0x08, "Motor+0x08 delay");
    static_assert(offsetof(MotorData, m_Accel) == 0x0C, "Motor+0x0C accel");
    static_assert(offsetof(MotorData, m_Lifetime) == 0x10, "Motor+0x10 lifetime");
}
