// Saving of a Thorn scene: ThornScene::SaveToFileSystem writes the script as a .thn file tree,
// with the serializer buffer helpers and the entity and event type name tables it uses.
//
// The scene class is declared in ThornScene.h and implemented in ThornScene.cpp.
//
// Retail: Thorn.dll, Src\THORN\LuaScriptParser.cpp.

#include "ThornScene.h"
#include "readfile.h"
#include "ThornControlCalls.h"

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
#include "bit_cast.h"

namespace
{
    CI3DMathEngine* g_SpatialWriterMathEngine = nullptr; // DAT_06f61df0: retained, no Release.
}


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
        ThornSaveFileSystemOwner fileSystemOwner;
        char* data;
        int len;
        int cap;
        int storageCapacity;

        explicit ThornSaveBuf(IFileSystem* inFileSystem, int capacity = 512)
            : fileSystemOwner(inFileSystem), data(nullptr), len(0), cap(capacity),
              storageCapacity(capacity + 1)
        {
            // AddRef before the allocation.
            if (fileSystemOwner.m_FileSystem != nullptr)
                fileSystemOwner.m_FileSystem->AddRef();
            data = new (std::nothrow) char[storageCapacity];
        }

        ~ThornSaveBuf() noexcept(false)
        {
            // FUN_06f2ca00: no flush.
            delete[] data;
            fileSystemOwner.Release();
        }

        ThornSaveBuf(const ThornSaveBuf&) = delete;
        ThornSaveBuf& operator=(const ThornSaveBuf&) = delete;
    };

    int SaveBufFlush(ThornSaveBuf* buf)
    {
        // FUN_06f2ca80: one write, return value ignored; a short write still
        // discards the whole buffer and is not retried.
        if (buf->len == 0)
            return 0;
        unsigned long written = 0;
        buf->fileSystemOwner.m_FileSystem->Write(0, buf->data, (unsigned long)buf->len,
                               &written, nullptr);
        const int result = written == (unsigned long)buf->len ? 0 : -1;
        buf->len = 0;
        return result;
    }

    int SaveBufSetCapacity(ThornSaveBuf* buf, int capacity)
    {
        const int result = SaveBufFlush(buf);
        if (result != 0)
            return result;
        delete[] buf->data;
        buf->data = nullptr;
        buf->cap = capacity;
        buf->storageCapacity = capacity;
        buf->data = new (std::nothrow) char[(unsigned int)capacity];
        return 0;
    }

    int SaveBufAppendText(ThornSaveBuf* buf, const char* text)
    {
        // FUN_06f2cda0: strlen before the optional flush.
        const unsigned int length = (unsigned int)std::strlen(text);
        int result = 0;
        if ((unsigned int)buf->len + length > (unsigned int)buf->cap)
            result = SaveBufFlush(buf);

        // Copies through the NUL even when the flush failed; as in retail,
        // text longer than Cap overruns the buffer.
        char* destination = buf->data + (unsigned int)buf->len;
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
        buf->len = (int)((unsigned int)buf->len + length);
        return result;
    }

    // FUN_06f2cbb0: bounded format; on overflow flush and retry, then grow.
    int SaveBufAppendVariadic(ThornSaveBuf* buf, const char* format, ...)
    {
        va_list args;
        va_list attempt;
        va_start(args, format);
        va_copy(attempt, args);
        int written = _vsnprintf(buf->data + (unsigned int)buf->len,
            (unsigned int)buf->cap - (unsigned int)buf->len,
            format, attempt);
        va_end(attempt);
        if (written < 0)
        {
            const int result = SaveBufFlush(buf);
            if (result != 0)
            {
                va_end(args);
                return result;
            }
            va_copy(attempt, args);
            written = _vsnprintf(buf->data + (unsigned int)buf->len,
                (unsigned int)buf->cap - (unsigned int)buf->len,
                format, attempt);
            va_end(attempt);
            while (written < 0)
            {
                // Resize result ignored; no retry bound, as in retail.
                SaveBufSetCapacity(buf, (int)((unsigned int)buf->cap * 2));
                va_copy(attempt, args);
                written = _vsnprintf(buf->data + (unsigned int)buf->len,
                    (unsigned int)buf->cap - (unsigned int)buf->len,
                    format, attempt);
                va_end(attempt);
            }
        }
        va_end(args);
        buf->len = (int)((unsigned int)buf->len +
                                   (unsigned int)written);
        return 0;
    }

    // Each float is promoted to double once.
    int SaveBufAppendNamedFloat(ThornSaveBuf* buf, const char* format,
                                const char* key, const float* value)
    {
        const double promoted = (double)(*value);
        return SaveBufAppendVariadic(buf, format, key, promoted);
    }

    // FUN_06f2ce00 / FUN_06f2ce80: one integer argument, fixed scratch buffer.
    int SaveBufAppendInteger(ThornSaveBuf* buf, const char* format, int value)
    {
        char temporary[512];
        std::sprintf(temporary, format, value);
        return SaveBufAppendText(buf, temporary);
    }

    int SaveBufAppendUnsigned(ThornSaveBuf* buf, const char* format, unsigned int value)
    {
        char temporary[512];
        std::sprintf(temporary, format, value);
        return SaveBufAppendText(buf, temporary);
    }

    int SaveBufAppendLiteral(ThornSaveBuf* buf, const char* text)
    {
        char temporary[512];
        std::sprintf(temporary, "%s", text);
        return SaveBufAppendText(buf, temporary);
    }

    // FUN_06f2ce40: the float is loaded only here.
    int SaveBufAppendFloat(ThornSaveBuf* buf, const char* format, const float* value)
    {
        char temporary[512];
        std::sprintf(temporary, format, (double)(*value));
        return SaveBufAppendText(buf, temporary);
    }

    // Writer: zero-extended milliseconds, one float store.
    int SaveBufAppendUnsignedMilliseconds(ThornSaveBuf* buf, const char* format,
                                          unsigned int milliseconds)
    {
        const __int64 extendedMilliseconds = milliseconds;
        static const double gMillisecondsToSeconds = 0.001;
        const float seconds = (float)(
            (double)extendedMilliseconds * gMillisecondsToSeconds);
        return SaveBufAppendFloat(buf, format, &seconds);
    }

    // Event durations: signed dword, scaled in double.
    int SaveBufAppendSignedMilliseconds(ThornSaveBuf* buf, const char* format,
                                        const int* milliseconds)
    {
        static const double gMillisecondsToSeconds = 0.001;
        const float seconds = (float)(
            (double)(*milliseconds) * gMillisecondsToSeconds);
        return SaveBufAppendFloat(buf, format, &seconds);
    }

    int SaveBufAppendRawFloat(ThornSaveBuf* buf, const char* format, const float* value)
    {
        return SaveBufAppendFloat(buf, format, value);
    }

    // FUN_06f2cf10 / FUN_06f2d080: loads in Z/Y/X order, double args.
    int SaveBufAppendVector(ThornSaveBuf* buf, const char* format, const float* values)
    {
        char temporary[512];
        const double z = (double)values[2];
        const double y = (double)values[1];
        const double x = (double)values[0];
        std::sprintf(temporary, format, x, y, z);
        return SaveBufAppendText(buf, temporary);
    }

    int SaveBufAppendVector(ThornSaveBuf* buf, const char* format, const Vector* values)
    {
        return SaveBufAppendVector(buf, format, &values->x);
    }

    // FUN_06f2cec0: reads [1], [2], [0], then sprintf.
    int SaveBufAppendColor(ThornSaveBuf* buf, const char* format, const int* values)
    {
        char temporary[512];
        const int y = values[1];
        const int z = values[2];
        const int x = values[0];
        std::sprintf(temporary, format, x, y, z);
        return SaveBufAppendText(buf, temporary);
    }

    // Zero skips; any other value, NaN included, is written. The relational operators raise the
    // invalid-operation flag for a NaN as the original's FCOMP does.
    bool ShouldSaveNonzeroFloat(const float* value)
    {
        return !(*value >= 0.0f && *value <= 0.0f);
    }

    int SaveBufAppendPromotedFloatAsInteger(ThornSaveBuf* buf, const char* format, const float* value)
    {
        // Retail quirk: passes the float promoted to double to sprintf("%d"),
        // which prints the double's low dword. That word is passed explicitly
        // here to avoid variadic UB.
        const double promotedValue = (double)(*value);
        int integerWord;
        static_assert(sizeof(promotedValue) == 8 && sizeof(integerWord) == 4,
                      "Thorn writer requires an eight-byte double and four-byte int");
        std::memcpy(&integerWord, &promotedValue, sizeof(integerWord));
        return SaveBufAppendInteger(buf, format, integerWord);
    }

    int SaveBufAppendIntegerAsDouble(ThornSaveBuf* buf, unsigned int integerWord,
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
        return SaveBufAppendText(buf, temporary);
    }

    int SaveBufAppendStringValue(ThornSaveBuf* buf, const char* format, const char* value)
    {
        // FUN_06f2cc90: heap scratch sized from the format and value lengths.
        if (value == nullptr)
            value = "NULL";
        const unsigned int allocationSize = (unsigned int)std::strlen(format) +
                                            (unsigned int)std::strlen(value) + 2;
        char* temporary = static_cast<char*>(::operator new(allocationSize));
        std::sprintf(temporary, format, value);
        const unsigned int pending = (unsigned int)buf->len;
        const unsigned int formattedLength = (unsigned int)std::strlen(temporary);
        unsigned int remaining = allocationSize;
        char* cursor = temporary;
        int result = 0;
        if (pending + formattedLength > (unsigned int)buf->cap)
            result = SaveBufFlush(buf);

        // Remaining is the allocation size only on the first test.
        while (remaining > (unsigned int)buf->cap)
        {
            const unsigned int chunkLength = (unsigned int)buf->cap;
            char* destination = buf->data;
            buf->len = (int)chunkLength;
            std::strncpy(destination, cursor, chunkLength);
            cursor += (unsigned int)buf->len;
            remaining = (unsigned int)std::strlen(cursor);
            result = SaveBufFlush(buf);
        }
        if (remaining != 0)
        {
            const int written = std::sprintf(buf->data + (unsigned int)buf->len, "%s", cursor);
            buf->len = (int)((unsigned int)buf->len +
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
    int SaveBufAppendStringFormat(ThornSaveBuf* buf, const char* token, char* started)
    {
        char temporary[512];
        if (*started != '\0')
            std::sprintf(temporary, " +%s", token);
        else
            std::sprintf(temporary, token);
        *started = '\x01'; // Set after the first sprintf.
        const unsigned int pending = (unsigned int)buf->len;
        const unsigned int length = (unsigned int)std::strlen(temporary);
        int result = 0;
        if (pending + length > (unsigned int)buf->cap)
            result = SaveBufFlush(buf);
        const int written = std::sprintf(buf->data + (unsigned int)buf->len,
                                         "%s", temporary);
        buf->len = (int)((unsigned int)buf->len +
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
            SaveBufAppendStringValue(buf, "%s = ", "fogon");
            SaveBufAppendStringValue(buf, "%s, ", props->on != 0 ? "Y" : "N");
        }
        if ((mask & THORN_FOG_BIT_TABLE) != 0)
        {
            SaveBufAppendStringValue(buf, "%s = ", "fogtable");
            SaveBufAppendStringValue(buf, "%s, ", props->table != 0 ? "Y" : "N");
        }
        if ((mask & THORN_FOG_BIT_COLOR) != 0)
        {
            SaveBufAppendStringValue(buf, "%s = ", "fogcolor");
            SaveBufAppendColor(buf, "{%d, %d, %d}, ", props->color);
        }
        if ((mask & THORN_FOG_BIT_MODE) != 0)
        {
            SaveBufAppendStringValue(buf, "%s = ", "fogmode");
            SaveBufAppendStringValue(buf, "%s, ", FogModeName(props->mode));
        }
        if ((mask & THORN_FOG_BIT_START) != 0)
        {
            SaveBufAppendStringValue(buf, "%s = ", "fogstart");
            SaveBufAppendRawFloat(buf, "%.6f, ", &props->start);
        }
        if ((mask & THORN_FOG_BIT_END) != 0)
        {
            SaveBufAppendStringValue(buf, "%s = ", "fogend");
            SaveBufAppendRawFloat(buf, "%.6f, ", &props->end);
        }
        if ((mask & THORN_FOG_BIT_DENSITY) != 0)
        {
            SaveBufAppendStringValue(buf, "%s = ", "fogdensity");
            SaveBufAppendRawFloat(buf, "%.6f, ", &props->density);
        }
    }

    // FUN_06f2c8f0: byte mask; each value is read after its key is written.
    void SaveReverbProps(ThornSaveBuf* buf, const ThornReverb4* props, unsigned char mask)
    {
        if ((mask & THORN_REVERB_BIT_ENVIRONMENT) != 0)
        {
            SaveBufAppendStringValue(buf, "%s = ", "env");
            int environment;
            std::memcpy(&environment, &props->environment, sizeof(environment));
            SaveBufAppendInteger(buf, "%d, ", environment);
        }
        if ((mask & THORN_REVERB_BIT_VOLUME) != 0)
        {
            SaveBufAppendStringValue(buf, "%s = ", "vol");
            SaveBufAppendRawFloat(buf, "%.6f, ", &props->volume);
        }
        if ((mask & THORN_REVERB_BIT_DECAY) != 0)
        {
            SaveBufAppendStringValue(buf, "%s = ", "decay");
            SaveBufAppendRawFloat(buf, "%.6f, ", &props->decay);
        }
        if ((mask & THORN_REVERB_BIT_DAMPING) != 0)
        {
            SaveBufAppendStringValue(buf, "%s = ", "damping");
            SaveBufAppendRawFloat(buf, "%.6f, ", &props->damping);
        }
    }

    const char* YnToken(int value) { return (value != 0) ? "Y" : "N"; }

    void SaveLightKey(ThornSaveBuf* buf, const char* prefix, const char* key)
    {
        SaveBufAppendStringValue(buf, "%s", prefix);
        SaveBufAppendStringValue(buf, "%s = ", key);
    }

    int SaveLightAngle(ThornSaveBuf* buf, const float* value)
    {
        const unsigned int scaleBits = 0x42652ee0;
        float scale;
        std::memcpy(&scale, &scaleBits, sizeof(scale));
        const float scaled = *value * scale;
        return SaveBufAppendFloat(buf, "%.6f, ", &scaled);
    }

    // FUN_06f2c560: prefix, key, value and suffix calls per selected field.
    // Both retail callers ignore the result.
    void SaveLightProps(ThornSaveBuf* buf, const char* prefix, const char* suffix,
                        const ThornLightProps* props, unsigned int mask)
    {
        if ((mask & THORN_LIGHT_BIT_ON) != 0)
        {
            SaveLightKey(buf, prefix, "on");
            SaveBufAppendStringValue(buf, "%s, ", YnToken(props->on));
            SaveBufAppendStringValue(buf, "%s", suffix);
        }
        if ((mask & THORN_LIGHT_BIT_COLOR) != 0)
        {
            SaveLightKey(buf, prefix, "color");
            SaveBufAppendColor(buf, "{%d, %d, %d}, ", props->color);
            SaveBufAppendStringValue(buf, "%s", suffix);
        }
        if ((mask & THORN_LIGHT_BIT_DIFFUSE) != 0)
        {
            SaveLightKey(buf, prefix, "diffuse");
            SaveBufAppendVector(buf, "{ %.6f, %.6f, %.6f }, ", props->diffuse);
            SaveBufAppendStringValue(buf, "%s", suffix);
        }
        if ((mask & THORN_LIGHT_BIT_SPECULAR) != 0)
        {
            SaveLightKey(buf, prefix, "specular");
            SaveBufAppendVector(buf, "{ %.6f, %.6f, %.6f }, ", props->specular);
            SaveBufAppendStringValue(buf, "%s", suffix);
        }
        if ((mask & THORN_LIGHT_BIT_AMBIENT) != 0)
        {
            SaveLightKey(buf, prefix, "ambient");
            SaveBufAppendVector(buf, "{ %.6f, %.6f, %.6f }, ", props->ambient);
            SaveBufAppendStringValue(buf, "%s", suffix);
        }
        if ((mask & THORN_LIGHT_BIT_DIRECTION) != 0)
        {
            SaveLightKey(buf, prefix, "direction");
            SaveBufAppendVector(buf, "{ %.6f, %.6f, %.6f }, ", &props->direction);
            SaveBufAppendStringValue(buf, "%s", suffix);
        }
        if ((mask & THORN_LIGHT_BIT_RANGE) != 0)
        {
            SaveLightKey(buf, prefix, "range");
            SaveBufAppendRawFloat(buf, "%.6f, ", &props->range);
            SaveBufAppendStringValue(buf, "%s", suffix);
        }
        if ((mask & THORN_LIGHT_BIT_CUTOFF) != 0)
        {
            SaveLightKey(buf, prefix, "cutoff");
            SaveLightAngle(buf, &props->cutoff);
            SaveBufAppendStringValue(buf, "%s", suffix);
        }
        if ((mask & THORN_LIGHT_BIT_TYPE) != 0)
        {
            SaveLightKey(buf, prefix, "type");
            SaveBufAppendStringValue(buf, "%s, ", LightTypeName(props->type));
            SaveBufAppendStringValue(buf, "%s", suffix);
        }
        if ((mask & THORN_LIGHT_BIT_THETA) != 0)
        {
            SaveLightKey(buf, prefix, "theta");
            SaveLightAngle(buf, &props->theta);
            SaveBufAppendStringValue(buf, "%s", suffix);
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
        SaveBufAppendVector(buf, "{ %.10f, %.10f, %.10f }, ", atten);
        SaveBufAppendStringValue(buf, "%s", suffix);
    }

    int SaveParamCurve(ThornSaveBuf* buf, IParamCurve* curve)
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
            const bool flush = (unsigned int)buf->len + length >
                (unsigned int)buf->cap;
            const int appendResult = SaveBufAppendText(buf, temporary);
            if (flush)
                result = appendResult; // Last flush replaces earlier results.
            headerLength = 0;
        }
        std::sprintf(temporary, "}}");
        const bool flush = (unsigned int)buf->len + 2 >
            (unsigned int)buf->cap;
        const int appendResult = SaveBufAppendText(buf, temporary);
        return flush ? appendResult : result;
    }

    void SaveEventParamCurve(ThornSaveBuf* buf, const ThornEventDesc* descriptor)
    {
        if (descriptor->paramCurve == nullptr)
            return;
        SaveParamCurve(buf, descriptor->paramCurve);
        // The period is read after the curve and flush callbacks.
        SaveBufAppendInteger(buf, ", pcurve_period = %d", descriptor->paramCurvePeriod);
    }

    // FUN_06f2cf60: the matrix is passed in column order 0,3,6,1,4,7,2,5,8.
    int SaveMatrixValues(ThornSaveBuf* buf, const char* format, const Matrix* orientation)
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
        return SaveBufAppendText(buf, temporary);
    }

    void SaveUseScriptDuration(ThornSaveBuf* buf, const ThornEventDesc* descriptor)
    {
        if ((descriptor->flags & THORN_FLAG_USE_SCRIPT_DURATION) != 0)
            SaveBufAppendLiteral(buf, ", flags = USE_SCRIPT_DURATION");
    }

    void SavePathAttachFlags(ThornSaveBuf* buf, const ThornEventDesc* descriptor, bool attach)
    {
        if ((descriptor->flags & (THORN_FLAG_USE_SCRIPT_DURATION | THORN_FLAG_POSITION | THORN_FLAG_ORIENTATION | THORN_FLAG_LOOK_AT)) == 0)
            return;
        SaveBufAppendLiteral(buf, ", flags =");
        char started = '\0';
        if ((descriptor->flags & THORN_FLAG_USE_SCRIPT_DURATION) != 0)
            SaveBufAppendStringFormat(buf, " USE_SCRIPT_DURATION", &started);
        if ((descriptor->flags & THORN_FLAG_POSITION) != 0)
            SaveBufAppendStringFormat(buf, " POSITION", &started);
        if ((descriptor->flags & THORN_FLAG_ORIENTATION) != 0)
            SaveBufAppendStringFormat(buf, " ORIENTATION", &started);
        if ((descriptor->flags & THORN_FLAG_LOOK_AT) != 0)
            SaveBufAppendStringFormat(buf, " LOOK_AT", &started);
        if ((descriptor->flags & THORN_FLAG_ENTITY_RELATIVE) != 0)
            SaveBufAppendStringFormat(buf, " ENTITY_RELATIVE", &started);
        if (attach && (descriptor->flags & THORN_FLAG_ORIENT_RELATIVE) != 0)
            SaveBufAppendStringFormat(buf, " ORIENTATION_RELATIVE", &started);
        if (attach && (descriptor->flags & THORN_FLAG_PARENT_CHILD) != 0)
            SaveBufAppendStringFormat(buf, " PARENT_CHILD", &started);
    }


}

