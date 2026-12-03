// The ILua component: a private Lua 3.2 VM exposed as a profile parser, so INI-like profile
// sections can come from Lua tables, plus a call of a Lua global by name.
//
// CFLuaObject implements ILua, IProfileParser and IAggregateComponent; CFLuaFactory creates it
// from an aggregation descriptor and CInnerUnknown is the inner unknown. In retail nothing
// creates "ILua" on the game path (INI loading goes through dacom's built-in parser). The ABI is
// src/include/LuaProfile/LuaProfile.h; the VM is in lua32/. See docs/re/luaprofile.md.
//
// Retail: luaprofile.dll, Src\LuaProfile\LuaProfile.cpp.

#include "LuaProfileInternal.h"
#include "DACOM/DacomComponentFactory.h"   // CDacomComponentFactory

#include <new>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

extern "C"
{
#include "lua32/include/lua.h"
}

class CFLuaObject;

class CInnerUnknown final : public IDAComponent
{
public:
    CInnerUnknown();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    unsigned long m_RefCount;
    CFLuaObject* m_Owner;
};

class CFLuaObject final : public ILua, public IProfileParser, public IAggregateComponent
{
public:
    CFLuaObject();
    ~CFLuaObject();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    Genresult DACOM_API InvokeGlobal(const char* name, FLuaTaggedValue* outValue,
                                     int argc, FLuaTaggedValue* const* argv) override;

    Genresult DACOM_API LoadFile(const char* path, unsigned int flags) override;
    int DACOM_API EnumerateSections(SectionEnumCallback callback, void* context) override;
    void* DACOM_API OpenSection(const char* name, unsigned int flags) override;
    int DACOM_API CloseSection(void* handle) override;
    int DACOM_API ReadLine(void* handle, int index, char* buffer, unsigned int bufferSize) override;
    int DACOM_API GetString(void* handle, const char* key, char* buffer,
                            unsigned int bufferSize) override;

    Genresult DACOM_API Initialize() override;

    void BindOuter(FLuaAggDesc* desc);
    void OpenLuaVm();
    void CloseLuaVm();

    lua_State* m_LuaState;
    SectionHandle* m_SectionList;
    int m_ExtraLuaRef;
    IDAComponent* m_Controlling;
    CInnerUnknown m_Inner;
};

static_assert(offsetof(CFLuaObject, m_LuaState) == 0x0C, "lua_State* @ +0xC");
static_assert(offsetof(CFLuaObject, m_SectionList) == 0x10, "section list @ +0x10");
static_assert(offsetof(CFLuaObject, m_ExtraLuaRef) == 0x14, "extra Lua ref @ +0x14");
static_assert(offsetof(CFLuaObject, m_Controlling) == 0x18, "controlling unknown @ +0x18");
static_assert(offsetof(CFLuaObject, m_Inner) == 0x1C, "inner IUnknown @ +0x1C");
static_assert(sizeof(CFLuaObject) == LUA_OBJECT_SIZE, "calloc(1, 0x28)");
static_assert(offsetof(CInnerUnknown, m_RefCount) == 4, "inner refcount @ object+0x20");
static_assert(offsetof(CInnerUnknown, m_Owner) == 8, "inner back-ptr @ object+0x24");
static_assert(offsetof(FLuaTaggedValue, payload) == 8, "FUN_06801690 payload @ +8");

// QueryInterface LAB_068018e0 (*Out = 0, compare 0x17 bytes, then *Out = this and AddRef via
// vt+4), AddRef and Release are CDacomComponentFactory's.
class CFLuaFactory final : public CDacomComponentFactory
{
public:
    CFLuaFactory();

    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override;
};

static_assert(sizeof(CFLuaFactory) == FACTORY_SIZE, "factory operator_new(0xC)");
static_assert(offsetof(CFLuaFactory, m_RefCount) == 4, "factory refcount @ +4");
static_assert(offsetof(CFLuaFactory, m_Name) == 8, "factory name ILua @ +8");

