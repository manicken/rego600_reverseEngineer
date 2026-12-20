// Hela kretsen sedd fran pinnarna, som en ROM-los 80C552 (EA = 0):
// coren + externa bussen. Vill du ha minnena inne i FPGA:n, anvand c51 direkt.
//
// Port P1, P3 och P4: px_out ar kvasi-dubbelriktad, driv lagt nar biten ar 0 och
// lat pinnen dras hog av ett motstand nar den ar 1.
module c51_chip import c51_pkg::*; #(
  parameter bit HAS_INTC  = 1,
  parameter bit HAS_TIMER = 1,
  parameter bit HAS_I2C   = 1,
  parameter bit HAS_ADC   = 1,
  parameter bit HAS_UART  = 1,
  parameter bit HAS_PCON  = 1,
  parameter bit HAS_PWM   = 1,
  parameter bit HAS_552   = 1
) (
  input  logic       clk, rst_in,         // clk = 2 x kristallen
  input  logic       mode6,
  input  logic       ew_n,                // lag = vakthunden T3 pa
  output logic       rst_out,             // hog aven nar vakthunden nollstaller
  output logic       pwm0, pwm1,

  output logic       ale, psen_n,
  output logic [7:0] p0_out,
  output logic       p0_oe,               // 1 = kretsen driver P0
  input  logic [7:0] p0_in,
  output logic [7:0] p2_out,

  input  logic [7:0] p1_in,  p3_in,  p4_in,
  output logic [7:0] p1_out, p3_out, p4_out,

  input  logic [7:0] p5_in,               // digital lasning av P5
  input  logic       stadc,
  output logic       adc_sh_n, adc_rd_n, adc_s0,    // ADC10662 i stallet for analoga P5
  input  logic       adc_int_n,
  input  logic [9:0] adc_db
);
  tick_t       t;
  logic        rst;
  assign rst_out = rst;
  logic [15:0] code_addr, xaddr;
  logic [7:0]  code_data, xrdata, xwdata, p0_latch, p2_latch, p3_latch;
  logic        movx, movx_write, first_cycle, rd_n, wr_n, unused_xrd, unused_xwr;
  logic        adc_sample, adc_busy, adc_done;
  logic [2:0]  unused_ch;
  logic [9:0]  adc_result;

  // P0 och P2 ar upptagna av bussen. Laser programmet dem far det latchen.
  c51 #(.HAS_INTC(HAS_INTC), .HAS_TIMER(HAS_TIMER), .HAS_I2C(HAS_I2C), .HAS_ADC(HAS_ADC),
        .HAS_UART(HAS_UART), .HAS_PCON(HAS_PCON), .HAS_PWM(HAS_PWM), .HAS_552(HAS_552)) u_core (
    .clk, .rst_in, .rst, .mode6, .ew_n, .pwm0, .pwm1, .t, .code_addr, .code_data,
    .xaddr, .xwdata, .xrdata, .xrd(unused_xrd), .xwr(unused_xwr),
    .movx, .movx_write, .first_cycle,
    .p0_pin(p0_latch), .p0_out(p0_latch), .p2_pin(p2_latch), .p2_out(p2_latch),
    .p1_pin(p1_in), .p1_out, .p3_pin(p3_in), .p3_out(p3_latch), .p4_pin(p4_in), .p4_out,
    .p5_pin(p5_in), .stadc, .adc_channel(unused_ch), .adc_sample, .adc_busy, .adc_done, .adc_result);

  // Byt har om du vill ha en annan ADC-krets
  adc10662 u_adc10662 (.clk, .rst, .sample(adc_sample), .done(adc_done), .result(adc_result),
    .sh_n(adc_sh_n), .rd_n(adc_rd_n), .s0(adc_s0), .int_n(adc_int_n), .db(adc_db));

  extbus u_extbus (.clk, .rst, .t, .code_addr, .xaddr, .xwdata, .movx, .movx_write,
    .first_cycle, .code_data, .xrdata, .ale, .psen_n, .rd_n, .wr_n,
    .p0_out, .p0_oe, .p0_in, .p2_out);

  // P3.6 = WR, P3.7 = RD. Programmet maste lata bitarna sta pa 1, precis som pa
  // originalkretsen.
  assign p3_out = p3_latch & {rd_n, wr_n, 6'h3F};
endmodule
