// SPDX-License-Identifier: GPL-3.0-only
/**
 * @file StreamMLParser.hpp
 *
 * @copyright Copyright (C) 2002-2024 srcML, LLC. (www.srcML.org)
 *
 * This file is part of the srcML Toolkit.
 *
 * Adds markup language capabilities and stream parsing to a Parser
 * class.  The stream parsing is added by the srcMLParser class, StreamParser.
 */

#ifndef INCLUDED_STREAM_MLPARSER_HPP
#define INCLUDED_STREAM_MLPARSER_HPP

#include <ANTLRRuntime.hpp>
#include <TokenStream.hpp>

#include <deque>
#include <stack>
#include <array>
#include <cassert>

#include <srcMLToken.hpp>
#include <srcMLParser.hpp>
#include <Position.hpp>

/**
 * StreamMLParser
 *
 * Parses source code file in a stream fashion.
 *
 * srcMLOutput pull(requests tokens) which progressively parses/translates
 * source code.
 */
class StreamMLParser : public srcMLParser, public TokenStream {

    friend class TokenParser;

    // Follow example of ANTLR generated parsers
public:

    /**
     * StreamMLParser
     * @param lexer token stream lexer
     * @param language parsing language
     * @param parsing_options the parsing options
     *
     * Constructor.  Set up parser and start unit.
     */
    StreamMLParser(antlr::TokenStream& lexer, int language, OPTION_TYPE & parsing_options)
        : srcMLParser(lexer, language, parsing_options), options(parsing_options) {

        pouttb = &tb;
        pskiptb = &skiptb;

        handledTokens = handledTokenTable();

        srcMLParser::startUnit();
    }

    /**
     * ~StreamMLParser
     *
     * Destructor.
     */
    ~StreamMLParser() {}

    /**
     * startElement
     * @param id element to start
     *
     * Starts an element id (xml tag).
    */
    void startElement(int id) {

        srcMLParser::push(id);
        pushSTokenFlush(id);
    }

    /**
     * startNoSkipElement
     * @param id element to start
     *
     * Starts an element id (xml tag).  Do not output after skip tokens
     * (usually whitespace).
     */
    void startNoSkipElement(int id) {

        srcMLParser::push(id);
        pushSToken(id);
    }

    /**
     * endElement
     * @param id element to end
     *
     * End an element id (xml tag).
     */
    void endElement(int id) {

        if((srcMLParser::getMode() & srcMLParser::MODE_ISSUE_EMPTY_AT_POP).any())
            pushSToken(id);

        // grab any c-attribute in the skipped tokens and output those before the end token
        if (!inAttribute && ((srcMLParser::getMode() & srcMLParser::MODE_INCLUDE_ATTRIBUTE) != 0ull)) {

            // find the last SATTRIBUTE, which is the end token of any c-attributes
            auto rend = std::find_if(skiptb.rbegin(), skiptb.rend(),
                [](const antlr::RefToken& tok) {
                    return tok->getType() == srcMLParser::SATTRIBUTE;
                });
            if (rend != skiptb.rend()) {

                // Convert reverse iterator to regular iterator
                auto end = rend.base();

                // flush the prefix that includes all attributes (and the whitespace before them)
                // to the output buffer
                output().insert(output().end(), std::make_move_iterator(skiptb.begin()), std::make_move_iterator(end));
                skiptb.erase(skiptb.begin(), end);
            }
        }

        pushEToken(id);
        srcMLParser::pop();
    }

    /**
     * endPlainElement
     * @param id element to end
     *
     * End an element id (xml tag), without the actions of the current mode, as in a local mode.
     */
    void endPlainElement(int id) {

        pushEToken(id);
        ModeStack::pop();
    }

    /**
     * emptyElement
     * @param id issue empty element
     *
     * Issue an empty element id (xml tag).
     */
    void emptyElement(int id) {

        // push a empty element token
        pushTokenFlush(antlr::RefToken(antlr::Token::create(tokenPool, id, EMPTYTOKEN)));
    }

