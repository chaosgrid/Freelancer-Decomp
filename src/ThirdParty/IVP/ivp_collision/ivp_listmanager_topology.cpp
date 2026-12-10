// Implementation of ivp_listmanager_topology.h: the IVP_ListManager topology (union-find split of
// connected cores) and the contact-axis energy split, with the friction system's constructor,
// context list and core registration members and the pair-record find-or-create chain.
//
// Retail: Common.dll (Ipion physics), IVP_Friction_System.

#include "ivp_listmanager_topology.h"
#include "../ivp_physics/ivp_real_object.h"
#include "../ivp_physics/ivp_environment.h"
#include "../ivp_utility/ivp_math.h"
#include "ivp_compact_ledge.h"
#include "../ivp_utility/ivp_core_trap.h"
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "../ivp_physics/ivp_cluster_manager.h"

// Types and helpers local to this file.
namespace
{
    // The event UnlinkFromObjects builds on its own stack and hands to the
    // collision listeners. Only these fields are written; the original leaves
    // the rest as stack contents, here they start at zero. Situation points
    // at SituationBlock. The original name is not known (Ipion: an
    // IVP_Event_Friction with its contact situation embedded).
    struct FIVP_ContactPointDeletedEvent
    {
        IVP_Environment* Environment;
        void* Situation;                        // = &SituationBlock
        IVP_Contact_Point* ContactPoint;
        uint8_t SituationBlock[0x30];           // Not written here.
        IVP_Real_Object* Objects[2];
        void* CompactEdges[2];                  // Synapse1.edge / Synapse2.edge
    };
} // namespace

// ---------------------------------------------------------------------
// The contact point's destructor body (called from RemoveDistFromSystem
// before operator delete). Releases each feature's ledge through
// surface_manager->remove_reference_to_ledge, fires notify_friction_deleted
// and, for each object with flag 0x2000, fire_event_friction_deleted -- both
// on Synapse1.l_obj's environment -- then unlinks both embedded list nodes
// (undoing IVP_Contact_Point's constructor insert).
// ---------------------------------------------------------------------
// Retail: 0x06355200
void IVP_Contact_Point::UnlinkFromObjects()
{
    IVP_Real_Object* Object1 = this->Synapse1.l_obj;
    IVP_Real_Object* Object2 = this->Synapse2.l_obj;
    IVP_Environment* Environment = Object1->environment;

    Object1->surface_manager->remove_reference_to_ledge(
        Synapse1.edge->GetCompactLedge());
    Object2->surface_manager->remove_reference_to_ledge(
        Synapse2.edge->GetCompactLedge());

    FIVP_ContactPointDeletedEvent Event;
    std::memset(&Event, 0, sizeof(Event));
    Event.Environment = Environment;
    Event.Situation = Event.SituationBlock;
    Event.ContactPoint = this;
    Event.Objects[0] = Object1;
    Event.Objects[1] = Object2;
    Event.CompactEdges[0] = Synapse1.edge;
    Event.CompactEdges[1] = Synapse2.edge;

    Environment->notify_friction_deleted(&Event);

    if ((Object1->flags & IVP_Real_Object::COLLISION_LISTENER_EXISTS) != 0)
    {
        Environment->cluster_manager->fire_event_friction_deleted(Object1, &Event);
    }
    if ((Object2->flags & IVP_Real_Object::COLLISION_LISTENER_EXISTS) != 0)
    {
        Environment->cluster_manager->fire_event_friction_deleted(Object2, &Event);
    }

    // Node #1 (Synapse1) from Synapse1.l_obj->mindist_list.
    if (Synapse1.next != nullptr)
        Synapse1.next->prev = Synapse1.prev;

    if (Synapse1.prev != nullptr)
        Synapse1.prev->next = Synapse1.next;
    else
        this->Synapse1.l_obj->mindist_list = Synapse1.next;

    // Node #2 (Synapse2) from Synapse2.l_obj->mindist_list.
    if (Synapse2.next != nullptr)
        Synapse2.next->prev = Synapse2.prev;

    if (Synapse2.prev != nullptr)
        Synapse2.prev->next = Synapse2.next;
    else
        this->Synapse2.l_obj->mindist_list = Synapse2.next;
}

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// Same four phases as IVP_Simulation_Unit::find_disconnected_core, keyed by
// CorePairEntries. Phases 3/4 iterate backward and overwrite the running
// result on every match (no early exit), so with 3+ disconnected groups the
// returned core differs from a forward-first-mismatch search.
// Retail: 0x063557e0
IVP_Core* IVP_ListManager::FindDisconnectedCore()
{
    // Phase 1: reset union-find over every registered Core.
    for (int i = RegisteredCores.Len() - 1; i >= 0; --i)
        RegisteredCores.ElementAt(i)->MergedCoreWhichReplacedIt = nullptr;

    // Phase 2: rebuild groups from CorePairEntries, skipping entries with a
    // kinematic side (Flags & IVP_CORE_PHYSICAL_UNMOVEABLE).
    for (int i = CorePairEntries.Len() - 1; i >= 0; --i)
    {
        IVP_ListManager_CorePairEntry* Entry = CorePairEntries.ElementAt(i);
        IVP_Core* CoreA = Entry->CoreA;
        IVP_Core* CoreB = Entry->CoreB;
        if ((CoreA->Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) != 0)
            continue;
        if ((CoreB->Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) != 0)
            continue;

        IVP_Core* MasterA = IVP_Core_UnionFindGetFather(CoreA);
        IVP_Core* MasterB = IVP_Core_UnionFindGetFather(CoreB);
        if (MasterA != MasterB)
            MasterB->MergedCoreWhichReplacedIt = MasterA;
    }

    // Phase 3: reference master = master of the lowest-index non-kinematic
    // registered Core.
    IVP_Core* ReferenceMaster = nullptr;
    for (int i = RegisteredCores.Len() - 1; i >= 0; --i)
    {
        IVP_Core* Core = RegisteredCores.ElementAt(i);
        if ((Core->Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) == 0)
            ReferenceMaster = IVP_Core_UnionFindGetFather(Core);
    }

    // Phase 4: any non-kinematic Core whose master differs.
    IVP_Core* Disconnected = nullptr;
    for (int i = RegisteredCores.Len() - 1; i >= 0; --i)
    {
        IVP_Core* Core = RegisteredCores.ElementAt(i);
        if ((Core->Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) != 0)
            continue;
        IVP_Core* Master = IVP_Core_UnionFindGetFather(Core);
        if (Master != ReferenceMaster)
            Disconnected = Master;
    }
    return Disconnected;
}

