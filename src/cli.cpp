#include "cli.hpp"

#include "models/categories.hpp"
#include "spc/api.hpp"

#include <chrono>
#include <format>
#include <fstream>
#include <istream>
#include <ostream>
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
	"Exit: 0 success, 1 data error or expired download, 2 invalid input or cancellation.\n"
	"Inspecting a saved map after a failed download still exits 1.\n";

constexpr std::string_view kLatest = "Check the latest outlook at https://www.spc.noaa.gov/\n";

bool valid_day(std::string_view text) {
	return text == "1" || text == "2" || text == "3";
}

bool coordinate(const std::string& text, double limit, double& value) {
	std::istringstream input{text};
	return (input >> value) && input.eof() && value >= -limit && value <= limit;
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

void failure(std::ostream& errors, const spc::Error& error) {
	errors << spc::to_string(error.code) << ": " << error.message << '\n';
}

void print_period(std::ostream& output, std::string_view name, const spc::CategoricalMap& map,
				  spc::OutlookValidity status) {
	output << name << ": ";
	switch (status) {
		case spc::OutlookValidity::Unknown:
			output << "validity unknown";
			break;
		case spc::OutlookValidity::Upcoming:
			output << "upcoming";
			break;
		case spc::OutlookValidity::InEffect:
			output << "in effect";
			break;
		case spc::OutlookValidity::Expired:
			output << "expired";
			break;
	}
	if (map.valid_from()) {
		output << " (" << utc(*map.valid_from()) << " to " << utc(*map.valid_until()) << ')';
	}
	output << '\n';
}

} // namespace

bool OutlookCommand::ask(std::string_view prompt, std::string& answer) const {
	errors << prompt;
	return std::getline(input, answer) && !answer.empty();
}

bool OutlookCommand::ask_coordinate(std::string_view prompt, double limit, double& value) const {
	std::string answer;
	while (ask(prompt, answer)) {
		if (coordinate(answer, limit, value)) {
			return true;
		}
		errors << "Enter a number from " << -limit << " to " << limit << ".\n";
	}
	return false;
}

bool OutlookCommand::guide(std::string& argument, Source& source, spc::LonLat& point) const {
	errors << "Coordinates stay on this computer. Leave any answer blank to cancel.\n";
	do {
		if (!ask("Type file for offline use or 1, 2, 3 to download that day from NOAA: ",
				 argument)) {
			return false;
		}
	} while (argument != "file" && !valid_day(argument));
	source = argument == "file" ? Source::Saved : Source::Live;
	return (source == Source::Live || ask("GeoJSON path (e.g. sample.geojson): ", argument)) &&
		   ask_coordinate("Longitude (negative west, e.g. -97.34): ", 180, point.lon) &&
		   ask_coordinate("Latitude (positive north, e.g. 37.69): ", 90, point.lat);
}

bool OutlookCommand::recover(std::string& argument, Source& source) const {
	if (source == Source::Live) {
		std::string action;
		do {
			if (!ask("Same location: type retry to download again, file for a saved map, "
					 "or Enter to stop: ",
					 action)) {
				return false;
			}
			if (action == "retry") {
				return true;
			}
		} while (action != "file");
		source = Source::SavedAfterFailure;
	}
	return ask("Same location: enter a GeoJSON path or press Enter to stop: ", argument);
}

bool OutlookCommand::lookup(const std::string& argument, Source source, spc::LonLat point,
							bool guided) const {
	const bool saved = source != Source::Live;
	const spc::Result<spc::CategoricalMap> map =
		saved ? saved_map(argument)
			  : spc::ArcGISClient{transport}.query_categorical_map(argument.front() - '0');
	if (!map) {
		failure(errors, map.error());
		if (saved) {
			errors << "Check the path and use a complete SPC categorical GeoJSON file.\n";
		} else if (guided) {
			errors << "No live result.\n" << kLatest;
		} else {
			errors << "No live result. Retry later or inspect a saved map with --file PATH.\n"
				   << kLatest;
		}
		return false;
	}
	const std::string name = saved ? "Saved GeoJSON" : std::format("NOAA Day {}", argument);
	const std::chrono::sys_seconds now = std::chrono::floor<std::chrono::seconds>(read_clock());
	const spc::OutlookValidity status = map->validity_at(now);
	if (!guided) {
		print_period(output, name, *map, status);
	}
	if (!saved && status == spc::OutlookValidity::Expired) {
		if (guided) {
			errors << "No live result. ";
			print_period(errors, name, *map, status);
		}
		errors << kLatest;
		return false;
	}
	const spc::Result<std::vector<std::string_view>> labels = map->labels_at(point);
	if (!labels) {
		failure(errors, labels.error());
		return false;
	}
	if (guided) {
		if (source == Source::SavedAfterFailure) {
			output << "Live lookup failed. Showing a saved map only.\n";
		}
		print_period(output, name, *map, status);
		output << "Issued: " << (map->issued_at() ? utc(*map->issued_at()) : "unknown") << '\n';
		if (map->issued_at() && *map->issued_at() <= now) {
			const std::chrono::minutes age =
				std::chrono::floor<std::chrono::minutes>(now - *map->issued_at());
			output << "Time since issue: " << age.count() / (24 * 60) << "d "
				   << age.count() / 60 % 24 << "h " << age.count() % 60 << "m\n";
		}
	}
	output << "Matches:";
	if (labels->empty()) {
		output << (map->empty() ? " none (empty outlook)" : " none");
	}
	for (const std::string_view label : *labels) {
		output << ' ' << label;
	}
	output << '\n';
	if (guided) {
		if (labels->empty()) {
			output << "No matching area. This is not an all-clear.\n";
		} else {
			const spc::detail::CategoryIterator band = spc::detail::find_label(labels->back());
			output << "Highest match: " << band->description << " (" << band->label << ")\n";
		}
		output << "Points on a boundary may match either side.\n"
			   << "This outlook may have been replaced. It is not a warning.\n"
			   << kLatest;
	}
	return true;
}

int OutlookCommand::run(int argc, const char* const* argv) const {
	if (argc == 2 && std::string_view{argv[1]} == "--help") {
		output << kHelp;
		return 0;
	}
	const std::string_view option = argc == 5 ? argv[3] : "";
	const bool guided = argc == 2 && std::string_view{argv[1]} == "--guide";
	std::string argument = argc == 5 ? argv[4] : "1";
	Source source = option == "--file" ? Source::Saved : Source::Live;
	spc::LonLat point;
	if (guided) {
		if (!guide(argument, source, point)) {
			errors << "Cancelled.\n";
			return 2;
		}
	} else if ((argc != 3 && argc != 5) || !coordinate(argv[1], 180, point.lon) ||
			   !coordinate(argv[2], 90, point.lat) ||
			   (argc == 5 && source == Source::Live &&
				(option != "--day" || !valid_day(argument)))) {
		errors << "Expected longitude [-180,180], latitude [-90,90] and a valid option.\n" << kHelp;
		return 2;
	}
	while (!lookup(argument, source, point, guided)) {
		if (!guided || !recover(argument, source)) {
			return 1;
		}
	}
	return source == Source::SavedAfterFailure ? 1 : 0;
}
