// REGO600:s CPU-kort i simulering: coren sedd fran pinnarna plus kretsarna runt den,
// kopplade enligt schemat. Kretsmodellerna foljer 80c552-sim.
//
//   rego600 ROM.bin FLASH.bin SEKUNDER [handelser...]
//     7F@3          skicka kommando 7F pa serviceporten vid 3 s (19200 baud)
//     02:209@3.5    kommando 02, register 209 (hex)
//     btn:3@5       tryck knapp 3 (5 power, 4 vanster, 3 mitten, 2 hoger), hjulet: wl / wr
//   Skriver ut displayen varje gang den andrats och sedan legat still i 0,25 s.
//
// P1.1 DS1302 IO   P1.3 4094/DS1302 klocka   P1.4 4094 data   P1.5 4021 ut   P1.6/7 I2C
// P3.0/1 serviceport   P3.3 A16   P3.5 A17   P3.4 A18
// P4.0 flash   P4.1 DS1302 CE + TC1232 ST   P4.2 RAM   P4.4 4094 latch   P4.5 4021 latch
// P4.7 4021 klocka   PWM0 4094 OE   ADC0 via tva 4051   EW = jord
#include "Vrego600.h"
#include "Vrego600___024root.h"
#include "verilated.h"
#include <algorithm>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
static const double FCLK = 2 * 11050000.0;
static long now = 0;
static double sec() { return now / FCLK; }
static uint8_t rom[65536], sram[32768];
static void load(const char* n, uint8_t* p, size_t len) { FILE* f = fopen(n, "rb"); if (!f) { perror(n); exit(2); } size_t g = fread(p, 1, len, f); (void)g; fclose(f); }

// ---------------- 29F040 med kommandon och statusbitar
struct Flash { uint8_t m[524288]; int step = 0; long busy = 0; uint8_t dq7 = 0; bool t = false; long progs = 0, erases = 0;
  uint8_t read(uint32_t a) { if (now < busy) return (dq7 ^ 0x80) | (t ? 0x40 : 0); return m[a]; }
  void readEnd() { t = !t; }
  void write(uint32_t a, uint8_t v) { if (now < busy) return; uint32_t u = a & 0x7FF;
    if (v == 0xF0 && step != 3) { step = 0; return; }
    switch (step) {
      case 0: step = u == 0x555 && v == 0xAA; break;
      case 1: step = u == 0x2AA && v == 0x55 ? 2 : 0; break;
      case 2: step = u == 0x555 && v == 0xA0 ? 3 : u == 0x555 && v == 0x80 ? 4 : 0; break;
      case 3: m[a] &= v; dq7 = v & 0x80; busy = now + long(7e-6 * FCLK); progs++; step = 0; break;
      case 4: step = u == 0x555 && v == 0xAA ? 5 : 0; break;
      case 5: step = u == 0x2AA && v == 0x55 ? 6 : 0; break;
      case 6: if (v == 0x30) { memset(m + (a & 0x70000), 0xFF, 65536); dq7 = 0x80; busy = now + long(0.05 * FCLK); erases++; } step = 0; break; } }
} static flash_;

// ---------------- DS1302
struct Ds1302 { uint8_t clk[8] = {0x00, 0x50, 0x13, 0x19, 0x12, 0x06, 0x26, 0x00}, ram[31] = {}; bool ce = false, ck = false, rd = false, isram = false, burst = false, drive = false; int n = 0, cmd = 0, dat = 0, adr = 0, out = 0; std::map<int, long> cmds; int trickle = -1; double last = 0; long reads = 0, writes = 0;
  static int inc(uint8_t& r, int max) { int v = (r >> 4) * 10 + (r & 15) + 1; bool c = v > max; if (c) v = 0; r = v / 10 << 4 | v % 10; return c; }
  void see(bool c, bool k, bool io) {
    while (sec() - last >= 1) { last += 1; if (!(clk[0] & 0x80) && inc(clk[0], 59) && inc(clk[1], 59)) inc(clk[2], 23); }
    if (!c) { n = cmd = dat = 0; drive = false; ce = false; ck = k; return; }
    if (!ce) { ce = true; ck = k; return; }
    if (k && !ck) { if (n < 8) { cmd |= io << n; if (++n == 8) { rd = cmd & 1; cmds[cmd]++; isram = cmd & 0x40; adr = cmd >> 1 & 31; burst = adr == 31; if (burst) adr = 0; dat = 0; } }
      else if (!rd) { dat |= io << (n - 8); if (++n == 16) { writes++; if (!(clk[7] & 0x80) || (!isram && adr == 7)) { if (isram) { if (adr < 31) ram[adr] = dat; } else if (adr < 8) clk[adr] = dat; else if (adr == 8) trickle = dat; } next(); } }
      else if (++n == 16) { reads++; next(); } }
    if (!k && ck && n >= 8 && rd) { drive = true; int v = isram ? (adr < 31 ? ram[adr] : 0) : (adr < 8 ? clk[adr] : 0); out = v >> (n - 8) & 1; }
    ck = k; }
  void next() { dat = 0; if (burst) { n = 8; adr++; } else { n = 0; cmd = 0; drive = false; } }
} static rtc;

