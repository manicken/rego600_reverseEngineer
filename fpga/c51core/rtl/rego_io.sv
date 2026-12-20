// REGO600-kortets logik runt CPU:n, som annars ar lost med 2 x 4094, 4021 och inverterare:
// U7 + U8 (4094), U14 (4021), U11 + U12 (4049) och U13D/E (40106 som vanlig inverterare).
//
// Utgangarna har samma niva som 4049:orna har pa kortkontakten. Nar OE ar av drar 47 kOhm
// upp 4094-ledningarna och 4049:orna blir laga. Det ar ocksa laget under reset.
//
// OBS, maste matas pa kortet: enligt schemat gar R24-R32 till +5 V. Da ar utgangarna laga i
// 4,5 s vid varje start, samma niva som nar firmwaren slar PA dem. Gar motstanden i sjalva
// verket till jord ska PULL vara 0.
module rego_io #(
  parameter bit PULL = 1             // 4094-ledningarna nar OE ar av: 1 = +5 V, 0 = jord
) (
  input  logic       clk, rst,

  // Fran CPU:n
  input  logic       sr_clk,         // P1.3  4094 klocka (delas med DS1302)
  input  logic       sr_data,        // P1.4
  input  logic       sr_latch,       // P4.4  genomskinlig nar hog
  input  logic       pwm0,           // lag = utgangarna pa
  input  logic       in_clk,         // P4.7  4021 klocka
  input  logic       in_load,        // P4.5  4021 laddar medan hog
  output logic       in_data,        // P1.5

  // Till kraftkortet (J26), nivan efter 4049
  output logic       sv1_close_n, sv1_open_n, el3_n, p1_n, vxv_n, p2_n, comp_n, p3_n, el6_n,
  // Till signalkontakten
  output logic       alarm_relay,    // till basen pa Q1 (ingen inverterare)
  output logic       alarm_led,      // efter 4049
  // Till 4051-muxarna, som ar kvar utanfor
  output logic [2:0] mux_sel,
  output logic       mux_a_inh, mux_b_inh,

  // Fran kraftkortet
  input  logic [2:0] sense,          // 4021 D1-D3
  input  logic [2:0] phase           // fore schmittriggarna, 4021 D4-D6 ar inverterade
);
  // ------------------------------------------------------------ 4094 x 2
  logic [7:0] sh_a, sh_b, q_a, q_b;
  logic       sr_clk_d, in_clk_d;
  always_ff @(posedge clk)
    if (rst) begin
      {sh_a, sh_b, q_a, q_b} <= '1;  sr_clk_d <= 1'b1;
    end else begin
      sr_clk_d <= sr_clk;
      if (sr_clk && !sr_clk_d) begin
        sh_a <= {sh_a[6:0], sr_data};
        sh_b <= {sh_b[6:0], sh_a[7]};                  // QS1 till nasta krets
      end
      if (sr_latch) begin q_a <= sh_a; q_b <= sh_b; end
    end

  wire       oe = !pwm0;                               // U13E
  wire [7:0] a  = oe ? q_a : {8{PULL}};
  wire [7:0] b  = oe ? q_b : {8{PULL}};

  // Vippor sist, sa att pinnarna inte glitchar
  always_ff @(posedge clk)
    if (rst) begin
      {p3_n, comp_n, p2_n, vxv_n, p1_n, el3_n, sv1_open_n, sv1_close_n} <= {8{!PULL}};
      el6_n <= !PULL;  alarm_led <= 1'b0;  alarm_relay <= 1'b0;
      mux_sel <= '0;  mux_a_inh <= 1'b1;  mux_b_inh <= 1'b1;
    end else begin
      {p3_n, comp_n, p2_n, vxv_n, p1_n, el3_n, sv1_open_n, sv1_close_n} <= ~a;
      el6_n       <= ~b[5];
      alarm_led   <= ~b[6];
      alarm_relay <= q_b[4] && oe;                     // Q1 har ingen uppdragning: av utan OE
      mux_sel     <= b[2:0];
      mux_a_inh   <= b[3];
      mux_b_inh   <= !b[3] || !oe;                     // U13D
    end

  // ------------------------------------------------------------ 4021
  // Storfilter: en ingang andras forst efter tre lika prov med 512 clk emellan (ca 50-70 us,
  // upp till 180 us om en storpuls traffar mitt i ett byte).
  // Faserna vaxlar var 3,3:e ms, sa fordrojningen marks inte.
  logic [5:0] s_m, s_s, s_1, s_2, s_f;
  logic [8:0] tick;
  logic [7:0] sh_in;
  always_ff @(posedge clk)
    if (rst) begin
      {s_s, s_m, s_1, s_2, s_f} <= '0;  tick <= '0;  sh_in <= '0;  in_clk_d <= 1'b1;
    end else begin
      {s_s, s_m} <= {s_m, ~phase, sense};              // U13A-C
      tick <= tick + 9'd1;
      if (tick == '0) begin
        {s_2, s_1} <= {s_1, s_s};
        for (int i = 0; i < 6; i++)
          if (s_s[i] == s_1[i] && s_1[i] == s_2[i]) s_f[i] <= s_s[i];
      end
      in_clk_d <= in_clk;
      if (in_load)                  sh_in <= {1'b0, s_f, 1'b0};    // D7 och D0 ar inte kopplade
      else if (in_clk && !in_clk_d) sh_in <= {sh_in[6:0], 1'b0};
    end
  assign in_data = sh_in[7];
endmodule
