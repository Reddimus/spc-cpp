#include "models/categories.hpp"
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
	"       spc-outlook --guide   (choose a source and enter coordinates step by step)\n"
	"Fetch Day 1 from NOAA by default, or read a saved categorical GeoJSON file.\n"
	"Example: spc-outlook -97.34 37.69 --file sample.geojson\n"
	"Exit: 0 success, 1 data error or expired download, 2 invalid input or cancellation.\n";

constexpr std::string_view kLatest = "Check the latest outlook at https://www.spc.noaa.gov/\n";

bool valid_day(std::string_view text) {
	return text == "1" || text == "2" || text == "3";
}

bool coordinate(const std::string& text, double limit, double& value) {
	std::istringstream input{text};
	return (input >> value) && input.eof() && value >= -limit && value <= limit;
}

bool ask(std::string_view prompt, std::string& answer) {
	std::cerr << prompt;
	return std::getline(std::cin, answer) && !answer.empty();
}

bool ask_coordinate(std::string_view prompt, double limit, double& value) {
	std::string answer;
	while (ask(prompt, answer)) {
		if (coordinate(answer, limit, value)) {
			return true;
		}
		std::cerr << "Enter a number from " << -limit << " to " << limit << ".\n";
	}
	return false;
}

bool guide(std::string& source, bool& saved, spc::LonLat& point) {
	std::cerr << "Coordinates stay on this computer. Leave any answer blank to cancel.\n";
	do {
		if (!ask("Type file for offline use or 1, 2, 3 to download that day from NOAA: ", source)) {
			return false;
		}
		saved = source == "file";
	} while (!saved && !valid_day(source));
	return (!saved || ask("GeoJSON path (e.g. sample.geojson): ", source)) &&
		   ask_coordinate("Longitude (negative west, e.g. -97.34): ", 180, point.lon) &&
		   ask_coordinate("Latitude (positive north, e.g. 37.69): ", 90, point.lat);
}

spc::Result<spc::CategoricalMap> saved_map(const std::string& path) {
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

void failure(const spc::Error& error) {
	std::cerr << spc::to_string(error.code) << ": " << error.message << '\n';
}

} // namespace

int main(int argc, char** argv) {
	if (argc == 2 && std::string_view{argv[1]} == "--help") {
		std::cout << kHelp;
		return 0;
	}
	const std::string_view option = argc == 5 ? argv[3] : "";
	const bool guided = argc == 2 && std::string_view{argv[1]} == "--guide";
	std::string argument = argc == 5 ? argv[4] : "1";
	bool saved = option == "--file";
	spc::LonLat point;
	if (guided) {
		if (!guide(argument, saved, point)) {
			std::cerr << "Cancelled.\n";
			return 2;
		}
	} else if ((argc != 3 && argc != 5) || !coordinate(argv[1], 180, point.lon) ||
			   !coordinate(argv[2], 90, point.lat) ||
			   (argc == 5 && !saved && (option != "--day" || !valid_day(argument)))) {
		std::cerr << "Expected longitude [-180,180], latitude [-90,90] and a valid option.\n"
				  << kHelp;
		return 2;
	}
	const spc::Result<spc::CategoricalMap> map =
		saved ? saved_map(argument)
			  : spc::ArcGISClient{}.query_categorical_map(argument.front() - '0');
	if (!map) {
		failure(map.error());
		if (saved) {
			std::cerr << "Check the path and use a complete SPC categorical GeoJSON file.\n";
		} else {
			std::cerr << "No live result. Retry later or inspect a saved map with --file PATH.\n"
					  << kLatest;
		}
		return 1;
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
	if (guided) {
		std::cout << "Issued: " << (map->issued_at() ? utc(*map->issued_at()) : "unknown") << '\n';
	}
	if (!saved && status == spc::OutlookValidity::Expired) {
		std::cerr << kLatest;
		return 1;
	}
	const spc::Result<std::vector<std::string_view>> labels = map->labels_at(point);
	if (!labels) {
		failure(labels.error());
		return 1;
	}
	std::cout << "Matches:";
	if (labels->empty()) {
		std::cout << (map->empty() ? " none (empty outlook)" : " none");
	}
	for (const std::string_view label : *labels) {
		std::cout << ' ' << label;
	}
	std::cout << '\n';
	if (guided) {
		if (labels->empty()) {
			std::cout << "No matching area. This is not an all-clear.\n";
		} else {
			const spc::detail::CategoryIterator band = spc::detail::find_label(labels->back());
			std::cout << "Highest match: " << band->description << " (" << band->label << ")\n";
		}
		std::cout << "This outlook may have been replaced. It is not a warning.\n" << kLatest;
	}
}
