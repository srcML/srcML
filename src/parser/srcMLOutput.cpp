// SPDX-License-Identifier: GPL-3.0-only
/**
 * @file srcMLOutput.cpp
 *
 * @copyright Copyright (C) 2003-2024 srcML, LLC. (www.srcML.org)
 *
 * This file is part of the srcML Toolkit.
 *
 * Output of the XML format based on srcMLParser
 */

#include <srcMLOutput.hpp>
#include <array>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#undef CONST
#undef VOID
#undef DELETE
#undef INTERFACE
#undef OUT
#undef IN
#undef THIS
#include <srcMLParserTokenTypes.hpp>
#include <srcMLToken.hpp>

// Definition of elements, including name, URI, attributes, and special processing
// Included to take advantage of inlined methods
#include <srcMLOutputElements.hpp>

namespace {
    // the elements a token of an argument of a few tokens opens before its text and closes after it, by its category
    struct ArgumentPiece {
        int opens;
        int open[4];
        int closes;
        int close[4];
    };
    constexpr int SARG = srcMLParserTokenTypes::SARGUMENT;
    constexpr int SEXPR = srcMLParserTokenTypes::SEXPRESSION;
    constexpr int SNM = srcMLParserTokenTypes::SNAME;
    constexpr ArgumentPiece argumentPieces[] = {
        { 3, { SARG, SEXPR, srcMLParserTokenTypes::SSTRING }, 0, {} },                      // ARGSTRINGOPEN
        { 0, {}, 3, { srcMLParserTokenTypes::SSTRING, SEXPR, SARG } },                      // ARGSTRINGCLOSE
        { 3, { SARG, SEXPR, srcMLParserTokenTypes::SOPERATOR }, 1, { srcMLParserTokenTypes::SOPERATOR } }, // ARGOPERATOROPEN
        { 1, { SNM }, 3, { SNM, SEXPR, SARG } },                                            // ARGNAMECLOSE
        { 1, { srcMLParserTokenTypes::SLITERAL }, 3, { srcMLParserTokenTypes::SLITERAL, SEXPR, SARG } }, // ARGNUMBERCLOSE
        { 4, { SARG, SEXPR, SNM, SNM }, 1, { SNM } },                                       // ARGMEMBEROPEN
        { 2, { SNM, SNM }, 1, { SNM } },                                                    // MEMBERNAMEOPEN
        { 1, { SNM }, 4, { SNM, SNM, SEXPR, SARG } },                                       // MEMBERNAMECLOSE
        { 2, { srcMLParserTokenTypes::SCPP_MACRO_DEFN, SNM }, 2, { SNM, srcMLParserTokenTypes::SCPP_MACRO_DEFN } }, // MACRONAME
    };

    // the element of a token that is its own element, by its category
    int wrappedElement(int category) {
        switch (category) {
        case WRAPPEDNAME:     return srcMLParserTokenTypes::SNAME;
        case WRAPPEDOPERATOR: return srcMLParserTokenTypes::SOPERATOR;
        case WRAPPEDLITERAL:  return srcMLParserTokenTypes::SLITERAL;
        case WRAPPEDMODIFIER: return srcMLParserTokenTypes::SMODIFIER;
        case WRAPPEDDIRECTIVE: return srcMLParserTokenTypes::SCPP_DIRECTIVE;
        default:              return srcMLParserTokenTypes::SFUNCTION_SPECIFIER;
        }
    }

    // the characters of text that are newlines, or are escaped
    constexpr auto special_text_chars = [] {
        std::array<bool, 256> table{};
        table['\n'] = true;
        table['\r'] = true;
        table['<'] = true;
        table['>'] = true;
        table['&'] = true;
        return table;
    }();

    // token types whose text has no newline and no character that is escaped, e.g., a name, a ";", or a keyword
    constexpr auto plain_text_types = [] {
        std::array<bool, 1024> table{};
        for (int type : { srcMLParserTokenTypes::NAME, srcMLParserTokenTypes::CONSTANTS, srcMLParserTokenTypes::WS,
                          srcMLParserTokenTypes::LPAREN, srcMLParserTokenTypes::RPAREN, srcMLParserTokenTypes::LCURLY,
                          srcMLParserTokenTypes::RCURLY, srcMLParserTokenTypes::LBRACKET, srcMLParserTokenTypes::RBRACKET,
                          srcMLParserTokenTypes::TERMINATE, srcMLParserTokenTypes::COMMA, srcMLParserTokenTypes::PERIOD,
                          srcMLParserTokenTypes::COLON, srcMLParserTokenTypes::EQUAL,
                          srcMLParserTokenTypes::PREPROC, srcMLParserTokenTypes::MULTOPS, srcMLParserTokenTypes::SNOP,
                          srcMLParserTokenTypes::BLOCK_COMMENT_START, srcMLParserTokenTypes::LINE_COMMENT_START,
                          srcMLParserTokenTypes::DOXYGEN_COMMENT_START, srcMLParserTokenTypes::QMARK,
                          srcMLParserTokenTypes::DESTOP, srcMLParserTokenTypes::DOTDOTDOT,
                          srcMLParserTokenTypes::DEFINE, srcMLParserTokenTypes::INCLUDE, srcMLParserTokenTypes::ENDIF,
                          srcMLParserTokenTypes::IFDEF, srcMLParserTokenTypes::IFNDEF, srcMLParserTokenTypes::UNDEF,
                          srcMLParserTokenTypes::STRUCT, srcMLParserTokenTypes::UNION, srcMLParserTokenTypes::ENUM,
                          srcMLParserTokenTypes::TYPEDEF, srcMLParserTokenTypes::STATIC, srcMLParserTokenTypes::EXTERN,
                          srcMLParserTokenTypes::INLINE, srcMLParserTokenTypes::CONST, srcMLParserTokenTypes::VOID,
                          srcMLParserTokenTypes::IF, srcMLParserTokenTypes::ELSE, srcMLParserTokenTypes::FOR,
                          srcMLParserTokenTypes::WHILE, srcMLParserTokenTypes::DO, srcMLParserTokenTypes::SWITCH,
                          srcMLParserTokenTypes::CASE, srcMLParserTokenTypes::DEFAULT, srcMLParserTokenTypes::BREAK,
                          srcMLParserTokenTypes::CONTINUE, srcMLParserTokenTypes::GOTO, srcMLParserTokenTypes::RETURN,
                          srcMLParserTokenTypes::SIZEOF })
            table[type] = true;
        return table;
    }();

    // token types whose text has no newline, but may have a character that is escaped
    constexpr auto escaped_text_types = [] {
        std::array<bool, 1024> table{};
        for (int type : { srcMLParserTokenTypes::OPERATORS, srcMLParserTokenTypes::TRETURN, srcMLParserTokenTypes::REFOPS,
                          srcMLParserTokenTypes::TEMPOPS, srcMLParserTokenTypes::TEMPOPE,
                          srcMLParserTokenTypes::ASSIGNMENT, srcMLParserTokenTypes::STRING_START,
                          srcMLParserTokenTypes::CHAR_START })
            table[type] = true;
        return table;
    }();

