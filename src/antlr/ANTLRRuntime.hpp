#ifndef INC_ANTLRRuntime_hpp_
#define INC_ANTLRRuntime_hpp_

/*
 * ANTLR 2.7.7 C++ runtime, reduced to the parts used by the lexers and
 * parsers that antlrcpp generates.
 *
 * Derived from ANTLR 2.7.7, which is in the public domain:
 *
 *   ANTLR Translator Generator
 *   Project led by Terence Parr at http://www.cs.usfca.edu
 *   Software rights: http://www.antlr.org/license.html
 */

#include <string>
#include <string_view>
#include <initializer_list>
#include <algorithm>
#include <type_traits>
#include <vector>
#include <map>
#include <stack>
#include <istream>
#include <iostream>
#include <exception>
#include <cstdio>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <BlockPool.hpp>

#ifndef ANTLR_API
# define ANTLR_API
#endif
#ifndef CUSTOM_API
# define CUSTOM_API
#endif
#define ANTLR_USE_NAMESPACE(_x_) _x_::
#define ANTLR_BEGIN_NAMESPACE(_x_) namespace _x_ {
#define ANTLR_END_NAMESPACE }

// lookahead is called constantly from very large generated functions, where it would otherwise not be inlined
#if defined(__GNUC__) || defined(__clang__)
#define ANTLR_ALWAYS_INLINE __attribute__((always_inline)) inline
#elif defined(_MSC_VER)
#define ANTLR_ALWAYS_INLINE __forceinline
#else
#define ANTLR_ALWAYS_INLINE inline
#endif

// code that is rarely run, apart from the check that is inlined at each of many calls
#if defined(__GNUC__) || defined(__clang__)
#define ANTLR_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define ANTLR_NOINLINE __declspec(noinline)
#else
#define ANTLR_NOINLINE
#endif

// a rarely run call that keeps most registers, so the code around its calls keeps its values in registers it does not
// save
#if defined(__clang__) && defined(__aarch64__)
#if __has_attribute(preserve_most)
#define ANTLR_PRESERVE_MOST __attribute__((preserve_most))
#endif
#endif
#ifndef ANTLR_PRESERVE_MOST
#define ANTLR_PRESERVE_MOST
#endif

// a function whose calls are all inlined into it, e.g., so a check in it leaves out the growth of a container
#if defined(__GNUC__) || defined(__clang__)
#define ANTLR_FLATTEN __attribute__((flatten))
#else
#define ANTLR_FLATTEN
#endif

namespace antlr {

inline std::string charName(int ch) {
	if (ch == EOF)
		return "EOF";
	std::string s;
	ch = ch & 0xFF;
	if (std::isprint(ch)) {
		s.append("'");
		s += static_cast<char>(ch);
		s.append("'");
	} else {
		static const char hex[] = "0123456789ABCDEF";
		s += "0x";
		s += hex[ch >> 4];
		s += hex[ch & 0xF];
	}
	return s;
}

/* Tokens */

class Token;

template <class T>
class TokenRefCount {
private:
	Token* ptr;

	void acquire();
	static void release(Token* p);

public:
	ANTLR_ALWAYS_INLINE void releaseInline();
	TokenRefCount(const Token* p = 0) : ptr(const_cast<Token*>(p)) { acquire(); }
	TokenRefCount(const TokenRefCount<T>& other) : ptr(other.ptr) { acquire(); }
	TokenRefCount(TokenRefCount<T>&& other) noexcept : ptr(other.ptr) { other.ptr = 0; }
	~TokenRefCount() { release(ptr); }
	TokenRefCount<T>& operator=(Token* other) {
		// the new token is acquired before the old is released, in case the old token holds the only reference
		Token* old = ptr;
		ptr = other;
		acquire();
		release(old);
		return *this;
	}
	TokenRefCount<T>& operator=(const TokenRefCount<T>& other) {
		if (other.ptr != ptr)
			*this = other.ptr;
		return *this;
	}
	TokenRefCount<T>& operator=(TokenRefCount<T>&& other) noexcept {
		if (this != &other) {
			Token* old = ptr;
			ptr = other.ptr;
			other.ptr = 0;
			release(old);
		}
		return *this;
	}
	operator T*() const { return static_cast<T*>(ptr); }
	T* operator->() const { return static_cast<T*>(ptr); }
	T* get() const { return static_cast<T*>(ptr); }
};

typedef TokenRefCount<Token> RefToken;

// token text, kept in the token when short, as most token text is
class TokenString {
public:
	// bytes that can be read from the start of the text of any token, so short text is copied in fixed sizes
	static constexpr size_t READABLE = 32;

	TokenString() { buffer[0] = '\0'; }
	TokenString(std::string_view s) : TokenString() { assign(s.data(), s.size()); }
	TokenString(const TokenString&) = delete;
	TokenString& operator=(const TokenString&) = delete;
	~TokenString() {
		if (isLong())
			freeText(longChars(), capacity + 1);
	}

	TokenString& operator=(std::string_view s) {
		assign(s.data(), s.size());
		return *this;
	}
	ANTLR_ALWAYS_INLINE void assign(const char* s, size_t n) {
		resetExternal();
		if (n > capacity) {
			assignLong(s, n);
			return;
		}
		char* chars = data();
		copy(chars, s, n);
		chars[n] = '\0';
		count = static_cast<uint32_t>(n);
	}

	// short text from a source with at least sizeof(buffer) readable bytes, copied in fixed sizes
	ANTLR_ALWAYS_INLINE void assignPadded(const char* s, size_t n) {
		resetExternal();
		if (n > sizeof(buffer) - 1 || isLong()) {
			assign(s, n);
			return;
		}
		std::memcpy(buffer, s, 16);
		if (n > 16)
			std::memcpy(buffer + 16, s + 16, 16);
		buffer[n] = '\0';
		count = static_cast<uint32_t>(n);
	}

	// text kept elsewhere for as long as the token, e.g., in the source of the unit, without a copy
	ANTLR_ALWAYS_INLINE void assignExternal(const char* s, size_t n) {
		if (isLong())
			freeText(longChars(), capacity + 1);
		std::memcpy(buffer, &s, sizeof(s));
		count = static_cast<uint32_t>(n);
		capacity = 0;
	}

	operator std::string_view() const { return { data(), count }; }

private:
	// copy short text with a few overlapping word moves instead of a call
	ANTLR_ALWAYS_INLINE static void copy(char* d, const char* s, size_t n) {
		if (n >= 8) {
			if (n > 16) {
				std::memmove(d, s, n);
				return;
			}
			uint64_t first, last;
			std::memcpy(&first, s, 8);
			std::memcpy(&last, s + n - 8, 8);
			std::memcpy(d, &first, 8);
			std::memcpy(d + n - 8, &last, 8);
		} else if (n >= 4) {
			uint32_t first, last;
			std::memcpy(&first, s, 4);
			std::memcpy(&last, s + n - 4, 4);
			std::memcpy(d, &first, 4);
			std::memcpy(d + n - 4, &last, 4);
		} else if (n > 0) {
			const char c0 = s[0], c1 = s[n / 2], c2 = s[n - 1];
			d[0] = c0;
			d[n / 2] = c1;
			d[n - 1] = c2;
		}
	}

	// text longer than the capacity, which may be in the current chars
	ANTLR_NOINLINE ANTLR_PRESERVE_MOST void assignLong(const char* s, size_t n) {
		// heap text in sizes of powers of two, which are reused
		size_t size = MIN_HEAP;
		while (size < n + 1)
			size *= 2;
		if (size > MAX_HEAP)
			size = n + 1;
		char* longer = allocateText(size);
		std::memcpy(longer, s, n);
		longer[n] = '\0';
		if (isLong())
			freeText(longChars(), capacity + 1);
		std::memcpy(buffer, &longer, sizeof(longer));
		count = static_cast<uint32_t>(n);
		capacity = static_cast<uint32_t>(size - 1);
	}

