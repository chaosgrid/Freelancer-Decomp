// The Lua 3.2.2 side of Thorn: opens and closes the Lua state, and loads a .thn script by running
// it and turning its entity and event tables into scene entities and events.
//
// CThornLuaLoadParser (created by ThornCreateLuaLoadParser) reads the file, calls the script,
// walks the global "entities" and "events" tables with Lua's foreach and fills ThornEntitySnap
// and ThornEventDesc records, with the number conversions of the original. The scene that receives
// them is in ThornScene.cpp, ThornEvent.cpp and ThornEntity.cpp; the .thn layout is in
// docs/re/thorn_thn_format.md.
//
// Retail: Thorn.dll, Src\THORN\LuaScriptParser.cpp.

#include "ThornInternal.h"
#include "ReadFile/ReadFile.h"
#include "ThornScene.h"
#include "Port/TextOrEmpty.h"
#include "Port/BitCast.h"

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <new>
#include <memory>
#include <map>
#include <string>
#include <cstdint>

extern "C"
{
#include "lua32/include/lua.h"
#include "lua32/include/lualib.h"
}

// Types and helpers local to this file.
namespace
{
    const char* const g_LuaParserCpp = "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\THORN\\LuaScriptParser.cpp";

    lua_State* g_ThornLuaState = nullptr;
    bool g_LuaOpened = false;
    bool g_LuaConstantsRegistered = false; // Module lifetime.
    lua_Object g_ThornLuaNil = LUA_NOOBJECT; // Parser fallback object.
    ThornScene* g_LoadScene = nullptr;
    // Handle that AddEntity returns for the entity being parsed; -1 otherwise.
    int g_LoadEntityHandle = -1;
    IScriptEngine* g_LoadScriptEngine = nullptr; // Borrowed module state.
    // Borrowed current context; nested Builds replace it.
    IThornComContext* g_LoadComContext = nullptr;
    // Module-lifetime map from entity name to its last published handle; loads do not clear it.
    std::map<std::string, int> g_LuaEntityHandles;

    bool FindLuaEntityHandle(const char* name, int* outHandle)
    {
        const std::map<std::string, int>::const_iterator found = g_LuaEntityHandles.find(name);
        if (found == g_LuaEntityHandles.end())
            return false;
        *outHandle = found->second;
        return true;
    }
    unsigned int g_LoadDurationMs = 0; // SCENE descriptor duration.
    unsigned int g_TableEntryCount = 0; // First-pass table entries.

    // Count argument 2 only when it is a table.
    // Retail: 0x06f25320
    void CountTableEntry()
    {
        if (lua_istable(lua_lua2C(2)) != 0)
            ++g_TableEntryCount;
    }


    void FdumpLuaError(int line, const char* message);
    void LuaErrorMethod();

    lua_Object GetField(lua_Object table, const char* key)
    {
        lua_pushobject(table);
        lua_pushstring(const_cast<char*>(key));
        return lua_gettable();
    }

    lua_Object GetIndex(lua_Object table, double index)
    {
        lua_pushobject(table);
        lua_pushnumber(index);
        return lua_gettable();
    }

    // The product is truncated to a 64-bit integer; the result is its low 32 bits.
    int LuaSecondsToMilliseconds(lua_Object object)
    {
        const double number = lua_getnumber(object);
        return (int)(unsigned int)(long long)(number * 1000.0);
    }

    // Truncated to a 64-bit integer; the result is its low 32 bits.
    int LuaNumberToInt(lua_Object object)
    {
        const double number = lua_getnumber(object);
        return (int)(unsigned int)(long long)number;
    }

    // The inline LIGHT vectors use three float locals, then integer copies.
    __declspec(noinline) void StoreLuaNumberFloat(lua_Object object, float* destination)
    {
        *destination = (float)lua_getnumber(object);
    }

    // Each float is read before the preceding integer is stored; each integer is
    // the low 32 bits of the float truncated to 64 bits.
    void StoreLightColorIntegers(const float* source, int* output)
    {
        const float red = source[0];
        const float green = source[1];
        output[0] = (int)(long long)red;
        const float blue = source[2];
        output[1] = (int)(long long)green;
        output[2] = (int)(long long)blue;
    }

    void ScaleLightAngle(const float* source, float* destination)
    {
        // Degrees to radians: load float, multiply by pi/180 as a float, then store float,
        // each an x87 stage of its own.
        *destination = *source * 0.01745329238474369f;
    }

    // The parser's readers test the parent table before each lookup.
    lua_Object GetFieldOrNil(lua_Object table, const char* key)
    {
        return lua_istable(table) != 0 ? GetField(table, key) : g_ThornLuaNil;
    }

    lua_Object GetIndexOrNil(lua_Object table, double index)
    {
        return lua_istable(table) != 0 ? GetIndex(table, index) : g_ThornLuaNil;
    }

    // Table/key lookup, cached fallback, nil gate, _ftol.
    // Retail: 0x06f2e140
    bool ReadIntField(lua_Object table, const char* key, int* outValue)
    {
        const lua_Object value = GetFieldOrNil(table, key);
        if (lua_isnil(value) != 0)
            return false;
        *outValue = LuaNumberToInt(value);
        return true;
    }

    // The float store happens before caller-side conversion.
    // Retail: 0x06f2e060
    bool ReadFloatField(lua_Object table, const char* key, float* outValue)
    {
        const lua_Object value = GetFieldOrNil(table, key);
        if (lua_isnil(value) != 0)
            return false;
        StoreLuaNumberFloat(value, outValue);
        return true;
    }

    // The component is temporary; QueryInterface writes the curve to `output`.
    // Retail: 0x06f2a1e0
    int CreateCurveFromLua(IParamCurve** output, lua_Object curveTable)
    {
        struct CurveComponentOwner
        {
            IDAComponent* Object = nullptr;
            ~CurveComponentOwner() noexcept(false)
            {
                if (Object != nullptr)
                {
                    Object->Release();
                    Object = nullptr;
                }
            }
        };

        ICOManager* manager = DACOM_Acquire();
        CurveComponentOwner component;
        const lua_Object clsidObj = GetFieldOrNil(curveTable, "CLSID");
        const lua_Object points = GetFieldOrNil(curveTable, "points");
        if (lua_isnil(clsidObj) != 0 || lua_isnil(points) != 0)
            return -1;

        char message[8192];
        const char* const diagnosticSource = "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\THORN\\LuaScriptParser.cpp";
        AggregatedComponentDesc desc;
        desc.Size = AGG_DESC_SIZE_THORN;
        desc.InterfaceName = lua_getstring(clsidObj);
        desc.Outer = nullptr;
        desc.InnerOut = nullptr;
        desc.Value = 0;
        if (manager->CreateInstance(&desc,
                                    reinterpret_cast<void**>(&component.Object)) == GR_OK)
        {
            if (component.Object->QueryInterface(Iids::g_ParamCurve,
                    reinterpret_cast<void**>(output)) == GR_OK)
            {
                unsigned int point = 1;
                lua_Object row = GetIndexOrNil(points, 1.0);
                while (lua_isnil(row) == 0)
                {
                    const lua_Object field1 = GetIndexOrNil(row, 1.0);
                    const lua_Object field2 = GetIndexOrNil(row, 2.0);
                    const lua_Object field3 = GetIndexOrNil(row, 3.0);
                    float f2;
                    StoreLuaNumberFloat(field3, &f2);
                    const lua_Object field4 = GetIndexOrNil(row, 4.0);
                    float f3;
                    StoreLuaNumberFloat(field4, &f3);
                    // As in the original, both nil tests are on field1, including the
                    // repeated call; field2 is not tested.
                    if (lua_isnil(field1) == 0 && lua_isnil(field1) == 0)
                    {
                        float f1;
                        StoreLuaNumberFloat(field2, &f1);
                        float f0;
                        StoreLuaNumberFloat(field1, &f0);
                        // Numeric conversion cannot run Lua callbacks or change this curve.
                        (*output)->AddKey(f0, f1, f2, f3);
                    }
                    ++point;
                    row = GetIndexOrNil(points, (double)point);
                }
                return 0;
            }

            std::sprintf(message, "THORN: Unable to query IParamCurve interface for %s.\n",
                         lua_getstring(clsidObj));
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", diagnosticSource, 0x978, message);
        }
        // A failed QI also falls through to the create-failure warning.
        std::sprintf(message, "THORN: Unable to create param curve %s.\n", lua_getstring(clsidObj));
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", diagnosticSource, 0x97b, message);
        return -1;
    }

