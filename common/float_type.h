/*
 * Copyright (c) 2026 Alibaba Group.
 * SPDX-License-Identifier: Apache-2.0
 */

/* float_type.h - the floating-point / narrow-integer FORMAT and BIT MODEL of the
 * framework: the sub-byte integer types, the narrow float formats, their
 * fp_traits descriptors, the c_check_f bit-level wrapper, the change_f
 * format-conversion model, and the bit-packed storage (un)packer they share.
 *
 * This is the part of the old float layer that carries NO vector context: it
 * speaks only framework.h and the standard library.  That is why the integer
 * vector layer (vector_common.h) - and any other layer that needs the bit model
 * but not the f-register datapath - includes THIS header instead of
 * float_common.h, and why float_common.h now sits above vector_common.h as the
 * vector floating-point layer proper (the f-register datapath).
 *
 * Golden models are still not part of any framework header: a case computes its
 * own expected result and hands it to check_single_error()/check_multi_error().
 */

#ifndef __float_type__
#define __float_type__

#include "framework.h"

#define NV_FLAG (1U << 4)
#define DZ_FLAG (1U << 3)
#define OF_FLAG (1U << 2)
#define UF_FLAG (1U << 1)
#define NX_FLAG (1U << 0)

struct int4 {
	int8_t data : 4;
	uint8_t padding : 4;
	int4()
		: data(0)
		, padding(0)
	{
	}
	int4(int64_t other)
		: data(other)
		, padding(0)
	{
	}
	int4 operator+(const int4 &other) const
	{
		int4 res;
		res.data = this->data + other.data;
		return res;
	}
	int4 operator-(const int4 &other) const
	{
		int4 res;
		res.data = this->data - other.data;
		return res;
	}
	int4 operator*(const int4 &other) const
	{
		int4 res;
		res.data = this->data * other.data;
		return res;
	}
	bool operator>(const int4 &other) const
	{
		return this->data > other.data;
	}

	bool operator<(const int4 &other) const
	{
		return this->data < other.data;
	}

	operator int8_t() const
	{
		return data;
	}

	operator int16_t() const
	{
		return static_cast<int16_t>(data);
	}

	operator int32_t() const
	{
		return static_cast<int32_t>(data);
	}

	operator int64_t() const
	{
		return static_cast<int64_t>(data);
	}

	operator uint64_t() const
	{
		return static_cast<uint64_t>(data);
	}

#if __riscv_xlen != 32
	operator __int128_t() const
	{
		return static_cast<__int128_t>(data);
	}
#endif

	bool operator!=(const int4 &other) const
	{
		return this->data != other.data;
	}

	friend std::ostream &operator<<(std::ostream &output, const int4 cur)
	{
		output << static_cast<int64_t>(cur);
		return output;
	}

	friend std::istream &operator>>(std::istream &input, int4 &cur)
	{
		int64_t tmp;
		input >> tmp;
		cur.data = tmp;
		return input;
	}

	friend int8_t operator>>(const int4 &cur, int shift)
	{
		return static_cast<int8_t>(cur) >> shift;
	}

	friend int8_t operator>>(const int4 &cur, uint64_t shift)
	{
		return static_cast<int8_t>(cur) >> shift;
	}
};

struct uint4 {
	uint8_t data : 4;
	uint8_t padding : 4;
	uint4()
		: data(0)
		, padding(0)
	{
	}
	uint4(int other)
	{
		this->data = other;
	}
	uint4(int64_t other)
	{
		this->data = other;
	}
	uint4 operator+(const uint4 &other) const
	{
		uint4 res;
		res.data = this->data + other.data;
		return res;
	}
	uint4 operator-(const uint4 &other) const
	{
		uint4 res;
		res.data = this->data - other.data;
		return res;
	}
	uint4 operator*(const uint4 &other) const
	{
		uint4 res;
		res.data = this->data * other.data;
		return res;
	}
	bool operator>(const uint4 &other) const
	{
		return this->data > other.data;
	}
	bool operator<(const uint4 &other) const
	{
		return this->data < other.data;
	}

	operator uint8_t() const
	{
		return data;
	}

	operator uint16_t() const
	{
		return static_cast<uint16_t>(data);
	}

	operator uint64_t() const
	{
		return static_cast<uint64_t>(data);
	}

	operator uint32_t() const
	{
		return static_cast<uint32_t>(data);
	}

	operator int32_t() const
	{
		return static_cast<int32_t>(data);
	}

	operator int64_t() const
	{
		return static_cast<int64_t>(data);
	}

#if __riscv_xlen != 32
	operator __int128_t() const
	{
		return static_cast<__int128_t>(data);
	}
#endif

	bool operator!=(const uint4 &other) const
	{
		return this->data != other.data;
	}

	friend std::ostream &operator<<(std::ostream &output, const uint4 cur)
	{
		output << static_cast<uint64_t>(cur);
		return output;
	}

	friend std::istream &operator>>(std::istream &input, uint4 &cur)
	{
		uint64_t tmp;
		input >> tmp;
		cur.data = tmp;
		return input;
	}

	friend uint8_t operator>>(const uint4 &cur, int shift)
	{
		return static_cast<uint8_t>(cur) >> shift;
	}

	friend uint8_t operator>>(const uint4 &cur, uint64_t shift)
	{
		return static_cast<uint8_t>(cur) >> shift;
	}
};

template <typename T> struct is_my_integral : std::false_type {
};

template <> struct is_my_integral<int4> : std::true_type {
};

template <> struct is_my_integral<uint4> : std::true_type {
};

template <typename T>
inline constexpr bool is_my_integral_v = is_my_integral<T>::value;

struct e2m1 {
	uint8_t data;
	e2m1()
	{
	}
	e2m1(uint8_t val)
	{
		data = val;
	}
};

struct e2m3 {
	uint8_t data;
	e2m3()
	{
	}
	e2m3(uint8_t val)
	{
		data = val;
	}
};

struct e3m2 {
	uint8_t data;
	e3m2()
	{
	}
	e3m2(uint8_t val)
	{
		data = val;
	}
};

struct e5m2 {
	uint8_t data;
	e5m2()
	{
	}
	e5m2(uint8_t val)
	{
		data = val;
	}
};

struct e4m3 {
	uint8_t data;
	e4m3()
	{
	}
	e4m3(uint8_t val)
	{
		data = val;
	}
};

struct e8m0 {
	uint8_t data;
	e8m0()
	{
	}
	e8m0(uint8_t val)
	{
		data = val;
	}
};

struct bf20 {
	uint32_t data;
	bf20()
	{
	}
	bf20(uint32_t val)
	{
		data = val;
	}
};

/* RISC-V GCC does not support the ARM-specific __fp16 type.
 * Use the standard _Float16 type instead, which is supported by
 * RISC-V GCC (with or without the Zvfh extension). */
using fp16 = _Float16;
using bf16 = __bf16;

template <typename T> struct fp_traits {
	static constexpr bool is_valid = false;
};

#define FP_TRAIT_CONSTANTS(Sign, Exp, Man, Bias, HasInf, HasNan, HasZero,  \
			   HasDenorm, Storage, MaxNorm)                    \
	static constexpr bool is_valid = true;                             \
	static constexpr int sign_bits = Sign;                             \
	static constexpr int exp_bits = Exp;                               \
	static constexpr int man_bits = Man;                               \
	static constexpr int bias = Bias;                                  \
	static constexpr bool has_inf = HasInf;                            \
	static constexpr bool has_nan = HasNan;                            \
	static constexpr bool has_zero = HasZero;                          \
	static constexpr bool has_denorm = HasDenorm;                      \
	using storage_type = Storage;                                      \
	static constexpr storage_type max_unsigned_normal = MaxNorm;       \
	static constexpr int total_bits = sign_bits + exp_bits + man_bits; \
	static constexpr int storage_bits = sizeof(storage_type) * 8;

template <> struct fp_traits<e2m1> {
	FP_TRAIT_CONSTANTS(1, 2, 1, 0x1, false, false, true, true, uint8_t,
			   0x7);
};

template <> struct fp_traits<e2m3> {
	FP_TRAIT_CONSTANTS(1, 2, 3, 0x1, false, false, true, true, uint8_t,
			   0x1f);
};
template <> struct fp_traits<e3m2> {
	FP_TRAIT_CONSTANTS(1, 3, 2, 0x3, false, false, true, true, uint8_t,
			   0x1f);
};

template <> struct fp_traits<e5m2> {
	FP_TRAIT_CONSTANTS(1, 5, 2, 0xf, true, true, true, true, uint8_t, 0x7b);
};
template <> struct fp_traits<e4m3> {
	FP_TRAIT_CONSTANTS(1, 4, 3, 0x7, false, true, true, true, uint8_t,
			   0x7e);
};
template <> struct fp_traits<e8m0> {
	FP_TRAIT_CONSTANTS(0, 8, 0, 0x7f, false, true, false, false, uint8_t,
			   0xfe);
};

template <> struct fp_traits<bf20> {
	FP_TRAIT_CONSTANTS(1, 8, 11, 0x7f, true, true, true, true, uint32_t,
			   0x7f7ff);
};

