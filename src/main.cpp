#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <RF24.h>
#include <RTClib.h>
#include <stdio.h>
#include <string.h>

#include "forest_protocol.h"

// Gateway wiring confirmed from the Vero-board map and ESP32 38-pin pinout.
static constexpr uint8_t NRF_CE_PIN   = 4;
static constexpr uint8_t NRF_CSN_PIN  = 5;
static constexpr uint8_t NRF_SCK_PIN  = 18;
static constexpr uint8_t NRF_MISO_PIN = 19;
static constexpr uint8_t NRF_MOSI_PIN = 23;
static constexpr uint8_t RTC_SDA_PIN  = 21;
static constexpr uint8_t RTC_SCL_PIN  = 22;

static constexpr uint8_t NRF_CHANNEL = 76;
static constexpr uint32_t SERIAL_BAUD = 115200;
static const uint8_t NRF_ADDRESS[5] = {'F', 'N', 'O', 'D', '1'};

RF24 radio(NRF_CE_PIN, NRF_CSN_PIN);
RTC_DS3231 rtc;
ForestReassembler reassembler;

bool radioReady = false;
bool rtcReady = false;
bool rtcTimeTrusted = false;
uint32_t radioFrameCount = 0;
uint32_t lastStatsPrintMs = 0;

static void printJsonTimestamp() {
    if (!rtcReady || !rtcTimeTrusted) {
        Serial.print(F("null"));
        return;
    }

    const DateTime now = rtc.now();
    if (!now.isValid()) {
        Serial.print(F("null"));
        return;
    }

    char timestamp[24];
    snprintf(timestamp, sizeof(timestamp), "%04u-%02u-%02uT%02u:%02u:%02u",
             now.year(), now.month(), now.day(),
             now.hour(), now.minute(), now.second());
    Serial.print('"');
    Serial.print(timestamp);
    Serial.print('"');
}

static void printNullableFixed(const char *key, bool valid, int32_t value,
                               uint32_t divisor, uint8_t decimals) {
    Serial.print('"');
    Serial.print(key);
    Serial.print(F("\":"));
    if (!valid) {
        Serial.print(F("null"));
        return;
    }
    Serial.print(static_cast<double>(value) / static_cast<double>(divisor), decimals);
}

static void printReceivedRecord(const uint8_t *record, uint32_t sequence) {
    const uint8_t flags = record[3];
    const bool bmpValid = (flags & (1U << 0)) != 0;
    const bool dhtValid = (flags & (1U << 1)) != 0;
    const bool mqValid  = (flags & (1U << 2)) != 0;
    const bool mqPreheatComplete = (flags & (1U << 3)) != 0;

    const int16_t bmpTempCenti = forestReadI16LE(&record[12]);
    const uint32_t pressurePa = forestReadU32LE(&record[14]);
    const int16_t dhtTempCenti = forestReadI16LE(&record[18]);
    const uint16_t humidityCenti = forestReadU16LE(&record[20]);
    const uint16_t mqRaw = forestReadU16LE(&record[22]);
    const uint16_t mqAdcMv = forestReadU16LE(&record[24]);
    const uint16_t mqModuleMv = forestReadU16LE(&record[26]);
    const uint32_t mqWarmupSeconds = forestReadU32LE(&record[28]);
    const uint32_t sampleSequence = forestReadU32LE(&record[32]);
    const uint32_t nodeUptimeMs = forestReadU32LE(&record[8]);

    Serial.print(F("{\"type\":\"forestnode_record\",\"gateway_time\":"));
    printJsonTimestamp();
    Serial.print(F(",\"record_sequence\":"));
    Serial.print(sequence);
    Serial.print(F(",\"node_uptime_ms\":"));
    Serial.print(nodeUptimeMs);
    Serial.print(F(",\"sample_sequence\":"));
    Serial.print(sampleSequence);

    Serial.print(F(",\"bmp280\":{\"valid\":"));
    Serial.print(bmpValid ? F("true") : F("false"));
    Serial.print(F(","));
    printNullableFixed("temperature_c", bmpValid, bmpTempCenti, 100U, 2);
    Serial.print(F(",\"pressure_pa\":"));
    if (bmpValid) Serial.print(pressurePa); else Serial.print(F("null"));
    Serial.print(F("}"));

    Serial.print(F(",\"dht22\":{\"valid\":"));
    Serial.print(dhtValid ? F("true") : F("false"));
    Serial.print(F(","));
    printNullableFixed("temperature_c", dhtValid, dhtTempCenti, 100U, 2);
    Serial.print(F(","));
    printNullableFixed("humidity_percent", dhtValid, humidityCenti, 100U, 2);
    Serial.print(F("}"));

    Serial.print(F(",\"mq135\":{\"valid\":"));
    Serial.print(mqValid ? F("true") : F("false"));
    Serial.print(F(",\"preheat_complete\":"));
    Serial.print(mqPreheatComplete ? F("true") : F("false"));
    Serial.print(F(",\"raw_adc\":"));
    if (mqValid) Serial.print(mqRaw); else Serial.print(F("null"));
    Serial.print(F(",\"adc_pin_mv\":"));
    if (mqValid) Serial.print(mqAdcMv); else Serial.print(F("null"));
    Serial.print(F(",\"module_output_mv\":"));
    if (mqValid) Serial.print(mqModuleMv); else Serial.print(F("null"));
    Serial.print(F(",\"warmup_elapsed_s\":"));
    if (mqValid) Serial.print(mqWarmupSeconds); else Serial.print(F("null"));
    Serial.print(F("}}\n"));
}

