// SPDX-License-Identifier: GPL-3.0-only
/**
 * @file UTF8CharBuffer.cpp
 *
 * @copyright Copyright (C) 2008-2024 srcML, LLC. (www.srcML.org)
 *
 * This file is part of the srcML Toolkit.
 */

#include <UTF8CharBuffer.hpp>

#include <algorithm>
#include <cstring>
#include <cstdint>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#include <sha1utilities.hpp>
#include <iostream>
#include <fcntl.h>
#include <iterator>
#include <map>
#include <string>
#include <stdio.h>
#include <limits.h>

#ifdef _MSC_VER
    #include <io.h>
#else
    #include <sys/types.h>
    #include <sys/uio.h>
    #include <unistd.h>
#endif

using namespace ::std::literals::string_view_literals;

namespace {

    // the number of newlines in the characters, 16 at a time with NEON, for the lines of code
    std::size_t countNewlines(const unsigned char* first, const unsigned char* last) {

        std::size_t count = 0;
#if defined(__ARM_NEON)
        const uint8x16_t newline = vdupq_n_u8('\n');
        while (last - first >= 16) {

            // each lane counts up to 255 newlines before it is added to the count
            uint8x16_t lanes = vdupq_n_u8(0);
            for (int i = 0; i < 255 && last - first >= 16; ++i, first += 16)
                lanes = vsubq_u8(lanes, vceqq_u8(vld1q_u8(first), newline));
            count += vaddlvq_u8(lanes);
        }
#endif
        return count + static_cast<std::size_t>(std::count(first, last, '\n'));
    }

    // indicates if the two given encodings are basically the same,
    // with a trivial encoding process
    bool compatibleEncodings(const char* encoding1, const char* encoding2) {

#if _LIBICONV_VERSION >= 0x0108
        // setup encoder between the two encodings
        iconv_t ce = iconv_open(encoding1, encoding2);
        if (ce == (iconv_t) -1)
            return false;

        // see if encoding is trivial
        int trivial = false;
        iconvctl(ce, ICONV_TRIVIALP, &trivial);
        iconv_close(ce);

        return trivial != 0;
#else
        // no iconvctl(), e.g., glibc, so compare the normalized encoding names instead
        return std::string_view(encoding1) == std::string_view(encoding2);
#endif
    }

    // the encodings indicated by a BOM (Byte Order Mark), matched on the first four bytes
    // of the data with any missing ones as NUL
    // the UTF-32 ones are before the UTF-16 ones, as the UTF-32LE BOM starts with the UTF-16LE one
    struct BOM {
        uint32_t mask;
        uint32_t value;
        size_t size;
        std::string_view encoding;
        // the encoding without the byte order, which the BOM also indicates
        std::string_view generic;
    };
    const BOM boms[] = {
        { 0x00FFFFFF, 0x00BFBBEF, 3, "UTF-8"sv,    "UTF-8"sv  },
        { 0xFFFFFFFF, 0x0000FEFF, 4, "UTF-32LE"sv, "UTF-32"sv },
        { 0xFFFFFFFF, 0xFFFE0000, 4, "UTF-32BE"sv, "UTF-32"sv },
        { 0x0000FFFF, 0x0000FEFF, 2, "UTF-16LE"sv, "UTF-16"sv },
        { 0x0000FFFF, 0x0000FFFE, 2, "UTF-16BE"sv, "UTF-16"sv },
    };

