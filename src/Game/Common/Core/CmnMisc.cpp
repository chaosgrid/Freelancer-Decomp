// Utilities shared across Common.dll: string helpers, the random vector generators, file
// system paths, the client and server run-permission events, DllMain and screen projection of
// bounding spheres.
//
// Also the module's shared constants and ids such as SUBOBJ_ID_NONE and g_DeathCommFuse. The
// declarations are in CmnMisc.h.
//
// Retail: Common.dll, Common\CmnMisc.cpp.

#include "Common/CmnMisc.h"
#include "X86Math/X86Math.h"
#include "Common/Reputation.h"
#include "ReadFile/ReadFile.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "DACOM/DACOM.h"
// x87 sine, cosine, tangent and arctangent for the Random* family and GetProjectedBoundingSphere
#include "Math/X87Trig.h"
#include "DACOM/CallDacomStricmp.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <direct.h>
#include <io.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#include "Common/Csys.h"
#include "Common/Universe.h"
#include "Common/FLIDMaker.h"
#include "Common/RichText.h"
#include "Common/StateMachine.h"
#include "Common/Constants.h"  // the tuning globals defined here

// ============================================================================
// Math utilities
// ============================================================================

// strtok only cuts the first token in place; every compare then uses string
// itself (DACOM.DLL stricmp). defaultName is never read.
// Retail: 0x06303840
COMMON_API unsigned long __cdecl SelectOptionFromString(char* string, OptionSpec const* const options, int count, char const* defaultName)
{
    char* token = strtok(string, ",;/ ");
    if (token != nullptr && count > 0)
    {
        for (int i = 0; i < count; ++i)
        {
            if (CallDacomStricmp(string, options[i].Name) == 0)
            {
                return options[i].Value;
            }
        }
    }
    return 0xffffffff;
}

// ============================================================================
// CRT-heap string helpers (MallocStrcpy family; StringAlloc is the StringCache in StringCache.cpp)
// ============================================================================

// CRT-heap string helpers. Unlike StringAlloc (StringCache pool, never freed) these strings
// are owned by the caller and released with MallocStrfree / MallocWstrfree.

// The old *dest is not freed; dest is dereferenced unchecked.
// Retail: 0x06334400
char const* __cdecl MallocStrcpy(char** dest, char const* src)
{
    if (src != nullptr)
    {
        *dest = _strdup(src);
        return *dest;
    }
    *dest = nullptr;
    return *dest;
}

// One body with MallocWstrfree. str is dereferenced unchecked.
// Retail: 0x06334430
void __cdecl MallocStrfree(char** str)
{
    if (*str != nullptr)
    {
        free(*str);
        *str = nullptr;
    }
}

// Retail: 0x06334450
wchar_t const* __cdecl MallocWstrcpy(wchar_t** dest, wchar_t const* src)
{
    if (src != nullptr)
    {
        *dest = _wcsdup(src);
        return *dest;
    }
    *dest = nullptr;
    return *dest;
}

// The same body as MallocStrfree.
// Retail: 0x06334430
void __cdecl MallocWstrfree(wchar_t** str)
{
    if (*str != nullptr)
    {
        free(*str);
        *str = nullptr;
    }
}

// ============================================================================
// Client/server run-permission handshake
// ============================================================================

// Helpers local to this file.
namespace
{
    // Both events come from static initialisers, client first: manual reset, initially
    // signalled. Nothing closes them.
    HANDLE g_RunPermissionClientEvent =
        CreateEventA(nullptr, TRUE, TRUE, "MicrosoftFreelancerClientCanRunEvent");
    HANDLE g_RunPermissionServerEvent =
        CreateEventA(nullptr, TRUE, TRUE, "MicrosoftFreelancerServerCanRunEvent");

    unsigned long const CLIENT_RUN_TIMEOUT_MS = 0x1388;   // 5000
    unsigned long const SERVER_RUN_TIMEOUT_MS = 0x1f4;    // 500
} // namespace

// Retail: 0x0631d9b0
void __cdecl WaitForClientRunPermission()
{
    ResetEvent(g_RunPermissionServerEvent);
    if (WaitForSingleObject(g_RunPermissionClientEvent, CLIENT_RUN_TIMEOUT_MS) == WAIT_TIMEOUT)
        SetEvent(g_RunPermissionClientEvent);
}

// The mirror image of WaitForClientRunPermission, with the shorter budget.
// Retail: 0x0631d9f0
void __cdecl WaitForServerRunPermission()
{
    ResetEvent(g_RunPermissionClientEvent);
    if (WaitForSingleObject(g_RunPermissionServerEvent, SERVER_RUN_TIMEOUT_MS) == WAIT_TIMEOUT)
        SetEvent(g_RunPermissionServerEvent);
}

// Retail: 0x0631da30
void __cdecl GiveClientRunPermission()
{
    SetEvent(g_RunPermissionClientEvent);
}

// Retail: 0x0631da40
void __cdecl GiveServerRunPermission()
{
    SetEvent(g_RunPermissionServerEvent);
}

