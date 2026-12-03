# ---------------------------------------------------------------------------
# PlatformMac.cmake
# macOS (Apple Silicon) build rules.  Mirrors the Linux schema
# (cmake/PlatformLinux.cmake) so every platform stages llama.cpp the same way:
#
#   * llama.cpp is built ONCE (CPU + Metal combined) with GGML_BACKEND_DL +
#     GGML_CPU_ALL_VARIANTS and staged into a SINGLE flat directory:
#       build/deps/install/lib/llamacpp/   (scripts/hodeia.sh deps)
#     Every library — core, every ggml-cpu-<microarch> variant, and the Metal
#     GPU backend — shares one ggml-base ABI and lives in the same folder.
#   * The app links the CORE libs only (llama, llama-common, mtmd, ggml,
#     ggml-base: .dylib).  Metal and every CPU microarch variant are
#     runtime-loadable MODULEs (.so, also on macOS: ggml looks for that name): ggml_backend_load_all() dlopens the best
#     ggml-cpu-<microarch> for the host CPU and auto-detects Metal.
#   * GPU backend on macOS is Metal only (no CUDA / Vulkan), so there is no
#     LLAMA_FORCE_BACKEND option (Linux has one for CPU/CUDA/Vulkan).
#   * Deployment: copy the libraries next to the binary (they find each other
#     through the executable's rpath, @executable_path), ship vec0.so +
#     libomp.dylib, run macdeployqt.  (No patchelf — that is Linux-only.)
#
# NOTE: macOS support is EXPERIMENTAL and the app is NOT yet available for
# macOS.  This file follows the Linux schema but has not been validated on a
# real Apple-Silicon build host — treat the build as untested.
#
# Included by the top-level CMakeLists.txt AFTER HODEIA_PLATFORM_MAC=ON.
# ---------------------------------------------------------------------------

set(HODEIA_PLATFORM_MAC ON)

message(WARNING
  "macOS support is EXPERIMENTAL — the app is not yet available for macOS. "
  "This build path mirrors the (tested) Linux schema but is UNTESTED.")

# ===========================================================================
# A. Shared-library name mapping + library paths
# ===========================================================================
set(_PLAT              "mac")
hodeia_llama_lib(_SHARED_LLAMA llama)
hodeia_llama_lib(_SHARED_LLAMA_COMM llama-common)
hodeia_llama_lib(_SHARED_MTMD mtmd)
hodeia_llama_lib(_SHARED_GGML ggml)
hodeia_llama_lib(_SHARED_GGML_BASE ggml-base)
set(_VECTOREC_EXT      "vec0.so")      # the name SqliteDb loads
set(_STATIC_EXT        ".a")

# Third-party libraries, built and staged by deps/ (scripts/hodeia.sh deps)
set(_MUPDF_LIB         "${HODEIA_DEPS_PREFIX}/lib/libmupdf${_STATIC_EXT}")
set(_MUPDF_THIRD_LIB   "${HODEIA_DEPS_PREFIX}/lib/libmupdf-third${_STATIC_EXT}")
set(_MUPDF_THREADS_LIB "${HODEIA_DEPS_PREFIX}/lib/libmupdf-threads${_STATIC_EXT}")
set(_TESS_LIB          "${HODEIA_DEPS_PREFIX}/lib/libtesseract${_STATIC_EXT}")
set(_LEPTO_LIB         "${HODEIA_DEPS_PREFIX}/lib/libleptonica${_STATIC_EXT}")
# llama.cpp — single flat dir (all backends), mirroring the Linux build.
set(_LLAMA_BASE        "${HODEIA_DEPS_PREFIX}/lib/llamacpp")
set(_SQLITEVEC_LIB     "${HODEIA_DEPS_PREFIX}/lib/sqlitevec/${_VECTOREC_EXT}")

# ===========================================================================
# B. Backend — Metal only (the only GPU backend on macOS)
# ===========================================================================
# There is no CUDA / Vulkan on macOS, so unlike Linux there is no
# LLAMA_FORCE_BACKEND option — the backend set is always "cpu (all variants) +
# metal", and the actual CPU microarch + Metal selection happens at RUNTIME via
# ggml_backend_load_all() (see localbackend.cpp).  The HODEIA_BACKEND_* compile
# definition mirrors Linux and is informational for the app.
set(LLAMA_BACKEND "metal")
message(STATUS "Backend (macOS): metal (combined CPU + Metal build, runtime selection)")

find_library(METAL_FRAMEWORK Metal)
if(METAL_FRAMEWORK)
  message(STATUS "Metal framework found")
