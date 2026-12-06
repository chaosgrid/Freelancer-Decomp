// The g_SphereMesh render plugin: the sphere archetype with its material hooks (CSphereHandle),
// the animated instance (CSphereAnim), CSphereMeshPlugin, which creates and draws them, and the
// g_SphereMesh factory's CreateInstance.
//
// CSphereMeshPlugin derives from CRenderPlugin (RenderPlugin.h) and keeps its own instance map.
//
// Retail: RendComp.dll, Src\RendComp\SphereMesh\SphereMeshArchetype.cpp.

#include "RendCompInternal.h"
#include "Port/BitCast.h"
#include "RenderPlugin.h"
#include "TriMeshArch.h"         // the g_TriMesh archetype (CTriMeshArch)
#include "Port/MsvcrtCompat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates
#include "Render/ICamera.h"     // ICamera (the sphere draw reads the camera)
#include "Shading/Shading.h" // IMaterialLibrary, ShadingPropertyValue (the sphere archetype)

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <list>
#include <map>
#include <new>
#include <string>
#include <vector>

// ---------------------------------------------------------------------------------------
// g_SphereMesh (retail FDUMP path Src\RendComp\g_SphereMesh\SphereMeshArchetype.cpp).
// ---------------------------------------------------------------------------------------

// Sphere archetype and material hooks.
class CSphereHandle : public IMatHookUp
{
public:
    IMaterial** GetMaterials() const { return m_Materials; }
    unsigned long GetSides() const { return m_Sides; }
    float GetRadius() const { return m_Radius; }
    float GetScale() const { return m_Scale; }

private:
    IMaterial** m_Materials;       // +0x04 operator new(Sides * 4), zeroed; filled by HookUpMaterials
    unsigned long m_Sides;          // +0x08 "Sides": the number of materials
    float m_Radius;                 // +0x0C "Radius"; -1.0f after a reset
    float m_Scale;                  // +0x10 not written by the ctor; the load seeds 1.0f and an
                                  //       g_AtmosphereMaterial's parameter 8 overwrites it
    char** m_MaterialNames;         // +0x14 operator new(Sides * 4): _strdup'd, lowercased "M%d"
                                  //       names, 0 where the name did not load
    IMaterialLibrary* m_Library;    // +0x18 the load's library argument, AddRef'd

public:
    // FUN_06c2a950, then the reset FUN_06c2a9a0.
    CSphereHandle()
        : m_Materials(nullptr)
        , m_Sides(0)
        , m_MaterialNames(nullptr)
        , m_Library(nullptr)
    {
        ResetChecked();
    }

    // FUN_06c2a970: the reset, then the library Released and cleared.
    ~CSphereHandle()
    {
        Reset();
        if (m_Library != nullptr)
        {
            m_Library->Release();
            m_Library = nullptr;
        }
    }

    // FUN_06c2a9b0.
    int Reset()
    {
        m_Radius = -1.0f;
        if (m_MaterialNames != nullptr)
        {
            for (unsigned long index = 0; index < m_Sides; ++index)
                std::free(m_MaterialNames[index]);
            delete[] m_MaterialNames;
            m_MaterialNames = nullptr;
        }
        for (unsigned long index = 0; index < m_Sides; ++index)
        {
            if (m_Materials[index] != nullptr)
            {
                m_Materials[index]->Release();
                m_Materials[index] = nullptr;
            }
        }
        delete[] m_Materials;
        m_Materials = nullptr;
        m_Sides = 0;
        return 0;
    }

    // FUN_06c2a9a0: the reset's result as 0 (>= 0) or -1.
    int ResetChecked()
    {
        return (Reset() >= 0) ? 0 : -1;
    }

    int Load(IFileSystem* file, IRenderPipeline* /*Pipeline*/, IVertexBufferManager* /*VbManager*/,
             IMaterialLibrary* inLibrary)
    {
        m_Scale = 1.0f;
        if (file->OpenNode("Sphere") == 0)
            return -1;

        FileSystemDesc desc;
        unsigned long readCount = 0;
        desc.Init("Radius", "FileSystem");
        bool read = false;
        int handle = file->OpenByDesc(&desc);
        if (handle != -1)
        {
            float value = 0.0f;
            if (file->Read((unsigned long)handle, &value, 4, &readCount, 0) != 0 &&
                readCount == 4)
            {
                read = true;
                m_Radius = value;
            }
            file->CloseFile((unsigned long)handle);
        }
        if (!read)
            FdumpAt(FDUMP_WARNING, g_FileSphereMeshArchetype, 0x5F,
                    "SphereMeshArchetype: load: no radius! invalid sphere file?");

        desc.Init("Sides", "FileSystem");
        read = false;
        handle = file->OpenByDesc(&desc);
        if (handle != -1)
        {
            unsigned long value = 0;
            if (file->Read((unsigned long)handle, &value, 4, &readCount, 0) != 0 &&
                readCount == 4)
            {
                read = true;
                m_Sides = value;
            }
            file->CloseFile((unsigned long)handle);
        }
        if (!read)
        {
            FdumpAt(FDUMP_WARNING, g_FileSphereMeshArchetype, 0x63,
                    "SphereMeshArchetype: load: no sides! invalid sphere file?");
            m_Sides = 0;
        }

        if (m_Sides != 0)
        {
            m_Materials = new IMaterial*[m_Sides]();
            m_MaterialNames = new char*[m_Sides]();

            char buffer[0x80];
            for (unsigned long index = 0; index < m_Sides; ++index)
            {
                char nodeName[0x80];
                std::sprintf(nodeName, "M%d", (int)index);
                desc.Init(nodeName, "FileSystem");
                read = false;
                handle = file->OpenByDesc(&desc);
                if (handle != -1)
                {
                    unsigned long size = file->GetSize((unsigned long)handle, 0);
                    if (size >= 0x3F)
                        size = 0x3F;
                    if (file->Read((unsigned long)handle, buffer, size, &readCount, 0) !=
                            0 &&
                        readCount == size)
                    {
                        read = true;
                        buffer[readCount] = '\0';
                    }
                    file->CloseFile((unsigned long)handle);
                }
                if (!read)
                {
                    FdumpAt(
                        FDUMP_WARNING, g_FileSphereMeshArchetype, 0x78,
                        "SphereMeshArchetype: load: material name not found! invalid sphere file?");
                    m_MaterialNames[index] = nullptr;
                }
                else
                {
                    m_MaterialNames[index] = _strdup(buffer);
                    _strlwr(m_MaterialNames[index]);
                }
            }

            if (m_Library != inLibrary)
            {
                if (m_Library != nullptr)
                {
                    m_Library->Release();
                    m_Library = nullptr;
                }
                m_Library = inLibrary;
                if (inLibrary != nullptr)
                    inLibrary->AddRef();
            }
            HookUpMaterials();

            if (m_Sides > 6)
            {
                IMaterial* candidate = m_Materials[6];
                if (candidate != nullptr)
                {
                    candidate->CopyClassName(buffer, 0x80);
                    if (std::strcmp(buffer, "AtmosphereMaterial") == 0)
                    {
                        unsigned long count = 0;
                        candidate->GetParameterCount(&count);
                        if (count > 8)
                        {
                            ShadingPropertyValue value;
                            value.m_Type = 0;
                            value.m_Payload0 = 0;
                            candidate->GetParameterValue(8, &value);
                            BitCopy(m_Scale, value.m_Payload0); // a pointer for types 5-7
                            if (value.m_Type == MATERIAL_PARAM_STRING || value.m_Type == MATERIAL_PARAM_TEXTURE_NAME)
                            {
                                if (value.m_Payload0 != 0)
                                    HeapFree(GetProcessHeap(), 0,
                                             (void*)value.m_Payload0);
                            }
                            else if (value.m_Type == MATERIAL_PARAM_COMPONENT)
                            {
                                IDAComponent* component =
                                    reinterpret_cast<IDAComponent*>(value.m_Payload0);
                                value.m_Payload0 = 0;
                                if (component != nullptr)
                                    component->Release();
                            }
                        }
                    }
                }
            }
        }
        file->OpenNode(".."); // DAT_06c37250
        return 0;
    }

