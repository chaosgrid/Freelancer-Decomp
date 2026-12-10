// IAction and ActionDB, the registry of ship actions, with the launch timing constants. The
// actions themselves are private to Common (Objects/LaneAction.h, Objects/LaunchAction.h).
//
// Implemented in Objects/ActionDB.cpp.
//
// Retail: Common.dll, classes IAction and ActionDB.

#pragma once

#include "Exports.h"
#include "Csys.h"
#include "PhySys.h" // PhySys::Controller
#include "PubAI.h" // pub::AI::CDirectiveCallback (CLaunchAction base)
#include "Watchable.h" // BaseWatcher

#include <cstddef>
#include <vector>

struct CObject;
struct CEqObj;
struct CShip;
struct CSimple;
struct IObjRW;
struct IObjInspect;
class CEquip;

// IAction: an action in an ActionDB list. Update() runs every frame; false removes the action.
struct COMMON_API IAction
{
    IAction();
    IAction(IAction const& other);
    IAction& operator=(IAction const& other);

    static void* operator new(size_t size);
    static void operator delete(void* ptr);

    // The base returns an empty string.
    virtual char const* GetID() const;  // retail: get_id

    // ActionDB::Update() calls it every frame; false removes the action.
    // LaneAction, CLaunchAction and CJumpInAction override it.
    virtual bool Update(float dt) = 0;

    virtual ~IAction();

    // ActionDB's singly-linked list link. Zeroed by the constructor, copied by the copy
    // constructor and operator=.
    IAction* Next;
};

// ActionDB: singly-linked list of the actions attached to a ship or other object.
struct COMMON_API ActionDB
{
public:
    ActionDB();
    ~ActionDB();
    ActionDB& operator=(ActionDB const& other);

    void Add(IAction* action);  // retail: add
    void Update(float dt);  // retail: update
    bool Remove(IAction* action);  // retail: remove
    IAction* Find(char const* name) const;  // retail: find
    int GetActionCount() const;  // retail: get_action_count
    void Free();  // retail: free

private:
    IAction* m_Head;
    IAction* m_Tail;
};

// Exported launch timing constants: the coast time (0.5) and the deceleration time (2.5).
// CLaunchAction's Start, Update and Step read them.
namespace LaunchActionVars
{
    extern COMMON_API float const LAUNCH_COAST_TIME;  // retail: launch_coast_time
    extern COMMON_API float const LAUNCH_DECEL_TIME;  // retail: launch_decel_time
}
