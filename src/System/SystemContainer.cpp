// The SystemContainer component: an aggregate that loads the components listed in the [System]
// section of DACOM.INI and fans interface queries out to them.
//
// CSystemContainer creates each child through DACOM, logs the outcome of every load, and answers
// QueryInterface and the connection-point calls by asking its children until one succeeds. The
// public ISystemContainer is src/include/System/System.h; docs/re/system.md describes the contract.
//
// Retail: system.dll, Src\System\SysContainer.cpp.

#include "DACOM/DACOM.h"
#include "DACOM/DacomComponentFactory.h"   // CDacomComponentFactory
#include "LuaProfile/LuaProfile.h"
#include "System/System.h"

#include <new>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


static const unsigned long AGG_DESC_SIZE = 0x14;
static const unsigned long REGISTER_PRIORITY = 0x40000000;
static const int LOAD_COMPONENTS_LINE = 0x123;

static const char g_ComponentName[] = "SystemContainer";  // s_SystemContainer_06f13080
static const char g_SystemSection[] = "System";            // s_System_06f13154
static const char g_StatusOk[] = "[OK]";                   // DAT_06f13140
static const char g_StatusFailed[] = "[FAILED]";           // s_[FAILED]_06f13148
static const char g_EmptyExtra[] = "";                     // DAT_06f13190 (zero dword)
static const char g_LoadFormat[] = "SystemContainer: LoadSystemComponents: Loading '%s' [%s] returned %s";
static const char g_RetailSource[] =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\System\\SysContainer.cpp";
static const char g_FdumpPrefix[] = "%s(%d) : NOTICE:General:%s";
static const unsigned int FDUMP_SCRATCH_SIZE = 0x2000; // FUN_06f11480 _vsnprintf cap
static const unsigned int LINE_BUFFER_SIZE = 0x100;    // ReadLine buffer @06f11246

// AGGDESC size 0x14 used by this factory and when creating [System] children.
// +8 = outer IUnknown (aggregation), +0xC = inner out, +0x10 = optional extra.
struct SystemAggDesc
{
    unsigned long size;
    const char* name;
    IDAComponent* outer;
    IDAComponent** innerOut;
    const char* extra;
};

// Optional child lifecycle facet; cached pointers are borrowed after QI/Release.
struct ISystemComponent : IDAComponent
{
    virtual Genresult DACOM_API Initialize() = 0; // +0x0C — unused on children by this DLL
    virtual Genresult DACOM_API Shutdown() = 0;   // +0x10
};

// ISystemContainer (+0x10 Shutdown .. +0x1C AddComponent) is public: src/include/System/System.h.

// Fans requests out to children and stops at the first GR_OK result.
struct IDAConnectionPointContainer : IDAComponent
{
    virtual Genresult DACOM_API FindConnectionPoint(const char* iid, void** out) = 0; // +0x0C
    virtual Genresult DACOM_API EnumConnectionPoints(void* arg0, void* arg1) = 0;     // +0x10
};

// operator new(0x14) node. Retail zeroes only Next/Inner; Object is the
// CreateInstance out-param, SystemComponent/Aggregate are the QI out-params.
struct ComponentNode
{
    ComponentNode* next;
    IDAComponent* inner;
    IDAComponent* object;
    ISystemComponent* systemComponent;
    IAggregateComponent* aggregate;
};

class CSystemContainer;

class CInnerUnknown final : public IDAComponent
{
public:
    CInnerUnknown();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    unsigned long m_RefCount;
    CSystemContainer* m_Outer;
};

class CSystemContainer final : public ISystemContainer, public IDAConnectionPointContainer
{
public:
    CSystemContainer();
    ~CSystemContainer();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    Genresult DACOM_API Initialize() override;
    Genresult DACOM_API Shutdown() override;
    Genresult DACOM_API LoadSystemComponents() override;
    Genresult DACOM_API UnloadSystemComponents() override;
    Genresult DACOM_API AddComponent(Aggdesc* desc) override;

    Genresult DACOM_API FindConnectionPoint(const char* iid, void** out) override;
    Genresult DACOM_API EnumConnectionPoints(void* arg0, void* arg1) override;

