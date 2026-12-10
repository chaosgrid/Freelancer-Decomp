// DataConfig: the loader that reads the [Data] section of freelancer.ini and starts up all the
// game data tables of Common.dll.
//
// Startup takes the ini path, the client-companion factory (null on the server) and a progress
// callback (CProgressCB) that freelancer.exe implements; Shutdown releases the tables. Defined in
// src/Game/Common/Core/DataConfig.cpp.
//
// Retail: Common.dll, namespace DataConfig.

#pragma once

#include "Exports.h"

// DataConfig -- defined in DataConfig.cpp.
namespace Archetype
{
    struct ICliObjFactory;
}

namespace DataConfig
{
    // Startup calls OnProgress with each [Data] value string when the pointer is non-null; a
    // nonzero answer aborts the scan and Startup returns 1. The only implementation is
    // Freelancer.exe's CDataConfigPump.
    struct CProgressCB  // retail: ProgressCB
    {
        virtual int OnProgress(char const* valueString) = 0;
    };

    // retail: startup
    COMMON_API int __cdecl Startup(char const* iniPath, Archetype::ICliObjFactory* factory,
                        CProgressCB* progress);
    COMMON_API void __cdecl Shutdown();  // retail: shutdown
}
