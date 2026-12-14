/*
 * Copyright (c) 2026 Tiresias Firmware Team
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#include "board_audio.h"
#include "board_audio_bandpass_presets.h"
#include "board_audio_filter.h"
#include "board_audio_notch_filter.h"
#include "cs47l63_comm.h"
#include "cs47l63_reg_conf.h"
#ifndef CONFIG_ORC_SEMG_SIMULATION
#include "semg_adc.h"
#endif

#include <hal/nrf_clock.h>
#include <hal/nrf_gpio.h>
#include <nrfx_i2s.h>
#ifdef CONFIG_ORC_LINE_IN_SEMG
#include <nrfx_pdm.h>
#endif
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

LOG_MODULE_REGISTER(board_audio, CONFIG_LOG_DEFAULT_LEVEL);

#define HFCLKAUDIO_12_288_MHZ 0x9BA6
/* Same fractional MCK divider as Nordic's nRF5340 Audio application. */
#define I2S_MCK_6_144_MHZ 0x66666000
#define I2S_BUFFER_SIZE 64
#define AUDIO_START_TIMEOUT_MS 100

#ifdef CONFIG_ORC_LINE_IN_SEMG
/* PDM0 clock 12.288 MHz / 8 = 1.536 MHz (full-power range of the DMM-3526-B-R, 1.03-4.8 MHz),
 * 64 clocks per sample = 24 kHz, coherent with the 48 kHz I2S.
 */
/* Header P3. P1.09 is also the VCOM1 TX line (removed from gpio_fwd in app.overlay); P1.01 also
 * drives the LED3 transistor gate (1 Mohm pull-down), so LD3 may light while data toggles. */
#define PDM_CLK_PIN NRF_GPIO_PIN_MAP(1, 9)  /* D0 */
#define PDM_DIN_PIN NRF_GPIO_PIN_MAP(1, 1)  /* D4 */
#define PDM_RATE_HZ 24000U
#define PDM_BUFFER_SIZE 32
/* At 24 kHz every second tap of the 48 kHz FIR gives the same response (gain / 2). */
#define MIC_FIR_STRIDE 2
#define LINE_INPUT_NAME "LINE IN / IN2L - IN2R"
#else
#define MIC_FIR_STRIDE 1
#define LINE_INPUT_NAME "LINE TIP / IN2L"
#endif
#define MIC_FIR_TAPS ((AUDIO_FIR_TAPS + MIC_FIR_STRIDE - 1) / MIC_FIR_STRIDE)
#define MIC_DECIMATION (AUDIO_DECIMATION / MIC_FIR_STRIDE)

static cs47l63_t cs47l63_driver;
static uint8_t current_pga_gain_db = LINE_MIC_ANALOG_GAIN_DB;
/* Active input digital volume in dB (code 0x80 = 0 dB, 0.5 dB/LSB); boot value 0 dB. */
static int8_t current_digital_gain_db;
static K_MUTEX_DEFINE(volume_lock);
static atomic_t audio_ready;
static atomic_t latest_mic_sample;
static atomic_t rx_blocks;
static atomic_t rx_nonzero_blocks;
static atomic_t rx_error;
static bool init_attempted;
static bool first_buffer_request;

/* Filter state belongs exclusively to the microphone ISR (PDM with LINE IN sEMG, else I2S). No floating point in ISR. */
static int16_t fir_history[MIC_FIR_TAPS];
static size_t fir_head;
/* DF1 x1/x2/y1/y2 in PCM units with 12 fractional bits. */
static int32_t notch_state[MIC_NOTCH_COUNT][4];
static uint8_t decimation_phase;
static int16_t eco_history[ECO_FIR_TAPS];
static size_t eco_head;
static uint8_t eco_decimation_phase;
static struct board_audio_block filtered_block;
static size_t filtered_count;
static atomic_t dropped_audio_blocks;
static atomic_t requested_capture_generation;
static struct k_spinlock capture_request_lock;
static const struct mic_bandpass_preset* selected_bandpass[2] = {
  &mic_bandpass_presets[MIC_BANDPASS_DEFAULT_ECO],
  &mic_bandpass_presets[MIC_BANDPASS_DEFAULT_PRECISION],
};
static const struct mic_bandpass_preset* active_bandpass = &mic_bandpass_presets[MIC_BANDPASS_DEFAULT_ECO];
static uint32_t active_capture_generation;
static uint32_t warmup_samples;
static bool epoch_semg_started;
K_MSGQ_DEFINE(audio_blocks, sizeof(struct board_audio_block), 16, 4);