	// freed heap text of each size kept per thread, since long tokens, e.g., comments, are created constantly
	static constexpr size_t MIN_HEAP = 32;
	static constexpr size_t MAX_HEAP = 4096;
	template <size_t N>
	struct HeapTag {};
	template <size_t N>
	using HeapPool = BlockPool<HeapTag<N>, 256>;

	// the pools of long text, which are rarely used, are kept out of the inlined code of tokens
	ANTLR_NOINLINE static char* allocateText(size_t size) {
		void* p = nullptr;
		switch (size) {
		case 32: p = HeapPool<32>::take(); break;
		case 64: p = HeapPool<64>::take(); break;
		case 128: p = HeapPool<128>::take(); break;
		case 256: p = HeapPool<256>::take(); break;
		case 512: p = HeapPool<512>::take(); break;
		case 1024: p = HeapPool<1024>::take(); break;
		case 2048: p = HeapPool<2048>::take(); break;
		case 4096: p = HeapPool<4096>::take(); break;
		default: break;
		}
		if (!p)
			p = ::operator new(size);
		return static_cast<char*>(p);
	}
	ANTLR_NOINLINE static void freeText(char* p, size_t size) {
		bool kept = false;
		switch (size) {
		case 32: kept = HeapPool<32>::give(p); break;
		case 64: kept = HeapPool<64>::give(p); break;
		case 128: kept = HeapPool<128>::give(p); break;
		case 256: kept = HeapPool<256>::give(p); break;
		case 512: kept = HeapPool<512>::give(p); break;
		case 1024: kept = HeapPool<1024>::give(p); break;
		case 2048: kept = HeapPool<2048>::give(p); break;
		case 4096: kept = HeapPool<4096>::give(p); break;
		default: break;
		}
		if (!kept)
			::operator delete(p);
	}

	// long text is on the heap, with its pointer kept in the buffer, as is the pointer to external text, which has no
	// capacity
	bool isLong() const { return capacity > sizeof(buffer) - 1; }
	ANTLR_ALWAYS_INLINE void resetExternal() {
		if (capacity == 0)
			capacity = sizeof(buffer) - 1;
	}
	char* longChars() const {
		char* p;
		std::memcpy(&p, buffer, sizeof(p));
		return p;
	}
	char* data() { return capacity != sizeof(buffer) - 1 ? longChars() : buffer; }
	const char* data() const { return capacity != sizeof(buffer) - 1 ? longChars() : buffer; }

	// without a pointer member, so the text fits in the padding of the token
	uint32_t count = 0;
	uint32_t capacity = sizeof(buffer) - 1;
	char buffer[32];

	static_assert(sizeof(buffer) >= READABLE && MIN_HEAP >= READABLE, "token text is readable for READABLE bytes");
};

class Token {
public:
	static const int MIN_USER_TYPE = 4;
	static const int NULL_TREE_LOOKAHEAD = 3;
	static const int INVALID_TYPE = 0;
	static const int EOF_TYPE = 1;
	static const int SKIP = -1;

	Token() {}
	Token(int t) : type(t) {}
	Token(int t, int cat) : type(t), category(cat) {}
	Token(int t, const std::string& txt) : type(t), text(txt) {}

	static RefToken factory();

	int getColumn() const { return column; }
	int getLine() const { return line; }
	std::string_view getText() const { return text; }
	int getType() const { return type; }
	void setColumn(int c) { column = c; }
	void setLine(int l) { line = l; }
	void setText(std::string_view s) { text = s; }
	void setText(const unsigned char* chars, size_t n) { text.assign(reinterpret_cast<const char*>(chars), n); }
	void setQueueText(const unsigned char* chars, size_t n) {
		text.assignPadded(reinterpret_cast<const char*>(chars), n);
	}
	void setSourceText(const unsigned char* chars, size_t n) {
		text.assignExternal(reinterpret_cast<const char*>(chars), n);
	}
	void setType(int t) { type = t; }
	std::string toString() const {
		return "[\"" + std::string(getText()) + "\",<" + std::to_string(type) + ">,line=" + std::to_string(getLine()) +
		       ",column=" + std::to_string(getColumn()) + "]";
	}

	/** memory of deleted tokens, per thread */
	typedef BlockPool<Token, 65536> FreeTokens;

	// reuse the memory of deleted tokens, since tokens are created and deleted constantly
	static void* operator new(std::size_t size) {
		if (void* p = FreeTokens::take())
			return p;
		return allocate();
	}
	static void operator delete(void* p) {
		if (!FreeTokens::give(p))
			::operator delete(p);
	}

	// a token from a pool kept by the caller, returned to the pool when deleted, without finding the pool each time
	template <typename... Args>
	static Token* create(FreeTokens::List& pool, Args&&... args) {
		void* p = FreeTokens::take(pool);
		if (!p)
			p = allocate();
		Token* token = ::new (p) Token(std::forward<Args>(args)...);
		token->pool = &pool;
		return token;
	}

	// memory for a token when its pool has none
	ANTLR_NOINLINE ANTLR_PRESERVE_MOST static void* allocate() { return ::operator new(sizeof(Token)); }

	// delete the token, to its pool when known
	static void destroy(Token* token) {
		FreeTokens::List* p = token->pool;
		if (!p) {
			delete token;
			return;
		}
		token->~Token();
		if (!FreeTokens::give(*p, token))
			::operator delete(token);
	}

	ANTLR_ALWAYS_INLINE static void destroyInline(Token* token) {
		FreeTokens::List* p = token->pool;
		if (!p) {
			delete token;
			return;
		}
		token->~Token();
		if (!FreeTokens::give(*p, token))
			::operator delete(token);
	}

private:
public:
	// a token whose references are not counted, as it is never deleted
	static constexpr unsigned int IMMORTAL = 0x80000000u;
	void makeImmortal() { refCount |= IMMORTAL; }
	void makeMortal() { refCount &= ~IMMORTAL; }

private:
	// number of references to the token, which is deleted with its last reference
	template <class T>
	friend class TokenRefCount;
	unsigned int refCount = 0;
	int16_t type = INVALID_TYPE;

public:
	/** token category */
	int8_t category = -1;

	/** a shared space is before the token, which the token buffer keeps instead of the space token */
	bool leadingSpace = false;

	/** start position */
	int line = 0;
	int column = 0;

	/** token text */
	TokenString text;

private:
	/** pool of the memory of the token, when created from one */
	FreeTokens::List* pool = nullptr;

	Token(RefToken other);
	Token& operator=(const Token& other);
	Token& operator=(RefToken other);
	Token(const Token&);
};

template <class T>
inline void TokenRefCount<T>::acquire() {
	if (ptr && !(ptr->refCount & Token::IMMORTAL))
		++ptr->refCount;
}

template <class T>
inline void TokenRefCount<T>::release(Token* p) {
	if (p && !(p->refCount & Token::IMMORTAL) && --p->refCount == 0)
		Token::destroy(p);
}

template <class T>
ANTLR_ALWAYS_INLINE void TokenRefCount<T>::releaseInline() {
	Token* p = ptr;
	ptr = nullptr;
	if (p && !(p->refCount & Token::IMMORTAL) && --p->refCount == 0)
		Token::destroyInline(p);
}

inline RefToken nullToken;

inline RefToken Token::factory() { return RefToken(new Token); }

class TokenStream {
public:
	virtual RefToken nextToken() = 0;
	virtual ~TokenStream() {}
};

/* Reference counting */

template <class T>
class RefCount {
private:
	struct Ref {
		T* const ptr;
		unsigned int count;

		Ref(T* p) : ptr(p), count(1) {}
		~Ref() { delete ptr; }
		Ref* increment() { ++count; return this; }
		bool decrement() { return --count == 0; }

	private:
		Ref(const Ref&);
		Ref& operator=(const Ref&);
	}* ref;

