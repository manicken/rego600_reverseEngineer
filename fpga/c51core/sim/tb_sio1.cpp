// Test av SIO1. Varje nod har ett manus: vantad status -> vad programmet gor da.
// Bussen lyssnas av en overvakare som inte delar nagon kod med modulen.
#include "Vsio1_pair.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <functional>
#include <string>
#include <vector>
enum { CON = 0xD8, STA_ = 0xD9, DAT = 0xDA, ADR = 0xDB };
enum { EN = 0x40, STA = 0x20, STO = 0x10, SI = 0x08, AA = 0x04, K100 = 0x81 };   // fosc/120
static const int BASE = EN | K100;
struct Step { int status, dat, con, want; };     // dat/want = -1: anvands inte
struct Node { std::deque<Step> script; bool b; };
static Vsio1_pair d; static long now_, phase_; static int fails, checks; 
static std::string test;
static void fail(const std::string& s) { fails++; printf("FEL  %s: %s (fas %ld)\n", test.c_str(), s.c_str(), phase_); }

// ---------------- Overvakaren
struct Monitor {
  bool scl = true, sda = true, active = false; int n = 0, sh = 0; std::string log; long last_rise = -1, t_start = 0, t_low = 0; std::vector<long> per; long min_low = 1e9, min_high = 1e9, t_rise = 0;
  void see(bool c, bool a) {
    if (c && scl && a != sda) {
      if (!a) { log += active ? "R " : "S "; active = true; n = 0; sh = 0; last_rise = -1; has = false; }
      else { log += "P "; active = false; n = 0; last_rise = -1; }
    }
    if (c && !scl) { if (last_rise >= 0 && n > 0) per.push_back(phase_ - last_rise); last_rise = phase_; t_rise = phase_;
      if (active) min_low = std::min(min_low, phase_ - t_low);
      pend = a; has = true; }
    if (!c && scl) { t_low = phase_; if (has && active) { min_high = std::min(min_high, phase_ - t_rise);
        if (n < 8) sh = sh << 1 | pend; n++;
        if (n == 9) { char b[16]; snprintf(b, 16, "%02X%c ", sh, pend ? 'n' : 'a'); log += b; n = 0; sh = 0; } } has = false; }
    scl = c; sda = a;
  }
  bool pend = false, has = false;
} mon;

// ---------------- Tredje enheten: slav pa 77h, svarar ACK pa allt och skickar 3C vid lasning
struct Third { bool on = false, scl = true, sda = true, act = false, rd = false, me = false; int n = 0, sh = 0; int stretch = 0, left = 0; bool o_sda = true, o_scl = true, ack = true; int tx = 0x3C;
  void see(bool c, bool a) {
    if (!on) { o_sda = o_scl = true; scl = c; sda = a; return; }
    if (left && --left == 0) o_scl = true;
    if (c && scl && a != sda) { act = !a; n = -1; me = false; rd = false; o_sda = true; first = true; }
    if (c && !scl) smp = a;
    if (!c && scl && act) {
      if (n == -1) { n = 0; sh = 0; if (rd && me) o_sda = tx >> 7 & 1; }
      else { if (n < 8) sh = sh << 1 | smp; else ack = !smp; n++; }
      if (n == 8) { if (first) { me = (sh >> 1) == 0x77; rd = sh & 1; o_sda = !me; } else o_sda = !(me && !rd); }
      else if (n == 9) { n = 0; sh = 0; bool f = first; first = false; o_sda = true; if (me && rd && (f || ack)) o_sda = tx >> 7 & 1; if (me && rd && !f && !ack) me = false;
        if (stretch) { o_scl = false; left = stretch; } }
      else if (me && rd && !first) o_sda = tx >> (7 - n) & 1;
    }
    scl = c; sda = a;
  }
  bool smp = false, first = false;
} x;
static bool force_scl = true, force_sda = true; static int t1div = 0;

