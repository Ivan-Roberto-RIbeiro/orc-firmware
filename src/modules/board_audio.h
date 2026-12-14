#ifndef BOARD_AUDIO_H
#define BOARD_AUDIO_H

#include "orc_profile.h"
#include <stdbool.h>
#include <stdint.h>
#include <zephyr/kernel.h>

#define BOARD_AUDIO_BLOCK_SAMPLES ORC_MIC_SAMPLES

struct board_audio_block {
  uint32_t generation;
  int16_t samples[BOARD_AUDIO_BLOCK_SAMPLES];
};

/** Initialize LINE IN (CS47L63 + I2S) and, with CONFIG_ORC_LINE_IN_SEMG, the PDM microphone (PDM0). Returns 0 or negative errno. */
int board_audio_init(void);

/** Latest filtered PCM sample at the active rate; not a streaming interface. */
int16_t board_audio_get_latest_sample(void);

/** True when capture is initialized and no I2S buffer error was detected. */
bool board_audio_is_ready(void);

/** Schedule a fresh capture epoch; bit 0 of generation identifies the profile.
 * Thread context; serialized by Sensor Hub. Returns immediately. Only the I2S
 * ISR resets filters/partial blocks and stamps the new generation on samples.
 */
int board_audio_reset_stream(uint32_t generation);

/** Read 40 samples with their capture generation. Single thread consumer.
 * ECO: 20 ms at 2 kHz; Precision: 10 ms at 4 kHz. Reject stale generations in
 * the consumer. Filters are primed before the first block of a new epoch.
 */
int board_audio_read_capture(struct board_audio_block* block, k_timeout_t timeout);

/** Legacy sample-only wrapper: 40 consecutive PCM16 samples at the active rate.
 * Single consumer, thread context only. Caller provides space for 40 samples.
 * Returns 0 on success; negative errno on timeout, capture failure or overflow.
 * On -EOVERFLOW the output is invalid and stale queued audio is discarded.
 * The consumer must keep draining blocks even while BLE streaming is paused.
 */
int board_audio_read_block(int16_t samples[BOARD_AUDIO_BLOCK_SAMPLES], k_timeout_t timeout);

/* Called by Sensor Hub under its control mutex; profile must be supported.
 * Selection and generation are published atomically at the next DMA boundary.
 * ECO always retains the required anti-alias FIR, even when low == 0.
 */
void board_audio_bandpass_get(enum orc_profile_id profile, uint16_t* low, uint16_t* high);
int board_audio_bandpass_set(enum orc_profile_id profile, uint16_t low, uint16_t high, uint32_t generation);

/** Obter o ganho PGA analogico atual em dB (0..29 dB). */
uint8_t board_audio_get_pga_gain(void);

/** Ajustar o ganho PGA analogico em dB (0..29 dB). Retorna 0 em sucesso. */
int board_audio_set_pga_gain(uint8_t gain_db);

/** Ganho digital do microfone em dB (PDM0: -20..+20; IN2L_VOL: -20..+31; 0 dB no boot). */
int8_t board_audio_get_digital_gain(void);

/** Ajustar o ganho digital do microfone. 0 em sucesso, -EINVAL fora da faixa. */
int board_audio_set_digital_gain(int8_t gain_db);

/** Incrementar ou decrementar o ganho por delta_db (+1 ou -1 dB): PGA do microfone analogico,
 * ou ganho digital do microfone PDM com CONFIG_ORC_LINE_IN_SEMG (o PGA passa a ser do sEMG). */
int board_audio_pga_gain_adjust(int8_t delta_db);

#endif /* BOARD_AUDIO_H */
