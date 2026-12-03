# ---------------------------------------------------------------------------
# Third-party dependencies of Hodeia: fetched at the versions pinned in
# versions.cmake, built portable (no -march=native, every llama.cpp CPU
# variant) and staged into <HODEIA_DEPS_DIR>/install.
#
#   scripts/hodeia.sh deps            (or: cmake -S deps -B build/deps/work)
#
# Independent from the app's project: it is configured and built on its own.
# One target per dependency (llama, mupdf, leptonica, tesseract, sqlite,
# sqlitevec).  Windows: MuPDF, Tesseract and Leptonica come from vcpkg (target
# vcpkg, into <HODEIA_DEPS_DIR>/vcpkg/installed), MuPDF and Tesseract from the
# sources fetched here.  -DHODEIA_SOURCE_<NAME>=<dir> builds a local source tree instead.
# ---------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.25)
project(HodeiaDeps LANGUAGES C CXX)
if(NOT CMAKE_SYSTEM_NAME MATCHES "^(Linux|Windows|Darwin)$")
  message(FATAL_ERROR "deps/ supports Linux, Windows and macOS only")
endif()
if(WIN32 AND NOT MSVC)
  message(FATAL_ERROR "Windows: MSVC is required (run through scripts/hodeia.ps1)")
endif()

include(ExternalProject)
include(versions.cmake)

set(HODEIA_DEPS_DIR "${CMAKE_SOURCE_DIR}/../build/deps" CACHE PATH "Sources, build trees and staged files")
set(HODEIA_BACKENDS "auto" CACHE STRING "llama.cpp backends: auto, or a list of cpu,vulkan,cuda,metal")
# For packages built for one machine (package/arch): no CPU variants, and the
# instruction sets passed in HODEIA_LLAMA_ARGS.
option(HODEIA_CPU_VARIANTS "Every llama.cpp CPU variant, picked at runtime" ON)
set(HODEIA_LLAMA_ARGS "" CACHE STRING "More CMake options for llama.cpp (;-list)")
option(HODEIA_SQLITEVEC_AVX "AVX2 kernels in sqlite-vec (Linux x86-64)" ON)
get_filename_component(_root "${HODEIA_DEPS_DIR}" ABSOLUTE)
set(_prefix "${_root}/install")
cmake_host_system_information(RESULT _jobs QUERY NUMBER_OF_LOGICAL_CORES)

# --- Backends ----------------------------------------------------------------
# auto: whatever the machine can build.  Asked for by name: required.
string(REPLACE "," ";" _backends "${HODEIA_BACKENDS}")
foreach(b IN LISTS _backends)
  if(NOT b MATCHES "^(auto|cpu|vulkan|cuda|metal)$")
    message(FATAL_ERROR "Unknown backend '${b}' (auto, cpu, vulkan, cuda, metal)")
  endif()
  if((APPLE AND b MATCHES "^(vulkan|cuda)$") OR (NOT APPLE AND b STREQUAL "metal"))
    message(FATAL_ERROR "Backend '${b}' is not available on ${CMAKE_SYSTEM_NAME}")
  endif()
endforeach()

find_program(GLSLC glslc HINTS ENV VULKAN_SDK PATH_SUFFIXES bin)
find_path(VULKAN_HEADERS vulkan/vulkan.h HINTS ENV VULKAN_SDK PATH_SUFFIXES include)
# Not cached: installing CUDA later must be noticed.
unset(_nvcc)
if(DEFINED ENV{CUDACXX})
  file(TO_CMAKE_PATH "$ENV{CUDACXX}" _nvcc)
else()
  file(TO_CMAKE_PATH "$ENV{CUDA_PATH}/bin" _cuda_bin)
  find_program(_nvcc nvcc HINTS "${_cuda_bin}" PATHS /opt/cuda/bin /usr/local/cuda/bin NO_CACHE)
endif()

set(VULKAN OFF)
set(CUDA OFF)
set(METAL OFF)
if(APPLE)
  if("metal" IN_LIST _backends OR "auto" IN_LIST _backends)
    set(METAL ON)
  endif()
else()
if("vulkan" IN_LIST _backends OR "auto" IN_LIST _backends)
  if(GLSLC AND VULKAN_HEADERS)
    set(VULKAN ON)
  elseif("vulkan" IN_LIST _backends)
    message(FATAL_ERROR "Vulkan backend requested, but glslc or the Vulkan headers are missing")
  else()
    message(WARNING "glslc or the Vulkan headers are missing: no Vulkan backend")
  endif()
