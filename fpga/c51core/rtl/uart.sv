// UART (SIO0), lage 1, 2 och 3. Lage 0 (skiftregister) finns inte.
//
//   S0CON 98h  SM0 SM1 SM2 REN TB8 RB8 TI RI   (bitadresserbar)
//   S0BUF 99h  tva register: skriv = sandare, las = mottagare
//
// Lage 1: 8 bitar, Timer 1.  Lage 2: 9 bitar, fosc/64 eller /32.  Lage 3: 9 bitar, Timer 1.
module uart import c51_pkg::*; (
  input  logic       clk, rst,
  input  tick_t      t,
  input  bus_t       bus,
  output logic [7:0] rdata,
  input  logic       smod,                 // PCON.7: dubbel hastighet
  input  logic       t1_overflow,
  input  logic       rxd,
  output logic       txd,
  output logic       irq
);
  localparam S0CON = 8'h98, S0BUF = 8'h99;

  // ------------------------------------------------------------ Register
  logic       sm0, sm1, sm2, ren, tb8, rb8, ti, ri;
  logic [7:0] rx_buf;
  wire  [7:0] s0con   = {sm0, sm1, sm2, ren, tb8, rb8, ti, ri};
  wire        con_bit = bus.bit_sel && bus.addr[7:3] == S0CON[7:3];
  wire  [2:0] n       = bus.addr[2:0];
  wire        wr_buf  = bus.we && bus.byte_sel && bus.addr == S0BUF;

  always_comb begin
    rdata = '0;
    if (bus.byte_sel && bus.addr == S0CON) rdata = s0con;
    if (bus.byte_sel && bus.addr == S0BUF) rdata = rx_buf;
    if (con_bit)                           rdata = {7'b0, s0con[n]};
  end
  assign irq = ti || ri;                   // nollas bara av programmet

  // ------------------------------------------------------------ Takt: 16 pulser per bit
  wire  nine = sm0;                        // lage 2 och 3 har nio bitar
  logic half, div2;
  wire  src   = (sm0 && !sm1) ? t.step && div2 : t1_overflow;    // lage 2: fosc/2
  wire  tick  = src && (smod || half);
  always_ff @(posedge clk)
    if (rst) {half, div2} <= '0;
    else begin
      if (t.step) div2 <= !div2;
      if (src)    half <= !half;
    end

  // ------------------------------------------------------------ Sandare
  logic [9:0] tx_sh;                       // {9:e biten, data, start}
  logic [3:0] tx_div, tx_cnt;
  logic       tx_wait, tx_on;

  // ------------------------------------------------------------ Mottagare
  logic [8:0] rx_sh;
  logic [3:0] rx_div, rx_cnt;
  logic [1:0] rx_vote;
  logic       rx_on, rxd_d;
  wire        rx_bit  = ({1'b0, rx_vote} + {2'b0, rxd}) >= 3'd2;  // majoritet av prov 7, 8, 9
  wire        rx_take = tick && rx_on && rx_div == 4'd9;
  localparam  RX_LAST = 4'd9;                                    // lage 1: stoppbiten, annars nionde biten

  always_ff @(posedge clk)
    if (rst) begin
      {sm0, sm1, sm2, ren, tb8, rb8, ti, ri} <= '0;
      rx_buf <= '0;  txd <= 1'b1;
      tx_sh <= '1;  tx_div <= '0;  tx_cnt <= '0;  tx_wait <= 1'b0;  tx_on <= 1'b0;
      rx_sh <= '0;  rx_div <= '0;  rx_cnt <= '0;  rx_vote <= '0;  rx_on <= 1'b0;  rxd_d <= 1'b1;
    end else begin
      // ---- Skrivning fran CPU:n
      if (bus.we && bus.byte_sel && bus.addr == S0CON)
        {sm0, sm1, sm2, ren, tb8, rb8, ti, ri} <= bus.wdata;
      if (bus.we && con_bit)
        case (n)
          3'd7: sm0 <= bus.wdata[0];
          3'd6: sm1 <= bus.wdata[0];
          3'd5: sm2 <= bus.wdata[0];
          3'd4: ren <= bus.wdata[0];
          3'd3: tb8 <= bus.wdata[0];
          3'd2: rb8 <= bus.wdata[0];
          3'd1: ti  <= bus.wdata[0];
          3'd0: ri  <= bus.wdata[0];
        endcase

      // ---- Sandning: borjar vid nasta hela bitgrans, TI nar stoppbiten borjar
      if (tick) begin
        tx_div <= tx_div + 4'd1;
        if (tx_div == 4'd15) begin
          if (tx_wait) begin
            tx_wait <= 1'b0;  tx_on <= 1'b1;  tx_cnt <= nine ? 4'd10 : 4'd9;
            txd     <= tx_sh[0];  tx_sh <= {1'b1, tx_sh[9:1]};
          end else if (tx_on) begin
            tx_cnt <= tx_cnt - 4'd1;
            if (tx_cnt == 4'd1) begin txd <= 1'b1; ti <= 1'b1; end
            else if (tx_cnt == 4'd0) tx_on <= 1'b0;
            else begin txd <= tx_sh[0]; tx_sh <= {1'b1, tx_sh[9:1]}; end
          end
        end
      end
      if (wr_buf) begin tx_sh <= {tb8, bus.wdata, 1'b0}; tx_wait <= 1'b1; tx_on <= 1'b0; end

      // ---- Mottagning: flanken nollar delaren, varje bit provas i mitten
      if (tick) begin
        rxd_d <= rxd;
        if (!rx_on) begin
          if (ren && rxd_d && !rxd) begin rx_on <= 1'b1; rx_div <= 4'd1; rx_cnt <= '0; end
        end else begin
          rx_div <= rx_div + 4'd1;
          if (rx_div == 4'd6) rx_vote <= '0;
          if (rx_div == 4'd7 || rx_div == 4'd8) rx_vote <= rx_vote + {1'b0, rxd};
        end
      end
      if (rx_take) begin
        rx_cnt <= rx_cnt + 4'd1;
        if (rx_cnt == 4'd0) begin
          if (rx_bit) rx_on <= 1'b0;                              // ingen riktig startbit
        end else if (rx_cnt == RX_LAST) begin
          rx_on <= 1'b0;
          if (!ri && (!sm2 || rx_bit)) begin                      // annars kastas byten
            rx_buf <= rx_sh[8:1];  rb8 <= rx_bit;  ri <= 1'b1;
          end
        end else rx_sh <= {rx_bit, rx_sh[8:1]};
      end
      if (!ren) rx_on <= 1'b0;
    end
endmodule
