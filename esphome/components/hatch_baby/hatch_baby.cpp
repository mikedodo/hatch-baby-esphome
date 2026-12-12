#include "hatch_baby.h"
#include "ntp8918_init_table.h"

#include <algorithm>
#include <array>
#include <cstring>

#include <driver/gpio.h>
#include <driver/ledc.h>

#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

namespace esphome::hatch_baby {

static const char *const TAG = "hatch_baby";

// 0x55 Display/Touch MCU registers (extracted from Rest Baby 11.1.650 dt struct @ 0x3f482024).
static constexpr uint8_t REG_MCU_HW_ID = 0x00;
static constexpr uint8_t REG_MCU_INT_EN = 0x0E;
static constexpr uint8_t REG_MCU_INT_STATUS = 0x0F;
static constexpr uint8_t REG_MCU_STATUS_LED = 0x10;
static constexpr uint8_t REG_MCU_GPIO_DIR = 0x15;
static constexpr uint8_t REG_MCU_GPIO_OUT = 0x16;
static constexpr uint8_t REG_MCU_GPIO_IN = 0x17;
static constexpr uint8_t REG_MCU_DISP_CHARS = 0x19;  // 4 ASCII bytes (0x19..0x1C) + ctrl (0x1D)
static constexpr uint8_t REG_MCU_DISP_CTRL = 0x1D;
static constexpr uint8_t REG_MCU_DISP_BRIGHT = 0x20;  // 2 bytes big-endian (0x20..0x21)
static constexpr uint8_t REG_MCU_TOUCH_PAD = 0x23;    // bit 0 inverted = top touch pad pressed
static constexpr uint8_t REG_MCU_TOUCH_SLIDER = 0x24; // signed int8 delta

static constexpr uint8_t CTRL_CHAR_MODE = 0x01;
static constexpr uint8_t CTRL_COLON = 0x02;
static constexpr uint8_t CTRL_ENABLE = 0x04;

static constexpr uint8_t PIN_LED_EN = 0;
static constexpr uint8_t PIN_SD_EN = 2;
static constexpr uint8_t PIN_AMP_RST_N = 3;

// NTP8918 registers (0x2A).
static constexpr uint8_t REG_AMP_AUDIO_FMT = 0x00;
static constexpr uint8_t REG_AMP_MCLK_FREQ = 0x02;
static constexpr uint8_t REG_AMP_MASTER_VOL = 0x0C;
static constexpr uint8_t REG_AMP_FINE_VOL = 0x16;
static constexpr uint8_t REG_AMP_SOFT_MUTE = 0x33;
static constexpr uint8_t REG_AMP_PWM_ONOFF = 0x34;
static constexpr uint8_t REG_AMP_PWM_MASK = 0x35;
static constexpr uint8_t REG_AMP_GLITCH_FLT = 0x66;
static constexpr uint8_t REG_AMP_ERR_STATUS = 0x75;

static constexpr uint32_t BCLK_BOOT_FREQ_HZ = 2822400;  // 0x690 * 0x690 from ntp8918_amplifier_reset
static constexpr uint32_t LED_KEEP_ON_MS = 2000;
static constexpr uint32_t AMP_IDLE_MUTE_MS = 500;
static constexpr uint32_t TOUCH_POLL_ACTIVE_MS = 20;
static constexpr uint32_t TOUCH_POLL_IDLE_MS = 100;

static void sd_pins_low() {
  for (gpio_num_t pin : {GPIO_NUM_14, GPIO_NUM_15, GPIO_NUM_2}) {
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
    gpio_set_level(pin, 0);
  }
}

static void sd_pins_reset() {
  for (gpio_num_t pin : {GPIO_NUM_14, GPIO_NUM_15, GPIO_NUM_2}) {
    gpio_reset_pin(pin);
  }
}

void HatchBaby::setup() {
  if (this->bus_ == nullptr) {
    ESP_LOGE(TAG, "I2C bus not configured");
    this->mark_failed();
    return;
  }

  if (this->interrupt_pin_ != nullptr) {
    this->interrupt_pin_->setup();
    this->interrupt_pin_->attach_interrupt(&HatchBaby::gpio_intr, this, gpio::INTERRUPT_FALLING_EDGE);
  }

  // Pulse active-high reset on 0x55 MCU (GPIO12: HIGH 10 ms -> LOW 120 ms).
  if (this->reset_pin_ != nullptr) {
    this->reset_pin_->setup();
    this->reset_pin_->digital_write(true);
    delay(10);
    this->reset_pin_->digital_write(false);
    delay(120);
  }

  for (int attempt = 0; attempt < 5 && !this->mcu_ready_; attempt++) {
    if (this->init_mcu_())
      break;
    delay(100);
  }
  if (!this->mcu_ready_) {
    ESP_LOGE(TAG, "Failed to initialize 0x%02X display/touch MCU", this->mcu_address_);
    this->status_set_warning();
    return;
  }

  if (!this->init_amp_()) {
    ESP_LOGW(TAG, "Failed to initialize NTP8918 amplifier at 0x%02X", this->amp_address_);
    this->status_set_warning();
  }

  this->init_accel_();

  uint8_t dummy = 0;
  this->read_reg_(this->mcu_address_, REG_MCU_INT_STATUS, &dummy, 1);
  if (this->read_reg_(this->mcu_address_, REG_MCU_GPIO_IN, &dummy, 1))
    this->knock_active_ = (dummy & 0x02) == 0;
}

void HatchBaby::loop() {
  if (!this->mcu_ready_)
    return;
  const uint32_t now = millis();
  this->poll_touch_and_slider_(now);
  this->update_led_enable_(now);
  this->update_amp_enable_(now);
}

void HatchBaby::dump_config() {
  ESP_LOGCONFIG(TAG, "Hatch Rest Baby:");
  ESP_LOGCONFIG(TAG, "  Display/Touch MCU: 0x%02X (%s, HW ID 0x%02X)", this->mcu_address_,
                this->mcu_ready_ ? "ready" : "failed", this->mcu_hw_id_);
  LOG_PIN("  Reset Pin: ", this->reset_pin_);
  LOG_PIN("  Interrupt Pin: ", this->interrupt_pin_);
  ESP_LOGCONFIG(TAG, "  NTP8918 Amp: 0x%02X (%s, BCLK GPIO%u)", this->amp_address_,
                this->amp_ready_ ? "ready" : "failed", this->bclk_pin_);
  if (this->accel_address_ != 0)
    ESP_LOGCONFIG(TAG, "  Accelerometer: %s at 0x%02X (ID 0x%02X)", this->accel_name_, this->accel_address_,
                  this->accel_id_);
  else
    ESP_LOGCONFIG(TAG, "  Accelerometer: not detected");
}

void IRAM_ATTR HatchBaby::gpio_intr(HatchBaby *arg) { arg->irq_pending_ = true; }

bool HatchBaby::read_reg_(uint8_t address, uint8_t reg, uint8_t *data, size_t len) {
  if (this->bus_ == nullptr || data == nullptr || len == 0)
    return false;
  return this->bus_->write_readv(address, &reg, 1, data, len) == i2c::ERROR_OK;
}

bool HatchBaby::write_reg_(uint8_t address, uint8_t reg, uint8_t value) {
  return this->write_regs_(address, reg, &value, 1);
}

bool HatchBaby::write_regs_(uint8_t address, uint8_t reg, const uint8_t *data, size_t len) {
  if (this->bus_ == nullptr || (len > 0 && data == nullptr) || len > 32)
    return false;
  uint8_t buf[33];
  buf[0] = reg;
  if (len > 0)
    memcpy(buf + 1, data, len);
  return this->bus_->write_readv(address, buf, len + 1, nullptr, 0) == i2c::ERROR_OK;
}

bool HatchBaby::init_mcu_() {
  uint8_t hw_id = 0;
  if (!this->read_reg_(this->mcu_address_, REG_MCU_HW_ID, &hw_id, 1))
    return false;
  this->mcu_hw_id_ = hw_id;

  // Stock dt config (0x3f482024): dir = 0x02 (pin 1 input), initial out = 0x08 (amp reset high).
  this->mcu_gpio_out_ = (this->mcu_gpio_out_ & ~this->mcu_out_mask_) | (this->mcu_out_desired_ & this->mcu_out_mask_);
  if ((this->mcu_out_mask_ & (1u << PIN_AMP_RST_N)) == 0)
    this->mcu_gpio_out_ |= (1u << PIN_AMP_RST_N);

  uint8_t gpio_cfg[2] = {0x02, this->mcu_gpio_out_};
  if (!this->write_regs_(this->mcu_address_, REG_MCU_GPIO_DIR, gpio_cfg, sizeof(gpio_cfg)))
    return false;

  // Enable GPIO (bit 0), touch slider (bit 1), and touch pad (bit 2) interrupts.
  if (!this->write_reg_(this->mcu_address_, REG_MCU_INT_EN, 0x07))
    return false;

  // Ensure character display mode + enable, and initialize status LEDs off.
  this->display_ctrl_ = CTRL_CHAR_MODE | CTRL_ENABLE;
  this->display_ctrl_known_ = true;
  this->write_reg_(this->mcu_address_, REG_MCU_DISP_CTRL, this->display_ctrl_);
  this->write_reg_(this->mcu_address_, REG_MCU_STATUS_LED, 0x00);

  // Drain any pending touch/slider/GPIO interrupt flags so edge/status starts clean.
  uint8_t dummy = 0;
  this->read_reg_(this->mcu_address_, REG_MCU_INT_STATUS, &dummy, 1);
  this->read_reg_(this->mcu_address_, REG_MCU_GPIO_IN, &dummy, 1);
  this->read_reg_(this->mcu_address_, REG_MCU_TOUCH_SLIDER, &dummy, 1);
  if (this->read_reg_(this->mcu_address_, REG_MCU_TOUCH_PAD, &dummy, 1)) {
    this->touch_pressed_ = (dummy & 0x01) == 0;
    this->touch_published_ = this->touch_pressed_;
#ifdef USE_HATCH_BABY_TOUCH
    if (this->touch_sensor_ != nullptr)
      this->touch_sensor_->publish_initial_state(this->touch_pressed_);
#endif
  }

  this->mcu_ready_ = true;
  ESP_LOGI(TAG, "Display/touch MCU ready (HW ID 0x%02X)", this->mcu_hw_id_);
  return true;
}

bool HatchBaby::set_mcu_gpio_out_(uint8_t pin, bool value) {
  if (pin > 7)
    return false;
  const uint8_t bit = 1u << pin;
  this->mcu_out_mask_ |= bit;
  if (value)
    this->mcu_out_desired_ |= bit;
  else
    this->mcu_out_desired_ &= ~bit;

  if (!this->mcu_ready_)
    return true;

  if (pin == PIN_SD_EN) {
    if (value)
      sd_pins_reset();
    else
      sd_pins_low();
  }

  const uint8_t next = value ? (this->mcu_gpio_out_ | bit) : (this->mcu_gpio_out_ & ~bit);
  if (!this->write_reg_(this->mcu_address_, REG_MCU_GPIO_OUT, next)) {
    ESP_LOGW(TAG, "Failed writing 0x55 GPIO pin %u = %u", pin, value ? 1 : 0);
    return false;
  }
  this->mcu_gpio_out_ = next;
  return true;
}

void HatchBaby::set_mcu_pin_mode(uint8_t pin, gpio::Flags flags) {
  if (pin == PIN_SD_EN && (flags & gpio::FLAG_OUTPUT))
    this->set_mcu_gpio_out_(pin, false);
}

bool HatchBaby::read_mcu_pin(uint8_t pin) {
  if (!this->mcu_ready_ || pin > 7)
    return false;
  uint8_t val = 0;
  if (!this->read_reg_(this->mcu_address_, REG_MCU_GPIO_IN, &val, 1))
    return false;
  return (val & (1u << pin)) != 0;
}

void HatchBaby::write_mcu_pin(uint8_t pin, bool value) { this->set_mcu_gpio_out_(pin, value); }

bool HatchBaby::write_display_ctrl_(uint8_t ctrl) {
  if (!this->mcu_ready_)
    return false;
  if (!this->write_reg_(this->mcu_address_, REG_MCU_DISP_CTRL, ctrl))
    return false;
  this->display_ctrl_ = ctrl;
  this->display_ctrl_known_ = true;
  return true;
}

bool HatchBaby::write_display_chars(const char chars[4], bool colon) {
  if (!this->mcu_ready_)
    return false;
  if (!this->display_ctrl_known_) {
    uint8_t ctrl = 0;
    if (this->read_reg_(this->mcu_address_, REG_MCU_DISP_CTRL, &ctrl, 1)) {
      this->display_ctrl_ = ctrl;
      this->display_ctrl_known_ = true;
    }
  }
  uint8_t ctrl = (this->display_ctrl_ | CTRL_CHAR_MODE);
  if (colon)
    ctrl |= CTRL_COLON;
  else
    ctrl &= ~CTRL_COLON;

  uint8_t payload[5] = {
      static_cast<uint8_t>(chars[0]),
      static_cast<uint8_t>(chars[1]),
      static_cast<uint8_t>(chars[2]),
      static_cast<uint8_t>(chars[3]),
      ctrl,
  };
  if (!this->write_regs_(this->mcu_address_, REG_MCU_DISP_CHARS, payload, sizeof(payload)))
    return false;
  this->display_ctrl_ = ctrl;
  this->display_ctrl_known_ = true;
  return true;
}

bool HatchBaby::write_display_brightness(uint16_t brightness_16, bool enable) {
  if (!this->mcu_ready_)
    return false;
  uint8_t ctrl = this->display_ctrl_;
  if (enable)
    ctrl |= CTRL_ENABLE;
  else
    ctrl &= ~CTRL_ENABLE;
  if (ctrl != this->display_ctrl_ || !this->display_ctrl_known_) {
    if (!this->write_display_ctrl_(ctrl))
      return false;
  }
  uint8_t data[2] = {static_cast<uint8_t>(brightness_16 >> 8), static_cast<uint8_t>(brightness_16 & 0xFF)};
  return this->write_regs_(this->mcu_address_, REG_MCU_DISP_BRIGHT, data, sizeof(data));
}

bool HatchBaby::set_status_led(uint8_t led, uint8_t color) {
  if (!this->mcu_ready_ || led > 1 || color > STATUS_LED_BOTH)
    return false;
  const uint8_t shift = led == 0 ? 0 : 4;
  // Matches display_touch_set_status_led: bit 1/5 = color1, bit 0/4 = color2.
  uint8_t bits = 0;
  if (color & STATUS_LED_COLOR1)
    bits |= 0x02u << shift;
  if (color & STATUS_LED_COLOR2)
    bits |= 0x01u << shift;
  const uint8_t next = (this->status_led_reg_ & ~(0x03u << shift)) | bits;
  if (!this->write_reg_(this->mcu_address_, REG_MCU_STATUS_LED, next))
    return false;
  this->status_led_reg_ = next;
  this->status_leds_[led] = color;
  return true;
}

bool HatchBaby::init_amp_() {
  // Supply temporary 2.8224 MHz clock on BCLK (GPIO26) before i2s_audio allocates it, matching ntp8918_amplifier_reset.
  ledc_timer_config_t timer_cfg = {};
  timer_cfg.speed_mode = LEDC_LOW_SPEED_MODE;
  timer_cfg.duty_resolution = LEDC_TIMER_4_BIT;
  timer_cfg.timer_num = LEDC_TIMER_3;
  timer_cfg.freq_hz = BCLK_BOOT_FREQ_HZ;
  timer_cfg.clk_cfg = LEDC_AUTO_CLK;
  if (ledc_timer_config(&timer_cfg) != ESP_OK) {
    ESP_LOGE(TAG, "Failed to configure boot clock LEDC timer");
    return false;
  }

  ledc_channel_config_t ch_cfg = {};
  ch_cfg.gpio_num = this->bclk_pin_;
  ch_cfg.speed_mode = LEDC_LOW_SPEED_MODE;
  ch_cfg.channel = LEDC_CHANNEL_7;
  ch_cfg.intr_type = LEDC_INTR_DISABLE;
  ch_cfg.timer_sel = LEDC_TIMER_3;
  ch_cfg.duty = 8;  // 50% duty in 4-bit mode
  ch_cfg.hpoint = 0;
  if (ledc_channel_config(&ch_cfg) != ESP_OK) {
    ESP_LOGE(TAG, "Failed to configure boot clock LEDC channel on GPIO%u", this->bclk_pin_);
    return false;
  }

  auto release_boot_clock = [this]() {
    ledc_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_7, 0);
    gpio_reset_pin(static_cast<gpio_num_t>(this->bclk_pin_));
  };

