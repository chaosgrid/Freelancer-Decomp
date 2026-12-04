// Helpers shared by the Idea source files (common_*idea.cpp), in namespace CmnIdea.
//
// Consumers write `using namespace CmnIdea;` after their includes.
//
// Port-only: none of these helpers is a retail function of its own.

#pragma once

#include "Common/INIReader.h"     // Vector
#include "Common/IObjInspectImpl.h"   // IObjInspect, IObjRW, ObjRwFromWatchable
#include "Common/AISteer.h" // GetInterceptClearanceOfIface
#include "Port/BitCast.h"       // BitCast: float constants given by their bit pattern
#include "AI/AISteerInternal.h"  // the free AI geometry functions

namespace CmnIdea
{
    // MoveIdea::SetPosition/SetWatchObject/Commit and SplineMoveIdea::SetContext/Commit
    // reach `*(BaseIdea::Context + 0xc)` (the IBehaviorManager's PathfindManager) and
    // write m_AvoidExcludeID and m_CachedTargetPosition in it. Retail dereferences both
    // levels unguarded (e.g. 062d584e/062d5865), and so do they.

    // BaseIdea::Handle is the owning SystemManager: retail reaches m_SelfTarget
    // (`[this+8] + 0x14fc`) and Thrust (`[this+8] + 0x18`) with plain ADDs and never
    // tests Handle.
}