template <> struct fp_traits<fp16> {
	FP_TRAIT_CONSTANTS(1, 5, 10, 0xf, true, true, true, true, uint16_t,
			   0x7bff);
};
template <> struct fp_traits<bf16> {
	FP_TRAIT_CONSTANTS(1, 8, 7, 0x7f, true, true, true, true, uint16_t,
			   0x7f7f);
};
template <> struct fp_traits<float> {
	FP_TRAIT_CONSTANTS(1, 8, 23, 0x7f, true, true, true, true, uint32_t,
			   0x7f7fffff);
};
template <> struct fp_traits<double> {
	FP_TRAIT_CONSTANTS(1, 11, 52, 0x3ff, true, true, true, true, uint64_t,
			   0x7fefffffffffffff);
};

template <typename T>
inline constexpr bool is_builtin_fp_v = std::is_floating_point_v<T>;

template <> inline constexpr bool is_builtin_fp_v<fp16> = true;
template <> inline constexpr bool is_builtin_fp_v<bf16> = true;

template <typename T, typename U> class c_check_f {
    public:
	using storage_type = U;
	using value_type = T;

	union {
		T fdata;
		U idata;
	} m_data;
	inline static uint8_t sign_bit;
	inline static uint8_t exp_bit;
	inline static uint8_t man_bit;
	inline static U exp_bias;
	/* Format width, and the mask that keeps generated bits inside it.  Both
	 * are compile-time constants: the width used to live in a mutable static
	 * written by every constructor, so whether the mask in get_class_rand()
	 * was folded away or evaluated at runtime - where the shift count is
	 * taken modulo 64 and the mask of a 64-bit format collapses to 0, which
	 * made every random e64 operand +0.0 - depended on the compiler and the
	 * optimisation level rather than on this source. */
	static constexpr int bits = fp_traits<T>::total_bits;
	static constexpr U value_mask = low_mask<U>(bits);
	c_check_f()
		: m_data{}
	{
		static_assert(fp_traits<T>::is_valid,
			      "Unsupported floating-point format");
		sign_bit = fp_traits<T>::sign_bits;
		exp_bit = fp_traits<T>::exp_bits;
		man_bit = fp_traits<T>::man_bits;
		exp_bias = fp_traits<T>::bias;
		m_data.idata = 0;
	}

	c_check_f(U idata)
		: c_check_f()
	{
		m_data.idata = idata;
	}

	c_check_f(const c_check_f &other)
		: m_data{}
	{
		this->m_data.idata = other.m_data.idata;
		this->sign_bit = other.sign_bit;
		this->exp_bias = other.exp_bias;
		this->exp_bit = other.exp_bit;
		this->man_bit = other.man_bit;
	}

	c_check_f &operator=(const c_check_f &other)
	{
		if (this == &other)
			return *this;

		this->m_data.idata = other.m_data.idata;
		this->sign_bit = other.sign_bit;
		this->exp_bias = other.exp_bias;
		this->exp_bit = other.exp_bit;
		this->man_bit = other.man_bit;
		return *this;
	}

	U m_get_sign() const
	{
		if constexpr (fp_traits<T>::sign_bits == 0)
			return 0;
		return get_bit(m_data.idata, bits - sign_bit);
	}

	U m_get_exp() const
	{
		return get_bits_range(m_data.idata, bits - sign_bit - 1,
				      bits - sign_bit - exp_bit);
	}

	U m_get_man() const
	{
		return get_bits_range(m_data.idata,
				      bits - sign_bit - exp_bit - 1,
				      bits - sign_bit - exp_bit - man_bit);
	}

	void m_set_sign(U val)
	{
		m_data.idata &= ~((1ull << (bits - sign_bit)));
		m_data.idata |= (val << (bits - sign_bit));
	}

	void m_set_exp(U val)
	{
		U tmp_exp = ((U)1 << exp_bit) - 1;
		tmp_exp = tmp_exp << (bits - sign_bit - exp_bit);
		m_data.idata &= ~tmp_exp;
		m_data.idata |= (val << (bits - sign_bit - exp_bit));
	}

	void m_set_man(U val)
	{
		U tmp_man = ((U)1 << man_bit) - 1;
		tmp_man = tmp_man << (bits - sign_bit - exp_bit - man_bit);
		m_data.idata &= ~tmp_man;
		m_data.idata |= (val << (bits - sign_bit - exp_bit - man_bit));
	}

	bool m_is_nan()
	{
		if constexpr (!fp_traits<T>::has_nan)
			return false;
		bool exp_check = this->m_get_exp() == (1ull << (exp_bit)) - 1;
		bool man_check = this->m_get_man() != 0;
		auto sign = this->m_get_sign();
		auto max_normal = fp_traits<T>::max_unsigned_normal;
		max_normal = ((sign << (bits - sign_bit)) | max_normal);
		bool bits_check = this->m_data.idata > max_normal;
		return exp_check && man_check && bits_check;
	}

	bool m_is_qnan()
	{
		if constexpr (!fp_traits<T>::has_nan)
			return false;
		bool man_check = get_bit(m_data.idata,
					 bits - sign_bit - exp_bit - 1) == 1;
		return this->m_is_nan() && man_check;
	}

	bool m_is_snan()
	{
		if constexpr (!fp_traits<T>::has_nan)
			return false;
		bool man_check = get_bit(m_data.idata,
					 bits - sign_bit - exp_bit - 1) == 0;
		return this->m_is_nan() && man_check;
	}

	bool m_is_zero()
	{
		if constexpr (!fp_traits<T>::has_zero)
			return false;
		bool exp_check = this->m_get_exp() == 0;
		bool man_check = this->m_get_man() == 0;
		return exp_check && man_check;
	}

	bool m_is_inf()
	{
		if constexpr (!fp_traits<T>::has_inf)
			return false;
		bool exp_check = this->m_get_exp() == (1ull << (exp_bit)) - 1;
		bool man_check = this->m_get_man() == 0;
		auto sign = this->m_get_sign();
		auto max_normal = fp_traits<T>::max_unsigned_normal;
		max_normal = ((sign << (bits - sign_bit)) | max_normal);
		bool bits_check = this->m_data.idata > max_normal;
		return exp_check && man_check && bits_check;
	}

	int m_is_positive_inf()
	{
		if constexpr (!fp_traits<T>::has_inf)
			return false;
		bool sign_check = this->m_get_sign() == 0;
		return this->m_is_inf() && sign_check;
	}

	int m_is_negtive_inf()
	{
		if constexpr (!fp_traits<T>::has_inf)
			return false;
		bool sign_check = this->m_get_sign() == 1;
		return this->m_is_inf() && sign_check;
	}

	int m_is_denormal()
	{
		if constexpr (!fp_traits<T>::has_denorm)
			return false;
		return this->m_get_exp() == 0 && this->m_get_man() != 0;
	}

	static c_check_f<T, U> get_snan(int sign)
	{
		if constexpr (!fp_traits<T>::has_nan)
			throw std::runtime_error(
				"current floating-point format has not NAN");
		c_check_f<T, U> result;
		result.m_set_sign(sign);
		result.m_set_exp(((1ull << (exp_bit)) - 1));
		U man = get_rand_bound<U>(1, (1u << (man_bit - 1) - 1));
		result.m_set_man(man);
		if (!result.m_is_snan())
			throw std::runtime_error(
				"current floating-point format has not SNaN");
		return result;
	}

	static c_check_f<T, U> get_qnan(int sign)
	{
		if constexpr (!fp_traits<T>::has_nan)
			throw std::runtime_error(
				"current floating-point format has not NAN");
		c_check_f<T, U> result;
		result.m_set_sign(sign);
		result.m_set_exp(((1ull << (exp_bit)) - 1));
		U man = get_rand_bound<U>(1u << (man_bit - 1),
					  1u << (man_bit)-1);
		result.m_set_man(man);
		if (!result.m_is_qnan())
			throw std::runtime_error(
				"current floating-point format has not QNaN");
		return result;
	}

	static c_check_f<T, U> get_cnan(int sign)
	{
		if constexpr (!fp_traits<T>::has_nan)
			throw std::runtime_error(
				"current floating-point format has not NAN");
		c_check_f<T, U> result;
		result.m_set_exp((1ull << (exp_bit)) - 1);
		if constexpr (std::is_same_v<T, e4m3> ||
			      std::is_same_v<T, e5m2>) {
			/* OCP FP8 spec: "the cNaN of E4M3 and E5M2 is all
			 * 0x7F", i.e. every mantissa bit is set.
			 * This differs from the RISC-V canonical-NaN convention
			 * (mantissa MSB only) used for the IEEE-style formats
			 * below: E4M3's max_unsigned_normal already occupies
			 * exp=all-1s (unlike IEEE formats, which reserve that
			 * exponent entirely for Inf/NaN), so an MSB-only
			 * mantissa would not exceed max_unsigned_normal and
			 * m_is_nan() would reject it as not-a-NaN. */
			result.m_set_man((1u << (man_bit)) - 1);
		} else {
			result.m_set_man((1u << (man_bit - 1)));
		}
		if (!result.m_is_nan())
			throw std::runtime_error(
				"current floating-point format has not CNaN");
		return result;
	}

	static c_check_f<T, U> get_nan(int sign)
	{
		if constexpr (!fp_traits<T>::has_nan)
			throw std::runtime_error(
				"current floating-point format has not NAN");
		c_check_f<T, U> result;
		int s = get_rand<int>() % 2;

		if (s) {
			try {
				result = result.get_qnan(sign);
			} catch (const std::exception &e) {
				result = result.get_cnan(sign);
			}
		} else {
			try {
				result = result.get_snan(sign);
			} catch (const std::exception &e) {
				result = result.get_cnan(sign);
			}
		}
		return result;
	}

	static c_check_f<T, U> get_inf(int sign)
	{
		if constexpr (!fp_traits<T>::has_inf)
			throw std::runtime_error(
				"current floating-point format has not INF");
		c_check_f<T, U> result;
		result.m_set_sign(sign);
		result.m_set_exp(((1ull << (exp_bit)) - 1));
		result.m_set_man(0);
		return result;
	}

	static c_check_f<T, U> get_zero(int sign)
	{
		if constexpr (!fp_traits<T>::has_zero)
			throw std::runtime_error(
				"current floating-point format has not ZERO");
		c_check_f<T, U> result;
		result.m_set_sign(sign);
		result.m_set_exp(0);
		result.m_set_man(0);
		return result;
	}

	static c_check_f<T, U> get_max_denormal(int sign)
	{
		if constexpr (!fp_traits<T>::has_denorm)
			throw std::runtime_error(
				"current floating-point format has not DENORM");
		c_check_f<T, U> result;
		result.m_set_sign(sign);
		result.m_set_exp(0);
		result.m_set_man((1 << (man_bit)) - 1);
		return result;
	}

	static c_check_f<T, U> get_min_denormal(int sign)
	{
		if constexpr (!fp_traits<T>::has_denorm)
			throw std::runtime_error(
				"current floating-point format has not DENORM");
		c_check_f<T, U> result;
		result.m_set_sign(sign);
		result.m_set_exp(0);
		result.m_set_man(1);
		return result;
	}

	static c_check_f<T, U> get_denormal(int sign)
	{
		if constexpr (!fp_traits<T>::has_denorm)
			throw std::runtime_error(
				"current floating-point format has not DENORM");
		c_check_f<T, U> result;
		result.m_set_sign(sign);
		result.m_set_exp(0);
		U man = get_rand<U>();
		man = get_bits_range(man, man_bit - 1, 0);
		if (man == 0)
			man = 1;
		result.m_set_man(man);
		return result;
	}

	static c_check_f<T, U> get_max_normal(int sign)
	{
		c_check_f<T, U> result;

		auto max_normal = fp_traits<T>::max_unsigned_normal;
		result.m_data.idata = max_normal;

		auto sign_check = get_bit(max_normal, bits - sign_bit);
		if (sign_check == 1 && sign == 0)
			sign = 1;
		result.m_set_sign(sign);
		return result;
	}

	static c_check_f<T, U> get_min_normal(int sign)
	{
		c_check_f<T, U> result;
		result.m_set_sign(sign);
		result.m_set_exp(1);
		result.m_set_man(0);
		return result;
	}

	static c_check_f<T, U> get_normal(int sign)
	{
		c_check_f<T, U> result;
		result.m_set_sign(sign);
		U exp_data = get_rand<U>();
		exp_data = get_bits_range(exp_data, exp_bit - 1, 0);
		U man = get_rand<U>();
		man = get_bits_range(man, man_bit - 1, 0);
		if (exp_data == 0)
			exp_data = 1;

		if (exp_data == ((1ull << (exp_bit)) - 1)) {
			exp_data--;
		}

		result.m_set_exp(exp_data);
		result.m_set_man(man);
		return result;
	}

	static c_check_f<T, U> get_class_rand()
	{
		std::uniform_int_distribution<uint64_t> dist;
		c_check_f<T, U> result;
		result.m_data.idata = static_cast<U>(dist(global_rng)) &
				      value_mask;
		return result;
	}

	static c_check_f<T, U> get_class_rand_bound(c_check_f<T, U> minm,
						    c_check_f<T, U> maxm)
	{
		std::uniform_int_distribution<int> choice(0, 9);

		int behavior = choice(global_rng);

		int sign = get_rand<int>() % 2;

		switch (behavior) {
		case 0:
			return minm;
		case 1:
			return maxm;
		case 2: {
			try {
				return c_check_f<T, U>::get_nan(sign);
			} catch (const std::exception &e) {
				return c_check_f<T, U>::get_normal(sign);
			}
		}
		case 3: {
			try {
				return c_check_f<T, U>::get_inf(sign);
			} catch (const std::exception &e) {
				return c_check_f<T, U>::get_normal(sign);
			}
		}
		case 4: {
			try {
				return c_check_f<T, U>::get_zero(sign);
			} catch (const std::exception &e) {
				return c_check_f<T, U>::get_normal(sign);
			}
		}
		case 5:
			return c_check_f<T, U>::get_normal(sign);
		case 6:
			return c_check_f<T, U>::get_denormal(sign);
		default: {
			U tmp_data = get_rand_bound<U>(minm.m_data.idata,
						       maxm.m_data.idata);
			return c_check_f<T, U>(tmp_data);
		}
		}
		return c_check_f<T, U>();
	}

	static uint64_t save_class_to_uint64(c_check_f<T, U> val)
	{
		return static_cast<uint64_t>(val.m_data.idata);
	}

	static c_check_f<T, U> load_class_from_uint64(uint64_t val)
	{
		c_check_f<T, U> result;
		result.m_data.idata = static_cast<U>(val);
		return result;
	}

	c_check_f<T, U> operator+(const c_check_f<T, U> &other) const
	{
		c_check_f<T, U> result;
		if constexpr (is_builtin_fp_v<T>) {
			result.m_data.fdata =
				this->m_data.fdata + other.m_data.fdata;
		}
		return result;
	}

	c_check_f<T, U> operator-(const c_check_f<T, U> &other) const
	{
		c_check_f<T, U> result;
		if constexpr (is_builtin_fp_v<T>) {
			result.m_data.fdata =
				this->m_data.fdata - other.m_data.fdata;
		}
		return result;
	}

	c_check_f<T, U> operator*(const c_check_f<T, U> &other) const
	{
		c_check_f<T, U> result;
		if constexpr (is_builtin_fp_v<T>) {
			result.m_data.fdata =
				this->m_data.fdata * other.m_data.fdata;
		}
		return result;
	}

	bool operator>(const c_check_f<T, U> &other) const
	{
		if constexpr (is_builtin_fp_v<T>)
			return this->m_data.fdata > other.m_data.fdata;
		else {
			if (m_is_nan() || other.m_is_nan())
				return false;
			if constexpr (fp_traits<T>::sign_bits == 0)
				return m_data.idata > other.m_data.idata;
			else {
				auto s1 = m_get_sign();
				auto s2 = other.m_get_sign();
				if (s1 != s2)
					return !s1;
				return s1 ? (m_data.idata <
					     other.m_data.idata) :
					    (m_data.idata > other.m_data.idata);
			}
		}
		return false;
	}

	bool operator<(const c_check_f<T, U> &other) const
	{
		if constexpr (is_builtin_fp_v<T>)
			return this->m_data.fdata < other.m_data.fdata;
		else {
			if (m_is_nan() || other.m_is_nan())
				return false;
			if constexpr (fp_traits<T>::sign_bits == 0)
				return m_data.idata < other.m_data.idata;
			else {
				auto s1 = m_get_sign();
				auto s2 = other.m_get_sign();
				if (s1 != s2)
					return s1;
				return s1 ? (m_data.idata >
					     other.m_data.idata) :
					    (m_data.idata < other.m_data.idata);
			}
		}
		return false;
	}

	bool operator!=(const c_check_f<T, U> &other) const
	{
		return this->m_data.idata != other.m_data.idata;
	}

	friend std::ostream &operator<<(std::ostream &os, c_check_f<T, U> &cfg)
	{
		os << static_cast<uint64_t>(cfg.m_data.idata);
		return os;
	}

	friend std::istream &operator>>(std::istream &is, c_check_f<T, U> &cfg)
	{
		uint64_t tmp;
		is >> tmp;
		cfg.m_data.idata = tmp;
		return is;
	}
};

