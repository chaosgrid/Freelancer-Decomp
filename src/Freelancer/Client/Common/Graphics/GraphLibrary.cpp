// The curve library: parsing of the [IGraph] sections of the files named by igraph=, key lookup
// and interpolation, and evaluation of scalar and colour curves.
//
// The classes are declared in GraphLibrary.h.
//
// Retail: freelancer.exe, Client\cmn\GraphLibrary.cpp.

#include "GraphLibrary.h"

#include "Common/INIReader.h"
#include "DACOM/DACOM.h"
#include "Core/Globals.h"

#include <windows.h>

#include <list>
#include <math.h>
#include <stdlib.h>
#include <string.h>

// Helpers local to this file.
namespace
{
    char const* const g_GraphLibraryCpp = "E:\\FL\\Scratch\\Source\\Client\\cmn\\GraphLibrary.cpp";

    // DAT_005c75f8 (double 0.001): how far below Max a clamped parameter stops.
    double const GRAPH_CLAMP_MARGIN = 0.001;

    // DAT_0061065c, initialised to 1 and only ever read: non-zero interpolates between the
    // bracketing keys, zero snaps to the nearer one.
    unsigned char g_GraphInterpolate = 1;

    // DAT_0061669c / DAT_006166a0 / DAT_006166a4. Constructed by LAB_00419050 and destroyed by
    // LAB_00419090 in retail -- the static constructor/destructor of this object.
    std::list<CGraphData> g_GraphLibrary;

    // The bracketing-key search shared by slots 6 and 7. Every compare's unordered outcome
    // follows retail: a NaN X searches, and moves Lo up.
    void FindBracketingKeys(GraphPoint const* keys, unsigned count, double x, int& outLo,
                            int& outHi)
    {
        int hi = (int)count - 1;
        int lo = 0;
        if (x <= keys[0].x)
        {
            hi = 0;
        }
        else if (x >= keys[hi].x)
        {
            lo = hi;
        }
        else if (hi > 1)
        {
            do
            {
                int const mid = (hi + lo) / 2;
                if (!(x < keys[mid].x))
                    lo = mid;
                else
                    hi = mid;
            } while (hi - lo > 1);
        }

        if (g_GraphInterpolate == 0)
        {
            // Not farther from Hi (or unordered) snaps both to Hi.
            if (!((keys[hi].x - x) > (x - keys[lo].x)))
                lo = hi;
            else
                hi = lo;
        }

        outLo = lo;
        outHi = hi;
    }
} // namespace

// Retail: 0x00419460
double GraphRange::Wrap(float t) const
{
    if (Clamp != 0)
    {
        if (!(Min < t))
            t = Min;
        // Max - 0.001 stays on the FPU stack; unordered returns the limit.
        double const limit = (double)Max - GRAPH_CLAMP_MARGIN;
        if ((double)t < limit)
            return t;
        return limit;
    }

    float const span = Max - Min;
    double const frac = ((double)t - Min) / span;
    return fabs(frac - floor(frac)) * span;
}

// Retail: 0x004194e0
double GraphRange::Normalize(float t) const
{
    return ((double)t - Min) /
           ((double)Max - Min);
}

CGraphData::CGraphData()
    : m_Count(0), m_Data(nullptr), m_RefCount(0)
{
    m_Range.Clamp = 0;
    m_Range.Min = 0.0f;
    m_Range.Max = 0.0f;
}

CGraphData::CGraphData(CGraphData const& other)
    : m_Name(other.m_Name), m_ElemType(other.m_ElemType), m_Count(other.m_Count), m_Data(other.m_Data),
      m_Range(other.m_Range), m_RefCount(other.m_RefCount)
{
}

// Retail: 0x00419100
CGraphData::~CGraphData()
{
    if (m_Data != nullptr)
    {
        free(m_Data);
        m_Data = nullptr;
    }
}

// Retail: 0x004191d0
char const* CGraphData::GetName()
{
    return m_Name.c_str();
}

// Retail: 0x00415070
int CGraphData::GetElemType()
{
    return m_ElemType;
}

// Retail: 0x004191e0
unsigned CGraphData::GetCount()
{
    return m_Count;
}

// Retail: 0x00431680
GraphRange* CGraphData::GetRange()
{
    return &m_Range;
}

// Retail: 0x004191f0
GraphDesc* CGraphData::GetDesc(GraphDesc* out)
{
    out->ElemType = m_ElemType;
    out->Count = m_Count;
    out->Data = m_Data;
    return out;
}