	T* ptr;

public:
	explicit RefCount(T* p = 0) : ref(p ? new Ref(p) : 0), ptr(p) {}
	RefCount(const RefCount<T>& other) : ref(other.ref ? other.ref->increment() : 0), ptr(other.ptr) {}
	~RefCount() {
		if (ref && ref->decrement())
			delete ref;
	}
	RefCount<T>& operator=(const RefCount<T>& other) {
		Ref* tmp = other.ref ? other.ref->increment() : 0;
		if (ref && ref->decrement())
			delete ref;
		ref = tmp;
		ptr = other.ptr;
		return *this;
	}
	operator T*() const { return ptr; }
	T* operator->() const { return ptr; }
	T* get() const { return ptr; }
};

/* BitSet */

class BitSet {
private:
	static constexpr unsigned int WORDS = 22;
	static constexpr unsigned int CAPACITY = WORDS * 64;

	std::uint64_t storage[WORDS] = {};

public:
	constexpr BitSet(unsigned int /* nbits */ = 64) {}
	constexpr BitSet(const unsigned long* bits_, unsigned int nlongs) {
		for (unsigned int i = 0; i < nlongs && i < WORDS * 2; i++)
			storage[i >> 1] |= std::uint64_t(bits_[i] & 0xFFFFFFFFUL) << (32 * (i & 1));
	}
	constexpr BitSet(std::initializer_list<unsigned long> halfwords) {
		unsigned int i = 0;
		for (auto word : halfwords) {
			if (i < WORDS * 2)
				storage[i >> 1] |= std::uint64_t(word & 0xFFFFFFFFUL) << (32 * (i & 1));
			++i;
		}
	}
	void add(unsigned int el) {
		if (el >= CAPACITY)
			return;
		storage[el >> 6] |= std::uint64_t(1) << (el & 63);
	}
	bool member(unsigned int el) const {
		if (el >= CAPACITY)
			return false;
		return (storage[el >> 6] >> (el & 63)) & 1;
	}
	std::vector<unsigned int> toArray() const {
		std::vector<unsigned int> elems;
		for (unsigned int i = 0; i < CAPACITY; i++)
			if (member(i))
				elems.push_back(i);
		return elems;
	}
};

/* Exceptions */

class ANTLRException {
public:
	ANTLRException() : text("") {}
	ANTLRException(const std::string& s) : text(s) {}
	virtual ~ANTLRException() throw() {}

	virtual std::string toString() const { return text; }
	virtual std::string getMessage() const { return text; }

private:
	std::string text;
};

class RecognitionException : public ANTLRException {
public:
	RecognitionException() : ANTLRException("parsing error"), line(-1), column(-1) {}
	RecognitionException(const std::string& s) : ANTLRException(s), line(-1), column(-1) {}
	RecognitionException(const std::string& s, const std::string& fileName_, int line_, int column_)
	    : ANTLRException(s), fileName(fileName_), line(line_), column(column_) {}
	virtual ~RecognitionException() throw() {}

	virtual std::string getFilename() const throw() { return fileName; }
	virtual int getLine() const throw() { return line; }
	virtual int getColumn() const throw() { return column; }
	virtual std::string toString() const { return getFileLineColumnString() + getMessage(); }
	virtual std::string getFileLineColumnString() const {
		std::string s;
		if (fileName.length() > 0)
			s = fileName + ":";
		if (line != -1) {
			if (fileName.length() == 0)
				s += "line ";
			s += std::to_string(line);
			if (column != -1)
				s += ":" + std::to_string(column);
			s += ":";
		}
		s += " ";
		return s;
	}

protected:
	std::string fileName;
	int line;
	int column;
};

class SemanticException : public RecognitionException {
public:
	SemanticException(const std::string& s) : RecognitionException(s) {}
	SemanticException(const std::string& s, const std::string& fileName_, int line_, int column_)
	    : RecognitionException(s, fileName_, line_, column_) {}
	~SemanticException() throw() {}
};

class CharStreamException : public ANTLRException {
public:
	CharStreamException(const std::string& s) : ANTLRException(s) {}
	~CharStreamException() throw() {}
};

class CharStreamIOException : public CharStreamException {
public:
	std::exception io;

	CharStreamIOException(std::exception& e) : CharStreamException(e.what()), io(e) {}
	~CharStreamIOException() throw() {}
};

class TokenStreamException : public ANTLRException {
public:
	TokenStreamException() : ANTLRException() {}
	TokenStreamException(const std::string& s) : ANTLRException(s) {}
	virtual ~TokenStreamException() throw() {}
};

class TokenStreamIOException : public TokenStreamException {
public:
	TokenStreamIOException() : TokenStreamException() {}
	TokenStreamIOException(const std::exception& e) : TokenStreamException(e.what()), io(e) {}
	~TokenStreamIOException() throw() {}

private:
	std::exception io;
};

class TokenStreamRecognitionException : public TokenStreamException {
public:
	TokenStreamRecognitionException(RecognitionException& re) : TokenStreamException(re.getMessage()), recog(re) {}
	virtual ~TokenStreamRecognitionException() throw() {}

	virtual std::string toString() const { return recog.getFileLineColumnString() + getMessage(); }
	virtual std::string getFilename() const throw() { return recog.getFilename(); }
	virtual int getLine() const throw() { return recog.getLine(); }
	virtual int getColumn() const throw() { return recog.getColumn(); }

private:
	RecognitionException recog;
};

class TokenStreamRetryException : public TokenStreamException {
public:
	TokenStreamRetryException() {}
	~TokenStreamRetryException() throw() {}
};

class NoViableAltException : public RecognitionException {
public:
	const RefToken token;

	NoViableAltException(RefToken t, const std::string& fileName_)
	    : RecognitionException("NoViableAlt", fileName_, t->getLine(), t->getColumn()), token(t) {}
	~NoViableAltException() throw() {}

	std::string getMessage() const {
		if (token->getType() == Token::EOF_TYPE)
			return "unexpected end of file";
		if (token->getType() == Token::NULL_TREE_LOOKAHEAD)
			return "unexpected end of tree";
		return "unexpected token: " + std::string(token->getText());
	}
};

class MismatchedTokenException : public RecognitionException {
public:
	static const int TOKEN = 1;
	static const int NOT_TOKEN = 2;
	static const int RANGE = 3;
	static const int NOT_RANGE = 4;
	static const int SET = 5;
	static const int NOT_SET = 6;

	MismatchedTokenException(const char* const* tokenNames_, const int numTokens_, RefToken token_, int expecting_, bool matchNot,
	                         const std::string& fileName_)
	    : RecognitionException("Mismatched Token", fileName_, token_->getLine(), token_->getColumn()), token(token_),
	      tokenText(token_->getText()), mismatchType(matchNot ? NOT_TOKEN : TOKEN), expecting(expecting_), upper(0),
	      tokenNames(tokenNames_), numTokens(numTokens_) {}
	MismatchedTokenException(const char* const* tokenNames_, const int numTokens_, RefToken token_, BitSet set_, bool matchNot,
	                         const std::string& fileName_)
	    : RecognitionException("Mismatched Token", fileName_, token_->getLine(), token_->getColumn()), token(token_),
	      tokenText(token_->getText()), mismatchType(matchNot ? NOT_SET : SET), expecting(0), upper(0), set(set_),
	      tokenNames(tokenNames_), numTokens(numTokens_) {}
	~MismatchedTokenException() throw() {}

	std::string getMessage() const {
		std::string s;
		switch (mismatchType) {
		case TOKEN:
			s += "expecting " + tokenName(expecting) + ", found '" + tokenText + "'";
			break;
		case NOT_TOKEN:
			s += "expecting anything but " + tokenName(expecting) + "; got it anyway";
			break;
		case SET:
		case NOT_SET: {
			s += std::string("expecting ") + (mismatchType == NOT_SET ? "NOT " : "") + "one of (";
			std::vector<unsigned int> elems = set.toArray();
			for (unsigned int i = 0; i < elems.size(); i++) {
				s += " ";
				s += tokenName(elems[i]);
			}
			s += "), found '" + tokenText + "'";
			break;
		}
		default:
			s = RecognitionException::getMessage();
			break;
		}
		return s;
	}