    // the position of the next newline or escaped character from p, or the size if none
    std::size_t nextSpecial(const char* data, std::size_t p, std::size_t size) {

#if defined(__ARM_NEON)
        const uint8x16_t newline = vdupq_n_u8('\n');
        const uint8x16_t cr = vdupq_n_u8('\r');
        const uint8x16_t lt = vdupq_n_u8('<');
        const uint8x16_t gt = vdupq_n_u8('>');
        const uint8x16_t amp = vdupq_n_u8('&');
        while (p + 16 <= size) {
            const uint8x16_t c = vld1q_u8(reinterpret_cast<const uint8_t*>(data + p));
            const uint8x16_t special = vorrq_u8(vorrq_u8(vorrq_u8(vceqq_u8(c, newline), vceqq_u8(c, cr)),
                vorrq_u8(vceqq_u8(c, lt), vceqq_u8(c, gt))), vceqq_u8(c, amp));

            const uint64_t found = vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(special), 4)), 0);
            if (found)
                return p + static_cast<std::size_t>(__builtin_ctzll(found) / 4);

            p += 16;
        }
#endif
        while (p < size && !special_text_chars[static_cast<unsigned char>(data[p])])
            ++p;

        return p;
    }

    void srcMLTextWriterWriteNamespace(xmlTextWriterPtr xout, const Namespace& ns) {

        std::string prefix = "xmlns";
        if (!ns.prefix.empty()) {
            prefix += ':';
            prefix += ns.prefix;
        }

        xmlTextWriterWriteAttribute(xout, BAD_CAST prefix.data(), BAD_CAST ns.uri.data());
    }

    // itoa-type function, into the end of the caller's buffer
    inline std::string_view positoa(int n, char (&s)[sizeof(int) * 4]) {

        static constexpr char pairs[] =
            "00010203040506070809101112131415161718192021222324252627282930313233343536373839"
            "40414243444546474849505152535455565758596061626364656667686970717273747576777879"
            "8081828384858687888990919293949596979899";

        char* end = s + sizeof(s);
        char* p = end;
        unsigned int u = static_cast<unsigned int>(n);
        while (u >= 100) {
            const unsigned int pair = (u % 100) * 2;
            u /= 100;
            *--p = pairs[pair + 1];
            *--p = pairs[pair];
        }
        if (u >= 10) {
            *--p = pairs[u * 2 + 1];
            *--p = pairs[u * 2];
        } else {
            *--p = static_cast<char>('0' + u);
        }

        return std::string_view(p, static_cast<std::size_t>(end - p));
    }
}

/**
 * srcMLOutput
 * @param ints a token stream
 * @param filename if output to a file
 * @param language the unit language
 * @param xml_enc output encoding
 * @param op output operations
 * @param ts tabstop size
 * @param output_buffer if output is to a output buffer
 *
 * Constructor. Handles all outputs.
 */
srcMLOutput::srcMLOutput(TokenStream* ints,
                         xmlOutputBuffer* output_buffer,
                         const char* language,
                         const char* xml_enc,
                         OPTION_TYPE& op,
                         const Attributes& attributes,
                         const std::optional<std::pair<std::string, std::string>>& processing_instruction,
                         size_t ts)
    : output_buffer(output_buffer), input(ints), unit_language(language),
      options(op), xml_encoding(xml_enc), attributes(attributes), processing_instruction(processing_instruction),
      tabsize(ts)
{
    // open the output text writer stream
    xout = xmlNewTextWriter(output_buffer);
}

/**
 * initNamespaces
 *
 * Initialize the output namespaces.
 */
void srcMLOutput::initNamespaces(const Namespaces& otherns) {

    // the namespaces of the archive are those of the first initialization, which are kept as the first namespaces
    // until the namespaces are replaced, as namespaces are only added, so they are copied only then
    if (depth != 0 && !archiveNamespacesKept) {
        archiveNamespaces.assign(namespaces.begin(), namespaces.begin() + static_cast<std::ptrdiff_t>(archiveNamespacesCount));
        archiveNamespacesKept = true;
    }

    // the default namespaces with the other namespaces merged in, which are nearly always the same other namespaces
    // as the last time in the thread, e.g., those of the archive, so the merged namespaces are kept for them
    struct MergedNamespaces {
        Namespaces other;
        Namespaces merged;
        bool valid = false;
    };
    static thread_local MergedNamespaces merged;
    const auto same = [](const Namespaces& one, const Namespaces& other) {
        if (one.size() != other.size())
            return false;
        for (size_t i = 0; i < one.size(); ++i) {
            if (one[i].uri != other[i].uri || one[i].prefix != other[i].prefix || one[i].flags != other[i].flags)
                return false;
        }
        return true;
    };
    if (!merged.valid || !same(merged.other, otherns)) {
        merged.other = otherns;
        merged.merged.clear();
        merged.merged.reserve(default_namespaces.size() + otherns.size());
        merged.merged.assign(default_namespaces.begin(), default_namespaces.end());
        merged.merged += otherns;
        merged.valid = true;
    }
    namespaces = merged.merged;

    if (depth == 0) {
        archiveNamespacesCount = namespaces.size();
        archiveNamespacesKept = false;
    }

    // position attributes up to the value, e.g., ' pos:start="', with the prefix of this output, kept for the prefix
    // of the last time in the thread
    struct PositionAttributes {
        std::string prefix;
        std::string start;
        std::string end;
        bool valid = false;
    };
    static thread_local PositionAttributes position;
    const std::string_view prefix(namespaces[POS].prefix);
    if (!position.valid || position.prefix != prefix) {
        position.prefix = prefix;
        position.start.assign(" ").append(prefix).append(!prefix.empty() ? ":" : "").append("start=\"");
        position.end.assign(" ").append(prefix).append(!prefix.empty() ? ":" : "").append("end=\"");
        position.valid = true;
    }
    startAttribute = position.start;
    endAttribute = position.end;
}

/**
 * ~srcMLOutput
 *
 * Destructor.  Closes output.
 */
srcMLOutput::~srcMLOutput() {

    close();
}

/**
 * close
 *
 * Close/finish the output.
 */
void srcMLOutput::close() {

    if (xout) {

        if (startedOutput)
            xmlTextWriterEndDocument(xout);
        xmlFreeTextWriter(xout);
        xout = 0;
        output_buffer = 0;

    } else if (output_buffer) {

        xmlOutputBufferClose(output_buffer);
        output_buffer = 0;
    }
}

void srcMLOutput::outputUnitSeparator() {

    processText("\n\n", 2);
}

/**
 * setTokenStream
 * @param ints token stream to set to.
 *
 * Set the token stream.
 */
void srcMLOutput::setTokenStream(TokenStream& ints) {

    input = &ints;
}

/**
 * consume
 * @param language unit language attribute
 * @param revision unit revision attribute
 * @param url unit url attribute
 * @param filename unit filename attribute
 * @param version unit version attribute
 * @param timestamp unit timestamp attribute
 * @param hash unit hash attribute
 *
 * Start consumption of tokens/parsing of source code with unit attributes.
 */
