/// @file static_feed.cpp
/// @brief Day 1 categories and Day 4-8 probabilities from SPC's static GeoJSON.

#include "spc/spc.hpp"

#include <chrono>
#include <cstdint>
#include <iostream>
#include <optional>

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

int main() {
	const spc::StaticFeedClient client;
	int status = print_day_one(client);
	for (std::int32_t day = 4; day <= 8; ++day) {
		const spc::Result<spc::Day48Map> map = client.day4_8_map(day);
		if (!map) {
			std::cerr << "Day " << day << ": " << map.error().message << '\n';
			status = 1;
			continue;
		}
		const spc::Result<std::optional<double>> risk = map->probability_at({-97.34, 37.69});
		if (!risk) {
			std::cerr << risk.error().message << '\n';
			return 1;
		}
		std::cout << "Day " << day << " (issued " << map->issued_at() << " UTC): ";
		if (*risk) {
			std::cout << **risk * 100 << "% contour over Wichita\n";
		} else {
			std::cout << (map->empty() ? "no contours drawn\n" : "no contour over Wichita\n");
		}
	}
	return status;
}
