#pragma once

#include "spc/http_client.hpp"
#include "spc/types.hpp"

#include <chrono>
#include <iosfwd>
#include <memory>
#include <string>
#include <string_view>

struct OutlookCommand {
	std::istream& input;
	std::ostream& output;
	std::ostream& errors;
	std::shared_ptr<spc::HttpTransport> transport{};
	std::chrono::system_clock::time_point (*read_clock)() = [] {
		return std::chrono::system_clock::now();
	};

	int run(int argc, const char* const* argv) const;

private:
	enum class Source { Live, Saved, SavedAfterFailure };
	bool ask(std::string_view prompt, std::string& answer) const;
	bool ask_coordinate(std::string_view prompt, double limit, double& value) const;
	bool guide(std::string& argument, Source& source, spc::LonLat& point) const;
	bool recover(std::string& argument, Source& source) const;
	bool lookup(const std::string& argument, Source source, spc::LonLat point, bool guided) const;
};