template <typename T> T get_round_carry(uint64_t frm, T sign, T lsb, T g, T rs)
{
	switch (frm) {
	case 0:
		return (g & rs) | (lsb & g); //RNE
	case 1:
		return 0; //RTZ
	case 2:
		return sign & (g | rs); //RDN
	case 3:
		return (!sign) & (g | rs); //RUP
	case 4:
		return g; //RMM
	case 8:
		return (!lsb) & (g | rs); //ROD
	default:
		return 0;
	}
}

int64_t low_bit(int64_t x)
{
	return x & (-x);
}

/* Overflow ("infinity") result for a destination floating-point format.
 * Formats that cannot represent infinity (the OCP MX narrow formats
 * E2M1/E4M3/E8M0 and friends) must saturate instead of throwing: per the
 * OCP MX convention an out-of-range result maps to the largest finite
 * magnitude, except E4M3/E8M0 whose all-ones-exponent encoding is NaN, so
 * they map to a canonical NaN.
 * Formats with a real infinity return a signed Inf.  change_f() must route
 * every overflow here rather than calling c_check_f::get_inf() directly,
 * because get_inf() throws for the no-infinity formats; this preserves the
 * long-standing get_inf() contract the FP8<->FP4 model relies on.  U is the
 * destination c_check_f<T,U>; U::value_type is the format. */
