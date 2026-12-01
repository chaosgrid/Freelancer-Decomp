// The DATA path helper (OpenContentDataIni) used by the mission controller constructors and by
// the ini loaders of several Content subsystems, and the PlaceFacingAnchor placement helper.
//
// Retail: Content.dll, TU39 (06f24080-06f24670).

#include "Core/ContentInternal.h"
#include "Core/ContentStaticIds.h" // TU39 static IDs 06f24080..06f24260
#include "common_ini.h"
#include "server_pub.h"
#include "readfile.h"

#include <cmath>
#include <stdlib.h>

// FUN_06f24280 (06f24280-06f242de), cdecl.
bool __cdecl OpenContentDataIni(char const* RelativePath, INI_Reader* Reader)
{
    char DataDir[0x104];
    char FullPath[0x104];
    IFileSystem* DataFileSystem = pub::GetDataPath();
    DataFileSystem->GetFileSysPath(DataDir, 0x104);
    _makepath(FullPath, nullptr, DataDir, RelativePath, nullptr);
    return Reader->open(FullPath, false);
}

namespace
{
}

// FUN_06f243d0 (06f243d0-06f24601), cdecl. x87 arithmetic is kept in double (the process's
// 53-bit precision control); every retail float store is a float store here.
void __cdecl PlaceFacingAnchor(Transform const* Anchor, float const* Heading, float const* Range,
                               Transform* Out)
{
    Vector Offset;
    Offset = {static_cast<float>(std::cos((double)(*Heading)) * *Range), 0.0f,
              (float)(-(std::sin((double)(*Heading)) * *Range))};

    // 3DMathEngine slot +0x28.
    Vector Position;
    ContentMathEngine()->TransformXform(Position, *Anchor, Offset);
    Out->Translation = Position;

    // Forward = normalize(Out position - Anchor position); 1.0f = DAT_06fb5810. The sum order
    // under the sqrt is retail's.
    float ForwardX = (float)((double)Out->Translation.x - Anchor->Translation.x);
    float ForwardY = (float)((double)Out->Translation.y - Anchor->Translation.y);
    float ForwardZ = (float)((double)Out->Translation.z - Anchor->Translation.z);
    double Inverse = 1.0 / std::sqrt(((double)ForwardY * ForwardY +
                                      (double)ForwardZ * ForwardZ) +
                                     (double)ForwardX * ForwardX);
    ForwardX = (float)(ForwardX * Inverse);
    ForwardY = (float)(ForwardY * Inverse);
    ForwardZ = (float)(ForwardZ * Inverse);

    // Right = (z - y * 0, x * 0 - z * 0, y * 0 - x) with the 0.0f (DAT_06fb444c) products
    // kept, as retail computes them.
    double const Zero = 0.0f;
    double const YZero = ForwardY * Zero;
    float RightX = (float)(ForwardZ - YZero);
    float RightY = (float)(ForwardX * Zero - ForwardZ * Zero);
    float RightZ = (float)(YZero - ForwardX);

    // Note the different sum order from Forward's.
    Inverse = 1.0 / std::sqrt(((double)RightZ * RightZ +
                               (double)RightY * RightY) +
                              (double)RightX * RightX);
    RightX = (float)(RightX * Inverse);
    RightY = (float)(RightY * Inverse);
    RightZ = (float)(RightZ * Inverse);

    // Up = -(Forward x Right) componentwise as retail forms it.
    float const UpX = (float)(-((double)ForwardZ * RightY -
                                           (double)ForwardY * RightZ));
    float const UpY = (float)(-((double)RightZ * ForwardX -
                                           (double)ForwardZ * RightX));
    float const UpZ = (float)(-((double)ForwardY * RightX -
                                           (double)RightY * ForwardX));

    // The columns Right, Up, Forward.
    Out->Rotation.E[0][0] = RightX;
    Out->Rotation.E[0][1] = UpX;
    Out->Rotation.E[0][2] = ForwardX;
    Out->Rotation.E[1][0] = RightY;
    Out->Rotation.E[1][1] = UpY;
    Out->Rotation.E[1][2] = ForwardY;
    Out->Rotation.E[2][0] = RightZ;
    Out->Rotation.E[2][1] = UpZ;
    Out->Rotation.E[2][2] = ForwardZ;
}