	const RefToken token;
	std::string tokenText;
	int mismatchType;
	int expecting;
	int upper;
	BitSet set;

private:
	const char* const* tokenNames;
	const int numTokens;

	std::string tokenName(int tokenType) const {
		if (tokenType == Token::INVALID_TYPE)
			return "<Set of tokens>";
		if (tokenType < 0 || tokenType >= numTokens)
			return "<" + std::to_string(tokenType) + ">";
		return tokenNames[tokenType];
	}
};

/* Input buffering */

// the storage of a vector that is destroyed, kept for the thread, so the next vector of the same kind starts with it,
// e.g., for the parser of the next unit, instead of allocating its storage again
template <class T, class Tag = void>
struct SpareStorage {
	static std::vector<T>& spare() {
		static thread_local std::vector<T> storage;
		return storage;
	}

	static void take(std::vector<T>& v, size_t n) {
		std::vector<T>& storage = spare();
		if (storage.capacity() >= n) {
			v.swap(storage);
			return;
		}
		v.reserve(n);
	}

	static void give(std::vector<T>& v) {
		v.clear();
		std::vector<T>& storage = spare();
		if (v.capacity() > storage.capacity())
			v.swap(storage);
	}
};

template <class T>
class CircularQueue {
public:
	// the tokens of a unit start with room for the compaction, so the storage does not grow again for each unit, and
	// the characters with the room the last unit grew to, from the storage of the queue of the last unit of the thread
	CircularQueue() : storage(), m_offset(0) {
		if constexpr (!std::is_same<T, unsigned char>::value)
			SpareStorage<T>::take(storage, 2 * OFFSET_MAX_RESIZE);
		else
			SpareStorage<T>::take(storage, 0);
		storage.resize(SLACK);
	}
	~CircularQueue() {
		SpareStorage<T>::give(storage);
	}

	void clear() {
		m_base += stored();
		m_offset = 0;
		storage.resize(SLACK);
	}
	const T& elementAt(size_t idx) const { return storage[idx + m_offset]; }
	size_t position(size_t idx) const { return m_base + m_offset + idx; }
	T& elementAt(size_t idx) { return storage[idx + m_offset]; }
	const T* data() const { return storage.data() + m_offset; }
	T* data() { return storage.data() + m_offset; }
	T& back() { return storage[stored() - 1]; }
	// the characters are cleared once all are removed, but the tokens, which are mostly moved out, are removed with
	// the compaction before an append, so they are not destroyed one at a time
	void removeFirst() {
		if (++m_offset == stored() && std::is_same<T, unsigned char>::value)
			clear();
	}
	void removeItems(size_t nb) {
		if (nb > entries())
			nb = entries();
		m_offset += nb;
		if (m_offset == stored() && std::is_same<T, unsigned char>::value)
			clear();
	}
	// Capture the value before compaction, including when it refers to this queue.
	void append(T t) {
		compactForAppend();
		if constexpr (SLACK > 0) {
			storage[stored()] = t;
			storage.push_back(0);
		} else {
			storage.push_back(std::move(t));
		}
	}
	template <class It>
	void append(It first, It last) {
		compactForAppend();
		if constexpr (SLACK > 0) {
			// the first characters go in the room past the characters, and the room is added after the rest
			const size_t room = std::min(static_cast<size_t>(std::distance(first, last)), SLACK);
			std::copy_n(first, room, storage.end() - SLACK);
			storage.insert(storage.end(), std::next(first, room), last);
			storage.resize(storage.size() + room);
		} else {
			storage.insert(storage.end(), first, last);
		}
	}
	size_t entries() const { return stored() - m_offset; }

private:
	// Do not move a live tail while consuming it; compact only when adding more data.
	void compactForAppend() {
		if (m_offset >= OFFSET_MAX_RESIZE) {
			storage.erase(storage.begin(), storage.begin() + m_offset);
			m_base += m_offset;
			m_offset = 0;
		}
	}
	// room past the characters, in the size of the storage, so a fixed-size read of token text that starts in them
	// stays in the storage, also for AddressSanitizer
	static constexpr size_t SLACK = std::is_same<T, unsigned char>::value ? 32 : 0;
	// the number of elements in the storage, without the room past them
	size_t stored() const { return storage.size() - SLACK; }
	// the tokens compact sooner than the characters, so their storage stays small
	static const size_t OFFSET_MAX_RESIZE = std::is_same<T, unsigned char>::value ? 5000 : 512;
	std::vector<T> storage;
	size_t m_offset;

	// the number of elements before the storage, from clears and compactions
	size_t m_base = 0;

	CircularQueue(const CircularQueue&);
	const CircularQueue& operator=(const CircularQueue&);
};

class alignas(128) InputBuffer {
public:
	InputBuffer() : nMarkers(0), markerOffset(0) {}
	virtual ~InputBuffer() {}

	void reset() {
		nMarkers = 0;
		markerOffset = 0;
		queue.clear();
		eofCount = 0;
	}
	void commit() { nMarkers--; }
	void consume() {
		if (nMarkers > 0)
			++markerOffset;
		else
			queue.removeFirst();
	}
	// Buffered characters are contiguous until fill() or consume() changes the queue. The end of the input is a 0,
	// which LA() reports as EOF.
	const unsigned char* data() const { return queue.data() + markerOffset; }

	// the characters from LT(1) in the source of the unit, when the source is kept for as long as the tokens and its
	// characters are the characters of the queue, or null, also near the end of the source, as token text is readable
	// for TokenString::READABLE bytes
	const unsigned char* sourceText() const {
		if (!source)
			return nullptr;
		const unsigned char* text = source + queue.position(markerOffset);
		return static_cast<size_t>(sourceEnd - text) >= TokenString::READABLE ? text : nullptr;
	}
	void consume(unsigned int count) {
		if (nMarkers > 0)
			markerOffset += count;
		else
			queue.removeItems(count);
	}
	virtual void fill(unsigned int amount) {
		while (queue.entries() < amount + markerOffset)
			append(getChar());
	}
	virtual int getChar() = 0;
	int LA(unsigned int i) {
		if (queue.entries() < i + markerOffset)
			fillMore(i);

		// past the end of the input, which is a 0
		const size_t pos = markerOffset + i - 1;
		const int c = queue.elementAt(pos);
		if (c == 0 && pos + eofCount >= queue.entries())
			return EOF;

		return c;
	}
	unsigned int mark() {
		nMarkers++;
		return markerOffset;
	}
	bool isMarked() const { return nMarkers != 0; }
	void rewind(unsigned int mark) {
		markerOffset = mark;
		nMarkers--;
	}
	unsigned int entries() const { return static_cast<unsigned int>(queue.entries()) - markerOffset; }

protected:
	// fill(), out of the code of lookahead
	ANTLR_NOINLINE ANTLR_PRESERVE_MOST void fillMore(unsigned int amount) { fill(amount); }

	// a character, or the end of the input, which is stored as a 0 at the end of the characters
	void append(int c) {
		if (c == EOF) {
			queue.append(static_cast<unsigned char>(0));
			++eofCount;
		} else {
			queue.append(static_cast<unsigned char>(c));
		}
	}

	unsigned int nMarkers;
	unsigned int markerOffset;
	// the source of the unit for the characters of the queue, as the character at position p of all the characters the
	// queue has had is source[p], or null
	const unsigned char* source = nullptr;
	const unsigned char* sourceEnd = nullptr;
	CircularQueue<unsigned char> queue;

