// SphereIntruderChecker: lists the objects inside a sphere by creating a temporary sphere
// phantom and collecting the objects it reports.
//
// check_sphere is the entry point; added collects each intruder. The class is declared in
// PhySys.h.
//
// Retail: Common.dll, class SphereIntruderChecker.

#include "PhySysInternal.h"
#include "Common/PhyCollisionStateManager.h"

using namespace CmnPhySys;

// ============================================================================
// SphereIntruderChecker
// ============================================================================

// FUN_06332470
CSphereIntruderChecker::CSphereIntruderChecker()
{
}

// FUN_063324a0
CSphereIntruderChecker::CSphereIntruderChecker(CSphereIntruderChecker const& other)
    : m_Intruders(other.m_Intruders)
{
}

// FUN_06332610
CSphereIntruderChecker::~CSphereIntruderChecker()
{
}

// FUN_06332530: the list assignment, skipped for self-assignment.
CSphereIntruderChecker& CSphereIntruderChecker::operator=(CSphereIntruderChecker const& other)
{
    if (&m_Intruders != &other.m_Intruders)
    {
        m_Intruders = other.m_Intruders;
    }
    return *this;
}

// FUN_06332420: push_back.
void CSphereIntruderChecker::Added(CObject* object)
{
    m_Intruders.push_back(object);
}

// Slot 1, an ICF-shared no-op.
void CSphereIntruderChecker::Deleted(CObject* /*Object*/)
{
}

// FUN_06332660. A ball phantom with this as its listener: switching its collision state on
// reports each intruder through added(), then it is destroyed. Adjacent duplicates are removed
// (list::unique) and the result copied to Out. The result of CreatePhantom is not tested.
void CSphereIntruderChecker::CheckSphere(unsigned systemID, Vector const& center, float radius,
                                         std::list<CObject*>& out)
{
    m_Intruders.clear();

    PhySys::PhantomParms parms;
    memset(&parms, 0, sizeof(parms));  // +0x07..+0x0f are uninitialised in retail; never read
    parms.SystemID = systemID;
    parms.PhysicalUnmoveable = 0;
    parms.ResolveCompoundMindists = 0;
    parms.Name[0] = '\0';
    parms.Position = center;
    MatrixSetIdentity(parms.Orientation);
    parms.Listener = this;

    void* handle = nullptr;  // CreatePhantom writes it on every path
    PhySys::CreatePhantom(parms, radius, handle);
    PhySys::SetCollisionStatePhantom(handle, true);
    PhySys::DestroyPhantom(handle);

    m_Intruders.unique();

    if (&out != &m_Intruders)
    {
        out = m_Intruders;
    }
}

