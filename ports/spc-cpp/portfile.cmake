vcpkg_check_linkage(ONLY_STATIC_LIBRARY)

vcpkg_from_github(
    OUT_SOURCE_PATH source_path
    REPO Reddimus/spc-cpp
    REF "v${VERSION}"
    SHA512 7dc1b9d6aa43d898ff7355b049dce93a254c11c959f4633919fe60a6244b2a46f97558c34800b5543d4795a995fa72ca116473f71d0cfbe12a24c7f7aa095c84
)
vcpkg_from_github(
    OUT_SOURCE_PATH glaze_path
    REPO stephenberry/glaze
    REF v9.1.0
    SHA512 220c4648ffe06959f3a524df632f972c92c5cf419edf5e71b17201b49bda339730cb3c33b8d07b042c4e7917c1d221d212e7ca640dc1f666acf8b4138a6e3f7d
)

vcpkg_cmake_configure(
    SOURCE_PATH "${source_path}"
    OPTIONS
        "-DFETCHCONTENT_SOURCE_DIR_GLAZE=${glaze_path}"
        -DSPC_BUILD_TESTS=OFF
        -DSPC_BUILD_EXAMPLES=OFF
)
vcpkg_cmake_install()
vcpkg_cmake_config_fixup(CONFIG_PATH lib/cmake/spc)
file(INSTALL "${CMAKE_CURRENT_LIST_DIR}/usage" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}")

set(licenses "${CURRENT_PACKAGES_DIR}/share/licenses/${PORT}")
vcpkg_install_copyright(FILE_LIST "${licenses}/LICENSE" "${licenses}/glaze-LICENSE")
file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include" "${CURRENT_PACKAGES_DIR}/debug/share"
                    "${CURRENT_PACKAGES_DIR}/share/licenses")