    // FUN_06c2b020: no AddRef; *Out is left untouched on a miss.
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override
    {
        if (Iids::Equal(iid, Iids::g_MatHookUp))
        {
            *out = static_cast<IMatHookUp*>(this);
            return GR_OK;
        }
        return (Genresult)-1;
    }

    // FUN_06c2b100: returns 1.
    unsigned long DACOM_API AddRef() override
    {
        return 1;
    }

    unsigned long DACOM_API Release() override
    {
        return 1;
    }

    int DACOM_API HookUpMaterials() override
    {
        if (m_Library == nullptr)
            return -1;
        unsigned char failed = 0;
        for (unsigned long index = 0; index < m_Sides; ++index)
        {
            IMaterial* previous = m_Materials[index];
            NameKey query;
            query.name = m_MaterialNames[index];
            query.crc = DACOM_CRC::GetCRC32(query.name);
            if (m_Library->FindMaterialByCRC(&query, &m_Materials[index]) != 0)
            {
                m_Materials[index] = nullptr;
                failed = 1;
            }
            if (previous != nullptr)
                previous->Release();
        }
        if (failed != 0)
            return -1;
        return 0;
    }
};

// Helpers local to this file.
namespace
{
    // DAT_06c37ccc: a byte the sphere draw reads to skip the atmosphere pass. Nothing in
    // rendcomp.dll writes it (one XREF, the read) and it is not exported, so it stays 0.
    unsigned char g_SphereNoAtmosphere = 0;

    void SphereFaceRotation(Transform& out, int face, float halfPi)
    {
        double cosValue = 1.0;
        double sinValue = 0.0;
        bool aboutX = false;
        switch (face)
        {
        case 1:
            cosValue = std::cos((double)halfPi);
            sinValue = std::sin((double)halfPi);
            break;
        case 2:
            cosValue = std::cos(3.141592653589793);
            sinValue = std::sin((double)((float)3.141592653589793));
            break;
        case 3:
            cosValue = std::cos((double)-halfPi);
            sinValue = std::sin((double)-halfPi);
            break;
        case 4:
            cosValue = std::cos((double)-halfPi);
            sinValue = std::sin((double)-halfPi);
            aboutX = true;
            break;
        case 5:
            cosValue = std::cos((double)halfPi);
            sinValue = std::sin((double)halfPi);
            aboutX = true;
            break;
        default:
            TransformSetIdentity(out);
            return;
        }
        const float c = (float)cosValue;
        const float s = (float)sinValue;
        if (!aboutX)
        {
            // [c 0 s; 0 1 0; -s 0 c], translation untouched (it stays 0).
            out.rotation.e[0][0] = c;
            out.rotation.e[0][1] = 0.0f;
            out.rotation.e[0][2] = s;
            out.rotation.e[1][0] = 0.0f;
            out.rotation.e[1][1] = 1.0f;
            out.rotation.e[1][2] = 0.0f;
            out.rotation.e[2][0] = -s;
            out.rotation.e[2][1] = 0.0f;
            out.rotation.e[2][2] = c;
            return;
        }
        // [1 0 0; 0 c -s; 0 s c], translation zeroed.
        out.translation = {0.0f, 0.0f, 0.0f};
        out.rotation.e[0][0] = 1.0f;
        out.rotation.e[0][1] = 0.0f;
        out.rotation.e[0][2] = 0.0f;
        out.rotation.e[1][0] = 0.0f;
        out.rotation.e[1][1] = c;
        out.rotation.e[1][2] = -s;
        out.rotation.e[2][0] = 0.0f;
        out.rotation.e[2][1] = s;
        out.rotation.e[2][2] = c;
    }
} // namespace

// A material slot; the first slot also owns the shared sphere geometry.
struct SphereMaterialSlot
{
    IMaterial* m_Material;        // +0x00
    unsigned long m_BaseVertex;   // +0x04 FUN_06c2c690 argument 4; IMaterial::Submit Start
    unsigned long m_VertexCount;  // +0x08 vertices written by FUN_06c2c690; Submit Count
    unsigned short* m_Indices;    // +0x0C realloc'd by FUN_06c2c690, freed by FUN_06c2c660;
                                //       the submit context's CPU indices (+0x10)
    unsigned long m_IndexCount;   // +0x10 indices written by FUN_06c2c690; Submit IndexSpan

    SphereMaterialSlot()
        : m_Material(nullptr)
        , m_BaseVertex(0)
        , m_VertexCount(0)
        , m_Indices(nullptr)
        , m_IndexCount(0)
    {
    }

    // FUN_06c2c660.
    void ReleaseContents()
    {
        if (m_Material != nullptr)
        {
            m_Material->Release();
            m_Material = nullptr;
        }
        std::free(m_Indices);
        m_Indices = nullptr;
    }

    // One index store of FUN_06c2c690: the value (ftol of a float index) as a word at
    // Indices[IndexCount], then IndexCount + 1.
    void PushIndex(int value)
    {
        m_Indices[m_IndexCount] = (unsigned short)value;
        m_IndexCount += 1;
    }

