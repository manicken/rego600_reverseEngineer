// CPU:ns egna register. Ligger pa bussen som vilken SFR-modul som helst, men
// CPU:n kommer dessutom at dem direkt.
module cpu_regs import c51_pkg::*; (
  input  logic        clk, rst,
  input  bus_t        bus,
  output logic [7:0]  rdata,

  input  logic        acc_we,  b_we,  dptr_we,
  input  logic [7:0]  acc_in,  b_in,
  input  logic [15:0] dptr_in,
  input  logic        cy_we,   ac_we, ov_we,
  input  logic        cy_in,   ac_in, ov_in,
  input  logic        sp_inc,  sp_dec,

  output logic [7:0]  acc, b, psw, sp,
  output logic [15:0] dptr
);
  localparam SP = 8'h81, DPL = 8'h82, DPH = 8'h83, PSW = 8'hD0, ACC = 8'hE0, B = 8'hF0;

  logic [7:1] psw_r;
  assign psw = {psw_r, ^acc};                 // P ar alltid pariteten av ACC

  wire [2:0] n       = bus.addr[2:0];
  wire       psw_bit = bus.bit_sel && bus.addr[7:3] == PSW[7:3];
  wire       acc_bit = bus.bit_sel && bus.addr[7:3] == ACC[7:3];
  wire       b_bit   = bus.bit_sel && bus.addr[7:3] == B[7:3];

  always_ff @(posedge clk)
    if (rst) begin
      acc <= '0;  b <= '0;  psw_r <= '0;  sp <= 8'h07;  dptr <= '0;
    end else begin
      // Direkt fran CPU:n
      if (acc_we)  acc  <= acc_in;
      if (b_we)    b    <= b_in;
      if (dptr_we) dptr <= dptr_in;
      if (cy_we)   psw_r[7] <= cy_in;
      if (ac_we)   psw_r[6] <= ac_in;
      if (ov_we)   psw_r[2] <= ov_in;
      if (sp_inc)  sp <= sp + 8'd1;
      if (sp_dec)  sp <= sp - 8'd1;
      // Via bussen
      if (bus.we && bus.byte_sel)
        case (bus.addr)
          SP:      sp         <= bus.wdata;
          DPL:     dptr[7:0]  <= bus.wdata;
          DPH:     dptr[15:8] <= bus.wdata;
          PSW:     psw_r      <= bus.wdata[7:1];
          ACC:     acc        <= bus.wdata;
          B:       b          <= bus.wdata;
          default: ;
        endcase
      if (bus.we && psw_bit && n != 3'd0) psw_r[n] <= bus.wdata[0];
      if (bus.we && acc_bit)              acc[n]   <= bus.wdata[0];
      if (bus.we && b_bit)                b[n]     <= bus.wdata[0];
    end

  always_comb begin
    rdata = '0;
    if (bus.byte_sel)
      case (bus.addr)
        SP:      rdata = sp;
        DPL:     rdata = dptr[7:0];
        DPH:     rdata = dptr[15:8];
        PSW:     rdata = psw;
        ACC:     rdata = acc;
        B:       rdata = b;
        default: ;
      endcase
    if (psw_bit) rdata = {7'b0, psw[n]};
    if (acc_bit) rdata = {7'b0, acc[n]};
    if (b_bit)   rdata = {7'b0, b[n]};
  end
endmodule
