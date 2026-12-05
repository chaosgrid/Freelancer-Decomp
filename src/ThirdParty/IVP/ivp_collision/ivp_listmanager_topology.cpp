// Implementation of ivp_listmanager_topology.h: the IVP_ListManager topology (union-find split of
// connected cores) and the contact-axis energy split, with the friction system's constructor,
// context list and core registration members and the pair-record find-or-create chain.
//
// Retail: Common.dll (Ipion physics), IVP_Friction_System (06355200..06356660).

// FUN_06355c10 and FUN_063562d0 are in ivp_contact_frame.cpp.

#include "ivp_listmanager_topology.h"
#include "../ivp_physics/ivp_real_object.h"
#include "../ivp_physics/ivp_environment.h"
#include "../ivp_utility/ivp_math.h"    // IVP_U_Matrix3::vmult/vimult
#include "ivp_compact_ledge.h" // IVP_Compact_Edge::GetCompactLedge
#include "../ivp_utility/ivp_core_trap.h"
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "../ivp_physics/ivp_cluster_manager.h" // IVP_Cluster_Manager::fire_event_friction_deleted (0634b140)

// Types and helpers local to this file.
namespace
{
    // The event FUN_06355200 builds on its own stack (frame offset +0x10 after
    // the four pushes) and hands to the collision listeners. Only these fields
    // are written (06355261-06355284); retail leaves the rest as stack
    // contents, the port zeroes them. The block at +0x0c is what +0x04 points
    // at. PORT-LOCAL name (Ipion: an IVP_Event_Friction with its contact
    // situation embedded).
    struct FIVP_ContactPointDeletedEvent
    {
        IVP_Environment* Environment;           // +0x00
        void* Situation;                        // +0x04: = &SituationBlock
        IVP_Contact_Point* ContactPoint;   // +0x08
        uint8_t SituationBlock[0x30];           // +0x0c: not written here
        IVP_Real_Object* Objects[2];            // +0x3c / +0x40
        void* CompactEdges[2];                  // +0x44 / +0x48: Synapse1.edge / Synapse2.edge
    };
} // namespace

// ---------------------------------------------------------------------
// FUN_06355200, the contact point's destructor body (called from FUN_06355490
// before operator delete). Releases each feature's ledge through
// surface_manager slot 8, fires FUN_0634cfe0 and, for each object with flag
// 0x2000, FUN_0634b140 -- both on Synapse1.l_obj's environment -- then unlinks both
// embedded list nodes (undoing IVP_Contact_Point's ctor insert).
// ---------------------------------------------------------------------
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

    if ((Object1->flags & 0x2000u) != 0)
    {
        Environment->cluster_manager->fire_event_friction_deleted(Object1, &Event); // 0634b140
    }
    if ((Object2->flags & 0x2000u) != 0)
    {
        Environment->cluster_manager->fire_event_friction_deleted(Object2, &Event); // 0634b140
    }

    // Node #1 (Synapse1, +0x08) from Synapse1.l_obj->mindist_list.
    if (Synapse1.next != nullptr)
        Synapse1.next->prev = Synapse1.prev;

    if (Synapse1.prev != nullptr)
        Synapse1.prev->next = Synapse1.next;
    else
        this->Synapse1.l_obj->mindist_list = Synapse1.next;

    // Node #2 (Synapse2, +0x1c) from Synapse2.l_obj->mindist_list.
    if (Synapse2.next != nullptr)
        Synapse2.next->prev = Synapse2.prev;

    if (Synapse2.prev != nullptr)
        Synapse2.prev->next = Synapse2.next;
    else
        this->Synapse2.l_obj->mindist_list = Synapse2.next;
}

// ---------------------------------------------------------------------------
// FUN_063557e0
// ---------------------------------------------------------------------------
// Same four phases as IVP_Simulation_Unit::find_disconnected_core, keyed by
// CorePairEntries. Phases 3/4 iterate backward and overwrite the running
// result on every match (no early exit), so with 3+ disconnected groups the
// returned core differs from a forward-first-mismatch search.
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
    // (ivp_mindist.h, operator_new(0xc) at .text:063558fd).
    IVP_Friction_Info_For_Core* IVP_FindFrictionInfo(IVP_Core* Core, IVP_ListManager* FrictionSystem)
    {
        return Core->find_object_hash_entry(static_cast<unsigned>(reinterpret_cast<uintptr_t>(FrictionSystem)));
    }
} // namespace