// Helpers local to this file.
namespace
{
    // The per-core record of a friction system is IVP_Friction_Info_For_Core
    // (ivp_mindist.h).
    IVP_Friction_Info_For_Core* IVP_FindFrictionInfo(IVP_Core* Core, IVP_ListManager* FrictionSystem)
    {
        return Core->find_object_hash_entry(static_cast<unsigned>(reinterpret_cast<uintptr_t>(FrictionSystem)));
    }
} // namespace

// ---------------------------------------------------------------------------
// The ListManager twin of IVP_Simulation_Unit::split_off_core_group, using the
// same IVP_Core object-hash-entry calls as IVP_MergeRegisteredCores
// (later in this file). The outer loop:
//   1. NewManager = new IVP_ListManager(Manager->Environment).
//   2. For every Core in Manager->RegisteredCores: a kinematic Core gets a
//      fresh IVP_Friction_Info_For_Core keyed on NewManager and is registered
//      there too (it can be tracked by both managers); otherwise a Core of
//      TargetMaster's group moves to NewManager and its hash entry is re-keyed
//      in place.
//   3. For every CorePairEntry whose (post-kinematic-normalized) side
//      resolves to TargetMaster's group: move the entry itself from
//      Manager->CorePairEntries to NewManager->CorePairEntries, and for each
//      of its AttachedCtx pair-records, move it from Manager's Ctx list to
//      NewManager's (RemoveCtx/InsertCtx) and, if the pair straddles a
//      kinematic Core, move the record between that Core's two hash
//      entries too.
//   4. Cleanup pass: any kinematic Core left with an EMPTY hash entry under
//      either manager gets that entry released and is unregistered from
//      that specific manager.
//   5. If both managers still have >= 2 RegisterCore calls, look for a further
//      disconnected group in Manager and loop with it; otherwise the underfull
//      manager's sole core releases its record and that manager is deleted
//      (for Manager, the caller's own friction system).
//
// DEVIATION (double free in the original): both underfull branches call
// release_object_hash_entry(H) (unregister, Clear, delete) and then run
// Clear + delete on H a second time. Here H is released once.
// Retail: 0x06355890
void IVP_ListManager::SplitOffCoreGroup(IVP_Core* TargetMaster)
{
    for (;;)
    {
        IVP_ListManager* NewManager = new IVP_ListManager(Environment);

        // Step 2: move/register Cores.
        for (int i = RegisteredCores.Len() - 1; i >= 0; --i)
        {
            IVP_Core* Core = RegisteredCores.ElementAt(i);

            if ((Core->Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) != 0)
            {
                // Kinematic: tracked on NewManager too, regardless of group
                // (it never enters the union-find graph).
                IVP_Friction_Info_For_Core* Handle = new IVP_Friction_Info_For_Core();
                Handle->FrictionSystem = NewManager;
                NewManager->RegisterCore(Core);
                Core->register_object_hash_entry(Handle);
            }
            else if (IVP_Core_UnionFindGetFather(Core) == TargetMaster)
            {
                UnregisterCore(Core);
                NewManager->RegisterCore(Core);

                // Direct key overwrite, not the unregister/
                // rewrite/register IVP_MergeRegisteredCores uses.
                IVP_FindFrictionInfo(Core, this)->FrictionSystem = NewManager;
            }
        }

        // Step 3: move CorePairEntries of TargetMaster's group and their
        // attached records.
        for (int i = CorePairEntries.Len() - 1; i >= 0; --i)
        {
            IVP_ListManager_CorePairEntry* Entry = CorePairEntries.ElementAt(i);
            IVP_Core* PickA = Entry->CoreA;
            IVP_Core* PickB = Entry->CoreB;

            // PickA ends up as the non-kinematic union-find probe.
            bool EitherKinematic = false;
            IVP_Core* KinematicSide = nullptr;
            if ((PickA->Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) != 0)
            {
                EitherKinematic = true;
                KinematicSide = PickA;
                std::swap(PickA, PickB); // PickA (probe) = old PickB
            }
            else if ((PickB->Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) != 0)
            {
                EitherKinematic = true;
                KinematicSide = PickB;
            }

            IVP_Friction_Info_For_Core* KinHandleUnderManager = nullptr;
            IVP_Friction_Info_For_Core* KinHandleUnderNewManager = nullptr;
            if (EitherKinematic)
            {
                KinHandleUnderManager = IVP_FindFrictionInfo(KinematicSide, this);
                KinHandleUnderNewManager = IVP_FindFrictionInfo(KinematicSide, NewManager);
            }

            if (IVP_Core_UnionFindGetFather(PickA) != TargetMaster)
                continue;

            CorePairEntries.RemoveElement(Entry);
            NewManager->CorePairEntries.Add(Entry);

            for (int j = Entry->AttachedCtx.Len() - 1; j >= 0; --j)
            {
                IVP_Contact_Point* Node = Entry->AttachedCtx.ElementAt(j);

                // The original's assert: walk the whole dist list for Node
                // and trap when it is absent.
                bool bFound = false;
                for (IVP_Contact_Point* Walk = CtxListHead; Walk != nullptr; Walk = Walk->ListManagerListNext)
                {
                    if (Walk == Node)
                        bFound = true;
                }
                if (!bFound)
                {
                    IVP_CoreTrap();
                }

                RemoveCtx(Node);
                NewManager->InsertCtx(Node);

                if (KinHandleUnderManager != nullptr)
                {
                    KinHandleUnderManager->FrDists.RemoveElement(Node);
                    KinHandleUnderNewManager->FrDists.Add(Node);
                }
            }
        }

        // Step 4: release now-empty kinematic hash entries and unregister the
        // Core from whichever manager it emptied out under.
        for (int i = RegisteredCores.Len() - 1; i >= 0; --i)
        {
            IVP_Core* Core = RegisteredCores.ElementAt(i);
            if ((Core->Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) == 0)
                continue;

            IVP_Friction_Info_For_Core* NewManagerHandle = IVP_FindFrictionInfo(Core, NewManager);
            IVP_Friction_Info_For_Core* ManagerHandle = IVP_FindFrictionInfo(Core, this);

            if (NewManagerHandle->FrDists.n_elems == 0)
            {
                Core->release_object_hash_entry(NewManagerHandle);
                NewManager->UnregisterCore(Core);
            }
            if (ManagerHandle->FrDists.n_elems == 0)
            {
                Core->release_object_hash_entry(ManagerHandle);
                UnregisterCore(Core);
            }
        }

        // Step 5. Both counts are compared as signed words.
        if (static_cast<int16_t>(NewManager->RegisterCoreCallCount) < 2)
        {
            // elems[0] is read without a count check; released once (see
            // DEVIATION above).
            IVP_Core* SoleCore = NewManager->RegisteredCores.elems[0];
            SoleCore->release_object_hash_entry(IVP_FindFrictionInfo(SoleCore, NewManager));
            delete NewManager;
            return;
        }
        if (static_cast<int16_t>(RegisterCoreCallCount) < 2)
        {
            // The same on Manager -- the caller's system.
            IVP_Core* SoleCore = RegisteredCores.elems[0];
            SoleCore->release_object_hash_entry(IVP_FindFrictionInfo(SoleCore, this));
            delete this;
            return;
        }

        // FindDisconnectedCore on Manager; none -> done, else loop.
        IVP_Core* NextDisconnected = FindDisconnectedCore();
        if (NextDisconnected == nullptr)
            return;
        TargetMaster = NextDisconnected;
    }
}

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// Retail: 0x06355c80
void IVP_ListManager::TickAllCorePairBudgets()
{
    for (int i = CorePairEntries.Len() - 1; i >= 0; --i)
        CorePairEntries.ElementAt(i)->TickBudget();
}

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// Retail: 0x06355ca0
void IVP_ListManager::ClearAllCorePairBudgets()
{
    for (int i = CorePairEntries.Len() - 1; i >= 0; --i)
        CorePairEntries.ElementAt(i)->IntegratedAntiEnergy = 0;
}

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// Retail: 0x06355cc0
void IVP_ListManager_CorePairEntry::TickBudget()
{
    IVP_Environment* Env = CoreA->Environment;
    // The product stays on the x87 stack; both stores are rounded copies.
    const double ScaledBudget = (double)(Env->integrated_energy_damp) * IntegratedAntiEnergy;
    const float ScaledBudgetF = (float)(ScaledBudget);
    IntegratedAntiEnergy = ScaledBudgetF;

    // Unrounded compare; less or unordered returns.
    if (!(ScaledBudget >= 0.0))
        return;
    if (CoreA->AxisLock != nullptr)
        return;
    if (CoreB->AxisLock != nullptr)
        return;

    // ComputeAndApplyContactAxisImpulse returns a float, so the two float
    // updates below round like the x87.
    const float Consumed = ComputeAndApplyContactAxisImpulse(ScaledBudgetF);

    Env->contact_axis_energy_sum += Consumed;
    IntegratedAntiEnergy -= Consumed;
}

