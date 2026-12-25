# Face Morph Lock Fix - SKSE plugin for Skyrim Special Edition (AE 1.6.x / 1.7.x, SE 1.5.97) and Skyrim VR 1.4.15, one DLL.
# Builds against a CommonLibSSE-NG checkout (alandtse/CommonLibVR, 12.1 or newer, which reads Address Library format 5).
cmake_minimum_required(VERSION 3.24.0)
project(FaceMorphLockFix VERSION 1.2.2 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# the shared C runtime (/MD, the Visual C++ Redistributable): a DLL with the C runtime built in takes fiber local
# storage slots, and Windows 7 and 8 have only 128 per process (1.2.1)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

set(COMMONLIB_PATH "" CACHE PATH "Path to an alandtse/CommonLibVR checkout, 12.1 or newer")
if(NOT COMMONLIB_PATH)
	message(FATAL_ERROR "Pass -DCOMMONLIB_PATH=<CommonLibVR checkout> (see README.md, Building)")
endif()

set(ENABLE_SKYRIM_SE ON  CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_AE ON  CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_VR ON  CACHE BOOL "" FORCE)
set(BUILD_TESTS      OFF CACHE BOOL "" FORCE)
add_subdirectory("${COMMONLIB_PATH}" CommonLibSSE EXCLUDE_FROM_ALL)
include("${COMMONLIB_PATH}/cmake/CommonLibSSE.cmake")

add_commonlibsse_plugin(FaceMorphLockFix
	NAME FaceMorphLockFix
	AUTHOR "Dopem"
	VERSION ${PROJECT_VERSION}
	USE_ADDRESS_LIBRARY
	SOURCES src/main.cpp src/Notice.cpp
)
target_precompile_headers(FaceMorphLockFix PRIVATE src/PCH.h)
target_compile_definitions(FaceMorphLockFix PRIVATE SKSE_SUPPORT_XBYAK _SILENCE_ALL_MS_EXT_DEPRECATION_WARNINGS WIN32_LEAN_AND_MEAN NOMINMAX NOGDI UNICODE _UNICODE)
target_compile_options(FaceMorphLockFix PRIVATE /permissive- /Zc:preprocessor /EHsc /utf-8 /W4 /external:W0 /wd4068 /wd4201 /wd4251 /wd4275 /Zi)
# ship a .pdb so crash loggers can name our frames
target_link_options(FaceMorphLockFix PRIVATE /DEBUG /OPT:REF /OPT:ICF)
# no build machine paths in the DLL or the .pdb: source paths relative to the checkout, only the .pdb's file name in the DLL
file(TO_NATIVE_PATH "${CMAKE_SOURCE_DIR}/" FML_SOURCE_DIR)
target_compile_options(FaceMorphLockFix PRIVATE "/d1trimfile:${FML_SOURCE_DIR}")
target_link_options(FaceMorphLockFix PRIVATE "/PDBALTPATH:%_PDB%")
