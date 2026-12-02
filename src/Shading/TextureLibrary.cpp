// The texture library service: loads the "Texture library" node of a file (DDS and TGA mip
// levels, cube maps, animated frames), chooses pixel formats from the texture format table,
// uploads the levels through the render pipeline, and finds textures by name CRC. Declared in
// g_TextureLibrary.h.
//
// Retail: Shading.dll, Src\Shading\g_TextureLibrary\g_TextureLibrary.cpp.

#include "TextureLibrary.h"
#include "msvcrt_compat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates
#include "render/slots.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "render/d3d8_min.h"

namespace
{
    static const unsigned long FOUR_CC_DXT1 = 0x31545844;
    static const unsigned long FOUR_CC_DXT2 = 0x32545844;
    static const unsigned long FOUR_CC_DXT3 = 0x33545844;
    static const unsigned long FOUR_CC_DXT4 = 0x34545844;
    static const unsigned long FOUR_CC_DXT5 = 0x35545844;
    static const unsigned long FOUR_CC_DAOP = 0x504F4144;
    static const unsigned long FOUR_CC_DAOT = 0x544F4144;
    static const unsigned long FOUR_CC_DAA1 = 0x31414144;
    static const unsigned long FOUR_CC_DAA4 = 0x34414144;
    static const unsigned long FOUR_CC_DAA8 = 0x38414144;
    static const unsigned long SHADING_DDSD_PITCH = 0x8; // DDSD_PITCH in the DDS header flags

    // DAT_06ed57c4 stride 0x34. FUN_06ebea90 pairs (value, mask=-1 if set).
    struct TextureFormatMap
    {
        unsigned long value[6];
        unsigned long mask[6];
        unsigned long fourCc;
    };

    std::vector<TextureFormatMap> g_FormatMaps;

    // Profile numbers accept a narrower syntax than general C integer parsing.
    char g_ProfileValue[0x401]; // DAT_06ed5860 shared profile scratch.

    unsigned long ParseRetailProfileInteger(char* value)
    {
        const size_t span = std::strspn(value, "0123456789truefalsynoxTRUEFALSYNOX+-");
        if (span != 0)
            value[span] = '\0';
        if (_stricmp(value, "true") == 0 || _stricmp(value, "yes") == 0)
            return 1;
        if (_stricmp(value, "false") == 0 || _stricmp(value, "no") == 0)
            return 0;
        if (std::strchr(value, 'x') != nullptr || std::strchr(value, 'X') != nullptr)
            return std::strtoul(value, nullptr, 16);
        return (unsigned long)MsvcrtAtoi(value);
    }

    // FUN_06ec09a0: the supplied output survives a failed parser acquisition.
    unsigned long ReadProfileInteger(ICOManager* manager, IProfileParser* suppliedParser,
                                     const char* sectionName, const char* key,
                                     unsigned long defaultValue, unsigned long* out)
    {
        unsigned long localValue;
        unsigned long* value = out != nullptr ? out : &localValue;
        IProfileParser* parser = suppliedParser;
        if (parser != nullptr)
            parser->AddRef();
        else if (manager->QueryInterface(Iids::g_ProfileParser,
                                        (void**)&parser) != GR_OK)
        {
            const unsigned long result = *value;
            if (parser != nullptr)
                parser->Release();
            return result;
        }
        *value = defaultValue;
        void* section = parser->OpenSection(sectionName, 3);
        if (section != nullptr)
        {
            if (parser->GetString(section, key, g_ProfileValue, 0x400) != 0)
                *value = ParseRetailProfileInteger(g_ProfileValue);
            parser->CloseSection(section);
        }
        const unsigned long result = *value;
        if (parser != nullptr)
            parser->Release();
        return result;
    }

    void FormatMapClear()
    {
        g_FormatMaps.clear();
    }

    void FormatMapAppend(int field0, int field1, int field2, int field3, int field4, int field5,
                         unsigned long fourCc)
    {
        TextureFormatMap entry;
        std::memset(&entry, 0, sizeof(entry));
        const int fields[6] = {field0, field1, field2, field3, field4, field5};
        for (int index = 0; index < 6; ++index)
        {
            if (fields[index] >= 0)
            {
                entry.value[index] = (unsigned long)fields[index];
                entry.mask[index] = 0xFFFFFFFF;
            }
        }
        entry.fourCc = fourCc;
        g_FormatMaps.push_back(entry);
    }

    void FormatMapLoadDefaults()
    {
        // FUN_06ebec10 hardcoded rows before IProfileParser "TextureFormatMaps".
        FormatMapClear();
        FormatMapAppend(8, 8, 8, 8, -1, 0, FOUR_CC_DAOP);
        FormatMapAppend(-1, -1, -1, -1, 1, 0, FOUR_CC_DAA1);
        FormatMapAppend(-1, -1, -1, -1, 4, 0, FOUR_CC_DAA4);
        FormatMapAppend(-1, -1, -1, -1, 8, 0, FOUR_CC_DAA8);
        FormatMapAppend(-1, -1, -1, -1, -1, 0, FOUR_CC_DAOT);
        FormatMapAppend(-1, -1, -1, -1, -1, 1, FOUR_CC_DAA1);
        FormatMapAppend(-1, -1, -1, -1, -1, 4, FOUR_CC_DAA4);
        FormatMapAppend(-1, -1, -1, -1, -1, -1, FOUR_CC_DAA8);
    }

    void SkipFormatMapCharacters(char*& cursor, const char* characters)
    {
        while (*cursor != '\0' && std::strchr(characters, *cursor) != nullptr)
            ++cursor;
    }

    int ParseFormatMapField(char*& cursor, const char* whitespace, bool advance)
    {
        // FUN_06ebec10: the token start is taken before whitespace is skipped.
        char* start = cursor;
        SkipFormatMapCharacters(cursor, whitespace);
        SkipFormatMapCharacters(cursor, "1234567890*");
        *cursor = '\0';
        if (advance)
            ++cursor; // Includes a NUL terminator: retail does not restore it.
        return std::strchr(start, '*') == nullptr ? MsvcrtAtoi(start) : -1;
    }

    void FormatMapParseLine(char* line)
    {
        char* semi = std::strchr(line, ';');
        if (semi != nullptr)
            *semi = '\0';
        char* key = line;
        SkipFormatMapCharacters(key, " \t");
        if (_strnicmp(key, "clear", 3) == 0)
        {
            FormatMapClear();
            return;
        }
        char* value = key;
        while (*value != '\0' && *value != '=')
            ++value;
        *value = '\0';
        ++value;
        SkipFormatMapCharacters(value, " \t");
        if (*value == '\0')
            return;

        char* field = key;
        const int f0 = ParseFormatMapField(field, " \t", true);
        const int f1 = ParseFormatMapField(field, " \t:", true);
        const int f2 = ParseFormatMapField(field, " \t:", true);
        const int f3 = ParseFormatMapField(field, " \t:", true);
        const int f4 = ParseFormatMapField(field, " \t:", true);
        const int f5 = ParseFormatMapField(field, " \t:", false);
        const unsigned long fourCc = (unsigned char)value[0] |
            ((unsigned long)(unsigned char)value[1] << 8) |
            ((unsigned long)(unsigned char)value[2] << 16) |
            ((unsigned long)(unsigned char)value[3] << 24);
        FormatMapAppend(f0, f1, f2, f3, f4, f5, fourCc);
    }

    void FormatMapLoadFromParser(IProfileParser* parser)
    {
        void* section = parser->OpenSection("TextureFormatMaps", 3);
        if (section == nullptr)
            return;
        char line[1024]; // Retail ReadLine buffer is not cleared between reads.
        unsigned long lineIndex = 0;
        while (parser->ReadLine(section, lineIndex, line, sizeof(line)) != 0)
        {
            ++lineIndex;
            FormatMapParseLine(line);
        }
        parser->CloseSection(section);
    }

    Genresult InitializeFormatMaps()
    {
        // FUN_06ebec10: defaults precede the independent profile-parser QI.
        FormatMapLoadDefaults();
        ICOManager* manager = DACOM_Acquire();
        IProfileParser* parser = nullptr;
        if (manager->QueryInterface(Iids::g_ProfileParser,
                                    (void**)&parser) >= 0)
            FormatMapLoadFromParser(parser);
        if (parser != nullptr)
            parser->Release();
        return GR_OK;
    }

    int FourCcToFormatID(unsigned long fourCc)
    {
        // FUN_06ed0b80: scan DAT_06ed51d8 ids 9…0x15, miss → 0.
        for (int index = 9; index < PIXEL_FORMAT_FOUR_CC_COUNT; ++index)
        {
            if (g_PixelFormatFourCc[index] == fourCc)
                return index;
        }
        return 0;
    }

    struct TextureFormatChannel
    {
        unsigned long bitCount;
        unsigned long mask;
        unsigned long shift;
        unsigned long expansionShift;
    };

    // Full private DAT_06ed5230 record, including masks and shifts. This is
    // texture conversion data, not a VC6 container or a cross-DLL structure.
    struct TextureFormatDescriptor
    {
        unsigned long id;
        unsigned long bitsPerPixel;
        TextureFormatChannel red;
        TextureFormatChannel green;
        TextureFormatChannel blue;
        TextureFormatChannel alpha;
        unsigned char hasAlpha;
        unsigned char padding[3];
    };
    static_assert(sizeof(TextureFormatDescriptor) == 0x4c, "Texture format descriptor");