    /**
     * addElement
     * @param id element to add
     *
     * Starts an element id that is output when mode ends.
     */
    void addElement(int id) {

        srcMLParser::push(id);
    }

    /**
     * getOutputBuffer
     *
     * Returns the current token buffer for elements.
     */
    std::deque<antlr::RefToken>* getOutputBuffer() {
        return pouttb;
    }

private:

    /**
     * isSkipToken
     * @param token_type token type to test if is a skip token
     *
     * Predictate testing if token should be skipped during parsing (e.g. whitespace/comments/preprocessor).
     *
     * @returns if the token should be skipped.
     */
    bool isSkipToken(int token_type) {

        // Always handled as white space and hidden from
        // parsing
        if (srcMLParser::whitespace_token_set.member(static_cast<unsigned long>(token_type)))
            return true;

        // whether to handle a line comment start or an EOL
        // depends on whether we are in preprocssing handling or not
        // where the detection of the end of the preprocessing line
        // is needed (preprocessing lines end at EOL, or the start of
        // a line comment)
        if (token_type == srcMLParser::EOL)
            return !inskip;

        // anything else is passed to the parser
        return false;
    }

    /**
     * handledTokenTable
     *
     * Table of the token types consumeSkippedToken() may handle, i.e., a skip token,
     * EOL, or a token parsed specially.
     *
     * @returns the table, indexed by token type
     */
    static const bool* handledTokenTable() {

        static const auto handled = [] {
            std::array<bool, MAX_TOKEN_TYPES> handled{};
            for (int type = 0; type < MAX_TOKEN_TYPES; ++type)
                handled[type] = srcMLParser::whitespace_token_set.member(static_cast<unsigned long>(type));
            for (int type : { (int) srcMLParser::EOL, (int) srcMLParser::PREPROC, (int) srcMLParser::MACRO_NAME,
                              (int) srcMLParser::C_ATTRIBUTE, (int) srcMLParser::VISUAL_CXX_ASM,
                              (int) srcMLParser::TRAILING_HTML_COMMENT_START })
                handled[type] = true;
            return handled;
        }();

        return handled.data();
    }

    /**
     * fillTokenBuffer
     *
     * Fills the token buffer with new tokens.
     * Invokes parser.
     */
    void fillTokenBuffer() {

        try {

            if (consumeSkippedToken()) {

                flushSkip();
                return;
            }

            // parse failures are flagged instead of thrown, and the start rules handle them
            failSoftly = true;

            // more partial parsing to do
            switch (getLanguage()) {
            case LANGUAGE_PYTHON:
                srcMLParser::start_python_impl();
                break;

            case LANGUAGE_JAVASCRIPT:
                srcMLParser::start_javascript_impl();
                break;

            case LANGUAGE_CMAKE:
                srcMLParser::start_cmake_impl();
                break;

            default:
                srcMLParser::start_impl();
            }

            failSoftly = false;
            throwIfFailed();

        } catch (const std::exception&) {

            failSoftly = false;

            // when an error occurs just insert an error element
            emptyElement(srcMLParser::SERROR_PARSE);
        } catch (...) {
            failSoftly = false;
            srcMLParser::endAllModes();
            throw;
        }
    }

    /*
      Provide markup tag specific pushToken methods
    */

    /**
     * pushSToken
     * @param token token to push
     * @param flush do we flush output
     *
     * Push the start token token onto the output token stream flushing skipped tokens before output
     * if requested.
     */
    inline void pushSToken(int token) {

        // push a new start token
        pushToken(antlr::RefToken(antlr::Token::create(tokenPool, token, STARTTOKEN)));
    }

    inline void pushSSkipToken(int token) {

        // push a new start token
        pushSkipToken(antlr::RefToken(antlr::Token::create(tokenPool, token, STARTTOKEN)));
    }