// ---------------------------------------------------------------------------
// FUN_06355890
// ---------------------------------------------------------------------------
// The ListManager twin of IVP_Simulation_Unit::split_off_core_group, using the
// same IVP_Core object-hash-entry calls as IVP_MergeRegisteredCores
// (later in this file). Retail's outer goto-loop (`JMP LAB_063558ae`)
// is the for(;;):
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
//      (`vtbl[6](1)`, :06355b39 for NewManager, :06355b8a for Manager -- the
//      caller's own friction system).
//
// DEVIATION (retail double free): both underfull branches call
// release_object_hash_entry(H) (FUN_06347d50: unregister, Clear, delete) and
// then run Clear + delete on H a second time. The port releases once.
void IVP_ListManager::SplitOffCoreGroup(IVP_Core* TargetMaster)
{
    for (;;)
    {
        // operator_new(0x4c) + FUN_0634b600.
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
                Core->register_object_hash_entry(Handle); // FUN_06347c80
            }
            else if (IVP_Core_UnionFindGetFather(Core) == TargetMaster)
            {
                UnregisterCore(Core);
                NewManager->RegisterCore(Core);

                // Direct key overwrite (:06355958), not the unregister/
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

                // Retail's assert (:063559ed): walk the whole dist list for
                // Node and trap with a null store when it is absent.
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

                RemoveCtx(Node);    // FUN_0634b8d0
                NewManager->InsertCtx(Node); // FUN_0634b9a0

                if (KinHandleUnderManager != nullptr)
                {
                    KinHandleUnderManager->FrDists.RemoveElement(Node); // FUN_06355310
                    KinHandleUnderNewManager->FrDists.Add(Node);        // FUN_063556b0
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

            if (NewManagerHandle->FrDists.n_elems == 0) // FUN_06355370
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

        // FUN_063557e0 on Manager; none -> done, else loop.
        IVP_Core* NextDisconnected = FindDisconnectedCore();
        if (NextDisconnected == nullptr)
            return;
        TargetMaster = NextDisconnected;
    }
}

// LAB_06355bb0 is slot 3 of the friction system's vtable (.rdata:063a54d4):
// IVP_ListManager::reset_time in ivp_friction_solver.cpp.

// ---------------------------------------------------------------------------
// FUN_06355c80
// ---------------------------------------------------------------------------
void IVP_ListManager::TickAllCorePairBudgets()
{
    for (int i = CorePairEntries.Len() - 1; i >= 0; --i)
        CorePairEntries.ElementAt(i)->TickBudget();
}

// ---------------------------------------------------------------------------
// FUN_06355ca0
// ---------------------------------------------------------------------------
void IVP_ListManager::ClearAllCorePairBudgets()
{
    for (int i = CorePairEntries.Len() - 1; i >= 0; --i)
        CorePairEntries.ElementAt(i)->IntegratedAntiEnergy = 0;
}

// ---------------------------------------------------------------------------
// FUN_06355cc0
// ---------------------------------------------------------------------------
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

    // FUN_063561c0 returns a float, so the two float updates below round like
    // the x87.
    const float Consumed = ComputeAndApplyContactAxisImpulse(ScaledBudgetF);

    Env->contact_axis_energy_sum += Consumed; // IVP_Environment+0x68
    IntegratedAntiEnergy -= Consumed;
}

// ---------------------------------------------------------------------------
// FUN_06355d20. Everything on the x87 stack.
// ---------------------------------------------------------------------------
double IVP_SolveContactAxisRoot(float A, float B, float C, float D)
{
    const double Sum = (double)(B) + C;
    const double Inner = (double)(A) * A - ((double)(D) + D) * Sum;
    const double Root = A - std::sqrt(std::fabs(Inner));
    return Root * (1.0 / Sum);
}

