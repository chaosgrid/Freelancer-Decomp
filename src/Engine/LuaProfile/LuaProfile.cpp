// The ILua component: a private Lua 3.2 VM exposed as a profile parser, so INI-like profile
// sections can come from Lua tables, plus a call of a Lua global by name.
//
// CFLuaObject implements ILua, IProfileParser and IAggregateComponent; CFLuaFactory creates it
// from an aggregation descriptor and CDacomInnerUnknown is the inner unknown. In retail nothing
// creates "ILua" on the game path (INI loading goes through dacom's built-in parser). The ABI is
// src/include/LuaProfile/LuaProfile.h; the VM is in lua32/. See docs/re/luaprofile.md.
//
// Retail: luaprofile.dll, Src\LuaProfile\LuaProfile.cpp.

#include "LuaProfileInternal.h"
#include "DACOM/DacomComponentFactory.h"
#include "DACOM/DacomInnerUnknown.h"

#include <new>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

extern "C"
{
#include "lua32/include/lua.h"
}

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

    void BindOuter(AggregatedComponentDesc* desc);
    void OpenLuaVm();
    void CloseLuaVm();

private:
    lua_State* m_LuaState;
    SectionHandle* m_SectionList;
    int m_ExtraLuaRef;
    IDAComponent* m_Controlling;
    CDacomInnerUnknown<CFLuaObject> m_Inner;

public:
    // The inner unknown's QueryInterface and its destruction of the object at a count of 0.
    Genresult NonDelegatingQueryInterface(const char* iid, void** out);
    void DestroyFromInner();
};

// The factory of the "ILua" component; QueryInterface, AddRef and Release are
// CDacomComponentFactory's.
class CFLuaFactory final : public CDacomComponentFactory
{
public:
    CFLuaFactory();

    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override;
};

// Variables local to this file.
namespace
{
    // The Lua helpers of ReadLine: tab-separated, 0-based i, string and number values only.
    char g_GetProfileLine[] =
        "function __get_profile_line (i)\tlocal n, v = nextvar(nil)\twhile n do\t\tlocal t = type(v);\t\t"
        "if (t == \"string\" or t == \"number\") then\t\t\tif i == 0 then\t\t\t\treturn n, v;\t\t\telse\t\t\t\t"
        "i = i - 1;\t\t\tend\t\tend\t\tn, v = nextvar(n);\tend\treturn nil;end";

    char g_GetTableLine[] =
        "function __get_table_line (table, i)\tlocal n, v = next(table, nil)\twhile n do\t\tlocal t = type(v);\t\t"
        "if (t == \"string\" or t == \"number\") then\t\t\tif i == 0 then\t\t\t\treturn n, v;\t\t\telse\t\t\t\t"
        "i = i - 1;\t\t\tend\t\tend\t\tn, v = next(table, n);\tend\treturn nil;end";
} // namespace

static_assert(sizeof(g_GetTableLine) == 0xF8, "PE __get_table_line 0xF7 + NUL");
static_assert(sizeof(g_GetProfileLine) == 0xEB, "PE __get_profile_line 0xEA + NUL");

// Constants local to this file.
namespace
{
    const char g_FdumpPath[] =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\LuaProfile\\LuaProfile.cpp";
    const char g_FdumpFmt[] = "%s(%d) : ERROR:General:%s";
    const int FDUMP_LINE = 0x167;
} // namespace

// g_Fdump is called with no null test.
// Retail: 0x06801120
extern "C" static void LuaErrorMessage(void)
{
    lua_Object param = lua_getparam(1);
    if (lua_isstring(param) == 0)
        return;
    char* message = lua_getstring(param);
    g_Fdump(FDUMP_ERROR, g_FdumpFmt, g_FdumpPath, FDUMP_LINE, message);
}

// Helpers local to this file.
namespace
{
    // An inlined strcmp with no null tests.
    bool ExactMatch(const char* left, const char* right)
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