    void FdumpLuaError(int line, const char* message)
    {
        if (message != nullptr)
            OutputDebugStringA(message);
        if (g_Fdump != nullptr)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", g_LuaParserCpp, line,
                  TextOrEmpty(message));
        }
    }

    void SetGlobalNumber(const char* name, double value)
    {
        lua_pushnumber(value);
        lua_setglobal(const_cast<char*>(name));
    }

    // Retail: 0x06f24ce0
    void RegisterThornLuaConstants()
    {
        // Registers once, in the VM the parser selected.
        if (g_LuaConstantsRegistered)
            return;
        lua_pushcfunction(&LuaErrorMethod);
        lua_seterrormethod();
        static const char* const entityNames[] = {
            "UNKNOWN_ENTITY", "COMPOUND",     "DEFORMABLE", "CAMERA",      "MONITOR",
            "LIGHT",          "SOUND",        "MARKER",     "HARDPOINT",   "SCENE",
            "SUB_SCENE",      "MOTION_PATH",  "DELETED",    "PSYS"};
        const int entityCount = (int)(sizeof(entityNames) / sizeof(entityNames[0]));
        for (int index = 0; index < entityCount; ++index)
            SetGlobalNumber(entityNames[index], (double)index);

        struct NamedID
        {
            const char* Name;
            int ID;
        };
        static const NamedID eventIDs[] = {
            {"UNDEFINED_EVENT", 0},
            {"START_MOTION", 10},
            {"START_SOUND", 3},
            {"START_IK", 11},
            {"START_PATH_ANIMATION", 6},
            {"ATTACH_ENTITY", 8},
            {"START_LIGHT_PROP_ANIM", 4},
            {"START_CAMERA_PROP_ANIM", 5},
            {"START_SPATIAL_PROP_ANIM", 7},
            {"SET_CAMERA", 2},
            {"CONNECT_HARDPOINTS", 9},
            {"START_SUB_SCENE", 12},
            {"USER_EVENT", 1},
            {"START_PSYS", 13},
            {"START_PSYS_PROP_ANIM", 14},
            {"START_AUDIO_PROP_ANIM", 15},
            {"START_FOG_PROP_ANIM", 16},
            {"START_REVERB_PROP_ANIM", 17},
            {"START_FLR_HEIGHT_ANIM", 18},
            {"SUBTITLE", 19},
        };
        const int eventCount = (int)(sizeof(eventIDs) / sizeof(eventIDs[0]));
        for (int index = 0; index < eventCount; ++index)
            SetGlobalNumber(eventIDs[index].Name, (double)eventIDs[index].ID);
        // The debug-name aliases (SET_MONITOR, START_LIGHT_PROPERTY_ANIM, …) are not registered.

        static const char* const axisNames[] = {"X_AXIS",     "Y_AXIS",     "Z_AXIS",
                                                "NEG_X_AXIS", "NEG_Y_AXIS", "NEG_Z_AXIS"};
        const int axisCount = (int)(sizeof(axisNames) / sizeof(axisNames[0]));
        for (int index = 0; index < axisCount; ++index)
            SetGlobalNumber(axisNames[index], (double)index);

        SetGlobalNumber("REFERENCE", 1.0);
        SetGlobalNumber("HIDDEN", 16.0);
        SetGlobalNumber("FOG_PROPS_REMOVED", 32.0);
        SetGlobalNumber("SPATIAL", 2.0);
        SetGlobalNumber("STREAM", 4.0);
        SetGlobalNumber("LOOP", 8.0);
        SetGlobalNumber("LIT_AMBIENT", 2.0);
        SetGlobalNumber("LIT_DYNAMIC", 4.0);
        SetGlobalNumber("USE_SCRIPT_DURATION", 1.0);
        SetGlobalNumber("POSITION", 2.0);
        SetGlobalNumber("PATH_POSITION", 2.0);
        SetGlobalNumber("ORIENTATION", 4.0);
        SetGlobalNumber("LOOK_AT", 8.0);
        SetGlobalNumber("PARENT_CHILD", 64.0);
        SetGlobalNumber("ENTITY_RELATIVE", 32.0);
        SetGlobalNumber("ORIENTATION_RELATIVE", 128.0);
        SetGlobalNumber("ROOT", 0.0);
        SetGlobalNumber("PART", 2.0);
        SetGlobalNumber("HARDPOINT", 1.0);
        SetGlobalNumber("ADD_PATH", 6.0);
        SetGlobalNumber("LOOKAT_ENTITY", 8.0);
        SetGlobalNumber("STOP", 21.0);
        SetGlobalNumber("STOP_IK", 22.0);
        SetGlobalNumber("START", 23.0);
        SetGlobalNumber("PROPERTY_ANIM", 0.0);
        g_ThornLuaNil = lua_getglobal(const_cast<char*>(
            "I hope this doesnt exist because I am counting on it being nil"));
        SetGlobalNumber("F_NONE", 0.0);
        SetGlobalNumber("F_EXP", 1.0);
        SetGlobalNumber("F_EXP2", 2.0);
        SetGlobalNumber("F_LINEAR", 3.0);
        SetGlobalNumber("L_POINT", 1.0);
        SetGlobalNumber("L_SPOT", 2.0);
        SetGlobalNumber("L_DIRECT", 3.0);
        SetGlobalNumber("Y", 1.0);
        SetGlobalNumber("N", 0.0);
        g_LuaConstantsRegistered = true;
    }

    // Retail: 0x06f24c20
    void LuaErrorMethod()
    {
        lua_Object param = lua_lua2C(1);
        if (lua_isstring(param) == 0)
            return;
        char line[8192];
        _snprintf(line, sizeof(line), "THORN: LUA error <%s>.\n", lua_getstring(param));
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
              "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\THORN\\LuaScriptParser.cpp",
              0x16a, line);
    }

    // Retail: 0x06f289e0
    void ForeachUserProp()
    {
        // Tests value nil, key nil, then value string, in that order.
        if (g_LoadEntityHandle == -1)
            return;
        lua_Object keyObj = lua_lua2C(1);
        lua_Object valueObj = lua_lua2C(2);
        if (lua_isnil(valueObj) != 0)
            return;
        if (lua_isnil(keyObj) != 0)
            return;
        if (lua_isstring(valueObj) == 0)
            return;
        const char* value = lua_getstring(valueObj);
        const char* key = lua_getstring(keyObj);
        // Nested loads may change the receiver; every engine uses the same implementation.
        g_LoadScriptEngine->SetUserProp(g_LoadEntityHandle, key, value);
    }

    // The MOTION_PATH case only builds a descriptor; the entity that AddEntity constructs
    // binds its path later. Nothing applies the descriptor or queries the path here.
    lua_Object GetLightDoubleProbe(lua_Object table, unsigned int index);
    lua_Object GetLightFloatIndex(lua_Object table, const float* index);

    // Holds the queried IPersistString through AddEntity and the user properties of
    // ForeachEntity; it is released after the descriptor is deleted.
    struct ParsedEntityPersistOwner
    {
        IPersistString* Object = nullptr;
        ~ParsedEntityPersistOwner() noexcept(false)
        {
            if (Object != nullptr)
            {
                Object->Release();
                Object = nullptr;
            }
        }
    };

    void InstantiateMotionPath(ThornEntitySnap* descriptor, lua_Object pathTable,
                               ParsedEntityPersistOwner& persist)
    {
        if (lua_istable(pathTable) == 0)
            return;
        ICOManager* manager = DACOM_Acquire();
        struct ComponentOwner
        {
            IDAComponent* Object = nullptr;
            ~ComponentOwner() noexcept(false)
            {
                if (Object != nullptr)
                {
                    Object->Release();
                    Object = nullptr;
                }
            }
        } component;

        const lua_Object typeObject = GetFieldOrNil(pathTable, "path_type");
        const bool explicitType = lua_isnil(typeObject) == 0;
        const char* factoryName = explicitType ? lua_getstring(typeObject) : "CV_CRSplinePath";
        descriptor->MotionPath.PathType = factoryName;
        AggregatedComponentDesc creation;
        creation.Size = AGG_DESC_SIZE_THORN;
        creation.InterfaceName = factoryName;
        creation.Outer = nullptr;
        creation.InnerOut = nullptr;
        creation.Value = 0;
        const Genresult created = manager->CreateInstance(&creation,
                                                          reinterpret_cast<void**>(&component.Object));
        if (created != GR_OK && !explicitType)
            return;
        if (created == GR_OK)
            component.Object->QueryInterface(Iids::g_PersistString, reinterpret_cast<void**>(&persist.Object));
        descriptor->MotionPath.MotionPath = persist.Object;
        if (explicitType)
        {
            if (persist.Object == nullptr)
                return;

            const lua_Object data = GetFieldOrNil(pathTable, "path_data");
            if (lua_isnil(data) == 0)
            {
                const char* text = lua_getstring(data);
                // This descriptor is unpublished; Persist retains its interface through GC.
                descriptor->MotionPath.MotionPath->Load(text);
            }
            return;
        }

        const lua_Object points = GetFieldOrNil(pathTable, "control_pts");
        if (lua_isnil(points) != 0)
            return;
        unsigned int point = 1;
        if (lua_isnil(GetIndexOrNil(points, 1.0)) == 0)
        {
            do
            {
                ++point;
            }
            while (lua_isnil(GetLightDoubleProbe(points, point)) == 0);
        }
        const unsigned int count = point - 1;
        const unsigned int bytes = count * 12;
        float* packed = static_cast<float*>(::operator new(bytes));
        float* output = packed;
        for (unsigned int index = 1; index <= count; ++index)
        {
            const lua_Object row = GetLightDoubleProbe(points, index);
            bool complete = true;
            for (unsigned int axis = 1; axis <= 3; ++axis)
            {
                if (lua_isnil(GetLightDoubleProbe(row, axis)) != 0)
                {
                    complete = false;
                    break;
                }
            }
            float coordinates[3];
            if (complete)
            {
                // Float-index reads after the double probes.
                const float indices[3] = {1.0f, 2.0f, 3.0f};
                for (int axis = 0; axis < 3; ++axis)
                    StoreLuaNumberFloat(GetLightFloatIndex(row, &indices[axis]), &coordinates[axis]);
            }
            else
                std::memset(coordinates, 0, sizeof(coordinates));
            std::memcpy(output, coordinates, sizeof(coordinates));
            output += 3;
        }
        struct SplineOwner
        {
            ICRSpline* Spline = nullptr;
            ~SplineOwner() noexcept(false)
            {
                if (Spline != nullptr)
                {
                    Spline->Release();
                    Spline = nullptr;
                }
            }
        } spline;
        component.Object->QueryInterface(Iids::g_CRSpline, reinterpret_cast<void**>(&spline.Spline));
        if (spline.Spline != nullptr)
            spline.Spline->LoadPoints(packed, count);
        // `packed` is freed only on the normal path; on unwind the spline and then the
        // component are released.
        ::operator delete(packed);
    }

    lua_Object GetLightDoubleProbe(lua_Object table, unsigned int index);
    lua_Object GetLightFloatIndex(lua_Object table, const float* index);
    void StoreSceneAmbientIntegers(const float* source, void* output);

    // Zero gives 0; any other value, NaN included, gives 1. The relational operators
    // raise the invalid-operation flag for a NaN as the original's x87 compare does.
    unsigned char ReadFogByte(lua_Object object)
    {
        const double number = lua_getnumber(object);
        return !(number >= 0.0 && number <= 0.0) ? 1 : 0;
    }

    void LoadFogKeys(lua_Object fog, ThornFog8* target, int* mask)
    {
        int loadedMask = 0;
        const lua_Object fogOn = GetFieldOrNil(fog, "fogon");
        if (lua_isnil(fogOn) == 0)
        {
            target->On = ReadFogByte(fogOn);
            loadedMask |= THORN_FOG_BIT_ON;
        }
        const lua_Object fogTable = GetFieldOrNil(fog, "fogtable");
        if (lua_isnil(fogTable) == 0)
        {
            target->Table = ReadFogByte(fogTable);
            loadedMask |= THORN_FOG_BIT_TABLE;
        }
        const lua_Object fogColor = GetFieldOrNil(fog, "fogcolor");
        if (lua_isnil(fogColor) == 0)
        {
            bool complete = true;
            for (unsigned int index = 1; index <= 3; ++index)
            {
                if (lua_isnil(GetLightDoubleProbe(fogColor, index)) != 0)
                {
                    complete = false;
                    break;
                }
            }
            float coordinates[3];
            if (complete)
            {
                const float numericIndices[3] = {1.0f, 2.0f, 3.0f};
                for (int index = 0; index < 3; ++index)
                    StoreLuaNumberFloat(GetLightFloatIndex(fogColor, &numericIndices[index]), &coordinates[index]);
            }
            else
                std::memset(coordinates, 0, sizeof(coordinates));
            // All numeric callbacks and float stores precede any RGB output.
            // The integer conversion is shared with the SCENE ambient color.
            StoreSceneAmbientIntegers(coordinates, target->Color);
            loadedMask |= THORN_FOG_BIT_COLOR;
        }
        const lua_Object fogMode = GetFieldOrNil(fog, "fogmode");
        if (lua_isnil(fogMode) == 0)
        {
            target->Mode = LuaNumberToInt(fogMode);
            loadedMask |= THORN_FOG_BIT_MODE;
        }
        const lua_Object fogStart = GetFieldOrNil(fog, "fogstart");
        if (lua_isnil(fogStart) == 0)
        {
            StoreLuaNumberFloat(fogStart, &target->Start);
            loadedMask |= THORN_FOG_BIT_START;
        }
        const lua_Object fogEnd = GetFieldOrNil(fog, "fogend");
        if (lua_isnil(fogEnd) == 0)
        {
            StoreLuaNumberFloat(fogEnd, &target->End);
            loadedMask |= THORN_FOG_BIT_END;
        }
        const lua_Object fogDensity = GetFieldOrNil(fog, "fogdensity");
        if (lua_isnil(fogDensity) == 0)
        {
            StoreLuaNumberFloat(fogDensity, &target->Density);
            loadedMask |= THORN_FOG_BIT_DENSITY;
        }
        if (mask != nullptr)
            *mask = loadedMask;
    }

    // LIGHT color/diffuse and ReadVec3Complete probes convert the unsigned index only
    // after the table test and the lua_pushobject callback. The index counts
    // table entries, below 2^31, so its conversion to double is exact.
    lua_Object GetLightDoubleProbe(lua_Object table, unsigned int index)
    {
        if (lua_istable(table) == 0)
            return g_ThornLuaNil;
        lua_pushobject(table);
        lua_pushnumber((double)index);
        return lua_gettable();
    }

    // Shared by the LIGHT and entity readers. The index comes by pointer so that it is
    // loaded only after lua_pushobject, as in the original.
    // Retail: 0x06f27c10
    lua_Object GetLightFloatIndex(lua_Object table, const float* index)
    {
        if (lua_istable(table) == 0)
            return g_ThornLuaNil;
        lua_pushobject(table);
        // The float is widened only after lua_pushobject.
        // Every caller passes a local float index.
        lua_pushnumber((double)(*index));
        return lua_gettable();
    }

    // Specular/ambient/direction convert their loop index before the table test of
    // GetLightFloatIndex, even when that test selects the cached nil.
    lua_Object GetLightFloatProbe(lua_Object table, unsigned int index)
    {
        const float floatIndex = (float)index;
        return GetLightFloatIndex(table, &floatIndex);
    }

    // X and Y are float locals; Z goes from the double straight to the output.
    // Retail: 0x06f28750
    bool ReadVec3Complete(lua_Object table, float* output)
    {
        for (unsigned int index = 1; index <= 3; ++index)
        {
            const lua_Object value = GetLightDoubleProbe(table, index);
            if (lua_isnil(value) != 0)
            {
                std::memset(output, 0, 3 * sizeof(float));
                return true;
            }
        }
        float coordinates[2];
        StoreLuaNumberFloat(GetIndexOrNil(table, 1.0), &coordinates[0]);
        StoreLuaNumberFloat(GetIndexOrNil(table, 2.0), &coordinates[1]);
        const lua_Object z = GetIndexOrNil(table, 3.0);
        const double number = lua_getnumber(z);
        output[0] = coordinates[0];
        output[2] = (float)number;
        output[1] = coordinates[1];
        return true;
    }

    // ForeachEntity writes one column after its own callbacks. Row 1 probes convert
    // the index to double after lua_pushobject; rows 2 and 3 convert it to float
    // before the repeated table test of GetLightFloatIndex.
    void ReadEntityOrientationColumn(lua_Object table, int column, Matrix* orientation)
    {
        float coordinates[3];
        bool complete = true;
        for (unsigned int index = 1; index <= 3; ++index)
        {
            const lua_Object value = column == 0
                ? GetLightDoubleProbe(table, index)
                : GetLightFloatProbe(table, index);
            if (lua_isnil(value) != 0)
            {
                complete = false;
                break;
            }
        }
        if (complete)
        {
            const float indices[3] = {1.0f, 2.0f, 3.0f};
            for (int index = 0; index < 3; ++index)
                StoreLuaNumberFloat(GetLightFloatIndex(table, &indices[index]), &coordinates[index]);
        }
        else
            std::memset(coordinates, 0, sizeof(coordinates));
        // Raw bit copies, as in the original.
        for (int index = 0; index < 3; ++index)
            BitCopy(orientation->e[index][column], coordinates[index]);
    }

    // The entity-only SPATIAL block runs after all typed tails.
    // Nonnil malformed vectors become zero; an absent orientation column is
    // left unchanged, while a present incomplete column is individually zeroed.
    void LoadEntitySpatialDesc(lua_Object table, ThornEntitySnap* descriptor)
    {
        const lua_Object spatial = GetFieldOrNil(table, "spatialprops");
        if (lua_isnil(spatial) != 0)
            return;
        const lua_Object position = GetFieldOrNil(spatial, "pos");
        if (lua_isnil(position) == 0)
        {
            float coordinates[3];
            ReadVec3Complete(position, coordinates);
            std::memcpy(&descriptor->Pos, coordinates, sizeof(coordinates));
        }
        const lua_Object orientation = GetFieldOrNil(spatial, "orient");
        if (lua_isnil(orientation) != 0)
            return;
        const double rowIndices[3] = {1.0, 2.0, 3.0};
        for (int column = 0; column < 3; ++column)
        {
            const lua_Object row = GetIndexOrNil(orientation, rowIndices[column]);
            if (lua_isnil(row) == 0)
                ReadEntityOrientationColumn(row, column, &descriptor->Orient);
        }
    }

    // The inline vectors in the SPATIAL event case use complete double probes, then
    // independent GetLightFloatIndex numeric reads staged as float locals.
    void ReadSpatialEventVector(lua_Object table, void* output, unsigned int count)
    {
        float coordinates[4];
        bool complete = true;
        for (unsigned int index = 1; index <= count; ++index)
        {
            if (lua_isnil(GetLightDoubleProbe(table, index)) != 0)
            {
                complete = false;
                break;
            }
        }
        if (complete)
        {
            const float indices[4] = {1.0f, 2.0f, 3.0f, 4.0f};
            for (unsigned int index = 0; index < count; ++index)
                StoreLuaNumberFloat(GetLightFloatIndex(table, &indices[index]), &coordinates[index]);
        }
        else
            std::memset(coordinates, 0, count * sizeof(float));
        std::memcpy(output, coordinates, count * sizeof(float));
    }

    // SPATIAL event case: axisrot, pos, q_orient, else orient; nil and
    // table predicates differ by branch. No parser-time quaternion conversion.
    void LoadSpatialEventPose(lua_Object props, ThornSpatialEventDesc* descriptor)
    {
        const lua_Object spatial = GetFieldOrNil(props, "spatialprops");
        if (lua_isnil(spatial) != 0)
            return;
        const lua_Object axisRot = GetFieldOrNil(spatial, "axisrot");
        if (lua_isnil(axisRot) == 0 && lua_istable(axisRot) != 0)
        {
            descriptor->Mask |= THORN_SPATIAL_BIT_AXIS_ROT;
            StoreLuaNumberFloat(GetIndexOrNil(axisRot, 1.0), &descriptor->AxisRotAngle);
            descriptor->AxisRotAxis = LuaNumberToInt(GetIndexOrNil(axisRot, 2.0));
        }
        const lua_Object position = GetFieldOrNil(spatial, "pos");
        if (lua_isnil(position) == 0)
        {
            descriptor->Mask |= THORN_SPATIAL_BIT_POS;
            ReadSpatialEventVector(position, &descriptor->Position, 3);
        }
        const lua_Object quaternion = GetFieldOrNil(spatial, "q_orient");
        if (lua_isnil(quaternion) == 0)
        {
            descriptor->Mask |= THORN_SPATIAL_BIT_ORIENT;
            ReadSpatialEventVector(quaternion, &descriptor->Rotation, 4);
            descriptor->Flags |= THORN_FLAG_QUAT_ORIENT;
            return;
        }
        const lua_Object orientation = GetFieldOrNil(spatial, "orient");
        if (lua_isnil(orientation) != 0)
            return;

        descriptor->Mask |= THORN_SPATIAL_BIT_ORIENT;
        Matrix orient;
        // The complete modern object supplies retained columns for absent rows.
        orient = descriptor->Orient;
        const double rowIndices[3] = {1.0, 2.0, 3.0};
        for (int column = 0; column < 3; ++column)
        {
            const lua_Object row = GetIndexOrNil(orientation, rowIndices[column]);
            if (lua_isnil(row) != 0)
                continue;

            float coordinates[3];
            ReadSpatialEventVector(row, coordinates, 3);
            for (int index = 0; index < 3; ++index)
                orient.e[index][column] = coordinates[index];
        }
        descriptor->Orient = orient;
    }

    // The case continues with target_part/target_type even when spatialprops
    // is absent. These are nil gates; the original accepts numeric strings too.
    void LoadSpatialPropAnim(lua_Object props, CThornEvent* event,
                             ThornSpatialEventDesc* descriptor)
    {
        LoadSpatialEventPose(props, descriptor);
        const lua_Object part = GetFieldOrNil(props, "target_part");
        if (lua_isnil(part) == 0)
        {
            descriptor->TargetPart = event->PublishSpatialTargetPart(lua_getstring(part));
        }
        const lua_Object targetType = GetFieldOrNil(props, "target_type");
        if (lua_isnil(targetType) == 0)
            descriptor->TargetType = LuaNumberToInt(targetType);
    }

    // The five inline vectors in LoadLightProps instead store all three numeric results
    // before publishing the complete vector. The probe loop still stops at nil.
    void ReadLightInlineVector(lua_Object table, float* out, bool floatProbe)
    {
        for (unsigned int index = 1; index <= 3; ++index)
        {
            const lua_Object value = floatProbe
                ? GetLightFloatProbe(table, index)
                : GetLightDoubleProbe(table, index);
            if (lua_isnil(value) != 0)
            {
                std::memset(out, 0, 3 * sizeof(float));
                return;
            }
        }
        static const float numericIndices[3] = {1.0f, 2.0f, 3.0f};
        float coordinates[3];
        for (int index = 0; index < 3; ++index)
            StoreLuaNumberFloat(GetLightFloatIndex(table, &numericIndices[index]), &coordinates[index]);
        std::memcpy(out, coordinates, sizeof(coordinates));
    }

    void ReadLightInlineVector(lua_Object table, Vector* out, bool floatProbe)
    {
        ReadLightInlineVector(table, &out->x, floatProbe);
    }

    // Entity LIGHT and THORN_TYPE_LIGHT_PROP_ANIM events share this table.
    // Retail: 0x06f27fe0
    void LoadLightProps(lua_Object light, ThornLightProps* props, int* mask)
    {
        int loadedMask = 0;
        // on/infinite: the gate is lua_isnil, not lua_isnumber -- any present,
        // non-nil value is read with LuaNumberToInt and still sets the mask bit
        // even when it is not actually numeric.
        lua_Object on = GetFieldOrNil(light, "on");
        if (lua_isnil(on) == 0)
        {
            props->On = LuaNumberToInt(on);
            loadedMask = loadedMask | THORN_LIGHT_BIT_ON;
        }
        lua_Object infinite = GetFieldOrNil(light, "infinite");
        if (lua_isnil(infinite) == 0)
        {
            props->Infinite = LuaNumberToInt(infinite);
            loadedMask = loadedMask | THORN_LIGHT_BIT_INFINITE;
        }
        lua_Object color = GetFieldOrNil(light, "color");
        if (lua_isnil(color) == 0)
        {
            float rgb[3];
            rgb[0] = 0.0f;
            rgb[1] = 0.0f;
            rgb[2] = 0.0f;
            ReadLightInlineVector(color, rgb, false);
            StoreLightColorIntegers(rgb, props->Color);
            loadedMask = loadedMask | THORN_LIGHT_BIT_COLOR;
        }
        lua_Object diffuse = GetFieldOrNil(light, "diffuse");
        if (lua_isnil(diffuse) == 0)
        {
            ReadLightInlineVector(diffuse, props->D3d.Diffuse, false);
            props->D3d.Diffuse[3] = 1.0f;
            loadedMask = loadedMask | THORN_LIGHT_BIT_DIFFUSE;
        }
        lua_Object spec = GetFieldOrNil(light, "specular");
        if (lua_isnil(spec) == 0)
        {
            ReadLightInlineVector(spec, props->D3d.Specular, true);
            props->D3d.Specular[3] = 1.0f;
            loadedMask = loadedMask | THORN_LIGHT_BIT_SPECULAR;
        }
        lua_Object amb = GetFieldOrNil(light, "ambient");
        if (lua_isnil(amb) == 0)
        {
            ReadLightInlineVector(amb, props->D3d.Ambient, true);
            props->D3d.Ambient[3] = 1.0f;
            loadedMask = loadedMask | THORN_LIGHT_BIT_AMBIENT;
        }
        lua_Object dir = GetFieldOrNil(light, "direction");
        if (lua_isnil(dir) == 0)
        {
            ReadLightInlineVector(dir, &props->Direction, true);
            loadedMask = loadedMask | THORN_LIGHT_BIT_DIRECTION;
        }
        lua_Object atten = GetFieldOrNil(light, "atten");
        if (lua_isnil(atten) == 0)
        {
            float coordinates[3];
            ReadVec3Complete(atten, coordinates);
            std::memcpy(props->D3d.Attenuation, coordinates, sizeof(coordinates));
            loadedMask = loadedMask | THORN_LIGHT_BIT_ATTEN;
        }
        // "type" (ReadIntField): the same nil gate as on/infinite -- not
        // lua_isnumber. A present, non-nil value is still read with
        // LuaNumberToInt and sets the mask bit even when it is not actually numeric.
        if (ReadIntField(light, "type", &props->D3d.Type))
        {
            loadedMask = loadedMask | THORN_LIGHT_BIT_TYPE;
        }
        // range/cutoff/theta (ReadFloatField): the gate is lua_isnil, not
        // lua_isnumber -- any present,
        // non-nil value is read via lua_getnumber (which itself defaults a
        // non-numeric value to 0.0) and still sets the mask bit.
        if (ReadFloatField(light, "range", &props->ScriptRange))
        {
            props->D3d.Range = props->ScriptRange;
            loadedMask = loadedMask | THORN_LIGHT_BIT_RANGE;
        }
        if (ReadFloatField(light, "cutoff", &props->ScriptCutoff))
        {
            ScaleLightAngle(&props->ScriptCutoff, &props->D3d.Phi);
            loadedMask = loadedMask | THORN_LIGHT_BIT_CUTOFF;
        }
        if (ReadFloatField(light, "theta", &props->D3d.Theta))
        {
            ScaleLightAngle(&props->D3d.Theta, &props->D3d.Theta);
            loadedMask = loadedMask | THORN_LIGHT_BIT_THETA;
        }
        if (mask != nullptr)
            *mask = loadedMask;
    }

    // THORN_TYPE_LIGHT_PROP_ANIM events only, after LoadLightProps.
    // Retail: 0x06f24b40
    void ApplyLightEventPost(ThornLightProps* props, int* mask)
    {
        const int entryMask = *mask;
        if ((entryMask & THORN_LIGHT_BIT_COLOR) != 0)
        {
            const float COLOR_SCALE = 1.0f / 255.0f;
            const int* colors = props->Color;
            float* diffuse = props->D3d.Diffuse;
            // Each integer is widened to double, so it enters the product unrounded as with
            // the original's x87 integer load.
            const float red = (float)(colors[0] * (double)COLOR_SCALE);
            const float green = (float)(colors[1] * (double)COLOR_SCALE);
            const float blue = (float)(colors[2] * (double)COLOR_SCALE);
            diffuse[0] = red;
            diffuse[1] = green;
            *mask = entryMask | THORN_LIGHT_BIT_DIFFUSE;
            diffuse[2] = blue;
            diffuse[3] = 1.0f;
        }
        const int infiniteMask = *mask;
        if ((infiniteMask & THORN_LIGHT_BIT_INFINITE) != 0)
        {
            props->D3d.Type = (props->Infinite == 0) ? 2 : 3;
            *mask = (infiniteMask & ~THORN_LIGHT_BIT_INFINITE) | THORN_LIGHT_BIT_TYPE;
        }
        // Only an ordered cutoff < 0 takes this branch; greater, equal and unordered skip it.
        const int cutoffMask = *mask;
        if (!((cutoffMask & THORN_LIGHT_BIT_CUTOFF) != 0 && props->D3d.Phi < 0.0f))
            return;

        props->D3d.Type = 1;
        props->D3d.Phi = 0.0f;
        props->D3d.Theta = 0.0f;
        *mask = cutoffMask | THORN_LIGHT_BIT_TYPE;
    }

    // Keeps the mask local through the callbacks and writes it once at the end; env is a
    // signed integer, the other words float.
    // Retail: 0x06f28880
    void LoadReverbProps(lua_Object reverb, ThornReverb4* target, int* mask)
    {
        int loadedMask = 0;
        const lua_Object environment = GetFieldOrNil(reverb, "env");
        if (lua_isnil(environment) == 0)
        {
            const int value = LuaNumberToInt(environment);
            target->Environment = (unsigned int)value;
            loadedMask = THORN_REVERB_BIT_ENVIRONMENT;
        }
        const lua_Object volume = GetFieldOrNil(reverb, "vol");
        if (lua_isnil(volume) == 0)
        {
            StoreLuaNumberFloat(volume, &target->Volume);
            loadedMask |= THORN_REVERB_BIT_VOLUME;
        }
        const lua_Object decay = GetFieldOrNil(reverb, "decay");
        if (lua_isnil(decay) == 0)
        {
            StoreLuaNumberFloat(decay, &target->Decay);
            loadedMask |= THORN_REVERB_BIT_DECAY;
        }
        const lua_Object damping = GetFieldOrNil(reverb, "damping");
        if (lua_isnil(damping) == 0)
        {
            StoreLuaNumberFloat(damping, &target->Damping);
            loadedMask |= THORN_REVERB_BIT_DAMPING;
        }
        if (mask != nullptr)
            *mask = loadedMask;
    }

    // Zero gives false; any other value, NaN included, gives true. The relational operators
    // raise the invalid-operation flag for a NaN as the original's x87 compare does.
    bool IsIkLuaNumberNonzero(lua_Object object)
    {
        const double number = lua_getnumber(object);
        return !(number >= 0.0 && number <= 0.0);
    }

    // Mutate the live packet in the order of the Lua callbacks.
    // Retail: 0x06f2a5b0
    int LoadIkProps(lua_Object props, ThornStartIkDesc* destination)
    {
        lua_Object value = GetFieldOrNil(props, "end_effector");
        if (lua_isnil(value) == 0)
            destination->EndEffector = lua_getstring(value);
        value = GetFieldOrNil(props, "target_part");
        if (lua_isnil(value) == 0)
            destination->TargetPart = lua_getstring(value);
        value = GetFieldOrNil(props, "target_type");
        if (lua_isnil(value) == 0)
            destination->TargetType = LuaNumberToInt(value);
        value = GetFieldOrNil(props, "ik_id");
        if (lua_isnil(value) == 0)
        {
            // The parser's transient ID occupies the key field. The factory
            // replaces it with the new event's own key; this is never dereferenced.
            const unsigned int idBits = (unsigned int)LuaNumberToInt(value);
            destination->Key = reinterpret_cast<const void*>((std::uintptr_t)idBits);
        }
        value = GetFieldOrNil(props, "count_to_root");
        if (lua_isnil(value) == 0)
            destination->CountToRoot = LuaNumberToInt(value);
        value = GetFieldOrNil(props, "damping");
        if (lua_isnil(value) == 0)
            StoreLuaNumberFloat(value, &destination->Damping);

        int up = destination->LookAtUpAxis;
        value = GetFieldOrNil(props, "up");
        if (lua_isnil(value) == 0)
            up = LuaNumberToInt(value);
        destination->LookAtUpAxis = up;
        int front = destination->LookAtFrontAxis;
        value = GetFieldOrNil(props, "front");
        if (lua_isnil(value) == 0)
            front = LuaNumberToInt(value);
        destination->LookAtFrontAxis = front;

        value = GetFieldOrNil(props, "point_at");
        if (lua_isnil(value) == 0)
        {
            // Zero gives false; less, greater and unordered give true.
            destination->PointAt = IsIkLuaNumberNonzero(value);
        }
        value = GetFieldOrNil(props, "move_to");
        if (lua_isnil(value) == 0)
            destination->MoveTo = IsIkLuaNumberNonzero(value);
        value = GetFieldOrNil(props, "transition_duration");
        if (lua_isnil(value) == 0)
            StoreLuaNumberFloat(value, &destination->TransitionDuration);
        return 0;
    }

    // ForeachEntity AUDIO case. This object is parse-owned;
    // Audio is staging storage, not the eventual entity's runtime cache.
    ThornEntitySnap* LoadAudioEntityDesc(lua_Object table, char*& templateName)
    {
        const lua_Object audio = GetFieldOrNil(table, "audioprops");
        if (templateName == nullptr && lua_istable(audio) != 0)
            templateName = lua_getstring(GetFieldOrNil(audio, "archetype"));
        // Value-init defines the modern packet's unwritten tail/padding.
        // The original initializes only Audio[0] and Audio[1] here, after archetype conversion.
        ThornEntitySnap* descriptor = new ThornEntitySnap{};
        std::memset(&descriptor->Audio[0], 0, 2 * sizeof(float));
        if (lua_istable(audio) == 0)
            return descriptor;
        const char* const keys[8] = {
            "attenuation", "pan", "dmin", "dmax", "ain", "aout", "atout", "rmix"};
        for (int index = 0; index < 8; ++index)
        {
            const lua_Object value = GetFieldOrNil(audio, keys[index]);
            if (lua_isnil(value) != 0)
                continue;

            if (index == 4 || index == 5)
            {
                const int bits = LuaNumberToInt(value);
                // Integer bits in a float slot, written to the scene file as %u: copied as bits,
                // never through the x87 stack.
                std::memcpy(&descriptor->Audio[index], &bits, sizeof(bits));
            }
            else
                StoreLuaNumberFloat(value, &descriptor->Audio[index]);
        }
        // attenuation and pan are read again after all eight callbacks.
        for (int index = 0; index < 2; ++index)
        {
            const lua_Object value = GetFieldOrNil(audio, keys[index]);
            if (lua_isnil(value) == 0)
                StoreLuaNumberFloat(value, &descriptor->Audio[index]);
        }
        return descriptor;
    }

    // nil still runs the conversion, on zero.
    int ReadSceneStartMilliseconds(lua_Object object)
    {
        const int nil = lua_isnil(object);
        const double number = nil != 0 ? 0.0 : lua_getnumber(object);
        return (int)(unsigned int)(long long)(number * 1000.0);
    }

    // All three floats are read before the first integer is stored; each integer
    // is the low 32 bits of the float truncated to 64 bits.
    void StoreSceneAmbientIntegers(const float* source, void* output)
    {
        const float z = source[2];
        const float x = source[0];
        const float y = source[1];
        int* const words = static_cast<int*>(output);
        words[0] = (int)(long long)x;
        words[1] = (int)(long long)y;
        words[2] = (int)(long long)z;
    }

    void LoadSceneEntityDesc(lua_Object table, ThornEntitySnap* descriptor)
    {
        // Defaults and the saved duration precede every property callback.
        std::memset(descriptor->SceneBlob, 0, 3 * sizeof(unsigned int));
        descriptor->SceneBlob[3] = g_LoadDurationMs;
        descriptor->SceneBlob[4] = 0;
        descriptor->SceneBlob[5] = 6;
        descriptor->SceneBlob[6] = 6;
        ThornFog8 fogTarget = {};
        descriptor->SceneBlob[4] = (unsigned int)(
            ReadSceneStartMilliseconds(GetFieldOrNil(table, "start_time")));
        const lua_Object ambient = GetFieldOrNil(table, "ambient");
        if (lua_isnil(ambient) == 0)
        {
            float coordinates[3];
            bool complete = true;
            for (unsigned int index = 1; index <= 3; ++index)
            {
                if (lua_isnil(GetLightFloatProbe(ambient, index)) != 0)
                {
                    complete = false;
                    break;
                }
            }
            if (complete)
            {
                const float indices[3] = {1.0f, 2.0f, 3.0f};
                for (int index = 0; index < 3; ++index)
                    StoreLuaNumberFloat(GetLightFloatIndex(ambient, &indices[index]), &coordinates[index]);
            }
            else
                std::memset(coordinates, 0, sizeof(coordinates));
            StoreSceneAmbientIntegers(coordinates, descriptor->SceneBlob);
        }
        const lua_Object up = GetFieldOrNil(table, "up");
        if (lua_isnil(up) == 0)
            descriptor->SceneBlob[5] = (unsigned int)LuaNumberToInt(up);
        const lua_Object front = GetFieldOrNil(table, "front");
        if (lua_isnil(front) == 0)
            descriptor->SceneBlob[6] = (unsigned int)LuaNumberToInt(front);
        LoadFogKeys(table, &fogTarget, nullptr);
        // A genuine typed fog object supplies its raw packet words.
        std::memcpy(&descriptor->SceneBlob[7], &fogTarget, sizeof(fogTarget));
    }

    // The camera defaults of a CAMERA / MONITOR entity.
    const float CAMERA_DEFAULT_FOVH = 60.0f;
    const float CAMERA_DEFAULT_NEAR_PLANE = 0.1f;
    const float CAMERA_DEFAULT_FAR_PLANE = 100000.0f;
    const float CAMERA_DEFAULT_ASPECT = 1.3333334f; // 4/3

    // ForeachEntity CAMERA / MONITOR case: the four defaults, then the "cameraprops" keys
    // that are present.
    void LoadCameraEntityDesc(lua_Object table, ThornEntitySnap* descriptor)
    {
        descriptor->Camera.Fovh = CAMERA_DEFAULT_FOVH;
        descriptor->Camera.NearPlane = CAMERA_DEFAULT_NEAR_PLANE;
        descriptor->Camera.FarPlane = CAMERA_DEFAULT_FAR_PLANE;
        descriptor->Camera.Aspect = CAMERA_DEFAULT_ASPECT;
        const lua_Object camera = GetFieldOrNil(table, "cameraprops");
        if (lua_istable(camera) == 0)
            return;

        const char* const keys[4] = {"fovh", "hvaspect", "nearplane", "farplane"};
        float* const outputs[4] = {&descriptor->Camera.Fovh, &descriptor->Camera.Aspect,
                                   &descriptor->Camera.NearPlane, &descriptor->Camera.FarPlane};
        for (int index = 0; index < 4; ++index)
        {
            const lua_Object value = GetFieldOrNil(camera, keys[index]);
            if (lua_isnil(value) == 0)
                StoreLuaNumberFloat(value, outputs[index]);
        }
    }

    // ForeachEntity LIGHT case: the light defaults, then the "lightprops" keys; a table without
    // a type key is the compact form and is converted.
    void LoadLightEntityDesc(lua_Object table, ThornEntitySnap* descriptor)
    {
        ThornInitLightEntityDefaults(&descriptor->Light);
        const lua_Object light = GetFieldOrNil(table, "lightprops");
        if (lua_istable(light) == 0)
            return;

        int loadedMask;
        LoadLightProps(light, &descriptor->Light, &loadedMask);
        if ((loadedMask & THORN_LIGHT_BIT_TYPE) == 0)
            ThornConvertCompactLight(&descriptor->Light);
    }

    // Retail: 0x06f28a60
    void ForeachEntity()
    {
        lua_beginblock();
        const lua_Object fallbackName = lua_lua2C(1);
        const lua_Object table = lua_lua2C(2);
        if (lua_istable(table) == 0)
        {
            lua_endblock();
            return;
        }
        const lua_Object typeObject = GetFieldOrNil(table, "type");
        // As in the original, a missing type returns without lua_endblock.
        if (lua_isnil(typeObject) != 0)
            return;
        const unsigned int identity[9] = {
            0x3f800000u, 0, 0, 0, 0x3f800000u, 0, 0, 0, 0x3f800000u};
        const unsigned int positionBits[3] = {0, 0, 0};
        const int type = LuaNumberToInt(typeObject);
        const int flags = LuaNumberToInt(GetFieldOrNil(table, "flags"));
        const lua_Object nameObject = GetFieldOrNil(table, "entity_name");
        char* name = lua_getstring(lua_isstring(nameObject) != 0 ? nameObject : fallbackName);
        char* templateName = nullptr;
        const lua_Object templateObject = GetFieldOrNil(table, "template_name");
        if (lua_isstring(templateObject) != 0)
        {
            templateName = lua_getstring(templateObject);
            if (std::strcmp(templateName, "NULL") == 0)
                templateName = const_cast<char*>("");
        }
        unsigned char ltGroup = 0;
        unsigned char sortGroup = 0;
        unsigned char userFlags = 0;
        const lua_Object lt = GetFieldOrNil(table, "lt_grp");
        if (lua_isnil(lt) == 0)
            ltGroup = (unsigned char)LuaNumberToInt(lt);
        const lua_Object sort = GetFieldOrNil(table, "srt_grp");
        if (lua_isnil(sort) == 0)
            sortGroup = (unsigned char)LuaNumberToInt(sort);
        const lua_Object user = GetFieldOrNil(table, "usr_flg");
        if (lua_isnil(user) == 0)
            userFlags = (unsigned char)LuaNumberToInt(user);

        {
            ParsedEntityPersistOwner persist;
            ThornEntitySnap* descriptor = nullptr;
            switch (type)
            {
            case THORN_ENTITY_COMPOUND:
            case THORN_ENTITY_DEFORMABLE:
            case THORN_ENTITY_PSYS:
            {
                if (templateName == nullptr)
                    templateName = name;
                descriptor = new ThornEntitySnap{};
                float* output = type == THORN_ENTITY_PSYS ? &descriptor->PsysSparam : &descriptor->FloorHeight;
                *output = 0.0f;
                const lua_Object properties = GetFieldOrNil(table, type == THORN_ENTITY_PSYS ? "psysprops" : "compoundprops");
                if (lua_istable(properties) != 0)
                {
                    const lua_Object value = GetFieldOrNil(properties, type == THORN_ENTITY_PSYS ? "sparam" : "floor_height");
                    if (lua_isnil(value) == 0)
                        StoreLuaNumberFloat(value, output);
                }
                break;
            }
            case THORN_ENTITY_CAMERA:
            case THORN_ENTITY_MONITOR:
                descriptor = new ThornEntitySnap{};
                LoadCameraEntityDesc(table, descriptor);
                break;
            case THORN_ENTITY_LIGHT:
                descriptor = new ThornEntitySnap{};
                LoadLightEntityDesc(table, descriptor);
                break;
            case THORN_ENTITY_SOUND:
                descriptor = LoadAudioEntityDesc(table, templateName);
                break;
            case THORN_ENTITY_MARKER:
            case THORN_ENTITY_HARDPOINT:
                descriptor = new ThornEntitySnap{};
                break;
            case THORN_ENTITY_SCENE:
            case THORN_ENTITY_SUB_SCENE:
                descriptor = new ThornEntitySnap{};
                LoadSceneEntityDesc(table, descriptor);
                break;
            case THORN_ENTITY_MOTION_PATH:
                descriptor = new ThornEntitySnap{};
                descriptor->MotionPath.PathType = nullptr;
                descriptor->MotionPath.MotionPath = nullptr;
                InstantiateMotionPath(descriptor, GetFieldOrNil(table, "pathprops"), persist);
                break;
            default:
                break;
            }

            if (descriptor != nullptr)
            {
                descriptor->Type = type;
                descriptor->Flags = flags;
                std::memcpy(&descriptor->Pos, positionBits, sizeof(positionBits));
                std::memcpy(&descriptor->Orient, identity, sizeof(identity));
                descriptor->Name = name;
                descriptor->TemplateName = templateName;
                descriptor->LtGrp = ltGroup;
                descriptor->SrtGrp = sortGroup;
                descriptor->UsrFlg = userFlags;
                LoadEntitySpatialDesc(table, descriptor);
                g_LoadScriptEngine->AddEntity(descriptor, &g_LoadEntityHandle);
                {
                    // Name is read before the key is built; the shared handle is
                    // read after map[] and before the key is destroyed.
                    const char* publishedName = descriptor->Name;
                    std::string key;
                    key.assign(publishedName);
                    int& publishedHandle = g_LuaEntityHandles[key];
                    publishedHandle = g_LoadEntityHandle;
                }
                const lua_Object userProperties = GetFieldOrNil(table, "userprops");
                if (lua_istable(userProperties) != 0)
                {
                    lua_pushobject(userProperties);
                    lua_pushcfunction(&ForeachUserProp);
                    lua_callfunction(lua_getglobal(const_cast<char*>("foreach")));
                }
                g_LoadEntityHandle = -1;
                // No descriptor unwind owner exists after typed construction.
                delete descriptor;
            }
        }
        lua_endblock();
    }

    // Fills the common descriptor on the stack, before the typed event is allocated and
    // registered.
    lua_Object ParseEventCommon(lua_Object table, ThornEventDesc& common)
    {
        const lua_Object props = GetIndexOrNil(table, 4.0);
        if (lua_istable(props) == 0)
            return props;

        const lua_Object duration = GetFieldOrNil(props, "duration");
        if (lua_isnil(duration) != 0)
            common.Flags |= THORN_FLAG_USE_SCRIPT_DURATION;
        else
            common.DurationMs = LuaSecondsToMilliseconds(duration);
        const lua_Object flags = GetFieldOrNil(props, "flags");
        if (lua_isnil(flags) == 0)
            common.Flags = LuaNumberToInt(flags);
        const lua_Object eventFlags = GetFieldOrNil(props, "event_flags");
        if (lua_isnil(eventFlags) == 0)
            common.EventFlags = LuaNumberToInt(eventFlags);
        const lua_Object curve = GetFieldOrNil(props, "param_curve");
        if (lua_isnil(curve) == 0 && lua_istable(curve) != 0)
            CreateCurveFromLua(&common.ParamCurve, curve);
        const lua_Object period = GetFieldOrNil(props, "pcurve_period");
        if (lua_isnil(period) == 0)
            common.ParamCurvePeriod = LuaNumberToInt(period);
        return props;
    }
} // namespace

