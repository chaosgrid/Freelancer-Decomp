// Utilities shared across Common.dll: string helpers, the random vector generators, file
// system paths, the client and server run-permission events, DllMain and screen projection of
// bounding spheres.
//
// Also the module's shared constants and ids such as SUBOBJ_ID_NONE and DEATH_COMM_FUSE. The
// declarations are in common_misc.h.
//
// Retail: Common.dll, Common\CmnMisc.cpp.

#include "Common/CmnMisc.h"
#include "X86Math/X86Math.h" // CI3DMathEngine
#include "Common/Reputation.h" // Reputation::Vibe::FreeDynamic (CleanUpDatabases)
#include "ReadFile/ReadFile.h"      // IFileSystem, FileSystemDesc (DAEngine_create_filesystem)
#include "DALib/DALib.h"         // DALib::g_Data for filesystem ops
#include "DACOM/DACOM.h"         // FDUMP
#include "Math/X87Trig.h"      // retail's inline FSIN / FCOS / FPTAN / FPATAN (random_*, get_projected_bounding_sphere)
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
#include <shlobj.h>          // SHGetFolderPathA (GetUserLocalDataPath / GetUserDataPath / GetScreenShotPath)
#include "Common/Csys.h"
#include "Common/Universe.h"
#include "Common/FLIDMaker.h"       // ID_String -- the four globals below are really ID_String
#include "Common/Net.h"      // StateMachineMessage::GenerateUniqueMessageType (SMM_* ids)
#include "Common/Text.h"     // ViewRect (Left/Top/Right/Bottom) for get_projected_bounding_box
#include "Common/Constants.h"  // the tuning globals defined here

// ============================================================================
// Math utilities
// ============================================================================

// .text:06303840. strtok only cuts the first token in place; every compare then uses String
// itself (DACOM.DLL stricmp). DefaultName is never read.
COMMON_API unsigned long __cdecl SelectOptionFromString(char* string, OptionSpec const* const options, int count, char const* defaultName)
{
    char* token = strtok(string, ",;/ ");
    if (token != nullptr && count > 0)
    {
        for (int i = 0; i < count; ++i)
        {
            if (CallDacomStricmp(string, options[i].name) == 0)
            {
                return options[i].value;
            }
        }
    }
    return 0xffffffff;
}

// ============================================================================
// CRT-heap string helpers (malloc_strcpy family; StringAlloc is the StringCache in common_stringcache.cpp)
// ============================================================================

// CRT-heap string helpers. Unlike StringAlloc (StringCache pool, never freed) these strings
// are owned by the caller and released with malloc_strfree / malloc_wstrfree.

char const* __cdecl MallocStrcpy(char** dest, char const* src)
{
    // FUN_06334400. The old *Dest is not freed; Dest is dereferenced unchecked.
    if (src != nullptr)
    {
        *dest = _strdup(src);
        return *dest;
    }
    *dest = nullptr;
    return *dest;
}

void __cdecl MallocStrfree(char** str)
{
    // FUN_06334430 (also exported as malloc_wstrfree, one body). Str is dereferenced unchecked.
    if (*str != nullptr)
    {
        free(*str);
        *str = nullptr;
    }
}

wchar_t const* __cdecl MallocWstrcpy(wchar_t** dest, wchar_t const* src)
{
    // FUN_06334450
    if (src != nullptr)
    {
        *dest = _wcsdup(src);
        return *dest;
    }
    *dest = nullptr;
    return *dest;
}

void __cdecl MallocWstrfree(wchar_t** str)
{
    // FUN_06334430, the same body as malloc_strfree.
    if (*str != nullptr)
    {
        free(*str);
        *str = nullptr;
    }
}

// ============================================================================
// Client/server run-permission handshake
// ============================================================================

namespace
{
    // Both events come from CRT static initialisers, client first (LAB_0631d970 / LAB_0631d990):
    // manual reset, initially signalled. Nothing closes them.
    HANDLE g_RunPermissionClientEvent =                       // DAT_06401810
        CreateEventA(nullptr, TRUE, TRUE, "MicrosoftFreelancerClientCanRunEvent");
    HANDLE g_RunPermissionServerEvent =                       // DAT_0640180c
        CreateEventA(nullptr, TRUE, TRUE, "MicrosoftFreelancerServerCanRunEvent");

    unsigned long const CLIENT_RUN_TIMEOUT_MS = 0x1388;   // 5000
    unsigned long const SERVER_RUN_TIMEOUT_MS = 0x1f4;    // 500
}