static bool precision_capture(void)
{
  return IS_ENABLED(CONFIG_ORC_MULTIMODE) && (active_capture_generation & ORC_PROFILE_MASK) == ORC_PROFILE_PRECISION;
}

/* Called only by the microphone ISR at a DMA boundary, never by a BLE callback. */
static void apply_capture_request(void)
{
  k_spinlock_key_t key = k_spin_lock(&capture_request_lock);
  uint32_t requested = (uint32_t)atomic_get(&requested_capture_generation);
  const struct mic_bandpass_preset* band = selected_bandpass[requested & ORC_PROFILE_MASK];
  k_spin_unlock(&capture_request_lock, key);
  if (requested == active_capture_generation)
    return;
  active_capture_generation = requested;
  active_bandpass = band;
  memset(fir_history, 0, sizeof(fir_history));
  memset(notch_state, 0, sizeof(notch_state));
  memset(eco_history, 0, sizeof(eco_history));
  fir_head = eco_head = filtered_count = 0;
  decimation_phase = eco_decimation_phase = 0;
  epoch_semg_started = false;
  warmup_samples = MIC_FIR_TAPS - 1;
  if (active_bandpass->coefficients)
    warmup_samples += (ECO_FIR_TAPS - 1) * MIC_DECIMATION;
  k_msgq_purge(&audio_blocks);
  atomic_clear(&dropped_audio_blocks);
  atomic_clear(&latest_mic_sample);
}

/* Common 4 kHz path: three narrow notches before ECO decimation and gate.
 * Fractional interstage samples avoid rounding every biquad to PCM16.
 * With |state| <= 2^29 and five |Q30 coefficients| < 2^31, even the sum
 * of absolute products plus rounding fits int64_t. Only the ISR owns state.
 */
static int16_t reject_mic_hum(int16_t sample)
{
  int32_t value = (int32_t)sample * (1 << MIC_NOTCH_SAMPLE_BITS);
  for (size_t section = 0; section < MIC_NOTCH_COUNT; ++section) {
    const int32_t* c = mic_notch_q30[section];
    int32_t* s = notch_state[section];
    int64_t acc = (int64_t)c[0] * value + (int64_t)c[1] * s[0] + (int64_t)c[2] * s[1] - (int64_t)c[3] * s[2]
        - (int64_t)c[4] * s[3];
    acc += acc >= 0 ? (1LL << 29) : -(1LL << 29);
    int64_t rounded = acc / (1LL << 30);
    int32_t output = (int32_t)CLAMP(rounded, -MIC_NOTCH_STATE_LIMIT, MIC_NOTCH_STATE_LIMIT);
    s[1] = s[0];
    s[0] = value;
    s[3] = s[2];
    s[2] = output;
    value = output;
  }
  value += value >= 0 ? (1 << (MIC_NOTCH_SAMPLE_BITS - 1)) : -(1 << (MIC_NOTCH_SAMPLE_BITS - 1));
  value /= 1 << MIC_NOTCH_SAMPLE_BITS;
  return (int16_t)CLAMP(value, INT16_MIN, INT16_MAX);
}