    // An inlined strlen; every caller passes a non-null string.
    int StringLength(const char* text)
    {
        return (int)(strlen(text));
    }
} // namespace

enum LuaValueTag : unsigned int
{
    LUA_FLOAT_VALUE = 5,
    LUA_DOUBLE_VALUE = 6,
    LUA_STRING_VALUE = 9
};

// Helpers local to this file.
namespace
{
    void PushInvokeArg(FLuaTaggedValue* rec)
    {
        unsigned int tag = rec->Tag;
        if (tag == LUA_STRING_VALUE)
        {
            lua_pushstring(rec->Payload.String);
            return;
        }

        double number = 0.0;
        if (((tag & 0x4000) == 0) && ((tag & 0x1000) != 0))
        {
            if ((tag & 0xfff) == 4)
                number = (double)(rec->Payload.LongLong);
            else if ((char)(tag >> 8) < 0)
                number = (double)(rec->Payload.IntValue);
            else
                number = (double)(rec->Payload.UInt);
        }
        else if (tag == LUA_FLOAT_VALUE)
            number = (double)(rec->Payload.FloatValue);
        else if (tag == LUA_DOUBLE_VALUE)
            number = rec->Payload.Number;
        lua_pushnumber(number);
    }

    // The tail of ReadLine. The value string is fetched after the key copy, and not at all when
    // the key alone fills the buffer, as in the original.
    int FormatKeyValue(char* buffer, unsigned int bufferSize, const char* key, lua_Object valueObj)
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
} // namespace

Genresult CFLuaObject::NonDelegatingQueryInterface(const char* iid, void** out)
{
    IDAComponent* facet = nullptr;
    if (ExactMatch(g_InnerILua, iid))
        facet = static_cast<ILua*>(this);
    else if (ExactMatch(g_InnerProfileParser, iid))
        facet = static_cast<IProfileParser*>(this);
    else if (ExactMatch(g_InnerAggregate, iid))
        facet = static_cast<IAggregateComponent*>(this);
    else
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    facet->AddRef();
    *out = facet;
    return GR_OK;
}

// Called by the inner Release at a count of 0: the back-pointer is read but not cleared; the
// object dies with it. Pairs with the zero-filled allocation and placement construction.
// Retail: 0x06801b00
void CFLuaObject::DestroyFromInner()
{
    this->~CFLuaObject();
    free(this);
}

CFLuaObject::CFLuaObject()
    : m_LuaState(nullptr)
    , m_SectionList(nullptr)
    , m_ExtraLuaRef(-1)
    , m_Controlling(nullptr)
    , m_Inner(this)
{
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
    // lua_seterrormethod installs LuaErrorMessage as _ERRORMESSAGE.
    lua_pushcfunction(&LuaErrorMessage);
    lua_seterrormethod();
    m_LuaState = lua_setstate(previous);
}

// m_SectionList and m_LuaState are left as they are; the object is freed right after.
// Retail: 0x06801080
void CFLuaObject::CloseLuaVm()
{
    lua_State* ours = m_LuaState;
    lua_State* previous = lua_setstate(ours);

    SectionHandle* node = m_SectionList;
    while (node != nullptr)
    {
        SectionHandle* next = node->Next;
        if (node->LuaRef != -1)
            lua_unref(node->LuaRef);
        node->LuaRef = -1;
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

// m_Controlling is desc->Outer, or m_Inner when that is null; otherwise *desc->InnerOut gets
// m_Inner, with no null test.
// Retail: 0x06801950
void CFLuaObject::BindOuter(AggregatedComponentDesc* desc)
{
    m_Controlling = desc->Outer;
    if (desc->Outer == nullptr)
        m_Controlling = &m_Inner;
    else
        *desc->InnerOut = &m_Inner;
}

// QueryInterface, AddRef and Release forward to m_Controlling with no null test.
// Retail: 0x06801b40
Genresult DACOM_API CFLuaObject::QueryInterface(const char* iid, void** out)
{
    return m_Controlling->QueryInterface(iid, out);
}

// Retail: 0x06801b50
unsigned long DACOM_API CFLuaObject::AddRef()
{
    return m_Controlling->AddRef();
}

// Retail: 0x06801b60
unsigned long DACOM_API CFLuaObject::Release()
{
    return m_Controlling->Release();
}

// Retail: 0x06801690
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
                out->Tag = LUA_STRING_VALUE;
                out->Unused = 0;
                out->Payload.String = _strdup(text);
                lua_setstate(previous);
                return GR_OK;
            }
            out->Tag = LUA_DOUBLE_VALUE;
            out->Unused = 0;
            out->Payload.Number = lua_getnumber(result);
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

// Retail: 0x068011b0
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
                // A callback result of 0 returns without restoring the previous Lua state, as in
                // the original (and as a failed InvokeGlobal lookup does).
                return 0;
            }
        }
        name = lua_nextvar(name);
    }

    lua_setstate(previous);
    return 1;
}

