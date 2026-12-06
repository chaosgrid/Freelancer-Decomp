// The ref-counted base of Content.dll's reference-held objects and the ref-holding pointer to it.
//
// CContentRefObject is the AddRef / Release base; RefHandle is the pointer that holds one. The
// retail layout and vtable detail is on the class below.
//
// Retail: Content.dll, vtable 06fb43f8 (no RTTI, so the class name is the port's).

#pragma once

// The ref-counted base shared by Content.dll's reference-held objects (vtable 06fb43f8:
// FUN_06eacd40 AddRef, FUN_06eacd50 Release, LAB_06eacd20 scalar deleting dtor). Its dtor
// body FUN_06ea8cc0 only resets the vptr to 06fb43f8; the shared scalar deleting dtor
// FUN_06f06eb0 (base dtor, then free when bit 0 is set) is slot 2 of about twenty derived
// vtables (FBaseFixture 06fb4498, CContentPlayerStateBase 06fb4640, the bar offers, the
// guide descriptions, the ObjList directives, ...). Content.dll carries no RTTI (the dword
// before each vtable is the previous vtable's last slot), so the retail class name is
// unknown; the port name is ours.
class CContentRefObject
{
public:
    CContentRefObject() = default;
    // Slot 0, FUN_06eacd40: ++count, returns it.
    virtual unsigned int AddRef();
    // Slot 1, FUN_06eacd50: --count; at 0 delete this (slot 2); returns the count.
    virtual unsigned int Release();
    // Slot 2 (FUN_06ea8cc0 body; LAB_06eacd20 / FUN_06f06eb0 deleting forms).
    virtual ~CContentRefObject() = default;

protected:
    unsigned int m_ReferenceCount = 1;        // +0x04 1 after new
};

// The ref-holding pointer retail keeps for its refcounted objects (directives, guides, guide
// descriptions: slot 0 AddRef, slot 1 Release).
//
// Retail inlines it as a member or local whose copy AddRefs (e.g. FUN_06f21fd0) and whose
// destructor / unwind step Releases when set (FUN_06f28e10, FUN_06fa0330). The port holds such
// members and locals in this type so the release runs in the same member / local order and on
// the exception path. A raw-pointer assignment does not touch the count: retail's inlined code
// around the handle does its own AddRef / Release, and the port's callers keep doing the same.

template <typename T>
class RefHandle
{
public:
    RefHandle() = default;
    // Copy + AddRef when set (FUN_06f21fd0 pattern).
    RefHandle(RefHandle const& other)
        : pointer(other.pointer)
    {
        if (pointer != nullptr)
            pointer->AddRef();
    }
    RefHandle& operator=(RefHandle const&) = delete;
    // Release when set (FUN_06f28e10 pattern).
    ~RefHandle()
    {
        if (pointer != nullptr)
            pointer->Release();
    }

    // Raw store, no reference change.
    RefHandle& operator=(T* raw)
    {
        pointer = raw;
        return *this;
    }
    T* operator->() const
    {
        return pointer;
    }
    operator T*() const
    {
        return pointer;
    }

    T* pointer = nullptr;
};
