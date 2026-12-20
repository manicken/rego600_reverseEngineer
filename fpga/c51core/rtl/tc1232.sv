// TC1232 utan spanningsvakten: haller reset efter start och nollstaller om ST inte far
// en fallande flank i tid.
//
// Den har delar klocka och krets med det den vaktar. Den fangar ett program som hangt sig,
// men inte en stannad kristall, for lag matning eller en FPGA som tappat konfigurationen.
module tc1232 #(
  parameter int CLK_HZ   = 22_100_000,
  parameter int WDT_MS   = 1200,           // TD = Vcc pa kortet
  parameter int RESET_MS = 250
) (
  input  logic clk, rst,                   // rst = bara spanningstillslag
  input  logic st,
  output logic rst_out
);
  localparam int WDT = CLK_HZ / 1000 * WDT_MS;
  localparam int RES = CLK_HZ / 1000 * RESET_MS;
  logic [$clog2(WDT + 1)-1:0] n;
  logic st_d, active;
  assign rst_out = rst || active;          // galler direkt, aven fore forsta klockan

  always_ff @(posedge clk)
    if (rst) begin
      active <= 1'b1;  n <= '0;  st_d <= 1'b1;
    end else begin
      st_d <= st;
      n    <= n + 1'b1;
      if (active) begin
        if (n == $bits(n)'(RES)) begin active <= 1'b0; n <= '0; end
      end else if (st_d && !st) n <= '0;
      else if (n == $bits(n)'(WDT)) begin active <= 1'b1; n <= '0; end
    end
endmodule
