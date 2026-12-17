/// @file static_feed.cpp
/// @brief Live, saved and archived outlooks from SPC's static GeoJSON.

#include "spc/spc.hpp"

#include <chrono>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

constexpr spc::LonLat kWichita{-97.34, 37.69};

static int failure(const spc::Error& error) {
	std::cerr << spc::to_string(error.code) << ": " << error.message << '\n';
	return 1;
}

static int print_category(const spc::StaticFeedClient& client, std::int32_t day) {
	using namespace std::chrono;
	const spc::Result<spc::CategoricalMap> map = client.day_categorical_map(day);
	if (!map) {
		if (map.error().is_feed_unavailable()) {
			std::cout << "Day " << day << ": no outlook issued\n";
			return 0;
		}
		std::cerr << "Day " << day << ": ";
		return failure(map.error());
	}
	if (map->empty() && !map->valid_until()) {
		std::cout << "Day " << day << ": empty map (validity unknown)\n";
		return 0;
	}
	const sys_seconds now = floor<seconds>(system_clock::now());
	if (!map->issued_at() || *map->issued_at() > now || !map->valid_until() ||
		*map->valid_until() <= now) {
		std::cerr << "Day " << day << ": expired or unverifiable outlook\n";
		return 1;
	}
	const spc::Result<std::vector<std::string_view>> labels = map->labels_at(kWichita);
	if (!labels) {
		return failure(labels.error());
	}
	std::cout << "Day " << day << " (issued " << *map->issued_at()
			  << " UTC): " << (labels->empty() ? "no category" : labels->back())
			  << " over Wichita\n";
	return 0;
}

static void print_contour(const spc::Day48Map& map, std::optional<double> risk,
						  std::string_view city) {
	std::cout << "Day " << map.day() << " (issued " << map.issued_at() << " UTC): ";
	if (risk) {
		std::cout << *risk * 100 << "% contour over " << city << '\n';
	} else if (!map.quiet_reason().empty()) {
		std::cout << map.quiet_reason() << '\n';
	} else if (map.empty()) {
		std::cout << "no contours drawn\n";
	} else {
		std::cout << "no contour over " << city << '\n';
	}
}

static int print_point(const spc::Day48Map& map, spc::LonLat point, std::string_view city) {
	const spc::Result<std::optional<double>> risk = map.probability_at(point);
	if (!risk) {
		return failure(risk.error());
	}
	print_contour(map, *risk, city);
	return 0;
}

static int compare_wichita() {
	using namespace std::chrono;
	const spc::StaticFeedClient client;
	const spc::Result<spc::Day48Map> first =
		client.archived_day4_8_map(5, May / 14 / 2026, spc::Day48Cycle::Daily);
	if (!first) {
		return failure(first.error());
	}
	const spc::Result<spc::Day48Map> next =
		client.archived_day4_8_map(4, May / 15 / 2026, spc::Day48Cycle::Daily);
	if (!next) {
		return failure(next.error());
	}
	const spc::Result<spc::Day48Comparison> change = first->compare_at(kWichita, *next);
	if (!change) {
		return failure(change.error());
	}
	std::cout << "Archived outlooks valid " << first->valid_from() << " UTC to "
			  << first->valid_until() << " UTC\n";
	print_contour(*first, change->earlier, "Wichita");
	print_contour(*next, change->later, "Wichita");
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
		return failure(map.error());
	}
	std::cout << "Saved ";
	return print_point(*map, {-95.99, 36.15}, "Tulsa");
}

int main(int argc, char** argv) {
	if (argc == 2) {
		if (std::string_view{argv[1]} == "--version") {
			std::cout << spc::version() << '\n';
			return spc::version() == SPC_VERSION_STRING ? 0 : 1;
		}
		return std::string_view{argv[1]} == "--compare" ? compare_wichita()
														: saved_day_four(argv[1]);
	}
	if (argc != 1) {
		std::cerr << "Usage: " << argv[0] << " [--compare | --version | day4.geojson]\n";
		return 2;
	}
	const spc::StaticFeedClient client;
	std::cout << "Wichita outlooks (separate issues; no match is not an all-clear)\n";
	int status = 0;
	for (std::int32_t day = 1; day <= 3; ++day) {
		status |= print_category(client, day);
	}
	for (std::int32_t day = 4; day <= 8; ++day) {
		const spc::Result<spc::Day48Map> map = client.day4_8_map(day);
		if (!map) {
			std::cerr << "Day " << day << ": ";
			status |= failure(map.error());
		} else {
			status |= print_point(*map, kWichita, "Wichita");
		}
	}
	return status;
}