void srcMLOutput::consume(const char* language, const char* revision, const char* url, const char* filename,
                          const char* version, const char* timestamp, const char* hash, const char* encoding) {

    // store attributes so that first occurrence of unit element will be correct
    unit_revision = revision;
    unit_url = url;
    unit_filename = filename;
    unit_version = version;
    unit_timestamp = timestamp;
    unit_language = language;
    unit_hash = hash;
    unit_encoding = encoding;

    // the tag text depends on the prefixes and on positions, so it is kept for the outputs of the thread with the same
    // ones, except for the elements of other namespaces
    std::string key(isoption(options, SRCML_PARSER_OPTION_POSITION) ? "p" : "n");
    for (const auto& ns : namespaces) {
        key += ns.prefix;
        key += '\0';
    }
    if (key != table.key || tags.size() != elementTable().size()) {
        tags.assign(elementTable().size(), TagText());
        table.others.clear();
        table.key = std::move(key);
    } else {
        for (const int type : table.others)
            tags[type].kind = TagText::UNKNOWN;
        table.others.clear();
    }

    // output buffered for writing in blocks, unless it is written in the memory of the output buffer
    if (!directBuffer) {
        if (!outbuf)
            outbuf.reset(new char[OUTPUT_BLOCK_SIZE]);
        outbase = outptr = outbuf.get();
        outend = outbase + OUTPUT_BLOCK_SIZE;
    }

    writerPending = true;
    isConsumed = true;

    // the position of the text output so far, for the positions of elements
    currentPosition = Position();

    bool ended = false;
    if (!isoption(options, SRCML_PARSER_OPTION_POSITION)) {
        try {
            while (!ended) {
                TokenVector* tokens = input->nextTokens();
                if (!tokens)
                    break;

                antlr::RefToken* token = tokens->begin();
                antlr::RefToken* const last = tokens->end();
                while (token != last) {

                    token = outputFastRun(token, last);
                    if (token == last)
                        break;

                    if ((*token)->getType() == antlr::Token::EOF_TYPE) {
                        ended = true;
                        break;
                    }

                    outputToken(*token);

                    token->releaseInline();
                    ++token;
                }

                // the rest of the input is not parsed when the output cannot be written
                if (outputFailed)
                    break;
            }
        } catch (...) {
            const auto& buffer = input->getOutputBuffer();
            for (const auto& token: *buffer) {
                if (token)
                    outputToken(token);
            }
            flushOutput();
            throw;
        }
    }

    if (isoption(options, SRCML_PARSER_OPTION_POSITION)) {
        try {
            while (!ended) {
                TokenVector* tokens = input->nextTokens();
                if (!tokens)
                    break;

                for (auto& token : *tokens) {
                    if (!positionToken(token)) {
                        ended = true;
                        break;
                    }
                }

                // the rest of the input is not parsed when the output cannot be written
                if (outputFailed)
                    break;
            }
        } catch (...) {
            const auto& buffer = input->getOutputBuffer();
            for (const auto& token: *buffer) {
                if (token)
                    outputToken(token);
            }
            flushOutput();
            throw;
        }
    }

    while (!ended && !outputFailed) {
        try {
            const antlr::RefToken& token = input->nextToken();

            if (!isoption(options, SRCML_PARSER_OPTION_POSITION)) {

                if (token->getType() == antlr::Token::EOF_TYPE)
                    break;

                outputToken(token);

            } else {

                antlr::RefToken queued = token;
                if (!positionToken(queued))
                    break;
            }
        } catch (...) {
            const auto& buffer = input->getOutputBuffer();
            for (const auto& token: *buffer) {
                outputToken(token);
            }
            flushOutput();
            throw;
        }
    }

    flushOutput();
}

/**
 * flushOutput
 *
 * Write the buffered output to the output buffer.
 */
void srcMLOutput::flushOutput() {

    // after a failure, the output is discarded
    if (outputFailed) {
        outptr = outbase;
        return;
    }

    const size_t outsize = static_cast<size_t>(outptr - outbase);
    if (directBuffer) {
        directBuffer->use += static_cast<unsigned int>(outsize);
        directBuffer->content[directBuffer->use] = 0;
        output_buffer->written += (int) outsize;
        outbase = outptr = outend = nullptr;
        return;
    }

    if (outsize == 0)
        return;

    writeOutput(outbase, outsize);
    outptr = outbase;
}

void srcMLOutput::writeOutput(const char* s, size_t size) {

    if (output_buffer->writecallback
        && (!output_buffer->encoder || std::string_view(output_buffer->encoder->name) == "UTF-8")) {
        xmlOutputBufferFlush(output_buffer);
        output_buffer->writecallback(output_buffer->context, s, (int) size);
        output_buffer->written += (int) size;
        return;
    }

    if (xmlOutputBufferWrite(output_buffer, (int) size, s) < 0)
        failOutput();
}

/**
 * failOutput
 *
 * The output could not be written, e.g., past the size limit of the output buffer, so the rest of the output is
 * discarded, and the output buffer is marked with the error, so libxml2 writes nothing more to it.
 */
bool srcMLOutput::failOutput() {

    outputFailed = true;
    if (output_buffer && !output_buffer->error)
        output_buffer->error = XML_ERR_NO_MEMORY;

    // the rest of the output is discarded in a block of its own
    directBuffer = nullptr;
    if (!outbuf)
        outbuf.reset(new char[OUTPUT_BLOCK_SIZE]);
    outbase = outptr = outbuf.get();
    outend = outbase + OUTPUT_BLOCK_SIZE;

    return true;
}

bool srcMLOutput::outputRawFull(const char* s, size_t size) {

    flushOutput();

    // after a failure, the output is discarded
    if (outputFailed)
        return true;

    if (directBuffer) {
        xmlOutputBufferFlush(output_buffer);

        // an xmlBuffer cannot grow past INT_MAX, so it is not asked to
        const size_t needed = size + OUTPUT_BLOCK_SIZE;
        if (directBuffer->size - directBuffer->use <= needed) {
            constexpr size_t limit = INT_MAX - OUTPUT_BLOCK_SIZE;
            if (directBuffer->use + needed > limit)
                return failOutput();

            const size_t grow = std::min(std::max<size_t>(needed, directBuffer->use), limit - directBuffer->use);
            if (xmlBufferGrow(directBuffer, static_cast<unsigned int>(grow)) < 0)
                return failOutput();
        }

        outbase = outptr = reinterpret_cast<char*>(directBuffer->content) + directBuffer->use;
        outend = reinterpret_cast<char*>(directBuffer->content) + directBuffer->size - 1;

        if (size > static_cast<size_t>(outend - outptr)) {
            outbase = outptr = outend = nullptr;
            if (xmlBufferAdd(directBuffer, BAD_CAST s, static_cast<int>(size)) != 0)
                return failOutput();
            output_buffer->written += (int) size;
            return true;
        }

        return false;
    }

    if (size > OUTPUT_BLOCK_SIZE) {
        writeOutput(s, size);
        return true;
    }

    return false;
}

void srcMLOutput::closeWriterStartTag() {

    flushOutput();
    xmlTextWriterWriteRawLen(xout, BAD_CAST "", 0);
    writerPending = false;
}

/**
 * outputAttribute
 * @param name attribute name
 * @param value attribute value
 *
 * Output an attribute with the same escaping as xmlTextWriterWriteAttribute().
 */