    Genresult BindOuter(SystemAggDesc* desc);

    ComponentNode* m_Head;
    ComponentNode* m_Tail;
    CInnerUnknown m_Inner;
    IDAComponent* m_Controlling;
    unsigned long m_Aggregated;
    unsigned long m_Loaded;
};

static_assert(offsetof(CSystemContainer, m_Head) == 0x08, "Head at +8");
static_assert(offsetof(CSystemContainer, m_Tail) == 0x0C, "Tail at +0xC");
static_assert(offsetof(CSystemContainer, m_Inner) == 0x10, "Inner at +0x10");
static_assert(offsetof(CSystemContainer, m_Controlling) == 0x1C, "Controlling at +0x1C");
static_assert(offsetof(CSystemContainer, m_Aggregated) == 0x20, "bAggregated at +0x20");
static_assert(offsetof(CSystemContainer, m_Loaded) == 0x24, "bLoaded at +0x24");
static_assert(sizeof(CSystemContainer) == 0x28, "calloc(0x28, 1) @06f118f6");
static_assert(sizeof(ComponentNode) == 0x14, "FComponentNode is 0x14");

// QueryInterface LAB_06f11830 (*Out = 0, then an exact compare with "1.11_IComponentFactory"),
// AddRef and Release FUN_06f11870 are CDacomComponentFactory's.
class CSystemContainerFactory final : public CDacomComponentFactory
{
public:
    CSystemContainerFactory();

    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override;
};

static_assert(sizeof(CSystemContainerFactory) == 0x0C, "factory is 0xC");

ICOManager* g_Dacom = nullptr; // DAT_06f13194
HMODULE g_Module = nullptr;    // DAT_06f13198

// Smart-pointer release of node->Inner, inlined three times in retail.
static void ReleaseNodeInner(ComponentNode* node)
{
    if (node->inner != nullptr)
    {
        node->inner->Release();
        node->inner = nullptr;
    }
}

// FUN_06f11480: _vsnprintf(Buffer, 0x2000, Format, ...) and return Buffer. No forced terminator.
static char* FormatNotice(char* buffer, const char* format, ...)
{
    va_list args;
    va_start(args, format);
    _vsnprintf(buffer, FDUMP_SCRATCH_SIZE, format, args);
    va_end(args);
    return buffer;
}

static void LinkAndProbeNode(CSystemContainer* container, ComponentNode* node)
{
    if (container->m_Tail != nullptr)
        container->m_Tail->next = node;
    else
        container->m_Head = node;
    container->m_Tail = node;

    if (node->inner->QueryInterface(Iids::g_SystemComponent,
                                    reinterpret_cast<void**>(&node->systemComponent)) == GR_OK)
        node->systemComponent->Release();

    if (node->inner->QueryInterface(Iids::g_AggregateComponent,
                                    reinterpret_cast<void**>(&node->aggregate)) == GR_OK)
        node->aggregate->Release();
}

CInnerUnknown::CInnerUnknown() : m_RefCount(1), m_Outer(nullptr) {}

Genresult DACOM_API CInnerUnknown::QueryInterface(const char* iid, void** out)
{
    struct QiEntry
    {
        const char* iid;
        unsigned long byteOffset;
        enum : unsigned long { INDIRECT = 0x80000000 }; // byteOffset bit: follow the pointer at the offset
    };
    static const QiEntry table[] = {
        {Iids::g_SystemContainer, 0},            // 06f1205c / 06f12060
        {Iids::g_AggregateComponent, 0},         // 06f12064 / 06f12068
        {Iids::g_SystemComponent, 0},            // 06f1206c / 06f12070
        {Iids::g_DAConnectionPointContainer, 4}, // 06f12074 / 06f12078
        {nullptr, 0},                          // 06f1207c
    };

    for (unsigned int index = 0; table[index].iid != nullptr; ++index)
    {
        if (strcmp(table[index].iid, iid) != 0)
            continue;

        unsigned char* base = reinterpret_cast<unsigned char*>(m_Outer);
        unsigned long offset = table[index].byteOffset;
        IDAComponent* face = nullptr;
        if ((offset & QiEntry::INDIRECT) != 0)
            face = *reinterpret_cast<IDAComponent**>(base + (offset & ~QiEntry::INDIRECT));
        else
            face = reinterpret_cast<IDAComponent*>(base + offset);
        face->AddRef();
        *out = face;
        return GR_OK;
    }

    *out = nullptr;
    ComponentNode* node = m_Outer->m_Head;
    while (node != nullptr)
    {
        Genresult result = node->inner->QueryInterface(iid, out);
        if (result == GR_OK)
            return result;
        node = node->next;
    }
    return GR_INTERFACE_UNSUPPORTED;
}

