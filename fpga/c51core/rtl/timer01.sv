// Timer 0/1 och de externa avbrottsflaggorna (de bor i TCON).
// Hardvaran raknar i slutet av S5P2 och CPU:n skriver i slutet av S6P2,
// sa de kan aldrig krocka om samma register.
module timer01 import c51_pkg::*; (
  input  logic       clk, rst,
  input  tick_t      t,
  input  bus_t       bus,
  output logic [7:0] rdata,
  input  logic       t0, t1, int0_n, int1_n,
  output logic       irq_x0, irq_t0, irq_x1, irq_t1,
  input  logic       ack_x0, ack_t0, ack_x1, ack_t1,
  output logic       t1_overflow                  // till UART:ens baudrate
);
  localparam TCON = 8'h88, TMOD = 8'h89, TL0 = 8'h8A, TL1 = 8'h8B, TH0 = 8'h8C, TH1 = 8'h8D;
  // Bitar i TCON
  localparam TF1 = 7, TR1 = 6, TF0 = 5, TR0 = 4, IE1 = 3, IT1 = 2, IE0 = 1, IT0 = 0;

  logic [7:0] tcon_r, tmod_r, tl0_r, tl1_r, th0_r, th1_r;
  logic       t0_d, t1_d, int0_d, int1_d;

  wire       tcon_bit = bus.bit_sel && bus.addr[7:3] == TCON[7:3];
  wire [2:0] n        = bus.addr[2:0];

  // Ett steg i lage 0-2: {overflow, TH, TL}
  function automatic logic [16:0] count(input logic [1:0] mode, input logic [7:0] th, tl);
    logic [13:0] c13;
    c13 = {1'b0, th, tl[4:0]} + 14'd1;
    case (mode)
      2'd0:    count = {c13[13], c13[12:5], tl[7:5], c13[4:0]};
      2'd1:    count = {1'b0, th, tl} + 17'd1;
      default: count = (tl == 8'hFF) ? {1'b1, th, th} : {1'b0, th, tl + 8'd1};
    endcase
  endfunction

  wire [1:0] mode0 = tmod_r[1:0];
  wire [1:0] mode1 = tmod_r[5:4];
  wire       split = mode0 == 2'd3;               // Timer 0 delad i tva 8-bitars

  wire clk0 = !tmod_r[2] || (t0_d && !t0);        // C/T: maskincykel eller fallande flank
  wire clk1 = !tmod_r[6] || (t1_d && !t1);
  wire run0 = tcon_r[TR0] && (!tmod_r[3] || int0_n) && clk0;
  // I delat lage har TH0 lanat TR1 och TF1; Timer 1 gar da alltid, utan flagga
  wire run1 = (split || (tcon_r[TR1] && (!tmod_r[7] || int1_n))) && clk1 && mode1 != 2'd3;

  wire [16:0] next0 = count(mode0, th0_r, tl0_r);
  wire [16:0] next1 = count(mode1, th1_r, tl1_r);

  assign t1_overflow = t.s5p2 && run1 && next1[16];

  always_ff @(posedge clk)
    if (rst) begin
      tcon_r <= '0; tmod_r <= '0; tl0_r <= '0; tl1_r <= '0; th0_r <= '0; th1_r <= '0;
      t0_d <= 1'b1; t1_d <= 1'b1; int0_d <= 1'b1; int1_d <= 1'b1;
    end else begin
      // ---- Skrivning fran CPU:n
      if (bus.we && bus.byte_sel)
        case (bus.addr)
          TCON:    tcon_r <= bus.wdata;
          TMOD:    tmod_r <= bus.wdata;
          TL0:     tl0_r  <= bus.wdata;
          TL1:     tl1_r  <= bus.wdata;
          TH0:     th0_r  <= bus.wdata;
          TH1:     th1_r  <= bus.wdata;
          default: ;
        endcase
      if (bus.we && tcon_bit) tcon_r[n] <= bus.wdata[0];

      // ---- Flaggor som slacks nar avbrottet tas
      if (ack_t0) tcon_r[TF0] <= 1'b0;
      if (ack_t1) tcon_r[TF1] <= 1'b0;
      if (ack_x0 && tcon_r[IT0]) tcon_r[IE0] <= 1'b0;
      if (ack_x1 && tcon_r[IT1]) tcon_r[IE1] <= 1'b0;

      // ---- Rakning och pinnar, en gang per maskincykel
      if (t.s5p2) begin
        t0_d <= t0;  t1_d <= t1;  int0_d <= int0_n;  int1_d <= int1_n;

        if (split) begin
          if (run0) begin
            tl0_r <= tl0_r + 8'd1;
            if (tl0_r == 8'hFF) tcon_r[TF0] <= 1'b1;
          end
          if (tcon_r[TR1]) begin
            th0_r <= th0_r + 8'd1;
            if (th0_r == 8'hFF) tcon_r[TF1] <= 1'b1;
          end
        end else if (run0) begin
          {th0_r, tl0_r} <= next0[15:0];
          if (next0[16]) tcon_r[TF0] <= 1'b1;
        end

        if (run1) begin
          {th1_r, tl1_r} <= next1[15:0];
          if (next1[16] && !split) tcon_r[TF1] <= 1'b1;
        end

        // Externa avbrott: flank eller niva
        if (!tcon_r[IT0])          tcon_r[IE0] <= !int0_n;
        else if (int0_d && !int0_n) tcon_r[IE0] <= 1'b1;
        if (!tcon_r[IT1])          tcon_r[IE1] <= !int1_n;
        else if (int1_d && !int1_n) tcon_r[IE1] <= 1'b1;
      end
    end

  always_comb begin
    rdata = '0;
    if (bus.byte_sel)
      case (bus.addr)
        TCON:    rdata = tcon_r;
        TMOD:    rdata = tmod_r;
        TL0:     rdata = tl0_r;
        TL1:     rdata = tl1_r;
        TH0:     rdata = th0_r;
        TH1:     rdata = th1_r;
        default: ;
      endcase
    if (tcon_bit) rdata = {7'b0, tcon_r[n]};
  end

  assign irq_x0 = tcon_r[IE0];
  assign irq_t0 = tcon_r[TF0];
  assign irq_x1 = tcon_r[IE1];
  assign irq_t1 = tcon_r[TF1];
endmodule
