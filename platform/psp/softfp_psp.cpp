/**************************************************************************/
/*  softfp_psp.cpp                                                        */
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

// Double precision arithmetic in integer code, in place of libgcc's.
//
// The FPU only has single precision, so each operation on a double, which is what GDScript's
// float is, becomes a call to one of these functions. libgcc's version for this CPU unpacks
// numbers to structures and divides bit by bit. These give the same results (IEEE 754, round
// to nearest even, subnormals included) in a fraction of the time: the linker finds them
// before it looks into libgcc.
//
// They can be tested against a PC's FPU: see tests/softfp_test.cpp.

#include <cstdint>
#include <cstring>

#ifdef SOFTFP_TEST
#define SOFTFP(m_name) test_##m_name
#else
#define SOFTFP(m_name) m_name
#endif

#define LIKELY(m_x) __builtin_expect(!!(m_x), 1)
#define UNLIKELY(m_x) __builtin_expect(!!(m_x), 0)
#define INLINE static inline __attribute__((always_inline))

static constexpr uint64_t SIGN = 0x8000000000000000ull;
static constexpr uint64_t ABS = 0x7FFFFFFFFFFFFFFFull;
static constexpr uint64_t INF = 0x7FF0000000000000ull;
static constexpr uint64_t IMPLICIT = 0x0010000000000000ull;
static constexpr uint64_t FRACTION = 0x000FFFFFFFFFFFFFull;
static constexpr uint64_t QNAN = 0x7FF7FFFFFFFFFFFFull; // This CPU's quiet bit is inverted.

INLINE uint64_t bits(double p_value) {
	uint64_t u;
	memcpy(&u, &p_value, 8);
	return u;
}

INLINE double value(uint64_t p_bits) {
	double d;
	memcpy(&d, &p_bits, 8);
	return d;
}

INLINE uint32_t bits32(float p_value) {
	uint32_t u;
	memcpy(&u, &p_value, 4);
	return u;
}

INLINE float value32(uint32_t p_bits) {
	float f;
	memcpy(&f, &p_bits, 4);
	return f;
}

INLINE uint32_t high(uint64_t p_value) {
	return (uint32_t)(p_value >> 32);
}

INLINE int clz64(uint64_t p_value) { // Not for 0.
	const uint32_t h = high(p_value);
	return h ? __builtin_clz(h) : 32 + __builtin_clz((uint32_t)p_value);
}

// Zero, infinity or NaN.
INLINE bool is_special(uint64_t p_bits) {
	return (p_bits << 1) == 0 || (high(p_bits) & 0x7FF00000) == 0x7FF00000;
}

INLINE bool is_nan(uint64_t p_bits) {
	return (p_bits & ABS) > INF;
}

// Splits a finite number that is not 0. The exponent of subnormals goes below 1.
INLINE uint64_t unpack(uint64_t p_bits, int &r_exponent) {
	r_exponent = (high(p_bits) >> 20) & 0x7FF;
	uint64_t fraction = p_bits & FRACTION;
	if (LIKELY(r_exponent)) {
		return fraction | IMPLICIT;
	}
	const int shift = clz64(fraction) - 11;
	r_exponent = 1 - shift;
	return fraction << shift;
}

INLINE uint64_t shift_right_sticky(uint64_t p_value, int p_shift) {
	if (p_shift == 0) {
		return p_value;
	}
	if (p_shift > 63) {
		return p_value != 0;
	}
	return (p_value >> p_shift) | ((p_value << (64 - p_shift)) != 0);
}

// p_fraction has the implicit bit at 55 and three bits to round with, the last one sticky.
INLINE uint64_t round_pack(uint64_t p_sign, int p_exponent, uint64_t p_fraction) {
	if (UNLIKELY(p_exponent >= 0x7FF)) {
		return p_sign | INF;
	}
	if (UNLIKELY(p_exponent <= 0)) {
		p_fraction = shift_right_sticky(p_fraction, 1 - p_exponent);
		p_exponent = 0;
	} else {
		p_exponent--; // The implicit bit adds one.
	}
	const uint32_t round = (uint32_t)p_fraction & 7;
	uint64_t result = (p_fraction >> 3) + ((uint64_t)((uint32_t)p_exponent << 20) << 32);
	result += (round > 4) || (round == 4 && (result & 1));
	return p_sign | result;
}

static __attribute__((noinline)) uint64_t add_special(uint64_t p_a, uint64_t p_b) {
	if (is_nan(p_a)) {
		return p_a;
	}
	if (is_nan(p_b)) {
		return p_b;
	}
	if ((p_a & ABS) == INF) {
		return (p_b & ABS) == INF && p_a != p_b ? QNAN : p_a;
	}
	if ((p_b & ABS) == INF) {
		return p_b;
	}
	if ((p_a & ABS) == 0) {
		return (p_b & ABS) == 0 ? (p_a & p_b) : p_b; // -0 only from two negative zeros.
	}
	return p_a;
}

