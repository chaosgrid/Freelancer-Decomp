// ILua and IProfileParser: the Lua interface and the profile-parser interface of luaprofile.dll,
// shared with dacom's native INI parser, with the tagged value they pass.
//
// FLuaTaggedValue is a tag plus a union; tag 9 carries a String, and the inactive union bytes are
// outside the contract.
//
// Retail: luaprofile.dll.

#pragma once

#include "DACOM/DACOM.h"


// Tag 9 carries String; inactive union bytes are outside the source-level contract.
struct FLuaTaggedValue
{
    unsigned int Tag;
    unsigned int Unused;
    union
    {
        char* String;
        unsigned int UInt;
        int IntValue;
        float FloatValue;
        double Number;
        __int64 LongLong;
    } Payload;
};

// The Lua interface: InvokeGlobal calls a Lua global by name.
struct ILua : IDAComponent
{
    virtual Genresult DACOM_API InvokeGlobal(const char* name, FLuaTaggedValue* outValue,
                                             int argc, FLuaTaggedValue* const* argv) = 0;
};

typedef int(DACOM_API* SectionEnumCallback)(void* parser, const char* name, void* context);

// LoadFile and EnumerateSections apply to both INI sections and Lua global tables.
struct IProfileParser : IDAComponent
{
    // The only flags value OpenSection answers; any other gives null.
    enum : unsigned int
    {
        OPEN_SECTION_FLAGS = 3
    };

    virtual Genresult DACOM_API LoadFile(const char* path, unsigned int flags) = 0;
    virtual int DACOM_API EnumerateSections(SectionEnumCallback callback, void* context) = 0;
    virtual void* DACOM_API OpenSection(const char* name, unsigned int flags) = 0;
    virtual int DACOM_API CloseSection(void* handle) = 0;
    virtual int DACOM_API ReadLine(void* handle, int index, char* buffer,
                                   unsigned int bufferSize) = 0;
    virtual int DACOM_API GetString(void* handle, const char* key, char* buffer,
                                    unsigned int bufferSize) = 0;
};
