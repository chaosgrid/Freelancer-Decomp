// Implementation of IVP_Mindist_Settings (ivp_mindist_settings.h): the constructor of the global
// mindist and friction tolerance object.
//
// The original keeps intermediates on the x87 stack (53-bit precision under the VC6 runtime),
// so chained values are `double` here and cast to float where the original stores one.
//
// Retail: Common.dll (Ipion physics), IVP_Mindist_Settings.

#include "ivp_mindist_settings.h"

#include <cmath>

// Constructed at DLL load.
IVP_Mindist_Settings G_IVP_MindistSettings;

// ToleranceDecayCounter is left alone.
// Retail: 0x0634db40
IVP_Mindist_Settings::IVP_Mindist_Settings()
{
    SetCollisionTolerance(0.00999999977648258f);
    SetEventNudgeEpsScale(1.0f);
    max_spawned_mindist_count = 0x3e8;
}

// Retail: 0x0634db30
void IVP_Mindist_Settings::SetEventNudgeEpsScale(float Value)
{
    EventNudgeEpsScale = Value;
}

// Retail: 0x0634da50
void IVP_Mindist_Settings::SetCollisionTolerance(float D)
{
    const double Dd = D;

    const double Tenth = Dd * (double)0.1f;
    real_coll_dist = (float)Tenth;
    const double MinDist = Dd * (double)0.9f + Tenth;
    min_coll_dists = (float)MinDist;
    max_coll_dist = (float)MinDist;

    // Filled from the top (k = 0x3f) down to k = 0, re-reading the stored floats.
    for (int K = 0x3f; K >= 0; --K)
    {
        const double Diff = (double)max_coll_dist - (double)min_coll_dists;
        const double Step = (double)K * (double)0.015625f;
        CollDistRamp[K] = (float)(Diff * Step + (double)min_coll_dists);
    }

    // Top and Above stay unrounded on the stack for the later terms.
    const double Top = Dd + (double)max_coll_dist;
    friction_dist = (float)Top;

    const double Above = Dd * (double)0.3f + Top;
    keeper_dist = (float)Above;
    speed_after_keeper_dist = (float)std::sqrt((Above - (double)min_coll_dists) * (double)19.62f);

    distance_keepers_safety = (float)(Dd * (double)0.01f);
    max_distance_for_friction = (float)(Dd * (double)2.5f + Top);
    max_distance_for_impact_system = (float)(Dd * (double)20.0f + Top);
    min_vertical_speed_at_collision = (float)(Dd + Dd);
    mindist_change_force_dist = (float)((double)min_coll_dists * (double)0.1f);
}