// Waits on one object but keeps the message queue moving. WM_QUIT stops the wait and reports a
// timeout; as in the original, it is removed from the queue and not re-posted.
// Retail: 0x062fd4c0
unsigned long __cdecl SafeWaitForSingleObject(HANDLE handle, unsigned long timeout)
{
    for (;;)
    {
        MSG msg;
        while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE) != 0)
        {
            if (msg.message == WM_QUIT)
                return WAIT_TIMEOUT;
            DispatchMessageA(&msg);
        }

        // Retail passes 0xff literally. That was QS_ALLINPUT when this shipped;
        // on Vista and later QS_ALLINPUT gained QS_RAWINPUT and became 0x4ff, so the constant
        // is spelled out here to keep the wake mask retail's.
        unsigned long const RETAIL_WAKE_MASK = 0xff;
        DWORD const result =
            MsgWaitForMultipleObjects(1, &handle, FALSE, timeout, RETAIL_WAKE_MASK);
        if (result != 1)
            return result;
    }
}

// ============================================================================
// Hex <-> wide-string and GUID text parsing
// ============================================================================

// Helpers local to this file.
namespace
{
    // ParseGUID's hex digit test, on the raw signed char.
    bool IsGUIDHexDigit(char ch)
    {
        if (ch >= '0' && ch <= '9')
            return true;
        if (ch >= 'a' && ch <= 'f')
            return true;
        return ch >= 'A' && ch <= 'F';
    }

    // Advance past a run of hex digits, stopping at the separator or the terminator.
    char const* SkipGUIDField(char const* cursor)
    {
        while (*cursor != '\0' && IsGUIDHexDigit(*cursor))
            cursor += 1;
        return cursor;
    }

    // The two-character group ParseGUID builds on the stack.
    unsigned long ReadGUIDByte(char const* pair)
    {
        char buf[3];
        buf[0] = pair[0];
        buf[1] = pair[1];
        buf[2] = '\0';
        return strtoul(buf, nullptr, 16);
    }

    char const g_NullGUIDText[] = "{00000000-0000-0000-0000-000000000000}";
} // namespace

// Variables local to this file.
namespace
{
    // One shared buffer that every FiletimeToWstring call overwrites.
    wchar_t g_FileTimeText[0x100];
} // namespace

// Retail: 0x06303360
wchar_t const* __cdecl FiletimeToWstring(_FILETIME const& time)
{
    if (time.dwHighDateTime == 0 && time.dwLowDateTime == 0)
    {
        // A zero FILETIME is the empty string, not "01/01/1601".
        wcscpy(g_FileTimeText, L"");
        return g_FileTimeText;
    }

    SYSTEMTIME local;
    FileTimeToSystemTime(&time, &local);

    // 0x400 is LOCALE_SYSTEM_DEFAULT, 0xe is
    // TIME_NOSECONDS|TIME_NOTIMEMARKER|TIME_FORCE24HOURFORMAT, 1 is DATE_SHORTDATE.
    char timeText[0x40];
    GetTimeFormatA(0x400, 0xe, &local, nullptr, timeText, 0x40);
    char dateText[0x40];
    GetDateFormatA(0x400, 1, &local, nullptr, dateText, 0x40);

    wchar_t wideTime[0x40];
    mbstowcs(wideTime, timeText, 0x40);
    wchar_t wideDate[0x40];
    mbstowcs(wideDate, dateText, 0x40);

    wcscpy(g_FileTimeText, wideDate);
    wcscat(g_FileTimeText, L" ");
    wcscat(g_FileTimeText, wideTime);
    return g_FileTimeText;
}

// The empty string takes the hex path too, where the first sscanf fails and only the
// terminator is written.
// Retail: 0x063032b0
void __cdecl HexToWide(char const* src, wchar_t* dst)
{
    bool allHex = true;
    for (char const* scan = src; *scan != '\0'; ++scan)
    {
        if (isxdigit((unsigned char)*scan) == 0)
        {
            allHex = false;
            break;
        }
    }

    if (!allHex)
    {
        size_t const needed = mbstowcs(nullptr, src, 0);
        mbstowcs(dst, src, needed + 1);
        return;
    }

    char const* cursor = src;
    wchar_t* out = dst;
    unsigned int value = 0;
    int read = sscanf(cursor, "%04x", &value);
    while (read != 0 && read != -1)
    {
        *out = (wchar_t)value;
        cursor += 4;
        out += 1;
        value = 0;
        read = sscanf(cursor, "%04x", &value);
    }
    *out = 0;
}

// Four characters per code unit, no terminator until the end.
// Retail: 0x06303260
void __cdecl WideToHex(wchar_t const* src, char* dst)
{
    wchar_t const* cursor = src;
    char* out = dst;
    while (*cursor != 0)
    {
        sprintf(out, "%04x", (unsigned int)*cursor);
        cursor += 1;
        out += 4;
    }
    *out = '\0';
}