    // One vertex store of FUN_06c2c690 at BaseVertex + VertexCount: position = normal * Radius
    // (each product rounded to float), the unit normal, texcoord (S, T) rounded to float.
    // Streams: Desc+4 position (12 bytes), Desc+0x18 normal (12), Desc+0x40 texcoord 0 (8).
    void WriteVertex(RpVertexSrcDesc* desc, float nx, float ny, float nz, float radius, double s,
                     double t)
    {
        const unsigned long vertex = m_VertexCount + m_BaseVertex;
        float* position = (float*)(
            (unsigned char*)(desc->position.base) + vertex * 0xC);
        position[0] = nx * radius;
        position[1] = ny * radius;
        position[2] = nz * radius;
        float* normal =
            (float*)((unsigned char*)(desc->normal.base) + vertex * 0xC);
        normal[0] = nx;
        normal[1] = ny;
        normal[2] = nz;
        float* tex = (float*)((unsigned char*)(desc->tex[0].base));
        tex[vertex * 2] = (float)s;
        tex[vertex * 2 + 1] = (float)t;
    }

    void Tessellate(float radius, int face, int level, unsigned long inBaseVertex,
                    unsigned long /*Count*/, RpVertexSrcDesc* desc)
    {
        const float k = (float)(1.0 / std::sqrt(3.0));
        m_BaseVertex = inBaseVertex;
        m_VertexCount = 0;
        m_IndexCount = 0;

        float corner[4][3];
        for (int row = 0; row < 4; ++row)
        {
            corner[row][0] = k;
            corner[row][1] = k;
            corner[row][2] = k;
        }
        switch (face)
        {
        case 0:
            corner[0][0] *= -1.0f;
            corner[0][1] *= -1.0f;
            corner[1][1] *= -1.0f;
            corner[2][0] *= -1.0f;
            break;
        case 1:
            corner[0][1] *= -1.0f;
            corner[1][1] *= -1.0f;
            corner[1][2] *= -1.0f;
            corner[3][2] *= -1.0f;
            break;
        case 2:
            corner[0][1] *= -1.0f;
            corner[0][2] *= -1.0f;
            corner[1][0] *= -1.0f;
            corner[1][1] *= -1.0f;
            corner[1][2] *= -1.0f;
            corner[2][2] *= -1.0f;
            corner[3][0] *= -1.0f;
            corner[3][2] *= -1.0f;
            break;
        case 3:
            corner[0][0] *= -1.0f;
            corner[0][1] *= -1.0f;
            corner[0][2] *= -1.0f;
            corner[1][0] *= -1.0f;
            corner[1][1] *= -1.0f;
            corner[2][0] *= -1.0f;
            corner[2][2] *= -1.0f;
            corner[3][0] *= -1.0f;
            break;
        case 4:
            corner[0][0] *= -1.0f;
            corner[2][2] *= -1.0f;
            corner[2][0] *= -1.0f;
            corner[3][2] *= -1.0f;
            break;
        case 5:
            corner[0][0] *= -1.0f;
            corner[0][1] *= -1.0f;
            corner[0][2] *= -1.0f;
            corner[1][1] *= -1.0f;
            corner[1][2] *= -1.0f;
            corner[2][0] *= -1.0f;
            corner[2][1] *= -1.0f;
            corner[3][1] *= -1.0f;
            break;
        default:
            break;
        }

        m_Indices = (unsigned short*)(
            std::realloc(m_Indices, (size_t)((1u << level) * 0xCu)));
        const int half = (int)((float)level * 0.5f);
        const int n = 1 << half;
        const float step = (float)(1.0 / (double)n);
        const int width = n + 1;
        double t = 0.0;

        if ((level % 2) != 0)
        {
            const float halfStep = (float)((double)step * 0.5);
            const int rows = width + width - 1;
            for (int row = 0; row < rows; ++row)
            {
                const double oneMinusT = 1.0 - t;
                const float c2X = (float)(corner[2][0] * t);
                const float c2Y = (float)(corner[2][1] * t);
                const float c2Z = (float)(corner[2][2] * t);
                const float c0Y = (float)(corner[0][1] * oneMinusT);
                const float c0Z = (float)(corner[0][2] * oneMinusT);
                const double ax = corner[0][0] * oneMinusT + c2X;
                const float ay = (float)((double)c0Y + c2Y);
                const float az = (float)((double)c0Z + c2Z);
                const double c3X = t * corner[3][0];
                const double c3Y = t * corner[3][1];
                const float c3Z = (float)(t * corner[3][2]);
                const double c1X = corner[1][0] * oneMinusT;
                const float c1Y = (float)(oneMinusT * corner[1][1]);
                const float c1Z = (float)(oneMinusT * corner[1][2]);
                float bx = (float)(c1X + c3X);
                float by = (float)(c1Y + c3Y);
                float bz = (float)((double)c1Z + c3Z);

                const float invA = (float)(
                    1.0 / std::sqrt(ax * ax + (double)az * az +
                                    (double)ay * ay));
                const float anx = (float)(ax * invA);
                const float any = (float)((double)ay * invA);
                const float anz = (float)((double)az * invA);
                const double invB = 1.0 / std::sqrt((double)bz * bz +
                                                    (double)by * by +
                                                    (double)bx * bx);
                bx = (float)(bx * invB);
                by = (float)(by * invB);
                bz = (float)(bz * invB);

                double s = 0.0;
                int columns = width;
                if ((row % 2) != 0)
                {
                    s = halfStep;
                    columns = width - 1;
                }
                for (int column = 0; column < columns; ++column)
                {
                    const double bsX = bx * s;
                    const double bsY = by * s;
                    const float bsZ = (float)(bz * s);
                    const double oneMinusS = 1.0 - s;
                    const float asY = (float)(any * oneMinusS);
                    const float asZ = (float)(anz * oneMinusS);
                    const float px = (float)(anx * oneMinusS + bsX);
                    const double py = asY + bsY;
                    const double pz = (double)asZ + bsZ;
                    const double inv =
                        1.0 / std::sqrt(pz * pz + py * py + (double)px * px);
                    WriteVertex(desc, (float)(px * inv), (float)(py * inv),
                                (float)(pz * inv), radius, s, t);
                    s += step;
                    if (s > 1.0)
                        s = 1.0;
                    m_VertexCount += 1;
                }
                t += halfStep;
                if (t > 1.0)
                    t = 1.0;
            }

            if (n <= 0)
                return;
            // Per cell of the even rows, four triangles round the odd-row centre M:
            // (A0, A1, M), (A1, C+1, M), (C+1, C, M), (C, A0, M).
            int base = 0;
            for (int outer = n; outer != 0; --outer)
            {
                for (int column = 0; column < n; ++column)
                {
                    const int a0 = base + column;
                    const int a1 = a0 + 1;
                    const int m = base + column + width;
                    const int c = base + column + rows;
                    PushIndex(a0);
                    PushIndex(a1);
                    PushIndex(m);
                    PushIndex(a1);
                    PushIndex(c + 1);
                    PushIndex(m);
                    PushIndex(c + 1);
                    PushIndex(c);
                    PushIndex(m);
                    PushIndex(c);
                    PushIndex(a0);
                    PushIndex(m);
                }
                base += rows;
            }
            return;
        }

        for (int row = 0; row < width; ++row)
        {
            const double oneMinusT = 1.0 - t;
            const float c2X = (float)(corner[2][0] * t);
            const float c2Y = (float)(corner[2][1] * t);
            const float c2Z = (float)(corner[2][2] * t);
            const float c0Y = (float)(corner[0][1] * oneMinusT);
            const float c0Z = (float)(corner[0][2] * oneMinusT);
            const double ax = corner[0][0] * oneMinusT + c2X;
            const float ay = (float)((double)c0Y + c2Y);
            const float az = (float)((double)c0Z + c2Z);
            const double c3X = t * corner[3][0];
            const double c3Y = t * corner[3][1];
            const float c3Z = (float)(t * corner[3][2]);
            const double c1X = corner[1][0] * oneMinusT;
            const float c1Y = (float)(oneMinusT * corner[1][1]);
            const float c1Z = (float)(oneMinusT * corner[1][2]);
            float bx = (float)(c1X + c3X);
            float by = (float)(c1Y + c3Y);
            float bz = (float)((double)c1Z + c3Z);

            // The even branch sums the squares z, y, x and keeps the normalised A.x on the
            // x87 stack.
            const float invA = (float)(
                1.0 / std::sqrt((double)az * az + (double)ay * ay +
                                ax * ax));
            const double anx = ax * invA;
            const float any = (float)((double)ay * invA);
            const float anz = (float)((double)az * invA);
            const double invB = 1.0 / std::sqrt((double)bz * bz +
                                                (double)by * by +
                                                (double)bx * bx);
            bx = (float)(bx * invB);
            by = (float)(by * invB);
            bz = (float)(bz * invB);

            double s = 0.0;
            for (int column = 0; column < width; ++column)
            {
                const double bsX = bx * s;
                const double bsY = by * s;
                const float bsZ = (float)(bz * s);
                const double oneMinusS = 1.0 - s;
                const float asY = (float)(any * oneMinusS);
                const float asZ = (float)(anz * oneMinusS);
                const float px = (float)(anx * oneMinusS + bsX);
                const double py = asY + bsY;
                const double pz = (double)asZ + bsZ;
                const double inv =
                    1.0 / std::sqrt(pz * pz + py * py + (double)px * px);
                WriteVertex(desc, (float)(px * inv), (float)(py * inv),
                            (float)(pz * inv), radius, s, t);
                s += step;
                if (s > 1.0)
                    s = 1.0;
                m_VertexCount += 1;
            }
            t += step;
            if (t > 1.0)
                t = 1.0;
        }

        if (n <= 0)
            return;
        // Per cell P (row, column) with Q = P + Width below it, two triangles:
        // odd (row + column) -> (P, P+1, Q), (P+1, Q+1, Q); even -> (P, Q+1, Q), (P, P+1, Q+1).
        int base = 0;
        for (int row = 0; row < n; ++row)
        {
            for (int column = 0; column < n; ++column)
            {
                const int p = base + column;
                const int q = width + column + base;
                if (((row + column) % 2) != 0)
                {
                    PushIndex(p);
                    PushIndex(p + 1);
                    PushIndex(q);
                    PushIndex(p + 1);
                    PushIndex(q + 1);
                    PushIndex(q);
                }
                else
                {
                    PushIndex(p);
                    PushIndex(q + 1);
                    PushIndex(q);
                    PushIndex(p);
                    PushIndex(p + 1);
                    PushIndex(q + 1);
                }
            }
            base += width;
        }
    }
};

