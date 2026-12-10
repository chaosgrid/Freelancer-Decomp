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

private:
    // CFreeFlightBehavior's one own byte. OnEngage clears it; nothing reads it.
    unsigned char m_Flag3fc;
};
