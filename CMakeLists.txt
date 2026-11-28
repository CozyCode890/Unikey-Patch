cmake_minimum_required(VERSION 3.20)
project(UnikeyPatch VERSION 0.1.0 LANGUAGES CXX RC)

if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Build with a 64-bit Windows toolchain (UniKey 4.6 x64 is the target).")
endif()

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_compile_definitions(UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00)

if(MINGW)
    add_compile_options(-Wall -Wextra -Wno-cast-function-type -Wno-missing-field-initializers)
    # Self-contained executables: no libstdc++/libgcc DLLs next to them.
    add_link_options(-static -municode $<$<CONFIG:Release>:-s>)
endif()

# RC files include version.h
set(CMAKE_RC_FLAGS "${CMAKE_RC_FLAGS} -I${CMAKE_CURRENT_SOURCE_DIR}/src/common")

# Shared code: talking to UniKey + per-app rule storage.
add_library(ukcommon STATIC
    src/common/ukbridge.cpp
    src/common/appconfig.cpp
)
target_include_directories(ukcommon PUBLIC src/common)
target_link_libraries(ukcommon PUBLIC user32 kernel32)

# ukctl — command line (vim / editor integration).
add_executable(ukctl src/ukctl/main.cpp src/ukctl/ukctl.rc)
target_link_libraries(ukctl PRIVATE ukcommon shell32)

# ukapps — background per-app rules + settings window.
add_executable(ukapps WIN32 src/ukapps/main.cpp src/ukapps/ukapps.rc)
target_include_directories(ukapps PRIVATE src/ukapps)
target_link_libraries(ukapps PRIVATE ukcommon comctl32 comdlg32 shell32 advapi32)
set_source_files_properties(src/ukapps/ukapps.rc PROPERTIES
    OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/ukapps/ukapps.manifest;${CMAKE_CURRENT_SOURCE_DIR}/src/ukapps/app.ico")

install(TARGETS ukctl ukapps RUNTIME DESTINATION bin)
