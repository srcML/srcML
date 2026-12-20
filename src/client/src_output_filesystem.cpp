// SPDX-License-Identifier: GPL-3.0-only
/**
 * @file src_output_filesystem.cpp
 *
 * @copyright Copyright (C) 2014-2024 srcML, LLC. (www.srcML.org)
 *
 * This file is part of the srcml command-line client.
 */

#include <src_output_filesystem.hpp>
#include <srcml.h>
#include <iostream>
#include <srcml_utilities.hpp>
#include <SRCMLStatus.hpp>
#if defined(__GNUC__) && (__GNUC__ == 7) && (__GNUC_MINOR__ == 5) && (__GNUC_PATCHLEVEL__ == 0)
    #include <experimental/filesystem>
    namespace fs = std::experimental::filesystem;
#else
    #include <filesystem>
    namespace fs = std::filesystem;
#endif

std::optional<std::string> unit_output_path(std::string_view output_dir, std::string_view filename) {

    // strip any root so absolute names land under the output directory
    fs::path relative = fs::path(filename).relative_path();

    // a filename must name a file
    if (relative.empty() || !relative.has_filename())
        return std::nullopt;
    if (relative.filename() == fs::path(".") || relative.filename() == fs::path(".."))
        return std::nullopt;

    // normalize the components and refuse any parent directory
    fs::path path;
    for (const auto& component : relative) {
        if (component.empty() || component == fs::path("."))
            continue;
        if (component == fs::path(".."))
            return std::nullopt;
        path /= component;
    }
    if (path.empty())
        return std::nullopt;

    fs::path result(output_dir);
    result /= path;
    return result.string();
}

void src_output_filesystem(srcml_archive* srcml_arch, std::string_view output_dir, TraceLog& log) {

    // construct the relative directory
    std::string prefix;
    if (output_dir != "." && output_dir != "./")
        prefix = output_dir;

    // read and output each unit
    int count = 0;
    while (std::unique_ptr<srcml_unit> unit{srcml_archive_read_unit(srcml_arch)}) {

        // extract the filename from the unit
        const char* cfilename = srcml_unit_get_filename(unit.get());

        // skip if no filename
        if (!cfilename)
            continue;

        // construct the full, relative filename
        auto output_path = unit_output_path(prefix, cfilename);
        if (!output_path) {
            SRCMLstatus(ERROR_MSG, "Unable to extract file \"%s\": invalid filename", cfilename);
            continue;
        }

        fs::path path(*output_path);

        // create the file path
        auto directory = path;
        directory.remove_filename();
        std::error_code ec;
        if (!directory.empty() && !fs::create_directories(directory, ec) && ec.value() != 0) {
            SRCMLstatus(ERROR_MSG, "Unable to create directory %s", directory.c_str());
            continue;
        }

        // unparse directly to the file
        // log before so error is on last shown filename
        log << ++count << path.string().c_str();
        int result = srcml_unit_unparse_filename(unit.get(), path.string().c_str());
        if (result != SRCML_STATUS_OK) {
           SRCMLstatus(ERROR_MSG, "Unable to extract file %s", path.string().c_str());
        }
    }
}