// Only flags is tested; name is dereferenced unconditionally.
// Retail: 0x06801250
void* DACOM_API CFLuaObject::OpenSection(const char* name, unsigned int flags)
{
    if (flags != OPEN_SECTION_FLAGS)
        return nullptr;

    lua_State* previous = lua_setstate(m_LuaState);
    SectionHandle* handle = nullptr;

    if (name[0] == '$' && name[1] == '\0')
    {
        handle = new (std::nothrow) SectionHandle{};
        if (handle != nullptr)
            handle->LuaRef = -1;
    }
    else
    {
        lua_Object table = lua_getglobal(const_cast<char*>(name));
        if (table != LUA_NOOBJECT && lua_istable(table) != 0)
        {
            lua_pushobject(table);
            int ref = lua_ref(0);
            handle = new (std::nothrow) SectionHandle{};
            // The original stores through the new handle untested; here it is tested like the
            // "$" branch above, and the answer is null.
            if (handle != nullptr)
                handle->LuaRef = ref;
        }
    }

    if (handle != nullptr)
    {
        handle->Next = m_SectionList;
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
                previousNode->Next = node->Next;
            else
                m_SectionList = node->Next;

            lua_State* previous = lua_setstate(m_LuaState);
            if (node->LuaRef != -1)
                lua_unref(node->LuaRef);
            node->LuaRef = -1;
            delete node;
            lua_setstate(previous);
            return 1;
        }
        previousNode = node;
        node = node->Next;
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

    if (target->LuaRef == -1)
    {
        lua_Object func = lua_getglobal(const_cast<char*>("__get_profile_line"));
        if (func != LUA_NOOBJECT)
            lua_pushnumber((double)((unsigned int)(index)));
        copied = 0;
    }
    else
    {
        lua_Object table = lua_getref(target->LuaRef);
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

    if (target->LuaRef == -1)
    {
        value = lua_getglobal(const_cast<char*>(key));
    }
    else
    {
        lua_Object table = lua_getref(target->LuaRef);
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

Genresult DACOM_API CFLuaFactory::CreateInstance(ComponentDesc* desc, void** instance)
{
    if (desc->Size != AGG_DESC_SIZE || !ExactMatch(desc->InterfaceName, Name))
    {
        *instance = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    AggregatedComponentDesc* luaDesc = static_cast<AggregatedComponentDesc*>(desc);

    // Zero-filled storage, as in the original.
    void* memory = calloc(sizeof(CFLuaObject), 1);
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

// Retail: 0x06801870
BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason != DLL_PROCESS_ATTACH)
        return TRUE;

    DisableThreadLibraryCalls(module);

    CFLuaFactory* factory = new (std::nothrow) CFLuaFactory();

    // RegisterComponent and the factory's Release run with no null test of the factory or of
    // DACOM_Acquire's result.
    ICOManager* dacom = DACOM_Acquire();
    dacom->RegisterComponent(factory, g_ComponentName,
                             reinterpret_cast<void*>(REGISTER_PRIORITY));
    factory->Release();
    return TRUE;
}
