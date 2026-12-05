// The remaining archetype classes: Asteroid, DynamicAsteroid, MotorData, Explosion and the
// explosion map.
//
// Retail: Common.dll, Common\Archetype.cpp.

#include "Common/Archetype.h"
#include "Common/AsteroidArchetype.h"
#include "Common/Explosion.h"
#include "ArchetypeInternal.h"

#include "Common/Object.h" // CollisionGroupDesc (get_undamaged_collision_group_list)
#include "Common/Fuse.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhyArch.h"
#include "Common/Universe.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ReadFile/ReadFile.h"

#include <cstddef>
#include <list>
#include <map>
#include <math.h>
#include <memory>
#include <stdlib.h>
#include <string.h>
#include <vector>

namespace Archetype
{
    std::map<unsigned, Explosion> g_ExplosionDB;

    CAsteroidArchetype::CAsteroidArchetype(ICliObj* inCompanion)
        : CRootArchetype(inCompanion)
        , m_DetectRadius(25.0f)
        , m_ExplosionOffset(0.0f)
        , m_RechargeTime(1000.0f)
    {
        m_ObjectType = OBJ_ASTEROID;
    }

    bool CAsteroidArchetype::Read(INIReader& reader)
    {
        // No "inherit" case: LoadAsteroids (062fa2c0) handles that key before calling read().
        if (CRootArchetype::Read(reader))
            return true;

        if (reader.IsValue("detect_radius"))
        {
            m_DetectRadius = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("explosion_offset"))
        {
            m_ExplosionOffset = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("recharge_time"))
        {
            m_RechargeTime = reader.GetValueFloat(0);
            return true;
        }

        return false;
    }

    AClassType CAsteroidArchetype::GetClassType() const
    {
        // Retail 0xfd90.
        return A_CLASS_ASTEROID;
    }

    CDynamicAsteroidArchetype::CDynamicAsteroidArchetype(ICliObj* inCompanion)
        : CRootArchetype(inCompanion)
    {
        m_ObjectType = OBJ_DYNAMIC_ASTEROID;
    }

    // FUN_062fa0b0
    bool CDynamicAsteroidArchetype::Read(INIReader& reader)
    {
        return CRootArchetype::Read(reader) != false;
    }

    AClassType CDynamicAsteroidArchetype::GetClassType() const
    {
        // Retail 0xfe80.
        return A_CLASS_DYNAMIC_ASTEROID;
    }

    MotorData::MotorData()
        : m_VtableUnused(0)
        , m_Delay(0.0f)
        , m_Accel(15.0f)
        , m_Lifetime(1.5f)
    {
        m_Nickname.Clear();
    }

    void MotorData::Redefine(MotorData const& other)
    {
        // FUN_062f7ba0 (vtable 063a1ecc slot 1). Unequal or
        // unordered copies; the nickname is not touched.
        if (other.m_Accel != m_Accel)
            m_Accel = other.m_Accel;
        if (other.m_Lifetime != m_Lifetime)
            m_Lifetime = other.m_Lifetime;
        if (other.m_Delay != m_Delay)
            m_Delay = other.m_Delay;
    }

    bool MotorData::Read(INIReader& reader)
    {
        // FUN_062f7b00. "nickname" uses the no-argument get_value_string (the whole value).
        if (reader.IsValue("nickname"))
        {
            m_Nickname.m_ID = CreateID(reader.GetValueString());
            return true;
        }

        if (reader.IsValue("accel"))
        {
            m_Accel = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("lifetime"))
        {
            m_Lifetime = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("delay"))
        {
            m_Delay = reader.GetValueFloat(0);
            return true;
        }

        return false;
    }

    // FUN_0630b730; the field values are exactly reset()'s.
    Explosion::Explosion(IDString const& inNickname)
        : m_Nickname(inNickname)
    {
        Reset();
    }

    void Explosion::Reset()
    {
        m_Radius = 0.0f;
        m_Impulse = 0.0f;
        m_HullDamage = 0.0f;
        m_EnergyDamage = 0.0f;
        m_Process = PROCESS_DISAPPEAR;
        m_Lifetime = 0.0f;
        m_LifetimeMax = 10000.0f;
        m_Effects.clear();
        m_NumChildPieces = 0;
        m_DebrisImpulse = 5.0f;
        m_InnardsDebrisStartTime = -1.0f;
        m_InnardsDebrisNum = 0.0f;
        m_InnardsDebrisRadius = 0.0f;
        m_InnardsDebrisObjects.clear();
        m_DebrisTypes.clear();
    }

    bool Explosion::Read(INIReader& reader)
    {
        if (reader.IsValue("radius"))
        {
            m_Radius = reader.GetValueFloat(0);
            return true;
        }
        if (reader.IsValue("impulse"))
        {
            m_Impulse = reader.GetValueFloat(0);
            return true;
        }
        if (reader.IsValue("hull_damage"))
        {
            m_HullDamage = reader.GetValueFloat(0);
            return true;
        }
        if (reader.IsValue("energy_damage"))
        {
            m_EnergyDamage = reader.GetValueFloat(0);
            return true;
        }
        if (reader.IsValue("lifetime"))
        {
            m_Lifetime = reader.GetValueFloat(0);
            if (reader.IsValueEmpty(1))
                m_LifetimeMax = m_Lifetime;
            else
                m_LifetimeMax = reader.GetValueFloat(1);
            return true;
        }
        if (reader.IsValue("effect"))
        {
            ExplosionEffect effect;
            effect.fx.m_ID = CreateID(reader.GetValueString(0));
            if (reader.IsValueEmpty(1))
                effect.strength = -1.0f;
            else
                effect.strength = reader.GetValueFloat(1);
            m_Effects.push_back(effect);
            return true;
        }
        if (reader.IsValue("process"))
        {
            // Table 063ed218 via DACOM.DLL stricmp; no match leaves the value.
            char const* text = reader.GetValueString();
            if (CallDacomStricmp(text, "none") == 0)
                m_Process = PROCESS_NONE;
            else if (CallDacomStricmp(text, "shatter") == 0)
                m_Process = PROCESS_SHATTER;
            else if (CallDacomStricmp(text, "disappear") == 0)
                m_Process = PROCESS_DISAPPEAR;
            return true;
        }
        if (reader.IsValue("debris_type"))
        {
            ExplosionDebrisType debris;
            debris.debris.m_ID = CreateID(reader.GetValueString(0));
            debris.count = 0.0f;
            if (!reader.IsValueEmpty(1))
                debris.count = (float)reader.GetValueInt(1);
            m_DebrisTypes.push_back(debris);
            return true;
        }
        if (reader.IsValue("num_child_pieces"))
        {
            // ftol on the unrounded value.
            m_NumChildPieces = (int)reader.ValueNum(0);
            return true;
        }
        if (reader.IsValue("debris_impulse"))
        {
            m_DebrisImpulse = reader.GetValueFloat(0);
            return true;
        }
        if (reader.IsValue("innards_debris_object"))
        {
            m_InnardsDebrisObjects.push_back(CreateID(reader.GetValueString()));
            return true;
        }
        if (reader.IsValue("innards_debris_radius"))
        {
            m_InnardsDebrisRadius = reader.GetValueFloat(0);
            return true;
        }
        if (reader.IsValue("innards_debris_start_time"))
        {
            m_InnardsDebrisStartTime = reader.GetValueFloat(0);
            return true;
        }
        if (reader.IsValue("innards_debris_num"))
        {
            m_InnardsDebrisNum = reader.GetValueFloat(0);
            return true;
        }
        return true;
    }
}