else()
  message(WARNING "Metal framework not found — the Metal backend will be unavailable at runtime")
endif()

string(TOUPPER "${LLAMA_BACKEND}" _upper)
add_compile_definitions("HODEIA_BACKEND_${_upper}")

set(_LLAMA_LINK_DIR "${_LLAMA_BASE}")

# --- Link variables consumed by src/CMakeLists.txt ---
# The app links the CORE libs only.  The CPU backend is a runtime-loadable
# MODULE: ggml-base does NOT link any ggml-cpu-* dylib (no such NEEDED entry) —
# instead ggml_backend_load_all() dlopens the best ggml-cpu-<microarch> variant
# at runtime via ggml_backend_score.  This matches the Linux and Windows builds,
# which also link no ggml-cpu-* lib.  (Linking ggml-cpu-x64 here would collide
# with the unversioned module dylib of the same name at deploy.)
set(LLAMA_LINK_LIBS
    ${_LLAMA_LINK_DIR}/${_SHARED_LLAMA_COMM}
    ${_LLAMA_LINK_DIR}/${_SHARED_LLAMA}
    ${_LLAMA_LINK_DIR}/${_SHARED_MTMD}
    ${_LLAMA_LINK_DIR}/${_SHARED_GGML}
    ${_LLAMA_LINK_DIR}/${_SHARED_GGML_BASE})

# ===========================================================================
# B3. In-tree static third-party libs (MuPDF / Tesseract / Leptonica)
#     Linked into HodeiaEngine in src/CMakeLists.txt.  MuPDF embeds its
#     image codecs (libmupdf-third); those of the OCR stack (tesseract ->
#     leptonica) come from Homebrew, macdeployqt bundles their dylibs.
# ===========================================================================
# libmupdf-third is loaded whole (-force_load): it bundles FreeType and
# HarfBuzz, which QtGui also bundles and exports.  Linked member by member,
# some FreeType symbols were taken from QtGui and MuPDF's FreeType called
# into Qt's copy (crash in FT_Load_Glyph, tst_pdfextractor).
set(MUPDF_LIB_TARGETS
    ${_MUPDF_LIB}
    "$<LINK_LIBRARY:WHOLE_ARCHIVE,${_MUPDF_THIRD_LIB}>"
    ${_MUPDF_THREADS_LIB})

find_package(PNG REQUIRED)
find_package(JPEG REQUIRED)
find_package(TIFF REQUIRED)
find_package(ZLIB REQUIRED)
add_library(hodeia_leptonica STATIC IMPORTED)
set_target_properties(hodeia_leptonica PROPERTIES
    IMPORTED_LOCATION "${_LEPTO_LIB}"
    INTERFACE_LINK_LIBRARIES "PNG::PNG;JPEG::JPEG;TIFF::TIFF;ZLIB::ZLIB")
add_library(hodeia_tesseract STATIC IMPORTED)
set_target_properties(hodeia_tesseract PROPERTIES
    IMPORTED_LOCATION "${_TESS_LIB}"
    INTERFACE_LINK_LIBRARIES "hodeia_leptonica")
set(TESS_LEPTO_TARGETS hodeia_tesseract)

# ===========================================================================
# C. Platform-specific system libraries
# ===========================================================================
set(HODEIA_SYSTEM_LIBS ${METAL_FRAMEWORK} m)

# OpenMP (ggml-cpu) — the shared runtime must be shipped alongside the app.
find_package(OpenMP QUIET)
if(OpenMP_CXX_FOUND)
  message(STATUS "OpenMP found")
  get_target_property(_OMP_LIB OpenMP::OpenMP_C LOCATION)
  get_filename_component(_OMP_DIR "${_OMP_LIB}" DIRECTORY)
  # libomp.dylib sits beside libomp.a inside the LLVM prefix/lib/
  set(_OMP_DYLIB "${_OMP_DIR}/libomp.dylib")
else()
  message(STATUS "OpenMP not found — ggml-cpu will run single-threaded")
endif()

