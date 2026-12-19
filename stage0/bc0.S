/*
 * Stage 0 breadcrumb for a Hexagon DSP: the first code at the PAS
 * entry (carveout base), monitor mode, MMU and caches off as left by
 * reset. Writes "XBC0", its PC, REV, CFGBASE, SYSCFG, the fingerprint
 * and the first 32 cfg_table words to BC, then counts forever at BC+24.
 */
#ifndef BC
#define BC 0x9b720000
#endif
	.section .start, "ax"
	.globl _start
_start:
	r16 = ##BC
	r1 = ##0x30434258
	memw(r16+#0) = r1
here:	r2 = pc
	memw(r16+#4) = r2
	r3 = rev
	memw(r16+#8) = r3
	r4 = cfgbase
	memw(r16+#12) = r4
	r5 = syscfg
	memw(r16+#16) = r5
	r11 = add(r2, ##fp - here)
	r9 = add(r16, #32)
	loop0(1f, #8)
1:	r10 = memw(r11++#4)
	{ memw(r9++#4) = r10 }:endloop0
	r7 = asl(r4, #5)
	r8 = #0
	r9 = add(r16, #64)
	loop0(2f, #32)
2:	r10 = memw_phys(r8, r7)
	{ memw(r9++#4) = r10
	  r8 = add(r8, #4) }:endloop0
	r12 = #0
3:	r12 = add(r12, #1)
	memw(r16+#24) = r12
	jump 3b
	.p2align 2
fp:	.ascii FPSTR
	.fill 32, 1, 0
