// Avkodaren: opcode -> VAD som ska goras. Innehaller ingen tid och inget tillstand.
//
// Opcodekartan ar regelbunden: for lag nibble 4..F ar hog nibble operationen och
// lag nibble operanden (5 = direct, 6-7 = @Ri, 8-F = Rn). Resten, 0..3, ar specialfall.
module decoder import c51_pkg::*; (
  input  logic [7:0] op,
  output ctrl_t      c
);
  localparam ctrl_t NOP = '{
    nbytes: 2'd1, ncycles: 3'd1, rd: RD_NONE, use_ri: 1'b0, rmw: 1'b0,
    wr: WR_NONE, wd: WD_ALU, alu: ALU_B, a: A_ACC, b: B_MEM, acc_we: 1'b0,
    flags: F_NONE, cop: C_BIT, flow: GO_NEXT, cond: IF_ALWAYS, special: X_NONE };

  wire [3:0] row = op[7:4];
  wire [3:0] col = op[3:0];
  wire is_dir = col == 4'h5;
  wire is_ind = col == 4'h6 || col == 4'h7;

  // Operanden som lag nibble pekar ut, som kalla respektive mal
  rd_t src;
  wr_t dst;
  assign src = is_dir ? RD_DIR  : is_ind ? RD_IND : RD_RN;
  assign dst = is_dir ? WR_DIR2 : is_ind ? WR_IND : WR_RN;

  always_comb begin
    c = NOP;

    if (col >= 4'h4) begin
      // ------------------------------------------------ Regelbundna delen
      c.use_ri = is_ind;
      if (is_dir) c.nbytes = 2'd2;

      case (row)
        4'h0, 4'h1: begin                                   // INC / DEC
          c.alu = (row == 4'h0) ? ALU_INC : ALU_DEC;
          if (col == 4'h4) c.acc_we = 1'b1;
          else begin c.a = A_MEM; c.rd = src; c.wr = dst; c.rmw = 1'b1; end
        end

        4'h2, 4'h3, 4'h4, 4'h5, 4'h6, 4'h9, 4'hE: begin     // A <- A op kalla
          c.acc_we = 1'b1;
          if (col != 4'h4)      c.rd = src;
          else if (row != 4'hE) begin c.b = B_BYTE2; c.nbytes = 2'd2; end
          case (row)
            4'h2:    begin c.alu = ALU_ADD;  c.flags = F_ARITH; end
            4'h3:    begin c.alu = ALU_ADDC; c.flags = F_ARITH; end
            4'h9:    begin c.alu = ALU_SUBB; c.flags = F_ARITH; end
            4'h4:    c.alu = ALU_OR;
            4'h5:    c.alu = ALU_AND;
            4'h6:    c.alu = ALU_XOR;
            default: c.alu = (col == 4'h4) ? ALU_CLR : ALU_B; // CLR A / MOV A,kalla
          endcase
        end

        4'h7: begin                                         // MOV mal,#data
          c.b = B_BYTE2;  c.nbytes = 2'd2;
          if (col == 4'h4) c.acc_we = 1'b1;
          else             c.wr = dst;
          if (is_dir) begin c.b = B_BYTE3; c.nbytes = 2'd3; c.ncycles = 3'd2; end
        end

        4'h8:
          if (col == 4'h4) begin c.special = X_DIV; c.ncycles = 3'd4; end
          else begin                                        // MOV direct,kalla
            c.rd = src;  c.ncycles = 3'd2;
            c.wr     = is_dir ? WR_DIR3 : WR_DIR2;          // 85h: kallan kommer forst
            c.nbytes = is_dir ? 2'd3 : 2'd2;
          end

        4'hA:
          if (col == 4'h4) begin c.special = X_MUL; c.ncycles = 3'd4; end
          else if (is_dir) c.nbytes = 2'd1;                 // A5h: oanvand, som NOP
          else begin                                        // MOV mal,direct
            c.rd = RD_DIR; c.wr = dst; c.nbytes = 2'd2; c.ncycles = 3'd2;
          end

        4'hB: begin                                         // CJNE
          c.alu = ALU_CMP; c.flags = F_C; c.nbytes = 2'd3; c.ncycles = 3'd2;
          c.flow = GO_REL; c.cond = IF_NE;
          if (is_dir) c.rd = RD_DIR;                        // A mot direct
          else begin
            c.b = B_BYTE2;                                  // A, @Ri eller Rn mot #data
            if (col != 4'h4) begin c.a = A_MEM; c.rd = src; end
          end
        end

        4'hC: begin
          c.acc_we = 1'b1;
          if (col == 4'h4) c.alu = ALU_SWAP;
          else begin c.rd = src; c.wr = dst; c.wd = WD_ACC; end // XCH
        end

        4'hD:
          if (col == 4'h4) begin c.alu = ALU_DA; c.acc_we = 1'b1; c.flags = F_C; end
          else if (is_ind) begin                            // XCHD
            c.alu = ALU_XCHD; c.acc_we = 1'b1;
            c.rd = RD_IND; c.wr = WR_IND; c.wd = WD_XCHD;
          end else begin                                    // DJNZ
            c.alu = ALU_DEC; c.a = A_MEM; c.rd = src; c.wr = dst; c.rmw = 1'b1;
            c.nbytes = is_dir ? 2'd3 : 2'd2; c.ncycles = 3'd2;
            c.flow = GO_REL; c.cond = IF_RES;
          end

        4'hF:
          if (col == 4'h4) begin c.alu = ALU_CPL; c.acc_we = 1'b1; end
          else begin c.wr = dst; c.wd = WD_ACC; end         // MOV mal,A
      endcase

    end else begin
      // ------------------------------------------------ Specialfallen
      casez (op)
        // Hopp
        8'b???0_0001: begin c.flow = GO_A11;    c.nbytes = 2'd2; c.ncycles = 3'd2; end
        8'b???1_0001: begin c.flow = GO_CALL11; c.nbytes = 2'd2; c.ncycles = 3'd2; end
        8'h02:        begin c.flow = GO_A16;    c.nbytes = 2'd3; c.ncycles = 3'd2; end
        8'h12:        begin c.flow = GO_CALL16; c.nbytes = 2'd3; c.ncycles = 3'd2; end
        8'h22:        begin c.flow = GO_RET;    c.ncycles = 3'd2; end
        8'h32:        begin c.flow = GO_RETI;   c.ncycles = 3'd2; end
        8'h73:        begin c.flow = GO_A_DPTR; c.ncycles = 3'd2; end
        8'h80, 8'h40, 8'h50, 8'h60, 8'h70: begin            // SJMP JC JNC JZ JNZ
          c.flow = GO_REL; c.nbytes = 2'd2; c.ncycles = 3'd2;
          case (row)
            4'h4:    c.cond = IF_C;
            4'h5:    c.cond = IF_NC;
            4'h6:    c.cond = IF_Z;
            4'h7:    c.cond = IF_NZ;
            default: c.cond = IF_ALWAYS;
          endcase
        end
        8'h10, 8'h20, 8'h30: begin                          // JBC JB JNB
          c.flow = GO_REL; c.nbytes = 2'd3; c.ncycles = 3'd2; c.rd = RD_BIT;
          c.cond = (row == 4'h3) ? IF_NBIT : IF_BIT;
          if (row == 4'h1) begin c.rmw = 1'b1; c.wr = WR_BIT; c.wd = WD_0; end
        end

        // Logik direkt mot direct
        8'h42, 8'h52, 8'h62, 8'h43, 8'h53, 8'h63: begin
          c.alu = (row == 4'h4) ? ALU_OR : (row == 4'h5) ? ALU_AND : ALU_XOR;
          c.a = A_MEM; c.rd = RD_DIR; c.wr = WR_DIR2; c.rmw = 1'b1;
          if (col == 4'h2) begin c.b = B_ACC; c.nbytes = 2'd2; end
          else begin c.b = B_BYTE3; c.nbytes = 2'd3; c.ncycles = 3'd2; end
        end

        // Rotation
        8'h03: begin c.alu = ALU_RR;  c.acc_we = 1'b1; end
        8'h23: begin c.alu = ALU_RL;  c.acc_we = 1'b1; end
        8'h13: begin c.alu = ALU_RRC; c.acc_we = 1'b1; c.flags = F_C; end
        8'h33: begin c.alu = ALU_RLC; c.acc_we = 1'b1; c.flags = F_C; end

        // Carry och bitar
        8'h72, 8'h82, 8'hA0, 8'hB0, 8'hA2: begin            // C <- C op bit
          c.rd = RD_BIT; c.flags = F_BITOP; c.nbytes = 2'd2;
          c.ncycles = (op == 8'hA2) ? 3'd1 : 3'd2;
          case (op)
            8'h72:   c.cop = C_OR;
            8'hA0:   c.cop = C_ORN;
            8'h82:   c.cop = C_AND;
            8'hB0:   c.cop = C_ANDN;
            default: c.cop = C_BIT;
          endcase
        end
        8'hC3: begin c.flags = F_BITOP; c.cop = C_CLR; end
        8'hD3: begin c.flags = F_BITOP; c.cop = C_SET; end
        8'hB3: begin c.flags = F_BITOP; c.cop = C_CPL; end
        8'hC2: begin c.wr = WR_BIT; c.wd = WD_0; c.nbytes = 2'd2; end
        8'hD2: begin c.wr = WR_BIT; c.wd = WD_1; c.nbytes = 2'd2; end
        8'h92: begin c.wr = WR_BIT; c.wd = WD_C; c.nbytes = 2'd2; c.ncycles = 3'd2; end
        8'hB2: begin
          c.rd = RD_BIT; c.rmw = 1'b1; c.wr = WR_BIT; c.wd = WD_NBIT; c.nbytes = 2'd2;
        end

        // Stack
        8'hC0: begin
          c.rd = RD_DIR; c.wr = WR_STACK; c.wd = WD_MEM; c.nbytes = 2'd2; c.ncycles = 3'd2;
        end
        8'hD0: begin
          c.rd = RD_STACK; c.wr = WR_DIR2; c.wd = WD_MEM; c.nbytes = 2'd2; c.ncycles = 3'd2;
        end

        // DPTR, MOVC och MOVX
        8'h90: begin c.special = X_MOV_DPTR; c.nbytes = 2'd3; c.ncycles = 3'd2; end
        8'hA3: begin c.special = X_INC_DPTR; c.ncycles = 3'd2; end
        8'h83: begin c.special = X_MOVC_PC;   c.acc_we = 1'b1; c.ncycles = 3'd2; end
        8'h93: begin c.special = X_MOVC_DPTR; c.acc_we = 1'b1; c.ncycles = 3'd2; end
        8'hE0, 8'hE2, 8'hE3: begin
          c.special = X_MOVX_RD; c.acc_we = 1'b1; c.ncycles = 3'd2; c.use_ri = op[1];
        end
        8'hF0, 8'hF2, 8'hF3: begin
          c.special = X_MOVX_WR; c.ncycles = 3'd2; c.use_ri = op[1];
        end
        default: ;                                          // 00h NOP
      endcase
    end
  end
endmodule