// ---------------------------------------------------------------------------
// Everything on the x87 stack.
// ---------------------------------------------------------------------------
// Retail: 0x06355d20
double IVP_SolveContactAxisRoot(float A, float B, float C, float D)
{
    const double Sum = (double)(B) + C;
    const double Inner = (double)(A) * A - ((double)(D) + D) * Sum;
    const double Root = A - std::sqrt(std::fabs(Inner));
    return Root * (1.0 / Sum);
}

// ---------------------------------------------------------------------------
// float(X*X*C) is rounded to float; everything else stays on the x87 stack.
// ---------------------------------------------------------------------------
// Retail: 0x06355d60
double IVP_SolveContactAxisEnergySplit(float A, float B, float C, float D, float E)
{
    const double T = A / ((double)(D) + E);
    const double X = A - T * E;
    const float XSquaredC = (float)(X * X * C);
    const double Y = T * D;
    const double Difference = (double)(A) * A * C - Y * Y * B;
    return (Difference - XSquaredC) * 0.5f;
}

// ---------------------------------------------------------------------------
// Fills the scratch from the two cores.
// ---------------------------------------------------------------------------
//   1. A kinematic CoreB argument ((Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) or (Flags & IVP_CORE_PINNED)) is
//      swapped into CoreA.
//   2. LinearAxis = normalised (CY.Speed - CX.Speed),
//      LinearSpeed = its length.
//   3-4. SpinSpeed = length of the normalised world spin delta
//      (MWorldFCore vmult RotSpeed).
//   5. SpinAxisA = CX vimult delta; SpinAxisB = CY vimult -delta.
//   6. Per side, the length of RotInertia * axis; below 1e-10f
//      or unordered, both the length and its inverse become 1.0f.
//   7. Masses / inverse masses; a kinematic CX takes CY's scaled by
//      10000.0f / 1e-4f, and so do its rotational lengths.
// Retail: 0x06355db0
void IVP_PairContactAxisSetup::Populate(IVP_Core* CoreA, IVP_Core* CoreB)
{
    constexpr float kLengthEpsilon = 1e-10f;
    constexpr float kNegOne = -1.0f;
    constexpr float kTenThousand = 10000.0f;
    constexpr float kSmallScale = 1e-4f;

    // Step 1.
    if ((CoreB->Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) != 0 || (CoreB->Flags & IVP_CORE_PINNED) != 0)
    {
        this->CoreA = CoreB;
        this->CoreB = CoreA;
    }
    else
    {
        this->CoreA = CoreA;
        this->CoreB = CoreB;
    }
    IVP_Core* CX = this->CoreA;
    IVP_Core* CY = this->CoreB;

    // Step 2. Pad03 is not written.
    IVP_U_Point SpeedDelta{};
    SpeedDelta.k[0] = CY->Speed.x - CX->Speed.x;
    SpeedDelta.k[1] = CY->Speed.y - CX->Speed.y;
    SpeedDelta.k[2] = CY->Speed.z - CX->Speed.z;
    const double SpeedDeltaLength = SpeedDelta.real_length_plus_normize();
    LinearAxis[0] = SpeedDelta.k[0];
    LinearAxis[1] = SpeedDelta.k[1];
    LinearAxis[2] = SpeedDelta.k[2];
    LinearSpeed = (float)(SpeedDeltaLength);

    // Step 3.
    IVP_U_Point RotSpeedX{};
    RotSpeedX.set(CX->RotSpeed.x, CX->RotSpeed.y, CX->RotSpeed.z);
    IVP_U_Point RotSpeedY{};
    RotSpeedY.set(CY->RotSpeed.x, CY->RotSpeed.y, CY->RotSpeed.z);
    IVP_U_Point WorldSpinX{};
    IVP_U_Point WorldSpinY{};
    CX->MWorldFCore.vmult(&RotSpeedX, &WorldSpinX);
    CY->MWorldFCore.vmult(&RotSpeedY, &WorldSpinY);

    // Step 4.
    IVP_U_Point SpinDelta{};
    SpinDelta.k[0] = WorldSpinY.k[0] - WorldSpinX.k[0];
    SpinDelta.k[1] = WorldSpinY.k[1] - WorldSpinX.k[1];
    SpinDelta.k[2] = WorldSpinY.k[2] - WorldSpinX.k[2];
    const double SpinDeltaLength = SpinDelta.real_length_plus_normize();
    SpinSpeed = (float)(SpinDeltaLength);

    // Step 5. The negation is a multiply by -1.0f.
    IVP_U_Point SpinAxisX{};
    CX->MWorldFCore.vimult(&SpinDelta, &SpinAxisX);
    SpinDelta.k[0] = SpinDelta.k[0] * kNegOne;
    SpinDelta.k[1] = SpinDelta.k[1] * kNegOne;
    SpinDelta.k[2] = SpinDelta.k[2] * kNegOne;
    IVP_U_Point SpinAxisY{};
    CY->MWorldFCore.vimult(&SpinDelta, &SpinAxisY);
    SpinAxisA[0] = SpinAxisX.k[0]; SpinAxisA[1] = SpinAxisX.k[1]; SpinAxisA[2] = SpinAxisX.k[2];
    SpinAxisB[0] = SpinAxisY.k[0]; SpinAxisB[1] = SpinAxisY.k[1]; SpinAxisB[2] = SpinAxisY.k[2];

    // Step 6. The weighted components are floats; the length stays
    // unrounded for the compare and the inverse.
    IVP_U_Point WeightedX{};
    WeightedX.k[0] = CX->RotInertia.x * SpinAxisA[0];
    WeightedX.k[1] = CX->RotInertia.y * SpinAxisA[1];
    WeightedX.k[2] = CX->RotInertia.z * SpinAxisA[2];
    const double LengthX = WeightedX.real_length();
    AxisInertiaA = (float)(LengthX);
    if (!(LengthX >= kLengthEpsilon))
    {
        AxisInertiaA = 1.0f;
        InvAxisInertiaA = 1.0f;
    }
    else
    {
        InvAxisInertiaA = (float)(1.0 / LengthX);
    }

    IVP_U_Point WeightedY{};
    WeightedY.k[0] = SpinAxisB[0] * CY->RotInertia.x;
    WeightedY.k[1] = CY->RotInertia.y * SpinAxisB[1];
    WeightedY.k[2] = CY->RotInertia.z * SpinAxisB[2];
    const double LengthY = WeightedY.real_length();
    AxisInertiaB = (float)(LengthY);
    if (!(LengthY >= kLengthEpsilon))
    {
        AxisInertiaB = 1.0f;
        InvAxisInertiaB = 1.0f;
    }
    else
    {
        InvAxisInertiaB = (float)(1.0 / LengthY);
    }

    // Step 7.
    MassB = CY->Mass;
    InvMassB = CY->InvMass;
    if ((CX->Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) == 0 && (CX->Flags & IVP_CORE_PINNED) == 0)
    {
        MassA = CX->Mass;
        InvMassA = CX->InvMass;
    }
    else
    {
        MassA = MassB * kTenThousand;
        InvMassA = InvMassB * kSmallScale;
        AxisInertiaA = AxisInertiaB * kTenThousand;
        InvAxisInertiaA = InvAxisInertiaB * kSmallScale;
    }
}

