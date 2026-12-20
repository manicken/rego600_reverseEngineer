// SIO1: I2C, master och slav, som i 80C552.
//
//   S1CON D8h  CR2 ENS1 STA STO SI AA CR1 CR0     (bitadresserbar)
//   S1STA D9h  status, F8h nar SI = 0             (bara lasning)
//   S1DAT DAh  skiftregister, innehaller alltid det som senast gick pa bussen
//   S1ADR DBh  egen adress, bit 0 = svara aven pa 00h (general call)
//
// Grundide: alla bitar raknas pa bussens VERKLIGA flanker, aven nar vi sjalva gor
// klockan. Da blir arbitrering, klocksynkronisering och slavlage samma maskineri:
//   SCL upp  -> prova SDA
//   SCL ner  -> skifta in, lagg ut nasta bit. Efter nionde biten: SI och status
// Sa lange SI ar 1 halls SCL lag. Nar programmet nollar SI valjs nasta steg.
module sio1 import c51_pkg::*; (
  input  logic       clk, rst,
  input  tick_t      t,
  input  bus_t       bus,
  output logic [7:0] rdata,
  input  logic       t1_overflow,         // bithastighet nar CR2-0 = 111
  input  logic       scl_pin, sda_pin,
  output logic       scl_out, sda_out,    // 0 = dra lagt, 1 = slapp
  output logic       irq
);
  localparam S1CON = 8'hD8, S1STA = 8'hD9, S1DAT = 8'hDA, S1ADR = 8'hDB;

  // ------------------------------------------------------------ Register
  logic [2:0] cr;                          // CR2 CR1 CR0
  logic       ens1, sta, sto, si, aa;
  logic [7:0] status, dat, adr;
  wire  [7:0] s1con   = {cr[2], ens1, sta, sto, si, aa, cr[1:0]};
  wire        con_bit = bus.bit_sel && bus.addr[7:3] == S1CON[7:3];
  wire  [2:0] n       = bus.addr[2:0];

  always_comb begin
    rdata = '0;
    if (bus.byte_sel)
      case (bus.addr)
        S1CON:   rdata = s1con;
        S1STA:   rdata = si ? status : 8'hF8;
        S1DAT:   rdata = dat;
        S1ADR:   rdata = adr;
        default: ;
      endcase
    if (con_bit) rdata = {7'b0, s1con[n]};
  end
  assign irq = si;

  // ------------------------------------------------------------ Pinnar: filter och flanker
  logic [1:0] scl_f, sda_f;
  logic       scl, sda, scl_d, sda_d;
  always_ff @(posedge clk)
    if (rst) begin
      scl_f <= '1;  sda_f <= '1;  {scl, sda, scl_d, sda_d} <= '1;
    end else begin
      if (t.step) begin                    // andras forst efter tre lika prov
        scl_f <= {scl_f[0], scl_pin};
        sda_f <= {sda_f[0], sda_pin};
        if ({scl_f, scl_pin} == 3'b111) scl <= 1'b1;
        if ({scl_f, scl_pin} == 3'b000) scl <= 1'b0;
        if ({sda_f, sda_pin} == 3'b111) sda <= 1'b1;
        if ({sda_f, sda_pin} == 3'b000) sda <= 1'b0;
      end
      scl_d <= scl;  sda_d <= sda;
    end
  wire rise  = scl && !scl_d;
  wire fall  = !scl && scl_d;
  wire start = scl && scl_d && sda_d && !sda;
  wire stop  = scl && scl_d && !sda_d && sda;

  // ------------------------------------------------------------ Bithastighet
  // Halv bittid i faser (12-lage: kristallperioder). 111: fyra overflow fran Timer 1
  logic [8:0] half;
  always_comb
    case (cr)
      3'b000:  half = 9'd128;              // fosc/256
      3'b001:  half = 9'd112;              // fosc/224
      3'b010:  half = 9'd96;               // fosc/192
      3'b011:  half = 9'd80;               // fosc/160
      3'b100:  half = 9'd480;              // fosc/960
      3'b101:  half = 9'd60;               // fosc/120
      3'b110:  half = 9'd30;               // fosc/60
      default: half = 9'd4;                // fosc/(96*(256 - TH1))
    endcase
  wire unit = (cr == 3'b111) ? t1_overflow : t.step;

  // ------------------------------------------------------------ Tillstand
  // Vilken roll har vi i den byte som gar just nu?
  typedef enum logic [2:0] {
    NONE,                                  // star utanfor
    LISTEN,                                // START sedd, vantar pa om adressen ar var
    MT, MR, SR, ST                         // master/slav, sandare/mottagare
  } role_t;
  // Masterns SCL- och villkorsgenerator
  typedef enum logic [2:0] {
    M_OFF, M_HOLD, M_LOW, M_HIGH,          // ingen klocka / START-hall / SCL lag / SCL hog
    M_RS_LOW, M_RS_HIGH,                   // upprepad START
    M_P_LOW, M_P_HIGH                      // STOP
  } gen_t;

  role_t      role;
  gen_t       gen;
  logic [8:0] tmr;
  logic [3:0] cnt;                         // bitar klara i byten, 8 = ACK-biten
  logic       smp;                         // SDA provad vid SCL upp
  logic       addr;                        // byten ar en adress
  logic       st_fall;                     // nasta SCL ner hor till START
  logic       gc, lost, last, repeated, busy, si_d;
  logic       hold;                        // SCL halls lag av SI
  logic [2:0] hold_t;

  wire master  = gen != M_OFF;
  wire sending = role == MT || role == ST;
  wire go      = si_d && !si;              // programmet har just nollat SI
  wire done_t  = unit && tmr <= 9'd1;

  // Byten som den ser ut nar den aktuella biten skiftats in
  wire [7:0] in    = {dat[6:0], smp};
  wire       own   = aa && in[7:1] == adr[7:1];
  wire       is_gc = aa && adr[0] && in == 8'h00;
  wire       mine  = role == LISTEN && (own || is_gc);

  logic mine_q, gc_q;

  always_ff @(posedge clk)
    if (rst) begin
      cr <= '0;  {ens1, sta, sto, si, aa} <= '0;
      status <= 8'hF8;  dat <= '0;  adr <= '0;
      role <= NONE;  gen <= M_OFF;  tmr <= '0;  cnt <= '0;  smp <= 1'b1;
      {addr, st_fall, gc, lost, last, repeated, busy, si_d, hold, mine_q, gc_q} <= '0;
      hold_t <= '0;  sda_out <= 1'b1;
    end else begin
      // ---------------------------------------------------- Skrivning fran CPU:n
      if (bus.we && bus.byte_sel)
        case (bus.addr)
          S1CON:   {cr[2], ens1, sta, sto, si, aa, cr[1:0]} <= bus.wdata;
          S1DAT:   dat <= bus.wdata;
          S1ADR:   adr <= bus.wdata;
          default: ;
        endcase
      if (bus.we && con_bit)
        case (n)
          3'd7: cr[2] <= bus.wdata[0];
          3'd6: ens1  <= bus.wdata[0];
          3'd5: sta   <= bus.wdata[0];
          3'd4: sto   <= bus.wdata[0];
          3'd3: si    <= bus.wdata[0];
          3'd2: aa    <= bus.wdata[0];
          3'd1: cr[1] <= bus.wdata[0];
          3'd0: cr[0] <= bus.wdata[0];
        endcase
      si_d <= si;

      // ---------------------------------------------------- SCL halls lag medan SI = 1
      if (si && !scl) begin hold <= 1'b1; hold_t <= 3'd7; end
      else if (!si && t.step) begin
        if (hold_t != 0) hold_t <= hold_t - 3'd1;       // SDA hinner stalla in sig
        else             hold   <= 1'b0;
      end

      // ---------------------------------------------------- Mastergeneratorn
      if (gen != M_OFF && unit && tmr != 0) tmr <= tmr - 9'd1;
      case (gen)
        M_OFF:                                          // START nar bussen varit fri en halv bit
          if (!sta || si || sto || busy || !scl || !sda) tmr <= half;
          else if (unit) begin
            tmr <= tmr - 9'd1;
            if (tmr <= 9'd1) begin
              gen <= M_HOLD;  tmr <= half;  sda_out <= 1'b0;  repeated <= 1'b0;
            end
          end
        M_HOLD:    if (done_t || fall) begin gen <= M_LOW;  tmr <= half; end
        M_LOW:     if (si || si_d || st_fall) tmr <= half;
                   else if (done_t) begin gen <= M_HIGH; tmr <= half; end
        M_HIGH:    if (fall) begin gen <= M_LOW; tmr <= half; end     // annan master var snabbare
                   else if (!scl && (cr == 3'b111 || tmr + 9'd8 <= half)) tmr <= tmr; // nagon haller SCL
                   else if (done_t) begin gen <= M_LOW; tmr <= half; end
        M_RS_LOW:  if (done_t) begin gen <= M_RS_HIGH; tmr <= half; end
        M_RS_HIGH: if (!scl) tmr <= half;
                   else if (done_t) begin
                     gen <= M_HOLD; tmr <= half; sda_out <= 1'b0; repeated <= 1'b1;
                   end
        M_P_LOW:   if (done_t) begin gen <= M_P_HIGH; tmr <= half; end
        M_P_HIGH:  if (!scl) tmr <= half;
                   else if (done_t) sda_out <= 1'b1;                  // STOP, avslutas nedan
        default: ;
      endcase

      // ---------------------------------------------------- SCL upp: prova, kolla arbitrering
      if (rise) begin
        smp <= sda;
        if (gen inside {M_LOW, M_HIGH} && sda_out && !sda &&
            ((role == MT && cnt < 4'd8) || (role == MR && cnt == 4'd8))) begin
          lost <= 1'b1;  gen <= M_OFF;                  // nagon annan sander en nolla
          role <= addr ? LISTEN : NONE;                 // kanske ar det oss den vill na
        end
      end

      // ---------------------------------------------------- SCL ner: en bit klar
      if (fall) begin
        if (st_fall) begin
          st_fall <= 1'b0;
          if (role == MT) begin si <= 1'b1; status <= repeated ? 8'h10 : 8'h08; end
        end else if (role != NONE || lost) begin
          if (cnt < 4'd8) begin
            dat <= in;
            cnt <= cnt + 4'd1;
            if (cnt != 4'd7) sda_out <= sending ? dat[6] : 1'b1;
            else begin                                  // ACK-biten harnast
              mine_q  <= mine;  gc_q <= is_gc;
              sda_out <= !(mine || ((role == MR || role == SR) && aa));
            end
          end else begin                                // hela byten klar
            cnt <= '0;  sda_out <= 1'b1;  si <= 1'b1;  addr <= 1'b0;  lost <= 1'b0;
            case (role)
              MT: if (!addr)        status <= smp ? 8'h30 : 8'h28;
                  else if (!dat[0]) status <= smp ? 8'h20 : 8'h18;
                  else begin        status <= smp ? 8'h48 : 8'h40; role <= MR; end
              MR:                   status <= smp ? 8'h58 : 8'h50;
              SR: begin
                if (gc)             status <= smp ? 8'h98 : 8'h90;
                else                status <= smp ? 8'h88 : 8'h80;
                if (smp) role <= NONE;
              end
              ST: begin
                                    status <= smp ? 8'hC0 : last ? 8'hC8 : 8'hB8;
                if (smp || last) role <= NONE;
              end
              default:                                  // LISTEN, eller forlorad arbitrering
                if (mine_q) begin
                  gc <= gc_q;
                  if (gc_q)         status <= lost ? 8'h78 : 8'h70;
                  else if (!dat[0]) status <= lost ? 8'h68 : 8'h60;
                  else              status <= lost ? 8'hB0 : 8'hA8;
                  role <= (!gc_q && dat[0]) ? ST : SR;
                end else begin
                  role <= NONE;
                  if (lost)         status <= 8'h38;
                  else              si <= si;           // inte till oss
                end
            endcase
            mine_q <= 1'b0;
          end
        end
      end

      // ---------------------------------------------------- START och STOP pa bussen
      if (start || stop) begin
        busy <= start;
        cnt  <= '0;
        if (cnt != 4'd0 && role inside {MT, MR, SR, ST}) begin
          status <= 8'h00;  si <= 1'b1;                 // mitt i en byte: bussfel
          role <= NONE;  gen <= M_OFF;  sda_out <= 1'b1;
        end else if (start) begin
          st_fall <= 1'b1;  addr <= 1'b1;  lost <= 1'b0;
          if (role == SR || role == ST) begin status <= 8'hA0; si <= 1'b1; end
          role <= (gen == M_HOLD) ? MT : LISTEN;
          if (gen != M_HOLD) gen <= M_OFF;
        end else begin
          if (role == SR || role == ST) begin status <= 8'hA0; si <= 1'b1; end
          role <= NONE;  lost <= 1'b0;  st_fall <= 1'b0;
          if (gen == M_P_HIGH) begin gen <= M_OFF; tmr <= half; sto <= 1'b0; end
        end
      end

      // ---------------------------------------------------- SI nollad: vad nu?
      if (go) begin
        last <= !aa;
        if (master) begin
          tmr <= half;
          if (sto)      begin gen <= M_P_LOW;  sda_out <= 1'b0; end
          else if (sta) begin gen <= M_RS_LOW; sda_out <= 1'b1; end
          else          sda_out <= (role == MT) ? dat[7] : 1'b1;
        end else if (role == ST) sda_out <= dat[7];
      end
      if (sto && !si && !si_d && !master) begin         // STO utan att vara master:
        sto <= 1'b0;  role <= NONE;                     // "virtuell" STOP, aven efter bussfel
        sda_out <= 1'b1;
      end

      // ---------------------------------------------------- Avstangd
      if (!ens1) begin
        role <= NONE;  gen <= M_OFF;  sto <= 1'b0;  hold <= 1'b0;  sda_out <= 1'b1;
        cnt <= '0;  {st_fall, lost, busy} <= '0;
      end
    end

  assign scl_out = !hold && !(gen inside {M_LOW, M_RS_LOW, M_P_LOW});
endmodule
