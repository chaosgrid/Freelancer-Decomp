// CheapSet<T, Pred>: a "set" kept as an unsorted vector, used for the object intruder sets.
//
// It appears in two retail exports only (CObject::get_intruder_set_r and
// PhyCollisionStateManager::get_intruding_cobjs); every member is inlined at the call sites.
// Retail's layout is a VC6 vector (allocator byte +0x00, begin +0x04, end +0x08, capacity +0x0c).
// Find is a linear walk comparing with operator==, not Pred; Pred only takes part in the mangled
// name.
//
// Retail: Common.dll, struct CheapSet.

#pragma once

#include <functional>
#include <utility>
#include <vector>

// Retail Common.dll `struct CheapSet<T, Pred>` -- a "set" kept as an unsorted vector. It appears
// in two exports only:
//   ?get_intruder_set_r@CObject@@QAEXAAU?$CheapSet@PAUCObject@@U?$less@PAUCObject@@@std@@@@@Z
//   ?get_intruding_cobjs@PhyCollisionStateManager@PhySys@@QAEH_NAAU?$CheapSet@PAUCObject@@U?$less@PAUCObject@@@std@@@@@Z
// Retail layout is a VC6 vector (allocator byte +0x00, begin +0x04, end +0x08, capacity +0x0c);
// every member is inlined at the call sites:
//   - find (FUN_0627f260, thiscall RET 4): linear walk from begin to end comparing with
//     operator== (not Pred); returns end when absent;
//   - insert: find; absent -> vector insert at end (the IObjInspect* vector insert ICF fold),
//     then find again; the result is built by FUN_062bed70 (pair<iterator, bool> ctor) with
//     true for a new element and false for one already present.
// Pred is never used by those bodies; it only takes part in the mangled name.
template <class T, class PredType = std::less<T>>
struct CheapSet
{
    typedef typename std::vector<T>::iterator Iterator;
    typedef typename std::vector<T>::const_iterator ConstIterator;

    // FUN_0627f260.
    Iterator Find(T const& value)
    {
        Iterator it = m_Items.begin();
        for (; it != m_Items.end(); ++it)
        {
            if (*it == value)
                return it;
        }
        return m_Items.end();
    }

    ConstIterator Find(T const& value) const
    {
        ConstIterator it = m_Items.begin();
        for (; it != m_Items.end(); ++it)
        {
            if (*it == value)
                return it;
        }
        return m_Items.end();
    }

    // find; absent -> insert at end and find again (retail re-runs FUN_0627f260); FUN_062bed70.
    std::pair<Iterator, bool> Insert(T const& value)
    {
        Iterator it = Find(value);
        if (it != m_Items.end())
            return std::pair<Iterator, bool>(it, false);
        m_Items.insert(m_Items.end(), value);
        return std::pair<Iterator, bool>(Find(value), true);
    }

    Iterator Begin() { return m_Items.begin(); }
    Iterator End() { return m_Items.end(); }
    ConstIterator Begin() const { return m_Items.begin(); }
    ConstIterator End() const { return m_Items.end(); }

    // Retail computes (end - begin) >> 2, or 0 while begin is null.
    int Num() const { return static_cast<int>(m_Items.size()); }

    std::vector<T> m_Items;
};
