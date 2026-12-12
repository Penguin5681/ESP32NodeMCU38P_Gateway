#include "forest_protocol.h"
#include <string.h>

uint16_t forestCrc16(const uint8_t *data, uint16_t length) {
    uint16_t crc = 0xFFFFU;
    for (uint16_t i = 0; i < length; ++i) {
        crc ^= static_cast<uint16_t>(data[i]) << 8;
        for (uint8_t bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x8000U)
                ? static_cast<uint16_t>((crc << 1) ^ 0x1021U)
                : static_cast<uint16_t>(crc << 1);
        }
    }
    return crc;
}

uint16_t forestReadU16LE(const uint8_t *p) {
    return static_cast<uint16_t>(p[0]) |
           (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t forestReadU32LE(const uint8_t *p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

int16_t forestReadI16LE(const uint8_t *p) {
    return static_cast<int16_t>(forestReadU16LE(p));
}

bool ForestReassembler::wasRecentlyCompleted(uint32_t sequence) const {
    for (uint8_t i = 0; i < FOREST_RECENT_SEQUENCE_COUNT; ++i) {
        if (recentValid_[i] && recentSequences_[i] == sequence) {
            return true;
        }
    }
    return false;
}

void ForestReassembler::rememberCompleted(uint32_t sequence) {
    recentSequences_[recentWriteIndex_] = sequence;
    recentValid_[recentWriteIndex_] = true;
    recentWriteIndex_ = static_cast<uint8_t>(
        (recentWriteIndex_ + 1U) % FOREST_RECENT_SEQUENCE_COUNT);
}

ForestReassembler::Slot *ForestReassembler::findOrAllocate(
    uint32_t sequence, uint16_t frameCrc, uint32_t nowMs) {
    Slot *oldest = &slots_[0];
    for (uint8_t i = 0; i < FOREST_ASSEMBLY_SLOTS; ++i) {
        Slot &slot = slots_[i];
        if (slot.used && slot.sequence == sequence) {
            if (slot.frameCrc != frameCrc) {
                slot = Slot{};
                return nullptr;
            }
            slot.lastSeenMs = nowMs;
            return &slot;
        }
        if (!slot.used || (nowMs - slot.lastSeenMs) > FOREST_ASSEMBLY_TIMEOUT_MS) {
            slot = Slot{};
            slot.used = true;
            slot.sequence = sequence;
            slot.frameCrc = frameCrc;
            slot.lastSeenMs = nowMs;
            return &slot;
        }
        if ((nowMs - slot.lastSeenMs) > (nowMs - oldest->lastSeenMs)) {
            oldest = &slot;
        }
    }

    *oldest = Slot{};
    oldest->used = true;
    oldest->sequence = sequence;
    oldest->frameCrc = frameCrc;
    oldest->lastSeenMs = nowMs;
    return oldest;
}

ForestRxResult ForestReassembler::accept(
    const uint8_t frame[FOREST_FRAME_SIZE], uint32_t nowMs,
    uint8_t completeRecord[FOREST_RECORD_SIZE], uint32_t &sequenceOut) {
    if (frame[0] != 0x46U || frame[1] != 0x4EU ||
        frame[2] != 1U || frame[3] != 1U ||
        frame[8] >= FOREST_FRAGMENT_COUNT || frame[9] != FOREST_FRAGMENT_COUNT) {
        ++badFrameCount_;
        return ForestRxResult::InvalidFrame;
    }

    const uint32_t sequence = forestReadU32LE(&frame[4]);
    const uint16_t frameCrc = forestReadU16LE(&frame[10]);
    sequenceOut = sequence;

    if (wasRecentlyCompleted(sequence)) {
        ++duplicateCount_;
        return ForestRxResult::DuplicateRecord;
    }

    Slot *slot = findOrAllocate(sequence, frameCrc, nowMs);
    if (slot == nullptr) {
        ++badFrameCount_;
        return ForestRxResult::InvalidFrame;
    }

    const uint8_t fragmentIndex = frame[8];
    uint8_t *destination = &slot->record[
        static_cast<uint16_t>(fragmentIndex) * FOREST_FRAGMENT_DATA_SIZE];

    if (slot->fragmentSeen[fragmentIndex]) {
        if (memcmp(destination, &frame[12], FOREST_FRAGMENT_DATA_SIZE) != 0) {
            *slot = Slot{};
            ++badFrameCount_;
            return ForestRxResult::InvalidFrame;
        }
        return ForestRxResult::Incomplete;
    }

    memcpy(destination, &frame[12], FOREST_FRAGMENT_DATA_SIZE);
    slot->fragmentSeen[fragmentIndex] = true;

    if (!slot->fragmentSeen[0] || !slot->fragmentSeen[1]) {
        return ForestRxResult::Incomplete;
    }

    const bool validOuterCrc = forestCrc16(slot->record, FOREST_RECORD_SIZE) == frameCrc;
    const bool validRecordHeader = slot->record[0] == 0x46U &&
                                   slot->record[1] == 0x52U &&
                                   slot->record[2] == 1U;
    const bool validSequence = forestReadU32LE(&slot->record[4]) == sequence;
    const bool validInnerCrc = forestCrc16(slot->record, 36U) ==
                               forestReadU16LE(&slot->record[36]);
    const bool validState = slot->record[39] == 0x7FU || slot->record[39] == 0x3FU;

    if (!validOuterCrc || !validRecordHeader || !validSequence ||
        !validInnerCrc || !validState) {
        *slot = Slot{};
        ++badRecordCount_;
        return ForestRxResult::BadRecord;
    }

    memcpy(completeRecord, slot->record, FOREST_RECORD_SIZE);
    *slot = Slot{};
    rememberCompleted(sequence);
    ++completedCount_;
    return ForestRxResult::Complete;
}