// Retail: 0x00419210
void CGraphData::SetData(GraphDesc const* desc)
{
    m_ElemType = desc->ElemType;
    bool const sameBuffer = desc->Data == m_Data && desc->Count <= m_Count;

    unsigned const newCount = desc->Count;
    if (newCount != m_Count)
    {
        if (newCount != 0)
        {
            // Retail also tests (Data != 0 && NewCount == Count) here; that cannot hold inside
            // this branch, so the realloc always runs.
            m_Data = static_cast<GraphPoint*>(realloc(m_Data, newCount * sizeof(GraphPoint)));
            m_Count = newCount;
        }
        else if (m_Data != nullptr)
        {
            // Count is left as it was.
            free(m_Data);
            m_Data = nullptr;
        }
    }

    if (!sameBuffer)
        memcpy(m_Data, desc->Data, desc->Count * sizeof(GraphPoint));

    // X extent of the keys, reading Count (not Desc->Count) keys; unordered takes X.
    m_Range.Max = m_Data[0].x;
    m_Range.Min = m_Data[0].x;
    for (unsigned index = 1; index < m_Count; ++index)
    {
        float const x = m_Data[index].x;
        m_Range.Min = (m_Range.Min < x) ? m_Range.Min : x;
        m_Range.Max = (m_Range.Max > x) ? m_Range.Max : x;
    }
}

// Retail: 0x004192f0
double CGraphData::Evaluate(float t, GraphRange const* caller)
{
    double x;
    if (caller != nullptr)
    {
        // FUN_00419460 inlined with the result stored as a float, then mapped from the caller's
        // range onto this curve's X extent.
        float const wrapped = (float)caller->Wrap(t);
        x = caller->Normalize(wrapped) *
                ((double)m_Range.Max - m_Range.Min) +
            m_Range.Min;
    }
    else
    {
        x = m_Range.Wrap(t);
    }

    int lo;
    int hi;
    FindBracketingKeys(m_Data, m_Count, x, lo, hi);
    GraphPoint const& loKey = m_Data[lo];
    GraphPoint const& hiKey = m_Data[hi];

    double const span = (double)hiKey.x - loKey.x;
    double weight;
    // A non-positive (or unordered) span weights the low key 1.
    if (span > 0.0)
        weight = (hiKey.x - x) / span;
    else
        weight = 1.0;
    return (1.0 - weight) * hiKey.Value + loKey.Value * weight;
}

// Retail: 0x00419500
unsigned CGraphData::EvaluateColor(float t, GraphRange const* caller)
{
    double x;
    if (caller != nullptr)
    {
        float const wrapped = (float)caller->Wrap(t);
        x = caller->Normalize(wrapped) *
                ((double)m_Range.Max - m_Range.Min) +
            m_Range.Min;
    }
    else
    {
        x = m_Range.Wrap(t);
    }

    int lo;
    int hi;
    FindBracketingKeys(m_Data, m_Count, x, lo, hi);
    GraphPoint const& loKey = m_Data[lo];
    GraphPoint const& hiKey = m_Data[hi];

    double const span = (double)hiKey.x - loKey.x;
    double weight;
    if (span > 0.0)
    {
        // Retail bug kept: the weight here is measured from the LOW key, the opposite of slot
        // 6's, while the blend below still puts (1 - Weight) on the high key. Retail's colour
        // curves therefore run backwards between keys.
        weight = (x - loKey.x) / span;
    }
    else
    {
        weight = 1.0;
    }
    double const hiWeight = 1.0 - weight;

    unsigned const hiBits = hiKey.Bits;
    unsigned const loBits = loKey.Bits;
    // Each channel is read unsigned, weighted, summed, then _ftol.
    int const red = (int)(((hiBits >> 0x10) & 0xff) * hiWeight +
                                     ((loBits >> 0x10) & 0xff) * weight);
    int const alpha = (int)((hiBits >> 0x18) * hiWeight + (loBits >> 0x18) * weight);
    int const green = (int)(((hiBits >> 8) & 0xff) * hiWeight +
                                       ((loBits >> 8) & 0xff) * weight);
    int const blue = (int)((hiBits & 0xff) * hiWeight + (loBits & 0xff) * weight);

    // The alpha result is shifted in without the 0xFF mask the others get.
    unsigned packed = (unsigned)red & 0xff;
    packed = (packed | ((unsigned)alpha << 8)) << 8;
    packed = (packed | ((unsigned)green & 0xff)) << 8;
    return ((unsigned)blue & 0xff) | packed;
}

// Retail: 0x00419160
int CGraphData::AddRef()
{
    return ++m_RefCount;
}

// Retail: 0x00419170
int CGraphData::Release()
{
    int const newCount = --m_RefCount;
    if (newCount != 0)
        return newCount;

    // Walk the library for the node holding `this`; erase runs FUN_00419100 and frees the node.
    for (std::list<CGraphData>::iterator it = g_GraphLibrary.begin(); it != g_GraphLibrary.end();
         ++it)
    {
        if (&*it == this)
        {
            g_GraphLibrary.erase(it);
            return 0;
        }
    }
    return 0;
}

