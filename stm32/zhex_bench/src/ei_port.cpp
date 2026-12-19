/*
 * The SDK's output hooks, on printk.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdarg.h>
#include <stdio.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

/* The SDK's Zephyr port reads a UART in ei_getchar; unused here. */
const struct device *uart;

void ei_printf(const char *format, ...)
{
	static char buf[256];
	va_list ap;

	va_start(ap, format);
	vsnprintf(buf, sizeof(buf), format, ap);
	va_end(ap);
	printk("%s", buf);
}

void ei_printf_float(float f)
{
	ei_printf("%f", (double)f);
}
