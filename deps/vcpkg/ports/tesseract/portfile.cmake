# Overlay port: build Tesseract from the sources fetched by deps/, at the
# version pinned in deps/versions.cmake (vcpkg's own port lags behind it).
#
# From the stock port (5.5.4), without what Hodeia does not use: curl,
# libarchive, the training tools and the command-line program.  deps/vcpkg/
# prepare.cmake writes source-stamp.cmake: the checkout to build, and its state
# (part of the package ABI).
include("${CMAKE_CURRENT_LIST_DIR}/source-stamp.cmake")

if(NOT EXISTS "${TESSERACT_LOCAL_SOURCE}/include/tesseract/baseapi.h")
  message(FATAL_ERROR "Tesseract sources not found in ${TESSERACT_LOCAL_SOURCE}")
endif()

# Build from a patched copy: never write into the checkout.
set(SOURCE_PATH "${CURRENT_BUILDTREES_DIR}/src/tesseract")
file(REMOVE_RECURSE "${SOURCE_PATH}")
file(COPY "${TESSERACT_LOCAL_SOURCE}/" DESTINATION "${SOURCE_PATH}" PATTERN ".git" EXCLUDE)
vcpkg_apply_patches(
    SOURCE_PATH "${SOURCE_PATH}"
    PATCHES fix-link-include-path.patch
)

vcpkg_find_acquire_program(PKGCONFIG)

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        -DBUILD_TRAINING_TOOLS=OFF
        -DDISABLE_CURL=ON
        -DDISABLE_ARCHIVE=ON
        -DENABLE_NATIVE=OFF
        -DCMAKE_REQUIRE_FIND_PACKAGE_Leptonica=ON
        -DCMAKE_DISABLE_FIND_PACKAGE_OpenCL=ON
        -DLeptonica_DIR=YES
        -DLEPT_TIFF_RESULT=ON
        "-DPKG_CONFIG_EXECUTABLE=${PKGCONFIG}"
    MAYBE_UNUSED_VARIABLES
        CMAKE_DISABLE_FIND_PACKAGE_OpenCL
)

vcpkg_cmake_install()
vcpkg_copy_pdbs()
vcpkg_cmake_config_fixup(CONFIG_PATH lib/cmake/tesseract)
vcpkg_fixup_pkgconfig()

# The command-line program is built with the library.
file(REMOVE
    "${CURRENT_PACKAGES_DIR}/bin/tesseract.exe"
    "${CURRENT_PACKAGES_DIR}/bin/tesseract.pdb"
    "${CURRENT_PACKAGES_DIR}/debug/bin/tesseract.exe"
    "${CURRENT_PACKAGES_DIR}/debug/bin/tesseract.pdb")

file(REMOVE_RECURSE
    "${CURRENT_PACKAGES_DIR}/debug/include"
    "${CURRENT_PACKAGES_DIR}/debug/share")

vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")
