// PWM0 och PWM1. Frekvens = fosc / (2 * (PWMP + 1) * 255).
// Utgangen ar lag nar PWMn > raknaren: 00h = alltid hog, FFh = alltid lag.
module pwm import c51_pkg::*; (
  input  logic       clk, rst,
  input  tick_t      t,
  input  bus_t       bus,
  output logic [7:0] rdata,
  output logic       pwm0, pwm1
);
  localparam PWM0 = 8'hFC, PWM1 = 8'hFD, PWMP = 8'hFE;
  logic [7:0] duty0, duty1, prescale, pre, cnt;       // cnt: 0..254

  always_ff @(posedge clk)
    if (rst) begin
      {duty0, duty1, prescale, pre, cnt} <= '0;
    end else begin
      if (bus.we && bus.byte_sel)
        case (bus.addr)
          PWM0:    duty0    <= bus.wdata;
          PWM1:    duty1    <= bus.wdata;
          PWMP:    prescale <= bus.wdata;
          default: ;
        endcase
      if (t.step && t.p2) begin                       // en gang per tillstand = fosc/2
        if (pre >= prescale) begin
          pre <= '0;
          cnt <= (cnt == 8'd254) ? 8'd0 : cnt + 8'd1;
        end else pre <= pre + 8'd1;
      end
    end

  always_comb begin
    rdata = '0;
    if (bus.byte_sel)
      case (bus.addr)
        PWM0:    rdata = duty0;
        PWM1:    rdata = duty1;
        PWMP:    rdata = prescale;
        default: ;
      endcase
  end

  assign pwm0 = !(duty0 > cnt);
  assign pwm1 = !(duty1 > cnt);
endmodule
