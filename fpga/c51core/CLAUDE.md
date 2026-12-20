# c51core: 8051/80C552-core i SystemVerilog

Mål: en läsbar, modulär 80C552 som kan köra REGO600-firmwaren. Läsbarhet går före storlek.
Svara på svenska. Kommentarer i koden skrivs på svenska utan å/ä/ö.

## Uppbyggnad
| Fil | Ansvar |
|---|---|
| `c51_pkg.sv` | Alla gemensamma typer: tid, buss, styrsignaler, avbrottsnummer |
| `phase_gen.sv` | Fasräknaren S1P1-S6P2. Enda stället som vet om 6- eller 12-läge |
| `decoder.sv` | Opcode -> *vad* som ska göras. Ingen tid, inget tillstånd |
| `cpu.sv` | *När* det görs. Schemat står överst i filen |
| `alu.sv`, `muldiv.sv`, `cpu_regs.sv` | Räkning, ACC/B/PSW/SP/DPTR |
| `iram.sv`, `port.sv`, `timer01.sv`, `intc.sv` | Moduler på bussen |
| `sio1.sv` | I²C, master och slav. Räknar på bussens verkliga flanker |
| `adc.sv` | `ADCON`, `ADCH`, P5. Originalets tider: 50 maskincykler, varav 8 sampling |
| `adc10662.sv` | Drivrutin för den yttre ADC-kretsen. Byts i `c51_chip.sv` |
| `uart.sv` | Serieporten S0, läge 1-3 |
| `pcon.sv` | PCON (SMOD, idle) och vakthunden T3, som hör ihop via WLE |
| `pwm.sv` | PWM0, PWM1 |
| `c51.sv` | Coren, där modulerna kopplas ihop. Enkla minnesbussar, för minnen inne i FPGA:n |
| `extbus.sv` | Externa bussen: ALE, PSEN, RD, WR, multiplexad P0. Tidsdiagram överst i filen |
| `c51_chip.sv` | Hela kretsen sedd från pinnarna: `c51` + `extbus` |
| `rego_io.sv` | REGO600-kortets logik: 2 x 4094, 4021 och inverterarna. CPU:n vet inget om den |
| `tc1232.sv` | Vakthunden på P4.1. `HAS_TC1232 = 0` i `rego600.sv` om en yttre krets sitter på `rst_in` |
| `rego600.sv` | Kortets toppmodul: `c51_chip` + `rego_io`, med signalnamn efter funktion |

## Regler
1. En modul per kapitel i databladet, med databladets namn på register.
2. Varje modul äger och avkodar sina egna register. Ingen central SFR-lista.
3. Modulen svarar 0 på `rdata` när den inte är adresserad. Allt OR:as ihop i `c51.sv`.
4. Byte- och bitadresser är skilda adressområden: `byte_sel`, `bit_sel` och `ind_sel` (@Ri/stack)
   delar på `addr`. En bitskrivning ändrar bara sin bit, aldrig hela byten. FCh med `byte_sel` är
   PWM0, FCh med `bit_sel` är IP1 bit 4.
5. All tid kommer från `tick_t`. Hårdvaran ändrar register i S5P2, CPU:n skriver sist i S6P2.
6. Allt skrivs tillbaka innan nästa instruktion börjar, så hazards finns inte. Behåll det så.
7. Filordning: register, läsning/skrivning, funktion, utgångar.

## Lägga till en modul
Kopiera mönstret i `port.sv` eller `timer01.sv`, instansiera i `c51.sv`, lägg `rd_xxx` i OR-raden
och koppla eventuella `irq[IRQ_xx]`/`ack[IRQ_xx]`. CPU:n ska inte behöva ändras.

## Test
`make` kör allt, `SEEDS=20 make` går snabbare. Kör alltid innan något kallas klart.
- Slumpade program jämförs med js51 efter varje instruktion. `sim/compare.js` rättar fyra saker i
  js51 under jämförelsen: PUSH SP, POP SP, MOVX @Ri (P2) och adresser som slår runt vid 64K.
- Maskincykler per opcode jämförs med uCsim.
- `tests/*.asm` är riktade tester för timers och avbrott. Nya moduler ska få ett eget.

- `sim/tb_chip.cpp` kör på pinnivå med modeller av latch, EPROM och RAM. Den larmar om busskrockar,
  instabil adress eller skrivdata, och minnena ger skräp tills accesstiden gått.

- `sim/tb_sio1.cpp` låter två SIO1 och en tredje enhet dela buss. `V=1 build/sio1/tb` visar varje fall.
- `build/chip/tb ROM.bin N --rego --i2clog i2c.txt` loggar all I2C-trafik. `--i2c 50` lägger till en
  minnesenhet på adress 50h.

## REGO600-kortet
Program i 27SF512 via PSEN. Data via MOVX: 62256 på P4.2, 29F040 på P4.0 (aktivt låga, aldrig samtidigt).
Flashens A16 = P3.3, A17 = P3.5, A18 = P3.4. `--rego [FLASH.bin]` i testbänken kopplar så.
Flashmodellen kan bara läsas; kommandona för skrivning och radering saknas.

## Medvetna förenklingar
- Alltid externt program (EA = 0). Läses P0/P2 som portar ges latchen, inte bussen.
- Pinnarna på P1, P3 och P4 passerar två vippor innan CPU:n ser dem.

- SIO1: en låst buss (SDA låg från en annan enhet) återställs inte automatiskt.

## ADC
REGO600 använder en av 80C552:ans analoga ingångar, med två 4051 framför. Signalen kopplas till
ADC10662:ans VIN0 och S0 ligger alltid låg. `RD_CLK` ger 5 clk = 208 ns vid clk = 24 MHz. Kör man
snabbare måste `RD_CLK` och `TIMEOUT` ökas, se kommentarerna i filen.

## Köra REGO600-firmwaren
`sim/rego600.cpp` är hela CPU-kortet enligt schemat i repot rego600_reverseEngineer: 27SF512, 29F040
(med programmering och radering), 62256, DS1302, 2 x 4094, 4021, 2 x 4051, TC1232, frontpanelen på
I²C-adress 08h och serviceporten. En simulerad sekund tar runt tio sekunder att köra.

    python3 sim/js2bin.py builtin_code.js rego.bin
    python3 sim/js2bin.py builtin_data.js flash.bin
    make build/rego600/tb
    build/rego600/tb rego.bin flash.bin 18 7F@8 02:209@8.5 btn:2@10

Firmware 3.06 nollställer SRAM:et i 4,5 s vid start. Displayen kommer efter drygt 7 s.

## Kvar att göra
- Mål: Efinix Trion T20 (QFP100F3 eller QFP144). Syntes är inte provad
- 29F040 som SPI-flash, program och SRAM i block-RAM (193 av 204 block)
- Yttre vakthund: firmwaren strobar P4.1 med upp till 474 ms uppehåll (SRAM-nollställningen vid start)
- RTC: DS1302 direkt på 3,3 V. Firmwaren skriver A5h i laddregistret, så backupen måste tåla laddning
- Mät på kortet åt vilket håll R24-R32 går innan utgångarna kopplas in, se `PULL` i `rego_io.sv`
- UART läge 0 (skiftregister) och Timer 2 finns inte; REGO600 använder inget av dem
- Power-down behandlas som idle (går bara att nå med EW hög)
- `rst_in` är aktiv hög och ska synkroniseras utanför coren