	// the number of ends of the input appended to the end of the queue, which are after all the characters, so once
	// consuming removes all the characters, all that remain are ends of the input even when this is more
	unsigned int eofCount = 0;

private:
	InputBuffer(const InputBuffer& other);
	InputBuffer& operator=(const InputBuffer& other);
};

class CharBuffer : public InputBuffer {
public:
	CharBuffer(std::istream& input_) : input(input_) {}
	int getChar() { return input.get(); }

protected:
	std::istream& input;

private:
	CharBuffer(const CharBuffer& other);
	CharBuffer& operator=(const CharBuffer& other);
};

class alignas(128) LexerInputState {
public:
	LexerInputState(InputBuffer* inbuf)
	    : column(1), line(1), tokenStartColumn(1), tokenStartLine(1), filename(""), input(inbuf),
	      inputResponsible(true) {}
	LexerInputState(InputBuffer& inbuf)
	    : column(1), line(1), tokenStartColumn(1), tokenStartLine(1), filename(""), input(&inbuf),
	      inputResponsible(false) {}
	LexerInputState(std::istream& in)
	    : column(1), line(1), tokenStartColumn(1), tokenStartLine(1), filename(""), input(new CharBuffer(in)),
	      inputResponsible(true) {}
	virtual ~LexerInputState() {
		if (inputResponsible)
			delete input;
	}

	virtual void reset() {
		column = 1;
		line = 1;
		tokenStartColumn = 1;
		tokenStartLine = 1;
		input->reset();
	}
	void setPosition(int line_, int column_) {
		line = line_;
		column = column_;
	}
	InputBuffer& getInput() { return *input; }

	int column;
	int line;
	int tokenStartColumn;
	int tokenStartLine;
	std::string filename;

private:
	InputBuffer* input;
	bool inputResponsible;

	LexerInputState(const LexerInputState&);
	LexerInputState& operator=(const LexerInputState&);
};

typedef RefCount<LexerInputState> LexerSharedInputState;

/* Lexer */

class CharScanner;

class MismatchedCharException : public RecognitionException {
public:
	static const int CHAR = 1;
	static const int NOT_CHAR = 2;
	static const int RANGE = 3;
	static const int NOT_RANGE = 4;
	static const int SET = 5;
	static const int NOT_SET = 6;

	MismatchedCharException(int c, int lower, int upper_, bool matchNot, CharScanner* scanner_);
	MismatchedCharException(int c, int expecting_, bool matchNot, CharScanner* scanner_);
	MismatchedCharException(int c, BitSet set_, bool matchNot, CharScanner* scanner_);
	~MismatchedCharException() throw() {}

	std::string getMessage() const {
		std::string s;
		switch (mismatchType) {
		case CHAR:
			s += "expecting '" + charName(expecting) + "', found '" + charName(foundChar) + "'";
			break;
		case NOT_CHAR:
			s += "expecting anything but '" + charName(expecting) + "'; got it anyway";
			break;
		case RANGE:
			s += "expecting token in range: '" + charName(expecting) + "'..'" + charName(upper) + "', found '" + charName(foundChar) + "'";
			break;
		case NOT_RANGE:
			s += "expecting token NOT in range: " + charName(expecting) + "'..'" + charName(upper) + "', found '" + charName(foundChar) + "'";
			break;
		case SET:
		case NOT_SET: {
			s += std::string("expecting ") + (mismatchType == NOT_SET ? "NOT " : "") + "one of (";
			std::vector<unsigned int> elems = set.toArray();
			for (unsigned int i = 0; i < elems.size(); i++) {
				s += " '";
				s += charName(elems[i]);
				s += "'";
			}
			s += "), found '" + charName(foundChar) + "'";
			break;
		}
		default:
			s += RecognitionException::getMessage();
			break;
		}
		return s;
	}

	int mismatchType;
	int foundChar;
	int expecting;
	int upper;
	BitSet set;

protected:
	CharScanner* scanner;
};

/*
 * Text of the token being lexed. The characters of a token are appended one at a time, and for a std::string each
 * append is a call into the library, since its members are extern templates, so here the append is inline.
 */
class TokenText {
public:
	static constexpr size_t npos = std::string::npos;

	TokenText() = default;
	TokenText(const TokenText&) = delete;
	TokenText& operator=(const TokenText&) = delete;
	~TokenText() { delete[] chars; }

	TokenText& operator=(std::string_view s) {
		count = 0;
		append(s);
		return *this;
	}
	void operator+=(char c) {
		if (count == capacity)
			grow(count + 1);
		chars[count++] = c;
	}
	void operator+=(std::string_view s) { append(s); }
	void append(std::string_view s) {
		if (count + s.size() > capacity)
			grow(count + s.size());
		std::memcpy(chars + count, s.data(), s.size());
		count += s.size();
	}
	// the decoded bytes of an InputBuffer
	void append(const unsigned char* first, size_t n) {
		if (count + n > capacity)
			grow(count + n);
		std::memcpy(chars + count, first, n);
		count += n;
	}
	void pop_back() { --count; }
	void clear() { count = 0; }

	size_t length() const { return count; }
	size_t size() const { return count; }
	bool empty() const { return count == 0; }
	const char* data() const { return chars; }
	char operator[](size_t i) const { return chars[i]; }
	std::string substr(size_t pos, size_t n = npos) const {
		return std::string(chars + pos, std::min(n, count - pos));
	}
	operator std::string_view() const { return std::string_view(chars, count); }

private:
	// out of line, since it is rare
	void grow(size_t n);

	char* chars = nullptr;
	size_t count = 0;
	size_t capacity = 0;
};

inline void TokenText::grow(size_t n) {
	size_t newCapacity = std::max(n, capacity ? capacity * 2 : size_t(64));
	char* newChars = new char[newCapacity];
	if (count)
		std::memcpy(newChars, chars, count);
	delete[] chars;
	chars = newChars;
	capacity = newCapacity;
}

class CharScannerLiteralsLess {
private:
	const CharScanner* scanner;

public:
	CharScannerLiteralsLess(const CharScanner* theScanner) : scanner(theScanner) {}
	bool operator()(const std::string& x, const std::string& y) const;
};

class alignas(128) CharScanner : public TokenStream {
public:
	CharScanner(InputBuffer& cb, bool case_sensitive)
	    : saveConsumedInput(true), caseSensitive(case_sensitive), literals(CharScannerLiteralsLess(this)),
	      inputState(new LexerInputState(cb)), commitToPath(false), tabsize(8) {
	}
	CharScanner(InputBuffer* cb, bool case_sensitive)
	    : saveConsumedInput(true), caseSensitive(case_sensitive), literals(CharScannerLiteralsLess(this)),
	      inputState(new LexerInputState(cb)), commitToPath(false), tabsize(8) {
	}
	CharScanner(const LexerSharedInputState& state, bool case_sensitive)
	    : saveConsumedInput(true), caseSensitive(case_sensitive), literals(CharScannerLiteralsLess(this)),
	      inputState(state), commitToPath(false), tabsize(8) {
	}
	virtual ~CharScanner() {}

	int LA(unsigned int i) {
		int c = inputBuffer->LA(i);
		if (caseSensitive)
			return c;
		return toLower(c);
	}
	void append(char c) {
		if (saveConsumedInput)
			text += c;
	}
	void append(const std::string& s) {
		if (saveConsumedInput)
			text += s;
	}
	void commit() { inputBuffer->commit(); }
	virtual void recover(const RecognitionException&, const BitSet& tokenSet) {
		consume();
		consumeUntil(tokenSet);
	}
	void consume() {
		int c = inputBuffer->LA(1);
		if (c != ' ')
			lastnonspacetoken = c;
		if (guessing == 0) {
			if (saveConsumedInput)
				text += static_cast<char>(c);
			if (c == '\t')
				tab();
			else
				inputState->column++;
		}
		inputBuffer->consume();
	}
	virtual void consumeUntil(int c) {
		for (;;) {
			int la_1 = LA(1);
			if (la_1 == EOF_CHAR || la_1 == c)
				break;
			consume();
		}
	}
	virtual void consumeUntil(const BitSet& set) {
		for (;;) {
			int la_1 = LA(1);
			if (la_1 == EOF_CHAR || set.member(la_1))
				break;
			consume();
		}
	}
	unsigned int mark() { return inputBuffer->mark(); }
	void rewind(unsigned int pos) { inputBuffer->rewind(pos); }
	void match(int c) {
		int la_1 = LA(1);
		if (la_1 != c)
			throw MismatchedCharException(la_1, c, false, this);
		consume();
	}
	void match(const BitSet& b) {
		int la_1 = LA(1);
		if (!b.member(la_1))
			throw MismatchedCharException(la_1, b, false, this);
		consume();
	}
	void match(const char* s) {
		while (*s != '\0') {
			int la_1 = LA(1), c = (*s++ & 0xFF);
			if (la_1 != c)
				throw MismatchedCharException(la_1, c, false, this);
			consume();
		}
	}
	void match(const std::string& s) {
		size_t len = s.length();
		for (size_t i = 0; i < len; i++) {
			int la_1 = LA(1), c = (s[i] & 0xFF);
			if (la_1 != c)
				throw MismatchedCharException(la_1, c, false, this);
			consume();
		}
	}
	void matchNot(int c) {
		int la_1 = LA(1);
		if (la_1 == c)
			throw MismatchedCharException(la_1, c, true, this);
		consume();
	}
	void matchRange(int c1, int c2) {
		int la_1 = LA(1);
		if (la_1 < c1 || la_1 > c2)
			throw MismatchedCharException(la_1, c1, c2, false, this);
		consume();
	}

