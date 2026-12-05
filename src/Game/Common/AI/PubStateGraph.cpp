// pub::StateGraph: loads the AI state graphs from AI\state_graph.db and looks them up by name
// or id.
//
// A state graph is a table of weights between the behaviors, tagged as an escort or a leader
// graph. The IStateGraph record is declared in Common/PubStateGraph.h; DataConfig::Startup
// loads the file.
//
// Retail: Common.dll, Common\Ai\pubStateGraph.cpp.

#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"

#include "Common/CmnMisc.h"
#include "DACOM/CallDacomStricmp.h"

#include <cstdio>
#include <cstring>
#include <new>

extern "C"
{
    __declspec(dllimport) extern void(__cdecl* g_Fdump)(int flags, const char* fmt, ...);
}

// Types and helpers local to this file.
namespace
{
    const char g_StateGraphSource[] = "E:\\FL\\Scratch\\Source\\Common\\Ai\\pubStateGraph.cpp";
    const unsigned STATE_GRAPH_STRIDE = 0x72c;

    int g_StateGraphCount = 0;
    IStateGraph* g_StateGraphs = nullptr;

    // LAB_062df410 (static-initializer table, .data:063ea3b8) zeroes the count and the array
    // pointer and registers LAB_062df430 through atexit: at module teardown the array is
    // released and the pointer cleared; the count is left. A file-static object with that
    // destructor is the same registration.
    struct StateGraphStorageTeardown
    {
        ~StateGraphStorageTeardown()
        {
            if (g_StateGraphs != nullptr)
            {
                ::operator delete(g_StateGraphs);
                g_StateGraphs = nullptr;
            }
        }
    };
    StateGraphStorageTeardown g_StateGraphStorageTeardown;

    static_assert(sizeof(IStateGraph) == STATE_GRAPH_STRIDE, "IStateGraph stride 0x72c");
} // namespace

void __cdecl pub::StateGraph::Free()
{
    // FUN_062df7a0 (inlined at 0x062df430 / 0x062df580). The count is left as it was.
    if (g_StateGraphs != nullptr)
    {
        ::operator delete(g_StateGraphs);
        g_StateGraphs = nullptr;
    }
}

void __cdecl pub::StateGraph::LoadFromFile(char const* path)
{
    // FUN_062df5d0
    FILE* file = fopen(path, "r");
    if (file == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_StateGraphSource, 0x7d,
              "pub::StateGraph: unable to load state graph definitions");
        return;
    }

    int graphCount = 0;
    int behaviorCount = 0;
    fscanf(file, "%*s%d", &graphCount);
    fscanf(file, "%*s%d", &behaviorCount);
    if (behaviorCount != STATE_GRAPH_BEHAVIORS)
    {
        // Retail leaks the FILE here, and so does the port.
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_StateGraphSource, 0x8d,
              "pub::StateGraph: state graph definitions don't sync with current behavior list, need to re-save state_graph.ini");
        return;
    }

    // FUN_062df740: 32-bit product. The previous array is not freed here (refresh_state_graph
    // frees it first; DataConfig::init at .text:06309470 does not). VC6 operator new answers
    // null on failure. Only weights and id are initialised; +0x04..+0x47 are left as
    // allocated.
    g_StateGraphCount = graphCount;
    unsigned const bytes = (unsigned)graphCount * STATE_GRAPH_STRIDE;
    g_StateGraphs = static_cast<IStateGraph*>(::operator new(bytes, std::nothrow));
    if (g_StateGraphs != nullptr)
    {
        int initIndex = 0;
        for (; initIndex < graphCount; ++initIndex)
        {
            memset(g_StateGraphs[initIndex].weights, 0, sizeof(g_StateGraphs[initIndex].weights));
            g_StateGraphs[initIndex].id = -1;
        }
    }
    else if (graphCount > 0)
    {
        // Deviation: retail goes on and writes through the null array; the port stops reading
        // and drops the count, so the lookups (which, like retail, do not test the pointer)
        // find nothing.
        g_StateGraphCount = 0;
        fclose(file);
        return;
    }

    int graphIndex = 0;
    for (; graphIndex < graphCount; ++graphIndex)
    {
        IStateGraph& graph = g_StateGraphs[graphIndex];

        // Deviation: retail scans the name straight into +0x08 and the type into a 0x100-byte
        // stack buffer with an unbounded "%s", so a longer token overruns. The port bounds both
        // and truncates the name to the field; identical for names up to 0x3f characters.
        char nameBuf[0x100];
        char typeBuf[0x100];
        nameBuf[0] = '\0';
        typeBuf[0] = '\0';
        fscanf(file, "%255s", nameBuf);
        fscanf(file, "%255s", typeBuf);
        strncpy(graph.name, nameBuf, STATE_GRAPH_NAME_CHARS - 1);
        graph.name[STATE_GRAPH_NAME_CHARS - 1] = '\0';

        graph.type = (strstr(typeBuf, "ESCORT") != nullptr) ? ESCORT : LEADER;

        int row = 0;
        for (; row < STATE_GRAPH_BEHAVIORS; ++row)
        {
            int col = 0;
            for (; col < STATE_GRAPH_BEHAVIORS; ++col)
                fscanf(file, "%f", &graph.weights[row][col]);
        }

        graph.id = graphIndex;
    }

    fclose(file);
}

void __cdecl pub::StateGraph::RefreshStateGraph()
{
    char path[0x104];
    Free();
    GetFileSysPath(path, "AI\\state_graph.db", nullptr);
    LoadFromFile(path);
}

int __cdecl pub::StateGraph::GetStateGraph(char const* name, Type graphType)
{
    // FUN_062df450; no pointer test. The first match answers its id.
    int index = 0;
    for (; index < g_StateGraphCount; ++index)
    {
        if (CallDacomStricmp(g_StateGraphs[index].name, name) != 0)
            continue;
        if (g_StateGraphs[index].type != graphType)
            continue;
        return g_StateGraphs[index].id;
    }
    return -1;
}

int __cdecl pub::StateGraph::GetStateGraph(int graphID, Type graphType)
{
    // FUN_062df4c0: as above with the name of record GraphId. Count <= 0 answers -1 before
    // the record is touched. Retail quirk kept: GraphId is not range-checked, so an id outside
    // [0, count) reads past the array.
    if (g_StateGraphCount <= 0)
        return -1;

    char const* name = g_StateGraphs[graphID].name;
    int index = 0;
    for (; index < g_StateGraphCount; ++index)
    {
        if (CallDacomStricmp(g_StateGraphs[index].name, name) != 0)
            continue;
        if (g_StateGraphs[index].type != graphType)
            continue;
        return g_StateGraphs[index].id;
    }
    return -1;
}

IStateGraph const* __cdecl pub::StateGraph::GetStateGraphInternal(int graphID)
{
    // FUN_062df540; no pointer test.
    int index = 0;
    for (; index < g_StateGraphCount; ++index)
    {
        if (g_StateGraphs[index].id == graphID)
            return &g_StateGraphs[index];
    }
    return nullptr;
}
