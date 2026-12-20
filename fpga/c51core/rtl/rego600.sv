// REGO600:s CPU-kort i FPGA: 80C552 plus rego_io. Signalerna har namn efter vad de gor.
module rego600 #(
  parameter bit HAS_TC1232 = 1                  // 0 om en yttre krets sitter pa rst_in
) (
  input  logic       clk, rst_in,               // clk = 2 x 11,05 MHz
  output logic       rst_out, sup_rst,          // sup_rst = den inbyggda TC1232:an

  // Minnen: program (PSEN), RAM och 29F040
  output logic       ale, psen_n, rd_n, wr_n, ram_cs_n, flash_cs_n,
  output logic [7:0] p0_out, p2_out,
  output logic       p0_oe,
  input  logic [7:0] p0_in,
  output logic [2:0] flash_bank,                // A18-A16

  // Frontpanel (oppen drain: 0 = dra lagt) och serviceport
  output logic       scl_out, sda_out,
  input  logic       scl_in,  sda_in, panel_int_n,
  input  logic       rxd,
  output logic       txd_inv,                   // inverterad som efter U11C

  // DS1302. CE ar ocksa strobe till TC1232
  output logic       rtc_ce, rtc_sclk, rtc_io_out,
  input  logic       rtc_io_in,

  // ADC10662
  output logic       adc_sh_n, adc_rd_n, adc_s0,
  input  logic       adc_int_n,
  input  logic [9:0] adc_db,
  output logic [2:0] mux_sel,
  output logic       mux_a_inh, mux_b_inh,

  // Kraftkort och signalkontakt
  output logic       sv1_close_n, sv1_open_n, el3_n, el6_n, p1_n, p2_n, p3_n, vxv_n, comp_n,
  output logic       alarm_relay, alarm_led,
  input  logic [2:0] sense, phase
);
  logic [7:0] p1, p3, p4;
  generate
    if (HAS_TC1232) begin : g_sup
      tc1232 u_sup (.clk, .rst(rst_in), .st(p4[1]), .rst_out(sup_rst));
    end else begin : g_no_sup
      assign sup_rst = rst_in;
    end
  endgenerate
  logic       pwm0, unused_pwm1, in_data;

  c51_chip u_cpu (.clk, .rst_in(sup_rst), .mode6(1'b0), .ew_n(1'b0), .rst_out, .pwm0, .pwm1(unused_pwm1),
    .ale, .psen_n, .p0_out, .p0_oe, .p0_in, .p2_out,
    .p1_in({sda_in, scl_in, p1[5] && in_data, p1[4:2], p1[1] && rtc_io_in, p1[0]}), .p1_out(p1),
    .p3_in({p3[7:3], p3[2] && panel_int_n, p3[1], p3[0] && rxd}), .p3_out(p3),
    .p4_in(p4), .p4_out(p4), .p5_in(8'hFF), .stadc(1'b0),
    .adc_sh_n, .adc_rd_n, .adc_s0, .adc_int_n, .adc_db);

  assign {sda_out, scl_out}   = p1[7:6];
  assign rtc_io_out           = p1[1];
  assign rtc_sclk             = p1[3];
  assign rtc_ce               = p4[1];
  assign {flash_cs_n, ram_cs_n} = {p4[0], p4[2]};
  assign flash_bank           = {p3[4], p3[5], p3[3]};
  assign {rd_n, wr_n}         = p3[7:6];
  assign txd_inv              = !p3[1];

  rego_io u_io (.clk, .rst(rst_out), .sr_clk(p1[3]), .sr_data(p1[4]), .sr_latch(p4[4]), .pwm0,
    .in_clk(p4[7]), .in_load(p4[5]), .in_data,
    .sv1_close_n, .sv1_open_n, .el3_n, .p1_n, .vxv_n, .p2_n, .comp_n, .p3_n, .el6_n,
    .alarm_relay, .alarm_led, .mux_sel, .mux_a_inh, .mux_b_inh, .sense, .phase);
endmodule