  // Pulse amplifier reset via 0x55 pin 3 (LOW -> HIGH).
  delay(2);
  if (!this->set_mcu_gpio_out_(PIN_AMP_RST_N, false)) {
    release_boot_clock();
    return false;
  }
  delay(2);
  if (!this->set_mcu_gpio_out_(PIN_AMP_RST_N, true)) {
    release_boot_clock();
    return false;
  }
  delay(5);

  // I2C Glitch Filter Control (0x66 = 0x80).
  if (!this->write_reg_(this->amp_address_, REG_AMP_GLITCH_FLT, 0x80)) {
    ESP_LOGE(TAG, "NTP8918 glitch filter write failed");
    release_boot_clock();
    return false;
  }

  // Write PVT_CGV7 172-register DSP/DRC/EQ init sequence.
  for (const auto &entry : NTP8918_INIT_TABLE) {
    if (!this->write_regs_(this->amp_address_, entry.reg, entry.data, entry.len)) {
      ESP_LOGE(TAG, "NTP8918 init failed at reg 0x%02X", entry.reg);
      release_boot_clock();
      return false;
    }
  }

  uint8_t fmt = 0xFF, err = 0xFF;
  if (!this->read_reg_(this->amp_address_, REG_AMP_AUDIO_FMT, &fmt, 1) || (fmt & 0x01) != 0) {
    ESP_LOGE(TAG, "NTP8918 I2S slave check failed (reg 0x00 = 0x%02X)", fmt);
    release_boot_clock();
    return false;
  }
  if (!this->read_reg_(this->amp_address_, REG_AMP_ERR_STATUS, &err, 1) || (err & 0x02) != 0) {
    ESP_LOGE(TAG, "NTP8918 PLL lock failed (reg 0x75 = 0x%02X)", err);
    release_boot_clock();
    return false;
  }