// LAB_06f11990 (shared with the factory's AddRef).
unsigned long DACOM_API CInnerUnknown::AddRef()
{
    ++m_RefCount;
    return m_RefCount;
}

// LAB_06f119a0: last release runs the container destructor (FUN_06f11130) and free()s the
// calloc'd block.
unsigned long DACOM_API CInnerUnknown::Release()
{
    if (m_RefCount > 0)
        --m_RefCount;
    if (m_RefCount != 0)
        return m_RefCount;

    m_RefCount = 1;
    CSystemContainer* owner = m_Outer;
    if (owner != nullptr)
    {
        // This object uses zero-filled storage and placement construction.
        owner->~CSystemContainer();
        free(owner);
    }
    return 0;
}

// Inlined in LAB_06f118a0, on calloc'd memory: Inner.RefCount=1,
// Inner.Outer=this, Controlling=&Inner; Head/Tail/m_Aggregated/m_Loaded are calloc zeros.
CSystemContainer::CSystemContainer()
    : m_Head(nullptr), m_Tail(nullptr), m_Controlling(nullptr), m_Aggregated(0), m_Loaded(0)
{
    m_Inner.m_Outer = this;
    m_Controlling = &m_Inner;
}

// FUN_06f11130: AddRef the controlling unknown, then UnloadSystemComponents (FUN_06f11190).
CSystemContainer::~CSystemContainer()
{
    m_Controlling->AddRef();
    UnloadSystemComponents();
}

// FUN_06f11160 / 06f11170 / 06f11180: tail-jumps through Controlling (+0x1C).
Genresult DACOM_API CSystemContainer::QueryInterface(const char* iid, void** out)
{
    return m_Controlling->QueryInterface(iid, out);
}

unsigned long DACOM_API CSystemContainer::AddRef()
{
    return m_Controlling->AddRef();
}

unsigned long DACOM_API CSystemContainer::Release()
{
    return m_Controlling->Release();
}

Genresult DACOM_API CSystemContainer::Initialize()
{
    Genresult result = GR_OK;
    ComponentNode* previous = nullptr;
    ComponentNode* node = m_Head;
    while (node != nullptr)
    {
        if (node->aggregate != nullptr)
        {
            result = node->aggregate->Initialize();
            if (result != GR_OK)
            {
                if (previous != nullptr)
                    previous->next = node->next;
                else
                    m_Head = node->next;
                ReleaseNodeInner(node);
                delete node;
                if (m_Aggregated != 0)
                    return result;
                node = m_Head;
                previous = nullptr;
                continue;
            }
        }
        previous = node;
        node = node->next;
    }
    return result;
}

Genresult DACOM_API CSystemContainer::Shutdown()
{
    Genresult result = (Genresult)((intptr_t)(static_cast<ISystemContainer*>(this)));
    ComponentNode* node = m_Head;
    while (node != nullptr)
    {
        result = (Genresult)((intptr_t)(node->systemComponent));
        if (node->systemComponent != nullptr)
            result = node->systemComponent->Shutdown();
        node = node->next;
    }
    return result;
}

