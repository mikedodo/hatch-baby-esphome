#pragma once

#include <cstddef>
#include <cstdint>

#include "esphome/core/automation.h"
#include "esphome/core/component.h"
#include "esphome/core/hal.h"
#include "esphome/components/i2c/i2c.h"

#ifdef USE_HATCH_BABY_TOUCH
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif
#ifdef USE_HATCH_BABY_LIGHT
#include "esphome/components/light/light_state.h"
#endif
#ifdef USE_HATCH_BABY_AUDIO
#include "esphome/components/media_player/media_player.h"
#include "esphome/components/speaker/speaker.h"
#endif

namespace esphome::hatch_baby {

// Status LED colors on 0x55 register 0x10 (mirrors hatch_status_led color codes).
enum StatusLedColor : uint8_t {
  STATUS_LED_OFF = 0,
  STATUS_LED_COLOR1 = 1,  // red / amber depending on LED hardware polarity
  STATUS_LED_COLOR2 = 2,  // green
  STATUS_LED_BOTH = 3,    // both dies lit (amber / yellow)
};

class SliderTrigger;

/// Rest Baby (hw_type 6, 11.0.0) co-processor (0x55) and NTP8918 audio amplifier (0x2A) controller.
class HatchBaby : public Component {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  // Run after I2C bus setup (BUS=1000) and before i2s_audio/light/sd_cache/display (IO/HARDWARE).
  float get_setup_priority() const override { return setup_priority::BUS - 10.0f; }

  void set_i2c_bus(i2c::I2CBus *bus) { this->bus_ = bus; }
  void set_address(uint8_t address) { this->mcu_address_ = address; }
  void set_amp_address(uint8_t address) { this->amp_address_ = address; }
  void set_reset_pin(InternalGPIOPin *pin) { this->reset_pin_ = pin; }
  void set_interrupt_pin(InternalGPIOPin *pin) { this->interrupt_pin_ = pin; }
  void set_bclk_pin(uint8_t pin) { this->bclk_pin_ = pin; }

#ifdef USE_HATCH_BABY_TOUCH
  void set_touch_sensor(binary_sensor::BinarySensor *sensor) { this->touch_sensor_ = sensor; }
#endif
#ifdef USE_HATCH_BABY_LIGHT
  void set_light(light::LightState *light) { this->light_ = light; }
#endif
#ifdef USE_HATCH_BABY_AUDIO
  void set_media_player(media_player::MediaPlayer *player) { this->player_ = player; }
  void set_speaker(speaker::Speaker *speaker) { this->speaker_ = speaker; }
  void set_amplifier_problem_sensor(binary_sensor::BinarySensor *sensor) { this->amp_problem_sensor_ = sensor; }
#endif

  void add_on_slider_callback(std::function<void(int)> &&callback) { this->slider_callbacks_.push_back(std::move(callback)); }
  void add_on_knock_callback(std::function<void()> &&callback) { this->knock_callbacks_.push_back(std::move(callback)); }

  // Virtual GPIO outputs on 0x55 reg 0x16 (bit 0 = LED_EN, bit 2 = SD_EN, bit 3 = AMP_RST_N).
  void set_mcu_pin_mode(uint8_t pin, gpio::Flags flags);
  bool read_mcu_pin(uint8_t pin);
  void write_mcu_pin(uint8_t pin, bool value);

  // 7-segment display control over 0x55 (reg 0x19..0x1d, reg 0x20..0x21).
  bool write_display_chars(const char chars[4], bool colon);
  bool write_display_brightness(uint16_t brightness_16, bool enable);

  // Status LEDs on 0x55 reg 0x10 (led 0: bits 1/0, led 1: bits 5/4).
  bool set_status_led(uint8_t led, uint8_t color);
  uint8_t get_status_led(uint8_t led) const { return led < 2 ? this->status_leds_[led] : 0; }

  bool mcu_ready() const { return this->mcu_ready_; }
  bool amp_ready() const { return this->amp_ready_; }

 protected:
  static void IRAM_ATTR gpio_intr(HatchBaby *arg);