// ---------------- Skiftregister
struct Sr { uint8_t s = 0, o = 0; } static A, B;
static uint8_t phases = 0x10, sr21 = 0;

// ---------------- Givare: temperatur -> ADC-varde genom firmwarens egen tabell
static int temp(double t) { int best = 0, bd = 1 << 30, want = int(t * 10 + (t < 0 ? -.5 : .5)); for (int i = 0; i < 1024; i++) { int a = (0xF7C6 + 2 * i) & 0xFFFF, v = int16_t(rom[a] << 8 | rom[(a + 1) & 0xFFFF]), dd = std::abs(v - want); if (dd < bd) { bd = dd; best = i; } } return best + 9; }
static int muxA[8], muxB[8];
static int mux_ch = 0; static bool inhA = true, inhB = true;
static int analog() { return !inhA ? muxA[mux_ch] : !inhB ? muxB[mux_ch] : 0; }
struct Adc { bool sh = true, rd = true, int_n = true; long t = -1; int held = 0, out = 0; long n = 0; double trd = 0;
  void see(bool s, bool r) { if (s && !sh) { held = analog(); t = now + 12; n++; } if (t >= 0 && now >= t) { out = held; int_n = false; t = -1; } if (r && !rd) int_n = true; sh = s; rd = r; }
} static adc;

// ---------------- Frontpanelen: PIC pa 08h. 5 byte per tecken: rad, kolumn, tecken, lysdioder, blink
struct Panel { bool scl = true, sda = true, act = false, me = false, rdm = false, first = false, smp = false, ack = false, o_sda = true, o_scl = true; int n = 0, sh = 0, left = 0, wi = 0, ri = 0, tx = 0; uint8_t w[8] = {}; uint8_t lcd[4][20]; uint8_t led = 0, blink = 0, stA = 0, stB = 0; double changed = 0; bool dirty = false; long chars = 0, polls = 0, other = 0;
  Panel() { memset(lcd, ' ', sizeof lcd); }
  int rdbyte() { int v = 0; if (ri == 0) { v = stA; if ((stA & 1) || ((stA & 0x7C) != (stB & 0x7C))) stA = 0; } else if (ri == 1) { v = stB; if (stB & 0x83) stB = 0; } ri++; return v; }
  void put() { chars++; int r = w[0] - 1, c = w[1] - 1; if (r < 0 || r > 3 || c < 0 || c > 19) return; if (lcd[r][c] != w[2] || led != w[3] || blink != w[4]) { lcd[r][c] = w[2]; led = w[3]; blink = w[4]; changed = sec(); dirty = true; } }
  void see(bool c, bool a) {
    if (left && --left == 0) o_scl = true;
    if (c == scl && a == sda) return;
    if (c && scl && a != sda) { act = !a; n = -1; first = true; me = false; o_sda = true; }
    if (c && !scl) smp = a;
    if (!c && scl && act) {
      if (n == -1) { n = 0; sh = 0; } else if (n < 8) { sh = (sh << 1 | smp) & 0xFF; n++; } else { ack = !smp; n = 9; }
      if (n == 8) { if (first) { me = sh >> 1 == 8; rdm = sh & 1; if (!me) other++; wi = ri = 0; if (me && rdm) polls++; o_sda = !me; }
        else if (me && !rdm) { if (wi < 8) w[wi] = sh; if (++wi == 5) put(); o_sda = false; } else o_sda = true; }
      else if (n == 9) { bool more = me && rdm && (first || ack); if (me && rdm && !ack && !first) me = false; n = 0; sh = 0; first = false; o_sda = true; if (me) { o_scl = false; left = 600; } if (more) { tx = rdbyte(); o_sda = tx >> 7 & 1; } }
      else if (me && rdm && !first && n > 0) o_sda = tx >> (7 - n) & 1; }
    scl = c; sda = a; }
  void print() { printf("\n[%8.3f s]  power:%s pump:%s varmvatten:%s larm:%s tillsats:%s\n  +--------------------+\n", sec(), on(4), on(2), on(8), on(16), on(32));
    for (auto& r : lcd) { printf("  |"); for (uint8_t ch : r) { switch (ch) { case 0xE1: printf("ä"); break; case 0xEF: printf("ö"); break; case 0xDF: printf("°"); break; case 1: printf("Å"); break; case 2: printf("Ä"); break; case 3: printf("↓"); break; case 4: printf("↑"); break; case 8: case 0: printf("å"); break; case 0x7E: printf("→"); break; case 0x7F: printf("←"); break; case 0xFF: printf("█"); break; default: if (ch >= 32 && ch < 127) putchar(ch); else printf("¤"); } } printf("|\n"); }
    printf("  +--------------------+\n"); fflush(stdout); dirty = false; }
  const char* on(int b) const { return !(led & b) ? "-" : (blink & b) ? "blink" : "pa"; }
} static panel;