// ---------------------------------------------------------------------------
// The sum uses the unrounded second result.
// ---------------------------------------------------------------------------
// Retail: 0x06356000
void IVP_PairContactAxisSetup::ComputeEnergies()
{
    SpinEnergy = (float)(IVP_SolveContactAxisEnergySplit(
        SpinSpeed, AxisInertiaA, AxisInertiaB, InvAxisInertiaA, InvAxisInertiaB));

    const double Result2 = IVP_SolveContactAxisEnergySplit(
        LinearSpeed, MassA, MassB, InvMassA, InvMassB);
    LinearEnergy = (float)(Result2);

    EnergySum = (float)(Result2 + SpinEnergy);
}

// ---------------------------------------------------------------------------
// Only CoreA is gated on (Flags & IVP_CORE_PHYSICAL_UNMOVEABLE); the CoreB
// block always runs.
// ---------------------------------------------------------------------------
// Retail: 0x06356050
void IVP_PairContactAxisSetup::ApplyImpulses(float Scale)
{
    // Each root's fourth argument and each result is rounded to float.
    const float Temp1 = (float)(IVP_SolveContactAxisRoot(
        SpinSpeed, InvAxisInertiaA, InvAxisInertiaB, Scale * SpinEnergy));
    const float Temp2 = (float)(IVP_SolveContactAxisRoot(
        LinearSpeed, InvMassA, InvMassB, Scale * LinearEnergy));

    IVP_Core* CoreA = this->CoreA;
    if ((CoreA->Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) == 0)
    {
        // X stays on the x87 stack.
        const double X = (double)(Temp2) * InvMassA;
        CoreA->SpeedChange.z = (float)(X * LinearAxis[2] + CoreA->SpeedChange.z);
        CoreA->SpeedChange.x = (float)(X * LinearAxis[0] + CoreA->SpeedChange.x);
        CoreA->SpeedChange.y = (float)(X * LinearAxis[1] + CoreA->SpeedChange.y);

        const double Y = (double)(Temp1) * InvAxisInertiaA;
        CoreA->RotSpeedChange.z = (float)(Y * SpinAxisA[2] + CoreA->RotSpeedChange.z);
        CoreA->RotSpeedChange.x = (float)(Y * SpinAxisA[0] + CoreA->RotSpeedChange.x);
        CoreA->RotSpeedChange.y = (float)(Y * SpinAxisA[1] + CoreA->RotSpeedChange.y);
    }

    // The linear axis is negated in place.
    LinearAxis[0] = LinearAxis[0] * -1.0f;
    LinearAxis[1] = LinearAxis[1] * -1.0f;
    LinearAxis[2] = LinearAxis[2] * -1.0f;

    IVP_Core* CoreB = this->CoreB;
    // Unlike X, X2 is rounded to float.
    const float X2 = Temp2 * InvMassB;
    CoreB->SpeedChange.z = (float)((double)(LinearAxis[2]) * X2 + CoreB->SpeedChange.z);
    CoreB->SpeedChange.x = (float)((double)(LinearAxis[0]) * X2 + CoreB->SpeedChange.x);
    CoreB->SpeedChange.y = (float)((double)(LinearAxis[1]) * X2 + CoreB->SpeedChange.y);

    const double Y2 = (double)(Temp1) * InvAxisInertiaB;
    CoreB->RotSpeedChange.z = (float)(Y2 * SpinAxisB[2] + CoreB->RotSpeedChange.z);
    CoreB->RotSpeedChange.x = (float)(Y2 * SpinAxisB[0] + CoreB->RotSpeedChange.x);
    CoreB->RotSpeedChange.y = (float)(Y2 * SpinAxisB[1] + CoreB->RotSpeedChange.y);
}

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// Retail: 0x063561c0
float IVP_ListManager_CorePairEntry::ComputeAndApplyContactAxisImpulse(float Budget)
{
    constexpr float kEnergyEpsilon = 1e-10f;
    constexpr float kBudgetCapFraction = 0.1f;

    IVP_PairContactAxisSetup Setup{};
    Setup.Populate(CoreA, CoreB);
    Setup.ComputeEnergies();

    // Cap stays unrounded; not-greater or unordered keeps the budget.
    const float EnergySum = Setup.EnergySum;
    const double Cap = (double)(EnergySum) * kBudgetCapFraction;
    if (Budget > Cap)
        Budget = (float)(Cap);

    // Less or unordered -> 0.0f.
    if (!(EnergySum >= kEnergyEpsilon))
        return 0.0f;

    Setup.ApplyImpulses(Budget / EnergySum);
    return Budget;
}