static void filter_mic_sample(int16_t sample)
{
  if (warmup_samples)
    --warmup_samples;
  fir_history[fir_head] = sample;
  fir_head = (fir_head + 1) % MIC_FIR_TAPS;
  if (++decimation_phase != MIC_DECIMATION) {
    return;
  }
  decimation_phase = 0;

  int64_t acc = 0;
  size_t pos = fir_head;
  for (size_t tap = 0; tap < MIC_FIR_TAPS; ++tap) {
    pos = pos ? pos - 1 : MIC_FIR_TAPS - 1;
    acc += (int64_t)fir_history[pos] * audio_fir_q30[tap * MIC_FIR_STRIDE];
  }
  acc *= MIC_FIR_STRIDE;
  /* Round symmetrically, then saturate instead of wrapping on overshoot. */
  acc += acc >= 0 ? (1LL << 29) : -(1LL << 29);
  int32_t value = (int32_t)(acc / (1LL << 30));
  int16_t pcm = (int16_t)CLAMP(value, INT16_MIN, INT16_MAX);
  pcm = reject_mic_hum(pcm);
  /* Preserve the codec/48k capture clock. Filter at 4k before decimating
   * to 2k; simply dropping samples would alias 1-2 kHz into the ECO band.
   * The selectable 321-tap stage runs at 4k in Precision, with no decimation;
   * default Precision bypasses it. All filter state belongs to this ISR.
   */
  if (active_bandpass->coefficients) {
    eco_history[eco_head] = pcm;
    eco_head = (eco_head + 1) % ECO_FIR_TAPS;
    if (!precision_capture() && ++eco_decimation_phase != 2)
      return;
    eco_decimation_phase = 0;
    acc = 0;
    pos = eco_head;
    for (size_t tap = 0; tap < ECO_FIR_TAPS; ++tap) {
      pos = pos ? pos - 1 : ECO_FIR_TAPS - 1;
      acc += (int64_t)eco_history[pos] * active_bandpass->coefficients[tap];
    }
    acc += acc >= 0 ? (1LL << 29) : -(1LL << 29);
    value = (int32_t)(acc / (1LL << 30));
    pcm = (int16_t)CLAMP(value, INT16_MIN, INT16_MAX);
  }
  if (warmup_samples)
    return;
#ifndef CONFIG_ORC_SEMG_SIMULATION
  if (!epoch_semg_started) {
    epoch_semg_started = true;
    semg_adc_notify_audio_epoch(active_capture_generation);
  }
#endif
  atomic_set(&latest_mic_sample, pcm);
  filtered_block.samples[filtered_count++] = pcm;
  if (filtered_count == BOARD_AUDIO_BLOCK_SAMPLES) {
    filtered_block.generation = active_capture_generation;
    if (k_msgq_put(&audio_blocks, &filtered_block, K_NO_WAIT)) {
      atomic_inc(&dropped_audio_blocks);
    }
    filtered_count = 0;
  }
}

#ifdef CONFIG_ORC_LINE_IN_SEMG
static nrfx_pdm_t pdm_inst = NRFX_PDM_INSTANCE(DT_REG_ADDR(DT_NODELABEL(pdm0)));
static int16_t pdm_buffer[2][PDM_BUFFER_SIZE] __aligned(4);
static uint8_t pdm_next_buffer;
K_SEM_DEFINE(pdm_received, 0, 1);

/* sEMG history, owned by the I2S ISR. Each sample is stored twice so that the FIR window is
 * always contiguous, newest first, without wrapping in the inner loop. */
static int32_t semg_history[2 * AUDIO_FIR_TAPS];
static size_t semg_head;
static uint8_t semg_phase;
static bool semg_clipped;

/* TIP - RING at 48 kHz, decimated to 4 kHz with the microphone anti-alias FIR. The result
 * keeps 8 fractional bits; the difference needs 17, so nothing saturates here. */
static void filter_semg_frame(int16_t tip, int16_t ring)
{
  semg_clipped |= tip == INT16_MAX || tip == INT16_MIN || ring == INT16_MAX || ring == INT16_MIN;
  semg_head = semg_head ? semg_head - 1 : AUDIO_FIR_TAPS - 1;
  semg_history[semg_head] = semg_history[semg_head + AUDIO_FIR_TAPS] = (int32_t)tip - ring;
  if (++semg_phase != AUDIO_DECIMATION)
    return;
  semg_phase = 0;
  const int32_t* x = &semg_history[semg_head];
  int64_t acc = 0;
  for (size_t tap = 0; tap < AUDIO_FIR_TAPS; ++tap)
    acc += (int64_t)x[tap] * audio_fir_q30[tap];
  semg_line_push_isr((int32_t)((acc + (1LL << 21)) >> 22), semg_clipped);
  semg_clipped = false;
}

static void pdm_handler(nrfx_pdm_evt_t const* event)
{
  if (event->error != NRFX_PDM_NO_ERROR) {
    atomic_set(&rx_error, -EIO);
    atomic_clear(&audio_ready);
    return;
  }
  if (event->buffer_requested) {
    /* Two buffers alternate: the one released now is the next one to fill. */
    int ret = nrfx_pdm_buffer_set(&pdm_inst, pdm_buffer[pdm_next_buffer], PDM_BUFFER_SIZE);
    if (ret) {
      atomic_set(&rx_error, ret);
      atomic_clear(&audio_ready);
      return;
    }
    pdm_next_buffer ^= 1U;
  }
  if (event->buffer_released) {
    apply_capture_request();
    for (size_t i = 0; i < PDM_BUFFER_SIZE; ++i)
      filter_mic_sample(event->buffer_released[i]);
    k_sem_give(&pdm_received);
  }
}

/* nRF PDM gain: 0.5 dB steps around the 0 dB default, -20..+20 dB. */
static nrf_pdm_gain_t pdm_gain_code(int8_t gain_db)
{
  return (nrf_pdm_gain_t)(NRF_PDM_GAIN_DEFAULT + 2 * gain_db);
}

