#include "jni_bridge.h"
#include <android/log.h>
#include <mutex>
#include <string>
#include <vector>

#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "AbyssalJNI", __VA_ARGS__)

namespace abyssal {

namespace {
JavaVM* g_vm = nullptr;
jobject g_activity = nullptr;
XrEngine* g_engine = nullptr;
std::mutex g_mtx;

struct PendingStem {
    std::string name;
    int channels = 0;
    int sampleRate = 0;
    std::vector<float> pcm;
};
std::vector<PendingStem> g_pendingStems;
std::vector<uint8_t> g_pendingMenuRgba;
int g_pendingMenuW = 0;
int g_pendingMenuH = 0;

jmethodID g_mPointerMove = nullptr;
jmethodID g_mPointerClick = nullptr;
jmethodID g_mTelemetry = nullptr;
jmethodID g_mLoading = nullptr;

JNIEnv* getEnv(bool& didAttach) {
    didAttach = false;
    if (!g_vm) return nullptr;
    JNIEnv* env = nullptr;
    jint st = g_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
    if (st == JNI_EDETACHED) {
        if (g_vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return nullptr;
        didAttach = true;
    }
    return env;
}

void cbPointerMove(float u, float v) {
    std::lock_guard<std::mutex> lock(g_mtx);
    if (!g_activity || !g_mPointerMove) return;
    bool att = false;
    JNIEnv* env = getEnv(att);
    if (!env) return;
    env->CallVoidMethod(g_activity, g_mPointerMove, u, v);
    if (att) g_vm->DetachCurrentThread();
}

void cbPointerClick(float u, float v) {
    std::lock_guard<std::mutex> lock(g_mtx);
    if (!g_activity || !g_mPointerClick) return;
    bool att = false;
    JNIEnv* env = getEnv(att);
    if (!env) return;
    env->CallVoidMethod(g_activity, g_mPointerClick, u, v);
    if (att) g_vm->DetachCurrentThread();
}

void cbTelemetry(float depthM, float speedMs, float fps, int zone, int viewpoint, bool tourActive) {
    std::lock_guard<std::mutex> lock(g_mtx);
    if (!g_activity || !g_mTelemetry) return;
    bool att = false;
    JNIEnv* env = getEnv(att);
    if (!env) return;
    env->CallVoidMethod(g_activity, g_mTelemetry, depthM, speedMs, fps, zone, viewpoint, static_cast<jboolean>(tourActive));
    if (att) g_vm->DetachCurrentThread();
}

void cbLoading(float progress, const char* label) {
    std::lock_guard<std::mutex> lock(g_mtx);
    if (!g_activity || !g_mLoading) return;
    bool att = false;
    JNIEnv* env = getEnv(att);
    if (!env) return;
    jstring s = env->NewStringUTF(label ? label : "");
    env->CallVoidMethod(g_activity, g_mLoading, progress, s);
    env->DeleteLocalRef(s);
    if (att) g_vm->DetachCurrentThread();
}

} // namespace

void registerJniEngine(JavaVM* vm, jobject activity, XrEngine* engine) {
    std::lock_guard<std::mutex> lock(g_mtx);
    g_vm = vm;
    g_engine = engine;
    bool att = false;
    JNIEnv* env = getEnv(att);
    if (!env) return;
    if (g_activity) env->DeleteGlobalRef(g_activity);
    g_activity = env->NewGlobalRef(activity);
    jclass cls = env->GetObjectClass(g_activity);
    g_mPointerMove = env->GetMethodID(cls, "onVrPointerMove", "(FF)V");
    g_mPointerClick = env->GetMethodID(cls, "onVrPointerClick", "(FF)V");
    g_mTelemetry = env->GetMethodID(cls, "onVrTelemetry", "(FFFIIZ)V");
    g_mLoading = env->GetMethodID(cls, "onVrLoadingProgress", "(FLjava/lang/String;)V");
    env->DeleteLocalRef(cls);
    if (att) g_vm->DetachCurrentThread();

    if (engine) {
        engine->setMenuCallbacks({cbPointerMove, cbPointerClick, cbTelemetry, cbLoading});
        for (const auto& stem : g_pendingStems) {
            engine->audioEngine().setStem(stem.name.c_str(), stem.channels, stem.sampleRate,
                                          stem.pcm.data(),
                                          stem.pcm.size() / static_cast<size_t>(std::max(1, stem.channels)));
        }
        g_pendingStems.clear();
        if (!g_pendingMenuRgba.empty()) {
            engine->uploadMenuRgba(g_pendingMenuRgba.data(), g_pendingMenuW, g_pendingMenuH);
            g_pendingMenuRgba.clear();
            g_pendingMenuW = 0;
            g_pendingMenuH = 0;
        }
    }
}

void unregisterJniEngine() {
    std::lock_guard<std::mutex> lock(g_mtx);
    if (g_activity && g_vm) {
        bool att = false;
        JNIEnv* env = getEnv(att);
        if (env) {
            env->DeleteGlobalRef(g_activity);
            if (att) g_vm->DetachCurrentThread();
        }
    }
    g_activity = nullptr;
    g_engine = nullptr;
    g_pendingStems.clear();
    g_pendingMenuRgba.clear();
    g_pendingMenuW = 0;
    g_pendingMenuH = 0;
}

} // namespace abyssal

extern "C" {

JNIEXPORT void JNICALL
Java_com_waderaid_abyssalgarden_vr_MainActivity_nativeUploadMenuBitmap(
    JNIEnv* env, jobject, jbyteArray rgba, jint width, jint height) {
    std::lock_guard<std::mutex> lock(abyssal::g_mtx);
    if (!rgba || width <= 0 || height <= 0) return;
    jsize len = env->GetArrayLength(rgba);
    if (len < width * height * 4) return;
    std::vector<uint8_t> buf(static_cast<size_t>(len));
    env->GetByteArrayRegion(rgba, 0, len, reinterpret_cast<jbyte*>(buf.data()));
    if (abyssal::g_engine) {
        abyssal::g_engine->uploadMenuRgba(buf.data(), width, height);
    } else {
        abyssal::g_pendingMenuRgba = std::move(buf);
        abyssal::g_pendingMenuW = width;
        abyssal::g_pendingMenuH = height;
    }
}

JNIEXPORT void JNICALL
Java_com_waderaid_abyssalgarden_vr_MainActivity_nativeSetStem(
    JNIEnv* env, jobject, jstring name, jint channels, jint sampleRate, jfloatArray samples) {
    std::lock_guard<std::mutex> lock(abyssal::g_mtx);
    if (!name || !samples) return;
    const char* cname = env->GetStringUTFChars(name, nullptr);
    jsize len = env->GetArrayLength(samples);
    std::vector<float> pcm(static_cast<size_t>(len));
    env->GetFloatArrayRegion(samples, 0, len, pcm.data());
    if (abyssal::g_engine) {
        abyssal::g_engine->audioEngine().setStem(cname, channels, sampleRate, pcm.data(),
                                                 static_cast<size_t>(len / std::max(1, channels)));
    } else {
        std::string sname(cname);
        bool replaced = false;
        for (auto& existing : abyssal::g_pendingStems) {
            if (existing.name == sname) {
                existing.channels = channels;
                existing.sampleRate = sampleRate;
                existing.pcm = std::move(pcm);
                replaced = true;
                break;
            }
        }
        if (!replaced) {
            abyssal::g_pendingStems.push_back({std::move(sname), channels, sampleRate, std::move(pcm)});
        }
    }
    env->ReleaseStringUTFChars(name, cname);
}

JNIEXPORT jint JNICALL
Java_com_waderaid_abyssalgarden_vr_MainActivity_nativeRender714(
    JNIEnv* env, jobject, jfloatArray outInterleaved12, jint numFrames) {
    std::lock_guard<std::mutex> lock(abyssal::g_mtx);
    if (!abyssal::g_engine || !outInterleaved12 || numFrames <= 0) return 0;
    std::vector<float> tmp(static_cast<size_t>(numFrames) * 12);
    abyssal::g_engine->audioEngine().render714(tmp.data(), numFrames);
    env->SetFloatArrayRegion(outInterleaved12, 0, numFrames * 12, tmp.data());
    return numFrames;
}

JNIEXPORT void JNICALL
Java_com_waderaid_abyssalgarden_vr_MainActivity_nativeSetMenuVisible(JNIEnv*, jobject, jboolean visible) {
    std::lock_guard<std::mutex> lock(abyssal::g_mtx);
    if (abyssal::g_engine) abyssal::g_engine->setMenuVisible(visible);
}

JNIEXPORT void JNICALL
Java_com_waderaid_abyssalgarden_vr_MainActivity_nativeJumpViewpoint(JNIEnv*, jobject, jint idx) {
    std::lock_guard<std::mutex> lock(abyssal::g_mtx);
    if (abyssal::g_engine) abyssal::g_engine->jumpToViewpoint(idx);
}

JNIEXPORT void JNICALL
Java_com_waderaid_abyssalgarden_vr_MainActivity_nativeSetTourActive(JNIEnv*, jobject, jboolean active) {
    std::lock_guard<std::mutex> lock(abyssal::g_mtx);
    if (abyssal::g_engine) abyssal::g_engine->setTourActive(active);
}

JNIEXPORT void JNICALL
Java_com_waderaid_abyssalgarden_vr_MainActivity_nativeSetQuality(JNIEnv*, jobject, jint level) {
    std::lock_guard<std::mutex> lock(abyssal::g_mtx);
    if (abyssal::g_engine) abyssal::g_engine->setQualityLevel(level);
}

JNIEXPORT void JNICALL
Java_com_waderaid_abyssalgarden_vr_MainActivity_nativeSetSmoothTurn(JNIEnv*, jobject, jboolean smooth) {
    std::lock_guard<std::mutex> lock(abyssal::g_mtx);
    if (abyssal::g_engine) abyssal::g_engine->setSmoothTurn(smooth);
}

JNIEXPORT void JNICALL
Java_com_waderaid_abyssalgarden_vr_MainActivity_nativeSetAudioMode(JNIEnv*, jobject, jint mode) {
    std::lock_guard<std::mutex> lock(abyssal::g_mtx);
    if (abyssal::g_engine) abyssal::g_engine->setAudioMode(mode);
}

JNIEXPORT void JNICALL
Java_com_waderaid_abyssalgarden_vr_MainActivity_nativeSetMuted(JNIEnv*, jobject, jboolean muted) {
    std::lock_guard<std::mutex> lock(abyssal::g_mtx);
    if (abyssal::g_engine) abyssal::g_engine->setMuted(muted);
}

JNIEXPORT void JNICALL
Java_com_waderaid_abyssalgarden_vr_MainActivity_nativeSetVolume(JNIEnv*, jobject, jfloat vol) {
    std::lock_guard<std::mutex> lock(abyssal::g_mtx);
    if (abyssal::g_engine) abyssal::g_engine->setVolume(vol);
}

} // extern "C"
