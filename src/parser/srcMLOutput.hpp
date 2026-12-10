// SPDX-License-Identifier: GPL-3.0-only
/**
 * @file srcMLOutput.hpp
 *
 * @copyright Copyright (C) 2003-2024 srcML, LLC. (www.srcML.org)
 *
 * This file is part of the srcML Toolkit.
 *
 * XML output
 */

#ifndef SRCMLOUTPUT_HPP
#define SRCMLOUTPUT_HPP

#include <ANTLRRuntime.hpp>
#include <TokenStream.hpp>
#include <srcMLException.hpp>
#include <string>
#include <string_view>
#include <unordered_map>
#include <srcml_options.hpp>
#include <libxml/xmlwriter.h>
#include <srcmlns.hpp>
#include <Position.hpp>
#include <optional>
#include <memory>
#include <cstring>
#include <stack>
#include <queue>

/**
 * anonymous enum for prefix positions
 */
enum PREFIXES { SRC,
       CPP,
       ERR,
       POS,
       OMP,
       TS,
       JSX,
       OPENPULSE
};

class srcMLOutput;

struct Element {
    char const * const name;
    const PREFIXES prefix;
    char const * const attr_name;
    char const * const attr_value;
    char const * const attr2_name;
    char const * const attr2_value;
};

/**
 * Class for output of srcML. Consumes produced tokens.
 * progressively running the srcML parser and consuming tokens i.e. like a pull parser.
 */
class alignas(128) srcMLOutput {
public:

    // constructor
    srcMLOutput(TokenStream* stream,
                xmlOutputBuffer * output_buffer,
                const char* language,
                const char* encoding,
                OPTION_TYPE& option,
                const Attributes& attributes,
                const std::optional<std::pair<std::string, std::string>>& processing_instruction,
                size_t tabsize);

    // initialize the namespaces
    void initNamespaces(const Namespaces& namespaces);

    // current writer
    inline xmlTextWriter * getWriter() {
        return xout;
    }

    inline xmlOutputBuffer * getOutputBuffer() {
        return output_buffer;
    }

    inline void setDirectBuffer(xmlBuffer* buffer) {
        directBuffer = buffer;
    }

    // same srcml file can be generated from multiple input token streams
    void setTokenStream(TokenStream& stream);

    // output the XML declaration
    void outputXMLDecl();

    // output a processing instruction
    void outputProcessingInstruction();

    // output the namespaces
    void outputNamespaces();

    // output the unit separator
    void outputUnitSeparator();

    // output the macro list
    void outputMacroList();

    // set the macro list
    void setMacroList(std::vector<std::string>& macros);

    // current namespaces
    const Namespaces& getNamespaces() const { return namespaces; }

    // start a unit element only, without attributes and namespaces
    void startUnitElement();

    // start a unit element with the passed metadata
    void startUnit(const char* unit_language, const char* revision,
                   const char* unit_url, const char* unit_filename,
                   const char* unit_version, const char* unit_timestamp,
                   const char* unit_hash,
                   const char* encoding,
                   const Attributes& attributes,
                   bool output_macrolist);

    // consume the entire tokenstream with output of srcml
    void consume(const char* language, const char* unit_revision, const char* unit_url, const char* unit_filename,
                 const char* unit_version, const char* unit_timestamp, const char* unit_hash, const char* encoding);

    // close the output
    void close();

    // if consume() output any source
    bool consumed() const { return isConsumed; }

    // the output could not be written, e.g., past the size limit of the output buffer
    bool failed() const { return outputFailed; }

    // lines of code of the source output by consume(), with XML end-of-line normalization
    int getLOC() const { return srcNewlines + (srcPartialLine ? 1 : 0); }

    // destructor
    ~srcMLOutput();

public:
    // output xml writer
    xmlTextWriter* xout = nullptr;

    // output buffer
    xmlOutputBuffer* output_buffer = nullptr;

private:

    // output a token
    void processText(const antlr::RefToken& token);

    // output a string
    void processText(std::string_view);

    // output a c-string
    void processText(const char* s, int size);

    // adds the position attributes to a token
    void addPosition(const antlr::RefToken& token);

    // output the text of an operator, out of the way of the output of the other tokens
    ANTLR_NOINLINE void processOperator(std::string_view text);

    // text with nothing escaped and no newline, output directly
    void outputPlainText(const antlr::RefToken& token);

    // a newline and any indentation, output directly
    void outputNewline(const antlr::RefToken& token);

    // an operator, output directly when no character is escaped
    void outputOperator(const antlr::RefToken& token);

    // close any start tag not yet closed with '>'
    ANTLR_ALWAYS_INLINE void closeStartTag() {
        if (startTagOpen) {
            outputRaw(">", 1);
            startTagOpen = false;
        } else if (writerPending) {
            closeWriterStartTag();
        }
    }