void __cdecl WaitForClientRunPermission()
{
    // FUN_0631d9b0
    ResetEvent(g_RunPermissionServerEvent);
    if (WaitForSingleObject(g_RunPermissionClientEvent, CLIENT_RUN_TIMEOUT_MS) == WAIT_TIMEOUT)
        SetEvent(g_RunPermissionClientEvent);
}

void __cdecl WaitForServerRunPermission()
{
    // FUN_0631d9f0: the mirror image, with the shorter budget.
    ResetEvent(g_RunPermissionClientEvent);
    if (WaitForSingleObject(g_RunPermissionServerEvent, SERVER_RUN_TIMEOUT_MS) == WAIT_TIMEOUT)
        SetEvent(g_RunPermissionServerEvent);
}

void __cdecl GiveClientRunPermission()
{
    // FUN_0631da30
    SetEvent(g_RunPermissionClientEvent);
}

void __cdecl GiveServerRunPermission()
{
    // FUN_0631da40
    SetEvent(g_RunPermissionServerEvent);
}

unsigned long __cdecl SafeWaitForSingleObject(HANDLE handle, unsigned long timeout)
{
    // FUN_062fd4c0. Wait on one object but keep the message queue moving. WM_QUIT stops the
    // wait and reports a timeout; retail removes it from the queue and does not re-post it.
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

namespace
{
    // Retail inlines this test three times inside ParseGUID, on the raw signed char.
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
}

namespace
{
    // DAT_063fcc78 -- one shared static that every filetime_to_wstring call overwrites.
    wchar_t g_FileTimeText[0x100];
}

wchar_t const* __cdecl FiletimeToWstring(_FILETIME const& time)
{
    // FUN_06303360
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

void __cdecl HexToWide(char const* src, wchar_t* dst)
{
    // FUN_063032b0. The empty string takes the hex path too, where the first sscanf fails and
    // only the terminator is written.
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

void __cdecl WideToHex(wchar_t const* src, char* dst)
{
    // FUN_06303260. Four characters per code unit, no terminator until the end.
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

_GUID* __cdecl ParseGUID(char const* text, _GUID* out)
{
    // FUN_0631b980. Retail quirk: the brace search runs over Text, but the null-GUID shortcut
    // compares the original Text, not the position found.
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

    // Retail (0631b9e7) also strcpy's the rest of the string into a stack buffer here and never
    // reads it back; a long tail overruns the frame. The copy is omitted (safety fix, listed in
    // docs/deviations.md as "ParseGUID").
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

// FrustumCull / SphereCull and their helpers live in common_zone.cpp (Systems.cpp in retail).

// ============================================================================
// Global constants (initialized from retail .data values)
// ============================================================================

float g_ChatterMaxDist = 2000.0f;          // DAT_063ed1a4
float g_ChatterMaxDistAtten = -20.0f;     // DAT_063ed1ac
float g_ChatterStartAtten = -5.0f;         // DAT_063ed1a8
float g_CollisionDamageFactor = 0.25f;     // DAT_063ed184
int g_CommConflictPriorityCutoff = -2;    // DAT_063ed1b0 (retail default; ini can override)
float g_CommPlayerFarDist = 2000.0f;      // DAT_063ed19c
float g_CommPlayerFarDistAtten = -15.0f; // DAT_063ed1a0
double g_DaysPerSecond = 1.0 / 60.0;         // DAT_063edb78 (1/60: the game's "day" is 60 real seconds)
float g_FireFailedDelay = 1.0f;            // DAT_063ed1c8
float g_JettisonedCargoVelocity = 10.0f;   // DAT_063ed194
float g_LootOwnerSafeTime = 1.0f;         // DAT_063ed188
float g_LootUnseenLifeTime = 60.0f;       // DAT_063ed18c
float g_LootUnseenRadius = 2500.0f;        // DAT_063ed190
int g_MaxPlayerAmmo = 50;                  // DAT_063ed1d4
float g_MusicCrossFadeDelay = 30.0f;      // DAT_063ed198
float g_MuzzleConeAngle = 90.0f;           // DAT_063ed1c4
float g_PlayerAttachedEquipHitPtsScale = 1.0f; // DAT_063ed1d0
float g_PlayerCollisionGroupHitPtsScale = 1.0f; // DAT_063ed1cc
float g_WallaMaxDist = 2500.0f;            // DAT_063ed1b4
float g_WallaMaxDistAtten = -26.0f;       // DAT_063ed1b8
int g_WallaPriorityCutoff = -4;            // DAT_063ed1c0
float g_WallaStartAtten = -8.0f;           // DAT_063ed1bc

bool g_PlayerTrailAvailable = false;         // DAT_063fce0d

// These four are ?<name>@@3UID_String@@A in retail, so they must be the real ID_String.
// Retail sets each from its own static-initializer thunk (LAB_06304930 / 06304950 / 06304970,
// LAB_0632e6d0 for SpaceflightLocationID). CreateID only touches CFLIDMaker's lazily built
// singleton, so this is safe regardless of TU init order. ReadConstants can override the first
// three from the ini, as in retail.
IDString g_DeathCommFuse = { CreateID("death_comm") };       // DAT_0644ce10
IDString g_FireFailedSound = { CreateID("fire_dry") };       // DAT_0644ce14
IDString g_SndCargoJettisoned = { CreateID("cargo_jettison") }; // DAT_0644ce18
IDString g_SpaceflightLocationID = { CreateID("Spaceflight") };   // DAT_063f270c

unsigned short const SUBOBJ_ID_NONE = 0;         // .rdata:063a4aa4 (?SUBOBJ_ID_NONE@@3GB)
unsigned short const SUBOBJ_ID_ROOT = 1;         // .rdata:063a4aa6 (?SUBOBJ_ID_ROOT@@3GB)
unsigned short const SUBOBJ_ID_POWER = 2;        // .rdata:063a4aa8 (?SUBOBJ_ID_POWER@@3GB)

// SMM_CHANGE_STATE (.data 0x0640a768, ordinal 1948) and SMM_TIMEOUT (.data 0x0640a764, ordinal
// 1949) are message-type ids, not literals: each has its own CRT static initialiser
// (LAB_063331a0 / LAB_063331c0), an inlined StateMachineMessage::GenerateUniqueMessageType()
// (0x06332f70). Nothing else draws an id first, so they are 1 and 2 and the first runtime call
// returns 3. Declaration order below is load-bearing: it reproduces the CRT table order.
unsigned const SMM_CHANGE_STATE = CStateMachineMessage::GenerateUniqueMessageType();  // == 1
unsigned const SMM_TIMEOUT = CStateMachineMessage::GenerateUniqueMessageType();       // == 2

// ============================================================================
// Utility functions
// ============================================================================

// Constants shared by the random_* family (values read from the retail .rdata).
// Values that stay on the x87 stack in retail are held as double here.
namespace
{
float const RAND_UNIT_SCALE = 3.0517578125e-05f;      // DAT_063997d0 (float, 1/32768)
double const RAND_TWO_PI = 6.2831854820251465;        // DAT_0639c9e0 (double; 2*pi rounded through float)
double const RAND_ONE_THIRD = 0.3333333333333333;     // DAT_0639e0e8 (double)
float const RAND_ZERO = 0.0f;                        // DAT_06399408 (float)
float const RAND_HALF = 0.5f;                        // DAT_0639c13c (float)
float const RAND_ONE = 1.0f;                         // DAT_0639a1d0 (float)
double const RAND_ALIGNED_DOT = 0.998;                // DAT_063a3c50 (double)

// The product stays unrounded.
double RandUnit()
{
    return (double)(rand()) * (double)(RAND_UNIT_SCALE);
}
} // namespace

Vector __cdecl RandomVector(float radius)
{
    // FUN_06303450. x and y are rounded to float, z stays exact; no rejection loop. All three
    // draws equal to 0x3fff divide by zero, as in retail.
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

Vector __cdecl RandomOnUnitSphere()
{
    // FUN_0631da50. The lower clamp tests the unrounded value, the upper one the stored float.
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

Vector __cdecl RandomInsideSphere(float radius)
{
    // FUN_0631db20. acos takes the unrounded cosine; the stored float feeds y.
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

Vector __cdecl RandomInsideBox(float x, float y, float z)
{
    // FUN_0631dd30: the box is [0, extent), not centred.
    float const resultX = (float)((double)(rand()) * x * RAND_UNIT_SCALE);
    float const resultY = (float)((double)(rand()) * y * RAND_UNIT_SCALE);
    float const resultZ = (float)((double)(rand()) * z * RAND_UNIT_SCALE);

    Vector result;
    result.x = resultX;
    result.y = resultY;
    result.z = resultZ;
    return result;
}

Vector __cdecl RandomInsideCylinder(float radius, float halfHeight)
{
    // FUN_0631dbd0. The cylinder axis is y.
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

Vector __cdecl RandomInsideEllipsoid(float a, float b, float c)
{
    // FUN_0631ddb0. Three radius draws, then theta and phi.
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

Vector __cdecl RandomInsideRing(float outer, float inner, float halfHeight)
{
    // FUN_0631dc80. As random_inside_cylinder (axis y) with R in [Inner, Outer).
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

Vector __cdecl RandomSphereConstrained(Vector const& dir, float angle)
{
    // FUN_0631deb0. A random direction inside a cone of half-angle Angle around +z, rotated so
    // that +z maps onto Dir. Axis = Dir x (0,0,1) keeps retail's 0.0f products. No guard:
    // Dir == +z gives 0/0, as in retail. DAT_06401814 is the lazy math-engine pointer.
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
    // FUN_06288830: each product rounded to float.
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

Vector __cdecl RandomSphereConstrained2(Vector const& dir, float minAngle, float maxAngle)
{
    // FUN_0631e050. A random direction at an angle in [MinAngle, MaxAngle) from +z, spun about
    // z, then rotated so that +z maps onto Dir -- unless Dir is already within the 0.998 dot
    // (NaN included), when the spun vector is returned as is. Retail retakes cos of the
    // unrounded phi but sin of the float-rounded one.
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

char* __cdecl SafeStrcpy(char* dest, int size, char const* src)
{
    // FUN_063047d0. No argument checks.
    char* const result = strncpy(dest, src, (size_t)size);
    dest[size - 1] = '\0';
    return result;
}

char* __cdecl SafeStrcat(char* dest, int size, char const* src)
{
    // FUN_06304800. A full destination returns null. strncat's terminator may land on
    // Dest[Size], as in retail.
    int const length = (int)strlen(dest);
    if (!(length < size))
        return nullptr;

    char* const result = strncat(dest, src, (size_t)(size - length));
    dest[size - 1] = '\0';
    return result;
}

wchar_t* __cdecl SafeWcscpy(wchar_t* dest, int size, wchar_t const* src)
{
    // FUN_06304840. Size is a byte count. No checks.
    unsigned int const count = (unsigned int)size >> 1;
    wchar_t* const result = wcsncpy(dest, src, count);
    dest[(int)count - 1] = 0;
    return result;
}

bool __cdecl Strequal(char const* a, char const* b)
{
    // RVA 0xd4480: case-sensitive. Both null -> true, exactly one null -> false.
    if (a == nullptr || b == nullptr)
        return a == b;
    return strcmp(a, b) == 0;
}

void __cdecl BuildDirectory(char const* path)
{
    // FUN_06304410. No null check on Path. Each prefix ending at a '\\', and the whole path, is
    // created when missing; a trailing '\\' ends the walk.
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

void __cdecl DebugPrint(char const* format, ...)
{
    // FUN_06302dc0: formats and sends the text nowhere. Retail formats with an unbounded
    // vsprintf into its 0x100-byte frame buffer (06302ddc), so a text of 0x100 chars or more
    // overruns the stack; the port bounds the copy to the buffer (the text is discarded either
    // way).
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
// CleanUpDatabases and DllMain (retail 0x06302df0..0x06304880).
// ============================================================================

namespace
{
    const char g_CmnMiscSource[] = "E:\\FL\\Scratch\\Source\\Common\\CmnMisc.cpp";
    const unsigned long PATH_CHARS = 0x104;

    // DAT_063fccf8, the static buffer GetFullFilename returns.
    char g_FullFilename[PATH_CHARS];

    // DAT_063fce0c
    bool g_IsMPServer = false;

    // Desc layout is asserted once, in readfile.h (DOS/UTF prefix 0x34, MEM tail to 0x40).

    void CallIfsGetRootPath(IFileSystem* filesys, char* out, unsigned long maxChars)
    {
        filesys->GetFileSysPath(out, maxChars); // +0x84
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

    // Failure empties Dest.
    bool FillSpecialFolder(char* const dest, int csIdl)
    {
        if (SHGetFolderPathA(nullptr, csIdl, nullptr, 0, dest) != 0)
        {
            *dest = '\0';
            return false;
        }
        return true;
    }
}

// DAT_063ed17c, initialised to 1. True = single-player.
bool g_SinglePlayer = true;

bool __cdecl SinglePlayer()
{
    // RVA 0xa3220
    return g_SinglePlayer;
}

void __cdecl SetMultiPlayer(bool multiPlayer)
{
    // RVA 0xa3210
    g_SinglePlayer = !multiPlayer;
}

bool __cdecl IsMPServer()
{
    // RVA 0xa3250
    return g_IsMPServer;
}

void __cdecl SetIsMPServer(bool isMPServer)
{
    // RVA 0xa3230
    g_IsMPServer = isMPServer;
    if (isMPServer) {
        g_SinglePlayer = false;
    }
}

void __cdecl CleanUpDatabases()
{
    // RVA 0xa4870: the dynamic vibe map only -- not ArchDB / Groups / class lists.
    Reputation::Vibe::FreeDynamic();
}

void __cdecl GetFileSysPath(char* dest, char const* relOrAbs, IFileSystem* filesys)
{
    // FUN_06302df0. An absolute path ('\\' first, or ':' second) is copied as is; otherwise it
    // is joined to the file system's root (Filesys, else DALib::g_Data).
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
        resolved = DALib::g_Data;
    if (resolved == nullptr)
    {
        *dest = '\0';
        return;
    }

    char rootDir[PATH_CHARS];
    CallIfsGetRootPath(resolved, rootDir, PATH_CHARS);
    _makepath(dest, nullptr, rootDir, relOrAbs, nullptr);
}

char const* __cdecl GetFullFilename(char const* relOrAbs)
{
    // FUN_06302ea0. No absolute-path short-circuit and no null check of DALib::g_Data.
    IFileSystem* filesys = DALib::g_Data;
    char rootDir[PATH_CHARS];
    char joined[PATH_CHARS];
    CallIfsGetRootPath(filesys, rootDir, PATH_CHARS);
    _makepath(joined, nullptr, rootDir, relOrAbs, nullptr);
    _fullpath(g_FullFilename, joined, PATH_CHARS);
    return g_FullFilename;
}

bool __cdecl GetUserLocalDataPath(char* const dest)
{
    // FUN_06302f10
    if (!FillSpecialFolder(dest, CSIDL_FLAG_CREATE | CSIDL_LOCAL_APPDATA))
        return false;
    return AppendAndEnsureDir(dest, "Freelancer");
}

bool __cdecl GetUserDataPath(char* const dest)
{
    // FUN_06302fa0
    if (!FillSpecialFolder(dest, CSIDL_FLAG_CREATE | CSIDL_PERSONAL))
        return false;
    if (!AppendAndEnsureDir(dest, "My Games"))
        return false;
    return AppendAndEnsureDir(dest, "Freelancer");
}

bool __cdecl GetScreenShotPath(char* const dest)
{
    // FUN_063030b0
    if (!FillSpecialFolder(dest, CSIDL_FLAG_CREATE | CSIDL_MYPICTURES))
        return false;
    return AppendAndEnsureDir(dest, "FreelancerShots");
}

void __cdecl DAEngineCreateFilesystem(char const* path, IFileSystem** out,
                                        char const* implementation)
{
    // FUN_06303140. No null checks of Out or DALib::g_Data, and no retry: a "FileSystem" path
    // that is a UTF file is resolved by the DOS file system itself (ReadFile re-enters
    // ICOManager with Parent = the DOS object), not here.
    *out = nullptr;
    if (path == nullptr || path[0] == '\0')
    {
        *out = nullptr;
        return;
    }

    IFileSystem* filesys = DALib::g_Data;
    FileSystemDesc desc;
    memset(&desc, 0, sizeof(desc));
    desc.m_Size = offsetof(FileSystemDesc, m_MemBuffer);
    desc.m_ComponentName = "FileSystem";
    desc.m_Implementation = implementation;
    desc.m_Path = path;
    desc.m_Access = GENERIC_READ;
    desc.m_ShareMode = FILE_SHARE_READ;
    desc.m_Creation = OPEN_EXISTING;
    desc.m_Flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
    desc.m_FindHandle = 0xFFFFFFFF;

    // +0x0C IComponentFactory::CreateInstance -- the FileSystem desc stands in for AGGDESC.
    filesys->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), reinterpret_cast<void**>(out));

    if (*out == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not load file %s\n", g_CmnMiscSource, 0xd8,
              path);
    }
}

void __cdecl DAEngineReleaseFilesystem(IFileSystem** filesys)
{
    // FUN_0627ba10 (ICF-shared with ThornScriptDestroy). No null check of Filesys itself.
    IFileSystem* instance = *filesys;
    if (instance == nullptr)
        return;

    instance->Release(); // +0x08
    *filesys = nullptr;
}

// FUN_06304880, the user DllMain (called from the CRT's _DllMainCRTStartup).

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID /*lpvReserved*/)
{
    if (fdwReason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(hinstDLL);
    }
    return TRUE;
}


// FUN_06304320. Dist (the centre distance) is the first argument. Values retail keeps on the
// x87 stack are double here; the result is narrowed by the float return type.
float __cdecl GetSphereIntersectVol(float dist, float radiusA, float radiusB)
{
    // Equal and unordered radii take RadiusB for both.
    const double smallValue = (radiusA < radiusB) ? radiusA : radiusB;
    const double large = (radiusA > radiusB) ? radiusA : radiusB;

    // The small sphere lies inside the large one: its volume (4/3 pi, DAT_063a2718).
    if (large - smallValue > dist)
        return (float)(smallValue * (smallValue * smallValue) * 4.1887903f);

    // Apart (strictly).
    if ((large + smallValue) < dist)
        return 0.0f;

    // The lens; constants DAT_063a271c (2/3 pi), DAT_0639f520 (1/3), DAT_0639d208 (pi).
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

// FUN_063044d0. x87 intermediates are carried in double; every retail float store is a float.
//   Out1 / Out2: the sphere centre on screen; Out3: its projected radius; Out4: its depth.
//   Returns 1 when the projected disc reaches into the viewport, 0 otherwise.
long __cdecl GetProjectedBoundingSphere(ICamera* camera, Vector const& center, float radius, float& out1, float& out2, float& out3, float& out4)
{
    // The centre in view space (the math engine cached in DAT_063fce08).
    Transform const* const cameraXform = reinterpret_cast<Transform const*>(camera->GetOrientation());
    Vector view;
    Acquire3DMathEngine()->InverseTransform(view, *cameraXform, center);

    // Behind the near plane (or unordered) -> 0.
    if (!(-(double)(camera->GetZNear()) >= (double)(view.z)))
        return 0;
    out4 = -view.z;

    // The viewport centre (0.5f is DAT_0639c13c); InvZ = -1.0 (DAT_063a03f0) / z.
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

    // y * InvZ stays unrounded; the unrounded ScreenY also feeds DeltaY below.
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

    // DeltaX uses the stored Out1, DeltaY the unrounded ScreenY.
    float const deltaX = (float)(
        std::fabs((double)(out1) - (double)(centerX)));
    float const deltaY = (float)(std::fabs(screenY - (double)(centerY)));

    // Retail's inline FPATAN / FPTAN with _CIasin.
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

// FUN_063046d0: get_projected_bounding_sphere, then centre +/- extent into edges.
long __cdecl GetProjectedBoundingBox(ICamera* camera, Vector const& center, float radius, ViewRect* rect, float& outZ)
{
    float screenX, screenY, halfExtent;
    if (!GetProjectedBoundingSphere(camera, center, radius, screenX, screenY, halfExtent, outZ))
    {
        return 0;
    }
    // ftol of the unrounded sums.
    rect->left   = (long)((double)screenX - (double)halfExtent);
    rect->top    = (long)((double)screenY - (double)halfExtent);
    rect->right  = (long)((double)screenX + (double)halfExtent);
    rect->bottom = (long)((double)screenY + (double)halfExtent);
    return 1;
}

// RVA 0x4a680, ?ComputeExplosiveImpulses@@YAXJAAVVector@@00@Z (Ghidra's decompile of it is
// garbled by x87 / stack-slot reuse). GetInstanceRelative returns the joint block, whose Type
// the first branch tests and whose two vectors it rotates.
// The math engine is cached in DAT_063fc2e4. Neither engine pointer is tested.
namespace
{
    // Inlined three times. Only an ordered-equal zero length is skipped (NaN normalises).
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
}

void __cdecl ComputeExplosiveImpulses(long engineHandle, Vector& outLinear, Vector& outAngular1, Vector& outAngular2)
{
    const InstanceIndex instance = engineHandle;
    const InstanceIndex parent = DALib::g_Engine->GetInstanceParent(instance);
    EngineJointBlock const* const relative = DALib::g_Engine->GetInstanceRelative(instance);
    int const type = (int)relative->type;
    // The parent and the child position, the two vectors that follow the type.
    Vector const* const items = &relative->parentPos;

    // Signed; 1..4 takes the first branch.
    if (type > 0 && type <= 4)
    {
        // Items[1] by the instance's orientation, plus its position.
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

        // Items[0] by the parent's orientation.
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

    // Items[1] by the parent's orientation.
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