static void tick() {
  d.clk = 0; d.x_scl = x.o_scl && force_scl; d.x_sda = x.o_sda && force_sda;
  d.t1_overflow = t1div && now_ % t1div == 0; d.eval();
  bool st = d.step; d.clk = 1; d.eval(); now_++; if (st) phase_++;
  d.a_we = d.b_we = 0; d.eval();
  mon.see(d.scl, d.sda); x.see(d.scl, d.sda); d.x_scl = x.o_scl && force_scl; d.x_sda = x.o_sda && force_sda;
}
static void wr(bool b, int a, int v) { d.clk = 0; if (b) { d.b_addr = a; d.b_wdata = v; d.b_we = 1; } else { d.a_addr = a; d.a_wdata = v; d.a_we = 1; } tick(); }
static int rd(bool b, int a) { (b ? d.b_addr : d.a_addr) = a; d.eval(); return b ? d.b_rdata : d.a_rdata; }
static void reset(int adr_a, int adr_b, int con = BASE | AA) {
  d.rst = 1; force_scl = force_sda = true; x = Third(); d.a_we = d.b_we = 0; for (int i = 0; i < 8; i++) tick(); d.rst = 0; tick(); mon = Monitor();
  wr(0, ADR, adr_a); wr(1, ADR, adr_b); wr(0, CON, con); wr(1, CON, con); for (int i = 0; i < 20; i++) tick(); mon = Monitor();
}
static void hex(std::string& s, const char* f, int v) { char b[32]; snprintf(b, 32, f, v); s += b; }
// Kor tills bada manusen ar slut och bussen ar ledig
static void play(const std::string& name, std::vector<Step> a, std::vector<Step> b, const std::string& bus, std::function<void()> each = nullptr) {
  test = name; checks++; int f0 = fails;
  Node nd[2] = {{{a.begin(), a.end()}, false}, {{b.begin(), b.end()}, true}};
  int idle = 0;
  for (long i = 0; i < 2000000; i++) {
    tick(); if (each) each();
    for (auto& n : nd) if (n.b ? d.b_irq : d.a_irq) {
      int s = rd(n.b, STA_), v = rd(n.b, DAT); std::string who = n.b ? "B" : "A";
      if (n.script.empty()) { std::string m = who; hex(m, " fick ovantad status %02X", s); fail(m); return; }
      Step e = n.script.front(); n.script.pop_front();
      if (s != e.status) { std::string m = who; hex(m, " fick status %02X", s); hex(m, ", vantade %02X", e.status); fail(m); return; }
      if (e.want >= 0 && v != e.want) { std::string m = who; hex(m, " vid status %02X", s); hex(m, ": S1DAT=%02X", v); hex(m, ", vantade %02X", e.want); fail(m); }
      for (int k = rand() % 200; k; k--) { tick(); if (each) each(); }                     // programmet tar lite tid pa sig
      if (e.dat >= 0) wr(n.b, DAT, e.dat);
      wr(n.b, CON, e.con);
    }
    idle = (d.scl && d.sda) ? idle + 1 : 0;
    if (nd[0].script.empty() && nd[1].script.empty() && idle > 1500) break;
    if (i == 1999999) { fail(std::string("hangde, A har ") + std::to_string(nd[0].script.size()) + " steg kvar, B " + std::to_string(nd[1].script.size())); return; }
  }
  if (!bus.empty() && mon.log != bus) fail("bussen: " + mon.log + " vantade: " + bus);
  if (fails == f0 && getenv("V")) printf("ok   %s  %s\n", name.c_str(), mon.log.c_str());
}