    // the UTF-16 or UTF-32 encoding of data that has no BOM, or empty if it is neither
    // ASCII characters, which is nearly all of any source code, are stored with NUL bytes
    // for their high-order bytes, so which positions those NUL bytes fall in gives
    // both the width of a character and the byte order
    std::string_view wideEncoding(std::string_view buffer) {

        // there has to be at least a full group of four bytes for the positions
        // of the NUL bytes within it to mean anything
        if (buffer.size() < 4)
            return ""sv;

        // without any NUL bytes, as in nearly all source code, the data is neither
        if (!memchr(buffer.data(), '\0', buffer.size()))
            return ""sv;

        // NUL bytes counted by their position within a group of four
        size_t nul[4] = { 0, 0, 0, 0 };
        for (size_t i = 0; i < buffer.size(); ++i)
            if (buffer[i] == '\0')
                ++nul[i % 4];

        // each position occurs once in every group, so this is how many bytes are
        // in each of the four counts above
        const size_t groups = buffer.size() / 4;

        // nearly all of the high-order byte positions are NUL, and nearly none of the
        // low-order ones, rather than all and none, as a character outside the BMP is
        // a surrogate pair whose low-order byte is NUL, and one such as U+4E00 has a
        // NUL low-order byte of its own, neither being common enough in source code
        // to change which encoding the data looks like
        const size_t few = groups / 4;
        const size_t most = groups - few;

        // three NUL bytes per character, with the data byte first or last
        if (nul[0] <= few && nul[1] >= most && nul[2] >= most && nul[3] >= most)
            return "UTF-32LE"sv;
        if (nul[3] <= few && nul[0] >= most && nul[1] >= most && nul[2] >= most)
            return "UTF-32BE"sv;

        // one NUL byte per character, in either the odd or the even positions
        if (nul[0] <= few && nul[2] <= few && nul[1] >= most && nul[3] >= most)
            return "UTF-16LE"sv;
        if (nul[1] <= few && nul[3] <= few && nul[0] >= most && nul[2] >= most)
            return "UTF-16BE"sv;

        return ""sv;
    }

    // indicates whether the buffer is valid UTF-8, which includes plain ASCII
    // note that the fallback encoding cannot be detected this way, as every byte
    // sequence is valid ISO-8859-1, so it is only ever a fallback for what is not UTF-8
    // continued indicates that the data may start inside a multibyte sequence whose
    // lead byte was in the data read before it
    // question, when given, is the offset just past the last "?" of valid data, at most 8 past it, or 0 for none
    // cr, when given, is whether the data has a carriage return, so filling the queue can skip searching for one
    bool validUTF8(std::string_view buffer, bool continued = false, size_t* question = nullptr, bool* nul = nullptr,
                   bool* cr = nullptr) {

        const unsigned char* pc = reinterpret_cast<const unsigned char*>(buffer.data());
        const unsigned char* last = pc + buffer.size();
        const unsigned char* lastQuestion = pc;

        // whether a NUL byte was seen, which only an ASCII byte can be
        bool sawNul = false;

        // whether a carriage return was seen, which only an ASCII byte can be
        bool sawCR = false;

        // at most three continuation bytes can belong to a sequence that started earlier
        if (continued)
            for (int i = 0; i < 3 && pc < last && (*pc & 0xC0) == 0x80; ++i)
                ++pc;

        while (pc < last) {

#if defined(__ARM_NEON)
            // ASCII, 16 bytes at a time with NEON, where the position just past the last "?" is exact
            const uint8x16_t qmark = vdupq_n_u8('?');
            uint8x16_t smallest = vdupq_n_u8(0xFF);
            const uint8x16_t carriage = vdupq_n_u8('\r');
            uint8x16_t returns = vdupq_n_u8(0);
            while (last - pc >= 16) {
                const uint8x16_t c = vld1q_u8(pc);
                if (vmaxvq_u8(c) >= 0x80)
                    break;
                smallest = vminq_u8(smallest, c);
                returns = vorrq_u8(returns, vceqq_u8(c, carriage));

                // 4 bits for each character that is a "?"
                const std::uint64_t found = vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(vceqq_u8(c, qmark)), 4)), 0);
                if (found)
                    lastQuestion = pc + (63 - __builtin_clzll(found)) / 4 + 1;

                pc += 16;
            }
            sawNul |= vminvq_u8(smallest) == 0;
            sawCR |= vmaxvq_u8(returns) != 0;
