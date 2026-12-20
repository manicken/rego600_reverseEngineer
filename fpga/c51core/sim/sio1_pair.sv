// Tva SIO1 pa samma buss, styrda av sim/tb_sio1.cpp
module sio1_pair import c51_pkg::*; (
  input  logic       clk, rst, mode6, t1_overflow,
  input  logic [7:0] a_addr, a_wdata, b_addr, b_wdata,
  input  logic       a_we, b_we,
  output logic [7:0] a_rdata, b_rdata,
  output logic       a_irq, b_irq, step,
  input  logic       x_scl, x_sda,        // tredje enheten, 0 = drar lagt
  output logic       scl, sda
);
  tick_t t;
  phase_gen u_phase (.clk, .rst, .mode6, .t);
  assign step = t.step;
  bus_t a, b;
  always_comb begin
    a = '0; a.byte_sel = 1'b1; a.addr = a_addr; a.wdata = a_wdata; a.we = a_we;
    b = '0; b.byte_sel = 1'b1; b.addr = b_addr; b.wdata = b_wdata; b.we = b_we;
  end
  logic a_scl, a_sda, b_scl, b_sda;
  assign scl = a_scl & b_scl & x_scl;
  assign sda = a_sda & b_sda & x_sda;
  sio1 u_a (.clk, .rst, .t, .bus(a), .rdata(a_rdata), .t1_overflow, .scl_pin(scl), .sda_pin(sda),
            .scl_out(a_scl), .sda_out(a_sda), .irq(a_irq));
  sio1 u_b (.clk, .rst, .t, .bus(b), .rdata(b_rdata), .t1_overflow, .scl_pin(scl), .sda_pin(sda),
            .scl_out(b_scl), .sda_out(b_sda), .irq(b_irq));
endmodule