// As in the original, the brace search runs over text, but the null-GUID shortcut compares the
// start of text, not the position found.
// Retail: 0x0631b980
_GUID* __cdecl ParseGUID(char const* text, _GUID* out)
{
    char const* cursor = text;
    while (*cursor != '\0' && *cursor != '{')
        cursor += 1;

    if (strncmp(text, g_NullGUIDText, strlen(g_NullGUIDText)) == 0)
    {
        out->Data1 = 0;
        out->Data2 = 0;
        out->Data3 = 0;
        memset(out->Data4, 0, sizeof(out->Data4));
        return nullptr;
    }

    // Port-only: the original also copies the rest of the string into a stack buffer here and
    // never reads it back, so a long tail overruns the frame; here the copy is left out
    // (docs/deviations.md, "ParseGUID").
    cursor += 1;

    char const* field = cursor;
    cursor = SkipGUIDField(cursor);
    unsigned long const data1 = strtoul(field, nullptr, 16);
    cursor += 1;                                  // past the '-'

    field = cursor;
    cursor = SkipGUIDField(cursor);
    unsigned long const data2 = strtoul(field, nullptr, 16);
    cursor += 1;

    field = cursor;
    cursor = SkipGUIDField(cursor);
    unsigned long const data3 = strtoul(field, nullptr, 16);
    cursor += 1;

    // The fourth group is two bytes, then the '-'.
    unsigned char data4[8];
    data4[0] = (unsigned char)ReadGUIDByte(cursor);
    cursor += 2;
    data4[1] = (unsigned char)ReadGUIDByte(cursor);
    cursor += 3;

    int index = 0;
    for (; index < 6; ++index)
    {
        data4[2 + index] = (unsigned char)ReadGUIDByte(cursor);
        cursor += 2;
    }

    out->Data1 = data1;
    out->Data2 = (unsigned short)data2;
    out->Data3 = (unsigned short)data3;
    memcpy(out->Data4, data4, sizeof(data4));

    // Retail compares against a never-written zero static, i.e. GUID_NULL.
    static _GUID const NULL_GUID = {0, 0, 0, {0, 0, 0, 0, 0, 0, 0, 0}};
    if (memcmp(out, &NULL_GUID, sizeof(_GUID)) == 0)
        return nullptr;
    return out;
}

// FrustumCull / SphereCull and their helpers live in Zone.cpp (Systems.cpp in retail).

// ============================================================================
// Global constants (initialized with the original's values)
// ============================================================================

double g_DaysPerSecond = 1.0 / 60.0;         // 1/60: the game's "day" is 60 real seconds

bool g_PlayerTrailAvailable = false;

// These four are IDString objects in the original too, each set by its own static initializer.
// CreateID only touches FLIDMaker's lazily built singleton, so this is safe regardless of
// translation-unit init order. ReadConstants can override the first three from the ini, as in
// the original.
IDString g_DeathCommFuse = { CreateID("death_comm") };
IDString g_FireFailedSound = { CreateID("fire_dry") };
IDString g_SndCargoJettisoned = { CreateID("cargo_jettison") };
IDString g_SpaceflightLocationID = { CreateID("Spaceflight") };

unsigned short const SUBOBJ_ID_NONE = 0;
unsigned short const SUBOBJ_ID_ROOT = 1;
unsigned short const SUBOBJ_ID_POWER = 2;

// SMM_CHANGE_STATE and SMM_TIMEOUT are message-type ids, not literals: each has its own static
// initialiser that calls CStateMachineMessage::GenerateUniqueMessageType(). Nothing else draws
// an id first, so they are 1 and 2 and the first runtime call returns 3. The declaration order
// below is load-bearing: it reproduces the original initialisation order.
unsigned const SMM_CHANGE_STATE = CStateMachineMessage::GenerateUniqueMessageType();  // == 1
unsigned const SMM_TIMEOUT = CStateMachineMessage::GenerateUniqueMessageType();       // == 2

// ============================================================================
// Utility functions
// ============================================================================

// Constants shared by the Random* family, with the original's values.
// Values that stay on the x87 stack in the original are held as double here.
// Helpers local to this file.
namespace
{
float const RAND_UNIT_SCALE = 3.0517578125e-05f;      // 1/32768
double const RAND_TWO_PI = 6.2831854820251465;        // 2*pi rounded through float
double const RAND_ONE_THIRD = 0.3333333333333333;
float const RAND_ZERO = 0.0f;
float const RAND_HALF = 0.5f;
float const RAND_ONE = 1.0f;
double const RAND_ALIGNED_DOT = 0.998;

// The product stays unrounded.
double RandUnit()
{
    return (double)(rand()) * (double)(RAND_UNIT_SCALE);
}
} // namespace

// x and y are rounded to float, z stays exact; no rejection loop. All three draws equal to
// 0x3fff divide by zero, as in the original.
// Retail: 0x06303450
Vector __cdecl RandomVector(float radius)
{
    float const x = (float)(rand() - 0x3fff);
    float const y = (float)(rand() - 0x3fff);
    double const z = (double)(rand() - 0x3fff);
    double const scale = (double)(radius) /
        sqrt(z * z + (double)(y) * y + (double)(x) * x);

    Vector result;
    result.x = (float)((double)(x) * scale);
    result.y = (float)((double)(y) * scale);
    result.z = (float)(scale * z);
    return result;
}

// The lower clamp tests the unrounded value, the upper one the stored float.
// Retail: 0x0631da50
Vector __cdecl RandomOnUnitSphere()
{
    float const u1 = (float)(RandUnit());
    float const u2 = (float)(RandUnit());

    double const cosRaw = (double)(u1) + (double)(u1) - 1.0;
    float cosTheta = (float)(cosRaw);
    if (cosRaw < -1.0)
        cosTheta = -1.0f;
    if (cosTheta > 1.0f)
        cosTheta = 1.0f;

    double const theta = acos((double)(cosTheta));
    double const phi = (double)(u2) * RAND_TWO_PI;
    double const sinTheta = X87Sin(theta);

    Vector result;
    result.x = (float)(X87Sin(phi) * sinTheta);
    result.y = X87CosF(theta);
    result.z = (float)(X87Cos(phi) * sinTheta);
    return result;
}

