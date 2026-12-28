// Optional external test-ROM harness. No ROMs are required by the normal suite.
#include "cores/nes/NesMachine.hpp"
#include "inst_cycle/executor/PluginContract.hpp"
#include <fstream>
#include <iostream>
#include <sstream>

namespace {
void trace(BMMQ::NesMachine &machine, const char *path) {
  std::ifstream log(path);
  auto &ctx = machine.runtimeContext();
  ctx.writeRegister16("PC", 0xc000);
  uint64_t cycles = 7;
  unsigned lines = 0;
  for (std::string line; std::getline(log, line);) {
    ++lines;
    const auto regs = machine.debugRegisters();
    auto parse = [&](std::string label) {
      auto pos = line.find(label);
      if (pos == std::string::npos)
        throw std::runtime_error("Malformed trace");
      return std::stoul(line.substr(pos + label.size(), 2), nullptr, 16);
    };
    const auto pos = line.find("CYC:");
    if (pos == std::string::npos ||
        std::stoul(line.substr(0, 4), nullptr, 16) != regs[0] ||
        parse("SP:") != regs[1] || parse("A:") != regs[2] ||
        parse("X:") != regs[3] || parse("Y:") != regs[4] ||
        parse(" P:") != regs[5] ||
        std::stoull(line.substr(pos + 4)) != cycles) {
      std::cerr << line << "\n" << machine.stopSummary() << '\n';
      throw std::runtime_error("Trace divergence at line " +
                               std::to_string(lines));
    }
    machine.step();
    cycles += ctx.getLastFeedback().retiredCycles;
  }
  if (!log.eof() || lines != 8991)
    throw std::runtime_error("Expected full 8991-line nestest log");
  std::cout << lines << " PC/register/cycle comparisons passed\n";
}
void status(BMMQ::NesMachine &machine) {
  auto &ctx = machine.runtimeContext();
  bool started = false;
  for (unsigned batch = 0; batch < 100000; ++batch) {
    machine.runSlice({.maxInstructions = 1024});
    if (ctx.peek8(0x6001) != 0xde || ctx.peek8(0x6002) != 0xb0 ||
        ctx.peek8(0x6003) != 0x61)
      continue;
    auto code = ctx.peek8(0x6000);
    if (code == 0x80) {
      started = true;
      continue;
    }
    if (!started)
      continue;
    for (unsigned i = 0x6004; i < 0x8000 && ctx.peek8(i); ++i)
      std::cout << char(ctx.peek8(i));
    std::cout << "\nstatus=" << unsigned(code) << '\n';
    if (code)
      throw std::runtime_error("test ROM reported failure");
    return;
  }
  throw std::runtime_error("test ROM did not complete");
}
} // namespace
int main(int argc, char **argv) try {
  if (argc < 3 || argc > 4)
    throw std::runtime_error(
        "Usage: time-probe-nes baseline|ir|block ROM [nestest.log]");
  BMMQ::NesMachine machine;
  std::string mode = argv[1];
  if (mode == "ir")
    machine.attachExecutorPolicy(BMMQ::Plugin::PortableIrStepPolicy{});
  else if (mode == "block")
    machine.attachExecutorPolicy(
        BMMQ::Plugin::VisibleStatePreservingStepPolicy{});
  else if (mode != "baseline")
    throw std::runtime_error("Unknown executor");
  if (std::filesystem::file_size(argv[2]) > 1024 * 1024)
    throw std::runtime_error("oversize test ROM");
  std::ifstream input(argv[2], std::ios::binary);
  machine.loadRom({std::istreambuf_iterator<char>(input), {}});
  if (argc == 4)
    trace(machine, argv[3]);
  else
    status(machine);
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
