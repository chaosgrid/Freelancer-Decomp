// FLIDMaker, CreateID and IDString: the hash-id maker of Common.dll that turns names into the
// 32-bit ids the data files use.
//
// The decorated exports match retail Common.dll. Common.dll is linked into freelancer.exe as well
// as being a project of its own.
//
// Retail: Common.dll, Common\FLIDMaker.cpp.

#pragma once

#include "Exports.h"

struct FlidCRCState;

// The singleton that hashes names into static ids and hands out dynamic object ids.
class COMMON_API FLIDMaker  // retail: CFLIDMaker
{
public:
    // The value bits of an id (nickname, system, base, archetype, object, player and IDString
    // ids). The top two bits tag the kind of id (CreateID sets the top one), so an id counts as
    // set when any of the value bits is set.
    enum IDBits : unsigned int
    {
        ID_VALUE_MASK = 0x3fffffff
    };

    static FLIDMaker* __cdecl GetInstance();
    static void __cdecl Shutdown();

    int Initialize();
    unsigned int CreateStaticID(char const* name);
    unsigned int AllocateObjectID();

    static FLIDMaker* s_TheMaker;  // retail: m_pTheMaker

protected:
    FLIDMaker();
    ~FLIDMaker();

    // Copy ctor / operator= stay implicit: the original exports the compiler-generated copy
    // assignment and no copy ctor.

private:
    FlidCRCState* m_CRCState;
    unsigned int m_NextDynamicID;
};

COMMON_API unsigned int __cdecl CreateID(char const* name);

// 4-byte nickname-id holder. Not a string: GetString formats ID as "0x"+hex into a rotating scratch.
// The original exports only these three members (no class-level export: no operator=).
struct IDString  // retail: ID_String
{
public:
    unsigned int ID;

    COMMON_API void Clear();  // retail: clear
    COMMON_API bool IsEmpty() const;
    COMMON_API char const* GetString() const;  // retail: get_string
};

static_assert(sizeof(IDString) == 4, "IDString is a single uint");

COMMON_API unsigned int __cdecl MakeLocationID(unsigned int baseID, char const* name);
COMMON_API unsigned short __cdecl MakeID(char const* name);  // retail: MakeId