// USER case: constructs an unpublished typed temporary after common parsing.
void CThornEvent::ParseUserEvent(lua_Object props, ThornEventDesc& common)
{
    CThornEvent* temporary = new CThornEvent(THORN_TYPE_USER_EVENT,
                                           &common);
    temporary->m_UserEventDesc.ExternalPayloadWord = 0; // After typed ctor callbacks.
    if (lua_istable(props) != 0)
    {
        const lua_Object stringObject = GetFieldOrNil(props, "user_event_string");
        if (lua_isnil(stringObject) == 0 && g_LoadComContext != nullptr)
        {
            ThornUserEventDesc* descriptor = &temporary->m_UserEventDesc;
            int resultID;
            g_LoadScriptEngine->AddEvent(descriptor, &resultID);
            // Changes only the temporary packet after the published copy.
            temporary->m_UserEventDesc.UniqueID = resultID;
            const char* string = lua_getstring(stringObject);
            // The original leaves this context null, so the call never happens there; here
            // it is kept for modern context providers.
            g_LoadComContext->SetUserEventString(descriptor, string);
        }
    }
    // Normal temporary delete, then the common curve Release.
    // The original drops unwind state after construction; do not add cleanup for
    // a later Lua/COM exception or an invented context-null fallback event.
    DestroyNative(temporary);
    if (common.ParamCurve != nullptr)
        static_cast<IParamCurve*>(common.ParamCurve)->Release();
}

