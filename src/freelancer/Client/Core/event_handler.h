// EventHandler (retail Event::Handler), the base a class inherits to receive KeyMap command ids
// through the command registry (hud_command_dispatch.h).
//
// The base has a single pure virtual, the event callback OnEvent(MsgId); the registry calls it
// and stops at the first handler that returns true. The destructor is not virtual. The face
// sits wherever the derived class puts it (TypeSelect +0x7c, MasterWin +0x80); the registry
// stores the face's address, so AsHudCmdHandler() is `this` of the face.
//
// Retail: freelancer.exe, Client\Interface\KeyMap.cpp (RTTI .?AVHandler@Event@@).

#pragma once

#include "Space/HUD/hud_command_dispatch.h"

// The registry is DAT_0067c3a4. The base vftable 0x005cbed8 has a single slot (_purecall): the
// event callback, thiscall RET 4, which FUN_00576410 calls as vt[0](MsgId) and stops at the
// first true. FUN_00576010 (the destructor) is called directly by every derived dtor (e.g.
// TypeSelect, UIPage::MasterWin, the main command handler's atexit).

class EventHandler
{
public:
    // slot 0 -- handle MsgId; true consumes it.
    virtual bool OnEvent(unsigned MsgId) = 0;

    FHudCmdHandler* AsHudCmdHandler()
    {
        return this;
    }

    // FUN_005760d0 (thiscall, RET 4) -- add (MsgId, this) to the registry.
    void RegisterEvent(unsigned MsgId);

    // FUN_005760f0 (thiscall, RET 4) -- drop this handler's entries for MsgId.
    void UnregisterEvent(unsigned MsgId);

    // FUN_00576190 (thiscall) -- drop every entry of this handler.
    void UnregisterAllEvents();

protected:
    EventHandler()
    {
    }

    // FUN_00576010 -- vftable back to 0x005cbed8, FUN_00577c30(this), erase every registration
    // (freeing an emptied tree), FUN_005762f0(this, 0).
    ~EventHandler();

private:
    EventHandler(EventHandler const&) = delete;
    EventHandler& operator=(EventHandler const&) = delete;

public:
    // FUN_005762f0 — cancel stack DAT_0067c270: skip the first Skip entries holding Handler and
    // unlink every later one.
    void RemoveCancelHandler(int Skip);

    // FUN_00576360 — EventHandler::RemoveCancelHandler(Handler, Skip), then push Handler on the cancel stack;
    // USER_CANCEL (0xf) in mode 1 pops it and calls its slot 0 with 0x10 (FUN_00576410 tail).
    void PushCancelHandler(int Skip);
};
