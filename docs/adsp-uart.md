# A real UART for the ADSP: feasibility

Desk study from IPcat (chip agatti_1.0, SWI) and this tree; nothing here
was run on hardware.

## What the catalog shows

LPASS contains an SSC block (SSC_LPASS_CORE, 0xaa00000) with its own
QUP, SSC_QUPV3_QUPV3_ID_2 at 0xab00000, serial engines SSC_QUPV3_SE0 to
SE7 with UART registers, a GSI and a VMIDMT. The catalog does not say
whether this QUP is enabled and clocked on QCM2290, or whether any of
its pins reach a header on the UNO Q; neither was checked.

## Ways to get one

1. An SSC QUP serial engine. It sits inside LPASS and the upstream
   agatti.dtsi has no node for it, so it is the first option. That
   dtsi's ADSP PAS node, remoteproc@ab00000, has its reg at 0x0ab00000,
   where IPcat places SSC_QUPV3_GSI_TOP; which of the two is right for
   QCM2290 is open. Unknowns: whether it is fused in and powered on
   this part, its clocks (LPASS/SSC clock controllers), the SE
   firmware load (the main QUP needs Linux's geni-se for that on
   this boot stack), the pin mux, and which pins are wired out.
2. A main QUPV3_0 serial engine. Linux owns its clocks (GCC), pins,
   firmware load and SMMU/XPU setup. The demo reserves SE5 (SPI to the
   STM32) and SE2 (uart2, wired to the STM32). The DSP has no mapping
   for the QUP today (the H2 map covers the carve-out, the shared page,
   SMEM, a 4 MiB LPASS window from 0x0a400000 and the TCSR mutex block),
   and at least one ADSP stream (0x1c0) is translated by the SMMU, so it
   would also need a mapping and access grants.
3. Bit-bang TX on an LPASS LPI pin (LPASS_LPASS_TLMM_CSR, 0xa7c0000)
   from a Zephyr timer. Needs no SE firmware, and the existing 4 MiB
   LPASS mapping already covers the LPI TLMM, but it still needs its
   LPASS clocks and a pin routed to a header.

## Cost

Each option needs the UNO Q schematic checked for a usable pin first,
then an H2 guest mapping (1, 2), a minimal GENI UART TX driver in
Zephyr (1, 2) or a timer-driven bit-bang (3), the clock and pin set-up
listed above, and proof in LAVA with a second UART adapter on the pins.
None was built: the shared-memory console (/dev/ttyHEX0) already
carries the DSP log from boot.
