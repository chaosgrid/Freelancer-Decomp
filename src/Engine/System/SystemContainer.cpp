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
#include "DACOM/DacomInnerUnknown.h"       // CDacomInnerUnknown
#include "LuaProfile/LuaProfile.h"
#include "System/System.h"

#include <new>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>


// Constants local to this file.
namespace
{
    const unsigned long REGISTER_PRIORITY = 0x40000000;
    const int LOAD_COMPONENTS_LINE = 0x123;

    const char g_ComponentName[] = "SystemContainer";  // s_SystemContainer_06f13080
    const char g_SystemSection[] = "System";            // s_System_06f13154
    const char g_StatusOk[] = "[OK]";                   // DAT_06f13140
    const char g_StatusFailed[] = "[FAILED]";           // s_[FAILED]_06f13148
    const char g_EmptyExtra[] = "";                     // DAT_06f13190 (zero dword)
    const char g_LoadFormat[] = "SystemContainer: LoadSystemComponents: Loading '%s' [%s] returned %s";
    const char g_SourcePath[] =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\System\\SysContainer.cpp";
    const char g_FdumpPrefix[] = "%s(%d) : NOTICE:General:%s";
    const unsigned int FDUMP_SCRATCH_SIZE = 0x2000; // FormatFdumpText's cap
    const unsigned int LINE_BUFFER_SIZE = 0x100;    // ReadLine buffer @06f11246
} // namespace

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
    ComponentNode* Next;
    IDAComponent* Inner;
    IDAComponent* Object;
    ISystemComponent* SystemComponent;
    IAggregateComponent* Aggregate;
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
    Genresult DACOM_API AddComponent(ComponentDesc* desc) override;

    Genresult DACOM_API FindConnectionPoint(const char* iid, void** out) override;
    Genresult DACOM_API EnumConnectionPoints(void* arg0, void* arg1) override;

    Genresult BindOuter(AggregatedComponentDesc* desc);
    // The inner unknown's QueryInterface and its destruction of the container at a count of 0.
    Genresult NonDelegatingQueryInterface(const char* iid, void** out);
    void DestroyFromInner();
    // Appends the node to the component list and probes its system and aggregate faces.
    void LinkAndProbeNode(ComponentNode* node);

private:
    struct LayoutCheck;

    ComponentNode* m_Head;
    ComponentNode* m_Tail;
    CDacomInnerUnknown<CSystemContainer> m_Inner;
    IDAComponent* m_Controlling;
    unsigned long m_Aggregated;
    unsigned long m_Loaded;
};

struct CSystemContainer::LayoutCheck
{
    static_assert(offsetof(CSystemContainer, m_Head) == 0x08, "Head at +8");
    static_assert(offsetof(CSystemContainer, m_Tail) == 0x0C, "Tail at +0xC");
    static_assert(offsetof(CSystemContainer, m_Inner) == 0x10, "Inner at +0x10");
    static_assert(offsetof(CSystemContainer, m_Controlling) == 0x1C, "Controlling at +0x1C");
    static_assert(offsetof(CSystemContainer, m_Aggregated) == 0x20, "bAggregated at +0x20");
    static_assert(offsetof(CSystemContainer, m_Loaded) == 0x24, "bLoaded at +0x24");
};
static_assert(sizeof(CSystemContainer) == 0x28, "calloc(0x28, 1) @06f118f6");

// QueryInterface LAB_06f11830 (*Out = 0, then an exact compare with "1.11_IComponentFactory"),
// AddRef and Release FUN_06f11870 are CDacomComponentFactory's.
// Retail size 0xc.
class CSystemContainerFactory final : public CDacomComponentFactory
{
public:
    CSystemContainerFactory();

    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override;
};

ICOManager* g_Dacom = nullptr; // DAT_06f13194
HMODULE g_Module = nullptr;    // DAT_06f13198

// Helpers local to this file.
namespace
{
    // Smart-pointer release of node->Inner, inlined three times in retail.
    void ReleaseNodeInner(ComponentNode* node)
    {
        if (node->Inner != nullptr)
        {
            node->Inner->Release();
            node->Inner = nullptr;
        }
    }

} // namespace

