// Helpers shared by the translation units that make up the mindist code: the phantom hand-over
// of a mindist, and the hull-key insertion that IVP_Mindist_Manager and IVP_Complex_Mindist both
// call.
//
// Private to ivp_mindist.cpp, ivp_mindist_manager.cpp and ivp_complex_mindist.cpp.
//
// Retail: Common.dll (Ipion physics), FUN_06350310 / FUN_06350350 / FUN_063501f0 / FUN_06350250.

#pragma once

#include "ivp_mindist.h"
#include "../ivp_physics/ivp_phantom.h" // IVP_Controller_Phantom (06350310 / 06350350)

namespace
{
    // FUN_06350310, cdecl: unless StateFlags & 0xc00 already, set
    // flags = (flags & 0xfffdf7ff) | 0x10400 and hand the mindist to each
    // object's phantom (+0x1c) that exists, object 0 first.
    void IVP_AddMindistToPhantoms(IVP_Ledge_Mindist* M)
    {
        if ((M->StateFlags & 0xc00u) != 0)
            return;
        M->StateFlags = (M->StateFlags & 0xfffdf7ffu) | 0x10400u;
        for (int32_t I = 0; I < 2; ++I)
        {
            IVP_Controller_Phantom* const Phantom = M->synapse[I].l_obj->controller_phantom;
            if (Phantom != nullptr)
                Phantom->mindist_entered_volume(M); // FUN_06344400
        }
    }

    // FUN_06350350, cdecl: if StateFlags & 0xc00, clear 0x30c00 and take the
    // mindist out of each object's phantom that exists.
    void IVP_RemoveMindistFromPhantoms(IVP_Ledge_Mindist* M)
    {
        if ((M->StateFlags & 0xc00u) == 0)
            return;
        M->StateFlags &= 0xfffcf3ffu;
        for (int32_t I = 0; I < 2; ++I)
        {
            IVP_Controller_Phantom* const Phantom = M->synapse[I].l_obj->controller_phantom;
            if (Phantom != nullptr)
                Phantom->mindist_left_volume(M); // FUN_06344580
        }
    }
}

// ---------------------------------------------------------------------------
// FUN_063501f0, cdecl -- the insert half of the library's insert_hull_mindist.
// Per synapse: key = float(hull_manager.AccumulatedDeltaA (object+0x5c) +
// slack), inserted into the hull pool (object+0x64). No spread is written
// (unlike 06350050).
// ---------------------------------------------------------------------------
inline void IVP_InsertHullMindistKeys(IVP_Ledge_Mindist* M, float SlackA, float SlackB)
{
    M->StateFlags = (M->StateFlags & 0xffd7ffffu) | 0x140000u;
    for (int32_t I = 0; I < 2; ++I)
    {
        IVP_Synapse_Real* const Syn = &M->synapse[I];
        IVP_Hull_Manager& Hull = Syn->l_obj->hull_manager;
        const float Key = (float)((double)(Hull.AccumulatedDeltaA) + ((I == 0) ? SlackA : SlackB));
        Syn->HullPoolSlot = Hull.PoolInsert(static_cast<IVP_Listener_Hull*>(Syn), Key);
    }
}

// ---------------------------------------------------------------------------
// FUN_06350250, cdecl -- the library's insert_hull_mindist. The twin of
// IVP_DistributeHullSlack (06350140), except that the "other" side of the two
// early branches gets 1e-10f (`PUSH 0x2edbe6ff`) instead of 0, and it ends in
// 063501f0 instead of 06350050. Callers: insert_lazy_mindist 0634eb8a,
// recalc_exact_mindist 06350515, and the recursive mindist (063627ea, 063629xx).
// ---------------------------------------------------------------------------
inline void IVP_InsertHullMindist(IVP_Ledge_Mindist* M, float Slack)
{
    IVP_Real_Object* const ObjA = M->synapse[0].l_obj;
    IVP_Real_Object* const ObjB = M->synapse[1].l_obj;

    if ((ObjA->flags & 7u) == 0)
    {
        IVP_InsertHullMindistKeys(M, 1.0e-10f, Slack);
        return;
    }
    if ((ObjB->flags & 7u) == 0)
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