// acos takes the unrounded cosine; the stored float feeds y.
// Retail: 0x0631db20
Vector __cdecl RandomInsideSphere(float radius)
{
    float const scaled = (float)(pow(RandUnit(), RAND_ONE_THIRD) * radius);

    double const cosRaw = RandUnit() * 2.0 - 1.0;
    float const cosTheta = (float)(cosRaw);
    float const sinScaled = (float)(X87Sin(acos(cosRaw)) * scaled);

    double const phi = RandUnit() * RAND_TWO_PI;

    Vector result;
    result.x = (float)(X87Sin(phi) * sinScaled);
    result.y = (float)((double)(cosTheta) * scaled);
    result.z = (float)(X87Cos(phi) * sinScaled);
    return result;
}

// The box is [0, extent), not centred.
// Retail: 0x0631dd30
Vector __cdecl RandomInsideBox(float x, float y, float z)
{
    float const resultX = (float)((double)(rand()) * x * RAND_UNIT_SCALE);
    float const resultY = (float)((double)(rand()) * y * RAND_UNIT_SCALE);
    float const resultZ = (float)((double)(rand()) * z * RAND_UNIT_SCALE);

    Vector result;
    result.x = resultX;
    result.y = resultY;
    result.z = resultZ;
    return result;
}

// The cylinder axis is y.
// Retail: 0x0631dbd0
Vector __cdecl RandomInsideCylinder(float radius, float halfHeight)
{
    float const scaled = (float)(sqrt(RandUnit()) * radius);
    float const negHalfHeight = -halfHeight;
    double const t = RandUnit();
    double const phi = RandUnit() * RAND_TWO_PI;

    Vector result;
    result.x = (float)(X87Sin(phi) * scaled);
    result.y = (float)(((double)(halfHeight) - negHalfHeight) * t + negHalfHeight);
    result.z = (float)(X87Cos(phi) * scaled);
    return result;
}

// Three radius draws, then theta and phi.
// Retail: 0x0631ddb0
Vector __cdecl RandomInsideEllipsoid(float a, float b, float c)
{
    float const scaledA = (float)(pow(RandUnit(), RAND_ONE_THIRD) * a);
    float const scaledB = (float)(pow(RandUnit(), RAND_ONE_THIRD) * b);
    float const scaledC = (float)(pow(RandUnit(), RAND_ONE_THIRD) * c);

    double const cosRaw = RandUnit() * 2.0 - 1.0;
    float const cosTheta = (float)(cosRaw);
    float const sinTheta = X87SinF(acos(cosRaw));

    double const phi = RandUnit() * RAND_TWO_PI;

    Vector result;
    result.x = (float)(X87Sin(phi) * ((double)(sinTheta) * scaledA));
    result.y = (float)((double)(cosTheta) * scaledB);
    result.z = (float)(X87Cos(phi) * ((double)(sinTheta) * scaledC));
    return result;
}

// As RandomInsideCylinder (axis y) with the radius in [inner, outer).
// Retail: 0x0631dc80
Vector __cdecl RandomInsideRing(float outer, float inner, float halfHeight)
{
    float const scaled = (float)(sqrt(RandUnit()) * ((double)(outer) - inner) + inner);
    float const negHalfHeight = -halfHeight;
    double const t = RandUnit();
    double const phi = RandUnit() * RAND_TWO_PI;

    Vector result;
    result.x = (float)(X87Sin(phi) * scaled);
    result.y = (float)(((double)(halfHeight) - negHalfHeight) * t + negHalfHeight);
    result.z = (float)(X87Cos(phi) * scaled);
    return result;
}

// A random direction inside a cone of half-angle angle around +z, rotated so that +z maps onto
// dir. The axis dir x (0,0,1) keeps the original's 0.0f products. No guard: dir == +z gives 0/0,
// as in the original.
// Retail: 0x0631deb0
Vector __cdecl RandomSphereConstrained(Vector const& dir, float angle)
{
    double const zeroZ = (double)(dir.z) * RAND_ZERO;
    float const axisX = (float)((double)(dir.y) - zeroZ);
    float const axisY = (float)(zeroZ - dir.x);
    float const zeroX = (float)((double)(dir.x) * RAND_ZERO);
    float const zeroY = (float)((double)(dir.y) * RAND_ZERO);
    float const axisZ = (float)((double)(zeroX) - zeroY);

    double const halfAngle = acos((double)(zeroY) + zeroX + dir.z) * RAND_HALF;
    Quaternion rotation;
    rotation.w = X87CosF(halfAngle);
    float const axisScale = (float)(X87Sin(halfAngle) /
        sqrt((double)(axisZ) * axisZ + (double)(axisY) * axisY +
             (double)(axisX) * axisX));
    // Each product rounded to float.
    rotation.x = axisScale * axisX;
    rotation.y = axisScale * axisY;
    rotation.z = axisScale * axisZ;

    // One rounding (negation is exact).
    float const negSinAngle = -X87SinF((double)(angle));
    float const height = (float)(RandUnit() * ((double)(RAND_ONE) - negSinAngle) + negSinAngle);
    float const phi = (float)(RandUnit() * RAND_TWO_PI);
    double const ring = X87Cos(asin((double)(height)));

    Vector point;
    point.x = (float)(X87Cos((double)(phi)) * ring);
    point.y = (float)(X87Sin((double)(phi)) * ring);
    point.z = height;

    Matrix frame;
    Acquire3DMathEngine()->QuaternionToMatrix(frame, rotation);
    Vector rotated;
    Acquire3DMathEngine()->TransposeTransform(rotated, frame, point);

    Vector result;
    result.x = rotated.x;
    result.y = rotated.y;
    result.z = rotated.z;
    return result;
}

