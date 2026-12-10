// Helpers shared by the translation units that make up the mindist code: the phantom hand-over
// of a mindist, and the hull-key insertion that IVP_Mindist_Manager and IVP_Complex_Mindist both
// call.
//
// Private to ivp_mindist.cpp, ivp_mindist_manager.cpp and ivp_complex_mindist.cpp.
//
// Retail: Common.dll (Ipion physics), IVP_Mindist_Manager.

#pragma once

#include "ivp_mindist.h"
#include "IVP/ivp_phantom.h"

namespace
{
    // Unless already in the phantom set, set is_in_phantom_set and
    // HALFSPACE_DISABLED_TRUE and hand the mindist to each object's phantom
    // that exists, object 0 first.
    void IVP_AddMindistToPhantoms(IVP_Ledge_Mindist* M)
    {
        if ((M->StateFlags & IVP_Mindist_Base::PHANTOM_SET_MASK) != 0)
            return;
        M->StateFlags = (M->StateFlags & ~(IVP_Mindist_Base::PHANTOM_SET_MASK | IVP_Mindist_Base::HALFSPACE_DISABLED_MASK))
                        | IVP_Mindist_Base::PHANTOM_SET_TRUE | IVP_Mindist_Base::HALFSPACE_DISABLED_TRUE;
        for (int32_t I = 0; I < 2; ++I)
        {
            IVP_Controller_Phantom* const Phantom = M->synapse[I].l_obj->controller_phantom;
            if (Phantom != nullptr)
                Phantom->mindist_entered_volume(M);
        }
    }

    // If in the phantom set, clear is_in_phantom_set and the half-space bits
    // and take the mindist out of each object's phantom that exists.
    void IVP_RemoveMindistFromPhantoms(IVP_Ledge_Mindist* M)
    {
        if ((M->StateFlags & IVP_Mindist_Base::PHANTOM_SET_MASK) == 0)
            return;
        M->StateFlags &= ~(IVP_Mindist_Base::PHANTOM_SET_MASK | IVP_Mindist_Base::HALFSPACE_DISABLED_MASK);
        for (int32_t I = 0; I < 2; ++I)
        {
            IVP_Controller_Phantom* const Phantom = M->synapse[I].l_obj->controller_phantom;
            if (Phantom != nullptr)
                Phantom->mindist_left_volume(M);
        }
    }
}

// ---------------------------------------------------------------------------
// The insert half of the library's insert_hull_mindist.
// Per synapse: key = float(hull_manager.AccumulatedDeltaA + slack), inserted
// into the hull pool. No spread is written (unlike
// IVP_RefreshHullKeysAndSpread).
// ---------------------------------------------------------------------------
inline void IVP_InsertHullMindistKeys(IVP_Ledge_Mindist* M, float SlackA, float SlackB)
{
    M->StateFlags = (M->StateFlags & ~IVP_Mindist_Base::STATUS_MASK) | IVP_Mindist_Base::STATUS_HULL;
    for (int32_t I = 0; I < 2; ++I)
    {
        IVP_Synapse_Real* const Syn = &M->synapse[I];
        IVP_Hull_Manager& Hull = Syn->l_obj->hull_manager;
        const float Key = (float)((double)(Hull.AccumulatedDeltaA) + ((I == 0) ? SlackA : SlackB));
        Syn->HullPoolSlot = Hull.PoolInsert(static_cast<IVP_Listener_Hull*>(Syn), Key);
    }
}

// ---------------------------------------------------------------------------
// The library's insert_hull_mindist. The twin of IVP_DistributeHullSlack,
// except that the "other" side of the two early branches gets 1e-10f instead
// of 0, and it ends in IVP_InsertHullMindistKeys instead of
// IVP_RefreshHullKeysAndSpread. Callers: insert_lazy_mindist,
// recalc_exact_mindist and the recursive mindist.
// ---------------------------------------------------------------------------
inline void IVP_InsertHullMindist(IVP_Ledge_Mindist* M, float Slack)
{
    IVP_Real_Object* const ObjA = M->synapse[0].l_obj;
    IVP_Real_Object* const ObjB = M->synapse[1].l_obj;

    if ((ObjA->flags & IVP_Real_Object::MOVEMENT_MOVING_MASK) == 0)
    {
        IVP_InsertHullMindistKeys(M, 1.0e-10f, Slack);
        return;
    }
    if ((ObjB->flags & IVP_Real_Object::MOVEMENT_MOVING_MASK) == 0)
    {
        IVP_InsertHullMindistKeys(M, Slack, 1.0e-10f);
        return;
    }

    const IVP_Core* const CoreA = ObjA->core;
    const IVP_Core* const CoreB = ObjB->core;
    const double ExtentA = ((double)(CoreA->MaxSurfaceRotSpeed) + CoreA->CurrentSpeed) + 1.0e-10f;
    const double ExtentB = ((double)(CoreB->MaxSurfaceRotSpeed) + CoreB->CurrentSpeed) + 1.0e-10f;
    const float WeightA = (float)(ExtentB * 0.1f + ExtentA);
    const double WeightB = ExtentA * 0.1f + ExtentB;
    const double ScaleExt = (double)(Slack) / (WeightB + WeightA);
    const float Scale = (float)(ScaleExt);
    const float SlackB = (float)(ScaleExt * WeightB);
    const float SlackA = (float)((double)(Scale) * WeightA);
    IVP_InsertHullMindistKeys(M, SlackA, SlackB);
}