    inline void pushSTokenFlush(int token) {

        // push a new start token
        pushTokenFlush(antlr::RefToken(antlr::Token::create(tokenPool, token, STARTTOKEN)));
    }

    /**
     * pushEToken
     * @param token token to push
     * @param flush do we flush output
     *
     * Push the end token token onto the output token stream no flushing skipped tokens before output.
     */
    inline void pushEToken(int token) {

        // push a new end token
        pushToken(antlr::RefToken(antlr::Token::create(tokenPool, token, ENDTOKEN)));
    }

    inline void pushESkipToken(int token) {

        // push a new end token
        pushSkipToken(antlr::RefToken(antlr::Token::create(tokenPool, token, ENDTOKEN)));
     }

    /**
     * consume
     *
     * Consume the current token.
     */
    void consume() {

        // push the token onto the correct output stream
        pushCorrectToken();

        // rest of consume process
        srcMLParser::consume();

        // consume any skipped tokens
        while (consumeSkippedToken())
            ;
    }

    /**
     * consumeSkippedTokens
     *
     * Consume skip tokens if any and indicate if any where consumed.
     *
     * @returns if consumed any skip tokens.
     */
    bool consumeSkippedToken() {

        // most tokens need none of the handling, which is out of the way of this check
        const int la = srcMLParser::LA(1);
        if (la >= 0 && la < MAX_TOKEN_TYPES && !handledTokens[la])
            return false;

        return consumeHandledToken();
    }