INLINE uint64_t add(uint64_t p_a, uint64_t p_b) {
	if (UNLIKELY(is_special(p_a) || is_special(p_b))) {
		return add_special(p_a, p_b);
	}
	if ((p_b & ABS) > (p_a & ABS)) {
		const uint64_t t = p_a;
		p_a = p_b;
		p_b = t;
	}
	int exponent, exponent_b;
	uint64_t a = unpack(p_a, exponent) << 3;
	uint64_t b = shift_right_sticky(unpack(p_b, exponent_b) << 3, 0);
	b = shift_right_sticky(b, exponent - exponent_b);
	const uint64_t sign = p_a & SIGN;
	if ((high(p_a) ^ high(p_b)) >> 31) {
		a -= b;
		if (a == 0) {
			return 0;
		}
		const int shift = clz64(a) - 8;
		a <<= shift;
		exponent -= shift;
	} else {
		a += b;
		if (a >> 56) {
			a = (a >> 1) | (a & 1);
			exponent++;
		}
	}
	return round_pack(sign, exponent, a);
}

static __attribute__((noinline)) uint64_t mul_special(uint64_t p_a, uint64_t p_b, uint64_t p_sign) {
	if (is_nan(p_a)) {
		return p_a;
	}
	if (is_nan(p_b)) {
		return p_b;
	}
	const bool has_inf = (p_a & ABS) == INF || (p_b & ABS) == INF;
	const bool has_zero = (p_a & ABS) == 0 || (p_b & ABS) == 0;
	return has_inf ? (has_zero ? QNAN : (p_sign | INF)) : p_sign;
}

static __attribute__((noinline)) uint64_t div_special(uint64_t p_a, uint64_t p_b, uint64_t p_sign) {
	if (is_nan(p_a)) {
		return p_a;
	}
	if (is_nan(p_b)) {
		return p_b;
	}
	const bool inf_a = (p_a & ABS) == INF;
	const bool inf_b = (p_b & ABS) == INF;
	const bool zero_a = (p_a & ABS) == 0;
	const bool zero_b = (p_b & ABS) == 0;
	if ((inf_a && inf_b) || (zero_a && zero_b)) {
		return QNAN;
	}
	return p_sign | (inf_a || zero_b ? INF : 0);
}