// THORN_TYPE_PSYS_PROP_ANIM: a temporary event, then the same registration as
// RegisterParsedEvent.
void CThornEvent::ParsePsysPropEvent(lua_Object props, ThornEventDesc& common)
{
    CThornEvent* temporary = new CThornEvent(THORN_TYPE_PSYS_PROP_ANIM, &common);
    const lua_Object psysProps = GetFieldOrNil(props, "psysprops");
    if (lua_istable(psysProps) != 0)
    {
        const lua_Object sparam = GetFieldOrNil(psysProps, "sparam");
        if (lua_isnil(sparam) == 0)
        {
            // The mask bit is set before the numeric callback.
            temporary->AddPsysMaskBits(THORN_PSYS_BIT_SPARAM);
            StoreLuaNumberFloat(sparam, &temporary->m_SparamTarget);
        }
    }
    ThornPsysPropEventDesc* descriptor = &temporary->m_PsysPropDesc;
    int resultID;
    // The module engine is read after all property callbacks.
    g_LoadScriptEngine->AddEvent(descriptor, &resultID);
    // Changes only this temporary packet, after the factory copy.
    descriptor->UniqueID = resultID;
    DestroyNative(temporary);
    if (common.ParamCurve != nullptr)
        common.ParamCurve->Release();
    // The original has no unwind cleanup after the temporary is built: do not add
    // one for later Lua/factory exceptions.
}