    /**
     * consumeHandledToken
     *
     * Consume a skip token, or a token parsed specially, for consumeSkippedToken().
     *
     * @returns if consumed any skip tokens.
     */
    bool consumeHandledToken() {

        if (isSkipToken(srcMLParser::LA(1))) {

            switch (srcMLParser::LA(1)) {
            case srcMLParser::CONTROL_CHAR:
            {
                auto controlElement = antlr::RefToken(antlr::Token::create(tokenPool, LA(1), EMPTYTOKEN));
                int n = LT(1)->getText()[0];
                char outar[20 + 2 + 1];
                snprintf(outar, 22, "0x%02x", n);
                controlElement->setText(outar);
                pushSkipToken(std::move(controlElement));
                srcMLParser::consume();

                break;
            }
            case srcMLParser::BLOCK_COMMENT_START:

                pushSSkipToken(srcMLParser::SCOMMENT);
                pushSkipToken();
                srcMLParser::consume();

                open_comments.push(srcMLParser::SCOMMENT);

                break;

            case srcMLParser::LINE_DOXYGEN_COMMENT_START:

                pushSSkipToken(srcMLParser::SLINE_DOXYGEN_COMMENT);
                pushSkipToken();
                srcMLParser::consume();

                open_comments.push(srcMLParser::SLINE_DOXYGEN_COMMENT);

                break;

            case srcMLParser::LINE_DOXYGEN_COMMENT_END:

                open_comments.pop();

                if (srcMLParser::LT(1)->getText().back() != '\n') {
                    pushSkipToken();
                    srcMLParser::consume();
                    pushESkipToken(srcMLParser::SLINE_DOXYGEN_COMMENT);
                } else {
                    pushESkipToken(srcMLParser::SLINE_DOXYGEN_COMMENT);
                    pushSkipToken();
                    srcMLParser::consume();
                }

                break;

            case srcMLParser::DOXYGEN_COMMENT_START:

                pushSSkipToken(srcMLParser::SDOXYGEN_COMMENT);
                pushSkipToken();
                srcMLParser::consume();

                open_comments.push(srcMLParser::SDOXYGEN_COMMENT);

                break;

            case srcMLParser::WHOLE_COMMENT:

                pushSSkipToken(srcMLParser::SCOMMENT);
                pushSkipToken();
                srcMLParser::consume();
                pushESkipToken(srcMLParser::SCOMMENT);

                break;

            case srcMLParser::BLOCK_COMMENT_END:

                open_comments.pop();

                pushSkipToken();
                srcMLParser::consume();
                pushESkipToken(srcMLParser::SCOMMENT);

                break;

            case srcMLParser::DOXYGEN_COMMENT_END:

                open_comments.pop();

                pushSkipToken();
                srcMLParser::consume();
                pushESkipToken(srcMLParser::SDOXYGEN_COMMENT);

                break;

            case srcMLParser::JAVADOC_COMMENT_END:

                open_comments.pop();

                pushSkipToken();
                srcMLParser::consume();
                pushESkipToken(srcMLParser::SJAVADOC_COMMENT);

                break;

            case srcMLParser::JAVADOC_COMMENT_START:

                pushSSkipToken(srcMLParser::SJAVADOC_COMMENT);
                pushSkipToken();
                srcMLParser::consume();

                open_comments.push(srcMLParser::SJAVADOC_COMMENT);

                break;

            case srcMLParser::LINE_COMMENT_START:

                pushSSkipToken(srcMLParser::SLINECOMMENT);
                pushSkipToken();
                srcMLParser::consume();

                open_comments.push(srcMLParser::SLINECOMMENT);

                break;

            case srcMLParser::LINE_COMMENT_END:

                open_comments.pop();

                if (srcMLParser::LT(1)->getText().back() != '\n') {
                    pushSkipToken();
                    srcMLParser::consume();
                    pushESkipToken(srcMLParser::SLINECOMMENT);
                } else {
                    pushESkipToken(srcMLParser::SLINECOMMENT);
                    pushSkipToken();
                    srcMLParser::consume();
                }

                break;

            case srcMLParser::HASHBANG_COMMENT_START:

                pushSSkipToken(srcMLParser::SHASHBANG_COMMENT);
                pushSkipToken();
                srcMLParser::consume();

                open_comments.push(srcMLParser::SHASHBANG_COMMENT);

                break;

            case srcMLParser::HASHBANG_COMMENT_END:

                open_comments.pop();

                if (srcMLParser::LT(1)->getText().back() != '\n') {
                    pushSkipToken();
                    srcMLParser::consume();
                    pushESkipToken(srcMLParser::SHASHBANG_COMMENT);
                } else {
                    pushESkipToken(srcMLParser::SHASHBANG_COMMENT);
                    pushSkipToken();
                    srcMLParser::consume();
                }


                break;

            case srcMLParser::HASHTAG_COMMENT_START:

                pushSSkipToken(srcMLParser::SHASHTAG_COMMENT);
                pushSkipToken();
                srcMLParser::consume();

                open_comments.push(srcMLParser::SHASHTAG_COMMENT);

                break;

            case srcMLParser::HASHTAG_COMMENT_END:

                open_comments.pop();

                if (srcMLParser::LT(1)->getText().back() != '\n') {
                    pushSkipToken();
                    srcMLParser::consume();
                    pushESkipToken(srcMLParser::SHASHTAG_COMMENT);
                } else {
                    pushESkipToken(srcMLParser::SHASHTAG_COMMENT);
                    pushSkipToken();
                    srcMLParser::consume();
                }

                // null out any inserted terminate after a comment
                if (srcMLParser::LT(1)->getType() == srcMLParser::TERMINATE &&
                    srcMLParser::LT(1)->getText() == "") {
                    srcMLParser::LT(1)->setType(srcMLParser::SNOP);
                }

                break;

            case srcMLParser::HTML_COMMENT_START:

                pushSSkipToken(srcMLParser::SHTML_COMMENT);
                pushSkipToken();
                srcMLParser::consume();

                open_comments.push(srcMLParser::SHTML_COMMENT);

                break;

            case srcMLParser::HTML_COMMENT_END:

                open_comments.pop();

                pushSkipToken();
                srcMLParser::consume();
                pushESkipToken(srcMLParser::SHTML_COMMENT);

                break;

            case srcMLParser::CMAKE_BLOCK_COMMENT_START:

                pushSSkipToken(srcMLParser::SCOMMENT);
                pushSkipToken();
                srcMLParser::consume();

                open_comments.push(srcMLParser::SCOMMENT);

                break;

            case srcMLParser::CMAKE_BLOCK_COMMENT_END:

                open_comments.pop();

                pushSkipToken();
                srcMLParser::consume();
                pushESkipToken(srcMLParser::SCOMMENT);

                break;

            default:
                // skipped tokens are put on a special buffer
                pushSkipToken();
                srcMLParser::consume();

                break;
            }

            return true;
        }

        // if we are handling a preprocessor element already, don't start nested handling
        if (inskip)
            return false;

        // if we are in an attribute, finish then handle the preprocessor
        if (inAttribute)
            return false;

        // preprocessor (unless we already are in one)
        if (isoption(options, SRCML_PARSER_OPTION_CPP) && srcMLParser::LA(1) == srcMLParser::PREPROC) {

            // start preprocessor handling
            inskip = true;

            // use preprocessor token buffers
            pouttb = &pretb;
            pskiptb = &skippretb;

            // parse preprocessor statement stopping at EOL
            const auto modes = srcMLParser::size();
            try {

                srcMLParser::preprocessor();

            } catch(...) {

                // a preprocessor statement that does not parse leaves its modes, e.g., during a guess
                while (srcMLParser::size() > modes)
                    srcMLParser::endMode();
            }

            // flush remaining whitespace from preprocessor handling onto preprocessor buffer
            pretb.insert(pretb.end(), std::make_move_iterator(skippretb.begin()), std::make_move_iterator(skippretb.end()));
            skippretb.clear();

            // move back to normal buffer
            pskiptb = &skiptb;
            pouttb = &tb;

            // put preprocessor buffer into skipped buffer, which is most often empty
            if (skiptb.empty()) {
                skiptb.swap(pretb);
            } else {
                skiptb.insert(skiptb.end(), std::make_move_iterator(pretb.begin()), std::make_move_iterator(pretb.end()));
                pretb.clear();
            }

            // stop preprocessor handling
            inskip = false;

            return true;
        }

        // macro call
        if (srcMLParser::LA(1) == srcMLParser::MACRO_NAME) {

            inskip = true;

            // use preprocessor token buffers
            pouttb = &pretb;
            pskiptb = &skippretb;

            // parse macro_call
            srcMLParser::macro_pattern_call();

            // flush remaining whitespace from preprocessor handling onto preprocessor buffer
            pretb.insert(pretb.end(), std::make_move_iterator(skippretb.begin()), std::make_move_iterator(skippretb.end()));
            skippretb.clear();

            // move back to normal buffer
            pskiptb = &skiptb;
            pouttb = &tb;

            // put preprocessor buffer into skipped buffer, which is most often empty
            if (skiptb.empty()) {
                skiptb.swap(pretb);
            } else {
                skiptb.insert(skiptb.end(), std::make_move_iterator(pretb.begin()), std::make_move_iterator(pretb.end()));
                pretb.clear();
            }

            inskip = false;
            return true;

        }

        // c attribute
        if (!inAttribute && srcMLParser::LA(1) == srcMLParser::C_ATTRIBUTE) {

            inAttribute = true;

            // use preprocessor token buffers
            pouttb = &pretb;
            pskiptb = &skippretb;

            // parse c attribute
            try {

                srcMLParser::attribute_c();

            } catch(...) {}

            // flush remaining whitespace from preprocessor handling onto preprocessor buffer
            pretb.insert(pretb.end(), std::make_move_iterator(skippretb.begin()), std::make_move_iterator(skippretb.end()));
            skippretb.clear();

            // move back to normal buffer
            pskiptb = &skiptb;
            pouttb = &tb;

            // put preprocessor buffer into skipped buffer, which is most often empty
            if (skiptb.empty()) {
                skiptb.swap(pretb);
            } else {
                skiptb.insert(skiptb.end(), std::make_move_iterator(pretb.begin()), std::make_move_iterator(pretb.end()));
                pretb.clear();
            }

            inAttribute = false;

            return true;
        }

        if (srcMLParser::LA(1) == srcMLParser::VISUAL_CXX_ASM) {

            // start preprocessor handling
            inskip = true;

            // use preprocessor token buffers
            pouttb = &pretb;
            pskiptb = &skippretb;

            // parse preprocessor statement stopping at EOL
            try {

                srcMLParser::visual_cxx_asm_declaration();

            } catch(...) {}

            // flush remaining whitespace from preprocessor handling onto preprocessor buffer
            pretb.insert(pretb.end(), std::make_move_iterator(skippretb.begin()), std::make_move_iterator(skippretb.end()));
            skippretb.clear();

            // move back to normal buffer
            pskiptb = &skiptb;
            pouttb = &tb;

            // put preprocessor buffer into skipped buffer, which is most often empty
            if (skiptb.empty()) {
                skiptb.swap(pretb);
            } else {
                skiptb.insert(skiptb.end(), std::make_move_iterator(pretb.begin()), std::make_move_iterator(pretb.end()));
                pretb.clear();
            }

            // stop preprocessor handling
            inskip = false;

            return true;
        }

        if (srcMLParser::LA(1) == srcMLParser::TRAILING_HTML_COMMENT_START) {
            // start "trailing HTML comment" handling
            inskip = true;

            // use preprocessor token buffers
            pouttb = &pretb;
            pskiptb = &skippretb;

            // parse the trailing HTML comment stopping at EOL
            try {
                srcMLParser::trailing_html_comment_js();
            } catch (...) {}

            // flush remaining whitespace from preprocessor handling onto preprocessor buffer
            pretb.insert(pretb.end(), std::make_move_iterator(skippretb.begin()), std::make_move_iterator(skippretb.end()));
            skippretb.clear();

            // move back to normal buffer
            pskiptb = &skiptb;
            pouttb = &tb;

            // put preprocessor buffer into skipped buffer, which is most often empty
            if (skiptb.empty()) {
                skiptb.swap(pretb);
            } else {
                skiptb.insert(skiptb.end(), std::make_move_iterator(pretb.begin()), std::make_move_iterator(pretb.end()));
                pretb.clear();
            }

            // stop preprocessor handling
            inskip = false;

            return true;
        }

        // no white space or preprocessor tokens were skipped
        return false;
    }