#endif

            // ASCII, eight bytes at a time, as nearly all source code is ASCII
            while (last - pc >= 8) {
                std::uint64_t word;
                memcpy(&word, pc, sizeof(word));
                if (word & 0x8080808080808080ULL)
                    break;
                sawNul |= ((word - 0x0101010101010101ULL) & ~word & 0x8080808080808080ULL) != 0;
                const std::uint64_t returns = word ^ 0x0D0D0D0D0D0D0D0DULL;
                sawCR |= ((returns - 0x0101010101010101ULL) & ~returns & 0x8080808080808080ULL) != 0;

                // a "?" in the word, as a byte of the word that is 0 after an exclusive or with "?"
                const std::uint64_t other = word ^ 0x3F3F3F3F3F3F3F3FULL;
                if ((other - 0x0101010101010101ULL) & ~other & 0x8080808080808080ULL)
                    lastQuestion = pc + 8;

                pc += 8;
            }
            if (pc == last)
                break;

            // ASCII, i.e., a single-byte sequence
            if (*pc < 0x80) {
                if (*pc == '?')
                    lastQuestion = pc + 1;
                sawNul |= *pc == '\0';
                sawCR |= *pc == '\r';
                ++pc;
                continue;
            }

            // number of continuation bytes required by this lead byte
            // 0xC0 and 0xC1 are overlong, 0xF5 and above are past U+10FFFF,
            // and 0x80 - 0xBF is a continuation byte without a lead byte
            int following = 0;
            if (*pc >= 0xC2 && *pc <= 0xDF)
                following = 1;
            else if ((*pc & 0xF0) == 0xE0)
                following = 2;
            else if (*pc >= 0xF0 && *pc <= 0xF4)
                following = 3;
            else
                return false;

            // a sequence cut off by the end of the buffer is not an error,
            // as the rest of it is in the data read next
            if (last - pc <= following) {
                if (question)
                    *question = static_cast<size_t>(lastQuestion - reinterpret_cast<const unsigned char*>(buffer.data()));
                if (nul)
                    *nul = sawNul;
                if (cr)
                    *cr = sawCR;
                return true;
            }

            for (int i = 1; i <= following; ++i)
                if ((pc[i] & 0xC0) != 0x80)
                    return false;

            // overlong encodings, UTF-16 surrogates, and values past U+10FFFF
            // that the lead byte alone does not rule out
            if (following == 2 && ((pc[0] == 0xE0 && pc[1] < 0xA0) || (pc[0] == 0xED && pc[1] >= 0xA0)))
                return false;
            if (following == 3 && ((pc[0] == 0xF0 && pc[1] < 0x90) || (pc[0] == 0xF4 && pc[1] >= 0x90)))
                return false;

            pc += following + 1;
        }

        if (question)
            *question = static_cast<size_t>(lastQuestion - reinterpret_cast<const unsigned char*>(buffer.data()));
        if (nul)
            *nul = sawNul;
        if (cr)
            *cr = sawCR;
        return true;
    }

    // some common aliases that need mappings for libiconv
    std::map<std::string_view, std::string_view> encodingAliases = {
        { "UTF8", "UTF-8"},
        { "CSUTF8", "UTF-8"},
        { "UTF16", "UTF-16"},
        { "CSUTF16", "UTF-16"},
        { "UTF16LE", "UTF-16LE"},
        { "CSUTF16LE", "UTF-16LE"},
        { "UTF16BE", "UTF-16BE"},
        { "CSUTF16BE", "UTF-16BE"},
        { "UTF32", "UTF-32"},
        { "CSUTF32", "UTF-32"},
        { "UTF32LE", "UTF-32LE"},
        { "CSUTF32LE", "UTF-32LE"},
        { "UTF32BE", "UTF-32BE"},
        { "CSUTF32BE", "UTF-32BE"},
        { "UCS2", "UCS-2"},
        { "UCS4", "UCS-4"},
    };

    std::string normalizeEncodingName(const char* name) {

        std::string str = name;
        std::transform(str.begin(), str.end(), str.begin(), [](char c){ return static_cast<char>(std::toupper(c)); });

        auto search = encodingAliases.find(str);
        if (search == encodingAliases.end())
            return str;

        return std::string(search->second);
    }
}

