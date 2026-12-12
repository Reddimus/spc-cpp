/// @file static_feed.cpp
/// @brief Day 1 categories and Day 4-8 probabilities from SPC's static GeoJSON.

#include "spc/spc.hpp"

#include <cstdint>
#include <iostream>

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
		const spc::Result<spc::Day48OutlookPayload> outlook = client.day4_8(day);
		if (!outlook) {
			std::cerr << "Day " << day << ": " << outlook.error().message << '\n';
			status = 1;
			continue;
		}
		std::cout << "Day " << day << ": " << outlook->features.size() << " probability area(s)\n";
	}
	return status;
}
