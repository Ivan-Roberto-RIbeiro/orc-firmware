/* SPDX-License-Identifier: LicenseRef-Nordic-5-Clause */
#include "orc_controls.h"
#include "sensor_hub.h"
#include "board_audio.h"
#include <math.h>
#include <string.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/util.h>

LOG_MODULE_REGISTER(orc_controls, CONFIG_LOG_DEFAULT_LEVEL);
static uint8_t gate_percent = 85;

K_MUTEX_DEFINE(controls_lock);
static struct {
  bool enabled, calibrating, open, error;
  uint16_t rate, threshold, peak, hold_ms;
  uint32_t measured, gain;
  int64_t deadline;
} gate;
static struct {
  bool valid, initialized, zeroed, bias_seeded;
  uint16_t stationary_count;
  uint32_t sampled_ms;
  float qw, qx, qy, qz;
  float bias[3], sum_g[3];
  float prev_a[3], prev_g[3];
  float ref_wz_w, ref_wz_z;
  float cal_bw, cal_bx, cal_by, cal_bz;
} tilt;
static uint16_t revision;

void orc_controls_reset_gate(void)
{
  k_mutex_lock(&controls_lock, K_FOREVER);
  memset(&gate, 0, sizeof(gate));
  ++revision;
  k_mutex_unlock(&controls_lock);
}

uint8_t orc_controls_gate_percent_get(void)
{
  k_mutex_lock(&controls_lock, K_FOREVER);
  uint8_t percent = gate_percent;
  k_mutex_unlock(&controls_lock);
  return percent;
}

void orc_controls_gate_percent_set(uint8_t percent, bool reset)
{
  /* Caller validates 1..100 and holds Sensor Hub's control mutex. */
  k_mutex_lock(&controls_lock, K_FOREVER);
  gate_percent = percent;
  if (reset)
    memset(&gate, 0, sizeof(gate));
  else
    gate.threshold = ((uint32_t)gate.peak * gate_percent + 50U) / 100U;
  ++revision;
  k_mutex_unlock(&controls_lock);
}

int orc_controls_gate_toggle(bool streaming, uint16_t rate)
{
  k_mutex_lock(&controls_lock, K_FOREVER);
  int ret = 0;
  if (gate.enabled || gate.calibrating) {
    memset(&gate, 0, sizeof(gate));
    ++revision;
    LOG_INF("Gate desligado/cancelado (botao 4)");
  } else if (streaming) {
    ret = -EBUSY;
    LOG_WRN("Gate: pare o stream antes de calibrar com botao 4");
  } else {
    memset(&gate, 0, sizeof(gate));
    gate.rate = rate;
    gate.calibrating = true;
    gate.deadline = k_uptime_get() + 1500;
    ++revision;
    LOG_INF("Gate: calibrando pico por 500 ms; mantenha silencio");
  }
  k_mutex_unlock(&controls_lock);
  return ret;
}

bool orc_controls_calibrating(void)
{
  k_mutex_lock(&controls_lock, K_FOREVER);
  bool calibrating = gate.calibrating;
  k_mutex_unlock(&controls_lock);
  return calibrating;
}

void orc_controls_audio_gap(void)
{
  k_mutex_lock(&controls_lock, K_FOREVER);
  if (gate.calibrating) {
    gate.calibrating = false;
    gate.error = true;
    ++revision;
    LOG_WRN("Gate: calibracao cancelada por interrupcao da captura; repita botao 4");
  }
  k_mutex_unlock(&controls_lock);
}

