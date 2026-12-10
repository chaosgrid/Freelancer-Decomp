// Declaration of IVP_Mindist_Settings: the one global object of mindist and friction tolerances.
//
// Retail: Common.dll (Ipion physics), IVP_Mindist_Settings.

#pragma once

#include <cstdint>
#include <cstddef>

// ============================================================================
// IVP_Mindist_Settings: the one global mindist/friction tolerance object.
// Constructed at DLL load; the constructor calls SetCollisionTolerance(0.01f)
// and SetEventNudgeEpsScale(1.0f), then sets max_spawned_mindist_count to
// 1000. Neither setter has another caller.
//
// The original names none of the fields. Names follow the IVP SDK's
// set_collision_tolerance, whose formulas SetCollisionTolerance matches term
// for term; EventNudgeEpsScale and ToleranceDecayCounter have no provable SDK
// counterpart.
// ============================================================================
class IVP_Mindist_Settings
{
public:
    float real_coll_dist;      // = D * 0.1f
    float min_coll_dists;      // = D * 0.9f + D * 0.1f
    // [k] = k * (1/64) * (max_coll_dist - min_coll_dists) + min_coll_dists.
    // Read with `(StateFlags >> 22) & 0xff`, which stays <= 0x3f
    // (see IVP_MindistSettingsRamp).
    float CollDistRamp[0x40];
    float max_coll_dist;       // = min_coll_dists (same x87 value, stored twice)
    // The gap a friction contact is driven to (the friction solver's
    // desired distance), every new contact point's starting gap, and the
    // single-friction normal-impulse target.
    float friction_dist;       // = D + max_coll_dist
    // The gap a fresh contact point is parked at (ivp_contact_point.cpp).
    float keeper_dist;         // = D * 0.3f + friction_dist
    // sqrt(2 * 9.81 * (keeper_dist - min_coll_dists)), the speed of a
    // fall from keeper_dist.
    float speed_after_keeper_dist;
    // Slack above friction_dist; a kept friction contact whose gap
    // exceeds friction_dist + this moves to the head of its list.
    float distance_keepers_safety; // = D * 0.01f
    // The gap at or above which a friction contact leaves the friction
    // system.
    float max_distance_for_friction; // = D * 2.5f + friction_dist
    // A contact whose gap exceeds this leaves the impact system.
    float max_distance_for_impact_system; // = D * 20.0f + friction_dist
    float mindist_change_force_dist;      // = min_coll_dists * 0.1f
    // The base of the impact solver's rescue speed.
    float min_vertical_speed_at_collision; // = D + D
    // Cap on spawned mindists, checked against get_spawned_mindist_count
    // before each spawn; PhySys overwrites it with MAX_SPAWNED_MINDIST_COUNT.
    int32_t max_spawned_mindist_count; // = 1000 (constructor)
    float EventNudgeEpsScale;  // = 1.0f (SetEventNudgeEpsScale)
    // Not written by the constructor (zero at load); a counter of
    // IVP_Ledge_Mindist::RescheduleCollisionEvent.
    int32_t ToleranceDecayCounter;

    IVP_Mindist_Settings();

    void SetCollisionTolerance(float D);

    void SetEventNudgeEpsScale(float Value);
};

// The global object.
extern IVP_Mindist_Settings G_IVP_MindistSettings;

// CollDistRamp[Index], Index = `(StateFlags >> 22) & 0xff`, unclamped as in
// the original. The index never leaves the ramp: the mindist ctor sets bits
// 22-29 to 0x3f and the only other writer decrements them only while they
// are nonzero.
inline float IVP_MindistSettingsRamp(uint32_t Index)
{
    return G_IVP_MindistSettings.CollDistRamp[Index];
}
