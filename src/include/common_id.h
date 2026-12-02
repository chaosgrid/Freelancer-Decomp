// CFLIDMaker, CreateID and ID_String: the hash-id maker of Common.dll that turns names into the
// 32-bit ids the data files use.
//
// The decorated exports match retail Common.dll. Common.dll is linked into freelancer.exe as well
// as being a project of its own.
//
// Retail: Common.dll, FLIDMaker.cpp.

#pragma once

#include "common_exports.h"

// Common.dll CFLIDMaker / CreateID / ID_String — Common.dll.c:143988–144269, :180414–180449, FLIDMaker.cpp.
// Decorated exports match retail Common.dll (linked into freelancer.exe, not a Common.dll project).

struct FlidCRCState;

class COMMON_API FLIDMaker  // retail: CFLIDMaker
{
public:
    static FLIDMaker* __cdecl GetInstance();
    static void __cdecl Shutdown();

    int Initialize();
    unsigned int CreateStaticID(char const* name);
    unsigned int AllocateObjectID();

    // Retail export ?m_pTheMaker@CFLIDMaker@@2PAV1@A (public static, data 0x063fcf68).
    static FLIDMaker* s_TheMaker;  // retail: m_pTheMaker

protected:
    FLIDMaker();
    ~FLIDMaker();

    // Copy ctor / operator= stay implicit: retail exports the compiler-generated
    // ??4CFLIDMaker@@QAEAAV0@ABV0@@Z (ICF-folded two-dword copy at 0x06280ee0) and no copy ctor.

private:
    FlidCRCState* m_CRCState;
    unsigned int m_NextDynamicID;
};

COMMON_API unsigned int __cdecl CreateID(char const* name);

// 4-byte nickname-id holder. Not a string: get_string formats Id as "0x"+hex into a rotating scratch.
// Retail exports only these three members (no class-level export: no operator=).
struct IDString  // retail: ID_String
{
public:
    unsigned int m_ID;

    COMMON_API void Clear();  // retail: clear
    COMMON_API bool IsEmpty() const;
    COMMON_API char const* GetString() const;  // retail: get_string
};

static_assert(sizeof(IDString) == 4, "IDString is a single uint");

COMMON_API unsigned int __cdecl MakeLocationID(unsigned int baseID, char const* name);
COMMON_API unsigned short __cdecl MakeID(char const* name);  // retail: MakeId