endif()
if("cuda" IN_LIST _backends OR "auto" IN_LIST _backends)
  if(_nvcc)
    set(CUDA ON)
  elseif("cuda" IN_LIST _backends)
    message(FATAL_ERROR "CUDA backend requested, but nvcc was not found (CUDACXX, CUDA_PATH, PATH, /opt/cuda)")
  else()
    message(WARNING "nvcc not found: no CUDA backend")
  endif()
endif()
endif()
message(STATUS "llama.cpp backends: cpu, vulkan=${VULKAN}, cuda=${CUDA}, metal=${METAL}")

# --- Helpers -----------------------------------------------------------------
# hodeia_source(<name> <VAR prefix> [SUBMODULES]): sets <name>_SRC, <name>_BUILD
# and <name>_DOWNLOAD (the ExternalProject arguments).
function(hodeia_source name var)
  set(build "${_root}/work/${name}-build")
  if(HODEIA_SOURCE_${var})
    set(src "${HODEIA_SOURCE_${var}}")
    # A local tree may change at any time: always look at it again.
    set(download DOWNLOAD_COMMAND "" BUILD_ALWAYS ON)
  else()
    set(src "${_root}/src/${name}")
    set(submodules OFF)
    if("SUBMODULES" IN_LIST ARGN)
      set(submodules ON)
    endif()
    set(download DOWNLOAD_COMMAND ${CMAKE_COMMAND} -DURL=${${var}_URL} -DTAG=${${var}_TAG}
        -DCOMMIT=${${var}_COMMIT} -DDIR=${src} -DBUILD=${build} -DSUBMODULES=${submodules}
        -P ${CMAKE_SOURCE_DIR}/fetch.cmake)
  endif()
  set(${name}_SRC "${src}" PARENT_SCOPE)
  set(${name}_BUILD "${build}" PARENT_SCOPE)
  # BUILD_IN_SOURCE is not used: MuPDF's make runs with -C.
  set(${name}_DOWNLOAD SOURCE_DIR "${src}" BINARY_DIR "${build}" ${download}
      PREFIX "${_root}/work/${name}" UPDATE_COMMAND "" PATCH_COMMAND ""
      # Console pool: one dependency compiles at a time, with every core.
      USES_TERMINAL_DOWNLOAD ON USES_TERMINAL_CONFIGURE ON USES_TERMINAL_BUILD ON PARENT_SCOPE)
endfunction()

# Staging runs again when its recipe changes.
function(hodeia_stage name)
  ExternalProject_Add_Step(${name} stage
      COMMAND ${CMAKE_COMMAND} -DDEP=${name} -DSRC=${${name}_SRC} -DBUILD=${${name}_BUILD}
          -DPREFIX=${_prefix} -DCUDA=${CUDA} -DVULKAN=${VULKAN}
          -DMETAL=${METAL} -DWIN=${WIN32} -DMAC=${APPLE} -DCPU_VARIANTS=${HODEIA_CPU_VARIANTS}
          -DEXT=${CMAKE_SHARED_MODULE_SUFFIX} -P ${CMAKE_SOURCE_DIR}/stage.cmake
      DEPENDEES install
      DEPENDS ${CMAKE_SOURCE_DIR}/stage.cmake)
endfunction()

set(_ninja_build BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> -j${_jobs})

# --- SQLite (compiled into the app) --------------------------------------------
if(NOT SQLITE_VERSION MATCHES "^([0-9]+)\\.([0-9]+)\\.([0-9]+)$")
  message(FATAL_ERROR "SQLITE_VERSION: unexpected '${SQLITE_VERSION}'")
endif()
math(EXPR _sqlite_num "${CMAKE_MATCH_1}*1000000 + ${CMAKE_MATCH_2}*10000 + ${CMAKE_MATCH_3}*100")
if(HODEIA_SOURCE_SQLITE)
  set(sqlite_SRC "${HODEIA_SOURCE_SQLITE}")
  set(_sqlite_download DOWNLOAD_COMMAND "" BUILD_ALWAYS ON)
else()
  set(sqlite_SRC "${_root}/src/sqlite")
  set(_sqlite_download
      URL https://www.sqlite.org/${SQLITE_YEAR}/sqlite-amalgamation-${_sqlite_num}.zip
      URL_HASH SHA3_256=${SQLITE_SHA3}
      DOWNLOAD_EXTRACT_TIMESTAMP OFF)
endif()
ExternalProject_Add(sqlite ${_sqlite_download}
    SOURCE_DIR "${sqlite_SRC}" PREFIX "${_root}/work/sqlite"
    UPDATE_COMMAND "" CONFIGURE_COMMAND "" BUILD_COMMAND "" INSTALL_COMMAND "")
hodeia_stage(sqlite)