    // close a start tag of the text writer, e.g., the unit
    ANTLR_NOINLINE void closeWriterStartTag();

    // output raw characters that do not fit in the buffer, and whether they were output directly
    bool outputRawFull(const char* s, size_t size);

    // copy characters to the output buffer, which has room for them, and the position after them
    ANTLR_ALWAYS_INLINE static char* copyRaw(char* out, const char* s, size_t size) {

        if (size >= 8 && size <= 16) {
            memcpy(out, s, 8);
            memcpy(out + size - 8, s + size - 8, 8);
        } else if (size >= 4 && size < 8) {
            memcpy(out, s, 4);
            memcpy(out + size - 4, s + size - 4, 4);
        } else if (size >= 2 && size < 4) {
            memcpy(out, s, 2);
            memcpy(out + size - 2, s + size - 2, 2);
        } else if (size == 1) {
            *out = *s;
        } else if (size > 32) {
            memcpy(out, s, size);
        } else if (size > 16) {
            memcpy(out, s, 16);
            memcpy(out + size - 16, s + size - 16, 16);
        }

        return out + size;
    }

    // bytes after the text of each tag, so a tag is copied in fixed-size pieces, and the room kept for them at the end
    // of the output buffer
    static constexpr size_t TAG_PADDING = 32;

