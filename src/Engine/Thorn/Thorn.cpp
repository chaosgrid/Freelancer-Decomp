// The DLL entry and the component factories of Thorn: DllMain registers the script engine and
// the curve and spline path factories (fifteen components) with DACOM and opens the Lua state.
// The script engine object is in ScriptEngine.cpp. Declarations are in ThornInternal.h and the
// architecture in docs/re/thorn.md.
//
// Retail: Thorn.dll, Src\THORN\Thorn.cpp and the DllMain parts of ParamCurve.cpp, SplinePath.cpp.

#include "ThornInternal.h"
#include "Port/TextOrEmpty.h"
#include "DACOM/DacomComponentFactory.h"   // CDacomComponentFactory

#include <cstring>
#include <new>

// DllMain is FUN_06f3b8b0. Retail's PE export table is empty: no .def, no exported names.

void ThornFdump(const char* message)
{
    if (message != nullptr)
        OutputDebugStringA(message);
    if (g_Fdump != nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
              "ThornEvent.cpp", 0,
              TextOrEmpty(message));
    }
}

bool ThornNameEqual(const char* left, const char* right)
{
    if (left == nullptr || right == nullptr)
        return false;
    // Retail's IID-table lookups here compare case-insensitively.
    return _stricmp(left, right) == 0;
}

// Types and helpers local to this file.
namespace
{
    // Lua 3.2 process state: ThornLuaLoadParser.cpp (FUN_06f24c80 / FUN_06f24cb0).

    enum ThornFactoryKind
    {
        KIND_SCRIPT_ENGINE,
        KIND_PARAM_CURVE,
        KIND_SPLINE_POS,
        KIND_SPLINE_ORIENT,
    };

    // QueryInterface (an exact compare of 0x17 bytes, "1.11_IComponentFactory" + NUL), AddRef and
    // Release are CDacomComponentFactory's.
    class CThornFactory final : public CDacomComponentFactory
    {
    public:
        CThornFactory(const char* inName, ThornFactoryKind kind, bool deadSecondLinear)
            : CDacomComponentFactory(inName), m_Kind(kind), m_DeadSecondLinear(deadSecondLinear)
        {
        }

        // LAB_06f37400 (CV_CRSplinePath / CV_CROrientationSplinePath) and LAB_06f3f4c0
        // (IScriptEngine) share one shape: operator_new(0x80) / calloc(1, 0x118), ctor
        // FUN_06f374d0 / FUN_06f37b50, controlling unknown at +0x70 / +0x108, and with an Outer
        // *[Desc+0xc] = inner without a NULL test. The post-init calls FUN_06f34830 /
        // FUN_06f3b520 return 0. The name compare is case-sensitive.
        Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override
        {
            if (desc->Size != AGG_DESC_SIZE_THORN)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }

            AggregatedComponentDesc* extended = reinterpret_cast<AggregatedComponentDesc*>(desc);
            if (std::strcmp(extended->InterfaceName, Name) != 0)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }

            IDAComponent* object = nullptr;
            IDAComponent* inner = nullptr;
            if (m_Kind == KIND_SCRIPT_ENGINE)
            {
                object = ThornCreateScriptEngine(extended->Outer, &inner);
                if (object == nullptr)
                {
                    *instance = nullptr;
                    return GR_OUT_OF_MEMORY;
                }
            }
            else if (m_Kind == KIND_PARAM_CURVE)
            {
                // 06f31e70 and its eleven factory clones: neither Desc+8 nor Desc+0xc is
                // read; curves do not aggregate.
                object = ThornCreateParamCurve(Name, m_DeadSecondLinear);
                if (object == nullptr)
                {
                    *instance = nullptr;
                    return GR_OUT_OF_MEMORY;
                }
            }
            else if (m_Kind == KIND_SPLINE_POS || m_Kind == KIND_SPLINE_ORIENT)
            {
                // Only allocation failure returns -4 here; math is acquired lazily by spline
                // operations.
                object = ThornCreateSplinePath(Name, m_Kind == KIND_SPLINE_ORIENT, extended->Outer,
                                               &inner);
                if (object == nullptr)
                {
                    *instance = nullptr;
                    return GR_OUT_OF_MEMORY;
                }
            }
            else
            {
                return GR_GENERIC;
            }

            if (m_Kind != KIND_PARAM_CURVE && extended->Outer != nullptr)
                *extended->InnerOut = inner;

