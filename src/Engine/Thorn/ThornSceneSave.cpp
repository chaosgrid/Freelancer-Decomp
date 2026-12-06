// Saving of a Thorn scene: ThornScene::SaveToFileSystem writes the script as a .thn file tree,
// with the serializer buffer helpers, the entity and event type name tables and the writers
// of one entity and one event record it uses.
//
// The scene class is declared in ThornScene.h and implemented in ThornScene.cpp.
//
// Retail: Thorn.dll, Src\THORN\LuaScriptParser.cpp.

#include "ThornScene.h"
#include "ReadFile/ReadFile.h"

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <malloc.h>
#include <new>
#include <memory>
#include <string>
#include <stdexcept>
#include <vector>
#include <windows.h>

#include "ThornSceneInternal.h"
#include "Port/BitCast.h"

// Variables local to this file.
namespace
{
    CI3DMathEngine* g_SpatialWriterMathEngine = nullptr; // DAT_06f61df0: retained, no Release.
} // namespace


// Types and helpers local to this file.
namespace
{
    static const char* const g_EntityTypeNames[] = {
        "UNKNOWN_ENTITY", "COMPOUND",    "DEFORMABLE", "CAMERA",     "MONITOR",
        "LIGHT",          "SOUND",       "MARKER",     "HARDPOINT",  "SCENE",
        "SUB_SCENE",      "MOTION_PATH", "DELETED",    "PSYS"};
    // Retail table PTR_s_UNDEFINED_EVENT_06f5e090 (indexed by FUN_06f27bf0);
    // spellings and order are the serializer/parser format.
    static const char* const g_EventTypeNames[] = {
        "UNDEFINED_EVENT",          "START_MOTION",
        "START_SOUND",              "START_IK",
        "START_PATH_ANIMATION",     "ATTACH_ENTITY",
        "START_LIGHT_PROP_ANIM",    "START_CAMERA_PROP_ANIM",
        "START_SPATIAL_PROP_ANIM",  "SET_CAMERA",
        "CONNECT_HARDPOINTS",       "START_SUB_SCENE",
        "USER_EVENT",               "START_PSYS",
        "START_PSYS_PROP_ANIM",     "START_AUDIO_PROP_ANIM",
        "START_FOG_PROP_ANIM",      "START_REVERB_PROP_ANIM",
        "START_FLR_HEIGHT_ANIM",    "SUBTITLE"};
    static const char* const g_AxisNames[] = {"X_AXIS",     "Y_AXIS",     "Z_AXIS",
                                             "NEG_X_AXIS", "NEG_Y_AXIS", "NEG_Z_AXIS"};

    const char* EntityTypeName(int type)
    {
        if (type < 0 || type > THORN_ENTITY_PSYS)
            return g_EntityTypeNames[0];
        return g_EntityTypeNames[type];
    }

    const char* EventTypeName(int type)
    {
        if (type < 0 || type > THORN_EVENT_TYPE_MAX)
            return g_EventTypeNames[0];
        // Retail maps the numeric ID to the table position first.
        static const int eventIDs[] = {0, 10, 3, 11, 6, 8, 4, 5, 7, 2, 9, 12, 1,
                                        13, 14, 15, 16, 17, 18, 19};
        for (int index = 0; index < 20; ++index)
        {
            if (eventIDs[index] == type)
                return g_EventTypeNames[index];
        }
        return g_EventTypeNames[0];
    }

    bool SpatialInSave(int type)
    {
        return type == THORN_ENTITY_COMPOUND || type == THORN_ENTITY_DEFORMABLE || type == THORN_ENTITY_CAMERA || type == THORN_ENTITY_LIGHT || type == THORN_ENTITY_SOUND || type == THORN_ENTITY_MARKER ||
               type == THORN_ENTITY_SCENE || type == THORN_ENTITY_SUB_SCENE || type == THORN_ENTITY_MOTION_PATH || type == THORN_ENTITY_PSYS;
    }

    // Holds the save file system (FUN_06f2d2c0); releases it on unwind.
    struct ThornSaveFileSystemOwner
    {
        IFileSystem* m_FileSystem;

        explicit ThornSaveFileSystemOwner(IFileSystem* inFileSystem)
            : m_FileSystem(inFileSystem)
        {
        }

        void Release()
        {
            if (m_FileSystem != nullptr)
            {
                m_FileSystem->Release();
                m_FileSystem = nullptr;
            }
        }

        ~ThornSaveFileSystemOwner() noexcept(false)
        {
            Release();
        }
    };

    struct ThornSaveBuf
    {
    private:
        ThornSaveFileSystemOwner m_FileSystemOwner;
        char* m_Data;
        int m_Len;
        int m_Cap;
        int m_StorageCapacity;

    public:
        explicit ThornSaveBuf(IFileSystem* inFileSystem, int capacity = 512)
            : m_FileSystemOwner(inFileSystem), m_Data(nullptr), m_Len(0), m_Cap(capacity),
              m_StorageCapacity(capacity + 1)
        {
            // AddRef before the allocation.
            if (m_FileSystemOwner.m_FileSystem != nullptr)
                m_FileSystemOwner.m_FileSystem->AddRef();
            m_Data = new (std::nothrow) char[m_StorageCapacity];
        }

        ~ThornSaveBuf() noexcept(false)
        {
            // FUN_06f2ca00: no flush.
            delete[] m_Data;
            m_FileSystemOwner.Release();
        }

        ThornSaveBuf(const ThornSaveBuf&) = delete;
        ThornSaveBuf& operator=(const ThornSaveBuf&) = delete;

        int Flush();
        int SetCapacity(int capacity);
        int AppendText(const char* text);
        int AppendVariadic(const char* format, ...);
        int AppendNamedFloat(const char* format, const char* key, const float* value);
        int AppendInteger(const char* format, int value);
        int AppendUnsigned(const char* format, unsigned int value);
        int AppendLiteral(const char* text);
        int AppendFloat(const char* format, const float* value);
        int AppendUnsignedMilliseconds(const char* format, unsigned int milliseconds);
        int AppendSignedMilliseconds(const char* format, const int* milliseconds);
        int AppendRawFloat(const char* format, const float* value);
        int AppendVector(const char* format, const float* values);
        int AppendVector(const char* format, const Vector* values);
        int AppendColor(const char* format, const int* values);
        int AppendPromotedFloatAsInteger(const char* format, const float* value);
        int AppendIntegerAsDouble(unsigned int integerWord, const ThornEntitySnap* secondaryDesc);
        int AppendStringValue(const char* format, const char* value);
        int AppendStringFormat(const char* token, char* started);
        int SaveParamCurve(IParamCurve* curve);
        int SaveMatrixValues(const char* format, const Matrix* orientation);
    };

    int ThornSaveBuf::Flush()
    {
        // FUN_06f2ca80: one write, return value ignored; a short write still
        // discards the whole buffer and is not retried.
        if (m_Len == 0)
            return 0;
        unsigned long written = 0;
        m_FileSystemOwner.m_FileSystem->Write(0, m_Data, (unsigned long)m_Len,
                               &written, nullptr);
        const int result = written == (unsigned long)m_Len ? 0 : -1;
        m_Len = 0;
        return result;
    }

    int ThornSaveBuf::SetCapacity(int capacity)
    {
        const int result = Flush();
        if (result != 0)
            return result;
        delete[] m_Data;
        m_Data = nullptr;
        m_Cap = capacity;
        m_StorageCapacity = capacity;
        m_Data = new (std::nothrow) char[(unsigned int)capacity];
        return 0;
    }

    int ThornSaveBuf::AppendText(const char* text)
    {
        // FUN_06f2cda0: strlen before the optional flush.
        const unsigned int length = (unsigned int)std::strlen(text);
        int result = 0;
        if ((unsigned int)m_Len + length > (unsigned int)m_Cap)
            result = Flush();

        // Copies through the NUL even when the flush failed; as in retail,
        // text longer than Cap overruns the buffer.
        char* destination = m_Data + (unsigned int)m_Len;
        const char* cursor = text;
        char byte;
        do
        {
            byte = *cursor;
            ++cursor;
            *destination = byte;
            ++destination;
        }
        while (byte != '\0');
        m_Len = (int)((unsigned int)m_Len + length);
        return result;
    }

