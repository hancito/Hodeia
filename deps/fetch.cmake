# fetch.cmake — fetch a pinned git tag (shallow) and check its commit.
#   cmake -DURL= -DTAG= -DCOMMIT= -DDIR= -DBUILD= [-DSUBMODULES=ON] -P fetch.cmake
# A source tree on another commit is replaced, and its build tree removed.
find_program(GIT git REQUIRED)

function(git)
  execute_process(COMMAND ${GIT} -C "${DIR}" ${ARGN} RESULT_VARIABLE code)
  if(NOT code EQUAL 0)
    string(JOIN " " cmd ${ARGN})
    message(FATAL_ERROR "git ${cmd} failed in ${DIR}")
  endif()
endfunction()

set(head "")
if(EXISTS "${DIR}/.git")
  execute_process(COMMAND ${GIT} -C "${DIR}" rev-parse HEAD
      OUTPUT_VARIABLE head OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
endif()

if(NOT head STREQUAL COMMIT)
  file(REMOVE_RECURSE "${DIR}" "${BUILD}")
  # ExternalProject runs the next steps from the build dir: keep it.
  file(MAKE_DIRECTORY "${DIR}" "${BUILD}")
  git(init -q)
  # Same bytes on every platform.
  git(config core.autocrlf false)
  git(config core.longpaths true)
  git(remote add origin ${URL})
  git(fetch -q --depth 1 origin refs/tags/${TAG}:refs/tags/${TAG})
  execute_process(COMMAND ${GIT} -C "${DIR}" rev-parse "${TAG}^{commit}"
      OUTPUT_VARIABLE got OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(NOT got STREQUAL COMMIT)
    message(FATAL_ERROR "${URL}: tag ${TAG} is ${got}, expected ${COMMIT} (deps/versions.cmake)")
  endif()
  git(-c advice.detachedHead=false checkout -q ${COMMIT})
endif()
if(SUBMODULES)
  git(submodule update --init --depth 1)
endif()
