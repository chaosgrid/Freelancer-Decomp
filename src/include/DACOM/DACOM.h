// The core DACOM definitions: Genresult and the result codes, IDAComponent, IAggregateComponent
// and the creation descriptors, the component manager (ICOManager), IComponentFactory, IRegExp and the C exports of
// dacom.dll.
//
// C exports are __cdecl; interface methods are __stdcall (this on the stack). Interface ids are
// strings such as "1.11_ICOManager", not COM GUIDs; they are collected in IIDs.h.
//
// Retail: dacom.dll.

#pragma once

// Digital Anvil DACOM — EXE/Disasm/dacom.dll.c
// C exports are __cdecl. Interface methods are __stdcall (this on the stack).
// IID strings look like "1.11_ICOManager", not COM GUIDs.

#include <windows.h>

#include <cstring>

#include "IIDs.h"  // every "1.11_*" interface id, in one place
#include "FdumpSeverity.h"

typedef long Genresult;

// Shared DACOM result codes; module-specific failures remain with their modules.
static const Genresult GR_OK = 0;
static const Genresult GR_GENERIC = (Genresult)0xFFFFFFFF;
static const Genresult GR_INVALID_PARMS = (Genresult)0xFFFFFFFE;
static const Genresult GR_INTERFACE_UNSUPPORTED = (Genresult)0xFFFFFFFD;
static const Genresult GR_OUT_OF_MEMORY = (Genresult)0xFFFFFFFC;

#define DACOM_API __stdcall

struct IDAComponent
{
    virtual Genresult DACOM_API QueryInterface(const char* iid, void** out) = 0;
    virtual unsigned long DACOM_API AddRef() = 0;
    virtual unsigned long DACOM_API Release() = 0;
};

// Aggregate initialization is defined by the concrete component.
struct IAggregateComponent : IDAComponent
{
    virtual Genresult DACOM_API Initialize() = 0; // +0x0C
};

// One entry of an aggregate's interface table: an interface id and the byte offset of its face
// in the object, or, with INTERFACE_ENTRY_INDIRECT set, the offset of a pointer to the face. A
// null iid ends the table.
struct InterfaceEntry
{
    const char* InterfaceID;
    unsigned long Offset;
};

const unsigned long INTERFACE_ENTRY_INDIRECT = 0x80000000;

// The QueryInterface walk over such a table: the first entry whose iid matches gives the face,
// which is AddRef'd and stored in *out. A miss stores null and returns GR_INTERFACE_UNSUPPORTED.
inline Genresult QueryInterfaceTable(void* object, const InterfaceEntry* table, const char* iid,
                                     void** out)
{
    for (int index = 0; table[index].InterfaceID != nullptr; ++index)
    {
        if (std::strcmp(table[index].InterfaceID, iid) != 0)
            continue;
        unsigned char* const base = (unsigned char*)object;
        const unsigned long offset = table[index].Offset;
        IDAComponent* face;
        if ((offset & INTERFACE_ENTRY_INDIRECT) != 0)
            face = *reinterpret_cast<IDAComponent**>(base + (offset & ~INTERFACE_ENTRY_INDIRECT));
        else
            face = reinterpret_cast<IDAComponent*>(base + offset);
        face->AddRef();
        *out = face;
        return GR_OK;
    }
    *out = nullptr;
    return GR_INTERFACE_UNSUPPORTED;
}

// The count step of the DACOM self-deleting Release: a non-zero count is decremented; when it
// reaches 0 it is set back to 1, so that a Release during the object's teardown cannot reach 0
// again, and the result is true: the caller destroys the object and returns 0. Otherwise the
// caller returns the count.
inline bool DacomReleaseReachesZero(unsigned long& refCount)
{
    if (refCount != 0)
        --refCount;
    if (refCount != 0)
        return false;
    refCount = 1;
    return true;
}

// The DACOM creation descriptors. CreateInstance takes a ComponentDesc; each factory tests `Size`
// and the name and reads the longer record it expects. The 0xC descriptor of the 3DMathEngine
// component is MathDesc (X86Math/X86Math.h).
struct ComponentDesc  // retail: DACOMDESC
{
    unsigned long Size;
    const char* InterfaceName;
};

// 0x14: an aggregated component. The outer component controls identity (null when the component
// is not aggregated); innerOut receives the component's inner unknown.
struct AggregatedComponentDesc : ComponentDesc  // retail: AGGDESC
{
    IDAComponent* Outer;      // +0x08
    IDAComponent** InnerOut;  // +0x0C
    const char* Value;        // +0x10 a text for the component (a profile value or section), or null
};
static_assert(sizeof(AggregatedComponentDesc) == 0x14, "aggregate descriptor is 0x14 bytes");

// 0x18: an engine component. EngBase's load_engine_components (LAB_0661f930) builds it on the
// stack for every engine component it creates from a profile line, with the line's value text in
// `value`; the component factories check size == 0x18 and the name.
struct EngineComponentDesc : AggregatedComponentDesc
{
    IDAComponent* SystemContainer;  // +0x14
};
static_assert(sizeof(EngineComponentDesc) == 0x18, "engine aggregate descriptor is 0x18 bytes");

