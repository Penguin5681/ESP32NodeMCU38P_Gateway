#include "forest_protocol.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void put16(uint8_t *p, uint16_t v) { p[0] = v & 0xFF; p[1] = v >> 8; }
static void put32(uint8_t *p, uint32_t v) {
    p[0] = v & 0xFF; p[1] = (v >> 8) & 0xFF;
    p[2] = (v >> 16) & 0xFF; p[3] = (v >> 24) & 0xFF;
}

static void makeFrame(const uint8_t record[40], uint8_t index, uint8_t frame[32]) {
    memset(frame, 0, 32);
    frame[0] = 0x46; frame[1] = 0x4E; frame[2] = 1; frame[3] = 1;
    put32(&frame[4], 0x12345678);
    frame[8] = index; frame[9] = 2;
    put16(&frame[10], forestCrc16(record, 40));
    memcpy(&frame[12], &record[index * 20], 20);
}

int main() {
    uint8_t record[40] = {0};
    record[0] = 0x46; record[1] = 0x52; record[2] = 1; record[3] = 0x0F;
    put32(&record[4], 0x12345678);
    put32(&record[8], 2200);
    put16(&record[12], 0x09A4);
    put32(&record[14], 100123);
    put16(&record[18], 0x096A);
    put16(&record[20], 5234);
    put16(&record[22], 3526);
    put16(&record[24], 2841);
    put16(&record[26], 4736);
    put32(&record[28], 2200);
    put32(&record[32], 1);
    put16(&record[36], forestCrc16(record, 36));
    record[38] = 0;
    record[39] = 0x7F;

    uint8_t f0[32], f1[32], output[40];
    makeFrame(record, 0, f0);
    makeFrame(record, 1, f1);

    ForestReassembler receiver;
    uint32_t seq = 0;
    assert(receiver.accept(f1, 10, output, seq) == ForestRxResult::Incomplete);
    assert(receiver.accept(f0, 11, output, seq) == ForestRxResult::Complete);
    assert(seq == 0x12345678);
    assert(memcmp(record, output, 40) == 0);
    assert(receiver.accept(f0, 12, output, seq) == ForestRxResult::DuplicateRecord);

    // A damaged frame must fail the record-level validation.
    f1[12] ^= 0x01;
    ForestReassembler damaged;
    assert(damaged.accept(f0, 20, output, seq) == ForestRxResult::Incomplete);
    assert(damaged.accept(f1, 21, output, seq) == ForestRxResult::BadRecord);

    puts("ForestNode receiver protocol tests passed");
    return 0;
}