# ===========================================================================
# D. POST_BUILD — deployment (requires the Hodeia target to exist)
#    Called from src/CMakeLists.txt after the target is created.
#    Mirrors hodeia_linux_deploy: copy the whole llama.cpp set (core + every
#    CPU variant + Metal) next to the binary, ship vec0.so + libomp.dylib, then
#    macdeployqt.
# ===========================================================================
function(hodeia_mac_deploy TARGET)
  # The executable lives in <app>.app/Contents/MacOS/; assets go next to it.

  # Translations (.qm) are deployed by the Hodeia_deploy_translations target
  # (src/CMakeLists.txt), not here.

  # --- Themes & fonts ---
  add_custom_command(TARGET ${TARGET} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_directory
          ${CMAKE_SOURCE_DIR}/ui/themes $<TARGET_FILE_DIR:${TARGET}>/ui/themes
      COMMENT "Copying themes")
  add_custom_command(TARGET ${TARGET} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_directory
          ${CMAKE_SOURCE_DIR}/Fonts $<TARGET_FILE_DIR:${TARGET}>/Fonts
      COMMENT "Copying fonts")

  # --- Tesseract tessdata ---
  add_custom_command(TARGET ${TARGET} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_directory
          ${CMAKE_SOURCE_DIR}/Resources/tessdata $<TARGET_FILE_DIR:${TARGET}>/tessdata
      COMMENT "Copying tessdata")

  # --- Bundled model tree (Embedders/) ---
  # seedBundledModels() copies this from <exe>/Resources/Models/ into the user's
  # data-dir Models/ on first run (copy-if-missing).  copy_directory keeps
  # rebuilds cheap; the .gguf payloads are large but unchanged.
  # The summarizer (Qwen) is downloaded by the app (ModelDownloader): remove
  # the copy an older build left here, it would be seeded and packaged.
  add_custom_command(TARGET ${TARGET} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E rm -rf
          $<TARGET_FILE_DIR:${TARGET}>/Resources/Models/Summarizers
      COMMAND ${CMAKE_COMMAND} -E copy_directory
          ${CMAKE_SOURCE_DIR}/Resources/Models/Embedders
          $<TARGET_FILE_DIR:${TARGET}>/Resources/Models/Embedders
      COMMENT "Copying bundled model tree")

  # --- llama.cpp libraries (single flat dir, all backends) ---
  # Core (libX.N.dylib) and modules (libggml-cpu-<microarch>.so,
  # libggml-metal.so) next to the binary: ggml looks for the modules there.
  # Their @rpath/libX.N.dylib references resolve through the executable's rpath
  # (@executable_path), so no install_name_tool: it would break their signature.
  file(GLOB _LLAMA_DEPLOY_LIBS "${_LLAMA_LINK_DIR}/*.dylib" "${_LLAMA_LINK_DIR}/*.so")
  add_custom_command(TARGET ${TARGET} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
          ${_LLAMA_DEPLOY_LIBS}
          $<TARGET_FILE_DIR:${TARGET}>
      COMMENT "Copying llama.cpp libraries (CPU variants + Metal + core)")

  # --- sqlite-vec extension ---
  if(EXISTS "${_SQLITEVEC_LIB}")
    add_custom_command(TARGET ${TARGET} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${_SQLITEVEC_LIB}"
            $<TARGET_FILE_DIR:${TARGET}>/${_VECTOREC_EXT}
        COMMENT "Copying sqlite-vec extension")
  else()
    message(WARNING "sqlite-vec ${_VECTOREC_EXT} not found at ${_SQLITEVEC_LIB} — RAG vector search will be unavailable.")
  endif()

  # --- OpenMP runtime ---
  if(OpenMP_CXX_FOUND AND EXISTS "${_OMP_DYLIB}")
    add_custom_command(TARGET ${TARGET} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${_OMP_DYLIB}" $<TARGET_FILE_DIR:${TARGET}>/libomp.dylib
        COMMAND install_name_tool -id @executable_path/libomp.dylib
            $<TARGET_FILE_DIR:${TARGET}>/libomp.dylib
        COMMENT "Copying and fixing libomp.dylib")
  endif()

  # =========================================================================
  # macdeployqt — ships all Qt frameworks, plugins, and resources into the
  # .app bundle so the user gets a standalone, drag-and-drop application.
  # =========================================================================
  find_program(MACDEPLOYQT_EXECUTABLE macdeployqt
      HINTS "${CMAKE_PREFIX_PATH}" "${Qt6_DIR}/../../../bin"
      PATH_SUFFIXES "bin")

  if(MACDEPLOYQT_EXECUTABLE)
    add_custom_command(TARGET ${TARGET} POST_BUILD
        COMMAND ${MACDEPLOYQT_EXECUTABLE}
            $<TARGET_BUNDLE_DIR:${TARGET}>
            -always-overwrite
        COMMENT "Running macdeployqt (shipping Qt frameworks into .app)")
  else()
    message(WARNING "macdeployqt not found — Qt frameworks will NOT be bundled.\n"
      "Set CMAKE_PREFIX_PATH to your Qt installation prefix,\n"
      "or manually run macdeployqt on the built .app.")
  endif()
endfunction()