// ---------------- Slumpmassig trafik dar bada ar bade master och slav
struct Soak { std::deque<std::vector<int>> out; std::vector<std::vector<int>> got; std::vector<int> rx; size_t pos = 0; int retries = 0; bool wants = false; long at = 0; };
static void soak(int msgs) {
  test = "slumpad trafik"; checks++; reset(0x20 << 1, 0x23 << 1);
  Soak s[2]; std::vector<std::vector<int>> sent[2];
  for (int k = 0; k < 2; k++) for (int i = 0; i < msgs; i++) { std::vector<int> m; for (int j = 1 + rand() % 4; j; j--) m.push_back(rand() & 0xFF); m.push_back(i & 0xFF); s[k].out.push_back(m); sent[k].push_back(m); }
  long quiet = 0;
  for (long i = 0; i < 60000000L; i++) {
    tick();
    bool idle_all = true;
    for (int k = 0; k < 2; k++) { Soak& n = s[k]; int other = k ? 0x20 : 0x23;
      if (n.at == 0 && !n.out.empty() && !n.wants) n.at = now_ + rand() % 1200;
      if (n.at && now_ >= n.at && !n.wants && !(k ? d.b_irq : d.a_irq)) { n.wants = true; n.at = 0; wr(k, CON, BASE | AA | STA); }
      if (!n.out.empty()) idle_all = false;
      if (!(k ? d.b_irq : d.a_irq)) continue;
      int st = rd(k, STA_), v = rd(k, DAT), con = BASE | AA; for (int w = rand() % 60; w; w--) tick();
      int keep = n.wants ? STA : 0;
      switch (st) {
        case 0x08: case 0x10: n.pos = 0; wr(k, DAT, other << 1); wr(k, CON, con); break;
        case 0x18: case 0x28:
          if (n.pos < n.out.front().size()) { wr(k, DAT, n.out.front()[n.pos++]); wr(k, CON, con); }
          else { n.out.pop_front(); n.wants = false; wr(k, CON, con | STO); } break;
        case 0x20: case 0x30: n.retries++; wr(k, CON, con | STO | STA); break;
        case 0x38: n.retries++; wr(k, CON, con | STA); break;
        case 0x68: n.retries++; keep = STA; [[fallthrough]];
        case 0x60: n.rx.clear(); wr(k, CON, con | keep); break;
        case 0x80: n.rx.push_back(v); wr(k, CON, con | keep); break;
        case 0xA0: n.got.push_back(n.rx); wr(k, CON, con | keep); break;
        default: { std::string m; hex(m, "ovantad status %02X", st); fail(m); return; }
      } }
    quiet = idle_all && d.scl && d.sda ? quiet + 1 : 0; if (quiet > 5000) break;
  }
  if (s[0].got != sent[1] || s[1].got != sent[0]) fail("meddelanden saknas eller ar fel: " + std::to_string(s[1].got.size()) + "/" + std::to_string(msgs) + " och " + std::to_string(s[0].got.size()) + "/" + std::to_string(msgs));
  else printf("slumpad trafik: %d meddelanden fram, %d omtagningar efter forlorad arbitrering\n", 2 * msgs, s[0].retries + s[1].retries);
}