/* HFCLKAUDIO must already be running: it is the PDM clock source. */
static int pdm_mic_start(void)
{
  nrfx_pdm_config_t cfg = NRFX_PDM_DEFAULT_CONFIG(PDM_CLK_PIN, PDM_DIN_PIN);
  const nrfx_pdm_output_t output = {
    .base_clock_freq = 12288000U,
    .sampling_rate = PDM_RATE_HZ,
    .output_freq_min = 1500000U,
    .output_freq_max = 1600000U,
  };

  /* The peripheral samples at an edge; the microphone data of a phase is valid at its end. */
  cfg.edge = IS_ENABLED(CONFIG_ORC_PDM_MIC_LR_VDD) ? NRF_PDM_EDGE_LEFTFALLING : NRF_PDM_EDGE_LEFTRISING;
  cfg.gain_l = cfg.gain_r = pdm_gain_code(current_digital_gain_db);
  cfg.mclksrc = NRF_PDM_MCLKSRC_ACLK;
  cfg.interrupt_priority = DT_IRQ(DT_NODELABEL(i2s0), priority);
  int ret = nrfx_pdm_prescalers_calc(&output, &cfg.prescalers);
  if (ret)
    return ret;

  IRQ_CONNECT(DT_IRQN(DT_NODELABEL(pdm0)), DT_IRQ(DT_NODELABEL(i2s0), priority), nrfx_pdm_irq_handler, &pdm_inst, 0);
  ret = nrfx_pdm_init(&pdm_inst, &cfg, pdm_handler);
  if (ret)
    return ret;
  irq_enable(DT_IRQN(DT_NODELABEL(pdm0)));
  pdm_next_buffer = 0;
  ret = nrfx_pdm_start(&pdm_inst);
  if (!ret && k_sem_take(&pdm_received, K_MSEC(AUDIO_START_TIMEOUT_MS))) {
    LOG_ERR("Nenhum buffer PDM concluido");
    ret = -ETIMEDOUT;
  }
  if (ret)
    nrfx_pdm_uninit(&pdm_inst);
  return ret;
}
#endif

static uint32_t i2s_rx_buffer_a[I2S_BUFFER_SIZE];
static uint32_t i2s_rx_buffer_b[I2S_BUFFER_SIZE];
static nrfx_i2s_t i2s_inst = NRFX_I2S_INSTANCE(NRF_I2S0);
K_SEM_DEFINE(i2s_received, 0, 1);
K_SEM_DEFINE(i2s_stopped, 0, 1);

/* Keep this capture path at 48 kHz, matching the input path reset rate.
 * Both profiles decimate by 12; ECO additionally decimates by 2.
 */
static const uint32_t capture_configuration[][2] = {
  { CS47L63_ASP1_ENABLES1, 0 },
  { CS47L63_SAMPLE_RATE1, 0x0003 },
  { CS47L63_ASP1_DATA_CONTROL1, 0x0010 },
  { CS47L63_ASP1_ENABLES1, 0x0003 }, /* TX1/TX2 only; nRF receives. */
};

static void i2s_handler(nrfx_i2s_buffers_t const* released, uint32_t status)
{
  if (status & NRFX_I2S_STATUS_TRANSFER_STOPPED) {
    atomic_clear(&audio_ready);
    k_sem_give(&i2s_stopped);
    return;
  }
  if (!(status & NRFX_I2S_STATUS_NEXT_BUFFERS_NEEDED)) {
    return; /* Buffers released during asynchronous stop may be partial. */
  }

  uint32_t* next;
  if (first_buffer_request && released && !released->p_rx_buffer) {
    /* A is already owned by DMA. Supply B even though nothing was released. */
    first_buffer_request = false;
    next = i2s_rx_buffer_b;
  } else if (released && released->p_rx_buffer) {
    next = released->p_rx_buffer;
    bool nonzero = false;
#ifndef CONFIG_ORC_LINE_IN_SEMG
    apply_capture_request();
#endif

    /* Low half is LINE TIP (IN2L), high half is LINE RING (IN2R). */
    for (size_t i = 0; i < I2S_BUFFER_SIZE; ++i) {
      int16_t sample = (int16_t)(next[i] & 0xFFFF);
      nonzero |= sample != 0;
#ifdef CONFIG_ORC_LINE_IN_SEMG
      filter_semg_frame(sample, (int16_t)(next[i] >> 16));
#else
      filter_mic_sample(sample);
#endif
    }
    atomic_inc(&rx_blocks);
    if (nonzero) {
      atomic_inc(&rx_nonzero_blocks);
    }
    k_sem_give(&i2s_received);
    /* Requeue the released buffer, never the other buffer still in DMA. */
  } else {
    atomic_set(&rx_error, -EIO);
    atomic_clear(&audio_ready);
    nrfx_i2s_stop(&i2s_inst);
    return;
  }

  nrfx_i2s_buffers_t next_bufs = {
    .p_rx_buffer = next,
    .p_tx_buffer = NULL,
    .buffer_size = I2S_BUFFER_SIZE,
  };
  int ret = nrfx_i2s_next_buffers_set(&i2s_inst, &next_bufs);
  if (ret) {
    atomic_set(&rx_error, ret);
    atomic_clear(&audio_ready);
    nrfx_i2s_stop(&i2s_inst);
  }
}

