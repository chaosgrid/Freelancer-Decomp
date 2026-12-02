// IAction and ActionDB, the registry of ship actions, with the launch timing constants. The
// actions themselves are private to Common (Objects/LaneAction.h, Objects/LaunchAction.h).
//
// Implemented in Objects/common_actiondb.cpp.
//
// Retail: Common.dll, classes IAction and ActionDB.

#pragma once

#include "Exports.h"
#include "Csys.h"
#include "PhySys.h" // PhySys::Controller
#include "PubAI.h" // pub::AI::DirectiveCallback (CLaunchAction base)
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

// ============================================================================
// IAction — abstract action interface (ActionDB items) (0x27720)
// ============================================================================

// Retail ??_7IAction@@6B@ (.rdata:0639bf6c): [0] get_id (.text:0629ff10), [1] update =
// MSVCRT purecall (.text:06391fb0), [2] scalar deleting dtor (.text:06287780).
struct COMMON_API IAction
{
    IAction();
    IAction(IAction const& other);
    IAction& operator=(IAction const& other);

    static void* operator new(size_t size);
    static void operator delete(void* ptr);

    // Slot 0. .text:0629ff10: returns "" (.rdata:063997b0).
    virtual char const* GetID() const;  // retail: get_id

    // Slot 1, pure. ActionDB::update() calls it every tick; false removes the action.
    // LaneAction, CLaunchAction and CJumpInAction override it.
    virtual bool Update(float dt) = 0;

    // Slot 2.
    virtual ~IAction();

    // +0x04: ActionDB's singly-linked list link (ActionDB::add 0629ff3b, remove 0629fff7 /
    // 062a0007, update 0629ff66, find 062a0048, free 062a00d2). Zeroed by the ctor, copied by
    // the copy ctor and operator=.
    IAction* m_Next;
};

static_assert(sizeof(IAction) == 0x08, "IAction sizeof 0x08");
static_assert(offsetof(IAction, m_Next) == 0x04, "IAction+0x04 Next");

// ActionDB — singly-linked list of actions attached to ships/objects (0x3ff30)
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

    IAction* m_Head; // +0x00
    IAction* m_Tail; // +0x04
};

static_assert(sizeof(ActionDB) == 0x08, "ActionDB sizeof 0x08");
static_assert(offsetof(ActionDB, m_Head) == 0x00, "ActionDB+0x00 Head");
static_assert(offsetof(ActionDB, m_Tail) == 0x04, "ActionDB+0x04 Tail");

// Retail exports these two as namespace-scope constants (`3MB` == `float const`):
//   ?launch_coast_time@LaunchActionVars@@3MB  .rdata:0639e568  0.5f   (ordinal 3235)
//   ?launch_decel_time@LaunchActionVars@@3MB  .rdata:0639e564  2.5f   (ordinal 3236)
// CLaunchAction's Start/update/Step read them from .rdata (062b0103, 062b02b0/02b6,
// 062b05ca..062b0614).
namespace LaunchActionVars
{
    extern COMMON_API float const LAUNCH_COAST_TIME;  // retail: launch_coast_time
    extern COMMON_API float const LAUNCH_DECEL_TIME;  // retail: launch_decel_time
}