    // the end of an empty element, padded as the text of a tag
    static constexpr std::string_view EMPTY_END{ "/>\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 2 };

    // copy the text of a tag to the output buffer, which has room for them, and the position after the text
    ANTLR_ALWAYS_INLINE static char* copyTag(char* out, const char* s, size_t size) {

        memcpy(out, s, 16);
        if (size > 16) {
            memcpy(out + 16, s + 16, 16);
            if (size > 32)
                memcpy(out + 32, s + 32, size - 32);
        }

        return out + size;
    }

    // copy the text of a token to the output buffer, which has room for it and the padding of a tag, and the position
    // after the text, in a fixed size, since the size changes from token to token
    ANTLR_ALWAYS_INLINE static char* copyText(char* out, const char* s, size_t size) {

        static_assert(antlr::TokenString::READABLE == TAG_PADDING, "token text is copied in the padding of a tag");
        memcpy(out, s, TAG_PADDING);
        if (size > TAG_PADDING)
            memcpy(out + TAG_PADDING, s + TAG_PADDING, size - TAG_PADDING);

        return out + size;
    }

    // output raw characters, buffered, inline since most pieces are a few characters
    ANTLR_ALWAYS_INLINE void outputRaw(const char* s, size_t size) {
        if (size > static_cast<size_t>(outend - outptr) && outputRawFull(s, size))
            return;

        outptr = copyRaw(outptr, s, size);
    }

    // output a raw c-string, buffered
    ANTLR_ALWAYS_INLINE void outputRaw(const char* s) { outputRaw(s, strlen(s)); }

    // output a raw string, buffered
    ANTLR_ALWAYS_INLINE void outputRaw(std::string_view s) { outputRaw(s.data(), s.size()); }

    // write the buffered output to the output buffer
    void flushOutput();
    void writeOutput(const char* s, size_t size);

    // output an attribute directly to the output buffer
    void outputAttribute(const char* name, const char* value);

    // token stream input
    TokenStream* input = nullptr;

    // output options
    OPTION_TYPE& options;

    // number of units output or depth into archive
    int depth = 0;

    // queue tokens for position calculation
    struct QueuedToken {
        antlr::RefToken token;
        Position start{ 0, 0 };
        Position end{ 0, 0 };
    };
    std::vector<QueuedToken> tokenQueue;

    // the queued token being output, for its positions
    QueuedToken* outputEntry = nullptr;

    // position of the text queued so far
    Position currentPosition;

    // elements in the unit written directly to the output buffer, by token type, with the number open
    std::vector<int> openElements;
    size_t openCount = 0;

    ANTLR_ALWAYS_INLINE void pushOpenElement(int type) {
        if (openCount == openElements.size())
            growOpenElements();
        openElements[openCount++] = type;
    }
    ANTLR_NOINLINE void growOpenElements() { openElements.resize(openCount * 2 + 32); }

    // the start of the start tag, e.g., "<src:name", and the end tag, e.g., "</src:name>", of an element
    struct TagText {
        std::string_view start;
        std::string_view end;

        // the start of the start tag after the '>' of a start tag not yet closed, e.g., "><src:name"
        std::string_view closedStart;

        // what the token type is: unknown, text, not output, or an element, where text without a newline or an escaped
        // character, a newline with its indentation, an operator, and an element whose start and end tags are output
        // directly without positions, are output directly
        enum Kind : unsigned char { UNKNOWN, TEXT, SKIP, ELEMENT, PLAIN, NEWLINE, FAST, ESCAPED };
        static bool isText(Kind kind) { return kind == TEXT || kind == PLAIN || kind == NEWLINE || kind == ESCAPED; }
        Kind kind = UNKNOWN;

        // an element without attributes, whose start and end tags are output directly
        bool fast = false;

        // the output element of an element
        const Element* element = nullptr;
    };

    // the tag text of each element by token type, built when first output with the prefix in use
    struct TagTable {
        std::vector<TagText> tags;
        std::string key;
        std::vector<int> others;
    };
    static TagTable& tagTable();
    TagTable& table = tagTable();
    std::vector<TagText>& tags = table.tags;

    // the start or end tag of an element without attributes, and without positions, output directly
    bool outputFastTag(const antlr::RefToken& token, const TagText& tag, int type);

    // a run of tokens that are tags of elements without attributes, plain text, or newlines, output directly
    antlr::RefToken* outputFastRun(antlr::RefToken* token, antlr::RefToken* last);

    // a token that is its own element, output directly
    ANTLR_NOINLINE void outputWrapped(const antlr::RefToken& token);

    // an argument of one token, with its elements
    ANTLR_NOINLINE void outputArgument(const antlr::RefToken& token);

    // a token of an argument of a few tokens, with the elements it opens and closes
    ANTLR_NOINLINE void outputArgumentPiece(const antlr::RefToken& token);

    // build the tag text of the element of the token type
    void buildTagText(int type, std::string_view prefix, std::string_view name, const Element* attributes);

    // find what the token type is, and for an element, build its tag text
    void classifyType(int type);
    bool isTextType(int type);
    bool positionToken(antlr::RefToken& token);
    void outputPositionToken(const antlr::RefToken& token);
    void outputQueue();

    // token handler
    void processToken(const antlr::RefToken& token, const TagText& tag,
                      const char* attr_name1, const char* attr_value1,
                      const char* attr_name2, const char* attr_value2);

    // output a token
    void outputToken(const antlr::RefToken& token);

    // map token to output element
    static const std::unordered_map<int, Element> process;

    // output element for a token type with the length of its name
    struct ElementInfo {
        const Element* element = nullptr;
        std::string_view name;
    };

    // output elements indexed by token type
    static const std::vector<ElementInfo>& elementTable();

    // output element for token type, or null if text
    static const ElementInfo* findElement(int type);

    // start tag of the innermost open element is not yet closed with '>'
    bool startTagOpen = false;

    // where the output not yet written is, where it ends, and the end of its room
    char* outbase = nullptr;
    char* outptr = nullptr;
    char* outend = nullptr;

    // size of the blocks of output written to the output buffer
    static constexpr size_t OUTPUT_BLOCK_SIZE = 64 * 1024;

    // the output could not be written, so the rest of the output is discarded
    bool outputFailed = false;
    ANTLR_NOINLINE bool failOutput();

    // text writer may have a start tag (e.g., unit) not yet closed with '>'
    bool writerPending = false;

    // consume() was called
    bool isConsumed = false;

    // newlines in the source output by consume()
    int srcNewlines = 0;

    // source output by consume() has characters after the last newline
    bool srcPartialLine = false;

    // last source character output by consume() was a carriage return
    bool srcLastCR = false;

    // record position for <type prev=""/>
    Position lastTypeEndPosition;
    Position lastTypeStartPosition;

    // the number of the first namespaces that are the archive namespaces, and whether they were copied
    size_t archiveNamespacesCount = 0;
    bool archiveNamespacesKept = false;

    // the members that are not used for each token, after the members of the output loop
    const char* unit_language = nullptr;
    const char* unit_revision = nullptr;
    const char* unit_url = nullptr;
    const char* unit_filename = nullptr;
    const char* unit_version = nullptr;
    const char* unit_timestamp = nullptr;
    const char* unit_hash = nullptr;
    const char* unit_encoding = nullptr;
    const char* xml_encoding = nullptr;
    Namespaces namespaces;
    Namespaces archiveNamespaces;
    std::string startAttribute;
    std::string endAttribute;
    Attributes attributes;
    std::optional<std::pair<std::string, std::string> > processing_instruction;
    size_t tabsize = 0;
    std::vector<std::string> user_macro_list;
    bool startedOutput = false;
    std::vector<std::size_t> startElementStack;
    std::deque<std::string> tagStorage;
    std::unique_ptr<char[]> outbuf;
    xmlBuffer* directBuffer = nullptr;

    bool inArchiveNamespaces(std::string_view uri) const {
        const Namespaces& archive = archiveNamespacesKept ? archiveNamespaces : namespaces;
        const size_t count = archiveNamespacesKept ? archiveNamespaces.size() : std::min(archiveNamespacesCount, namespaces.size());
        for (size_t i = 0; i < count; ++i) {
            if (archive[i].uri == uri)
                return true;
        }
        return false;
    }
};

#endif
