# ADSP core clock and benchmarks

The Hexagon core comes out of reset on the 19.2 MHz XO. Qualcomm's own
ADSP firmware starts the QDSP6SS PLL itself; nothing else does, so our
H2+Zephyr image starts it too (q6clk.c) and runs the core at 403.2 MHz
from about one second after the DSP boots.

## Console commands (/dev/ttyHEX0)

- `clk`: measure the core clock (UPCYCLE against the 19.2 MHz timer over
  100 ms) and print the core RCG, branch and PLL registers plus a trace
  of the last PLL start.
- `clk KHZ [SRC [OUTPUTS]]`: switch to a Q6 corner (19200, 403200,
  595200, 729600, 864000, 921600, 998400). SRC is the core RCG source for
  the PLL (1 or 2), OUTPUTS the PLL USER_CTL output enables.
- `bench [RUNS]`: Mandelbrot frame and Edge Impulse inference times, the
  same code as the STM32 bench (`shared/bench`, `stm32/zhex_bench`,
  built by tools/build-stm32-bench.sh).

CONFIG_ZHEX_Q6_CLK_KHZ sets the clock at boot; it defaults to 403200.
Set it to 19200 to stay on the XO. The boot thread leaves the clock
alone once `clk` has set it. CONFIG_ZHEX_Q6_CLK_MAX_KHZ (998400, the
top corner) caps both; faster requests return -ERANGE. The corners above
595.2 MHz need the LPI_CX vote described under Rails.

## PLL bring-up

q6clk.c follows the sequence of the stock image's pre-MMU boot hook
(CONFIG_CTL 0x4001055B, USER_U CAL_L 0x2A, TEST_U 1, VCO band 2, bypass,
reset, poll lock, outputs on, RCG switch). Two timings differ from the
stock driver:

- Lock takes 3.5 to 14 ms on this board; the stock driver waits 200 us.
  Every poll (lock, RCG UPDATE) now allows 100 ms.
- RCG UPDATE clears before the core mux has finished leaving the PLL.
  Turning the PLL off right after a switch to XO made every second
  switch back to the PLL hang (100 us later: three in eight). The
  driver waits 10 ms before it turns the PLL off.

With both, 62 of 62 switches to 403.2 MHz and back and 19 of 19 to 595.2
MHz and back completed over three builds, and the boot raise came up on
every one of eighteen DSP boots. With the rail vote, every corner up
to 998.4 MHz switches and boot-raises too (Rails). The boot default
stays at 403.2 MHz.

The stock image also completes the LPASS AON boot handshake (0x0A763000)
and programs SSC_SCC clocks (0x0AC00000) first. Neither is needed: the
same PLL sequence written from Linux locks with AON at its reset value.
From this guest the AON register bus-faults on a read (CPU exception
cause 0x1), so the driver does not touch either block.

The boot raise runs in a preemptible thread at the lowest application
priority. Started from SYS_INIT or the system work queue the PLL never
locked (five of five boots), while a shell `clk 403200` in the same DSP
run did; the cause is not known.

The Zephyr devmem shell crashed the DSP even on registers that the
driver writes safely, so it is not in the image.

## Rails

The Q6 core runs on LPI_CX (PM2250 LDO8); LPI_MX (LDO9) feeds the LPASS
memories. Both are RPM power domains listed on the ADSP node in
agatti.dtsi, but upstream never voted them for this ADSP: the node has
no power-domain-names and qcom,sm6115-adsp-pas uses adsp_resource_init,
which names no proxy domains. Unvoted, LDO8 sits at 680 mV and LDO9 at
928 mV, which covers 595.2 MHz (664 mV) and nothing above.

The layer carries four kernel patches
(meta-unoq-adsp-demo/recipes-kernel/linux/files/0002..0005): the
"lcx"/"lmx" power-domain-names on the agatti and sm6115 ADSP nodes, an
attach by index in qcom_pas_pds_attach for nodes without the names
that list exactly the proxy domains (so an older DTB still probes and
votes), and qcom,sm6115-adsp-pas switched
to sm6350_adsp_resource, which proxies both (its load_state is skipped
without an AOSS QMP). qcom_q6v5_pas then votes both at their top level from the DSP start
until the DSP reports handover, which this firmware never does, so the
vote holds while it runs. devicetree-zhex.bb fails the build if the
names are missing.

Measured with the vote (pm_genpd_summary: lpi_cx and lpi_mx on,
performance state 2147483647, consumer ab00000.remoteproc):

| | LDO8 (LPI_CX) | LDO9 (LPI_MX) |
|---|---|---|
| unvoted | 680 mV | 928 mV |
| voted | 944 mV | 904 mV |

LPI_CX needs (IPcat voltage plan, HSR 1041, open loop) 592 mV at
LowSVS (403.2 MHz), 664 mV at SVS (595.2), 736 mV at SVS_L1 (729.6),
800 mV at NOM (864.0) and 904 mV at Turbo (921.6 and 998.4), so 944 mV
leaves 40 mV at the top corner. The voted levels are what RPM programs
for the top level. LPI_MX drops 24 mV under the vote and ends 40 mV
below LPI_CX; whether the LPI rails need MX at or above CX is not
checked (IPcat's structured data has no LPI_MX plan; the HSR is a
spreadsheet). The 998.4 MHz soak below is the only evidence so far.

Corner steps with the vote (image UQADSP-261219-96 kernel, ADSP test
builds 97..101, one UNO Q):

| corner | switches XO to corner and back | boot raise | Mandelbrot | EI |
|---|---|---|---|---|
| 729.6 MHz | 8 of 8 | 729599 kHz | 1032 us | 1704 us |
| 864.0 MHz | 6 of 6 | 863992 kHz | 871 us | 1442 us |
| 921.6 MHz | 6 of 6 | 921597 kHz | 817 us | 1353 us |
| 998.4 MHz | 6 of 6 | 998398 kHz | 754 us | 1250 us |

The current kernel patches (attach by index, sm6350_adsp_resource; image
UQADSP-261219-116) were rechecked at 998.4 MHz only: same genpd votes and
LDO levels, 6 of 6 switches, 754 us and 1236 us.

Every bench run returned 54433 iterations and wave 0.996. At 998.4 MHz,
250 back to back `bench 100` batches (25000 frames and 25000
inferences) ran without a fault, the hottest thermal zone went from
44.6 to 46.2 C and both rails stayed put, while the LED demo drew 13668
frames with no CRC error. dut/extra/zhex-corner.sh runs the same checks
on the board.
