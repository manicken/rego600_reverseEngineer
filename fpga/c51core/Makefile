# make          bygg och kor alla tester
# make lint     bara lint
# Behover: verilator 5, node, python3, sdcc, sdcc-ucsim och
#   git clone https://github.com/Aimini/js51
JS51 ?= js51
RTL   = rtl/c51_pkg.sv $(filter-out rtl/c51_pkg.sv,$(wildcard rtl/*.sv))
VFLAGS = -Wall -Wno-UNUSEDSIGNAL -Wno-UNUSEDPARAM -Wno-DECLFILENAME 
test: build/cpu/tb build/full/tb build/chipcpu/tb build/chip/tb build/sio1/tb
	python3 sim/run_tests.py $(JS51)
lint: ; verilator --lint-only $(VFLAGS) --top-module rego600 $(RTL)
# Bara CPU, RAM och portar: det js51 kan jamforas med
build/cpu/tb: $(RTL) sim/tb.cpp
	@mkdir -p $(@D)
	verilator --cc --exe --build -O3 --public-flat-rw $(VFLAGS) --top-module c51 -GHAS_INTC=0 -GHAS_TIMER=0 -GHAS_I2C=0 -GHAS_ADC=0 -GHAS_UART=0 -GHAS_PCON=0 -GHAS_PWM=0 -GHAS_552=0 --Mdir build/cpu -o tb $(RTL) ../../sim/tb.cpp > build_cpu.log 2>&1 || (tail -30 build_cpu.log; false)
build/full/tb: $(RTL) sim/tb.cpp
	@mkdir -p $(@D)
	verilator --cc --exe --build -O3 --public-flat-rw $(VFLAGS) --top-module c51 --Mdir build/full -o tb $(RTL) ../../sim/tb.cpp > build_full.log 2>&1 || (tail -30 build_full.log; false)
# Samma sak genom pinnarna: ALE, PSEN, P0, P2, RD, WR
build/chipcpu/tb: $(RTL) sim/tb_chip.cpp
	@mkdir -p $(@D)
	verilator --cc --exe --build -O3 --public-flat-rw $(VFLAGS) --top-module c51_chip -GHAS_INTC=0 -GHAS_TIMER=0 -GHAS_I2C=0 -GHAS_ADC=0 -GHAS_UART=0 -GHAS_PCON=0 -GHAS_PWM=0 -GHAS_552=0 --Mdir build/chipcpu -o tb $(RTL) ../../sim/tb_chip.cpp > build_chipcpu.log 2>&1 || (tail -30 build_chipcpu.log; false)
build/chip/tb: $(RTL) sim/tb_chip.cpp
	@mkdir -p $(@D)
	verilator --cc --exe --build -O3 --public-flat-rw $(VFLAGS) --top-module c51_chip --Mdir build/chip -o tb $(RTL) ../../sim/tb_chip.cpp > build_chip.log 2>&1 || (tail -30 build_chip.log; false)
# Tva SIO1 som pratar med varandra
build/sio1/tb: rtl/c51_pkg.sv rtl/phase_gen.sv rtl/sio1.sv sim/sio1_pair.sv sim/tb_sio1.cpp
	@mkdir -p $(@D)
	verilator --cc --exe --build -O3 $(VFLAGS) --top-module sio1_pair --Mdir build/sio1 -o tb rtl/c51_pkg.sv rtl/phase_gen.sv rtl/sio1.sv sim/sio1_pair.sv ../../sim/tb_sio1.cpp > build_sio1.log 2>&1 || (tail -30 build_sio1.log; false)
# Hela REGO600-kortet, se sim/rego600.cpp
build/rego600/tb: $(RTL) sim/rego600.cpp
	@mkdir -p $(@D)
	verilator --cc --exe --build -O3 --x-assign fast --x-initial fast -CFLAGS "-O3 -march=native" -MAKEFLAGS OPT_FAST=-O3 $(VFLAGS) --top-module rego600 --Mdir build/rego600 -o tb sim/rego600.vlt $(RTL) ../../sim/rego600.cpp > build_rego600.log 2>&1 || (grep -m5 -A5 rror build_rego600.log; false)
clean: ; rm -rf build build_*.log
.PHONY: test lint clean
