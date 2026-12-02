// SPDX-License-Identifier: GPL-3.0-only
/**
 * @file Position.hpp
 *
 * @copyright Copyright (C) 2024 srcML, LLC. (www.srcML.org)
 *
 * This file is part of the srcML Toolkit.
 *
 * Position in source code Definitions of srcML namespace URI's
 */

#ifndef INCLUDED_POSITION_HPP
#define INCLUDED_POSITION_HPP

#include <ANTLRRuntime.hpp>
#include <array>

struct Position {

    Position() = default;

    Position(int line, int column)
        : line(line), column(column)
    {}

    Position(antlr::RefToken token)
        : line(token->getLine()), column(token->getColumn())
    {}

    void set(antlr::RefToken token) {
        line = token->getLine();
        column = token->getColumn() - 1;
    }

    void append(std::string_view text, size_t tabsize) {

        // Update line and column
        // * When you reach a newline, reset column
        // * Tabs are expanded
        // * Unicode continuation characters are ignored
        // * Combining marks start for the range 0x0300 through 0x036F
        static constexpr unsigned char SPECIAL = 2;
        static constexpr auto columns = [] {
            std::array<unsigned char, 256> table{};
            for (int c = 0; c < 256; ++c)
                table[c] = ((c & 0xC0) != 0x80 && c != 0xCC) ? 1 : 0;
            table['\n'] = SPECIAL;
            table['\t'] = SPECIAL;
            return table;
        }();

        for (auto p = text.begin(); p != text.end(); ++p) {
            const unsigned char width = columns[(unsigned char) *p];
            if (width != SPECIAL) {
                column += width;
            } else if (*p == '\n') {
                ++line;
                column = 0;
            } else {
                column = ((column / (int)tabsize) + 1) * (int)tabsize;
            }
        }
    }

    bool operator==(const Position& other) {

        return line == other.line && column == other.column;
    }

    bool operator!=(const Position& other) {

        return !(*this == other);
    }

    bool operator<(const Position& other) {

        return line < other.line || (line == other.line && column < other.column);
    }

    int line = 1;
    int column = 0;
};

struct PositionRange {
    Position start;
    Position end;
};

#endif
