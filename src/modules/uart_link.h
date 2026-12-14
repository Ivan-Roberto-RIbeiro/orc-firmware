/* SPDX-License-Identifier: LicenseRef-Nordic-5-Clause */
#ifndef UART_LINK_H_
#define UART_LINK_H_

#include <stdint.h>
#include <zephyr/sys/util.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * ORC UART test mode, protocol v2 (see docs/uart-test-mode.md).
 *
 * Frame (little endian):
 *   "OUT1" | kind u8 | request u16 | length u16 | payload[length] | crc32 u32
 * crc32 = IEEE 802.3 (zlib.crc32) over magic..payload.
 *
 * Host -> DK requests (payload <= 32 bytes). Each is answered with kind | 0x80,
 * the same request id and payload = status i16 (0 or -errno) + data:
 */
#define UART_LINK_MAGIC "OUT1"
/* v2: wire v6 telemetry (self-describing, bit-packed, LZ4) and CONFIG requests. */
#define UART_LINK_PROTOCOL_VERSION 2

#define UART_CMD_HELLO 0x01          /* -> "ORC-UART" + version byte */
#define UART_CMD_CONTROL_WRITE 0x03  /* [0x01] START, [0x02] STOP, [0x03, profile] */
#define UART_CMD_CONTROL_READ 0x04   /* -> 20 bytes: GATT control layout, [4]=6, [10]=mic bits */
#define UART_CMD_DISCONNECT 0x05     /* STOP; the sensor configuration is kept */
#define UART_CMD_FEATURES_READ 0x06  /* -> 8 bytes, same as GATT features read */
#define UART_CMD_SETTINGS_READ 0x07  /* -> 12 bytes, same as GATT settings read */
#define UART_CMD_SETTINGS_WRITE 0x08 /* 8 bytes, same as GATT settings write */
#define UART_CMD_DIAG_READ 0x09      /* -> latest DIAG payload */
#define UART_CMD_PING 0x0A           /* keepalive for the link watchdog */
#define UART_CMD_CONFIG_READ 0x0B    /* -> 16 bytes sensor config v1 (orc_profile.h) */
#define UART_CMD_SEMG_FILTER_READ 0x0D  /* -> 6 bytes sEMG filter v1 */
#define UART_CMD_SEMG_FILTER_WRITE 0x0E /* 6 bytes -> confirmed 6 bytes; allowed while streaming:
                                         * version=1, flags (bit0 band-pass, bit1 60 Hz notch),
                                         * low_hz u16 LE, high_hz u16 LE */
#define UART_CMD_SEMG_GATE_READ 0x0F  /* -> 4 bytes sEMG RMS gate v1 */
#define UART_CMD_SEMG_GATE_WRITE 0x10 /* 4 bytes -> confirmed 4 bytes; allowed while streaming:
                                       * version=1, flags (bit0 enabled), threshold u16 LE
                                       * (PCM16 RMS after the gain, 1..32767) */
#define UART_CMD_CONFIG_WRITE 0x0C   /* 16 bytes -> confirmed 16 bytes; -EBUSY while streaming
                                      * unless only gains changed */

/* DK -> host unsolicited frames (request = 0). */
#define UART_EVT_TELEMETRY 0x90 /* wire v6 sensor packet (32 B header + 8 B layout + blocks) */
#define UART_EVT_DIAG 0x92      /* per-sensor/per-channel status, see below */

/* DIAG v2 = the 72 bytes of v1 unchanged (rx_errors at 68 is still the total) plus six u32
 * link counters at 72..95 that split host -> DK losses: UARTE overrun, other line errors
 * (framing/parity/break), CRC, format, RX ring overflow, and raw bytes received. */
#define UART_LINK_DIAG_VERSION 2
#define UART_LINK_DIAG_SIZE 96

/* DIAG flags (byte 1, same in v1 and v2). */
#define UART_DIAG_STREAMING BIT(0)
#define UART_DIAG_PRECISION BIT(1)
#define UART_DIAG_CODEC_READY BIT(2)
#define UART_DIAG_SEMG_READY BIT(3)
#define UART_DIAG_SEMG_RUNNING BIT(4)
#define UART_DIAG_IMU_PRESENT BIT(5)
#define UART_DIAG_IMU_VALID BIT(6)
#define UART_DIAG_SEMG_SIMULATED BIT(7)

/** Configure the UART, start the RX/TX threads. Call after sensor_hub_init(). */
int uart_link_init(void);

#ifdef __cplusplus
}
#endif

#endif /* UART_LINK_H_ */
