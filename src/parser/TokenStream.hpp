// SPDX-License-Identifier: GPL-3.0-only
/**
 * @file TokenStream.hpp
 *
 * @copyright Copyright (C) 2004-2024 srcML, LLC. (www.srcML.org)
 *
 * This file is part of the srcML Toolkit.
 *
 * Adds stream parsing capabilities to a Parser class.
 *
 * Fundamentally it provides a nextToken method so that another Parser
 * can use this as a TokenStream.
 *
 * A new class is created with the template parameter Base and
 * TokenStream as base classes.  This allows other Parsers to use it as
 * a TokenStream in their constructor.
 *
 * It also implements the TokenStream nextToken method and provides
 * pushToken methods to fill the token buffer.
 *
 * Parser grammars that use this class must also inherit from TokenParser.hpp
 */

#ifndef INCLUDED_SRCMLTOKENSTREAM_HPP
#define INCLUDED_SRCMLTOKENSTREAM_HPP

#include <ANTLRRuntime.hpp>
#include <queue>
#include <vector>
#include <iterator>
#include <new>

/**
 * TokenVector
 *
 * A buffer of tokens with the operations of std::vector used for buffering output tokens, which can also be emptied
 * without its destructors when the tokens were already released.
 */
class TokenVector {
public:
    using value_type = antlr::RefToken;
    using iterator = antlr::RefToken*;
    using const_iterator = const antlr::RefToken*;
    using reverse_iterator = std::reverse_iterator<iterator>;

    TokenVector() = default;
    TokenVector(const TokenVector&) = delete;
    TokenVector& operator=(const TokenVector&) = delete;
    ~TokenVector() {
        clear();
        Spare::give(storage, capacity);
    }

    iterator begin() { return storage; }
    iterator end() { return storage + count; }
    const_iterator begin() const { return storage; }
    const_iterator end() const { return storage + count; }
    reverse_iterator rbegin() { return reverse_iterator(end()); }
    reverse_iterator rend() { return reverse_iterator(begin()); }

    size_t size() const { return count; }
    bool empty() const { return count == 0; }
    bool full() const { return count == capacity; }
    bool hasRoom(size_t n) const { return capacity - count >= n; }

    ANTLR_ALWAYS_INLINE void emplace_back_fitting(const antlr::RefToken& token) {
        ::new (storage + count) antlr::RefToken(token);
        ++count;
    }

    // the tokens of other moved to the end, where they fit, as hasRoom() found, so there is no check for growing
    ANTLR_ALWAYS_INLINE void appendMovedFitting(TokenVector& other) {
#if defined(__clang__)
#pragma clang loop vectorize(disable) unroll(disable)
#endif
        for (auto& token : other) {
            ::new (storage + count) antlr::RefToken(std::move(token));
            ++count;
        }
        other.clearReleased();
    }

    ANTLR_ALWAYS_INLINE void appendMoved(TokenVector& other) {
        if (other.empty())
            return;
        if (count + other.count > capacity)
            grow(count + other.count);
#if defined(__clang__)
#pragma clang loop vectorize(disable) unroll(disable)
#endif
        for (auto& token : other) {
            ::new (storage + count) antlr::RefToken(std::move(token));
            ++count;
        }
        other.clearReleased();
    }

    antlr::RefToken& operator[](size_t pos) { return storage[pos]; }
    antlr::RefToken& back() { return storage[count - 1]; }

    template <class... Args>
    ANTLR_ALWAYS_INLINE antlr::RefToken& emplace_back(Args&&... args) {
        if (count == capacity)
            grow(count + 1);
        ::new (storage + count) antlr::RefToken(std::forward<Args>(args)...);
        return storage[count++];
    }

    template <class It>
    void insert(iterator, It first, It last) {
        const size_t n = static_cast<size_t>(std::distance(first, last));
        if (count + n > capacity)
            grow(count + n);
        for (; first != last; ++first)
            ::new (storage + count++) antlr::RefToken(*first);
    }

    void erase(iterator first, iterator last) {
        iterator out = first;
        for (iterator in = last; in != end(); ++in, ++out)
            *out = std::move(*in);
        for (iterator p = out; p != end(); ++p)
            p->~TokenRefCount();
        count = static_cast<size_t>(out - storage);
    }

    void clear() {
        for (auto& token : *this)
            token.~TokenRefCount();
        count = 0;
    }

    void clearReleased() {
        count = 0;
    }

    void swap(TokenVector& other) {
        std::swap(storage, other.storage);
        std::swap(count, other.count);
        std::swap(capacity, other.capacity);
    }

private:
    struct Spare {
        struct Block {
            antlr::RefToken* storage = nullptr;
            size_t capacity = 0;
        };
        Block blocks[4];

        ~Spare() {
            for (auto& block : blocks)
                ::operator delete(block.storage);
        }

        static Spare& kept() {
            static thread_local Spare spare;
            return spare;
        }

        static Block take() {
            Block* largest = kept().blocks;
            for (auto& block : kept().blocks)
                if (block.capacity > largest->capacity)
                    largest = &block;
            Block taken = *largest;
            *largest = Block();
            return taken;
        }

        static void give(antlr::RefToken* storage, size_t capacity) {
            Block* smallest = kept().blocks;
            for (auto& block : kept().blocks)
                if (block.capacity < smallest->capacity)
                    smallest = &block;
            if (capacity <= smallest->capacity) {
                ::operator delete(storage);
                return;
            }
            ::operator delete(smallest->storage);
            *smallest = Block{ storage, capacity };
        }
    };

    ANTLR_NOINLINE void grow(size_t needed) {

        if (!storage) {
            const Spare::Block block = Spare::take();
            if (block.capacity >= needed) {
                storage = block.storage;
                capacity = block.capacity;
                return;
            }
            Spare::give(block.storage, block.capacity);
        }

        size_t larger = capacity ? capacity * 2 : 64;
        if (larger < needed)
            larger = needed;
        auto moved = static_cast<antlr::RefToken*>(::operator new(larger * sizeof(antlr::RefToken)));
        for (size_t i = 0; i < count; ++i) {
            ::new (moved + i) antlr::RefToken(std::move(storage[i]));
            storage[i].~TokenRefCount();
        }
        ::operator delete(storage);
        storage = moved;
        capacity = larger;
    }

    antlr::RefToken* storage = nullptr;
    size_t count = 0;
    size_t capacity = 0;
};

/**
 * TokenStream
 *
 * Class for a token stream.
 */
class TokenStream {

public:

    /** abstract method for getting next token */
    virtual const antlr::RefToken& nextToken() = 0;

    /** abstract method for getting the current token buffer for elements */
    virtual TokenVector* getOutputBuffer() = 0;

    /** the next tokens in order, which the next call replaces, or null if the tokens are only one at a time */
    virtual TokenVector* nextTokens() { return nullptr; }

    /**
     * ~TokenStream
     *
     * Destructor.
     */
    virtual ~TokenStream() {}

};

#endif