// PE file 0xD118 / 0xD020 — TAB-separated, 0-based i, next/nextvar, string|number only.
static char g_GetProfileLine[] =
    "function __get_profile_line (i)\tlocal n, v = nextvar(nil)\twhile n do\t\tlocal t = type(v);\t\t"
    "if (t == \"string\" or t == \"number\") then\t\t\tif i == 0 then\t\t\t\treturn n, v;\t\t\telse\t\t\t\t"
    "i = i - 1;\t\t\tend\t\tend\t\tn, v = nextvar(n);\tend\treturn nil;end";

static char g_GetTableLine[] =
    "function __get_table_line (table, i)\tlocal n, v = next(table, nil)\twhile n do\t\tlocal t = type(v);\t\t"
    "if (t == \"string\" or t == \"number\") then\t\t\tif i == 0 then\t\t\t\treturn n, v;\t\t\telse\t\t\t\t"
    "i = i - 1;\t\t\tend\t\tend\t\tn, v = next(table, n);\tend\treturn nil;end";

static_assert(sizeof(g_GetTableLine) == 0xF8, "PE __get_table_line 0xF7 + NUL");
static_assert(sizeof(g_GetProfileLine) == 0xEB, "PE __get_profile_line 0xEA + NUL");

static const char g_FdumpPath[] =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\LuaProfile\\LuaProfile.cpp";
static const char g_FdumpFmt[] = "%s(%d) : ERROR:General:%s";
static const int FDUMP_LINE = 0x167;

// LAB_06801120: FDUMP is called through the import with no null test.
extern "C" static void LuaErrorMessage(void)
{
    lua_Object param = lua_getparam(1);
    if (lua_isstring(param) == 0)
        return;
    char* message = lua_getstring(param);
    g_Fdump(FDUMP_ERROR, g_FdumpFmt, g_FdumpPath, FDUMP_LINE, message);
}

// Inlined strcmp (06801970, 06801a45): no null tests.
static bool ExactMatch(const char* left, const char* right)
{
    unsigned int index = 0;
    for (;;)
    {
        if (left[index] != right[index])
            return false;
        if (left[index] == '\0')
            return true;
        ++index;
    }
}

// Inlined strlen: every retail site has a non-null string here.
static int StringLength(const char* text)
{
    return (int)(strlen(text));
}

enum LuaValueTag : unsigned int
{
    LUA_FLOAT_VALUE = 5,
    LUA_DOUBLE_VALUE = 6,
    LUA_STRING_VALUE = 9
};

static void PushInvokeArg(FLuaTaggedValue* rec)
{
    unsigned int tag = rec->tag;
    if (tag == LUA_STRING_VALUE)
    {
        lua_pushstring(rec->payload.string);
        return;
    }

    double number = 0.0;
    if (((tag & 0x4000) == 0) && ((tag & 0x1000) != 0))
    {
        if ((tag & 0xfff) == 4)
            number = (double)(rec->payload.longLong);
        else if ((char)(tag >> 8) < 0)
            number = (double)(rec->payload.intValue);
        else
            number = (double)(rec->payload.uInt);
    }
    else if (tag == LUA_FLOAT_VALUE)
        number = (double)(rec->payload.floatValue);
    else if (tag == LUA_DOUBLE_VALUE)
        number = rec->payload.number;
    lua_pushnumber(number);
}

// LAB_068013b0 tail. The value string is fetched only where retail
// fetches it: after the key copy, and never when the key alone fills the buffer.
static int FormatKeyValue(char* buffer, unsigned int bufferSize, const char* key, lua_Object valueObj)
{
    if (buffer == nullptr || bufferSize == 0)
    {
        int length = StringLength(key);
        char* value = lua_getstring(valueObj);
        if (value != nullptr)
            length += StringLength(value);
        return length + 1;
    }

    unsigned int keyLen = (unsigned int)(strlen(key));
    if (keyLen >= bufferSize)
    {
        strncpy(buffer, key, bufferSize);
    }
    else
    {
        strncpy(buffer, key, keyLen);
        unsigned int used = keyLen;
        if (keyLen + 1 < bufferSize)
        {
            buffer[keyLen] = '=';
            used = keyLen + 1;
        }
        char* value = lua_getstring(valueObj);
        if (value != nullptr)
            strncpy(buffer + used, value, bufferSize - used);
    }
    buffer[bufferSize - 1] = '\0';
    return StringLength(buffer);
}

CInnerUnknown::CInnerUnknown() : m_RefCount(1), m_Owner(nullptr) {}

