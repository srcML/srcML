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

#include <stack>
#include <array>
#include <cassert>
#include <cstdlib>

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
    friend class srcMLParser;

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

        sharedElementTokens = &sharedElements();

        handledTokens = handledTokenTable();

        srcMLParser::startUnit();
    }

    /**
     * ~StreamMLParser
     *
     * Destructor.
     */
    ~StreamMLParser() {}

    void setLeadingSpace(const antlr::RefToken& space) {
        leadingSpace = &space;
        srcMLParser::tokens->setSpace(space.get());
    }

    /**
     * startElement
     * @param id element to start
     *
     * Starts an element id (xml tag).
    */
    void startElement(int id) {

        if (ModeStack::canPush() && !srcMLParser::guessing && output().hasRoom(skip().size() + 1)) {

            // the outer element of a name has no token, except with positions, which pair the start and end tokens
            if (id == srcMLParser::SONAME && !isoption(options, SRCML_PARSER_OPTION_POSITION)) {
                output().appendMovedFitting(skip());
                ModeStack::push(id);
                return;
            }

            if (const antlr::RefToken* shared = sharedElementToken(id, STARTTOKEN)) {
                output().appendMovedFitting(skip());
                output().emplace_back_fitting(*shared);
                ModeStack::push(id);
                return;
            }
        }

        startElementSlow(id);
    }

    ANTLR_NOINLINE void startElementSlow(int id) {

        ModeStack::push(id);

        // the outer element of a name is not output, so it needs no token, except with positions, which pair the
        // start and end tokens
        if (id == srcMLParser::SONAME && !isoption(options, SRCML_PARSER_OPTION_POSITION)) {
            if (!srcMLParser::guessing)
                flushSkip(output());
            return;
        }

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

        ModeStack::push(id);
        pushSToken(id);
    }

    /**
     * endElement
     * @param id element to end
     *
     * End an element id (xml tag).
     */
    void endElement(int id) {

        if (!srcMLParser::guessing && id != srcMLParser::SNOP && id != srcMLParser::SONAME && !output().full()
            && !(srcMLParser::getMode() & (srcMLParser::MODE_ISSUE_EMPTY_AT_POP | srcMLParser::MODE_INCLUDE_ATTRIBUTE)).any()
            && !st.empty() && elements.size() > st.back().elementsStart) {
            if (const antlr::RefToken* shared = sharedElementToken(id, ENDTOKEN)) {
                output().emplace_back(*shared);
                elements.pop_back();
                return;
            }
        }

        endElementSlow(id);
    }

    ANTLR_NOINLINE void endElementSlow(int id) {

        // an element changed to a NOP or an outer name is not output, so it needs no end token, except with
        // positions, which pair the start and end tokens
        const bool nop = (id == srcMLParser::SNOP || id == srcMLParser::SONAME) && !isoption(options, SRCML_PARSER_OPTION_POSITION);

        if (!nop && (srcMLParser::getMode() & srcMLParser::MODE_ISSUE_EMPTY_AT_POP).any())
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

        if (!nop)
            pushEToken(id);
        ModeStack::pop();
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
        pushTokenFlush(elementToken(id, EMPTYTOKEN));
    }

    /**
     * addElement
     * @param id element to add
     *
     * Starts an element id that is output when mode ends.
     */
    void addElement(int id) {

        ModeStack::push(id);
    }

    /**
     * getOutputBuffer
     *
     * Returns the current token buffer for elements.
     */
    TokenVector* getOutputBuffer() {

        // tokens already returned one at a time are not in the buffer
        if (pouttb == &tb && tbfront) {
            tb.erase(tb.begin(), tb.begin() + static_cast<std::ptrdiff_t>(tbfront));
            tbfront = 0;
        }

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

            // a token that the start rules leave unconsumed is output as text
            if (LA(1) != antlr::Token::EOF_TYPE && loopStalled(startProgress, 0)) {

                consume();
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

            case LANGUAGE_OPENQASM:
                srcMLParser::start_openqasm_impl();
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

    // progress of the calls to the start rules
    LoopProgress startProgress;

    void reportLoopStall(int grammarLine) override {

        if (grammarLine)
            fprintf(stderr, "srcml: parser loop at srcMLParser.g:%d made no progress at input line %d, column %d\n",
                    grammarLine, LT(1)->getLine(), LT(1)->getColumn());
        else
            fprintf(stderr, "srcml: parser made no progress at input line %d, column %d\n", LT(1)->getLine(), LT(1)->getColumn());

        if (std::getenv("SRCML_ABORT_ON_PARSER_STALL"))
            std::abort();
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
        pushToken(elementToken(token, STARTTOKEN));
    }

    inline void pushSSkipToken(int token) {

        // push a new start token
        pushSkipToken(elementToken(token, STARTTOKEN));
    }

    ANTLR_ALWAYS_INLINE void pushSTokenFlush(int token) {

        // almost always, not guessing, and the shared start token exists, after any skipped tokens
        if (!srcMLParser::guessing) {
            if (const antlr::RefToken* shared = sharedElementToken(token, STARTTOKEN)) {
                flushSkip(output());
                output().emplace_back(*shared);
                return;
            }
        }

        pushSTokenFlushSlow(token);
    }

    // a start token while guessing, or not yet shared
    ANTLR_NOINLINE void pushSTokenFlushSlow(int token) {

        pushTokenFlush(elementToken(token, STARTTOKEN));
    }

    /**
     * pushEToken
     * @param token token to push
     * @param flush do we flush output
     *
     * Push the end token token onto the output token stream no flushing skipped tokens before output.
     */
    ANTLR_ALWAYS_INLINE void pushEToken(int token) {

        // almost always, not guessing, and the shared end token exists
        if (!srcMLParser::guessing) {
            if (const antlr::RefToken* shared = sharedElementToken(token, ENDTOKEN)) {
                output().emplace_back(*shared);
                return;
            }
        }

        pushETokenSlow(token);
    }

    // an end token while guessing, or not yet shared
    ANTLR_NOINLINE void pushETokenSlow(int token) {

        pushToken(elementToken(token, ENDTOKEN));
    }

    inline void pushESkipToken(int token) {

        // push a new end token
        pushSkipToken(elementToken(token, ENDTOKEN));
     }

    /**
     * consume
     *
     * Consume the current token.
     */
    void streamConsume() {

        const int la = srcMLParser::LA(1);

        if (!srcMLParser::guessing) {
            auto& input = *srcMLParser::tokens;
            if (isSkipToken(la)) {
                skip().emplace_back(input.takeLT1());
            } else {
                flushSkip(output());
                output().emplace_back(input.takeLT1());
            }
        }

        // rest of consume process
        srcMLParser::parserConsume(la);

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
    ANTLR_ALWAYS_INLINE bool consumeSkippedToken() {

        // most tokens need none of the handling, which is out of the way of this check
        const int la = srcMLParser::LA(1);

        // a space that the token buffer keeps as a flag of the token is skipped before the token
        antlr::Token* token = srcMLParser::tokens->la1();
        if (token->leadingSpace && !srcMLParser::guessing) {
            token->leadingSpace = false;
            pushSkipToken(*leadingSpace);
        }
        if (la >= 0 && la < MAX_TOKEN_TYPES && !handledTokens[la])
            return false;

        // most of the handled tokens are whitespace and newlines, which are only skipped, as in consumeHandledToken()
        if (la == srcMLParser::WS || (la == srcMLParser::EOL && !inskip)) {
            pushSkipToken();
            srcMLParser::parserConsume(la);
            return true;
        }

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
                srcMLParser::parserConsume();

                break;
            }
            case srcMLParser::BLOCK_COMMENT_START:

                pushSSkipToken(srcMLParser::SCOMMENT);
                pushSkipToken();
                srcMLParser::parserConsume();

                open_comments.push(srcMLParser::SCOMMENT);

                break;

            case srcMLParser::LINE_DOXYGEN_COMMENT_START:

                pushSSkipToken(srcMLParser::SLINE_DOXYGEN_COMMENT);
                pushSkipToken();
                srcMLParser::parserConsume();

                open_comments.push(srcMLParser::SLINE_DOXYGEN_COMMENT);

                break;

            case srcMLParser::LINE_DOXYGEN_COMMENT_END:

                open_comments.pop();

                if (srcMLParser::LT(1)->getText().back() != '\n') {
                    pushSkipToken();
                    srcMLParser::parserConsume();
                    pushESkipToken(srcMLParser::SLINE_DOXYGEN_COMMENT);
                } else {
                    pushESkipToken(srcMLParser::SLINE_DOXYGEN_COMMENT);
                    pushSkipToken();
                    srcMLParser::parserConsume();
                }

                break;

            case srcMLParser::DOXYGEN_COMMENT_START:

                pushSSkipToken(srcMLParser::SDOXYGEN_COMMENT);
                pushSkipToken();
                srcMLParser::parserConsume();

                open_comments.push(srcMLParser::SDOXYGEN_COMMENT);

                break;

            case srcMLParser::WHOLE_COMMENT:

                pushSSkipToken(srcMLParser::SCOMMENT);
                pushSkipToken();
                srcMLParser::parserConsume();
                pushESkipToken(srcMLParser::SCOMMENT);

                break;

            case srcMLParser::BLOCK_COMMENT_END:

                open_comments.pop();

                pushSkipToken();
                srcMLParser::parserConsume();
                pushESkipToken(srcMLParser::SCOMMENT);

                break;

            case srcMLParser::DOXYGEN_COMMENT_END:

                open_comments.pop();

                pushSkipToken();
                srcMLParser::parserConsume();
                pushESkipToken(srcMLParser::SDOXYGEN_COMMENT);

                break;

            case srcMLParser::JAVADOC_COMMENT_END:

                open_comments.pop();

                pushSkipToken();
                srcMLParser::parserConsume();
                pushESkipToken(srcMLParser::SJAVADOC_COMMENT);

                break;

            case srcMLParser::JAVADOC_COMMENT_START:

                pushSSkipToken(srcMLParser::SJAVADOC_COMMENT);
                pushSkipToken();
                srcMLParser::parserConsume();

                open_comments.push(srcMLParser::SJAVADOC_COMMENT);

                break;

            case srcMLParser::LINE_COMMENT_START:

                pushSSkipToken(srcMLParser::SLINECOMMENT);
                pushSkipToken();
                srcMLParser::parserConsume();

                open_comments.push(srcMLParser::SLINECOMMENT);

                break;

            case srcMLParser::LINE_COMMENT_END:

                open_comments.pop();

                if (srcMLParser::LT(1)->getText().back() != '\n') {
                    pushSkipToken();
                    srcMLParser::parserConsume();
                    pushESkipToken(srcMLParser::SLINECOMMENT);
                } else {
                    pushESkipToken(srcMLParser::SLINECOMMENT);
                    pushSkipToken();
                    srcMLParser::parserConsume();
                }

                break;

            case srcMLParser::HASHBANG_COMMENT_START:

                pushSSkipToken(srcMLParser::SHASHBANG_COMMENT);
                pushSkipToken();
                srcMLParser::parserConsume();

                open_comments.push(srcMLParser::SHASHBANG_COMMENT);

                break;

            case srcMLParser::HASHBANG_COMMENT_END:

                open_comments.pop();

                if (srcMLParser::LT(1)->getText().back() != '\n') {
                    pushSkipToken();
                    srcMLParser::parserConsume();
                    pushESkipToken(srcMLParser::SHASHBANG_COMMENT);
                } else {
                    pushESkipToken(srcMLParser::SHASHBANG_COMMENT);
                    pushSkipToken();
                    srcMLParser::parserConsume();
                }


                break;

            case srcMLParser::HASHTAG_COMMENT_START:

                pushSSkipToken(srcMLParser::SHASHTAG_COMMENT);
                pushSkipToken();
                srcMLParser::parserConsume();

                open_comments.push(srcMLParser::SHASHTAG_COMMENT);

                break;

            case srcMLParser::HASHTAG_COMMENT_END:

                open_comments.pop();

                if (srcMLParser::LT(1)->getText().back() != '\n') {
                    pushSkipToken();
                    srcMLParser::parserConsume();
                    pushESkipToken(srcMLParser::SHASHTAG_COMMENT);
                } else {
                    pushESkipToken(srcMLParser::SHASHTAG_COMMENT);
                    pushSkipToken();
                    srcMLParser::parserConsume();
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
                srcMLParser::parserConsume();

                open_comments.push(srcMLParser::SHTML_COMMENT);

                break;

            case srcMLParser::HTML_COMMENT_END:

                open_comments.pop();

                pushSkipToken();
                srcMLParser::parserConsume();
                pushESkipToken(srcMLParser::SHTML_COMMENT);

                break;

            case srcMLParser::CMAKE_BLOCK_COMMENT_START:

                pushSSkipToken(srcMLParser::SCOMMENT);
                pushSkipToken();
                srcMLParser::parserConsume();

                open_comments.push(srcMLParser::SCOMMENT);

                break;

            case srcMLParser::CMAKE_BLOCK_COMMENT_END:

                open_comments.pop();

                pushSkipToken();
                srcMLParser::parserConsume();
                pushESkipToken(srcMLParser::SCOMMENT);

                break;

            default:
                // skipped tokens are put on a special buffer
                pushSkipToken();
                srcMLParser::parserConsume();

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
            pretb.appendMoved(skippretb);

            // move back to normal buffer
            pskiptb = &skiptb;
            pouttb = &tb;

            // put preprocessor buffer into skipped buffer, which is most often empty
            if (skiptb.empty()) {
                skiptb.swap(pretb);
            } else {
                skiptb.appendMoved(pretb);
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
            pretb.appendMoved(skippretb);

            // move back to normal buffer
            pskiptb = &skiptb;
            pouttb = &tb;

            // put preprocessor buffer into skipped buffer, which is most often empty
            if (skiptb.empty()) {
                skiptb.swap(pretb);
            } else {
                skiptb.appendMoved(pretb);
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
            pretb.appendMoved(skippretb);

            // move back to normal buffer
            pskiptb = &skiptb;
            pouttb = &tb;

            // put preprocessor buffer into skipped buffer, which is most often empty
            if (skiptb.empty()) {
                skiptb.swap(pretb);
            } else {
                skiptb.appendMoved(pretb);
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
            pretb.appendMoved(skippretb);

            // move back to normal buffer
            pskiptb = &skiptb;
            pouttb = &tb;

            // put preprocessor buffer into skipped buffer, which is most often empty
            if (skiptb.empty()) {
                skiptb.swap(pretb);
            } else {
                skiptb.appendMoved(pretb);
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
            pretb.appendMoved(skippretb);

            // move back to normal buffer
            pskiptb = &skiptb;
            pouttb = &tb;

            // put preprocessor buffer into skipped buffer, which is most often empty
            if (skiptb.empty()) {
                skiptb.swap(pretb);
            } else {
                skiptb.appendMoved(pretb);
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
    inline void flushSkip(TokenVector& rf) {

        // the skip buffer is most often empty
        if (skip().empty())
            return;

        for (auto& token : skip())
            rf.emplace_back(std::move(token));
        skip().clearReleased();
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

        // assume primed, where the returned tokens are before the front
        ++tbfront;

        // fill the token buffer if it is empty
        if (tbfront >= tb.size()) {
            tb.clear();
            tbfront = 0;
            fillTokenBuffer();
        }

        if (tb.empty())
            consume();

        while (paused)
            fillTokenBuffer();

        // send back the top token
        return tb[tbfront];
    }

    TokenVector* nextTokens() final {

        // the tokens returned before were all output and released
        tb.clearReleased();
        tbfront = 0;

        fillTokenBuffer();

        if (tb.empty())
            consume();

        while (paused)
            fillTokenBuffer();

        return &tb;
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
    inline TokenVector& output() {
        return *pouttb;
    }

    /**
     * skip
     *
     * Get the skip buffer.
     *
     * @returns the skip buffer.
     */
    inline TokenVector& skip() {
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

        // don't push any tokens during guessing stage
        if (srcMLParser::guessing)
            return;

        // the current token is moved out of the token buffer, which removes it when consumed
        pushTokenFlush(srcMLParser::tokens->takeLT1());
    }

    /**
     * pushSkipToken
     *
     * Push the current skip token onto the output token stream.
     */
    inline void pushSkipToken() {

        // don't push any tokens during guessing stage
        if (srcMLParser::guessing)
            return;

        // the current token is moved out of the token buffer, which removes it when consumed
        pushSkipToken(srcMLParser::tokens->takeLT1());
    }

    ANTLR_ALWAYS_INLINE const antlr::RefToken* sharedElementToken(int type, int category) const {

        if (sharedElementTokens && type >= 0 && type < MAX_SHARED_ELEMENT_TYPES) {
            const antlr::RefToken& shared = (*sharedElementTokens)[elementSlot(category)][type];
            if (shared)
                return &shared;
        }

        return nullptr;
    }

    ANTLR_ALWAYS_INLINE antlr::RefToken elementToken(int type, int category) {

        if (sharedElementTokens && type >= 0 && type < MAX_SHARED_ELEMENT_TYPES) {
            const antlr::RefToken& shared = (*sharedElementTokens)[elementSlot(category)][type];
            if (shared)
                return shared;
        }

        return newElementToken(type, category);
    }

    antlr::RefToken newElementToken(int type, int category) {

        if (!sharedElementTokens || type < 0 || type >= MAX_SHARED_ELEMENT_TYPES)
            return antlr::RefToken(antlr::Token::create(tokenPool, type, category));

        antlr::RefToken& shared = (*sharedElementTokens)[elementSlot(category)][type];
        if (!shared) {
            shared = antlr::RefToken(antlr::Token::create(tokenPool, type, category));
            shared->makeImmortal();
        }

        return shared;
    }

    bool isSharedElement(const antlr::RefToken& token) {

        if (!token || (token->category != STARTTOKEN && token->category != ENDTOKEN && token->category != EMPTYTOKEN))
            return false;

        const int type = token->getType();
        return sharedElementTokens && type >= 0 && type < MAX_SHARED_ELEMENT_TYPES
            && (*sharedElementTokens)[elementSlot(token->category)][type].get() == token.get();
    }

    void setOutputTokenType(TokenVector& tokens, size_t index, int type) {

        antlr::RefToken& token = tokens[index];
        if (isSharedElement(token))
            token = elementToken(type, token->category);
        else
            token->setType(type);
    }

    // the buffer and position of the current token (last added), which stay valid as the buffer grows
    inline void currentTokenPosition(TokenVector*& tokens, size_t& index) {

        tokens = pouttb;
        index = pouttb->size() - 1;
    }

    inline antlr::RefToken* CurrentToken() {

        return &(output().back());
    }

    /** pool of tokens of the thread of the parser */
    antlr::Token::FreeTokens::List& tokenPool = antlr::Token::FreeTokens::local();

    antlr::Token* pausetoken = nullptr;

    /** abstract method for pausing the output of tokens */
    void pauseStream() {

        antlr::RefToken& current = *CurrentToken();
        if (isSharedElement(current))
            current = antlr::RefToken(antlr::Token::create(tokenPool, current->getType(), current->category));

        pausetoken = current.get();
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
        setOutputTokenType(output(), output().size() - 1, SNOP);

        resumeStream();
    }

private:

    /** parser options */
    OPTION_TYPE & options;

    /** number of token types in the table of tokens that consumeSkippedToken() handles */
    static constexpr int MAX_TOKEN_TYPES = 2048;

    /** element types with shared element tokens */
    static constexpr int MAX_SHARED_ELEMENT_TYPES = 1024;

    struct SharedElements : std::array<std::array<antlr::RefToken, MAX_SHARED_ELEMENT_TYPES>, 3> {
        ~SharedElements() {
            for (auto& category : *this)
                for (auto& token : category)
                    if (token)
                        token->makeMortal();
        }
    };
    static SharedElements& sharedElements() {
        static thread_local SharedElements shared;
        return shared;
    }

    static int elementSlot(int category) {
        return category == STARTTOKEN ? 0 : (category == ENDTOKEN ? 1 : 2);
    }

    SharedElements* sharedElementTokens = nullptr;

    const antlr::RefToken* leadingSpace = nullptr;

    /** token types that consumeSkippedToken() handles, from handledTokenTable() */
    const bool* handledTokens = nullptr;

    /** if in a skip */
    bool inskip = false;

    /** if in an attribute */
    bool inAttribute = false;

    /** token buffer */
    TokenVector tb;

    /** position in the token buffer of the token returned by nextToken() */
    size_t tbfront = 0;

    /** skipped token buffer */
    TokenVector skiptb;

    /** preprocessor buffer */
    TokenVector pretb;

    /** preprocessor skipped token buffer */
    TokenVector skippretb;

    /** current token buffer */
    TokenVector* pouttb;

    /** current skipped token buffer */
    TokenVector* pskiptb;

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
inline void TokenParser::currentTokenPosition(TokenVector*& tokens, size_t& index) { static_cast<StreamMLParser*>(this)->currentTokenPosition(tokens, index); }
inline void TokenParser::setOutputTokenType(TokenVector& tokens, size_t index, int type) { static_cast<StreamMLParser*>(this)->setOutputTokenType(tokens, index, type); }
inline void TokenParser::pauseStream() { static_cast<StreamMLParser*>(this)->pauseStream(); }
inline void TokenParser::resumeStream() { static_cast<StreamMLParser*>(this)->resumeStream(); }
inline bool TokenParser::isPaused() { return static_cast<StreamMLParser*>(this)->isPaused(); }
inline bool TokenParser::inSkippedTokens() const { return static_cast<const StreamMLParser*>(this)->inSkippedTokens(); }
inline void TokenParser::nopStreamStart() { static_cast<StreamMLParser*>(this)->nopStreamStart(); }
inline void srcMLParser::consume() { static_cast<StreamMLParser*>(this)->streamConsume(); }

#endif
