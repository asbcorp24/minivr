cmake_minimum_required(VERSION 3.22.1)
project(minivr_quest LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(OpenXR REQUIRED CONFIG)

add_library(android_native_app_glue STATIC
    ${CMAKE_ANDROID_NDK}/sources/android/native_app_glue/android_native_app_glue.c)
target_include_directories(android_native_app_glue PUBLIC
    ${CMAKE_ANDROID_NDK}/sources/android/native_app_glue)

add_library(minivr_quest SHARED main.cpp)
target_compile_definitions(minivr_quest PRIVATE XR_USE_PLATFORM_ANDROID XR_USE_GRAPHICS_API_OPENGL_ES)
target_include_directories(minivr_quest PRIVATE
    ${CMAKE_ANDROID_NDK}/sources/android/native_app_glue)
target_link_libraries(minivr_quest PRIVATE
    OpenXR::openxr_loader android_native_app_glue EGL GLESv3 jnigraphics android log)
