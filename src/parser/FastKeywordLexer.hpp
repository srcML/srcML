// SPDX-License-Identifier: GPL-3.0-only
/**
 * @file FastKeywordLexer.hpp
 *
 * @copyright Copyright (C) 2026 srcML, LLC. (www.srcML.org)
 *
 * This file is part of the srcML Toolkit.
 *
 * KeywordLexer with a fast path for the most common tokens in C and C++, names and
 * whitespace, that produces the same tokens with the same changes to the lexer state
 * as the rules of the grammar, without matching a character at a time.
 */

#ifndef INCLUDED_FAST_KEYWORD_LEXER_HPP
#define INCLUDED_FAST_KEYWORD_LEXER_HPP

#include <KeywordLexer.hpp>
#include <array>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#ifdef SRCML_LEXER_SHADOW
#include <cstdio>
#endif

class FastKeywordLexer : public KeywordLexer {
public:

    using KeywordLexer::KeywordLexer;

    antlr::RefToken nextToken() override {

        // nextToken() is not called while the lexer is guessing, but the fast path always keeps the text and column,
        // which consume() does not do while guessing
        if ((getLanguage() == LANGUAGE_C || getLanguage() == LANGUAGE_CXX) && guessing == 0) {

            // one branch to the fast path of the first character, where names are the characters of no case, read
            // from the input since the lexer is case sensitive
            const int c = inputBuffer->LA(1);
            switch (c) {
            case ' ':
            case '\t':
                if (!isoption(options, SRCML_PARSER_OPTION_EXPAND_TABS))
                    return fastWhitespace();
                break;
            case '\n':
                if (!isoption(options, SRCML_PARSER_OPTION_EXPAND_TABS))
                    return fastEOL();
                break;
            case '0': case '1': case '2': case '3': case '4': case '5': case '6': case '7': case '8': case '9':
                return fastInteger();
            case '+': case '-': case '*': case '%': case '^': case '|': case '&': case '!': case ':': case '=': case '>':
            case '~': case '?': case '<':
                return fastOperator(c);
            case '"':
                if (!atstring)
                    return fastString();
                break;
            case '.':
                if (!(LA(2) >= '0' && LA(2) <= '9'))
                    return fastOperator(c);
                break;
            case '/':
                if (LA(2) != '/' && LA(2) != '*')
                    return fastDivision();
                if (!isoption(options, SRCML_PARSER_OPTION_EXPAND_TABS))
                    return fastComment();
                break;
            case ';': return fastPunctuation(c, TERMINATE);
            case ',': return fastPunctuation(c, COMMA);
            case '(': return fastPunctuation(c, LPAREN);
            case ')': return fastPunctuation(c, RPAREN);
            case '{': return fastPunctuation(c, LCURLY);
            case '}': return fastPunctuation(c, RCURLY);
            case '[': return fastBracket(c, LBRACKET);
            case ']': return fastBracket(c, RBRACKET);
            case '#': return fastHash();
            default:
                if (c >= 0 && c <= 0xFF && charClass()[c] == NAME_START)
                    return fastName();
                break;
            }
        }

        return KeywordLexer::nextToken();
    }

private:

    // the column after a tab at the column, without a division for tab sizes that are powers of two, as they usually are
    ANTLR_ALWAYS_INLINE int tabColumn(int column) const {
        const int tabSize = getTabSize();
        if (tabSize > 0 && (tabSize & (tabSize - 1)) == 0)
            return ((column - 1) | (tabSize - 1)) + 2;
        return (((column - 1) / tabSize) + 1) * tabSize + 1;
    }

    // the text of the token from the characters at LT(1), kept in the source of the unit when it is kept for as long as
    // the token, instead of copied
    ANTLR_ALWAYS_INLINE void setTokenText(antlr::RefToken& token, const unsigned char* chars, size_t n) {
        if (const unsigned char* source = inputBuffer->sourceText())
            token->setSourceText(source, n);
        else
            token->setQueueText(chars, n);
    }

