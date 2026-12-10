// GraphLibrary: named keyframe curves (IGraph) loaded from the [IGraph] sections of the files
// that freelancer.ini names under igraph=, and evaluated by the light and effect code.
//
// Retail: freelancer.exe, Client\cmn\GraphLibrary.cpp.

#pragma once

// The library is a std::list<CGraphData>, torn down twice: first by GraphLibraryShutdown from
// WinMain's teardown, then by the static destructor. The files are loaded by
// GraphLibraryLoad.
//
// [LightSource] names its ambient_curve / atten_curve / color_curve by nickname; the engine
// light resolves them through GraphLibraryFind, which AddRefs the curve it returns.
//
// This is an ordinary C++ object, not a DACOM component. IGraph has no virtual destructor.

#include <string>

// The {flag, min, max} block every graph carries. Callers build one on the stack and pass it
// to Evaluate / EvaluateColor to map their own parameter range onto the curve's X range.
struct GraphRange
{
    unsigned char Clamp; // non-zero: clamp to [Min, Max - 0.001]; zero: wrap
    float Min;
    float Max;

    // Clamp t into [Min, Max - 0.001] or wrap it into [0, Max - Min).
    double Wrap(float t) const;

    // (t - Min) / (Max - Min).
    double Normalize(float t) const;
};

// One key: X, then either a float (GRAPH_ELEM_FLOAT) or a dword (GRAPH_ELEM_INTEGER, or
// GRAPH_ELEM_COLOR packed 0xAARRGGBB). 8 bytes, the stride every CGraphData loop uses.
struct GraphPoint
{
    float x;
    union
    {
        float Value;
        unsigned Bits;
    };
};

// The {ElemType, Count, Data} triple GetDesc copies out and SetData takes in.
struct GraphDesc
{
    int ElemType;
    unsigned Count;
    GraphPoint* Data;
};

// GraphLibraryLoad "type" values.
enum GraphElemType
{
    GRAPH_ELEM_INTEGER = 1,
    GRAPH_ELEM_FLOAT = 2,
    GRAPH_ELEM_COLOR = 3,
};

class IGraph
{
public:
    virtual char const* GetName() = 0;
    virtual int GetElemType() = 0;
    virtual unsigned GetCount() = 0;
    virtual GraphRange* GetRange() = 0;
    virtual GraphDesc* GetDesc(GraphDesc* out) = 0;
    virtual void SetData(GraphDesc const* desc) = 0;
    // Returned unrounded: some callers multiply with it before rounding, so the double is
    // kept.
    virtual double Evaluate(float t, GraphRange const* range) = 0;
    virtual unsigned EvaluateColor(float t, GraphRange const* range) = 0;
    virtual int AddRef() = 0;
    virtual int Release() = 0;
};

// One named curve. Lives by value inside the library's list node.
class CGraphData : public IGraph
{
public:
    // m_ElemType is left unset, as in the original: SetData writes it before anything reads
    // it.
    CGraphData();
    // Memberwise copy (the list's node construct): the name, then the other members verbatim,
    // so the key buffer is shared, not duplicated.
    CGraphData(CGraphData const& other);
    // Free the key buffer, then the name.
    ~CGraphData();

    char const* GetName() override;
    int GetElemType() override;
    unsigned GetCount() override;
    GraphRange* GetRange() override;
    GraphDesc* GetDesc(GraphDesc* out) override;
    void SetData(GraphDesc const* desc) override;
    double Evaluate(float t, GraphRange const* caller) override;
    unsigned EvaluateColor(float t, GraphRange const* caller) override;
    int AddRef() override;
    int Release() override;

    // Name a fresh graph and take the library's reference. Refused once the
    // graph has references or keys.
    bool SetName(char const* newName);

private:
    CGraphData& operator=(CGraphData const&) = delete;

    std::string m_Name;
    int m_ElemType;
    unsigned m_Count;
    GraphPoint* m_Data;    // malloc/realloc'd, m_Count keys
    GraphRange m_Range;    // clamp is always 0 here (wrap); Min/Max = key X extent
    int m_RefCount;
};

// Find by nickname (case-insensitive), AddRef and return; null plus an FDUMP
// warning when absent.
IGraph* GraphLibraryFind(char const* name);
// Load every [IGraph] section of path; returns the number of graphs created.
int GraphLibraryLoad(char const* path);
// Release every graph until the library is empty.
void GraphLibraryShutdown();
