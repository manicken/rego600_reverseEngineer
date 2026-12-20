// PCON och vakthunden T3. De hor ihop: T3 gar bara att ladda nar WLE (PCON.4) ar satt.
//
//   PCON 87h  SMOD - - WLE GF1 GF0 PD IDL        (inte bitadresserbar)
//   T3   FFh  8-bitars vakthund, raknar var 2048:e maskincykel
//
// Programmet matar vakthunden sa har:  ORL PCON,#10h   MOV T3,#tid
// Gor det inte det i tid nollstalls hela kretsen: (256 - T3) * 2048 maskincykler.
module pcon import c51_pkg::*; (
  input  logic       clk, rst,             // rst = bara yttre reset
  input  logic       mode6,
  input  tick_t      t,
  input  bus_t       bus,
  output logic [7:0] rdata,
  input  logic       ew_n,                 // EW-pinnen: lag = vakthunden pa, gar inte att stanga av
  input  logic       irq_ack,              // ett avbrott vacker CPU:n ur idle
  output logic       smod,
  output logic       halt,                 // CPU:n star (idle eller power-down)
  output logic       wdt_rst               // nollstall allt, 3 maskincykler
);
  localparam PCON = 8'h87, T3 = 8'hFF;

  logic        wle, gf1, gf0, pd, idl;
  logic [7:0]  t3;
  logic [10:0] pre;
  logic [6:0]  pulse;
  wire cycle_end = t.step && t.p2 && t.s == 3'd6;
  wire wr_pcon   = bus.we && bus.byte_sel && bus.addr == PCON;
  wire wr_t3     = bus.we && bus.byte_sel && bus.addr == T3;

  always_ff @(posedge clk)
    if (rst) begin
      {smod, wle, gf1, gf0, pd, idl} <= '0;  t3 <= '0;  pre <= '0;  pulse <= '0;
    end else if (wdt_rst) begin
      {smod, wle, gf1, gf0, pd, idl} <= '0;  t3 <= '0;  pre <= '0;
      pulse <= pulse - 7'd1;
    end else begin
      if (irq_ack) idl <= 1'b0;
      if (wr_pcon) begin
        {smod, wle, gf1, gf0, idl} <= {bus.wdata[7], bus.wdata[4:2], bus.wdata[0]};
        pd <= bus.wdata[1] && ew_n;        // power-down gar inte med vakthunden pa
      end
      if (!ew_n && cycle_end) begin
        pre <= pre + 11'd1;
        if (&pre) begin
          t3 <= t3 + 8'd1;
          if (&t3) pulse <= mode6 ? 7'd36 : 7'd72;   // 3 maskincykler i clk
        end
      end
      if (wr_t3 && wle) begin
        t3 <= bus.wdata;  pre <= '0;  wle <= 1'b0;  pulse <= '0;
      end
    end

  assign wdt_rst = pulse != '0;

  // Instruktionen som satter IDL eller PD ar den sista som kors, darfor aven vardet
  // som skrivs just nu
  assign halt = wr_pcon ? (bus.wdata[0] || (bus.wdata[1] && ew_n)) : (idl || pd);

  always_comb begin
    rdata = '0;
    if (bus.byte_sel && bus.addr == PCON) rdata = {smod, 2'b00, wle, gf1, gf0, pd, idl};
    if (bus.byte_sel && bus.addr == T3)   rdata = t3;
  end
endmodule
