/// @file fuzz_categorical_map.cpp
/// @brief libFuzzer harness for Day 1-3 CategoricalMap parsing and point queries.

#include "fuzz_targets.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	const std::string_view body = size == 0
									  ? std::string_view{}
									  : std::string_view{reinterpret_cast<const char*>(data), size};
	spc::fuzz::fuzz_categorical_map(body);
	return 0;
}