    const TextureFormatDescriptor g_TextureFormatDescriptors[15] =
    {
        {0u, 0u, {0u, 0u, 0u, 0u}, {0u, 0u, 0u, 0u}, {0u, 0u, 0u, 0u}, {0u, 0u, 0u, 0u}, 0, {0, 0, 0}},
        {1u, 8u, {0u, 0u, 0u, 0u}, {0u, 0u, 0u, 0u}, {0u, 0u, 0u, 0u}, {0u, 0u, 0u, 0u}, 0, {0, 0, 0}},
        {2u, 24u, {8u, 16711680u, 16u, 0u}, {8u, 65280u, 8u, 0u}, {8u, 255u, 0u, 0u}, {0u, 0u, 0u, 0u}, 0, {0, 0, 0}},
        {3u, 16u, {5u, 63488u, 11u, 3u}, {6u, 2016u, 5u, 2u}, {5u, 31u, 0u, 3u}, {0u, 0u, 0u, 0u}, 0, {0, 0, 0}},
        {4u, 16u, {5u, 31744u, 10u, 3u}, {5u, 992u, 5u, 3u}, {5u, 31u, 0u, 3u}, {0u, 0u, 0u, 0u}, 0, {0, 0, 0}},
        {5u, 16u, {4u, 3840u, 8u, 4u}, {4u, 240u, 4u, 4u}, {4u, 15u, 0u, 4u}, {4u, 61440u, 12u, 4u}, 1, {0, 0, 0}},
        {6u, 16u, {5u, 31744u, 10u, 3u}, {5u, 992u, 5u, 3u}, {5u, 31u, 0u, 3u}, {1u, 32768u, 15u, 7u}, 1, {0, 0, 0}},
        {7u, 32u, {8u, 16711680u, 16u, 0u}, {8u, 65280u, 8u, 0u}, {8u, 255u, 0u, 0u}, {8u, 4278190080u, 24u, 0u}, 1, {0, 0, 0}},
        {8u, 32u, {8u, 16711680u, 16u, 0u}, {8u, 65280u, 8u, 0u}, {8u, 255u, 0u, 0u}, {0u, 0u, 0u, 0u}, 0, {0, 0, 0}},
        {9u, 0u, {0u, 0u, 0u, 0u}, {0u, 0u, 0u, 0u}, {0u, 0u, 0u, 0u}, {0u, 0u, 0u, 0u}, 0, {0, 0, 0}},
        {10u, 0u, {0u, 0u, 0u, 0u}, {0u, 0u, 0u, 0u}, {0u, 0u, 0u, 0u}, {1u, 0u, 0u, 0u}, 1, {0, 0, 0}},
        {11u, 0u, {0u, 0u, 0u, 0u}, {0u, 0u, 0u, 0u}, {0u, 0u, 0u, 0u}, {0u, 0u, 0u, 0u}, 1, {0, 0, 0}},
        {12u, 0u, {0u, 0u, 0u, 0u}, {0u, 0u, 0u, 0u}, {0u, 0u, 0u, 0u}, {0u, 0u, 0u, 0u}, 1, {0, 0, 0}},
        {13u, 0u, {0u, 0u, 0u, 0u}, {0u, 0u, 0u, 0u}, {0u, 0u, 0u, 0u}, {0u, 0u, 0u, 0u}, 1, {0, 0, 0}},
        {14u, 0u, {0u, 0u, 0u, 0u}, {0u, 0u, 0u, 0u}, {0u, 0u, 0u, 0u}, {0u, 0u, 0u, 0u}, 1, {0, 0, 0}},
    };

    const TextureFormatDescriptor* GetTextureFormatDescriptor(int formatID)
    {
        // FUN_06ed0ba0: signed upper bound only; negative ids are not guarded.
        return &g_TextureFormatDescriptors[formatID > TEXTURE_FORMAT_DXT5 ? 0 : formatID];
    }

    void PixelFormatMatchFields(int formatID, unsigned long* out)
    {
        const TextureFormatDescriptor* descriptor = GetTextureFormatDescriptor(formatID);
        out[0] = descriptor->bitsPerPixel;
        out[1] = descriptor->red.bitCount;
        out[2] = descriptor->green.bitCount;
        out[3] = descriptor->blue.bitCount;
        out[4] = descriptor->alpha.bitCount;
    }

    bool FormatMapRowMatches(const TextureFormatMap& row, int srcID)
    {
        // FUN_06ebf110. Id==1 uses constant 8 on the first four pairs; else DAT_06ed5230.
        if (srcID == TEXTURE_FORMAT_P8)
        {
            if ((row.mask[0] & 8) != row.value[0])
                return false;
            if ((row.mask[1] & 8) != row.value[1])
                return false;
            if ((row.mask[2] & 8) != row.value[2])
                return false;
            if ((row.mask[3] & 8) != row.value[3])
                return false;
            if (row.value[4] != 0)
                return false;
            unsigned long fields[5];
            PixelFormatMatchFields(srcID, fields);
            return (row.mask[5] & fields[4]) == row.value[5];
        }
        unsigned long fields[5];
        PixelFormatMatchFields(srcID, fields);
        if ((row.mask[0] & fields[0]) != row.value[0])
            return false;
        if ((row.mask[1] & fields[1]) != row.value[1])
            return false;
        if ((row.mask[2] & fields[2]) != row.value[2])
            return false;
        if ((row.mask[3] & fields[3]) != row.value[3])
            return false;
        if ((row.mask[4] & fields[4]) != row.value[4])
            return false;
        return (row.mask[5] & fields[4]) == row.value[5];
    }

    unsigned short ReadU16(const unsigned char* bytes, unsigned long offset)
    {
        return (unsigned short)(bytes[offset] | (bytes[offset + 1] << 8));
    }

    bool MatchSourcePixelFormat(unsigned long* outFormat, unsigned long bits,
                                unsigned long red, unsigned long green, unsigned long blue,
                                unsigned long alpha)
    {
        // FUN_06ed0bc0: nine physical descriptors, independent of profile remaps.
        // Retail compares Blue with the red channel's bit count (06ed0c0c); the port compares it
        // with the blue count. Red and blue counts are equal in all nine descriptors, so the
        // result is the same for every request.
        for (int index = 0; index < 9; ++index)
        {
            const TextureFormatDescriptor* descriptor = GetTextureFormatDescriptor(index);
            if (bits == descriptor->bitsPerPixel &&
                (unsigned long)(alpha != 0) == descriptor->hasAlpha &&
                red == descriptor->red.bitCount && green == descriptor->green.bitCount &&
                blue == descriptor->blue.bitCount && alpha == descriptor->alpha.bitCount)
            {
                *outFormat = index;
                return true;
            }
        }
        *outFormat = 0; // FUN_06ed0b60(D3DFMT_UNKNOWN).
        return false;
    }

    // TGA header: image type (byte 2, bit 3 = run-length coded) and image descriptor (byte 17).
    enum TGAImageType
    {
        TGA_COLOR_MAPPED = 1,
        TGA_GRAYSCALE = 3,
    };
    static const unsigned char TGA_ORIGIN_TOP = 0x20;       // image descriptor bit 5: rows are stored top to bottom
    static const unsigned char TGA_ORIGIN_RIGHT = 0x10;     // image descriptor bit 4: columns are stored right to left

    bool GetTGASourceFormat(const unsigned char* blob, unsigned long* outFormat)
    {
        const unsigned char type = blob[2] & 7;
        if (type == TGA_COLOR_MAPPED && blob[1] == 1)
            return MatchSourcePixelFormat(outFormat, 8, 0, 0, 0, 0);
        if (blob[16] == 16)
            return MatchSourcePixelFormat(outFormat, 16, 5, 5, 5, 0);
        if (type == TGA_GRAYSCALE)
            return MatchSourcePixelFormat(outFormat, 8, 8, 0, 0, 0);
        const unsigned char bits = type == TGA_COLOR_MAPPED ? blob[7] : blob[16];
        return bits == 32 ? MatchSourcePixelFormat(outFormat, 32, 8, 8, 8, 8)
                          : MatchSourcePixelFormat(outFormat, 24, 8, 8, 8, 0);
    }

    bool IsTGAHeaderSupported(const unsigned char* blob)
    {
        // f2b0/f670 accept bit3 but do not decompress run-length packets.
        const unsigned char bits = blob[16];
        return blob[1] <= 1 && (blob[2] & 0xf7) <= 3 &&
            (bits == 8 || bits == 15 || bits == 16 || bits == 24 || bits == 32);
    }

    bool DecodeTGATexture(const unsigned char* blob, unsigned long* outFormat,
                          unsigned char* palette, unsigned char** outPixels)
    {
        // FUN_06ebf2b0: native source pixels, palette and byte-oriented origin branches.
        if (!IsTGAHeaderSupported(blob))
            return false;
        GetTGASourceFormat(blob, outFormat);
        const unsigned char type = blob[2] & 7;
        if (type == TGA_COLOR_MAPPED)
        {
            const unsigned int entryBytes = blob[7] >> 3;
            const unsigned char* sourcePalette = blob + blob[0] + 18;
            for (unsigned int entry = 0; entry < 256; ++entry)
            {
                for (unsigned int byte = 0; byte < entryBytes; ++byte)
                    palette[entry * entryBytes + byte] =
                        sourcePalette[entry * entryBytes + entryBytes - byte - 1];
            }
        }
        const int width = (short)ReadU16(blob, 12);
        const int height = (short)ReadU16(blob, 14);
        const unsigned long pitch = ((GetTextureFormatDescriptor(*outFormat)->bitsPerPixel + 7) >> 3) * width;
        unsigned char* pixels = new unsigned char[height * pitch];
        *outPixels = pixels;
        const unsigned char* source = blob + blob[0] + 18;
        if (type == TGA_COLOR_MAPPED)
            source += ((short)ReadU16(blob, 3) +
                       (short)ReadU16(blob, 5)) * 3;
        const bool bit5 = (blob[17] & TGA_ORIGIN_TOP) != 0;
        const bool bit4 = (blob[17] & TGA_ORIGIN_RIGHT) != 0;
        if (!bit5 && !bit4)
            std::memcpy(pixels, source, height * pitch);
        else if (!bit4)
        {
            for (int row = 0; row < height; ++row)
                std::memcpy(pixels + (height - row - 1) * pitch, source + row * pitch, pitch);
        }
        else if (*outFormat == TEXTURE_FORMAT_P8)
        {
            // Bit5 SET takes the same-row branch; CLEAR also reverses rows.
            for (int row = 0; row < height; ++row)
            {
                const int destinationRow = bit5 ? row : height - row - 1;
                for (int column = 0; column < width; ++column)
                    pixels[destinationRow * pitch + width - column - 1] = source[row * pitch + column];
            }
        }
        else
        {
            // Retail reverses each byte, not each multi-byte pixel.
            for (int row = 0; row < height; ++row)
            {
                const int destinationRow = bit5 ? row : height - row - 1;
                for (unsigned long byte = 0; byte < pitch; ++byte)
                    pixels[destinationRow * pitch + pitch - byte - 1] = source[row * pitch + byte];
            }
        }
        return true;
    }

