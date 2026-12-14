#include <gtest/gtest.h>

#include <cstdint>
#include <span>

#include "esphome/components/modbus_controller/modbus_controller.h"

namespace esphome::modbus_controller::testing {

// A probe must come due exactly once per offline_skip_updates + 1 cycles from the trip point,
// for every phase between the trip cycle and the update counter. Pins the regression where a
// probe additionally required a range's skip_updates cadence to coincide, which some phase
// combinations never satisfy - the device then never polled again.
TEST(OfflineRetryCadence, DueOncePerWindowForEveryPhase) {
  for (uint16_t skip = 0; skip <= 5; skip++) {
    const uint16_t period = skip + 1;
    for (uint16_t offline_at = 0; offline_at <= 7; offline_at++) {
      uint16_t due_count = 0;
      for (uint32_t counter = offline_at; counter < offline_at + 4u * period; counter++) {
        if (offline_retry_due(static_cast<uint16_t>(counter), offline_at, skip))
          due_count++;
      }
      EXPECT_EQ(due_count, 4) << "skip=" << skip << " offline_at=" << offline_at;
    }
  }
}

// The first probe goes out within one window of going offline: after at most skip skipped cycles.
TEST(OfflineRetryCadence, FirstProbeWithinOneWindow) {
  for (uint16_t skip = 0; skip <= 5; skip++) {
    for (uint16_t offline_at = 0; offline_at <= 7; offline_at++) {
      uint16_t counter = offline_at;
      uint16_t skipped = 0;
      while (!offline_retry_due(counter, offline_at, skip)) {
        counter++;
        skipped++;
        ASSERT_LE(skipped, skip) << "skip=" << skip << " offline_at=" << offline_at;
      }
    }
  }
}

// The cadence neither stretches nor collapses when update_counter_ wraps past 65535.
TEST(OfflineRetryCadence, SurvivesCounterWraparound) {
  const uint16_t skip = 2;  // period 3
  const uint16_t offline_at = 65530;
  uint16_t counter = offline_at;
  uint16_t due_count = 0;
  for (int i = 0; i < 30; i++) {  // crosses the wrap mid-run
    if (offline_retry_due(counter, offline_at, skip))
      due_count++;
    counter++;
  }
  EXPECT_EQ(due_count, 10);
}

// A 60-cycle window does not divide 65536. A long outage must not shorten the window at wrap.
TEST(OfflineRetryCadence, ControllerKeepsFullWindowsAcrossCounterWraps) {
  class ProbeHub : public modbus::ModbusClientHub {
   public:
    void discard_probe() {
      this->clear_tx_queue_for_address(1);
      this->sweep_();
    }
  } hub;
  class ProbeInput : public SensorItem {
   public:
    void parse_and_publish(std::span<const uint8_t>) override {}
  } input;
  input.register_type = modbus::EntityType::COIL;
  input.set_address(0);
  ModbusController controller(&hub, 1);
  controller.add_sensor_item(&input);
  controller.setup();
  controller.set_offline_skip_updates(59);
  controller.set_online(false, 1, 0);

  for (uint32_t tick = 1; tick <= 131072; ++tick) {
    controller.update();
    const bool due = tick % 60 == 0;
    ASSERT_EQ(!hub.tx_buffer_empty(), due) << "tick=" << tick;
    if (due)
      hub.discard_probe();
  }
}

}  // namespace esphome::modbus_controller::testing
