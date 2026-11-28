// The AI state graph records (IStateGraph) and the pub::StateGraph lookups over state_graph.db.
//
// Implemented in AI/common_pubstategraph.cpp. See docs/re/common.md (StateGraph).
//
// Retail: Common.dll, pub::StateGraph.

#pragma once

#include "common_exports.h"

// ---------------------------------------------------------------------------
// pub::StateGraph — FUN_062df5d0 / FUN_062df7a0 / DAT_063fca18+DAT_063fca1c.
// Record stride 0x72c: Id + Type + Name[0x40] + float[21][21].
// ---------------------------------------------------------------------------
enum
{
    kStateGraphBehaviors = 0x15,
    kStateGraphNameChars = 0x40
};

struct IStateGraph
{
    int Id;
    int Type;
    char Name[kStateGraphNameChars];
    float Weights[kStateGraphBehaviors][kStateGraphBehaviors];
};

namespace pub
{
    namespace StateGraph
    {
        enum Type
        {
            LEADER = 0,
            ESCORT = 1
        };

        // Not exported by retail (see the FUN_062df5d0 / FUN_062df7a0 note above).
        void __cdecl LoadFromFile(char const* Path);
        void __cdecl Free();
        COMMON_API void __cdecl refresh_state_graph();
        COMMON_API int __cdecl get_state_graph(char const* Name, Type GraphType);
        COMMON_API int __cdecl get_state_graph(int GraphId, Type GraphType);
        COMMON_API IStateGraph const* __cdecl get_state_graph_internal(int GraphId);
    }
}
