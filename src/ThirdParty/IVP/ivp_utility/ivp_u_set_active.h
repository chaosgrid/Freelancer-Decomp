// Declaration of IVP_U_Set_Active<T>: the IVP SDK's pointer set with change listeners, used by
// IVP_Controller_Phantom.
//
// Retail: Common.dll (Ipion physics), IVP_U_Set_Active.

#pragma once

#include <cstdint>

#include "ivp_u_vector.h"
#include "ivp_vhash.h"

// ============================================================================
// IVP_U_Set_Active<T>: the IVP SDK's pointer set with change listeners.
//
// IVP_Controller_Phantom builds three instantiations: T = IVP_Mindist_Base
// (embedded in the phantom), IVP_Real_Object and IVP_Core (both on the heap).
// A member-less class layer, IVP_U_Set_Active_Base<T>, sits between IVP_VHash
// and the set and supplies Compare. The class name IVP_U_Set_Active and the
// listener interface IVP_Listener_Set_Active<T> are the SDK's; the
// intermediate layer's name is this port's own.
// ============================================================================

template <class T>
class IVP_U_Set_Active;

// The SDK's IVP_Listener_Set_Active<T>: three pure functions and no virtual
// destructor. Every call passes the set first.
template <class T>
class IVP_Listener_Set_Active
{
public:
    virtual void element_added(IVP_U_Set_Active<T>* Set, T* Elem) = 0;
    virtual void element_removed(IVP_U_Set_Active<T>* Set, T* Elem) = 0;
    virtual void pset_is_going_to_be_deleted(IVP_U_Set_Active<T>* Set) = 0;
};

// The pointer hash every IVP_U_Set_Active call site computes before
// IVP_VHash::AddElem / RemoveElem:
//   ((int32)(Key * 1001) >> 16) + Key * 75, top bit set.
// The shift is arithmetic on the 32-bit product.
inline unsigned IVP_U_Set_Active_Hash_Index(const void* Elem)
{
    const uint32_t Key = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(Elem));
    const uint32_t Spread = static_cast<uint32_t>(static_cast<int32_t>(Key * 1001u) >> 16);
    return (Spread + Key * 75u) | 0x80000000u;
}

// The member-less intermediate layer (port-local name, see the file head).
template <class T>
class IVP_U_Set_Active_Base : public IVP_VHash
{
public:
    explicit IVP_U_Set_Active_Base(int Size)
        : IVP_VHash(Size)
    {
    }

    // Pointer equality.
    int Compare(void* Elem0, void* Elem1) override
    {
        return (Elem0 == Elem1) ? 1 : 0;
    }

    // The destructor does nothing beyond ~IVP_VHash.
};

template <class T>
class IVP_U_Set_Active : public IVP_U_Set_Active_Base<T>
{
public:
    IVP_U_Vector<IVP_Listener_Set_Active<T>> listeners;

    // IVP_VHash(Size), then the listener vector with size 0.
    explicit IVP_U_Set_Active(int Size)
        : IVP_U_Set_Active_Base<T>(Size)
        , listeners(0)
    {
    }

    // Every listener, last first, gets pset_is_going_to_be_deleted with this
    // set; then the listener vector is released (member destructor) and the
    // base layers run.
    ~IVP_U_Set_Active() override
    {
        for (int32_t I = static_cast<int32_t>(listeners.n_elems) - 1; I >= 0; --I)
        {
            listeners.elems[I]->pset_is_going_to_be_deleted(this);
        }
    }

    // Insert, then element_added on every listener, last first (the count is
    // read once, the element array on every pass).
    void add_element(T* Elem)
    {
        this->AddElem(Elem, IVP_U_Set_Active_Hash_Index(Elem));
        for (int32_t I = static_cast<int32_t>(listeners.n_elems) - 1; I >= 0; --I)
        {
            listeners.elems[I]->element_added(this, Elem);
        }
    }

    // Remove (the original writes to address 0 when Elem is absent; here it
    // returns without telling the listeners), then element_removed on every
    // listener, last first.
    void remove_element(T* Elem)
    {
        if (this->RemoveElem(Elem, IVP_U_Set_Active_Hash_Index(Elem)) == nullptr)
            return;
        for (int32_t I = static_cast<int32_t>(listeners.n_elems) - 1; I >= 0; --I)
        {
            listeners.elems[I]->element_removed(this, Elem);
        }
    }
};