    // FUN_06f2cbb0: bounded format; on overflow flush and retry, then grow.
    int ThornSaveBuf::AppendVariadic(const char* format, ...)
    {
        va_list args;
        va_list attempt;
        va_start(args, format);
        va_copy(attempt, args);
        int written = _vsnprintf(m_Data + (unsigned int)m_Len,
            (unsigned int)m_Cap - (unsigned int)m_Len,
            format, attempt);
        va_end(attempt);
        if (written < 0)
        {
            const int result = Flush();
            if (result != 0)
            {
                va_end(args);
                return result;
            }
            va_copy(attempt, args);
            written = _vsnprintf(m_Data + (unsigned int)m_Len,
                (unsigned int)m_Cap - (unsigned int)m_Len,
                format, attempt);
            va_end(attempt);
            while (written < 0)
            {
                // Resize result ignored; no retry bound, as in retail.
                SetCapacity((int)((unsigned int)m_Cap * 2));
                va_copy(attempt, args);
                written = _vsnprintf(m_Data + (unsigned int)m_Len,
                    (unsigned int)m_Cap - (unsigned int)m_Len,
                    format, attempt);
                va_end(attempt);
            }
        }
        va_end(args);
        m_Len = (int)((unsigned int)m_Len +
                                   (unsigned int)written);
        return 0;
    }

    // Each float is promoted to double once.
    int ThornSaveBuf::AppendNamedFloat(const char* format,
                                       const char* key, const float* value)
    {
        const double promoted = (double)(*value);
        return AppendVariadic(format, key, promoted);
    }

    // FUN_06f2ce00 / FUN_06f2ce80: one integer argument, fixed scratch buffer.
    int ThornSaveBuf::AppendInteger(const char* format, int value)
    {
        char temporary[512];
        std::sprintf(temporary, format, value);
        return AppendText(temporary);
    }

    int ThornSaveBuf::AppendUnsigned(const char* format, unsigned int value)
    {
        char temporary[512];
        std::sprintf(temporary, format, value);
        return AppendText(temporary);
    }

    int ThornSaveBuf::AppendLiteral(const char* text)
    {
        char temporary[512];
        std::sprintf(temporary, "%s", text);
        return AppendText(temporary);
    }

    // FUN_06f2ce40: the float is loaded only here.
    int ThornSaveBuf::AppendFloat(const char* format, const float* value)
    {
        char temporary[512];
        std::sprintf(temporary, format, (double)(*value));
        return AppendText(temporary);
    }

    // Writer: zero-extended milliseconds, one float store.
    int ThornSaveBuf::AppendUnsignedMilliseconds(const char* format,
                                                 unsigned int milliseconds)
    {
        const __int64 extendedMilliseconds = milliseconds;
        static const double gMillisecondsToSeconds = 0.001;
        const float seconds = (float)(
            (double)extendedMilliseconds * gMillisecondsToSeconds);
        return AppendFloat(format, &seconds);
    }

    // Event durations: signed dword, scaled in double.
    int ThornSaveBuf::AppendSignedMilliseconds(const char* format,
                                               const int* milliseconds)
    {
        static const double gMillisecondsToSeconds = 0.001;
        const float seconds = (float)(
            (double)(*milliseconds) * gMillisecondsToSeconds);
        return AppendFloat(format, &seconds);
    }

    int ThornSaveBuf::AppendRawFloat(const char* format, const float* value)
    {
        return AppendFloat(format, value);
    }

    // FUN_06f2cf10 / FUN_06f2d080: loads in Z/Y/X order, double args.
    int ThornSaveBuf::AppendVector(const char* format, const float* values)
    {
        char temporary[512];
        const double z = (double)values[2];
        const double y = (double)values[1];
        const double x = (double)values[0];
        std::sprintf(temporary, format, x, y, z);
        return AppendText(temporary);
    }

    int ThornSaveBuf::AppendVector(const char* format, const Vector* values)
    {
        return AppendVector(format, &values->x);
    }

    // FUN_06f2cec0: reads [1], [2], [0], then sprintf.
    int ThornSaveBuf::AppendColor(const char* format, const int* values)
    {
        char temporary[512];
        const int y = values[1];
        const int z = values[2];
        const int x = values[0];
        std::sprintf(temporary, format, x, y, z);
        return AppendText(temporary);
    }

    // Zero skips; any other value, NaN included, is written. The relational operators raise the
    // invalid-operation flag for a NaN as the original's FCOMP does.
    bool ShouldSaveNonzeroFloat(const float* value)
    {
        return !(*value >= 0.0f && *value <= 0.0f);
    }

    int ThornSaveBuf::AppendPromotedFloatAsInteger(const char* format, const float* value)
    {
        // Retail quirk: passes the float promoted to double to sprintf("%d"),
        // which prints the double's low dword. That word is passed explicitly
        // here to avoid variadic UB.
        const double promotedValue = (double)(*value);
        int integerWord;
        static_assert(sizeof(promotedValue) == 8 && sizeof(integerWord) == 4,
                      "Thorn writer requires an eight-byte double and four-byte int");
        std::memcpy(&integerWord, &promotedValue, sizeof(integerWord));
        return AppendInteger(format, integerWord);
    }

    int ThornSaveBuf::AppendIntegerAsDouble(unsigned int integerWord,
                                            const ThornEntitySnap* secondaryDesc)
    {
        static_assert(sizeof(secondaryDesc) == 4, "Thorn writer requires Win32 pointers");
        const unsigned int words[2] = {integerWord,
            (unsigned int)reinterpret_cast<ULONG_PTR>(secondaryDesc)};
        double payload;
        std::memcpy(&payload, words, sizeof(payload));
        char temporary[512];
        // Retail quirk: "%.6f" reads a double made of IntegerWord and the next
        // pushed argument. The va_list points at the bytes directly, since
        // passing a double by value would add an x87 load/store.
        va_list args = reinterpret_cast<va_list>(&payload);
        std::vsprintf(temporary, "%.6f", args);
        va_end(args);
        return AppendText(temporary);
    }

    int ThornSaveBuf::AppendStringValue(const char* format, const char* value)
    {
        // FUN_06f2cc90: heap scratch sized from the format and value lengths.
        if (value == nullptr)
            value = "NULL";
        const unsigned int allocationSize = (unsigned int)std::strlen(format) +
                                            (unsigned int)std::strlen(value) + 2;
        char* temporary = static_cast<char*>(::operator new(allocationSize));
        std::sprintf(temporary, format, value);
        const unsigned int pending = (unsigned int)m_Len;
        const unsigned int formattedLength = (unsigned int)std::strlen(temporary);
        unsigned int remaining = allocationSize;
        char* cursor = temporary;
        int result = 0;
        if (pending + formattedLength > (unsigned int)m_Cap)
            result = Flush();

        // Remaining is the allocation size only on the first test.
        while (remaining > (unsigned int)m_Cap)
        {
            const unsigned int chunkLength = (unsigned int)m_Cap;
            char* destination = m_Data;
            m_Len = (int)chunkLength;
            std::strncpy(destination, cursor, chunkLength);
            cursor += (unsigned int)m_Len;
            remaining = (unsigned int)std::strlen(cursor);
            result = Flush();
        }
        if (remaining != 0)
        {
            const int written = std::sprintf(m_Data + (unsigned int)m_Len, "%s", cursor);
            m_Len = (int)((unsigned int)m_Len +
                                       (unsigned int)written);
        }
        ::operator delete(temporary);
        return result;
    }