/**
 * UTF8CharBuffer
 * @param ifilename input filename (complete path)
 * @param encoding input encoding
 * @param hash optional location to output hash of input (default = 0)
 *
 * Constructor.  Setup input from filename and hashing if needed.
 */
UTF8CharBuffer::UTF8CharBuffer(const char* encoding, bool hashneeded, std::optional<std::string>& hash, size_t cooked_size)
    : antlr::CharBuffer(std::cin), hashneeded(hashneeded), hash(hash), cooked_size(cooked_size) {

    // may be null
    this->encoding = encoding ? normalizeEncodingName(encoding) : "";

    ctx.reset(new sha1::SHA1());
}

/**
 * UTF8CharBuffer
 * @param ifilename input filename (complete path)
 * @param encoding input encoding
 * @param hash optional location to output hash of input (default = 0)
 *
 * Constructor.  Setup input from filename and hashing if needed.
 */
UTF8CharBuffer::UTF8CharBuffer(const char* ifilename, const char* encoding, bool hashneeded, std::optional<std::string>& hash)
    : UTF8CharBuffer(encoding, hashneeded, hash, SRCBUFSIZE * 4) {

    if (!ifilename)
        throw UTF8FileError();

    // open the file
    intptr_t fd = open(ifilename, O_RDONLY);
    if (fd == -1) {
        throw UTF8FileError();
    }

    // setup callbacks, wrappers around read() and close()
    sio.context = reinterpret_cast<void*>(fd);
    sio.read_callback = [](void* context, void* buf, size_t insize) -> ssize_t {
        if (insize > UINT_MAX)
            return -1;
        return read(static_cast<int>(reinterpret_cast<intptr_t>(context)), buf, static_cast<unsigned int>(insize));
    };
    sio.close_callback = [](void* context) -> int {
        int fd = static_cast<int>(reinterpret_cast<intptr_t>(context));
        return close(fd);
    };
}

/**
 * UTF8CharBuffer
 * @param c_buffer byte input buffer
 * @param buffer_size size of input buffer (or length of input to use)
 * @param encoding input encoding
 * @param hash optional location to output hash of input (default = 0)
 *
 * Constructor.  Setup input from memory and hashing if needed.
 */
UTF8CharBuffer::UTF8CharBuffer(const char* c_buffer, size_t buffer_size, const char* encoding, bool hashneeded, std::optional<std::string>& hash)
    : UTF8CharBuffer(encoding, hashneeded, hash, buffer_size * 4) {

    if (!c_buffer)
        throw UTF8FileError();

    // setup callbacks, null since we have the input buffer already
    sio.context = 0;
    sio.read_callback = 0;
    sio.close_callback = 0;

    // the data of the user parameter is read in place, as it is parsed before the call that created this returns
    memory = c_buffer;
    memorysize = buffer_size;
    insize = buffer_size;

    // since we already have all the data, need to hash and perform encoding
    insize = readChars();
}

/**
 * UTF8CharBuffer
 * @param file input FILE open for reading
 * @param encoding input encoding
 * @param hash optional location to output hash of input (default = 0)
 *
 * Constructor.  Setup input from FILE * and hashing if needed.
 */
UTF8CharBuffer::UTF8CharBuffer(FILE* file, const char* encoding, bool hashneeded, std::optional<std::string>& hash)
    : UTF8CharBuffer(encoding, hashneeded, hash, SRCBUFSIZE * 4) {

    if (!file)
        throw UTF8FileError();

    // setup callbacks, mainly wrappers around fread() for FILE* converted to file descriptor
    sio.context = (void*) file;
    sio.read_callback = [](void* context, void* buf, size_t insize) -> ssize_t {

        size_t result = fread(buf, 1, insize, (FILE*) context);
        if (result == 0 && feof((FILE*) context) != 1)
            return -1;
        else
            return (ssize_t) result;
    };
    sio.close_callback = [](void*) -> int { return 0; };
}

