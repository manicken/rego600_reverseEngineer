// Internt RAM, 256 byte. Blockminne med registrerad lasning: adressen ligger still i
// P1+P2, sa data finns i P2 och en eventuell skrivning sker i slutet av P2.
module iram import c51_pkg::*; (
  input  logic       clk,
  input  bus_t       bus,
  output logic [7:0] rdata
);
  logic [7:0] ram [256];
  logic [7:0] q;
  initial for (int i = 0; i < 256; i++) ram[i] = 8'h00;

  wire by_bit = bus.bit_sel && !bus.addr[7];
  wire hit    = bus.ind_sel || (bus.byte_sel && !bus.addr[7]) || by_bit;

  // Bitadress 00-7F -> byte 20h-2Fh
  wire [7:0] a = by_bit ? {4'h2, bus.addr[6:3]} : bus.addr;
  wire [2:0] n = bus.addr[2:0];

  logic [7:0] w;
  always_comb begin
    w = bus.wdata;
    if (by_bit) begin w = q; w[n] = bus.wdata[0]; end
  end

  always_ff @(posedge clk) begin
    if (bus.we && hit) ram[a] <= w;
    q <= ram[a];
  end

  assign rdata = !hit ? 8'h00 : by_bit ? {7'b0, q[n]} : q;
endmodule
