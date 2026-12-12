vcpkg_check_linkage(ONLY_STATIC_LIBRARY)

vcpkg_from_github(
    OUT_SOURCE_PATH source_path
    REPO Reddimus/spc-cpp
    REF "v${VERSION}"
    SHA512 11852db0cda3875f8f60fdc64e9cab3263150597898589043555a314d35b590b8545b089b388409f6e7f45ce48f0685df1b1b16862fa7131b23c4cd562114bb8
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