// Helpers local to this file.
namespace
{
    // ---------------------------------------------------------------------
    // The pair-record (IVP_Contact_Point) find-or-create chain that
    // try_to_generate_managed_friction uses: IVP_FindExistingPairRecord and
    // IVP_FindOrCreatePairRecord, with the match checks
    // IVP_ConfirmPairRecordMatch / IVP_CompareSideFeature.
    // ---------------------------------------------------------------------

    // Compares one record side with one of the mindist's synapses. The side's
    // kind (the low byte of Synapse1.status / Synapse2.status) is read as a
    // SIGNED int8_t and compared with the synapse's shape type, then:
    //   IVP_SYNAPSE_POINT: same owning ledge AND same start point index.
    //   IVP_SYNAPSE_EDGE: same edge, or the side's opposite edge is the synapse's.
    //   IVP_SYNAPSE_POLY: same owning triangle.
    //   IVP_SYNAPSE_BALL: always matches.
    // Retail: 0x06356740
    inline bool IVP_CompareSideFeature(uint16_t RecordSideHash, const void* RecordSideFeature, int16_t SlotShapeType, const void* SlotFeature)
    {
        const int8_t Kind = static_cast<int8_t>(RecordSideHash & 0xFF);
        if (Kind != SlotShapeType)
            return false;

        const IVP_Compact_Edge* NodeEdge = static_cast<const IVP_Compact_Edge*>(RecordSideFeature);
        const IVP_Compact_Edge* TargetEdge = static_cast<const IVP_Compact_Edge*>(SlotFeature);

        switch (Kind)
        {
        case IVP_SYNAPSE_POINT:
            return NodeEdge->GetCompactLedge() == TargetEdge->GetCompactLedge()
                && NodeEdge->GetStartPointIndex() == TargetEdge->GetStartPointIndex();
        case IVP_SYNAPSE_EDGE:
            return NodeEdge == TargetEdge || NodeEdge->GetOppositeEdge() == TargetEdge;
        case IVP_SYNAPSE_POLY:
            return NodeEdge->GetCompactTriangle() == TargetEdge->GetCompactTriangle();
        case IVP_SYNAPSE_BALL:
            return true;
        default:
            // The library's CORE trap, then returns 0.
            IVP_CoreTrap();
            return false;
        }
    }