template <typename U> U change_f_overflow(int sign)
{
	using DT = typename U::value_type;
	if constexpr (!fp_traits<DT>::has_inf) {
		if constexpr (std::is_same_v<DT, e4m3> ||
			      std::is_same_v<DT, e8m0>)
			return U::get_cnan(sign);
		else
			return U::get_max_normal(sign);
	} else {
		return U::get_inf(sign);
	}
}

template <typename T, typename U>
U change_f(uint64_t frm, uint64_t sat, T src, int &fflag)
{
	U dst{};

	if constexpr (std::is_integral_v<T> || is_my_integral_v<T>) {
		uint64_t sign = (src < static_cast<T>(0)) ? 1 : 0;
		uint64_t max_exp = dst.exp_bias;
		// 修复可疑点 1.4：e4m3 和 e2m1 格式的 max_unsigned_normal 的指数比通常的指数多 1
		// 这是因为这些非标准格式的最大正规数的指数偏移量特殊处理
		if constexpr (std::is_same_v<decltype(dst.m_data.fdata), e4m3> ||
			      std::is_same_v<decltype(dst.m_data.fdata), e2m1>)
			max_exp = max_exp + 1;

		// 修复可疑点 1.1：将 src 转换为无符号类型，避免负数右移的未定义行为
		uint64_t abs_src =
			(sign == 1) ?
				static_cast<uint64_t>(
					-static_cast<std::make_signed_t<T> >(
						src)) :
				static_cast<uint64_t>(src);

		if ((abs_src >> max_exp)) {
			if (sat &&
			    (std::is_same_v<decltype(dst.m_data.fdata), e4m3> ||
			     std::is_same_v<decltype(dst.m_data.fdata), e5m2>)) {
				fflag |= NX_FLAG;
				fflag |= OF_FLAG;
				return dst.get_max_normal(sign);
			} else {
				fflag |= NX_FLAG;
				fflag |= OF_FLAG;
				if constexpr (std::is_same_v<
						      decltype(dst.m_data.fdata),
						      e4m3>) {
					/* E4M3 has no Inf: an overflowing result
					 * becomes the canonical NaN (OCP FP8 spec). */
					return dst.get_cnan(sign);
				}
				return change_f_overflow<U>(sign);
			}
		} else {
			// 修复可疑点 1.2：处理零值输入
			if (abs_src == 0) {
				return dst.get_zero(sign);
			}

			// 修复可疑点 1.5：查找最高有效位的位置
			// 对于 abs_src == 1，循环结束后 src_exp == 0，表示 2^0 = 1
			// 对于 abs_src == 2，循环结束后 src_exp == 1，表示 2^1 = 2
			int src_exp = max_exp - 1;
			for (; !(abs_src >> src_exp) && src_exp >= 0; src_exp--)
				;
			uint64_t man = 0;
			bool truncated_bits_nonzero = false;
			for (int i = src_exp - 1; i >= 0; i--) {
				if ((abs_src >> i) & 1) {
					if (src_exp - i > dst.man_bit) {
						// 记录有被截断的非零位
						truncated_bits_nonzero = true;
					} else {
						man = man |
						      (1ull << (dst.man_bit -
								(src_exp - i)));
					}
				}
			}
			// 修复可疑点 1.3：如果有被截断的非零位，设置 NX_FLAG
			if (truncated_bits_nonzero) {
				fflag |= NX_FLAG;
			}
			dst.m_set_sign(sign);
			dst.m_set_exp(src_exp + dst.exp_bias);
			dst.m_set_man(man);
			return dst;
		}
	} else if constexpr (std::is_integral_v<U> || is_my_integral_v<U>) {
		// 修复可疑点 2.1 和 2.2：添加 NaN、Inf 检查和溢出保护
		c_check_f<double, uint64_t> tmp =
			change_f<T, c_check_f<double, uint64_t> >(frm, sat, src,
								  fflag);

		// 检查 NaN 和 Inf
		if (tmp.m_is_nan() || tmp.m_is_inf()) {
			fflag |= NV_FLAG;
			return static_cast<U>(0);
		}

		// 获取浮点数值并进行范围检查
		double tmp_val = tmp.m_data.fdata;

		// 修复可疑点 2.3：根据 frm 参数应用舍入模式
		// 在转换为整数之前，先根据舍入模式进行处理
		switch (frm) {
		case 0: // RNE: Round to Nearest, ties to Even
		{
			double floor_val = std::floor(tmp_val);
			double ceil_val = std::ceil(tmp_val);
			double diff_floor = tmp_val - floor_val;
			double diff_ceil = ceil_val - tmp_val;

			if (diff_floor < diff_ceil)
				tmp_val = floor_val;
			else if (diff_floor > diff_ceil)
				tmp_val = ceil_val;
			else {
				// ties to even
				long long floor_int =
					static_cast<long long>(floor_val);
				if (floor_int % 2 == 0)
					tmp_val = floor_val;
				else
					tmp_val = ceil_val;
			}
			break;
		}
		case 1: // RTZ: Round toward Zero (truncation)
			// 默认行为，无需额外处理
			break;
		case 2: // RDN: Round Down (toward -∞)
			tmp_val = std::floor(tmp_val);
			break;
		case 3: // RUP: Round Up (toward +∞)
			tmp_val = std::ceil(tmp_val);
			break;
		case 4: // RMM: Round to Nearest, ties to Max Magnitude
		{
			double floor_val = std::floor(tmp_val);
			double ceil_val = std::ceil(tmp_val);
			double diff_floor = tmp_val - floor_val;
			double diff_ceil = ceil_val - tmp_val;

			if (diff_floor < diff_ceil)
				tmp_val = floor_val;
			else if (diff_floor > diff_ceil)
				tmp_val = ceil_val;
			else {
				// ties to max magnitude
				if (std::abs(floor_val) > std::abs(ceil_val))
					tmp_val = floor_val;
				else
					tmp_val = ceil_val;
			}
			break;
		}
		case 8: // ROD: Round to Odd
		{
			double floor_val = std::floor(tmp_val);
			double ceil_val = std::ceil(tmp_val);
			long long floor_int = static_cast<long long>(floor_val);
			long long ceil_int = static_cast<long long>(ceil_val);

			if (floor_int % 2 != 0)
				tmp_val = floor_val;
			else if (ceil_int % 2 != 0)
				tmp_val = ceil_val;
			else {
				// 如果两者都是偶数，选择更接近的
				if (tmp_val - floor_val < ceil_val - tmp_val)
					tmp_val = floor_val;
				else
					tmp_val = ceil_val;
			}
			break;
		}
		default:
			// 默认使用 RTZ
			break;
		}

		// 定义 int64_t 的范围
		constexpr double INT64_MAX_D = static_cast<double>(INT64_MAX);
		constexpr double INT64_MIN_D = static_cast<double>(INT64_MIN);

		// 检查是否超出 int64_t 范围
		if (tmp_val > INT64_MAX_D) {
			fflag |= OF_FLAG;
			// 饱和处理：返回最大值
			if constexpr (std::is_signed_v<U>)
				return static_cast<U>(INT64_MAX);
			else
				return static_cast<U>(UINT64_MAX);
		} else if (tmp_val < INT64_MIN_D) {
			fflag |= OF_FLAG;
			// 饱和处理：返回最小值
			if constexpr (std::is_signed_v<U>)
				return static_cast<U>(INT64_MIN);
			else
				return static_cast<U>(0);
		}

		// 安全转换
		int64_t tmp_int = static_cast<int64_t>(tmp_val);
		return static_cast<U>(tmp_int);
	} else {
		auto sign = src.m_get_sign();
		auto exp_data = src.m_get_exp();
		auto man = src.m_get_man();

		dst.m_set_sign(sign);
		if (src.m_is_nan()) {
			if constexpr (std::is_same_v<decltype(dst.m_data.fdata),
						     e2m1>) {
				fflag |= NV_FLAG;
				return dst.get_max_normal(0);
			}
			if (src.m_is_snan())
				fflag |= NV_FLAG;
			return dst.get_cnan(sign);
		}

		if (src.m_is_inf()) {
			if (sat &&
			    (std::is_same_v<decltype(dst.m_data.fdata), e4m3> ||
			     std::is_same_v<decltype(dst.m_data.fdata), e5m2>)) {
				return dst.get_max_normal(sign);
			} else {
				if constexpr (std::is_same_v<
						      decltype(dst.m_data.fdata),
						      e4m3>) {
					return dst.get_cnan(sign);
				}
				return change_f_overflow<U>(sign);
			}
		}
		if (src.m_is_zero())
			return dst.get_zero(sign);

		//wide
		if (src.exp_bit == dst.exp_bit) {
			decltype(dst.m_data.idata) temp_exp = exp_data;
			temp_exp = temp_exp + dst.exp_bias - src.exp_bias;
			decltype(dst.m_data.idata) temp_man = man;
			if (src.man_bit <= dst.man_bit) {
				// 修复可疑点 3.3：源尾数位宽小于等于目标时，左移位填充低位补零，无精度损失
				// 因此不需要设置 NX_FLAG，也不需要舍入处理
				temp_man = temp_man
					   << (dst.man_bit - src.man_bit);
				dst.m_set_exp(temp_exp);
				dst.m_set_man(temp_man);
				return dst;
			}
		}

		if (src.exp_bit < dst.exp_bit) {
			decltype(dst.m_data.idata) temp_exp = exp_data;
			temp_exp = temp_exp + dst.exp_bias - src.exp_bias;
			decltype(dst.m_data.idata) temp_man = man;
			if (src.man_bit <= dst.man_bit) {
				temp_man = temp_man
					   << (dst.man_bit - src.man_bit);
				if (exp_data != 0) {
					dst.m_set_exp(temp_exp);
					dst.m_set_man(temp_man);
				} else {
					// 修复可疑点 3.4：处理次正规数的规范化
					// 当源是次正规数（exp_data == 0）时，需要找到尾数的最高有效位
					temp_exp++;
					decltype(dst.m_data.idata)
						man_max_bit = 1;
					man_max_bit = man_max_bit
						      << (dst.man_bit);
					// 循环条件确保 temp_man 不为 0 且最高位不是 1 时继续左移
					// 如果 temp_man 为 0，循环立即退出，temp_exp 保持为 1（次正规数的最小指数）
					while (temp_man != 0 &&
					       (man_max_bit & temp_man) == 0) {
						temp_exp--;
						temp_man = temp_man << 1;
					}
					temp_man &= ~(man_max_bit);
					dst.m_set_exp(temp_exp);
					dst.m_set_man(temp_man);
				}
				return dst;
			}
		}

		//narrow
		uint64_t frac_cut =
			(src.man_bit >= dst.man_bit) ?
				get_bits_range(man, src.man_bit - 1,
					       src.man_bit - dst.man_bit) :
				man;
		uint64_t g =
			(src.man_bit - dst.man_bit - 1 >= 0) ?
				get_bit(man, src.man_bit - dst.man_bit - 1) :
				0;
		uint64_t r =
			(src.man_bit - dst.man_bit - 2 >= 0) ?
				get_bit(man, src.man_bit - dst.man_bit - 2) :
				0;
		// 修复可疑点 3.5：tail 计算时，当 src.man_bit - dst.man_bit - 3 < 0 时返回 0，避免无效位访问
		int64_t tail =
			(src.man_bit - dst.man_bit - 3 >= 0) ?
				get_bits_range(
					man, src.man_bit - dst.man_bit - 3, 0) :
				0;
		uint64_t lsb = (src.man_bit >= dst.man_bit) ?
				       get_bit(man, src.man_bit - dst.man_bit) :
				       0;
		tail = low_bit(tail) != 0;

		if ((g | r | tail) != 0) {
			fflag |= NX_FLAG;
		}

		int64_t temp_exp = exp_data;
		temp_exp = temp_exp + dst.exp_bias - src.exp_bias;
		decltype(dst.m_data.idata) exp_max = 1;
		exp_max = (exp_max << dst.exp_bit) - 1;
		uint64_t carry = get_round_carry<decltype(dst.m_data.idata)>(
			frm, sign, lsb, g, r | tail);
		if (temp_exp > exp_max) {
			fflag |= NX_FLAG;
			fflag |= OF_FLAG;
			if (sat == 1 &&
			    (std::is_same_v<decltype(dst.m_data.fdata), e4m3> ||
			     std::is_same_v<decltype(dst.m_data.fdata), e5m2>)) {
				return dst.get_max_normal(sign);
			}
			if constexpr (std::is_same_v<decltype(dst.m_data.fdata),
						     e4m3>) {
				/* E4M3 has no Inf: an overflowing result becomes
				 * the canonical NaN, since E4M3 cannot represent
				 * infinity (OCP FP8 semantics). */
				return dst.get_cnan(sign);
			}
			return change_f_overflow<U>(sign);
		} else if (temp_exp == exp_max) {
			if constexpr (std::is_same_v<decltype(dst.m_data.fdata),
						     e4m3>) {
				if (frac_cut + carry >= 7) {
					fflag |= OF_FLAG;
					if (sat == 1) {
						return dst.get_max_normal(sign);
					}
					/* E4M3 has no Inf: overflow at the
					 * max-exponent boundary becomes the
					 * canonical NaN, matching the src-is-Inf
					 * branch above. */
					return dst.get_cnan(sign);
				} else {
					dst.m_set_exp(temp_exp);
					dst.m_set_man(frac_cut + carry);
					return dst;
				}
			}
			if constexpr (std::is_same_v<decltype(dst.m_data.fdata),
						     e2m1>) {
				if (frac_cut + carry > 1) {
					fflag |= OF_FLAG;
					if (sat == 1) {
						return dst.get_max_normal(sign);
					}
					return change_f_overflow<U>(sign);
				} else {
					dst.m_set_exp(temp_exp);
					dst.m_set_man(frac_cut + carry);
					return dst;
				}
			}
			if constexpr (std::is_same_v<decltype(dst.m_data.fdata),
						     e8m0>) {
				if (frac_cut + carry > 0) {
					fflag |= OF_FLAG;
					return change_f_overflow<U>(sign);
				} else {
					dst.m_set_exp(temp_exp);
					dst.m_set_man(frac_cut + carry);
					return dst;
				}
			} else {
				fflag |= OF_FLAG;
				if (sat == 1 &&
				    (std::is_same_v<decltype(dst.m_data.fdata),
						    e4m3> ||
				     std::is_same_v<decltype(dst.m_data.fdata),
						    e5m2>)) {
					return dst.get_max_normal(sign);
				}
				return change_f_overflow<U>(sign);
			}
		} else if (temp_exp == exp_max - 1) {
			if (frac_cut + carry > (1ull << dst.man_bit) - 1) {
				if constexpr (
					!(std::is_same_v<
						  decltype(dst.m_data.fdata),
						  e4m3> ||
					  std::is_same_v<
						  decltype(dst.m_data.fdata),
						  e2m1> ||
					  std::is_same_v<
						  decltype(dst.m_data.fdata),
						  e8m0>)) {
					fflag |= NX_FLAG;
					fflag |= OF_FLAG;
					if (sat == 1) {
						return dst.get_max_normal(sign);
					}
					return change_f_overflow<U>(sign);
				}
			}
			dst.m_set_exp(temp_exp);
			dst.m_set_man(frac_cut + carry);
			return dst;
		} else if (temp_exp > 0) {
			uint64_t temp_man = frac_cut + carry;
			if (frac_cut + carry == (1ull << dst.man_bit)) {
				temp_exp++;
				temp_man = 0;
			}
			dst.m_set_exp(temp_exp);
			dst.m_set_man(temp_man);
			return dst;
		} else if (temp_exp == 0) {
			if (exp_data == 0) {
				// 源是次正规数，目标是次正规数
				uint64_t temp_man = frac_cut + carry;
				if (frac_cut + carry == (1ull << dst.man_bit)) {
					temp_exp++;
					temp_man = 0;
				}
				dst.m_set_exp(temp_exp);
				dst.m_set_man(temp_man);
				return dst;
			}
			// 如果 exp_data != 0，说明是从正规数转换为次正规数（下溢）
			// 继续执行后续的舍入和下溢处理逻辑
		}

		/* UF is NOT set here: underflow requires tininess AFTER
		 * rounding combined with inexactness, and neither is settled
		 * before the de-normalizing shift/drain below. Flag-asserting
		 * consumers derive UF from change_f_flags_uf_patch (NX && tiny
		 * dst); an exact subnormal result must raise no flags. */

		tail = tail | r;
		r = g;
		g = frac_cut & 1;
		frac_cut = (frac_cut >> 1) + (1 << (dst.man_bit - 1));

		while (temp_exp < 0 && (r | g | frac_cut) != 0) {
			tail = tail | r;
			r = g;
			g = frac_cut & 1;
			frac_cut = frac_cut >> 1;
			temp_exp++;
		}

		if (temp_exp < 0) {
			/* Extreme underflow: the shift loop drained every
			 * significant bit into sticky while temp_exp is still
			 * negative, so the exact magnitude is strictly below
			 * half the minimum subnormal and only a nonzero
			 * remainder is left. RNE, RMM and RTZ round this to
			 * zero; the directed modes round away from zero to the
			 * minimum subnormal instead: RUP (frm=3) for a positive
			 * value, RDN (frm=2) for a negative value. ROD (frm=8)
			 * forces an odd result and zero is even, so any nonzero
			 * remainder rounds to the minimum subnormal of the
			 * value's sign. */
			if (tail != 0) {
				/* A nonzero drained remainder makes either
				 * outcome (zero or the minimum subnormal)
				 * inexact: the rounded result differs from the
				 * operand, so NX accompanies the tininess. */
				fflag |= NX_FLAG;
				if ((frm == 3 && sign == 0) ||
				    (frm == 2 && sign == 1) || frm == 8)
					return dst.get_min_denormal(sign);
			}
			return dst.get_zero(sign);
		}

		/* Denormal round-carry must use the current retained LSB
		 * (frac_cut & 1) after the de-normalizing shift above, not the
		 * stale `lsb` captured for the normal path. Reusing the stale
		 * value breaks RNE tie-to-even for denormal results: e.g.
		 * BF16 0x3c10 (= 2^-7 * 1.125) -> E4M3 is an exact 4.5-ULP tie
		 * that must round to man=4 (even), but stale lsb=1 made
		 * get_round_carry return 1 and wrongly produced man=5. */
		/* Bits shifted out below the subnormal LSB by the de-normalizing
		 * shift and the drain loop take part in this rounding but were
		 * not seen by the NX decision made for the normal-path
		 * alignment above: a nonzero guard/round/sticky here makes the
		 * result inexact. */
		if ((g | r | tail) != 0)
			fflag |= NX_FLAG;
		carry = get_round_carry<decltype(dst.m_data.idata)>(
			frm, sign, frac_cut & 1, g, r | tail);

		if (frac_cut + carry == (1 << dst.man_bit)) {
			// 修复可疑点 3.7：检查增加后的指数是否超出最大值
			temp_exp++;
			decltype(dst.m_data.idata) exp_max = 1;
			exp_max = (exp_max << dst.exp_bit) - 1;

			if (temp_exp > exp_max) {
				fflag |= NX_FLAG;
				fflag |= OF_FLAG;
				if (sat == 1 &&
				    (std::is_same_v<decltype(dst.m_data.fdata),
						    e4m3> ||
				     std::is_same_v<decltype(dst.m_data.fdata),
						    e5m2>)) {
					return dst.get_max_normal(sign);
				}
				if constexpr (std::is_same_v<
						      decltype(dst.m_data.fdata),
						      e4m3>) {
					/* E4M3 has no Inf: an overflowing result
					 * becomes the canonical NaN (OCP FP8 spec). */
					return dst.get_cnan(sign);
				}
				return change_f_overflow<U>(sign);
			}

			dst.m_set_exp(temp_exp);
			dst.m_set_man(0);
			return dst;
		}

		dst.m_set_exp(0);
		dst.m_set_man(frac_cut + carry);
		return dst;
	}
}