// A random direction at an angle in [minAngle, maxAngle) from +z, spun about z, then rotated so
// that +z maps onto dir, unless dir is already within the 0.998 dot (NaN included), when the
// spun vector is returned as is. As in the original, cos takes the unrounded phi but sin the
// float-rounded one.
// Retail: 0x0631e050
Vector __cdecl RandomSphereConstrainedRange(Vector const& dir, float minAngle, float maxAngle)
{
    double const angleValue = RandUnit() * ((double)(maxAngle) - minAngle) + minAngle;
    Vector cone;
    cone.x = X87SinF(angleValue);
    cone.y = 0.0f;
    cone.z = X87CosF(angleValue);

    // One rounding each into the float matrix.
    double const phiRaw = RandUnit() * RAND_TWO_PI;
    float const phiStored = (float)(phiRaw);
    float const cosPhi = X87CosF(phiRaw);
    float const sinPhi = X87SinF((double)(phiStored));
    Matrix spin;
    spin.e[0][0] = cosPhi;
    spin.e[0][1] = -sinPhi;
    spin.e[0][2] = 0.0f;
    spin.e[1][0] = sinPhi;
    spin.e[1][1] = cosPhi;
    spin.e[1][2] = 0.0f;
    spin.e[2][0] = 0.0f;
    spin.e[2][1] = 0.0f;
    spin.e[2][2] = 1.0f;

    Vector spun;
    Acquire3DMathEngine()->TransformMatrix(spun, spin, cone);

    double const zeroY = (double)(dir.y) * RAND_ZERO;
    double const zeroX = (double)(dir.x) * RAND_ZERO;
    double const dot = zeroX + zeroY + dir.z;
    float const dotStored = (float)(dot);

    Vector result;
    if (!(dot < RAND_ALIGNED_DOT))
    {
        result.x = spun.x;
        result.y = spun.y;
        result.z = spun.z;
        return result;
    }

    double const zeroZ = (double)(dir.z) * RAND_ZERO;
    float const axisX = (float)((double)(dir.y) - zeroZ);
    float const axisY = (float)(zeroZ - dir.x);
    float const axisZ = (float)(zeroX - zeroY);

    double const halfAngle = acos((double)(dotStored)) * RAND_HALF;
    double const axisScale = X87Sin(halfAngle) /
        sqrt((double)(axisZ) * axisZ + (double)(axisY) * axisY +
             (double)(axisX) * axisX);

    Quaternion rotation;
    rotation.w = X87CosF(halfAngle);
    rotation.x = (float)((double)(axisX) * axisScale);
    rotation.y = (float)((double)(axisY) * axisScale);
    rotation.z = (float)((double)(axisZ) * axisScale);

    Matrix frame;
    Acquire3DMathEngine()->QuaternionToMatrix(frame, rotation);
    Vector rotated;
    Acquire3DMathEngine()->TransposeTransform(rotated, frame, spun);

    result.x = rotated.x;
    result.y = rotated.y;
    result.z = rotated.z;
    return result;
}

// No argument checks.
// Retail: 0x063047d0
char* __cdecl SafeStrcpy(char* dest, int size, char const* src)
{
    char* const result = strncpy(dest, src, (size_t)size);
    dest[size - 1] = '\0';
    return result;
}

// A full destination returns null. strncat's terminator may land on dest[size], as in the
// original.
// Retail: 0x06304800
char* __cdecl SafeStrcat(char* dest, int size, char const* src)
{
    int const length = (int)strlen(dest);
    if (!(length < size))
        return nullptr;

    char* const result = strncat(dest, src, (size_t)(size - length));
    dest[size - 1] = '\0';
    return result;
}

// size is a byte count. No checks.
// Retail: 0x06304840
wchar_t* __cdecl SafeWcscpy(wchar_t* dest, int size, wchar_t const* src)
{
    unsigned int const count = (unsigned int)size >> 1;
    wchar_t* const result = wcsncpy(dest, src, count);
    dest[(int)count - 1] = 0;
    return result;
}

// Case-sensitive. Both null -> true, exactly one null -> false.
// Retail: 0x06334480
bool __cdecl Strequal(char const* a, char const* b)
{
    if (a == nullptr || b == nullptr)
        return a == b;
    return strcmp(a, b) == 0;
}

// No null check on path. Each prefix ending at a '\\', and the whole path, is created when
// missing; a trailing '\\' ends the walk.
// Retail: 0x06304410
void __cdecl BuildDirectory(char const* path)
{
    char buffer[0x104];
    strncpy(buffer, path, 0x104);
    buffer[0x103] = '\0';

    char* slash = strchr(buffer, '/');
    while (slash != nullptr)
    {
        *slash = '\\';
        slash = strchr(buffer, '/');
    }

    if (buffer[0] == '\0')
        return;

    char* cursor = buffer;
    for (;;)
    {
        char* const separator = strchr(cursor, '\\');
        if (separator != nullptr)
            *separator = '\0';
        if (buffer[0] != '\0' && _access(buffer, 0) != 0)
            _mkdir(buffer);
        if (separator == nullptr)
            return;
        cursor = separator + 1;
        *separator = '\\';
        if (*cursor == '\0')
            return;
    }
}