    // FUN_06f2c310: copy at most Capacity bytes, escaping \\ \r \n \b when
    // both bytes fit. Used for strings embedded in the saved Lua text.
    char* EscapeThornString(char* destination, const char* source, int capacity)
    {
        if (source == nullptr)
            return nullptr;
        // Port-only guard; the one retail caller passes a 1024-byte stack buffer.
        if (destination == nullptr || capacity <= 0)
            return nullptr;

        char* out = destination;
        int remaining = capacity;
        const char* in = source;
        while (*in != '\0' && remaining > 0)
        {
            char escape = '\0';
            if (*in == '\\')
                escape = '\\';
            else if (*in == '\r')
                escape = 'r';
            else if (*in == '\n')
                escape = 'n';
            else if (*in == '\b')
                escape = 'b';

            if (escape != '\0' && remaining > 2)
            {
                *out++ = '\\';
                *out++ = escape;
                remaining -= 2;
            }
            else
            {
                *out++ = *in;
                --remaining;
            }
            ++in;
        }
        if (remaining != 0)
            *out = '\0';
        else
            *(out - 1) = '\0';
        return destination;
    }

    // FUN_06f2cb00: fixed scratch; the first token is used as the format itself.
    int ThornSaveBuf::AppendStringFormat(const char* token, char* started)
    {
        char temporary[512];
        if (*started != '\0')
            std::sprintf(temporary, " +%s", token);
        else
            std::sprintf(temporary, token);
        *started = '\x01'; // Set after the first sprintf.
        const unsigned int pending = (unsigned int)m_Len;
        const unsigned int length = (unsigned int)std::strlen(temporary);
        int result = 0;
        if (pending + length > (unsigned int)m_Cap)
            result = Flush();
        const int written = std::sprintf(m_Data + (unsigned int)m_Len,
                                         "%s", temporary);
        m_Len = (int)((unsigned int)m_Len +
                                   (unsigned int)written);
        return result;
    }

    const char* LightTypeName(int type)
    {
        if (type == THORN_LIGHT_SPOT)
            return "L_SPOT";
        if (type == THORN_LIGHT_DIRECT)
            return "L_DIRECT";
        return "L_POINT";
    }

    const char* FogModeName(int mode)
    {
        if (mode == THORN_FOG_EXP)
            return "F_EXP";
        if (mode == THORN_FOG_EXP2)
            return "F_EXP2";
        if (mode == THORN_FOG_LINEAR)
            return "F_LINEAR";
        return "F_NONE";
    }

    // FUN_06f2c3e0: byte mask; each value is read after its key is written.
    void SaveFogProps(ThornSaveBuf* buf, const ThornFog8* props, unsigned char mask)
    {
        if ((mask & THORN_FOG_BIT_ON) != 0)
        {
            buf->AppendStringValue("%s = ", "fogon");
            buf->AppendStringValue("%s, ", props->on != 0 ? "Y" : "N");
        }
        if ((mask & THORN_FOG_BIT_TABLE) != 0)
        {
            buf->AppendStringValue("%s = ", "fogtable");
            buf->AppendStringValue("%s, ", props->table != 0 ? "Y" : "N");
        }
        if ((mask & THORN_FOG_BIT_COLOR) != 0)
        {
            buf->AppendStringValue("%s = ", "fogcolor");
            buf->AppendColor("{%d, %d, %d}, ", props->color);
        }
        if ((mask & THORN_FOG_BIT_MODE) != 0)
        {
            buf->AppendStringValue("%s = ", "fogmode");
            buf->AppendStringValue("%s, ", FogModeName(props->mode));
        }
        if ((mask & THORN_FOG_BIT_START) != 0)
        {
            buf->AppendStringValue("%s = ", "fogstart");
            buf->AppendRawFloat("%.6f, ", &props->start);
        }
        if ((mask & THORN_FOG_BIT_END) != 0)
        {
            buf->AppendStringValue("%s = ", "fogend");
            buf->AppendRawFloat("%.6f, ", &props->end);
        }
        if ((mask & THORN_FOG_BIT_DENSITY) != 0)
        {
            buf->AppendStringValue("%s = ", "fogdensity");
            buf->AppendRawFloat("%.6f, ", &props->density);
        }
    }

    // FUN_06f2c8f0: byte mask; each value is read after its key is written.
    void SaveReverbProps(ThornSaveBuf* buf, const ThornReverb4* props, unsigned char mask)
    {
        if ((mask & THORN_REVERB_BIT_ENVIRONMENT) != 0)
        {
            buf->AppendStringValue("%s = ", "env");
            int environment;
            std::memcpy(&environment, &props->environment, sizeof(environment));
            buf->AppendInteger("%d, ", environment);
        }
        if ((mask & THORN_REVERB_BIT_VOLUME) != 0)
        {
            buf->AppendStringValue("%s = ", "vol");
            buf->AppendRawFloat("%.6f, ", &props->volume);
        }
        if ((mask & THORN_REVERB_BIT_DECAY) != 0)
        {
            buf->AppendStringValue("%s = ", "decay");
            buf->AppendRawFloat("%.6f, ", &props->decay);
        }
        if ((mask & THORN_REVERB_BIT_DAMPING) != 0)
        {
            buf->AppendStringValue("%s = ", "damping");
            buf->AppendRawFloat("%.6f, ", &props->damping);
        }
    }

    const char* YnToken(int value) { return (value != 0) ? "Y" : "N"; }

    void SaveLightKey(ThornSaveBuf* buf, const char* prefix, const char* key)
    {
        buf->AppendStringValue("%s", prefix);
        buf->AppendStringValue("%s = ", key);
    }

    int SaveLightAngle(ThornSaveBuf* buf, const float* value)
    {
        const unsigned int scaleBits = 0x42652ee0;
        float scale;
        std::memcpy(&scale, &scaleBits, sizeof(scale));
        const float scaled = *value * scale;
        return buf->AppendFloat("%.6f, ", &scaled);
    }

    // FUN_06f2c560: prefix, key, value and suffix calls per selected field.
    // Both retail callers ignore the result.
    void SaveLightProps(ThornSaveBuf* buf, const char* prefix, const char* suffix,
                        const ThornLightProps* props, unsigned int mask)
    {
        if ((mask & THORN_LIGHT_BIT_ON) != 0)
        {
            SaveLightKey(buf, prefix, "on");
            buf->AppendStringValue("%s, ", YnToken(props->on));
            buf->AppendStringValue("%s", suffix);
        }
        if ((mask & THORN_LIGHT_BIT_COLOR) != 0)
        {
            SaveLightKey(buf, prefix, "color");
            buf->AppendColor("{%d, %d, %d}, ", props->color);
            buf->AppendStringValue("%s", suffix);
        }
        if ((mask & THORN_LIGHT_BIT_DIFFUSE) != 0)
        {
            SaveLightKey(buf, prefix, "diffuse");
            buf->AppendVector("{ %.6f, %.6f, %.6f }, ", props->diffuse);
            buf->AppendStringValue("%s", suffix);
        }
        if ((mask & THORN_LIGHT_BIT_SPECULAR) != 0)
        {
            SaveLightKey(buf, prefix, "specular");
            buf->AppendVector("{ %.6f, %.6f, %.6f }, ", props->specular);
            buf->AppendStringValue("%s", suffix);
        }
        if ((mask & THORN_LIGHT_BIT_AMBIENT) != 0)
        {
            SaveLightKey(buf, prefix, "ambient");
            buf->AppendVector("{ %.6f, %.6f, %.6f }, ", props->ambient);
            buf->AppendStringValue("%s", suffix);
        }
        if ((mask & THORN_LIGHT_BIT_DIRECTION) != 0)
        {
            SaveLightKey(buf, prefix, "direction");
            buf->AppendVector("{ %.6f, %.6f, %.6f }, ", &props->direction);
            buf->AppendStringValue("%s", suffix);
        }
        if ((mask & THORN_LIGHT_BIT_RANGE) != 0)
        {
            SaveLightKey(buf, prefix, "range");
            buf->AppendRawFloat("%.6f, ", &props->range);
            buf->AppendStringValue("%s", suffix);
        }
        if ((mask & THORN_LIGHT_BIT_CUTOFF) != 0)
        {
            SaveLightKey(buf, prefix, "cutoff");
            SaveLightAngle(buf, &props->cutoff);
            buf->AppendStringValue("%s", suffix);
        }
        if ((mask & THORN_LIGHT_BIT_TYPE) != 0)
        {
            SaveLightKey(buf, prefix, "type");
            buf->AppendStringValue("%s, ", LightTypeName(props->type));
            buf->AppendStringValue("%s", suffix);
        }
        if ((mask & THORN_LIGHT_BIT_THETA) != 0)
        {
            SaveLightKey(buf, prefix, "theta");
            SaveLightAngle(buf, &props->theta);
            buf->AppendStringValue("%s", suffix);
        }
        if ((mask & THORN_LIGHT_BIT_ATTEN) == 0)
            return;

        // Copied before the prefix append.
        float atten[3];
        const float* source = props->atten;
        atten[0] = source[0];
        atten[1] = source[1];
        atten[2] = source[2];
        SaveLightKey(buf, prefix, "atten");
        buf->AppendVector("{ %.10f, %.10f, %.10f }, ", atten);
        buf->AppendStringValue("%s", suffix);
    }

