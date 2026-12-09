// SPDX-License-Identifier: GPL-3.0-only
/**
 * @file ParseQueue.hpp
 *
 * @copyright Copyright (C) 2014-2024 srcML, LLC. (www.srcML.org)
 *
 * This file is part of the srcml command-line client.
 */

#ifndef PARSE_QUEUE_HPP
#define PARSE_QUEUE_HPP

#include <ParseRequest.hpp>
#include <WriteQueue.hpp>
#include <ctpl_stl.h>
#include <srcml_consume.hpp>
#include <srcml_utilities.hpp>
#include <atomic>
#include <condition_variable>
#include <mutex>

class ParseQueue {
public:

    ParseQueue(int max_threads, WriteQueue* write_queue)
        : maxThreads(max_threads), wqueue(write_queue) {}

    inline void schedule(std::shared_ptr<ParseRequest> pvalue) {

        pvalue->position = ++counter;

        // error passthrough to output for proper output in trace
        if (pvalue->status) {
            pvalue->unit = 0;
            wqueue->schedule(pvalue);
            return;
        }

        // limit how far input reads ahead of parsing to reduce memory usage
        const size_t size = pvalue->buffer.size();
        {
            std::unique_lock<std::mutex> lock(mutex);
            if (!hasRoom()) {
                // wait until well below the limit to avoid waking per request
                waiting = true;
                space.wait(lock, [this] { return canResume(); });
                waiting = false;
            }
            ++pending;
            pendingBytes += size;
        }

        // a parse thread is started only when there is none free for the request
        if (pool.n_idle() == 0 && pool.size() < maxThreads)
            pool.resize(pool.size() + 1);

        pool.push([this, size](int id, std::shared_ptr<ParseRequest> request, WriteQueue* queue) {
            srcml_consume(id, request, queue);

            bool wake = false;
            {
                std::lock_guard<std::mutex> lock(mutex);
                --pending;
                pendingBytes -= size;
                wake = waiting && canResume();
            }
            if (wake)
                space.notify_one();
        }, pvalue, wqueue);
    }

    inline void wait() {

        pool.stop(true);
    }

private:
    // maximum number of parsing requests queued ahead of the parse threads
    static constexpr int MAX_PENDING_COUNT = 4096;

    // maximum total bytes of input buffers queued ahead of the parse threads
    static constexpr size_t MAX_PENDING_BYTES = 64 * 1024 * 1024;

    int pending = 0;
    size_t pendingBytes = 0;
    bool waiting = false;

    bool hasRoom() const {
        return pending < MAX_PENDING_COUNT && pendingBytes < MAX_PENDING_BYTES;
    }

    bool canResume() const {
        return pending < MAX_PENDING_COUNT * 3 / 4 && pendingBytes < MAX_PENDING_BYTES * 3 / 4;
    }
    std::mutex mutex;
    std::condition_variable space;

    ctpl::thread_pool pool;
    int maxThreads = 0;
    WriteQueue* wqueue = nullptr;
    std::atomic<int> counter = 0;
};

#endif
