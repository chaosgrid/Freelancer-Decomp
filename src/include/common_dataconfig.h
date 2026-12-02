// DataConfig: the loader that reads the [Data] section of freelancer.ini and starts up all the
// game data tables of Common.dll.
//
// startup takes the ini path, the client-companion factory (null on the server) and a progress
// callback (ProgressCB) that freelancer.exe implements; shutdown releases the tables. Defined in
// src/Common/Core/common_dataconfig.cpp.
//
// Retail: Common.dll, namespace DataConfig.

#pragma once

#include "common_exports.h"

// DataConfig -- defined in common_dataconfig.cpp.
namespace Archetype
{
    struct ICliObjFactory;
}

// DataConfig::startup 0x06308e60 / shutdown 0x06309850
// ?startup@DataConfig@@YAHPBDPAUICliObjFactory@Archetype@@PAUProgressCB@1@@Z
// ?shutdown@DataConfig@@YAXXZ
// ProgressCB is nested in DataConfig (mangle @1). ICliObjFactory / ICliObj nested in Archetype.
namespace DataConfig
{
    // RTTI .?AUProgressCB@DataConfig@@. startup (Common.dll 0x06308f38..0x06308f52) calls
    // slot 0, thiscall, with each [Data] value string when the pointer is non-null; a nonzero
    // EAX aborts the scan and startup returns 1. The only retail implementation is
    // Freelancer.exe's DataConfigPump (vftable 0x005e6ab8 = {LAB_005b1fe0}, one slot).
    struct CProgressCB  // retail: ProgressCB
    {
        virtual int OnProgress(char const* valueString) = 0; // +0x00
    };

    // retail: startup
    COMMON_API int __cdecl Startup(char const* iniPath, Archetype::ICliObjFactory* factory,
                        CProgressCB* progress);
    COMMON_API void __cdecl Shutdown();  // retail: shutdown
}