  // Set 44.1/48 kHz MCLK control (0x00), 0 dB gain (0xFF / 0x00; speaker_source handles digital volume), and mute.
  this->write_reg_(this->amp_address_, REG_AMP_MCLK_FREQ, 0x00);
  this->write_reg_(this->amp_address_, REG_AMP_MASTER_VOL, 0xFF);
  this->write_reg_(this->amp_address_, REG_AMP_FINE_VOL, 0x00);
  this->write_reg_(this->amp_address_, REG_AMP_SOFT_MUTE, 0x03);
  this->write_reg_(this->amp_address_, REG_AMP_PWM_ONOFF, 0x03);

  release_boot_clock();
  this->amp_ready_ = true;
  ESP_LOGI(TAG, "NTP8918 amplifier initialized (PVT_CGV7, %u writes)",
           static_cast<unsigned>(sizeof(NTP8918_INIT_TABLE) / sizeof(NTP8918_INIT_TABLE[0])));
  return true;
}

bool HatchBaby::init_accel_() {
  // Probe stock accelerometer addresses (0x4C>>1, 0x4E>>1, 0xC4>>1) on baby_bus.
  static constexpr uint8_t ACCEL_ADDRS[] = {0x26, 0x27, 0x62};
  for (uint8_t addr : ACCEL_ADDRS) {
    uint8_t id_01 = 0, id_11 = 0;
    const bool ok_01 = this->read_reg_(addr, 0x01, &id_01, 1);
    const bool ok_11 = !ok_01 && this->read_reg_(addr, 0x11, &id_11, 1);
    if (!ok_01 && !ok_11)
      continue;

    const bool is_msa321 = (!ok_01 || id_01 != 0x13) && (ok_11 || this->read_reg_(addr, 0x11, &id_11, 1)) && id_11 == 0xDE;
    const bool is_miramems = ok_01 && id_01 == 0x13;
    if (!is_miramems && !is_msa321)
      continue;

    const char *name = is_msa321 ? "MSA321" : (addr == 0x27 ? "DA213/DA217" : "MSA311/DA260");
    if (is_miramems && addr == 0x26) {
      uint8_t probe = 0;
      if (this->read_reg_(addr, 0x34, &probe, 1) && probe == 0x55)
        name = "MSA301";
      else if (this->read_reg_(addr, 0x40, &probe, 1) && probe == 0x55)
        name = "DA260";
    }

    this->write_reg_(addr, 0x00, 0x24);  // soft reset
    delay(5);

    static constexpr uint8_t CFG_ODR[3] = {0x00, 0x0A, 0x14};   // +/-2g, ODR, normal power
    static constexpr uint8_t CFG_HYST[2] = {0x08, 0x00};        // ORIENT_HYST, Z_BLOCK
    static constexpr uint8_t CFG_INT[2] = {0x02, 0x03};         // INT1 active-low open-drain, 1s latch
    const bool ok = this->write_regs_(addr, 0x0F, CFG_ODR, sizeof(CFG_ODR)) &&
                    this->write_regs_(addr, 0x2C, CFG_HYST, sizeof(CFG_HYST)) &&
                    this->write_regs_(addr, 0x20, CFG_INT, sizeof(CFG_INT)) &&
                    this->write_reg_(addr, 0x28, 0x20) &&  // ACTIVE_TH
                    this->write_reg_(addr, 0x19, 0x04) &&  // INT_MAP_0: active -> INT1
                    this->write_reg_(addr, 0x16, 0x02);    // INT_SET_0: active Y
    if (!ok) {
      ESP_LOGW(TAG, "Failed configuring %s accelerometer at 0x%02X", name, addr);
      return false;
    }

    this->accel_address_ = addr;
    this->accel_id_ = is_msa321 ? id_11 : id_01;
    this->accel_name_ = name;
    ESP_LOGI(TAG, "Accelerometer ready: %s at 0x%02X (ID 0x%02X)", name, addr, this->accel_id_);
    return true;
  }
  return false;
}