            *instance = object;
            return GR_OK;
        }

    private:
        ThornFactoryKind m_Kind;
        bool m_DeadSecondLinear;
    };

    struct ThornFactoryWarning
    {
        const char* Message;
        int Line;
    };

    struct ThornCurveRegistration
    {
        const char* Name;
        ThornFactoryWarning RegisterFailure;
        ThornFactoryWarning AllocationFailure;
    };

    const char* const g_ParamCurveRegistrationSource = "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\THORN\\ParamCurve.cpp";
    const char* const g_SplineRegistrationSource = "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\THORN\\SplinePath.cpp";
    const char* const g_ThornRegistrationSource = "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\THORN\\Thorn.cpp";

    const ThornCurveRegistration g_ParamCurveRegistrations[] = {
        {"CatmullRomPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_CR_PCurve component!\n", 852},
         {"ParamCurve: DllMain: unable to create CLSID_CR_PCurve component factory!\n", 858}},
        {"ThornParamCurve",
         {"ParamCurve: DllMain: unable to register CLSID_THORN_CR_PCurve component!\n", 865},
         {"ParamCurve: DllMain: unable to create CLSID_CR_PCurve component factory!\n", 871}},
        {"LinearPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_LinearPCurve component!\n", 878},
         {"ParamCurve: DllMain: unable to create CLSID_LinearPCurve component factory!\n", 884}},
        {"ThornLPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_ThornLPCurve component!\n", 891},
         {"ParamCurve: DllMain: unable to create CLSID_LinearPCurve component factory!\n", 897}},
        {"SmoothPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_Smooth_PCurve component!\n", 904},
         {"ParamCurve: DllMain: unable to create CLSID_Smooth_PCurve component factory!\n", 910}},
        {"StepPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_Step_PCurve component!\n", 917},
         {"ParamCurve: DllMain: unable to create CLSID_Step_PCurve component factory!\n", 923}},
        {"LinearPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_Linear_PCurve component!\n", 930},
         {"ParamCurve: DllMain: unable to create CLSID_Linear_PCurve component factory!\n", 936}},
        {"RampUpPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_RampUp_PCurve component!\n", 943},
         {"ParamCurve: DllMain: unable to create CLSID_Linear_PCurve component factory!\n", 949}},
        {"RampDownPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_RampDown_PCurve component!\n", 956},
         {"ParamCurve: DllMain: unable to create CLSID_RampDown_PCurve component factory!\n", 962}},
        {"BumpOutPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_BumpOut_PCurve component!\n", 969},
         {"ParamCurve: DllMain: unable to create CLSID_BumpOut_PCurve component factory!\n", 975}},
        {"BumpInPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_BumpIn_PCurve component!\n", 982},
         {"ParamCurve: DllMain: unable to create CLSID_BumpIn_PCurve component factory!\n", 988}},
        {"FreeFormPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_FreeForm_PCurve component!\n", 995},
         {"ParamCurve: DllMain: unable to create CLSID_FreeForm_PCurve component factory!\n", 1001}},
    };

    const char* const g_SplineNames[] = {
        "CV_CRSplinePath",
        "CV_CROrientationSplinePath",
    };

    void RegisterOneFactory(const char* name, ThornFactoryKind kind,
                            bool deadSecondLinear, const ThornCurveRegistration* warnings)
    {
        CThornFactory* factory =
            new (std::nothrow) CThornFactory(name, kind, deadSecondLinear);
        if (factory == nullptr)
        {
            if (warnings != nullptr)
                g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                      g_ParamCurveRegistrationSource, warnings->AllocationFailure.Line,
                      warnings->AllocationFailure.Message);
            return;
        }

        ICOManager* manager = DACOM_Acquire();
        const Genresult result =
            manager->RegisterComponent(factory, name, reinterpret_cast<void*>(THORN_REGISTER_PRIORITY));
        if (result != GR_OK && warnings != nullptr)
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                  g_ParamCurveRegistrationSource, warnings->RegisterFailure.Line,
                  warnings->RegisterFailure.Message);
        factory->Release();
    }

    void RegisterParamCurveComponents()
    {
        ICOManager* manager = DACOM_Acquire();
        if (manager == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                  g_ParamCurveRegistrationSource, 0x34c, "register_param_curve_components: unable to get DACOM!\n");
            return;
        }

        const int count = (int)(sizeof(g_ParamCurveRegistrations) / sizeof(g_ParamCurveRegistrations[0]));
        for (int index = 0; index < count; ++index)
        {
            const ThornCurveRegistration& registration = g_ParamCurveRegistrations[index];
            const bool deadSecondLinear = index == 6;
            RegisterOneFactory(registration.Name, KIND_PARAM_CURVE, deadSecondLinear, &registration);
        }
    }

    void RegisterSplinePathComponents()
    {
        ICOManager* manager = DACOM_Acquire();
        if (manager == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                  g_SplineRegistrationSource, 0x2bc, "register_spline_path_components: unable to get DACOM!\n");
            return;
        }

        const int count = (int)(sizeof(g_SplineNames) / sizeof(g_SplineNames[0]));
        for (int index = 0; index < count; ++index)
        {
            const ThornFactoryKind kind = index == 0 ? KIND_SPLINE_POS : KIND_SPLINE_ORIENT;
            RegisterOneFactory(g_SplineNames[index], kind, false, nullptr);
        }
    }

    void RegisterThornComponents()
    {
        ICOManager* manager = DACOM_Acquire();
        if (manager == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                  g_ThornRegistrationSource, 0x6a6, "Thorn: DllMain: unable to get DACOM!\n");
            return;
        }

        CThornFactory* scriptFactory =
            new (std::nothrow) CThornFactory(g_NameScriptEngine, KIND_SCRIPT_ENGINE, false);
        if (scriptFactory != nullptr)
        {
            manager = DACOM_Acquire();
            manager->RegisterComponent(scriptFactory, g_NameScriptEngine,
                                       reinterpret_cast<void*>(THORN_REGISTER_PRIORITY));
            scriptFactory->Release();
            ThornLuaOpen();
        }

        RegisterParamCurveComponents();
        RegisterSplinePathComponents();
    }
} // namespace

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(instance);
        RegisterThornComponents();
    }
    else if (reason == DLL_PROCESS_DETACH)
    {
        ThornLuaClose();
    }
    return TRUE;
}