    Genresult PipeDestroyTexture(IRenderPipeline* pipeline, void* handle)
    {
        if (pipeline == nullptr)
            return GR_GENERIC;
        return pipeline->DestroyTexture(handle);
    }

    const TextureEntry* PlaybackSource(const TexturePlayback* entry)
    {
        return entry->m_Source;
    }

    float EffectivePlaybackRate(const TexturePlayback* entry)
    {
        return entry->m_UseLocalRate ? entry->m_LocalRate : PlaybackSource(entry)->m_TileRate;
    }

    double PlaybackDuration(unsigned int count, float rate)
    {
        // FILD qword of the zero-extended count, FDIV float, FSUB double. The count is a frame
        // vector's size, below 2^31, so its conversion is exact in every precision mode.
        const double epsilon = 1e-6;
        return static_cast<double>((long long)count) / rate - epsilon;
    }

    void InitializePlayback(TexturePlayback* entry, TextureEntry* source)
    {
        // FUN_06ebe5d0: active rate initially aliases the source m_TileRate.
        entry->m_Source = source;
        entry->m_UseLocalRate = false;
        entry->m_PlaybackDirection = 1.0f;
        entry->m_CurrentFrame = 0;
        entry->m_FrameCount = (unsigned int)source->m_Frames.size();
        entry->m_ElapsedTime = 0.0;
        entry->m_TotalDuration = 0.0;
        entry->m_WrapMode = TEXTURE_WRAP_LOOP;
        const float rate = source->m_TileRate;
        if (std::fabs(rate) > 1e-5f)
            entry->m_TotalDuration = PlaybackDuration(entry->m_FrameCount, rate);
    }

    void RecomputePlaybackDuration(TexturePlayback* entry)
    {
        const float rate = EffectivePlaybackRate(entry);
        if (std::fabs(rate) > 1e-5f)
            entry->m_TotalDuration = PlaybackDuration((unsigned int)entry->m_Source->m_Frames.size(), rate);
    }

    Genresult SetPlaybackFrame(TexturePlayback* entry, unsigned int index)
    {
        // FUN_06ebe940: query the live source count; no cached-count update.
        if (entry->m_Source->m_Frames.data() == nullptr || index >= entry->m_Source->m_Frames.size())
            return GR_GENERIC;
        entry->m_CurrentFrame = index;
        return GR_OK;
    }

    unsigned int TruncatePlaybackFrame(double value)
    {
        // MSVCRT ftol: the low dword of a truncating signed-qword conversion (indefinite for
        // NaN and overflow). The long long cast calls __ftol2, which gives the same bits.
        return (unsigned int)static_cast<long long>(value);
    }

    void SetPlaybackElapsed(TexturePlayback* entry, float seconds)
    {
        // FUN_06ebe8c0 computes fmod even for an empty source; it writes the
        // result before calling the bounds setter and discards that return.
        entry->m_ElapsedTime = (double)seconds;
        const double count = (double)entry->m_Source->m_Frames.size();
        const double cyclicFrame =
            std::fmod((double)EffectivePlaybackRate(entry) * entry->m_ElapsedTime, count);
        entry->m_CurrentFrame = TruncatePlaybackFrame(std::floor(cyclicFrame));
        SetPlaybackFrame(entry, entry->m_CurrentFrame);
    }

    void AdvancePlayback(TexturePlayback* entry, float milliseconds)
    {
        // FUN_06ebe660. Each sum is rounded to double when it is stored to ElapsedTime, and the
        // comparisons use that rounded value; at the precisions the client runs with (24 and 53
        // bits) the original's register value is the same.
        if (entry->m_FrameCount == 0)
            entry->m_FrameCount = (unsigned int)entry->m_Source->m_Frames.size();
        if (entry->m_FrameCount <= 1)
            return;
        const float secondsPerMillisecond = 0.001f;
        const double zero = 0.0;
        const double delta = milliseconds * secondsPerMillisecond;
        double* elapsed = &entry->m_ElapsedTime;
        const double* duration = &entry->m_TotalDuration;
        float* direction = &entry->m_PlaybackDirection;
        float seconds = 0.0f;
        switch (entry->m_WrapMode)
        {
        case TEXTURE_WRAP_CLAMP:
        {
            // Below the duration the sum, otherwise the duration (NaN too); then anything not
            // above zero (NaN too) becomes zero.
            const double next = delta + *elapsed;
            *elapsed = next;
            double clamped = *duration;
            if (next < *duration)
                clamped = next;
            if (!(clamped > zero))
                clamped = zero;
            seconds = static_cast<float>(clamped);
            break;
        }
        case TEXTURE_WRAP_LOOP:
        {
            const double roundedNext = delta + *elapsed;
            *elapsed = roundedNext;
            seconds = (float)std::fmod(roundedNext, *duration);
            break;
        }
        case TEXTURE_WRAP_PING_PONG:
        {
            const double roundedNext = *direction * delta + *elapsed;
            *elapsed = roundedNext;
            int reflection = 0;
            if (*direction < zero && roundedNext < zero)
                reflection = 1;
            else if (*direction > zero && roundedNext > *duration)
                reflection = 2;
            else
                seconds = static_cast<float>(roundedNext);
            if (reflection == 0)
                break;

            const double remainder = std::fmod(roundedNext, *duration);
            if (reflection == 1)
                seconds = static_cast<float>(-remainder);
            else
                seconds = static_cast<float>(*duration - remainder);
            *direction = -*direction;
            break;
        }
        default:
            break;
        }
        SetPlaybackElapsed(entry, seconds);
    }

}

CTexLibAggregate::CTexLibAggregate() : m_Owner(nullptr) {}

Genresult DACOM_API CTexLibAggregate::QueryInterface(const char* iid, void** out)
{
    return m_Owner->QueryInterface(iid, out);
}

unsigned long DACOM_API CTexLibAggregate::AddRef()
{
    return m_Owner->AddRef();
}

unsigned long DACOM_API CTexLibAggregate::Release()
{
    return m_Owner->Release();
}

CTextureLibraryController::CTextureLibraryController(CTextureLibrary* inOwner) : m_Owner(inOwner) {}

Genresult DACOM_API CTextureLibraryController::QueryInterface(const char* iid, void** out)
{
    // LAB_06ec6880: strict IID map; matched face AddRef precedes publishing Out.
    IDAComponent* face = nullptr;
    if (std::strcmp(iid, Iids::g_TextureLibraryA) == 0 ||
        std::strcmp(iid, Iids::g_TextureLibrary2) == 0)
        face = m_Owner;
    else if (std::strcmp(iid, Iids::g_AggregateComponent) == 0)
        face = &m_Owner->m_Aggregate;
    else
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    face->AddRef();
    *out = face;
    return GR_OK;
}

unsigned long DACOM_API CTextureLibraryController::AddRef()
{
    return ++m_Owner->m_RefCount;
}

unsigned long DACOM_API CTextureLibraryController::Release()
{
    // LAB_06ec6940 (the non-delegating face).
    if (m_Owner->m_RefCount != 0)
        --m_Owner->m_RefCount;
    const unsigned long next = m_Owner->m_RefCount;
    if (next == 0)
    {
        CTextureLibrary* deleteOwner = m_Owner;
        deleteOwner->m_RefCount = 1;
        delete deleteOwner;
    }
    return next;
}

Genresult DACOM_API CTexLibAggregate::Initialize()
{
    // The incoming face is retail object+4: +2c/+30/+34 here are
    // the owner's three ability dwords, not its readiness byte at +2c.
    m_Owner->m_SquareTexturesOnly = 0;
    m_Owner->m_MaxTextureWidth = 0;
    m_Owner->m_MaxTextureHeight = 0;
    const Genresult pipelineResult = m_Owner->m_AggregateOwner->QueryInterface(
        Iids::g_RenderPipeline8B, (void**)&m_Owner->m_Pipeline);
    if (pipelineResult < 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
              "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Shading\\TextureLibrary\\TextureLibrary.cpp", 0x308,
              "TextureLibrary: init: unable to acquire IID_IRenderPipeline");
        return GR_GENERIC;
    }
    m_Owner->m_Pipeline->Release(); // borrowed for the aggregate lifetime.

    InitializeFormatMaps();

    ICOManager* manager = DACOM_Acquire();
    IProfileParser* parser = nullptr;
    if (manager->QueryInterface(Iids::g_ProfileParser,
                                (void**)&parser) >= 0)
    {
        IProfileParser* localParser = parser;
        Genresult localResult = GR_OK;
        if (localParser != nullptr)
            localParser->AddRef();
        else
            localResult = manager->QueryInterface(Iids::g_ProfileParser,
                                                   (void**)&localParser);
        unsigned long value;
        if (localResult == GR_OK)
        {
            value = 1;
            void* section = localParser->OpenSection("TextureLibrary", 3);
            if (section != nullptr)
            {
                if (localParser->GetString(section, "TEXTURE_LOD_LOAD", g_ProfileValue, 0x400) != 0)
                    value = ParseRetailProfileInteger(g_ProfileValue);
                localParser->CloseSection(section);
            }
        }
        if (localParser != nullptr)
            localParser->Release();
        m_Owner->SetGenericSlot(0, value); // EBP was reset to zero at 06ec0936.
        ReadProfileInteger(manager, parser, "TextureLibrary", "TEXTURE_LOD_LOAD_MIN", 0, &value);
        m_Owner->SetGenericSlot(4, value);
    }
    if (parser != nullptr)
        parser->Release();
    return GR_OK;
}

CTextureLibrary::CTextureLibrary()
    : m_RefCount(1), m_AggregateOwner(nullptr), m_Outer(nullptr), m_Controller(this), m_Pipeline(nullptr), m_CapabilitiesCached(false), m_SquareTexturesOnly(1), m_MaxTextureWidth(256), m_MaxTextureHeight(256), m_NextPlaybackID(1), m_NextID(1)
{
    m_Aggregate.m_Owner = this;
    std::memset(m_GenericSlots, 0, sizeof(m_GenericSlots));
}

Genresult CTextureLibrary::RefreshDeviceAbilities()
{
    // FUN_06ec0b80: refresh all three out fields regardless of HRESULT.
    m_Pipeline->QueryDeviceAbility(Render::DEVICE_ABILITY_TEXTURE_SQUARE_ONLY, &m_SquareTexturesOnly);
    m_Pipeline->QueryDeviceAbility(Render::DEVICE_ABILITY_TEXTURE_MAX_WIDTH, &m_MaxTextureWidth);
    m_Pipeline->QueryDeviceAbility(Render::DEVICE_ABILITY_TEXTURE_MAX_HEIGHT, &m_MaxTextureHeight);
    m_CapabilitiesCached = true;
    return GR_OK;
}