    /**
     * flushSkip
     *
     * Flush any skipped tokens to the output token stream.
     */
    inline void flushSkip() {
        flushSkip(output());
    }

    /**
     * SkipBufferSize
     *
     * Delegate to get the number of the skipped elements.
     *
     * @returns the number of skipped elements
     */
    inline int SkipBufferSize() {
        return (int)skiptb.size();
    }

    /**
     * flushSkip
     * @param rf list of antlr tokens
     *
     * Flush any skipped tokens to the output token stream.
     */
    inline void flushSkip(std::deque<antlr::RefToken>& rf) {

        // the skip buffer is most often empty
        if (skip().empty())
            return;

        for (auto& token : skip())
            rf.emplace_back(std::move(token));
        skip().clear();
    }

    inline void completeSkip() {

        if (!open_comments.empty()) {
            pushESkipToken(open_comments.top());
            open_comments.pop();
        }
    }

    /*
      Provide TokenStream interface
    */

    /**
     * nextToken
     *
     * Get the next token in the output token stream.
     *
     * @returns the next token in the output token stream.
     */
    const antlr::RefToken& nextToken() {

        // assume primed
        tb.pop_front();

        // fill the token buffer if it is empty
        if (tb.empty())
            fillTokenBuffer();

        if (tb.empty())
            consume();

        while (paused)
            fillTokenBuffer();

        // pop and send back the top token
        const antlr::RefToken& tok = std::move(tb.front());

        return tok;
    }