void srcMLOutput::outputAttribute(const char* name, const char* value) {

    outputRaw(" ", 1);
    outputRaw(name);
    outputRaw("=\"", 2);

    // values without special characters are output directly
    const char* p = value;
    while (*p >= 0x20 && *p < 0x7F && *p != '&' && *p != '<' && *p != '>' && *p != '"')
        ++p;
    if (*p == '\0') {
        outputRaw(value, (int) (p - value));
    } else {
        xmlBufferPtr buffer = xmlBufferCreate();
        xmlAttrSerializeTxtContent(buffer, 0, 0, BAD_CAST value);
        outputRaw((const char*) xmlBufferContent(buffer), xmlBufferLength(buffer));
        xmlBufferFree(buffer);
    }

    outputRaw("\"", 1);
}

/**
 * outputXMLDecl
 *
 * Output the starting xml declaration.
 */
void srcMLOutput::outputXMLDecl() {

    // issue the xml declaration, but only if we want to
    if (depth == 0 && !isoption(options, SRCML_PARSER_OPTION_NO_XML_DECL))
        xmlTextWriterStartDocument(xout, XML_VERSION.data(), xml_encoding, XML_DECLARATION_STANDALONE.data());
}

/**
 * outputProcessingInstruction
 *
 * Output a pre-root preprocessing instruction.
 */
void srcMLOutput::outputProcessingInstruction() {

    if (depth == 0 && processing_instruction) {

        startedOutput = true;

        xmlTextWriterStartPI(xout, BAD_CAST processing_instruction->first.data());
        xmlTextWriterWriteString(xout, BAD_CAST processing_instruction->second.data());
        xmlTextWriterEndPI(xout);
        xmlTextWriterWriteString(xout, BAD_CAST "\n");
    }
}

/**
 * outputNamespaces
 *
 * Output the namespaces on the units.
 */
void srcMLOutput::outputNamespaces() {

    // based on options, turn on specific namespaces (i.e., mark as used)
    if (isoption(options, SRCML_OPTION_CPP_DECLARED))
        findNSURI(namespaces, SRCML_CPP_NS_URI)->flags |= NS_USED;

    if (isoption(options, SRCML_PARSER_OPTION_POSITION))
        findNSURI(namespaces, SRCML_POSITION_NS_URI)->flags |= NS_USED;

    if (isoption(options, SRCML_OPTION_DEBUG))
        findNSURI(namespaces, SRCML_ERROR_NS_URI)->flags |= NS_USED;

    for (const auto& ns : namespaces) {

        // output standard namespaces for outer unit or non-archive unit
        if (depth == 0 || !isoption(options, SRCML_OPTION_ARCHIVE)) {

            // must be required, or on the root and used
            if ((ns.flags & NS_STANDARD) && ((ns.flags & NS_REQUIRED) || ((ns.flags & NS_ROOT) && (ns.flags & NS_USED)))) {
                srcMLTextWriterWriteNamespace(xout, ns);
                continue;
            }

            // must be user registered
            if (ns.flags & NS_REGISTERED && !(ns.flags & NS_STANDARD)) {
                srcMLTextWriterWriteNamespace(xout, ns);
                continue;
            }
        }

        // output standard namespaces for inner unit or non-archive unit
        if (depth == 1 || !isoption(options, SRCML_OPTION_ARCHIVE)) {

            // must be required, must not be on the root, and must be used
            if ((ns.flags & NS_STANDARD) && !(ns.flags & NS_ROOT) && !(ns.flags & NS_REQUIRED) && (ns.flags & NS_USED)) {
                srcMLTextWriterWriteNamespace(xout, ns);
                continue;
            } else if ((ns.flags & NS_REGISTERED) && !inArchiveNamespaces(ns.uri)) {
                srcMLTextWriterWriteNamespace(xout, ns);
                continue;
            }
        }
    }
}

/**
 * startUnit
 * @param language the language attribute
 * @param revision what version of srcML
 * @param url the url attribute
 * @param filename the filename attribute
 * @param version the version attribute
 * @param timestamp the timestamp attribute
 * @param hash the hash attribute
 * @param encoding the encoding attribute
 * @param outer is this an outer or inner unit
 *
 * Output the start of a unit tag.
 */
void srcMLOutput::startUnit(const char* language, const char* revision,
                            const char* url, const char* filename,
                            const char* version, const char* timestamp,
                            const char* hash,
                            const char* encoding,
                            const Attributes& unit_attributes,
                            bool output_macrolist) {

    // go with default encoding
    if (!encoding || encoding[0] == '\0') {
        encoding = "UTF-8";
    }

    startedOutput = true;

    // start of main tag
    std::string_view unitprefix = namespaces[SRC].prefix;
    xmlTextWriterStartElementNS(xout, BAD_CAST (!unitprefix.empty() ? unitprefix.data() : 0), BAD_CAST "unit", 0);

    // output namespaces for root and nested units
    if (isoption(options, SRCML_OPTION_NAMESPACE_DECL)) {
        outputNamespaces();
    }

    // options
    std::string soptions;
    if (isoption(options, SRCML_PARSER_OPTION_CPP_TEXT_ELSE))
        soptions = "CPP_TEXT_ELSE";

    if (isoption(options, SRCML_PARSER_OPTION_CPP_MARKUP_IF0)) {
        if (!soptions.empty())
            soptions += ',';
        soptions += "CPP_MARKUP_IF0";
    }

    if (isoption(options, SRCML_OPTION_LINE)) {
        if (!soptions.empty())
            soptions += ',';
        soptions += "LINE";
    }

    // revision standard attribute
    if (revision) {
        xmlTextWriterWriteAttribute(xout, BAD_CAST UNIT_ATTRIBUTE_REVISION.data(), BAD_CAST revision);
    }

    // language standard attribute
    if (language) {
        xmlTextWriterWriteAttribute(xout, BAD_CAST UNIT_ATTRIBUTE_LANGUAGE.data(), BAD_CAST language);
    }

    // url standard attribute
    if (url) {
        xmlTextWriterWriteAttribute(xout, BAD_CAST UNIT_ATTRIBUTE_URL.data(), BAD_CAST url);
    }

    // filename standard attribute
    if (filename) {
        xmlTextWriterWriteAttribute(xout, BAD_CAST UNIT_ATTRIBUTE_FILENAME.data(), BAD_CAST filename);
    }

    // version standard attribute
    if (version) {
        xmlTextWriterWriteAttribute(xout, BAD_CAST UNIT_ATTRIBUTE_VERSION.data(), BAD_CAST version);
    }

    // tabsize standard attribute
    if (isoption(options, SRCML_PARSER_OPTION_POSITION)) {
        std::string tabattribute(namespaces[POS].getPrefix());
        if (!tabattribute.empty())
            tabattribute += ':';
        for (auto c : "tabs"sv)
            tabattribute += c;
        auto stabsize = std::to_string(tabsize);
        xmlTextWriterWriteAttribute(xout, BAD_CAST tabattribute.data(), BAD_CAST stabsize.data());
    }

    // timestamp standard attribute
    if (timestamp) {
        xmlTextWriterWriteAttribute(xout, BAD_CAST UNIT_ATTRIBUTE_TIMESTAMP.data(), BAD_CAST timestamp);
    }

    // hash standard attribute
    if (hash) {
        xmlTextWriterWriteAttribute(xout, BAD_CAST UNIT_ATTRIBUTE_HASH.data(), BAD_CAST hash);
    }

    // encoding standard attribute
    if (isoption(options, SRCML_PARSER_OPTION_STORE_ENCODING)) {
        xmlTextWriterWriteAttribute(xout, BAD_CAST UNIT_ATTRIBUTE_SOURCE_ENCODING.data(), BAD_CAST encoding);
    }

    // options standard attribute
    if (depth == 0 && !soptions.empty()) {
        xmlTextWriterWriteAttribute(xout, BAD_CAST UNIT_ATTRIBUTE_OPTIONS.data(), BAD_CAST soptions.data());
    }

    // custom attributes
    for (const auto& attribute : unit_attributes) {
        std::string qName;
        if (!attribute.prefix.empty()) {
            qName += attribute.prefix;
            qName += ':';
        }
        qName += attribute.name;

        xmlTextWriterWriteAttribute(xout, BAD_CAST qName.data(), BAD_CAST attribute.value.data());
    }

    if (output_macrolist)
        outputMacroList();

    if (depth == 0)
        depth = 1;
}

