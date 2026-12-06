// SPDX-License-Identifier: GPL-3.0-only
/**
 * @file WriteQueue.cpp
 *
 * @copyright Copyright (C) 2017-2024 srcML, LLC. (www.srcML.org)
 *
 * This file is part of the srcml command-line client.
 */

#include <WriteQueue.hpp>
#include <srcml_write.hpp>

WriteQueue::WriteQueue(TraceLog& log, const srcml_output_dest& destination, bool ordered)
       : log(log), destination(destination), ordered(ordered), maxposition(0) {

    write_thread = std::thread(&WriteQueue::process, this);

    // the parsed files waiting to be output, for the display of the log
    log.setWaiting([this](std::vector<std::pair<int, std::string>>& files) {
        std::lock_guard<std::mutex> lock(qmutex);
        for (const auto& request : q) {
            if (request && request->status == SRCML_STATUS_OK && request->filename)
                files.emplace_back(request->position, *request->filename);
        }
    });
}

WriteQueue::~WriteQueue() {

    log.setWaiting(nullptr);
}

/* writes out the current srcml */
void WriteQueue::schedule(std::shared_ptr<ParseRequest> prequest) {

    // put the request in the queue
    bool wake = false;
    {
        std::unique_lock<std::mutex> lock(qmutex);

        // with too much waiting for output, the request waits for room, except the request the writer waits for, so
        // the writer always has the next request
        if (pendingBytes >= MAX_PENDING_BYTES && !(ordered && prequest->position == next) && !completed) {
            ++waitingForRoom;
            room.wait(lock, [this, &prequest] {
                return pendingBytes < MAX_PENDING_BYTES || (ordered && prequest->position == next) || completed;
            });
            --waitingForRoom;
        }
        prequest->queuedSize = prequest->buffer.size();
        pendingBytes += prequest->queuedSize;

        // record max position for eos()
        if (prequest->position > maxposition)
            maxposition = prequest->position;

        // the writer waits for the next request in order, so any other one does not wake it
        wake = !ordered || prequest->position == next;

        // put this request into the queue, in its place
        const size_t place = ordered ? static_cast<size_t>(prequest->position - next) : q.size();
        if (place >= q.size())
            q.resize(place + 1);
        q[place] = std::move(prequest);
        ++numArrived;
    }

    // let the write processing know there is something, after the lock, so it does not wake to wait for the lock
    if (wake)
        cv.notify_one();
}

void WriteQueue::stop() {

    {
        std::unique_lock<std::mutex> lock(qmutex);

        completed = true;

        cv.notify_one();
        room.notify_all();
    }

    write_thread.join();
}

void WriteQueue::process() {

    int position = 0;
    while (1) {

        ++position;

        // get a parse request to handle
        std::unique_lock<std::mutex> lock(qmutex);

        next = position;
        while (q.empty() || !q.front()) {
            if (numArrived == 0 && completed)
                return;
            cv.wait(lock);
        }

        // move the request off the queue
        std::shared_ptr<ParseRequest> value(std::move(q.front()));
        q.pop_front();
        --numArrived;

        // room for the requests waiting for it, and for the request the writer waits for next
        pendingBytes -= value->queuedSize;
        next = position + 1;
        if (waitingForRoom > 0)
            room.notify_all();

        // done accessing the queue
        lock.unlock();

        // record real units written
        if (value->status == SRCML_STATUS_OK)
            ++total;

        // finally write it out
        srcml_write_request(std::move(value), log, destination);
    }
}
