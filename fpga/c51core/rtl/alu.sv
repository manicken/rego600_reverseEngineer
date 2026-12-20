// ALU:n, ren kombinatorik.
module alu import c51_pkg::*; (
  input  alu_op_t    op,
  input  logic [7:0] a, b,
  input  logic       ci, aci,
  output logic [7:0] y,
  output logic       co, aco, ovo
);
  wire sub = op == ALU_SUBB;
  wire cin = (op == ALU_ADDC || sub) && ci;

  // Addition och subtraktion delas upp i 4 + 3 + 1 bitar for att fa AC och OV
  logic [4:0] lo;
  logic [3:0] mid;
  logic [1:0] hi;
  always_comb
    if (sub) begin
      lo  = {1'b0, a[3:0]} - {1'b0, b[3:0]} - {4'b0, cin};
      mid = {1'b0, a[6:4]} - {1'b0, b[6:4]} - {3'b0, lo[4]};
      hi  = {1'b0, a[7]}   - {1'b0, b[7]}   - {1'b0, mid[3]};
    end else begin
      lo  = {1'b0, a[3:0]} + {1'b0, b[3:0]} + {4'b0, cin};
      mid = {1'b0, a[6:4]} + {1'b0, b[6:4]} + {3'b0, lo[4]};
      hi  = {1'b0, a[7]}   + {1'b0, b[7]}   + {1'b0, mid[3]};
    end

  // Decimaljustering
  logic [8:0] da_lo, da_hi;
  always_comb begin
    da_lo = {1'b0, a} + ((a[3:0] > 4'd9 || aci) ? 9'h006 : 9'h000);
    da_hi = {1'b0, da_lo[7:0]} +
            ((da_lo[7:4] > 4'd9 || da_lo[8] || ci) ? 9'h060 : 9'h000);
  end

  always_comb begin
    y   = b;
    co  = ci;
    aco = lo[4];
    ovo = hi[1] ^ mid[3];
    case (op)
      ALU_ADD, ALU_ADDC, ALU_SUBB: begin y = {hi[0], mid[2:0], lo[3:0]}; co = hi[1]; end
      ALU_CMP:  co = a < b;
      ALU_INC:  y = a + 8'd1;
      ALU_DEC:  y = a - 8'd1;
      ALU_AND:  y = a & b;
      ALU_OR:   y = a | b;
      ALU_XOR:  y = a ^ b;
      ALU_RL:   y = {a[6:0], a[7]};
      ALU_RLC:  {co, y} = {a, ci};
      ALU_RR:   y = {a[0], a[7:1]};
      ALU_RRC:  {y, co} = {ci, a};
      ALU_SWAP: y = {a[3:0], a[7:4]};
      ALU_DA:   begin y = da_hi[7:0]; co = ci | da_lo[8] | da_hi[8]; end
      ALU_CPL:  y = ~a;
      ALU_CLR:  y = 8'h00;
      ALU_XCHD: y = {a[7:4], b[3:0]};
      default:  ;                                  // ALU_B
    endcase
  end
endmodule