    // Tries BOTH orientations of Record against Mindist (a record's sides follow the SYNAPSE_SORT_FLAG active at
    // construction); object identity and both side features must agree.
    // Retail: 0x06356810
    inline bool IVP_ConfirmPairRecordMatch(const IVP_Contact_Point* Record, const IVP_Ledge_Mindist* Mindist)
    {
        const IVP_Synapse_Real& SynA = Mindist->synapse[0];
        const IVP_Synapse_Real& SynB = Mindist->synapse[1];
        if (Record->Synapse1.l_obj == SynA.l_obj && Record->Synapse2.l_obj == SynB.l_obj)
        {
            if (IVP_CompareSideFeature(Record->Synapse1.status, Record->Synapse1.edge, SynA.status, SynA.edge)
             && IVP_CompareSideFeature(Record->Synapse2.status, Record->Synapse2.edge, SynB.status, SynB.edge))
                return true;
        }
        if (Record->Synapse2.l_obj == SynA.l_obj && Record->Synapse1.l_obj == SynB.l_obj)
        {
            if (IVP_CompareSideFeature(Record->Synapse2.status, Record->Synapse2.edge, SynA.status, SynA.edge)
             && IVP_CompareSideFeature(Record->Synapse1.status, Record->Synapse1.edge, SynB.status, SynB.edge))
                return true;
        }
        return false;
    }

