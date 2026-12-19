# ADSP core clock and benchmarks

The Hexagon core comes out of reset on the 19.2 MHz XO. Qualcomm's own
ADSP firmware starts the QDSP6SS PLL itself; nothing else does, so our
H2+Zephyr image runs at 19.2 MHz unless it starts the PLL too.

## Console commands (/dev/ttyHEX0)

- `clk`: measure the core clock (UPCYCLE against the 19.2 MHz timer over
  100 ms) and print the core RCG, branch and PLL registers plus a trace
  of the last PLL start.
- `clk KHZ [SRC [OUTPUTS [STEPS]]]`: switch to a Q6 corner (19200,
  403200, 595200, 729600, 864000, 921600, 998400). SRC is the core RCG
  source for the PLL (1 or 2), OUTPUTS the PLL USER_CTL output enables,
  STEPS the optional stock prerequisites (1 SS_03C, 2 AON, 4 SSC_SCC).
- `bench [RUNS]`: Mandelbrot frame and Edge Impulse inference times, the
  same code as the STM32 bench (`shared/bench`, `stm32/zhex_bench`,
  built by tools/build-stm32-bench.sh).

CONFIG_ZHEX_Q6_CLK_KHZ sets a clock at boot; it defaults to 19200.

## PLL bring-up status

q6clk.c follows the sequence of the stock image's pre-MMU boot hook
(CONFIG_CTL 0x4001055B, USER_U CAL_L 0x2A, TEST_U 1, VCO band 2, bypass,
reset, poll lock, outputs on, RCG switch). Findings:

- With that sequence the PLL locked and the core ran at 403.2 MHz once
  (UPCYCLE 403199 kHz). Over 11 attempts in one board boot the lock
  took 0.4 to 9.5 ms or never came, and after a lock the RCG switch often
  timed out. On a later build all 5 attempts locked in 7 to 8.3 ms and
  none switched. The stock driver expects lock within 200 us.
- The stock image first completes the LPASS AON boot handshake
  (0x0A763000 bit 0, wait for bit 5) and programs an SSC_SCC clock
  (0x0AC00000). Both stores fault from this guest. From Linux the AON
  register can be set (bit 5 then reads set), the SSC_SCC registers read
  0 and ignore writes. The missing SSC_SCC setup is the main suspect.
- Writes to the PLL registers from Linux (/dev/mem) are seen by the DSP.
- The Zephyr devmem shell crashed the DSP even on registers that the
  driver writes safely, so it is not in the image.

## Rails

Neither Linux nor this firmware votes LPI_CX or LPI_MX for this ADSP
(pm_genpd_summary shows both off at level 0 while it runs). The PMIC
reads LPI_CX (PM2250 LDO8) at 680 mV and LPI_MX (LDO9) at 928 mV. LPI_CX
needs 592 mV for 403.2 MHz, 664 mV for 595.2 MHz and 736 mV or more
above that, so 729.6 MHz and up need a vote first.