// ---------------------------------------------------------------------------
// FUN_06355d60, cdecl. float(X*X*C) is spilled into E's argument slot and
// read back; everything else stays on the x87 stack. 0.5f is DAT_063a5460.
// ---------------------------------------------------------------------------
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
// FUN_06355db0, thiscall on the 0x6c-byte scratch, RET 8.
// ---------------------------------------------------------------------------
//   1. A kinematic CoreB argument ((Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) or (Flags & IVP_CORE_PINNED)) is
//      swapped into CoreA (+0x60).
//   2. LinearAxis = normalised (CY.Speed - CX.Speed) (FUN_06347e90),
//      LinearSpeed = its length.
//   3-4. SpinSpeed = length of the normalised world spin delta
//      (MWorldFCore vmult RotSpeed, FUN_06348580).
//   5. SpinAxisA = CX vimult delta; SpinAxisB = CY vimult -delta
//      (FUN_06366010).
//   6. Per side, the length of RotInertia * axis; below 1e-10f (DAT_063a53d8)
//      or unordered, both the length and its inverse slot become 1.0f.
//   7. Masses / inverse masses; a kinematic CX takes CY's scaled by
//      10000.0f / 1e-4f (DAT_063a565c / DAT_063a547c), and so do its
//      rotational length slots.
void IVP_PairContactAxisSetup::Populate(IVP_Core* CoreA, IVP_Core* CoreB)
{
    constexpr float kLengthEpsilon = 1e-10f; // DAT_063a53d8 (0x2edbe6ff)
    constexpr float kNegOne = -1.0f;         // DAT_063a5498
    constexpr float kTenThousand = 10000.0f; // DAT_063a565c
    constexpr float kSmallScale = 1e-4f;     // DAT_063a547c (0x38d1b717)

    // Step 1. Retail tests `AL & 0xc` and `AH & 0x3` separately.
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

    // Step 5. The negation is a multiply by DAT_063a5498 (-1.0f).
    IVP_U_Point SpinAxisX{};
    CX->MWorldFCore.vimult(&SpinDelta, &SpinAxisX);
    SpinDelta.k[0] = SpinDelta.k[0] * kNegOne;
    SpinDelta.k[1] = SpinDelta.k[1] * kNegOne;
    SpinDelta.k[2] = SpinDelta.k[2] * kNegOne;
    IVP_U_Point SpinAxisY{};
    CY->MWorldFCore.vimult(&SpinDelta, &SpinAxisY);
    SpinAxisA[0] = SpinAxisX.k[0]; SpinAxisA[1] = SpinAxisX.k[1]; SpinAxisA[2] = SpinAxisX.k[2];
    SpinAxisB[0] = SpinAxisY.k[0]; SpinAxisB[1] = SpinAxisY.k[1]; SpinAxisB[2] = SpinAxisY.k[2];

    // Step 6. The weighted components are floats; L (FUN_06347e60) stays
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
// FUN_06356000. The sum uses the unrounded second result.
// ---------------------------------------------------------------------------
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
// FUN_06356050, thiscall on the scratch, RET 4. Only CX (+0x60) is gated on
// (Flags & IVP_CORE_PHYSICAL_UNMOVEABLE); the CY block always runs.
// ---------------------------------------------------------------------------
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

    // The linear axis is negated in place (DAT_063a5498 = -1.0f).
    LinearAxis[0] = LinearAxis[0] * -1.0f;
    LinearAxis[1] = LinearAxis[1] * -1.0f;
    LinearAxis[2] = LinearAxis[2] * -1.0f;

    IVP_Core* CoreB = this->CoreB;
    // Unlike X, X2 is spilled as float.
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
// FUN_063561c0
// ---------------------------------------------------------------------------
float IVP_ListManager_CorePairEntry::ComputeAndApplyContactAxisImpulse(float Budget)
{
    constexpr float kEnergyEpsilon = 1e-10f; // DAT_063a53d8
    constexpr float kBudgetCapFraction = 0.1f; // DAT_063a5464 (CD CC CC 3D)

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
        return 0.0f; // DAT_063a53d4

    Setup.ApplyImpulses(Budget / EnergySum);
    return Budget;
}

// Helpers local to this file.
namespace
{
    // ---------------------------------------------------------------------
    // The pair-record (IVP_Contact_Point) find-or-create chain that
    // FUN_06356bc0 (try_to_generate_managed_friction) uses: FUN_0635a900,
    // FUN_0635a950, with the match check FUN_06356810 / FUN_06356740.
    // ---------------------------------------------------------------------

    // FUN_06356740: thiscall(this = one record side's node, Record+8 or
    // Record+0x1c; arg = one of the mindist's synapse slots). The node's kind
    // byte (node+0xE, the low byte of Synapse1.status/Synapse2.status) is read as a SIGNED
    // int8_t and compared with the slot's shape type, then:
    //   0 (Vertex): same owning ledge AND same start point index.
    //   1 (Edge): same edge, or the node's opposite edge is the slot's.
    //   2 (Face): same owning triangle.
    //   3: always matches.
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
            // The library's CORE trap (:063567e7), then returns 0.
            IVP_CoreTrap();
            return false;
        }
    }

    // FUN_06356810: thiscall(this = Record, arg = Mindist). Tries BOTH
    // orientations (a record's sides follow the StateFlags bit 0x100 active at
    // construction); object identity and both side features must agree.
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

    // DAT_0658ab1c is IVP_Mindist_Settings+0x10c (friction_dist), not a clock.

    // FUN_0635a900. Walks ObjectA->mindist_list (IVP_Real_Object+0x28) for an
    // existing record of this pair. List entries are NODE pointers (record+0x08
    // or record+0x1c), mapped back to the record by the node's self-relative
    // int16 Delta at node+0xC. A candidate with the right object but a failing
    // feature check is skipped and the walk continues (:0635a930).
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

    // FUN_063539d0 is IVP_Contact_Point's constructor (ivp_contact_point.cpp).

} // namespace -- IVP_FindOrCreatePairRecord has external linkage

    // FUN_0635a950. *OutTag: 0 = found existing, 1 = newly created.
    IVP_Contact_Point* IVP_FindOrCreatePairRecord(IVP_Ledge_Mindist* Mindist, int32_t* OutTag)
    {
        IVP_Contact_Point* Existing = IVP_FindExistingPairRecord(Mindist);
        if (Existing != nullptr)
        {
            *OutTag = 0;
            return Existing;
        }

        IVP_Contact_Point* Fresh = new IVP_Contact_Point(Mindist); // operator_new(0x74) + FUN_063539d0
        *OutTag = 1;
        return Fresh;
    }