    // Walks ObjectA->mindist_list for an existing record of this pair. List
    // entries are the records' embedded synapse nodes, mapped back to the
    // record by get_contact_point. A candidate with the right object but a
    // failing feature check is skipped and the walk continues.
    // Retail: 0x0635a900
    inline IVP_Contact_Point* IVP_FindExistingPairRecord(IVP_Ledge_Mindist* Mindist)
    {
        IVP_Real_Object* const ObjB = Mindist->synapse[1].l_obj;
        IVP_Synapse_Friction* Node = Mindist->synapse[0].l_obj->mindist_list;
        while (Node != nullptr)
        {
            IVP_Contact_Point* Record = Node->get_contact_point();
            if ((Record->Synapse1.l_obj == ObjB || Record->Synapse2.l_obj == ObjB)
                && IVP_ConfirmPairRecordMatch(Record, Mindist))
                return Record;
            Node = Node->next;
        }
        return nullptr;
    }

} // namespace -- IVP_FindOrCreatePairRecord has external linkage

    // *OutTag: 0 = found existing, 1 = newly created.
    // Retail: 0x0635a950
    IVP_Contact_Point* IVP_FindOrCreatePairRecord(IVP_Ledge_Mindist* Mindist, int32_t* OutTag)
    {
        IVP_Contact_Point* Existing = IVP_FindExistingPairRecord(Mindist);
        if (Existing != nullptr)
        {
            *OutTag = 0;
            return Existing;
        }

        IVP_Contact_Point* Fresh = new IVP_Contact_Point(Mindist);
        *OutTag = 1;
        return Fresh;
    }

// ---------------------------------------------------------------------
// IVP_ListManager (the friction system; layout in ivp_mindist.h).
// ---------------------------------------------------------------------