    TokenVector* nextTokens() final {

        // move all tokens from the deque into the vector for batch output
        tbvec.clear();
        for (auto& token : tb)
            tbvec.emplace_back(std::move(token));
        tb.clear();

        fillTokenBuffer();

        if (tb.empty())
            consume();

        while (paused)
            fillTokenBuffer();

        // move the new tokens from the deque into the vector
        for (auto& token : tb)
            tbvec.emplace_back(std::move(token));
        tb.clear();

        return &tbvec;
    }

    /**
     * pushToken
     * @param rtoken token to push onto output stream
     *
     * Push the token onto the output token stream.
     */
    inline void pushToken(const antlr::RefToken& rtoken) {

        // don't push any tokens during guessing stage
        if (srcMLParser::guessing)
            return;

        // push the new token into the token buffer
        output().emplace_back(rtoken);
    }

    inline void pushToken(antlr::RefToken&& rtoken) {

        if (srcMLParser::guessing)
            return;

        output().emplace_back(std::move(rtoken));
    }

    /**
     * pushTokenFlush
     * @param rtoken token to push onto output stream
     *
     * Push the token onto the output token stream flushing skip tokens
     */
    void pushTokenFlush(const antlr::RefToken& rtoken) {

        // don't push any tokens during guessing stage
        if (srcMLParser::guessing)
            return;

        // if it isn't an end token flush whitespace tokens
        flushSkip(output());

        // push the new token into the token buffer
        output().emplace_back(rtoken);
    }

