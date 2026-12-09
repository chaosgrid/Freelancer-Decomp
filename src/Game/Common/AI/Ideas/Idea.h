// The base of the AI idea classes, CBaseIdea, the small ideas CStopIdea, CAfterburnerIdea and
// CIdleIdea, and DirectionPicker, the weighted direction draw of CDodgeIdea and
// CBreakAwayIdea. CMoveIdea, CMatchThrottle2Idea, CFaceIdea, CSplineMoveIdea, CDodgeIdea,
// CBreakAwayIdea and CDodgeMissileIdea have their own headers beside this one.
//
// Every behavior (Behavior.h) embeds ideas as its low-level steps: CMoveIdea flies toward a
// point, CFaceIdea turns the ship, and so on. A behavior binds each idea with SetContext and
// calls its Update while the idea is in use.
//
// Retail: Common.dll, class BaseIdea and its subclasses.

#pragma once

#include "Common/Exports.h"
#include "Common/Csys.h"
#include "Common/Watchable.h"
#include "Common/INIReader.h"

#include <cstddef>

class SystemManager;
struct IObjRW;
class IBehaviorManager;

// What an idea's Update reports to the behavior that ticks it.
enum IdeaResult
{
    IDEA_RESULT_RUNNING = 0,    // still moving or turning
    IDEA_RESULT_DONE = 1,       // the target point, direction or facing is reached
    IDEA_RESULT_FAILED = 2,     // the watched target is gone, or the throttle gate refused
    IDEA_RESULT_NO_TARGET = 3,  // no object bound, or no target set
};

// The base of every idea. SetContext binds it to the ship's object, its SystemManager and the
// behavior manager; Update steers for one tick; Commit ends the manoeuvre. Ideas are always
// members of a behavior and never deleted through this class, so it has no virtual destructor.
class CBaseIdea  // retail: BaseIdea
{
public:
    CBaseIdea();

    // Binds the idea; false when inObject or inHandle is null.
    virtual bool SetContext(IObjRW* inObject, SystemManager* inHandle, IBehaviorManager* inContext);

    // Steers for one tick and returns an IdeaResult.
    virtual int Update(float deltaTime) = 0;

    // Does nothing here. CMatchThrottle2Idea overrides it to follow the watched ship's cruise;
    // the follow behaviors call it with their tick time.
    virtual void SyncCruise(float deltaTime) { (void)deltaTime; }

    // A number that identifies the idea class.
    virtual short GetKind() const = 0;

    // Ends the manoeuvre, usually by zeroing what Update set on the ThrustManager.
    virtual void Commit() = 0;

    // Returns false. Nothing calls it.
    virtual bool Slot5(void* arg1, void* arg2) { (void)arg1; (void)arg2; return false; }

    // Gives the PathfindManager the id of the object its avoidance leaves out. Nothing is
    // tested for null.
    void PublishTargetID(unsigned int id);

    IBehaviorManager* GetContext() const { return m_Context; }

protected:
    IObjRW* m_Object;            // the ship's object, set by SetContext
    SystemManager* m_Handle;      // the ship's SystemManager, set by SetContext; the ideas
                                // never test it for null
    IBehaviorManager* m_Context;    // set by SetContext. The original's constructors leave it
                                   // uninitialised; here it starts null. The ideas reach its
                                   // PathfindManager without testing either pointer.
    unsigned char m_Attached;         // 1 once SetContext has succeeded
};

// The idea that does nothing; CMoveIdea runs one for MOVE_STOP_IDEA.
class CStopIdea : public CBaseIdea  // retail: StopIdea
{
public:
    CStopIdea();

    // Succeeds without storing anything.
    bool SetContext(IObjRW* inObject, SystemManager* inHandle, IBehaviorManager* inContext) override;

    // Returns IDEA_RESULT_RUNNING.
    int Update(float deltaTime) override;

    short GetKind() const override { return 2; }

    void Commit() override {}
};

// Holds the afterburner on and the engine throttle at full.
class CAfterburnerIdea : public CBaseIdea  // retail: AfterburnerIdea
{
public:
    CAfterburnerIdea();

    // Afterburner on and engine throttle at full while an object is bound.
    int Update(float deltaTime) override;

    short GetKind() const override { return 2; }

    // Switches the afterburner off.
    void Commit() override;
};

// Holds the ship at rest. IdleBehavior and DelayBehavior embed one.
class CIdleIdea : public CBaseIdea  // retail: IdleIdea
{
public:
    CIdleIdea();

    // Both throttles, the axis throttle and the nudge at zero, no strafe, afterburner off.
    int Update(float deltaTime) override;

    short GetKind() const override { return 0x12; }

    void Commit() override {}
};

// The direction GenericWeightedPick draws, kept in DirectionPicker::LastDirection, in the order
// of SetWeights(left, right, up, down). 0 before the first draw.
enum DodgeDirection
{
    DODGE_DIR_LEFT = 1,
    DODGE_DIR_RIGHT = 2,
    DODGE_DIR_UP = 3,
    DODGE_DIR_DOWN = 4,
};

// The weighted direction draw of CDodgeIdea and CBreakAwayIdea: four weights, the direction
// drawn last, and the object the manoeuvre reacts to. In the original it is the second base
// class of both ideas.
struct DirectionPicker
{
    DirectionPicker();

    // Watches the object, or nothing for null, and sets AlongWatchedHeading.
    void SetWatchObject(IObjRW const* object);

    // The four weights, from the behavior's ...DirectionWeightLeft, Right, Up and Down
    // personality keys.
    void SetWeights(float left, float right, float up, float down);

    // The DodgeDirection drawn last, 0 before the first draw. GenericWeightedPick never draws
    // it twice in a row.
    int LastDirection;
    // The odds of left, right, up and down; all 1 until SetWeights.
    float WeightLeft;
    float WeightRight;
    float WeightUp;
    float WeightDown;
    BaseWatcher Watcher;        // the object the manoeuvre reacts to
    unsigned char AlongWatchedHeading; // set: aim along the watched object's forward (CDodgeIdea:
                                        // also match its speed); clear: the opposite way
};
