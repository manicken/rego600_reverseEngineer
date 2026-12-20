// Testbank pa pinniva: coren ser bara P0/P2/ALE/PSEN/RD/WR, som pa ett riktigt kort.
//   tb ROM.bin ANTAL [--mode6] [--trace FIL] [--dump] [--pins 1] [--rego [FLASH.bin]]
//
// Modeller: 74HC373, EPROM (PSEN), RAM (RD/WR). Minnena lagger ut skrap tills
// accesstiden gatt, sa en for tidig avlasning marks. Busskrockar ar fel.
//   utan --rego: 64K RAM, alltid vald
//   --i2c ADR   minnesenhet (som 24C02) pa 7-bitars adress ADR (hex), drar ut pa SCL
//   --i2clog FIL   all I2C-trafik i klartext, aven till adresser som ingen svarar pa
//   --loop          TXD kopplad till RXD
//   --ew            vakthunden T3 pa (EW lag)
//   --adcdead       ADC-kretsen svarar aldrig
//   med  --rego: 62256 pa P4.2, 29F040 pa P4.0 (bara lasning), A16-A18 = P3.3 P3.5 P3.4
#include "Vc51_chip.h"
#include "Vc51_chip___024root.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>
#define CORE(x) r->c51_chip__DOT__u_core__DOT__##x
// Minnesenhet pa I2C: forsta byten efter adressen ar minnesadress
struct I2cMem {
  int adr = -1; uint8_t m[256] = {}; bool scl = true, sda = true, act = false, me = false, rd = false, first = false, setp = false, smp = false, ack = false;
  int n = 0, sh = 0, left = 0; uint8_t p = 0; bool o_sda = true, o_scl = true; FILE* log = nullptr; long bytes = 0;
  void see(bool c, bool a) {
    if (left && --left == 0) o_scl = true;
    if (c && scl && a != sda) { if (log) fprintf(log, a ? "P\n" : act ? "R " : "S "); act = !a; n = -1; first = true; me = false; o_sda = true; }
    if (c && !scl) smp = a;
    if (!c && scl && act) {
      if (n == -1) { n = 0; sh = 0; }
      else if (n < 8) { sh = (sh << 1 | smp) & 0xFF; n++; }
      else { ack = !smp; n = 9; }
      if (n == 8) {
        if (first) { me = sh >> 1 == adr; rd = sh & 1; setp = true; o_sda = !me; }
        else if (me && !rd) { if (setp) p = sh; else m[p++] = sh; setp = false; o_sda = false; }
        else o_sda = true;
      } else if (n == 9) {
        if (log) { fprintf(log, first ? "%02X%c%c " : "%02X%.0s%c ", first ? sh >> 1 : sh, rd ? 'r' : 'w', ack ? 'a' : 'n'); fflush(log); } bytes++;
        bool more = me && rd && (first || ack); if (me && rd && !ack && !first) me = false;
        n = 0; sh = 0; first = false; o_sda = true; if (me) { o_scl = false; left = 300; }   // klockstrackning
        if (more) { tx = m[p++]; o_sda = tx >> 7 & 1; }
      } else if (me && rd && !first && n > 0) o_sda = tx >> (7 - n) & 1;
    }
    scl = c; sda = a;
  }
  uint8_t tx = 0;
} static i2c;
// ADC10662 med databladets samsta tider. Insignalen andras direkt efter varje sampling,
// sa ett prov vid fel tillfalle ger fel varde. clk = 24 MHz.
struct Adc { static constexpr double NS = 1000.0 / 24; bool sh = true, rd = true, dead = false, int_n = false; int k = 0; double tsh = 0, tconv = -1, trd = 0; int held = 0x111, out = 0x222; long n = 0; double min_sh = 1e9;
  int in() const { static const int v[4] = {0x2A5, 0x3FF, 0x000, 0x155}; return v[k & 3]; }
  const char* see(bool s, bool r) { const char* e = nullptr;
    if (!s) tsh = sh ? NS : tsh + NS;
    if (s && !sh) { min_sh = std::min(min_sh, tsh); if (tsh < 250) e = "ADC: S/H lag for kort"; held = in(); k++; n++; tconv = 0; }
    else if (tconv >= 0 && (tconv += NS) > 466) { tconv = -1; out = held; if (!dead) int_n = false; }
    if (!r) { trd = rd ? NS : trd + NS; if (!s) e = "ADC: RD under sampling"; }
    if (r && !rd) int_n = true;
    sh = s; rd = r; return e; }
  int db(uint32_t noise) const { return !rd && trd > 100 ? out : noise & 0x3FF; }      // 50 ns + nivaomvandlare
} static adc;
static uint8_t rom[65536], ram[65536], flash_[524288];
int main(int argc, char** argv) {
  FILE* f = fopen(argv[1], "rb"); if (!f) { perror(argv[1]); return 2; }
  size_t g = fread(rom, 1, 65536, f); fclose(f);
  long n = atol(argv[2]); bool mode6 = false, dump = false, rego = false, loop = false, ew = false; int pins = 0; FILE* tr = nullptr;
  for (size_t i = 0; i < sizeof flash_; i++) flash_[i] = uint8_t((i >> 16) * 16 + (i & 15));   // monster per bank
  for (int i = 3; i < argc; i++) {
    std::string a = argv[i];
    if (a == "--mode6") mode6 = true;
    else if (a == "--dump") dump = true;
    else if (a == "--pins") pins = atoi(argv[++i]);
    else if (a == "--i2c") i2c.adr = strtol(argv[++i], nullptr, 16);
    else if (a == "--loop") loop = true;
    else if (a == "--ew") ew = true;
    else if (a == "--adcdead") adc.dead = adc.int_n = true;
    else if (a == "--i2clog") { i2c.log = fopen(argv[++i], "w"); if (!i2c.log) return 2; }
    else if (a == "--trace") tr = fopen(argv[++i], "wb");
    else if (a == "--rego") { rego = true;
      if (i + 1 < argc && argv[i + 1][0] != '-') { f = fopen(argv[++i], "rb"); if (!f) return 2; g = fread(flash_, 1, sizeof flash_, f); fclose(f); } }
  }
  (void)g;
  Vc51_chip d; auto* r = d.rootp;
  const int T = mode6 ? 1 : 2;                    // clk per fas
  long now = 0, errors = 0; uint32_t noise = 1;
  auto err = [&](const char* s) { if (d.rst_in) return; if (errors++ < 10) printf("FEL clk %ld: %s\n", now, s); };
  std::map<std::string, std::set<long>> tim;      // uppmatta tider i clk
  uint8_t lat = 0, bus = 0, wrdata = 0; uint16_t wraddr = 0;
  int psen_low = 0, rd_low = 0;
  long t_ale_r = -1, t_ale_f = -1, t_psen_f = -1, t_psen_r = -1, t_rw_f = -1, t_rw_r = -1, t_addr = 0; uint32_t last_addr = ~0u;
  bool ale = true, psen = true, rd = true, wr = true;

  bool txd_ = true, pwm_ = true, rst_ = false; long txd_t = 0, txd_min = 1L << 40, pwm_t = 0, pwm_f = 0, rst_t = 0;
  bool adc_b = false, adc_s = true; long adc_t = 0, adc_ts = 0;
  // Kortet runt omkring, raknas om efter varje andring av kretsens utgangar
  auto board = [&](bool edge) {
    bool o_rd = rego ? (d.p3_out >> 7) & 1 : r->c51_chip__DOT__rd_n;
    bool o_wr = rego ? (d.p3_out >> 6) & 1 : r->c51_chip__DOT__wr_n;
    if (edge) { psen_low = d.psen_n ? 0 : psen_low + 1; rd_low = o_rd ? 0 : rd_low + 1; }
    noise = noise * 1664525u + 1013904223u; bus = noise >> 24;      // ingen driver: skrap
    if (d.p0_oe) bus = d.p0_out;
    if (d.ale) lat = bus;
    uint16_t a = d.p2_out << 8 | lat;
    if (!d.psen_n) { if (d.p0_oe) err("kretsen driver P0 medan PSEN ar lag");
      if (psen_low > 2 * T) bus = rom[a]; }                         // giltig forst i tredje fasen
    if (!o_rd) { if (d.p0_oe) err("kretsen driver P0 medan RD ar lag");
      if (!d.psen_n) err("RD och PSEN samtidigt");
      if (rd_low > 5 * T) {                                         // giltig forst i sjatte fasen
        if (!rego) bus = ram[a];
        else { bool cf = !(d.p4_out & 1), cs = !(d.p4_out & 4); uint8_t p3 = d.p3_out;
          if (cf && cs) err("flash och RAM valda samtidigt");
          uint32_t fa = a | ((p3 >> 3 & 1) << 16) | ((p3 >> 5 & 1) << 17) | ((p3 >> 4 & 1) << 18);
          if (cf) bus = flash_[fa]; else if (cs) bus = ram[a & 0x7FFF]; } } }
    if (edge) {                                                     // tider och skrivning
      if (a != last_addr && !d.ale && (!d.psen_n || !o_rd || !o_wr)) err("adressen andras under en atkomst");
      last_addr = a;
      if (d.ale && !ale) t_ale_r = now;
      if (!d.ale && ale) { t_ale_f = now; if (t_ale_r >= 0) tim["ALE hog"].insert(now - t_ale_r); }
      if (!d.psen_n && psen) { t_psen_f = now; tim["ALE->PSEN"].insert(now - t_ale_f); }
      if (d.psen_n && !psen) tim["PSEN lag"].insert(now - t_psen_f);
      bool s = o_rd && o_wr, ps = rd && wr;
      if (!s && ps) { t_rw_f = now; tim["ALE->RD/WR"].insert(now - t_ale_f); wraddr = a; wrdata = bus; }
      if (!o_wr && bus != wrdata) err("skrivdata andras under WR");
      if (!o_wr && !d.p0_oe) err("P0 drivs inte under WR");
      if (s && !ps) { t_rw_r = now; tim["RD/WR lag"].insert(now - t_rw_f);
        if (!wr) { if (!d.p0_oe || d.p0_out != wrdata) err("skrivdata halls inte efter WR");
          if (!rego) ram[wraddr] = wrdata; else if (!(d.p4_out & 4)) ram[wraddr & 0x7FFF] = wrdata; } }
      if (d.ale && !ale && t_rw_r > t_ale_f) tim["RD/WR->ALE"].insert(now - t_rw_r);
      ale = d.ale; psen = d.psen_n; rd = o_rd; wr = o_wr;
    }
    d.p0_in = bus;
    if (edge) i2c.see((d.p1_out >> 6 & 1) && i2c.o_scl, (d.p1_out >> 7) && i2c.o_sda);
    if (edge) { if (auto* e = adc.see(d.adc_sh_n, d.adc_rd_n)) err(e);
      bool busy = r->c51_chip__DOT__adc_busy; if (busy && !adc_b) adc_t = now; if (!busy && adc_b) tim["ADC omvandling"].insert(now - adc_t); adc_b = busy;
      if (!d.adc_sh_n && adc_s) adc_ts = now; if (d.adc_sh_n && !adc_s) tim["ADC sampling"].insert(now - adc_ts); adc_s = d.adc_sh_n; }
    d.adc_int_n = adc.int_n; d.adc_db = adc.db(noise); d.p5_in = 0x96; d.stadc = d.p1_out >> 5 & 1;
    d.p1_in = d.p1_out & (0x3F | i2c.o_scl << 6 | i2c.o_sda << 7); d.p4_in = d.p4_out; d.p3_in = d.p3_out;
    if (edge) { bool x = d.p3_out >> 1 & 1; if (x != txd_) { if (txd_t && now - txd_t < txd_min) txd_min = now - txd_t; txd_t = now; txd_ = x; }
      if (d.pwm0 != pwm_) { if (!pwm_ && pwm_t) tim["PWM0 lag"].insert(now - pwm_t); if (d.pwm0) {} else { if (pwm_f) tim["PWM0 period"].insert(now - pwm_f); pwm_f = now; } pwm_t = now; pwm_ = d.pwm0; }
      if (d.rst_out && !rst_) rst_t = now; if (!d.rst_out && rst_ && rst_t) tim["T3 reset"].insert(now - rst_t); rst_ = d.rst_out; }
    if (!rego) d.p3_in = r->c51_chip__DOT__p3_latch;
    if (loop) d.p3_in = (d.p3_in & 0xFE) | (d.p3_out >> 1 & 1);
    if (pins) d.p3_in &= 0xC3 | ((d.p1_out & 0x0F) << 2);           // se tests/irq_timer.asm
  };
  (void)t_psen_r; (void)t_addr;

  d.mode6 = mode6; d.ew_n = !ew; d.rst_in = 1;
  for (int i = 0; i < 4; i++) { d.clk = 0; d.eval(); board(false); d.clk = 1; d.eval(); }
  d.rst_in = 0;
  long start = 0, total = 0; bool first = true;
  board(true);
  while (n > 0) {
    d.clk = 0; d.eval();
    bool end = CORE(insn_end);
    d.clk = 1; d.eval(); now++; board(true); d.eval();
    if (!end) continue;
    long cyc = (now - start) / (12 * T); start = now;
    if (first) { first = false; continue; }                          // svansen av reset-NOP:en
    n--; total += cyc;
    if (tr) {
      uint32_t h = 2166136261u;
      for (int i = 0; i < 256; i++) h = (h ^ CORE(u_iram__DOT__ram)[i]) * 16777619u;
      uint16_t pc = CORE(u_cpu__DOT__pc), dp = CORE(u_cpu__DOT__dptr);
      uint8_t b[17] = { uint8_t(pc), uint8_t(pc >> 8), CORE(u_cpu__DOT__acc), CORE(u_cpu__DOT__b), CORE(u_cpu__DOT__psw),
        CORE(u_cpu__DOT__sp), uint8_t(dp), uint8_t(dp >> 8), r->c51_chip__DOT__p0_latch, d.p1_out, r->c51_chip__DOT__p2_latch,
        r->c51_chip__DOT__p3_latch, uint8_t(h), uint8_t(h >> 8), uint8_t(h >> 16), uint8_t(h >> 24), uint8_t(cyc) };
      fwrite(b, 1, 17, tr);
    }
  }
  if (loop) tim["kortaste TXD-puls"].insert(txd_min);
  if (tr) { fwrite(ram, 1, 65536, tr); fclose(tr); }
  printf("maskincykler=%ld fel=%ld", total, errors);
  for (auto& [k, v] : tim) { printf(" | %s", k.c_str()); for (long x : v) printf(" %g", double(x) / T); }
  printf("\n");
  if (dump) for (int i = 0; i < 64; i++) printf("%02X%c", ram[i], i % 16 == 15 ? '\n' : ' ');
  return errors != 0;
}