    void pushTokenFlush(antlr::RefToken&& rtoken) {

        if (srcMLParser::guessing)
            return;

        flushSkip(output());

        output().emplace_back(std::move(rtoken));
    }

    /**
     * output
     *
     * Get output buffer list.
     *
     * @returns the output buffer.
     */
    inline std::deque<antlr::RefToken>& output() {
        return *pouttb;
    }

    /**
     * skip
     *
     * Get the skip buffer.
     *
     * @returns the skip buffer.
     */
    inline std::deque<antlr::RefToken>& skip() {
        return *pskiptb;
    }

    /**
     * pushSkipToken
     * @param rtoken a skip token to push
     *
     * Push the skipped token onto the output token stream
     */
    inline void pushSkipToken(const antlr::RefToken& rtoken) {

        // don't push any tokens during guessing stage
        if (srcMLParser::guessing)
            return;

        // push the new token into the token buffer
        skip().emplace_back(rtoken);
    }

    inline void pushSkipToken(antlr::RefToken&& rtoken) {

        if (srcMLParser::guessing)
            return;

        skip().emplace_back(std::move(rtoken));
    }

    /**
     * pushCorrectToken
     *
     * Push the current token to correct buffer.
     */
    inline void pushCorrectToken() {

        pushCorrectToken(srcMLParser::LT(1));
    }

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"

    /**
     * pushCorrecToken
     * @param rtoken a token to push (not used)
     *
     * Push the a token onto the correct buffer.
     */
    inline void pushCorrectToken(const antlr::RefToken& /* rtoken */) {

        if (isSkipToken(srcMLParser::LA(1)))

            // push the token
            pushSkipToken();

        else

            // push the token
            pushToken();
    }

#pragma GCC diagnostic pop

    /**
     * pushToken
     *
     * Push the current token onto the output token stream.
     */
    inline void pushToken() {

        pushTokenFlush(srcMLParser::LT(1));
    }

    /**
     * pushSkipToken
     *
     * Push the current skip token onto the output token stream.
     */
    inline void pushSkipToken() {

        pushSkipToken(srcMLParser::LT(1));
    }

    /**
     * CurrentToken
     *
     * Get the current token (last added).
     *
     * @returns the current token (last added).
     */
    inline antlr::RefToken* CurrentToken() {

        return &(output().back());
    }