void CSystemContainer::LinkAndProbeNode(ComponentNode* node)
{
    if (m_Tail != nullptr)
        m_Tail->Next = node;
    else
        m_Head = node;
    m_Tail = node;

    if (node->Inner->QueryInterface(Iids::g_SystemComponent,
                                    reinterpret_cast<void**>(&node->SystemComponent)) == GR_OK)
        node->SystemComponent->Release();

    if (node->Inner->QueryInterface(Iids::g_AggregateComponent,
                                    reinterpret_cast<void**>(&node->Aggregate)) == GR_OK)
        node->Aggregate->Release();
}

Genresult CSystemContainer::NonDelegatingQueryInterface(const char* iid, void** out)
{
    static const InterfaceEntry table[] = {
        {Iids::g_SystemContainer, 0},            // 06f1205c / 06f12060
        {Iids::g_AggregateComponent, 0},         // 06f12064 / 06f12068
        {Iids::g_SystemComponent, 0},            // 06f1206c / 06f12070
        {Iids::g_DAConnectionPointContainer, 4}, // 06f12074 / 06f12078
        {nullptr, 0},                          // 06f1207c
    };

    // A miss stores null in *out; the components of the container are asked next.
    if (QueryInterfaceTable(this, table, iid, out) == GR_OK)
        return GR_OK;

    ComponentNode* node = m_Head;
    while (node != nullptr)
    {
        Genresult result = node->Inner->QueryInterface(iid, out);
        if (result == GR_OK)
            return result;
        node = node->Next;
    }
    return GR_INTERFACE_UNSUPPORTED;
}

// LAB_06f119a0 (inner Release at a count of 0): the container destructor (FUN_06f11130), then
// free() of the calloc'd block.
void CSystemContainer::DestroyFromInner()
{
    this->~CSystemContainer();
    free(this);
}

