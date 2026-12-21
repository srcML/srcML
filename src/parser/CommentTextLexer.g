// SPDX-License-Identifier: GPL-3.0-only
/*!
 * @file CommentTextLexer.g
 *
 * @copyright Copyright (C) 2008-2024 srcML, LLC. (www.srcML.org)
 *
 * This file is part of the srcML translator.
 *
 * Handles comments as separate tokens in the character stream.
 */

header "pre_include_hpp" {
    #include <array>
    #if defined(__ARM_NEON)
    #include <arm_neon.h>
    #endif
}

header "pre_include_cpp" {
#if defined(__GNUC__)
#endif
#ifdef __clang__
#endif
#if defined(__GNUC__) && !defined(__clang__)
        #pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#endif
#ifdef _MSC_VER
    #pragma warning(disable : 4365)  // 'argument': conversion from 'int' to 'unsigned int', signed/unsigned mismatch
    #pragma warning(disable : 4101)  // 'pe' unreferenced local variable
    #pragma warning(disable : 4456)  // declaration of 'theRetToken' hides previous local declaration
    #pragma warning(disable : 4242) // 'argument': conversion from 'int' to 'char'
#endif
}

header {
   #include <iostream>
   #include <ANTLRRuntime.hpp>
   #include <srcml_options.hpp>
   #include <Language.hpp>
}

options {
    language="Cpp";
    namespaceAntlr="antlr";
    namespaceStd="std";
}

class CommentTextLexer extends Lexer;

options {
    classHeaderSuffix="public Language";
    k = 1;
    noConstructors = true;
    defaultErrorHandler = false;
    testLiterals = false;
}

tokens {

    // never explicitly given (only set to)
    // so must be declared
    WHOLE_COMMENT;
    BLOCK_COMMENT_END;
    LINE_COMMENT_END;
    RAW_STRING_END;
    STRING_END;
    DQUOTE_DOCSTRING_END;
    DQUOTE_DOXYGEN_END;
    CHAR_END;
    BACKTICK_END;
    SQUOTE_DOCSTRING_END;
    SQUOTE_DOXYGEN_END;
    CONTROL_CHAR;
    LINE_DOXYGEN_COMMENT_END;
    JAVADOC_COMMENT_END;
    DOXYGEN_COMMENT_END;
    HASHBANG_COMMENT_END;
    HASHTAG_COMMENT_END;
    HTML_COMMENT_END;
    PY_DQUOTE_STRING_START;
    PY_SIMPLE_DQUOTE_STRING_END;
    PY_SQUOTE_STRING_START;
    PY_SIMPLE_SQUOTE_STRING_END;
    CMAKE_BLOCK_COMMENT_END;
}