Genresult ThornScene::SaveToFileSystem(IFileSystem* fileSystem, IThornComContext* comContext,
                                       unsigned int savedDurationMs)
{
    if (fileSystem == nullptr)
        return GR_GENERIC;

    ThornSaveBuf buf(fileSystem);

    SaveBufAppendUnsignedMilliseconds(&buf, "duration = %.3f;\r\n\r\n",
                                      savedDurationMs);
    SaveBufAppendLiteral(&buf, "entities =\r\n{\r\n");

    bool wroteEntity = false;
    for (unsigned int ordinal = 0; ordinal < LiveEntityCount(); ++ordinal)
    {
        const int index = (int)reinterpret_cast<INT_PTR>(
            EntityHandle((int)ordinal));
        if (index == -1)
            continue;
        ThornEntitySnap* entity = EntitySnap(index);
        // Both are read before any text is written; results ignored.
        Vector pos;
        Matrix orient;
        GetEntityPos(index, &pos);
        GetEntityOrient(index, &orient);
        if (entity == nullptr)
            continue;
        const int registeredType = entity->type; // Read before any text is written.
        if (!wroteEntity)
            SaveBufAppendLiteral(&buf, "\r\n\t{\r\n");
        else
            SaveBufAppendLiteral(&buf, ",\r\n\r\n\t{\r\n");
        wroteEntity = true;

        const char* name = entity->name;
        // entity_name is written raw; only template_name is escaped.
        SaveBufAppendStringValue(&buf, "\t\tentity_name = \"%s\",\r\n", name);
        SaveBufAppendStringValue(&buf, "\t\ttype = %s,\r\n", EntityTypeName(registeredType));
        // The template is read after the name/type writes.
        char templateScratch[1024];
        const char* templateName = "";
        const char* templateSource = entity->templateName;
        if (templateSource != nullptr)
            templateName = EscapeThornString(templateScratch, templateSource,
                                             sizeof(templateScratch));
        SaveBufAppendStringValue(&buf, "\t\ttemplate_name = \"%s\",\r\n", templateName);
        SaveBufAppendInteger(&buf, "\t\tlt_grp = %d,", entity->ltGrp);
        SaveBufAppendInteger(&buf, " srt_grp = %d,", (signed char)entity->srtGrp);
        SaveBufAppendInteger(&buf, " usr_flg = %d", entity->usrFlg);

        if (entity->flags != 0)
        {
            char flagStarted = '\0';
            unsigned int knownFlags = THORN_ENTITY_FLAG_REFERENCE | THORN_ENTITY_FLAG_HIDDEN;
            SaveBufAppendLiteral(&buf, ",\r\n\t\tflags =");
            if ((entity->flags & THORN_ENTITY_FLAG_REFERENCE) != 0)
                SaveBufAppendStringFormat(&buf, " REFERENCE", &flagStarted);
            if ((entity->flags & THORN_ENTITY_FLAG_HIDDEN) != 0)
                SaveBufAppendStringFormat(&buf, " HIDDEN", &flagStarted);
            const int type = entity->type;
            if (type == THORN_ENTITY_COMPOUND || type == THORN_ENTITY_DEFORMABLE || type == THORN_ENTITY_PSYS)
            {
                knownFlags = THORN_ENTITY_FLAG_REFERENCE | THORN_ENTITY_FLAG_HIDDEN | THORN_ENTITY_FLAG_LIT_AMBIENT | THORN_ENTITY_FLAG_LIT_DYNAMIC;
                if ((entity->flags & THORN_ENTITY_FLAG_LIT_DYNAMIC) != 0)
                    SaveBufAppendStringFormat(&buf, " LIT_DYNAMIC", &flagStarted);
                if ((entity->flags & THORN_ENTITY_FLAG_LIT_AMBIENT) != 0)
                    SaveBufAppendStringFormat(&buf, " LIT_AMBIENT", &flagStarted);
            }
            else if (type == THORN_ENTITY_SOUND)
            {
                knownFlags = THORN_ENTITY_FLAG_REFERENCE | THORN_ENTITY_FLAG_HIDDEN | THORN_ENTITY_FLAG_SOUND_SPATIAL | THORN_ENTITY_FLAG_SOUND_STREAM | THORN_ENTITY_FLAG_SOUND_LOOP;
                if ((entity->flags & THORN_ENTITY_FLAG_SOUND_SPATIAL) != 0)
                    SaveBufAppendStringFormat(&buf, " SPATIAL", &flagStarted);
                if ((entity->flags & THORN_ENTITY_FLAG_SOUND_LOOP) != 0)
                    SaveBufAppendStringFormat(&buf, " LOOP", &flagStarted);
                if ((entity->flags & THORN_ENTITY_FLAG_SOUND_STREAM) != 0)
                    SaveBufAppendStringFormat(&buf, " STREAM", &flagStarted);
            }
            else if (type == THORN_ENTITY_SCENE)
            {
                knownFlags = THORN_ENTITY_FLAG_REFERENCE | THORN_ENTITY_FLAG_HIDDEN | THORN_ENTITY_FLAG_FOG_PROPS_REMOVED;
                if ((entity->flags & THORN_ENTITY_FLAG_FOG_PROPS_REMOVED) != 0)
                    SaveBufAppendStringFormat(&buf, " FOG_PROPS_REMOVED", &flagStarted);
            }
            const unsigned int unknownFlags = (unsigned int)entity->flags & ~knownFlags;
            if (unknownFlags != 0)
            {
                g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s",
                      "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\THORN\\LuaScriptParser.cpp",
                      0xa91, "Unknown flag value detected on entity\n");
                if (flagStarted)
                    SaveBufAppendInteger(&buf, "+", 0);
                SaveBufAppendInteger(&buf, " %d", (int)(
                    (unsigned int)entity->flags & ~knownFlags));
            }
        }

        if (SpatialInSave(entity->type))
        {
            SaveBufAppendLiteral(&buf, ",\r\n\t\tspatialprops =\r\n\t\t{\r\n");
            SaveBufAppendVector(&buf, "\t\t\tpos = { %.6f, %.6f, %.6f },\r\n", &pos);
            SaveMatrixValues(&buf,
                             "\t\t\torient = { { %.6f, %.6f, %.6f },{ %.6f, %.6f, %.6f },"
                             "{ %.6f, %.6f, %.6f } }\r\n", &orient);
            SaveBufAppendLiteral(&buf, "\t\t}");
        }

        if (entity->type == THORN_ENTITY_CAMERA)
        {
            SaveBufAppendLiteral(&buf, ",\r\n\t\tcameraprops =\r\n\t\t{\r\n");
            SaveBufAppendRawFloat(&buf, "\t\t\tfovh = %.6f,\r\n", &entity->fovh);
            SaveBufAppendRawFloat(&buf, "\t\t\thvaspect = %.6f,\r\n", &entity->aspect);
            SaveBufAppendRawFloat(&buf, "\t\t\tnearplane = %.6f,\r\n", &entity->nearPlane);
            SaveBufAppendRawFloat(&buf, "\t\t\tfarplane = %.6f\r\n", &entity->farPlane);
            SaveBufAppendLiteral(&buf, "\t\t}");
        }
        else if (entity->type == THORN_ENTITY_DEFORMABLE)
        {
            SaveBufAppendLiteral(&buf, ",\r\n\t\tcompoundprops =\r\n\t\t{\r\n");
            SaveBufAppendRawFloat(&buf, "\t\t\tfloor_height = %.6f\r\n", &entity->floorHeight);
            SaveBufAppendLiteral(&buf, "\t\t}");
        }
        else if (entity->type == THORN_ENTITY_LIGHT)
        {
            SaveBufAppendLiteral(&buf, ",\r\n\t\tlightprops =\r\n\t\t{\r\n");
            SaveLightProps(&buf, "\t\t\t", "\r\n", &entity->light, 0xffffffff);
            SaveBufAppendLiteral(&buf, "\t\t}");
        }
        else if (entity->type == THORN_ENTITY_SOUND)
        {
            // Key and value in one FUN_06f2cbb0 call each.
            SaveBufAppendLiteral(&buf, ",\r\n\t\taudioprops =\r\n\t\t{\r\n");
            SaveBufAppendNamedFloat(&buf, "\t\t\t%s = %.6f,\r\n", "attenuation", &entity->audio[0]);
            SaveBufAppendNamedFloat(&buf, "\t\t\t%s = %.6f,\r\n", "pan", &entity->audio[1]);
            SaveBufAppendNamedFloat(&buf, "\t\t\t%s = %.6f,\r\n", "dmin", &entity->audio[2]);
            SaveBufAppendNamedFloat(&buf, "\t\t\t%s = %.6f,\r\n", "dmax", &entity->audio[3]);
            SaveBufAppendVariadic(&buf, "\t\t\t%s = %u,\r\n", "ain", BitCast<unsigned int>(entity->audio[4]));
            SaveBufAppendVariadic(&buf, "\t\t\t%s = %u,\r\n", "aout", BitCast<unsigned int>(entity->audio[5]));
            SaveBufAppendNamedFloat(&buf, "\t\t\t%s = %.6f,\r\n", "atout", &entity->audio[6]);
            SaveBufAppendNamedFloat(&buf, "\t\t\t%s = %.6f,\r\n", "rmix", &entity->audio[7]);
            SaveBufAppendLiteral(&buf, "\t\t}");
        }
        else if (entity->type == THORN_ENTITY_SCENE || entity->type == THORN_ENTITY_SUB_SCENE)
        {
            SaveBufAppendStringValue(&buf, ",\r\n\t\tup = %s", g_AxisNames[entity->sceneBlob[5]]);
            SaveBufAppendStringValue(&buf, ",\r\n\t\tfront = %s", g_AxisNames[entity->sceneBlob[6]]);
            SaveBufAppendColor(&buf, ",\r\n\t\tambient = {%d,%d,%d}",
                               reinterpret_cast<const int*>(entity->sceneBlob));
        }
        else if (entity->type == THORN_ENTITY_MOTION_PATH)
        {
            SaveBufAppendLiteral(&buf, ",\r\n\t\tpathprops =\r\n\t\t{\r\n");
            SaveBufAppendStringValue(&buf, "\r\n\t\t\tpath_type = \"%s\"", entity->motionPath.pathType);
            IPersistString* persist = entity->motionPath.motionPath;
            if (persist != nullptr)
            {
                const unsigned long size = persist->EstimateSize();
                if (size != 0)
                {
                    char* data = new char[size + 1];
                    // The path object is reread after the size call and allocation.
                    entity->motionPath.motionPath->Save(data, size);
                    SaveBufAppendStringValue(&buf, ",\r\n\t\t\tpath_data = \"%s\"\r\n", data);
                    delete[] data;
                }
            }
            SaveBufAppendLiteral(&buf, "\t\t}");
        }
        else if (entity->type == THORN_ENTITY_PSYS)
        {
            SaveBufAppendLiteral(&buf, ",\r\n\t\tpsysprops =\r\n\t\t{\r\n");
            SaveBufAppendRawFloat(&buf, "\t\t\tsparam = %.6f\r\n", &entity->psysSparam);
            SaveBufAppendLiteral(&buf, "\t\t}");
        }

        const unsigned long propCount = UserPropCount(index);
        if (propCount > 0)
        {
            SaveBufAppendLiteral(&buf, ",\r\n\t\tuserprops =\r\n\t\t{\r\n");
            for (unsigned long prop = 0; prop < propCount; ++prop)
            {
                char* value = nullptr;
                const char* key = UserPropKey(index, (int)prop);
                if (key == nullptr)
                    continue;
                if (UserProp(reinterpret_cast<void*>((INT_PTR)index), key, &value) != GR_OK)
                    continue;
                SaveBufAppendStringValue(&buf, "\t\t\t%s = ", key);
                SaveBufAppendStringValue(&buf, "\"%s\",\r\n", value);
            }
            SaveBufAppendLiteral(&buf, "\t\t}");
        }

        SaveBufAppendLiteral(&buf, "\r\n\t}");
    }

    SaveBufAppendLiteral(&buf, "\r\n};\r\n");
    SaveBufAppendLiteral(&buf, "\r\nevents =\r\n{");

    for (unsigned int index = 0; index < (unsigned int)m_MasterCount; ++index)
    {
        // One descriptor read serves all the writes below.
        ThornEventDesc* descriptor = static_cast<ThornEventDesc*>(
            EventDescByIndex((int)index));
        ThornEntitySnap* primary = EntitySnap(descriptor->primaryIndex);
        ThornEntitySnap* secondary = descriptor->secondaryIndex >= 0
            ? EntitySnap(descriptor->secondaryIndex) : nullptr;
        // The type name is looked up before any output.
        const char* eventName = EventTypeName(descriptor->type);
        SaveBufAppendStringValue(&buf, "%s\r\n\t", index == 0 ? "" : ",");
        SaveBufAppendUnsignedMilliseconds(&buf, "{%.3f",
                                          (unsigned int)descriptor->startMs);
        SaveBufAppendStringValue(&buf, ", %s", eventName);
        SaveBufAppendStringValue(&buf, ", {\"%s\"", primary->name);
        if (secondary != nullptr)
            SaveBufAppendStringValue(&buf, ", \"%s\"}", secondary->name);
        else
            SaveBufAppendLiteral(&buf, "}");

        const int evType = descriptor->type;
        if (evType == THORN_TYPE_SET_CAMERA || evType < THORN_EVENT_TYPE_MIN ||
            evType > THORN_EVENT_TYPE_MAX)
        {
            SaveBufAppendLiteral(&buf, "}");
            continue;
        }
        if (evType == THORN_TYPE_USER_EVENT)
        {
            SaveBufAppendLiteral(&buf, ",  {");
            SaveBufAppendSignedMilliseconds(&buf, "duration = %.3f", &descriptor->durationMs);
        }
        else if (evType != THORN_TYPE_START_MOTION)
            SaveBufAppendSignedMilliseconds(&buf, ", {duration = %.3f", &descriptor->durationMs);

        if (evType == THORN_TYPE_USER_EVENT)
        {
            if (descriptor->eventFlags != 0)
                SaveBufAppendInteger(&buf, ", event_flags = %d", descriptor->eventFlags);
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
                        SaveBufAppendStringValue(&buf, ", user_event_string = \"%s\"", buffer);
                    ::operator delete(buffer);
                }
            }
        }
        else if (evType == THORN_TYPE_START_SOUND)
        {
            const ThornSoundEventDesc* packet = reinterpret_cast<const ThornSoundEventDesc*>(descriptor);
            if (packet->soundStartTime != 0)
                SaveBufAppendInteger(&buf, ", start_time = %d", packet->soundStartTime);
            if ((descriptor->flags & (THORN_FLAG_USE_SCRIPT_DURATION | THORN_FLAG_POSITION | THORN_FLAG_ORIENTATION | THORN_FLAG_LOOK_AT)) != 0)
            {
                SaveBufAppendLiteral(&buf, ", flags =");
                char started = '\0';
                if ((descriptor->flags & THORN_FLAG_USE_SCRIPT_DURATION) != 0)
                    SaveBufAppendStringFormat(&buf, " USE_SCRIPT_DURATION", &started);
                if ((descriptor->flags & THORN_FLAG_SOUND_SPATIAL) != 0)
                    SaveBufAppendStringFormat(&buf, " SPATIAL", &started);
                if ((descriptor->flags & THORN_FLAG_SOUND_LOOP) != 0)
                    SaveBufAppendStringFormat(&buf, " LOOP", &started);
                if ((descriptor->flags & THORN_FLAG_SOUND_STREAM) != 0)
                    SaveBufAppendStringFormat(&buf, " STREAM", &started);
            }
        }
        else if (evType == THORN_TYPE_LIGHT_PROP_ANIM)
        {
            const ThornLightEventDesc* packet = reinterpret_cast<const ThornLightEventDesc*>(descriptor);
            SaveBufAppendLiteral(&buf, ", lightprops = {");
            SaveLightProps(&buf, "", "", &packet->target,
                           (unsigned int)packet->mask);
            SaveBufAppendLiteral(&buf, "}");
            SaveUseScriptDuration(&buf, descriptor);
            SaveEventParamCurve(&buf, descriptor);
        }
        else if (evType == THORN_TYPE_CAMERA_PROP_ANIM)
        {
            const ThornCameraEventDesc* packet = reinterpret_cast<const ThornCameraEventDesc*>(descriptor);
            static const char* const cameraKeys[] = {"fovh", "aspect", "near", "far"};
            static const int cameraBits[] = {
                THORN_CAM_BIT_FOVH, THORN_CAM_BIT_ASPECT, THORN_CAM_BIT_NEAR, THORN_CAM_BIT_FAR};
            SaveBufAppendLiteral(&buf, ", cameraprops = {");
            bool wroteCameraField = false;
            for (int camera = 0; camera < 4; ++camera)
            {
                if ((packet->mask & cameraBits[camera]) == 0)
                    continue;
                if (wroteCameraField)
                    SaveBufAppendLiteral(&buf, ", ");
                SaveBufAppendStringValue(&buf, "%s = ", cameraKeys[camera]);
                SaveBufAppendRawFloat(&buf, "%.6f", &packet->target[camera]);
                wroteCameraField = true;
            }
            SaveBufAppendLiteral(&buf, "}");
            SaveUseScriptDuration(&buf, descriptor);
            if (descriptor->eventFlags != 0)
                SaveBufAppendInteger(&buf, ", event_flags = %d", descriptor->eventFlags);
            SaveEventParamCurve(&buf, descriptor);
        }
        else if (evType == THORN_TYPE_PATH_ANIM)
        {
            const ThornPathEventDesc* packet = static_cast<const ThornPathEventDesc*>(
                static_cast<const void*>(descriptor));
            SaveBufAppendRawFloat(&buf, ", start_percent = %.6f", &packet->startPercent);
            SaveBufAppendRawFloat(&buf, ", stop_percent = %.6f", &packet->stopPercent);
            SaveBufAppendVector(&buf, ", offset = { %.6f, %.6f, %.6f }", &packet->offset);
            SaveBufAppendStringValue(&buf, ", up = %s", g_AxisNames[packet->lookAtUpAxis]);
            SaveBufAppendStringValue(&buf, ", front = %s", g_AxisNames[packet->lookAtFrontAxis]);
            SavePathAttachFlags(&buf, descriptor, false);
            if (descriptor->eventFlags != 0)
                SaveBufAppendInteger(&buf, ", event_flags = %d", descriptor->eventFlags);
            SaveEventParamCurve(&buf, descriptor);
        }
        else if (evType == THORN_TYPE_SPATIAL_PROP_ANIM)
        {
            const ThornSpatialEventDesc* packet = reinterpret_cast<const ThornSpatialEventDesc*>(descriptor);
            if (packet->targetPart != nullptr)
                SaveBufAppendStringValue(&buf, ", target_part = \"%s\"", packet->targetPart);
            SaveBufAppendLiteral(&buf, packet->targetType == THORN_TARGET_HARDPOINT ? ", target_type = HARDPOINT"
                : packet->targetType == THORN_TARGET_PART ? ", target_type = PART" : ", target_type = ROOT");
            SaveBufAppendLiteral(&buf, ", spatialprops = {");
            // Retail quirk: only the position branch sets the comma flag, so
            // orient followed by axisrot without pos gets no separating comma.
            const bool wrotePosition = (packet->mask & THORN_SPATIAL_BIT_POS) != 0;
            if (wrotePosition)
            {
                // Copied before the key is written.
                Vector position;
                std::memcpy(&position, &packet->position, sizeof(position));
                SaveBufAppendStringValue(&buf, "%s = ", "pos");
                SaveBufAppendVector(&buf, "{ %.6f, %.6f, %.6f }", &position);
            }
            if ((packet->mask & THORN_SPATIAL_BIT_ORIENT) != 0)
            {
                if (wrotePosition)
                    SaveBufAppendLiteral(&buf, ", ");
                if ((descriptor->flags & THORN_FLAG_QUAT_ORIENT) != 0)
                {
                    // Retail quirk: converts to a matrix (math +0x54) and prints
                    // its first four values (column order) as q_orient.
                    if (g_SpatialWriterMathEngine == nullptr)
                        g_SpatialWriterMathEngine = ThornAcquire3DMathEngine();
                    Quaternion quat;
                    // Raw W/X/Y/Z, read after the lazy acquire.
                    std::memcpy(&quat, &packet->quaternion, sizeof(quat));
                    Matrix orientation;
                    g_SpatialWriterMathEngine->QuaternionToMatrix(orientation, quat);
                    Matrix printedOrientation;
                    std::memcpy(&printedOrientation, orientation.e, sizeof(printedOrientation));
                    SaveMatrixValues(&buf, "q_orient = { %.6f, %.6f, %.6f, %.6f }", &printedOrientation);
                }
                else
                {
                    Matrix printedOrientation;
                    std::memcpy(&printedOrientation, &packet->orient, sizeof(printedOrientation));
                    SaveMatrixValues(&buf,
                                     "orient = { { %.6f, %.6f, %.6f },{ %.6f, %.6f, %.6f },"
                                     "{ %.6f, %.6f, %.6f } }", &printedOrientation);
                }
            }
            if ((packet->mask & THORN_SPATIAL_BIT_AXIS_ROT) != 0)
            {
                if (wrotePosition)
                    SaveBufAppendLiteral(&buf, ", ");
                SaveBufAppendStringValue(&buf, "%s = ", "axisrot");
                SaveBufAppendRawFloat(&buf, "{%.6f, ", &packet->axisRotAngle);
                SaveBufAppendStringValue(&buf, "%s}", g_AxisNames[packet->axisRotAxis]);
            }
            SaveBufAppendLiteral(&buf, "}");
            SaveUseScriptDuration(&buf, descriptor);
            if (descriptor->eventFlags != 0)
                SaveBufAppendInteger(&buf, ", event_flags = %d", descriptor->eventFlags);
            SaveEventParamCurve(&buf, descriptor);
        }
        else if (evType == THORN_TYPE_ATTACH_ENTITY)
        {
            const ThornAttachEventDesc* packet = reinterpret_cast<const ThornAttachEventDesc*>(descriptor);
            SaveBufAppendVector(&buf, ", offset = { %.6f, %.6f, %.6f }", &packet->offset);
            SaveBufAppendStringValue(&buf, ", up = %s", g_AxisNames[packet->upAxis]);
            SaveBufAppendStringValue(&buf, ", front = %s", g_AxisNames[packet->frontAxis]);
            if (packet->targetPart != nullptr)
                SaveBufAppendStringValue(&buf, ", target_part = \"%s\"", packet->targetPart);
            SaveBufAppendLiteral(&buf, packet->targetType == THORN_TARGET_HARDPOINT ? ", target_type = HARDPOINT"
                : packet->targetType == THORN_TARGET_PART ? ", target_type = PART" : ", target_type = ROOT");
            SavePathAttachFlags(&buf, descriptor, true);
        }
        else if (evType == THORN_TYPE_CONNECT_HARDPOINTS)
        {
            const ThornConnectEventDesc* packet = reinterpret_cast<const ThornConnectEventDesc*>(descriptor);
            SaveBufAppendStringValue(&buf, ", hardpoint = \"%s\"", packet->hardpoint);
            SaveBufAppendStringValue(&buf, ", parent_hardpoint = \"%s\"", packet->parentHardpoint);
            SaveUseScriptDuration(&buf, descriptor);
        }
        else if (evType == THORN_TYPE_START_MOTION)
        {
            const ThornMotionEventDesc* packet = reinterpret_cast<const ThornMotionEventDesc*>(descriptor);
            if (packet->animation != nullptr)
                SaveBufAppendStringValue(&buf, ", {animation = \"%s\"", packet->animation);
            if (packet->lockedBone != nullptr)
                SaveBufAppendStringValue(&buf, ", locked_bone = \"%s\"", packet->lockedBone);
            SaveBufAppendSignedMilliseconds(&buf, ", duration = %.3f", &descriptor->durationMs);
            if (ShouldSaveNonzeroFloat(&packet->startTime))
                SaveBufAppendRawFloat(&buf, ", start_time = %.3f", &packet->startTime);
            if (ShouldSaveNonzeroFloat(&packet->transTime))
                SaveBufAppendRawFloat(&buf, ", trans_time = %.3f", &packet->transTime);
            if (ShouldSaveNonzeroFloat(&packet->timeScale))
                SaveBufAppendRawFloat(&buf, ", time_scale = %.6f", &packet->timeScale);
            if (ShouldSaveNonzeroFloat(&packet->weight))
                SaveBufAppendRawFloat(&buf, ", weight = %.6f", &packet->weight);
            // Tests the primary entity's type (read earlier), after weight.
            if (primary->type == THORN_ENTITY_DEFORMABLE)
                SaveBufAppendRawFloat(&buf, ", heading = %.6f", &packet->heading);
            else if (ShouldSaveNonzeroFloat(&packet->transScale))
                SaveBufAppendRawFloat(&buf, ", trans_scale = %.6f", &packet->transScale);
            SaveUseScriptDuration(&buf, descriptor);
        }
        else if (evType == THORN_TYPE_START_IK)
        {
            const ThornStartIkDesc* packet = reinterpret_cast<const ThornStartIkDesc*>(descriptor);
            SaveBufAppendStringValue(&buf, ", end_effector = \"%s\"", packet->endEffector);
            SaveBufAppendInteger(&buf, ", count_to_root = %d", packet->countToRoot);
            if (packet->targetPart != nullptr)
                SaveBufAppendStringValue(&buf, ", target_part = \"%s\"", packet->targetPart);
            SaveBufAppendLiteral(&buf, packet->targetType == THORN_TARGET_HARDPOINT ? ", target_type = HARDPOINT"
                : packet->targetType == THORN_TARGET_PART ? ", target_type = PART" : ", target_type = ROOT");
            SaveBufAppendRawFloat(&buf, ", damping = %.6f", &packet->damping);
            SaveBufAppendStringValue(&buf, ", up = %s", g_AxisNames[packet->lookAtUpAxis]);
            SaveBufAppendStringValue(&buf, ", front = %s", g_AxisNames[packet->lookAtFrontAxis]);
            SaveBufAppendInteger(&buf, ", point_at = %d", (int)packet->pointAt);
            SaveBufAppendInteger(&buf, ", move_to = %d", (int)packet->moveTo);
            SaveBufAppendRawFloat(&buf, ", transition_duration = %.3f", &packet->transitionDuration);
            SaveUseScriptDuration(&buf, descriptor);
        }
        else if (evType == THORN_TYPE_START_SUB_SCENE)
        {
            const ThornSubSceneEventDesc* packet = reinterpret_cast<const ThornSubSceneEventDesc*>(descriptor);
            if (ShouldSaveNonzeroFloat(&packet->startTime))
                SaveBufAppendPromotedFloatAsInteger(&buf, ", start_time = %d", &packet->startTime);
            // Flags are reread around the prefix append.
            if ((descriptor->flags & THORN_FLAG_USE_SCRIPT_DURATION) != 0)
            {
                SaveBufAppendLiteral(&buf, ", flags =");
                char started = '\0';
                if ((descriptor->flags & THORN_FLAG_USE_SCRIPT_DURATION) != 0)
                    SaveBufAppendStringFormat(&buf, " USE_SCRIPT_DURATION", &started);
            }
        }
        else if (evType == THORN_TYPE_PSYS_PROP_ANIM)
        {
            const ThornPsysPropEventDesc* packet = reinterpret_cast<const ThornPsysPropEventDesc*>(descriptor);
            if (descriptor->eventFlags != 0)
                SaveBufAppendInteger(&buf, ", event_flags = %d", descriptor->eventFlags);
            SaveBufAppendLiteral(&buf, ", psysprops = {");
            if ((packet->mask & THORN_PSYS_BIT_SPARAM) != 0)
            {
                SaveBufAppendStringValue(&buf, "%s = ", "sparam");
                SaveBufAppendRawFloat(&buf, "%.6f", &packet->sparam);
            }
            SaveBufAppendLiteral(&buf, "}");
            SaveEventParamCurve(&buf, descriptor);
        }
        else if (evType == THORN_TYPE_AUDIO_PROP_ANIM)
        {
            const ThornAudioPropEventDesc* packet = reinterpret_cast<const ThornAudioPropEventDesc*>(descriptor);
            static const char* const audioKeys[] = {
                "attenuation", "pan", "dmin", "dmax", "ain", "aout", "atout", "rmix"};
            static const int audioBits[] = {0x1, 0x2, 0x4, 0x8, 0x10, 0x20, 0x40, 0x80};
            SaveBufAppendLiteral(&buf, ", audioprops = {");
            bool wroteAudioField = false;
            for (int audio = 0; audio < 8; ++audio)
            {
                if ((packet->mask & audioBits[audio]) == 0)
                    continue;
                if (wroteAudioField)
                    SaveBufAppendLiteral(&buf, ", ");
                SaveBufAppendStringValue(&buf, "%s = ", audioKeys[audio]);
                if (audio == 4 || audio == 5)
                {
                    const ThornEntitySnap* secondaryDesc = secondary != nullptr
                        ? secondary : nullptr;
                    SaveBufAppendIntegerAsDouble(&buf, (unsigned int)(audio == 4 ? packet->target.ain : packet->target.aout),
                                                 secondaryDesc);
                }
                else
                {
                    const float* fields[8] = {&packet->target.attenuation, &packet->target.pan,
                        &packet->target.dmin, &packet->target.dmax, nullptr, nullptr,
                        &packet->target.atout, &packet->target.rmix};
                    SaveBufAppendRawFloat(&buf, "%.6f", fields[audio]);
                }
                wroteAudioField = true;
            }
            SaveBufAppendLiteral(&buf, "}");
            SaveUseScriptDuration(&buf, descriptor);
            SaveEventParamCurve(&buf, descriptor);
        }
        else if (evType == THORN_TYPE_FOG_PROP_ANIM)
        {
            const ThornFogEventDesc* packet = reinterpret_cast<const ThornFogEventDesc*>(descriptor);
            if (descriptor->eventFlags != 0)
                SaveBufAppendInteger(&buf, ", event_flags = %d", descriptor->eventFlags);
            SaveBufAppendLiteral(&buf, ", fogprops = {");
            SaveFogProps(&buf, &packet->target, (unsigned char)packet->mask);
            SaveBufAppendLiteral(&buf, "}");
            SaveEventParamCurve(&buf, descriptor);
        }
        else if (evType == THORN_TYPE_REVERB_PROP_ANIM)
        {
            const ThornReverbEventDesc* packet = reinterpret_cast<const ThornReverbEventDesc*>(descriptor);
            if (descriptor->eventFlags != 0)
                SaveBufAppendInteger(&buf, ", event_flags = %d", descriptor->eventFlags);
            SaveBufAppendLiteral(&buf, ", reverbprops = {");
            SaveReverbProps(&buf, &packet->target, (unsigned char)packet->mask);
            SaveBufAppendLiteral(&buf, "}");
            SaveEventParamCurve(&buf, descriptor);
        }
        else if (evType == THORN_TYPE_FLOOR_HEIGHT_ANIM)
        {
            const ThornFloorEventDesc* packet = reinterpret_cast<const ThornFloorEventDesc*>(descriptor);
            if (packet->targetPart != nullptr)
                SaveBufAppendStringValue(&buf, ", target_part = \"%s\"", packet->targetPart);
            SaveBufAppendLiteral(&buf, packet->targetType == THORN_TARGET_HARDPOINT ? ", target_type = HARDPOINT"
                : packet->targetType == THORN_TARGET_PART ? ", target_type = PART" : ", target_type = ROOT");
            SaveBufAppendRawFloat(&buf, ", floor_height = %.6f", &packet->floorHeight);
            SaveUseScriptDuration(&buf, descriptor);
            if (descriptor->eventFlags != 0)
                SaveBufAppendInteger(&buf, ", event_flags = %d", descriptor->eventFlags);
            SaveEventParamCurve(&buf, descriptor);
        }
        else if (evType == THORN_TYPE_SUBTITLE)
        {
            const ThornSubtitleEventDesc* packet = reinterpret_cast<const ThornSubtitleEventDesc*>(descriptor);
            if (packet->strid != 0)
                SaveBufAppendUnsigned(&buf, ", strid = %u", packet->strid);
        }
        // Shared tail of these eight branches.
        if (evType == THORN_TYPE_START_MOTION || evType == THORN_TYPE_START_SOUND ||
            evType == THORN_TYPE_START_IK || evType == THORN_TYPE_ATTACH_ENTITY ||
            evType == THORN_TYPE_CONNECT_HARDPOINTS || evType == THORN_TYPE_START_SUB_SCENE ||
            evType == THORN_TYPE_SUBTITLE || evType == THORN_TYPE_START_PSYS)
        {
            if (descriptor->eventFlags != 0)
                SaveBufAppendInteger(&buf, ", event_flags = %d", descriptor->eventFlags);
        }

        // Two separate appends, as in retail.
        SaveBufAppendLiteral(&buf, "}");
        SaveBufAppendLiteral(&buf, "}");
    }

    SaveBufAppendLiteral(&buf, "\r\n};\r\n");

    // The final flush status is discarded.
    SaveBufFlush(&buf);
    return GR_OK;
}