    // An operator, as the OPERATORS rule in C and C++, for the operators that do not start a comment, a string, or a
    // preprocessor line
    antlr::RefToken fastOperator(int c) {

        // the operator characters, with enough of the input for the longest operator
        antlr::InputBuffer& input = *inputBuffer;
        input.LA(4);
        const unsigned char* chars = input.data();

        // the length of the operator, as the alternatives of the OPERATORS rule
        unsigned int n = 1;
        switch (c) {
        case '+':
            if (chars[1] == '+' || chars[1] == '=')
                n = 2;
            break;
        case '-':
            if (chars[1] == '-' || chars[1] == '=') {
                n = 2;
            } else if (chars[1] == '>') {
                n = chars[2] == '*' ? 3 : 2;
            }
            break;
        case '*':
        case '%':
        case '^':
        case '!':
            if (chars[1] == '=')
                n = 2;
            break;
        case '|':
        case '&':
            if (chars[1] == c)
                n = 2;
            if (chars[n] == '=')
                ++n;
            break;
        case ':':
            if (chars[1] == ':')
                n = 2;
            break;
        case '=':
            if (chars[1] == '=')
                n = 2;
            break;
        case '>':
            if (chars[1] == '>' && chars[2] == '=')
                n = 3;
            if (chars[n] == '=')
                ++n;
            break;
        case '?':
            while (chars[n] == '?')
                ++n;
            break;
        case '<':
            if (chars[1] == '<') {
                n = chars[2] == '<' || chars[2] == '=' ? 3 : 2;
            } else if (chars[1] == '=') {
                n = 2;
            }
            break;
        case '.':
            if (chars[1] == '*') {
                n = 2;
            } else if (chars[1] == '.') {
                n = chars[2] == '.' ? 3 : 2;
            }
            break;
        }

        resetText();

        // as the OPERATORS rule, the first character is the prior non-whitespace character, and the last character is
        // the last non-space character
        lookaheadMinusThree = lookaheadMinusTwo;
        lookaheadMinusTwo = lookaheadMinusOne;
        lookaheadMinusOne = c;
        lastnonspacetoken = chars[n - 1];

        // the text goes directly into the token, and its type is from the literals, as the rule tests literals
        antlr::RefToken token = makeToken(OPERATORS);
        setTokenText(token, chars, n);
        token->setType(findLiteral(token->getText(), OPERATORS));
        input.consume(n);
        inputState->column += (int) n;

        startline = false;
        lastpos = getColumn();
        prev = c;

        return token;
    }

    // A string on one line, as the STRING_START rule and the text lexer, which give the start quote, and then the
    // contents with the end quote
    antlr::RefToken fastString() {

        // the contents are characters from a space on, with escaped characters, until a quote that is not escaped,
        // since in C and C++ strings the text lexer only ends the contents there, and tabs, newlines, and control
        // characters have their own processing
        antlr::InputBuffer& input = *inputBuffer;
        const unsigned int available = input.entries();
        const unsigned char* chars = input.data();
        unsigned int n = 1;
        for (;;) {
            n += CommentTextLexer::plainLength(chars + n, available - n);
            if (n >= available || chars[n] < ' ')
                return KeywordLexer::nextToken();
            if (chars[n] == '"')
                break;
            if (chars[n] == '\\') {
                if (n + 1 >= available || chars[n + 1] < ' ')
                    return KeywordLexer::nextToken();
                ++n;
            }
            ++n;
        }

        // the end quote cannot have another quote after it, as the text lexer would match both, and the text lexer
        // state must be as it would end there
        if (n + 1 >= available || chars[n + 1] == '"'
            || (textlexer && (textlexer->in_squotes || textlexer->skip_dquote_processing || textlexer->is_multiple_dquotes)))
            return KeywordLexer::nextToken();

        // as the STRING_START rule
        startline = false;
        atstring = false;
        lastnonspacetoken = '"';
        resetText();
        antlr::RefToken token = makeToken(STRING_START);
        token->setQueueText(chars, 1);
        ++inputState->column;

        // as the text lexer, the contents and the end quote
        resetText();
        pending.token = makeToken(STRING_END);
        pending.token->setQueueText(chars + 1, n);
        pending.selector = selector;
        selector->push(&pending);
        inputState->column += (int) n;
        if (textlexer)
            textlexer->resetQuoteState();

        input.consume(n + 1);

        return token;
    }

