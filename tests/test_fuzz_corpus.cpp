/// @file test_fuzz_corpus.cpp
/// @brief Deterministic replay of the fuzz seed corpus and captured fixtures
/// through every parser fuzz entrypoint.

#include "fuzz/fuzz_targets.hpp"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::vector<std::filesystem::path> regular_files(const std::filesystem::path& dir) {
	std::vector<std::filesystem::path> files;
	for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(dir)) {
		const std::string name = entry.path().filename().string();
		if (name.starts_with('.') || name == "README.md" || name == "SHA256SUMS") {
			continue;
		}
		if (entry.is_regular_file()) {
			files.push_back(entry.path());
		}
	}
	std::ranges::sort(files);
	return files;
}

std::string read_bytes(const std::filesystem::path& path) {
	std::ifstream file(path, std::ios::binary);
	EXPECT_TRUE(file.is_open()) << "cannot open " << path;
	std::ostringstream buffer;
	buffer << file.rdbuf();
	return buffer.str();
}

void replay_directory(const std::filesystem::path& dir) {
	const std::vector<std::filesystem::path> files = regular_files(dir);
	ASSERT_FALSE(files.empty()) << "empty corpus directory: " << dir;
	for (const std::filesystem::path& path : files) {
		SCOPED_TRACE(path.filename().string());
		const std::string body = read_bytes(path);
		spc::fuzz::fuzz_arcgis_geojson(body);
		spc::fuzz::fuzz_categorical_map(body);
		spc::fuzz::fuzz_day4_8(body);
	}
}

TEST(FuzzCorpus, ReplaysSeedCorpusWithoutCrashOrUncaughtException) {
	replay_directory(SPC_FUZZ_CORPUS_DIR);
}

TEST(FuzzCorpus, ReplaysCapturedFixturesAcrossAllParserEntrypoints) {
	replay_directory(SPC_FIXTURES_DIR);
}

} // namespace