{
public:

    // particular mode that this lexer should end in
    int mode;

    // preprocessor lines required unterminated strings to end early
    bool onpreprocline;

    // ignore character escapes
    bool noescape;

    std::string delimiter1;

    std::string delimiter;

    int dquote_count = 0;                 // number of double-quotes for all languages (including Python)
    int dquote_count_py = 0;              // differentiates double-quote Python strings from docstrings
    bool skip_dquote_processing = false;  // ends simple Python strings/docstrings (e.g., "a", """b""", etc.)
    bool is_multiple_dquotes = false;     // two or more consecutive double-quotes
    bool in_dquotes = false;              // current token appears in a double-quote string

    int squote_count = 0;                 // number of single-quotes for all languages (including Python)
    int squote_count_py = 0;              // differentiates single-quote Python strings from docstrings
    bool skip_squote_processing = false;  // ends simple Python strings/docstrings (e.g., 'a', '''b''', etc.)
    bool is_multiple_squotes = false;     // two or more consecutive single-quotes
    bool in_squotes = false;              // current token appears in a single-quote string

    // reset all quotation mark logic variables to their initial state
    void resetQuoteState() {
        dquote_count = 0, dquote_count_py = 0, squote_count = 0, squote_count_py = 0;
        skip_dquote_processing = false, is_multiple_dquotes = false, in_dquotes = false;
        skip_squote_processing = false, is_multiple_squotes = false, in_squotes = false;
    }

    OPTION_TYPE options;

CommentTextLexer(const antlr::LexerSharedInputState& state, int language)
    : antlr::CharScanner(state, true), Language(language), mode(0), onpreprocline(false), noescape(false), delimiter1("")
{}

private:
    antlr::TokenStreamSelector* selector;

public:
    void setSelector(antlr::TokenStreamSelector* selector_) {
        selector=selector_;
    }

    // characters of COMMENT_TEXT without any special processing
    static const std::array<bool, 256>& plainTable() {
        static const auto plain = [] {
            std::array<bool, 256> plain{};
            for (int c : { ' ', '!', '#', '$', '%', '&', '(', '*', '+', ',', '-', '.', '<', '=', '|' })
                plain[c] = true;
            for (int c = '0'; c <= ';'; ++c)
                plain[c] = true;
            for (int c = '?'; c <= '['; ++c)
                plain[c] = true;
            for (int c = '^'; c <= '_'; ++c)
                plain[c] = true;
            for (int c = 'a'; c <= 'z'; ++c)
                plain[c] = true;
            for (int c = '~'; c <= 0xFF; ++c)
                plain[c] = true;
            return plain;
        }();
        return plain;
    }

    static bool isPlainCharacter(int c) {
        return c >= 0 && c <= 0xFF && plainTable()[c];
    }

    // the number of plain characters at the start of the characters, 16 at a time with NEON
    static unsigned int plainLength(const unsigned char* chars, unsigned int available) {

        unsigned int n = 0;
#if defined(__ARM_NEON)
        // the plain characters before 0x80 as bytes, for table lookups
        static const auto table = [] {
            std::array<unsigned char, 128> table{};
            for (int c = 0; c < 128; ++c)
                table[c] = plainTable()[c] ? 0xFF : 0;
            return table;
        }();
        if (available >= 16) {
            const uint8x16x4_t low = vld1q_u8_x4(table.data());
            const uint8x16x4_t high = vld1q_u8_x4(table.data() + 64);
            const uint8x16_t offset = vdupq_n_u8(64);
            const uint8x16_t ascii = vdupq_n_u8(0x7F);
            while (n + 16 <= available) {
                const uint8x16_t c = vld1q_u8(chars + n);

                // a lookup past its table is 0, and characters after 0x7F are plain
                const uint8x16_t plain = vorrq_u8(vorrq_u8(vqtbl4q_u8(low, c), vqtbl4q_u8(high, vsubq_u8(c, offset))),
                                                  vcgtq_u8(c, ascii));

                // 4 bits for each character that is not plain
                const uint64_t other = vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(vmvnq_u8(plain)), 4)), 0);
                if (other)
                    return n + static_cast<unsigned int>(__builtin_ctzll(other) / 4);

                n += 16;
            }
        }
#endif
        while (n < available && plainTable()[chars[n]])
            ++n;

        return n;
    }

    // Consume buffered spans without growing lookahead to the size of a long comment/string.
    void consumePlainCharacters(int& three, int& two, int& one) {
        antlr::InputBuffer& input = inputState->getInput();
        do {
            const unsigned int available = input.entries();
            const unsigned char* chars = input.data();
            const unsigned int n = plainLength(chars, available);
            if (n == 0)
                break;

            if (guessing == 0) {
                if (saveConsumedInput)
                    text.append(chars, n);
                inputState->column += static_cast<int>(n);
            }
            if (n >= 3) {
                three = chars[n - 3];
                two = chars[n - 2];
            } else if (n == 2) {
                three = one;
                two = chars[0];
            } else {
                three = two;
                two = one;
            }
            one = chars[n - 1];
            input.consume(n);
            if (n < available)
                break;
            // consume() and refill may move the queue; reacquire its pointer on the next span.
        } while (isPlainCharacter(input.LA(1)));
    }

    // reinitialize comment lexer
    void init(int m, bool onpreproclinestate, bool nescape = false, std::string dstring = "", bool /* is_line */ = false, long /* lnumber */ = -1, OPTION_TYPE op = 0) {

        // a string in OpenQASM cannot contain a newline, so an unmatched quote in a pragma or an annotation ends with the line
        onpreprocline = onpreproclinestate || inLanguage(LANGUAGE_OPENQASM);
        mode = m;
        noescape = nescape;
        delimiter1 = dstring;
        options = op;
    }
}

