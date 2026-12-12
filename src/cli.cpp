#include "spc/api.hpp"

#include <chrono>
#include <format>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr std::string_view kHelp =
	"Usage: spc-outlook LONGITUDE LATITUDE [--day 1|2|3 | --file PATH]\n"
	"Fetch Day 1 from NOAA by default, or read a saved categorical GeoJSON file.\n"
	"Example: spc-outlook -97.34 37.69 --file sample.geojson\n";

bool coordinate(const char* text, double limit, double& value) {
	std::istringstream input{text};
	return (input >> value) && input.eof() && value >= -limit && value <= limit;
}

spc::Result<spc::CategoricalMap> saved_map(const char* path) {
	std::ifstream input(path, std::ios::binary | std::ios::ate);
	const std::streamoff size = input.tellg();
	if (size < 0 || size > 64 * 1024 * 1024) {
		return std::unexpected(
			spc::Error::invalid_request("Expected a readable file up to 64 MiB"));
	}
	std::string body(static_cast<std::size_t>(size), '\0');
	if (!input.seekg(0).read(body.data(), size)) {
		return std::unexpected(spc::Error::invalid_request("Could not read the whole file"));
	}
	return spc::parse_categorical_map(body);
}

std::string utc(std::chrono::sys_seconds time) {
	using namespace std::chrono;
	const sys_days date = floor<days>(time);
	const year_month_day calendar{date};
	const hh_mm_ss<seconds> clock{time - date};
	return std::format("{:04}-{:02}-{:02} {:02}:{:02}Z", static_cast<int>(calendar.year()),
					   static_cast<unsigned>(calendar.month()),
					   static_cast<unsigned>(calendar.day()), clock.hours().count(),
					   clock.minutes().count());
}

int failure(const spc::Error& error) {
	std::cerr << spc::to_string(error.code) << ": " << error.message << '\n';
	return 1;
}

} // namespace

int main(int argc, char** argv) {
	if (argc == 2 && std::string_view{argv[1]} == "--help") {
		std::cout << kHelp;
		return 0;
	}
	const std::string_view option = argc == 5 ? argv[3] : "";
	const std::string_view argument = argc == 5 ? argv[4] : "1";
	const bool saved = option == "--file";
	spc::LonLat point;
	if ((argc != 3 && argc != 5) || !coordinate(argv[1], 180, point.lon) ||
		!coordinate(argv[2], 90, point.lat) ||
		(argc == 5 && !saved &&
		 (option != "--day" || argument.size() != 1 || argument < "1" || argument > "3"))) {
		std::cerr << "Expected longitude [-180,180], latitude [-90,90] and a valid option.\n"
				  << kHelp;
		return 2;
	}
	const spc::Result<spc::CategoricalMap> map =
		saved ? saved_map(argv[4])
			  : spc::ArcGISClient{}.query_categorical_map(argument.front() - '0');
	if (!map) {
		return failure(map.error());
	}
	std::cout << (saved ? "Saved GeoJSON" : std::format("NOAA Day {}", argument)) << ": ";
	const spc::OutlookValidity status = map->validity_at(
		std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
	switch (status) {
		case spc::OutlookValidity::Unknown:
			std::cout << "validity unknown";
			break;
		case spc::OutlookValidity::Upcoming:
			std::cout << "upcoming";
			break;
		case spc::OutlookValidity::InEffect:
			std::cout << "in effect";
			break;
		case spc::OutlookValidity::Expired:
			std::cout << "expired";
			break;
	}
	if (map->valid_from()) {
		std::cout << " (" << utc(*map->valid_from()) << " to " << utc(*map->valid_until()) << ')';
	}
	std::cout << '\n';
	if (!saved && status == spc::OutlookValidity::Expired) {
		std::cerr << "Check the latest outlook at https://www.spc.noaa.gov/\n";
		return 1;
	}
	const spc::Result<std::vector<std::string_view>> labels = map->labels_at(point);
	if (!labels) {
		return failure(labels.error());
	}
	std::cout << "Matches:";
	if (labels->empty()) {
		std::cout << (map->empty() ? " none (empty outlook)" : " none");
	}
	for (const std::string_view label : *labels) {
		std::cout << ' ' << label;
	}
	std::cout << '\n';
}
