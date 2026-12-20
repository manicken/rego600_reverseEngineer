// En 8-bitars port. out ar latchen; en etta betyder "svagt hog", sa pinnen
// ska drivas aktivt lag bara nar biten ar 0.
module port import c51_pkg::*; #(
  parameter logic [7:0] ADDR    = 8'h80,
  parameter bit         HAS_BIT = 1        // P5 pa 80C552 ar inte bitadresserbar
) (
  input  logic       clk, rst,
  input  bus_t       bus,
  output logic [7:0] rdata,
  input  logic [7:0] pin,
  output logic [7:0] out
);
  wire       byte_hit = bus.byte_sel && bus.addr == ADDR;
  wire       bit_hit  = HAS_BIT && bus.bit_sel && bus.addr[7:3] == ADDR[7:3];
  wire [2:0] n        = bus.addr[2:0];

  always_ff @(posedge clk)
    if (rst) out <= 8'hFF;
    else begin
      if (bus.we && byte_hit) out    <= bus.wdata;
      if (bus.we && bit_hit)  out[n] <= bus.wdata[0];
    end

  wire [7:0] v = bus.rmw ? out : pin;
  assign rdata = byte_hit ? v : bit_hit ? {7'b0, v[n]} : 8'h00;
endmodule