// LAB_06f111e0 (+ tail LAB_06f113d1): read [System] from the DACOM profile parser and
// aggregate one child per line ("Name [= Extra]").
Genresult DACOM_API CSystemContainer::LoadSystemComponents()
{
    if (m_Loaded != 0)
        return GR_OK;

    IProfileParser* parser = nullptr;
    if (g_Dacom->QueryInterface(Iids::g_ProfileParser, reinterpret_cast<void**>(&parser)) == GR_OK)
    {
        void* section = parser->OpenSection(g_SystemSection, 3);
        if (section != nullptr)
        {
            char line[LINE_BUFFER_SIZE];
            int lineIndex = 0;
            while (parser->ReadLine(section, lineIndex++, line, LINE_BUFFER_SIZE) != 0)
            {
                char* name = line;
                while (*name == ' ' || *name == '\t')
                    ++name;
                if (*name == ';' || *name == '\0')
                    continue;

                SystemAggDesc desc;
                desc.size = AGG_DESC_SIZE;
                desc.name = nullptr;
                desc.outer = nullptr;
                desc.innerOut = nullptr;
                desc.extra = nullptr;

                char* extra = strchr(name, '=');
                if (extra != nullptr)
                {
                    *extra = '\0';
                    do
                    {
                        ++extra;
                    } while (*extra == ' ' || *extra == '\t');
                }

                // operator new(0x14); retail has no null path (a null node faults), so
                // the throwing form is used.
                ComponentNode* node = new ComponentNode;
                node->inner = nullptr;
                node->next = nullptr;

                desc.name = name;
                desc.outer = static_cast<ISystemContainer*>(this);
                desc.innerOut = &node->inner;
                desc.extra = extra;

                char* token = strchr(name, ' ');
                if (token != nullptr)
                    *token = '\0';
                token = strchr(name, '\t');
                if (token != nullptr)
                    *token = '\0';

                const char* status = nullptr;
                if (g_Dacom->CreateInstance(reinterpret_cast<Aggdesc*>(&desc),
                                           reinterpret_cast<void**>(&node->object)) != GR_OK)
                {
                    status = g_StatusFailed;
                    ReleaseNodeInner(node);
                    delete node;
                }
                else
                {
                    status = g_StatusOk;
                    LinkAndProbeNode(this, node);
                }

                char scratch[FDUMP_SCRATCH_SIZE];
                g_Fdump((int)(FDUMP_NOTICE), g_FdumpPrefix, g_RetailSource, LOAD_COMPONENTS_LINE,
                      FormatNotice(scratch, g_LoadFormat, desc.name,
                                   desc.extra != nullptr ? desc.extra : g_EmptyExtra, status));
            }

            if (m_Aggregated == 0)
                Initialize();
            m_Loaded = 1;
        }
    }

    if (parser != nullptr)
        parser->Release();
    return GR_OK;
}

// FUN_06f11190: destroy nodes from the head; Head follows each deletion.
Genresult DACOM_API CSystemContainer::UnloadSystemComponents()
{
    while (m_Head != nullptr)
    {
        ComponentNode* node = m_Head;
        ComponentNode* next = node->next;
        ReleaseNodeInner(node);
        delete node;
        m_Head = next;
    }
    m_Tail = nullptr;
    m_Loaded = 0;
    return GR_OK;
}

// LAB_06f114b0: aggregate one child from a caller descriptor. Outer/innerOut are borrowed for
// the CreateInstance call and restored on both exits. No Initialize call here.
Genresult DACOM_API CSystemContainer::AddComponent(Aggdesc* desc)
{
    if (desc == nullptr)
        return GR_INVALID_PARMS;

    SystemAggDesc* systemDesc = reinterpret_cast<SystemAggDesc*>(desc);
    IDAComponent* savedOuter = systemDesc->outer;
    IDAComponent** savedInnerOut = systemDesc->innerOut;

    ComponentNode* node = new (std::nothrow) ComponentNode;
    if (node == nullptr)
        return GR_OUT_OF_MEMORY;
    node->inner = nullptr;
    node->next = nullptr;

    systemDesc->outer = static_cast<ISystemContainer*>(this);
    systemDesc->innerOut = &node->inner;
    Genresult result = g_Dacom->CreateInstance(desc, reinterpret_cast<void**>(&node->object));
    if (result != GR_OK)
    {
        systemDesc->outer = savedOuter;
        systemDesc->innerOut = savedInnerOut;
        ReleaseNodeInner(node);
        delete node;
        return result;
    }

    LinkAndProbeNode(this, node);
    systemDesc->outer = savedOuter;
    systemDesc->innerOut = savedInnerOut;
    return result;
}

