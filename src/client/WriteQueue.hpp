// SPDX-License-Identifier: GPL-3.0-only
/**
 * @file WriteQueue.hpp
 *
 * @copyright Copyright (C) 2014-2024 srcML, LLC. (www.srcML.org)
 *
 * This file is part of the srcml command-line client.
 */

#ifndef WRITE_QUEUE_HPP
#define WRITE_QUEUE_HPP

#include <srcml.h>
#include <ParseRequest.hpp>
#include <mutex>
#include <condition_variable>
#include <deque>
#include <thread>
#include <TraceLog.hpp>
#include <srcml_input_src.hpp>

class WriteQueue {

public:
    WriteQueue(TraceLog& log, const srcml_output_dest& destination, bool ordered = true);
    ~WriteQueue();

    // writes out the current srcml
    void schedule(std::shared_ptr<ParseRequest> pvalue);

    // stop the write process, allowing it to finish up
    void stop();

    // actual process
    void process();

    // number of units writtent
    int numWritten() const { return total; }

public:
    TraceLog& log;
    const srcml_output_dest& destination;
    bool ordered;
    std::thread write_thread;
    int maxposition;
    // the requests, starting with the one the writer is waiting for, where one that has not arrived is null
    std::deque<std::shared_ptr<ParseRequest>> q;
    size_t numArrived = 0;
    std::mutex qmutex;
    std::condition_variable cv;
    int total = 0;
    bool completed = false;

    // the position of the request the writer is waiting for, so only that request wakes it
    int next = 1;

    // the requests waiting for output, by their source size, which is limited, so a slow output does not hold all of
    // the parsed units in memory
    static constexpr size_t MAX_PENDING_BYTES = 64 * 1024 * 1024;
    size_t pendingBytes = 0;
    int waitingForRoom = 0;
    std::condition_variable room;
};

#endif
