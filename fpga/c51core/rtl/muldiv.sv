// MUL och DIV, en bit per fas. 4 maskincykler = 48 faser, sa tiden racker gott.
module muldiv (
  input  logic       clk, rst,
  input  logic       step,          // fasslut
  input  logic       start, is_div,
  input  logic [7:0] a, b,
  output logic [7:0] y_a, y_b,      // MUL: lag/hog byte. DIV: kvot/rest
  output logic       ov
);
  logic [15:0] r;
  logic [3:0]  n;
  wire [8:0] sum  = {1'b0, r[15:8]} + (r[0] ? {1'b0, b} : 9'd0);
  wire [8:0] rem  = r[15:7];
  wire       fits = rem >= {1'b0, b};
  wire [8:0] diff = rem - {1'b0, b};

  always_ff @(posedge clk)
    if (rst) begin
      r <= '0;  n <= '0;
    end else if (step) begin
      if (start) begin
        r <= {8'h00, a};  n <= 4'd8;
      end else if (n != 0) begin
        n <= n - 4'd1;
        if (is_div) r <= {fits ? diff[7:0] : rem[7:0], r[6:0], fits};
        else        r <= {sum, r[7:1]};
      end
    end

  wire div0 = is_div && b == 8'h00;
  assign y_a = div0 ? a : r[7:0];             // division med 0: A och B ror vi inte
  assign y_b = div0 ? b : r[15:8];
  assign ov  = is_div ? div0 : r[15:8] != 8'h00;
endmodule