    // A line or block comment, as the LINE_COMMENT_START rule and the text lexer, which give the start of the comment,
    // and then the contents, with the end for a block comment
    antlr::RefToken fastComment() {

        antlr::InputBuffer& input = *inputBuffer;
        const unsigned int available = input.entries();
        const unsigned char* chars = input.data();

        // the start, with a doxygen comment from a third character, except a block comment that is only the start
        const bool block = chars[1] == '*';
        unsigned int start = 2;
        int type = block ? BLOCK_COMMENT_START : LINE_COMMENT_START;
        int endType = block ? BLOCK_COMMENT_END : LINE_COMMENT_END;
        if (available > 3 && (chars[2] == '!' || chars[2] == (block ? '*' : '/'))) {
            if (block && chars[3] == '/')
                return KeywordLexer::nextToken();
            start = 3;
            type = block ? DOXYGEN_COMMENT_START : LINE_DOXYGEN_COMMENT_START;
            endType = block ? DOXYGEN_COMMENT_END : LINE_DOXYGEN_COMMENT_END;
        }

        // the contents, as the text lexer, where a line comment ends before the newline, unless empty or continued, and
        // a block comment ends after the first "*/" of the contents, and control characters have their own processing
        int column = getColumn() + (int) start;
        int lines = 0;
        unsigned int n = start;
        for (;;) {
            const unsigned int run = CommentTextLexer::plainLength(chars + n, available - n);
            n += run;
            column += (int) run;
            if (n >= available)
                return KeywordLexer::nextToken();
            const unsigned char ch = chars[n];
            if (ch == '\n') {
                if (!block) {
                    if (n == start || chars[n - 1] == '\\')
                        return KeywordLexer::nextToken();
                    break;
                }
                ++lines;
                column = 1;
            } else if (ch == '\t') {
                column = tabColumn(column);
            } else if (ch < ' ') {
                return KeywordLexer::nextToken();
            } else {
                ++column;
                if (block && ch == '/' && n > start && chars[n - 1] == '*') {
                    ++n;
                    break;
                }
            }
            ++n;
        }

        // as the LINE_COMMENT_START rule, with the type from the literals, as the rule tests literals
        lastnonspacetoken = chars[start - 1];
        resetText();
        antlr::RefToken token = makeToken(type);
        token->setQueueText(chars, start);
        token->setType(findLiteral(token->getText(), type));
        startline = true;
        onpreprocline = false;
        inputState->column += (int) start;

        // as the text lexer, the contents, with the end of a block comment
        resetText();
        pending.token = makeToken(endType);
        pending.token->setQueueText(chars + start, n - start);
        pending.selector = selector;
        selector->push(&pending);
        for (int i = 0; i < lines; ++i) {
            newline();
            if (isoption(options, SRCML_OPTION_LINE))
                setLine(getLine() + (1 << 16));
        }
        inputState->column = column;

        input.consume(n);

        return token;
    }

    // A division operator, '/' or '/=', as the LINE_COMMENT_START rule when it does not start a comment
    antlr::RefToken fastDivision() {

        antlr::InputBuffer& input = *inputBuffer;
        const unsigned char* chars = input.data();
        const unsigned int n = chars[1] == '=' ? 2 : 1;

        resetText();
        lastnonspacetoken = chars[n - 1];

        // the text goes directly into the token, and its type is from the literals, as the rule tests literals
        antlr::RefToken token = makeToken(LINE_COMMENT_START);
        token->setQueueText(chars, n);
        token->setType(findLiteral(token->getText(), LINE_COMMENT_START));
        input.consume(n);
        inputState->column += (int) n;

        return token;
    }