	/*
	 * Generated code reports failures while guessing (syntactic predicates)
	 * by setting failed and returning, instead of throwing an exception.
	 * Outside of guessing, failures throw as usual.
	 */
	bool matchOrFail(int c) {
		int la_1 = LA(1);
		if (la_1 == c) {
			consume();
			return true;
		}
		if (guessing > 0) {
			failed = true;
			return false;
		}
		throw MismatchedCharException(la_1, c, false, this);
	}
	bool matchOrFail(const BitSet& b) {
		int la_1 = LA(1);
		if (b.member(la_1)) {
			consume();
			return true;
		}
		if (guessing > 0) {
			failed = true;
			return false;
		}
		throw MismatchedCharException(la_1, b, false, this);
	}
	bool matchOrFail(const char* s) {
		while (*s != '\0') {
			if (!matchOrFail(*s++ & 0xFF))
				return false;
		}
		return true;
	}
	bool matchNotOrFail(int c) {
		int la_1 = LA(1);
		if (la_1 != c) {
			consume();
			return true;
		}
		if (guessing > 0) {
			failed = true;
			return false;
		}
		throw MismatchedCharException(la_1, c, true, this);
	}
	bool matchRangeOrFail(int c1, int c2) {
		int la_1 = LA(1);
		if (la_1 >= c1 && la_1 <= c2) {
			consume();
			return true;
		}
		if (guessing > 0) {
			failed = true;
			return false;
		}
		throw MismatchedCharException(la_1, c1, c2, false, this);
	}
	void failNoViable();
	void failSemantic(const char* predicate) {
		if (guessing > 0) {
			failed = true;
			return;
		}
		throw SemanticException(predicate);
	}
	bool failed = false;
	virtual bool getCaseSensitive() const { return caseSensitive; }
	virtual void setCaseSensitive(bool t) { caseSensitive = t; }
	virtual bool getCaseSensitiveLiterals() const = 0;
	int getLine() const { return inputState->line; }
	void setLine(int l) { inputState->line = l; }
	int getColumn() const { return inputState->column; }
	void setColumn(int c) { inputState->column = c; }
	virtual const std::string& getFilename() const { return inputState->filename; }
	virtual void setFilename(const std::string& f) { inputState->filename = f; }
	virtual bool getCommitToPath() const { return commitToPath; }
	virtual void setCommitToPath(bool commit) { commitToPath = commit; }
	std::string_view getText() const { return text; }
	void setText(const std::string& s) { text = s; }
	void resetText() {
		text.clear();
		inputState->tokenStartColumn = inputState->column;
		inputState->tokenStartLine = inputState->line;
	}
	RefToken getTokenObject() const { return _returnToken; }
	void newline() {
		++inputState->line;
		inputState->column = 1;
	}
	void tab() {
		int c = getColumn();
		int nc = (((c - 1) / tabsize) + 1) * tabsize + 1;
		setColumn(nc);
	}
	int setTabsize(int size) {
		int oldsize = tabsize;
		tabsize = size;
		return oldsize;
	}
	int getTabSize() const { return tabsize; }
	virtual void reportError(const RecognitionException& ex) { std::cerr << ex.toString().c_str() << std::endl; }
	virtual void reportError(const std::string& s) {
		if (getFilename() == "")
			std::cerr << "error: " << s.c_str() << std::endl;
		else
			std::cerr << getFilename().c_str() << ": error: " << s.c_str() << std::endl;
	}
	virtual void reportWarning(const std::string& s) {
		if (getFilename() == "")
			std::cerr << "warning: " << s.c_str() << std::endl;
		else
			std::cerr << getFilename().c_str() << ": warning: " << s.c_str() << std::endl;
	}
	virtual InputBuffer& getInputBuffer() { return *inputBuffer; }
	virtual LexerSharedInputState getInputState() { return inputState; }
	virtual void setInputState(LexerSharedInputState state) {
		inputState = state;
		inputBuffer = &inputState->getInput();
	}
	virtual int testLiteralsTable(int ttype) const {
		std::map<std::string, int, CharScannerLiteralsLess>::const_iterator i = literals.find(std::string(text));
		if (i != literals.end())
			ttype = (*i).second;
		return ttype;
	}
	virtual int testLiteralsTable(const std::string& txt, int ttype) const {
		std::map<std::string, int, CharScannerLiteralsLess>::const_iterator i = literals.find(txt);
		if (i != literals.end())
			ttype = (*i).second;
		return ttype;
	}
	int toLower(int c) const { return c == EOF_CHAR ? EOF_CHAR : std::tolower(c); }
	virtual void uponEOF() {}

	static const int EOF_CHAR = EOF;

protected:
	TokenText text;
	bool saveConsumedInput;
	bool caseSensitive;
	std::map<std::string, int, CharScannerLiteralsLess> literals;
	RefToken _returnToken;

	// pool of tokens of the thread of the scanner
	Token::FreeTokens::List& tokenPool = Token::FreeTokens::local();
	LexerSharedInputState inputState;

	// the input of the input state, kept so that access does not go through the input state
	InputBuffer* inputBuffer = &inputState->getInput();

	// the depth of guessing (syntactic predicates)
	int guessing = 0;
	bool commitToPath;
	int tabsize;

	// the last consumed character that is not a space
	int lastnonspacetoken = 0;

	RefToken makeToken(int t) {
		RefToken tok(Token::create(tokenPool, t));
		tok->column = inputState->tokenStartColumn;
		tok->line = inputState->tokenStartLine;
		return tok;
	}

private:
	CharScanner(const CharScanner& other);
	CharScanner& operator=(const CharScanner& other);
};

inline bool CharScannerLiteralsLess::operator()(const std::string& x, const std::string& y) const {
	if (scanner->getCaseSensitiveLiterals())
		return std::less<std::string>()(x, y);
	for (size_t i = 0;; ++i) {
		int c1 = i < x.size() ? std::tolower(static_cast<unsigned char>(x[i])) : 0;
		int c2 = i < y.size() ? std::tolower(static_cast<unsigned char>(y[i])) : 0;
		if (c1 != c2)
			return c1 < c2;
		if (c1 == 0)
			return false;
	}
}

inline MismatchedCharException::MismatchedCharException(int c, int lower, int upper_, bool matchNot, CharScanner* scanner_)
    : RecognitionException("Mismatched char", scanner_->getFilename(), scanner_->getLine(), scanner_->getColumn()),
      mismatchType(matchNot ? NOT_RANGE : RANGE), foundChar(c), expecting(lower), upper(upper_), scanner(scanner_) {}

inline MismatchedCharException::MismatchedCharException(int c, int expecting_, bool matchNot, CharScanner* scanner_)
    : RecognitionException("Mismatched char", scanner_->getFilename(), scanner_->getLine(), scanner_->getColumn()),
      mismatchType(matchNot ? NOT_CHAR : CHAR), foundChar(c), expecting(expecting_), upper(0), scanner(scanner_) {}

inline MismatchedCharException::MismatchedCharException(int c, BitSet set_, bool matchNot, CharScanner* scanner_)
    : RecognitionException("Mismatched char", scanner_->getFilename(), scanner_->getLine(), scanner_->getColumn()),
      mismatchType(matchNot ? NOT_SET : SET), foundChar(c), expecting(0), upper(0), set(set_), scanner(scanner_) {}

class NoViableAltForCharException : public RecognitionException {
public:
	NoViableAltForCharException(int c, CharScanner* scanner)
	    : RecognitionException("NoViableAlt", scanner->getFilename(), scanner->getLine(), scanner->getColumn()), foundChar(c) {}
	NoViableAltForCharException(int c, const std::string& fileName_, int line_, int column_)
	    : RecognitionException("NoViableAlt", fileName_, line_, column_), foundChar(c) {}
	virtual ~NoViableAltForCharException() throw() {}