static int codec_configure(void)
{
  struct {
    const uint32_t (*values)[2];
    uint32_t count;
  } steps[] = {
    { soft_reset, ARRAY_SIZE(soft_reset) },
    { clock_configuration, ARRAY_SIZE(clock_configuration) },
    { GPIO_configuration, ARRAY_SIZE(GPIO_configuration) },
    { line_in_enable, ARRAY_SIZE(line_in_enable) },
    { asp1_enable, ARRAY_SIZE(asp1_enable) },
    { capture_configuration, ARRAY_SIZE(capture_configuration) },
  };

  for (size_t i = 0; i < ARRAY_SIZE(steps); ++i) {
    int ret = cs47l63_comm_reg_conf_write(steps[i].values, steps[i].count);
    if (ret) {
      LOG_ERR("Falha na configuracao do codec, etapa %u: %d", (unsigned int)i, ret);
      return ret;
    }
  }
  return 0;
}

int board_audio_init(void)
{
  int ret;
  uint32_t value;

  if (init_attempted) {
    return board_audio_is_ready() ? 0 : -EALREADY;
  }
  init_attempted = true;
  LOG_INF("Inicializando " LINE_INPUT_NAME " via CS47L63 + I2S");

  ret = cs47l63_comm_init(&cs47l63_driver);
  if (ret) {
    return ret;
  }
  ret = codec_configure();
  if (ret) {
    return ret;
  }

  nrf_clock_hfclkaudio_config_set(NRF_CLOCK, HFCLKAUDIO_12_288_MHZ);
  nrf_clock_event_clear(NRF_CLOCK, NRF_CLOCK_EVENT_HFCLKAUDIOSTARTED);
  nrf_clock_task_trigger(NRF_CLOCK, NRF_CLOCK_TASK_HFCLKAUDIOSTART);
  int64_t deadline = k_uptime_get() + AUDIO_START_TIMEOUT_MS;
  while (!nrf_clock_event_check(NRF_CLOCK, NRF_CLOCK_EVENT_HFCLKAUDIOSTARTED)) {
    if (k_uptime_get() >= deadline) {
      LOG_ERR("Timeout HFCLKAUDIO");
      return -ETIMEDOUT;
    }
    k_msleep(1);
  }

  nrfx_i2s_config_t cfg = NRFX_I2S_DEFAULT_CONFIG(14, 16, 12, NRF_I2S_PIN_NOT_CONNECTED, 15);
  cfg.clksrc = NRF_I2S_CLKSRC_ACLK;
  cfg.prescalers.mck_setup = I2S_MCK_6_144_MHZ;
  cfg.prescalers.ratio = NRF_I2S_RATIO_128X; /* 6.144 MHz / 128 = 48 kHz. */
  cfg.prescalers.enable_bypass = false;
  cfg.channels = NRF_I2S_CHANNELS_STEREO;
  cfg.irq_priority = DT_IRQ(DT_NODELABEL(i2s0), priority);

  IRQ_CONNECT(I2S0_IRQn, DT_IRQ(DT_NODELABEL(i2s0), priority), nrfx_i2s_irq_handler, &i2s_inst, 0);
  irq_enable(I2S0_IRQn);
  ret = nrfx_i2s_init(&i2s_inst, &cfg, i2s_handler);
  if (ret) {
    return ret;
  }
  /* Match the Audio DK pinctrl drive strength for the codec MCLK. */
  nrf_gpio_cfg(12, NRF_GPIO_PIN_DIR_OUTPUT, NRF_GPIO_PIN_INPUT_DISCONNECT, NRF_GPIO_PIN_NOPULL, NRF_GPIO_PIN_H0H1,
      NRF_GPIO_PIN_NOSENSE);

  nrfx_i2s_buffers_t init_bufs = {
    .p_rx_buffer = i2s_rx_buffer_a,
    .p_tx_buffer = NULL,
    .buffer_size = I2S_BUFFER_SIZE,
  };
  first_buffer_request = true;
  ret = nrfx_i2s_start(&i2s_inst, &init_bufs, 0);
  if (ret) {
    nrfx_i2s_uninit(&i2s_inst);
    return ret;
  }

  /* MCLK must be present before restarting the codec FLL. */
  ret = cs47l63_comm_reg_conf_write(FLL_toggle, ARRAY_SIZE(FLL_toggle));
  if (ret) {
    goto stop_i2s;
  }
  deadline = k_uptime_get() + AUDIO_START_TIMEOUT_MS;
  do {
    if (cs47l63_read_reg(&cs47l63_driver, CS47L63_IRQ1_STS_6, &value) != CS47L63_STATUS_OK) {
      ret = -EIO;
      goto stop_i2s;
    }
    if ((value & CS47L63_FLL1_LOCK_STS1) && !(value & CS47L63_FLL1_REF_LOST_STS1)) {
      break;
    }
    if (k_uptime_get() >= deadline) {
      LOG_ERR("FLL1 sem lock/referencia: IRQ1_STS_6=0x%08x", value);
      ret = -ETIMEDOUT;
      goto stop_i2s;
    }
    k_msleep(1);
  } while (true);

  /* Verify mode, gain and routing; skip the volume-update trigger and the
   * two INPUT_CONTROL writes. Input enable status is checked below.
   */
  for (size_t i = 0; i < ARRAY_SIZE(line_in_enable); ++i) {
    uint32_t reg = line_in_enable[i][0];
    uint32_t mask = UINT32_MAX;
    if (reg == CS47L63_INPUT_CONTROL3 || reg == CS47L63_INPUT_CONTROL) {
      continue;
    }
    /* Mixer bit 15 is read-only SRC1_STS, updated by the codec. Validate
     * only the programmed source and volume fields, for both I2S slots.
     */
    if (reg == CS47L63_ASP1TX1_INPUT1) {
      mask = CS47L63_ASP1TX1MIX_VOL1_MASK | CS47L63_ASP1TX1_SRC1_MASK;
    } else if (reg == CS47L63_ASP1TX2_INPUT1) {
      mask = CS47L63_ASP1TX2MIX_VOL1_MASK | CS47L63_ASP1TX2_SRC1_MASK;
    }
    if (cs47l63_read_reg(&cs47l63_driver, reg, &value) != CS47L63_STATUS_OK) {
      LOG_ERR("Falha ao ler configuracao " LINE_INPUT_NAME ": reg=0x%08x", reg);
      ret = -EIO;
      goto stop_i2s;
    }
    if ((value & mask) != (line_in_enable[i][1] & mask)) {
      LOG_ERR("Configuracao " LINE_INPUT_NAME " divergente: reg=0x%08x lido=0x%08x esperado=0x%08x mascara=0x%08x", reg,
          value, line_in_enable[i][1], mask);
      ret = -EIO;
      goto stop_i2s;
    }
  }
  ret = k_sem_take(&i2s_received, K_MSEC(AUDIO_START_TIMEOUT_MS));
  if (ret) {
    LOG_ERR("Nenhum buffer I2S concluido");
    ret = -ETIMEDOUT;
    goto stop_i2s;
  }
  k_msleep(50);
  if (cs47l63_read_reg(&cs47l63_driver, CS47L63_INPUT_STATUS, &value) != CS47L63_STATUS_OK
      || !(value & CS47L63_IN2L_STS)) {
    LOG_ERR("Entrada " LINE_INPUT_NAME " nao ficou ativa");
    ret = -EIO;
    goto stop_i2s;
  }
  if (IS_ENABLED(CONFIG_ORC_LINE_IN_SEMG) && !(value & CS47L63_IN2R_STS)) {
    LOG_ERR("Entrada analogica IN2R nao ficou ativa");
    ret = -EIO;
    goto stop_i2s;
  }
#ifdef CONFIG_ORC_LINE_IN_SEMG
  ret = pdm_mic_start();
  if (ret) {
    LOG_ERR("Falha ao iniciar o microfone PDM: %d", ret);
    goto stop_i2s;
  }
#endif
  ret = atomic_get(&rx_error);
  if (ret) {
    LOG_ERR("Falha no encadeamento de buffers de captura: %d", ret);
    goto stop_i2s;
  }
  k_msgq_purge(&audio_blocks);
  atomic_clear(&dropped_audio_blocks);
  atomic_set(&audio_ready, 1);
  LOG_INF("Microfone: 3 notches 60/120/180 Hz, largura 6 Hz; ECO e Precision");
  LOG_INF("ECO microfone: FIR passa-banda 100-600 Hz (-3 dB), PCM mono 2000 Hz; bloco 20 ms");
#ifdef CONFIG_ORC_LINE_IN_SEMG
  LOG_INF("Microfone PDM: CLK P1.09 1,536 MHz, DATA P1.01, %s; ganho digital 0 dB (VOL+/VOL-)",
      IS_ENABLED(CONFIG_ORC_PDM_MIC_LR_VDD) ? "L/R em VDD" : "L/R em GND");
#endif
  LOG_INF("I2S 48000 Hz; FLL1 lock; " LINE_INPUT_NAME ": PGA +%u dB, digital 0 dB; reg 0x4068=0x%08x",
      LINE_MIC_ANALOG_GAIN_DB, LINE_MIC_CONTROL2);
  LOG_INF("RX: %d blocos, %d com amostras nao nulas", (int)atomic_get(&rx_blocks),
      (int)atomic_get(&rx_nonzero_blocks));
  return 0;

stop_i2s:
  atomic_clear(&audio_ready);
  if (!atomic_get(&rx_error)) {
    nrfx_i2s_stop(&i2s_inst);
  }
  if (k_sem_take(&i2s_stopped, K_MSEC(AUDIO_START_TIMEOUT_MS)) == 0) {
    nrfx_i2s_uninit(&i2s_inst);
  } else {
    LOG_ERR("Timeout ao parar I2S");
  }
  return ret;
}

