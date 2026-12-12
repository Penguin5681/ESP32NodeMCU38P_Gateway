# ForestNode ESP32 Gateway — real-time receiver

This is the first-stage gateway firmware. It receives the existing STM32 ForestNode radio packets, reassembles each 40-byte record from two 32-byte nRF24L01 payloads, validates both CRC layers, and prints each valid record as one JSON Lines object over USB serial.

No GSM, Wi-Fi, cloud upload, SD card, or application-level ACK is implemented in this stage.

## Confirmed wiring

### nRF24L01

| nRF24L01 | ESP32 |
|---|---:|
| CE | GPIO4 |
| CSN | GPIO5 |
| SCK | GPIO18 |
| MISO | GPIO19 |
| MOSI | GPIO23 |
| VCC | 3.3V |
| GND | GND |

### DS3231

| DS3231 | ESP32 |
|---|---:|
| SDA | GPIO21 |
| SCL | GPIO22 |
| VCC | 3.3V |
| GND | GND |

A7670C UART wires are deliberately unused by this firmware.

## Radio compatibility with the current STM32 transmitter

These settings match the current ForestNode transmitter source:

- Channel 76
- 1 Mbps air data rate
- 5-byte address `FNOD1`
- Fixed 32-byte payloads; dynamic payloads disabled
- 8-bit nRF24 hardware CRC
- Auto-ack disabled
- Each 40-byte flash record sent as two fragments

Each frame contains `FN` magic, protocol version, message type, record sequence, fragment index/count, CRC16 of the complete 40-byte record, and 20 bytes of record data.

The receiver reassembles by record sequence, accepts fragment order 0/1 or 1/0, tolerates identical repeated fragments, rejects malformed frames, checks the outer 40-byte CRC16, checks the record's internal CRC16 over bytes 0–35, checks the record sequence, and suppresses recently completed duplicate sequence numbers in RAM.

## Build and upload with PlatformIO

1. Open this folder in VS Code with the PlatformIO extension, or use the PlatformIO CLI.
2. Connect the ESP32 over USB.
3. Build and upload:

   ```bash
   pio run
   pio run -t upload
   pio device monitor -b 115200
   ```

The project targets the common 38-pin ESP32 DevKit (`esp32dev`). If PlatformIO does not detect the port automatically, set `upload_port` and `monitor_port` in `platformio.ini` to the correct `/dev/ttyUSB*` or `/dev/ttyACM*` device.

## Set the DS3231 time

If the DS3231 reports that it lost power, the gateway will not invent a timestamp. Open the serial monitor at 115200 baud and send a line such as:

```text
TIME=2026-12-12 18:00:00
```

Use the actual local date and time when setting it. The command sets the DS3231 and timestamps subsequent received records. The DS3231 stores the wall-clock value as supplied; this firmware does not apply a timezone conversion.

## Output

Each completed record is emitted as one JSON Lines record. Example shape:

```json
{"type":"forestnode_record","gateway_time":"2026-12-12T18:00:02","record_sequence":17,"node_uptime_ms":37400,"sample_sequence":17,"bmp280":{"valid":true,"temperature_c":24.31,"pressure_pa":100812},"dht22":{"valid":true,"temperature_c":24.10,"humidity_percent":51.20},"mq135":{"valid":true,"preheat_complete":false,"raw_adc":3526,"adc_pin_mv":2841,"module_output_mv":4736,"warmup_elapsed_s":37}}
```

Values above are illustrative only. Actual values come from received records. Invalid sensors are represented as `null` for their measurements and `valid:false`.

Status objects are also printed periodically with frame, completion, malformed-packet, CRC-failure, and duplicate counters.

## What “logging” means in this first stage

The current firmware logs to the USB serial stream in real time. It does not yet write records to persistent gateway storage. To retain a session on the connected computer, capture the serial monitor output to a file. For long-term standalone storage, add an SD card or a deliberate LittleFS/flash retention policy later.

## Important reliability limitation

The current STM32 transmitter has auto-ack disabled and marks records sent after the radio's TX_DS event. This ESP32 receiver does not yet send application-level acknowledgements. Therefore, this milestone demonstrates one-way reception and real-time logging, not guaranteed end-to-end delivery. Add receiver acknowledgements before relying on it for unattended data collection.