/**
 * startUnitElement
 *
 * Start the unit element only, without its attributes and namespaces, for a unit whose start tag is written again
 * when it ends, with the namespaces marked as used as the start tag marks them.
 */
void srcMLOutput::startUnitElement() {

    startedOutput = true;

    std::string_view unitprefix = namespaces[SRC].prefix;
    xmlTextWriterStartElementNS(xout, BAD_CAST (!unitprefix.empty() ? unitprefix.data() : 0), BAD_CAST "unit", 0);

    if (isoption(options, SRCML_OPTION_NAMESPACE_DECL)) {
        if (isoption(options, SRCML_OPTION_CPP_DECLARED))
            findNSURI(namespaces, SRCML_CPP_NS_URI)->flags |= NS_USED;
        if (isoption(options, SRCML_PARSER_OPTION_POSITION))
            findNSURI(namespaces, SRCML_POSITION_NS_URI)->flags |= NS_USED;
        if (isoption(options, SRCML_OPTION_DEBUG))
            findNSURI(namespaces, SRCML_ERROR_NS_URI)->flags |= NS_USED;
    }

    if (depth == 0)
        depth = 1;
}

/**
 * setMacroList
 * @param list the user defined macro list
 *
 * Set the macro list to use for output.
 */
void srcMLOutput::setMacroList(std::vector<std::string> & list) {

    user_macro_list = list;
}

/**
 * outputMacroList
 *
 * Output the stored user defined macro list meta data.
 */
void srcMLOutput::outputMacroList() {

    for(std::vector<std::string>::size_type i = 0; i < user_macro_list.size(); i += 2) {

        xmlTextWriterStartElement(xout, BAD_CAST "macro-list");
        xmlTextWriterWriteAttribute(xout, BAD_CAST "token", BAD_CAST user_macro_list[i].data());
        xmlTextWriterWriteAttribute(xout, BAD_CAST "type", BAD_CAST user_macro_list[i + 1].data());
        xmlTextWriterEndElement(xout);
    }
}

/**
 * processText
 * @param str text to output
 *
 * Callback to process/output text.
 */
inline void srcMLOutput::processText(std::string_view str) {

    // skip processing empty stings
    if (str.empty())
        return;

    closeStartTag();

    // in one pass, count lines of code, where "\r\n" and "\r" are newlines as in XML parsing, and output any '<',
    // '>', or '&', with any text before
    const char* data = str.data();
    const std::size_t size = str.size();
    std::size_t lastp = 0;
    for (std::size_t p = nextSpecial(data, 0, size); p < size; p = nextSpecial(data, p + 1, size)) {

        const unsigned char c = static_cast<unsigned char>(data[p]);
        switch (c) {
        case '\n':
            if (p > 0 ? data[p - 1] != '\r' : !srcLastCR)
                ++srcNewlines;
            break;

        case '\r':
            ++srcNewlines;
            break;

        default:
            outputRaw(&data[lastp], p - lastp);

            if (c == '<')
                outputRaw("&lt;"sv);
            else if (c == '>')
                outputRaw("&gt;"sv);
            else
                outputRaw("&amp;"sv);

            lastp = p + 1;
            break;
        }
    }

    // the line ends with the last character
    const char last = data[size - 1];
    srcPartialLine = last != '\n' && last != '\r';
    srcLastCR = last == '\r';

    // output remaining text after last '<', '>', or '&', or the entire string if these do not occur
    outputRaw(&data[lastp], size - lastp);
}

/**
 * processText
 * @param s string to output
 * @param size of bytes to output
 *
 * Callback to process/output text outputting size bytes.
 */
inline void srcMLOutput::processText(const char* s, int size) {

    xmlTextWriterWriteRawLen(xout, BAD_CAST (unsigned char*) s, size);
}

/**
 * processText
 * @param token token to output as text
 *
 * Callback to process/output token as text.
 */
inline void srcMLOutput::processText(const antlr::RefToken& token) {

    const auto& plain = plain_text_types;
    const std::string_view text = token->getText();
    const int type = token->getType();
    if (type >= 0 && type < (int) plain.size() && plain[type] && !text.empty()) {
        closeStartTag();
        srcPartialLine = true;
        srcLastCR = false;
        outputRaw(text);
        return;
    }

    if (type == srcMLParserTokenTypes::EOL && !text.empty() && text[0] == '\n') {
        closeStartTag();
        if (!srcLastCR)
            ++srcNewlines;
        srcPartialLine = text.size() > 1;
        srcLastCR = false;
        outputRaw(text);
        return;
    }

    processText(text);
}

/**
 * processTextPosition
 * @param token token to output as text
 *
 * Callback to process/output token as text with position information.
 */
void srcMLOutput::addPosition(const antlr::RefToken&) {

    if (!outputEntry)
        return;
    const Position& start = outputEntry->start;
    const Position& end = outputEntry->end;

    // how we detect empty elements: the position is wrong
    if (end.line < start.line || (end.line == start.line && end.column < start.column))
            return;

    // highly optimized as this is output for every start tag
    char digits[sizeof(int) * 4];
    // position start attribute, e.g. pos:start="1:4"
    outputRaw(startAttribute.data(), (int) startAttribute.size());
    outputRaw(positoa(start.line, digits));
    outputRaw(":", 1);
    outputRaw(positoa(start.column, digits));
    outputRaw("\"", 1);

    // position end attribute, e.g. pos:end="2:1"
    outputRaw(endAttribute.data(), (int) endAttribute.size());
    if (start.line > end.line) {
        outputRaw("INVALID_POS(");
    }
    outputRaw(positoa(end.line, digits));
    if (start.line > end.line) {
        outputRaw(")");
    }
    outputRaw(":", 1);
    outputRaw(positoa(end.column, digits));
    outputRaw("\"", 1);
}

