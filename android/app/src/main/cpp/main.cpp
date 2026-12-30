#include "jni_bridge.h"
#include "xr_engine.h"
#include <android/log.h>
#include <android_native_app_glue.h>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "AbyssalMain", __VA_ARGS__)

namespace {
struct AppState {
    bool resumed = false;
    abyssal::XrEngine* engine = nullptr;
};

void handleAppCmd(android_app* app, int32_t cmd) {
    auto* st = static_cast<AppState*>(app->userData);
    if (!st) return;
    switch (cmd) {
        case APP_CMD_RESUME:
            st->resumed = true;
            if (st->engine) st->engine->startAudio();
            break;
        case APP_CMD_PAUSE:
            st->resumed = false;
            if (st->engine) st->engine->stopAudio();
            break;
        case APP_CMD_DESTROY:
            if (st->engine) st->engine->requestExit();
            break;
        default:
            break;
    }
}
} // namespace

void android_main(android_app* app) {
    LOGI("Abyssal Garden Quest 3 VR starting");
    AppState state{};
    app->userData = &state;
    app->onAppCmd = handleAppCmd;

    abyssal::XrEngine engine(app);
    state.engine = &engine;
    abyssal::registerJniEngine(app->activity->vm, app->activity->clazz, &engine);

    if (!engine.init()) {
        LOGI("XrEngine init failed; exiting gracefully");
        abyssal::unregisterJniEngine();
        return;
    }

    while (!app->destroyRequested && engine.isRunning()) {
        int events = 0;
        android_poll_source* source = nullptr;
        while (ALooper_pollOnce(0, nullptr, &events, reinterpret_cast<void**>(&source)) >= 0) {
            if (source) source->process(app, source);
            if (app->destroyRequested) break;
        }
        engine.runFrame();
    }

    abyssal::unregisterJniEngine();
    engine.shutdown();
    state.engine = nullptr;
    LOGI("Abyssal Garden Quest 3 VR stopped");
}