// Formats and sends the text nowhere. Port-only: the original formats with an unbounded
// vsprintf into its 0x100-byte buffer, so a text of 0x100 chars or more overruns the stack;
// here the copy is bounded to the buffer (the text is discarded either way).
// Retail: 0x06302dc0
void __cdecl DebugPrint(char const* format, ...)
{
    if (format == nullptr)
        return;

    char buffer[0x100];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
}

// ============================================================================
// CmnMisc.cpp file-system paths, the single-player / MP-server flags,
// CleanUpDatabases and DllMain.
// ============================================================================

// Helpers local to this file.
namespace
{
    const char g_CmnMiscSource[] = "E:\\FL\\Scratch\\Source\\Common\\CmnMisc.cpp";
    const unsigned long PATH_CHARS = 0x104;

    // The static buffer GetFullFilename returns.
    char g_FullFilename[PATH_CHARS];

    bool g_IsMPServer = false;

    void CallIfsGetRootPath(IFileSystem* filesys, char* out, unsigned long maxChars)
    {
        filesys->GetFileSysPath(out, maxChars);
    }

    bool AppendAndEnsureDir(char* dest, char const* subdir)
    {
        char folder[PATH_CHARS];
        strncpy(folder, dest, PATH_CHARS);
        folder[PATH_CHARS - 1] = '\0';
        _makepath(dest, nullptr, folder, subdir, nullptr);
        if (_access(dest, 0) == 0)
            return true;
        if (_mkdir(dest) == 0)
            return true;
        *dest = '\0';
        return false;
    }

    // Failure empties dest.
    bool FillSpecialFolder(char* const dest, int csIdl)
    {
        if (SHGetFolderPathA(nullptr, csIdl, nullptr, 0, dest) != 0)
        {
            *dest = '\0';
            return false;
        }
        return true;
    }
} // namespace

// True = single player.
bool g_SinglePlayer = true;

// Retail: 0x06303220
bool __cdecl SinglePlayer()
{
    return g_SinglePlayer;
}

// Retail: 0x06303210
void __cdecl SetMultiPlayer(bool multiPlayer)
{
    g_SinglePlayer = !multiPlayer;
}

bool __cdecl IsMPServer()
{
    return g_IsMPServer;
}

void __cdecl SetIsMPServer(bool isMPServer)
{
    g_IsMPServer = isMPServer;
    if (isMPServer) {
        g_SinglePlayer = false;
    }
}

// Frees the dynamic vibe map only, not ArchDB, Groups or the class lists.
// Retail: 0x06304870
void __cdecl CleanUpDatabases()
{
    Reputation::Vibe::FreeDynamic();
}

// An absolute path ('\\' first, or ':' second) is copied as is; otherwise it is joined to the
// file system's root (filesys, else DALib::g_DataFileSystem).
// Retail: 0x06302df0
void __cdecl GetFileSysPath(char* dest, char const* relOrAbs, IFileSystem* filesys)
{
    if (relOrAbs == nullptr)
    {
        *dest = '\0';
        return;
    }

    const bool absSlash = relOrAbs[0] == '\\';
    const bool absDrive = relOrAbs[0] != '\0' && relOrAbs[1] == ':';
    if (absSlash || absDrive)
    {
        char const* source = relOrAbs;
        char* out = dest;
        char copied;
        do
        {
            copied = *source;
            *out = copied;
            ++source;
            ++out;
        } while (copied != '\0');
        return;
    }

    IFileSystem* resolved = filesys;
    if (resolved == nullptr)
        resolved = DALib::g_DataFileSystem;
    if (resolved == nullptr)
    {
        *dest = '\0';
        return;
    }

    char rootDir[PATH_CHARS];
    CallIfsGetRootPath(resolved, rootDir, PATH_CHARS);
    _makepath(dest, nullptr, rootDir, relOrAbs, nullptr);
}

// No absolute-path short-circuit and no null check of DALib::g_DataFileSystem.
// Retail: 0x06302ea0
char const* __cdecl GetFullFilename(char const* relOrAbs)
{
    IFileSystem* filesys = DALib::g_DataFileSystem;
    char rootDir[PATH_CHARS];
    char joined[PATH_CHARS];
    CallIfsGetRootPath(filesys, rootDir, PATH_CHARS);
    _makepath(joined, nullptr, rootDir, relOrAbs, nullptr);
    _fullpath(g_FullFilename, joined, PATH_CHARS);
    return g_FullFilename;
}

// Retail: 0x06302f10
bool __cdecl GetUserLocalDataPath(char* const dest)
{
    if (!FillSpecialFolder(dest, CSIDL_FLAG_CREATE | CSIDL_LOCAL_APPDATA))
        return false;
    return AppendAndEnsureDir(dest, "Freelancer");
}

// Retail: 0x06302fa0
bool __cdecl GetUserDataPath(char* const dest)
{
    if (!FillSpecialFolder(dest, CSIDL_FLAG_CREATE | CSIDL_PERSONAL))
        return false;
    if (!AppendAndEnsureDir(dest, "My Games"))
        return false;
    return AppendAndEnsureDir(dest, "Freelancer");
}

