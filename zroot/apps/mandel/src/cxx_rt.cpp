/*
 * The C++ runtime pieces libc++ (used header only, no exceptions, no RTTI)
 * and the compiler expect from the library: allocation, the abort hook and
 * the static-local guards (one thread runs C++ code here).
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <algorithm>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <zephyr/sys/printk.h>

void *operator new(std::size_t n)
{
	void *p = std::malloc(n ? n : 1);

	if (!p) {
		printk("zhex ei: out of memory (%zu)\n", n);
		std::abort();
	}
	return p;
}

void *operator new[](std::size_t n)
{
	return operator new(n);
}

void *operator new(std::size_t n, const std::nothrow_t &) noexcept
{
	return std::malloc(n ? n : 1);
}

void *operator new[](std::size_t n, const std::nothrow_t &) noexcept
{
	return std::malloc(n ? n : 1);
}

void operator delete(void *p) noexcept
{
	std::free(p);
}

void operator delete[](void *p) noexcept
{
	std::free(p);
}

void operator delete(void *p, std::size_t) noexcept
{
	std::free(p);
}

void operator delete[](void *p, std::size_t) noexcept
{
	std::free(p);
}

_LIBCPP_BEGIN_NAMESPACE_STD
void __libcpp_verbose_abort(const char *fmt, ...) noexcept
{
	char buf[160];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	printk("zhex ei: libc++ abort: %s\n", buf);
	std::abort();
}

/* std::sort on arithmetic types calls this out of line (libc++ src/algorithm.cpp) */
template <class _Comp, class _It>
void __sort(_It __first, _It __last, _Comp)
{
	__less<> __c;

	if (__first == __last) {
		return;
	}
	auto __depth = 2 * std::__bit_log2(std::__to_unsigned_like(__last - __first));

	std::__introsort<_ClassicAlgPolicy, __less<> &, _It, __use_branchless_sort<__less<>, _It> >(
		__first, __last, __c, __depth);
}

template void __sort<__less<float> &, float *>(float *, float *, __less<float> &);
template void __sort<__less<int> &, int *>(int *, int *, __less<int> &);
_LIBCPP_END_NAMESPACE_STD

extern "C" {
int __cxa_guard_acquire(uint64_t *g)
{
	return !*(volatile uint8_t *)g;
}

void __cxa_guard_release(uint64_t *g)
{
	*(volatile uint8_t *)g = 1;
}

void __cxa_guard_abort(uint64_t *)
{
}

void __cxa_pure_virtual(void)
{
	printk("zhex ei: pure virtual call\n");
	std::abort();
}
}
