// CPU:ns maskineri: NAR saker hander. Vad som ska goras kommer fran avkodaren.
//
// Samma schema galler alla instruktioner (C1 = forsta cykeln):
//
//   C1 S1P1  opcode in                 C2 S1P1  byte 3 in (eller MOVC-data)
//   C1 S2    las Rn, Ri eller stack    C2 S2    CALL: PCL till stacken
//   C1 S3    las @Ri (RET: PCL)        C2 S3    CALL: PCH till stacken
//   C1 S4P1  byte 2 in                 C2 S4P1  hopp: PC laddas
//   C1 S5    las direct eller bit
//   Sista cykeln, S6: allt skrivs tillbaka
//
// Eftersom allt ar skrivet innan nasta instruktion borjar finns inga hazards.
module cpu import c51_pkg::*; (
  input  logic        clk, rst,
  input  tick_t       t,

  // Internbussen
  output bus_t        bus,
  input  logic [7:0]  rdata,          // OR av alla modulers lasdata

  // Programminne. Adressen ligger stilla S1P2-S4P1 och S4P2-S1P1,
  // data tas in i slutet av S4P1 respektive S1P1.
  output logic [15:0] code_addr,
  input  logic [7:0]  code_data,

  // Externt dataminne (MOVX). xrd/xwr aktiva C2 S1-S3, data tas in sist i S3.
  output logic [15:0] xaddr,
  output logic [7:0]  xwdata,
  input  logic [7:0]  xrdata,
  output logic        xrd, xwr,
  output logic        movx, movx_write, first_cycle,   // till den externa bussen
  input  logic [7:0]  p2_latch,       // hog adressbyte for MOVX @Ri

  // Avbrott
  input  logic        irq_valid,
  input  logic [3:0]  irq_num,
  input  logic        irq_hold,       // IE/IP skrevs: vanta en instruktion till
  output logic        irq_ack,
  output logic [3:0]  irq_ack_num,
  output logic        reti,
  input  logic        halt,           // idle eller power-down (PCON)
  output logic        insn_end        // sista fasen i instruktionen
);
  // ------------------------------------------------------------ Tid
  logic [1:0] cyc;                                        // 0 = C1
  wire state_end = t.step && t.p2;
  wire p1_end    = t.step && !t.p2;
  wire c1 = cyc == 2'd0;
  wire c2 = cyc == 2'd1;

  // ------------------------------------------------------------ Instruktionen
  logic [7:0] ir, byte2, byte3;
  logic       in_irq;                                     // hardvaru-LCALL pagar
  logic       idle;                                       // star still, en tom cykel i taget
  logic [3:0] vec;
  ctrl_t      dec, c;
  decoder u_decoder (.op(ir), .c(dec));

  always_comb begin
    c = dec;
    if (in_irq) begin
      c = '0;                                             // alla falt "gor inget"
      c.ncycles = 3'd2;
      c.flow    = GO_IRQ;
    end else if (idle) begin
      c = '0;
      c.ncycles = 3'd1;
    end
  end

  wire last = {1'b0, cyc} == c.ncycles - 3'd1;
  assign insn_end = state_end && t.s == 3'd6 && last;

  wire is_call = c.flow inside {GO_CALL16, GO_CALL11, GO_IRQ};
  wire is_ret  = c.flow inside {GO_RET, GO_RETI};
  wire is_movc = c.special inside {X_MOVC_PC, X_MOVC_DPTR};
  wire is_movx = c.special inside {X_MOVX_RD, X_MOVX_WR};
  wire is_md   = c.special inside {X_MUL, X_DIV};

  // ------------------------------------------------------------ Arbetsregister
  logic [15:0] pc;
  logic [7:0]  mem;                                       // inlast operand
  logic [7:0]  ri;                                        // pekaren R0/R1
  logic [7:0]  ret_lo;

  logic [7:0]  acc, b, psw, sp;
  logic [15:0] dptr;

  // ------------------------------------------------------------ ALU
  logic [7:0] alu_a, alu_b, alu_y;
  logic       alu_c, alu_ac, alu_ov;
  assign alu_a = (c.a == A_MEM) ? mem : acc;
  always_comb
    case (c.b)
      B_ACC:   alu_b = acc;
      B_BYTE2: alu_b = byte2;
      B_BYTE3: alu_b = byte3;
      default: alu_b = mem;
    endcase
  alu u_alu (.op(c.alu), .a(alu_a), .b(alu_b), .ci(psw[7]), .aci(psw[6]),
             .y(alu_y), .co(alu_c), .aco(alu_ac), .ovo(alu_ov));

  logic bit_c;                                            // ny carry for bitoperationer
  always_comb
    case (c.cop)
      C_AND:   bit_c = psw[7] &  mem[0];
      C_ANDN:  bit_c = psw[7] & ~mem[0];
      C_OR:    bit_c = psw[7] |  mem[0];
      C_ORN:   bit_c = psw[7] | ~mem[0];
      C_CLR:   bit_c = 1'b0;
      C_SET:   bit_c = 1'b1;
      C_CPL:   bit_c = ~psw[7];
      default: bit_c = mem[0];
    endcase

  logic [7:0] md_a, md_b;
  logic       md_ov;
  muldiv u_muldiv (.clk, .rst, .step(t.step),
    .start(c1 && t.s == 3'd2 && is_md), .is_div(c.special == X_DIV),
    .a(acc), .b(b), .y_a(md_a), .y_b(md_b), .ov(md_ov));

  // ------------------------------------------------------------ Hopp
  logic taken;
  always_comb
    case (c.cond)
      IF_C:    taken = psw[7];
      IF_NC:   taken = !psw[7];
      IF_Z:    taken = acc == 8'h00;
      IF_NZ:   taken = acc != 8'h00;
      IF_BIT:  taken = mem[0];
      IF_NBIT: taken = !mem[0];
      IF_NE:   taken = alu_a != alu_b;
      IF_RES:  taken = alu_y != 8'h00;                    // DJNZ
      default: taken = 1'b1;
    endcase

  wire [7:0] offset = (c.nbytes == 2'd3) ? byte3 : byte2;
  logic [15:0] target;
  always_comb
    case (c.flow)
      GO_REL:             target = taken ? pc + {{8{offset[7]}}, offset} : pc;
      GO_A16, GO_CALL16:  target = {byte2, byte3};
      GO_A11, GO_CALL11:  target = {pc[15:11], ir[7:5], byte2};
      GO_RET, GO_RETI:    target = {mem, ret_lo};
      GO_A_DPTR:          target = dptr + {8'h00, acc};
      GO_IRQ:             target = {9'h0, vec, 3'b011};
      default:            target = pc;
    endcase

  // ------------------------------------------------------------ Internbussen
  logic [7:0] wd;
  always_comb
    case (c.wd)
      WD_ACC:  wd = acc;
      WD_MEM:  wd = mem;
      WD_XCHD: wd = {mem[7:4], acc[3:0]};
      WD_0:    wd = 8'h00;
      WD_1:    wd = 8'h01;
      WD_C:    wd = {7'b0, psw[7]};
      WD_NBIT: wd = {7'b0, ~mem[0]};
      default: wd = alu_y;
    endcase

  wire [7:0] rn_addr = {3'b000, psw[4:3], ir[2:0]};
  wire [7:0] ri_addr = {3'b000, psw[4:3], 2'b00, ir[0]};

  always_comb begin
    bus       = '0;
    bus.rmw   = c.rmw;
    bus.wdata = wd;

    if (c1 && t.s == 3'd2) begin
      if (c.use_ri)                         begin bus.byte_sel = 1'b1; bus.addr = ri_addr; end
      else if (c.rd == RD_RN)               begin bus.byte_sel = 1'b1; bus.addr = rn_addr; end
      else if (c.rd == RD_STACK || is_ret)  begin bus.ind_sel  = 1'b1; bus.addr = sp;      end
    end
    if (c1 && t.s == 3'd3) begin
      if (c.rd == RD_IND)                   begin bus.ind_sel  = 1'b1; bus.addr = ri;      end
      else if (is_ret)                      begin bus.ind_sel  = 1'b1; bus.addr = sp;      end
    end
    if (c1 && t.s == 3'd5) begin
      bus.addr     = byte2;
      bus.byte_sel = c.rd == RD_DIR;
      bus.bit_sel  = c.rd == RD_BIT;
    end
    if (c2 && is_call && (t.s == 3'd2 || t.s == 3'd3)) begin
      bus.ind_sel = 1'b1;
      bus.addr    = sp;
      bus.wdata   = (t.s == 3'd2) ? pc[7:0] : pc[15:8];
      bus.we      = state_end;
    end
    if (last && t.s == 3'd6) begin
      bus.we = state_end && c.wr != WR_NONE;
      case (c.wr)
        WR_RN:    begin bus.byte_sel = 1'b1; bus.addr = rn_addr; end
        WR_IND:   begin bus.ind_sel  = 1'b1; bus.addr = ri;      end
        WR_DIR2:  begin bus.byte_sel = 1'b1; bus.addr = byte2;   end
        WR_DIR3:  begin bus.byte_sel = 1'b1; bus.addr = byte3;   end
        WR_STACK: begin bus.ind_sel  = 1'b1; bus.addr = sp;      end
        WR_BIT: begin
          bus.bit_sel = 1'b1;  bus.addr = byte2;
          // JBC skriver bara om biten var satt, annars kan en flagga som
          // hardvaran just satt tappas
          if (c.flow == GO_REL && !taken) bus.we = 1'b0;
        end
        default: ;
      endcase
    end
  end

  // ------------------------------------------------------------ CPU-registren
  logic [7:0] regs_rdata;
  wire  [7:0] rd = rdata | regs_rdata;

  wire s2_end = state_end && t.s == 3'd2;
  wire s3_end = state_end && t.s == 3'd3;

  cpu_regs u_regs (.clk, .rst, .bus, .rdata(regs_rdata),
    .acc_we  (insn_end && (c.acc_we || is_md)),
    .acc_in  (is_md ? md_a : alu_y),
    .b_we    (insn_end && is_md),
    .b_in    (md_b),
    .dptr_we (insn_end && c.special inside {X_MOV_DPTR, X_INC_DPTR}),
    .dptr_in (c.special == X_INC_DPTR ? dptr + 16'd1 : {byte2, byte3}),
    .cy_we   (insn_end && (c.flags != F_NONE || is_md)),
    .cy_in   (is_md ? 1'b0 : c.flags == F_BITOP ? bit_c : alu_c),
    .ac_we   (insn_end && c.flags == F_ARITH),
    .ac_in   (alu_ac),
    .ov_we   (insn_end && (c.flags == F_ARITH || is_md)),
    .ov_in   (is_md ? md_ov : alu_ov),
    .sp_inc  ((c1 && s2_end && (c.wr == WR_STACK || is_call)) || (c2 && s2_end && is_call)),
    .sp_dec  ((c1 && s2_end && (c.rd == RD_STACK || is_ret))  || (c1 && s3_end && is_ret)),
    .acc, .b, .psw, .sp, .dptr);

  // ------------------------------------------------------------ Minnena utanfor
  // MOVC lanar en hamtning: C1 S4P2 - C2 S1P1
  wire movc_slot = is_movc && ((c1 && (t.s > 3'd4 || (t.s == 3'd4 && t.p2))) ||
                               (c2 && t.s == 3'd1 && !t.p2));
  assign code_addr = !movc_slot ? pc
                   : {8'h00, acc} + (c.special == X_MOVC_PC ? pc : dptr);

  assign xaddr  = c.use_ri ? {p2_latch, ri} : dptr;
  assign xwdata = acc;
  wire   x_time = c2 && t.s <= 3'd3;
  assign xrd    = x_time && c.special == X_MOVX_RD;
  assign xwr    = x_time && c.special == X_MOVX_WR;

  assign movx        = is_movx;
  assign movx_write  = c.special == X_MOVX_WR;
  assign first_cycle = c1;

  // ------------------------------------------------------------ Sekvensering
  always_ff @(posedge clk)
    if (rst) begin
      cyc <= '0;  pc <= '0;  ir <= '0;  byte2 <= '0;  byte3 <= '0;
      mem <= '0;  ri <= '0;  ret_lo <= '0;  in_irq <= 1'b0;  idle <= 1'b0;  vec <= '0;
    end else begin
      // Hamtning
      if (p1_end && t.s == 3'd1 && c1 && !in_irq && !idle) begin ir <= code_data; pc <= pc + 16'd1; end
      if (p1_end && t.s == 3'd4 && c1) begin
        byte2 <= code_data;
        if (c.nbytes >= 2'd2) pc <= pc + 16'd1;
      end
      if (p1_end && t.s == 3'd1 && c2) begin
        byte3 <= code_data;
        if (c.nbytes == 2'd3) pc <= pc + 16'd1;
        if (is_movc)          mem <= code_data;
      end
      if (p1_end && t.s == 3'd4 && c2 && c.flow != GO_NEXT) pc <= target;

      // Operander
      if (c1 && s2_end) begin if (c.use_ri) ri <= rd; else mem <= rd; end
      if (c1 && s3_end) begin
        if (c.rd == RD_IND) mem    <= rd;
        if (is_ret)         ret_lo <= rd;
      end
      if (c1 && state_end && t.s == 3'd5 && (c.rd == RD_DIR || c.rd == RD_BIT)) mem <= rd;
      if (c2 && s3_end && c.special == X_MOVX_RD) mem <= xrdata;

      // Nasta cykel eller nasta instruktion
      if (state_end && t.s == 3'd6) cyc <= last ? 2'd0 : cyc + 2'd1;
      if (insn_end) begin
        in_irq <= irq_valid && !irq_hold && !reti;
        idle   <= halt && !(irq_valid && !irq_hold && !reti);
        vec    <= irq_num;
      end
    end

  assign reti        = insn_end && c.flow == GO_RETI;
  assign irq_ack     = in_irq && c1 && s2_end;
  assign irq_ack_num = vec;

endmodule
