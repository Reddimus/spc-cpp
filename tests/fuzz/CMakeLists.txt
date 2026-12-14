# Built only with SPC_BUILD_FUZZERS=ON (requires Clang with libFuzzer). Never installed.
foreach(name arcgis categorical_map day4_8)
    add_executable(spc_fuzz_${name} fuzz_${name}.cpp)
    spc_set_warnings(spc_fuzz_${name})
    target_link_libraries(spc_fuzz_${name} PRIVATE spc::spc_models)
    target_compile_options(spc_fuzz_${name} PRIVATE -fsanitize=fuzzer)
    target_link_options(spc_fuzz_${name} PRIVATE -fsanitize=fuzzer)
endforeach()