/*
  Any text inside a comment, string, or character

  The idea is to match as much as possible, and put all of that in one token.  If we
  find an escape character, we need to stop the current node, issue the escape character
  and go on.
*/
COMMENT_TEXT { 

    // first time through we can match a control character, but not after that
    // since control characters must be single tokens
    bool first = true;

    // record previous characters (e.g., lookaheadMinusOne is like LA(-1) in the parser)
    int lookaheadMinusOne = 0;
    int lookaheadMinusTwo = 0;
    int lookaheadMinusThree = 0;

    // detect scoping in JavaScript backtick literals (e.g., `${...}`)
    int scopeCount = 0;

    int lastColumn = 0;
} :

    /*
      Changing the type makes it the last token, and only handle a control character
      token as the first token
    */
    ({ _ttype == COMMENT_TEXT &&

        // only allow control characters the first (and only) time through
        (LA(1) > '\037' || LA(1) == '\011' || LA(1) == '\012' || first) }? {

        lookaheadMinusThree = lookaheadMinusTwo;
        lookaheadMinusTwo = lookaheadMinusOne;
        lookaheadMinusOne = LA(1);
     }
     (
    '\000'..'\010'
        // will only occur the first time this rule matches, and then will exit
        { $setType(CONTROL_CHAR); } |

    // horizontal tab
    { lastColumn = getColumn(); } '\011' /* '\t' */ {

        // expand tab if option says to
        if (isoption(options, SRCML_PARSER_OPTION_EXPAND_TABS)) {

            // remove the tab character
            text.pop_back();

            // append the spaces
            static const std::string_view spaces = "        ";
            text.append(spaces.substr(0, getColumn() - lastColumn));
        }
    } |

    '\012' /* '\n' */ { 

        // make sure to count newlines even when inside of comments
        newline();
        if (isoption(options, SRCML_OPTION_LINE))
          setLine(getLine() + (1 << 16));

        // end at EOL when for line comment, or the end of a string or char on a preprocessor line
        // Special case in C++ and C with end of comment
        if ((mode == LINE_COMMENT_END || mode == LINE_DOXYGEN_COMMENT_END) && (inLanguage(LANGUAGE_CXX) || inLanguage(LANGUAGE_C)) && lookaheadMinusTwo == '\\') {

            ;

        } else if (mode == LINE_COMMENT_END || mode == LINE_DOXYGEN_COMMENT_END || mode == HASHBANG_COMMENT_END || mode == HASHTAG_COMMENT_END || (((mode == STRING_END || mode == RAW_STRING_END) || mode == CHAR_END) && (onpreprocline /* || rawstring */))) {
          $setType(mode);
          selector->pop();
        }
    } |

    //        '\015' /* '\r' - misc character since converted to '\n' in input buffer */ |

    '\013'..'\037'
        // will only occur the first time this rule matches, and then will exit
        { $setType(CONTROL_CHAR); } |

    '\040'..'\041' |

    '\042' /* '\"' */
        {
            dquote_count = 1;

            if (mode == PY_SIMPLE_DQUOTE_STRING_END && (lookaheadMinusTwo != '\\' || noescape)) {
                mode = STRING_END;
                resetQuoteState();
                skip_dquote_processing = true;
                $setType(mode);
                selector->pop();
            }

            if (mode == SQUOTE_DOCSTRING_END || mode == SQUOTE_DOXYGEN_END || mode == CHAR_END)
                in_squotes = true;
        }
        // more double quotes are part of this one only where a quote is repeated: at the start of a Python string, in
        // a string of multiple double quotes, and in a string without escapes, e.g., "" in a C# verbatim string.
        // Otherwise the next double quote starts another string, e.g., "a""b" in C
        (options { greedy = true; } :
            {
                !skip_dquote_processing
                && (mode == PY_DQUOTE_STRING_START || is_multiple_dquotes || noescape)
                && (lookaheadMinusTwo != '\\' || noescape)
            }?
            '\042'
            {
                ++dquote_count;

                // 2 double quotes (+ 1 initial double quote) starts a Python docstring
                if (!in_squotes && mode == PY_DQUOTE_STRING_START && dquote_count == 2)
                    break;

                // 5 double quotes (+ 1 initial double quote) is an empty triple-quoted Python string
                if (!in_squotes && mode == PY_DQUOTE_STRING_START && dquote_count == 5)
                    break;

                // 3 ending double quotes should end the Python docstring
                if (!in_squotes && (mode == DQUOTE_DOCSTRING_END || mode == DQUOTE_DOXYGEN_END) && dquote_count == 3) {
                    resetQuoteState();
                    skip_dquote_processing = true;
                    $setType(mode);
                    selector->pop();
                    break;
                }
            }
        )*
    {
        // ignore Python double-quotes in single-quotes (e.g., '''"""a"""''')
        if (in_squotes)
            in_squotes = (LA(1) != '\047');  // keep ignoring if LA(1) is not a single quote
        else if (skip_dquote_processing)
            skip_dquote_processing = false;
        else {
            switch (mode) {
                case PY_DQUOTE_STRING_START: {
                    dquote_count_py = dquote_count + 1;
                    mode = ((dquote_count_py == 3) ? DQUOTE_DOCSTRING_END : STRING_END);
                    is_multiple_dquotes = true;

                    if (mode == DQUOTE_DOCSTRING_END && LA(1) == '\041')
                        mode = DQUOTE_DOXYGEN_END;

                    // special case for empty strings (e.g., "" and """""", """""""""""", etc.)
                    if (dquote_count_py == 2 || dquote_count_py % 6 == 0) {
                        resetQuoteState();
                        $setType(mode);
                        selector->pop();
                    }
                    break;
                }

                default: {
                    if (
                        !is_multiple_dquotes
                        && (
                            (noescape && dquote_count % 2 == 1)
                            || (!noescape && lookaheadMinusTwo != '\\' && mode == STRING_END)
                        )
                    ) {
                        resetQuoteState();
                        $setType(mode);
                        selector->pop();
                    }

                    if (is_multiple_dquotes && (dquote_count_py == dquote_count)) {
                        resetQuoteState();
                        $setType(mode);
                        selector->pop();
                    }
                    break;
                }
            }
        }
    } |

    '\043'..'\045' | 

    '&' |

    '\047' /* '\'' */
        {
            squote_count = 1;

            if (mode == PY_SIMPLE_SQUOTE_STRING_END && (lookaheadMinusTwo != '\\' || noescape)) {
                mode = CHAR_END;
                resetQuoteState();
                skip_squote_processing = true;
                $setType(mode);
                selector->pop();
            }

            if (mode == DQUOTE_DOCSTRING_END || mode == DQUOTE_DOXYGEN_END || mode == STRING_END)
                in_dquotes = true;
        }
        (options { greedy = true; } :
            { !skip_squote_processing && (mode == PY_SQUOTE_STRING_START || is_multiple_squotes) && (lookaheadMinusTwo != '\\' || noescape) }?
            '\047'
            {
                ++squote_count;

                // 2 single quotes (+ 1 initial single quote) starts a Python docstring
                if (!in_dquotes && mode == PY_SQUOTE_STRING_START && squote_count == 2)
                    break;

                // 5 single quotes (+ 1 initial single quote) is an empty triple-quoted Python string
                if (!in_dquotes && mode == PY_SQUOTE_STRING_START && squote_count == 5)
                    break;

                // 3 ending single quotes should end the Python docstring
                if (!in_dquotes && (mode == SQUOTE_DOCSTRING_END || mode == SQUOTE_DOXYGEN_END) && squote_count == 3) {
                    resetQuoteState();
                    skip_squote_processing = true;
                    $setType(mode);
                    selector->pop();
                    break;
                }
            }
        )*
    {
        // ignore Python single-quotes in double-quotes (e.g., """'''a'''""")
        if (in_dquotes)
            in_dquotes = (LA(1) != '\042');  // keep ignoring if LA(1) is not a double quote
        else if (skip_squote_processing)
            skip_squote_processing = false;
        else {
            switch (mode) {
                case PY_SQUOTE_STRING_START: {
                    squote_count_py = squote_count + 1;
                    mode = ((squote_count_py == 3) ? SQUOTE_DOCSTRING_END : CHAR_END);
                    is_multiple_squotes = true;

                    // found three double-quotes and an exclamation mark
                    if (mode == SQUOTE_DOCSTRING_END && LA(1) == '\041')
                        mode = SQUOTE_DOXYGEN_END;

                    // special case for empty strings (e.g., '' and '''''', '''''''''''', etc.)
                    if (squote_count_py == 2 || squote_count_py % 6 == 0) {
                        resetQuoteState();
                        $setType(mode);
                        selector->pop();
                    }
                    break;
                }

                default: {
                    if (!is_multiple_squotes && (lookaheadMinusTwo != '\\' && mode == CHAR_END)) {
                        resetQuoteState();
                        $setType(mode);
                        selector->pop();
                    }

                    if (is_multiple_squotes && (squote_count_py == squote_count)) {
                        resetQuoteState();
                        $setType(mode);
                        selector->pop();
                    }
                    break;
                }
            }
        }
    } |

    '\050' |

    '\051' /* ')' */
        // collect the rstring delimiter
        ({ mode == RAW_STRING_END }? RSTRING_DELIMITER)?
        {
            // for R-strings (C++) compare the at the end to the one from the start
            // after the delimiter, there must be a quote to end the string
            if (mode == RAW_STRING_END && delimiter == delimiter1 && LA(1) == '"') {
                mode = STRING_END;
            }
        } |

    '\052'..'\056' |

    '\057' /* '/' */ {
        if (lookaheadMinusTwo == '*'
            && (
                (mode == BLOCK_COMMENT_END)
                || (mode == JAVADOC_COMMENT_END)
                || (mode == DOXYGEN_COMMENT_END)
            )
        ) {
            $setType(mode); selector->pop();
        }
    } |

    '\060'..';' | 

    '<' |
    '=' |

    '>' {
        // looking for the end of an HTML comment in JavaScript (e.g., "-->")
        if (lookaheadMinusThree == '-' && lookaheadMinusTwo == '-' && mode == HTML_COMMENT_END) {
            $setType(mode); selector->pop();
        }
    } |

    '?'..'[' |

    '\\' { 
        // wipe out previous escape character
        if (lookaheadMinusTwo == '\\') {
            lookaheadMinusOne = 0;
        }
    } |

    ']' {
        // detect the end of a CMake bracket argument or block comment (both end with '=]' or ']]')
        if ((mode == CMAKE_BLOCK_COMMENT_END) && (lookaheadMinusTwo == '=' || lookaheadMinusTwo == ']')) {
            $setType(mode); selector->pop();
        }
    } |

    '^'..'_' |

    '`' {
        if (scopeCount == 0 && lookaheadMinusTwo != '\\' && mode == BACKTICK_END) {
            $setType(mode);
            selector->pop();
        }
    } |

    'a'..'z' |

    '{' {
        if (lookaheadMinusTwo == '$' && mode == BACKTICK_END)
            ++scopeCount;
    } |

    '|' |

    '}' {
        if (scopeCount > 0 && mode == BACKTICK_END)
            --scopeCount;
    } |

    '~'..'\377') {

        // not the first character anymore
        first = false;

        /* 
            About to read a newline, or the EOF.  Line comments may need
            to end before the newline is consumed. Strings and characters on a preprocessor line also need to end, even if unterminated

            Line comments are not ended if there is a line continuation character for C and C++. They do end the line comment for
            C# and Java
        */
        auto endCheck = [&]() {
            if (_ttype == COMMENT_TEXT && (inLanguage(LANGUAGE_CXX) || inLanguage(LANGUAGE_C)) && lookaheadMinusOne == '\\' && LA(1) == '\n') {

                // line continuation for C++ and C of line comments
                ;

            } else if (_ttype == COMMENT_TEXT &&
                ((LA(1) == '\n' && mode != RAW_STRING_END) || LA(1) == EOF_CHAR) &&
                ((((mode == STRING_END || mode == RAW_STRING_END) || mode == CHAR_END) && (onpreprocline || mode == RAW_STRING_END))
                 || mode == LINE_COMMENT_END || mode == LINE_DOXYGEN_COMMENT_END || mode == HASHBANG_COMMENT_END || mode == HASHTAG_COMMENT_END)) {

                $setType(mode);
                selector->pop();
            }
        };
        endCheck();

        // a run of characters without any special processing is consumed directly, with the
        // same record of previous characters, and the check of the end after the last of them,
        // since the end can only occur before a newline or EOF
        if (_ttype == COMMENT_TEXT && isPlainCharacter(LA(1))) {
            consumePlainCharacters(lookaheadMinusThree, lookaheadMinusTwo, lookaheadMinusOne);

            endCheck();
        }
   } )+
;

protected
RSTRING_DELIMITER:
    { delimiter = ""; }
    (options { greedy = true; } : { delimiter.size() < delimiter1.size() }? { delimiter += static_cast<char>(LA(1)); }
        ~('(' | ')' | '\\' | '\n' | ' ' | '\t' ))*
;