void CTextureLibrary::DestroyEntry(TextureEntry* entry)
{
    if (entry == nullptr)
        return;
    // Frames select borrowed children. Only the canonical record owns its handle.
    if (entry->m_GPUHandle != 0)
        PipeDestroyTexture(m_Pipeline, (void*)entry->m_GPUHandle);
    delete entry;
}

int CTextureLibrary::ReleaseEntryReference(TextureEntry* entry, bool cleanup)
{
    // FUN_06ec0bd0: recursion precedes the signed decrement and propagates flag.
    if (entry->m_Frames.data() != nullptr && entry->m_Frames.size() > 1)
    {
        for (size_t index = 0; index < entry->m_Children.size(); ++index)
            ReleaseEntryReference(entry->m_Children[index], cleanup);
    }
    entry->m_RefCount = (int)((unsigned int)entry->m_RefCount - 1);
    const int remaining = entry->m_RefCount;
    if (remaining > 0 || !cleanup)
        return remaining;

    const unsigned long key = DACOM_CRC::GetCRC32(entry->GetName());
    const std::map<unsigned long, TextureEntry*>::iterator found = m_CanonicalRecords.find(key);
    TextureEntry* indexed = found->second; // Retail trusts the name-map lookup.
    DestroyEntry(indexed);
    m_CanonicalRecords.erase(found);
    return remaining;
}

void CTextureLibrary::StoreByNameCRC(TextureEntry* entry)
{
    // FUN_06ec0e50: unique unsigned CRC key; duplicate insertion leaves payload.
    entry->m_CRC = DACOM_CRC::GetCRC32(entry->GetName());
    m_CanonicalRecords.insert(std::make_pair(entry->m_CRC, entry));
}

bool CTextureLibrary::CreateTextureRecord(unsigned long gpuHandle, const char* name,
                                          TextureEntry** out, bool retain)
{
    // FUN_06ec0f10 publishes before filling the two owned vectors.
    TextureEntry* entry = new TextureEntry();
    entry->SetName(name);
    *out = entry;
    entry->m_GPUHandle = gpuHandle;
    TextureFrame frame = {};
    frame.uv[2] = 1.0f;
    frame.uv[3] = 1.0f;
    entry->m_Frames.push_back(frame);
    entry->m_Children.push_back(entry);
    StoreByNameCRC(entry);
    if (retain)
        AddRefEntryRecursive(entry);
    return true;
}

CTextureLibrary::~CTextureLibrary()
{
    // FUN_06ec0540 clears format maps and containers; canonical payloads are
    // released by GarbageCollect, not by the tree-node destructor (06ec4870).
    m_Pipeline = nullptr;
    m_AggregateOwner = nullptr;
    FormatMapClear();
    m_ActivePlayback.clear();
    m_PlaybackRecords.clear();
    // Retail's shared VC6 allocator cache is private container storage; the
    // native maps release their own storage without reproducing that cache.
    m_CanonicalRecords.clear();
    m_GroupRecords.clear();
}

Genresult CTextureLibrary::InitializeFromDescriptor(const SystemAggDesc* desc)
{
    // FUN_06ec0bc0: no QI, allocation or aggregate Initialize call.
    m_AggregateOwner = desc->outer;
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::QueryInterface(const char* iid, void** out)
{
    IDAComponent* controlling = m_Outer != nullptr ? m_Outer : &m_Controller;
    return controlling->QueryInterface(iid, out);
}

unsigned long DACOM_API CTextureLibrary::AddRef()
{
    IDAComponent* controlling = m_Outer != nullptr ? m_Outer : &m_Controller;
    return controlling->AddRef();
}

unsigned long DACOM_API CTextureLibrary::Release()
{
    IDAComponent* controlling = m_Outer != nullptr ? m_Outer : &m_Controller;
    return controlling->Release();
}

namespace
{
    FileSystemDesc MakeTextureDescriptor(const char* name)
    {
        FileSystemDesc desc = {};
        desc.m_Size = offsetof(FileSystemDesc, m_MemBuffer);
        desc.m_ComponentName = "FileSystem";
        desc.m_Path = name;
        desc.m_Access = GENERIC_READ;
        desc.m_ShareMode = FILE_SHARE_READ;
        desc.m_Creation = OPEN_EXISTING;
        desc.m_Flags = FILE_FLAG_SEQUENTIAL_SCAN | FILE_ATTRIBUTE_NORMAL;
        desc.m_FindHandle = 0xffffffff;
        return desc;
    }

    bool ReadTextureProperty(IFileSystem* fileSystem, const char* name, void* buffer,
                             unsigned long size)
    {
        FileSystemDesc desc = MakeTextureDescriptor(name);
        const int handle = fileSystem->OpenByDesc(&desc);
        if (handle == -1)
            return false;
        unsigned long bytesRead = 0;
        const int result = fileSystem->Read((unsigned long)handle, buffer,
                                            size, &bytesRead, 0);
        fileSystem->CloseFile((unsigned long)handle);
        return result != 0 && bytesRead == size;
    }
}

Genresult CTextureLibrary::LoadLegacyTextureRecord(IFileSystem* rootFileSystem,
                                                  IFileSystem* textureFileSystem,
                                                  const char* name, TextureEntry** out,
                                                  bool retain)
{
    unsigned long textureCount = 0;
    if (!ReadTextureProperty(textureFileSystem, "Texture count", &textureCount, 4))
        return (Genresult)-8;
    std::vector<TextureEntry*> children;
    children.reserve(textureCount);
    for (unsigned long index = 0; index < textureCount; ++index)
    {
        const std::string childName = std::string(name) + "_" + std::to_string(index);
        FileSystemDesc desc = MakeTextureDescriptor(childName.c_str());
        TextureEntry* child;
        if (LoadTextureRecord(rootFileSystem, &desc, &child, true) < 0)
        {
            for (size_t childIndex = 0; childIndex < children.size(); ++childIndex)
            {
                if (children[childIndex] != nullptr)
                    ReleaseEntryReference(children[childIndex], true);
            }
            return GR_GENERIC;
        }
        children.push_back(child);
    }
    float framesPerSecond = 24.0f;
    float storedFramesPerSecond;
    if (ReadTextureProperty(textureFileSystem, "FPS", &storedFramesPerSecond, 4))
        framesPerSecond = storedFramesPerSecond;
    unsigned long frameCount = 0;
    // Retail's late-property failures deliberately do not release earlier child refs.
    if (!ReadTextureProperty(textureFileSystem, "Frame count", &frameCount, 4))
        return GR_GENERIC;
    TextureFrame defaultFrame = {};
    defaultFrame.uv[2] = 1.0f;
    defaultFrame.uv[3] = 1.0f;
    std::vector<TextureFrame> frames(frameCount, defaultFrame);
    unsigned long frameBytes = frameCount * 20;
    FileSystemDesc rectDesc = MakeTextureDescriptor("Frame rects");
    const int rectHandle = textureFileSystem->OpenByDesc(&rectDesc);
    if (rectHandle == -1)
        return GR_GENERIC;
    if (frameBytes == 0)
        frameBytes = textureFileSystem->GetSize((unsigned long)rectHandle, 0);
    unsigned long bytesRead = 0;
    const int readResult = textureFileSystem->Read((unsigned long)rectHandle,
                                                  frames.data(), frameBytes, &bytesRead, 0);
    textureFileSystem->CloseFile((unsigned long)rectHandle);
    if (readResult == 0 || bytesRead != frameBytes)
        return GR_GENERIC;
    TextureEntry* entry = new TextureEntry();
    entry->SetName(name);
    *out = entry;
    entry->m_Frames.resize(frameCount, defaultFrame);
    for (unsigned long index = 0; index < frameCount; ++index)
    {
        const TextureFrame* source = &frames[index];
        TextureFrame* destination = &entry->m_Frames[index];
        destination->childIndex = source->childIndex;
        // Retail moves the four UV words through FLD/FSTP (docs/deviations.md, "Float copies
        // through the x87 stack are plain assignments").
        for (int corner = 0; corner < 4; ++corner)
            destination->uv[corner] = source->uv[corner];
    }
    entry->m_TileRate = framesPerSecond;
    entry->m_Children.resize(textureCount, nullptr);
    for (unsigned long index = 0; index < textureCount; ++index)
    {
        if (children[index] != nullptr)
        {
            entry->m_Children[index] = children[index];
            ReleaseEntryReference(children[index], false);
        }
    }
    StoreByNameCRC(entry);
    if (retain && *out != nullptr)
        AddRefEntryRecursive(*out);
    return GR_OK;
}

namespace
{
    struct TextureFileMap
    {
        IFileSystem* fileSystem;
        int file;
        int mapping;
        unsigned long size;
        unsigned char* view;

        TextureFileMap(IFileSystem* inFileSystem, const char* name)
            : fileSystem(inFileSystem), file(-1), mapping(-1), size(0), view(nullptr)
        {
            fileSystem->AddRef();
            FileSystemDesc desc = MakeTextureDescriptor(name);
            file = fileSystem->OpenByDesc(&desc);
            if (file == -1)
                return;

            size = fileSystem->GetSize(file, 0);
            mapping = fileSystem->CreateMapping(file, 0, 2, 0, 0, 0);
            if (mapping != -1)
                view = (unsigned char*)fileSystem->MapFileView(mapping, 4, 0, 0, 0);
        }

        ~TextureFileMap()
        {
            // FUN_06ec02b0: mapping and file handles are both CloseFile resources.
            if (file != -1)
            {
                if (mapping != -1)
                {
                    if (view != nullptr)
                        fileSystem->UnmapFileView((unsigned long)view);
                    fileSystem->CloseFile(mapping);
                }
                fileSystem->CloseFile(file);
            }
            fileSystem->Release();
        }
    };

    struct TextureDDSCursor
    {
        const unsigned char* m_Pixels;
        unsigned long m_Bytes;
        unsigned long m_MinimumBlock;
        unsigned long m_Width;
        unsigned long m_Height;

        void Advance()
        {
            // FUN_06ec0310: no dimension floor and no block-grid recalculation.
            m_Pixels += m_Bytes;
            m_Bytes >>= 2;
            if (m_Bytes < m_MinimumBlock)
                m_Bytes = m_MinimumBlock;
            m_Width >>= 1;
            m_Height >>= 1;
        }
    };

    void TextureDDSWarning(int line, const char* format, const char* name, int mip = 0)
    {
        char message[8192];
        std::sprintf(message, format, name, mip);
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
              "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Shading\\TextureLibrary\\DX8TexLoader_inl.h",
              line, message);
    }

    unsigned long D3DFormatToTextureFormat(unsigned long format)
    {
        // FUN_06ed0b60 searches all 22 entries, including ordinary RGB formats.
        for (int index = 0; index < PIXEL_FORMAT_FOUR_CC_COUNT; ++index)
            if (g_PixelFormatFourCc[index] == format)
                return index;
        return 0;
    }

    unsigned long RoundTexturePowerOfTwo(unsigned long value)
    {
        if ((value & (value - 1)) == 0)
            return value;
        unsigned int shift = 0;
        while (value != 1)
        {
            value >>= 1;
            ++shift;
        }
        return 1UL << ((shift + 1) & 31);
    }
}

