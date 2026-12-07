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
        , DetectRadius(25.0f)
        , ExplosionOffset(0.0f)
        , RechargeTime(1000.0f)
    {
        ObjectType = OBJ_ASTEROID;
    }

    bool CAsteroidArchetype::Read(INIReader& reader)
    {
        // No "inherit" case: LoadAsteroids (062fa2c0) handles that key before calling read().
        if (CRootArchetype::Read(reader))
            return true;

        if (reader.IsValue("detect_radius"))
        {
            DetectRadius = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("explosion_offset"))
        {
            ExplosionOffset = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("recharge_time"))
        {
            RechargeTime = reader.GetValueFloat(0);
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
        ObjectType = OBJ_DYNAMIC_ASTEROID;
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
        : VtableUnused(0)
        , Delay(0.0f)
        , Accel(15.0f)
        , Lifetime(1.5f)
    {
        Nickname.Clear();
    }

    void MotorData::Redefine(MotorData const& other)
    {
        // FUN_062f7ba0 (vtable 063a1ecc slot 1). Unequal or
        // unordered copies; the nickname is not touched.
        if (other.Accel != Accel)
            Accel = other.Accel;
        if (other.Lifetime != Lifetime)
            Lifetime = other.Lifetime;
        if (other.Delay != Delay)
            Delay = other.Delay;
    }

    bool MotorData::Read(INIReader& reader)
    {
        // FUN_062f7b00. "nickname" uses the no-argument get_value_string (the whole value).
        if (reader.IsValue("nickname"))
        {
            Nickname.ID = CreateID(reader.GetValueString());
            return true;
        }

        if (reader.IsValue("accel"))
        {
            Accel = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("lifetime"))
        {
            Lifetime = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("delay"))
        {
            Delay = reader.GetValueFloat(0);
            return true;
        }

        return false;
    }

    // FUN_0630b730; the field values are exactly reset()'s.
    Explosion::Explosion(IDString const& inNickname)
        : Nickname(inNickname)
    {
        Reset();
    }

    void Explosion::Reset()
    {
        Radius = 0.0f;
        Impulse = 0.0f;
        HullDamage = 0.0f;
        EnergyDamage = 0.0f;
        Process = PROCESS_DISAPPEAR;
        Lifetime = 0.0f;
        LifetimeMax = 10000.0f;
        Effects.clear();
        NumChildPieces = 0;
        DebrisImpulse = 5.0f;
        InnardsDebrisStartTime = -1.0f;
        InnardsDebrisNum = 0.0f;
        InnardsDebrisRadius = 0.0f;
        InnardsDebrisObjects.clear();
        DebrisTypes.clear();
    }

    bool Explosion::Read(INIReader& reader)
    {
        if (reader.IsValue("radius"))
        {
            Radius = reader.GetValueFloat(0);
            return true;
        }
        if (reader.IsValue("impulse"))
        {
            Impulse = reader.GetValueFloat(0);
            return true;
        }
        if (reader.IsValue("hull_damage"))
        {
            HullDamage = reader.GetValueFloat(0);
            return true;
        }
        if (reader.IsValue("energy_damage"))
        {
            EnergyDamage = reader.GetValueFloat(0);
            return true;
        }
        if (reader.IsValue("lifetime"))
        {
            Lifetime = reader.GetValueFloat(0);
            if (reader.IsValueEmpty(1))
                LifetimeMax = Lifetime;
            else
                LifetimeMax = reader.GetValueFloat(1);
            return true;
        }
        if (reader.IsValue("effect"))
        {
            ExplosionEffect effect;
            effect.FX.ID = CreateID(reader.GetValueString(0));
            if (reader.IsValueEmpty(1))
                effect.Strength = -1.0f;
            else
                effect.Strength = reader.GetValueFloat(1);
            Effects.push_back(effect);
            return true;
        }
        if (reader.IsValue("process"))
        {
            // Table 063ed218 via DACOM.DLL stricmp; no match leaves the value.
            char const* text = reader.GetValueString();
            if (CallDacomStricmp(text, "none") == 0)
                Process = PROCESS_NONE;
            else if (CallDacomStricmp(text, "shatter") == 0)
                Process = PROCESS_SHATTER;
            else if (CallDacomStricmp(text, "disappear") == 0)
                Process = PROCESS_DISAPPEAR;
            return true;
        }
        if (reader.IsValue("debris_type"))
        {
            ExplosionDebrisType debris;
            debris.Debris.ID = CreateID(reader.GetValueString(0));
            debris.Count = 0.0f;
            if (!reader.IsValueEmpty(1))
                debris.Count = (float)reader.GetValueInt(1);
            DebrisTypes.push_back(debris);
            return true;
        }
        if (reader.IsValue("num_child_pieces"))
        {
            // ftol on the unrounded value.
            NumChildPieces = (int)reader.ValueNum(0);
            return true;
        }
        if (reader.IsValue("debris_impulse"))
        {
            DebrisImpulse = reader.GetValueFloat(0);
            return true;
        }
        if (reader.IsValue("innards_debris_object"))
        {
            InnardsDebrisObjects.push_back(CreateID(reader.GetValueString()));
            return true;
        }
        if (reader.IsValue("innards_debris_radius"))
        {
            InnardsDebrisRadius = reader.GetValueFloat(0);
            return true;
        }
        if (reader.IsValue("innards_debris_start_time"))
        {
            InnardsDebrisStartTime = reader.GetValueFloat(0);
            return true;
        }
        if (reader.IsValue("innards_debris_num"))
        {
            InnardsDebrisNum = reader.GetValueFloat(0);
            return true;
        }
        return true;
    }
}
