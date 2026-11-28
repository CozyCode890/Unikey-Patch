cmake_minimum_required(VERSION 3.20)
project(UnikeyPatch VERSION 0.2.0 LANGUAGES CXX RC)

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
    # Self-contained DLL: no libstdc++/libgcc DLLs next to UniKey.
    add_link_options(-static $<$<CONFIG:Release>:-s>)
endif()

# RC files include version.h
set(CMAKE_RC_FLAGS "${CMAKE_RC_FLAGS} -I${CMAKE_CURRENT_SOURCE_DIR}/src/common")

# ukpatch.dll — loaded by the patched UniKeyNT.exe (extra import entry).
add_library(ukpatch SHARED
    src/common/appconfig.cpp
    src/ukpatch/dllmain.cpp
    src/ukpatch/cli.cpp
    src/ukpatch/agent.cpp
    src/ukpatch/unikey.cpp
    src/ukpatch/ukpatch.rc
)
set_target_properties(ukpatch PROPERTIES PREFIX "" OUTPUT_NAME ukpatch)
target_include_directories(ukpatch PRIVATE src/common src/ukpatch)
target_link_libraries(ukpatch PRIVATE user32 kernel32 shell32 comctl32 comdlg32 advapi32)

# Installed next to UniKeyNT.exe (repository root).
install(TARGETS ukpatch RUNTIME DESTINATION .)