void orc_controls_audio(int16_t* samples, size_t count, uint16_t rate)
{
  k_mutex_lock(&controls_lock, K_FOREVER);
  if (gate.rate != rate || (!gate.calibrating && !gate.enabled)) {
    k_mutex_unlock(&controls_lock);
    return;
  }
  uint16_t peak = 0;
  for (size_t i = 0; i < count; ++i) {
    int32_t sample = samples[i];
    uint16_t magnitude = sample < 0 ? -sample : sample;
    peak = MAX(peak, magnitude);
  }
  if (gate.calibrating) {
    gate.peak = MAX(gate.peak, peak);
    gate.measured += count;
    if (gate.measured >= rate / 2U) {
      /* Round the selected percentage of the measured peak; retain the original peak for clipping detection. */
      gate.threshold = ((uint32_t)gate.peak * gate_percent + 50U) / 100U;
      gate.calibrating = false;
      /* A clipped calibration cannot provide a usable opening threshold. */
      gate.error = gate.peak >= 32767;
      gate.enabled = !gate.error;
      ++revision;
      LOG_INF("Gate: 500 ms concluidos, pico PCM16=%u, threshold=%u (%u%%), ativo=%u", gate.peak, gate.threshold,
          gate_percent, gate.enabled);
    }
    k_mutex_unlock(&controls_lock);
    return;
  }
  /* Decide on a whole block, not each waveform zero crossing. Short ramps
   * and a 100 ms hold avoid clicks and repeated chopping near the threshold. */
  if (peak > gate.threshold)
    gate.hold_ms = 100;
  else
    gate.hold_ms = gate.hold_ms > count * 1000U / rate ? gate.hold_ms - count * 1000U / rate : 0;
  gate.open = gate.hold_ms != 0;
  uint32_t attack = DIV_ROUND_UP(32768U, rate * 5U / 1000U);
  uint32_t release = DIV_ROUND_UP(32768U, rate * 50U / 1000U);
  for (size_t i = 0; i < count; ++i) {
    gate.gain = gate.open ? MIN(32768U, gate.gain + attack) : (gate.gain > release ? gate.gain - release : 0);
    samples[i] = (int32_t)samples[i] * (int32_t)gate.gain / 32768;
  }
  k_mutex_unlock(&controls_lock);
}

static void quat_mul(float aw, float ax, float ay, float az, float bw, float bx, float by, float bz, float* ow,
    float* ox, float* oy, float* oz)
{
  *ow = aw * bw - ax * bx - ay * by - az * bz;
  *ox = aw * bx + ax * bw + ay * bz - az * by;
  *oy = aw * by - ax * bz + ay * bw + az * bx;
  *oz = aw * bz + ax * by - ay * bx + az * bw;
}

static void quat_normalize(float* qw, float* qx, float* qy, float* qz)
{
  float norm = sqrtf(*qw * *qw + *qx * *qx + *qy * *qy + *qz * *qz);
  if (norm > 1e-6f) {
    float inv = 1.0f / norm;
    *qw *= inv;
    *qx *= inv;
    *qy *= inv;
    *qz *= inv;
  } else {
    *qw = 1.0f;
    *qx = *qy = *qz = 0.0f;
  }
}

static void quat_to_angles(float qw, float qx, float qy, float qz, int16_t* pitch, int16_t* roll, int16_t* yaw)
{
  const float rad_to_deg = 57.2957795f;
  float r00 = 1.0f - 2.0f * (qy * qy + qz * qz);
  float r10 = 2.0f * (qx * qy + qw * qz);
  float r20 = 2.0f * (qx * qz - qw * qy);
  float r21 = 2.0f * (qy * qz + qw * qx);
  float r22 = 1.0f - 2.0f * (qx * qx + qy * qy);
  float horiz = sqrtf(r21 * r21 + r22 * r22);
  int32_t p = lroundf(atan2f(-r20, horiz) * rad_to_deg);
  int32_t r = 0;
  int32_t y = 0;
  if (horiz < 1e-3f) {
    float r01 = 2.0f * (qx * qy - qw * qz);
    float r11 = 1.0f - 2.0f * (qx * qx + qz * qz);
    y = lroundf(atan2f(-r01, r11) * rad_to_deg);
  } else {
    r = lroundf(atan2f(r21, r22) * rad_to_deg);
    y = lroundf(atan2f(r10, r00) * rad_to_deg);
  }
  *pitch = (int16_t)CLAMP(p, -90, 90);
  *roll = (int16_t)CLAMP(r, -180, 180);
  *yaw = (int16_t)CLAMP(y, -180, 180);
}