    // A newline, as the EOL rule, with the indentation after it, as nothing comes between a newline and its
    // indentation in C and C++, which saves a token for most lines.
    antlr::RefToken fastEOL() {

        resetText();

        // as the EOL rule
        lastnonspacetoken = '\n';
        onpreprocline = false;
        startline = true;
        newline();
        if (isoption(options, SRCML_OPTION_LINE))
            setLine(getLine() + (1 << 16));
        if (isline && line_number > -1)
            setLine((int)(line_number << 16 | (getLine() & 0xFFFF)));
        isline = false;
        line_number = -1;

        // as the WS rule, for the indentation
        antlr::InputBuffer& input = *inputBuffer;
        unsigned int n = 1;
        int column = getColumn();
        bool hasTab = false;
        for (;;) {
            const unsigned int available = input.entries();
            const unsigned char* chars = input.data();
            while (n < available && (chars[n] == ' ' || chars[n] == '\t')) {
                if (chars[n] == '\t') {
                    column = tabColumn(column);
                    hasTab = true;
                } else {
                    ++column;
                }
                ++n;
            }
            if (n < available)
                break;
            // Refill can reallocate the queue, so reacquire its pointer above.
            input.LA(n + 1);
        }

        // the newline and its indentation go directly into the token
        antlr::RefToken token = makeToken(EOL);
        setTokenText(token, input.data(), n);
        input.consume(n);
        inputState->column = column;

        // As the WS rule: spaces preserve the last non-space character, but tabs replace it.
        if (hasTab)
            lastnonspacetoken = '\t';

        return token;
    }

    // Single-character operators whose token types are fixed in C and C++.
    // A square bracket, as the BRACKET_ARGUMENT_START and BRACKET_ARGUMENT_END rules in C and C++, which do not
    // update the prior non-whitespace characters
    antlr::RefToken fastBracket(int c, int type) {

        startline = false;
        resetText();
        lastnonspacetoken = c;
        inputBuffer->consume();
        ++inputState->column;
        antlr::RefToken token = makeToken(type);

        // the text goes directly into the token
        const unsigned char ch = static_cast<unsigned char>(c);
        token->setText(&ch, 1);
        return token;
    }

    // A "#", as the OPERATORS rule in C and C++, which starts a preprocessor directive at the start of a line
    antlr::RefToken fastHash() {

        resetText();
        lookaheadMinusThree = lookaheadMinusTwo;
        lookaheadMinusTwo = lookaheadMinusOne;
        lookaheadMinusOne = '#';
        lastnonspacetoken = '#';
        inputBuffer->consume();
        ++inputState->column;

        int type = OPERATORS;
        if (startline) {
            type = PREPROC;
            onpreprocline = true;
        }

        startline = false;
        lastpos = getColumn();
        prev = '#';

        // the text goes directly into the token, and no language has "#" as a literal that the rule tests
        const unsigned char ch = '#';
        antlr::RefToken token = makeToken(type);
        token->setText(&ch, 1);
        return token;
    }

    antlr::RefToken fastPunctuation(int c, int type) {
#ifdef SRCML_LEXER_SHADOW
        const std::string expectText(1, static_cast<char>(c));
        const int line = getLine();
        const int column = getColumn();
        const int three = lookaheadMinusTwo, two = lookaheadMinusOne;
        auto token = KeywordLexer::nextToken();
        shadowCompare(token, type, expectText, line, column, column + 1, three, two, c, c, false);
        if (lastpos != column + 1 || prev != c)
            fprintf(stderr, "LEXER-SHADOW operator state difference at %d:%d lastpos %d/%d prev %d/%d\n",
                    line, column, lastpos, column + 1, prev, c);
        return token;
#else
        resetText();
        lookaheadMinusThree = lookaheadMinusTwo;
        lookaheadMinusTwo = lookaheadMinusOne;
        lookaheadMinusOne = c;
        lastnonspacetoken = c;
        inputBuffer->consume();
        ++inputState->column;
        startline = false;
        lastpos = getColumn();
        prev = c;
        antlr::RefToken token = makeToken(type);
        const unsigned char ch = static_cast<unsigned char>(c);
        token->setText(&ch, 1);
        return token;
#endif
    }

    // A stream for the second token of a string from the fast path, which gives back the lexer once it returns it, so
    // only strings take the extra step
    struct PendingToken : antlr::TokenStream {
        antlr::TokenStreamSelector* selector = nullptr;
        antlr::RefToken token;

        antlr::RefToken nextToken() override {
            selector->pop();
            return std::move(token);
        }
    };

