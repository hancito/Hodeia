cmake_minimum_required(VERSION 3.25)

project(Hodeia VERSION 0.99 LANGUAGES CXX C)

# Release version = numeric project(VERSION) + optional pre-release suffix
# ("rc", "beta"...; empty for a final release).  project(VERSION) only accepts
# digits, and the Windows installer needs the numeric part on its own.
# Shown in the app (About), the installer name and the Arch pkgver/git tag.
set(HODEIA_VERSION_SUFFIX "rc1")
set(HODEIA_VERSION_STRING "${PROJECT_VERSION}${HODEIA_VERSION_SUFFIX}")

# ---------------------------------------------------------------------------
# 1. Parallel build — use all cores by default (override: -DCMAKE_BUILD_PARALLEL_LEVEL=4)
# ---------------------------------------------------------------------------
if(NOT DEFINED CMAKE_BUILD_PARALLEL_LEVEL)
  include(ProcessorCount)
  ProcessorCount(NPROC)
  if(NPROC GREATER 0)
    set(CMAKE_BUILD_PARALLEL_LEVEL ${NPROC} CACHE STRING "Build parallelism" FORCE)
    message(STATUS "Build parallelism: ${NPROC} cores")
  endif()
endif()

# ---------------------------------------------------------------------------
# 2. Compiler flags (warnings, optimisation, LTO, C++23)
# ---------------------------------------------------------------------------
include(cmake/CompilerFlags.cmake)

# ---------------------------------------------------------------------------
# 3. Platform detection + per-platform routing
#    Each cmake/Platform<OS>.cmake file sets its own link variables
#    (_MUPDF_LIB*, _TESS_LIB, _LEPTO_LIB, _SQLITEVEC_LIB, MUPDF_LIB_TARGETS,
#     HODEIA_SYSTEM_LIBS, LLAMA_LINK_LIBS, _LLAMA_LINK_DIR, etc.).
# ---------------------------------------------------------------------------
# Third-party libraries: built by deps/ into <HODEIA_DEPS_DIR>/install (and
# vcpkg/installed on Windows).
set(HODEIA_DEPS_DIR "${CMAKE_SOURCE_DIR}/build/deps" CACHE PATH "Third-party build folder")
get_filename_component(HODEIA_DEPS_PREFIX "${HODEIA_DEPS_DIR}/install" ABSOLUTE)
set(_required "")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(_hodeia "scripts/hodeia.sh")
  set(_required lib/llamacpp/libllama.so.[0-9] lib/libmupdf.a lib/libtesseract.a
      lib/libleptonica.a lib/sqlitevec/vec0.so src/sqlite3/sqlite3.c)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  set(_hodeia "scripts/hodeia.sh")
  set(_required lib/llamacpp/libllama.[0-9].dylib lib/libmupdf.a lib/libtesseract.a
      lib/libleptonica.a lib/sqlitevec/vec0.so src/sqlite3/sqlite3.c)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Windows")
  set(_hodeia "scripts/hodeia.ps1")
  set(_required lib/llamacpp/llama.dll lib/sqlitevec/vec0.dll src/sqlite3/sqlite3.c
      ../vcpkg/installed/x64-windows/include/mupdf/fitz.h
      ../vcpkg/installed/x64-windows/include/tesseract/baseapi.h)
endif()
# The name llama.cpp's core libraries have (libX.so.N, libX.N.dylib).
function(hodeia_llama_lib out name)
  file(GLOB found "${HODEIA_DEPS_PREFIX}/lib/llamacpp/lib${name}.so.[0-9]*"
      "${HODEIA_DEPS_PREFIX}/lib/llamacpp/lib${name}.[0-9]*.dylib")
  list(LENGTH found n)
  if(NOT n EQUAL 1)
    message(FATAL_ERROR "llama.cpp: one lib${name} expected, found: ${found}")
  endif()
  get_filename_component(found "${found}" NAME)
  set(${out} "${found}" PARENT_SCOPE)
endfunction()

foreach(_f IN LISTS _required)
  file(GLOB _found "${HODEIA_DEPS_PREFIX}/${_f}")
  if(NOT _found)
    message(FATAL_ERROR "Dependency missing: ${HODEIA_DEPS_PREFIX}/${_f}\nRun: ${_hodeia} deps")
  endif()
endforeach()

set(HODEIA_PLATFORM_LINUX OFF)
set(HODEIA_PLATFORM_WIN   OFF)
set(HODEIA_PLATFORM_MAC   OFF)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  include(cmake/PlatformLinux.cmake)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Windows")
  include(cmake/PlatformWindows.cmake)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  # macOS is EXPERIMENTAL — the app is not yet available for macOS, and this
  # build path (which mirrors the Linux schema) is untested.  See
  # cmake/PlatformMac.cmake for the warning.
  include(cmake/PlatformMac.cmake)
else()
  message(FATAL_ERROR "Unsupported platform: ${CMAKE_SYSTEM_NAME}")
endif()

# ---------------------------------------------------------------------------
# 4. Qt6 — project setup
#    On Windows this resolves the MSVC build of Qt from the Qt installer
#    (point CMAKE_PREFIX_PATH at it, e.g. C:/Qt/6.x.x/msvc2022_64).
#    Native MSVC + vcpkg — see cmake/PlatformWindows.cmake.
# ---------------------------------------------------------------------------
find_package(Qt6 REQUIRED COMPONENTS Concurrent Network Quick QuickControls2 QuickEffects LinguistTools)
qt_standard_project_setup(REQUIRES 6.10)

# ---------------------------------------------------------------------------
# 5. Common include directories (platform-independent third-party includes)
# ---------------------------------------------------------------------------
set(EXTERNAL_INC  ${HODEIA_DEPS_PREFIX}/include)
set(SQLITE_SRC    ${HODEIA_DEPS_PREFIX}/src/sqlite3)
set(LLAMA_INC     ${EXTERNAL_INC}/llamacpp)
set(SQLITEVEC_INC ${EXTERNAL_INC}/SqliteVec)
set(MUPDF_INC     ${EXTERNAL_INC}/mupdf)
set(TESS_INC      ${EXTERNAL_INC}/tesseract)
if(HODEIA_PLATFORM_WIN)
  set(MUPDF_INC   ${_VCPKG_INSTALLED}/include)
  set(TESS_INC    ${_VCPKG_INSTALLED}/include)
endif()

# ---------------------------------------------------------------------------
# 6. Core targets (HodeiaEngine static lib + Hodeia executable)
# ---------------------------------------------------------------------------
add_subdirectory(src)

# ---------------------------------------------------------------------------
# 6b. Unit tests (QtTest + CTest) — on by default in Debug builds only, so the
#     packaging builds (Release) are unchanged.  Run: ctest --test-dir <build>
# ---------------------------------------------------------------------------
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(_HODEIA_TESTS_DEFAULT ON)
else()
  set(_HODEIA_TESTS_DEFAULT OFF)
endif()
option(HODEIA_BUILD_TESTS "Build the unit tests" ${_HODEIA_TESTS_DEFAULT})
if(HODEIA_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

# ---------------------------------------------------------------------------
# 7. Install
#    Linux: full install tree (/opt/hodeia) + DEB/RPM packages via CPack.
# ---------------------------------------------------------------------------
if(HODEIA_PLATFORM_LINUX)
  include(cmake/PackagingLinux.cmake)
else()
  install(TARGETS Hodeia
      BUNDLE DESTINATION .
      LIBRARY DESTINATION ${CMAKE_INSTALL_BINDIR}
      RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  )
endif()
