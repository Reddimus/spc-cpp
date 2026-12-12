/// @file version.hpp
/// @brief spc-cpp version. The single source of truth: CMakeLists.txt reads
/// the three numbers below.

#pragma once

#include <string_view>

// NOLINTBEGIN(cppcoreguidelines-macro-to-enum,modernize-macro-to-enum,cppcoreguidelines-macro-usage)
///@{
/// The headers' version, as macros so they also work in `#if`.
#define SPC_VERSION_MAJOR 0
#define SPC_VERSION_MINOR 4
#define SPC_VERSION_PATCH 25
///@}

///@{
/// Helpers that build SPC_VERSION_STRING.
#define SPC_VERSION_STRINGIFY_(x) #x
#define SPC_VERSION_STRINGIFY(x) SPC_VERSION_STRINGIFY_(x)
///@}
#ifndef SPC_VERSION_STRING
/// The headers' version, with a `-preview.g<commit>` suffix in preview packages.
#define SPC_VERSION_STRING                   \
	SPC_VERSION_STRINGIFY(SPC_VERSION_MAJOR) \
	"." SPC_VERSION_STRINGIFY(SPC_VERSION_MINOR) "." SPC_VERSION_STRINGIFY(SPC_VERSION_PATCH)
#endif
// NOLINTEND(cppcoreguidelines-macro-to-enum,modernize-macro-to-enum,cppcoreguidelines-macro-usage)

namespace spc {

/// Version of the linked library. Compare with SPC_VERSION_STRING to catch a
/// header/library mismatch.
[[nodiscard]] std::string_view version() noexcept;

} // namespace spc