Genresult DACOM_API CInnerUnknown::QueryInterface(const char* iid, void** out)
{
    IDAComponent* facet = nullptr;
    if (ExactMatch(g_InnerILua, iid))
        facet = static_cast<ILua*>(m_Owner);
    else if (ExactMatch(g_InnerProfileParser, iid))
        facet = static_cast<IProfileParser*>(m_Owner);
    else if (ExactMatch(g_InnerAggregate, iid))
        facet = static_cast<IAggregateComponent*>(m_Owner);
    else
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    facet->AddRef();
    *out = facet;
    return GR_OK;
}

unsigned long DACOM_API CInnerUnknown::AddRef()
{
    ++m_RefCount;
    return m_RefCount;
}

unsigned long DACOM_API CInnerUnknown::Release()
{
    if (m_RefCount > 0)
        --m_RefCount;
    unsigned long remaining = m_RefCount;
    if (remaining != 0)
        return remaining;

    // LAB_06801b00: the back-pointer is read but not cleared; the object dies with it.
    m_RefCount = 1;
    CFLuaObject* object = m_Owner;
    if (object != nullptr)
    {
        // Pairs with the zero-filled allocation and placement construction.
        object->~CFLuaObject();
        free(object);
    }
    remaining = 0;
    return remaining;
}

CFLuaObject::CFLuaObject()
    : m_LuaState(nullptr)
    , m_SectionList(nullptr)
    , m_ExtraLuaRef(-1)
    , m_Controlling(nullptr)
    , m_Inner()
{
    m_Inner.m_Owner = this;
    m_Inner.m_RefCount = 1;
    m_Controlling = &m_Inner;
    OpenLuaVm();
}

CFLuaObject::~CFLuaObject()
{
    CloseLuaVm();
}

void CFLuaObject::OpenLuaVm()
{
    lua_State* previous = lua_setstate(nullptr);
    lua_open();
    lua_dostring(g_GetProfileLine);
    lua_dostring(g_GetTableLine);
    // Retail FUN_06801000: lua_pushcclosure(LAB_06801120, 0) + FUN_06801e80
    // (lua_seterrormethod — hardcoded _ERRORMESSAGE).
    lua_pushcfunction(&LuaErrorMessage);
    lua_seterrormethod();
    m_LuaState = lua_setstate(previous);
}

void CFLuaObject::CloseLuaVm()
{
    lua_State* ours = m_LuaState;
    lua_State* previous = lua_setstate(ours);

    // FUN_06801080: the list head (+0x10) and the state (+0xC) are left as they are; the
    // object is freed right after (LAB_06801b00).
    SectionHandle* node = m_SectionList;
    while (node != nullptr)
    {
        SectionHandle* next = node->next;
        if (node->luaRef != -1)
            lua_unref(node->luaRef);
        node->luaRef = -1;
        delete node;
        node = next;
    }

    lua_close();
    if (previous != ours)
        lua_setstate(previous);
    if (m_ExtraLuaRef != -1)
        lua_unref(m_ExtraLuaRef);
    m_ExtraLuaRef = -1;
}

// LAB_06801950: +0x18 = Desc->Outer; a null outer means +0x18 = &inner, else
// *Desc->innerOut = &inner (no null test on innerOut).
void CFLuaObject::BindOuter(FLuaAggDesc* desc)
{
    m_Controlling = desc->outer;
    if (desc->outer == nullptr)
        m_Controlling = &m_Inner;
    else
        *desc->innerOut = &m_Inner;
}

// LAB_06801b40/b50/b60 (+ the -4/-8 adjustors b70..bc0): tail-jump through +0x18, no test.
Genresult DACOM_API CFLuaObject::QueryInterface(const char* iid, void** out)
{
    return m_Controlling->QueryInterface(iid, out);
}

unsigned long DACOM_API CFLuaObject::AddRef()
{
    return m_Controlling->AddRef();
}

unsigned long DACOM_API CFLuaObject::Release()
{
    return m_Controlling->Release();
}