unsigned long CTextureLibrary::SelectTextureMipLevels(unsigned long* width, unsigned long* height)
{
    // FUN_06ec1110, unused argument omitted from this internal native helper.
    unsigned long count = 0;
    const unsigned long limit = m_GenericSlots[4];
    if (limit == 0)
        return count;

    while (*width > limit || *height > limit)
    {
        *width >>= 1;
        *height >>= 1;
        ++count;
    }
    return count;
}

Genresult CTextureLibrary::SelectTextureDimensions(unsigned long width, unsigned long height,
                                                  unsigned long* outWidth, unsigned long* outHeight)
{
    // FUN_06ec0d50: publish inputs before zero rejection, then power-of-two/square policy.
    *outWidth = width;
    *outHeight = height;
    if (width == 0 || height == 0)
        return GR_GENERIC;
    if (m_GenericSlots[3] == 1 || m_GenericSlots[3] == 2)
    {
        *outWidth = RoundTexturePowerOfTwo(*outWidth);
        *outHeight = RoundTexturePowerOfTwo(*outHeight);
    }
    bool square = m_GenericSlots[2] == 2;
    if (m_GenericSlots[2] == 1)
    {
        RefreshDeviceAbilities();
        square = *outWidth != *outHeight && m_SquareTexturesOnly != 0;
    }
    if (square)
    {
        const unsigned long maximum = *outWidth > *outHeight ? *outWidth : *outHeight;
        *outWidth = maximum;
        *outHeight = maximum;
    }
    return GR_OK;
}

Genresult CTextureLibrary::LoadDDSTexture(IFileSystem* fileSystem, const char* name, void** outHandle)
{
    // FUN_06ebfd20: uploads in the DDS source format, walking the mapped file's mips.
    TextureFileMap map(fileSystem, "MIPS");
    if (map.file == -1 || map.mapping == -1 || map.view == nullptr)
        return -8;
    struct TextureReference
    {
        IRPTexture* pointer;
        TextureReference() : pointer(nullptr) {}
        ~TextureReference() { if (pointer != nullptr) pointer->Release(); }
    } texture;
    if (m_Pipeline->QueryInterface(Iids::g_RPTexture, (void**)&texture.pointer) != GR_OK)
    {
        TextureDDSWarning(0x20d, "load_dds_mips: %s: couldnt acquire IRPTexture!", name);
        return GR_GENERIC;
    }
    D3DXIMAGE_INFO info;
    if (texture.pointer->GetImageInfo(&info, map.size, map.view) < 0 || info.ImageFileFormat != D3DXIFF_DDS)
    {
        TextureDDSWarning(0x215, "load_dds_mips: %s: couldnt load dds info!", name);
        return GR_GENERIC;
    }
    unsigned long sourceFormat = D3DFormatToTextureFormat(info.Format);
    const unsigned long* header = (const unsigned long*)map.view;
    const bool pitchFlag = (header[2] & SHADING_DDSD_PITCH) != 0;
    unsigned long minimumBlock = 1;
    if (!pitchFlag)
    {
        switch (header[0x54 / 4])
        {
        case FOUR_CC_DXT1: minimumBlock = 8; break;
        case FOUR_CC_DXT2:
        case FOUR_CC_DXT3:
        case FOUR_CC_DXT4:
        case FOUR_CC_DXT5: minimumBlock = 16; break;
        default:
            TextureDDSWarning(0x220, "load_dds_mips: %s: unknown dds format!", name);
            return GR_GENERIC;
        }
    }
    unsigned long width = info.Width;
    unsigned long height = info.Height;
    unsigned long skip = 0;
    unsigned long levels = 1;
    if (m_GenericSlots[0] != 0)
    {
        skip = SelectTextureMipLevels(&width, &height);
        levels = info.MipLevels - skip;
        if ((int)levels <= 0)
            return GR_GENERIC;
    }
    unsigned long destinationWidth;
    unsigned long destinationHeight;
    SelectTextureDimensions(width, height, &destinationWidth, &destinationHeight);
    unsigned long targetFormat = D3DFormatToTextureFormat(0);
    PickGPUFormat(&sourceFormat, &targetFormat);
    unsigned int gpuFormat = targetFormat;
    void* handle = nullptr;
    if (m_Pipeline->CreateTexture(destinationWidth, destinationHeight, &gpuFormat, levels, 0, &handle) < 0)
    {
        TextureDDSWarning(0x24d, "load_dds_mips: %s: failed to create texture!", name);
        return GR_GENERIC;
    }
    TextureDDSCursor cursor = {map.view + 0x80,
        pitchFlag ? header[0x14 / 4] * header[0x0c / 4] : header[0x14 / 4],
        minimumBlock, header[0x10 / 4], header[0x0c / 4]};
    for (unsigned long index = 0; index < skip; ++index)
        cursor.Advance();
    unsigned int uploadFormat = sourceFormat;
    for (unsigned long level = 0; level < levels; ++level)
    {
        // Retail divides the linear byte size by the WIDTH block count.
        const unsigned long pitch = pitchFlag ? (header[0x58 / 4] >> 3) * cursor.m_Width
            : cursor.m_Bytes / ((cursor.m_Width + 3) >> 2);
        if (m_Pipeline->SetTextureLevelData(handle, level, cursor.m_Width, cursor.m_Height, pitch,
                                          &uploadFormat, cursor.m_Pixels, nullptr, nullptr) < 0)
        {
            TextureDDSWarning(0x25f, "load_dds_mips: %s: dx couldnt load mip %d !", name,
                              (int)(skip + level));
            return GR_GENERIC;
        }
        cursor.Advance();
    }
    // Upload errors do not destroy the allocated handle in this retail implementation.
    *outHandle = handle;
    return handle != nullptr ? GR_OK : GR_GENERIC;
}

namespace
{
    struct TextureTGAMap
    {
        int m_File;
        unsigned long m_Size;
        int m_Mapping;
        unsigned char* m_View;
        IFileSystem* m_FileSystem;

        TextureTGAMap() : m_File(-1), m_Size(0), m_Mapping(0), m_View(nullptr), m_FileSystem(nullptr) {}

        void CloseResources()
        {
            if (m_File != -1)
            {
                if (m_Mapping != -1)
                {
                    if (m_View != nullptr)
                    {
                        m_FileSystem->UnmapFileView((unsigned long)m_View);
                        m_View = nullptr;
                    }
                    m_FileSystem->CloseFile(m_Mapping);
                }
                m_FileSystem->CloseFile(m_File);
                m_File = -1;
            }
            if (m_FileSystem != nullptr)
            {
                m_FileSystem->Release();
                m_FileSystem = nullptr;
            }
        }

        ~TextureTGAMap()
        {
            // FUN_06ebfca0: array teardown visits all ten records in reverse.
            CloseResources();
        }

        void Open(IFileSystem* source, const char* name, int findHandle)
        {
            if (m_FileSystem != source)
            {
                if (m_FileSystem != nullptr)
                    m_FileSystem->Release();
                m_FileSystem = source;
                source->AddRef();
            }
            FileSystemDesc desc = MakeTextureDescriptor(name);
            desc.m_FindHandle = findHandle;
            m_File = m_FileSystem->OpenByDesc(&desc);
            if (m_File == -1)
                return;

            m_Size = m_FileSystem->GetSize(m_File, 0);
            m_Mapping = m_FileSystem->CreateMapping(m_File, 0, 2, 0, 0, 0);
            if (m_Mapping != -1)
                m_View = (unsigned char*)m_FileSystem->MapFileView(m_Mapping, 4, 0, 0, 0);
        }
    };

    TextureTGAMap* TGAMappedResources()
    {
        // DAT_06ed56f8..06ed57bf: lazy persistent records, including failed mappings.
        static TextureTGAMap records[10];
        return records;
    }

    void TextureTGAWarning(int line, const char* format, ...)
    {
        char message[8192];
        va_list arguments;
        va_start(arguments, format);
        std::vsprintf(message, format, arguments);
        va_end(arguments);
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
              "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Shading\\TextureLibrary\\DX8TexLoader_inl.h",
              line, message);
    }
}

