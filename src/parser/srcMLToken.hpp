// SPDX-License-Identifier: GPL-3.0-only
/**
 * @file srcMLToken.hpp
 *
 * @copyright Copyright (C) 2004-2024 srcML, LLC. (www.srcML.org)
 *
 * This file is part of the srcML Toolkit.
 *
 * Specialized token for srcML markup elements.
 */

#ifndef INCLUDED_SRCMLTOKEN_HPP
#define INCLUDED_SRCMLTOKEN_HPP

#include <ANTLRRuntime.hpp>

/** anonymous enum for srcML token categories (xml based), where a wrapped token is a token that is also its own element,
    e.g., a name or an operator */
enum { STARTTOKEN = 0, WRAPPEDDIRECTIVE = 24, WRAPPEDNAME = 25, WRAPPEDOPERATOR = 26, WRAPPEDLITERAL = 27, WRAPPEDMODIFIER = 28,
       WRAPPEDSPECIFIER = 29, ARGUMENTNAME = 30, ARGUMENTNUMBER = 31, EXPRESSIONNAME = 32, EXPRESSIONNUMBER = 33,
    ARGSTRINGOPEN = 34, ARGSTRINGCLOSE = 35, ARGOPERATOROPEN = 36, ARGNAMECLOSE = 37, ARGNUMBERCLOSE = 38,
    ARGMEMBEROPEN = 39, MEMBERNAMEOPEN = 40, MEMBERNAMECLOSE = 41, MACRONAME = 42, ENDTOKEN = 50, EMPTYTOKEN = 75 };

/** whether the category is of a token that opens elements before its text, closes elements after it, or both, e.g., a
    token of an argument of a few tokens, or the name of a macro without parameters */
inline bool isArgumentPiece(int category) {
    return static_cast<unsigned int>(category - ARGSTRINGOPEN) <= static_cast<unsigned int>(MACRONAME - ARGSTRINGOPEN);
}

/** whether the category is of a token that is an argument or an expression by itself, with its argument, expression,
    and name or literal elements */
inline bool isArgument(int category) {
    return static_cast<unsigned int>(category - ARGUMENTNAME) <= static_cast<unsigned int>(EXPRESSIONNUMBER - ARGUMENTNAME);
}

/** whether the category is of a wrapped token */
inline bool isWrapped(int category) {
    return static_cast<unsigned int>(category - WRAPPEDDIRECTIVE) <= static_cast<unsigned int>(WRAPPEDSPECIFIER - WRAPPEDDIRECTIVE);
}

/** srcML tokens are the built-in tokens */
using srcMLToken = antlr::Token;

/**
 * EndTokenFactory
 *
 * Factory for creating an end element tag token.
 *
 * @returns the created end token.
 */
inline srcMLToken* EndTokenFactory(int token) {

    return new srcMLToken(token, ENDTOKEN);
}

/**
 * EmptyTokenFactory
 *
 * Factory for creating an empty element tag token.
 *
 * @returns the created empty token.
 */
inline srcMLToken* EmptyTokenFactory(int token) {

    return new srcMLToken(token, EMPTYTOKEN);
}

/**
 * StartTokenFactory
 *
 * Factory for creating a start element tag token.
 *
 * @returns the created start token.
 */
inline srcMLToken* StartTokenFactory(int token) {

    return new srcMLToken(token, STARTTOKEN);
}

/**
 * isstart
 *
 * Predicate to query if token is a start element tag token.
 *
 * @returns if is a start token.
 */
inline bool isstart(const antlr::RefToken& token) {

    return token->category == STARTTOKEN || token->category == EMPTYTOKEN;
}

inline bool ispurestart(const antlr::RefToken& token) {

    return token->category == STARTTOKEN;
}

/**
 * isempty
 *
 * Predicate to query if token is an empty element tag token.
 *
 * @returns if is an empty token.
 */
inline bool isempty(const antlr::RefToken& token) {

    return token->category == EMPTYTOKEN;
}

inline bool isend(const antlr::RefToken& token) {

    return token->category == ENDTOKEN;
}

#endif