// Retail: 0x063030b0
bool __cdecl GetScreenShotPath(char* const dest)
{
    if (!FillSpecialFolder(dest, CSIDL_FLAG_CREATE | CSIDL_MYPICTURES))
        return false;
    return AppendAndEnsureDir(dest, "FreelancerShots");
}

// No null checks of out or DALib::g_DataFileSystem, and no retry: a "FileSystem" path that is a
// UTF file is resolved by the DOS file system itself (ReadFile re-enters ICOManager with the DOS
// object as parent), not here.
// Retail: 0x06303140
void __cdecl DAEngineCreateFilesystem(char const* path, IFileSystem** out,
                                        char const* implementation)
{
    *out = nullptr;
    if (path == nullptr || path[0] == '\0')
    {
        *out = nullptr;
        return;
    }

    IFileSystem* filesys = DALib::g_DataFileSystem;
    FileSystemDesc desc;
    desc.Init(path, "FileSystem");
    desc.Implementation = implementation;

    filesys->CreateInstance(&desc, reinterpret_cast<void**>(out));

    if (*out == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not load file %s\n", g_CmnMiscSource, 0xd8,
              path);
    }
}

// No null check of filesys itself.
// Retail: 0x0627ba10
void __cdecl DAEngineReleaseFilesystem(IFileSystem** filesys)
{
    IFileSystem* instance = *filesys;
    if (instance == nullptr)
        return;

    instance->Release();
    *filesys = nullptr;
}

// The user DllMain, called from the CRT's _DllMainCRTStartup.
// Retail: 0x06304880
BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID /*lpvReserved*/)
{
    if (fdwReason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(hinstDLL);
    }
    return TRUE;
}


// dist (the centre distance) is the first argument. Values the original keeps on the
// x87 stack are double here; the result is narrowed by the float return type.
// Retail: 0x06304320
float __cdecl GetSphereIntersectVol(float dist, float radiusA, float radiusB)
{
    // Equal and unordered radii take radiusB for both.
    const double smallValue = (radiusA < radiusB) ? radiusA : radiusB;
    const double large = (radiusA > radiusB) ? radiusA : radiusB;

    // The small sphere lies inside the large one: its volume (4/3 pi).
    if (large - smallValue > dist)
        return (float)(smallValue * (smallValue * smallValue) * 4.1887903f);

    // Apart (strictly).
    if ((large + smallValue) < dist)
        return 0.0f;

    // The lens; constants 2/3 pi, 1/3 and pi.
    const double d = dist;
    const double smallSq = smallValue * smallValue;
    const double largeSq = large * large;
    const double h1 = ((d * d + smallSq) - largeSq) / (d + d);
    const double h2 = d - h1;
    const double caps = (largeSq * large + smallSq * smallValue) * 2.0943952f;
    const double lens = (((h2 * large * large + h1 * smallValue * smallValue) - h1 * h1 * h1 * 0.33333334f) -
                         h2 * h2 * h2 * 0.33333334f) * 3.1415927f;
    return (float)(caps - lens);
}

// x87 intermediates are carried in double; every float store of the original is a float here.
//   out1 / out2: the sphere centre on screen; out3: its projected radius; out4: its depth.
//   Returns 1 when the projected disc reaches into the viewport, 0 otherwise.
// Retail: 0x063044d0
long __cdecl GetProjectedBoundingSphere(ICamera* camera, Vector const& center, float radius, float& out1, float& out2, float& out3, float& out4)
{
    // The centre in view space.
    Transform const cameraXform = camera->GetTransform();
    Vector view;
    Acquire3DMathEngine()->InverseTransform(view, cameraXform, center);

    // Behind the near plane (or unordered) -> 0.
    if (!(-(double)(camera->GetZNear()) >= (double)(view.z)))
        return 0;
    out4 = -view.z;

    // The viewport centre; invZ = -1.0 / z.
    int const* const viewport = camera->GetViewport();
    float const centerX = (float)(
        (double)(viewport[2] - viewport[0]) * (double)(0.5f) +
        (double)(viewport[0]));
    float const centerY = (float)(
        (double)(viewport[3] - viewport[1]) * (double)(0.5f) +
        (double)(viewport[1]));
    float const invZ = (float)(-1.0 / (double)(view.z));
    float const xOverZ = (float)((double)(view.x) * (double)(invZ));

    float const xScale = (float)(camera->GetXScaleOverNear());
    out1 = (float)((double)(camera->GetZNear()) * (double)(xScale) *
                                  (double)(xOverZ) +
                              (double)(centerX));

    // y * invZ stays unrounded; the unrounded screenY also feeds deltaY below.
    float const yScale = (float)(camera->GetYScaleOverNear());
    double const screenY = (double)(camera->GetZNear()) * (double)(yScale) *
                               ((double)(view.y) * (double)(invZ)) +
                           (double)(centerY);
    out2 = (float)(screenY);

    double const x = (double)(view.x);
    double const y = (double)(view.y);
    double const z = (double)(view.z);
    float const dist = (float)(std::sqrt((x * x + z * z) + y * y));
    // A radius beyond the distance is cut to it (unordered keeps it).
    if (radius > dist)
        radius = dist;

    // deltaX uses the stored out1, deltaY the unrounded screenY.
    float const deltaX = (float)(
        std::fabs((double)(out1) - (double)(centerX)));
    float const deltaY = (float)(std::fabs(screenY - (double)(centerY)));

    // x87 arctangent and tangent, as in the original, with the CRT asin.
    float const absXOverZ = (float)(std::fabs((double)(xOverZ)));
    double const angle = X87Atan((double)(absXOverZ));
    double const halfAngle =
        std::asin((double)(radius) / (double)(dist));
    float const delta =
        (float)((double)(absXOverZ) - X87Tan(angle - halfAngle));

    // The projected radius is stored and also kept unrounded for the tests below.
    float const scaledDelta = (float)(camera->GetXScaleOverNear() * (double)(delta));
    double const screenRadius = (double)(camera->GetZNear()) * (double)(scaledDelta);
    out3 = (float)(screenRadius);

    // Arithmetic shifts; both tests are strict, unordered fails.
    int const halfWidth = (viewport[2] - viewport[0] + 1) >> 1;
    if (!((double)(halfWidth) + screenRadius > (double)(deltaX)))
        return 0;
    int const halfHeight = (viewport[3] - viewport[1] + 1) >> 1;
    if (!((double)(deltaY) < (double)(halfHeight) + screenRadius))
        return 0;
    return 1;
}