extern "C" {

double SOFTFP(__adddf3)(double p_a, double p_b) {
	return value(add(bits(p_a), bits(p_b)));
}

double SOFTFP(__subdf3)(double p_a, double p_b) {
	const uint64_t b = bits(p_b);
	return value(add(bits(p_a), is_nan(b) ? b : b ^ SIGN));
}

double SOFTFP(__muldf3)(double p_a, double p_b) {
	const uint64_t ua = bits(p_a);
	const uint64_t ub = bits(p_b);
	const uint64_t sign = (ua ^ ub) & SIGN;
	if (UNLIKELY(is_special(ua) || is_special(ub))) {
		return value(mul_special(ua, ub, sign));
	}
	int exponent_a, exponent_b;
	// 53 + 61 bits: the upper word of the product holds 49 or 50 bits... moved so that it
	// ends with the implicit bit at 55, or one below.
	const uint64_t a = unpack(ua, exponent_a) << 3;
	const uint64_t b = unpack(ub, exponent_b) << 11;
	int exponent = exponent_a + exponent_b - 1022;

	const uint32_t a0 = (uint32_t)a, a1 = high(a);
	const uint32_t b0 = (uint32_t)b, b1 = high(b);
	const uint64_t p00 = (uint64_t)a0 * b0;
	const uint64_t p01 = (uint64_t)a0 * b1;
	const uint64_t p10 = (uint64_t)a1 * b0;
	const uint64_t p11 = (uint64_t)a1 * b1;
	const uint64_t middle = (uint64_t)high(p00) + (uint32_t)p01 + (uint32_t)p10;
	uint64_t product = p11 + high(p01) + high(p10) + high(middle);
	const uint32_t rest = (uint32_t)middle | (uint32_t)p00;
	if (!(product >> 55)) {
		product = (product << 1) | ((uint32_t)middle >> 31);
		product |= (((uint32_t)middle << 1) | (uint32_t)p00) != 0;
		exponent--;
	} else {
		product |= rest != 0;
	}
	return value(round_pack(sign, exponent, product));
}

double SOFTFP(__divdf3)(double p_a, double p_b) {
	const uint64_t ua = bits(p_a);
	const uint64_t ub = bits(p_b);
	const uint64_t sign = (ua ^ ub) & SIGN;
	if (UNLIKELY(is_special(ua) || is_special(ub))) {
		return value(div_special(ua, ub, sign));
	}
	int exponent_a, exponent_b;
	uint64_t r = unpack(ua, exponent_a);
	const uint64_t b = unpack(ub, exponent_b);
	int exponent = exponent_a - exponent_b + 1023;
	if (r < b) {
		r <<= 1;
		exponent--;
	}
	r -= b; // The first bit of the quotient, which is in [1, 2).

	// x = 2^63 / d, never too large. The FPU delivers the first 20 bits, and a Newton step in
	// integers the other ones.
	const uint32_t d = (uint32_t)(b >> 21); // 32 bits, the highest one set.
	const float estimate = (9223372036854775808.0f / 2.0f * (1.0f - 1.0f / 1048576.0f)) / (float)(int32_t)(d >> 1);
	uint32_t x = (uint32_t)(int32_t)(estimate * 0.5f) << 1;
	const uint64_t error = 0x8000000000000000ull - (uint64_t)x * d - x;
	x += (uint32_t)(((uint64_t)x * (uint32_t)(error >> 20)) >> 43);

	// Two digits of 27 bits. The remainder is exact: whatever overflows cancels out.
	uint32_t digits[2];
	for (uint32_t &digit : digits) {
		digit = (uint32_t)(((uint64_t)(uint32_t)(r >> 21) * x) >> 36);
		const uint64_t product = (uint64_t)digit * (uint32_t)b + ((uint64_t)(digit * high(b)) << 32);
		r = (r << 27) - product;
		while (r >= b) {
			r -= b;
			digit++;
		}
	}
	const uint64_t quotient = (1ull << 54) + ((uint64_t)digits[0] << 27) + digits[1];
	return value(round_pack(sign, exponent, (quotient << 1) | (r != 0)));
}

/* Comparisons */

// Less than 0, 0, or more than 0. p_unordered is the result if one is NaN.
INLINE int compare(uint64_t p_a, uint64_t p_b, int p_unordered) {
	if (UNLIKELY(is_nan(p_a) || is_nan(p_b))) {
		return p_unordered;
	}
	if (p_a == p_b) {
		return 0;
	}
	if (((p_a | p_b) & ABS) == 0) {
		return 0;
	}
	if ((int64_t)(p_a & p_b) >= 0) { // At least one is positive.
		return (int64_t)p_a < (int64_t)p_b ? -1 : 1;
	}
	return (int64_t)p_a > (int64_t)p_b ? -1 : 1;
}

int SOFTFP(__eqdf2)(double p_a, double p_b) {
	return compare(bits(p_a), bits(p_b), 1);
}
int SOFTFP(__nedf2)(double p_a, double p_b) {
	return compare(bits(p_a), bits(p_b), 1);
}
int SOFTFP(__ltdf2)(double p_a, double p_b) {
	return compare(bits(p_a), bits(p_b), 1);
}
int SOFTFP(__ledf2)(double p_a, double p_b) {
	return compare(bits(p_a), bits(p_b), 1);
}
int SOFTFP(__gtdf2)(double p_a, double p_b) {
	return compare(bits(p_a), bits(p_b), -1);
}
int SOFTFP(__gedf2)(double p_a, double p_b) {
	return compare(bits(p_a), bits(p_b), -1);
}
int SOFTFP(__unorddf2)(double p_a, double p_b) {
	return is_nan(bits(p_a)) || is_nan(bits(p_b));
}

/* Conversions */

double SOFTFP(__extendsfdf2)(float p_value) {
	const uint32_t u = bits32(p_value);
	const uint64_t sign = (uint64_t)(u & 0x80000000) << 32;
	const uint32_t a = u & 0x7FFFFFFF;
	if (LIKELY(a - 0x00800000 < 0x7F000000)) {
		return value(sign | (((uint64_t)a << 29) + (896ull << 52)));
	}
	if (a >= 0x7F800000) {
		return value(sign | INF | ((uint64_t)(a & 0x007FFFFF) << 29) | (a & 0x007FFFFF ? 0x1FFFFFFF : 0));
	}
	if (a == 0) {
		return value(sign);
	}
	const int shift = __builtin_clz(a) - 8;
	return value(sign | (((uint64_t)(a << shift) << 29) + ((uint64_t)(896 - shift) << 52)));
}

float SOFTFP(__truncdfsf2)(double p_value) {
	const uint64_t u = bits(p_value);
	const uint32_t sign = high(u) & 0x80000000;
	const uint64_t a = u & ABS;
	int exponent = (int)(high(a) >> 20) - 896;
	if (UNLIKELY(exponent >= 255)) {
		if (a > INF) {
			return value32(sign | 0x7FBFFFFF);
		}
		return value32(sign | 0x7F800000);
	}
	// 24 bits, three more to round with, the last one sticky.
	uint32_t fraction = (uint32_t)(a >> 26) & 0x03FFFFFF;
	fraction |= ((uint32_t)a & 0x03FFFFFF) != 0;
	if (LIKELY(exponent > 0)) {
		exponent--;
		fraction |= 0x04000000;
	} else {
		if (exponent < -25) {
			return value32(sign);
		}
		fraction |= 0x04000000;
		const int shift = 1 - exponent;
		fraction = (fraction >> shift) | ((fraction << (32 - shift)) != 0);
		exponent = 0;
	}
	const uint32_t round = fraction & 7;
	uint32_t result = (fraction >> 3) + ((uint32_t)exponent << 23);
	result += (round > 4) || (round == 4 && (result & 1));
	return value32(sign | result);
}

double SOFTFP(__floatunsidf)(unsigned int p_value) {
	if (p_value == 0) {
		return value(0);
	}
	const int shift = __builtin_clz(p_value);
	return value(((uint64_t)(p_value << shift) << 21) + ((uint64_t)(1023 + 30 - shift) << 52));
}

double SOFTFP(__floatsidf)(int p_value) {
	const uint32_t a = p_value < 0 ? 0u - (uint32_t)p_value : (uint32_t)p_value;
	const uint64_t result = bits(SOFTFP(__floatunsidf)(a));
	return value(p_value < 0 ? result | SIGN : result);
}

double SOFTFP(__floatundidf)(unsigned long long p_value) {
	if (LIKELY(high(p_value) == 0)) {
		return SOFTFP(__floatunsidf)((uint32_t)p_value);
	}
	const int shift = clz64(p_value) - 8;
	const uint64_t fraction = shift >= 0 ? (uint64_t)p_value << shift : shift_right_sticky(p_value, -shift);
	return value(round_pack(0, 1023 + 55 - shift, fraction));
}

double SOFTFP(__floatdidf)(long long p_value) {
	const uint64_t a = p_value < 0 ? 0ull - (uint64_t)p_value : (uint64_t)p_value;
	const uint64_t result = bits(SOFTFP(__floatundidf)(a));
	return value(p_value < 0 ? result | SIGN : result);
}

// Out of range values saturate, NaN gives 0.
unsigned long long SOFTFP(__fixunsdfdi)(double p_value) {
	const uint64_t u = bits(p_value);
	const int exponent = (int)((high(u) >> 20) & 0x7FF) - 1023;
	if (exponent < 0 || (u & SIGN) || is_nan(u)) {
		return 0;
	}
	if (exponent > 63) {
		return ~0ull;
	}
	const uint64_t fraction = (u & FRACTION) | IMPLICIT;
	return exponent >= 52 ? fraction << (exponent - 52) : fraction >> (52 - exponent);
}

long long SOFTFP(__fixdfdi)(double p_value) {
	const uint64_t u = bits(p_value);
	const int exponent = (int)((high(u) >> 20) & 0x7FF) - 1023;
	if (exponent < 0 || is_nan(u)) {
		return 0;
	}
	const bool negative = high(u) >> 31;
	if (exponent > 62) {
		return negative ? (long long)SIGN : (long long)ABS;
	}
	const uint64_t fraction = (u & FRACTION) | IMPLICIT;
	const uint64_t a = exponent >= 52 ? fraction << (exponent - 52) : fraction >> (52 - exponent);
	return (long long)(negative ? 0 - a : a);
}

int SOFTFP(__fixdfsi)(double p_value) {
	const uint64_t u = bits(p_value);
	const int exponent = (int)((high(u) >> 20) & 0x7FF) - 1023;
	if (exponent < 0 || is_nan(u)) {
		return 0;
	}
	const bool negative = high(u) >> 31;
	if (exponent > 30) {
		return negative ? (int)0x80000000 : 0x7FFFFFFF;
	}
	const uint32_t a = (((uint32_t)(u >> 21) & 0x7FFFFFFF) | 0x80000000) >> (31 - exponent);
	return (int)(negative ? 0 - a : a);
}

unsigned int SOFTFP(__fixunsdfsi)(double p_value) {
	const uint64_t u = bits(p_value);
	const int exponent = (int)((high(u) >> 20) & 0x7FF) - 1023;
	if (exponent < 0 || (u & SIGN) || is_nan(u)) {
		return 0;
	}
	if (exponent > 31) {
		return ~0u;
	}
	return (((uint32_t)(u >> 21) & 0x7FFFFFFF) | 0x80000000) >> (31 - exponent);
}

#ifndef SOFTFP_TEST
// newlib calculates square roots bit by bit, the FPU has an instruction.
float sqrtf(float p_value) {
	float result;
	__asm__("sqrt.s %0, %1" : "=f"(result) : "f"(p_value));
	return result;
}
float __ieee754_sqrtf(float p_value) {
	return sqrtf(p_value);
}
#endif
}
