#include <ace/xcomponent/native_interface_xcomponent.h>
#include <hilog/log.h>
#include <napi/native_api.h>

#include "renderer.h"

namespace {

constexpr uint32_t kLogDomain = 0x0001;
constexpr const char* kLogTag = "Aquarium";

napi_value NapiFeedAt(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value args[2] = {nullptr, nullptr};
    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);

    double x = 0.5;
    double y = 0.5;
    if (argc >= 1) {
        napi_get_value_double(env, args[0], &x);
    }
    if (argc >= 2) {
        napi_get_value_double(env, args[1], &y);
    }
    aq::Engine::Get().FeedAt(static_cast<float>(x), static_cast<float>(y));

    napi_value undefined = nullptr;
    napi_get_undefined(env, &undefined);
    return undefined;
}

napi_value NapiFeedRandom(napi_env env, napi_callback_info info) {
    (void)info;
    aq::Engine::Get().FeedRandom();
    napi_value undefined = nullptr;
    napi_get_undefined(env, &undefined);
    return undefined;
}

napi_value NapiSetNight(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1] = {nullptr};
    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);

    bool night = false;
    if (argc >= 1) {
        napi_get_value_bool(env, args[0], &night);
    }
    aq::Engine::Get().SetNight(night);

    napi_value undefined = nullptr;
    napi_get_undefined(env, &undefined);
    return undefined;
}

napi_value AquariumInit(napi_env env, napi_value exports) {
    napi_property_descriptor descriptors[] = {
        {"feedAt", nullptr, NapiFeedAt, nullptr, nullptr, nullptr, napi_default, nullptr},
        {"feedRandom", nullptr, NapiFeedRandom, nullptr, nullptr, nullptr, napi_default, nullptr},
        {"setNight", nullptr, NapiSetNight, nullptr, nullptr, nullptr, napi_default, nullptr},
    };
    napi_define_properties(env, exports, sizeof(descriptors) / sizeof(descriptors[0]), descriptors);

    napi_value exportInstance = nullptr;
    if (napi_get_named_property(env, exports, OH_NATIVE_XCOMPONENT_OBJ, &exportInstance) == napi_ok) {
        OH_NativeXComponent* nativeXComponent = nullptr;
        if (napi_unwrap(env, exportInstance, reinterpret_cast<void**>(&nativeXComponent)) == napi_ok
            && nativeXComponent != nullptr) {
            aq::Engine::Get().BindXComponent(nativeXComponent);
        } else {
            // Expected on first module load: the XComponent is not realized yet.
            // BindXComponent is retried from the XComponent onLoad callback.
            OH_LOG_Print(LOG_APP, LOG_WARN, kLogDomain, kLogTag,
                         "XComponent not ready on module init; will bind on load");
        }
    } else {
        OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag, "OH_NATIVE_XCOMPONENT_OBJ not found");
    }

    return exports;
}

} // namespace

static napi_module aquariumModule = {
    NAPI_MODULE_VERSION,
    0,
    nullptr,
    AquariumInit,
    "entry",
    nullptr,
    {nullptr, nullptr, nullptr, nullptr},
};

extern "C" __attribute__((constructor)) void RegisterAquariumModule() {
    napi_module_register(&aquariumModule);
}
