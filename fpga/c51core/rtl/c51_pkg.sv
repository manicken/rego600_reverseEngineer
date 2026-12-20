// Gemensamma typer. Har star vad alla signaler i coren betyder.
package c51_pkg;

  // ---------------------------------------------------------------- Tid
  // En maskincykel = S1..S6, varje tillstand = P1 + P2.
  typedef struct packed {
    logic [2:0] s;      // 1..6
    logic       p2;     // 0 = P1, 1 = P2
    logic       step;   // fasen ar slut vid nasta klockflank
    logic       s5p2;   // puls i slutet av S5P2 (timers, avbrott, pinnar)
  } tick_t;

  // ---------------------------------------------------------------- Intern buss
  // En bussatkomst tar ett tillstand: adressen ligger stilla under P1+P2,
  // lasdata ar giltig i slutet av P2 och 'we' ar en puls i slutet av P2.
  //
  // Tre skilda adressomraden delar pa samma 8 adressledningar:
  //   byte_sel  00-7F RAM, 80-FF SFR           (direkt adressering)
  //   bit_sel   00-7F RAM 20h-2Fh, 80-FF SFR   (bitadressering, data i bit 0)
  //   ind_sel   00-FF RAM                      (@Ri och stacken)
  typedef struct packed {
    logic [7:0] addr;
    logic       byte_sel;
    logic       bit_sel;
    logic       ind_sel;
    logic       we;
    logic       rmw;    // portar: las latchen i stallet for pinnen
    logic [7:0] wdata;
  } bus_t;

  // ---------------------------------------------------------------- Avbrott
  // Nummer n har vektor 8*n + 3 (80C552).
  localparam int IRQS = 15;
  localparam int IRQ_X0 = 0, IRQ_T0 = 1, IRQ_X1 = 2, IRQ_T1 = 3, IRQ_S0 = 4,
                 IRQ_S1 = 5, IRQ_CT0 = 6, IRQ_CT1 = 7, IRQ_CT2 = 8, IRQ_CT3 = 9,
                 IRQ_ADC = 10, IRQ_CM0 = 11, IRQ_CM1 = 12, IRQ_CM2 = 13, IRQ_T2 = 14;

  // ---------------------------------------------------------------- Styrsignaler
  typedef enum logic [4:0] {
    ALU_B,                                  // slapp igenom b
    ALU_ADD, ALU_ADDC, ALU_SUBB, ALU_CMP,
    ALU_INC, ALU_DEC,                       // arbetar pa a
    ALU_AND, ALU_OR, ALU_XOR,
    ALU_RL, ALU_RLC, ALU_RR, ALU_RRC, ALU_SWAP, ALU_DA, ALU_CPL, ALU_CLR,
    ALU_XCHD                                // {a hog, b lag}
  } alu_op_t;

  typedef enum logic       {A_ACC, A_MEM}                   a_sel_t;
  typedef enum logic [1:0] {B_MEM, B_ACC, B_BYTE2, B_BYTE3} b_sel_t;

  // Vad lases in till 'mem'?
  typedef enum logic [2:0] {RD_NONE, RD_RN, RD_IND, RD_DIR, RD_BIT, RD_STACK} rd_t;
  // Vart skrivs resultatet pa bussen?
  typedef enum logic [2:0] {WR_NONE, WR_RN, WR_IND, WR_DIR2, WR_DIR3, WR_BIT, WR_STACK} wr_t;
  // Vad skrivs?
  typedef enum logic [2:0] {WD_ALU, WD_ACC, WD_MEM, WD_XCHD, WD_0, WD_1, WD_C, WD_NBIT} wd_t;
  // Vilka flaggor andras?
  typedef enum logic [1:0] {F_NONE, F_C, F_ARITH, F_BITOP} flags_t;
  typedef enum logic [2:0] {C_BIT, C_AND, C_ANDN, C_OR, C_ORN, C_CLR, C_SET, C_CPL} cop_t;

  typedef enum logic [3:0] {
    GO_NEXT, GO_REL, GO_A16, GO_A11, GO_CALL16, GO_CALL11, GO_RET, GO_RETI, GO_A_DPTR, GO_IRQ
  } flow_t;
  typedef enum logic [3:0] {
    IF_ALWAYS, IF_C, IF_NC, IF_Z, IF_NZ, IF_BIT, IF_NBIT, IF_NE, IF_RES
  } cond_t;

  typedef enum logic [3:0] {
    X_NONE, X_MUL, X_DIV, X_MOV_DPTR, X_INC_DPTR, X_MOVC_PC, X_MOVC_DPTR,
    X_MOVX_RD, X_MOVX_WR
  } special_t;

  typedef struct packed {
    logic [1:0] nbytes;   // 1..3 (0 = avbrottsanrop)
    logic [2:0] ncycles;  // 1, 2 eller 4
    rd_t        rd;
    logic       use_ri;   // las in R0/R1 som pekare
    logic       rmw;
    wr_t        wr;
    wd_t        wd;
    alu_op_t    alu;
    a_sel_t     a;
    b_sel_t     b;
    logic       acc_we;   // ALU-resultatet till ACC
    flags_t     flags;
    cop_t       cop;
    flow_t      flow;
    cond_t      cond;
    special_t   special;
  } ctrl_t;

endpackage
