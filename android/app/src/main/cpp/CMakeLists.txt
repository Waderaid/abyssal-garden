cmake_minimum_required(VERSION 3.22.1)
project(abyssal_vr LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(OpenXR REQUIRED CONFIG)
find_package(oboe REQUIRED CONFIG)

add_library(native_app_glue STATIC
    ${ANDROID_NDK}/sources/android/native_app_glue/android_native_app_glue.c
)
target_include_directories(native_app_glue PUBLIC
    ${ANDROID_NDK}/sources/android/native_app_glue
)

add_library(abyssal_vr SHARED
    abyssal_world.cpp
    atmos_audio_engine.cpp
    oboe_audio_output.cpp
    vk_renderer.cpp
    xr_engine.cpp
    jni_bridge.cpp
    main.cpp
)

target_include_directories(abyssal_vr PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${ANDROID_NDK}/sources/android/native_app_glue
)

target_compile_definitions(abyssal_vr PRIVATE
    XR_USE_PLATFORM_ANDROID
    XR_USE_GRAPHICS_API_VULKAN
    VK_USE_PLATFORM_ANDROID_KHR
)

target_link_libraries(abyssal_vr PRIVATE
    native_app_glue
    OpenXR::openxr_loader
    oboe::oboe
    vulkan
    android
    log
)

# Preserve ANativeActivity_onCreate entry point for NativeActivity
set_target_properties(abyssal_vr PROPERTIES
    LINK_FLAGS "-u ANativeActivity_onCreate"
)
