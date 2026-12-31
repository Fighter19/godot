/**************************************************************************/
/*  softfp_test.cpp                                                       */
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

// Compares softfp_psp.cpp to the FPU of a PC:
//
//   g++ -O2 -std=c++17 -o softfp_test platform/psp/tests/softfp_test.cpp && ./softfp_test

#define SOFTFP_TEST
#include "../softfp_psp.cpp"

#include <cstdio>

static uint64_t seed = 88172645463325252ull;
static uint64_t next_random() {
	seed ^= seed << 13;
	seed ^= seed >> 7;
	seed ^= seed << 17;
	return seed;
}

static int failures = 0;
static void check(const char *p_name, uint64_t p_a, uint64_t p_b, uint64_t p_got, uint64_t p_expected, uint64_t p_inf) {
	const uint64_t abs = p_inf | (p_inf - 1);
	const bool both_nan = (p_got & abs) > p_inf && (p_expected & abs) > p_inf;
	if (p_got != p_expected && !(p_inf && both_nan) && failures++ < 20) {
		printf("%s(%016llx, %016llx) = %016llx, expected %016llx\n", p_name, (unsigned long long)p_a, (unsigned long long)p_b, (unsigned long long)p_got, (unsigned long long)p_expected);
	}
}

static uint64_t operand(uint64_t p_other) {
	static const uint64_t edges[] = {
		0, 1, 2, FRACTION, IMPLICIT, IMPLICIT + 1, INF - 1, INF, INF + 1, QNAN, 0x3FF0000000000000ull, 0x3FF0000000000001ull,
		0x3FEFFFFFFFFFFFFFull, 0x4000000000000000ull, 0x36A0000000000000ull, 0x3690000000000000ull, 0x3690000000000001ull,
		0x380FFFFFFFFFFFFFull, 0x47EFFFFFF0000000ull, 0x47EFFFFFEFFFFFFFull, 0x41DFFFFFFFC00000ull, 0x41E0000000000000ull,
		0x41EFFFFFFFE00000ull, 0x41F0000000000000ull, 0x43E0000000000000ull, 0x43DFFFFFFFFFFFFFull, 0x43F0000000000000ull
	};
	const uint64_t r = next_random();
	const uint64_t kind = next_random() >> 60;
	switch (kind) {
		case 0:
			return edges[r % (sizeof(edges) / 8)] | (r & SIGN);
		case 1: // Close to the other operand: cancellation, ties.
			return p_other ^ (r & 7) ^ (r & SIGN);
		case 2: // Subnormal, or nearly.
			return (r & (SIGN | FRACTION)) | ((r >> 52 & 1) << 52);
		case 3: // Few bits: ties in products and sums.
			return r & 0xFFFFE00000000000ull;
		case 4: // Exponents near the other operand.
			return (p_other & INF) + ((r & 0x3F) << 52) + (r >> 12);
		case 5:
		case 6: // Around the range of floats and integers.
			return (r & SIGN) | (((uint64_t)860 + (r >> 52) % 320) << 52) | (r & FRACTION);
		case 7:
			return bits((double)value32((uint32_t)r)) | (kind & 0);
		default:
			return r;
	}
}

int main() {
	for (int i = 0; i < 60000000; i++) {
		const uint64_t a = operand(seed);
		const uint64_t b = operand(a);
		const double da = value(a);
		const double db = value(b);
#define BINARY(m_name, m_op) check(#m_name, a, b, bits(test_##m_name(da, db)), bits(da m_op db), INF);
		BINARY(__adddf3, +)
		BINARY(__subdf3, -)
		BINARY(__muldf3, *)
		BINARY(__divdf3, /)
		check("lt", a, b, test___ltdf2(da, db) < 0, da < db, 0);
		check("le", a, b, test___ledf2(da, db) <= 0, da <= db, 0);
		check("gt", a, b, test___gtdf2(da, db) > 0, da > db, 0);
		check("ge", a, b, test___gedf2(da, db) >= 0, da >= db, 0);
		check("eq", a, b, test___eqdf2(da, db) == 0, da == db, 0);
		check("ne", a, b, test___nedf2(da, db) != 0, da != db, 0);
		check("unord", a, b, test___unorddf2(da, db), da != da || db != db, 0);
		check("truncdfsf2", a, 0, bits32(test___truncdfsf2(da)), bits32((float)da), 0x7F800000);
		const float f = value32((uint32_t)b);
		check("extendsfdf2", (uint32_t)b, 0, bits(test___extendsfdf2(f)), bits((double)f), INF);
		check("floatdidf", a, 0, bits(test___floatdidf((long long)a)), bits((double)(int64_t)a), INF);
		check("floatundidf", a, 0, bits(test___floatundidf(a)), bits((double)a), INF);
		check("floatdidf", a >> 20, 0, bits(test___floatdidf((long long)(a >> 20))), bits((double)(int64_t)(a >> 20)), INF);
		check("floatsidf", a, 0, bits(test___floatsidf((int)a)), bits((double)(int)a), INF);
		check("floatunsidf", a, 0, bits(test___floatunsidf((unsigned)a)), bits((double)(unsigned)a), INF);
		if (da > -2147483649.0 && da < 2147483648.0) {
			check("fixdfsi", a, 0, (uint32_t)test___fixdfsi(da), (uint32_t)(int)da, 0);
		}
		if (da > -1.0 && da < 4294967296.0) {
			check("fixunsdfsi", a, 0, test___fixunsdfsi(da), (unsigned)da, 0);
		}
		if (da >= -9223372036854775808.0 && da < 9223372036854775808.0) {
			check("fixdfdi", a, 0, test___fixdfdi(da), (uint64_t)(int64_t)da, 0);
		}
		if (da > -1.0 && da < 18446744073709551616.0) {
			check("fixunsdfdi", a, 0, test___fixunsdfdi(da), (uint64_t)da, 0);
		}
	}
	printf("%d failures\n", failures);
	return failures != 0;
}