void srcMLOutput::processToken(const antlr::RefToken& token, const TagText& tag, const char* attr_name1, const char* attr_value1,
                                const char* attr_name2, const char* attr_value2) {

    bool isposition = isoption(options, SRCML_PARSER_OPTION_POSITION);

    if (isstart(token) || isempty(token)) {

        closeStartTag();

        // escaped control character is part of the source
        if (token->getType() == srcMLParserTokenTypes::CONTROL_CHAR) {
            srcPartialLine = true;
            srcLastCR = false;
        }

        outputRaw(tag.start);
        pushOpenElement(token->getType());
        startTagOpen = true;

        if (attr_name1 && !tag.fast)
            outputAttribute(attr_name1, attr_value1);

        if (attr_name2 && !tag.fast)
            outputAttribute(attr_name2, attr_value2);

        if (isposition) {

            // save start and end positions for any future previous type
            if (token->getType() == srcMLParserTokenTypes::STYPE && outputEntry) {
                lastTypeStartPosition = outputEntry->start;
                lastTypeEndPosition = outputEntry->end;
            }

            // previous type get start and end positions from previous, well type
            if (token->getType() == srcMLParserTokenTypes::STYPEPREV && outputEntry) {
                outputEntry->start = lastTypeStartPosition;
                outputEntry->end = lastTypeEndPosition;
            }

            // if position attributes for non-empty start elements
            if (!isempty(token) || token->getType() == srcMLParserTokenTypes::STYPEPREV)
                addPosition(token);
        }
    }

    if (!isstart(token) || isempty(token)) {

        // no open element in the unit, so end the text writer element
        if (openCount == 0) {
            flushOutput();
            xmlTextWriterEndElement(xout);
            writerPending = false;
            return;
        }

        if (startTagOpen) {
            outputRaw("/>", 2);
            startTagOpen = false;
        } else {
            outputRaw(tags[openElements[openCount - 1]].end);
        }
        --openCount;
    }
}

const std::vector<srcMLOutput::ElementInfo>& srcMLOutput::elementTable() {

    static const std::vector<ElementInfo> table = [] {
        std::vector<ElementInfo> table;
        for (const auto& [elementType, element] : process) {
            if (!element.name)
                continue;
            if (elementType >= (int) table.size())
                table.resize(elementType + 1);
            table[elementType] = { &element, element.name };
        }
        return table;
    }();

    return table;
}

const srcMLOutput::ElementInfo* srcMLOutput::findElement(int type) {

    const std::vector<ElementInfo>& table = elementTable();

    return type >= 0 && type < (int) table.size() && table[type].element ? &table[type] : nullptr;
}

ANTLR_ALWAYS_INLINE void srcMLOutput::outputToken(const antlr::RefToken& token) {

    const int type = token->getType();
    if (type < 0 || type >= (int) tags.size()) {
        processText(token);
        return;
    }

    if (tags[type].kind == TagText::UNKNOWN)
        classifyType(type);

    if (isWrapped(token->category)) {
        outputWrapped(token);
        return;
    }

    if (isArgument(token->category)) {
        outputArgument(token);
        return;
    }

    if (isArgumentPiece(token->category)) {
        outputArgumentPiece(token);
        return;
    }

    TagText& tag = tags[type];
    const TagText::Kind kind = tag.kind;

    if (kind == TagText::FAST && outputFastTag(token, tag, type))
        return;

    if (kind == TagText::PLAIN) {
        outputPlainText(token);
        return;
    }

    if (kind == TagText::NEWLINE) {
        outputNewline(token);
        return;
    }

    if (kind == TagText::ESCAPED) {
        outputOperator(token);
        return;
    }

    if (kind == TagText::TEXT) {
        processText(token);
        return;
    }

    if (kind == TagText::SKIP)
        return;

    const Element& eparts = *tag.element;

    processToken(token, tag,
                eparts.attr_name,
                eparts.attr_name && eparts.attr_value ? eparts.attr_value : token->getText().data(),
                eparts.attr2_name,
                eparts.attr2_value);
}

ANTLR_ALWAYS_INLINE void srcMLOutput::outputPlainText(const antlr::RefToken& token) {

    const std::string_view text = token->getText();
    if (text.empty())
        return;
    closeStartTag();
    srcPartialLine = true;
    srcLastCR = false;
    outputRaw(text);
}

ANTLR_ALWAYS_INLINE void srcMLOutput::outputNewline(const antlr::RefToken& token) {

    const std::string_view text = token->getText();
    if (text.empty() || text[0] != '\n') {
        processText(text);
        return;
    }
    closeStartTag();
    if (!srcLastCR)
        ++srcNewlines;
    srcPartialLine = text.size() > 1;
    srcLastCR = false;
    outputRaw(text);
}

ANTLR_ALWAYS_INLINE void srcMLOutput::outputOperator(const antlr::RefToken& token) {

    const std::string_view text = token->getText();
    for (const char c : text) {
        if (special_text_chars[static_cast<unsigned char>(c)]) {
            processOperator(text);
            return;
        }
    }
    if (text.empty())
        return;
    closeStartTag();
    srcPartialLine = true;
    srcLastCR = false;
    outputRaw(text);
}

void srcMLOutput::processOperator(std::string_view text) {

    if (text.empty())
        return;

    closeStartTag();
    srcPartialLine = true;
    srcLastCR = false;

    for (const char& c : text) {
        if (c == '<')
            outputRaw("&lt;"sv);
        else if (c == '>')
            outputRaw("&gt;"sv);
        else if (c == '&')
            outputRaw("&amp;"sv);
        else
            outputRaw(&c, 1);
    }
}

ANTLR_ALWAYS_INLINE bool srcMLOutput::outputFastTag(const antlr::RefToken& token, const TagText& tag, int type) {

    if (token->category == STARTTOKEN) {
        if (startTagOpen) {
            outputRaw(tag.closedStart);
        } else {
            closeStartTag();
            outputRaw(tag.start);
        }
        pushOpenElement(type);
        startTagOpen = true;
        return true;
    }

    if (token->category == ENDTOKEN && openCount != 0) {
        if (startTagOpen) {
            outputRaw("/>", 2);
            startTagOpen = false;
        } else {
            outputRaw(tags[openElements[openCount - 1]].end);
        }
        --openCount;
        return true;
    }

    return false;
}

