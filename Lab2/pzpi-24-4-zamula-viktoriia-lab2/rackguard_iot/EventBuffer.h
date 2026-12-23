#ifndef EVENT_BUFFER_H
#define EVENT_BUFFER_H

#include <stdint.h>
#include <stddef.h>

struct QueuedEvent {
    char eventKey[48];
    char type[20];
    int64_t occurredAtEpoch;
    bool hasValue;
    double value;
    char note[96];
};

// Fixed-capacity FIFO circular buffer for offline event resilience (MF-36).
class EventBuffer {
public:
    static const size_t kCapacity = 64;

    EventBuffer();

    bool push(const char* deviceId,
              const char* type,
              int64_t occurredAtEpoch,
              bool hasValue,
              double value,
              const char* note);

    size_t size() const { return count_; }
    bool isEmpty() const { return count_ == 0; }
    size_t droppedCount() const { return dropped_; }

    // Peeks up to maxItems oldest events in chronological order without removing them.
    size_t peekBatch(QueuedEvent* out, size_t maxItems) const;

    // Removes the oldest n events after confirmed server ingestion.
    void popBatch(size_t n);

    void clear();

private:
    QueuedEvent items_[kCapacity];
    size_t head_;
    size_t count_;
    uint32_t seq_;
    size_t dropped_;
};

#endif  // EVENT_BUFFER_H
