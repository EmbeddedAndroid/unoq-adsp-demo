# SPDX-License-Identifier: Apache-2.0
zephyr_library()
zephyr_include_directories(.)
zephyr_library_sources(ramlog.c)
zephyr_library_sources_ifdef(CONFIG_ZHEX_SMP2P_READY smp2p_ready.c)
zephyr_library_sources_ifdef(CONFIG_ZHEX_Q6CLK q6clk.c)
