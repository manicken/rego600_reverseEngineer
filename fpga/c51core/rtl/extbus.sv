// Externa bussen: multiplexad P0, P2, ALE, PSEN, RD och WR.
//
// En fas = en kristallperiod i 12-laget (T i databladet), en halv i 6-laget.
//
//          S1     S2     S3     S4     S5     S6     S1
//         P1 P2  P1 P2  P1 P2  P1 P2  P1 P2  P1 P2  P1
//   ALE   __/~~~~~~\________________/~~~~~~\__________
//   PSEN  _/~~~~~~~~~~~~\________/~~~~~~~~~~~~\_______    lag 3 faser
//   P0     i  [ adress  ]       i  [ adress  ]       i    i = data tas in
//   P2        [ hog adressbyte  ]  [ hog adressbyte  ]
//
// MOVX tar over bussen fran C1 S4P2 till C2 S4P1:
//
//         C1 S4P2 S5P1 S5P2 S6P1 S6P2 | C2 S1P1 ... S3P2 | S4P1
//   ALE      ~~~~~~~~~\__________________________________________
//   RD/WR    ~~~~~~~~~~~~~~~~~~~~~~~~~~\_________________/~~~~~~~   lag 6 faser
//   P0 skr.  [   adress   ][            data                     ]
//   P0 las   [   adress   ]                             i
//
// Styrsignalerna ar registrerade (raknas ut for fasen som kommer) sa att de ar
// fria fran glitchar pa pinnarna.
module extbus import c51_pkg::*; (
  input  logic        clk, rst,
  input  tick_t       t,

  // Fran och till CPU:n
  input  logic [15:0] code_addr, xaddr,
  input  logic [7:0]  xwdata,
  input  logic        movx, movx_write, first_cycle,
  output logic [7:0]  code_data, xrdata,

  // Pinnar
  output logic        ale, psen_n, rd_n, wr_n,
  output logic [7:0]  p0_out,
  output logic        p0_oe,
  input  logic [7:0]  p0_in,
  output logic [7:0]  p2_out
);
  // ------------------------------------------------------------ Fasen som kommer
  // Faserna numreras 0..11 = S1P1..S6P2
  localparam S1P1 = 4'd0, S1P2 = 4'd1, S2P1 = 4'd2, S2P2 = 4'd3, S3P1 = 4'd4, S3P2 = 4'd5,
             S4P1 = 4'd6, S4P2 = 4'd7, S5P1 = 4'd8, S5P2 = 4'd9, S6P1 = 4'd10, S6P2 = 4'd11;
  wire [3:0] now  = {t.s - 3'd1, t.p2};
  wire [3:0] next = !t.step ? now : (now == S6P2) ? S1P1 : now + 4'd1;

  // MOVX ager bussen
  logic x;
  wire  x_next = (t.step && now == S4P1) ? (movx && first_cycle) : x;

  // ------------------------------------------------------------ Vad som hander i 'next'
  logic ale_n, psen_nx, strobe, addr_t, data_t;
  always_comb begin
    ale_n   = 1'b0;                     // ALE hog
    psen_nx = 1'b0;                     // PSEN aktiv
    strobe  = 1'b0;                     // RD eller WR aktiv
    addr_t  = 1'b0;                     // adress ut pa P0
    data_t  = 1'b0;                     // skrivdata ut pa P0
    case (next)
      S1P2, S2P1:       begin ale_n = !x_next; addr_t = !x_next; end
      S2P2:             addr_t = !x_next;
      S4P2, S5P1:       begin ale_n = 1'b1; addr_t = 1'b1; end
      S5P2:             addr_t = 1'b1;
      default:          ;
    endcase
    if (next inside {S3P1, S3P2, S4P1, S6P1, S6P2, S1P1}) psen_nx = !x_next;
    if (next <= S3P2)                                     strobe  = x_next;
    if (next >= S6P1 || next <= S4P1)                     data_t  = x_next && movx_write;
  end

  logic data_phase;
  always_ff @(posedge clk)
    if (rst) begin
      ale <= 1'b1;  psen_n <= 1'b1;  rd_n <= 1'b1;  wr_n <= 1'b1;
      p0_oe <= 1'b0;  data_phase <= 1'b0;  x <= 1'b0;
    end else begin
      x          <= x_next;
      ale        <= ale_n;
      psen_n     <= !psen_nx;
      rd_n       <= !(strobe && !movx_write);
      wr_n       <= !(strobe &&  movx_write);
      p0_oe      <= addr_t || data_t;
      data_phase <= data_t;
    end

  // ------------------------------------------------------------ Adress och data
  wire [15:0] addr = x ? xaddr : code_addr;
  assign p2_out    = addr[15:8];
  assign p0_out    = data_phase ? xwdata : addr[7:0];
  assign code_data = p0_in;
  assign xrdata    = p0_in;
endmodule
