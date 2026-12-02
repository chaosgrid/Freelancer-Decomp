// ISave, retail's abstract writer of a saved character file. The save-game writer of
// Server.dll implements it; Common's reputation code writes its section through it.
//
// Retail: Server.dll, class ISave.

#pragma once

#include <cstdio>

// ---------------------------------------------------------------------------
// ISave -- retail's abstract writer base (vtable .rdata:06d6b5c0, all purecall).
//
// No virtual destructor: retail's table has exactly seven slots and none of them
// is a destructor. Adding one here would insert a slot retail does not have, so
// the one place that owns a writer owns it by value.
//
// A struct, not a class: Server's RTTI names it .?AUISave@@, and Common.dll's
// export ?Save@Reputation@@YAXPAUISave@@@Z takes `struct ISave *`. This is the
// only declaration; Common.dll's Reputation::Save includes this header.
// ---------------------------------------------------------------------------
struct ISave {
public:
    virtual FILE* GetFile() const = 0;                                  // +0x00
    virtual void WriteSection(char const* name) = 0;                    // +0x04
    virtual void WriteFloat(char const* key, float value) = 0;          // +0x08
    virtual void WriteUInt(char const* key, unsigned int value) = 0;    // +0x0c
    virtual void WriteInt(char const* key, int value) = 0;              // +0x10
    virtual void WriteString(char const* key, char const* value) = 0;   // +0x14
    virtual void WriteLine(char const* text) = 0;                       // +0x18

protected:
    ~ISave() {}   // non-virtual and protected: retail has no destructor slot.
};