int16_t board_audio_get_latest_sample(void)
{
  return board_audio_is_ready() ? (int16_t)atomic_get(&latest_mic_sample) : 0;
}

bool board_audio_is_ready(void)
{
  return atomic_get(&audio_ready) && !atomic_get(&rx_error);
}

int board_audio_reset_stream(uint32_t generation)
{
  if (!board_audio_is_ready())
    return -EIO;
  if (!orc_profile_get((enum orc_profile_id)(generation & ORC_PROFILE_MASK)))
    return -ENOTSUP;
  k_spinlock_key_t key = k_spin_lock(&capture_request_lock);
  atomic_set(&requested_capture_generation, (atomic_val_t)generation);
  k_spin_unlock(&capture_request_lock, key);
  return 0;
}

void board_audio_bandpass_get(enum orc_profile_id profile, uint16_t* low, uint16_t* high)
{
  k_spinlock_key_t key = k_spin_lock(&capture_request_lock);
  const struct mic_bandpass_preset* preset = selected_bandpass[profile];
  *low = preset->low_hz;
  *high = preset->high_hz;
  k_spin_unlock(&capture_request_lock, key);
}

int board_audio_bandpass_set(enum orc_profile_id profile, uint16_t low, uint16_t high, uint32_t generation)
{
  if (!orc_profile_get(profile) || (generation & ORC_PROFILE_MASK) != profile
      || (profile == ORC_PROFILE_ECO && high > 940))
    return -EINVAL;
  if (!board_audio_is_ready())
    return -EIO;
  for (size_t i = 0; i < ARRAY_SIZE(mic_bandpass_presets); ++i) {
    const struct mic_bandpass_preset* preset = &mic_bandpass_presets[i];
    if (preset->low_hz != low || preset->high_hz != high)
      continue;
    /* Publish table and generation together. ISR only reads immutable tables. */
    k_spinlock_key_t key = k_spin_lock(&capture_request_lock);
    selected_bandpass[profile] = preset;
    atomic_set(&requested_capture_generation, (atomic_val_t)generation);
    k_spin_unlock(&capture_request_lock, key);
    return 0;
  }
  return -EINVAL;
}