bool HatchBaby::set_amp_enabled_(bool enable) {
  if (!this->amp_ready_)
    return false;
  bool ok = true;
  if (enable) {
    ok &= this->write_reg_(this->amp_address_, REG_AMP_PWM_MASK, 0x04);
    ok &= this->write_reg_(this->amp_address_, REG_AMP_PWM_ONOFF, 0x00);
    delay(2);
    ok &= this->write_reg_(this->amp_address_, REG_AMP_SOFT_MUTE, 0x00);
  } else {
    ok &= this->write_reg_(this->amp_address_, REG_AMP_SOFT_MUTE, 0x03);
    ok &= this->write_reg_(this->amp_address_, REG_AMP_PWM_ONOFF, 0x03);
  }
  if (ok)
    this->amp_enabled_ = enable;
#ifdef USE_HATCH_BABY_AUDIO
  if (this->amp_problem_ != !ok) {
    this->amp_problem_ = !ok;
    if (this->amp_problem_sensor_ != nullptr)
      this->amp_problem_sensor_->publish_state(this->amp_problem_);
  }
#endif
  return ok;
}

void HatchBaby::poll_touch_and_slider_(uint32_t now) {
  const bool irq_low = this->interrupt_pin_ != nullptr && !this->interrupt_pin_->digital_read();
  const bool irq = this->irq_pending_ || irq_low;
  const uint32_t period = (this->touch_pressed_ || this->knock_active_) ? TOUCH_POLL_ACTIVE_MS : TOUCH_POLL_IDLE_MS;
  if (!irq && (now - this->last_poll_ms_ < period))
    return;
  this->irq_pending_ = false;
  this->last_poll_ms_ = now;

  uint8_t status = 0;
  if (!this->read_reg_(this->mcu_address_, REG_MCU_INT_STATUS, &status, 1))
    return;

  // Co-processor GPIO input (reg 0x17; pin 1 active-low = accelerometer INT1 / knock).
  uint8_t gpio_in = 0xFF;
  if (this->read_reg_(this->mcu_address_, REG_MCU_GPIO_IN, &gpio_in, 1)) {
    const bool knock_low = (gpio_in & 0x02) == 0;
    if (knock_low && !this->knock_active_) {
      ESP_LOGD(TAG, "Knock detected (0x55 GPIO_IN=0x%02X)", gpio_in);
      for (const auto &cb : this->knock_callbacks_)
        cb();
    }
    this->knock_active_ = knock_low;
  }

  // Touch slider / rotary volume knob delta (bit 1 of reg 0x0F -> signed int8 at reg 0x24).
  if (status & 0x02) {
    uint8_t raw_delta = 0;
    if (this->read_reg_(this->mcu_address_, REG_MCU_TOUCH_SLIDER, &raw_delta, 1)) {
      const int8_t delta = static_cast<int8_t>(raw_delta);
      if (delta != 0) {
        ESP_LOGD(TAG, "Slider/knob delta: %d", delta);
        for (const auto &cb : this->slider_callbacks_)
          cb(delta);
      }
    }
  }

  // Top touch pad / volume knob press (bit 2 of reg 0x0F or periodic check so release is never stranded).
  uint8_t pad = 0;
  if (this->read_reg_(this->mcu_address_, REG_MCU_TOUCH_PAD, &pad, 1)) {
    const bool pressed = (pad & 0x01) == 0;
    if (pressed != this->touch_published_) {
      this->touch_pressed_ = pressed;
      this->touch_published_ = pressed;
      ESP_LOGD(TAG, "Touch pad %s (reg 0x23=0x%02X)", pressed ? "pressed" : "released", pad);
#ifdef USE_HATCH_BABY_TOUCH
      if (this->touch_sensor_ != nullptr)
        this->touch_sensor_->publish_state(pressed);
#endif
    }
  }
}