/* Exact magnitude of a finite c_check_f value as a long double. Every format
 * routed through the narrowing goldens carries at most 24 significand bits, so
 * widening it introduces no rounding of its own; the OCP narrow formats are
 * decoded from their bit fields because their storage type is a plain byte
 * wrapper without an implicit arithmetic conversion. */
template <typename T, typename U>
static inline long double fp_mag_wide(c_check_f<T, U> v)
{
	if constexpr (is_builtin_fp_v<T>) {
		return std::fabs(static_cast<long double>(v.m_data.fdata));
	} else {
		constexpr int MB = fp_traits<T>::man_bits;
		constexpr int BIAS = fp_traits<T>::bias;
		uint64_t ef = v.m_get_exp();
		uint64_t mf = v.m_get_man();
		if (fp_traits<T>::has_denorm && ef == 0)
			return std::ldexp(static_cast<long double>(mf),
					  1 - BIAS - MB);
		return std::ldexp(
			static_cast<long double>(mf) /
					static_cast<long double>(1ull << MB) +
				1.0L,
			static_cast<int>(ef) - BIAS);
	}
}

/* IEEE 754-2008 7.5(a) tininess test: round the exact magnitude ax to the
 * destination precision p AS THOUGH THE EXPONENT RANGE WERE UNBOUNDED and
 * report whether that intermediate lies strictly inside +/- b^emin. The
 * delivered destination value must not be used as the criterion: in the binade
 * just below b^emin the unbounded-exponent grid is twice as fine as the
 * destination's subnormal grid, so an operation may deliver exactly +/- b^emin
 * and still be tiny -- 7.5 lists "zero, subnormal, or +/- b emin" among the
 * results an underflow may deliver. frm is the RISC-V rounding mode (0 RNE,
 * 1 RTZ, 2 RDN, 3 RUP, 4 RMM, 8 ROD); negative selects the away-from-zero
 * direction for the directed modes. All arithmetic is exact: the grid scaling
 * is a power of two and ax keeps the significand it already had. */