	std::string getMessage() const { return std::string("unexpected char: ") + charName(foundChar); }

protected:
	int foundChar;
};

inline void CharScanner::failNoViable() {
	if (guessing > 0) {
		failed = true;
		return;
	}
	throw NoViableAltForCharException(LA(1), getFilename(), getLine(), getColumn());
}

/* Parser */

// the next token of the stream that the selector calls directly, defined with the lexer of that stream
RefToken directNextToken(TokenStream* stream);

class TokenStreamSelector;

class alignas(128) TokenBuffer {
public:
	TokenBuffer(TokenStream& input_);
	virtual ~TokenBuffer() {}

	void reset() {
		nMarkers = 0;
		markerOffset = 0;
		queue.clear();
		la1token = nullptr;
		syncCursor();
	}
	ANTLR_ALWAYS_INLINE int LA(unsigned int i) {
		// the token at LT(1) is cached until the position changes; its type is read each time, since it may change
		if (i == 1 && la1token)
			return la1token->getType();
		if (static_cast<size_t>(filled - current) < i)
			fill(i);
		Token* token = current[i - 1].get();
		if (i == 1)
			la1token = token;
		return token->getType();
	}
	const RefToken& LT(unsigned int i) {
		if (static_cast<size_t>(filled - current) < i)
			fill(i);
		return current[i - 1];
	}
	// the token at LT(1), which is being consumed, moved out when no position is marked, since then the buffer removes
	// it; LA(1) is still read from the token
	RefToken takeLT1() {
		if (filled == current)
			fill(1);
		la1token = current->get();
		if (nMarkers > 0)
			return *current;
		return std::move(*current);
	}
	unsigned int mark() {
		nMarkers++;
		return markerOffset;
	}
	void rewind(unsigned int mark) {
		la1token = nullptr;
		markerOffset = mark;
		nMarkers--;
		current = queue.data() + markerOffset;
	}
	void consume() {
		la1token = nullptr;
		if (nMarkers > 0)
			markerOffset++;
		else
			queue.removeItems(1);
		if (current != filled)
			++current;
	}
	unsigned int entries() const { return static_cast<unsigned int>(filled - current); }
	void setSpace(Token* token) { space = token; }
	Token* la1() const { return la1token; }
	size_t position(unsigned int i) const { return queue.position(markerOffset + i - 1); }
	const RefToken* data() const { return current; }

private:
	void fill(unsigned int amount);
	void attachSpace();

	// the cursor of LT(1) and the end of the tokens in the queue, set again when the queue changes its storage
	void syncCursor() {
		current = queue.data() + markerOffset;
		filled = queue.data() + queue.entries();
	}

protected:
	TokenStream& input;

	// the input when it is a selector of lexers, which is called directly instead of through its virtual call
	TokenStreamSelector* selector;

	// the shared space token of the lexer, kept as a flag of the token after it instead of in the buffer
	Token* space = nullptr;

	unsigned int nMarkers;
	unsigned int markerOffset;
	Token* la1token = nullptr;
	CircularQueue<RefToken> queue;

	// the token at LT(1) and the end of the tokens in the queue, so a lookahead is from the cursor
	RefToken* current = nullptr;
	RefToken* filled = nullptr;

private:
	TokenBuffer(const TokenBuffer& other);
	const TokenBuffer& operator=(const TokenBuffer& other);
};

class alignas(128) ParserInputState {
public:
	ParserInputState(TokenBuffer* in) : filename(), input(in), inputResponsible(true) {}
	ParserInputState(TokenBuffer& in) : filename(""), input(&in), inputResponsible(false) {}
	virtual ~ParserInputState() {
		if (inputResponsible)
			delete input;
	}

	TokenBuffer& getInput() { return *input; }
	void reset() {
		input->reset();
	}

	std::string filename;

private:
	TokenBuffer* input;
	bool inputResponsible;

	ParserInputState(const ParserInputState&);
	ParserInputState& operator=(const ParserInputState&);
};

typedef RefCount<ParserInputState> ParserSharedInputState;

class alignas(128) Parser {
protected:
	Parser(TokenBuffer& input) : inputState(new ParserInputState(input)) {}
	Parser(TokenBuffer* input) : inputState(new ParserInputState(input)) {}
	Parser(const ParserSharedInputState& state) : inputState(state) {}

public:
	virtual ~Parser() {}

	virtual int LA(unsigned int i) = 0;
	virtual const RefToken& LT(unsigned int i) = 0;
	virtual std::string getFilename() const { return inputState->filename; }
	virtual void setFilename(const std::string& f) { inputState->filename = f; }
	virtual void setInputState(ParserSharedInputState state) {
		inputState = state;
		tokens = &inputState->getInput();
	}
	virtual ParserSharedInputState getInputState() const { return inputState; }
	virtual void consume() = 0;
	virtual void consumeUntil(int tokenType) {
		while (LA(1) != Token::EOF_TYPE && LA(1) != tokenType)
			consume();
	}
	virtual void consumeUntil(const BitSet& set) {
		while (LA(1) != Token::EOF_TYPE && !set.member(LA(1)))
			consume();
	}
	virtual void match(int t) {
		if (LA(1) != t)
			throw MismatchedTokenException(getTokenNames(), getNumTokens(), LT(1), t, false, getFilename());
		consume();
	}
	virtual void matchNot(int t) {
		if (LA(1) == t)
			throw MismatchedTokenException(getTokenNames(), getNumTokens(), LT(1), t, true, getFilename());
		consume();
	}
	virtual void match(const BitSet& b) {
		if (!b.member(LA(1)))
			throw MismatchedTokenException(getTokenNames(), getNumTokens(), LT(1), b, false, getFilename());
		consume();
	}

	/*
	 * Generated code reports failures while guessing (syntactic predicates)
	 * by setting failed and returning, instead of throwing an exception.
	 * Outside of guessing, failures throw as usual.
	 */
	bool failed = false;
	/// flag failures outside of guessing too, for rules that handle them with the failed flag
	bool failSoftly = false;

	bool matchOrFail(int t) {
		if (LA(1) == t) {
			consume();
			return true;
		}
		if (guessing > 0 || failSoftly) {
			failed = true;
			return false;
		}
		throw MismatchedTokenException(getTokenNames(), getNumTokens(), LT(1), t, false, getFilename());
	}
	bool matchNotOrFail(int t) {
		if (LA(1) != t) {
			consume();
			return true;
		}
		if (guessing > 0 || failSoftly) {
			failed = true;
			return false;
		}
		throw MismatchedTokenException(getTokenNames(), getNumTokens(), LT(1), t, true, getFilename());
	}
	bool matchOrFail(const BitSet& b) {
		if (b.member(LA(1))) {
			consume();
			return true;
		}
		if (guessing > 0 || failSoftly) {
			failed = true;
			return false;
		}
		throw MismatchedTokenException(getTokenNames(), getNumTokens(), LT(1), b, false, getFilename());
	}
	void failNoViable() {
		if (guessing > 0 || failSoftly) {
			failed = true;
			return;
		}
		throw NoViableAltException(LT(1), getFilename());
	}
	void failSemantic(const char* predicate) {
		if (guessing > 0 || failSoftly) {
			failed = true;
			return;
		}
		throw SemanticException(predicate);
	}
	/// fail the current guess, or throw when not guessing
	void fail() {
		if (guessing > 0 || failSoftly) {
			failed = true;
			return;
		}
		throw RecognitionException();
	}
	/// run code that may fail a guess; false if it failed
	template <class F>
	bool attempt(F f) {
		f();
		if (failed) {
			failed = false;
			return false;
		}
		return true;
	}
	/// for rules called from user code, which expects an exception for a failed guess
	ANTLR_ALWAYS_INLINE void throwIfFailed() {
		if (failed)
			throwFailed();
	}
	/// the exception of throwIfFailed(), apart from its check
	[[noreturn]] ANTLR_NOINLINE void throwFailed() {
		failed = false;
		throw RecognitionException("syntactic predicate failed");
	}

