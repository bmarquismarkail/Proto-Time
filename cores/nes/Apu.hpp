#pragma once
#include <array>
#include <cstdint>

namespace NES {
struct Apu {
  static constexpr unsigned clock = 1789773, sampleRate = 48000, chunk = 256;
  struct Channel {
    std::array<uint8_t, 4> r{};
    uint16_t counter{};
    uint8_t length{}, phase{}, decay{}, divider{}, sweep{};
    bool restart{}, reload{};
    unsigned period() const { return r[2] | ((r[3] & 7u) << 8); }
    unsigned volume() const { return (r[0] & 16) ? r[0] & 15 : decay; }
    template <class A> void visit(A &ar) {
      ar(r, counter, length, phase, decay, divider, sweep, restart, reload);
    }
  };
  std::array<Channel, 5> channels{};
  uint8_t enabled{}, linear{}, level{}, bits{8}, shift{}, buffer{},
      resetDelay{}, mode{}, pendingMode{};
  bool silence{true}, empty{true}, frameIrq{}, dmcIrq{};
  uint16_t noise{1}, address{0xc000}, remaining{};
  uint32_t sequence{}, phase{};
  int32_t dc{};
  uint64_t cycles{}, frames{};
  using Block = std::array<std::array<int16_t, chunk>, 6>;
  Block pending{}, recent{};
  struct Event {
    uint64_t sequence{};
    uint32_t frequency{};
    uint16_t offset{}, address{}, volume{};
    uint8_t value{}, voice{}, timbre{};
    bool gate{}, retrigger{}, gateChange{}, pitchChange{};
    template <class A> void visit(A &ar) {
      ar(sequence, frequency, offset, address, volume, value, voice, timbre,
         gate, retrigger, gateChange, pitchChange);
    }
  };
  struct EventBlock {
    std::array<Event, 256> entries{};
    uint16_t size{};
    template <class A> void visit(A &ar) { ar(size, entries); }
    bool valid() const;
  };
  EventBlock writing{}, published{};
  std::array<Event, 5> last{};
  uint64_t eventSequence{}, dropped{};
  uint16_t count{};
  void tick(int16_t expansion = 0);
  void write(uint16_t address, uint8_t data);
  uint8_t status() const;
  bool needsSample() const { return empty && remaining; }
  void acceptSample(uint8_t data);
  bool valid() const;
  template <class A> void visit(A &ar) {
    ar(channels, enabled, linear, level, bits, shift, buffer, resetDelay, mode,
       pendingMode, silence, empty, frameIrq, dmcIrq, noise, address, remaining,
       sequence, phase, dc, cycles, frames, pending, recent, count, writing,
       published, last, eventSequence, dropped);
  }

private:
  void record(unsigned voice, uint16_t addr = 0, uint8_t data = 0);
  void quarter();
  void half();
  void startSample();
  void mix(int16_t expansion);
  int target(unsigned i) const;
};
} // namespace NES