void HatchBaby::update_led_enable_(uint32_t now) {
#ifdef USE_HATCH_BABY_LIGHT
  if (this->light_ == nullptr)
    return;
  const bool want = this->light_->remote_values.is_on() || this->light_->current_values.is_on();
  if (want) {
    this->led_off_since_ = 0;
    if (!this->led_enabled_) {
      if (this->set_mcu_gpio_out_(PIN_LED_EN, true))
        this->led_enabled_ = true;
    }
    return;
  }
  if (!this->led_enabled_)
    return;
  if (this->led_off_since_ == 0) {
    this->led_off_since_ = now | 1u;
    return;
  }
  if (now - this->led_off_since_ >= LED_KEEP_ON_MS) {
    if (this->set_mcu_gpio_out_(PIN_LED_EN, false)) {
      this->led_enabled_ = false;
      this->led_off_since_ = 0;
    }
  }
#endif
}

void HatchBaby::update_amp_enable_(uint32_t now) {
#ifdef USE_HATCH_BABY_AUDIO
  if (!this->amp_ready_ || (this->player_ == nullptr && this->speaker_ == nullptr))
    return;
  const bool player_active =
      this->player_ != nullptr && (this->player_->state == media_player::MEDIA_PLAYER_STATE_PLAYING ||
                                   this->player_->state == media_player::MEDIA_PLAYER_STATE_ANNOUNCING);
  const bool speaker_active = this->speaker_ != nullptr && this->speaker_->is_running();
  const bool want = player_active || speaker_active;

  if (want) {
    this->amp_idle_since_ = 0;
    if (!this->amp_enabled_)
      this->set_amp_enabled_(true);
    return;
  }
  if (!this->amp_enabled_)
    return;
  if (this->amp_idle_since_ == 0) {
    this->amp_idle_since_ = now | 1u;
    return;
  }
  if (now - this->amp_idle_since_ >= AMP_IDLE_MUTE_MS) {
    this->set_amp_enabled_(false);
    this->amp_idle_since_ = 0;
  }
#endif
}

size_t HatchBabyPin::dump_summary(char *buffer, size_t len) const {
  return buf_append_printf(buffer, len, 0, "Pin %u via hatch_baby", this->pin_);
}

}  // namespace esphome::hatch_baby
