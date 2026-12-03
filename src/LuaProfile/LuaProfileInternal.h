// Declarations private to luaprofile.dll: object and descriptor sizes, component and inner
// interface names, and the aggregation descriptor layout.
//
// The ABI that other modules see is src/include/LuaProfile/LuaProfile.h; the implementation is in
// LuaProfile.cpp.
//
// Retail: luaprofile.dll.

#pragma once

#include "LuaProfile/LuaProfile.h"

static const unsigned long LUA_OBJECT_SIZE = 0x28;
static const unsigned long AGG_DESC_SIZE = 0x14;
static const unsigned long FACTORY_SIZE = 0xC;
static const unsigned int REGISTER_PRIORITY = 0x40000000;

static const char g_ComponentName[] = "ILua";
static const unsigned int IID_COMPONENT_FACTORY_BYTES = 23;

static const char g_InnerILua[] = "ILua";
static const char g_InnerProfileParser[] = "IProfileParser";
static const char g_InnerAggregate[] = "IAggregateComponent";

// AGGDESC size 0x14 overlay. Same offsets as DACOM.h Faggdesc14; +8 is outer
// IUnknown* (not an IID string). +0x10 Extra is not read.
struct FLuaAggDesc
{
    unsigned long size;
    const char* name;
    IDAComponent* outer;
    IDAComponent** innerOut;
    void* extra;
};

static_assert(sizeof(FLuaAggDesc) == AGG_DESC_SIZE, "retail AGGDESC size 0x14");
static_assert(sizeof(Iids::g_ComponentFactory) == IID_COMPONENT_FACTORY_BYTES, "cmpsb ECX=0x17");
static_assert(sizeof(g_ComponentName) == 5, "ILua + NUL");

struct SectionHandle
{
    SectionHandle* next;
    int luaRef;
};

static_assert(sizeof(SectionHandle) == 8, "section handle extent");
