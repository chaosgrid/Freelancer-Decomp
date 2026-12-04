// The inner (non-delegating) unknown that an aggregatable DACOM object embeds: retail's triple
// {vtable, reference count, owner}, created with a count of 1.
//
// Retail: every aggregatable DACOM object carries its own copy (Thorn's spline path and script
// engine, alchemy's CAlchemy and CFXRuntime, luaprofile's Lua object, system's container).

#pragma once

#include "DACOM.h"

// While the owner is not aggregated the inner unknown is also its controlling unknown; an
// aggregating caller receives it as the inner. The owner supplies two members:
//   Genresult NonDelegatingQueryInterface(const char* iid, void** out)   its own interfaces;
//   void DestroyFromInner()                                              frees the owner.
// The slots:
//   QueryInterface  the owner's NonDelegatingQueryInterface.
//   AddRef          ++RefCount, returned.
//   Release         a saturating decrement; at zero the count is parked at 1, so that a Release
//                   during the owner's teardown cannot destroy it twice, the owner is destroyed
//                   (when the back pointer is set) and 0 returned.
template <typename Owner>
class CDacomInnerUnknown final : public IDAComponent
{
public:
    explicit CDacomInnerUnknown(Owner* owner) : m_RefCount(1), m_Owner(owner) {}

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override
    {
        return m_Owner->NonDelegatingQueryInterface(iid, out);
    }

    unsigned long DACOM_API AddRef() override
    {
        return ++m_RefCount;
    }

    unsigned long DACOM_API Release() override
    {
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        Owner* const owner = m_Owner;
        if (owner != nullptr)
            owner->DestroyFromInner();
        return 0;
    }

private:
    unsigned long m_RefCount;
    Owner* m_Owner;
};
