// A/D-omvandlarens register, som i 80C552. Sjalva omvandlingen gors av en yttre krets
// vars drivrutin ar en egen modul (adc10662.sv), sa kretsen kan bytas utan att nagot
// andras har.
//
//   ADCON C5h  ADC.1 ADC.0 ADEX ADCI ADCS AADR2 AADR1 AADR0   (inte bitadresserbar)
//   ADCH  C6h  resultatets atta hogsta bitar
//   P5    C4h  samma pinnar lasta digitalt
//
// En omvandling tar 50 maskincykler: 2 start, 8 sampling, 40 omvandling.
module adc import c51_pkg::*; (
  input  logic       clk, rst,
  input  tick_t      t,
  input  bus_t       bus,
  output logic [7:0] rdata,
  input  logic [7:0] p5_pin,
  input  logic       stadc,               // start med stigande flank om ADEX = 1
  output logic       irq,                 // nollas bara av programmet

  // Till drivrutinen
  output logic [2:0] channel,
  output logic       sample,              // 1 = folj insignalen, 1 -> 0 = omvandla
  output logic       busy,                // omvandling pagar (ADCS)
  input  logic       done,                // resultatet klart (ligger kvar till nasta sample)
  input  logic [9:0] result
);
  localparam P5 = 8'hC4, ADCON = 8'hC5, ADCH = 8'hC6;

  logic       adex, adci, adcs;
  logic [9:0] value;
  logic [5:0] cyc;                        // maskincykler sedan start
  logic       stadc_d;

  wire cycle_end = t.step && t.p2 && t.s == 3'd6;
  wire wr        = bus.we && bus.byte_sel && bus.addr == ADCON;

  always_ff @(posedge clk)
    if (rst) begin
      {adex, adci, adcs} <= '0;  channel <= '0;  value <= '0;  cyc <= '0;  stadc_d <= 1'b1;
    end else begin
      if (cycle_end) begin
        stadc_d <= stadc;
        if (adcs) begin
          if (cyc != 6'd49) cyc <= cyc + 6'd1;
          else if (done) begin
            value <= result;  adci <= 1'b1;  adcs <= 1'b0;
          end
        end else if (adex && stadc && !stadc_d && !adci) begin
          adcs <= 1'b1;  cyc <= '0;
        end
      end

      if (wr) begin
        adex <= bus.wdata[5];
        if (!bus.wdata[4]) adci <= adci && cycle_end && adcs;     // kan nollas, aldrig sattas
        if (bus.wdata[3] && !adcs && !(adci && bus.wdata[4])) begin
          adcs <= 1'b1;  cyc <= '0;                               // kan sattas, aldrig nollas
        end
        if (!adci && !adcs) channel <= bus.wdata[2:0];            // last under omvandling
      end
    end

  assign sample = adcs && cyc >= 6'd2 && cyc < 6'd10;
  assign busy   = adcs;
  assign irq    = adci;

  always_comb begin
    rdata = '0;
    if (bus.byte_sel)
      case (bus.addr)
        P5:      rdata = p5_pin;
        ADCON:   rdata = {value[1:0], adex, adci, adcs, channel};
        ADCH:    rdata = value[9:2];
        default: ;
      endcase
  end
endmodule