# --- sqlite-vec (loadable extension) -------------------------------------------
hodeia_source(sqlitevec SQLITEVEC)
ExternalProject_Add(sqlitevec ${sqlitevec_DOWNLOAD}
    DEPENDS sqlite
    CONFIGURE_COMMAND ${CMAKE_COMMAND} -S ${CMAKE_SOURCE_DIR}/sqlitevec -B <BINARY_DIR> -G Ninja
        -DCMAKE_BUILD_TYPE=Release
        -DSQLITEVEC_SRC=${sqlitevec_SRC} -DSQLITEVEC_COMMIT=${SQLITEVEC_COMMIT}
        -DSQLITE_INC=${_prefix}/include/Sqlite3 -DSQLITEVEC_AVX=${HODEIA_SQLITEVEC_AVX}
    ${_ninja_build} INSTALL_COMMAND "")
hodeia_stage(sqlitevec)

if(NOT WIN32)
# --- Leptonica (static) --------------------------------------------------------
hodeia_source(leptonica LEPTONICA)
ExternalProject_Add(leptonica ${leptonica_DOWNLOAD}
    CONFIGURE_COMMAND ${CMAKE_COMMAND} -S <SOURCE_DIR> -B <BINARY_DIR> -G Ninja
        -DCMAKE_BUILD_TYPE=Release
        -DCMAKE_POLICY_VERSION_MINIMUM=3.5
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON
        -DBUILD_SHARED_LIBS=OFF
        -DBUILD_PROG=OFF
        -DENABLE_PNG=ON -DENABLE_JPEG=ON -DENABLE_TIFF=ON -DENABLE_ZLIB=ON
        -DENABLE_GIF=OFF -DENABLE_WEBP=OFF -DENABLE_OPENJPEG=OFF
    # Tesseract consumes Leptonica from its build tree.
    COMMAND ${CMAKE_COMMAND} -DCONFIG=<BINARY_DIR>/LeptonicaConfig.cmake
        "-DDIRS=<BINARY_DIR>/src|<SOURCE_DIR>/src" -P ${CMAKE_SOURCE_DIR}/leptonica-config.cmake
    ${_ninja_build} INSTALL_COMMAND "")
hodeia_stage(leptonica)

# --- Tesseract (static, LSTM only) ---------------------------------------------
# -DDISABLED_LEGACY_ENGINE=1 must also be a compile definition: the CMake option
# only drops the legacy sources, the #ifndef guards need the macro.
hodeia_source(tesseract TESSERACT)
ExternalProject_Add(tesseract ${tesseract_DOWNLOAD}
    DEPENDS leptonica
    CONFIGURE_COMMAND ${CMAKE_COMMAND} -S <SOURCE_DIR> -B <BINARY_DIR> -G Ninja
        -DCMAKE_BUILD_TYPE=Release
        -DCMAKE_POLICY_VERSION_MINIMUM=3.5
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON
        -DBUILD_SHARED_LIBS=OFF
        -DBUILD_TRAINING_TOOLS=OFF
        -DBUILD_TESTS=OFF
        -DDISABLED_LEGACY_ENGINE=ON
        -DDISABLE_TIFF=ON -DDISABLE_ARCHIVE=ON -DDISABLE_CURL=ON
        -DGRAPHICS_DISABLED=ON
        -DENABLE_NATIVE=OFF
        -DLeptonica_DIR=${leptonica_BUILD}
        "-DCMAKE_CXX_FLAGS=$ENV{CXXFLAGS} -DDISABLED_LEGACY_ENGINE=1"
    ${_ninja_build} INSTALL_COMMAND "")
hodeia_stage(tesseract)

# --- MuPDF (static) ------------------------------------------------------------
# libmupdf-threads.a is not part of `libs` (it normally comes with `tools`).
# `make` from a Makefile generator would inherit MAKEFLAGS: the superbuild uses Ninja.
hodeia_source(mupdf MUPDF SUBMODULES)
ExternalProject_Add(mupdf ${mupdf_DOWNLOAD}
    CONFIGURE_COMMAND ""
    BUILD_COMMAND make -C <SOURCE_DIR> -j${_jobs} libs libmupdf-threads
        build=release HAVE_X11=no HAVE_GLFW=no HAVE_GLUT=no
    INSTALL_COMMAND "")
hodeia_stage(mupdf)

else()
# --- MuPDF, Tesseract, Leptonica, Vulkan loader (vcpkg) --------------------------
# MuPDF and Tesseract: fetched only, built by the overlay ports.
set(VCPKG_ROOT "" CACHE PATH "vcpkg checkout (with vcpkg.exe)")
if(NOT EXISTS "${VCPKG_ROOT}/vcpkg.exe")
  message(FATAL_ERROR "vcpkg.exe not found in '${VCPKG_ROOT}' (hodeia.ps1 --vcpkg <dir>)")
