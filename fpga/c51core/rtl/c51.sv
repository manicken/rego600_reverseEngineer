// Toppmodulen: har kopplas lego-bitarna ihop. Ny modul = en instans, en rd_xxx i
// OR-raden och eventuellt en rad i irq.
module c51 import c51_pkg::*; #(
  parameter bit HAS_INTC  = 1,
  parameter bit HAS_TIMER = 1,
  parameter bit HAS_I2C   = 1,
  parameter bit HAS_ADC   = 1,
  parameter bit HAS_UART  = 1,
  parameter bit HAS_PCON  = 1,           // PCON och vakthunden T3
  parameter bit HAS_PWM   = 1,
  parameter bit HAS_552   = 1            // P4 och det som skiljer 80C552 fran 8051
) (
  input  logic        clk, rst_in,       // clk = 2 x kristallen, se phase_gen
  input  logic        mode6,
  input  logic        ew_n,              // lag = vakthunden T3 pa
  output logic        rst,               // rst_in eller vakthunden
  output logic        pwm0, pwm1,

  output logic [15:0] code_addr,         // programminne
  input  logic [7:0]  code_data,
  output logic [15:0] xaddr,             // externt dataminne
  output logic [7:0]  xwdata,
  input  logic [7:0]  xrdata,
  output logic        xrd, xwr,

  output tick_t       t,                 // till extbus, se c51_chip
  output logic        movx, movx_write, first_cycle,

  input  logic [7:0]  p0_pin, p1_pin, p2_pin, p3_pin, p4_pin,
  output logic [7:0]  p0_out, p1_out, p2_out, p3_out, p4_out,

  input  logic [7:0]  p5_pin,
  input  logic        stadc,
  output logic [2:0]  adc_channel,       // till ADC-drivrutinen, se adc.sv
  output logic        adc_sample, adc_busy,
  input  logic        adc_done,
  input  logic [9:0]  adc_result
);
  bus_t  bus;
  logic  wdt_rst, smod, halt;
  assign rst = rst_in || wdt_rst;
  phase_gen u_phase (.clk, .rst, .mode6, .t);

  // ------------------------------------------------ Pinnar in, synkroniserade
  logic [39:0] pin_m, pin_s;
  always_ff @(posedge clk)
    if (rst) {pin_s, pin_m} <= '1;
    else     {pin_s, pin_m} <= {pin_m, p4_pin, p3_pin, p2_pin, p1_pin, p0_pin};
  wire [7:0] p0 = pin_s[7:0], p1 = pin_s[15:8], p2 = pin_s[23:16], p3 = pin_s[31:24], p4 = pin_s[39:32];

  // ------------------------------------------------ Bussen tillbaka till CPU:n
  logic [7:0] rd_ram, rd_p0, rd_p1, rd_p2, rd_p3, rd_p4, rd_intc, rd_timer, rd_sio1, rd_adc, rd_uart, rd_pcon, rd_pwm;
  wire  [7:0] rdata = rd_ram | rd_p0 | rd_p1 | rd_p2 | rd_p3 | rd_p4 | rd_intc | rd_timer | rd_sio1 | rd_adc
                    | rd_uart | rd_pcon | rd_pwm;

  // ------------------------------------------------ Avbrott
  logic [IRQS-1:0] irq, ack;
  logic            irq_valid, irq_hold, irq_ack, reti, insn_end;
  logic [3:0]      irq_num, irq_ack_num;

  // ------------------------------------------------ Moduler
  cpu u_cpu (.clk, .rst, .t, .bus, .rdata, .code_addr, .code_data,
             .xaddr, .xwdata, .xrdata, .xrd, .xwr, .p2_latch(p2_out),
             .movx, .movx_write, .first_cycle,
             .irq_valid, .irq_num, .irq_hold, .irq_ack, .irq_ack_num, .reti, .halt, .insn_end);

  iram u_iram (.clk, .bus, .rdata(rd_ram));

  port #(.ADDR(8'h80)) u_p0 (.clk, .rst, .bus, .rdata(rd_p0), .pin(p0), .out(p0_out));
  port #(.ADDR(8'h90)) u_p1 (.clk, .rst, .bus, .rdata(rd_p1), .pin(p1), .out(p1_latch));
  port #(.ADDR(8'hA0)) u_p2 (.clk, .rst, .bus, .rdata(rd_p2), .pin(p2), .out(p2_out));
  port #(.ADDR(8'hB0)) u_p3 (.clk, .rst, .bus, .rdata(rd_p3), .pin(p3), .out(p3_latch));

  // P1.6 = SCL, P1.7 = SDA. Latchbitarna maste vara 1 for att I2C ska fungera
  logic [7:0] p1_latch;
  logic       scl_out, sda_out, t1_overflow;
  assign p1_out = p1_latch & {sda_out, scl_out, 6'h3F};

  // P3.0 = RXD, P3.1 = TXD
  logic [7:0] p3_latch;
  logic       txd;
  assign p3_out = p3_latch & {6'h3F, txd, 1'b1};

  assign irq[IRQ_CT3:IRQ_CT0] = '0;        // Timer 2, capture
  assign irq[IRQ_T2:IRQ_CM0]  = '0;        // Timer 2, compare och overflow

  generate
    if (HAS_552) begin : g_p4
      port #(.ADDR(8'hC0)) u_p4 (.clk, .rst, .bus, .rdata(rd_p4), .pin(p4), .out(p4_out));
    end else begin : g_no_p4
      assign rd_p4 = '0;  assign p4_out = '1;
    end

    if (HAS_TIMER) begin : g_timer
      timer01 u_timer (.clk, .rst, .t, .bus, .rdata(rd_timer),
        .int0_n(p3[2]), .int1_n(p3[3]), .t0(p3[4]), .t1(p3[5]),
        .irq_x0(irq[IRQ_X0]), .irq_t0(irq[IRQ_T0]), .irq_x1(irq[IRQ_X1]), .irq_t1(irq[IRQ_T1]),
        .ack_x0(ack[IRQ_X0]), .ack_t0(ack[IRQ_T0]), .ack_x1(ack[IRQ_X1]), .ack_t1(ack[IRQ_T1]),
        .t1_overflow);
    end else begin : g_no_timer
      assign rd_timer = '0;
      assign irq[3:0] = '0;
      assign t1_overflow = 1'b0;
    end

    if (HAS_I2C) begin : g_sio1
      sio1 u_sio1 (.clk, .rst, .t, .bus, .rdata(rd_sio1), .t1_overflow,
        .scl_pin(p1[6]), .sda_pin(p1[7]), .scl_out, .sda_out, .irq(irq[IRQ_S1]));
    end else begin : g_no_sio1
      assign rd_sio1 = '0;  assign irq[IRQ_S1] = 1'b0;
      assign scl_out = 1'b1;  assign sda_out = 1'b1;
    end

    if (HAS_INTC) begin : g_intc
      intc u_intc (.clk, .rst, .t, .bus, .rdata(rd_intc), .irq, .ack,
        .valid(irq_valid), .num(irq_num), .hold(irq_hold),
        .cpu_ack(irq_ack), .cpu_ack_num(irq_ack_num), .reti, .insn_end);
    end else begin : g_no_intc
      assign rd_intc = '0;  assign ack = '0;
      assign irq_valid = 1'b0;  assign irq_num = '0;  assign irq_hold = 1'b0;
    end

    if (HAS_UART) begin : g_uart
      uart u_uart (.clk, .rst, .t, .bus, .rdata(rd_uart), .smod, .t1_overflow,
        .rxd(p3[0]), .txd, .irq(irq[IRQ_S0]));
    end else begin : g_no_uart
      assign rd_uart = '0;  assign irq[IRQ_S0] = 1'b0;  assign txd = 1'b1;
    end

    if (HAS_PCON) begin : g_pcon
      pcon u_pcon (.clk, .rst(rst_in), .mode6, .t, .bus, .rdata(rd_pcon), .ew_n,
        .irq_ack, .smod, .halt, .wdt_rst);
    end else begin : g_no_pcon
      assign rd_pcon = '0;  assign smod = 1'b0;  assign halt = 1'b0;  assign wdt_rst = 1'b0;
    end

    if (HAS_PWM) begin : g_pwm
      pwm u_pwm (.clk, .rst, .t, .bus, .rdata(rd_pwm), .pwm0, .pwm1);
    end else begin : g_no_pwm
      assign rd_pwm = '0;  assign pwm0 = 1'b1;  assign pwm1 = 1'b1;
    end

    if (HAS_ADC) begin : g_adc
      logic [8:0] a_m, a_s;
      always_ff @(posedge clk) {a_s, a_m} <= {a_m, stadc, p5_pin};
      adc u_adc (.clk, .rst, .t, .bus, .rdata(rd_adc), .p5_pin(a_s[7:0]), .stadc(a_s[8]),
        .irq(irq[IRQ_ADC]), .channel(adc_channel), .sample(adc_sample), .busy(adc_busy), .done(adc_done), .result(adc_result));
    end else begin : g_no_adc
      assign rd_adc = '0;  assign irq[IRQ_ADC] = 1'b0;
      assign adc_channel = '0;  assign adc_sample = 1'b0;  assign adc_busy = 1'b0;
    end
  endgenerate
endmodule
