// Saving of a Thorn scene: FThornScene::SaveToFileSystem writes the script as a .thn file tree,
// with the serializer buffer helpers and the entity and event type name tables it uses.
//
// The scene class is declared in ThornScene.h and implemented in ThornScene.cpp.
//
// Retail: Thorn.dll, Src\THORN\LuaScriptParser.cpp.

#include "ThornScene.h"
#include "readfile.h"
#include "ThornModernAdapters.h"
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

namespace
{
    I3DMathEngine* G_SpatialWriterMathEngine = nullptr; // DAT_06f61df0: retained, no Release.
}


namespace
{
    static const char* const kEntityTypeNames[] = {
        "UNKNOWN_ENTITY", "COMPOUND",    "DEFORMABLE", "CAMERA",     "MONITOR",
        "LIGHT",          "SOUND",       "MARKER",     "HARDPOINT",  "SCENE",
        "SUB_SCENE",      "MOTION_PATH", "DELETED",    "PSYS"};
    // Retail table PTR_s_UNDEFINED_EVENT_06f5e090 (indexed by FUN_06f27bf0);
    // spellings and order are the serializer/parser format.
    static const char* const kEventTypeNames[] = {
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
    static const char* const kAxisNames[] = {"X_AXIS",     "Y_AXIS",     "Z_AXIS",
                                             "NEG_X_AXIS", "NEG_Y_AXIS", "NEG_Z_AXIS"};

    const char* EntityTypeName(int Type)
    {
        if (Type < 0 || Type > kThornEntityPsys)
            return kEntityTypeNames[0];
        return kEntityTypeNames[Type];
    }

    const char* EventTypeName(int Type)
    {
        if (Type < 0 || Type > kThornEventTypeMax)
            return kEventTypeNames[0];
        // Retail maps the numeric ID to the table position first.
        static const int EventIds[] = {0, 10, 3, 11, 6, 8, 4, 5, 7, 2, 9, 12, 1,
                                        13, 14, 15, 16, 17, 18, 19};
        for (int Index = 0; Index < 20; ++Index)
        {
            if (EventIds[Index] == Type)
                return kEventTypeNames[Index];
        }
        return kEventTypeNames[0];
    }

    bool SpatialInSave(int Type)
    {
        return Type == kThornEntityCompound || Type == kThornEntityDeformable || Type == kThornEntityCamera || Type == kThornEntityLight || Type == kThornEntitySound || Type == kThornEntityMarker ||
               Type == kThornEntityScene || Type == kThornEntitySubScene || Type == kThornEntityMotionPath || Type == kThornEntityPsys;
    }

    // Holds the save file system (FUN_06f2d2c0); releases it on unwind.
    struct FThornSaveFileSystemOwner
    {
        IFileSystem* FileSystem;

        explicit FThornSaveFileSystemOwner(IFileSystem* InFileSystem)
            : FileSystem(InFileSystem)
        {
        }

        void Release()
        {
            if (FileSystem != nullptr)
            {
                FileSystem->Release();
                FileSystem = nullptr;
            }
        }

        ~FThornSaveFileSystemOwner() noexcept(false)
        {
            Release();
        }
    };

    struct FThornSaveBuf
    {
        FThornSaveFileSystemOwner FileSystemOwner;
        char* Data;
        int Len;
        int Cap;
        int StorageCapacity;

        explicit FThornSaveBuf(IFileSystem* InFileSystem, int Capacity = 512)
            : FileSystemOwner(InFileSystem), Data(nullptr), Len(0), Cap(Capacity),
              StorageCapacity(Capacity + 1)
        {
            // AddRef before the allocation.
            if (FileSystemOwner.FileSystem != nullptr)
                FileSystemOwner.FileSystem->AddRef();
            Data = new (std::nothrow) char[StorageCapacity];
        }

        ~FThornSaveBuf() noexcept(false)
        {
            // FUN_06f2ca00: no flush.
            delete[] Data;
            FileSystemOwner.Release();
        }

        FThornSaveBuf(const FThornSaveBuf&) = delete;
        FThornSaveBuf& operator=(const FThornSaveBuf&) = delete;
    };

    int SaveBufFlush(FThornSaveBuf* Buf)
    {
        // FUN_06f2ca80: one write, return value ignored; a short write still
        // discards the whole buffer and is not retried.
        if (Buf->Len == 0)
            return 0;
        unsigned long Written = 0;
        Buf->FileSystemOwner.FileSystem->Write(0, Buf->Data, static_cast<unsigned long>(Buf->Len),
                               &Written, nullptr);
        const int Result = Written == static_cast<unsigned long>(Buf->Len) ? 0 : -1;
        Buf->Len = 0;
        return Result;
    }

    int SaveBufSetCapacity(FThornSaveBuf* Buf, int Capacity)
    {
        const int Result = SaveBufFlush(Buf);
        if (Result != 0)
            return Result;
        delete[] Buf->Data;
        Buf->Data = nullptr;
        Buf->Cap = Capacity;
        Buf->StorageCapacity = Capacity;
        Buf->Data = new (std::nothrow) char[static_cast<unsigned int>(Capacity)];
        return 0;
    }

    int SaveBufAppendText(FThornSaveBuf* Buf, const char* Text)
    {
        // FUN_06f2cda0: strlen before the optional flush.
        const unsigned int Length = static_cast<unsigned int>(std::strlen(Text));
        int Result = 0;
        if (static_cast<unsigned int>(Buf->Len) + Length > static_cast<unsigned int>(Buf->Cap))
            Result = SaveBufFlush(Buf);

        // Copies through the NUL even when the flush failed; as in retail,
        // text longer than Cap overruns the buffer.
        char* Destination = Buf->Data + static_cast<unsigned int>(Buf->Len);
        const char* Cursor = Text;
        char Byte;
        do
        {
            Byte = *Cursor;
            ++Cursor;
            *Destination = Byte;
            ++Destination;
        }
        while (Byte != '\0');
        Buf->Len = static_cast<int>(static_cast<unsigned int>(Buf->Len) + Length);
        return Result;
    }

    // FUN_06f2cbb0: bounded format; on overflow flush and retry, then grow.
    int SaveBufAppendVariadic(FThornSaveBuf* Buf, const char* Format, ...)
    {
        va_list Args;
        va_list Attempt;
        va_start(Args, Format);
        va_copy(Attempt, Args);
        int Written = _vsnprintf(Buf->Data + static_cast<unsigned int>(Buf->Len),
            static_cast<unsigned int>(Buf->Cap) - static_cast<unsigned int>(Buf->Len),
            Format, Attempt);
        va_end(Attempt);
        if (Written < 0)
        {
            const int Result = SaveBufFlush(Buf);
            if (Result != 0)
            {
                va_end(Args);
                return Result;
            }
            va_copy(Attempt, Args);
            Written = _vsnprintf(Buf->Data + static_cast<unsigned int>(Buf->Len),
                static_cast<unsigned int>(Buf->Cap) - static_cast<unsigned int>(Buf->Len),
                Format, Attempt);
            va_end(Attempt);
            while (Written < 0)
            {
                // Resize result ignored; no retry bound, as in retail.
                SaveBufSetCapacity(Buf, static_cast<int>(static_cast<unsigned int>(Buf->Cap) * 2u));
                va_copy(Attempt, Args);
                Written = _vsnprintf(Buf->Data + static_cast<unsigned int>(Buf->Len),
                    static_cast<unsigned int>(Buf->Cap) - static_cast<unsigned int>(Buf->Len),
                    Format, Attempt);
                va_end(Attempt);
            }
        }
        va_end(Args);
        Buf->Len = static_cast<int>(static_cast<unsigned int>(Buf->Len) +
                                   static_cast<unsigned int>(Written));
        return 0;
    }

    // Each float is promoted to double once.
    int SaveBufAppendNamedFloat(FThornSaveBuf* Buf, const char* Format,
                                const char* Key, const float* Value)
    {
        const double Promoted = static_cast<double>(*Value);
        return SaveBufAppendVariadic(Buf, Format, Key, Promoted);
    }

    // FUN_06f2ce00 / FUN_06f2ce80: one integer argument, fixed scratch buffer.
    int SaveBufAppendInteger(FThornSaveBuf* Buf, const char* Format, int Value)
    {
        char Temporary[512];
        std::sprintf(Temporary, Format, Value);
        return SaveBufAppendText(Buf, Temporary);
    }

    int SaveBufAppendUnsigned(FThornSaveBuf* Buf, const char* Format, unsigned int Value)
    {
        char Temporary[512];
        std::sprintf(Temporary, Format, Value);
        return SaveBufAppendText(Buf, Temporary);
    }

    int SaveBufAppendLiteral(FThornSaveBuf* Buf, const char* Text)
    {
        char Temporary[512];
        std::sprintf(Temporary, "%s", Text);
        return SaveBufAppendText(Buf, Temporary);
    }

    // FUN_06f2ce40: the float is loaded only here.
    int SaveBufAppendFloat(FThornSaveBuf* Buf, const char* Format, const float* Value)
    {
        char Temporary[512];
        std::sprintf(Temporary, Format, static_cast<double>(*Value));
        return SaveBufAppendText(Buf, Temporary);
    }

    // Writer: zero-extended milliseconds, one float store.
    int SaveBufAppendUnsignedMilliseconds(FThornSaveBuf* Buf, const char* Format,
                                          unsigned int Milliseconds)
    {
        const __int64 ExtendedMilliseconds = Milliseconds;
        static const double GMillisecondsToSeconds = 0.001;
        const float Seconds = static_cast<float>(
            static_cast<double>(ExtendedMilliseconds) * GMillisecondsToSeconds);
        return SaveBufAppendFloat(Buf, Format, &Seconds);
    }

    // Event durations: signed dword, scaled in double.
    int SaveBufAppendSignedMilliseconds(FThornSaveBuf* Buf, const char* Format,
                                        const int* Milliseconds)
    {
        static const double GMillisecondsToSeconds = 0.001;
        const float Seconds = static_cast<float>(
            static_cast<double>(*Milliseconds) * GMillisecondsToSeconds);
        return SaveBufAppendFloat(Buf, Format, &Seconds);
    }

    int SaveBufAppendRawFloat(FThornSaveBuf* Buf, const char* Format, const float* Value)
    {
        return SaveBufAppendFloat(Buf, Format, Value);
    }

    // FUN_06f2cf10 / FUN_06f2d080: loads in Z/Y/X order, double args.
    int SaveBufAppendVector(FThornSaveBuf* Buf, const char* Format, const float* Values)
    {
        char Temporary[512];
        const double Z = static_cast<double>(Values[2]);
        const double Y = static_cast<double>(Values[1]);
        const double X = static_cast<double>(Values[0]);
        std::sprintf(Temporary, Format, X, Y, Z);
        return SaveBufAppendText(Buf, Temporary);
    }

    int SaveBufAppendVector(FThornSaveBuf* Buf, const char* Format, const Vector* Values)
    {
        return SaveBufAppendVector(Buf, Format, &Values->x);
    }

    // FUN_06f2cec0: reads [1], [2], [0], then sprintf.
    int SaveBufAppendColor(FThornSaveBuf* Buf, const char* Format, const int* Values)
    {
        char Temporary[512];
        const int Y = Values[1];
        const int Z = Values[2];
        const int X = Values[0];
        std::sprintf(Temporary, Format, X, Y, Z);
        return SaveBufAppendText(Buf, Temporary);
    }

    bool ShouldSaveNonzeroFloat(const float* Value)
    {
        const float Zero = 0.0f;
        unsigned char Emit;
        __asm {
            mov edx, Value
            fld dword ptr [edx]
            fcomp dword ptr Zero
            fnstsw ax
            test ah, 44h
            setp al
            mov Emit, al
        }
        // Equality skips; unordered and nonzero emit.
        return Emit != 0;
    }

    int SaveBufAppendPromotedFloatAsInteger(FThornSaveBuf* Buf, const char* Format, const float* Value)
    {
        // Retail quirk: passes the float promoted to double to sprintf("%d"),
        // which prints the double's low dword. That word is passed explicitly
        // here to avoid variadic UB.
        const double PromotedValue = static_cast<double>(*Value);
        int IntegerWord;
        static_assert(sizeof(PromotedValue) == 8 && sizeof(IntegerWord) == 4,
                      "Thorn writer requires an eight-byte double and four-byte int");
        std::memcpy(&IntegerWord, &PromotedValue, sizeof(IntegerWord));
        return SaveBufAppendInteger(Buf, Format, IntegerWord);
    }

    int SaveBufAppendIntegerAsDouble(FThornSaveBuf* Buf, unsigned int IntegerWord,
                                    const FThornEntitySnap* SecondaryDesc)
    {
        static_assert(sizeof(SecondaryDesc) == 4, "Thorn writer requires Win32 pointers");
        const unsigned int Words[2] = {IntegerWord,
            static_cast<unsigned int>(reinterpret_cast<ULONG_PTR>(SecondaryDesc))};
        double Payload;
        std::memcpy(&Payload, Words, sizeof(Payload));
        char Temporary[512];
        // Retail quirk: "%.6f" reads a double made of IntegerWord and the next
        // pushed argument. The va_list points at the bytes directly, since
        // passing a double by value would add an x87 load/store.
        va_list Args = reinterpret_cast<va_list>(&Payload);
        std::vsprintf(Temporary, "%.6f", Args);
        va_end(Args);
        return SaveBufAppendText(Buf, Temporary);
    }

    int SaveBufAppendStringValue(FThornSaveBuf* Buf, const char* Format, const char* Value)
    {
        // FUN_06f2cc90: heap scratch sized from the format and value lengths.
        if (Value == nullptr)
            Value = "NULL";
        const unsigned int AllocationSize = static_cast<unsigned int>(std::strlen(Format)) +
                                            static_cast<unsigned int>(std::strlen(Value)) + 2u;
        char* Temporary = static_cast<char*>(::operator new(AllocationSize));
        std::sprintf(Temporary, Format, Value);
        const unsigned int Pending = static_cast<unsigned int>(Buf->Len);
        const unsigned int FormattedLength = static_cast<unsigned int>(std::strlen(Temporary));
        unsigned int Remaining = AllocationSize;
        char* Cursor = Temporary;
        int Result = 0;
        if (Pending + FormattedLength > static_cast<unsigned int>(Buf->Cap))
            Result = SaveBufFlush(Buf);

        // Remaining is the allocation size only on the first test.
        while (Remaining > static_cast<unsigned int>(Buf->Cap))
        {
            const unsigned int ChunkLength = static_cast<unsigned int>(Buf->Cap);
            char* Destination = Buf->Data;
            Buf->Len = static_cast<int>(ChunkLength);
            std::strncpy(Destination, Cursor, ChunkLength);
            Cursor += static_cast<unsigned int>(Buf->Len);
            Remaining = static_cast<unsigned int>(std::strlen(Cursor));
            Result = SaveBufFlush(Buf);
        }
        if (Remaining != 0)
        {
            const int Written = std::sprintf(Buf->Data + static_cast<unsigned int>(Buf->Len), "%s", Cursor);
            Buf->Len = static_cast<int>(static_cast<unsigned int>(Buf->Len) +
                                       static_cast<unsigned int>(Written));
        }
        ::operator delete(Temporary);
        return Result;
    }

    // FUN_06f2c310: copy at most Capacity bytes, escaping \\ \r \n \b when
    // both bytes fit. Used for strings embedded in the saved Lua text.
    char* EscapeThornString(char* Destination, const char* Source, int Capacity)
    {
        if (Source == nullptr)
            return nullptr;
        // Port-only guard; the one retail caller passes a 1024-byte stack buffer.
        if (Destination == nullptr || Capacity <= 0)
            return nullptr;

        char* Out = Destination;
        int Remaining = Capacity;
        const char* In = Source;
        while (*In != '\0' && Remaining > 0)
        {
            char Escape = '\0';
            if (*In == '\\')
                Escape = '\\';
            else if (*In == '\r')
                Escape = 'r';
            else if (*In == '\n')
                Escape = 'n';
            else if (*In == '\b')
                Escape = 'b';

            if (Escape != '\0' && Remaining > 2)
            {
                *Out++ = '\\';
                *Out++ = Escape;
                Remaining -= 2;
            }
            else
            {
                *Out++ = *In;
                --Remaining;
            }
            ++In;
        }
        if (Remaining != 0)
            *Out = '\0';
        else
            *(Out - 1) = '\0';
        return Destination;
    }

    // FUN_06f2cb00: fixed scratch; the first token is used as the format itself.
    int SaveBufAppendStringFormat(FThornSaveBuf* Buf, const char* Token, char* Started)
    {
        char Temporary[512];
        if (*Started != '\0')
            std::sprintf(Temporary, " +%s", Token);
        else
            std::sprintf(Temporary, Token);
        *Started = '\x01'; // Set after the first sprintf.
        const unsigned int Pending = static_cast<unsigned int>(Buf->Len);
        const unsigned int Length = static_cast<unsigned int>(std::strlen(Temporary));
        int Result = 0;
        if (Pending + Length > static_cast<unsigned int>(Buf->Cap))
            Result = SaveBufFlush(Buf);
        const int Written = std::sprintf(Buf->Data + static_cast<unsigned int>(Buf->Len),
                                         "%s", Temporary);
        Buf->Len = static_cast<int>(static_cast<unsigned int>(Buf->Len) +
                                   static_cast<unsigned int>(Written));
        return Result;
    }

    const char* LightTypeName(int Type)
    {
        if (Type == kThornLightSpot)
            return "L_SPOT";
        if (Type == kThornLightDirect)
            return "L_DIRECT";
        return "L_POINT";
    }

    const char* FogModeName(int Mode)
    {
        if (Mode == kThornFogExp)
            return "F_EXP";
        if (Mode == kThornFogExp2)
            return "F_EXP2";
        if (Mode == kThornFogLinear)
            return "F_LINEAR";
        return "F_NONE";
    }

    // FUN_06f2c3e0: byte mask; each value is read after its key is written.
    void SaveFogProps(FThornSaveBuf* Buf, const FThornFog8* Props, unsigned char Mask)
    {
        if ((Mask & kThornFogBitOn) != 0)
        {
            SaveBufAppendStringValue(Buf, "%s = ", "fogon");
            SaveBufAppendStringValue(Buf, "%s, ", Props->On != 0 ? "Y" : "N");
        }
        if ((Mask & kThornFogBitTable) != 0)
        {
            SaveBufAppendStringValue(Buf, "%s = ", "fogtable");
            SaveBufAppendStringValue(Buf, "%s, ", Props->Table != 0 ? "Y" : "N");
        }
        if ((Mask & kThornFogBitColor) != 0)
        {
            SaveBufAppendStringValue(Buf, "%s = ", "fogcolor");
            SaveBufAppendColor(Buf, "{%d, %d, %d}, ", Props->Color);
        }
        if ((Mask & kThornFogBitMode) != 0)
        {
            SaveBufAppendStringValue(Buf, "%s = ", "fogmode");
            SaveBufAppendStringValue(Buf, "%s, ", FogModeName(Props->Mode));
        }
        if ((Mask & kThornFogBitStart) != 0)
        {
            SaveBufAppendStringValue(Buf, "%s = ", "fogstart");
            SaveBufAppendRawFloat(Buf, "%.6f, ", &Props->Start);
        }
        if ((Mask & kThornFogBitEnd) != 0)
        {
            SaveBufAppendStringValue(Buf, "%s = ", "fogend");
            SaveBufAppendRawFloat(Buf, "%.6f, ", &Props->End);
        }
        if ((Mask & kThornFogBitDensity) != 0)
        {
            SaveBufAppendStringValue(Buf, "%s = ", "fogdensity");
            SaveBufAppendRawFloat(Buf, "%.6f, ", &Props->Density);
        }
    }

    // FUN_06f2c8f0: byte mask; each value is read after its key is written.
    void SaveReverbProps(FThornSaveBuf* Buf, const FThornReverb4* Props, unsigned char Mask)
    {
        if ((Mask & kThornReverbBitEnvironment) != 0)
        {
            SaveBufAppendStringValue(Buf, "%s = ", "env");
            int Environment;
            std::memcpy(&Environment, &Props->Environment, sizeof(Environment));
            SaveBufAppendInteger(Buf, "%d, ", Environment);
        }
        if ((Mask & kThornReverbBitVolume) != 0)
        {
            SaveBufAppendStringValue(Buf, "%s = ", "vol");
            SaveBufAppendRawFloat(Buf, "%.6f, ", &Props->Volume);
        }
        if ((Mask & kThornReverbBitDecay) != 0)
        {
            SaveBufAppendStringValue(Buf, "%s = ", "decay");
            SaveBufAppendRawFloat(Buf, "%.6f, ", &Props->Decay);
        }
        if ((Mask & kThornReverbBitDamping) != 0)
        {
            SaveBufAppendStringValue(Buf, "%s = ", "damping");
            SaveBufAppendRawFloat(Buf, "%.6f, ", &Props->Damping);
        }
    }

    const char* YnToken(int Value) { return (Value != 0) ? "Y" : "N"; }

    void SaveLightKey(FThornSaveBuf* Buf, const char* Prefix, const char* Key)
    {
        SaveBufAppendStringValue(Buf, "%s", Prefix);
        SaveBufAppendStringValue(Buf, "%s = ", Key);
    }

    int SaveLightAngle(FThornSaveBuf* Buf, const float* Value)
    {
        const unsigned int ScaleBits = 0x42652ee0u;
        float Scale;
        std::memcpy(&Scale, &ScaleBits, sizeof(Scale));
        const float Scaled = *Value * Scale;
        return SaveBufAppendFloat(Buf, "%.6f, ", &Scaled);
    }

    // FUN_06f2c560: prefix, key, value and suffix calls per selected field.
    // Both retail callers ignore the result.
    void SaveLightProps(FThornSaveBuf* Buf, const char* Prefix, const char* Suffix,
                        const FThornLightProps* Props, unsigned int Mask)
    {
        if ((Mask & kThornLightBitOn) != 0)
        {
            SaveLightKey(Buf, Prefix, "on");
            SaveBufAppendStringValue(Buf, "%s, ", YnToken(Props->On));
            SaveBufAppendStringValue(Buf, "%s", Suffix);
        }
        if ((Mask & kThornLightBitColor) != 0)
        {
            SaveLightKey(Buf, Prefix, "color");
            SaveBufAppendColor(Buf, "{%d, %d, %d}, ", Props->Color);
            SaveBufAppendStringValue(Buf, "%s", Suffix);
        }
        if ((Mask & kThornLightBitDiffuse) != 0)
        {
            SaveLightKey(Buf, Prefix, "diffuse");
            SaveBufAppendVector(Buf, "{ %.6f, %.6f, %.6f }, ", Props->Diffuse);
            SaveBufAppendStringValue(Buf, "%s", Suffix);
        }
        if ((Mask & kThornLightBitSpecular) != 0)
        {
            SaveLightKey(Buf, Prefix, "specular");
            SaveBufAppendVector(Buf, "{ %.6f, %.6f, %.6f }, ", Props->Specular);
            SaveBufAppendStringValue(Buf, "%s", Suffix);
        }
        if ((Mask & kThornLightBitAmbient) != 0)
        {
            SaveLightKey(Buf, Prefix, "ambient");
            SaveBufAppendVector(Buf, "{ %.6f, %.6f, %.6f }, ", Props->Ambient);
            SaveBufAppendStringValue(Buf, "%s", Suffix);
        }
        if ((Mask & kThornLightBitDirection) != 0)
        {
            SaveLightKey(Buf, Prefix, "direction");
            SaveBufAppendVector(Buf, "{ %.6f, %.6f, %.6f }, ", &Props->Direction);
            SaveBufAppendStringValue(Buf, "%s", Suffix);
        }
        if ((Mask & kThornLightBitRange) != 0)
        {
            SaveLightKey(Buf, Prefix, "range");
            SaveBufAppendRawFloat(Buf, "%.6f, ", &Props->Range);
            SaveBufAppendStringValue(Buf, "%s", Suffix);
        }
        if ((Mask & kThornLightBitCutoff) != 0)
        {
            SaveLightKey(Buf, Prefix, "cutoff");
            SaveLightAngle(Buf, &Props->Cutoff);
            SaveBufAppendStringValue(Buf, "%s", Suffix);
        }
        if ((Mask & kThornLightBitType) != 0)
        {
            SaveLightKey(Buf, Prefix, "type");
            SaveBufAppendStringValue(Buf, "%s, ", LightTypeName(Props->Type));
            SaveBufAppendStringValue(Buf, "%s", Suffix);
        }
        if ((Mask & kThornLightBitTheta) != 0)
        {
            SaveLightKey(Buf, Prefix, "theta");
            SaveLightAngle(Buf, &Props->Theta);
            SaveBufAppendStringValue(Buf, "%s", Suffix);
        }
        if ((Mask & kThornLightBitAtten) != 0)
        {
            // Copied before the prefix append.
            float Atten[3];
            const float* Source = Props->Atten;
            Atten[0] = Source[0];
            Atten[1] = Source[1];
            Atten[2] = Source[2];
            SaveLightKey(Buf, Prefix, "atten");
            SaveBufAppendVector(Buf, "{ %.10f, %.10f, %.10f }, ", Atten);
            SaveBufAppendStringValue(Buf, "%s", Suffix);
        }
    }

    int SaveParamCurve(FThornSaveBuf* Buf, IParamCurve* Curve)
    {
        // FUN_06f2d120: the header is staged before the key callbacks and
        // appended with the first point; later points reuse the scratch from 0.
        const unsigned int Count = Curve->GetKeyCount();
        if (Count == 0)
            return -1;
        char Temporary[512];
        int HeaderLength = std::sprintf(Temporary,
            ", param_curve = {CLSID = \"%s\", points = {", Curve->GetClassId());
        int Result = 0;
        for (unsigned int Index = 0; Index < Count; ++Index)
        {
            const int Id = Curve->GetKeyId(static_cast<int>(Index));
            if (Id == -1)
                continue;
            float Values[4];
            if (Curve->ReadKey(Id, &Values[0], &Values[1], &Values[2], &Values[3]) == 0)
                continue;
            char* PointOutput = Temporary + HeaderLength;
            const char* PointFormat = "{ %.6f, %.6f, %.6f, %.6f },";
            const double W = static_cast<double>(Values[3]);
            const double Z = static_cast<double>(Values[2]);
            const double Y = static_cast<double>(Values[1]);
            const double X = static_cast<double>(Values[0]);
            std::sprintf(PointOutput, PointFormat, X, Y, Z, W);
            const unsigned int Length = static_cast<unsigned int>(std::strlen(Temporary));
            const bool bFlush = static_cast<unsigned int>(Buf->Len) + Length >
                static_cast<unsigned int>(Buf->Cap);
            const int AppendResult = SaveBufAppendText(Buf, Temporary);
            if (bFlush)
                Result = AppendResult; // Last flush replaces earlier results.
            HeaderLength = 0;
        }
        std::sprintf(Temporary, "}}");
        const bool bFlush = static_cast<unsigned int>(Buf->Len) + 2u >
            static_cast<unsigned int>(Buf->Cap);
        const int AppendResult = SaveBufAppendText(Buf, Temporary);
        return bFlush ? AppendResult : Result;
    }

    void SaveEventParamCurve(FThornSaveBuf* Buf, const FThornEventDesc* Descriptor)
    {
        if (Descriptor->ParamCurve == nullptr)
            return;
        SaveParamCurve(Buf, Descriptor->ParamCurve);
        // The period is read after the curve and flush callbacks.
        SaveBufAppendInteger(Buf, ", pcurve_period = %d", Descriptor->ParamCurvePeriod);
    }

    // FUN_06f2cf60: the matrix is passed in column order 0,3,6,1,4,7,2,5,8.
    int SaveMatrixValues(FThornSaveBuf* Buf, const char* Format, const Matrix* Orientation)
    {
        char Temporary[512];
        // Read order is retail's: two doubles, then seven float stores before
        // promotion.
        const double M22 = static_cast<double>(Orientation->E[2][2]);
        const double M12 = static_cast<double>(Orientation->E[1][2]);
        const volatile float M02 = Orientation->E[0][2];
        const volatile float M21 = Orientation->E[2][1];
        const volatile float M11 = Orientation->E[1][1];
        const volatile float M01 = Orientation->E[0][1];
        const volatile float M20 = Orientation->E[2][0];
        const volatile float M10 = Orientation->E[1][0];
        const volatile float M00 = Orientation->E[0][0];
        volatile double Arguments[9];
        Arguments[8] = M22;
        Arguments[7] = M12;
        Arguments[6] = static_cast<double>(M02);
        Arguments[5] = static_cast<double>(M21);
        Arguments[4] = static_cast<double>(M11);
        Arguments[3] = static_cast<double>(M01);
        Arguments[2] = static_cast<double>(M20);
        Arguments[1] = static_cast<double>(M10);
        Arguments[0] = static_cast<double>(M00);
        // x86 va_list over the nine doubles.
        va_list Args = reinterpret_cast<va_list>(const_cast<double*>(Arguments));
        std::vsprintf(Temporary, Format, Args);
        va_end(Args);
        return SaveBufAppendText(Buf, Temporary);
    }

    void SaveUseScriptDuration(FThornSaveBuf* Buf, const FThornEventDesc* Descriptor)
    {
        if ((Descriptor->Flags & kThornFlagUseScriptDuration) != 0)
            SaveBufAppendLiteral(Buf, ", flags = USE_SCRIPT_DURATION");
    }

    void SavePathAttachFlags(FThornSaveBuf* Buf, const FThornEventDesc* Descriptor, bool bAttach)
    {
        if ((Descriptor->Flags & (kThornFlagUseScriptDuration | kThornFlagPosition | kThornFlagOrientation | kThornFlagLookAt)) == 0)
            return;
        SaveBufAppendLiteral(Buf, ", flags =");
        char Started = '\0';
        if ((Descriptor->Flags & kThornFlagUseScriptDuration) != 0)
            SaveBufAppendStringFormat(Buf, " USE_SCRIPT_DURATION", &Started);
        if ((Descriptor->Flags & kThornFlagPosition) != 0)
            SaveBufAppendStringFormat(Buf, " POSITION", &Started);
        if ((Descriptor->Flags & kThornFlagOrientation) != 0)
            SaveBufAppendStringFormat(Buf, " ORIENTATION", &Started);
        if ((Descriptor->Flags & kThornFlagLookAt) != 0)
            SaveBufAppendStringFormat(Buf, " LOOK_AT", &Started);
        if ((Descriptor->Flags & kThornFlagEntityRelative) != 0)
            SaveBufAppendStringFormat(Buf, " ENTITY_RELATIVE", &Started);
        if (bAttach && (Descriptor->Flags & kThornFlagOrientRelative) != 0)
            SaveBufAppendStringFormat(Buf, " ORIENTATION_RELATIVE", &Started);
        if (bAttach && (Descriptor->Flags & kThornFlagParentChild) != 0)
            SaveBufAppendStringFormat(Buf, " PARENT_CHILD", &Started);
    }


}

GENRESULT FThornScene::SaveToFileSystem(IFileSystem* FileSystem, IThornComContext* ComContext,
                                       unsigned int SavedDurationMs)
{
    if (FileSystem == nullptr)
        return GR_GENERIC;

    FThornSaveBuf Buf(FileSystem);

    SaveBufAppendUnsignedMilliseconds(&Buf, "duration = %.3f;\r\n\r\n",
                                      SavedDurationMs);
    SaveBufAppendLiteral(&Buf, "entities =\r\n{\r\n");

    bool bWroteEntity = false;
    for (unsigned int Ordinal = 0; Ordinal < LiveEntityCount(); ++Ordinal)
    {
        const int Index = static_cast<int>(reinterpret_cast<INT_PTR>(
            EntityHandle(static_cast<int>(Ordinal))));
        if (Index == -1)
            continue;
        FThornEntitySnap* Entity = EntitySnap(Index);
        // Both are read before any text is written; results ignored.
        Vector Pos;
        Matrix Orient;
        GetEntityPos(Index, &Pos);
        GetEntityOrient(Index, &Orient);
        if (Entity == nullptr)
            continue;
        const int RegisteredType = Entity->Type; // Read before any text is written.
        if (!bWroteEntity)
            SaveBufAppendLiteral(&Buf, "\r\n\t{\r\n");
        else
            SaveBufAppendLiteral(&Buf, ",\r\n\r\n\t{\r\n");
        bWroteEntity = true;

        const char* Name = Entity->Name;
        // entity_name is written raw; only template_name is escaped.
        SaveBufAppendStringValue(&Buf, "\t\tentity_name = \"%s\",\r\n", Name);
        SaveBufAppendStringValue(&Buf, "\t\ttype = %s,\r\n", EntityTypeName(RegisteredType));
        // The template is read after the name/type writes.
        char TemplateScratch[1024];
        const char* TemplateName = "";
        const char* TemplateSource = Entity->TemplateName;
        if (TemplateSource != nullptr)
            TemplateName = EscapeThornString(TemplateScratch, TemplateSource,
                                             sizeof(TemplateScratch));
        SaveBufAppendStringValue(&Buf, "\t\ttemplate_name = \"%s\",\r\n", TemplateName);
        SaveBufAppendInteger(&Buf, "\t\tlt_grp = %d,", Entity->LtGrp);
        SaveBufAppendInteger(&Buf, " srt_grp = %d,", static_cast<signed char>(Entity->SrtGrp));
        SaveBufAppendInteger(&Buf, " usr_flg = %d", Entity->UsrFlg);

        if (Entity->Flags != 0)
        {
            char FlagStarted = '\0';
            unsigned int KnownFlags = kThornEntityFlagReference | kThornEntityFlagHidden;
            SaveBufAppendLiteral(&Buf, ",\r\n\t\tflags =");
            if ((Entity->Flags & kThornEntityFlagReference) != 0)
                SaveBufAppendStringFormat(&Buf, " REFERENCE", &FlagStarted);
            if ((Entity->Flags & kThornEntityFlagHidden) != 0)
                SaveBufAppendStringFormat(&Buf, " HIDDEN", &FlagStarted);
            const int Type = Entity->Type;
            if (Type == kThornEntityCompound || Type == kThornEntityDeformable || Type == kThornEntityPsys)
            {
                KnownFlags = kThornEntityFlagReference | kThornEntityFlagHidden | kThornEntityFlagLitAmbient | kThornEntityFlagLitDynamic;
                if ((Entity->Flags & kThornEntityFlagLitDynamic) != 0)
                    SaveBufAppendStringFormat(&Buf, " LIT_DYNAMIC", &FlagStarted);
                if ((Entity->Flags & kThornEntityFlagLitAmbient) != 0)
                    SaveBufAppendStringFormat(&Buf, " LIT_AMBIENT", &FlagStarted);
            }
            else if (Type == kThornEntitySound)
            {
                KnownFlags = kThornEntityFlagReference | kThornEntityFlagHidden | kThornEntityFlagSoundSpatial | kThornEntityFlagSoundStream | kThornEntityFlagSoundLoop;
                if ((Entity->Flags & kThornEntityFlagSoundSpatial) != 0)
                    SaveBufAppendStringFormat(&Buf, " SPATIAL", &FlagStarted);
                if ((Entity->Flags & kThornEntityFlagSoundLoop) != 0)
                    SaveBufAppendStringFormat(&Buf, " LOOP", &FlagStarted);
                if ((Entity->Flags & kThornEntityFlagSoundStream) != 0)
                    SaveBufAppendStringFormat(&Buf, " STREAM", &FlagStarted);
            }
            else if (Type == kThornEntityScene)
            {
                KnownFlags = kThornEntityFlagReference | kThornEntityFlagHidden | kThornEntityFlagFogPropsRemoved;
                if ((Entity->Flags & kThornEntityFlagFogPropsRemoved) != 0)
                    SaveBufAppendStringFormat(&Buf, " FOG_PROPS_REMOVED", &FlagStarted);
            }
            const unsigned int UnknownFlags = static_cast<unsigned int>(Entity->Flags) & ~KnownFlags;
            if (UnknownFlags != 0)
            {
                FDUMP(kFdumpNotice, "%s(%d) : NOTICE:General:%s",
                      "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\THORN\\LuaScriptParser.cpp",
                      0xa91, "Unknown flag value detected on entity\n");
                if (FlagStarted)
                    SaveBufAppendInteger(&Buf, "+", 0);
                SaveBufAppendInteger(&Buf, " %d", static_cast<int>(
                    static_cast<unsigned int>(Entity->Flags) & ~KnownFlags));
            }
        }

        if (SpatialInSave(Entity->Type))
        {
            SaveBufAppendLiteral(&Buf, ",\r\n\t\tspatialprops =\r\n\t\t{\r\n");
            SaveBufAppendVector(&Buf, "\t\t\tpos = { %.6f, %.6f, %.6f },\r\n", &Pos);
            SaveMatrixValues(&Buf,
                             "\t\t\torient = { { %.6f, %.6f, %.6f },{ %.6f, %.6f, %.6f },"
                             "{ %.6f, %.6f, %.6f } }\r\n", &Orient);
            SaveBufAppendLiteral(&Buf, "\t\t}");
        }

        if (Entity->Type == kThornEntityCamera)
        {
            SaveBufAppendLiteral(&Buf, ",\r\n\t\tcameraprops =\r\n\t\t{\r\n");
            SaveBufAppendRawFloat(&Buf, "\t\t\tfovh = %.6f,\r\n", &Entity->Fovh);
            SaveBufAppendRawFloat(&Buf, "\t\t\thvaspect = %.6f,\r\n", &Entity->Aspect);
            SaveBufAppendRawFloat(&Buf, "\t\t\tnearplane = %.6f,\r\n", &Entity->NearPlane);
            SaveBufAppendRawFloat(&Buf, "\t\t\tfarplane = %.6f\r\n", &Entity->FarPlane);
            SaveBufAppendLiteral(&Buf, "\t\t}");
        }
        else if (Entity->Type == kThornEntityDeformable)
        {
            SaveBufAppendLiteral(&Buf, ",\r\n\t\tcompoundprops =\r\n\t\t{\r\n");
            SaveBufAppendRawFloat(&Buf, "\t\t\tfloor_height = %.6f\r\n", &Entity->FloorHeight);
            SaveBufAppendLiteral(&Buf, "\t\t}");
        }
        else if (Entity->Type == kThornEntityLight)
        {
            SaveBufAppendLiteral(&Buf, ",\r\n\t\tlightprops =\r\n\t\t{\r\n");
            SaveLightProps(&Buf, "\t\t\t", "\r\n", &Entity->Light, 0xffffffffu);
            SaveBufAppendLiteral(&Buf, "\t\t}");
        }
        else if (Entity->Type == kThornEntitySound)
        {
            // Key and value in one FUN_06f2cbb0 call each.
            SaveBufAppendLiteral(&Buf, ",\r\n\t\taudioprops =\r\n\t\t{\r\n");
            SaveBufAppendNamedFloat(&Buf, "\t\t\t%s = %.6f,\r\n", "attenuation", &Entity->Audio[0]);
            SaveBufAppendNamedFloat(&Buf, "\t\t\t%s = %.6f,\r\n", "pan", &Entity->Audio[1]);
            SaveBufAppendNamedFloat(&Buf, "\t\t\t%s = %.6f,\r\n", "dmin", &Entity->Audio[2]);
            SaveBufAppendNamedFloat(&Buf, "\t\t\t%s = %.6f,\r\n", "dmax", &Entity->Audio[3]);
            SaveBufAppendVariadic(&Buf, "\t\t\t%s = %u,\r\n", "ain", BitsAsUInt(&Entity->Audio[4]));
            SaveBufAppendVariadic(&Buf, "\t\t\t%s = %u,\r\n", "aout", BitsAsUInt(&Entity->Audio[5]));
            SaveBufAppendNamedFloat(&Buf, "\t\t\t%s = %.6f,\r\n", "atout", &Entity->Audio[6]);
            SaveBufAppendNamedFloat(&Buf, "\t\t\t%s = %.6f,\r\n", "rmix", &Entity->Audio[7]);
            SaveBufAppendLiteral(&Buf, "\t\t}");
        }
        else if (Entity->Type == kThornEntityScene || Entity->Type == kThornEntitySubScene)
        {
            SaveBufAppendStringValue(&Buf, ",\r\n\t\tup = %s", kAxisNames[Entity->SceneBlob[5]]);
            SaveBufAppendStringValue(&Buf, ",\r\n\t\tfront = %s", kAxisNames[Entity->SceneBlob[6]]);
            SaveBufAppendColor(&Buf, ",\r\n\t\tambient = {%d,%d,%d}",
                               reinterpret_cast<const int*>(Entity->SceneBlob));
        }
        else if (Entity->Type == kThornEntityMotionPath)
        {
            SaveBufAppendLiteral(&Buf, ",\r\n\t\tpathprops =\r\n\t\t{\r\n");
            SaveBufAppendStringValue(&Buf, "\r\n\t\t\tpath_type = \"%s\"", Entity->MotionPath.PathType);
            IPersistString* Persist = Entity->MotionPath.MotionPath;
            if (Persist != nullptr)
            {
                const unsigned long Size = Persist->EstimateSize();
                if (Size != 0)
                {
                    char* Data = new char[Size + 1u];
                    // The path object is reread after the size call and allocation.
                    Entity->MotionPath.MotionPath->Save(Data, Size);
                    SaveBufAppendStringValue(&Buf, ",\r\n\t\t\tpath_data = \"%s\"\r\n", Data);
                    delete[] Data;
                }
            }
            SaveBufAppendLiteral(&Buf, "\t\t}");
        }
        else if (Entity->Type == kThornEntityPsys)
        {
            SaveBufAppendLiteral(&Buf, ",\r\n\t\tpsysprops =\r\n\t\t{\r\n");
            SaveBufAppendRawFloat(&Buf, "\t\t\tsparam = %.6f\r\n", &Entity->PsysSparam);
            SaveBufAppendLiteral(&Buf, "\t\t}");
        }

        const unsigned long PropCount = UserPropCount(Index);
        if (PropCount > 0)
        {
            SaveBufAppendLiteral(&Buf, ",\r\n\t\tuserprops =\r\n\t\t{\r\n");
            for (unsigned long Prop = 0; Prop < PropCount; ++Prop)
            {
                char* Value = nullptr;
                const char* Key = UserPropKey(Index, static_cast<int>(Prop));
                if (Key == nullptr)
                    continue;
                if (UserProp(reinterpret_cast<void*>(static_cast<INT_PTR>(Index)), Key, &Value) != GR_OK)
                    continue;
                SaveBufAppendStringValue(&Buf, "\t\t\t%s = ", Key);
                SaveBufAppendStringValue(&Buf, "\"%s\",\r\n", Value);
            }
            SaveBufAppendLiteral(&Buf, "\t\t}");
        }

        SaveBufAppendLiteral(&Buf, "\r\n\t}");
    }

    SaveBufAppendLiteral(&Buf, "\r\n};\r\n");
    SaveBufAppendLiteral(&Buf, "\r\nevents =\r\n{");

    for (unsigned int Index = 0; Index < static_cast<unsigned int>(MasterCount_); ++Index)
    {
        // One descriptor read serves all the writes below.
        FThornEventDesc* Descriptor = static_cast<FThornEventDesc*>(
            EventDescByIndex(static_cast<int>(Index)));
        FThornEntitySnap* Primary = EntitySnap(Descriptor->PrimaryIndex);
        FThornEntitySnap* Secondary = Descriptor->SecondaryIndex >= 0
            ? EntitySnap(Descriptor->SecondaryIndex) : nullptr;
        // The type name is looked up before any output.
        const char* EventName = EventTypeName(Descriptor->Type);
        SaveBufAppendStringValue(&Buf, "%s\r\n\t", Index == 0 ? "" : ",");
        SaveBufAppendUnsignedMilliseconds(&Buf, "{%.3f",
                                          static_cast<unsigned int>(Descriptor->StartMs));
        SaveBufAppendStringValue(&Buf, ", %s", EventName);
        SaveBufAppendStringValue(&Buf, ", {\"%s\"", Primary->Name);
        if (Secondary != nullptr)
            SaveBufAppendStringValue(&Buf, ", \"%s\"}", Secondary->Name);
        else
            SaveBufAppendLiteral(&Buf, "}");

        const int EvType = Descriptor->Type;
        if (EvType == kThornTypeSetCamera || EvType < kThornEventTypeMin ||
            EvType > kThornEventTypeMax)
        {
            SaveBufAppendLiteral(&Buf, "}");
            continue;
        }
        if (EvType == kThornTypeUserEvent)
        {
            SaveBufAppendLiteral(&Buf, ",  {");
            SaveBufAppendSignedMilliseconds(&Buf, "duration = %.3f", &Descriptor->DurationMs);
        }
        else if (EvType != kThornTypeStartMotion)
            SaveBufAppendSignedMilliseconds(&Buf, ", {duration = %.3f", &Descriptor->DurationMs);

        if (EvType == kThornTypeUserEvent)
        {
            if (Descriptor->EventFlags != 0)
                SaveBufAppendInteger(&Buf, ", event_flags = %d", Descriptor->EventFlags);
            // Size+1 allocation; the getter receives Size. Freed on every path.
            if (ComContext != nullptr)
            {
                FThornUserEventDesc* UserDescriptor = reinterpret_cast<FThornUserEventDesc*>(Descriptor);
                const unsigned int Size = ComContext->GetUserEventStringLength(UserDescriptor);
                if (Size != 0)
                {
                    char* Buffer = static_cast<char*>(::operator new(Size + 1u));
                    const GENRESULT Hr = ComContext->GetUserEventString(UserDescriptor, Buffer, Size);
                    if (Hr == GR_OK)
                        SaveBufAppendStringValue(&Buf, ", user_event_string = \"%s\"", Buffer);
                    ::operator delete(Buffer);
                }
            }
        }
        else if (EvType == kThornTypeStartSound)
        {
            const FThornSoundEventDesc* Packet = reinterpret_cast<const FThornSoundEventDesc*>(Descriptor);
            if (Packet->SoundStartTime != 0)
                SaveBufAppendInteger(&Buf, ", start_time = %d", Packet->SoundStartTime);
            if ((Descriptor->Flags & (kThornFlagUseScriptDuration | kThornFlagPosition | kThornFlagOrientation | kThornFlagLookAt)) != 0)
            {
                SaveBufAppendLiteral(&Buf, ", flags =");
                char Started = '\0';
                if ((Descriptor->Flags & kThornFlagUseScriptDuration) != 0)
                    SaveBufAppendStringFormat(&Buf, " USE_SCRIPT_DURATION", &Started);
                if ((Descriptor->Flags & kThornFlagSoundSpatial) != 0)
                    SaveBufAppendStringFormat(&Buf, " SPATIAL", &Started);
                if ((Descriptor->Flags & kThornFlagSoundLoop) != 0)
                    SaveBufAppendStringFormat(&Buf, " LOOP", &Started);
                if ((Descriptor->Flags & kThornFlagSoundStream) != 0)
                    SaveBufAppendStringFormat(&Buf, " STREAM", &Started);
            }
        }
        else if (EvType == kThornTypeLightPropAnim)
        {
            const FThornLightEventDesc* Packet = reinterpret_cast<const FThornLightEventDesc*>(Descriptor);
            SaveBufAppendLiteral(&Buf, ", lightprops = {");
            SaveLightProps(&Buf, "", "", &Packet->Target,
                           static_cast<unsigned int>(Packet->Mask));
            SaveBufAppendLiteral(&Buf, "}");
            SaveUseScriptDuration(&Buf, Descriptor);
            SaveEventParamCurve(&Buf, Descriptor);
        }
        else if (EvType == kThornTypeCameraPropAnim)
        {
            const FThornCameraEventDesc* Packet = reinterpret_cast<const FThornCameraEventDesc*>(Descriptor);
            static const char* const CameraKeys[] = {"fovh", "aspect", "near", "far"};
            static const int CameraBits[] = {
                kThornCamBitFovh, kThornCamBitAspect, kThornCamBitNear, kThornCamBitFar};
            SaveBufAppendLiteral(&Buf, ", cameraprops = {");
            bool bWroteCameraField = false;
            for (int Camera = 0; Camera < 4; ++Camera)
            {
                if ((Packet->Mask & CameraBits[Camera]) == 0)
                    continue;
                if (bWroteCameraField)
                    SaveBufAppendLiteral(&Buf, ", ");
                SaveBufAppendStringValue(&Buf, "%s = ", CameraKeys[Camera]);
                SaveBufAppendRawFloat(&Buf, "%.6f", &Packet->Target[Camera]);
                bWroteCameraField = true;
            }
            SaveBufAppendLiteral(&Buf, "}");
            SaveUseScriptDuration(&Buf, Descriptor);
            if (Descriptor->EventFlags != 0)
                SaveBufAppendInteger(&Buf, ", event_flags = %d", Descriptor->EventFlags);
            SaveEventParamCurve(&Buf, Descriptor);
        }
        else if (EvType == kThornTypePathAnim)
        {
            const FThornPathEventDesc* Packet = static_cast<const FThornPathEventDesc*>(
                static_cast<const void*>(Descriptor));
            SaveBufAppendRawFloat(&Buf, ", start_percent = %.6f", &Packet->StartPercent);
            SaveBufAppendRawFloat(&Buf, ", stop_percent = %.6f", &Packet->StopPercent);
            SaveBufAppendVector(&Buf, ", offset = { %.6f, %.6f, %.6f }", &Packet->Offset);
            SaveBufAppendStringValue(&Buf, ", up = %s", kAxisNames[Packet->LookAtUpAxis]);
            SaveBufAppendStringValue(&Buf, ", front = %s", kAxisNames[Packet->LookAtFrontAxis]);
            SavePathAttachFlags(&Buf, Descriptor, false);
            if (Descriptor->EventFlags != 0)
                SaveBufAppendInteger(&Buf, ", event_flags = %d", Descriptor->EventFlags);
            SaveEventParamCurve(&Buf, Descriptor);
        }
        else if (EvType == kThornTypeSpatialPropAnim)
        {
            const FThornSpatialEventDesc* Packet = reinterpret_cast<const FThornSpatialEventDesc*>(Descriptor);
            if (Packet->TargetPart != nullptr)
                SaveBufAppendStringValue(&Buf, ", target_part = \"%s\"", Packet->TargetPart);
            SaveBufAppendLiteral(&Buf, Packet->TargetType == kThornTargetHardpoint ? ", target_type = HARDPOINT"
                : Packet->TargetType == kThornTargetPart ? ", target_type = PART" : ", target_type = ROOT");
            SaveBufAppendLiteral(&Buf, ", spatialprops = {");
            // Retail quirk: only the position branch sets the comma flag, so
            // orient followed by axisrot without pos gets no separating comma.
            const bool bWrotePosition = (Packet->Mask & kThornSpatialBitPos) != 0;
            if (bWrotePosition)
            {
                // Copied before the key is written.
                Vector Position;
                std::memcpy(&Position, &Packet->Position, sizeof(Position));
                SaveBufAppendStringValue(&Buf, "%s = ", "pos");
                SaveBufAppendVector(&Buf, "{ %.6f, %.6f, %.6f }", &Position);
            }
            if ((Packet->Mask & kThornSpatialBitOrient) != 0)
            {
                if (bWrotePosition)
                    SaveBufAppendLiteral(&Buf, ", ");
                if ((Descriptor->Flags & kThornFlagQuatOrient) != 0)
                {
                    // Retail quirk: converts to a matrix (math +0x54) and prints
                    // its first four values (column order) as q_orient.
                    if (G_SpatialWriterMathEngine == nullptr)
                        G_SpatialWriterMathEngine = ThornAcquire3DMathEngine();
                    Quaternion Quat;
                    // Raw W/X/Y/Z, read after the lazy acquire.
                    std::memcpy(&Quat, &Packet->Quaternion, sizeof(Quat));
                    Matrix Orientation;
                    G_SpatialWriterMathEngine->QuaternionToMatrix(Orientation, Quat);
                    Matrix PrintedOrientation;
                    std::memcpy(&PrintedOrientation, Orientation.E, sizeof(PrintedOrientation));
                    SaveMatrixValues(&Buf, "q_orient = { %.6f, %.6f, %.6f, %.6f }", &PrintedOrientation);
                }
                else
                {
                    Matrix PrintedOrientation;
                    std::memcpy(&PrintedOrientation, &Packet->Orient, sizeof(PrintedOrientation));
                    SaveMatrixValues(&Buf,
                                     "orient = { { %.6f, %.6f, %.6f },{ %.6f, %.6f, %.6f },"
                                     "{ %.6f, %.6f, %.6f } }", &PrintedOrientation);
                }
            }
            if ((Packet->Mask & kThornSpatialBitAxisRot) != 0)
            {
                if (bWrotePosition)
                    SaveBufAppendLiteral(&Buf, ", ");
                SaveBufAppendStringValue(&Buf, "%s = ", "axisrot");
                SaveBufAppendRawFloat(&Buf, "{%.6f, ", &Packet->AxisRotAngle);
                SaveBufAppendStringValue(&Buf, "%s}", kAxisNames[Packet->AxisRotAxis]);
            }
            SaveBufAppendLiteral(&Buf, "}");
            SaveUseScriptDuration(&Buf, Descriptor);
            if (Descriptor->EventFlags != 0)
                SaveBufAppendInteger(&Buf, ", event_flags = %d", Descriptor->EventFlags);
            SaveEventParamCurve(&Buf, Descriptor);
        }
        else if (EvType == kThornTypeAttachEntity)
        {
            const FThornAttachEventDesc* Packet = reinterpret_cast<const FThornAttachEventDesc*>(Descriptor);
            SaveBufAppendVector(&Buf, ", offset = { %.6f, %.6f, %.6f }", &Packet->Offset);
            SaveBufAppendStringValue(&Buf, ", up = %s", kAxisNames[Packet->UpAxis]);
            SaveBufAppendStringValue(&Buf, ", front = %s", kAxisNames[Packet->FrontAxis]);
            if (Packet->TargetPart != nullptr)
                SaveBufAppendStringValue(&Buf, ", target_part = \"%s\"", Packet->TargetPart);
            SaveBufAppendLiteral(&Buf, Packet->TargetType == kThornTargetHardpoint ? ", target_type = HARDPOINT"
                : Packet->TargetType == kThornTargetPart ? ", target_type = PART" : ", target_type = ROOT");
            SavePathAttachFlags(&Buf, Descriptor, true);
        }
        else if (EvType == kThornTypeConnectHardpoints)
        {
            const FThornConnectEventDesc* Packet = reinterpret_cast<const FThornConnectEventDesc*>(Descriptor);
            SaveBufAppendStringValue(&Buf, ", hardpoint = \"%s\"", Packet->Hardpoint);
            SaveBufAppendStringValue(&Buf, ", parent_hardpoint = \"%s\"", Packet->ParentHardpoint);
            SaveUseScriptDuration(&Buf, Descriptor);
        }
        else if (EvType == kThornTypeStartMotion)
        {
            const FThornMotionEventDesc* Packet = reinterpret_cast<const FThornMotionEventDesc*>(Descriptor);
            if (Packet->Animation != nullptr)
                SaveBufAppendStringValue(&Buf, ", {animation = \"%s\"", Packet->Animation);
            if (Packet->LockedBone != nullptr)
                SaveBufAppendStringValue(&Buf, ", locked_bone = \"%s\"", Packet->LockedBone);
            SaveBufAppendSignedMilliseconds(&Buf, ", duration = %.3f", &Descriptor->DurationMs);
            if (ShouldSaveNonzeroFloat(&Packet->StartTime))
                SaveBufAppendRawFloat(&Buf, ", start_time = %.3f", &Packet->StartTime);
            if (ShouldSaveNonzeroFloat(&Packet->TransTime))
                SaveBufAppendRawFloat(&Buf, ", trans_time = %.3f", &Packet->TransTime);
            if (ShouldSaveNonzeroFloat(&Packet->TimeScale))
                SaveBufAppendRawFloat(&Buf, ", time_scale = %.6f", &Packet->TimeScale);
            if (ShouldSaveNonzeroFloat(&Packet->Weight))
                SaveBufAppendRawFloat(&Buf, ", weight = %.6f", &Packet->Weight);
            // Tests the primary entity's type (read earlier), after weight.
            if (Primary->Type == kThornEntityDeformable)
                SaveBufAppendRawFloat(&Buf, ", heading = %.6f", &Packet->Heading);
            else if (ShouldSaveNonzeroFloat(&Packet->TransScale))
                SaveBufAppendRawFloat(&Buf, ", trans_scale = %.6f", &Packet->TransScale);
            SaveUseScriptDuration(&Buf, Descriptor);
        }
        else if (EvType == kThornTypeStartIk)
        {
            const FThornStartIkDesc* Packet = reinterpret_cast<const FThornStartIkDesc*>(Descriptor);
            SaveBufAppendStringValue(&Buf, ", end_effector = \"%s\"", Packet->EndEffector);
            SaveBufAppendInteger(&Buf, ", count_to_root = %d", Packet->CountToRoot);
            if (Packet->TargetPart != nullptr)
                SaveBufAppendStringValue(&Buf, ", target_part = \"%s\"", Packet->TargetPart);
            SaveBufAppendLiteral(&Buf, Packet->TargetType == kThornTargetHardpoint ? ", target_type = HARDPOINT"
                : Packet->TargetType == kThornTargetPart ? ", target_type = PART" : ", target_type = ROOT");
            SaveBufAppendRawFloat(&Buf, ", damping = %.6f", &Packet->Damping);
            SaveBufAppendStringValue(&Buf, ", up = %s", kAxisNames[Packet->LookAtUpAxis]);
            SaveBufAppendStringValue(&Buf, ", front = %s", kAxisNames[Packet->LookAtFrontAxis]);
            SaveBufAppendInteger(&Buf, ", point_at = %d", static_cast<int>(Packet->bPointAt));
            SaveBufAppendInteger(&Buf, ", move_to = %d", static_cast<int>(Packet->bMoveTo));
            SaveBufAppendRawFloat(&Buf, ", transition_duration = %.3f", &Packet->TransitionDuration);
            SaveUseScriptDuration(&Buf, Descriptor);
        }
        else if (EvType == kThornTypeStartSubScene)
        {
            const FThornSubSceneEventDesc* Packet = reinterpret_cast<const FThornSubSceneEventDesc*>(Descriptor);
            if (ShouldSaveNonzeroFloat(&Packet->StartTime))
                SaveBufAppendPromotedFloatAsInteger(&Buf, ", start_time = %d", &Packet->StartTime);
            // Flags are reread around the prefix append.
            if ((Descriptor->Flags & kThornFlagUseScriptDuration) != 0)
            {
                SaveBufAppendLiteral(&Buf, ", flags =");
                char Started = '\0';
                if ((Descriptor->Flags & kThornFlagUseScriptDuration) != 0)
                    SaveBufAppendStringFormat(&Buf, " USE_SCRIPT_DURATION", &Started);
            }
        }
        else if (EvType == kThornTypePsysPropAnim)
        {
            const FThornPsysPropEventDesc* Packet = reinterpret_cast<const FThornPsysPropEventDesc*>(Descriptor);
            if (Descriptor->EventFlags != 0)
                SaveBufAppendInteger(&Buf, ", event_flags = %d", Descriptor->EventFlags);
            SaveBufAppendLiteral(&Buf, ", psysprops = {");
            if ((Packet->Mask & kThornPsysBitSparam) != 0)
            {
                SaveBufAppendStringValue(&Buf, "%s = ", "sparam");
                SaveBufAppendRawFloat(&Buf, "%.6f", &Packet->Sparam);
            }
            SaveBufAppendLiteral(&Buf, "}");
            SaveEventParamCurve(&Buf, Descriptor);
        }
        else if (EvType == kThornTypeAudioPropAnim)
        {
            const FThornAudioPropEventDesc* Packet = reinterpret_cast<const FThornAudioPropEventDesc*>(Descriptor);
            static const char* const AudioKeys[] = {
                "attenuation", "pan", "dmin", "dmax", "ain", "aout", "atout", "rmix"};
            static const int AudioBits[] = {0x1, 0x2, 0x4, 0x8, 0x10, 0x20, 0x40, 0x80};
            SaveBufAppendLiteral(&Buf, ", audioprops = {");
            bool bWroteAudioField = false;
            for (int Audio = 0; Audio < 8; ++Audio)
            {
                if ((Packet->Mask & AudioBits[Audio]) == 0)
                    continue;
                if (bWroteAudioField)
                    SaveBufAppendLiteral(&Buf, ", ");
                SaveBufAppendStringValue(&Buf, "%s = ", AudioKeys[Audio]);
                if (Audio == 4 || Audio == 5)
                {
                    const FThornEntitySnap* SecondaryDesc = Secondary != nullptr
                        ? Secondary : nullptr;
                    SaveBufAppendIntegerAsDouble(&Buf, static_cast<unsigned int>(Audio == 4 ? Packet->Target.Ain : Packet->Target.Aout),
                                                 SecondaryDesc);
                }
                else
                {
                    const float* Fields[8] = {&Packet->Target.Attenuation, &Packet->Target.Pan,
                        &Packet->Target.Dmin, &Packet->Target.Dmax, nullptr, nullptr,
                        &Packet->Target.Atout, &Packet->Target.Rmix};
                    SaveBufAppendRawFloat(&Buf, "%.6f", Fields[Audio]);
                }
                bWroteAudioField = true;
            }
            SaveBufAppendLiteral(&Buf, "}");
            SaveUseScriptDuration(&Buf, Descriptor);
            SaveEventParamCurve(&Buf, Descriptor);
        }
        else if (EvType == kThornTypeFogPropAnim)
        {
            const FThornFogEventDesc* Packet = reinterpret_cast<const FThornFogEventDesc*>(Descriptor);
            if (Descriptor->EventFlags != 0)
                SaveBufAppendInteger(&Buf, ", event_flags = %d", Descriptor->EventFlags);
            SaveBufAppendLiteral(&Buf, ", fogprops = {");
            SaveFogProps(&Buf, &Packet->Target, static_cast<unsigned char>(Packet->Mask));
            SaveBufAppendLiteral(&Buf, "}");
            SaveEventParamCurve(&Buf, Descriptor);
        }
        else if (EvType == kThornTypeReverbPropAnim)
        {
            const FThornReverbEventDesc* Packet = reinterpret_cast<const FThornReverbEventDesc*>(Descriptor);
            if (Descriptor->EventFlags != 0)
                SaveBufAppendInteger(&Buf, ", event_flags = %d", Descriptor->EventFlags);
            SaveBufAppendLiteral(&Buf, ", reverbprops = {");
            SaveReverbProps(&Buf, &Packet->Target, static_cast<unsigned char>(Packet->Mask));
            SaveBufAppendLiteral(&Buf, "}");
            SaveEventParamCurve(&Buf, Descriptor);
        }
        else if (EvType == kThornTypeFloorHeightAnim)
        {
            const FThornFloorEventDesc* Packet = reinterpret_cast<const FThornFloorEventDesc*>(Descriptor);
            if (Packet->TargetPart != nullptr)
                SaveBufAppendStringValue(&Buf, ", target_part = \"%s\"", Packet->TargetPart);
            SaveBufAppendLiteral(&Buf, Packet->TargetType == kThornTargetHardpoint ? ", target_type = HARDPOINT"
                : Packet->TargetType == kThornTargetPart ? ", target_type = PART" : ", target_type = ROOT");
            SaveBufAppendRawFloat(&Buf, ", floor_height = %.6f", &Packet->FloorHeight);
            SaveUseScriptDuration(&Buf, Descriptor);
            if (Descriptor->EventFlags != 0)
                SaveBufAppendInteger(&Buf, ", event_flags = %d", Descriptor->EventFlags);
            SaveEventParamCurve(&Buf, Descriptor);
        }
        else if (EvType == kThornTypeSubtitle)
        {
            const FThornSubtitleEventDesc* Packet = reinterpret_cast<const FThornSubtitleEventDesc*>(Descriptor);
            if (Packet->Strid != 0)
                SaveBufAppendUnsigned(&Buf, ", strid = %u", Packet->Strid);
        }
        // Shared tail of these eight branches.
        if (EvType == kThornTypeStartMotion || EvType == kThornTypeStartSound ||
            EvType == kThornTypeStartIk || EvType == kThornTypeAttachEntity ||
            EvType == kThornTypeConnectHardpoints || EvType == kThornTypeStartSubScene ||
            EvType == kThornTypeSubtitle || EvType == kThornTypeStartPsys)
        {
            if (Descriptor->EventFlags != 0)
                SaveBufAppendInteger(&Buf, ", event_flags = %d", Descriptor->EventFlags);
        }

        // Two separate appends, as in retail.
        SaveBufAppendLiteral(&Buf, "}");
        SaveBufAppendLiteral(&Buf, "}");
    }

    SaveBufAppendLiteral(&Buf, "\r\n};\r\n");

    // The final flush status is discarded.
    SaveBufFlush(&Buf);
    return GR_OK;
}
