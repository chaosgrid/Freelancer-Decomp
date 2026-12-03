// The collision damage table and the damage of an impact: Collision::Load reads the
// [CollisionConsts] damage entries, GetImpactDamageFromType and the two CalcCollisionDamage
// compute damage from them. Declared in Common/PhySys.h.
//
// Retail: Common.dll (06302940..06302cb0).

#include "PhySysInternal.h"
#include "Common/Constants.h"

// Defined with the other constants (declared in Common/Constants.h).
extern float g_CollisionDamageFactor;

namespace
{
    // DAT_063fcc58, a std::map<unsigned, float> (not multi): DecodeType(name) -> damage.
    std::map<unsigned, float> g_CollisionDamage;
    // DAT_063ed178; written only by Collision::Load.
    float g_CollisionMaxImpactSpeed = 250.0f;
}

// FUN_06302940. Not [CollisionConsts] -> false. A repeated "damage" type keeps its first
// value (map insert semantics). Returns true.
bool __cdecl Collision::Load(INIReader& reader)
{
    if (!reader.IsHeader("CollisionConsts"))
        return false;

    while (reader.ReadValue())
    {
        if (reader.IsValue("damage"))
        {
            // The amount is read before the TypeId test.
            unsigned typeID = DecodeType(reader.GetValueString(0));
            float amount = reader.GetValueFloat(1);
            if (typeID != 0)
            {
                g_CollisionDamage.insert(std::pair<const unsigned, float>(typeID, amount));
            }
        }
        else if (reader.IsValue("max_impact_speed"))
        {
            g_CollisionMaxImpactSpeed = reader.GetValueFloat(0);
        }
    }
    return true;
}

// FUN_06302aa0. max_impact_speed is not touched.
void __cdecl Collision::Free()
{
    g_CollisionDamage.clear();
}

// FUN_06302b50: a miss gives 0.0f.
float __cdecl Collision::GetImpactDamageFromType(unsigned typeID)
{
    std::map<unsigned, float>::const_iterator found = g_CollisionDamage.find(typeID);
    if (found != g_CollisionDamage.end())
    {
        return found->second;
    }
    return 0.0f;
}

// FUN_06302ba0: type damage * (|RelVel| / max_impact_speed) * |Normal . unit(RelVel)|. No
// retail binary calls it; the third argument is the velocity (its length is the one divided by
// max_impact_speed). x87: the length stays unrounded; AbsDot and Ratio are stored as floats.
// Returns 0 for a zero or NaN RelVel length.
float __cdecl Collision::CalcCollisionDamage(unsigned typeID, Vector const& normal,
                                              Vector const& relVel)
{
    const double relVelX = (double)(relVel.x);
    const double relVelY = (double)(relVel.y);
    const double relVelZ = (double)(relVel.z);
    const double len = sqrt((relVelX * relVelX + relVelY * relVelY) + relVelZ * relVelZ);
    if (!(len > 0.0))
    {
        return 0.0f;
    }

    const double inv = 1.0 / len;
    const double dot = ((relVelZ * inv) * (double)(normal.z) +
                        (relVelY * inv) * (double)(normal.y)) +
                       (relVelX * inv) * (double)(normal.x);
    const float absDot = (float)(fabs(dot));
    const float ratio = (float)(len / (double)(g_CollisionMaxImpactSpeed));

    double damage = 0.0;
    std::map<unsigned, float>::const_iterator found = g_CollisionDamage.find(typeID);
    if (found != g_CollisionDamage.end())
    {
        damage = (double)(found->second);
    }
    return (float)(damage * ((double)(ratio) * (double)(absDot)));
}

// FUN_06302cb0: COLLISION_DAMAGE_FACTOR * Speed, scaled by OtherMass / Mass only when
// Mass > OtherMass (NaN takes 1.0). Every retail caller passes the relative speed and two
// get_mass results. x87: Scaled stays unrounded.
float __cdecl Collision::CalcCollisionDamage(float speed, float mass, float otherMass)
{
    const double scaled = (double)(g_CollisionDamageFactor) * (double)(speed);
    if (mass > otherMass)
    {
        return (float)(scaled * ((double)(otherMass) / (double)(mass)));
    }
    return (float)(scaled * 1.0);
}