/**
 * UTF8CharBuffer
 * @param fd a file descriptor open for reading
 * @param encoding input encoding
 * @param hash optional location to output hash of input (default = 0)
 *
 * Constructor.  Setup input from file descriptor and hashing if needed.
 */
UTF8CharBuffer::UTF8CharBuffer(int fd, const char* encoding, bool hashneeded, std::optional<std::string>& hash)
    : UTF8CharBuffer(encoding, hashneeded, hash, SRCBUFSIZE * 4) {

    if (fd < 0)
        throw UTF8FileError();

    // setup callbacks, wrappers around read()
    sio.context = reinterpret_cast<void*>(static_cast<intptr_t>(fd));
    sio.read_callback = [](void* context, void* buf, size_t readsize) -> ssize_t {
        if (readsize > UINT_MAX)
            return -1;
        return read(static_cast<int>(reinterpret_cast<intptr_t>(context)), buf, static_cast<unsigned int>(readsize));
    };
    sio.close_callback = [](void* /* context */) -> int {
        return 0;
    };
}

/**
 * UTF8CharBuffer
 * @param ifilename input filename (complete path)
 * @param encoding input encoding
 * @param hash optional location to output hash of input (default = 0)
 *
 * Constructor.  Setup input from filename and hashing if needed.
 */
UTF8CharBuffer::UTF8CharBuffer(void* context, srcml_read_callback read_callback, srcml_close_callback close_callback,
     const char* encoding, bool hashneeded, std::optional<std::string>& hash)
    : UTF8CharBuffer(encoding, hashneeded, hash, SRCBUFSIZE * 4) {

    // requires only a read callback, not a close callback or a context
    if (read_callback == 0)
        throw UTF8FileError();

    sio.context = context;
    sio.read_callback = read_callback;
    sio.close_callback = close_callback;
}

/**
 * setEncoding
 * @param name the encoding to convert from
 *
 * Setup the converter from the given encoding to UTF-8, replacing any current one.
 *
 * @returns whether the conversion is supported
 */
bool UTF8CharBuffer::setEncoding(std::string_view name) {

    // a copy, as the name may be a view of the current encoding
    std::string next(name);

    // UTF-8 is used directly, so it needs no converter, whose opening and closing for each file serializes the
    // threads on a lock of iconv
    if (next == "UTF-8"sv) {
        if (ic)
            iconv_close(ic);
        ic = nullptr;
        encoding = std::move(next);
        trivial = true;
        return true;
    }

    // keep any current converter until the new one is known to work
    iconv_t nic = iconv_open("UTF-8", next.data());
    if (nic == (iconv_t) -1) {
        fprintf(stderr, "srcml: Conversion from encoding '%s' not supported\n\n", next.data());
        return false;
    }

    if (ic)
        iconv_close(ic);
    ic = nic;
    encoding = std::move(next);

    // see if this encoding to UTF-8 is trivial, if so we can use raw characters directly
#if _LIBICONV_VERSION >= 0x0108
    int result = false;
    iconvctl(ic, ICONV_TRIVIALP, &result);
    trivial = result != 0;
#else
    // no iconvctl(), e.g., glibc, so compare the normalized encoding name instead
    trivial = encoding == "UTF-8"sv;
#endif

    return true;
}

/**
 * setFallbackEncoding
 *
 * Switch a detected encoding to the one to use for data that turned out not to be UTF-8.
 *
 * @returns whether the conversion is supported
 */
bool UTF8CharBuffer::setFallbackEncoding() {

    if (!setEncoding("ISO-8859-1"sv))
        return false;

    // every byte sequence is valid ISO-8859-1, so there is nothing left to correct
    detected = false;

    return true;
}

/**
 * readChars
 *
 * Read and process the next sequence of data.
 */