void orc_controls_imu(float ax, float ay, float az, float gx, float gy, float gz, float dt_s, bool valid,
    int16_t* pitch, int16_t* roll, int16_t* yaw)
{
  k_mutex_lock(&controls_lock, K_FOREVER);
  bool was_valid = tilt.valid;
  tilt.valid = valid;
  tilt.sampled_ms = k_uptime_get_32();
  if (!valid) {
    tilt.stationary_count = 0;
    memset(tilt.sum_g, 0, sizeof(tilt.sum_g));
    *pitch = *roll = *yaw = 0;
    k_mutex_unlock(&controls_lock);
    return;
  }
  if (!tilt.initialized) {
    float p0 = atan2f(-ax, sqrtf(ay * ay + az * az));
    float r0 = atan2f(ay, az);
    float cp = cosf(0.5f * p0), sp = sinf(0.5f * p0);
    float cr = cosf(0.5f * r0), sr = sinf(0.5f * r0);
    tilt.qw = cp * cr;
    tilt.qx = cp * sr;
    tilt.qy = sp * cr;
    tilt.qz = -sp * sr;
    quat_normalize(&tilt.qw, &tilt.qx, &tilt.qy, &tilt.qz);
    tilt.prev_a[0] = ax;
    tilt.prev_a[1] = ay;
    tilt.prev_a[2] = az;
    tilt.prev_g[0] = gx;
    tilt.prev_g[1] = gy;
    tilt.prev_g[2] = gz;
    tilt.initialized = true;
  } else {
    float dt = (!was_valid || dt_s > 0.2f) ? 0.02f : CLAMP(dt_s, 0.002f, 0.1f);
    if (!was_valid || dt_s > 0.2f) {
      tilt.stationary_count = 0;
      memset(tilt.sum_g, 0, sizeof(tilt.sum_g));
      tilt.prev_a[0] = ax;
      tilt.prev_a[1] = ay;
      tilt.prev_a[2] = az;
      tilt.prev_g[0] = gx;
      tilt.prev_g[1] = gy;
      tilt.prev_g[2] = gz;
    }
    float a_norm = sqrtf(ax * ax + ay * ay + az * az);
    float g_norm = sqrtf(gx * gx + gy * gy + gz * gz);
    float dax = ax - tilt.prev_a[0], day = ay - tilt.prev_a[1], daz = az - tilt.prev_a[2];
    float dgx = gx - tilt.prev_g[0], dgy = gy - tilt.prev_g[1], dgz = gz - tilt.prev_g[2];
    float da = sqrtf(dax * dax + day * day + daz * daz);
    float dg = sqrtf(dgx * dgx + dgy * dgy + dgz * dgz);
    tilt.prev_a[0] = ax;
    tilt.prev_a[1] = ay;
    tilt.prev_a[2] = az;
    tilt.prev_g[0] = gx;
    tilt.prev_g[1] = gy;
    tilt.prev_g[2] = gz;

    float wx0 = gx - tilt.bias[0], wy0 = gy - tilt.bias[1], wz0 = gz - tilt.bias[2];
    float w0_norm = sqrtf(wx0 * wx0 + wy0 * wy0 + wz0 * wz0);
    bool quiet_rate = tilt.bias_seeded ? (w0_norm < 0.005f) : (g_norm < 0.035f);
    if (fabsf(a_norm - 9.80665f) < 0.5f && da < 0.25f && dg < 0.006f && quiet_rate) {
      if (tilt.stationary_count < 25U) {
        tilt.sum_g[0] += gx;
        tilt.sum_g[1] += gy;
        tilt.sum_g[2] += gz;
      }
      if (tilt.stationary_count < 1000U)
        ++tilt.stationary_count;
      if (tilt.stationary_count == 25U && !tilt.bias_seeded) {
        for (size_t i = 0; i < 3U; ++i)
          tilt.bias[i] = CLAMP(tilt.sum_g[i] / 25.0f, -0.035f, 0.035f);
        tilt.bias_seeded = true;
      } else if (tilt.stationary_count > 25U) {
        float raw[3] = { gx, gy, gz };
        for (size_t i = 0; i < 3U; ++i)
          tilt.bias[i] = CLAMP(tilt.bias[i] + 0.005f * (raw[i] - tilt.bias[i]), -0.035f, 0.035f);
      }
    } else {
      tilt.stationary_count = 0;
      memset(tilt.sum_g, 0, sizeof(tilt.sum_g));
    }

    float wx = gx - tilt.bias[0];
    float wy = gy - tilt.bias[1];
    float wz = gz - tilt.bias[2];
    float w_norm = sqrtf(wx * wx + wy * wy + wz * wz);
    if (tilt.stationary_count >= 25U && w_norm < 0.005f) {
      wx = wy = wz = 0.0f;
    }

    /* 6-axis Mahony gravity lock corrects pitch/roll without injecting false yaw torque. */
    if (a_norm > 4.9f && a_norm < 14.7f) {
      float inv_a = 1.0f / a_norm;
      float ax_n = ax * inv_a, ay_n = ay * inv_a, az_n = az * inv_a;
      float ux = 2.0f * (tilt.qx * tilt.qz - tilt.qw * tilt.qy);
      float uy = 2.0f * (tilt.qy * tilt.qz + tilt.qw * tilt.qx);
      float uz = tilt.qw * tilt.qw - tilt.qx * tilt.qx - tilt.qy * tilt.qy + tilt.qz * tilt.qz;
      wx += 2.0f * (ay_n * uz - az_n * uy);
      wy += 2.0f * (az_n * ux - ax_n * uz);
      wz += 2.0f * (ax_n * uy - ay_n * ux);
    }

    float rate = sqrtf(wx * wx + wy * wy + wz * wz);
    float half = 0.5f * rate * dt;
    float scale = (rate > 1e-4f) ? (sinf(half) / rate) : (0.5f * dt);
    float nw, nx, ny, nz;
    quat_mul(tilt.qw, tilt.qx, tilt.qy, tilt.qz, cosf(half), wx * scale, wy * scale, wz * scale, &nw, &nx, &ny, &nz);
    quat_normalize(&nw, &nx, &ny, &nz);
    tilt.qw = nw;
    tilt.qx = nx;
    tilt.qy = ny;
    tilt.qz = nz;
  }

  if (tilt.zeroed) {
    /* Map into the leveled, heading-zeroed neck reference frame without vertical gimbal lock. */
    float tw, tx, ty, tz, rw, rx, ry, rz;
    quat_mul(tilt.ref_wz_w, 0.0f, 0.0f, -tilt.ref_wz_z, tilt.qw, tilt.qx, tilt.qy, tilt.qz, &tw, &tx, &ty, &tz);
    quat_mul(tw, tx, ty, tz, tilt.cal_bw, -tilt.cal_bx, -tilt.cal_by, -tilt.cal_bz, &rw, &rx, &ry, &rz);
    quat_to_angles(rw, rx, ry, rz, pitch, roll, yaw);
  } else {
    quat_to_angles(tilt.qw, tilt.qx, tilt.qy, tilt.qz, pitch, roll, yaw);
  }
  k_mutex_unlock(&controls_lock);
}

