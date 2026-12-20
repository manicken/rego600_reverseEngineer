// Drivrutin for ADC10662 (10 bitar parallellt, "Mode 1").
//
//   S/H  ~~\________________/~~~~~~~~~~~~~~~~~~~~    lag hela samplingstiden (minst 250 ns)
//   INT  ~~~~~~~~~~~~~~~~~~~~~~~~~~\_________/~~~    lag hogst 466 ns efter S/H hog
//   RD   ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~\______/~~~    data giltig 50 ns efter RD lag
//   DB   -------------------------------<data>---
//
// CS kan ligga fast pa jord. REGO600 har bara en analog signal (tva 4051 gor resten),
// sa den kopplas till VIN0 och S0 ligger alltid lag, vilken kanal programmet an valjer.
module adc10662 #(
  parameter int RD_CLK  = 5,    // RD lag, i clk: 50 ns + nivaomvandlare bada vagarna, minst 120 ns
  parameter int TIMEOUT = 100   // clk att vanta pa INT: minst 1 us. Sedan blir resultatet 0
) (
  input  logic       clk, rst,
  input  logic       sample,
  output logic       done,
  output logic [9:0] result,

  output logic       sh_n, rd_n, s0,
  input  logic       int_n,
  input  logic [9:0] db
);
  typedef enum logic [2:0] {FLUSH, IDLE, TRACK, CONVERT, READ} state_t;
  state_t     state;
  logic [7:0] n;
  logic       flush;                              // forsta lasningen kastas: slacker gammal INT
  logic       int_m, int_s;

  assign s0 = 1'b0;

  always_ff @(posedge clk)
    if (rst) begin
      state <= FLUSH;  n <= '0;  done <= 1'b0;  result <= '0;  flush <= 1'b1;
      sh_n <= 1'b1;  rd_n <= 1'b1;  {int_s, int_m} <= '1;
    end else begin
      {int_s, int_m} <= {int_m, int_n};
      n <= n + 8'd1;
      case (state)
        FLUSH:   begin rd_n <= 1'b0; n <= '0; state <= READ; end
        IDLE:    if (sample) begin sh_n <= 1'b0; done <= 1'b0; state <= TRACK; end
        TRACK:   if (!sample) begin sh_n <= 1'b1; n <= '0; state <= CONVERT; end
        CONVERT: if (!int_s) begin rd_n <= 1'b0; n <= '0; state <= READ; end
                 else if (n == 8'(TIMEOUT)) begin result <= '0; done <= 1'b1; state <= IDLE; end
        READ:    if (n == 8'(RD_CLK - 1)) begin
                   rd_n <= 1'b1;  state <= IDLE;  flush <= 1'b0;
                   if (!flush) begin result <= db; done <= 1'b1; end
                 end
        default: state <= IDLE;
      endcase
    end
endmodule