	unsigned int mark() { return tokens->mark(); }
	void rewind(unsigned int pos) { tokens->rewind(pos); }

	/// the token position at the start of the last iteration of a loop, and how many iterations in a row started there
	struct LoopProgress {
		size_t position = SIZE_MAX;
		unsigned int stalls = 0;
	};
	static constexpr unsigned int loopStallLimit = 8;

	/// whether a loop is stuck, called at the start of each iteration
	ANTLR_ALWAYS_INLINE bool loopStalled(LoopProgress& progress, int grammarLine) {
		size_t position = tokens->position(1);
		if (position != progress.position) {
			progress.position = position;
			progress.stalls = 0;
			return false;
		}
		return loopStallTrip(++progress.stalls, grammarLine);
	}
	ANTLR_NOINLINE bool loopStallTrip(unsigned int stalls, int grammarLine) {
		size_t position = tokens->position(1);
		if (position == stallPosition)
			return true;
		if (stalls < loopStallLimit)
			return false;
		stallPosition = position;
		reportLoopStall(grammarLine);
		return true;
	}
	virtual void reportLoopStall(int grammarLine) {
		reportWarning("loop at grammar line " + std::to_string(grammarLine) + " made no progress at input line " +
		              std::to_string(LT(1)->getLine()) + ", column " + std::to_string(LT(1)->getColumn()));
	}

	virtual void recover(const RecognitionException&, const BitSet& tokenSet) {
		consume();
		consumeUntil(tokenSet);
	}
	virtual void reportError(const RecognitionException& ex) { std::cerr << ex.toString().c_str() << std::endl; }
	virtual void reportError(const std::string& s) {
		if (getFilename() == "")
			std::cerr << "error: " << s.c_str() << std::endl;
		else
			std::cerr << getFilename().c_str() << ": error: " << s.c_str() << std::endl;
	}
	virtual void reportWarning(const std::string& s) {
		if (getFilename() == "")
			std::cerr << "warning: " << s.c_str() << std::endl;
		else
			std::cerr << getFilename().c_str() << ": warning: " << s.c_str() << std::endl;
	}
	virtual const char* getTokenName(int num) const = 0;
	virtual const char* const* getTokenNames() const = 0;
	virtual int getNumTokens() const = 0;

protected:
	ParserSharedInputState inputState;

	// the token buffer of the input state, kept so that access does not go through the input state
	TokenBuffer* tokens = &inputState->getInput();

	// the token position of the last loop stall, where any loop that stalls leaves at once
	size_t stallPosition = SIZE_MAX;

public:
	// the depth of guessing (syntactic predicates)
	int guessing = 0;

private:
	Parser(const Parser&);
	const Parser& operator=(const Parser&);
};

class LLkParser : public Parser {
public:
	LLkParser(const ParserSharedInputState& state, int k_) : Parser(state), k(k_) {}
	LLkParser(TokenBuffer& tokenBuf, int k_) : Parser(tokenBuf), k(k_) {}
	LLkParser(TokenStream& lexer, int k_) : Parser(new TokenBuffer(lexer)), k(k_) {}

	virtual void consume() { tokens->consume(); }
	ANTLR_ALWAYS_INLINE int LA(unsigned int i) final { return tokens->LA(i); }
	const RefToken& LT(unsigned int i) final { return tokens->LT(i); }

protected:
	int k;
};

/* Selecting between several lexers */

class TokenStreamSelector : public TokenStream {
protected:
	TokenStream* input;

	struct NamedStream {
		std::string name;
		TokenStream* stream = nullptr;
	};
	static constexpr size_t NAMED_INLINE = 4;
	NamedStream namedInline[NAMED_INLINE];
	size_t namedCount = 0;
	std::vector<NamedStream> namedMore;

	static constexpr size_t STACK_INLINE = 8;
	TokenStream* stackInline[STACK_INLINE];
	size_t stackCount = 0;
	std::vector<TokenStream*> stackMore;

	NamedStream* findStream(std::string_view sname) {
		for (size_t i = 0; i < namedCount; ++i) {
			if (namedInline[i].name == sname)
				return &namedInline[i];
		}
		for (auto& named : namedMore) {
			if (named.name == sname)
				return &named;
		}
		return nullptr;
	}

	TokenStream* direct = nullptr;

public:
	TokenStreamSelector() : input(0) {}
	~TokenStreamSelector() {}

	void addInputStream(TokenStream* stream, const std::string& key) {
		if (NamedStream* named = findStream(key)) {
			named->stream = stream;
		} else if (namedCount < NAMED_INLINE) {
			namedInline[namedCount].name = key;
			namedInline[namedCount].stream = stream;
			++namedCount;
		} else {
			namedMore.push_back({ key, stream });
		}
	}
	TokenStream* getCurrentStream() const { return input; }
	TokenStream* getStream(const std::string& sname) const {
		if (NamedStream* named = const_cast<TokenStreamSelector*>(this)->findStream(sname))
			return named->stream;
		throw std::string("TokenStream ") + sname + " not found";
	}
	// the stream whose tokens are from a direct call instead of the virtual call
	void setDirect(TokenStream* stream) { direct = stream; }
	RefToken nextToken() {
		for (;;) {
			try {
				if (input == direct)
					return directNextToken(input);
				return input->nextToken();
			} catch (TokenStreamRetryException&) {
			}
		}
	}
	TokenStream* pop() {
		TokenStream* stream;
		if (!stackMore.empty()) {
			stream = stackMore.back();
			stackMore.pop_back();
		} else {
			stream = stackInline[--stackCount];
		}
		select(stream);
		return stream;
	}
	void push(TokenStream* stream) {
		pushStream(input);
		select(stream);
	}
	void push(const std::string& sname) {
		pushStream(input);
		select(sname);
	}
	void pushStream(TokenStream* stream) {
		if (stackCount < STACK_INLINE)
			stackInline[stackCount++] = stream;
		else
			stackMore.push_back(stream);
	}
	void retry() { throw TokenStreamRetryException(); }
	void select(TokenStream* stream) { input = stream; }
	void select(const std::string& sname) { input = getStream(sname); }
};

inline TokenBuffer::TokenBuffer(TokenStream& input_)
    : input(input_), selector(dynamic_cast<TokenStreamSelector*>(&input_)), nMarkers(0), markerOffset(0) {}

ANTLR_NOINLINE inline void TokenBuffer::fill(unsigned int amount) {
	while (queue.entries() < amount + markerOffset) {
		queue.append(selector ? selector->TokenStreamSelector::nextToken() : input.nextToken());

		if (queue.back().get() == space)
			attachSpace();
	}
	syncCursor();
}

ANTLR_NOINLINE inline void TokenBuffer::attachSpace() {
	RefToken next = selector ? selector->TokenStreamSelector::nextToken() : input.nextToken();
	if (next.get() == space || next->getType() == Token::EOF_TYPE) {
		queue.append(std::move(next));
		return;
	}
	next->leadingSpace = true;
	queue.back() = std::move(next);
}

} // namespace antlr

#endif /*INC_ANTLRRuntime_hpp_*/
