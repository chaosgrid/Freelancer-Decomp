// ISave, retail's abstract writer of a saved character file. The save-game writer of
// Server.dll implements it; Common's reputation code writes its section through it.
//
// Retail: Server.dll, class ISave.

#pragma once

#include <cstdio>

// The abstract writer base; every method is pure. As in the original it has no
// virtual destructor, so the one place that owns a writer owns it by value.
//
// A struct, because Common.dll's export Reputation::Save takes `struct ISave *`.
// This is the only declaration; Common.dll's Reputation::Save includes this header.
struct ISave {
public:
    virtual FILE* GetFile() const = 0;
    virtual void WriteSection(char const* name) = 0;
    virtual void WriteFloat(char const* key, float value) = 0;
    virtual void WriteUInt(char const* key, unsigned int value) = 0;
    virtual void WriteInt(char const* key, int value) = 0;
    virtual void WriteString(char const* key, char const* value) = 0;
    virtual void WriteLine(char const* text) = 0;

protected:
    ~ISave() {}   // non-virtual and protected, as in the original.
};
