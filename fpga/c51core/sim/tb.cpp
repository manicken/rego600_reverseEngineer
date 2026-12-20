// Testbank for Verilator.
//   tb ROM.bin ANTAL [--mode6] [--trace FIL] [--cycles FIL] [--pins TEST]
// Skriver en post per instruktion: PC ACC B PSW SP DPTR P0-P3 hash(RAM) cykler
#include "Vc51.h"
#include "Vc51___024root.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>
#include <string>
static uint8_t rom[65536], xram[65536];
int main(int argc, char** argv) {
  if (argc < 3) { fprintf(stderr, "tb ROM ANTAL\n"); return 2; }
  FILE* f = fopen(argv[1], "rb"); if (!f) { perror(argv[1]); return 2; }
  size_t got = fread(rom, 1, 65536, f); (void)got; fclose(f);
  long n = atol(argv[2]); bool mode6 = false, dump = false; FILE* tr = nullptr; int pins = 0; uint32_t seed = 1;
  for (int i = 3; i < argc; i++) {
    std::string a = argv[i];
    if (a == "--mode6") mode6 = true;
    else if (a == "--dump") dump = true;
    else if (a == "--trace") tr = fopen(argv[++i], "wb");
    else if (a == "--pins") pins = atoi(argv[++i]);
  }
  (void)seed;
  Vc51 d; auto* r = d.rootp;
  d.mode6 = mode6; d.ew_n = 1; d.rst_in = 1; d.clk = 0;
  auto loop = [&] { d.p0_pin = d.p0_out; d.p1_pin = d.p1_out; d.p2_pin = d.p2_out; d.p3_pin = d.p3_out; d.p4_pin = d.p4_out; };
  auto mem = [&] { d.code_data = rom[d.code_addr]; d.xrdata = d.xrd ? xram[d.xaddr] : 0xFF; };
  auto tick = [&] { d.clk = 0; loop(); d.eval(); mem(); d.eval(); d.clk = 1; d.eval(); mem(); d.eval(); };
  for (int i = 0; i < 4; i++) tick();
  d.rst_in = 0;
  long clks = 0, start = 0, total = 0; bool first = true;
  while (n > 0) {
    d.clk = 0; loop();
    if (pins) { // yttre signaler for avbrotts- och raknartestet, styrda av P1-utgangen
      uint8_t p1 = d.p1_out;                 // P1.0 -> INT0, P1.1 -> INT1, P1.2 -> T0, P1.3 -> T1
      d.p3_pin = d.p3_out & (0xC3 | ((p1 & 0x0F) << 2));
    }
    d.eval(); mem(); d.eval();
    bool end = r->c51__DOT__insn_end;
    if (d.xwr) xram[d.xaddr] = d.xwdata;
    d.clk = 1; d.eval(); mem(); d.eval(); clks++;
    if (end && first) { first = false; start = clks; continue; }   // svansen av reset-NOP:en
    if (end) {
      n--; long cyc = (clks - start) / (mode6 ? 12 : 24); start = clks; total += cyc;
      if (tr) {
        uint32_t h = 2166136261u;
        for (int i = 0; i < 256; i++) h = (h ^ r->c51__DOT__u_iram__DOT__ram[i]) * 16777619u;
        uint16_t pc = r->c51__DOT__u_cpu__DOT__pc, dp = r->c51__DOT__u_cpu__DOT__dptr;
        uint8_t b[17] = { uint8_t(pc), uint8_t(pc >> 8), r->c51__DOT__u_cpu__DOT__acc, r->c51__DOT__u_cpu__DOT__b,
          r->c51__DOT__u_cpu__DOT__psw, r->c51__DOT__u_cpu__DOT__sp, uint8_t(dp), uint8_t(dp >> 8),
          d.p0_out, d.p1_out, d.p2_out, d.p3_out, uint8_t(h), uint8_t(h >> 8), uint8_t(h >> 16), uint8_t(h >> 24), uint8_t(cyc) };
        fwrite(b, 1, 17, tr);
      }
    }
  }
  if (tr) { fwrite(xram, 1, 65536, tr); fclose(tr); }
  printf("clk=%ld maskincykler=%ld\n", clks, total);
  if (dump) for (int i = 0; i < 64; i++) printf("%02X%c", xram[i], i % 16 == 15 ? '\n' : ' ');
  return 0;
}