// FUN_06f11690: default -1, RET 0xC, stop on GR_OK. Args forwarded as-is.
Genresult DACOM_API CSystemContainer::FindConnectionPoint(const char* iid, void** out)
{
    Genresult result = GR_GENERIC;
    IDAConnectionPointContainer* cached = nullptr;
    ComponentNode* node = m_Head;
    while (node != nullptr)
    {
        if (cached != nullptr)
        {
            cached->Release();
            cached = nullptr;
        }
        if (node->inner->QueryInterface(Iids::g_DAConnectionPointContainer,
                                        reinterpret_cast<void**>(&cached)) == GR_OK)
        {
            result = cached->FindConnectionPoint(iid, out);
            if (result == GR_OK)
                break;
        }
        node = node->next;
    }
    if (cached != nullptr)
        cached->Release();
    return result;
}

// FUN_06f11710: default 1, RET 0xC, stop on GR_OK. Not OLE Enum (1 arg).
Genresult DACOM_API CSystemContainer::EnumConnectionPoints(void* arg0, void* arg1)
{
    Genresult result = 1;
    IDAConnectionPointContainer* cached = nullptr;
    ComponentNode* node = m_Head;
    while (node != nullptr)
    {
        if (cached != nullptr)
        {
            cached->Release();
            cached = nullptr;
        }
        if (node->inner->QueryInterface(Iids::g_DAConnectionPointContainer,
                                        reinterpret_cast<void**>(&cached)) == GR_OK)
        {
            result = cached->EnumConnectionPoints(arg0, arg1);
            if (result == GR_OK)
                break;
        }
        node = node->next;
    }
    if (cached != nullptr)
        cached->Release();
    return result;
}

// FUN_06f110e0: refuse an Extra of exactly "SystemContainer" (16-byte compare, NUL
// included), else adopt the outer unknown when one is given.
Genresult CSystemContainer::BindOuter(SystemAggDesc* desc)
{
    if (desc->extra != nullptr && strcmp(desc->extra, g_ComponentName) == 0)
        return GR_GENERIC;
    if (desc->outer != nullptr)
    {
        m_Controlling = desc->outer;
        *desc->innerOut = &m_Inner;
        m_Aggregated = 1;
    }
    return GR_OK;
}

// Inlined in FUN_06f117a0.
CSystemContainerFactory::CSystemContainerFactory() : CDacomComponentFactory(g_ComponentName) {}

// LAB_06f118a0.
Genresult DACOM_API CSystemContainerFactory::CreateInstance(Aggdesc* desc, void** instance)
{
    SystemAggDesc* systemDesc = reinterpret_cast<SystemAggDesc*>(desc);
    if (systemDesc->size != AGG_DESC_SIZE || strcmp(systemDesc->name, m_Name) != 0)
    {
        *instance = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    // calloc'd storage with placement construction, freed with free() on release.
    void* memory = calloc(sizeof(CSystemContainer), 1);
    if (memory == nullptr)
    {
        *instance = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    CSystemContainer* object = new (memory) CSystemContainer();

    Genresult result = object->BindOuter(systemDesc);
    if (result != GR_OK)
    {
        object->~CSystemContainer();
        free(object);
        *instance = nullptr;
        return result;
    }

    *instance = static_cast<ISystemContainer*>(object);
    return result;
}

// FUN_06f117a0: operator_new(0xC) (silent return on null), register, drop the creation ref.
static void RegisterSystemContainer(ICOManager* dacom)
{
    CSystemContainerFactory* factory = new (std::nothrow) CSystemContainerFactory();
    if (factory == nullptr)
        return;
    dacom->RegisterComponent(factory, g_ComponentName, reinterpret_cast<void*>(REGISTER_PRIORITY));
    factory->Release();
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID)
{
    // FUN_06f117f0: only PROCESS_ATTACH does anything; DETACH does not
    // unregister or release DAT_06f13194.
    if (reason != DLL_PROCESS_ATTACH)
        return TRUE;

    g_Module = instance;
    DisableThreadLibraryCalls(instance);
    g_Dacom = DACOM_Acquire();
    // A second DACOM_Acquire call feeds the registration, not DAT_06f13194.
    RegisterSystemContainer(DACOM_Acquire());
    return TRUE;
}
