#pragma once

#include <stdint.h>

static constexpr uint8_t FOREST_FRAME_SIZE = 32;
static constexpr uint8_t FOREST_RECORD_SIZE = 40;
static constexpr uint8_t FOREST_FRAGMENT_DATA_SIZE = 20;
static constexpr uint8_t FOREST_FRAGMENT_COUNT = 2;
static constexpr uint8_t FOREST_ASSEMBLY_SLOTS = 8;
static constexpr uint8_t FOREST_RECENT_SEQUENCE_COUNT = 32;
static constexpr uint32_t FOREST_ASSEMBLY_TIMEOUT_MS = 10000;

enum class ForestRxResult : uint8_t {
    InvalidFrame,
    Incomplete,
    Complete,
    BadRecord,
    DuplicateRecord
};

class ForestReassembler {
public:
    ForestRxResult accept(const uint8_t frame[FOREST_FRAME_SIZE],
                          uint32_t nowMs,
                          uint8_t completeRecord[FOREST_RECORD_SIZE],
                          uint32_t &sequenceOut);

    uint32_t badFrameCount() const { return badFrameCount_; }
    uint32_t badRecordCount() const { return badRecordCount_; }
    uint32_t duplicateCount() const { return duplicateCount_; }
    uint32_t completedCount() const { return completedCount_; }

private:
    struct Slot {
        bool used = false;
        bool fragmentSeen[FOREST_FRAGMENT_COUNT] = {false, false};
        uint32_t sequence = 0;
        uint32_t lastSeenMs = 0;
        uint16_t frameCrc = 0;
        uint8_t record[FOREST_RECORD_SIZE] = {0};
    };

    Slot slots_[FOREST_ASSEMBLY_SLOTS];
    uint32_t recentSequences_[FOREST_RECENT_SEQUENCE_COUNT] = {0};
    bool recentValid_[FOREST_RECENT_SEQUENCE_COUNT] = {false};
    uint8_t recentWriteIndex_ = 0;

    uint32_t badFrameCount_ = 0;
    uint32_t badRecordCount_ = 0;
    uint32_t duplicateCount_ = 0;
    uint32_t completedCount_ = 0;

    Slot *findOrAllocate(uint32_t sequence, uint16_t frameCrc, uint32_t nowMs);
    bool wasRecentlyCompleted(uint32_t sequence) const;
    void rememberCompleted(uint32_t sequence);
};

uint16_t forestCrc16(const uint8_t *data, uint16_t length);
uint16_t forestReadU16LE(const uint8_t *p);
uint32_t forestReadU32LE(const uint8_t *p);
int16_t forestReadI16LE(const uint8_t *p);