Genresult DACOM_API CFLuaObject::InvokeGlobal(const char* name, FLuaTaggedValue* outValue,
                                           int argc, FLuaTaggedValue* const* argv)
{
    // Lua 3.2 takes char* for read-only strings, hence the const_casts in this file.
    lua_State* previous = lua_setstate(m_LuaState);
    lua_Object func = lua_getglobal(const_cast<char*>(name));
    if (func == LUA_NOOBJECT || lua_isfunction(func) == 0)
        return GR_INVALID_PARMS;

    int argIndex = 0;
    while (argIndex < argc)
    {
        FLuaTaggedValue* rec = argv[argIndex];
        PushInvokeArg(rec);
        ++argIndex;
    }

    lua_callfunction(func);

    FLuaTaggedValue* out = outValue;
    if (out != nullptr)
    {
        lua_Object result = lua_getparam(1);
        if (lua_isnil(result) == 0)
        {
            if (lua_isstring(result) != 0)
            {
                char* text = lua_getstring(result);
                out->tag = LUA_STRING_VALUE;
                out->unused = 0;
                out->payload.string = _strdup(text);
                lua_setstate(previous);
                return GR_OK;
            }
            out->tag = LUA_DOUBLE_VALUE;
            out->unused = 0;
            out->payload.number = lua_getnumber(result);
        }
    }

    lua_setstate(previous);
    return GR_OK;
}

Genresult DACOM_API CFLuaObject::LoadFile(const char* path, unsigned int flags)
{
    if (flags != 0)
        return (Genresult)-1;

    lua_State* previous = lua_setstate(m_LuaState);
    lua_dofile(const_cast<char*>(path));
    lua_setstate(previous);
    return GR_OK;
}

int DACOM_API CFLuaObject::EnumerateSections(SectionEnumCallback callback, void* context)
{
    if (callback == nullptr)
        return 0;

    SectionEnumCallback enumCb = callback;
    lua_State* previous = lua_setstate(m_LuaState);

    char* name = lua_nextvar(nullptr);
    while (name != nullptr)
    {
        lua_getparam(1);
        lua_Object global = lua_getglobal(name);
        if (lua_istable(global) != 0)
        {
            IProfileParser* parser = this;
            void* parserOrZero = parser;
            if ((uintptr_t)parser == 4)
                parserOrZero = nullptr;
            if (enumCb(parserOrZero, name, context) == 0)
            {
                // Retail LAB_068011b0: callback 0 jumps to RET without restore
                // of DAT_0680e604 (same as InvokeGlobal fail).
                return 0;
            }
        }
        name = lua_nextvar(name);
    }

    lua_setstate(previous);
    return 1;
}

void* DACOM_API CFLuaObject::OpenSection(const char* name, unsigned int flags)
{
    // LAB_06801250: only Flags is tested; Name is dereferenced unconditionally.
    if (flags != 3)
        return nullptr;

    lua_State* previous = lua_setstate(m_LuaState);
    SectionHandle* handle = nullptr;

    if (name[0] == '$' && name[1] == '\0')
    {
        handle = new (std::nothrow) SectionHandle{};
        if (handle != nullptr)
            handle->luaRef = -1;
    }
    else
    {
        lua_Object table = lua_getglobal(const_cast<char*>(name));
        if (table != LUA_NOOBJECT && lua_istable(table) != 0)
        {
            lua_pushobject(table);
            int ref = lua_ref(0);
            handle = new (std::nothrow) SectionHandle{};
            // Retail (LAB_06801250) stores through the new handle untested; the port tests it
            // like the "$" branch above and answers null.
            if (handle != nullptr)
                handle->luaRef = ref;
        }
    }

    if (handle != nullptr)
    {
        handle->next = m_SectionList;
        m_SectionList = handle;
    }

    lua_setstate(previous);
    return handle;
}

int DACOM_API CFLuaObject::CloseSection(void* handle)
{
    SectionHandle* target = static_cast<SectionHandle*>(handle);
    if (target == nullptr)
        return 0;

    SectionHandle* previousNode = nullptr;
    SectionHandle* node = m_SectionList;
    while (node != nullptr)
    {
        if (node == target)
        {
            if (previousNode != nullptr)
                previousNode->next = node->next;
            else
                m_SectionList = node->next;

            lua_State* previous = lua_setstate(m_LuaState);
            if (node->luaRef != -1)
                lua_unref(node->luaRef);
            node->luaRef = -1;
            delete node;
            lua_setstate(previous);
            return 1;
        }
        previousNode = node;
        node = node->next;
    }
    return 0;
}

