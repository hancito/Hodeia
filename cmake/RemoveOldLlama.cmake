# RemoveOldLlama.cmake — remove, next to the binary, the llama.cpp core
# libraries (libX.so.N...) that are not staged any more: after a change of their
# major version they would still be packaged.
#   cmake -DDIR=<binary dir> -DSTAGED=<llama.cpp staging dir> -P RemoveOldLlama.cmake
file(GLOB libs RELATIVE "${DIR}" "${DIR}/libllama*.so.*" "${DIR}/libggml*.so.*" "${DIR}/libmtmd.so.*")
foreach(f IN LISTS libs)
  if(NOT EXISTS "${STAGED}/${f}")
    file(REMOVE "${DIR}/${f}")
  endif()
endforeach()