static void zero_imu(void)
{
  k_mutex_lock(&controls_lock, K_FOREVER);
  if (!tilt.valid || !tilt.initialized || k_uptime_get_32() - tilt.sampled_ms > 100) {
    LOG_WRN("Zero IMU recusado: nenhuma leitura valida recente");
  } else {
    float r00 = 1.0f - 2.0f * (tilt.qy * tilt.qy + tilt.qz * tilt.qz);
    float r10 = 2.0f * (tilt.qx * tilt.qy + tilt.qw * tilt.qz);
    if (r00 * r00 + r10 * r10 > 1e-6f) {
      float psi0 = atan2f(r10, r00);
      tilt.ref_wz_w = cosf(0.5f * psi0);
      tilt.ref_wz_z = sinf(0.5f * psi0);
    } else {
      float nz = sqrtf(tilt.qw * tilt.qw + tilt.qz * tilt.qz);
      tilt.ref_wz_w = nz > 1e-6f ? (tilt.qw / nz) : 1.0f;
      tilt.ref_wz_z = nz > 1e-6f ? (tilt.qz / nz) : 0.0f;
    }
    quat_mul(tilt.ref_wz_w, 0.0f, 0.0f, -tilt.ref_wz_z, tilt.qw, tilt.qx, tilt.qy, tilt.qz, &tilt.cal_bw, &tilt.cal_bx,
        &tilt.cal_by, &tilt.cal_bz);
    quat_normalize(&tilt.cal_bw, &tilt.cal_bx, &tilt.cal_by, &tilt.cal_bz);
    tilt.zeroed = true;
    ++revision;
    LOG_INF("Zero IMU definido (botao 5): nova referencia de pitch/roll/yaw");
  }
  k_mutex_unlock(&controls_lock);
}

void orc_controls_status(uint8_t value[ORC_CONTROLS_STATUS_SIZE])
{
  k_mutex_lock(&controls_lock, K_FOREVER);
  value[0] = 1;
  value[1] = (gate.enabled ? BIT(0) : 0) | (gate.calibrating ? BIT(1) : 0) | (tilt.zeroed ? BIT(2) : 0)
      | (tilt.valid && k_uptime_get_32() - tilt.sampled_ms <= 100 ? BIT(3) : 0) | (gate.open ? BIT(4) : 0)
      | (gate.error ? BIT(5) : 0);
  sys_put_le16(gate.threshold, value + 2);
  sys_put_le16(gate.rate ? MIN(500U, gate.measured * 1000U / gate.rate) : 0, value + 4);
  sys_put_le16(revision, value + 6);
  k_mutex_unlock(&controls_lock);
}

#define ORC_HAS_BUTTONS (DT_NODE_HAS_PROP(DT_ALIAS(sw0), gpios) || DT_NODE_HAS_PROP(DT_ALIAS(sw1), gpios) \
    || DT_NODE_HAS_PROP(DT_ALIAS(sw3), gpios) || DT_NODE_HAS_PROP(DT_ALIAS(sw4), gpios))