// ---------------- Serviceporten
struct Host { const double bit = FCLK / 19200; std::vector<uint8_t> q; size_t qi = 0; bool busy = false; double t0 = 0; bool line = true; bool rx = false, d = true; double r0 = 0; int rn = 0, rs = 0; std::string got; double tl = 0; long bad = 0;
  void send(int cmd, int p1, int p2) { uint8_t b[9] = {0x81, uint8_t(cmd), uint8_t(p1 >> 14 & 0x7F), uint8_t(p1 >> 7 & 0x7F), uint8_t(p1 & 0x7F), uint8_t(p2 >> 14 & 0x7F), uint8_t(p2 >> 7 & 0x7F), uint8_t(p2 & 0x7F), 0}; for (int i = 2; i < 8; i++) b[8] ^= b[i]; printf("\n[%8.3f s]  serviceport ->", sec()); for (uint8_t x : b) { q.push_back(x); printf(" %02X", x); } printf("\n"); }
  void see(bool txd) {
    if (!busy && qi < q.size()) { busy = true; t0 = now; }
    if (busy) { int k = int((now - t0) / bit); line = k == 0 ? false : k <= 8 ? q[qi] >> (k - 1) & 1 : true; if (k >= 10) { busy = false; qi++; } } else line = true;
    if (!rx && d && !txd) { rx = true; r0 = now; rn = 0; rs = 0; }
    if (rx && now - r0 >= (rn + 0.5) * bit) { if (rn == 0) { if (txd) rx = false; } else if (rn <= 8) rs |= txd << (rn - 1); else { if (!txd) bad++; char b[8]; snprintf(b, 8, " %02X", rs); got += b; tl = sec(); rx = false; } rn++; }
    d = txd;
    if (!got.empty() && sec() - tl > 0.02) { printf("\n[%8.3f s]  serviceport <-%s\n", tl, got.c_str()); got.clear(); } }
} static host;

// rego_io jamfors varje klocka med de fristaende 4094-modellerna, och alla andringar skrivs ut
static long io_err = 0, io_n = 0; static std::vector<std::pair<int, int>> hist_;
static void log4094(Vrego600& d, bool pwm) {
  static int cand = -1; static long since = 0; static int shown = -1;
  int want = pwm ? 0 : (uint8_t(~A.o) | ((~B.o >> 5 & 1) << 8) | ((~B.o >> 6 & 1) << 9) | ((B.o >> 4 & 1) << 10));
  int got = d.sv1_close_n | d.sv1_open_n << 1 | d.el3_n << 2 | d.p1_n << 3 | d.vxv_n << 4 | d.p2_n << 5 | d.comp_n << 6 | d.p3_n << 7 | d.el6_n << 8 | d.alarm_led << 9 | d.alarm_relay << 10;
  static int w1 = 0, w2 = 0; static int st = 0; st = (want == w1 && w1 == w2) ? st + 1 : 0; w2 = w1; w1 = want;
  if (st > 3 && !d.rst_out) { io_n++; if (got != want && io_err++ < 5) printf("FEL rego_io: %03X, modellen %03X vid %.6f\n", got, want, sec()); }
  (void)cand; (void)since;
  if (got != shown) { printf("[%10.6f s] OE=%d 4094 A=%02X B=%02X  kontakten:", sec(), !pwm, A.o, B.o); static const char* nm[] = {"SV1-", "SV1+", "EL3", "P1", "VXV", "P2", "COMP", "P3", "EL6"}; for (int i = 0; i < 9; i++) printf(" %s=%d", nm[i], got >> i & 1); printf("\n"); shown = got; } }