// Sphere instance with a material-hook facet.
class CSphereAnim : public ISphereMesh
{
public:
    class CHook : public IMatHookUp
    {
    private:
        CSphereAnim* m_Owner;

    public:
        explicit CHook(CSphereAnim* inOwner)
            : m_Owner(inOwner)
        {
        }

        // LAB_06c2c600 (this - 4, then FUN_06c2c230).
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            return m_Owner->QueryInterface(iid, out);
        }

        // LAB_06c27670 -> FUN_06c2b100: returns 1.
        unsigned long DACOM_API AddRef() override
        {
            return 1;
        }

        unsigned long DACOM_API Release() override
        {
            return 1;
        }

        // FUN_06c2b350.
        int DACOM_API HookUpMaterials() override
        {
            return m_Owner->HookUpMaterials();
        }
    };

private:
    CHook m_Hook;                   // +0x04
    unsigned long m_Flags;          // +0x08 bit 1: rebuild requested (SetMaxTessellationLevel /
                                  //       SetRadius / RequestRebuild); FUN_06c2c430 clears it
                                  //       and sets bit 0 after a rebuild
    float m_Radius;                 // +0x0C archetype radius (Set/GetRadius); the tessellation
                                  //       radius and the level formula's scale
    CSphereHandle* m_Arch;          // +0x10
    InstanceIndex m_InstID;                 // +0x14
    float m_LODDistanceScale;             // +0x18 1.5f (Set/GetLODDistanceScale). The draw multiplies
                                  //       the camera distance by it before the level update; the
                                  //       exe's level_of_detail option writes it
    int m_LevelMin;                 // +0x1C 3, lower clamp of FUN_06c2c430
    int m_LevelMax;                 // +0x20 9, upper clamp of FUN_06c2c430 (Set/GetMaxTessellationLevel)
    int Field_0x24;               // +0x24 0 (FUN_06c2b230); no other access in the sphere code
    int m_CachedLevel;              // +0x28 -1, level of the current tessellation (FUN_06c2c430)
    std::list<SphereMaterialSlot*> m_MaterialSlots; // +0x2C..+0x34 (VC6 list: allocator, head, size)
    std::list<void*> List_0x38;   // +0x38..+0x40: built by the ctor and freed by the dtor; no
                                  //       other access in the sphere code
    RpVertexSrcDesc m_Desc;        // +0x44..+0xB3: 0x1C dwords zeroed by FUN_06c2b110
    unsigned long m_VertexCount;    // +0xB4 vertices the streams are sized for (FUN_06c2c430)
    unsigned char m_HasAtmosphere; // +0xB8 more than 6 archetype materials