    // the second token of a string from the fast path
    PendingToken pending;

public:
    // the shared token of a single space of the thread, whose references are not counted until the thread ends, when
    // it is deleted
    struct SharedSpace {
        antlr::RefToken token;
        ~SharedSpace() {
            if (token)
                token->makeMortal();
        }
    };
    static const antlr::RefToken& sharedSpace(antlr::Token::FreeTokens::List& pool) {
        static thread_local SharedSpace shared;
        if (!shared.token) {
            shared.token = antlr::RefToken(antlr::Token::create(pool, WS));
            shared.token->setText(" ");
            shared.token->makeImmortal();
        }
        return shared.token;
    }

private:
    // the shared space token, found once
    const antlr::RefToken* spaceToken = nullptr;

    enum { OTHER = 0, NAME_START = 1, NAME_CHAR = 2 };

    // characters of names, as in the NAME rule for C and C++
    static const std::array<unsigned char, 256>& charClass() {
        static const auto table = [] {
            std::array<unsigned char, 256> table{};
            for (int c = 'a'; c <= 'z'; ++c)
                table[c] = NAME_START;
            for (int c = 'A'; c <= 'Z'; ++c)
                table[c] = NAME_START;
            for (int c = 0x80; c <= 0xFF; ++c)
                table[c] = NAME_START;
            table['_'] = NAME_START;
            table['$'] = NAME_START;
            for (int c = '0'; c <= '9'; ++c)
                table[c] = NAME_CHAR;
            return table;
        }();
        return table;
    }

    static bool isNameChar(int c) {
        return c >= 0 && c <= 0xFF && charClass()[c] != OTHER;
    }

    // the end of the name characters from n, 16 at a time with NEON
    static unsigned int nameEnd(const unsigned char* chars, unsigned int n, unsigned int available) {

#if defined(__ARM_NEON)
        // letters in either case, digits, '_', '$', and characters after 0x7F
        const uint8x16_t a = vdupq_n_u8('a');
        const uint8x16_t letters = vdupq_n_u8(26);
        const uint8x16_t lower = vdupq_n_u8(0x20);
        const uint8x16_t zero = vdupq_n_u8('0');
        const uint8x16_t digits = vdupq_n_u8(10);
        const uint8x16_t underscore = vdupq_n_u8('_');
        const uint8x16_t dollar = vdupq_n_u8('$');
        const uint8x16_t ascii = vdupq_n_u8(0x7F);
        while (n + 16 <= available) {
            const uint8x16_t c = vld1q_u8(chars + n);
            const uint8x16_t letter = vcltq_u8(vsubq_u8(vorrq_u8(c, lower), a), letters);
            const uint8x16_t digit = vcltq_u8(vsubq_u8(c, zero), digits);
            const uint8x16_t other = vorrq_u8(vorrq_u8(vceqq_u8(c, underscore), vceqq_u8(c, dollar)), vcgtq_u8(c, ascii));
            const uint8x16_t name = vorrq_u8(vorrq_u8(letter, digit), other);

            // 4 bits for each character that is not a name character
            const uint64_t notName = vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(vmvnq_u8(name)), 4)), 0);
            if (notName)
                return n + static_cast<unsigned int>(__builtin_ctzll(notName) / 4);

            n += 16;
        }