// ICOManager::EnumerateComponents callback. Retail 065b24e0 calls it cdecl as
// (factory, registration name, priority, context); a zero return stops the walk.
typedef int(__cdecl* ComponentEnumCallback)(IDAComponent* factory, const char* name, void* priority,
                                             void* context);

// ICOManager singleton from DACOM_Acquire(), vtable 065b70cc (docs/re/dacom.md).
struct ICOManager : IDAComponent
{
    virtual Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) = 0;          // +0x0C
    virtual Genresult DACOM_API RegisterComponent(IDAComponent* factory, const char* name,
                                                  void* priority) = 0;                       // +0x10
    // 065b23a0, RET 0xC. A null name searches every registration.
    virtual Genresult DACOM_API UnregisterComponent(IDAComponent* factory, const char* name) = 0; // +0x14
    // 065b24e0, RET 0x10. A null name walks every registration.
    virtual Genresult DACOM_API EnumerateComponents(const char* name, ComponentEnumCallback callback,
                                                    void* context) = 0;                     // +0x18
    virtual Genresult DACOM_API AddLibrary(const char* dllName) = 0;                        // +0x1C
    virtual Genresult DACOM_API RemoveLibrary(const char* dllName) = 0;                     // +0x20
    virtual Genresult DACOM_API Shutdown() = 0;                                              // +0x24
    virtual Genresult DACOM_API SetINIConfig(const char* iniPath, unsigned int flags) = 0;  // +0x28
};

struct IComponentFactory : IDAComponent
{
    virtual Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) = 0; // +0x0C
};

// "g_RegExp" component: the compiled program is owned; pattern and subject are borrowed.
struct IRegExp : IDAComponent
{
    // +0x0C 065b5ac0: frees the previous program, regcomp(pattern); true when it compiled.
    virtual bool DACOM_API CompilePattern(const char* pattern) = 0;
    // +0x10 065b5b00: remembers subject, returns regexec(program, subject) (0 when no program).
    virtual int DACOM_API Search(const char* subject) = 0;
    // +0x14: copies to Buffer or object-owned scratch and appends NUL.
    virtual char* DACOM_API CopyCapture(int index, char* buffer, int size, int skip, int nullOnFail) = 0;
    // +0x18 065b5be0: startp[index] - startp[0], or -1.
    virtual int DACOM_API GetCaptureOffsetFromMatch(int index) = 0;
    // +0x1C 065b5c10: startp[index] - subject, or -1 (retail reads startp here, not endp).
    virtual int DACOM_API GetCaptureOffsetFromSubject(int index) = 0;
};

namespace DACOM_CRC
{
    // Retail dacom.dll — CRC32 over lowercased name; keys FUN_065b21e0 / FUN_065b2100 tree.
    unsigned long __cdecl GetCRC32(const char* str);
    // Retail FUN_065b60b0 (export ordinal 3, ?GetCRC32@DACOM_CRC@@YAKPBD0@Z). begin == end
    // returns 0; any other range never terminates (retail has no exit test). No importer.
    unsigned long __cdecl GetCRC32(const char* begin, const char* end);
    // Retail FUN_065b6140 — continues a prior GetCRC32/GetContinuedCRC32 result over another
    // string (null str -> initial_crc unchanged; GetContinuedCRC32(0, s) == GetCRC32(s)).
    unsigned long __cdecl GetContinuedCRC32(unsigned long initialCRC, const char* str);
    // Retail FUN_065b6190 — single-character overload, one CRC table step over ch (case-folded).
    unsigned long __cdecl GetContinuedCRC32(unsigned long initialCRC, char ch);
    int __cdecl CompareStringsI(const char* a, const char* b);
}

// A lookup key by name: the name and its DACOM_CRC::GetCRC32. The engine's archetype and
// hardpoint lookups, the texture and material libraries (FindTextureByCRC, FindMaterialByCRC) and
// RendComp's VMesh library take it; most of them read only the CRC at +4.
struct NameKey
{
    const char* Name;
    unsigned long CRC;
};

namespace LogStream
{
    // ?LogEvent@LogStream@@YAXPBDMK@Z (dacom.dll export, dacom.def). freelancer.exe imports it
    // through .rdata:005c6d1c (sole caller 0x0052fcc5, "Timing_cu.collide.num_bullets").
    void __cdecl LogEvent(const char* name, float value, unsigned long flags);
}

#define DACOM_LINK __declspec(dllimport)

extern "C"
{
    ICOManager* DACOM_Acquire();
    Genresult __cdecl DACOM_GetDllVersion(const char* module, unsigned int* major,
                                          unsigned int* minor, unsigned int* build);
    Genresult __cdecl DACOM_GetVersion(unsigned int* major, unsigned int* minor,
                                       unsigned int* build);
    DACOM_LINK extern void(__cdecl* g_Fdump)(int flags, const char* fmt, ...);  // retail: FDUMP
}

// FDUMP of one message with its source file and line, in the format of its severity
// (FdumpFormat). The modules call FDUMP through the import with no null test.
inline void FdumpAt(int severity, const char* file, int line, const char* message)
{
    g_Fdump(severity, FdumpFormat(severity), file, line, message);
}
