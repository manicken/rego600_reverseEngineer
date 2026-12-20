// Fasraknaren: den enda modul som vet om det ar 6- eller 12-klockorslage.
//
// clk ar dubbla kristallfrekvensen.
//   mode6 = 0: en fas = 2 clk = en hel kristallperiod   (12 per maskincykel)
//   mode6 = 1: en fas = 1 clk = en halv kristallperiod  ( 6 per maskincykel)
//
// Efter reset borjar vi i S4P2, dar adressen till nasta opcode laggs ut. CPU:n kor
// da slutet av en NOP medan forsta opcoden hamtas; annars skulle den aldrig hinna in.
module phase_gen import c51_pkg::*; (
  input  logic  clk, rst,
  input  logic  mode6,
  output tick_t t
);
  logic half, p2;
  logic [2:0] s;
  wire step = mode6 || half;

  always_ff @(posedge clk)
    if (rst) begin
      half <= 1'b0;  p2 <= 1'b1;  s <= 3'd4;
    end else begin
      half <= !step;
      if (step) begin
        p2 <= !p2;
        if (p2) s <= (s == 3'd6) ? 3'd1 : s + 3'd1;
      end
    end

  assign t.s    = s;
  assign t.p2   = p2;
  assign t.step = step;
  assign t.s5p2 = step && p2 && s == 3'd5;
endmodule