#endif
        while (n < available && isNameChar(chars[n]))
            ++n;

        return n;
    }

    // a name, unless it is a prefix of a string or character literal, which the grammar handles
    antlr::RefToken fastName() {

        antlr::InputBuffer& input = *inputBuffer;
        unsigned int n = 1;
        for (;;) {
            const unsigned int available = input.entries();
            const unsigned char* chars = input.data();
            n = nameEnd(chars, n, available);
            if (n < available)
                break;
            // Refill can reallocate the queue, so reacquire its pointer above.
            input.LA(n + 1);
        }
        const unsigned char* chars = input.data();
        const int after = chars[n];
        if (after == '"' || after == '\'')
            return KeywordLexer::nextToken();

#ifdef SRCML_LEXER_SHADOW
        // the expected token and state, compared to the grammar
        std::string expectText;
        for (unsigned int i = 1; i <= n; ++i)
            expectText += static_cast<char>(LA(i));
        const int expectLine = getLine();
        const int expectStartColumn = getColumn();
        int three = lookaheadMinusThree, two = lookaheadMinusTwo, one = lookaheadMinusOne;
        for (char ch : expectText) {
            three = two;
            two = one;
            one = static_cast<unsigned char>(ch);
        }
        const int expectType = testLiteralsTable(expectText, NAME);
        auto token = KeywordLexer::nextToken();
        shadowCompare(token, expectType, expectText, expectLine, expectStartColumn, expectStartColumn + (int) n,
                      three, two, one, one, false);
        return token;
#else
        resetText();

        // as the NAME rule: not at the start of a line, and each character is a non-whitespace character
        startline = false;

        // the text goes directly into the token, with the type of a keyword found from the characters
        antlr::RefToken token = makeToken(findLiteral(std::string_view(reinterpret_cast<const char*>(chars), n), NAME));
        setTokenText(token, chars, n);
        if (n >= 3) {
            lookaheadMinusThree = chars[n - 3];
            lookaheadMinusTwo = chars[n - 2];
        } else if (n == 2) {
            lookaheadMinusThree = lookaheadMinusOne;
            lookaheadMinusTwo = chars[0];
        } else {
            lookaheadMinusThree = lookaheadMinusTwo;
            lookaheadMinusTwo = lookaheadMinusOne;
        }
        lookaheadMinusOne = chars[n - 1];
        input.consume(n);
        lastnonspacetoken = lookaheadMinusOne;
        inputState->column += (int) n;

        return token;
#endif
    }

    // Unsuffixed integer digits; leave more complex literals and #line state to the grammar.
    antlr::RefToken fastInteger() {
        if (onpreprocline && isline)
            return KeywordLexer::nextToken();

        antlr::InputBuffer& input = *inputBuffer;
        unsigned int n = 1;
        for (;;) {
            const unsigned int available = input.entries();
            const unsigned char* chars = input.data();
            while (n < available && chars[n] >= '0' && chars[n] <= '9')
                ++n;
            if (n < available)
                break;
            input.LA(n + 1);
        }

        // a hexadecimal integer, e.g., "0x1f", where the digits are name characters
        const bool hex = n == 1 && input.data()[0] == '0' && (input.data()[1] == 'x' || input.data()[1] == 'X');
        if (hex) {
            n = 2;
            for (;;) {
                const unsigned int available = input.entries();
                const unsigned char* chars = input.data();
                while (n < available && ((chars[n] >= '0' && chars[n] <= '9') || (chars[n] >= 'a' && chars[n] <= 'f')
                                        || (chars[n] >= 'A' && chars[n] <= 'F') || chars[n] == '_'))
                    ++n;
                if (n < available)
                    break;
                input.LA(n + 1);
            }
        }

        // a suffix, e.g., "UL" in "0UL", which is a name after the digits, except one that starts an exponent, an
        // imaginary part, or for a decimal integer, more digits
        unsigned int digits = n;
        int after = input.data()[n];
        if (isNameChar(after)) {
            if (after == '_' || (hex ? (after == 'p' || after == 'P')
                                     : (after == 'e' || after == 'E' || after == 'i' || after == 'j' || after == 'J')))
                return KeywordLexer::nextToken();

            for (;;) {
                const unsigned int available = input.entries();
                const unsigned char* chars = input.data();
                while (n < available && isNameChar(chars[n]))
                    ++n;
                if (n < available)
                    break;
                input.LA(n + 1);
            }
            after = input.data()[n];
        }

        const unsigned char* chars = input.data();
        if (after == '.' || after == '\'' || after == '"')
            return KeywordLexer::nextToken();

#ifdef SRCML_LEXER_SHADOW
        std::string expectText;
        expectText.reserve(n);
        for (unsigned int i = 0; i < n; ++i)
            expectText += static_cast<char>(chars[i]);
        const int line = getLine(), column = getColumn();
        const int three = lookaheadMinusThree, two = lookaheadMinusTwo, one = lookaheadMinusOne;
        const int last = chars[n - 1];
        auto token = KeywordLexer::nextToken();
        shadowCompare(token, CONSTANTS, expectText, line, column, column + static_cast<int>(n),
                      three, two, one, last, false);
        return token;
#else
        resetText();
        lastnonspacetoken = chars[n - 1];

        // as the NAME rule, each character of the suffix is a non-whitespace character
        for (unsigned int i = digits; i < n; ++i) {
            lookaheadMinusThree = lookaheadMinusTwo;
            lookaheadMinusTwo = lookaheadMinusOne;
            lookaheadMinusOne = chars[i];
        }

        // the text goes directly into the token
        antlr::RefToken token = makeToken(CONSTANTS);
        setTokenText(token, chars, n);
        input.consume(n);
        inputState->column += static_cast<int>(n);
        startline = false;
        return token;
#endif
    }

    // a run of spaces and tabs, without tab expansion
    antlr::RefToken fastWhitespace() {

#ifdef SRCML_LEXER_SHADOW
        std::string expectText;
        int column = getColumn();
        int last = lastnonspacetoken;
        for (unsigned int i = 1; LA(i) == ' ' || LA(i) == '\t'; ++i) {
            expectText += static_cast<char>(LA(i));
            if (LA(i) == '\t') {
                column = tabColumn(column);
                last = '\t';
            } else {
                ++column;
            }
        }
        const int expectLine = getLine();
        const int expectStartColumn = getColumn();
        const int three = lookaheadMinusThree, two = lookaheadMinusTwo, one = lookaheadMinusOne;
        const bool expectStartline = startline;
        auto token = KeywordLexer::nextToken();
        shadowCompare(token, WS, expectText, expectLine, expectStartColumn, column,
                      three, two, one, last, expectStartline);
        return token;
#else
        antlr::InputBuffer& input = *inputBuffer;

        unsigned int n = 0;
        int column = getColumn();
        bool hasTab = false;
        for (;;) {
            const unsigned int available = input.entries();
            const unsigned char* chars = input.data();
            while (n < available && (chars[n] == ' ' || chars[n] == '\t')) {
                if (chars[n] == '\t') {
                    column = tabColumn(column);
                    hasTab = true;
                } else {
                    ++column;
                }
                ++n;
            }
            if (n < available)
                break;
            // Refill can reallocate the queue, so reacquire its pointer above.
            input.LA(n + 1);
        }
        resetText();

        // a single space, the most common whitespace, is one token shared by all of them, except with positions
        if (n == 1 && !hasTab && !isoption(options, SRCML_PARSER_OPTION_POSITION)) {
            input.consume(1);
            inputState->column = column;

            // the token after a single space keeps the space as a flag, without the space token going through the buffer
            const int after = input.data()[0];
            if (after > ' ' && after < 0x7F && getLanguage() == LANGUAGE_C) {
                antlr::RefToken next = nextToken();
                next->leadingSpace = true;
                return next;
            }

            if (!spaceToken)
                spaceToken = &sharedSpace(tokenPool);
            return *spaceToken;
        }

        // the text goes directly into the token
        antlr::RefToken token = makeToken(WS);
        setTokenText(token, input.data(), n);
        input.consume(n);
        inputState->column = column;
        // As the WS rule: spaces preserve the last non-space character, but tabs replace it.
        if (hasTab)
            lastnonspacetoken = '\t';

        return token;
#endif
    }