int main(int argc, char** argv) {
  for (int m6 = 0; m6 < 2; m6++) {
    d.mode6 = m6; srand(7 + m6);
    const int C = BASE, GO = C | AA; auto st = [&](bool b, int extra = 0) { wr(b, CON, GO | STA | extra); };
    const int A_ = 0x20 << 1, B_ = 0x2A << 1;
    reset(A_, B_); st(0); play("master skriver, slav NACK:ar sista",
      {{0x08, 0x54, GO, -1}, {0x18, 0x12, GO, 0x54}, {0x28, 0x34, GO, -1}, {0x28, 0x56, GO, -1}, {0x30, -1, GO | STO, -1}},
      {{0x60, -1, GO, 0x54}, {0x80, -1, GO, 0x12}, {0x80, -1, C, 0x34}, {0x88, -1, GO, 0x56}}, "S 54a 12a 34a 56n P ");
    reset(A_, B_); st(0); play("master laser",
      {{0x08, 0x55, GO, -1}, {0x40, -1, GO, -1}, {0x50, -1, C, 0xA5}, {0x58, -1, GO | STO, 0x0F}},
      {{0xA8, 0xA5, GO, 0x55}, {0xB8, 0x0F, GO, -1}, {0xC0, -1, GO, -1}}, "S 55a A5a 0Fn P ");
    reset(A_, B_); st(0); play("slav skickar sista byten (C8)",
      {{0x08, 0x55, GO, -1}, {0x40, -1, GO, -1}, {0x50, -1, C, 0x77}, {0x58, -1, GO | STO, 0xFF}},
      {{0xA8, 0x77, C, -1}, {0xC8, -1, GO, -1}}, "S 55a 77a FFn P ");
    reset(A_, B_); st(0); play("ingen svarar", {{0x08, 0x66, GO, -1}, {0x20, -1, GO | STO, -1}}, {}, "S 66n P ");
    reset(A_, B_); st(0); play("upprepad START, skriv sedan las",
      {{0x08, 0x54, GO, -1}, {0x18, 0x05, GO, -1}, {0x28, -1, GO | STA, -1}, {0x10, 0x55, GO, -1}, {0x40, -1, C, -1}, {0x58, -1, GO | STO, 0x99}},
      {{0x60, -1, GO, -1}, {0x80, -1, GO, 0x05}, {0xA0, -1, GO, -1}, {0xA8, 0x99, GO, -1}, {0xC0, -1, GO, -1}}, "S 54a 05a R 55a 99n P ");
    reset(A_, B_); st(0); play("STOP och ny START direkt",
      {{0x08, 0x54, GO, -1}, {0x18, -1, GO | STO | STA, -1}, {0x08, 0x54, GO, -1}, {0x18, -1, GO | STO, -1}},
      {{0x60, -1, GO, -1}, {0xA0, -1, GO, -1}, {0x60, -1, GO, -1}, {0xA0, -1, GO, -1}}, "S 54a P S 54a P ");
    reset(A_, B_ | 1); st(0); play("general call",
      {{0x08, 0x00, GO, -1}, {0x18, 0x42, GO, -1}, {0x28, 0x43, GO, -1}, {0x30, -1, GO | STO, -1}},
      {{0x70, -1, GO, -1}, {0x90, -1, C, 0x42}, {0x98, -1, GO, 0x43}}, "S 00a 42a 43n P ");
    reset(A_, B_, C); st(0, 0); play("slav med AA = 0 svarar inte", {{0x08, 0x54, GO, -1}, {0x20, -1, GO | STO, -1}}, {}, "S 54n P ");
    // Arbitrering: bada startar samtidigt
    auto both = [&] { d.a_addr = d.b_addr = CON; d.a_wdata = d.b_wdata = GO | STA; d.a_we = d.b_we = 1; tick(); };
    reset(A_, B_); both(); play("forlorad arbitrering i adressen",
      {{0x08, 0x60, GO, -1}, {0x38, -1, GO, 0x46}}, {{0x08, 0x46, GO, -1}, {0x20, -1, GO | STO, -1}}, "S 46n P ");
    reset(A_, B_); both(); play("forlorad och sjalv adresserad, skrivning (68)",
      {{0x08, 0x60, GO, -1}, {0x68, -1, GO, 0x40}, {0x80, -1, GO, 0x9A}, {0xA0, -1, GO, -1}},
      {{0x08, 0x40, GO, -1}, {0x18, 0x9A, GO, -1}, {0x28, -1, GO | STO, -1}}, "S 40a 9Aa P ");
    reset(A_, B_); both(); play("forlorad och sjalv adresserad, lasning (B0)",
      {{0x08, 0x60, GO, -1}, {0xB0, 0x3D, GO, 0x41}, {0xC0, -1, GO, -1}},
      {{0x08, 0x41, GO, -1}, {0x40, -1, C, -1}, {0x58, -1, GO | STO, 0x3D}}, "S 41a 3Dn P ");
    reset(A_ | 1, B_); both(); play("forlorad mot general call (78), ny START nar bussen ar fri",
      {{0x08, 0x60, GO, -1}, {0x78, -1, GO | STA, 0x00}, {0x90, -1, GO | STA, 0x11}, {0xA0, -1, GO | STA, -1}, {0x08, 0x60, GO, -1}, {0x20, -1, GO | STO, -1}},
      {{0x08, 0x00, GO, -1}, {0x18, 0x11, GO, -1}, {0x28, -1, GO | STO, -1}}, "S 00a 11a P S 60n P ");
    reset(A_, B_); x.on = true; both(); play("forlorad i databyten",
      {{0x08, 0xEE, GO, -1}, {0x18, 0xF0, GO, -1}, {0x38, -1, GO, 0x8F}},
      {{0x08, 0xEE, GO, -1}, {0x18, 0x8F, GO, -1}, {0x28, -1, GO | STO, -1}}, "S EEa 8Fa P ");
    reset(A_, B_); x.on = true; both(); play("forlorad i ACK-biten",
      {{0x08, 0xEF, GO, -1}, {0x40, -1, C, -1}, {0x38, -1, GO, 0x3C}},
      {{0x08, 0xEF, GO, -1}, {0x40, -1, GO, -1}, {0x50, -1, C, 0x3C}, {0x58, -1, GO | STO, 0x3C}}, "S EFa 3Ca 3Cn P ");
    reset(A_, B_); x.on = true; x.stretch = 900; st(0); play("slav som haller SCL",
      {{0x08, 0xEE, GO, -1}, {0x18, 0x21, GO, -1}, {0x28, 0x22, GO, -1}, {0x28, -1, GO | STO, -1}}, {}, "S EEa 21a 22a P ");
    // START mitt i en databyte: dra SDA lagt medan A sander en etta och SCL ar hog
    reset(A_, B_); st(0); { int rises = 0; bool was = true; long at = 0;
      play("bussfel (00) och aterhamtning",
        {{0x08, 0x54, GO, -1}, {0x18, 0xFF, GO, -1}, {0x00, -1, GO | STO, -1}},
        {{0x60, -1, GO, -1}, {0x00, -1, GO | STO, -1}}, "",
        [&] { bool c = d.scl; if (c && !was && ++rises == 13) at = now_ + 30; was = c;
              if (at && now_ == at) force_sda = false; if (at && now_ == at + 400) force_sda = true; }); }
    wr(0, CON, GO | STA); mon = Monitor(); play("bussen fungerar efter bussfel",
      {{0x08, 0x54, GO, -1}, {0x18, -1, GO | STO, -1}}, {{0x60, -1, GO, -1}, {0xA0, -1, GO, -1}}, "S 54a P ");
    reset(A_, B_); x.on = true; { // A ar upptagen som master, B begar START och far vanta
      bool sent = false; st(0); play("START vantar pa ledig buss",
        {{0x08, 0xEE, GO, -1}, {0x18, 0x01, GO, -1}, {0x28, -1, GO | STO, -1}}, {{0x08, 0xEE, GO, -1}, {0x18, -1, GO | STO, -1}}, "S EEa 01a P S EEa P ",
        [&] { if (!sent && mon.log.size() > 4) { sent = true; wr(1, CON, GO | STA); } }); }
    // Bithastigheter i faser
    const int div[8] = {256, 224, 192, 160, 960, 120, 60, 0};
    for (int cr = 0; cr < 8; cr++) { reset(A_, B_); int c = EN | AA | (cr >> 2 & 1) << 7 | (cr & 3); t1div = cr == 7 ? (m6 ? 12 : 24) * 3 : 0;   // TH1 = FD
      int want = cr == 7 ? 96 * 3 : div[cr];
      wr(0, CON, c | STA); play("hastighet CR=" + std::to_string(cr), {{0x08, 0x66, c, -1}, {0x20, -1, c | STO, -1}}, {}, "S 66n P ");
      for (long p : mon.per) if (p != want) { fail("bitperiod " + std::to_string(p) + " faser, vantade " + std::to_string(want)); break; } }
    t1div = 0;
    soak(300);
  }
  printf("%d delprov, %d fel\n", checks, fails);
  return fails != 0;
}
