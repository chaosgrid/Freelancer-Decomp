// The AI state graph records (IStateGraph) and the pub::m_StateGraph lookups over state_graph.db.
//
// Implemented in AI/common_pubstategraph.cpp. See docs/re/common.md (m_StateGraph).
//
// Retail: Common.dll, pub::m_StateGraph.

#pragma once

#include "common_exports.h"

// ---------------------------------------------------------------------------
// pub::m_StateGraph — FUN_062df5d0 / FUN_062df7a0 / DAT_063fca18+DAT_063fca1c.
// Record stride 0x72c: Id + Type + Name[0x40] + float[21][21].
// ---------------------------------------------------------------------------
enum
{
    STATE_GRAPH_BEHAVIORS = 0x15,
    STATE_GRAPH_NAME_CHARS = 0x40
};

struct IStateGraph
{
    int id;
    int type;
    char name[STATE_GRAPH_NAME_CHARS];
    float weights[STATE_GRAPH_BEHAVIORS][STATE_GRAPH_BEHAVIORS];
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
        void __cdecl LoadFromFile(char const* path);
        void __cdecl Free();
        COMMON_API void __cdecl RefreshStateGraph();  // retail: refresh_state_graph
        // retail: get_state_graph
        COMMON_API int __cdecl GetStateGraph(char const* name, Type graphType);
        // retail: get_state_graph
        COMMON_API int __cdecl GetStateGraph(int graphID, Type graphType);
        // retail: get_state_graph_internal
        COMMON_API IStateGraph const* __cdecl GetStateGraphInternal(int graphID);
    }
}