int board_audio_read_capture(struct board_audio_block* block, k_timeout_t timeout)
{
  if (!block) {
    return -EINVAL;
  }
  if (!board_audio_is_ready()) {
    return -EIO;
  }
  int ret = k_msgq_get(&audio_blocks, block, timeout);
  if (ret) {
    return ret;
  }
  if (!board_audio_is_ready()) {
    return -EIO;
  }
  if (atomic_set(&dropped_audio_blocks, 0)) {
    /* Explicitly report loss and discard stale queued audio after a stall. */
    k_msgq_purge(&audio_blocks);
    return -EOVERFLOW;
  }
  return 0;
}

int board_audio_read_block(int16_t samples[BOARD_AUDIO_BLOCK_SAMPLES], k_timeout_t timeout)
{
  if (!samples)
    return -EINVAL;
  struct board_audio_block block;
  int ret = board_audio_read_capture(&block, timeout);
  if (!ret)
    memcpy(samples, block.samples, sizeof(block.samples));
  return ret;
}

uint8_t board_audio_get_pga_gain(void)
{
  return current_pga_gain_db;
}

/* INxx_CONTROL2 holds both the digital volume [23:16] and the PGA [7:1]; write both.
 * With the LINE IN sEMG the microphone is not on the codec: the line volume stays at 0 dB. */