size_t UTF8CharBuffer::readChars() {

    // read more data into raw (may already be data in there)
    if (insize == 0 || pos >= insize) {

        // create room for the raw characters
        raw.resize(SRCBUFSIZE);

        // use the provided callback
        // the entire input buffer may not be available because of incomplete multi-byte sequences
        // from a previous read
        auto readsize = sio.read_callback ? (int) sio.read_callback(sio.context, raw.data() + inbytesleft, raw.size() - inbytesleft) : 0;
        if (readsize == -1) {
            fprintf(stderr, "Error reading: %s", strerror(errno));
            return 0;
        }

        // EOF
        if (readsize == 0) {
            return 0;
        }

        // new size is the number of bytes read in, plus any incomplete multibyte sequences from previous
        raw.resize(readsize + inbytesleft);
    }

    // hash only the read data, not the inbytesleft (from previous call)
    if (hashneeded) {
        ctx->processBytes(rawData() + inbytesleft, rawSize() - inbytesleft);
    }

    // assume nothing to skip over
    pos = 0;

    // setup encoding on first read of data
    if (firstRead) {

        // treat unsigned int field as just 4 bytes regardless of endianness
        // with 0 for any missing data
        union { unsigned char d[4]; uint32_t i; } data = { { 0, 0, 0, 0 } };
        for (size_t i = 0; i < 4 && i < rawSize(); ++i)
            data.d[i] = static_cast<unsigned char>(rawData()[i]);

        // check for a BOM
        for (const auto& bom : boms) {
            if (rawSize() < bom.size || (data.i & bom.mask) != bom.value)
                continue;

            // the BOM is not part of the source, so it is skipped
            pos += bom.size;

            // no encoding specified (by user), or the one of the BOM without its byte order,
            // then the encoding of the BOM, otherwise check if it is compatible with it
            if (encoding.empty() || compatibleEncodings(encoding.data(), bom.generic.data())) {
                encoding = bom.encoding;
            } else if (!compatibleEncodings(encoding.data(), bom.encoding.data())) {
                fprintf(stderr, "Warning: the encoding %s was specified, but the source code has a %s BOM\n", encoding.data(), bom.generic.data());
            }
            break;
        }

        // no encoding specified and no BOM, so detect it from the data itself
        // this is a detection over the first read only, so it may be corrected below
        if (encoding.empty()) {

            // only UTF-8 can be identified from the data, other than UTF-16 and UTF-32, so it is a guess that later
            // data may correct, while the ISO-8859-1 fallback is never corrected, as it accepts any byte sequence at
            // all, where the check also finds any NUL byte, without which the data is neither UTF-16 nor UTF-32
            const size_t lastQuestionEnd = questionEnd;
            bool nul = true;
            bool cr = true;
            detected = validUTF8(std::string_view(rawData(), rawSize()), false, memory ? &questionEnd : nullptr, &nul, &cr);
            noCR = memory && detected && !cr;
            questionKnown = memory && detected;
            encoding = detected ? "UTF-8"sv : "ISO-8859-1"sv;

            // UTF-16 and UTF-32 are only missing a BOM, and are found from the data layout
            if (!detected || nul) {
                const std::string_view wide = wideEncoding(std::string_view(rawData(), rawSize()));
                if (!wide.empty()) {
                    encoding = wide;
                    detected = false;
                    questionKnown = false;
                    questionEnd = lastQuestionEnd;
                    noCR = false;
                }
            }
        }

        // setup encoder from encoding to UTF-8
        if (!setEncoding(encoding))
            return 0;

        // a trivial conversion skips over a BOM in the raw data, but any other converts
        // all of the raw data, so the BOM has to be removed from it
        if (!trivial && pos) {
            ownRaw();
            raw.erase(raw.begin(), raw.begin() + static_cast<std::ptrdiff_t>(pos));
            pos = 0;
        }
    }
    bool firstData = firstRead;
    firstRead = false;

    // a trivial conversion passes the raw characters straight through, so they are
    // checked here instead of relying on the conversion to reject them
    // the first data read of a detected encoding was already checked by the detection
    // above, and any data after the first may start inside a multibyte sequence that
    // the data before it started
    if (trivial && !(firstData && detected)
        && !validUTF8(std::string_view(rawData(), rawSize()), !firstData, memory && firstData ? &questionEnd : nullptr)) {

        // a detected encoding is only a guess based on the data read so far,
        // so data that is not valid means the guess was wrong
        if (detected) {
            if (!setFallbackEncoding())
                return 0;

        // a specified encoding is not a guess, so data that is not valid in it
        // is an error, as passing it through would produce srcML that is not valid XML
        } else {
            fprintf(stderr, "srcml: Input is not valid '%s'\n\n", encoding.data());
            return 0;
        }
    }

    // all the input in memory was checked, so where its last "?" is, is known
    if (trivial && memory && firstData && !detected)
        questionKnown = true;
    if (questionKnown && questionEnd == 0)
        questionLine = 0;

    // for non-trivial conversions, convert from raw to cooked
    if (!trivial) {

        // the conversion changes the raw characters
        ownRaw();

        // raw input characters
        // after call to iconv(), linbuf will point to start of any
        // incomplete multibyte sequences that were not cooked
        auto linbuf = raw.data();
        inbytesleft = raw.size();

        // cooked (encoded in UTF-8) input characters
        // full output buffer is available since all previous characters have been processed
        cooked.resize(cooked_size);
        auto loutbuf = cooked.data();
        size_t outbytesleft = cooked.size();

        // convert from raw characters to cooked, encoded in UTF-8 characters
        size_t binsize = iconv(ic, &linbuf, &inbytesleft, &loutbuf, &outbytesleft);

        // a detected encoding is only a guess based on the data read so far,
        // so an invalid sequence in later data means the guess was wrong
        // fall back and convert this data again
        if (binsize == (size_t) -1 && errno == EILSEQ && detected) {

            if (!setFallbackEncoding())
                return 0;

            linbuf = raw.data();
            inbytesleft = raw.size();
            loutbuf = cooked.data();
            outbytesleft = cooked.size();

            binsize = iconv(ic, &linbuf, &inbytesleft, &loutbuf, &outbytesleft);
        }

        // an invalid sequence is an error, as only a detected encoding is a guess that
        // the fallback above corrects, while a specified one is not
        if (binsize == (size_t) -1 && errno == EILSEQ) {
            fprintf(stderr, "srcml: Input is not valid '%s'\n\n", encoding.data());
            return 0;
        }

        // an incomplete multibyte sequence at the end of the data is not an error,
        // as the rest of it is in the data read next, and the bytes of it are kept
        // in inbytesleft and moved to the start of the buffer below
        if (binsize == (size_t) -1 && errno != EINVAL) {
            fprintf(stderr, "%s\n", strerror(errno));
            return 0;
        }

        // number of bytes cooked is the total size minus the bytes that were "left", i.e., not used, by iconv()
        cooked.resize(cooked.size() - outbytesleft);

        // all of the input characters may not have been converted
        // as not all of their bytes read in (think bufferinsize of 5 with UTF-16 input)
        // so just move all of them to the start of the buffer
        if (inbytesleft)
            std::move(linbuf, linbuf + inbytesleft, raw.begin());

        // the data read was only part of a multibyte sequence, so nothing could be
        // converted from it, and more data is needed before there is a character
        // to return, as a count of zero here would be taken for the end of the input
        if (cooked.empty() && inbytesleft) {
            insize = 0;
            return readChars();
        }
    }

    return trivial ? rawSize() : cooked.size();
}

