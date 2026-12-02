cmake_minimum_required(VERSION 3.5.0)
project(fishaquarium)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(entry SHARED
    napi_init.cpp
    renderer.cpp
    scene.cpp
    boids.cpp
)

target_link_libraries(entry PUBLIC
    libace_napi.z.so
    libace_ndk.z.so
    libhilog_ndk.z.so
    EGL
    GLESv3
)
