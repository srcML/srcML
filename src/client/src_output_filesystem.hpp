// SPDX-License-Identifier: GPL-3.0-only
/**
 * @file src_output_filesystem.hpp
 *
 * @copyright Copyright (C) 2014-2024 srcML, LLC. (www.srcML.org)
 *
 * This file is part of the srcml command-line client.
 */

#ifndef SRC_OUTPUT_FILESYSTEM_HPP
#define SRC_OUTPUT_FILESYSTEM_HPP

#include <srcml.h>
#include <optional>
#include <string>
#include <string_view>
#include <TraceLog.hpp>

// build the path for a unit filename under the output directory
// strips any root and fails for invalid or escaping filenames
std::optional<std::string> unit_output_path(std::string_view output_dir, std::string_view filename);

void src_output_filesystem(srcml_archive* srcml_arch, std::string_view output_dir, TraceLog& log);

#endif