// StaticFsHandle and EnergyFsHandle point back at this.
// union_find_necessary is an 8-bit bit-field; clearing it clears only the low
// byte of its word, as in the original.
// Retail: 0x0634b600
IVP_ListManager::IVP_ListManager(IVP_Environment* EnvironmentIn)
    : Environment(EnvironmentIn)
    , StaticFsHandle(this)
    , EnergyFsHandle(this)
{
    CtxListHead = nullptr;
    RegisterCoreCallCount = 0;
    CtxListCount = 0;
    union_find_necessary = 0; // retail: low byte only
}

    // Retail: 0x0634b9a0
    void IVP_ListManager::InsertCtx(IVP_Contact_Point* Node)
    {
        Node->ListManagerOwner = this;
        IVP_Contact_Point* OldHead = CtxListHead;
        Node->ListManagerListPrev = nullptr;
        Node->ListManagerListNext = OldHead;
        CtxListHead = Node;
        if (OldHead != nullptr)
            OldHead->ListManagerListPrev = Node;
        ++CtxListCount;
    }

    // Retail: 0x0634b8d0
    void IVP_ListManager::RemoveCtx(IVP_Contact_Point* Node)
    {
        IVP_Contact_Point* Prev = Node->ListManagerListPrev;
        IVP_Contact_Point* Next = Node->ListManagerListNext;
        if (Next != nullptr)
            Next->ListManagerListPrev = Prev;
        --CtxListCount;
        if (Prev != nullptr)
            Prev->ListManagerListNext = Next;
        else
            CtxListHead = Next;
    }

    // Loose match: each search core must equal either of the
    // entry's cores.
    // Retail: 0x06355770
    IVP_ListManager_CorePairEntry* IVP_ListManager::FindCorePairEntry(IVP_Core* CoreA, IVP_Core* CoreB)
    {
        for (int I = CorePairEntries.Len() - 1; I >= 0; --I)
        {
            IVP_ListManager_CorePairEntry* Entry = CorePairEntries[I];
            const bool HitsA = (Entry->CoreA == CoreA || Entry->CoreB == CoreA);
            const bool HitsB = (Entry->CoreA == CoreB || Entry->CoreB == CoreB);
            if (HitsA && HitsB)
                return Entry;
        }
        return nullptr;
    }

    // Exact match in either order, walked from the last element down.
    // Retail: 0x06356280
    IVP_ListManager_CorePairEntry* IVP_ListManager::FindCorePairEntryExact(IVP_Core* KeyA, IVP_Core* KeyB)
    {
        for (int I = CorePairEntries.Len() - 1; I >= 0; --I)
        {
            IVP_ListManager_CorePairEntry* Entry = CorePairEntries[I];
            if ((Entry->CoreA == KeyA && Entry->CoreB == KeyB) || (Entry->CoreA == KeyB && Entry->CoreB == KeyA))
                return Entry;
        }
        return nullptr;
    }

    // The original returns Ctx; no caller reads it.
    // Retail: 0x0634b900
    void IVP_ListManager::FindOrAttachCorePairEntry(IVP_Contact_Point* Ctx)
    {
        IVP_Core* CoreA = Ctx->Synapse1.l_obj->core;
        IVP_Core* CoreB = Ctx->Synapse2.l_obj->core;

        IVP_ListManager_CorePairEntry* Entry = FindCorePairEntry(CoreA, CoreB);
        if (Entry == nullptr)
        {
            Entry = new IVP_ListManager_CorePairEntry();
            Entry->CoreA = CoreA;
            Entry->CoreB = CoreB;
            CorePairEntries.Add(Entry);
        }

        Entry->AttachedCtx.Add(Ctx);
    }

    // Kinematic cores (Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) are only added to
    // RegisteredCores; RegisterCoreCallCount counts both paths.
    // Retail: 0x0634b9d0
    void IVP_ListManager::RegisterCore(IVP_Core* Core)
    {
        RegisteredCores.Add(Core);

        if ((Core->Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) == 0)
        {
            RegisteredDynamicCores.Add(Core);
            Core->register_controller(&StaticFsHandle);
            Core->register_controller(this);
            Core->register_controller(&EnergyFsHandle);
        }

        ++RegisterCoreCallCount;
    }

    // When Core is absent the original still decrements and shifts from
    // index -1 (see IVP_U_Vector::RemoveElement). Controllers are detached
    // in the reverse order of RegisterCore.
    // Retail: 0x0634ba50
    void IVP_ListManager::UnregisterCore(IVP_Core* Core)
    {
        if ((Core->Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) == 0)
        {
            RegisteredDynamicCores.RemoveElement(Core);
            Core->detach_controller(&EnergyFsHandle);
            Core->detach_controller(this);
            Core->detach_controller(&StaticFsHandle);
        }

        RegisteredCores.RemoveElement(Core);
        --RegisterCoreCallCount;
    }

    // Removes Dist from its core-pair entry's AttachedCtx and, when that was
    // the last one, removes and deletes the entry. Returns 1 if the entry was
    // destroyed (RemoveDistFromSystem tests it; MergeFrom discards it). A
    // missing entry hits the original's assert trap, kept.
    // Retail: 0x0634b850
    int IVP_ListManager::RetirePairRecordBookkeeping(IVP_Contact_Point* Dist)
    {
        IVP_Core* CoreA = Dist->Synapse1.l_obj->core;
        IVP_Core* CoreB = Dist->Synapse2.l_obj->core;
        IVP_ListManager_CorePairEntry* Entry = FindCorePairEntry(CoreA, CoreB);
        if (Entry == nullptr)
        {
            IVP_CoreTrap();
        }

        Entry->AttachedCtx.RemoveElement(Dist);
        if (Entry->AttachedCtx.n_elems != 0)
            return 0;

        CorePairEntries.RemoveElement(Entry);
        if (Entry != nullptr)
        {
            Entry->AttachedCtx.Clear();
            delete Entry;
        }
        return 1;
    }

    // The per-core record moved here is IVP_Friction_Info_For_Core
    // (ivp_mindist.h): FrDists and the owning FrictionSystem.

    // MergeFrom's Phase 2. For every Core in Other->RegisteredCores
    // (backward), its hash entries under Other and Target (the original looks
    // the Other entry up a second time; that lookup cannot differ and is left
    // out):
    //   - Core already has a Target entry: move every FrDist across one at a
    //     time, backward, and release the empty Other entry. Core's
    //     registrations are left untouched.
    //   - Otherwise: re-key the Other entry to Target in place (unregister,
    //     rewrite, register) and move Core with UnregisterCore/RegisterCore.
    void IVP_MergeRegisteredCores(IVP_ListManager* Target, IVP_ListManager* Other)
    {
        for (int I = static_cast<int>(Other->RegisteredCores.n_elems) - 1; I >= 0; --I)
        {
            IVP_Core* Core = Other->RegisteredCores[I];

            IVP_Friction_Info_For_Core* OtherEntry = Core->find_object_hash_entry(static_cast<unsigned>(reinterpret_cast<uintptr_t>(Other)));
            IVP_Friction_Info_For_Core* TargetEntry = Core->find_object_hash_entry(static_cast<unsigned>(reinterpret_cast<uintptr_t>(Target)));

            if (TargetEntry != nullptr)
            {
                for (int J = static_cast<int>(OtherEntry->FrDists.n_elems) - 1; J >= 0; --J)
                {
                    IVP_Contact_Point* Elem = OtherEntry->FrDists[J];
                    TargetEntry->FrDists.Add(Elem);
                    OtherEntry->FrDists.RemoveElement(Elem);
                }
                Core->release_object_hash_entry(OtherEntry);
            }
            else
            {
                Core->unregister_object_hash_entry(OtherEntry);
                OtherEntry->FrictionSystem = Target;
                Core->register_object_hash_entry(OtherEntry);

                Other->UnregisterCore(Core);
                Target->RegisterCore(Core);
            }
        }
    }

    // Retail: 0x063555b0
    void IVP_ListManager::MergeFrom(IVP_ListManager* Other)
    {
        // Phase 1: move every node of Other's Ctx list onto `this`.
        IVP_Contact_Point* Node = Other->CtxListHead;
        while (Node != nullptr)
        {
            IVP_Contact_Point* NextNode = Node->ListManagerListNext;
            Other->RemoveCtx(Node);
            Other->RetirePairRecordBookkeeping(Node);
            this->InsertCtx(Node);
            this->FindOrAttachCorePairEntry(Node);
            Node = NextNode;
        }

        IVP_MergeRegisteredCores(this, Other);

        // Deleted through its virtual destructor.
        delete Other;
    }