public:
    // FUN_06c2b110, then FUN_06c2b230(0, -1).
    CSphereAnim()
        : m_Hook(this)
        , m_Flags(0)
        , m_Radius(1.0f)
        , m_Arch(nullptr)
        , m_InstID(INVALID_INSTANCE_INDEX)
        , m_LODDistanceScale(1.5f)
        , m_LevelMin(3)
        , m_LevelMax(9)
        , Field_0x24(0)
        , m_CachedLevel(-1)
        , m_VertexCount(0)
        , m_HasAtmosphere(0)
    {
        std::memset(&m_Desc, 0, sizeof(m_Desc));
        Init(nullptr, (intptr_t)-1);
    }

    // FUN_06c2b190: FUN_06c2b3c0, then both lists are emptied and their heads freed.
    ~CSphereAnim()
    {
        Reset();
    }

    // FUN_06c2b3c0.
    int Reset()
    {
        m_Flags = 0;
        m_Arch = nullptr;
        m_InstID = INVALID_INSTANCE_INDEX;
        for (std::list<SphereMaterialSlot*>::iterator walk = m_MaterialSlots.begin();
             walk != m_MaterialSlots.end(); ++walk)
        {
            SphereMaterialSlot* slot = *walk;
            if (slot != nullptr)
            {
                slot->ReleaseContents();
                delete slot;
            }
        }
        m_MaterialSlots.clear();
        m_VertexCount = 0;
        if (m_Desc.position.base != nullptr)
        {
            std::free((unsigned char*)m_Desc.position.base);
            m_Desc.position.base = nullptr;
        }
        if (m_Desc.normal.base != nullptr)
        {
            std::free((unsigned char*)m_Desc.normal.base);
            m_Desc.normal.base = nullptr;
        }
        if (m_Desc.tex[0].base != nullptr)
        {
            std::free((unsigned char*)(m_Desc.tex[0].base));
            m_Desc.tex[0].base = nullptr;
        }
        return 0;
    }

    int Init(CSphereHandle* inArch, InstanceIndex inInstID)
    {
        Reset();
        m_Arch = inArch;
        m_InstID = inInstID;
        m_HasAtmosphere = 0;
        m_Flags = 0;
        m_LODDistanceScale = 1.5f;
        m_CachedLevel = -1;
        Field_0x24 = 0;
        m_LevelMin = 3;
        m_LevelMax = 9;
        m_VertexCount = 0;
        std::memset(&m_Desc, 0, sizeof(m_Desc));
        m_Desc.srcFvf = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1;
        m_Desc.flags = 0;
        m_Radius = 1.0f;
        if (m_Arch == nullptr)
            return 0;
        m_Radius = m_Arch->GetRadius();
        unsigned long index = 0;
        if (m_Arch->GetSides() == 0)
            return 0;
        for (; index < m_Arch->GetSides(); ++index)
        {
            SphereMaterialSlot* slot = new SphereMaterialSlot();
            IMaterial* material = m_Arch->GetMaterials()[index];
            slot->m_Material = material;
            if (material != nullptr)
                material->AddRef();
            m_MaterialSlots.push_back(slot);
        }
        if (index > 6)
            m_HasAtmosphere = 1;
        return 0;
    }

    int HookUpMaterials()
    {
        if (m_Arch == nullptr)
            return -1;
        m_Arch->HookUpMaterials();
        std::list<SphereMaterialSlot*>::iterator walk = m_MaterialSlots.begin();
        for (unsigned long index = 0; index < m_Arch->GetSides(); ++index)
        {
            SphereMaterialSlot* slot = *walk;
            IMaterial* previous = slot->m_Material;
            slot->m_Material = m_Arch->GetMaterials()[index];
            if (slot->m_Material != nullptr)
                slot->m_Material->AddRef();
            if (previous != nullptr)
                previous->Release();
            ++walk;
        }
        return 0;
    }

    void UpdateLevel(float distance)
    {
        const double halfPi = 3.141592653589793 * 0.5;
        const double ratio =
            halfPi / std::acos(1.0 - (double)distance / (double)m_Radius);
        const double log2 = std::log10(ratio) / std::log10(2.0);
        int level = (int)(log2 + log2 + 0.5);
        if (level < m_LevelMin)
            level = m_LevelMin;
        if (m_LevelMax < level)
            level = m_LevelMax;
        if (m_CachedLevel == level && (m_Flags & 2) == 0)
            return;

        m_CachedLevel = level;
        const int half = (int)((float)level * 0.5f);
        const unsigned long n = 1u << half;
        unsigned long count = (n + 1) * (n + 1);
        if ((level % 2) != 0)
            count += n * n;
        m_VertexCount = count;
        m_Desc.position.base = (unsigned char*)(
            std::realloc((unsigned char*)m_Desc.position.base, m_VertexCount * 0xC));
        m_Desc.normal.base = (unsigned char*)(
            std::realloc((unsigned char*)m_Desc.normal.base, m_VertexCount * 0xC));
        m_Desc.tex[0].base = (unsigned char*)(
            std::realloc((unsigned char*)(m_Desc.tex[0].base), m_VertexCount * 0xC));
        m_Desc.srcCount = 0;
        SphereMaterialSlot* geometry = *m_MaterialSlots.begin();
        geometry->Tessellate(m_Radius, 0, level, 0, m_VertexCount, &m_Desc);
        m_Desc.srcCount = geometry->m_VertexCount;
        m_Desc.position.count = m_Desc.srcCount;
        m_Desc.position.stride = 0xC;
        m_Desc.position.byteSize = 0xC;
        m_Desc.normal.stride = 0xC;
        m_Desc.normal.byteSize = 0xC;
        m_Desc.tex[0].stride = 8;
        m_Desc.tex[0].byteSize = 8;
        m_Flags = (m_Flags & ~2ul) | 1ul;
        m_Desc.normal.count = m_Desc.srcCount;
        m_Desc.tex[0].count = m_Desc.srcCount;
    }

    bool Draw(ICamera* camera, const Transform* mat, IMaterial* override)
    {
        if (m_Arch == nullptr || m_InstID == INVALID_INSTANCE_INDEX)
            return false;
        const Transform* view = (camera->GetViewTransform());
        const Transform* world =
            static_cast<const Transform*>(g_Engine->GetInstanceTransform(m_InstID));

        Transform modelview;
        if (mat != nullptr)
        {
            Transform product;
            MathEngineCached(g_MathSphere)->MulTransform(product, *mat, *world);
            const Transform local = product; // FUN_06c2c610
            MathEngineCached(g_MathSphere)->MulTransform(modelview, *view, local);
        }
        else
            MathEngineCached(g_MathSphere)->MulTransform(modelview, *view, *world);
        Transform oriented = modelview;  // FUN_06c2c610
        Transform pipelined = oriented;
        const float scaledRadius = m_Arch->GetScale() * m_Arch->GetRadius();
        const float archRadius = m_Arch->GetRadius();

        // The corner indices of each cube face.
        const int faceCorners[6][4] = {
            {0, 3, 4, 7}, {0, 1, 4, 5}, {1, 2, 5, 6}, {2, 3, 6, 7}, {0, 1, 2, 3}, {4, 5, 6, 7}};
        // The face normals.
        Vector normals[6] = {{0.0f, 0.0f, 1.0f},  {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f},
                              {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, -1.0f, 0.0f}};
        // The cube corners, +-k with k = 0x3f13cd3a.
        const float k = 0.57735026f;
        Vector corners[8] = {{k, k, k},   {k, k, -k},   {-k, k, -k},  {-k, k, k},
                              {k, -k, k},  {k, -k, -k},  {-k, -k, -k}, {-k, -k, k}};
        const Matrix worldRotation = world->rotation;
        unsigned char visible[8] = {0, 0, 0, 0, 0, 0, 0, 0};
        for (int face = 0; face < 6; ++face)
        {
            Vector turned;
            MathEngineCached(g_MathSphere)->TransformMatrix(turned, worldRotation, normals[face]);
            normals[face] = turned;
        }

        const Vector* cameraPos = camera->GetPosition();
        Vector toCamera; // FUN_06c25cc0
        toCamera.x = cameraPos->x - world->translation.x;
        toCamera.y = cameraPos->y - world->translation.y;
        toCamera.z = cameraPos->z - world->translation.z;
        float best = -1.0f;
        int bestFace = -1;
        const float distance = (float)(std::sqrt(
            (double)toCamera.x * toCamera.x + (double)toCamera.z * toCamera.z +
            (double)toCamera.y * toCamera.y));
        const float invDistance = 1.0f / distance;
        toCamera.x *= invDistance;
        toCamera.y *= invDistance;
        toCamera.z *= invDistance;
        for (int face = 0; face < 6; ++face)
        {
            const float dot = toCamera.x * normals[face].x + toCamera.z * normals[face].z +
                              toCamera.y * normals[face].y;
            if (dot > best)
            {
                best = dot;
                bestFace = face;
            }
        }
        const double limit = (double)invDistance * archRadius;
        float threshold = (float)limit;
        if (limit > 0.57735026918962573)
            threshold = k;
        const int* bestCorners = faceCorners[bestFace];
        for (int index = 0; index < 4; ++index)
        {
            const int corner = bestCorners[index];
            Vector turned;
            MathEngineCached(g_MathSphere)->TransformMatrix(turned, worldRotation, corners[corner]);
            corners[corner] = turned;
            const float dot = toCamera.z * corners[corner].z + toCamera.y * corners[corner].y +
                              toCamera.x * corners[corner].x;
            visible[corner] = (dot > threshold) ? 1 : 0;
        }

        // The modelview origin into a local nothing reads afterwards (as retail).
        Vector origin = {0.0f, 0.0f, 0.0f};
        Vector viewCentre;
        MathEngineCached(g_MathSphere)->TransformXform(viewCentre, pipelined, origin);

        const float biased = distance * m_LODDistanceScale;
        const float xScale = (float)(camera->GetXScaleOverNear()); // rounded to float
        UpdateLevel(biased / (camera->GetZNear() * xScale));

        IVertexBufferManager* vbManager = g_VBManager;
        VertexMemoryLock lock;
        if (vbManager->LockVertexMemory(m_Desc.srcFvf, m_Desc.srcCount, &lock) >= 0)
        {
            vbManager->CopyVertexData(lock.vertices, lock.listing.fvf, &m_Desc, 0, m_Desc.srcCount);
            vbManager->UnlockVertexMemory(&lock);
        }
        else
            lock.listing.vertexBuffer = nullptr;

        const float halfPi = (float)(3.141592653589793 * 0.5);
        // Context +0x18 is never written by retail (a stack leftover); the port passes 0.
        MaterialSubmitContext context;
        context.inst = m_InstID;
        context.world = nullptr;
        context.view = view;
        context.sourceVertices = &m_Desc;
        context.indices = nullptr;
        context.vbListing = &lock.listing;
        context.ibScratch = nullptr;
        context.replacedMaterial = nullptr;
        context.materialContext = nullptr;

        Transform rotation;
        SphereFaceRotation(rotation, 0, halfPi);
        Transform faceWorld;
        const std::list<SphereMaterialSlot*>::iterator first = m_MaterialSlots.begin();
        std::list<SphereMaterialSlot*>::iterator walk = first;
        for (int face = 0; face < 6; ++face)
        {
            SphereMaterialSlot* geometry = *first;
            IMaterial* material = (*walk)->m_Material;
            context.replacedMaterial = nullptr;
            if (override != nullptr)
            {
                context.replacedMaterial = material;
                material = override;
            }
            context.indices = geometry->m_Indices;
            unsigned char draw = 1;
            if (face != bestFace)
            {
                draw = 0;
                for (int index = 0; index < 4; ++index)
                {
                    if (visible[faceCorners[face][index]] != 0)
                        draw = 1;
                }
            }
            if (draw != 0)
            {
                if (face != 0)
                    SphereFaceRotation(rotation, face, halfPi);
                MathEngineCached(g_MathSphere)->MulTransform(oriented, *world, rotation);
                faceWorld = oriented;
                int state = 1;
                g_Pipeline->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &state);
                if (state != 0)
                {
                    Transform product;
                    MathEngineCached(g_MathSphere)->MulTransform(product, *view, faceWorld);
                    modelview = product;
                    pipelined = modelview;
                    g_Pipeline->SetModelview(&pipelined);
                }
                else
                    g_Pipeline->SetWorld(&faceWorld);
                context.world = &faceWorld;
                if (material != nullptr)
                {
                    material->Bind(&context);
                    material->Submit(&context, D3DPT_TRIANGLELIST, geometry->m_BaseVertex, geometry->m_VertexCount, 0,
                                     geometry->m_IndexCount, 0);
                    material->Teardown(&context);
                }
            }
            if (walk == m_MaterialSlots.end())
                walk = first;
            else
            {
                ++walk;
                if (walk == m_MaterialSlots.end())
                    walk = first;
            }
        }

        if (m_HasAtmosphere == 0 || override != nullptr || g_SphereNoAtmosphere != 0)
            return true;

        IMaterial* atmosphere = (*walk)->m_Material;
        context.replacedMaterial = nullptr;
        const double atmosphereLimit = (double)invDistance * scaledRadius;
        double atmosphereThreshold = atmosphereLimit;
        if (atmosphereLimit > 0.57735026918962573)
            atmosphereThreshold = k;
        for (int index = 0; index < 4; ++index)
        {
            const int corner = bestCorners[index];
            const double dot = (double)toCamera.z * corners[corner].z +
                               (double)toCamera.y * corners[corner].y +
                               (double)toCamera.x * corners[corner].x;
            visible[corner] = (dot > atmosphereThreshold) ? 1 : 0;
        }
        context.materialContext = g_Engine; // DAT_06c37d4c
        Transform atmosphereWorld;
        for (int face = 0; face < 6; ++face)
        {
            SphereMaterialSlot* geometry = *first;
            if (face != bestFace)
            {
                unsigned char any = 0;
                for (int index = 0; index < 4; ++index)
                {
                    if (visible[faceCorners[face][index]] != 0)
                        any = 1;
                }
                if (any == 0)
                    continue;
            }
            SphereFaceRotation(rotation, face, halfPi);
            MathEngineCached(g_MathSphere)->MulTransform(oriented, *world, rotation);
            atmosphereWorld = oriented;
            context.world = &atmosphereWorld;
            if (atmosphere == nullptr)
                continue;

            atmosphere->Bind(&context);
            atmosphere->Submit(&context, D3DPT_TRIANGLELIST, geometry->m_BaseVertex, geometry->m_VertexCount, 0,
                               geometry->m_IndexCount, 0);
            atmosphere->Teardown(&context);
        }
        return true;
    }

    // FUN_06c2c230: no AddRef; *Out is left untouched on a miss.
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override
    {
        if (Iids::Equal(iid, Iids::g_SphereMesh))
        {
            *out = static_cast<ISphereMesh*>(this);
            return GR_OK;
        }
        if (Iids::Equal(iid, Iids::g_MatHookUp))
        {
            *out = static_cast<IMatHookUp*>(&m_Hook);
            return GR_OK;
        }
        return (Genresult)-1;
    }

    // FUN_06c2b100: returns 1 -- the plugin's instance map owns the object.
    unsigned long DACOM_API AddRef() override
    {
        return 1;
    }

    unsigned long DACOM_API Release() override
    {
        return 1;
    }

    // LAB_06c2c2a0.
    int DACOM_API SetLODDistanceScale(float value) override
    {
        m_LODDistanceScale = value;
        return 0;
    }

    // LAB_06c2c2b0.
    int DACOM_API GetLODDistanceScale(float* out) override
    {
        *out = m_LODDistanceScale;
        return 0;
    }

    // LAB_06c2c2d0.
    int DACOM_API NoOp05(void* /*Arg*/) override
    {
        return 0;
    }

    // LAB_06c2c2d0 again (06c36360).
    int DACOM_API NoOp06(void* /*Arg*/) override
    {
        return 0;
    }

    // LAB_06c2c2e0.
    int DACOM_API SetMaxTessellationLevel(int value) override
    {
        m_LevelMax = value;
        m_Flags |= 2;
        return 0;
    }

    // LAB_06c2c300.
    int DACOM_API GetMaxTessellationLevel(int* out) override
    {
        *out = m_LevelMax;
        return 0;
    }

    // LAB_06c2c320.
    int DACOM_API SetRadius(float value) override
    {
        m_Radius = value;
        m_Flags |= 2;
        return 0;
    }

    // LAB_06c2c340.
    int DACOM_API GetRadius(float* out) override
    {
        *out = m_Radius;
        return 0;
    }

    // LAB_06c2c360: returns -1; the argument is not read.
    int DACOM_API RequestRebuild(void* /*Arg*/) override
    {
        m_Flags |= 2;
        return -1;
    }

    // LAB_06c2c370.
    int DACOM_API GetMaterialCount(int* outCount) override
    {
        *outCount = (int)(m_MaterialSlots.size());
        return 0;
    }

    // LAB_06c2c390.
    int DACOM_API SetMaterial(int index, IMaterial* material) override
    {
        int position = 0;
        for (std::list<SphereMaterialSlot*>::iterator walk = m_MaterialSlots.begin();
             walk != m_MaterialSlots.end(); ++walk)
        {
            if (position == index)
            {
                SphereMaterialSlot* slot = *walk;
                IMaterial* previous = slot->m_Material;
                slot->m_Material = material;
                if (material != nullptr)
                    material->AddRef();
                if (previous != nullptr)
                    previous->Release();
                return 0;
            }
            position += 1;
        }
        return -1;
    }

    // LAB_06c2c3e0.
    int DACOM_API GetMaterial(int index, IMaterial** out) override
    {
        *out = nullptr;
        int position = 0;
        for (std::list<SphereMaterialSlot*>::iterator walk = m_MaterialSlots.begin();
             walk != m_MaterialSlots.end(); ++walk)
        {
            if (position == index)
            {
                IMaterial* material = (*walk)->m_Material;
                *out = material;
                if (material != nullptr)
                    material->AddRef();
                return 0;
            }
            position += 1;
        }
        return -1;
    }
};

