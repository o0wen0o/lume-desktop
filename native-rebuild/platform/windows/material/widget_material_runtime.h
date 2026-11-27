#pragma once
#include "platform/windows/material/material_api.h"

namespace lume::platform::windows {
enum class WidgetMaterialState { Detached, Starting, Ready, TransparentFallback };
// The page's "materialStatus" value for a widget's material state.
inline const char* MaterialStatusName(WidgetMaterialState state) {
    return state == WidgetMaterialState::Ready ? "native-ready" : state == WidgetMaterialState::Starting ? "native-starting" :
        state == WidgetMaterialState::Detached ? "inactive" : "transparent-fallback";
}
// Reusable per-window lease; GPU devices and WGC sessions are shared inside the DLL.
class WidgetMaterialRuntime final {
public:
    WidgetMaterialRuntime()=default;
    ~WidgetMaterialRuntime(){Detach();}
    WidgetMaterialRuntime(const WidgetMaterialRuntime&)=delete;
    WidgetMaterialRuntime& operator=(const WidgetMaterialRuntime&)=delete;
    bool Attach(const LumeMaterialParameters&);
    bool Update(const LumeMaterialParameters&);
    void Detach();
    WidgetMaterialState State() const;
    LumeMaterialStatus Status() const;
private:
    HMODULE module_=nullptr;
    LumeMaterialHandle handle_=0;
    LumeMaterialUpdateFn update_=nullptr;
    LumeMaterialDetachFn detach_=nullptr;
    LumeMaterialInspectFn inspect_=nullptr;
    LumeMaterialParameters parameters_{};
    DWORD loadError_=0;
    bool attempted_=false;
    mutable bool diagnosticSeen_=false;
    mutable LumeMaterialStatus diagnosticPrevious_{};
    void RecordStatus(const LumeMaterialStatus&) const;
};
}
