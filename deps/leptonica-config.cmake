# Point LeptonicaConfig.cmake (which names the install prefix) at the build and
# source headers.  DIRS: '|'-separated.
string(REPLACE "|" ";" DIRS "${DIRS}")
file(READ "${CONFIG}" text)
string(REGEX REPLACE "set\\(Leptonica_INCLUDE_DIRS[^\n]*" "set(Leptonica_INCLUDE_DIRS \"${DIRS}\")" text "${text}")
file(WRITE "${CONFIG}" "${text}")
