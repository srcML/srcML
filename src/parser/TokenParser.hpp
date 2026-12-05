// SPDX-License-Identifier: GPL-3.0-only
/**
 * @file TokenParser.hpp
 *
 * @copyright Copyright (C) 2003-2024 srcML, LLC. (www.srcML.org)
 *
 * This file is part of the srcML Toolkit.
 *
 * Adds methods for Island grammar parsing for antlr::Parser.
 * Is included in the desired passthrough parser grammar.
 *
 * Done because antlr doesn't really support inheritance only
 * grammar inheritance
 *
 * In order to use:
 *
 * Put a @code#include <TokenParser.hpp>@endcode in your grammar file
 *
 * Define a symbol(?) start.  Include in it all the cases
 * that you want to use:
 * start : (case1 | case2)
 * ;
 *
 * Any tokens that don't match a case reachable from start
 * will be passed along unchanged
 *
 * All whitespace tokens, WS, are passed along unchanged
 *
 * Will be overridden in stream parser version.
 */

#ifndef TOKENPARSER_HPP
#define TOKENPARSER_HPP

#include <iostream>
#include <ANTLRRuntime.hpp>
#include <TokenStream.hpp>
#include <list>

/**
 * TokenParser
 *
 * Interface for token parsing. StreamMLParser is the only implementation, so the calls are not virtual, and are
 * defined in StreamMLParser.hpp.
 */
class TokenParser {

public:

    /** abstract method for starting an element */
    void startElement(int);

    /** abstract method for starting an element that starts before skipped tokens */
    void startNoSkipElement(int);

    /** abstract method for ending an element */
    void endElement(int);

    /** abstract method for ending a plain element without mode actions */
    void endPlainElement(int);

    /** abstract method for starting an empty element */
    void emptyElement(int);

    /** abstract method for starting adding an element */
    void addElement(int);

    /** abstract method for completing any unended skipped elements */
    void completeSkip();

    /** abstract method for flushing skipped */
    void flushSkip();

    /** abstract method for SkipBufferSize */
    int SkipBufferSize();

    /** abstract method for Current token */
    antlr::RefToken* CurrentToken();

    /** abstract method for the buffer and position of the current token */
    void currentTokenPosition(TokenVector*& tokens, size_t& index);

    /** abstract method for setting the type of a token in a buffer by index */
    void setOutputTokenType(TokenVector& tokens, size_t index, int type);

    /** abstract method for pausing the output of tokens */
    void pauseStream();

    /** abstract method for resuming the output of tokens */
    void resumeStream();

    /** abstract method for indicating if the stream is paused */
    bool isPaused();

    /** abstract method for indicating if skipped tokens, e.g., a preprocessor line, are being parsed */
    bool inSkippedTokens() const;

    /** abstract method for replacing start of stream with a NOP */
    void nopStreamStart();

    /**
     * ~TokenParser
     *
     * Destructor.
     */
    virtual ~TokenParser() {}

};

#endif