ANTLR_ALWAYS_INLINE antlr::RefToken* srcMLOutput::outputFastRun(antlr::RefToken* token, antlr::RefToken* const last) {

    char* out = outptr;
    char* const end = outend - std::min<ptrdiff_t>(TAG_PADDING, outend - outptr);
    bool open = startTagOpen;
    bool partialLine = srcPartialLine;
    bool lastCR = srcLastCR;
    int newlines = srcNewlines;
    size_t count = openCount;
    int* const elements = openElements.data();
    const size_t capacity = openElements.size();
    const TagText* const table = tags.data();
    const int tableSize = static_cast<int>(tags.size());
    const bool pending = writerPending;

    for (; token != last; ++token) {

        const antlr::Token& current = *token->get();
        const int type = current.getType();
        if (type < 0 || type >= tableSize)
            break;

        const TagText& tag = table[type];
        if (tag.kind == TagText::FAST) {

            if (current.category == STARTTOKEN) {

                if (count == capacity || (!open && pending))
                    break;
                const std::string_view text = open ? tag.closedStart : tag.start;
                if (text.size() > static_cast<size_t>(end - out))
                    break;
                out = copyTag(out, text.data(), text.size());
                elements[count++] = type;
                open = true;

            } else if (current.category == ENDTOKEN && count != 0) {

                const std::string_view text = open ? EMPTY_END : table[elements[count - 1]].end;
                if (text.size() > static_cast<size_t>(end - out))
                    break;
                out = copyTag(out, text.data(), text.size());
                open = false;
                --count;

            } else {
                break;
            }

            token->releaseInline();
            continue;

        } else if (isWrapped(current.category)) {

            // a token that is its own element, with the start tag closed by the start of the text, where text with a
            // character that is escaped is left to the general output
            const TagText& name = table[wrappedElement(current.category)];
            const std::string_view text = current.getText();
            const std::string_view start = open ? name.closedStart : name.start;
            if (name.kind != TagText::FAST || text.empty() || (!open && pending)
                || start.size() + 1 + text.size() + name.end.size() > static_cast<size_t>(end - out))
                break;
            if (current.category != WRAPPEDNAME) {
                bool escaped = false;
                for (const char c : text)
                    escaped |= special_text_chars[static_cast<unsigned char>(c)];
                if (escaped)
                    break;
            }
            out = copyTag(out, start.data(), start.size());
            *out++ = '>';
            out = copyText(out, text.data(), text.size());
            out = copyTag(out, name.end.data(), name.end.size());
            open = false;
            partialLine = true;
            lastCR = false;

        } else if (isArgument(current.category)) {

            // an argument or expression of one token, with the start tags of its elements, each closing the one before
            // it, where an expression has no argument element
            const bool hasArgument = current.category <= ARGUMENTNUMBER;
            const bool isName = current.category == ARGUMENTNAME || current.category == EXPRESSIONNAME;
            const TagText& argument = table[srcMLParserTokenTypes::SARGUMENT];
            const TagText& expression = table[srcMLParserTokenTypes::SEXPRESSION];
            const TagText& inner = table[isName ? srcMLParserTokenTypes::SNAME : srcMLParserTokenTypes::SLITERAL];
            const TagText& outer = hasArgument ? argument : expression;
            const std::string_view text = current.getText();
            const std::string_view start = open ? outer.closedStart : outer.start;
            if (argument.kind != TagText::FAST || expression.kind != TagText::FAST || inner.kind != TagText::FAST
                || text.empty() || (!open && pending)
                || start.size() + expression.closedStart.size() + inner.closedStart.size() + 1 + text.size()
                   + inner.end.size() + expression.end.size() + argument.end.size() > static_cast<size_t>(end - out))
                break;
            out = copyTag(out, start.data(), start.size());
            if (hasArgument)
                out = copyTag(out, expression.closedStart.data(), expression.closedStart.size());
            out = copyTag(out, inner.closedStart.data(), inner.closedStart.size());
            *out++ = '>';
            out = copyText(out, text.data(), text.size());
            out = copyTag(out, inner.end.data(), inner.end.size());
            out = copyTag(out, expression.end.data(), expression.end.size());
            if (hasArgument)
                out = copyTag(out, argument.end.data(), argument.end.size());
            open = false;
            partialLine = true;
            lastCR = false;

        } else if (isArgumentPiece(current.category)) {

            // a token of an argument of a few tokens, with the start tags it opens, each closing the one before it,
            // its text escaped, and the end tags it closes, where text with a newline is left to the general output
            const ArgumentPiece& piece = argumentPieces[current.category - ARGSTRINGOPEN];
            const std::string_view text = current.getText();
            size_t needed = 1 + 5 * text.size();
            bool fast = !text.empty() && !(pending && !open);
            for (int k = 0; k < piece.opens; ++k) {
                fast = fast && table[piece.open[k]].kind == TagText::FAST;
                needed += table[piece.open[k]].closedStart.size();
            }
            for (int k = 0; k < piece.closes; ++k) {
                fast = fast && table[piece.close[k]].kind == TagText::FAST;
                needed += table[piece.close[k]].end.size();
            }
            if (!fast || needed > static_cast<size_t>(end - out))
                break;
            // most text has no character that is escaped, and is copied as a whole
            const bool special = nextSpecial(text.data(), 0, text.size()) != text.size();
            if (special) {
                bool newline = false;
                for (const char c : text)
                    newline |= c == '\n' || c == '\r';
                if (newline)
                    break;
            }
            for (int k = 0; k < piece.opens; ++k) {
                const TagText& tag = table[piece.open[k]];
                const std::string_view start = open ? tag.closedStart : tag.start;
                out = copyTag(out, start.data(), start.size());
                open = true;
            }
            if (open) {
                *out++ = '>';
                open = false;
            }
            if (!special) {
                out = copyText(out, text.data(), text.size());
            } else {
                for (const char c : text) {
                    if (c == '<') {
                        memcpy(out, "&lt;", 4);
                        out += 4;
                    } else if (c == '>') {
                        memcpy(out, "&gt;", 4);
                        out += 4;
                    } else if (c == '&') {
                        memcpy(out, "&amp;", 5);
                        out += 5;
                    } else {
                        *out++ = c;
                    }
                }
            }
            for (int k = 0; k < piece.closes; ++k) {
                const TagText& tag = table[piece.close[k]];
                out = copyTag(out, tag.end.data(), tag.end.size());
            }
            partialLine = true;
            lastCR = false;

        } else if (tag.kind == TagText::PLAIN || tag.kind == TagText::NEWLINE) {

            const std::string_view text = current.getText();
            const bool newline = tag.kind == TagText::NEWLINE;
            if (text.empty()) {
                if (newline)
                    break;
                token->releaseInline();
                continue;
            }
            if ((newline && text[0] != '\n') || (!open && pending) || text.size() + 1 > static_cast<size_t>(end - out))
                break;
            if (open) {
                *out++ = '>';
                open = false;
            }
            if (newline) {
                if (!lastCR)
                    ++newlines;
                partialLine = text.size() > 1;
            } else {
                partialLine = true;
            }
            lastCR = false;
            out = copyText(out, text.data(), text.size());

        } else {
            break;
        }

        token->releaseInline();
    }

    outptr = out;
    startTagOpen = open;
    srcPartialLine = partialLine;
    srcLastCR = lastCR;
    srcNewlines = newlines;
    openCount = count;

    return token;
}

void srcMLOutput::outputWrapped(const antlr::RefToken& token) {

    const int type = wrappedElement(token->category);
    if (tags[type].kind == TagText::UNKNOWN)
        classifyType(type);
    const TagText& element = tags[type];

    if (startTagOpen) {
        outputRaw(element.closedStart);
    } else {
        closeStartTag();
        outputRaw(element.start);
    }
    startTagOpen = true;
    if (token->category == WRAPPEDNAME) {
        outputPlainText(token);
    } else {
        processOperator(token->getText());
    }
    outputRaw(element.end);
}

void srcMLOutput::outputArgument(const antlr::RefToken& token) {

    const bool isName = token->category == ARGUMENTNAME || token->category == EXPRESSIONNAME;
    const int types[] = { srcMLParserTokenTypes::SARGUMENT, srcMLParserTokenTypes::SEXPRESSION,
                          isName ? srcMLParserTokenTypes::SNAME : srcMLParserTokenTypes::SLITERAL };
    const int first = token->category <= ARGUMENTNUMBER ? 0 : 1;
    for (int i = first; i < 3; ++i) {
        const int type = types[i];
        if (tags[type].kind == TagText::UNKNOWN)
            classifyType(type);
        if (startTagOpen) {
            outputRaw(tags[type].closedStart);
        } else {
            closeStartTag();
            outputRaw(tags[type].start);
        }
        startTagOpen = true;
    }
    outputPlainText(token);
    for (int i = 2; i >= first; --i)
        outputRaw(tags[types[i]].end);
}

