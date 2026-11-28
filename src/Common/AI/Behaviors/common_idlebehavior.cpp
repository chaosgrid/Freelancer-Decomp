// The Idle behavior: holds the ship idle; each tick only runs an IdleIdea.
//
// The class is declared in common_idlebehavior.h.
//
// Retail: Common.dll, class IdleBehavior.

#include "AI/Behaviors/common_idlebehavior.h"

// FUN_062cd530 (vtable .rdata:0639fc5c).
IdleBehavior::IdleBehavior(int InTypeId)
    : Behavior(InTypeId)
    , Watcher2c()   // FUN_062d9b10, IdleIdea's ctor
{
}

// Scalar deleting FUN_062c7090 (shared by 7 vtables) only chains to ~Behavior; no
// IdleBehavior-specific cleanup.
IdleBehavior::~IdleBehavior()
{
}

// Slot 1, LAB_062cd590. The idea is bound only when BindContext (FUN_062d2090) succeeds.
bool IdleBehavior::SetContext(IObjRW* Param1, IBehaviorManager* Param2, SystemManager* Param3)
{
    bool const bOk = BindContext(Param1, Param2, Param3);
    if (bOk)
        Watcher2c.SetContext(OwnerContext, SysMgr, Param2);
    return bOk;
}

// Slot 3, LAB_062cd5d0: jumps to Behavior's slot 3 (FUN_062d20d0).
void IdleBehavior::ResetTickState()
{
    Behavior::OnEngage();
}

// Slot 4, FUN_062cd5e0.
void IdleBehavior::Disengage()
{
    Watcher2c.Commit();     // IdleIdea's Commit is a bare RET
    Behavior::OnDisengage();
}

// Slot 5, LAB_062ce3c0.
int IdleBehavior::SetModeFromFlags()
{
    int const Mode = (bDisabled != 0) ? 3 : 1;
    Readiness = Mode;
    return Mode;
}

// Slot 7, FUN_062cd600.
int IdleBehavior::Update()
{
    if (OwnerContext == nullptr)
    {
        UpdateResult = kBehaviorUpdateAborted;
        return UpdateResult;
    }

    // Result discarded.
    Watcher2c.Update(DeltaTime);

    UpdateResult = kBehaviorUpdateRunning;
    return UpdateResult;
}

// Slot 10, LAB_062cd630 -- ICF-shared with FormationBehavior::OnApplyDirective; reproduced as
// its own method rather than a cast to that unrelated type.
bool IdleBehavior::RequestFlag()
{
    StateFlags = static_cast<unsigned char>(StateFlags | kBehaviorFlagDirectiveAccepted);
    return true;
}

