// The ref-holding pointer retail keeps for its refcounted objects (directives, guides, guide
// descriptions: slot 0 AddRef, slot 1 Release).
//
// Retail inlines it as a member or local whose copy AddRefs (e.g. FUN_06f21fd0) and whose
// destructor / unwind step Releases when set (FUN_06f28e10, FUN_06fa0330). The port holds such
// members and locals in this type so the release runs in the same member / local order and on
// the exception path. A raw-pointer assignment does not touch the count: retail's inlined code
// around the handle does its own AddRef / Release, and the port's callers keep doing the same.
//
// Retail: Content.dll.

#pragma once

template <typename T>
class TRefHandle
{
public:
    TRefHandle() = default;
    // Copy + AddRef when set (FUN_06f21fd0 pattern).
    TRefHandle(TRefHandle const& Other)
        : Pointer(Other.Pointer)
    {
        if (Pointer != nullptr)
            Pointer->AddRef();
    }
    TRefHandle& operator=(TRefHandle const&) = delete;
    // Release when set (FUN_06f28e10 pattern).
    ~TRefHandle()
    {
        if (Pointer != nullptr)
            Pointer->Release();
    }

    // Raw store, no reference change.
    TRefHandle& operator=(T* Raw)
    {
        Pointer = Raw;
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