    int ThornSaveBuf::SaveParamCurve(IParamCurve* curve)
    {
        // FUN_06f2d120: the header is staged before the key callbacks and
        // appended with the first point; later points reuse the scratch from 0.
        const unsigned int count = curve->GetKeyCount();
        if (count == 0)
            return -1;
        char temporary[512];
        int headerLength = std::sprintf(temporary,
            ", param_curve = {CLSID = \"%s\", points = {", curve->GetClassID());
        int result = 0;
        for (unsigned int index = 0; index < count; ++index)
        {
            const int id = curve->GetKeyID((int)index);
            if (id == -1)
                continue;
            float values[4];
            if (curve->ReadKey(id, &values[0], &values[1], &values[2], &values[3]) == 0)
                continue;
            char* pointOutput = temporary + headerLength;
            const char* pointFormat = "{ %.6f, %.6f, %.6f, %.6f },";
            const double w = (double)values[3];
            const double z = (double)values[2];
            const double y = (double)values[1];
            const double x = (double)values[0];
            std::sprintf(pointOutput, pointFormat, x, y, z, w);
            const unsigned int length = (unsigned int)std::strlen(temporary);
            const bool flush = (unsigned int)m_Len + length >
                (unsigned int)m_Cap;
            const int appendResult = AppendText(temporary);
            if (flush)
                result = appendResult; // Last flush replaces earlier results.
            headerLength = 0;
        }
        std::sprintf(temporary, "}}");
        const bool flush = (unsigned int)m_Len + 2 >
            (unsigned int)m_Cap;
        const int appendResult = AppendText(temporary);
        return flush ? appendResult : result;
    }

    void SaveEventParamCurve(ThornSaveBuf* buf, const ThornEventDesc* descriptor)
    {
        if (descriptor->paramCurve == nullptr)
            return;
        buf->SaveParamCurve(descriptor->paramCurve);
        // The period is read after the curve and flush callbacks.
        buf->AppendInteger(", pcurve_period = %d", descriptor->paramCurvePeriod);
    }

    // FUN_06f2cf60: the matrix is passed in column order 0,3,6,1,4,7,2,5,8.
    int ThornSaveBuf::SaveMatrixValues(const char* format, const Matrix* orientation)
    {
        char temporary[512];
        // Read order is retail's: two doubles, then seven float stores before
        // promotion.
        const double m22 = (double)orientation->e[2][2];
        const double m12 = (double)orientation->e[1][2];
        const volatile float m02 = orientation->e[0][2];
        const volatile float m21 = orientation->e[2][1];
        const volatile float m11 = orientation->e[1][1];
        const volatile float m01 = orientation->e[0][1];
        const volatile float m20 = orientation->e[2][0];
        const volatile float m10 = orientation->e[1][0];
        const volatile float m00 = orientation->e[0][0];
        volatile double arguments[9];
        arguments[8] = m22;
        arguments[7] = m12;
        arguments[6] = (double)m02;
        arguments[5] = (double)m21;
        arguments[4] = (double)m11;
        arguments[3] = (double)m01;
        arguments[2] = (double)m20;
        arguments[1] = (double)m10;
        arguments[0] = (double)m00;
        // x86 va_list over the nine doubles.
        va_list args = reinterpret_cast<va_list>(const_cast<double*>(arguments));
        std::vsprintf(temporary, format, args);
        va_end(args);
        return AppendText(temporary);
    }

    void SaveUseScriptDuration(ThornSaveBuf* buf, const ThornEventDesc* descriptor)
    {
        if ((descriptor->flags & THORN_FLAG_USE_SCRIPT_DURATION) != 0)
            buf->AppendLiteral(", flags = USE_SCRIPT_DURATION");
    }

    void SavePathAttachFlags(ThornSaveBuf* buf, const ThornEventDesc* descriptor, bool attach)
    {
        if ((descriptor->flags & (THORN_FLAG_USE_SCRIPT_DURATION | THORN_FLAG_POSITION | THORN_FLAG_ORIENTATION | THORN_FLAG_LOOK_AT)) == 0)
            return;
        buf->AppendLiteral(", flags =");
        char started = '\0';
        if ((descriptor->flags & THORN_FLAG_USE_SCRIPT_DURATION) != 0)
            buf->AppendStringFormat(" USE_SCRIPT_DURATION", &started);
        if ((descriptor->flags & THORN_FLAG_POSITION) != 0)
            buf->AppendStringFormat(" POSITION", &started);
        if ((descriptor->flags & THORN_FLAG_ORIENTATION) != 0)
            buf->AppendStringFormat(" ORIENTATION", &started);
        if ((descriptor->flags & THORN_FLAG_LOOK_AT) != 0)
            buf->AppendStringFormat(" LOOK_AT", &started);
        if ((descriptor->flags & THORN_FLAG_ENTITY_RELATIVE) != 0)
            buf->AppendStringFormat(" ENTITY_RELATIVE", &started);
        if (attach && (descriptor->flags & THORN_FLAG_ORIENT_RELATIVE) != 0)
            buf->AppendStringFormat(" ORIENTATION_RELATIVE", &started);
        if (attach && (descriptor->flags & THORN_FLAG_PARENT_CHILD) != 0)
            buf->AppendStringFormat(" PARENT_CHILD", &started);
    }