namespace
{
    // The common end of the event cases, shared with AUDIO/FOG.
    void RegisterParsedEvent(CThornEvent* temporary, void* descriptor,
                             ThornEventDesc& common)
    {
        if (descriptor != nullptr)
        {
            int resultID;
            g_LoadScriptEngine->AddEvent(descriptor, &resultID);
            // Exact common object, not a spanning array view.
            static_cast<ThornEventDesc*>(descriptor)->UniqueID = resultID;
        }
        CThornEvent::DestroyNative(temporary);
        if (common.ParamCurve != nullptr)
            common.ParamCurve->Release();
    }
} // namespace

void CThornEvent::ParseAudioPropEvent(lua_Object props, ThornEventDesc& common)
{
    CThornEvent* temporary = new CThornEvent(THORN_TYPE_AUDIO_PROP_ANIM, &common);
    const lua_Object audio = GetFieldOrNil(props, "audioprops");
    if (lua_istable(audio) != 0)
    {
        const lua_Object attenuation = GetFieldOrNil(audio, "attenuation");
        if (lua_isnil(attenuation) == 0)
        {
            temporary->AddAudioMaskBits(THORN_AUDIO_BIT_ATTENUATION);
            StoreLuaNumberFloat(attenuation, &temporary->m_AudioTarget.Attenuation);
        }
        const lua_Object pan = GetFieldOrNil(audio, "pan");
        if (lua_isnil(pan) == 0)
        {
            temporary->AddAudioMaskBits(THORN_AUDIO_BIT_PAN);
            StoreLuaNumberFloat(pan, &temporary->m_AudioTarget.Pan);
        }
        const lua_Object dmin = GetFieldOrNil(audio, "dmin");
        if (lua_isnil(dmin) == 0)
        {
            temporary->AddAudioMaskBits(THORN_AUDIO_BIT_DMIN);
            StoreLuaNumberFloat(dmin, &temporary->m_AudioTarget.Dmin);
        }
        const lua_Object dmax = GetFieldOrNil(audio, "dmax");
        if (lua_isnil(dmax) == 0)
        {
            temporary->AddAudioMaskBits(THORN_AUDIO_BIT_DMAX);
            StoreLuaNumberFloat(dmax, &temporary->m_AudioTarget.Dmax);
        }
        const lua_Object ain = GetFieldOrNil(audio, "ain");
        if (lua_isnil(ain) == 0)
        {
            temporary->AddAudioMaskBits(THORN_AUDIO_BIT_AIN);
            temporary->m_AudioTarget.Ain = LuaNumberToInt(ain);
        }
        const lua_Object aout = GetFieldOrNil(audio, "aout");
        if (lua_isnil(aout) == 0)
        {
            temporary->AddAudioMaskBits(THORN_AUDIO_BIT_AOUT);
            temporary->m_AudioTarget.Aout = LuaNumberToInt(aout);
        }
        const lua_Object atout = GetFieldOrNil(audio, "atout");
        if (lua_isnil(atout) == 0)
        {
            temporary->AddAudioMaskBits(THORN_AUDIO_BIT_ATOUT);
            StoreLuaNumberFloat(atout, &temporary->m_AudioTarget.Atout);
        }
        const lua_Object rmix = GetFieldOrNil(audio, "rmix");
        if (lua_isnil(rmix) == 0)
        {
            temporary->AddAudioMaskBits(THORN_AUDIO_BIT_RMIX);
            StoreLuaNumberFloat(rmix, &temporary->m_AudioTarget.Rmix);
        }
    }
    ThornEventDesc* descriptor = &temporary->m_AudioPropDesc;
    RegisterParsedEvent(temporary, descriptor, common);
}