template <typename DstF>
static inline bool uf_tiny_unbounded(long double ax, uint64_t frm,
				     bool negative)
{
	constexpr int PD = fp_traits<DstF>::man_bits + 1;
	constexpr int EMIN = 1 - fp_traits<DstF>::bias;
	const long double n = std::ldexp(1.0L, EMIN);

	if (!(ax > 0.0L) || !std::isfinite(ax) || ax >= n)
		return false;

	int exp2 = 0;
	std::frexp(ax, &exp2);
	/* frexp gives ax = f * 2^exp2 with f in [0.5, 1), so the operand's own
	 * binade is 2^(exp2-1) and the unbounded-exponent quantum of a p-bit
	 * significand there is 2^(exp2-PD). */
	int grid = exp2 - PD;
	long double q = std::ldexp(ax, -grid);
	long double qi = std::floor(q);
	long double frac = q - qi;
	bool odd = (static_cast<long long>(qi) & 1) != 0;
	bool up = false;

	switch (frm) {
	case 0: /* RNE: ties to even */
		up = (frac > 0.5L) || (frac == 0.5L && odd);
		break;
	case 1: /* RTZ: truncate the magnitude */
		up = false;
		break;
	case 2: /* RDN: away from zero on negative operands */
		up = negative && frac != 0.0L;
		break;
	case 3: /* RUP: away from zero on positive operands */
		up = !negative && frac != 0.0L;
		break;
	case 4: /* RMM: ties away from zero */
		up = (frac >= 0.5L);
		break;
	case 8: /* ROD: round down, then force an odd significand */
		up = (frac != 0.0L) && !odd;
		break;
	default:
		up = false;
		break;
	}
	return std::ldexp(qi + (up ? 1.0L : 0.0L), grid) < n;
}

/* change_f misses UF whenever the rounded result is tiny and inexact: its
 * denormal-source branch returns early without UF, and a NORMAL source
 * underflowing into the destination's denormal range is not flagged either.
 * IEEE 754 underflow is tininess as defined by 7.5(a) combined with
 * inexactness, independent of the source class and of the delivered code.
 * Patch the flag word only (the converted value is unaffected); use for
 * narrowing converts whose spec lists Underflow among the raised exceptions.
 * dst is not consulted -- it stays in the signature so that the destination
 * format is deduced from the argument list. */
template <typename T, typename U>
static inline int change_f_flags_uf_patch(T src, U dst, int fflag, uint64_t frm)
{
	(void)dst;
	if (src.m_is_nan() || src.m_is_inf())
		return fflag;
	if ((fflag & NX_FLAG) &&
	    uf_tiny_unbounded<typename U::value_type>(fp_mag_wide(src), frm,
						      src.m_get_sign() != 0))
		fflag |= UF_FLAG;
	return fflag;
}

/* IEEE flags for rounding an EXACT wide-precision value v into Td once
 * (fused-op goldens compute v in long double, then round once). v must
 * already be the exact mathematical result: NaN/Inf classes are handled
 * by the caller (propagation vs invalid). Flags are derived analytically:
 * NX iff v is not representable in Td, OF iff |v| exceeds the max finite
 * magnitude, UF iff the value is tiny under IEEE 754-2008 7.5(a) and
 * inexact. The host cast follows the iteration
 * frm for fp32/fp64; fp16 suites keep frm=RNE (host libgcc cast).
 * absorbed: the wide computation itself lost a nonzero term (e.g. a tiny
 * product added to a large accumulator exceeds even long double's
 * precision); the exact value then differs from v, so NX must be raised
 * even when v casts back equal. */
template <typename Td, typename Wide>
static inline uint64_t round_to_flags(Wide v, uint64_t frm,
				      bool absorbed = false)
{
	using FT = typename Td::value_type;
	if (std::isinf(v))
		return 0;
	FT rr = static_cast<FT>(v);
	bool nx = (static_cast<Wide>(rr) != v) || absorbed;
	uint64_t f = nx ? NX_FLAG : 0;
	/* numeric_limits<_Float16> is unspecialized in this toolchain (max()
	 * returns 0); take the max finite magnitude from the bit model. */
	Td mx = Td::get_max_normal(0);
	if (std::fabs(v) > static_cast<Wide>(mx.m_data.fdata))
		f |= OF_FLAG;
	/* Tininess follows 7.5(a): round the exact value to the destination
	 * precision with an unbounded exponent range and compare that
	 * intermediate with b^emin, so a result delivered as exactly b^emin
	 * still underflows (see uf_tiny_unbounded).  Judging the delivered
	 * destination code instead would miss that whole window. */
	if (nx && uf_tiny_unbounded<FT>(static_cast<long double>(std::fabs(v)),
					frm, std::signbit(v) != 0))
		f |= UF_FLAG;
	return f;
}