class CSphereMeshPlugin : public CRenderPlugin
{
private:
    std::map<void*, CSphereAnim*> m_SphereMap;
    // Retail keeps one last-hit cache (+0x24 node / +0x28 flag) per plugin. The port's base
    // cache is typed for CTriMeshAnim, so the sphere plugin keeps its own pointer and shares
    // m_LastHit / m_LastHitKey / LookupCount / m_HitCount with the base.
    CSphereAnim* m_LastHitSphere;

public:
    CSphereMeshPlugin()
        : m_LastHitSphere(nullptr)
    {
    }

    // The FUN_06c29f70 lookup over the sphere map: cached key -> m_HitCount++, else map find and
    // on a hit the cache is set. The caller bumps LookupCount (+4), as for the g_TriMesh map.
    CSphereAnim* FindSphereCached(void* instID)
    {
        if (m_LastHit != 0 && m_LastHitKey == instID)
        {
            m_HitCount += 1;
            return m_LastHitSphere;
        }
        std::map<void*, CSphereAnim*>::iterator found = m_SphereMap.find(instID);
        if (found == m_SphereMap.end())
            return nullptr;
        m_LastHitKey = instID;
        m_LastHitSphere = found->second;
        m_LastHit = 1;
        return m_LastHitSphere;
    }

