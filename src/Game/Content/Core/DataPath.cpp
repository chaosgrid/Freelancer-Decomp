// The DATA path helper (OpenContentDataINI) used by the mission controller constructors and by
// the ini loaders of several Content subsystems, and the PlaceFacingAnchor placement helper.
//
// Retail: Content.dll, TU39 (06f24080-06f24670).

#include "ContentInternal.h"
#include "StaticIDs.h" // TU39 static IDs 06f24080..06f24260
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "ReadFile/ReadFile.h"

#include <cmath>
#include <stdlib.h>

// FUN_06f24280 (06f24280-06f242de), cdecl.
bool __cdecl OpenContentDataINI(char const* relativePath, INIReader* reader)
{
    char dataDir[0x104];
    char fullPath[0x104];
    IFileSystem* dataFileSystem = pub::GetDataPath();
    dataFileSystem->GetFileSysPath(dataDir, 0x104);
    _makepath(fullPath, nullptr, dataDir, relativePath, nullptr);
    return reader->Open(fullPath, false);
}

// Helpers local to this file.
namespace
{
} // namespace

// FUN_06f243d0 (06f243d0-06f24601), cdecl. x87 arithmetic is kept in double (the process's
// 53-bit precision control); every retail float store is a float store here.
void __cdecl PlaceFacingAnchor(Transform const* anchor, float const* heading, float const* range,
                               Transform* out)
{
    Vector offset;
    offset = {static_cast<float>(std::cos((double)(*heading)) * *range), 0.0f,
              (float)(-(std::sin((double)(*heading)) * *range))};

    // 3DMathEngine slot +0x28.
    Vector position;
    ContentMathEngine()->TransformXform(position, *anchor, offset);
    out->translation = position;

    // Forward = normalize(Out position - Anchor position); 1.0f = DAT_06fb5810. The sum order
    // under the sqrt is retail's.
    float forwardX = (float)((double)out->translation.x - anchor->translation.x);
    float forwardY = (float)((double)out->translation.y - anchor->translation.y);
    float forwardZ = (float)((double)out->translation.z - anchor->translation.z);
    double inverse = 1.0 / std::sqrt(((double)forwardY * forwardY +
                                      (double)forwardZ * forwardZ) +
                                     (double)forwardX * forwardX);
    forwardX = (float)(forwardX * inverse);
    forwardY = (float)(forwardY * inverse);
    forwardZ = (float)(forwardZ * inverse);

    // Right = (z - y * 0, x * 0 - z * 0, y * 0 - x) with the 0.0f (DAT_06fb444c) products
    // kept, as retail computes them.
    double const zero = 0.0f;
    double const yZero = forwardY * zero;
    float rightX = (float)(forwardZ - yZero);
    float rightY = (float)(forwardX * zero - forwardZ * zero);
    float rightZ = (float)(yZero - forwardX);

    // Note the different sum order from Forward's.
    inverse = 1.0 / std::sqrt(((double)rightZ * rightZ +
                               (double)rightY * rightY) +
                              (double)rightX * rightX);
    rightX = (float)(rightX * inverse);
    rightY = (float)(rightY * inverse);
    rightZ = (float)(rightZ * inverse);

    // Up = -(Forward x Right) componentwise as retail forms it.
    float const upX = (float)(-((double)forwardZ * rightY -
                                           (double)forwardY * rightZ));
    float const upY = (float)(-((double)rightZ * forwardX -
                                           (double)forwardZ * rightX));
    float const upZ = (float)(-((double)forwardY * rightX -
                                           (double)rightY * forwardX));

    // The columns Right, Up, Forward.
    out->rotation.e[0][0] = rightX;
    out->rotation.e[0][1] = upX;
    out->rotation.e[0][2] = forwardX;
    out->rotation.e[1][0] = rightY;
    out->rotation.e[1][1] = upY;
    out->rotation.e[1][2] = forwardY;
    out->rotation.e[2][0] = rightZ;
    out->rotation.e[2][1] = upZ;
    out->rotation.e[2][2] = forwardZ;
}