void CThornEvent::ParseFogPropEvent(lua_Object props, ThornEventDesc& common)
{
    CThornEvent* temporary = new CThornEvent(THORN_TYPE_FOG_PROP_ANIM, &common);
    const lua_Object fog = GetFieldOrNil(props, "fogprops");
    if (lua_istable(fog) != 0)
    {
        // Writes straight into the target and mask: no local copy, deferred memcpy,
        // or second apply step.
        LoadFogKeys(fog, &temporary->m_FogTarget, &temporary->m_FogMask);
    }
    ThornEventDesc* descriptor = &temporary->m_FogDesc;
    RegisterParsedEvent(temporary, descriptor, common);
}

void CThornEvent::ParseLightPropEvent(lua_Object props, ThornEventDesc& common)
{
    CThornEvent* temporary = new CThornEvent(THORN_TYPE_LIGHT_PROP_ANIM, &common);
    const lua_Object light = GetFieldOrNil(props, "lightprops");
    if (lua_istable(light) != 0)
    {
        LoadLightProps(light, &temporary->m_LightTarget, &temporary->m_LightMask);
        // Called unconditionally after the accepted light table.
        ApplyLightEventPost(&temporary->m_LightTarget, &temporary->m_LightMask);
    }
    ThornEventDesc* descriptor = &temporary->m_LightDesc;
    RegisterParsedEvent(temporary, descriptor, common);
}

// SET_CAMERA has no own property lookups after common parsing.
void CThornEvent::ParseSetCameraEvent(lua_Object props, ThornEventDesc& common)
{
    CThornEvent* temporary = new CThornEvent(THORN_TYPE_SET_CAMERA, &common);
    ThornEventDesc* descriptor = &temporary->m_MonitorCameraDesc;
    RegisterParsedEvent(temporary, descriptor, common);
}

// The CAMERA case owns only these four property probes.
void CThornEvent::ParseCameraPropEvent(lua_Object props, ThornEventDesc& common)
{
    CThornEvent* temporary = new CThornEvent(THORN_TYPE_CAMERA_PROP_ANIM, &common);
    const lua_Object camera = GetFieldOrNil(props, "cameraprops");
    if (lua_istable(camera) != 0)
    {
        static const char* const keys[4] = {"fovh", "aspect", "near", "far"};
        for (int index = 0; index < 4; ++index)
        {
            const lua_Object value = GetFieldOrNil(camera, keys[index]);
            if (lua_isnil(value) == 0)
            {
                // The mask bit is set before the numeric callback.
                temporary->AddCamMaskBits(1 << index);
                StoreLuaNumberFloat(value, &temporary->m_CamTarget[index]);
            }
        }
    }
    void* descriptor = &temporary->m_CameraDesc;
    RegisterParsedEvent(temporary, descriptor, common);
}

// FLOOR case, then RegisterParsedEvent.
void CThornEvent::ParseFloorHeightEvent(lua_Object props, ThornEventDesc& common)
{
    CThornEvent* temporary = new CThornEvent(THORN_TYPE_FLOOR_HEIGHT_ANIM, &common);
    if (lua_istable(props) != 0)
    {
        const lua_Object floor = GetFieldOrNil(props, "floor_height");
        if (lua_isnil(floor) == 0)
            StoreLuaNumberFloat(floor, &temporary->m_FloorTarget);
    }
    // These two probes still run when Props fails the outer floor-height gate.
    const lua_Object targetPart = GetFieldOrNil(props, "target_part");
    if (lua_isnil(targetPart) == 0)
    {
        const char* name = lua_getstring(targetPart);
        // Assign the constructor-owned string first, then
        // publish its pointer; the descriptor setter's early clear is absent.
        temporary->PublishFloorTargetPart(name);
    }
    const lua_Object targetType = GetFieldOrNil(props, "target_type");
    if (lua_isnil(targetType) == 0)
        temporary->SetTargetType(LuaNumberToInt(targetType));

    ThornEventDesc* descriptor = &temporary->m_FloorDesc;
    RegisterParsedEvent(temporary, descriptor, common);
}

void CThornEvent::ParseReverbPropEvent(lua_Object props, ThornEventDesc& common)
{
    CThornEvent* temporary = new CThornEvent(THORN_TYPE_REVERB_PROP_ANIM, &common);
    const lua_Object reverb = GetFieldOrNil(props, "reverbprops");
    if (lua_istable(reverb) != 0)
        LoadReverbProps(reverb, &temporary->m_ReverbTarget, &temporary->m_ReverbMask);
    ThornEventDesc* descriptor = &temporary->m_ReverbDesc;
    RegisterParsedEvent(temporary, descriptor, common);
}