    // FUN_06c29f70 (the g_SphereMesh table entry 06c362e8).
    int DACOM_API QueryMeshInstance(InstanceIndex instID, void* /*Handle*/, const char* iid, void** out) override
    {
        m_LookupCount += 1;
        CSphereAnim* anim = FindSphereCached((void*)instID);
        if (anim == nullptr)
            return -1;
        return (anim->QueryInterface(iid, out) >= 0) ? 0 : -1;
    }

    // FUN_06c2a6c0 at refcount 0 only erases the map nodes (FUN_06c2a2e0 / FUN_06c21b10) and
    // frees the head/nil nodes and the plugin; the instances in the map are not released or
    // freed, and nothing is reported. m_SphereMap's own destructor does exactly the node part.
    ~CSphereMeshPlugin()
    {
    }

    int DACOM_API CreateMeshInstance(InstanceIndex instID, void* handle) override
    {
        if (handle == nullptr || handle == (void*)HANDLE_FAIL)
            return 0;
        CSphereHandle* sphere = static_cast<CSphereHandle*>(handle);
        // FUN_06c2af00: operator new(0xBC) (null -> -1) + FUN_06c2b110, then FUN_06c2b230 Init;
        // a failed Init returns -1 WITHOUT freeing the instance (retail leaks it, so does the port).
        CSphereAnim* anim = new (std::nothrow) CSphereAnim();
        if (anim == nullptr)
            return 0;
        if (anim->Init(sphere, instID) < 0)
            return 0;
        // FUN_06c2afb0: radius < 0.0f (unordered included) -> extent = radius, else
        // Scale * Radius.
        Vector center = {0.0f, 0.0f, 0.0f};
        float extent = sphere->GetRadius();
        if (0.0f <= sphere->GetRadius())
            extent = sphere->GetScale() * sphere->GetRadius();
        g_Engine->SetInstanceExtent(instID, 1, extent, &center);
        // FUN_06c2a060: a non-multi insert. An InstId already mapped keeps its old node and the
        // new instance leaks; the returned iterator is never end(), so retail's == end branch
        // (FUN_06c2b3c0 on the instance, return 0) cannot run.
        std::pair<std::map<void*, CSphereAnim*>::iterator, bool> inserted =
            m_SphereMap.insert(std::map<void*, CSphereAnim*>::value_type((void*)instID, anim));
        m_LastHitKey = inserted.first->first;
        m_LastHitSphere = inserted.first->second;
        m_LastHit = 1;
        return 1;
    }

