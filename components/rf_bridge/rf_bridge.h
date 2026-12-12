#pragma once

#include <utility>
#include <vector>

#include "esphome/core/component.h"
#include "esphome/components/uart/uart.h"
#include "esphome/core/automation.h"
#include "rf_bridge_protocol.h"

namespace esphome::rf_bridge {

static const uint8_t RF_MESSAGE_SIZE = 9;
static const uint8_t RF_CODE_ACK = 0xA0;
static const uint8_t RF_CODE_LEARN = 0xA1;
static const uint8_t RF_CODE_LEARN_KO = 0xA2;
static const uint8_t RF_CODE_LEARN_OK = 0xA3;
static const uint8_t RF_CODE_RFIN = 0xA4;
static const uint8_t RF_CODE_RFOUT = 0xA5;
static const uint8_t RF_CODE_ADVANCED_RFIN = 0xA6;
static const uint8_t RF_CODE_SNIFFING_ON = 0xA6;
static const uint8_t RF_CODE_SNIFFING_OFF = 0xA7;
static const uint8_t RF_CODE_RFOUT_NEW = 0xA8;
static const uint8_t RF_CODE_LEARN_NEW = 0xA9;
static const uint8_t RF_CODE_LEARN_KO_NEW = 0xAA;
static const uint8_t RF_CODE_LEARN_OK_NEW = 0xAB;
static const uint8_t RF_CODE_RFOUT_BUCKET = 0xB0;
static const uint8_t RF_CODE_BEEP = 0xC0;
static const uint8_t RF_DEBOUNCE = 200;
static const size_t MAX_RX_BUFFER_SIZE = 512;

struct RFBridgeData {
  uint16_t sync;
  uint16_t low;
  uint16_t high;
  uint32_t code;
};

struct RFBridgeAdvancedData {
  uint8_t length;
  uint8_t protocol;
  std::string code;
};

class RFBridgeComponent : public uart::UARTDevice, public Component {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  template<typename F> void add_on_code_received_callback(F &&callback) {
    this->data_callback_.add(std::forward<F>(callback));
  }
  template<typename F> void add_on_advanced_code_received_callback(F &&callback) {
    this->advanced_data_callback_.add(std::forward<F>(callback));
  }
  template<typename F> void add_on_bucket_received_callback(F &&callback) {
    this->bucket_data_callback_.add(std::forward<F>(callback));
  }
  void send_code(RFBridgeData data);
  void send_advanced_code(const RFBridgeAdvancedData &data);
  void learn();
  void start_advanced_sniffing();
  void stop_advanced_sniffing();
  void start_bucket_sniffing();
  void send_raw(const std::string &code);
  // Compile-time OB38S003 transmit compensation, in microseconds subtracted
  // from each referenced bucket of an outbound B0 frame. 0 (the default) skips the
  // offset rewrite but NOT the bucket floor: send_raw still raises every
  // REFERENCED bucket shorter than B0_MIN_BUCKET_US to 100 us at every offset
  // (unreferenced table entries are never rewritten), and still drops a
  // MALFORMED B0 frame. See b0_with_bucket_offset and
  // b0_floor_referenced_buckets in rf_bridge_protocol.h.
  void set_tx_bucket_offset_us(uint16_t offset_us) { this->tx_bucket_offset_us_ = offset_us; }
  // The one place anything may read the effective offset. The package publishes
  // it on retained /info through this getter rather than splicing the YAML
  // substitution into the payload lambda: `073` survives config validation as
  // decimal 73 but compiles as octal 59, so a spliced literal can advertise a
  // number the wire never used.
  uint16_t get_tx_bucket_offset_us() const { return this->tx_bucket_offset_us_; }
  void beep(uint16_t ms);
  // True while no received frame is mid-parse. The package's B1 keepalive
  // re-arm gates on this so it never clips a capture that is being delivered.
  bool receive_idle() const { return this->rx_buffer_.empty(); }

 protected:
  void finish_bucket_capture_(bool publish);
  void reset_receive_state_();
  bool parse_bridge_byte_(uint8_t byte);
  void write_byte_str_(const std::string &codes);
  // Once-per-minute gate for the floored-bucket warning, first occurrence
  // always through. Per instance, not a function-static: the condition is a
  // property of one bridge's configured offset, and every repeat of every
  // dispatch calls send_raw.
  bool clamp_log_due_(uint32_t now_ms);

