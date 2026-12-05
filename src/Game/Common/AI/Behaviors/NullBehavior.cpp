// The Null behavior (type 0): the no-op placeholder used when a ship has no behavior to run.
//
// The class is declared in NullBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class NullBehavior.

#include "NullBehavior.h"

// Retail has no dedicated ctor: the id-0 factory FUN_062d16d0 does `operator new(0x2c)`,
// FUN_062d2020 with the type id, and installs the vtable (063a0244) inline. This constructor
// stands in for that sequence.
CNullBehavior::CNullBehavior(int inTypeID)
    : CBehavior(inTypeID)
{
    // The initialiser values are FUN_062d2020's own: +0x0c = 2, +0x10 = 1, the rest zero.
}

// Slot 0 is FUN_062c7090, the scalar deleting dtor shared by 7 vtables; no class-specific
// cleanup.
CNullBehavior::~CNullBehavior()
{
}

// Slot 1, LAB_062d76a0: unconditionally succeeds and touches nothing, unlike every sibling.
bool CNullBehavior::SetContext(IObjRW* /*param1*/, IBehaviorManager* /*param2*/, SystemManager* /*Param3*/)
{
    return true;
}

// Slot 7, ICF-folded with Archetype::Solar::get_class_type.
int CNullBehavior::Update()
{
    return BEHAVIOR_UPDATE_FINISHED;
}