    int DACOM_API DestroyMeshInstance(InstanceIndex instID, void* /*Handle*/) override
    {
        m_LookupCount += 1;
        CSphereAnim* anim = FindSphereCached((void*)instID);
        if (anim == nullptr)
            return 0;
        anim->Reset();
        delete anim;
        if (m_LastHit != 0 && m_LastHitKey == (void*)instID)
            m_LastHit = 0;
        m_SphereMap.erase((void*)instID);
        return 0;
    }

    int DACOM_API Claim(IFileSystem* file) override
    {
        CSphereHandle* handle = new (std::nothrow) CSphereHandle();
        if (handle == nullptr)
            return -1;
        if (handle->ResetChecked() >= 0 &&
            handle->Load(file, g_Pipeline, g_VBManager,
                         g_MaterialLibrary) >= 0)
            return (int)((intptr_t)handle);
        delete handle;
        return -1;
    }

    // FUN_06c29b90: the archetype dtor FUN_06c2a970 and free -- no reference count. Retail
    // leaves EAX unset; the port returns 0.
    int DACOM_API DestroyHandle(void* handle) override
    {
        if (handle == nullptr || handle == (void*)HANDLE_FAIL)
            return 0;
        delete (CSphereHandle*)handle;
        return 0;
    }

    int DACOM_API QueryGeometry(void* handle, int /*Lod*/, void* a, void* b, void* /*C*/, int* out,
                         void* /*E*/) override
    {
        if (IrcHandleOk(handle) == 0)
            return 0;
        const int queryMode = (int)((intptr_t)a);
        const unsigned long flags = (unsigned long)((uintptr_t)b);
        if (QueryGeometryCanWrite(queryMode, flags, out) == 0)
            return 0;
        *out = 0;
        return 1;
    }

    int DACOM_API GetBounds(void* handle, float /*Lod*/, float* out) override
    {
        if (IrcHandleOk(handle) == 0)
            return 0;
        CSphereHandle* sphere = static_cast<CSphereHandle*>(handle);
        float* box = out;
        if (sphere->GetRadius() >= 0.0f)
        {
            const float extent = sphere->GetScale() * sphere->GetRadius();
            const float neg = -extent;
            box[0] = extent;
            box[1] = neg;
            box[2] = extent;
            box[3] = neg;
            box[4] = extent;
            box[5] = neg;
        }
        else
        {
            for (int index = 0; index < 6; ++index)
                box[index] = 0.0f;
        }
        return 1;
    }

    // LAB_06c29f40; FUN_06c2aff0 zeroes the three floats.
    int DACOM_API GetCentroid(void* handle, float /*Lod*/, void* out) override
    {
        if (IrcHandleOk(handle) == 0)
            return 0;
        Vector* centerOut = static_cast<Vector*>(out);
        centerOut->z = 0.0f;
        centerOut->y = 0.0f;
        centerOut->x = 0.0f;
        return 1;
    }

    int DACOM_API RenderInstance(ICamera* camera, void* /*Handle*/, InstanceIndex inst, unsigned long /*Flags*/,
                         const Transform* xform, void* extra) override
    {
        m_LookupCount += 1;
        CSphereAnim* anim = FindSphereCached((void*)inst);
        if (anim == nullptr)
            return 0;
        return anim->Draw(camera, xform,
                          static_cast<IMaterial*>(extra))
                   ? 1
                   : 0;
    }

    // LAB_06c29ff0. The sphere plugin binds nothing.
    int DACOM_API BindMeshInstance(InstanceIndex /*Inst*/, void* /*Handle*/) override
    {
        return -1;
    }
};

// LAB_06c2a3d0 (factory table 06c3629c slot 3). Only a 0x10 AGGDESC whose name matches the
// factory's (else *Out = 0, -3); then calloc(1, 0x34), the ctor and FUN_06c2d720 (AGGDESC +8
// and +0xC must be set, else -2).
Genresult DACOM_API CSphereMeshFactory::CreateInstance(Aggdesc* desc, void** out)
{
    RenderPluginDesc* extended = reinterpret_cast<RenderPluginDesc*>(desc);
    if (extended->size != 0x10 || std::strcmp(extended->name, m_Name) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    CSphereMeshPlugin* plugin = new (std::nothrow) CSphereMeshPlugin();
    if (plugin == nullptr)
    {
        *out = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    Genresult result = GR_OK;
    if (extended->parent == nullptr || extended->engine == nullptr)
        result = GR_INVALID_PARMS;
    if (result != GR_OK)
    {
        delete plugin;
        *out = nullptr;
        return result;
    }
    *out = static_cast<IRenderComponent*>(plugin);
    return result;
}