void srcMLOutput::outputArgumentPiece(const antlr::RefToken& token) {

    const ArgumentPiece& piece = argumentPieces[token->category - ARGSTRINGOPEN];
    for (int k = 0; k < piece.opens; ++k) {
        const int type = piece.open[k];
        if (tags[type].kind == TagText::UNKNOWN)
            classifyType(type);
        if (startTagOpen) {
            outputRaw(tags[type].closedStart);
        } else {
            closeStartTag();
            outputRaw(tags[type].start);
        }
        startTagOpen = true;
    }

    const int textType = token->getType();
    if (textType >= 0 && textType < (int) tags.size() && tags[textType].kind == TagText::UNKNOWN)
        classifyType(textType);
    const TagText::Kind kind = textType >= 0 && textType < (int) tags.size() ? tags[textType].kind : TagText::TEXT;
    if (kind == TagText::ESCAPED)
        processOperator(token->getText());
    else if (kind == TagText::PLAIN)
        outputPlainText(token);
    else
        processText(token);

    for (int k = 0; k < piece.closes; ++k) {
        const int type = piece.close[k];
        if (tags[type].kind == TagText::UNKNOWN)
            classifyType(type);
        closeStartTag();
        outputRaw(tags[type].end);
    }
}

void srcMLOutput::buildTagText(int type, std::string_view prefix, std::string_view name, const Element* attributes) {

    std::string qname;
    if (!prefix.empty()) {
        qname += prefix;
        qname += ':';
    }
    qname += name;

    std::string attrs;
    if (attributes) {
        for (const auto& [attr, value] : { std::pair{ attributes->attr_name, attributes->attr_value },
                                            std::pair{ attributes->attr2_name, attributes->attr2_value } }) {
            if (!attr)
                continue;
            attrs += ' ';
            attrs += attr;
            attrs += "=\"";
            attrs += value;
            attrs += '"';
        }
    }

    const std::string& start = tagStorage.emplace_back("><" + qname + attrs);
    const std::string& end = tagStorage.emplace_back("</" + qname + ">");
    tags[type].closedStart = start;
    tags[type].start = std::string_view(start).substr(1);
    tags[type].end = end;
}

void srcMLOutput::classifyType(int type) {

    TagText& tag = tags[type];

    const ElementInfo* info = findElement(type);
    if (!info) {
        if (type < (int) plain_text_types.size() && plain_text_types[type])
            tags[type].kind = TagText::PLAIN;
        else if (type < (int) escaped_text_types.size() && escaped_text_types[type])
            tags[type].kind = TagText::ESCAPED;
        else if (type == srcMLParserTokenTypes::EOL)
            tags[type].kind = TagText::NEWLINE;
        else
            tags[type].kind = TagText::TEXT;
        return;
    }

    if (type == srcMLParserTokenTypes::SUNIT || info->name.empty()) {
        tags[type].kind = TagText::SKIP;
        return;
    }

    tag.element = info->element;

    auto constant = [](const char* name, const char* value) {
        if (!name)
            return true;
        if (!value)
            return false;
        for (const char* p = value; *p; ++p) {
            if (*p < 0x20 || *p >= 0x7F || *p == '&' || *p == '<' || *p == '>' || *p == '"')
                return false;
        }
        return true;
    };
    tag.fast = constant(info->element->attr_name, info->element->attr_value)
               && constant(info->element->attr2_name, info->element->attr2_value)
               && type != srcMLParserTokenTypes::CONTROL_CHAR;

    struct CachedTag {
        std::string prefix;
        std::string closedStart;
        std::string end;
        bool built = false;
    };
    static thread_local std::vector<CachedTag> cache;
    if (cache.size() <= (size_t) type)
        cache.resize(tags.size());
    CachedTag& cached = cache[type];
    const std::string_view prefix = namespaces[info->element->prefix].getPrefix();
    if (!cached.built || cached.prefix != prefix) {
        buildTagText(type, prefix, info->name, tag.fast ? info->element : nullptr);
        cached.prefix = prefix;

        cached.closedStart = tag.closedStart;
        cached.closedStart.append(TAG_PADDING, '\0');
        cached.end = tag.end;
        cached.end.append(TAG_PADDING, '\0');
        cached.built = true;
    }
    tag.closedStart = std::string_view(cached.closedStart.data(), cached.closedStart.size() - TAG_PADDING);
    tag.start = tag.closedStart.substr(1);
    tag.end = std::string_view(cached.end.data(), cached.end.size() - TAG_PADDING);
    tag.kind = tag.fast && !isoption(options, SRCML_PARSER_OPTION_POSITION) ? TagText::FAST : TagText::ELEMENT;

    if (info->element->prefix != SRC)
        table.others.push_back(type);
}

bool srcMLOutput::isTextType(int type) {

    if (type < 0 || type >= (int) tags.size())
        return true;

    if (tags[type].kind == TagText::UNKNOWN)
        classifyType(type);

    return TagText::isText(tags[type].kind);
}

bool srcMLOutput::positionToken(antlr::RefToken& token) {

    if (token->getType() == antlr::Token::EOF_TYPE) {

        outputQueue();
        return false;
    }

    if (isTextType(token->getType())) {

        currentPosition.append(token->getText(), tabsize);

        tokenQueue.push_back(QueuedToken{ std::move(token) });

    } else if (isstart(token) && !isempty(token)) {

        startElementStack.push_back(tokenQueue.size());

        tokenQueue.push_back(QueuedToken{ std::move(token), Position(currentPosition.line, currentPosition.column + 1) });

    } else if (isstart(token) && isempty(token)) {

        tokenQueue.push_back(QueuedToken{ std::move(token) });

    } else if (isend(token)) {

        tokenQueue[startElementStack.back()].end = Position(currentPosition.line, currentPosition.column);
        startElementStack.pop_back();

        tokenQueue.push_back(QueuedToken{ std::move(token) });

        if (startElementStack.empty())
            outputQueue();
    }

    return true;
}

void srcMLOutput::outputQueue() {

    for (auto& queued : tokenQueue) {
        outputEntry = &queued;
        outputPositionToken(queued.token);
    }
    outputEntry = nullptr;
    tokenQueue.clear();
}

void srcMLOutput::outputPositionToken(const antlr::RefToken& token) {

    const int type = token->getType();
    if (type < 0 || type >= (int) tags.size() || TagText::isText(tags[type].kind)) {
        processText(token);
        return;
    }

    if (tags[type].kind == TagText::ELEMENT && token->category == STARTTOKEN && type != srcMLParserTokenTypes::STYPE
        && type != srcMLParserTokenTypes::STYPEPREV) {

        const TagText& tag = tags[type];
        if (tag.fast) {
            closeStartTag();
            outputRaw(tag.start);
            pushOpenElement(type);
            startTagOpen = true;
            addPosition(token);
            return;
        }
    }

    outputToken(token);
}

srcMLOutput::TagTable& srcMLOutput::tagTable() {

    static thread_local TagTable table;
    return table;
}
