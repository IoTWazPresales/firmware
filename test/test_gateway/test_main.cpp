// The gateway card's software against a stand-in for the card. Run with: pio test -e native
#include <unity.h>
#include <memory>
#include "fake_sx1302.h"
#include "ng_controller.h"
#include "ng_crypto.h"
#include "ng_gateway.h"
#include "ng_lorawan.h"
#include "sx1302_port.h"
#include "virtual_board.h"

using namespace ng;
static std::unique_ptr<FakeSx1302> card;
void setUp() {
  card.reset(new FakeSx1302);
  sx1302_port.spi = [](const uint8_t* t, uint8_t* r, size_t n) { return card->spi(t, r, n); };
  sx1302_port.wait_us = [](uint32_t us) { if (!card->frozen) card->us += us; };
  sx1302_port.temperature = [] { return 30.0f; };
}
void tearDown() {}

void test_joins_a_sensor() {
  ngsim::VirtualBoard b; b.clock = 1767247200; Controller c(b); c.begin();
  Gateway g; std::string err; TEST_ASSERT_TRUE_MESSAGE(g.start(err), err.c_str());
  auto& w = *c.wireless; w.loraRadio.ok = true;
  TEST_ASSERT_EQUAL_STRING("", w.lora.add("0102030405060708", "", "2B7E151628AED2A6ABF7158809CF4F3C", "Bed").c_str());
  Bytes key = w.lora.devices[0].appKey;
  Bytes join = {0, 0, 0, 0, 0, 0, 0, 0, 0, 8, 7, 6, 5, 4, 3, 2, 1, 1, 0}; uint8_t m[16];
  Aes128(key.data()).cmac(join.data(), join.size(), m); join.insert(join.end(), m, m + 4);
  card->deliver(join, 1, 9); uint32_t at = card->us;
  TEST_ASSERT_TRUE(g.poll(w, 1000));
  TEST_ASSERT_EQUAL(0, g.damaged);
  TEST_ASSERT_EQUAL(1, g.received);
  TEST_ASSERT_EQUAL(0, g.refused);
  TEST_ASSERT_EQUAL(1, g.sent); TEST_ASSERT_TRUE(w.lora.devices[0].joined);
  auto& s = card->sent.at(0);
  TEST_ASSERT_EQUAL_HEX8(0x20, s.data[0]); TEST_ASSERT_TRUE(s.data.size() == 17 || s.data.size() == 33);
  TEST_ASSERT_FLOAT_WITHIN(0.001, 868.3f, (float)s.mhz);
  // Five seconds after the end of the request, corrected for the delays inside the card
  TEST_ASSERT_INT_WITHIN(12000, 5000000, (int)(s.at - at));
}
void test_damaged_and_garbage() {
  ngsim::VirtualBoard b; Controller c(b); c.begin(); Gateway g; std::string err; TEST_ASSERT_TRUE(g.start(err));
  card->deliver({1, 2, 3, 4, 5}, 0, 7, true); g.poll(*c.wireless, 1000); TEST_ASSERT_EQUAL(1, g.damaged); TEST_ASSERT_EQUAL(0, g.received);
  uint32_t x = 7;
  for (int i = 0; i < 300; i++) { std::vector<uint8_t> j(x % 900); for (auto& v : j) { x = x * 1103515245 + 12345; v = x >> 16; } if (i % 2 && j.size() > 2) { j[0] = 0xA5; j[1] = 0xC0; } card->fifo = j; g.poll(*c.wireless, 1000); x = x * 1103515245 + 12345; }
  card->fifo.clear(); while (g.poll(*c.wireless, 1000) && g.received + g.damaged < 1) {}
}
void test_missing_or_dead_card() {
  ngsim::VirtualBoard b; Controller c(b); c.begin(); Gateway g; std::string err;
  card->present = false; TEST_ASSERT_FALSE(g.start(err)); TEST_ASSERT_TRUE(err.find("does not answer") != std::string::npos);
  card->present = true; TEST_ASSERT_TRUE(g.start(err)); g.poll(*c.wireless, 1000);
  card->present = false; bool ok = true; for (int i = 0; i < 10 && ok; i++) ok = g.poll(*c.wireless, 2000 + i * 10); TEST_ASSERT_FALSE(ok);
  card->present = true; TEST_ASSERT_TRUE(g.start(err)); card->frozen = true; ok = true; for (int i = 0; i < 6 && ok; i++) ok = g.poll(*c.wireless, 10000 + i * 6000); TEST_ASSERT_FALSE(ok);
}
int main() { UNITY_BEGIN(); RUN_TEST(test_joins_a_sensor); RUN_TEST(test_damaged_and_garbage); RUN_TEST(test_missing_or_dead_card); return UNITY_END(); }