namespace
{
    void ParseStartIkEvent(lua_Object props, ThornEventDesc& common)
    {
        if (common.StartMs == 0)
            common.StartMs = 1; // Before the typed temporary.
        CThornEvent* temporary = new CThornEvent(THORN_TYPE_START_IK, &common);
        ThornStartIkDesc* descriptor = static_cast<ThornStartIkDesc*>(temporary->GetDesc());
        if (lua_istable(props) != 0)
        {
            LoadIkProps(props, descriptor);
            // Both unconditional string assignments happen only
            // inside the outer table branch, after the borrowed Lua pointers.
            descriptor->EndEffector = temporary->PublishIkEndEffector(descriptor->EndEffector);
            descriptor->TargetPart = temporary->PublishIkTargetPart(descriptor->TargetPart);
        }
        // Keep this exact packet: GetDesc would repack and replace transient ik_id.
        RegisterParsedEvent(temporary, descriptor, common);
    }

    // Each ordinary case owns one unpublished typed packet until AddEvent copies it.
    void ParseMotionEvent(lua_Object props, ThornEventDesc& common,
                          const ThornEntitySnap* primaryDesc)
    {
        CThornEvent* temporary = new CThornEvent(THORN_TYPE_START_MOTION, &common);
        ThornMotionEventDesc* descriptor = static_cast<ThornMotionEventDesc*>(temporary->GetDesc());
        if (lua_istable(props) != 0)
        {
            const lua_Object animation = GetFieldOrNil(props, "animation");
            if (lua_isstring(animation) != 0)
            {
                descriptor->Animation = temporary->PublishMotionAnimation(lua_getstring(animation));
            }
            else
                descriptor->Animation = nullptr;
            const lua_Object lockedBone = GetFieldOrNil(props, "locked_bone");
            if (lua_isstring(lockedBone) != 0)
            {
                descriptor->LockedBone = temporary->PublishMotionLockedBone(lua_getstring(lockedBone));
            }
            else
                descriptor->LockedBone = nullptr;
            ReadFloatField(props, "start_time", &descriptor->StartTime);
            ReadFloatField(props, "trans_time", &descriptor->TransTime);
            ReadFloatField(props, "time_scale", &descriptor->TimeScale);
            ReadFloatField(props, "weight", &descriptor->Weight);
            const lua_Object loop = GetFieldOrNil(props, "loop");
            // Only a value greater than zero sets THORN_FLAG_MOTION_LOOP; NaN does not.
            if (lua_isnil(loop) == 0 && lua_getnumber(loop) > 0.0)
                descriptor->Flags |= THORN_FLAG_MOTION_LOOP;
            // The primary type is read after all preceding property callbacks.
            if (primaryDesc->Type == THORN_ENTITY_COMPOUND)
                ReadFloatField(props, "trans_scale", &descriptor->TransScale);
            else
                ReadFloatField(props, "heading", &descriptor->Heading);
        }
        RegisterParsedEvent(temporary, descriptor, common);
    }

    void ParseSoundEvent(lua_Object props, ThornEventDesc& common)
    {
        CThornEvent* temporary = new CThornEvent(THORN_TYPE_START_SOUND, &common);
        ThornSoundEventDesc* descriptor = static_cast<ThornSoundEventDesc*>(temporary->GetDesc());
        descriptor->SoundStartTime = 0; // After the typed constructor.
        if (lua_istable(props) != 0)
            ReadIntField(props, "start_time", &descriptor->SoundStartTime);
        RegisterParsedEvent(temporary, descriptor, common);
    }

    void ParseSubtitleEvent(lua_Object props, ThornEventDesc& common)
    {
        CThornEvent* temporary = new CThornEvent(THORN_TYPE_SUBTITLE, &common);
        ThornSubtitleEventDesc* descriptor = static_cast<ThornSubtitleEventDesc*>(temporary->GetDesc());
        descriptor->Strid = 0; // Raw integer default after construction.
        if (lua_istable(props) != 0)
        {
            const lua_Object strid = GetFieldOrNil(props, "strid");
            if (lua_isnil(strid) == 0)
                descriptor->Strid = (unsigned int)LuaNumberToInt(strid);
        }
        RegisterParsedEvent(temporary, descriptor, common);
    }

    void ParsePathEvent(lua_Object props, ThornEventDesc& common)
    {
        CThornEvent* temporary = new CThornEvent(THORN_TYPE_PATH_ANIM, &common);
        ThornPathEventDesc* descriptor = static_cast<ThornPathEventDesc*>(temporary->GetDesc());
        if (lua_istable(props) != 0)
        {
            // Both aliases are always probed, and overwrite the first value when present.
            ReadFloatField(props, "start_percent", &descriptor->StartPercent);
            ReadFloatField(props, "percent1", &descriptor->StartPercent);
            ReadFloatField(props, "stop_percent", &descriptor->StopPercent);
            ReadFloatField(props, "percent2", &descriptor->StopPercent);
            int upAxis = descriptor->LookAtUpAxis;
            ReadIntField(props, "up", &upAxis);
            descriptor->LookAtUpAxis = upAxis;
            int frontAxis = descriptor->LookAtFrontAxis;
            ReadIntField(props, "front", &frontAxis);
            descriptor->LookAtFrontAxis = frontAxis;
            const lua_Object offset = GetFieldOrNil(props, "offset");
            if (lua_isnil(offset) == 0)
                ReadSpatialEventVector(offset, &descriptor->Offset, 3);
        }
        RegisterParsedEvent(temporary, descriptor, common);
    }

    void ParseAttachEvent(lua_Object props, ThornEventDesc& common)
    {
        CThornEvent* temporary = new CThornEvent(THORN_TYPE_ATTACH_ENTITY, &common);
        ThornAttachEventDesc* descriptor = static_cast<ThornAttachEventDesc*>(temporary->GetDesc());
        if (lua_istable(props) != 0)
        {
            const lua_Object offset = GetFieldOrNil(props, "offset");
            if (lua_isnil(offset) == 0)
                ReadSpatialEventVector(offset, &descriptor->Offset, 3);
            const lua_Object part = GetFieldOrNil(props, "target_part");
            if (lua_isnil(part) == 0)
            {
                descriptor->TargetPart = temporary->PublishAttachTargetPart(lua_getstring(part));
            }
            ReadIntField(props, "target_type", &descriptor->TargetType);
            int upAxis = descriptor->UpAxis;
            ReadIntField(props, "up", &upAxis);
            descriptor->UpAxis = upAxis;
            int frontAxis = descriptor->FrontAxis;
            ReadIntField(props, "front", &frontAxis);
            descriptor->FrontAxis = frontAxis;
        }
        RegisterParsedEvent(temporary, descriptor, common);
    }

    void ParseConnectEvent(lua_Object props, ThornEventDesc& common)
    {
        CThornEvent* temporary = new CThornEvent(THORN_TYPE_CONNECT_HARDPOINTS, &common);
        ThornConnectEventDesc* descriptor = static_cast<ThornConnectEventDesc*>(temporary->GetDesc());
        if (lua_istable(props) != 0)
        {
            // Borrowed Lua names are published; the factory copies them later.
            const lua_Object hardpoint = GetFieldOrNil(props, "hardpoint");
            if (lua_isnil(hardpoint) == 0)
                descriptor->Hardpoint = lua_getstring(hardpoint);
            const lua_Object parentHardpoint = GetFieldOrNil(props, "parent_hardpoint");
            if (lua_isnil(parentHardpoint) == 0)
                descriptor->ParentHardpoint = lua_getstring(parentHardpoint);
        }
        RegisterParsedEvent(temporary, descriptor, common);
    }

    void ParseSpatialEvent(lua_Object props, ThornEventDesc& common)
    {
        CThornEvent* temporary = new CThornEvent(THORN_TYPE_SPATIAL_PROP_ANIM, &common);
        ThornSpatialEventDesc* descriptor = static_cast<ThornSpatialEventDesc*>(temporary->GetDesc());
        if (lua_istable(props) != 0)
            LoadSpatialPropAnim(props, temporary, descriptor);
        RegisterParsedEvent(temporary, descriptor, common);
    }

    void ParseSubSceneEvent(lua_Object props, ThornEventDesc& common)
    {
        // A genuine complete modern input object supplies the constructor's float parameter.
        ThornSubSceneEventDesc input = {};
        static_cast<ThornEventDesc&>(input) = common;
        CThornEvent* temporary = new CThornEvent(THORN_TYPE_START_SUB_SCENE, &input);
        ThornSubSceneEventDesc* descriptor = static_cast<ThornSubSceneEventDesc*>(temporary->GetDesc());
        descriptor->StartTime = 0.0f; // After the constructor.
        if (lua_istable(props) != 0)
            ReadFloatField(props, "start_time", &descriptor->StartTime);
        RegisterParsedEvent(temporary, descriptor, common);
    }

    void ParseStartPsysEvent(ThornEventDesc& common)
    {
        CThornEvent* temporary = new CThornEvent(THORN_TYPE_START_PSYS, &common);
        void* descriptor = temporary->GetDesc();
        RegisterParsedEvent(temporary, descriptor, common);
    }

    // The event names a primary entity the scene does not have, or none.
    void ReportMissingPrimaryEntity(int type, lua_Object primaryName)
    {
        const char* const name = lua_isnil(primaryName) == 0 ? lua_getstring(primaryName) : "";
        char message[0x200];
        _snprintf(message, sizeof(message),
                  "THORN: Event of type %d(%s) names primary entity \"%s\", which the scene does "
                  "not have; the event is left out.\n",
                  type, ThornEventTypeDebugName((unsigned int)type), TextOrEmpty(name));
        message[sizeof(message) - 1] = '\0';
        FdumpLuaError(__LINE__, message);
    }

