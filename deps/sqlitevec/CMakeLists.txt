# sqlite-vec loadable extension (vec0), against the pinned SQLite headers.
#   -DSQLITEVEC_SRC=<checkout>  -DSQLITE_INC=<dir of sqlite3ext.h>
cmake_minimum_required(VERSION 3.25)
project(sqlitevec LANGUAGES C)

# Upstream's Makefile fills the header with envsubst.
file(READ "${SQLITEVEC_SRC}/VERSION" VERSION)
string(STRIP "${VERSION}" VERSION)
string(REGEX MATCH "^([0-9]+)\\.([0-9]+)\\.([0-9]+)" _ "${VERSION}")
set(VERSION_MAJOR ${CMAKE_MATCH_1})
set(VERSION_MINOR ${CMAKE_MATCH_2})
set(VERSION_PATCH ${CMAKE_MATCH_3})
set(SOURCE "${SQLITEVEC_COMMIT}")
set(DATE "")   # reproducible
configure_file("${SQLITEVEC_SRC}/sqlite-vec.h.tmpl" "${CMAKE_BINARY_DIR}/sqlite-vec.h")

add_library(vec0 MODULE "${SQLITEVEC_SRC}/sqlite-vec.c")
target_include_directories(vec0 PRIVATE "${CMAKE_BINARY_DIR}" "${SQLITE_INC}")
set_target_properties(vec0 PROPERTIES PREFIX "")
if(NOT MSVC)
  target_compile_options(vec0 PRIVATE -O3)
  target_link_libraries(vec0 PRIVATE m)
endif()
# Upstream's Linux default.  The AVX2 code is not guarded at runtime.
option(SQLITEVEC_AVX "Build the AVX2 kernels" ON)
if(SQLITEVEC_AVX AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64")
  target_compile_options(vec0 PRIVATE -mavx -mavx2)
  target_compile_definitions(vec0 PRIVATE SQLITE_VEC_ENABLE_AVX)
elseif(APPLE AND CMAKE_SYSTEM_PROCESSOR STREQUAL "arm64")
  # Upstream's flags too.
  target_compile_options(vec0 PRIVATE -mcpu=apple-m1)
  target_compile_definitions(vec0 PRIVATE SQLITE_VEC_ENABLE_NEON)
endif()
