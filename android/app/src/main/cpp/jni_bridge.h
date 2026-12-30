#pragma once

#include "xr_engine.h"
#include <jni.h>

namespace abyssal {

void registerJniEngine(JavaVM* vm, jobject activity, XrEngine* engine);
void unregisterJniEngine();

} // namespace abyssal