int main(int argc, char** argv) {
  if (argc < 4) { fprintf(stderr, "rego600 ROM.bin FLASH.bin SEKUNDER [handelser]\n"); return 2; }
  load(argv[1], rom, sizeof rom); load(argv[2], flash_.m, sizeof flash_.m); double end = atof(argv[3]);
  std::multimap<double, std::string> ev; for (int i = 4; i < argc; i++) { std::string s = argv[i]; size_t at = s.find('@'); ev.emplace(atof(s.c_str() + at + 1), s.substr(0, at)); }
  // Samma givarvarden som i simulatorn. Oppna ingangar ligger pa 1023
  int a_[8] = {1023, temp(21.6), 1023, temp(19.8), 1023, temp(20.9), temp(22.1), 0}, b_[8] = {0, 1023, temp(19.7), temp(21.7), temp(20.0), temp(55.3), 1023, temp(20.2)};
  memcpy(muxA, a_, sizeof a_); memcpy(muxB, b_, sizeof b_);
  Vrego600 d; auto* r = d.rootp; d.panel_int_n = 1; d.sense = 0;
  uint8_t lat = 0, wdata = 0; bool wr = true, rd = true, ck = true, str = true, pl = true, c21 = true, st = true, rst = true; uint16_t waddr = 0; bool sup = true; long fn = 0, ferr = 0; long fall = 0, fmax = 0, falls = 0; double fat = 0; long strobe = 0, resets = 0, t3 = 0, ext = 0; long instr = 0; long conflicts = 0;
  double release = -1; int relBtn = 0; double shown = -1; static const uint8_t fwd[6] = {0x10, 0x30, 0x20, 0x60, 0x40, 0x50};
  uint8_t outA = 0, outB = 0; std::map<int, long> sect;
  d.rst_in = 1; d.clk = 0; d.eval();
  const long N = long(end * FCLK); FILE* pcf = getenv("PCLOG") ? fopen(getenv("PCLOG"), "w") : nullptr; long pcn = 0;   // PCLOG=fil: de forsta instruktionernas PC
  for (; now < N; now++) {
    d.rst_in = now < 2000;
    d.clk = 1; d.eval(); instr += r->rego600__DOT__u_cpu__DOT__u_core__DOT__u_cpu__DOT__insn_end;
    if (pcf && r->rego600__DOT__u_cpu__DOT__u_core__DOT__u_cpu__DOT__insn_end && pcn++ < 3000000) fprintf(pcf, "%04x\n", r->rego600__DOT__u_cpu__DOT__u_core__DOT__u_cpu__DOT__pc);
    // minnesbussen
    uint8_t p1 = r->rego600__DOT__p1, p4 = r->rego600__DOT__p4; bool o_rd = d.rd_n, o_wr = d.wr_n;
    uint8_t bus = d.p0_oe ? d.p0_out : 0xFF; if (d.ale) lat = bus; uint16_t ad = d.p2_out << 8 | lat;
    bool cf = !d.flash_cs_n, cs = !d.ram_cs_n; uint32_t fa = ad | d.flash_bank << 16;
    if (!d.psen_n) bus = rom[ad]; else if (!o_rd) { if (cf && cs) conflicts++; if (cf) bus = flash_.read(fa); else if (cs) bus = sram[ad & 0x7FFF]; }
    if (o_rd && !rd && cf) flash_.readEnd();
    if (!o_wr) { wdata = bus; waddr = ad; } else if (!wr) { if (cs) sram[waddr & 0x7FFF] = wdata; if (cf) { long e0 = flash_.progs; flash_.write((fa & 0x70000) | waddr, wdata); if (flash_.progs != e0) sect[fa >> 16]++; } }
    rd = o_rd; wr = o_wr; d.p0_in = bus;
    // skiftregister
    bool k = p1 >> 3 & 1, s4 = p4 >> 4 & 1, ce = d.rtc_ce, pwm = r->rego600__DOT__pwm0;
    if (k && !ck) { bool q7 = A.s >> 7; A.s = A.s << 1 | (p1 >> 4 & 1); B.s = B.s << 1 | q7; } ck = k;
    if (d.rst_out) { A.s = A.o = B.s = B.o = 0xFF; } if (s4) { A.o = A.s; B.o = B.s; } str = s4;
    log4094(d, pwm);
    bool p = p4 >> 5 & 1, c2 = p4 >> 7; if (p) sr21 = phases; else if (c2 && !c21) sr21 <<= 1; pl = p; c21 = c2;
    if (now % (12 * 2 * 3072) == 0) phases = fwd[now / (12 * 2 * 3072) % 6];
    d.phase = ~(phases >> 4) & 7; d.sense = phases >> 1 & 7;
    { static long ch = 0; static uint8_t op = 0; if (phases != op || d.rst_out) { op = phases; ch = now; } if (now % 5003 < 300) { d.phase ^= 7; d.sense ^= 7; }   // 14 us storpulser
      if (now - ch > 4000) { fn++; if (r->rego600__DOT__u_io__DOT__s_f != (phases >> 1 & 0x3F)) ferr++; } }
    // klocka, panel, ADC, serviceport, vakthundar
    if (!(now & 3)) rtc.see(ce, d.rtc_sclk, d.rtc_io_out);
    panel.see(d.scl_out && panel.o_scl, d.sda_out && panel.o_sda);
    mux_ch = d.mux_sel; inhA = d.mux_a_inh; inhB = d.mux_b_inh;
    adc.see(d.adc_sh_n, d.adc_rd_n); d.adc_int_n = adc.int_n; d.adc_db = adc.out;
    host.see(!d.txd_inv);
    if (ce != st) { if (!ce) { if (now - fall > fmax) { fmax = now - fall; fat = sec(); } fall = now; falls++; } st = ce; strobe = now; }
    if (d.sup_rst && !sup) { ext++; printf("\n[%8.4f s]  TC1232 nollstaller\n", sec()); } if (!d.sup_rst && sup) printf("\n[%8.4f s]  TC1232 slapper reset\n", sec()); sup = d.sup_rst;
    if (d.rst_out && !rst) { if (!d.sup_rst) { t3++; printf("\n[%8.3f s]  T3 nollstaller, PC=%04X\n", sec(), r->rego600__DOT__u_cpu__DOT__u_core__DOT__u_cpu__DOT__pc); } resets++; } rst = d.rst_out;
    d.scl_in = d.scl_out && panel.o_scl; d.sda_in = d.sda_out && panel.o_sda; d.rxd = host.line; d.rtc_io_in = !(rtc.drive && !rtc.out);
    d.clk = 0; d.eval();
    // langsamma saker
    if (!(now & 0xFFFF)) {
      while (!ev.empty() && ev.begin()->first <= sec()) { std::string e = ev.begin()->second; ev.erase(ev.begin());
        if (e.rfind("btn:", 0) == 0) { std::string b = e.substr(4); printf("\n[%8.3f s]  knapp %s\n", sec(), b.c_str()); if (b == "wl" || b == "wr") { panel.stB = b == "wl" ? 0x81 : 0x01; panel.stA = 1; } else { relBtn = atoi(b.c_str()); panel.stA |= 1 << relBtn; panel.stB |= 1 << relBtn; release = sec() + 0.2; } }
        else { unsigned c = 0, p1_ = 0, p2_ = 0; sscanf(e.c_str(), "%x:%x:%x", &c, &p1_, &p2_); host.send(c, p1_, p2_); } }
      if (release > 0 && sec() > release) { panel.stB &= ~(1 << relBtn); release = -1; }
      if (panel.dirty && sec() - panel.changed > 0.25) { panel.print(); shown = sec(); }
      ;
    }
  }
  if (panel.dirty) panel.print();
  printf("\nDS1302 laddregister: %02X. Fasfilter: %ld kontroller, %ld fel", rtc.trickle, fn, ferr);
  printf("\nP4.1: %ld fallande flanker, langsta uppehall %.1f ms (slutade vid %.3f s)\nDS1302-kommandon:", falls, fmax / FCLK * 1e3, fat);
  for (auto& [c, n] : rtc.cmds) printf(" %02X:%ld", c, n);
  printf("\n");
  printf("\n%.2f s simulerat, %ld instruktioner. Nollstallningar: T3 %ld, TC1232 %ld. Panel: %ld tecken, %ld knappfragor, %ld andra adresser. ADC: %ld. DS1302: %ld last, %ld skrivna byte. Flash: %ld programmerade, %ld raderingar. Krockar: %ld. Ramfel UART: %ld. rego_io: %ld jamforelser, %ld fel\n",
    sec(), instr, t3, ext, panel.chars, panel.polls, panel.other, adc.n, rtc.reads, rtc.writes, flash_.progs, flash_.erases, conflicts, host.bad, io_n, io_err);
  (void)shown; (void)str; (void)pl; (void)resets;
}