    // Writes the record of one entity of the entities table, with the separator before it
    // when `separate` is set. Returns false, with nothing written, when the index has no
    // entity.
    bool SaveEntity(ThornSaveBuf* buf, ThornScene* scene, int index, bool separate)
    {
        ThornEntitySnap* entity = scene->EntitySnap(index);
        // Both are read before any text is written; results ignored.
        Vector pos;
        Matrix orient;
        scene->GetEntityPos(index, &pos);
        scene->GetEntityOrient(index, &orient);
        if (entity == nullptr)
            return false;
        const int registeredType = entity->type; // Read before any text is written.
        if (!separate)
            buf->AppendLiteral("\r\n\t{\r\n");
        else
            buf->AppendLiteral(",\r\n\r\n\t{\r\n");

        const char* name = entity->name;
        // entity_name is written raw; only template_name is escaped.
        buf->AppendStringValue("\t\tentity_name = \"%s\",\r\n", name);
        buf->AppendStringValue("\t\ttype = %s,\r\n", EntityTypeName(registeredType));
        // The template is read after the name/type writes.
        char templateScratch[1024];
        const char* templateName = "";
        const char* templateSource = entity->templateName;
        if (templateSource != nullptr)
            templateName = EscapeThornString(templateScratch, templateSource,
                                             sizeof(templateScratch));
        buf->AppendStringValue("\t\ttemplate_name = \"%s\",\r\n", templateName);
        buf->AppendInteger("\t\tlt_grp = %d,", entity->ltGrp);
        buf->AppendInteger(" srt_grp = %d,", (signed char)entity->srtGrp);
        buf->AppendInteger(" usr_flg = %d", entity->usrFlg);

        if (entity->flags != 0)
        {
            char flagStarted = '\0';
            unsigned int knownFlags = THORN_ENTITY_FLAG_REFERENCE | THORN_ENTITY_FLAG_HIDDEN;
            buf->AppendLiteral(",\r\n\t\tflags =");
            if ((entity->flags & THORN_ENTITY_FLAG_REFERENCE) != 0)
                buf->AppendStringFormat(" REFERENCE", &flagStarted);
            if ((entity->flags & THORN_ENTITY_FLAG_HIDDEN) != 0)
                buf->AppendStringFormat(" HIDDEN", &flagStarted);
            const int type = entity->type;
            if (type == THORN_ENTITY_COMPOUND || type == THORN_ENTITY_DEFORMABLE || type == THORN_ENTITY_PSYS)
            {
                knownFlags = THORN_ENTITY_FLAG_REFERENCE | THORN_ENTITY_FLAG_HIDDEN | THORN_ENTITY_FLAG_LIT_AMBIENT | THORN_ENTITY_FLAG_LIT_DYNAMIC;
                if ((entity->flags & THORN_ENTITY_FLAG_LIT_DYNAMIC) != 0)
                    buf->AppendStringFormat(" LIT_DYNAMIC", &flagStarted);
                if ((entity->flags & THORN_ENTITY_FLAG_LIT_AMBIENT) != 0)
                    buf->AppendStringFormat(" LIT_AMBIENT", &flagStarted);
            }
            else if (type == THORN_ENTITY_SOUND)
            {
                knownFlags = THORN_ENTITY_FLAG_REFERENCE | THORN_ENTITY_FLAG_HIDDEN | THORN_ENTITY_FLAG_SOUND_SPATIAL | THORN_ENTITY_FLAG_SOUND_STREAM | THORN_ENTITY_FLAG_SOUND_LOOP;
                if ((entity->flags & THORN_ENTITY_FLAG_SOUND_SPATIAL) != 0)
                    buf->AppendStringFormat(" SPATIAL", &flagStarted);
                if ((entity->flags & THORN_ENTITY_FLAG_SOUND_LOOP) != 0)
                    buf->AppendStringFormat(" LOOP", &flagStarted);
                if ((entity->flags & THORN_ENTITY_FLAG_SOUND_STREAM) != 0)
                    buf->AppendStringFormat(" STREAM", &flagStarted);
            }
            else if (type == THORN_ENTITY_SCENE)
            {
                knownFlags = THORN_ENTITY_FLAG_REFERENCE | THORN_ENTITY_FLAG_HIDDEN | THORN_ENTITY_FLAG_FOG_PROPS_REMOVED;
                if ((entity->flags & THORN_ENTITY_FLAG_FOG_PROPS_REMOVED) != 0)
                    buf->AppendStringFormat(" FOG_PROPS_REMOVED", &flagStarted);
            }
            const unsigned int unknownFlags = (unsigned int)entity->flags & ~knownFlags;
            if (unknownFlags != 0)
            {
                g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s",
                      "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\THORN\\LuaScriptParser.cpp",
                      0xa91, "Unknown flag value detected on entity\n");
                if (flagStarted)
                    buf->AppendInteger("+", 0);
                buf->AppendInteger(" %d", (int)(
                    (unsigned int)entity->flags & ~knownFlags));
            }
        }

        if (SpatialInSave(entity->type))
        {
            buf->AppendLiteral(",\r\n\t\tspatialprops =\r\n\t\t{\r\n");
            buf->AppendVector("\t\t\tpos = { %.6f, %.6f, %.6f },\r\n", &pos);
            buf->SaveMatrixValues("\t\t\torient = { { %.6f, %.6f, %.6f },{ %.6f, %.6f, %.6f },"
                             "{ %.6f, %.6f, %.6f } }\r\n", &orient);
            buf->AppendLiteral("\t\t}");
        }

        if (entity->type == THORN_ENTITY_CAMERA)
        {
            buf->AppendLiteral(",\r\n\t\tcameraprops =\r\n\t\t{\r\n");
            buf->AppendRawFloat("\t\t\tfovh = %.6f,\r\n", &entity->camera.fovh);
            buf->AppendRawFloat("\t\t\thvaspect = %.6f,\r\n", &entity->camera.aspect);
            buf->AppendRawFloat("\t\t\tnearplane = %.6f,\r\n", &entity->camera.nearPlane);
            buf->AppendRawFloat("\t\t\tfarplane = %.6f\r\n", &entity->camera.farPlane);
            buf->AppendLiteral("\t\t}");
        }
        else if (entity->type == THORN_ENTITY_DEFORMABLE)
        {
            buf->AppendLiteral(",\r\n\t\tcompoundprops =\r\n\t\t{\r\n");
            buf->AppendRawFloat("\t\t\tfloor_height = %.6f\r\n", &entity->floorHeight);
            buf->AppendLiteral("\t\t}");
        }
        else if (entity->type == THORN_ENTITY_LIGHT)
        {
            buf->AppendLiteral(",\r\n\t\tlightprops =\r\n\t\t{\r\n");
            SaveLightProps(buf, "\t\t\t", "\r\n", &entity->light, 0xffffffff);
            buf->AppendLiteral("\t\t}");
        }
        else if (entity->type == THORN_ENTITY_SOUND)
        {
            // Key and value in one FUN_06f2cbb0 call each.
            buf->AppendLiteral(",\r\n\t\taudioprops =\r\n\t\t{\r\n");
            buf->AppendNamedFloat("\t\t\t%s = %.6f,\r\n", "attenuation", &entity->audio[0]);
            buf->AppendNamedFloat("\t\t\t%s = %.6f,\r\n", "pan", &entity->audio[1]);
            buf->AppendNamedFloat("\t\t\t%s = %.6f,\r\n", "dmin", &entity->audio[2]);
            buf->AppendNamedFloat("\t\t\t%s = %.6f,\r\n", "dmax", &entity->audio[3]);
            buf->AppendVariadic("\t\t\t%s = %u,\r\n", "ain", BitCast<unsigned int>(entity->audio[4]));
            buf->AppendVariadic("\t\t\t%s = %u,\r\n", "aout", BitCast<unsigned int>(entity->audio[5]));
            buf->AppendNamedFloat("\t\t\t%s = %.6f,\r\n", "atout", &entity->audio[6]);
            buf->AppendNamedFloat("\t\t\t%s = %.6f,\r\n", "rmix", &entity->audio[7]);
            buf->AppendLiteral("\t\t}");
        }
        else if (entity->type == THORN_ENTITY_SCENE || entity->type == THORN_ENTITY_SUB_SCENE)
        {
            buf->AppendStringValue(",\r\n\t\tup = %s", g_AxisNames[entity->sceneBlob[5]]);
            buf->AppendStringValue(",\r\n\t\tfront = %s", g_AxisNames[entity->sceneBlob[6]]);
            buf->AppendColor(",\r\n\t\tambient = {%d,%d,%d}",
                               reinterpret_cast<const int*>(entity->sceneBlob));
        }
        else if (entity->type == THORN_ENTITY_MOTION_PATH)
        {
            buf->AppendLiteral(",\r\n\t\tpathprops =\r\n\t\t{\r\n");
            buf->AppendStringValue("\r\n\t\t\tpath_type = \"%s\"", entity->motionPath.pathType);
            IPersistString* persist = entity->motionPath.motionPath;
            if (persist != nullptr)
            {
                const unsigned long size = persist->EstimateSize();
                if (size != 0)
                {
                    char* data = new char[size + 1];
                    // The path object is reread after the size call and allocation.
                    entity->motionPath.motionPath->Save(data, size);
                    buf->AppendStringValue(",\r\n\t\t\tpath_data = \"%s\"\r\n", data);
                    delete[] data;
                }
            }
            buf->AppendLiteral("\t\t}");
        }
        else if (entity->type == THORN_ENTITY_PSYS)
        {
            buf->AppendLiteral(",\r\n\t\tpsysprops =\r\n\t\t{\r\n");
            buf->AppendRawFloat("\t\t\tsparam = %.6f\r\n", &entity->psysSparam);
            buf->AppendLiteral("\t\t}");
        }

