/// @file static_feed.cpp
/// @brief Day 1 categories and Day 4-8 probabilities from SPC's static GeoJSON.

#include "spc/spc.hpp"

#include <chrono>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

static int print_day_one(const spc::StaticFeedClient& client) {
	const spc::Result<spc::CategoricalOutlookPayload> outlook = client.day_categorical(1);
	if (!outlook) {
		if (outlook.error().is_feed_unavailable()) {
			std::cout << "No day 1 outlook is issued right now.\n";
			return 0;
		}
		std::cerr << "error: " << outlook.error().message << "\n";
		return 1;
	}
	std::cout << "Day 1 categorical: " << outlook->features.size() << " band(s)\n";
	for (const spc::OutlookFeature& band : outlook->features) {
		std::cout << "  " << band.label << " (severity " << static_cast<int>(band.severity) << "), "
				  << band.rings.size() << " polygon(s), valid " << band.valid_from << " to "
				  << band.valid_until << "\n";
	}
	return 0;
}

static int print_contour(const spc::Day48Map& map, spc::LonLat point, std::string_view city) {
	const spc::Result<std::optional<double>> risk = map.probability_at(point);
	if (!risk) {
		std::cerr << risk.error().message << '\n';
		return 1;
	}
	std::cout << "Day " << map.day() << " (issued " << map.issued_at() << " UTC): ";
	if (*risk) {
		std::cout << **risk * 100 << "% contour over " << city << '\n';
	} else if (map.empty()) {
		std::cout << "no contours drawn\n";
	} else {
		std::cout << "no contour over " << city << '\n';
	}
	return 0;
}

static int saved_day_four(const char* path) {
	std::ifstream file(path, std::ios::binary | std::ios::ate);
	const std::streamoff size = file.tellg();
	if (size < 0 || size > 64 * 1024 * 1024) {
		std::cerr << "Expected a readable Day 4 file up to 64 MiB\n";
		return 1;
	}
	std::string body(static_cast<std::size_t>(size), '\0');
	if (!file.seekg(0).read(body.data(), size)) {
		std::cerr << "Could not read the whole file\n";
		return 1;
	}
	const spc::Result<spc::Day48Map> map = spc::parse_day4_8_map(body, 4);
	if (!map) {
		std::cerr << map.error().message << '\n';
		return 1;
	}
	std::cout << "Saved ";
	return print_contour(*map, {-95.99, 36.15}, "Tulsa");
}

int main(int argc, char** argv) {
	if (argc == 2) {
		return saved_day_four(argv[1]);
	}
	if (argc != 1) {
		std::cerr << "Expected a saved Day 4 file or no arguments for live outlooks\n";
		return 2;
	}
	const spc::StaticFeedClient client;
	int status = print_day_one(client);
	for (std::int32_t day = 4; day <= 8; ++day) {
		const spc::Result<spc::Day48Map> map = client.day4_8_map(day);
		if (!map) {
			std::cerr << "Day " << day << ": " << map.error().message << '\n';
			status = 1;
		} else {
			status |= print_contour(*map, {-97.34, 37.69}, "Wichita");
		}
	}
	return status;
}