  std::vector<uint8_t> rx_buffer_;
  uint32_t last_bridge_byte_{0};
  bool bucket_candidate_{false};
  uint16_t tx_bucket_offset_us_{0};
  uint32_t last_clamp_log_ms_{0};
  bool clamp_logged_{false};

  CallbackManager<void(RFBridgeData)> data_callback_;
  CallbackManager<void(RFBridgeAdvancedData)> advanced_data_callback_;
  CallbackManager<void(std::string)> bucket_data_callback_;
};

template<typename... Ts> class RFBridgeSendCodeAction : public Action<Ts...> {
 public:
  RFBridgeSendCodeAction(RFBridgeComponent *parent) : parent_(parent) {}
  TEMPLATABLE_VALUE(uint16_t, sync)
  TEMPLATABLE_VALUE(uint16_t, low)
  TEMPLATABLE_VALUE(uint16_t, high)
  TEMPLATABLE_VALUE(uint32_t, code)

  void play(const Ts &...x) {
    RFBridgeData data{};
    data.sync = this->sync_.value(x...);
    data.low = this->low_.value(x...);
    data.high = this->high_.value(x...);
    data.code = this->code_.value(x...);
    this->parent_->send_code(data);
  }

 protected:
  RFBridgeComponent *parent_;
};

template<typename... Ts> class RFBridgeSendAdvancedCodeAction : public Action<Ts...> {
 public:
  RFBridgeSendAdvancedCodeAction(RFBridgeComponent *parent) : parent_(parent) {}
  TEMPLATABLE_VALUE(uint8_t, length)
  TEMPLATABLE_VALUE(uint8_t, protocol)
  TEMPLATABLE_VALUE(std::string, code)

  void play(const Ts &...x) {
    RFBridgeAdvancedData data{};
    data.length = this->length_.value(x...);
    data.protocol = this->protocol_.value(x...);
    data.code = this->code_.value(x...);
    this->parent_->send_advanced_code(data);
  }

 protected:
  RFBridgeComponent *parent_;
};

template<typename... Ts> class RFBridgeLearnAction : public Action<Ts...> {
 public:
  RFBridgeLearnAction(RFBridgeComponent *parent) : parent_(parent) {}

  void play(const Ts &...) { this->parent_->learn(); }

 protected:
  RFBridgeComponent *parent_;
};

template<typename... Ts> class RFBridgeStartAdvancedSniffingAction : public Action<Ts...> {
 public:
  RFBridgeStartAdvancedSniffingAction(RFBridgeComponent *parent) : parent_(parent) {}

  void play(const Ts &...) { this->parent_->start_advanced_sniffing(); }

 protected:
  RFBridgeComponent *parent_;
};

template<typename... Ts> class RFBridgeStopAdvancedSniffingAction : public Action<Ts...> {
 public:
  RFBridgeStopAdvancedSniffingAction(RFBridgeComponent *parent) : parent_(parent) {}

  void play(const Ts &...) { this->parent_->stop_advanced_sniffing(); }

 protected:
  RFBridgeComponent *parent_;
};

template<typename... Ts> class RFBridgeStartBucketSniffingAction : public Action<Ts...> {
 public:
  RFBridgeStartBucketSniffingAction(RFBridgeComponent *parent) : parent_(parent) {}

  void play(const Ts &...) { this->parent_->start_bucket_sniffing(); }

 protected:
  RFBridgeComponent *parent_;
};

template<typename... Ts> class RFBridgeSendRawAction : public Action<Ts...> {
 public:
  RFBridgeSendRawAction(RFBridgeComponent *parent) : parent_(parent) {}
  TEMPLATABLE_VALUE(std::string, raw)

  void play(const Ts &...x) { this->parent_->send_raw(this->raw_.value(x...)); }

 protected:
  RFBridgeComponent *parent_;
};

template<typename... Ts> class RFBridgeBeepAction : public Action<Ts...> {
 public:
  RFBridgeBeepAction(RFBridgeComponent *parent) : parent_(parent) {}
  TEMPLATABLE_VALUE(uint16_t, duration)

  void play(const Ts &...x) { this->parent_->beep(this->duration_.value(x...)); }

 protected:
  RFBridgeComponent *parent_;
};

}  // namespace esphome::rf_bridge