/* Exact fused multiply-add a*b+c rounded ONCE into Td, with IEEE flags.
 * Pure integer arithmetic (__int128 aligned accumulation + sticky + a single
 * get_round_carry), so it is independent of the host's libgcc soft-cast quirks
 * (binary128->fp32 misrounds RMM; _Float16 cast ignores frm and saturates
 * overflow) and of double-rounding: a wide double fma followed by a narrow
 * cast can land exactly on a destination subnormal grid point and lose the
 * underflow flag, whereas the single rounding here keeps tininess-after-
 * rounding + inexactness.  Intended for the fp16/fp32 fused-op goldens; fp64
 * keeps the hardware fma.d (already a single rounding).  `flags` receives the
 * exceptions this element raises (NV/OF/UF/NX); the caller OR-accumulates.
 * Td is c_check_f<FT,U>. */
template <typename Td>
Td fma_exact(Td &a, Td &b, Td &c, uint64_t frm, uint64_t &flags)
{
	using FT = typename Td::value_type;
	using U = typename Td::storage_type;
	constexpr int MB = fp_traits<FT>::man_bits;
	constexpr int EB = fp_traits<FT>::exp_bits;
	constexpr int BIAS = fp_traits<FT>::bias;
	constexpr int PREC = MB + 1;
	constexpr int EMIN = 1 - BIAS;
	constexpr int EMAX = BIAS;
	flags = 0;
	Td res{};

	bool an = a.m_is_nan(), bn = b.m_is_nan(), cn = c.m_is_nan();
	bool ai = a.m_is_inf(), bi = b.m_is_inf(), ci = c.m_is_inf();
	bool az = a.m_is_zero(), bz = b.m_is_zero(), cz = c.m_is_zero();
	U sa = a.m_get_sign(), sb = b.m_get_sign(), sc = c.m_get_sign();
	U sp = sa ^ sb;

	/* Invalid: any sNaN, inf*0, or inf-inf (product inf vs opposite c inf).
	 * A NaN multiplicand makes the product a NaN, never an infinity, so it
	 * must not feed the inf-inf test: quiet-NaN propagation raises no
	 * exception (IEEE 754-2008 6.2), and inf * qNaN + (-inf) is not inf-inf. */
	bool inf_zero = (ai && bz) || (bi && az);
	bool prod_inf = (ai || bi) && !inf_zero && !an && !bn;
	bool inf_inf = prod_inf && ci && (sc != sp);
	bool invalid = a.m_is_snan() || b.m_is_snan() || c.m_is_snan() ||
		       inf_zero || inf_inf;
	if (an || bn || cn || invalid) {
		if (invalid)
			flags |= NV_FLAG;
		return Td::get_cnan(0);
	}
	if (prod_inf) {
		/* exact infinity, no overflow flag */
		return Td::get_inf(sp);
	}
	if (ci) {
		return Td::get_inf(sc);
	}
	if (az || bz) {
		/* product is zero: result is c verbatim, or a signed zero */
		if (!cz)
			return c;
		U zs = (frm == 2) ? (sp | sc) : (sp & sc);
		return Td::get_zero(zs);
	}

	/* decode finite nonzero operands: |x| = sig * 2^exp */
	auto decode = [](Td &x, U &sig, int &exp) {
		U e = x.m_get_exp(), m = x.m_get_man();
		if (e == 0) {
			sig = m;
			exp = EMIN - MB;
		} else {
			sig = (U(1) << MB) | m;
			exp = (int)e - BIAS - MB;
		}
	};
	U ma, mb, mc;
	int ea, eb, ec;
	decode(a, ma, ea);
	decode(b, mb, eb);
	decode(c, mc, ec);

	unsigned __int128 mp = (unsigned __int128)ma * mb;
	int ep = ea + eb;
	int d = ep - ec;
	/* guard bits kept below the dominant significand for rounding */
	constexpr int G = PREC + 2;
	/* largest left-shift of the product that still fits unsigned __int128 */
	constexpr int LIM = 126 - 2 * PREC;

	unsigned __int128 M;
	int base;
	bool sticky = false;
	int rsign;
	if (mc == 0) {
		/* c is zero: the result is just the rounded product */
		M = mp;
		base = ep;
		rsign = sp;
	} else if (d >= -LIM && d <= LIM) {
		/* exact alignment, no sticky; handles cancellation precisely */
		__int128 P, C;
		if (d >= 0) {
			P = (__int128)(mp << d);
			C = (__int128)mc;
			base = ec;
		} else {
			P = (__int128)mp;
			C = ((__int128)mc) << (-d);
			base = ep;
		}
		__int128 sum = (sp ? -P : P) + (sc ? -C : C);
		if (sum == 0) {
			U zs = (frm == 2) ? (sp | sc) : (sp & sc);
			return Td::get_zero(zs);
		}
		rsign = (sum < 0) ? 1 : 0;
		M = (unsigned __int128)(sum < 0 ? -sum : sum);
	} else {
		/* one term far below the other: it only perturbs the sticky bit.
		 * No cancellation is possible here (magnitudes differ by >2^LIM). */
		bool prod_dom = (d > 0);
		unsigned __int128 mhi = prod_dom ? mp : (unsigned __int128)mc;
		unsigned __int128 mlo = prod_dom ? (unsigned __int128)mc : mp;
		U shi = prod_dom ? sp : sc;
		U slo = prod_dom ? sc : sp;
		int ehi = prod_dom ? ep : ec;
		M = mhi << G;
		base = ehi - G;
		rsign = shi;
		if (mlo != 0) {
			if (slo == shi) {
				sticky = true;
			} else {
				M -= 1;
				sticky = true;
			}
		}
	}

	/* round magnitude M * 2^base (plus sticky below base) once into Td */
	int msb = 0;
	{
		unsigned __int128 t = M;
		while (t > 1) {
			t >>= 1;
			msb++;
		}
	}
	int E = base + msb; /* exponent of the leading bit */
	int lsb_exp = (E >= EMIN) ? (E - MB) : (EMIN - MB);
	int shift = lsb_exp - base;
	unsigned __int128 sig;
	uint64_t g, rs;
	if (shift <= 0) {
		sig = M << (-shift);
		g = 0;
		rs = sticky ? 1 : 0;
	} else {
		sig = M >> shift;
		g = (unsigned __int128)(M >> (shift - 1)) & 1;
		unsigned __int128 low =
			(shift >= 2) ?
				(M &
				 (((unsigned __int128)1 << (shift - 1)) - 1)) :
				0;
		rs = (low != 0 || sticky) ? 1 : 0;
	}
	uint64_t lsb = (uint64_t)(sig & 1);
	uint64_t carry = get_round_carry<uint64_t>(frm, rsign, lsb, g, rs);
	uint64_t nx = (g | rs) ? NX_FLAG : 0;
	unsigned __int128 sig2 = sig + carry;
	/* normalize a rounding carry out of the significand */
	while (sig2 >= ((unsigned __int128)1 << PREC)) {
		sig2 >>= 1;
		lsb_exp++;
	}
	int msb2 = 0;
	{
		unsigned __int128 t = sig2;
		while (t > 1) {
			t >>= 1;
			msb2++;
		}
	}
	int E2 = lsb_exp + msb2;
	/* IEEE 754-2008 7.5(a): tininess is judged on the exact value rounded to
	 * the destination precision with an UNBOUNDED exponent range, not on the
	 * delivered code (norm:ieee_std_tininess).  Below EMIN the delivered
	 * rounding uses the coarser subnormal grid, which can carry a tiny exact
	 * result up to exactly b^emin; the unbounded grid keeps it below b^emin,
	 * so that whole window still underflows.  Above EMIN both grids coincide
	 * and E2 already is the unbounded exponent. */
	bool tiny_unbounded = false;
	if (E < EMIN) {
		int lsb_u = E - MB;
		int shu = lsb_u - base;
		unsigned __int128 su;
		uint64_t gu, rsu;
		if (shu <= 0) {
			su = M << (-shu);
			gu = 0;
			rsu = sticky ? 1 : 0;
		} else {
			su = M >> shu;
			gu = (unsigned __int128)(M >> (shu - 1)) & 1;
			unsigned __int128 lowu =
				(shu >= 2) ?
					(M &
					 (((unsigned __int128)1 << (shu - 1)) -
					  1)) :
					0;
			rsu = (lowu != 0 || sticky) ? 1 : 0;
		}
		uint64_t cu = get_round_carry<uint64_t>(
			frm, rsign, (uint64_t)(su & 1), gu, rsu);
		unsigned __int128 s2u = su + cu;
		while (s2u >= ((unsigned __int128)1 << PREC)) {
			s2u >>= 1;
			lsb_u++;
		}
		int msb_u = 0;
		{
			unsigned __int128 t = s2u;
			while (t > 1) {
				t >>= 1;
				msb_u++;
			}
		}
		tiny_unbounded = (s2u == 0) || (lsb_u + msb_u < EMIN);
	}
	if (sig2 == 0) {
		flags |= nx;
		if (nx)
			flags |= UF_FLAG; /* tiny (zero) + inexact */
		return Td::get_zero(rsign);
	}
	if (E2 > EMAX) {
		flags |= OF_FLAG | NX_FLAG;
		/* overflow result depends on the rounding direction */
		if (frm == 1)
			return Td::get_max_normal(rsign);
		if (frm == 2)
			return rsign ? Td::get_inf(1) : Td::get_max_normal(0);
		if (frm == 3)
			return rsign ? Td::get_max_normal(1) : Td::get_inf(0);
		return Td::get_inf(rsign); /* RNE / RMM */
	}
	if (E2 >= EMIN) {
		/* normal: significand has PREC bits, drop the implicit lead */
		U man = (U)(sig2 - ((unsigned __int128)1 << MB));
		res.m_set_sign(rsign);
		res.m_set_exp((U)(E2 + BIAS));
		res.m_set_man(man);
		flags |= nx;
		if (nx && tiny_unbounded)
			flags |=
				UF_FLAG; /* delivered normal, still tiny unbounded */
	} else {
		/* subnormal: grid LSB at EMIN-MB, sig2 already aligned there */
		U man = (U)sig2;
		res.m_set_sign(rsign);
		res.m_set_exp(0);
		res.m_set_man(man);
		flags |= nx;
		if (nx)
			flags |= UF_FLAG; /* tiny (subnormal) + inexact */
	}
	return res;
}