        const unsigned long propCount = scene->UserPropCount(index);
        if (propCount > 0)
        {
            buf->AppendLiteral(",\r\n\t\tuserprops =\r\n\t\t{\r\n");
            for (unsigned long prop = 0; prop < propCount; ++prop)
            {
                char* value = nullptr;
                const char* key = scene->UserPropKey(index, (int)prop);
                if (key == nullptr)
                    continue;
                if (scene->UserProp(reinterpret_cast<void*>((INT_PTR)index), key, &value) != GR_OK)
                    continue;
                buf->AppendStringValue("\t\t\t%s = ", key);
                buf->AppendStringValue("\"%s\",\r\n", value);
            }
            buf->AppendLiteral("\t\t}");
        }

        buf->AppendLiteral("\r\n\t}");
        return true;
    }

    // The cameraprops block of a START_CAMERA_PROP_ANIM event and the fields after it.
    void SaveCameraPropAnim(ThornSaveBuf* buf, const ThornEventDesc* descriptor)
    {
        const ThornCameraEventDesc* packet = reinterpret_cast<const ThornCameraEventDesc*>(descriptor);
        static const char* const cameraKeys[] = {"fovh", "aspect", "near", "far"};
        static const int cameraBits[] = {
            THORN_CAM_BIT_FOVH, THORN_CAM_BIT_ASPECT, THORN_CAM_BIT_NEAR, THORN_CAM_BIT_FAR};
        buf->AppendLiteral(", cameraprops = {");
        bool wroteCameraField = false;
        for (int camera = 0; camera < 4; ++camera)
        {
            if ((packet->mask & cameraBits[camera]) == 0)
                continue;
            if (wroteCameraField)
                buf->AppendLiteral(", ");
            buf->AppendStringValue("%s = ", cameraKeys[camera]);
            buf->AppendRawFloat("%.6f", &packet->target[camera]);
            wroteCameraField = true;
        }
        buf->AppendLiteral("}");
        SaveUseScriptDuration(buf, descriptor);
        if (descriptor->eventFlags != 0)
            buf->AppendInteger(", event_flags = %d", descriptor->eventFlags);
        SaveEventParamCurve(buf, descriptor);
    }

    // The target and spatialprops block of a START_SPATIAL_PROP_ANIM event and the fields
    // after it.
    void SaveSpatialPropAnim(ThornSaveBuf* buf, const ThornEventDesc* descriptor)
    {
        const ThornSpatialEventDesc* packet = reinterpret_cast<const ThornSpatialEventDesc*>(descriptor);
        if (packet->targetPart != nullptr)
            buf->AppendStringValue(", target_part = \"%s\"", packet->targetPart);
        buf->AppendLiteral(packet->targetType == THORN_TARGET_HARDPOINT ? ", target_type = HARDPOINT"
            : packet->targetType == THORN_TARGET_PART ? ", target_type = PART" : ", target_type = ROOT");
        buf->AppendLiteral(", spatialprops = {");
        // Retail quirk: only the position branch sets the comma flag, so
        // orient followed by axisrot without pos gets no separating comma.
        const bool wrotePosition = (packet->mask & THORN_SPATIAL_BIT_POS) != 0;
        if (wrotePosition)
        {
            // Copied before the key is written.
            Vector position;
            std::memcpy(&position, &packet->position, sizeof(position));
            buf->AppendStringValue("%s = ", "pos");
            buf->AppendVector("{ %.6f, %.6f, %.6f }", &position);
        }
        if ((packet->mask & THORN_SPATIAL_BIT_ORIENT) != 0)
        {
            if (wrotePosition)
                buf->AppendLiteral(", ");
            if ((descriptor->flags & THORN_FLAG_QUAT_ORIENT) != 0)
            {
                // Retail quirk: converts to a matrix (math +0x54) and prints
                // its first four values (column order) as q_orient.
                CI3DMathEngine* const math = MathEngineCached(g_SpatialWriterMathEngine);
                Quaternion quat;
                // Raw W/X/Y/Z, read after the lazy acquire.
                std::memcpy(&quat, &packet->quaternion, sizeof(quat));
                Matrix orientation;
                math->QuaternionToMatrix(orientation, quat);
                Matrix printedOrientation;
                std::memcpy(&printedOrientation, orientation.e, sizeof(printedOrientation));
                buf->SaveMatrixValues("q_orient = { %.6f, %.6f, %.6f, %.6f }", &printedOrientation);
            }
            else
            {
                Matrix printedOrientation;
                std::memcpy(&printedOrientation, &packet->orient, sizeof(printedOrientation));
                buf->SaveMatrixValues("orient = { { %.6f, %.6f, %.6f },{ %.6f, %.6f, %.6f },"
                                 "{ %.6f, %.6f, %.6f } }", &printedOrientation);
            }
        }
        if ((packet->mask & THORN_SPATIAL_BIT_AXIS_ROT) != 0)
        {
            if (wrotePosition)
                buf->AppendLiteral(", ");
            buf->AppendStringValue("%s = ", "axisrot");
            buf->AppendRawFloat("{%.6f, ", &packet->axisRotAngle);
            buf->AppendStringValue("%s}", g_AxisNames[packet->axisRotAxis]);
        }
        buf->AppendLiteral("}");
        SaveUseScriptDuration(buf, descriptor);
        if (descriptor->eventFlags != 0)
            buf->AppendInteger(", event_flags = %d", descriptor->eventFlags);
        SaveEventParamCurve(buf, descriptor);
    }

    // The fields of a START_MOTION event; `primary` is the event's primary entity.
    void SaveMotion(ThornSaveBuf* buf, const ThornEventDesc* descriptor,
                    const ThornEntitySnap* primary)
    {
        const ThornMotionEventDesc* packet = reinterpret_cast<const ThornMotionEventDesc*>(descriptor);
        if (packet->animation != nullptr)
            buf->AppendStringValue(", {animation = \"%s\"", packet->animation);
        if (packet->lockedBone != nullptr)
            buf->AppendStringValue(", locked_bone = \"%s\"", packet->lockedBone);
        buf->AppendSignedMilliseconds(", duration = %.3f", &descriptor->durationMs);
        if (ShouldSaveNonzeroFloat(&packet->startTime))
            buf->AppendRawFloat(", start_time = %.3f", &packet->startTime);
        if (ShouldSaveNonzeroFloat(&packet->transTime))
            buf->AppendRawFloat(", trans_time = %.3f", &packet->transTime);
        if (ShouldSaveNonzeroFloat(&packet->timeScale))
            buf->AppendRawFloat(", time_scale = %.6f", &packet->timeScale);
        if (ShouldSaveNonzeroFloat(&packet->weight))
            buf->AppendRawFloat(", weight = %.6f", &packet->weight);
        // Tests the primary entity's type (read earlier), after weight.
        if (primary->type == THORN_ENTITY_DEFORMABLE)
            buf->AppendRawFloat(", heading = %.6f", &packet->heading);
        else if (ShouldSaveNonzeroFloat(&packet->transScale))
            buf->AppendRawFloat(", trans_scale = %.6f", &packet->transScale);
        SaveUseScriptDuration(buf, descriptor);
    }

    // The audioprops block of a START_AUDIO_PROP_ANIM event and the fields after it;
    // `secondary` is the event's secondary entity or null.
    void SaveAudioPropAnim(ThornSaveBuf* buf, const ThornEventDesc* descriptor,
                           const ThornEntitySnap* secondary)
    {
        const ThornAudioPropEventDesc* packet = reinterpret_cast<const ThornAudioPropEventDesc*>(descriptor);
        static const char* const audioKeys[] = {
            "attenuation", "pan", "dmin", "dmax", "ain", "aout", "atout", "rmix"};
        static const int audioBits[] = {0x1, 0x2, 0x4, 0x8, 0x10, 0x20, 0x40, 0x80};
        buf->AppendLiteral(", audioprops = {");
        bool wroteAudioField = false;
        for (int audio = 0; audio < 8; ++audio)
        {
            if ((packet->mask & audioBits[audio]) == 0)
                continue;
            if (wroteAudioField)
                buf->AppendLiteral(", ");
            buf->AppendStringValue("%s = ", audioKeys[audio]);
            if (audio == 4 || audio == 5)
            {
                const ThornEntitySnap* secondaryDesc = secondary != nullptr
                    ? secondary : nullptr;
                buf->AppendIntegerAsDouble((unsigned int)(audio == 4 ? packet->target.ain : packet->target.aout),
                                             secondaryDesc);
            }
            else
            {
                const float* fields[8] = {&packet->target.attenuation, &packet->target.pan,
                    &packet->target.dmin, &packet->target.dmax, nullptr, nullptr,
                    &packet->target.atout, &packet->target.rmix};
                buf->AppendRawFloat("%.6f", fields[audio]);
            }
            wroteAudioField = true;
        }
        buf->AppendLiteral("}");
        SaveUseScriptDuration(buf, descriptor);
        SaveEventParamCurve(buf, descriptor);
    }

    // Writes the record of the event at `index` of the master list in the events table.
    void SaveEvent(ThornSaveBuf* buf, ThornScene* scene, unsigned int index,
                   IThornComContext* comContext)
    {
        // One descriptor read serves all the writes below.
        ThornEventDesc* descriptor = static_cast<ThornEventDesc*>(
            scene->EventDescByIndex((int)index));
        ThornEntitySnap* primary = scene->EntitySnap(descriptor->primaryIndex);
        ThornEntitySnap* secondary = descriptor->secondaryIndex >= 0
            ? scene->EntitySnap(descriptor->secondaryIndex) : nullptr;
        // The type name is looked up before any output.
        const char* eventName = EventTypeName(descriptor->type);
        buf->AppendStringValue("%s\r\n\t", index == 0 ? "" : ",");
        buf->AppendUnsignedMilliseconds("{%.3f",
                                          (unsigned int)descriptor->startMs);
        buf->AppendStringValue(", %s", eventName);
        buf->AppendStringValue(", {\"%s\"", primary->name);
        if (secondary != nullptr)
            buf->AppendStringValue(", \"%s\"}", secondary->name);
        else
            buf->AppendLiteral("}");

        const int evType = descriptor->type;
        if (evType == THORN_TYPE_SET_CAMERA || evType < THORN_EVENT_TYPE_MIN ||
            evType > THORN_EVENT_TYPE_MAX)
        {
            buf->AppendLiteral("}");
            return;
        }
        if (evType == THORN_TYPE_USER_EVENT)
        {
            buf->AppendLiteral(",  {");
            buf->AppendSignedMilliseconds("duration = %.3f", &descriptor->durationMs);
        }
        else if (evType != THORN_TYPE_START_MOTION)
            buf->AppendSignedMilliseconds(", {duration = %.3f", &descriptor->durationMs);

        if (evType == THORN_TYPE_USER_EVENT)
        {
            if (descriptor->eventFlags != 0)
                buf->AppendInteger(", event_flags = %d", descriptor->eventFlags);
            // Size+1 allocation; the getter receives Size. Freed on every path.
            if (comContext != nullptr)
            {
                ThornUserEventDesc* userDescriptor = reinterpret_cast<ThornUserEventDesc*>(descriptor);
                const unsigned int size = comContext->GetUserEventStringLength(userDescriptor);
                if (size != 0)
                {
                    char* buffer = static_cast<char*>(::operator new(size + 1));
                    const Genresult hr = comContext->GetUserEventString(userDescriptor, buffer, size);
                    if (hr == GR_OK)
                        buf->AppendStringValue(", user_event_string = \"%s\"", buffer);
                    ::operator delete(buffer);
                }
            }
        }
        else if (evType == THORN_TYPE_START_SOUND)
        {
            const ThornSoundEventDesc* packet = reinterpret_cast<const ThornSoundEventDesc*>(descriptor);
            if (packet->soundStartTime != 0)
                buf->AppendInteger(", start_time = %d", packet->soundStartTime);
            if ((descriptor->flags & (THORN_FLAG_USE_SCRIPT_DURATION | THORN_FLAG_POSITION | THORN_FLAG_ORIENTATION | THORN_FLAG_LOOK_AT)) != 0)
            {
                buf->AppendLiteral(", flags =");
                char started = '\0';
                if ((descriptor->flags & THORN_FLAG_USE_SCRIPT_DURATION) != 0)
                    buf->AppendStringFormat(" USE_SCRIPT_DURATION", &started);
                if ((descriptor->flags & THORN_FLAG_SOUND_SPATIAL) != 0)
                    buf->AppendStringFormat(" SPATIAL", &started);
                if ((descriptor->flags & THORN_FLAG_SOUND_LOOP) != 0)
                    buf->AppendStringFormat(" LOOP", &started);
                if ((descriptor->flags & THORN_FLAG_SOUND_STREAM) != 0)
                    buf->AppendStringFormat(" STREAM", &started);
            }
        }
        else if (evType == THORN_TYPE_LIGHT_PROP_ANIM)
        {
            const ThornLightEventDesc* packet = reinterpret_cast<const ThornLightEventDesc*>(descriptor);
            buf->AppendLiteral(", lightprops = {");
            SaveLightProps(buf, "", "", &packet->target,
                           (unsigned int)packet->mask);
            buf->AppendLiteral("}");
            SaveUseScriptDuration(buf, descriptor);
            SaveEventParamCurve(buf, descriptor);
        }
        else if (evType == THORN_TYPE_CAMERA_PROP_ANIM)
        {
            SaveCameraPropAnim(buf, descriptor);
        }
        else if (evType == THORN_TYPE_PATH_ANIM)
        {
            const ThornPathEventDesc* packet = static_cast<const ThornPathEventDesc*>(
                static_cast<const void*>(descriptor));
            buf->AppendRawFloat(", start_percent = %.6f", &packet->startPercent);
            buf->AppendRawFloat(", stop_percent = %.6f", &packet->stopPercent);
            buf->AppendVector(", offset = { %.6f, %.6f, %.6f }", &packet->offset);
            buf->AppendStringValue(", up = %s", g_AxisNames[packet->lookAtUpAxis]);
            buf->AppendStringValue(", front = %s", g_AxisNames[packet->lookAtFrontAxis]);
            SavePathAttachFlags(buf, descriptor, false);
            if (descriptor->eventFlags != 0)
                buf->AppendInteger(", event_flags = %d", descriptor->eventFlags);
            SaveEventParamCurve(buf, descriptor);
        }
        else if (evType == THORN_TYPE_SPATIAL_PROP_ANIM)
        {
            SaveSpatialPropAnim(buf, descriptor);
        }
        else if (evType == THORN_TYPE_ATTACH_ENTITY)
        {
            const ThornAttachEventDesc* packet = reinterpret_cast<const ThornAttachEventDesc*>(descriptor);
            buf->AppendVector(", offset = { %.6f, %.6f, %.6f }", &packet->offset);
            buf->AppendStringValue(", up = %s", g_AxisNames[packet->upAxis]);
            buf->AppendStringValue(", front = %s", g_AxisNames[packet->frontAxis]);
            if (packet->targetPart != nullptr)
                buf->AppendStringValue(", target_part = \"%s\"", packet->targetPart);
            buf->AppendLiteral(packet->targetType == THORN_TARGET_HARDPOINT ? ", target_type = HARDPOINT"
                : packet->targetType == THORN_TARGET_PART ? ", target_type = PART" : ", target_type = ROOT");
            SavePathAttachFlags(buf, descriptor, true);
        }
        else if (evType == THORN_TYPE_CONNECT_HARDPOINTS)
        {
            const ThornConnectEventDesc* packet = reinterpret_cast<const ThornConnectEventDesc*>(descriptor);
            buf->AppendStringValue(", hardpoint = \"%s\"", packet->hardpoint);
            buf->AppendStringValue(", parent_hardpoint = \"%s\"", packet->parentHardpoint);
            SaveUseScriptDuration(buf, descriptor);
        }
        else if (evType == THORN_TYPE_START_MOTION)
        {
            SaveMotion(buf, descriptor, primary);
        }
        else if (evType == THORN_TYPE_START_IK)
        {
            const ThornStartIkDesc* packet = reinterpret_cast<const ThornStartIkDesc*>(descriptor);
            buf->AppendStringValue(", end_effector = \"%s\"", packet->endEffector);
            buf->AppendInteger(", count_to_root = %d", packet->countToRoot);
            if (packet->targetPart != nullptr)
                buf->AppendStringValue(", target_part = \"%s\"", packet->targetPart);
            buf->AppendLiteral(packet->targetType == THORN_TARGET_HARDPOINT ? ", target_type = HARDPOINT"
                : packet->targetType == THORN_TARGET_PART ? ", target_type = PART" : ", target_type = ROOT");
            buf->AppendRawFloat(", damping = %.6f", &packet->damping);
            buf->AppendStringValue(", up = %s", g_AxisNames[packet->lookAtUpAxis]);
            buf->AppendStringValue(", front = %s", g_AxisNames[packet->lookAtFrontAxis]);
            buf->AppendInteger(", point_at = %d", (int)packet->pointAt);
            buf->AppendInteger(", move_to = %d", (int)packet->moveTo);
            buf->AppendRawFloat(", transition_duration = %.3f", &packet->transitionDuration);
            SaveUseScriptDuration(buf, descriptor);
        }
        else if (evType == THORN_TYPE_START_SUB_SCENE)
        {
            const ThornSubSceneEventDesc* packet = reinterpret_cast<const ThornSubSceneEventDesc*>(descriptor);
            if (ShouldSaveNonzeroFloat(&packet->startTime))
                buf->AppendPromotedFloatAsInteger(", start_time = %d", &packet->startTime);
            // Flags are reread around the prefix append.
            if ((descriptor->flags & THORN_FLAG_USE_SCRIPT_DURATION) != 0)
            {
                buf->AppendLiteral(", flags =");
                char started = '\0';
                if ((descriptor->flags & THORN_FLAG_USE_SCRIPT_DURATION) != 0)
                    buf->AppendStringFormat(" USE_SCRIPT_DURATION", &started);
            }
        }
        else if (evType == THORN_TYPE_PSYS_PROP_ANIM)
        {
            const ThornPsysPropEventDesc* packet = reinterpret_cast<const ThornPsysPropEventDesc*>(descriptor);
            if (descriptor->eventFlags != 0)
                buf->AppendInteger(", event_flags = %d", descriptor->eventFlags);
            buf->AppendLiteral(", psysprops = {");
            if ((packet->mask & THORN_PSYS_BIT_SPARAM) != 0)
            {
                buf->AppendStringValue("%s = ", "sparam");
                buf->AppendRawFloat("%.6f", &packet->sparam);
            }
            buf->AppendLiteral("}");
            SaveEventParamCurve(buf, descriptor);
        }
        else if (evType == THORN_TYPE_AUDIO_PROP_ANIM)
        {
            SaveAudioPropAnim(buf, descriptor, secondary);
        }
        else if (evType == THORN_TYPE_FOG_PROP_ANIM)
        {
            const ThornFogEventDesc* packet = reinterpret_cast<const ThornFogEventDesc*>(descriptor);
            if (descriptor->eventFlags != 0)
                buf->AppendInteger(", event_flags = %d", descriptor->eventFlags);
            buf->AppendLiteral(", fogprops = {");
            SaveFogProps(buf, &packet->target, (unsigned char)packet->mask);
            buf->AppendLiteral("}");
            SaveEventParamCurve(buf, descriptor);
        }
        else if (evType == THORN_TYPE_REVERB_PROP_ANIM)
        {
            const ThornReverbEventDesc* packet = reinterpret_cast<const ThornReverbEventDesc*>(descriptor);
            if (descriptor->eventFlags != 0)
                buf->AppendInteger(", event_flags = %d", descriptor->eventFlags);
            buf->AppendLiteral(", reverbprops = {");
            SaveReverbProps(buf, &packet->target, (unsigned char)packet->mask);
            buf->AppendLiteral("}");
            SaveEventParamCurve(buf, descriptor);
        }
        else if (evType == THORN_TYPE_FLOOR_HEIGHT_ANIM)
        {
            const ThornFloorEventDesc* packet = reinterpret_cast<const ThornFloorEventDesc*>(descriptor);
            if (packet->targetPart != nullptr)
                buf->AppendStringValue(", target_part = \"%s\"", packet->targetPart);
            buf->AppendLiteral(packet->targetType == THORN_TARGET_HARDPOINT ? ", target_type = HARDPOINT"
                : packet->targetType == THORN_TARGET_PART ? ", target_type = PART" : ", target_type = ROOT");
            buf->AppendRawFloat(", floor_height = %.6f", &packet->floorHeight);
            SaveUseScriptDuration(buf, descriptor);
            if (descriptor->eventFlags != 0)
                buf->AppendInteger(", event_flags = %d", descriptor->eventFlags);
            SaveEventParamCurve(buf, descriptor);
        }
        else if (evType == THORN_TYPE_SUBTITLE)
        {
            const ThornSubtitleEventDesc* packet = reinterpret_cast<const ThornSubtitleEventDesc*>(descriptor);
            if (packet->strid != 0)
                buf->AppendUnsigned(", strid = %u", packet->strid);
        }
        // Shared tail of these eight branches.
        if (evType == THORN_TYPE_START_MOTION || evType == THORN_TYPE_START_SOUND ||
            evType == THORN_TYPE_START_IK || evType == THORN_TYPE_ATTACH_ENTITY ||
            evType == THORN_TYPE_CONNECT_HARDPOINTS || evType == THORN_TYPE_START_SUB_SCENE ||
            evType == THORN_TYPE_SUBTITLE || evType == THORN_TYPE_START_PSYS)
        {
            if (descriptor->eventFlags != 0)
                buf->AppendInteger(", event_flags = %d", descriptor->eventFlags);
        }

        // Two separate appends, as in retail.
        buf->AppendLiteral("}");
        buf->AppendLiteral("}");
    }
} // namespace

Genresult ThornScene::SaveToFileSystem(IFileSystem* fileSystem, IThornComContext* comContext,
                                       unsigned int savedDurationMs)
{
    if (fileSystem == nullptr)
        return GR_GENERIC;

    ThornSaveBuf buf(fileSystem);

    buf.AppendUnsignedMilliseconds("duration = %.3f;\r\n\r\n",
                                      savedDurationMs);
    buf.AppendLiteral("entities =\r\n{\r\n");

    bool wroteEntity = false;
    for (unsigned int ordinal = 0; ordinal < LiveEntityCount(); ++ordinal)
    {
        const int index = (int)reinterpret_cast<INT_PTR>(
            EntityHandle((int)ordinal));
        if (index == -1)
            continue;
        if (SaveEntity(&buf, this, index, wroteEntity))
            wroteEntity = true;
    }

    buf.AppendLiteral("\r\n};\r\n");
    buf.AppendLiteral("\r\nevents =\r\n{");

    for (unsigned int index = 0; index < (unsigned int)m_MasterCount; ++index)
    {
        SaveEvent(&buf, this, index, comContext);
    }

    buf.AppendLiteral("\r\n};\r\n");

    // The final flush status is discarded.
    buf.Flush();
    return GR_OK;
}