static int write_input_volume_locked(void)
{
  int32_t line_digital_db = IS_ENABLED(CONFIG_ORC_LINE_IN_SEMG) ? 0 : current_digital_gain_db;
  uint32_t pga_code = 0x40U + current_pga_gain_db;
  uint32_t vol_code = (uint32_t)(0x80 + 2 * line_digital_db) & 0xffU;
  uint32_t reg_val = (vol_code << CS47L63_IN2L_VOL_SHIFT) | (pga_code << CS47L63_IN2L_PGA_VOL_SHIFT);
  int ret = cs47l63_write_reg(&cs47l63_driver, CS47L63_IN2L_CONTROL2, reg_val);
  /* IN2R_CONTROL2 has the same fields: unmatched gains would spoil the subtraction. */
  if (!ret && IS_ENABLED(CONFIG_ORC_LINE_IN_SEMG))
    ret = cs47l63_write_reg(&cs47l63_driver, CS47L63_IN2R_CONTROL2, reg_val);
  if (!ret)
    ret = cs47l63_write_reg(&cs47l63_driver, CS47L63_INPUT_CONTROL3, CS47L63_IN_VU_MASK);
  LOG_INF("Volume " LINE_INPUT_NAME ": PGA +%u dB, digital %+d dB (reg 0x4068=0x%08x) ret=%d", current_pga_gain_db,
      (int)line_digital_db, reg_val, ret);
  return ret ? -EIO : 0;
}

int board_audio_set_pga_gain(uint8_t gain_db)
{
  if (!board_audio_is_ready()) {
    return -EAGAIN;
  }
  if (gain_db > 29U) {
    gain_db = 29U;
  }
  k_mutex_lock(&volume_lock, K_FOREVER);
  current_pga_gain_db = gain_db;
  int ret = write_input_volume_locked();
  k_mutex_unlock(&volume_lock);
  return ret;
}

int8_t board_audio_get_digital_gain(void)
{
  return current_digital_gain_db;
}

int board_audio_set_digital_gain(int8_t gain_db)
{
  if (!board_audio_is_ready()) {
    return -EAGAIN;
  }
  if (gain_db < ORC_MIC_DIGITAL_MIN_DB || gain_db > ORC_MIC_DIGITAL_MAX_DB) {
    return -EINVAL;
  }
  k_mutex_lock(&volume_lock, K_FOREVER);
  current_digital_gain_db = gain_db;
#ifdef CONFIG_ORC_LINE_IN_SEMG
  int ret = 0;
  nrf_pdm_gain_set(pdm_inst.p_reg, pdm_gain_code(gain_db), pdm_gain_code(gain_db));
  LOG_INF("Microfone PDM: ganho digital %+d dB", gain_db);
#else
  int ret = write_input_volume_locked();
#endif
  k_mutex_unlock(&volume_lock);
  return ret;
}

int board_audio_pga_gain_adjust(int8_t delta_db)
{
  /* Read-modify-write under volume_lock (recursive): VOL+/VOL- in main and UART CONFIG
   * in UART_Ctrl must not lose each other's update. */
  k_mutex_lock(&volume_lock, K_FOREVER);
  int ret;
  if (IS_ENABLED(CONFIG_ORC_LINE_IN_SEMG)) {
    ret = board_audio_set_digital_gain((int8_t)CLAMP(current_digital_gain_db + delta_db, ORC_MIC_DIGITAL_MIN_DB, ORC_MIC_DIGITAL_MAX_DB));
  } else {
    ret = board_audio_set_pga_gain((uint8_t)CLAMP((int)current_pga_gain_db + delta_db, 0, 29));
  }
  k_mutex_unlock(&volume_lock);
  return ret;
}