// Retail: 0x00419d50
bool CGraphData::SetName(char const* newName)
{
    if (m_RefCount != 0 || m_Data != nullptr)
        return false;
    m_Name.assign(newName);
    AddRef(); // virtual in retail
    return true;
}

// Retail: 0x00419760
IGraph* GraphLibraryFind(char const* name)
{
    for (std::list<CGraphData>::iterator it = g_GraphLibrary.begin(); it != g_GraphLibrary.end();
         ++it)
    {
        if (_stricmp(it->GetName(), name) == 0)
        {
            IGraph* const graph = &*it;
            graph->AddRef();
            return graph;
        }
    }

    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: GraphLib - failed to find '%s'\n", g_GraphLibraryCpp,
          0x1b3, name);
    return nullptr;
}

// Retail: 0x004197e0
int GraphLibraryLoad(char const* path)
{
    int created = 0;
    INIReader reader;
    if (!reader.Open(path, false))
    {
        MessageBoxA(nullptr, path, "Error: unable to open IGraph file", 0);
        return created;
    }

    // The {len, char[0x80]} name buffer FUN_00417c50 fills, and the 0x2000-byte key array,
    // which retail fills without a bound.
    unsigned nameLen = 0;
    char name[0x80];
    name[0] = '\0';
    GraphPoint points[0x400];

    if (reader.ReadHeader())
    {
        do
        {
            if (!reader.IsHeader("IGraph"))
                continue;

            nameLen = 0;
            name[0] = '\0';
            if (!reader.ReadValue())
                continue;

            unsigned pointCount = 0;
            do
            {
                if (reader.IsValue("nickname"))
                {
                    char const* const value = reader.GetValueString();
                    if (value == nullptr)
                    {
                        nameLen = 0;
                        name[0] = '\0';
                    }
                    else
                    {
                        nameLen = CopyBoundedString(name, 0x80, value);
                    }
                    continue;
                }

                if (!reader.IsValue("type"))
                    continue;

                // "type" starts the key list: every value after it in the section is read as a
                // key, so a nickname that follows it reports "unknown IGraph parameter".
                char const* const typeName = reader.GetValueString();
                int type;
                if (_stricmp(typeName, "FLOAT") == 0)
                {
                    type = GRAPH_ELEM_FLOAT;
                }
                else if (_stricmp(typeName, "COLOR") == 0)
                {
                    type = GRAPH_ELEM_COLOR;
                }
                else if (_stricmp(typeName, "INTEGER") == 0)
                {
                    type = GRAPH_ELEM_INTEGER;
                }
                else
                {
                    MessageBoxA(nullptr, reader.GetValueString(), "Error: invalid IGraph::ElemType",
                                0);
                    pointCount = 0;
                    continue;
                }

                if (reader.ReadValue())
                {
                    do
                    {
                        if (reader.IsValue("point"))
                        {
                            points[pointCount].x = reader.GetValueFloat(0);
                            if (type == GRAPH_ELEM_FLOAT)
                            {
                                points[pointCount].Value = reader.GetValueFloat(1);
                            }
                            else if (type == GRAPH_ELEM_INTEGER || type == GRAPH_ELEM_COLOR)
                            {
                                points[pointCount].Bits = (unsigned)(
                                    (int)reader.GetValueFloat(1));
                            }
                            ++pointCount;
                        }
                        else
                        {
                            MessageBoxA(nullptr, reader.GetLinePtr(),
                                        "Error: unknown IGraph parameter", 0);
                        }
                    } while (reader.ReadValue());
                }

                bool duplicate = false;
                for (std::list<CGraphData>::iterator it = g_GraphLibrary.begin();
                     it != g_GraphLibrary.end(); ++it)
                {
                    if (_stricmp(it->GetName(), name) == 0)
                    {
                        duplicate = true;
                        break;
                    }
                }

                if (!duplicate)
                {
                    {
                        CGraphData temp;
                        g_GraphLibrary.push_back(temp);
                    }
                    CGraphData* const graph = &g_GraphLibrary.back();
                    if (graph->SetName(name))
                    {
                        GraphDesc desc;
                        desc.ElemType = type;
                        desc.Count = pointCount;
                        desc.Data = points;
                        static_cast<IGraph*>(graph)->SetData(&desc);
                        ++created;
                        pointCount = 0;
                        continue;
                    }
                    g_GraphLibrary.pop_back();
                }

                MessageBoxA(nullptr, name, "Error: unable to create IGraph object (duplicate?)", 0);
                pointCount = 0;
            } while (reader.ReadValue());
        } while (reader.ReadHeader());
    }

    (void)nameLen;
    return created;
}

// Retail: 0x00419e50
void GraphLibraryShutdown()
{
    // Release the head until it drops off the list (the library holds the last reference).
    while (!g_GraphLibrary.empty())
        g_GraphLibrary.front().Release();
    g_GraphLibrary.clear();
}