/**
 * fill
 * @param amount number of characters needed in the lookahead
 *
 * Fill the lookahead with the characters needed, then with characters that are
 * already decoded, without reading more input, to avoid a call per character.
 */
void UTF8CharBuffer::fill(unsigned int amount) {

    // characters needed, which may read more input
    antlr::InputBuffer::fill(amount);

    // characters already decoded, with the same processing as getChar(),
    // added in runs up to the next carriage return
    const unsigned char* data = reinterpret_cast<const unsigned char*>(trivial ? rawData() : cooked.data());
    const size_t end = std::min(insize, pos + 16384);
    while (pos < end) {

        // skip the '\n' of "\r\n", as the '\r' was already converted to a '\n'
        if (lastcr) {
            lastcr = false;
            if (data[pos] == '\n') {
                ++pos;
                continue;
            }
        }

        // run of characters without a carriage return
        const void* cr = noCR && trivial ? nullptr : memchr(data + pos, '\r', end - pos);
        const size_t runEnd = cr ? static_cast<size_t>(static_cast<const unsigned char*>(cr) - data) : end;

        // the line of the last "?", at most, when the characters reach it
        if (questionLine == INT_MAX && questionKnown && runEnd >= questionEnd) {
            questionLine = static_cast<int>(std::count(data, data + questionEnd, '\n')) + 1;

            // a carriage return with no newline after it also ends a line
            if (!noCR) {
                for (size_t i = 0; i < questionEnd; ++i) {
                    if (data[i] == '\r' && (i + 1 == questionEnd || data[i + 1] != '\n'))
                        ++questionLine;
                }
            }
        }

        // the queue is the characters of the source in memory until a carriage return is converted, so tokens can
        // keep their text in the source, which the parsing request keeps until the unit is output
        if (runEnd > pos) {
            const size_t queued = queue.position(queue.entries());
            if (!sourceChecked) {
                sourceChecked = true;
                if (memory && trivial && pos >= queued && queue.entries() == queued
                    && std::memcmp(queue.data(), data + pos - queued, queued) == 0) {
                    source = data + pos - queued;
                    sourceEnd = data + rawSize();
                }
            } else if (source && source + queued != data + pos) {
                source = nullptr;
            }
            queue.append(data + pos, data + runEnd);
            loc += static_cast<int>(countNewlines(data + pos, data + runEnd));
            lastchar = data[runEnd - 1];
            pos = runEnd;
        }

        // convert carriage returns to a line feed
        if (cr && pos < end) {
            source = nullptr;
            ++pos;
            lastcr = true;
            queue.append('\n');
        }
    }
}

