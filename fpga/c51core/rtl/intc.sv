// Avbrottslogiken: IEN0/IEN1, IP0/IP1, tva prioritetsnivaer, 15 kallor (80C552).
// Flaggorna sjalva bor i respektive modul.
module intc import c51_pkg::*; (
  input  logic              clk, rst,
  input  tick_t             t,
  input  bus_t              bus,
  output logic [7:0]        rdata,
  input  logic [IRQS-1:0]   irq,          // begaran, index = IRQ_xx
  output logic [IRQS-1:0]   ack,          // avbrottet taget

  output logic              valid,        // till CPU:n
  output logic [3:0]        num,
  output logic              hold,
  input  logic              cpu_ack,
  input  logic [3:0]        cpu_ack_num,
  input  logic              reti, insn_end
);
  localparam IEN0 = 8'hA8, IP0 = 8'hB8, IEN1 = 8'hE8, IP1 = 8'hF8;

  logic [7:0] ien0, ien1, ip0, ip1;
  wire  [2:0] n = bus.addr[2:0];

  // Registerbitarna i samma ordning som IRQ_xx
  wire [IRQS-1:0] en = {ien1[7], ien1[6:4], ien0[6], ien1[3:0], ien0[5:0]};
  wire [IRQS-1:0] pr = {ip1[7],  ip1[6:4],  ip0[6],  ip1[3:0],  ip0[5:0]};

  // Turordning inom samma niva, hogst forst (80C552)
  localparam logic [IRQS-1:0][3:0] ORDER = '{
    4'(IRQ_T2), 4'(IRQ_CT3), 4'(IRQ_S0), 4'(IRQ_CM2), 4'(IRQ_CT2), 4'(IRQ_T1),
    4'(IRQ_CM1), 4'(IRQ_CT1), 4'(IRQ_X1), 4'(IRQ_CM0), 4'(IRQ_CT0), 4'(IRQ_T0),
    4'(IRQ_ADC), 4'(IRQ_S1), 4'(IRQ_X0) };

  logic            busy_hi, busy_lo;      // pagaende avbrott per niva
  logic [IRQS-1:0] snap;                  // begaran provad i S5P2
  wire  [IRQS-1:0] want    = ien0[7] ? (snap & en) : '0;
  wire             go_hi   = |(want & pr) && !busy_hi;
  wire             go_lo   = |want && !busy_hi && !busy_lo;
  wire  [IRQS-1:0] pending = go_hi ? (want & pr) : want;

  logic [3:0] first;
  always_comb begin
    first = '0;
    for (int i = IRQS - 1; i >= 0; i--)
      if (pending[ORDER[i]]) first = ORDER[i];
  end

  wire ien0_hit = (bus.byte_sel && bus.addr == IEN0) || (bus.bit_sel && bus.addr[7:3] == IEN0[7:3]);
  wire ien1_hit = (bus.byte_sel && bus.addr == IEN1) || (bus.bit_sel && bus.addr[7:3] == IEN1[7:3]);
  wire ip0_hit  = (bus.byte_sel && bus.addr == IP0)  || (bus.bit_sel && bus.addr[7:3] == IP0[7:3]);
  wire ip1_hit  = (bus.byte_sel && bus.addr == IP1)  || (bus.bit_sel && bus.addr[7:3] == IP1[7:3]);

  // Ny registerbyte: hela eller en bit
  function automatic logic [7:0] upd(input logic [7:0] old, input bus_t b);
    upd = b.wdata;
    if (b.bit_sel) begin upd = old; upd[b.addr[2:0]] = b.wdata[0]; end
  endfunction

  // Alla skrivningar hit sker i instruktionens sista fas, samtidigt som insn_end
  assign hold = bus.we && (ien0_hit || ien1_hit || ip0_hit || ip1_hit);

  always_ff @(posedge clk)
    if (rst) begin
      ien0 <= '0; ien1 <= '0; ip0 <= '0; ip1 <= '0;
      busy_hi <= 1'b0; busy_lo <= 1'b0; snap <= '0; valid <= 1'b0; num <= '0;
    end else begin
      if (bus.we && ien0_hit) ien0 <= upd(ien0, bus);
      if (bus.we && ien1_hit) ien1 <= upd(ien1, bus);
      if (bus.we && ip0_hit)  ip0  <= upd(ip0,  bus);
      if (bus.we && ip1_hit)  ip1  <= upd(ip1,  bus);

      // Begaran som provades i forra cykeln avgors i den har
      if (t.s5p2) begin
        snap  <= irq;
        valid <= go_hi || go_lo;
        num   <= first;
      end

      if (cpu_ack) begin
        if (pr[cpu_ack_num]) busy_hi <= 1'b1;
        else                 busy_lo <= 1'b1;
      end
      if (reti) begin
        if (busy_hi) busy_hi <= 1'b0;
        else         busy_lo <= 1'b0;
      end
    end

  always_comb begin
    ack = '0;
    if (cpu_ack) ack[cpu_ack_num] = 1'b1;
  end

  wire [7:0] v = ien0_hit ? ien0 : ien1_hit ? ien1 : ip0_hit ? ip0 : ip1_hit ? ip1 : 8'h00;
  assign rdata = bus.bit_sel ? {7'b0, v[n]} : v;

  wire unused = insn_end;
endmodule
