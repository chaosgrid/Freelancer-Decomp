// CFreeFlightBehavior: the AI behavior for unescorted free-roam flight, a CGotoBehavior with a
// few overrides.
//
// Unique among the behaviors in being a two-level chain, CFreeFlightBehavior : CGotoBehavior :
// CBehavior.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class FreeFlightBehavior.

#pragma once

#include "Common/Exports.h"
#include "GotoBehavior.h"

#include <cstddef>

class CFreeFlightBehavior : public CGotoBehavior  // retail: FreeFlightBehavior
{
public:
    // The argument is the behavior type id (19, "FreeFlight"), forwarded to CGotoBehavior.
    explicit CFreeFlightBehavior(int inTypeID);
    ~CFreeFlightBehavior() override;

    void OnEngage() override;
    void OnDisengage() override;
    EvaluateResult Evaluate(unsigned int context) override;
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;
    void EngageEngine(bool on) override;

    // The original has one own byte here that OnEngage clears and nothing reads; it is left
    // out.
};