// ---------------------------------------------------------------------
// IVP_ListManager (the friction system; layout in ivp_mindist.h).
// ---------------------------------------------------------------------

// FUN_0634b600, RET 4. Vtables: system 063a54c8 (+0x00), static handle
// 063a5500 (+0x08), energy handle 063a54e4 (+0x10); the handles' back
// pointers (+0x0c, +0x14) = this.
//   `AND [+0x44],0xffffff00` clears only the low byte (union_find_necessary
//     is an 8-bit bit-field, so the port does the same).
//   +0x18..+0x1f, +0x40 and +0x48 are not written.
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

    // FUN_0634b9a0.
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

    // FUN_0634b8d0.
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

    // FUN_06355770. Loose match: each search core must equal either of the
    // entry's cores.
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

    // FUN_06356280: exact match in either order; count is the unsigned word at
    // +0x36, walked from the last element down.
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

    // FUN_0634b900. Retail returns 063556b0's EAX (= Ctx); no caller
    // (063555e5, 06356d33, 06356e84) reads it.
    void IVP_ListManager::FindOrAttachCorePairEntry(IVP_Contact_Point* Ctx)
    {
        IVP_Core* CoreA = Ctx->Synapse1.l_obj->core;
        IVP_Core* CoreB = Ctx->Synapse2.l_obj->core;

        IVP_ListManager_CorePairEntry* Entry = FindCorePairEntry(CoreA, CoreB);
        if (Entry == nullptr)
        {
            // operator_new(0x30) + FUN_06356240, added via FUN_063556e0.
            Entry = new IVP_ListManager_CorePairEntry();
            Entry->CoreA = CoreA;
            Entry->CoreB = CoreB;
            CorePairEntries.Add(Entry);
        }

        Entry->AttachedCtx.Add(Ctx); // FUN_063556b0
    }

    // FUN_0634b9d0, RET 4. Kinematic cores (Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) are only added to
    // RegisteredCores; RegisterCoreCallCount counts both paths.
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

    // FUN_0634ba50, RET 4. Retail's removals are inline: when Core is absent
    // it still decrements and shifts from index -1 (see
    // IVP_U_Vector::RemoveElement's divergence note). Controllers are detached
    // in the reverse order of RegisterCore.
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

    // FUN_0634b850. Removes Dist from its core-pair entry's AttachedCtx and,
    // when that was the last one, removes and deletes the entry. Returns 1 if
    // the entry was destroyed (RemoveDistFromSystem, FUN_06355490, tests it;
    // MergeFrom discards it). A missing entry is retail's assert trap
    // (:0634b87a), reproduced.
    int IVP_ListManager::RetirePairRecordBookkeeping(IVP_Contact_Point* Dist)
    {
        IVP_Core* CoreA = Dist->Synapse1.l_obj->core;
        IVP_Core* CoreB = Dist->Synapse2.l_obj->core;
        IVP_ListManager_CorePairEntry* Entry = FindCorePairEntry(CoreA, CoreB);
        if (Entry == nullptr)
        {
            IVP_CoreTrap();
        }

        Entry->AttachedCtx.RemoveElement(Dist);   // FUN_06355310
        if (Entry->AttachedCtx.n_elems != 0)      // FUN_06355370
            return 0;

        CorePairEntries.RemoveElement(Entry);     // FUN_06355710
        if (Entry != nullptr)
        {
            Entry->AttachedCtx.Clear();           // FUN_063449d0
            delete Entry;                         // FUN_06391d5a
        }
        return 1;
    }

    // The per-core record moved here is IVP_Friction_Info_For_Core
    // (ivp_mindist.h): FrDists at +0x00, the owning system at +0x08.

    // FUN_063555b0's Phase 2. For every Core in Other->RegisteredCores
    // (backward), its hash entries under Other and Target (retail's redundant
    // third lookup at :0635562a is not reproduced; it cannot differ):
    //   - Core already has a Target entry: move every FrDist across one at a
    //     time, backward, and release the empty Other entry. Core's
    //     registrations are left untouched (:06355669 skips them).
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

    // FUN_063555b0, RET 4.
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

        // Deleting destructor (slot 6), null-tested.
        delete Other;
    }