    /** pool of tokens of the thread of the parser */
    antlr::Token::FreeTokens::List& tokenPool = antlr::Token::FreeTokens::local();

    antlr::RefToken pausetoken = nullptr;

    /** abstract method for pausing the output of tokens */
    void pauseStream() {
        pausetoken = *CurrentToken();
        paused = true;
    }

    /** abstract method for resuming the output of tokens */
    void resumeStream() {
        pausetoken = nullptr;
        paused = false;
    }

    /** abstract method for indicating if the stream is paused */
    bool isPaused() {
        return paused;
    }

    /** abstract method for indicating if skipped tokens, e.g., a preprocessor line, are being parsed */
    bool inSkippedTokens() const {
        return inskip;
    }

    /** abstract method for replacing start of stream with a NOP */
    void nopStreamStart() {

        if (!paused)
            return;

        if (pausetoken->getType() != output().back()->getType())
            return;

        pausetoken->setType(SNOP);
        output().back()->setType(SNOP);

        resumeStream();
    }

private:

    /** parser options */
    OPTION_TYPE & options;

    /** number of token types in the table of tokens that consumeSkippedToken() handles */
    static constexpr int MAX_TOKEN_TYPES = 2048;

    /** token types that consumeSkippedToken() handles, from handledTokenTable() */
    const bool* handledTokens = nullptr;

    /** if in a skip */
    bool inskip = false;

    /** if in an attribute */
    bool inAttribute = false;

    /** token buffer */
    std::deque<antlr::RefToken> tb;

    /** token buffer as a vector for nextTokens() batch output */
    TokenVector tbvec;

    /** skipped token buffer */
    std::deque<antlr::RefToken> skiptb;

    /** preprocessor buffer */
    std::deque<antlr::RefToken> pretb;

    /** preprocessor skipped token buffer */
    std::deque<antlr::RefToken> skippretb;

    /** current token buffer */
    std::deque<antlr::RefToken>* pouttb;

    /** current skipped token buffer */
    std::deque<antlr::RefToken>* pskiptb;

    /** any output is paused */
    bool paused = false;

    /** open position elements */
    // std::stack<antlr::RefToken> ends;

    /** open comments */
    std::stack<int> open_comments;
};

inline void TokenParser::startElement(int id) { static_cast<StreamMLParser*>(this)->startElement(id); }
inline void TokenParser::startNoSkipElement(int id) { static_cast<StreamMLParser*>(this)->startNoSkipElement(id); }
inline void TokenParser::endElement(int id) { static_cast<StreamMLParser*>(this)->endElement(id); }
inline void TokenParser::endPlainElement(int id) { static_cast<StreamMLParser*>(this)->endPlainElement(id); }
inline void TokenParser::emptyElement(int id) { static_cast<StreamMLParser*>(this)->emptyElement(id); }
inline void TokenParser::addElement(int id) { static_cast<StreamMLParser*>(this)->addElement(id); }
inline void TokenParser::completeSkip() { static_cast<StreamMLParser*>(this)->completeSkip(); }
inline void TokenParser::flushSkip() { static_cast<StreamMLParser*>(this)->flushSkip(); }
inline int TokenParser::SkipBufferSize() { return static_cast<StreamMLParser*>(this)->SkipBufferSize(); }
inline antlr::RefToken* TokenParser::CurrentToken() { return static_cast<StreamMLParser*>(this)->CurrentToken(); }
inline void TokenParser::pauseStream() { static_cast<StreamMLParser*>(this)->pauseStream(); }
inline void TokenParser::resumeStream() { static_cast<StreamMLParser*>(this)->resumeStream(); }
inline bool TokenParser::isPaused() { return static_cast<StreamMLParser*>(this)->isPaused(); }
inline bool TokenParser::inSkippedTokens() const { return static_cast<const StreamMLParser*>(this)->inSkippedTokens(); }
inline void TokenParser::nopStreamStart() { static_cast<StreamMLParser*>(this)->nopStreamStart(); }

#endif
