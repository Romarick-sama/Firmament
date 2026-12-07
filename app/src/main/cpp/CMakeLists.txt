# Bibliothèque native de l'application : cœur C + pont JNI.
# Se compile aussi sur ordinateur (pour tester le pont JNI depuis la JVM) :
#   cmake -S app/src/main/cpp -B build/host-jni && cmake --build build/host-jni
cmake_minimum_required(VERSION 3.22.1)
project(firmament_android C)

add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../../../core ${CMAKE_BINARY_DIR}/core)

add_library(firmament SHARED jni_bridge.c)
target_link_libraries(firmament PRIVATE firmament_core)
target_compile_options(firmament PRIVATE -Wall -O2)
if(ANDROID)
    target_link_libraries(firmament PRIVATE log)
else()
    find_package(JNI REQUIRED)
    target_include_directories(firmament PRIVATE ${JNI_INCLUDE_DIRS})
    if(WIN32)
        set_target_properties(firmament PROPERTIES PREFIX "")   # System.loadLibrary cherche firmament.dll
    endif()
endif()
