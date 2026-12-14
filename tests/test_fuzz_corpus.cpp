/// @file test_fuzz_corpus.cpp
/// @brief Deterministic replay of the fuzz seed corpus and captured fixtures
/// through every parser fuzz entrypoint.

#include "fuzz/fuzz_targets.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

struct ExactBuffer {
	std::unique_ptr<char[]> data;
	std::size_t size{0};

	[[nodiscard]] std::string_view view() const noexcept { return {data.get(), size}; }
};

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

std::optional<ExactBuffer> read_exact_bytes(const std::filesystem::path& path) {
	std::ifstream file(path, std::ios::binary);
	if (!file.is_open()) {
		return std::nullopt;
	}
	std::ostringstream buffer;
	buffer << file.rdbuf();
	const std::string text = buffer.str();
	ExactBuffer out;
	out.size = text.size();
	if (out.size > 0U) {
		out.data = std::make_unique<char[]>(out.size);
		std::copy_n(text.data(), out.size, out.data.get());
	}
	return out;
}

void replay_directory(const std::filesystem::path& dir) {
	const std::vector<std::filesystem::path> files = regular_files(dir);
	ASSERT_FALSE(files.empty()) << "empty corpus directory: " << dir;
	for (const std::filesystem::path& path : files) {
		SCOPED_TRACE(path.filename().string());
		const std::optional<ExactBuffer> buf = read_exact_bytes(path);
		ASSERT_TRUE(buf.has_value()) << "cannot open " << path;
		const std::string_view body = buf->view();
		spc::fuzz::fuzz_arcgis_geojson(body);
		spc::fuzz::fuzz_categorical_map(body);
		spc::fuzz::fuzz_day4_8(body);
		for (std::int32_t day = 4; day <= 8; ++day) {
			spc::fuzz::fuzz_day4_8_for_day(body, day);
		}
	}
}

TEST(FuzzCorpus, ReplaysSeedCorpusWithoutCrashOrUncaughtException) {
	replay_directory(SPC_FUZZ_CORPUS_DIR);
}

TEST(FuzzCorpus, ReplaysCapturedFixturesAcrossAllParserEntrypoints) {
	replay_directory(SPC_FIXTURES_DIR);
}

} // namespace