enum orc_button_id {
#if DT_NODE_HAS_PROP(DT_ALIAS(sw0), gpios)
  BTN_VOL_DOWN,
#endif
#if DT_NODE_HAS_PROP(DT_ALIAS(sw1), gpios)
  BTN_VOL_UP,
#endif
#if DT_NODE_HAS_PROP(DT_ALIAS(sw3), gpios)
  BTN_GATE,
#endif
#if DT_NODE_HAS_PROP(DT_ALIAS(sw4), gpios)
  BTN_ZERO_IMU,
#endif
  BTN_COUNT
};

#if ORC_HAS_BUTTONS
static struct {
  struct gpio_dt_spec gpio;
  bool raw, stable;
  int64_t changed;
} buttons[BTN_COUNT] = {
#if DT_NODE_HAS_PROP(DT_ALIAS(sw0), gpios)
  [BTN_VOL_DOWN] = { .gpio = GPIO_DT_SPEC_GET(DT_ALIAS(sw0), gpios) },
#endif
#if DT_NODE_HAS_PROP(DT_ALIAS(sw1), gpios)
  [BTN_VOL_UP] = { .gpio = GPIO_DT_SPEC_GET(DT_ALIAS(sw1), gpios) },
#endif
#if DT_NODE_HAS_PROP(DT_ALIAS(sw3), gpios)
  [BTN_GATE] = { .gpio = GPIO_DT_SPEC_GET(DT_ALIAS(sw3), gpios) },
#endif
#if DT_NODE_HAS_PROP(DT_ALIAS(sw4), gpios)
  [BTN_ZERO_IMU] = { .gpio = GPIO_DT_SPEC_GET(DT_ALIAS(sw4), gpios) },
#endif
};
static bool buttons_ready;
#endif

int orc_controls_init(void)
{
#if ORC_HAS_BUTTONS
  for (size_t i = 0; i < ARRAY_SIZE(buttons); ++i) {
    if (!gpio_is_ready_dt(&buttons[i].gpio))
      return -ENODEV;
    int ret = gpio_pin_configure_dt(&buttons[i].gpio, GPIO_INPUT);
    if (ret)
      return ret;
    ret = gpio_pin_get_dt(&buttons[i].gpio);
    if (ret < 0)
      return ret;
    /* A button held during boot must be released before it can act. */
    buttons[i].raw = buttons[i].stable = ret != 0;
  }
  buttons_ready = true;
  LOG_INF("Botoes: VOL-/VOL+ (ganho do microfone, 1 dB), Botao 4 (Gate), Botao 5 (Zero IMU); debounce 40 ms");
  return 0;
#else
  return -ENOTSUP;
#endif
}

void orc_controls_poll(void)
{
  k_mutex_lock(&controls_lock, K_FOREVER);
  bool timed_out = gate.calibrating && k_uptime_get() >= gate.deadline;
  k_mutex_unlock(&controls_lock);
  if (timed_out)
    orc_controls_audio_gap();
#if ORC_HAS_BUTTONS
  if (!buttons_ready)
    return;
  int64_t now = k_uptime_get();
  for (size_t i = 0; i < ARRAY_SIZE(buttons); ++i) {
    int value = gpio_pin_get_dt(&buttons[i].gpio);
    if (value < 0)
      continue;
    bool pressed = value != 0;
    if (pressed != buttons[i].raw) {
      buttons[i].raw = pressed;
      buttons[i].changed = now;
    }
    if (pressed != buttons[i].stable && now - buttons[i].changed >= 40) {
      buttons[i].stable = pressed;
      if (pressed) {
#if DT_NODE_HAS_PROP(DT_ALIAS(sw0), gpios)
        if (i == BTN_VOL_DOWN) {
          board_audio_pga_gain_adjust(-1);
          LOG_INF("Botao VOL- pressionado -> PGA: %u dB, digital: %d dB", board_audio_get_pga_gain(),
              board_audio_get_digital_gain());
        }
#endif
#if DT_NODE_HAS_PROP(DT_ALIAS(sw1), gpios)
        if (i == BTN_VOL_UP) {
          board_audio_pga_gain_adjust(+1);
          LOG_INF("Botao VOL+ pressionado -> PGA: %u dB, digital: %d dB", board_audio_get_pga_gain(),
              board_audio_get_digital_gain());
        }
#endif
#if DT_NODE_HAS_PROP(DT_ALIAS(sw3), gpios)
        if (i == BTN_GATE)
          sensor_hub_gate_toggle();
#endif
#if DT_NODE_HAS_PROP(DT_ALIAS(sw4), gpios)
        if (i == BTN_ZERO_IMU)
          zero_imu();
#endif
      }
    }
  }
#endif
}