// GetProjectedBoundingSphere, then centre +/- extent into edges.
// Retail: 0x063046d0
long __cdecl GetProjectedBoundingBox(ICamera* camera, Vector const& center, float radius, ViewRect* rect, float& outZ)
{
    float screenX, screenY, halfExtent;
    if (!GetProjectedBoundingSphere(camera, center, radius, screenX, screenY, halfExtent, outZ))
    {
        return 0;
    }
    // ftol of the unrounded sums.
    rect->Left   = (long)((double)screenX - (double)halfExtent);
    rect->Top    = (long)((double)screenY - (double)halfExtent);
    rect->Right  = (long)((double)screenX + (double)halfExtent);
    rect->Bottom = (long)((double)screenY + (double)halfExtent);
    return 1;
}

// Helpers local to this file.
namespace
{
    // Only an ordered-equal zero length is skipped (NaN normalises).
    void NormalizeExplosionVector(Vector& v)
    {
        double const x = v.x;
        double const y = v.y;
        double const z = v.z;
        double const len = sqrt((x * x + y * y) + z * z);
        if (len == 0.0)
            return;

        double const inv = 1.0 / len;
        v.x = (float)(inv * v.x);
        v.y = (float)(inv * v.y);
        v.z = (float)(inv * v.z);
    }
} // namespace

// GetInstanceRelative returns the joint block, whose Type the first branch tests and whose two
// vectors it rotates. Neither engine pointer is tested.
// Retail: 0x062aa680
void __cdecl ComputeExplosiveImpulses(long engineHandle, Vector& outLinear, Vector& outAngular1, Vector& outAngular2)
{
    const InstanceIndex instance = engineHandle;
    const InstanceIndex parent = DALib::g_Engine->GetInstanceParent(instance);
    EngineJointBlock const* const relative = DALib::g_Engine->GetInstanceRelative(instance);
    int const type = (int)relative->Type;
    // The parent and the child position, the two vectors that follow the type.
    Vector const* const items = &relative->ParentPos;

    // Signed; 1..4 takes the first branch.
    if (type > 0 && type <= 4)
    {
        // items[1] by the instance's orientation, plus its position.
        Matrix const* const orient = DALib::g_Engine->GetInstanceOrientation(instance);
        Vector local;
        Acquire3DMathEngine()->TransformMatrix(local, *orient, items[1]);
        outAngular2.x = local.x;
        outAngular2.y = local.y;
        outAngular2.z = local.z;
        const Vector* pos = DALib::g_Engine->GetInstancePosition(instance);
        outAngular2.x = pos->x + outAngular2.x;
        outAngular2.y = pos->y + outAngular2.y;
        outAngular2.z = pos->z + outAngular2.z;

        // items[0] by the parent's orientation.
        Matrix const* const parentOrient = DALib::g_Engine->GetInstanceOrientation(parent);
        Acquire3DMathEngine()->TransformMatrix(local, *parentOrient, items[0]);
        outAngular1.x = local.x;
        outAngular1.y = local.y;
        outAngular1.z = local.z;
        NormalizeExplosionVector(outAngular1);

        pos = DALib::g_Engine->GetInstancePosition(instance);
        outLinear.x = outAngular2.x - pos->x;
        outLinear.y = outAngular2.y - pos->y;
        outLinear.z = outAngular2.z - pos->z;
        NormalizeExplosionVector(outLinear);
        return;
    }

    const Vector* const pos = DALib::g_Engine->GetInstancePosition(instance);
    outAngular2.x = pos->x;
    outAngular2.y = pos->y;
    outAngular2.z = pos->z;

    // items[1] by the parent's orientation.
    Matrix const* const parentOrient = DALib::g_Engine->GetInstanceOrientation(parent);
    Vector local;
    Acquire3DMathEngine()->TransformMatrix(local, *parentOrient, items[1]);
    outAngular1.x = local.x;
    outAngular1.y = local.y;
    outAngular1.z = local.z;
    NormalizeExplosionVector(outAngular1);

    outLinear.x = -outAngular1.x;
    outLinear.y = -outAngular1.y;
    outLinear.z = -outAngular1.z;
}