  bool read_reg_(uint8_t address, uint8_t reg, uint8_t *data, size_t len = 1);
  bool write_reg_(uint8_t address, uint8_t reg, uint8_t value);
  bool write_regs_(uint8_t address, uint8_t reg, const uint8_t *data, size_t len);

  bool init_mcu_();
  bool set_mcu_gpio_out_(uint8_t pin, bool value);
  bool write_display_ctrl_(uint8_t ctrl);

  bool init_amp_();
  bool set_amp_enabled_(bool enable);
  bool init_accel_();

  void poll_touch_and_slider_(uint32_t now);
  void update_led_enable_(uint32_t now);
  void update_amp_enable_(uint32_t now);

  i2c::I2CBus *bus_{nullptr};
  uint8_t mcu_address_{0x55};
  uint8_t amp_address_{0x2A};
  InternalGPIOPin *reset_pin_{nullptr};
  InternalGPIOPin *interrupt_pin_{nullptr};
  uint8_t bclk_pin_{26};

#ifdef USE_HATCH_BABY_TOUCH
  binary_sensor::BinarySensor *touch_sensor_{nullptr};
#endif
#ifdef USE_HATCH_BABY_LIGHT
  light::LightState *light_{nullptr};
  bool led_enabled_{false};
  uint32_t led_off_since_{0};
#endif
#ifdef USE_HATCH_BABY_AUDIO
  media_player::MediaPlayer *player_{nullptr};
  speaker::Speaker *speaker_{nullptr};
  binary_sensor::BinarySensor *amp_problem_sensor_{nullptr};
  bool amp_enabled_{false};
  uint32_t amp_idle_since_{0};
  bool amp_problem_{false};
#endif

  std::vector<std::function<void(int)>> slider_callbacks_;
  std::vector<std::function<void()>> knock_callbacks_;

  bool mcu_ready_{false};
  bool amp_ready_{false};
  uint8_t mcu_hw_id_{0};
  uint8_t accel_address_{0};
  uint8_t accel_id_{0};
  const char *accel_name_{"none"};
  uint8_t mcu_gpio_out_{0x08};  // pin 3 high (amp reset released) by default
  uint8_t mcu_out_mask_{0};
  uint8_t mcu_out_desired_{0};
  uint8_t display_ctrl_{0x05};  // char mode + display on
  bool display_ctrl_known_{false};
  uint8_t status_leds_[2]{STATUS_LED_OFF, STATUS_LED_OFF};
  uint8_t status_led_reg_{0};

  volatile bool irq_pending_{false};
  uint32_t last_poll_ms_{0};
  bool touch_pressed_{false};
  bool touch_published_{false};
  bool knock_active_{false};
};

/// Virtual GPIO pin exposed by the Rest Baby 0x55 co-processor (e.g. pin 2 = SD power).
class HatchBabyPin final : public GPIOPin, public Parented<HatchBaby> {
 public:
  void setup() override { this->pin_mode(this->flags_); }
  void pin_mode(gpio::Flags flags) override { this->parent_->set_mcu_pin_mode(this->pin_, flags); }
  bool digital_read() override { return this->parent_->read_mcu_pin(this->pin_) != this->inverted_; }
  void digital_write(bool value) override { this->parent_->write_mcu_pin(this->pin_, value != this->inverted_); }
  size_t dump_summary(char *buffer, size_t len) const override;
  gpio::Flags get_flags() const override { return this->flags_; }

  void set_pin(uint8_t pin) { this->pin_ = pin; }
  void set_inverted(bool inverted) { this->inverted_ = inverted; }
  void set_flags(gpio::Flags flags) { this->flags_ = flags; }

 protected:
  uint8_t pin_{0};
  bool inverted_{false};
  gpio::Flags flags_{gpio::FLAG_NONE};
};

class SliderTrigger final : public Trigger<int> {
 public:
  explicit SliderTrigger(HatchBaby *parent) {
    parent->add_on_slider_callback([this](int delta) { this->trigger(delta); });
  }
};

class KnockTrigger final : public Trigger<> {
 public:
  explicit KnockTrigger(HatchBaby *parent) {
    parent->add_on_knock_callback([this]() { this->trigger(); });
  }
};

}  // namespace esphome::hatch_baby
