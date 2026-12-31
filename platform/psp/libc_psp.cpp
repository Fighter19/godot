/**************************************************************************/
/*  libc_psp.cpp                                                          */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

// Pieces the toolchain's C and C++ libraries lack or do too slowly on the PSP.

#include <pspthreadman.h>
#include <psputils.h>

#include <cstddef>
#include <cstdint>

// 64-bit atomics. The CPU has none, and libatomic would lock a mutex. Only the main thread
// runs engine code (threads=no), and the audio thread uses no 64-bit atomics, so these are
// plain operations.
extern "C" {
uint64_t __atomic_load_8(const volatile void *p_ptr, int) {
	return *(const volatile uint64_t *)p_ptr;
}

void __atomic_store_8(volatile void *p_ptr, uint64_t p_value, int) {
	*(volatile uint64_t *)p_ptr = p_value;
}

uint64_t __atomic_exchange_8(volatile void *p_ptr, uint64_t p_value, int) {
	volatile uint64_t *ptr = (volatile uint64_t *)p_ptr;
	const uint64_t old = *ptr;
	*ptr = p_value;
	return old;
}

bool __atomic_compare_exchange_8(volatile void *p_ptr, void *p_expected, uint64_t p_desired, bool, int, int) {
	volatile uint64_t *ptr = (volatile uint64_t *)p_ptr;
	uint64_t *expected = (uint64_t *)p_expected;
	if (*ptr == *expected) {
		*ptr = p_desired;
		return true;
	}
	*expected = *ptr;
	return false;
}

#define ATOMIC_OP(m_name, m_op)                                                            \
	uint64_t __atomic_fetch_##m_name##_8(volatile void *p_ptr, uint64_t p_value, int) {    \
		volatile uint64_t *ptr = (volatile uint64_t *)p_ptr;                               \
		const uint64_t old = *ptr;                                                         \
		*ptr = old m_op p_value;                                                           \
		return old;                                                                        \
	}                                                                                      \
	uint64_t __atomic_##m_name##_fetch_8(volatile void *p_ptr, uint64_t p_value, int) {    \
		volatile uint64_t *ptr = (volatile uint64_t *)p_ptr;                               \
		const uint64_t value = *ptr m_op p_value;                                          \
		*ptr = value;                                                                      \
		return value;                                                                      \
	}

ATOMIC_OP(add, +)
ATOMIC_OP(sub, -)
ATOMIC_OP(and, &)
ATOMIC_OP(or, |)
ATOMIC_OP(xor, ^)
}

// Only the default terminate handler uses the real one, which takes up 50 KiB.
extern "C" char *__cxa_demangle(const char *, char *, size_t *, int *r_status) {
	if (r_status) {
		*r_status = -2;
	}
	return nullptr;
}
