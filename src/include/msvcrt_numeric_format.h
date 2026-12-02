// Selected VC6 numeric formatting contracts (legacy printf null termination, locale-free
// conversions) that Lua and NumberStringChild depend on.
//
// Options are kept local because changing the module-wide UCRT policy would affect other users.
//
// Port-only: compatibility shim for the UCRT.

#ifndef MSVCRT_NUMERIC_FORMAT_H
#define MSVCRT_NUMERIC_FORMAT_H

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <stdarg.h>
#include <locale.h>

/* Selected VC6 numeric contracts used by Lua and NumberStringChild.
 * Keep options local: changing the module-wide UCRT policy affects other users. */
static int MsvcrtLegacyVsnprintf(char* buffer, size_t count, char const* format, va_list args)
{
    return __stdio_common_vsprintf(
        _CRT_INTERNAL_PRINTF_LEGACY_VSPRINTF_NULL_TERMINATION |
        _CRT_INTERNAL_PRINTF_LEGACY_MSVCRT_COMPATIBILITY |
        _CRT_INTERNAL_PRINTF_LEGACY_THREE_DIGIT_EXPONENTS,
        buffer, count, format, NULL, args);
}

static int MsvcrtLegacySnprintf(char* buffer, size_t count, char const* format, ...)
{
    int result;
    va_list args;
    va_start(args, format);
    result = MsvcrtLegacyVsnprintf(buffer, count, format, args);
    va_end(args);
    return result;
}

static void MsvcrtRoundDigits(char* digits, int keep, int* point)
{
    int index;
    if (keep < 0 || keep >= 17 || digits[keep] < '5')
        return;
    index = keep - 1;
    while (index >= 0 && digits[index] == '9')
        digits[index--] = '0';
    if (index >= 0)
        ++digits[index];
    else
    {
        digits[0] = '1';
        for (index = 1; index < 17; ++index)
            digits[index] = '0';
        ++*point;
    }
}

static int MsvcrtIsSpecial(double value)
{
    uint64_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return (bits & UINT64_C(0x7ff0000000000000)) == UINT64_C(0x7ff0000000000000);
}

static void MsvcrtFormatLuaNumber(char* buffer, double value)
{
    char digits[32];
    char* cursor = buffer;
    int point, sign, length, index;
    char decimal = localeconv()->decimal_point[0];
    if (MsvcrtIsSpecial(value))
    {
        MsvcrtLegacySnprintf(buffer, 32, "%.16g", value);
        return;
    }
    _ecvt_s(digits, sizeof(digits), value, 17, &point, &sign);
    if (value == 0.0)
        point = 1; // %g emits 0/-0; _ecvt_s reports a decimal point at zero.
    MsvcrtRoundDigits(digits, 16, &point);
    length = 16;
    while (length > 1 && digits[length - 1] == '0')
        --length;
    if (sign)
        *cursor++ = '-';
    if (point - 1 < -4 || point - 1 >= 16)
    {
        *cursor++ = digits[0];
        if (length > 1)
        {
            *cursor++ = decimal;
            memcpy(cursor, digits + 1, length - 1);
            cursor += length - 1;
        }
        MsvcrtLegacySnprintf(cursor, 32 - (size_t)(cursor - buffer),
            "e%c%03d", point - 1 < 0 ? '-' : '+', abs(point - 1));
        return;
    }
    if (point <= 0)
    {
        *cursor++ = '0';
        *cursor++ = decimal;
        for (index = 0; index < -point; ++index)
            *cursor++ = '0';
        memcpy(cursor, digits, length);
        cursor += length;
    }
    else
    {
        for (index = 0; index < point; ++index)
            *cursor++ = index < length ? digits[index] : '0';
        if (length > point)
        {
            *cursor++ = decimal;
            memcpy(cursor, digits + point, length - point);
            cursor += length - point;
        }
    }
    *cursor = 0;
}

/* NumberStringChild passes a widened float and a single %.Nf with a suffix.
 * VC6's fixed output pads zeros after its 17 significant decimal digits. */
static int MsvcrtNumericVsnprintf(char* buffer, size_t count, char const* format, va_list args)
{
    char const* cursor = format;
    int precision = 0;
    if (cursor[0] == '%' && cursor[1] == '.' && cursor[2] >= '0' && cursor[2] <= '9')
    {
        cursor += 2;
        while (*cursor >= '0' && *cursor <= '9' && precision <= 100)
            precision = precision * 10 + (*cursor++ - '0');
        if (*cursor == 'f' && precision <= 100 &&
            (strchr(cursor + 1, '%') == NULL || strcmp(cursor + 1, "%") == 0 || strcmp(cursor + 1, "%%") == 0))
        {
            double value = va_arg(args, double);
            char digits[32], output[512];
            char* out = output;
            char const* suffix = strcmp(cursor + 1, "%") == 0 ? "" :
                (strcmp(cursor + 1, "%%") == 0 ? "%" : cursor + 1);
            int point, sign, index, keep, length;
            if (MsvcrtIsSpecial(value))
                return MsvcrtLegacySnprintf(buffer, count, format, value);
            _ecvt_s(digits, sizeof(digits), value, 17, &point, &sign);
            keep = point + precision;
            MsvcrtRoundDigits(digits, keep, &point);
            if (keep >= 0 && point + precision > keep)
                keep = point + precision;
            if (sign)
                *out++ = '-';
            for (index = 0; index < (point > 0 ? point : 1); ++index)
                *out++ = point > 0 && index < 17 && index < keep ? digits[index] : '0';
            if (precision)
                *out++ = localeconv()->decimal_point[0];
            for (index = 0; index < precision; ++index)
            {
                int digit = point + index;
                *out++ = digit >= 0 && digit < 17 && digit < keep ? digits[digit] : '0';
            }
            length = (int)(out - output);
            if (length + strlen(suffix) >= sizeof(output))
                return -1;
            strcpy(out, suffix);
            length += (int)strlen(suffix);
            if ((size_t)length >= count)
            {
                memcpy(buffer, output, count);
                return (size_t)length == count ? length : -1;
            }
            memcpy(buffer, output, length + 1);
            return length;
        }
    }
    return MsvcrtLegacyVsnprintf(buffer, count, format, args);
}
#endif