    // Retail: 0x06f25340
    void ForeachEvent()
    {
        // Common callbacks, selected case, then publication to the current engine.
        lua_beginblock();
        const lua_Object table = lua_lua2C(2);
        if (lua_istable(table) == 0)
        {
            lua_endblock();
            return;
        }
        int type = LuaNumberToInt(GetIndexOrNil(table, 2.0));
        ThornEventDesc common = {};
        common.StartMs = LuaSecondsToMilliseconds(GetIndexOrNil(table, 1.0));
        common.UniqueID = -1;
        common.PrimaryIndex = -1;
        common.SecondaryIndex = -1;
        common.ParamCurvePeriod = -1;
        if (type == 0)
        {
            lua_endblock();
            return;
        }
        const lua_Object names = GetIndexOrNil(table, 3.0);
        if (lua_istable(names) == 0)
        {
            lua_endblock();
            return;
        }
        const ThornEntitySnap* primaryDesc = nullptr;
        const ThornEntitySnap* secondaryDesc = nullptr;
        const lua_Object primaryName = GetIndexOrNil(names, 1.0);
        if (lua_isnil(primaryName) == 0 &&
            FindLuaEntityHandle(lua_getstring(primaryName), &common.PrimaryIndex))
        {
            primaryDesc = static_cast<const ThornEntitySnap*>(
                g_LoadScriptEngine->GetEntityDesc(common.PrimaryIndex));
        }
        const lua_Object secondaryName = GetIndexOrNil(names, 2.0);
        if (lua_isnil(secondaryName) == 0)
        {
            if (FindLuaEntityHandle(lua_getstring(secondaryName), &common.SecondaryIndex))
            {
                secondaryDesc = static_cast<const ThornEntitySnap*>(
                    g_LoadScriptEngine->GetEntityDesc(common.SecondaryIndex));
            }
            else
            {
                char message[8192];
                std::sprintf(message,
                             "THORN: Failed to create event of type %d(%s).  Secondary entity not found.\n",
                             type, ThornEventTypeDebugName((unsigned int)type));
                g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", g_LuaParserCpp, 0x505, message);
                common.Type = 0;
            }
        }
        // Script starts and motions read the primary entity's descriptor, as does a sound with
        // a position; such an event whose primary entity is not found is left out.
        if (primaryDesc == nullptr && (type == THORN_TYPE_SCRIPT_START || type == THORN_TYPE_START_MOTION))
        {
            ReportMissingPrimaryEntity(type, primaryName);
            lua_endblock();
            return;
        }
        const lua_Object props = ParseEventCommon(table, common);
        // The type may change with the entity descriptors that GetEntityDesc returned.
        if (type == THORN_TYPE_PATH_ANIM && secondaryDesc != nullptr &&
            secondaryDesc->Type > 0 && secondaryDesc->Type <= THORN_ENTITY_HARDPOINT)
            type = THORN_TYPE_ATTACH_ENTITY;
        else if (type == THORN_TYPE_SCRIPT_START)
            type = primaryDesc->Type == THORN_ENTITY_SOUND
                ? THORN_TYPE_START_SOUND : THORN_TYPE_START_MOTION;
        if (type == THORN_TYPE_START_SOUND)
        {
            if ((common.Flags & THORN_FLAG_POSITION) != 0 && primaryDesc == nullptr)
            {
                ReportMissingPrimaryEntity(type, primaryName);
                if (common.ParamCurve != nullptr)
                    common.ParamCurve->Release();
                lua_endblock();
                return;
            }
            if ((common.Flags & THORN_FLAG_POSITION) != 0)
            {
                ThornEntitySnap spatialSnap = *primaryDesc;
                const unsigned int positionBits = (unsigned int)spatialSnap.Flags | 2;
                BitCopy(spatialSnap.Pos.x, positionBits);
                // The copy goes to UpdateEntity before any temporary event exists.
                g_LoadScriptEngine->UpdateEntity(common.PrimaryIndex, &spatialSnap);
            }
            common.Flags &= ~(THORN_FLAG_POSITION | THORN_FLAG_ORIENTATION);
        }
        switch (type)
        {
        case THORN_TYPE_USER_EVENT: CThornEvent::ParseUserEvent(props, common); break;
        case THORN_TYPE_SET_CAMERA: CThornEvent::ParseSetCameraEvent(props, common); break;
        case THORN_TYPE_START_SOUND: ParseSoundEvent(props, common); break;
        case THORN_TYPE_LIGHT_PROP_ANIM: CThornEvent::ParseLightPropEvent(props, common); break;
        case THORN_TYPE_CAMERA_PROP_ANIM: CThornEvent::ParseCameraPropEvent(props, common); break;
        case THORN_TYPE_PATH_ANIM: ParsePathEvent(props, common); break;
        case THORN_TYPE_SPATIAL_PROP_ANIM: ParseSpatialEvent(props, common); break;
        case THORN_TYPE_ATTACH_ENTITY: ParseAttachEvent(props, common); break;
        case THORN_TYPE_CONNECT_HARDPOINTS: ParseConnectEvent(props, common); break;
        case THORN_TYPE_START_MOTION: ParseMotionEvent(props, common, primaryDesc); break;
        case THORN_TYPE_START_IK: ParseStartIkEvent(props, common); break;
        case THORN_TYPE_START_SUB_SCENE: ParseSubSceneEvent(props, common); break;
        case THORN_TYPE_START_PSYS: ParseStartPsysEvent(common); break;
        case THORN_TYPE_PSYS_PROP_ANIM: CThornEvent::ParsePsysPropEvent(props, common); break;
        case THORN_TYPE_AUDIO_PROP_ANIM: CThornEvent::ParseAudioPropEvent(props, common); break;
        case THORN_TYPE_FOG_PROP_ANIM: CThornEvent::ParseFogPropEvent(props, common); break;
        case THORN_TYPE_REVERB_PROP_ANIM: CThornEvent::ParseReverbPropEvent(props, common); break;
        case THORN_TYPE_FLOOR_HEIGHT_ANIM: CThornEvent::ParseFloorHeightEvent(props, common); break;
        case THORN_TYPE_SUBTITLE: ParseSubtitleEvent(props, common); break;
        default:
            if (common.ParamCurve != nullptr)
                common.ParamCurve->Release();
            break;
        }
        lua_endblock();
    }
} // namespace

// Retail: 0x06f24c80
bool ThornLuaOpen()
{
    // lua_setstate(0) → lua_open → mathlib → iolib → lua_setstate(old).
    lua_State* oldState = lua_setstate(nullptr);
    lua_open();
    lua_mathlibopen();
    lua_iolibopen();
    g_ThornLuaState = lua_setstate(oldState);
    g_LuaOpened = (g_ThornLuaState != nullptr);
    return g_LuaOpened;
}

// Retail: 0x06f24cb0
void ThornLuaClose()
{
    // Unconditionally selects the current module VM before closing it.
    lua_State* oldState = lua_setstate(g_ThornLuaState);
    lua_close();
    lua_setstate(oldState);
    g_ThornLuaState = nullptr;
    g_LuaOpened = false;
}

// Types and helpers local to this file.
namespace
{
    struct ParserFileSystemRelease
    {
        void operator()(IFileSystem* fileSystem) const { fileSystem->Release(); }
    };

    class CThornLuaLoadParser final : public IThornLoadParser
    {
    public:
        // Retail: 0x06f25070
        explicit CThornLuaLoadParser(ThornScene& scene)
            : m_Scene(scene), m_EntityCount(0), m_EventCount(0), m_DurationMs(0),
              m_OldState(lua_setstate(g_ThornLuaState))
        {
            // The parser VM is selected before any filesystem work.
            RegisterThornLuaConstants();
        }

        // Retail: 0x06f250c0
        ~CThornLuaLoadParser() { lua_setstate(m_OldState); }

        // Retail: 0x06f250a0
        void* DACOM_API Destroy(unsigned int flags) override
        {
            void* result = this;
            if ((flags & 1) != 0)
                delete this;
            else
                this->~CThornLuaLoadParser();
            return result;
        }

        // Retail: 0x06f2d4d0
        unsigned int DACOM_API GetEntityCount() override { return m_EntityCount; }
        // Retail: 0x06f2d4e0
        unsigned int DACOM_API GetEventCount() override { return m_EventCount; }
        // Retail: 0x06f2d4f0
        unsigned int DACOM_API GetDuration() override { return m_DurationMs; }
        Genresult DACOM_API Load(IFileSystem* fileSystem) override;
        Genresult DACOM_API Build(IFileSystem* fileSystem, IScriptEngine* engine,
                                  IThornComContext* comContext) override;

    private:
        ThornScene& m_Scene;
        unsigned int m_EntityCount;
        unsigned int m_EventCount;
        unsigned int m_DurationMs;
        lua_State* m_OldState;
    };
} // namespace

// Helpers local to this file.
namespace
{
    // Retail: 0x06f250e0
    Genresult CThornLuaLoadParser::Load(IFileSystem* fileSystem)
    {
        if (fileSystem == nullptr)
            return GR_OK;
        fileSystem->AddRef();
        std::unique_ptr<IFileSystem, ParserFileSystemRelease> reference(fileSystem);
        const unsigned long size = fileSystem->GetSize(0, 0);
        if (size < 1)
        {
            FdumpLuaError(0x481, "LUA unable to read file \n");
            return (Genresult)(-1);
        }
        char* buffer = new char[size + 1];
        unsigned long bytesRead = 0;
        fileSystem->Read(0, buffer, size, &bytesRead, 0);
        if (bytesRead != size)
        {
            FdumpLuaError(0x489, "LUA unable to read file \n");
            delete[] buffer;
            return (Genresult)(-1);
        }
        // ReadFile::GetFileSysPath -> CopyPath writes a terminated string.
        char chunkName[80];
        fileSystem->GetFileSysPath(chunkName, sizeof(chunkName));
        chunkName[79] = '\0';
        const int parseResult = lua_dobuffer(buffer, size, chunkName);
        delete[] buffer;
        if (parseResult != 0)
        {
            FdumpLuaError(0x497, "LUA unable to parse file \n");
            return (Genresult)(-1);
        }
        g_TableEntryCount = 0;
        lua_beginblock();
        const lua_Object entities = lua_getglobal("entities");
        // As in the original, this block stays open on the invalid-entities return.
        if (lua_isnil(entities) != 0 || lua_istable(entities) == 0)
            return (Genresult)(-1);
        lua_pushobject(entities);
        lua_pushcfunction(CountTableEntry);
        lua_callfunction(lua_getglobal("foreach"));
        m_EntityCount = g_TableEntryCount;
        g_TableEntryCount = 0;
        const lua_Object events = lua_getglobal("events");
        if (lua_isnil(events) == 0 && lua_istable(events) != 0)
        {
            lua_pushobject(events);
            lua_pushcfunction(CountTableEntry);
            lua_callfunction(lua_getglobal("foreach"));
        }
        m_EventCount = g_TableEntryCount;
        m_DurationMs = (unsigned int)LuaSecondsToMilliseconds(lua_getglobal("duration"));
        g_LoadDurationMs = m_DurationMs;
        lua_endblock();
        return GR_OK;
    }

    Genresult CThornLuaLoadParser::Build(IFileSystem* fileSystem, IScriptEngine* engine,
                                        IThornComContext* comContext)
    {
        if (m_EntityCount == 0 && m_DurationMs == 0 && Load(fileSystem) < 0)
            return (Genresult)(-1);
        g_LoadScriptEngine = engine;
        // Keeps the borrowed current parser context after a successful Load.
        // Nested Builds replace this module state; no AddRef, Release or restoration.
        // USER_EVENT reads it across AddEvent and the Lua string callbacks.
        g_LoadComContext = comContext;
        g_LoadScene = &m_Scene;
        g_LoadEntityHandle = -1; // Before lua_beginblock/foreach.
        lua_beginblock();
        if (m_EntityCount != 0)
        {
            lua_pushobject(lua_getglobal("entities"));
            lua_pushcfunction(ForeachEntity);
            lua_callfunction(lua_getglobal("foreach"));
        }
        if (m_EventCount != 0)
        {
            lua_pushobject(lua_getglobal("events"));
            lua_pushcfunction(ForeachEvent);
            lua_callfunction(lua_getglobal("foreach"));
        }
        lua_endblock();
        return GR_OK;
    }
} // namespace

IThornLoadParser* ThornCreateLuaLoadParser(ThornScene* scene)
{
    return new (std::nothrow) CThornLuaLoadParser(*scene);
}