Genresult CTextureLibrary::LoadTGATexture(IFileSystem* fileSystem, const char* name, void** outHandle)
{
    // FUN_06ebf670: wildcard enumeration and source-format uploads, not sequential MIP0.
    WIN32_FIND_DATAA findData;
    const int findHandle = fileSystem->FindFirst("MIP*",
                                             &findData);
    if (findHandle == -1 || (findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
        return -8;
    TextureTGAMap* maps = TGAMappedResources();
    int count = 0;
    int largestIndex = 0;
    do
    {
        if (findData.cFileName[4] != '\0')
        {
            TextureTGAWarning(0x9d, "load_tga_mips: %s: too many mips; switch file to dxtn", name);
            return -8; // Retail retains mappings and the find handle on this early return.
        }
        const int index = (signed char)findData.cFileName[3] - '0';
        if (index >= largestIndex)
            largestIndex = index;
        TextureTGAMap& map = maps[index];
        map.Open(fileSystem, findData.cFileName, findHandle);
        if (map.m_File == -1 || map.m_Mapping == -1 || map.m_View == nullptr)
            TextureTGAWarning(0xad, "load_tga_mips: %s: mip %d invalid", name, index);
        else
            ++count;
    } while (fileSystem->FindNext(findHandle, &findData) != 0);
    fileSystem->FindClose(findHandle);
    if (largestIndex + 1 != count)
        TextureTGAWarning(0xbd,
            "load_tga_mips: %s: detected missing mips; expected %d mips; largest found %d",
            name, count, largestIndex);

    void* handle = nullptr;
    unsigned long sourceFormat = 0;
    unsigned long skip = 0;
    int levels = 0;
    const unsigned char* header = maps[0].m_View;
    if (GetTGASourceFormat(header, &sourceFormat))
    {
        unsigned long width = (short)ReadU16(header, 12);
        unsigned long height = (short)ReadU16(header, 14);
        levels = 1;
        if (m_GenericSlots[0] != 0)
        {
            skip = SelectTextureMipLevels(&width, &height);
            levels = count - skip;
            if (levels <= 0)
            {
                levels = 1;
                if ((int)skip >= count)
                    skip = count - 1;
            }
        }
        unsigned long targetFormat = 0;
        PickGPUFormat(&sourceFormat, &targetFormat);
        unsigned long destinationWidth;
        unsigned long destinationHeight;
        SelectTextureDimensions(width, height, &destinationWidth, &destinationHeight);
        unsigned int gpuFormat = targetFormat;
        if (m_Pipeline->CreateTexture(destinationWidth, destinationHeight, &gpuFormat,
                                     levels, 0, &handle) < 0)
            TextureTGAWarning(0x104, "load_tga_mips: %s: failed to create texture!", name);
    }
    for (int level = 0; level < levels; ++level, ++skip)
    {
        const unsigned char* blob = maps[skip].m_View;
        if (blob == nullptr)
            continue;
        if (!IsTGAHeaderSupported(blob))
        {
            TextureTGAWarning(0x11b, "load_tga_mips: %s: mip invalid!", name);
            continue;
        }
        unsigned long uploadFormat = 0;
        unsigned char palette[256 * (0xff >> 3)]; // Byte-sized palette depth: at most 31 bytes/entry.
        unsigned char* pixels = nullptr;
        DecodeTGATexture(blob, &uploadFormat, palette, &pixels);
        const int width = (short)ReadU16(blob, 12);
        const int height = (short)ReadU16(blob, 14);
        const unsigned long pitch = ((GetTextureFormatDescriptor(uploadFormat)->bitsPerPixel + 7) >> 3) * width;
        unsigned int format = uploadFormat;
        const Genresult result = m_Pipeline->SetTextureLevelData(handle, level, width, height, pitch,
            &format, pixels, nullptr, uploadFormat == TEXTURE_FORMAT_P8 ? palette : nullptr);
        delete[] pixels;
        if (result < 0)
            TextureTGAWarning(0x125, "load_tga_mips: %s: dx couldnt load mip %d !", name, skip);
    }
    for (int index = 0; index < 10; ++index)
    {
        // Normal completion cleans only mapped records; atexit handles failed records.
        if (maps[index].m_View != nullptr)
            maps[index].CloseResources();
    }
    *outHandle = handle;
    return handle != nullptr ? GR_OK : GR_GENERIC;
}

Genresult CTextureLibrary::ProbeTextureCubemap(IFileSystem* fileSystem, void** outHandle)
{
    // FUN_06ec0360, IRPTexture slot7; only unsupported-format -7 becomes loader -8.
    IRPTexture* texture = nullptr;
    Genresult result = GR_GENERIC;
    if (m_Pipeline->QueryInterface(Iids::g_RPTexture, (void**)&texture) == GR_OK)
    {
        result = texture->LoadCubemap(fileSystem, "CUBE", outHandle);
        if (result == -7)
            result = -8;
    }
    if (texture != nullptr)
        texture->Release();
    return result;
}

Genresult CTextureLibrary::LoadTextureRecord(IFileSystem* rootFileSystem, FileSystemDesc* desc,
                                            TextureEntry** out, bool retain)
{
    const char* childName = desc->m_Path;
    TextureEntry* existing = FindEntryByCRC(DACOM_CRC::GetCRC32(childName));
    if (existing != nullptr)
    {
        *out = existing;
        if (retain)
            AddRefEntryRecursive(existing);
        return GR_OK;
    }
    IFileSystem* textureFileSystem = nullptr;
    const Genresult createResult = rootFileSystem->CreateInstance(reinterpret_cast<Aggdesc*>(desc),
                                             (void**)&textureFileSystem);
    if (createResult < 0)
    {
        if (textureFileSystem != nullptr)
            textureFileSystem->Release();
        return GR_GENERIC;
    }
    void* handle = nullptr;
    Genresult result = LoadDDSTexture(textureFileSystem, childName, &handle);
    if (result == -8)
        result = LoadTGATexture(textureFileSystem, childName, &handle);
    if (result == -8)
        result = ProbeTextureCubemap(textureFileSystem, &handle);
    if (result == -8)
        result = LoadLegacyTextureRecord(rootFileSystem, textureFileSystem, childName, out, retain);
    if (result == -8)
    {
        char message[8192];
        std::sprintf(message, "load texture: file contains an old or unknown format, ignoring\n%s", childName);
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
              "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Shading\\TextureLibrary\\TextureLibrary.cpp",
              0x54b, message);
    }
    if (handle != nullptr && result >= 0)
    {
        if (!CreateTextureRecord((unsigned long)handle, childName, out, retain))
        {
            m_Pipeline->DestroyTexture(handle);
            result = GR_GENERIC;
        }
    }
    if (textureFileSystem != nullptr)
        textureFileSystem->Release();
    return result;
}

Genresult DACOM_API CTextureLibrary::LoadTextureLibrary(IFileSystem* fileSystem, const char* name)
{
    RefreshDeviceAbilities();
    IFileSystem* source = fileSystem;
    const int opened = source->OpenNode("Texture library");
    FileSystemDesc desc = MakeTextureDescriptor(name);
    TextureEntry* entry;
    const Genresult result = LoadTextureRecord(source, &desc, &entry, false);
    if (opened != 0)
        source->OpenNode("..");
    return result;
}

Genresult DACOM_API CTextureLibrary::LoadTextureGroup(IFileSystem* fileSystem, int* outGroupID)
{
    IFileSystem* source = fileSystem;
    if (source == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
              "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Shading\\TextureLibrary\\TextureLibrary.cpp",
              0x58e, "IFileSystem argument is NULL in load_library");
        return GR_GENERIC; // Output is unchanged on this early return.
    }
    RefreshDeviceAbilities();
    std::vector<int> members;
    const bool opened = source->OpenNode("Texture library") != 0;
    if (opened)
    {
        WIN32_FIND_DATAA findData;
        const int findHandle = source->FindFirst("*.*", &findData);
        if (findHandle != -1)
        {
            do
            {
                if (findData.cFileName[0] == '.')
                    continue;

                FileSystemDesc desc = MakeTextureDescriptor(findData.cFileName);
                desc.m_FindHandle = (unsigned long)findHandle;
                TextureEntry* entry;
                const Genresult result = LoadTextureRecord(source, &desc, &entry, false);
                if (result >= 0)
                {
                    int playbackID;
                    if (CreatePlaybackGroup(entry, &playbackID) >= 0)
                        members.push_back(playbackID);
                }
                else if (result != -7)
                {
                    char message[0x2000];
                    _snprintf(message, sizeof(message), "failed to load '%s'", findData.cFileName);
                    g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                          "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Shading\\TextureLibrary\\TextureLibrary.cpp",
                          0x5b4, message);
                }
            } while (source->FindNext((unsigned long)findHandle, &findData) != 0);
            source->FindClose((unsigned long)findHandle);
        }
        source->OpenNode("..");
    }
    if (outGroupID != nullptr)
    {
        if (opened)
        {
            TextureGroup& group = m_GroupRecords.try_emplace(m_NextID).first->second;
            group.SetName(nullptr);
            group.m_Members = members;
            *outGroupID = m_NextID;
            m_NextID = (int)((unsigned int)m_NextID + 1);
        }
        else
            *outGroupID = -1;
    }
    return opened ? GR_OK : GR_GENERIC;
}

TexturePlayback* CTextureLibrary::FindPlayback(int id)
{
    if (id == -1)
        return nullptr;
    const std::map<int, TexturePlayback>::iterator found = m_PlaybackRecords.find(id);
    return found == m_PlaybackRecords.end() ? nullptr : &found->second;
}

TextureGroup* CTextureLibrary::FindGroup(int id)
{
    const std::map<int, TextureGroup>::iterator found = m_GroupRecords.find(id);
    return found == m_GroupRecords.end() ? nullptr : &found->second;
}

TextureEntry* CTextureLibrary::FindEntryByCRC(unsigned long crc)
{
    const std::map<unsigned long, TextureEntry*>::iterator found = m_CanonicalRecords.find(crc);
    return found == m_CanonicalRecords.end() ? nullptr : found->second;
}

void CTextureLibrary::AddRefEntryRecursive(TextureEntry* entry)
{
    // FUN_06ebe560 retains the record first, then all children of multi-frame records.
    entry->m_RefCount = (int)((unsigned int)entry->m_RefCount + 1);
    if (entry->m_Frames.data() == nullptr || entry->m_Frames.size() <= 1)
        return;
    for (size_t index = 0; index < entry->m_Children.size(); ++index)
        AddRefEntryRecursive(entry->m_Children[index]);
}

static void WriteEmptyFrame(unsigned long* out)
{
    out[0] = 0;
    out[1] = 0;
    out[2] = 0;
    out[3] = 0x3f800000;
    out[4] = 0x3f800000;
}

