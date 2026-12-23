#include "EventBuffer.h"

#include <stdio.h>
#include <string.h>

EventBuffer::EventBuffer() : head_(0), count_(0), seq_(0), dropped_(0) {}

bool EventBuffer::push(const char* deviceId,
                       const char* type,
                       int64_t occurredAtEpoch,
                       bool hasValue,
                       double value,
                       const char* note) {
    if (type == nullptr || type[0] == '\0') {
        return false;
    }

    size_t insertIdx;
    if (count_ == kCapacity) {
        // Overwrite oldest item when buffer is full.
        insertIdx = head_;
        head_ = (head_ + 1) % kCapacity;
        dropped_++;
    } else {
        insertIdx = (head_ + count_) % kCapacity;
        count_++;
    }

    seq_++;
    QueuedEvent& ev = items_[insertIdx];
    const char* safeDev = (deviceId != nullptr && deviceId[0] != '\0') ? deviceId : "esp32";
    snprintf(ev.eventKey, sizeof(ev.eventKey), "%s-%lld-%lu",
             safeDev,
             static_cast<long long>(occurredAtEpoch),
             static_cast<unsigned long>(seq_));
    strncpy(ev.type, type, sizeof(ev.type) - 1);
    ev.type[sizeof(ev.type) - 1] = '\0';

    ev.occurredAtEpoch = occurredAtEpoch;
    ev.hasValue = hasValue;
    ev.value = value;

    if (note != nullptr) {
        strncpy(ev.note, note, sizeof(ev.note) - 1);
        ev.note[sizeof(ev.note) - 1] = '\0';
    } else {
        ev.note[0] = '\0';
    }
    return true;
}

size_t EventBuffer::peekBatch(QueuedEvent* out, size_t maxItems) const {
    if (out == nullptr || maxItems == 0 || count_ == 0) {
        return 0;
    }
    size_t toCopy = count_ < maxItems ? count_ : maxItems;
    for (size_t i = 0; i < toCopy; ++i) {
        out[i] = items_[(head_ + i) % kCapacity];
    }
    return toCopy;
}

void EventBuffer::popBatch(size_t n) {
    if (n >= count_) {
        head_ = 0;
        count_ = 0;
        return;
    }
    head_ = (head_ + n) % kCapacity;
    count_ -= n;
}

void EventBuffer::clear() {
    head_ = 0;
    count_ = 0;
    dropped_ = 0;
}