namespace std
{
template <typename T, typename U> struct numeric_limits<c_check_f<T, U> > {
	static constexpr bool is_specialized = true;
	static constexpr bool is_signed = fp_traits<T>::sign_bits != 0;
	static constexpr bool is_integer = false;
	static constexpr bool is_exact = false;
	static constexpr int radix = 2;
	static constexpr int digits = fp_traits<T>::man_bits + 1; // +1 隐式位
	static constexpr int digits10 = static_cast<int>(digits * 0.30103);
	static constexpr int max_digits10 =
		static_cast<int>(digits * 0.30103 + 2);
	static constexpr bool is_iec559 =
		false; // 若严格符合 IEEE 754 可设为 true
	static constexpr bool is_bounded = true;
	static constexpr bool is_modulo = false;
	static constexpr bool traps = false;
	static constexpr bool tinyness_before = false;
	static constexpr float_round_style round_style = round_to_nearest;

	// 浮点数语义修正
	static constexpr c_check_f<T, U> lowest() noexcept
	{
		if constexpr (is_signed)
			return c_check_f<T, U>::get_max_normal(1);
		else
			return c_check_f<T, U>::get_zero(0);
	}
	static constexpr c_check_f<T, U> min() noexcept
	{
		return c_check_f<T, U>::get_min_normal(0); // 最小正规格化数
	}
	static constexpr c_check_f<T, U> max() noexcept
	{
		return c_check_f<T, U>::get_max_normal(0); // 最大正有限值
	}

	// 精度与舍入
	static constexpr c_check_f<T, U> epsilon() noexcept
	{
		// 1.0 与下一个可表示值的差：2^(-man_bits)
		c_check_f<T, U> one;
		one.m_set_sign(0);
		one.m_set_exp(fp_traits<T>::bias);
		one.m_set_man(0);

		c_check_f<T, U> eps;
		eps.m_set_sign(0);
		eps.m_set_exp(fp_traits<T>::bias - fp_traits<T>::man_bits);
		eps.m_set_man(0);
		return eps;
	}
	static constexpr c_check_f<T, U> round_error() noexcept
	{
		// 通常返回 0.5 * epsilon
		c_check_f<T, U> half_eps;
		half_eps.m_set_sign(0);
		half_eps.m_set_exp(fp_traits<T>::bias - fp_traits<T>::man_bits -
				   1);
		half_eps.m_set_man(0);
		return half_eps;
	}

	// 特殊值
	static constexpr c_check_f<T, U> infinity() noexcept
	{
		if constexpr (fp_traits<T>::has_inf)
			return c_check_f<T, U>::get_inf(0);
		else
			return c_check_f<T, U>();
	}
	static constexpr c_check_f<T, U> quiet_NaN() noexcept
	{
		if constexpr (fp_traits<T>::has_nan)
			return c_check_f<T, U>::get_qnan(0);
		else
			return c_check_f<T, U>();
	}
	static constexpr c_check_f<T, U> signaling_NaN() noexcept
	{
		if constexpr (fp_traits<T>::has_nan)
			return c_check_f<T, U>::get_snan(0);
		else
			return c_check_f<T, U>();
	}
	static constexpr c_check_f<T, U> denorm_min() noexcept
	{
		if constexpr (fp_traits<T>::has_denorm)
			return c_check_f<T, U>::get_min_denormal(0);
		else
			return min();
	}

	static constexpr bool has_infinity = fp_traits<T>::has_inf;
	static constexpr bool has_quiet_NaN = fp_traits<T>::has_nan;
	static constexpr bool has_signaling_NaN = fp_traits<T>::has_nan;
	static constexpr float_denorm_style has_denorm =
		fp_traits<T>::has_denorm ? denorm_present : denorm_absent;
	static constexpr bool has_denorm_loss = false;
};
}

/* Pack typed data into a compact bit-packed buffer with O(vl) complexity.
 * Uses a 64-bit sliding buffer to avoid undefined behavior.
 * Returns a SafeVoidPtr that manages the allocated memory. */
template <typename T>
SafeVoidPtr compact_pack_to_storage(void *data, uint64_t len)
{
	if (!data || len == 0)
		return nullptr;

	size_t elem_bits = fp_traits<typename T::value_type>::total_bits;
	size_t total_bits = elem_bits * len;
	size_t total_bytes = (total_bits + 7) / 8;
	// Add padding to avoid any off-by-one writes at the tail.
	size_t alloc_bytes = total_bytes + 16;

	void *storage_data = std::malloc(alloc_bytes);
	if (!storage_data)
		throw std::bad_alloc();
	std::memset(storage_data, 0, alloc_bytes);

	const T *typed_data = static_cast<const T *>(data);
	uint8_t *byte_ptr = static_cast<uint8_t *>(storage_data);
	// Use alloc_bytes (not total_bytes) as the hard boundary so the flush
	// loop never breaks early while bits_in_buf is still >= 64, which would
	// cause a shift-by->=64 UB on the next iteration.
	uint8_t *end_ptr = static_cast<uint8_t *>(storage_data) + alloc_bytes;

	uint64_t bit_buf = 0;
	size_t bits_in_buf = 0;

	for (size_t i = 0; i < len; ++i) {
		uint64_t val =
			static_cast<uint64_t>(typed_data[i].m_data.idata);
		if (elem_bits < 64) {
			val &= (1ULL << elem_bits) - 1;
		}

		// Flush bytes until there is room for the next element.
		// This loop must reduce bits_in_buf below (64 - elem_bits + 1)
		// before we do the shift below, otherwise the shift is UB.
		while (bits_in_buf + elem_bits > 64) {
			*byte_ptr++ = static_cast<uint8_t>(bit_buf & 0xFF);
			bit_buf >>= 8;
			bits_in_buf -= 8;
		}

		// Safe: bits_in_buf + elem_bits <= 64 is guaranteed by the loop above.
		bit_buf |= (val << bits_in_buf);
		bits_in_buf += elem_bits;

		// Drain fully-packed bytes.
		while (bits_in_buf >= 8) {
			*byte_ptr++ = static_cast<uint8_t>(bit_buf & 0xFF);
			bit_buf >>= 8;
			bits_in_buf -= 8;
		}
	}

	// Write any remaining bits (< 8) into the last byte.
	if (bits_in_buf > 0 && byte_ptr < end_ptr) {
		*byte_ptr = static_cast<uint8_t>(bit_buf & 0xFF);
	}

	return SafeVoidPtr(storage_data, [](void *p) { std::free(p); });
}

/* Unpack compact bit-packed storage data back into a typed array of T.
 * Reverses the 64-bit sliding buffer packing process.
 * Caller must provide a pre-allocated result_data buffer via SafeVoidPtr. */
template <typename T>
void compact_unpack_from_storage(const void *storage_data, uint64_t len,
				 void *result_data)
{
	if (!storage_data || len == 0 || !result_data)
		return;

	size_t elem_bits = fp_traits<typename T::value_type>::total_bits;
	size_t total_bytes = (elem_bits * len + 7) / 8;

	T *typed_result = static_cast<T *>(result_data);
	const uint8_t *byte_ptr = static_cast<const uint8_t *>(storage_data);

	uint64_t bit_buf = 0;
	size_t bits_in_buf = 0;
	size_t byte_idx = 0;

	for (size_t i = 0; i < len; ++i) {
		// Refill buffer until we have enough bits for one element
		while (bits_in_buf < elem_bits && byte_idx < total_bytes) {
			bit_buf |= (static_cast<uint64_t>(*byte_ptr++)
				    << bits_in_buf);
			bits_in_buf += 8;
			byte_idx++;
		}

		uint64_t val = bit_buf & ((1ULL << elem_bits) - 1);
		bit_buf >>= elem_bits;
		bits_in_buf -= elem_bits;

		typed_result[i].m_data.idata =
			static_cast<typename T::storage_type>(val);
	}
}
#endif