int DACOM_API CFLuaObject::ReadLine(void* handle, int index, char* buffer, unsigned int bufferSize)
{
    SectionHandle* target = static_cast<SectionHandle*>(handle);
    if (target == nullptr)
        return 0;

    lua_State* previous = lua_setstate(m_LuaState);
    int copied = 0;

    if (target->luaRef == -1)
    {
        lua_Object func = lua_getglobal(const_cast<char*>("__get_profile_line"));
        if (func != LUA_NOOBJECT)
            lua_pushnumber((double)((unsigned int)(index)));
        copied = 0;
    }
    else
    {
        lua_Object table = lua_getref(target->luaRef);
        if (table != LUA_NOOBJECT)
        {
            lua_Object func = lua_getglobal(const_cast<char*>("__get_table_line"));
            if (func != LUA_NOOBJECT)
            {
                lua_pushobject(table);
                lua_pushnumber((double)((unsigned int)(index)));
                if (lua_callfunction(func) == 0)
                {
                    lua_Object keyObj = lua_getparam(1);
                    lua_Object valueObj = lua_getparam(2);
                    if (keyObj != LUA_NOOBJECT && valueObj != LUA_NOOBJECT && lua_isnil(keyObj) == 0)
                    {
                        char* key = lua_getstring(keyObj);
                        if (key != nullptr)
                            copied = FormatKeyValue(buffer, bufferSize, key, valueObj);
                    }
                }
            }
        }
    }

    lua_setstate(previous);
    return copied;
}

int DACOM_API CFLuaObject::GetString(void* handle, const char* key, char* buffer, unsigned int bufferSize)
{
    SectionHandle* target = static_cast<SectionHandle*>(handle);
    if (target == nullptr)
        return 0;

    lua_State* previous = lua_setstate(m_LuaState);
    lua_Object value = LUA_NOOBJECT;

    if (target->luaRef == -1)
    {
        value = lua_getglobal(const_cast<char*>(key));
    }
    else
    {
        lua_Object table = lua_getref(target->luaRef);
        if (table == LUA_NOOBJECT)
        {
            lua_setstate(previous);
            return 0;
        }
        lua_pushobject(table);
        lua_pushstring(const_cast<char*>(key));
        value = lua_gettable();
    }

    char* source = lua_getstring(value);
    if (source == nullptr)
    {
        lua_setstate(previous);
        return 0;
    }

    if (buffer != nullptr && bufferSize != 0)
    {
        strncpy(buffer, source, bufferSize);
        buffer[bufferSize - 1] = '\0';
        source = buffer;
    }

    int length = StringLength(source);
    lua_setstate(previous);
    return length;
}

Genresult DACOM_API CFLuaObject::Initialize()
{
    return GR_OK;
}

CFLuaFactory::CFLuaFactory() : CDacomComponentFactory(g_ComponentName) {}

Genresult DACOM_API CFLuaFactory::CreateInstance(Aggdesc* desc, void** instance)
{
    FLuaAggDesc* luaDesc = reinterpret_cast<FLuaAggDesc*>(desc);
    if (luaDesc->size != AGG_DESC_SIZE || !ExactMatch(luaDesc->name, m_Name))
    {
        *instance = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    // Zero-filled storage, as retail.
    void* memory = calloc(LUA_OBJECT_SIZE, 1);
    if (memory == nullptr)
    {
        *instance = nullptr;
        return GR_OUT_OF_MEMORY;
    }

    CFLuaObject* object = new (memory) CFLuaObject();
    object->BindOuter(luaDesc);
    *instance = static_cast<ILua*>(object);
    return GR_OK;
}

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason != DLL_PROCESS_ATTACH)
        return TRUE;

    DisableThreadLibraryCalls(module);

    CFLuaFactory* factory = new (std::nothrow) CFLuaFactory();

    // FUN_06801870: RegisterComponent (vt+0x10) and the factory Release (vt+8) run with
    // no null test on either the factory or DACOM_Acquire's result.
    ICOManager* dacom = DACOM_Acquire();
    dacom->RegisterComponent(factory, g_ComponentName,
                             reinterpret_cast<void*>(REGISTER_PRIORITY));
    factory->Release();
    return TRUE;
}
