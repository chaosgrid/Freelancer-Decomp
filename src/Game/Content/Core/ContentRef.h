// The ref-counted base of Content.dll's reference-held objects and the ref-holding pointer to it.
//
// CContentRefObject is the AddRef / Release base; RefHandle is the pointer that holds one.
//
// Retail: Content.dll.

#pragma once

// The ref-counted base shared by Content.dll's reference-held objects (the base fixtures,
// CContentPlayerStateBase, the bar offers, the guide descriptions, the ObjList directives,
// ...). The original's name for the class is not known.
class CContentRefObject
{
public:
    CContentRefObject() = default;
    // ++count, returns it.
    virtual unsigned int AddRef();
    // --count; at 0 delete this; returns the count.
    virtual unsigned int Release();
    virtual ~CContentRefObject() = default;

protected:
    unsigned int m_ReferenceCount = 1;        // 1 after new
};

// The ref-holding pointer to a refcounted object (directives, guides, guide descriptions).
//
// The original writes it out inline as a member or local whose copy AddRefs and whose
// destructor or unwind step Releases when set. Here such members and locals use this type, so
// the release runs in the same member / local order and on the exception path. A raw-pointer
// assignment does not touch the count: the callers do their own AddRef / Release around the
// handle, as in the original.

template <typename T>
class RefHandle
{
public:
    RefHandle() = default;
    // Copy + AddRef when set.
    RefHandle(RefHandle const& other)
        : Pointer(other.Pointer)
    {
        if (Pointer != nullptr)
            Pointer->AddRef();
    }
    RefHandle& operator=(RefHandle const&) = delete;
    // Release when set.
    ~RefHandle()
    {
        if (Pointer != nullptr)
            Pointer->Release();
    }

    // Raw store, no reference change.
    RefHandle& operator=(T* raw)
    {
        Pointer = raw;
        return *this;
    }
    T* operator->() const
    {
        return Pointer;
    }
    operator T*() const
    {
        return Pointer;
    }

    T* Pointer = nullptr;
};