#ifdef SRCML_LEXER_SHADOW
    void shadowCompare(const antlr::RefToken& token, int type, const std::string& expectText, int line, int startColumn,
                       int endColumn, int three, int two, int one, int last, bool expectStartline) {
        static long tokens = 0, differences = 0;
        static struct Report { ~Report() { fprintf(stderr, "LEXER-SHADOW tokens %ld differences %ld\n", tokens, differences); } } report;
        ++tokens;
        const bool same = token->getType() == type && token->getText() == expectText && token->getLine() == line
            && token->getColumn() == startColumn && getColumn() == endColumn && lookaheadMinusThree == three
            && lookaheadMinusTwo == two && lookaheadMinusOne == one && lastnonspacetoken == last
            && startline == expectStartline;
        if (!same && ++differences <= 20)
            fprintf(stderr, "LEXER-SHADOW difference at %d:%d type %d/%d text '%s'/'%s' end %d/%d history %d,%d,%d/%d,%d,%d last %d/%d start %d/%d\n",
                line, startColumn, token->getType(), type, token->getText().data(), expectText.data(), getColumn(), endColumn,
                lookaheadMinusThree, lookaheadMinusTwo, lookaheadMinusOne, three, two, one, lastnonspacetoken, last, startline, expectStartline);
    }
#endif
};

#endif