endif()
hodeia_source(mupdf MUPDF SUBMODULES)
ExternalProject_Add(mupdf ${mupdf_DOWNLOAD}
    CONFIGURE_COMMAND "" BUILD_COMMAND "" INSTALL_COMMAND "")
hodeia_source(tesseract TESSERACT)
ExternalProject_Add(tesseract ${tesseract_DOWNLOAD}
    CONFIGURE_COMMAND "" BUILD_COMMAND "" INSTALL_COMMAND "")
# Always run: vcpkg itself decides what is up to date.  Its build trees stay in
# the vcpkg checkout (short paths).
set(_vcpkg_dir "${_root}/vcpkg")
add_custom_target(vcpkg ALL
    COMMAND ${CMAKE_COMMAND} -DMUPDF=${mupdf_SRC} -DTESSERACT=${tesseract_SRC}
        -DOUT=${_vcpkg_dir}/ports -P ${CMAKE_SOURCE_DIR}/vcpkg/prepare.cmake
    COMMAND ${VCPKG_ROOT}/vcpkg.exe install --triplet x64-windows --clean-after-build
        --vcpkg-root=${VCPKG_ROOT}
        --x-manifest-root=${CMAKE_SOURCE_DIR}/vcpkg
        --x-install-root=${_vcpkg_dir}/installed
        --overlay-ports=${_vcpkg_dir}/ports
    USES_TERMINAL VERBATIM)
add_dependencies(vcpkg mupdf tesseract)
endif()

# --- llama.cpp (every CPU variant + GPU backends) --------------------------------
# One combined build: every backend shares one ggml-base ABI.  GGML_BACKEND_DL:
# backends are modules, found at runtime next to the executable.
# GGML_NATIVE=OFF: for CUDA, llama.cpp's full list of GPU architectures.
set(_llama_args -DGGML_VULKAN=${VULKAN} -DGGML_CUDA=${CUDA})
# macOS: ggml's own thread pool, no libomp to ship.
if(APPLE)
  # ggml-metal.cpp (llama.cpp 1.1.0) uses std::unique_ptr without including
  # <memory>: Apple's libc++ pulls it in, Homebrew LLVM's (used by
  # scripts/hodeia.sh on macOS) does not.
  set(_llama_args -DGGML_METAL=${METAL} -DGGML_BLAS=OFF -DGGML_OPENMP=OFF
      "-DCMAKE_CXX_FLAGS=-include memory")
endif()
set(_llama_targets --target llama --target mtmd --target llama-common --target ggml)
if(VULKAN)
  list(APPEND _llama_targets --target ggml-vulkan)
endif()
if(METAL)
  list(APPEND _llama_targets --target ggml-metal)
endif()
if(NOT HODEIA_CPU_VARIANTS)
  list(APPEND _llama_targets --target ggml-cpu)
endif()
if(CUDA)
  list(APPEND _llama_targets --target ggml-cuda)
  list(APPEND _llama_args -DCMAKE_CUDA_COMPILER=${_nvcc})
  if(DEFINED ENV{NVCC_CCBIN})
    list(APPEND _llama_args -DCMAKE_CUDA_HOST_COMPILER=$ENV{NVCC_CCBIN})
  endif()
endif()
# sccache for C and C++ only, never nvcc.
find_program(SCCACHE sccache)
if(SCCACHE)
  list(APPEND _llama_args -DCMAKE_C_COMPILER_LAUNCHER=${SCCACHE} -DCMAKE_CXX_COMPILER_LAUNCHER=${SCCACHE})
endif()
hodeia_source(llama LLAMA)
ExternalProject_Add(llama ${llama_DOWNLOAD}
    CONFIGURE_COMMAND ${CMAKE_COMMAND} -S <SOURCE_DIR> -B <BINARY_DIR> -G Ninja
        -DCMAKE_BUILD_TYPE=Release
        -DBUILD_SHARED_LIBS=ON
        -DLLAMA_BUILD_COMMON=ON
        -DLLAMA_BUILD_MTMD=ON
        -DLLAMA_BUILD_TESTS=OFF
        -DLLAMA_BUILD_EXAMPLES=OFF
        -DLLAMA_BUILD_SERVER=OFF
        -DLLAMA_CURL=OFF
        -DLLAMA_OPENSSL=OFF
        -DGGML_BACKEND_DL=ON
        -DGGML_NATIVE=OFF
        -DGGML_CPU_ALL_VARIANTS=${HODEIA_CPU_VARIANTS}
        ${_llama_args} ${HODEIA_LLAMA_ARGS}
    ${_ninja_build} ${_llama_targets} INSTALL_COMMAND "")
hodeia_stage(llama)
