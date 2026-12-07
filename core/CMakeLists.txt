# Cœur C de Firmament : bibliothèque partagée utilisée par Android (JNI) et Python (ctypes).
cmake_minimum_required(VERSION 3.18)
project(firmament_core C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_library(firmament_core STATIC
    src/catalog.c
    src/engine.c
    src/frame.c
    src/info.c
    src/util.c
    third_party/astronomy/astronomy.c
)
set_target_properties(firmament_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(firmament_core PUBLIC include third_party/astronomy PRIVATE src)
target_compile_definitions(firmament_core PRIVATE _POSIX_C_SOURCE=200809L _DEFAULT_SOURCE)
if(NOT MSVC)
    target_compile_options(firmament_core PRIVATE -O2 $<$<COMPILE_LANGUAGE:C>:-Wall>)
    set_source_files_properties(third_party/astronomy/astronomy.c PROPERTIES COMPILE_OPTIONS "-w")
endif()
find_library(MATH_LIB m)
find_package(Threads REQUIRED)
target_link_libraries(firmament_core PUBLIC Threads::Threads)
if(MATH_LIB)
    target_link_libraries(firmament_core PUBLIC ${MATH_LIB})
endif()

# Bibliothèque partagée pour Python (pas sur Android : le JNI fournit la sienne).
if(NOT ANDROID AND CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    add_library(firmament SHARED src/export.c)
    target_link_libraries(firmament PRIVATE firmament_core)
    target_include_directories(firmament PRIVATE src)
    if(WIN32)
        set_target_properties(firmament PROPERTIES PREFIX "")   # firmament.dll (MinGW ajoute « lib »)
    endif()
endif()
