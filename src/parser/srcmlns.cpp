// SPDX-License-Identifier: GPL-3.0-only
/**
 * @file srcmlns.cpp
 *
 * @copyright Copyright (C) 2005-2024 srcML, LLC. (www.srcML.org)
 *
 * This file is part of the srcML Toolkit.
 */

#include <srcmlns.hpp>
#include <algorithm>
#include <mutex>
#include <unordered_set>

std::string_view internURI(std::string_view uri) {

    // the standard uris, which are almost all uris
    for (auto standard : { SRCML_SRC_NS_URI, SRCML_CPP_NS_URI, SRCML_ERROR_NS_URI, SRCML_POSITION_NS_URI,
                           SRCML_OPENMP_NS_URI, SRCML_TYPESCRIPT_NS_URI, SRCML_JSX_NS_URI,
                           SRCML_OPENPULSE_NS_URI }) {
        if (uri == standard)
            return standard;
    }

    // other uris are kept in a set, whose strings do not move
    static std::mutex mutex;
    static std::unordered_set<std::string> uris;
    std::lock_guard<std::mutex> lock(mutex);
    return *uris.emplace(uri).first;
}

void addNamespace(Namespaces& namespaces, std::string_view uri, std::string_view prefix, bool used) {

    // lookup by uri, if it already exists, update the prefix. If it doesn't exist, add it
    // prefix must be unique
    auto ituri = findNSURI(namespaces, uri);
    auto itprefix = findNSPrefix(namespaces, prefix);
    if (ituri != namespaces.end() && itprefix != namespaces.end()) {
        // existing prefix/uri, change prefix of existing namespace
        ituri->prefix = prefix;
    } else if (ituri != namespaces.end()) {
        // change prefix for existing uri
        ituri->prefix = prefix;
    } else {
        // add new namespace
        namespaces.emplace_back(prefix, uri, used ? NS_REGISTERED | NS_USED : NS_REGISTERED);
    }
}

// namespace form of immediate add
// * Update prefixes
// * Add an new uri's
// * Or flags
Namespaces& operator+=(Namespaces& namespaces, const Namespaces& otherns) {

    // room for all the other namespaces, so the namespaces grow at most once
    namespaces.reserve(namespaces.size() + otherns.size());

    for (const auto& ns : otherns) {

        // find where the new URI is in the default URI list, or not
        auto it = findNSURI(namespaces, ns.uri);
        if (it != namespaces.end()) {

            // update the default prefix, but only the default prefix
            auto default_it = findNSURI(default_namespaces, ns.uri);
            if (default_it == default_namespaces.end() || it->prefix == default_it->prefix) {
                it->prefix = ns.prefix;
                it->flags |= ns.flags;
            }

        } else {

            // create a new entry for this URI
            namespaces.emplace_back(ns.prefix, ns.uri, ns.flags);
        }
    }

    return namespaces;
}

/**
 * srcml_uri_normalize
 * @param uri the uri to normalize
 *
 * Normalize the uri to www.srcML.org
 *
 * @returns the normalized uri.
 */
std::string& srcml_uri_normalize(std::string& uri) {

    if (uri.substr(0, SRCML_URI_PREFIX[1].size()) == SRCML_URI_PREFIX[1])
        uri = SRCML_URI_PREFIX[0] + uri.substr(SRCML_URI_PREFIX[1].size());

    return uri;
}

Namespaces::iterator findNSURI(Namespaces& namespaces, std::string_view uri) {

    auto ns = std::find_if(namespaces.begin(), namespaces.end(), [uri](const Namespace& nsarg)->bool {
        return nsarg.uri == uri; });

    return ns;
}

Namespaces::iterator findNSPrefix(Namespaces& namespaces, std::string_view prefix) {

    // find the last one (yes, could use reverse iterators, but then conversion to return type)
    auto it = namespaces.end();
    for (auto p = namespaces.begin(); p != namespaces.end(); ++p) {
        if (p->prefix == prefix)
            it = p;
    }

    return it;
}

Namespaces::const_iterator findNSURI(const Namespaces& namespaces, std::string_view uri) {

    return std::find_if(namespaces.cbegin(), namespaces.cend(), [uri](const Namespace& nsarg)->bool {
        return nsarg.uri == uri; });
}

Namespaces::const_iterator findNSPrefix(const Namespaces& namespaces, std::string_view prefix) {

    // find the last one (yes, could use reverse iterators, but then conversion to return type)
    auto it = namespaces.cend();
    for (auto p = namespaces.cbegin(); p != namespaces.cend(); ++p) {
        if (p->prefix == prefix)
            it = p;
    }

    return it;
}

void addAttribute(Attributes& attributes, std::string_view uri, std::string_view prefix, std::string_view name, std::string_view value) {

    // if we already have the attribute, then just update the value
    // otherwise create a new one
    auto itprefix = std::find_if(attributes.begin(), attributes.end(), [uri, prefix, name](const Attribute& nsarg)->bool {
        return nsarg.uri == uri && nsarg.prefix == prefix && nsarg.name == name; });

    if (itprefix != attributes.end()) {
        // update value of existing attribute
        itprefix->value = value;
    } else {
        // add new attribute
        attributes.emplace_back(uri, prefix, name, value);
    }
}