Genresult TexturePlayback::ReadFrame(unsigned int frame, unsigned long* out)
{
    // FUN_06ebe7f0: cache count lazily, then select the child via the frame's first word.
    if (m_FrameCount == 0)
        m_FrameCount = (unsigned int)m_Source->m_Frames.size();
    const unsigned int count = m_FrameCount;
    if (count == 0)
    {
        WriteEmptyFrame(out);
        return GR_GENERIC;
    }
    unsigned int selected = frame;
    if (selected == (unsigned int)TEXTURE_FRAME_CURRENT)
        selected = count <= 1 ? 0 : m_CurrentFrame;
    else if (selected >= count)
        selected = count - 1;
    const TextureFrame& value = m_Source->m_Frames[selected];
    out[0] = m_Source->m_Children[value.childIndex]->m_GPUHandle;
    std::memcpy(out + 1, value.uv, sizeof(value.uv));
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::GetFrame(int id, int frame, unsigned long* out)
{
    // FUN_06ec3310 ignores the frame core's return for a valid ID.
    TexturePlayback* playback = FindPlayback(id);
    if (playback == nullptr)
        return GR_GENERIC;
    playback->ReadFrame((unsigned int)frame, out);
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::GetTextureFrame(void* tex, int frame, unsigned long* out)
{
    // LAB_06ec2ee0: canonical source; only -2 selects the last frame.
    TextureEntry* source = static_cast<TextureEntry*>(tex);
    if (source != nullptr)
    {
        const unsigned int count = (unsigned int)source->m_Frames.size();
        unsigned int selected = (unsigned int)frame;
        if (selected == (unsigned int)TEXTURE_FRAME_LAST)
            selected = count - 1;
        if (selected < count)
        {
            const TextureFrame& value = source->m_Frames[selected];
            out[0] = source->m_Children[value.childIndex]->m_GPUHandle;
            std::memcpy(out + 1, value.uv, sizeof(value.uv));
            return GR_OK;
        }
    }
    WriteEmptyFrame(out);
    return GR_GENERIC;
}

Genresult DACOM_API CTextureLibrary::FindTextureByCRC(void* query, void** outTex)
{
    // LAB_06ec2810: CRC at Query+4, looked up in the name tree (+0x54, FUN_06ecaa00).
    const unsigned long crc = static_cast<const TextureQuery*>(query)->crc;
    TextureEntry* entry = FindEntryByCRC(crc);
    if (entry == nullptr)
        return GR_GENERIC;
    // A returned record owns a reference only when the caller requests it.
    if (outTex != nullptr)
    {
        AddRefEntryRecursive(entry);
        *outTex = entry;
    }
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::PickGPUFormat(const unsigned long* src, unsigned long* outID)
{
    // LAB_06ec37f0 directly forwards to FUN_06ebf110.
    const int srcID = (int)*src;
    if (srcID >= 10 && srcID <= 14)
    {
        *outID = (unsigned long)srcID;
        return GR_OK;
    }
    for (size_t index = 0; index < g_FormatMaps.size(); ++index)
    {
        if (FormatMapRowMatches(g_FormatMaps[index], srcID))
        {
            *outID = (unsigned long)FourCcToFormatID(g_FormatMaps[index].fourCc);
            return GR_OK;
        }
    }
    return GR_GENERIC; // Empty/miss leaves mandatory output unchanged.
}

Genresult DACOM_API CTextureLibrary::SetGenericSlot(int index, unsigned long value)
{
    // LAB_06ec0d10: no bounds branch in the indexed write.
    m_GenericSlots[index] = value;
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::GetGenericSlot(int index, unsigned long* out)
{
    // LAB_06ec0d30: no bounds or output-null branch.
    *out = m_GenericSlots[index];
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::GarbageCollect(int groupID)
{
    if (groupID != 0)
    {
        const std::map<int, TextureGroup>::iterator group = m_GroupRecords.find(groupID);
        if (group != m_GroupRecords.end())
        {
            for (size_t index = 0; index < group->second.m_Members.size(); ++index)
                ReleasePlaybackReference(group->second.m_Members[index]);
            m_GroupRecords.erase(group);
        }
    }
    for (std::map<unsigned long, TextureEntry*>::iterator it = m_CanonicalRecords.begin();
         it != m_CanonicalRecords.end();)
    {
        TextureEntry* entry = it->second;
        if (entry->m_RefCount <= 0)
        {
            DestroyEntry(entry);
            it = m_CanonicalRecords.erase(it);
        }
        else
            ++it;
    }
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::TickAllPlayback(int unused, float deltaSeconds)
{
    // LAB_06ec2060: signed-ID order, shared rounded millisecond argument.
    if (unused != 0)
        return GR_OK;
    if (m_ActivePlayback.empty())
        return GR_OK;

    const float milliseconds = (float)((double)deltaSeconds * 1000.0);
    for (std::map<int, TexturePlayback*>::iterator it = m_ActivePlayback.begin();
         it != m_ActivePlayback.end(); ++it)
    {
        AdvancePlayback(it->second, milliseconds);
    }
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::GetGroupPixelFormat(void* record, void* unused, int* outFormat)
{
    (void)unused;
    TextureEntry* entry = static_cast<TextureEntry*>(record);
    if (entry != nullptr && !entry->m_Frames.empty())
    {
        const unsigned long handle = entry->m_Children[0]->m_GPUHandle;
        if (handle != 0)
            return PipeGetTextureFormat(m_Pipeline, handle, outFormat);
    }
    *outFormat = 0;
    return GR_GENERIC;
}

Genresult DACOM_API CTextureLibrary::SetGroupName(int id, const char* name)
{
    if (id == -1 || id == 0)
        return GR_GENERIC;
    TextureGroup* group = FindGroup(id);
    if (group == nullptr)
        return GR_GENERIC;
    group->SetName(name);
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::GetGroupName(int id, char* buf, unsigned long size)
{
    if (id == -1 || id == 0)
        return GR_GENERIC;
    TextureGroup* group = FindGroup(id);
    if (group == nullptr)
        return GR_GENERIC;
    if (group->m_Name != nullptr)
    {
        std::strncpy(buf, group->m_Name.get(), size);
        buf[size - 1] = '\0';
    }
    else
        *buf = '\0';
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::FindOrCreateByName(const char* name, void** outTex)
{
    // LAB_06ec2760 returns -1 on an existing CRC; only a miss creates then queries.
    const unsigned long nameCRC = DACOM_CRC::GetCRC32(name);
    if (FindEntryByCRC(nameCRC) != nullptr)
        return GR_GENERIC;
    TextureEntry* entry;
    CreateTextureRecord(0, name, &entry, false);
    const unsigned long query[2] = { 0, DACOM_CRC::GetCRC32(name) };
    // The query stays read-only; the shared lookup has an opaque mutable signature.
    return FindTextureByCRC(const_cast<unsigned long*>(query), outTex);
}

Genresult DACOM_API CTextureLibrary::CreatePlaybackGroup(void* sourceRecord, int* outID)
{
    // LAB_06ec3050: canonical retention precedes optional ID allocation.
    if (outID != nullptr)
        *outID = -1;
    TextureEntry* source = static_cast<TextureEntry*>(sourceRecord);
    if (source == nullptr)
        return GR_GENERIC;
    AddRefEntryRecursive(source);
    if (outID == nullptr)
        return GR_OK;

    const int id = m_NextPlaybackID;
    m_NextPlaybackID = (int)((unsigned int)m_NextPlaybackID + 1);
    TexturePlayback& playback = m_PlaybackRecords.try_emplace(id).first->second;
    InitializePlayback(&playback, source);
    ++playback.m_RefCount;
    if (playback.m_FrameCount > 1)
        m_ActivePlayback[id] = &playback;
    *outID = id;
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::ReleaseTextureRecord(void* record)
{
    // LAB_06ec2870. Record is a pointer from FindTextureByCRC, not an id.
    if (record == nullptr)
        return GR_GENERIC;
    ReleaseEntryReference(static_cast<TextureEntry*>(record));
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::AddRefByID(int id)
{
    // FUN_06ec3140: the ID record owns its own count; source count is unchanged.
    TexturePlayback* playback = FindPlayback(id);
    if (playback == nullptr)
        return GR_GENERIC;
    ++playback->m_RefCount;
    return GR_OK;
}

int CTextureLibrary::ReleasePlaybackReference(int id)
{
    // FUN_06ec31a0: unsigned decrement is unconditional, including zero.
    const std::map<int, TexturePlayback>::iterator found = m_PlaybackRecords.find(id);
    if (id == -1 || found == m_PlaybackRecords.end())
        return -1;
    const unsigned int remaining = --found->second.m_RefCount;
    if (remaining == 0)
    {
        ReleaseEntryReference(found->second.m_Source);
        m_PlaybackRecords.erase(found);
        m_ActivePlayback.erase(id);
    }
    return (int)remaining;
}

Genresult DACOM_API CTextureLibrary::DecRefByID(int id)
{
    // LAB_06ec3260 maps exactly -1 to failure; other signed counts return 0.
    return ReleasePlaybackReference(id) == -1 ? GR_GENERIC : GR_OK;
}

Genresult DACOM_API CTextureLibrary::CopyName(void* node, char* buf, unsigned long size)
{
    // LAB_06ec2890: clear first, then copy only min(strlen, unsigned(Size-1)).
    *buf = '\0';
    TextureEntry* entry = static_cast<TextureEntry*>(node);
    if (entry == nullptr)
        return GR_GENERIC;
    const char* source = entry->GetName();
    const unsigned long length = (unsigned long)std::strlen(source);
    const unsigned long capacity = size - 1;
    const unsigned long count = length < capacity ? length : capacity;
    std::memcpy(buf, source, count);
    buf[count] = '\0';
    return GR_OK;
}

static TextureFrame* FindMutableFrame(TextureEntry* entry, int index)
{
    if (entry == nullptr)
        return nullptr;
    const unsigned int count = (unsigned int)entry->m_Frames.size();
    unsigned int selected = (unsigned int)index;
    if (selected == (unsigned int)TEXTURE_FRAME_LAST)
        selected = count - 1;
    if (selected >= count)
        return nullptr;
    return &entry->m_Frames[selected];
}

Genresult DACOM_API CTextureLibrary::SetFrameHandle(void* record, int index, unsigned long handle)
{
    // LAB_06ec2bf0: the first word is a child index, never a GPU handle.
    TextureFrame* frame = FindMutableFrame(static_cast<TextureEntry*>(record), index);
    if (frame == nullptr)
        return GR_GENERIC;
    frame->childIndex = handle;
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::SetFrameRect(void* record, int index, float u0, float v0,
                                                  float u1, float v1)
{
    TextureFrame* frame = FindMutableFrame(static_cast<TextureEntry*>(record), index);
    if (frame == nullptr)
        return GR_GENERIC;
    frame->uv[0] = u0;
    frame->uv[1] = v0;
    frame->uv[2] = u1;
    frame->uv[3] = v1;
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::SetTileRate(void* record, float value)
{
    // LAB_06ec2fc0 (retail record +0xC).
    TextureEntry* entry = static_cast<TextureEntry*>(record);
    if (entry == nullptr)
        return GR_GENERIC;
    entry->m_TileRate = value;
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::GetTileRate(void* record, float* out)
{
    // LAB_06ec2fe0.
    *out = 0.0f;
    TextureEntry* entry = static_cast<TextureEntry*>(record);
    if (entry == nullptr)
        return GR_GENERIC;
    *out = entry->m_TileRate;
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::GetFrameCount(void* record, int* out)
{
    // LAB_06ec3000.
    *out = 0;
    TextureEntry* entry = static_cast<TextureEntry*>(record);
    if (entry == nullptr)
        return GR_GENERIC;
    // LAB_06ec3016: null begin returns -1; an allocated empty range succeeds.
    if (entry->m_Frames.data() == nullptr)
        return GR_GENERIC;
    *out = (int)entry->m_Frames.size();
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::SetElapsedTime(int id, float seconds)
{
    // FUN_06ebe8c0 via slot 29: absolute set, then recompute current frame.
    TexturePlayback* entry = FindPlayback(id);
    if (entry == nullptr)
        return GR_GENERIC;
    SetPlaybackElapsed(entry, seconds);
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::GetElapsedTime(int id, float* out)
{
    // Retail ID miss leaves Out untouched, including Id == -1.
    if (id == -1)
        return GR_GENERIC;
    TexturePlayback* entry = FindPlayback(id);
    if (entry == nullptr)
        return GR_GENERIC;
    *out = (float)entry->m_ElapsedTime;
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::SetFrameIndex(int id, unsigned int index)
{
    // FUN_06ebe940: bounds-checked write of the current frame index.
    TexturePlayback* entry = FindPlayback(id);
    if (entry == nullptr)
        return GR_GENERIC;
    SetPlaybackFrame(entry, index);
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::GetFrameIndex(int id, unsigned int* out)
{
    // Retail ID miss leaves Out untouched, including Id == -1.
    if (id == -1)
        return GR_GENERIC;
    TexturePlayback* entry = FindPlayback(id);
    if (entry == nullptr)
        return GR_GENERIC;
    *out = entry->m_CurrentFrame;
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::SetLocalRate(int id, float value)
{
    // FUN_06ebe980: store a local rate and redirect the active-rate alias to it.
    // This only recomputes duration; elapsed/current-frame remain untouched.
    TexturePlayback* entry = FindPlayback(id);
    if (entry == nullptr)
        return GR_GENERIC;
    entry->m_LocalRate = value;
    entry->m_UseLocalRate = true;
    RecomputePlaybackDuration(entry);
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::GetEffectiveRate(int id, float* out)
{
    // Retail ID miss leaves Out untouched, including Id == -1.
    if (id == -1)
        return GR_GENERIC;
    TexturePlayback* entry = FindPlayback(id);
    if (entry == nullptr)
        return GR_GENERIC;
    *out = EffectivePlaybackRate(entry);
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::SetWrapMode(int id, int mode)
{
    // LAB_06ec3620: record+0x44 = mode (0 clamp, 1 loop, 2 ping-pong). The
    // setter does not recompute elapsed time or the current frame.
    TexturePlayback* entry = FindPlayback(id);
    if (entry == nullptr)
        return GR_GENERIC;
    entry->m_WrapMode = mode;
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::GetWrapMode(int id, int* out)
{
    TexturePlayback* entry = FindPlayback(id);
    if (entry == nullptr)
        return GR_GENERIC;
    *out = entry->m_WrapMode;
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::AdvanceTime(int id, float deltaSeconds)
{
    // FUN_06ec3700 rounds seconds*1000 to float before the millisecond core.
    TexturePlayback* entry = FindPlayback(id);
    if (entry == nullptr)
        return GR_GENERIC;
    const float milliseconds = (float)((double)deltaSeconds * 1000.0);
    AdvancePlayback(entry, milliseconds);
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::PeekNextGroupID(unsigned long* out)
{
    // LAB_06ec2240 reads tree size +0x4c, not allocation counter +0x50.
    *out = (unsigned long)m_GroupRecords.size() + 1;
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::GetSubCount(int id, int* out)
{
    if (id == 0)
    {
        // Retail +0x64 is the size of the canonical CRC tree +0x54.
        *out = (int)m_CanonicalRecords.size();
        return GR_OK;
    }
    TextureGroup* group = FindGroup(id);
    if (group == nullptr)
        return GR_GENERIC;
    *out = (int)group->m_Members.size();
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::EnumTexture(int id, int index, void** outRecord)
{
    if (id == 0)
    {
        std::map<unsigned long, TextureEntry*>::iterator it = m_CanonicalRecords.begin();
        unsigned int ordinal = 0;
        while (it != m_CanonicalRecords.end() && ordinal < (unsigned int)index)
        {
            ++it;
            ++ordinal;
        }
        if (it == m_CanonicalRecords.end())
            return GR_GENERIC;
        if (outRecord != nullptr)
        {
            AddRefEntryRecursive(it->second);
            *outRecord = it->second;
        }
        return GR_OK;
    }
    TextureGroup* group = FindGroup(id);
    if (group == nullptr || (unsigned int)index >= group->m_Members.size())
        return GR_GENERIC;
    ResolveTextureRecord(group->m_Members[(unsigned int)index], outRecord);
    return GR_OK; // Retail discards the resolver HRESULT.
}

Genresult DACOM_API CTextureLibrary::AddSubTexture(int groupID, void* record)
{
    if (groupID == 0)
        return GR_GENERIC;
    TextureGroup* group = FindGroup(groupID);
    if (group == nullptr)
        return GR_GENERIC;
    int playbackID;
    if (CreatePlaybackGroup(record, &playbackID) < 0)
        return GR_GENERIC;
    group->m_Members.push_back(playbackID);
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::RemoveSubTexture(int groupID, void* record)
{
    if (groupID == 0)
        return GR_GENERIC;
    TextureGroup* group = FindGroup(groupID);
    if (group == nullptr)
        return GR_GENERIC;
    size_t index = 0;
    while (index != group->m_Members.size())
    {
        void* resolved;
        if (ResolveTextureRecord(group->m_Members[index], &resolved) < 0)
        {
            // Retail (06ec26f0) retries the same member forever; the port moves on to the next.
            ++index;
            continue;
        }

        ReleaseTextureRecord(resolved);
        if (resolved == record)
        {
            DecRefByID(group->m_Members[index]);
            group->m_Members.erase(group->m_Members.begin() + index);
            return GR_OK;
        }
        ++index;
    }
    return GR_GENERIC;
}

Genresult DACOM_API CTextureLibrary::AllocateNewTextureID(int* outID)
{
    // FUN_06ec1950 creates an empty named-group payload, no canonical texture.
    TextureGroup& group = m_GroupRecords.try_emplace(m_NextID).first->second;
    group.SetName(nullptr);
    group.m_Members.clear();
    *outID = m_NextID;
    m_NextID = (int)((unsigned int)m_NextID + 1);
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::SetRecordName(void* record, const char* name)
{
    // LAB_06ec28e0 probes the incoming name, then erases that node before renaming Record.
    const unsigned long key = DACOM_CRC::GetCRC32(name);
    const std::map<unsigned long, TextureEntry*>::iterator found = m_CanonicalRecords.find(key);
    TextureEntry* entry = static_cast<TextureEntry*>(record);
    if (found == m_CanonicalRecords.end() || entry == nullptr)
        return GR_GENERIC;
    m_CanonicalRecords.erase(found);
    entry->SetName(name);
    StoreByNameCRC(entry);
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::SetSubTexture(void* record, int index, int textureID)
{
    TextureEntry* parent = static_cast<TextureEntry*>(record);
    if (parent == nullptr)
        return GR_GENERIC;
    TextureEntry* child = nullptr;
    const unsigned long handle = (unsigned long)textureID;
    for (std::map<unsigned long, TextureEntry*>::const_iterator it = m_CanonicalRecords.begin();
         it != m_CanonicalRecords.end(); ++it)
    {
        if (it->second->m_GPUHandle == handle)
        {
            child = it->second;
            break;
        }
    }
    const unsigned int childIndex = (unsigned int)index;
    const unsigned int requiredCount = childIndex + 1;
    if (child != nullptr)
    {
        if (childIndex < parent->m_Children.size())
            ReleaseEntryReference(parent->m_Children[childIndex], true);
        // Retail (06ec2a5c) retains the parent, not the replacement child.
        if (parent != child)
            AddRefEntryRecursive(parent);
        if (parent->m_Children.size() < requiredCount)
            parent->m_Children.resize(requiredCount, nullptr);
        parent->m_Children[childIndex] = child;
    }
    else
    {
        char anonymousName[64];
        std::sprintf(anonymousName, "anon%i", textureID);
        if (!CreateTextureRecord(handle, anonymousName, &child, false))
            return GR_GENERIC;
        // Retail: the new record is stored in its own child list; Record is left alone.
        if (child->m_Children.size() < requiredCount)
            child->m_Children.resize(requiredCount, nullptr);
        child->m_Children[childIndex] = child;
    }
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::ResolveTextureRecord(int id, void** out)
{
    // FUN_06ec3290 retains Source before proving it is indexed by name.
    TexturePlayback* playback = FindPlayback(id);
    if (playback == nullptr)
        return GR_GENERIC;
    TextureEntry* source = playback->m_Source;
    AddRefEntryRecursive(source);
    for (std::map<unsigned long, TextureEntry*>::const_iterator it = m_CanonicalRecords.begin();
         it != m_CanonicalRecords.end(); ++it)
    {
        if (it->second == source)
        {
            *out = source;
            return GR_OK;
        }
    }
    return GR_GENERIC;
}

Genresult DACOM_API CTextureLibrary::EnumGroup(int index, int* outID)
{
    if ((unsigned int)index >= (unsigned int)m_GroupRecords.size() + 1)
        return GR_GENERIC;
    if (index == 0)
    {
        *outID = 0;
        return GR_OK;
    }
    std::map<int, TextureGroup>::iterator it = m_GroupRecords.begin();
    for (int ordinal = 1; ordinal < index; ++ordinal)
        ++it;
    *outID = it->first;
    return GR_OK;
}