/**
 * getChar
 *
 * Overrides CharBuffer getChar,
 *
 * Get the next character from the stream.
 *
 * Grab characters one byte at a time from the input stream and place
 * them in the original source encoding buffer.  Then convert from the
 * original encoding to UTF-8 in the utf8 buffer.
 *
 * @returns the character as an integer -1 if end of file.
 */
int UTF8CharBuffer::getChar() {

    // may need more characters
    if (insize == 0 || pos >= insize) {

        insize = readChars();
        if (insize == 0) {
            // EOF
            return -1;
        }
    }

    // read the next char either from the current input buffer (for a trivial, no-iconv needed)
    // or from the iconv'ed output buffer
    unsigned char c = static_cast<unsigned char>((trivial ? rawData() : cooked.data())[pos]);
    ++pos;

    // sequence "\r\n" where the '\r'
    // has already been converted to a '\n' so we need to skip over this '\n'
    // so start over
    if (lastcr && c == '\n') {
        lastcr = false;
        return getChar();
    }
    lastcr = false;

    // convert carriage returns to a line feed
    if (c == '\r') {
        lastcr = true;
        c = '\n';
    }

    return c;
}

/**
 * getEncoding
 *
 * Get the source encoding used.
 *
 * @returns the used source encoding.
 */
std::string_view UTF8CharBuffer::getEncoding() const {

    return encoding;
}

/**
 * ~UTF8CharBuffer
 *
 * Destructor.  Close/Free input. Finish hashing and
 * place in buffer if requested.
 */
UTF8CharBuffer::~UTF8CharBuffer() {

    if (sio.context && sio.close_callback) {
        sio.close_callback(sio.context);
    }

    if (ic)
        iconv_close(ic);

    if (hashneeded) {
        uint8_t md[20];
        ctx->getDigestBytes(md);
        const char outmd[] = { HEXCHARASCII(md), '\0'};
        hash = outmd;
    }
}