// Inlined in LAB_06f118a0, on calloc'd memory: Inner.RefCount=1,
// Inner.Outer=this, Controlling=&Inner; Head/Tail/m_Aggregated/m_Loaded are calloc zeros.
CSystemContainer::CSystemContainer()
    : m_Head(nullptr), m_Tail(nullptr), m_Inner(this), m_Controlling(nullptr), m_Aggregated(0), m_Loaded(0)
{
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
        if (node->Aggregate != nullptr)
        {
            result = node->Aggregate->Initialize();
            if (result != GR_OK)
            {
                if (previous != nullptr)
                    previous->Next = node->Next;
                else
                    m_Head = node->Next;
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
        node = node->Next;
    }
    return result;
}

Genresult DACOM_API CSystemContainer::Shutdown()
{
    Genresult result = (Genresult)((intptr_t)(static_cast<ISystemContainer*>(this)));
    ComponentNode* node = m_Head;
    while (node != nullptr)
    {
        result = (Genresult)((intptr_t)(node->SystemComponent));
        if (node->SystemComponent != nullptr)
            result = node->SystemComponent->Shutdown();
        node = node->Next;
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

                AggregatedComponentDesc desc;
                desc.Size = sizeof(AggregatedComponentDesc);
                desc.InterfaceName = nullptr;
                desc.Outer = nullptr;
                desc.InnerOut = nullptr;
                desc.Value = nullptr;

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
                node->Inner = nullptr;
                node->Next = nullptr;

                desc.InterfaceName = name;
                desc.Outer = static_cast<ISystemContainer*>(this);
                desc.InnerOut = &node->Inner;
                desc.Value = extra;

                char* token = strchr(name, ' ');
                if (token != nullptr)
                    *token = '\0';
                token = strchr(name, '\t');
                if (token != nullptr)
                    *token = '\0';

                const char* status = nullptr;
                if (g_Dacom->CreateInstance(&desc,
                                           reinterpret_cast<void**>(&node->Object)) != GR_OK)
                {
                    status = g_StatusFailed;
                    ReleaseNodeInner(node);
                    delete node;
                }
                else
                {
                    status = g_StatusOk;
                    LinkAndProbeNode(node);
                }

                char scratch[FDUMP_SCRATCH_SIZE];
                g_Fdump((int)(FDUMP_NOTICE), g_FdumpPrefix, g_SourcePath, LOAD_COMPONENTS_LINE,
                      FormatFdumpText(scratch, g_LoadFormat, desc.InterfaceName,
                                   desc.Value != nullptr ? desc.Value : g_EmptyExtra, status));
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
        ComponentNode* next = node->Next;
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
Genresult DACOM_API CSystemContainer::AddComponent(ComponentDesc* desc)
{
    if (desc == nullptr)
        return GR_INVALID_PARMS;

    AggregatedComponentDesc* systemDesc = static_cast<AggregatedComponentDesc*>(desc);
    IDAComponent* savedOuter = systemDesc->Outer;
    IDAComponent** savedInnerOut = systemDesc->InnerOut;

    ComponentNode* node = new (std::nothrow) ComponentNode;
    if (node == nullptr)
        return GR_OUT_OF_MEMORY;
    node->Inner = nullptr;
    node->Next = nullptr;

    systemDesc->Outer = static_cast<ISystemContainer*>(this);
    systemDesc->InnerOut = &node->Inner;
    Genresult result = g_Dacom->CreateInstance(desc, reinterpret_cast<void**>(&node->Object));
    if (result != GR_OK)
    {
        systemDesc->Outer = savedOuter;
        systemDesc->InnerOut = savedInnerOut;
        ReleaseNodeInner(node);
        delete node;
        return result;
    }

    LinkAndProbeNode(node);
    systemDesc->Outer = savedOuter;
    systemDesc->InnerOut = savedInnerOut;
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
        if (node->Inner->QueryInterface(Iids::g_DAConnectionPointContainer,
                                        reinterpret_cast<void**>(&cached)) == GR_OK)
        {
            result = cached->FindConnectionPoint(iid, out);
            if (result == GR_OK)
                break;
        }
        node = node->Next;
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
        if (node->Inner->QueryInterface(Iids::g_DAConnectionPointContainer,
                                        reinterpret_cast<void**>(&cached)) == GR_OK)
        {
            result = cached->EnumConnectionPoints(arg0, arg1);
            if (result == GR_OK)
                break;
        }
        node = node->Next;
    }
    if (cached != nullptr)
        cached->Release();
    return result;
}

// FUN_06f110e0: refuse an Extra of exactly "SystemContainer" (16-byte compare, NUL
// included), else adopt the outer unknown when one is given.
Genresult CSystemContainer::BindOuter(AggregatedComponentDesc* desc)
{
    if (desc->Value != nullptr && strcmp(desc->Value, g_ComponentName) == 0)
        return GR_GENERIC;
    if (desc->Outer != nullptr)
    {
        m_Controlling = desc->Outer;
        *desc->InnerOut = &m_Inner;
        m_Aggregated = 1;
    }
    return GR_OK;
}

// Inlined in FUN_06f117a0.
CSystemContainerFactory::CSystemContainerFactory() : CDacomComponentFactory(g_ComponentName) {}

// LAB_06f118a0.
Genresult DACOM_API CSystemContainerFactory::CreateInstance(ComponentDesc* desc, void** instance)
{
    AggregatedComponentDesc* systemDesc = static_cast<AggregatedComponentDesc*>(desc);
    if (systemDesc->Size != sizeof(AggregatedComponentDesc) || strcmp(systemDesc->InterfaceName, Name) != 0)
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

// Helpers local to this file.
namespace
{
    // FUN_06f117a0: operator_new(0xC) (silent return on null), register, drop the creation ref.
    void RegisterSystemContainer(ICOManager* dacom)
    {
        CSystemContainerFactory* factory = new (std::nothrow) CSystemContainerFactory();
        if (factory == nullptr)
            return;
        dacom->RegisterComponent(factory, g_ComponentName, reinterpret_cast<void*>(REGISTER_PRIORITY));
        factory->Release();
    }
} // namespace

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