static void handleSerialCommands() {
    static char line[64];
    static uint8_t length = 0;

    while (Serial.available() > 0) {
        const char ch = static_cast<char>(Serial.read());
        if (ch == '\r') continue;
        if (ch != '\n') {
            if (length < sizeof(line) - 1U) line[length++] = ch;
            else length = 0;
            continue;
        }

        line[length] = '\0';
        length = 0;

        if (strncmp(line, "TIME=", 5) == 0) {
            int year, month, day, hour, minute, second;
            const int parsed = sscanf(line + 5, "%d-%d-%d %d:%d:%d",
                                      &year, &month, &day,
                                      &hour, &minute, &second);
            if (rtcReady && parsed == 6) {
                const DateTime candidate(year, month, day, hour, minute, second);
                if (candidate.isValid()) {
                    rtc.adjust(candidate);
                    rtcTimeTrusted = true;
                    Serial.println(F("{\"type\":\"status\",\"rtc\":\"time_set\"}"));
                } else {
                    Serial.println(F("{\"type\":\"error\",\"message\":\"invalid_time\"}"));
                }
            } else {
                Serial.println(F("{\"type\":\"error\",\"message\":\"rtc_unavailable_or_bad_time_format\"}"));
            }
        } else if (line[0] != '\0') {
            Serial.println(F("{\"type\":\"help\",\"command\":\"TIME=YYYY-MM-DD HH:MM:SS\"}"));
        }
    }
}

static void printStatusLine() {
    Serial.print(F("{\"type\":\"status\",\"radio_ready\":"));
    Serial.print(radioReady ? F("true") : F("false"));
    Serial.print(F(",\"rtc_ready\":"));
    Serial.print(rtcReady ? F("true") : F("false"));
    Serial.print(F(",\"rtc_time_trusted\":"));
    Serial.print(rtcTimeTrusted ? F("true") : F("false"));
    Serial.print(F(",\"radio_frames\":"));
    Serial.print(radioFrameCount);
    Serial.print(F(",\"records_completed\":"));
    Serial.print(reassembler.completedCount());
    Serial.print(F(",\"bad_frames\":"));
    Serial.print(reassembler.badFrameCount());
    Serial.print(F(",\"bad_records\":"));
    Serial.print(reassembler.badRecordCount());
    Serial.print(F(",\"duplicate_records\":"));
    Serial.print(reassembler.duplicateCount());
    Serial.println('}');
}

void setup() {
    Serial.begin(SERIAL_BAUD);
    delay(300);
    Serial.println();
    Serial.println(F("{\"type\":\"boot\",\"device\":\"ForestNode ESP32 Gateway\"}"));

    Wire.begin(RTC_SDA_PIN, RTC_SCL_PIN);
    rtcReady = rtc.begin();
    if (rtcReady) {
        if (rtc.lostPower()) {
            rtcTimeTrusted = false;
            Serial.println(F("{\"type\":\"warning\",\"message\":\"DS3231 lost power; set time using TIME=YYYY-MM-DD HH:MM:SS\"}"));
        } else {
            rtcTimeTrusted = true;
            Serial.println(F("{\"type\":\"status\",\"rtc\":\"ready\"}"));
        }
    } else {
        Serial.println(F("{\"type\":\"warning\",\"message\":\"DS3231 not detected; records will have null gateway_time\"}"));
    }

    SPI.begin(NRF_SCK_PIN, NRF_MISO_PIN, NRF_MOSI_PIN, NRF_CSN_PIN);
    radioReady = radio.begin();
    if (radioReady) {
        radio.setAddressWidth(5);
        radio.setChannel(NRF_CHANNEL);
        radio.setDataRate(RF24_1MBPS);
        radio.setCRCLength(RF24_CRC_8);
        radio.setAutoAck(false);
        radio.disableDynamicPayloads();
        radio.setPayloadSize(FOREST_FRAME_SIZE);
        radio.openReadingPipe(1, NRF_ADDRESS);
        radio.startListening();
        Serial.println(F("{\"type\":\"status\",\"radio\":\"listening\",\"channel\":76,\"rate_mbps\":1,\"address\":\"FNOD1\",\"payload_bytes\":32,\"hardware_crc_bits\":8}"));
    } else {
        Serial.println(F("{\"type\":\"error\",\"message\":\"nRF24 not detected; check 3V3, GND, CE, CSN and SPI wiring\"}"));
    }

    Serial.println(F("{\"type\":\"status\",\"logging\":\"JSON Lines on USB serial\",\"baud\":115200}"));
}

void loop() {
    handleSerialCommands();

    if (radioReady) {
        while (radio.available()) {
            uint8_t frame[FOREST_FRAME_SIZE] = {0};
            radio.read(frame, sizeof(frame));
            ++radioFrameCount;

            uint8_t record[FOREST_RECORD_SIZE] = {0};
            uint32_t sequence = 0;
            const ForestRxResult result = reassembler.accept(
                frame, millis(), record, sequence);

            if (result == ForestRxResult::Complete) {
                printReceivedRecord(record, sequence);
            }
        }
    }

    const uint32_t now = millis();
    if (now - lastStatsPrintMs >= 10000U) {
        lastStatsPrintMs = now;
        printStatusLine();
    }
}
