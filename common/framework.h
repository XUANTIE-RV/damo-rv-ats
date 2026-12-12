/*
 * Copyright (c) 2026 Alibaba Group.
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef __DAMO_ARCH_TEST__
#define __DAMO_ARCH_TEST__

#include <vector>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <cstdlib>
#include <cstring>
#include <numeric>
#include <algorithm>
#include <sstream>
#include <random>
#include <string>
#include <fstream>
#include <filesystem>
#include <typeinfo>
#include <type_traits>
#include <typeindex>
#include <limits>
#include <sched.h>

#include <unistd.h>
#include <signal.h>
#include <sys/mman.h>
#include <ucontext.h>

#include "../thirdparty/json.hpp"
#include "../thirdparty/argparse.hpp"

/* The baremetal artifact generator (baremetal_gen.h) is vector-centric: it emits
 * a "zero all vector registers" + vsetvli/vxrm prologue and records the golden
 * result as a *vector* register that the baremetal side reads back with vse8.v.
 * Only layers that can produce such an artifact include the generator and opt in
 * by defining DAMO_BAREMETAL_GEN before including this header (vector_common.h
 * does).  Every other layer has no channel for a GPR or other non-vector
 * destination and must reject --baremetal at its init entry instead.  The
 * baremetal_mode flag itself always exists, so the option is parsed uniformly
 * and the rejection stays explicit. */
#ifndef DAMO_BAREMETAL_GEN
#define DAMO_BAREMETAL_GEN 0
#endif

#if DAMO_BAREMETAL_GEN
#include "baremetal_gen.h"
#endif

using json = nlohmann::json;

enum LOGLEVEL {
	LOG_NONE = 0,
	LOG_ERROR,
	LOG_WARN,
	LOG_INFO,
	LOG_DETAIL,
	LOG_VERBOSE,
	LOG_DEBUG
};

LOGLEVEL global_log_level = LOG_ERROR;

const std::unordered_map<std::string, LOGLEVEL> log_level_map = {
	{ "NONE", LOG_NONE },	  { "ERROR", LOG_ERROR },
	{ "WARN", LOG_WARN },	  { "INFO", LOG_INFO },
	{ "DETAIL", LOG_DETAIL }, { "VERBOSE", LOG_VERBOSE },
	{ "DEBUG", LOG_DEBUG }
};

// vm value to name mapping
const char *vm_str(uint8_t vm)
{
	switch (vm) {
	case 0:
		return "Masked, Selected active";
	case 1:
		return "Unmasked, All active";
	default:
		return "unknown";
	}
}

LOGLEVEL get_log_level()
{
	return global_log_level;
}

bool set_log_level(const std::string &level)
{
	if (log_level_map.find(level) != log_level_map.end()) {
		global_log_level = log_level_map.at(level);
		return true;
	}
	return false;
}

#define _LOG_HEADER(level_stream, level_name) \
	level_stream << "[" #level_name "] " << std::flush

/* Failure counter behind ERROR: every ERROR emission is a test failure, and
 * end_program() turns a non-zero total into exit(1). Wrappers that report
 * failures outside ERROR (e.g. a harness self-check that counts them through
 * its own printf-based summary)
 * fold their count in via add_framework_failures(). Test-case mains all
 * `return 0` unconditionally and every Makefile judges pass/fail by exit code,
 * so this counter is what makes an error actually fail the run. */
uint64_t global_error_cnt = 0;

/* Sink for an ERROR message when the log level is below LOG_ERROR
 * (--log-level NONE): the text is dropped but the failure is still counted, so
 * silencing the log can never hide a failing run. */
std::ostream &error_sink()
{
	static std::ostringstream sink;
	sink.str("");
	sink.clear();
	return sink;
}

std::ostream &error_stream(const char *file, int line)
{
	global_error_cnt++;
	if (get_log_level() >= LOG_ERROR) {
		/* Force decimal for the prefix, then put the caller's flags back.
		 * A std::hex left set by an earlier message - this header, a category
		 * layer, or a test case - would otherwise make __LINE__ print in hex,
		 * so "framework.h:432" shows up as "framework.h:1b0" and sends whoever
		 * debugs it to a line that does not exist.  Restoring the saved flags
		 * keeps the message payload formatting exactly as the caller wrote it. */
		std::ios_base::fmtflags saved = std::cerr.flags();
		std::cerr << std::dec << "[ERROR] " << file << ":" << line
			  << " " << std::flush;
		std::cerr.flags(saved);
		return std::cerr;
	}
	return error_sink();
}

/* Fold a wrapper-owned failure count into the process verdict. */
void add_framework_failures(uint64_t n)
{
	global_error_cnt += n;
}

#define IF_LOG_LEVEL_ENABLED(level_value) if (get_log_level() >= (level_value))

/* NOTE: ERROR is a function call (not an `if`), so `if (x) ERROR << ...; else
 * ...;` no longer has a dangling-else hazard, and the failure is counted even
 * when the message itself is suppressed by the log level. */
#define ERROR error_stream(__FILE__, __LINE__)
#define WARN IF_LOG_LEVEL_ENABLED(LOG_WARN) _LOG_HEADER(std::cout, WARN)
#define INFO IF_LOG_LEVEL_ENABLED(LOG_INFO) _LOG_HEADER(std::cout, INFO)
#define DETAIL IF_LOG_LEVEL_ENABLED(LOG_DETAIL) _LOG_HEADER(std::cout, DETAIL)
#define VERBOSE \
	IF_LOG_LEVEL_ENABLED(LOG_VERBOSE) _LOG_HEADER(std::cout, VERBOSE)
#define DEBUG                           \
	IF_LOG_LEVEL_ENABLED(LOG_DEBUG) \
	(_LOG_HEADER(std::cout, DEBUG) << "(" << __func__ << ") ")

#define CSR_STR(s) _CSR_STR(s)
#define _CSR_STR(s) #s

#if __riscv_xlen == 64
#define CSRR(csr)                                             \
	({                                                    \
		uint64_t _temp;                               \
		asm volatile("csrr  %0, " CSR_STR(csr) "\n\r" \
			     : "=r"(_temp)::"memory");        \
		_temp;                                        \
	})
#else
#define CSRR(csr)                                             \
	({                                                    \
		uint32_t _temp;                               \
		asm volatile("csrr  %0, " CSR_STR(csr) "\n\r" \
			     : "=r"(_temp)::"memory");        \
		_temp;                                        \
	})
#endif

#define CSRW(csr, rs) \
	asm volatile("csrw  " CSR_STR(csr) ", %0\n\r" ::"rK"(rs) : "memory")
#define CSRS(csr, rs) \
	asm volatile("csrs  " CSR_STR(csr) ", %0\n\r" ::"rK"(rs) : "memory")
#define CSRC(csr, rs) \
	asm volatile("csrc  " CSR_STR(csr) ", %0\n\r" ::"rK"(rs) : "memory")

#define get_bit(x, num) ((x & (1ull << (num))) >> (num))

/* Low n bits of an unsigned type.  Shifting a 1 by the full width of the type
 * is undefined, and at runtime the shift count is taken modulo the width, so a
 * full-width mask used to collapse to 0 on builds that emitted the shift while
 * builds that folded it away gave all-ones: the same source produced two
 * different answers depending on compiler and optimisation level.  Saturate
 * instead, and keep the result a compile-time constant whenever n is one. */
template <typename U> constexpr U low_mask(int n)
{
	if (n <= 0)
		return 0;
	if (n >= (int)(sizeof(U) * 8))
		return static_cast<U>(~static_cast<U>(0));
	return (U)(((U)1 << n) - (U)1);
}

/* Mask of bits [num:0], well defined for every num. */
#define mask_bits(num) (low_mask<uint64_t>((num) + 1))

#define get_bits_range(x, i, j) (((x) >> (j)) & (mask_bits((i) - (j))))

inline bool starts_with(const std::string &str, const std::string &prefix)
{
	if (prefix.size() > str.size())
		return false;
	return str.compare(0, prefix.size(), prefix) == 0;
}

struct c_cfg;
/* How many iterations the legality model judged illegal.  Bumped exactly once
 * per iteration by print_illegal_status(), which every test case's
 * check_illegal() calls, and reported by end_program(). */
uint64_t illegal_counter;

namespace nlohmann
{
template <> struct adl_serializer<c_cfg> {
	static void from_json(const json &j, c_cfg &cfg);
	static void to_json(json &j, const c_cfg &cfg);
};
}

struct c_cfg {
	std::map<std::string, uint64_t> CSR;
	std::map<std::string, std::vector<uint64_t> > DATA;
	/* 32-bit instruction word (damo's default).  Extensions whose words are
	 * wider carry the full word in INST64 below and leave this at 0. */
	std::uint32_t INST = 0;
	/* Full instruction word, for encodings wider than 32 bits: such a layer
	 * carries the complete word here and leaves INST above at 0.  Serialized
	 * only when non-zero, so test sets that never set it keep byte-identical
	 * .data artifacts. */
	uint64_t INST64 = 0;
	std::string DESC;

	/* Deserialize a c_cfg instance from a JSON object.
	 * Parses CSR map, DATA map, INST encoding, and DESC fields. */
	static c_cfg from_json(const json &j)
	{
		c_cfg cfg;

		if (j.contains("CSR") && j["CSR"].is_object()) {
			for (auto &[key, value] : j["CSR"].items()) {
				const std::string &hex_str =
					value.get<std::string>();
				cfg.CSR[key] = parse_value(hex_str);
			}
		}

		if (j.contains("DATA") && j["DATA"].is_object()) {
			for (auto &[key, value] : j["DATA"].items()) {
				std::vector<uint64_t> elements;
				for (auto &element : value) {
					std::string hex_str =
						element.get<std::string>();
					elements.push_back(
						parse_value(hex_str));
				}
				cfg.DATA[key] = std::move(elements);
			}
		}

		if (j.contains("INST")) {
			cfg.INST = parse_value(j["INST"].get<std::string>());
		}

		if (j.contains("INST64")) {
			cfg.INST64 =
				parse_value(j["INST64"].get<std::string>());
		}

		if (j.contains("DESC")) {
			cfg.DESC = j["DESC"].get<std::string>();
		}

		return cfg;
	}

	/* Serialize a c_cfg instance into a JSON object.
	 * Converts CSR/DATA values to hex strings. */
	static json to_json(const c_cfg &cfg)
	{
		json j;

		json csr_obj;
		for (const auto &[key, value] : cfg.CSR) {
			csr_obj[key] = fmt_hex(value);
		}
		j["CSR"] = csr_obj;

		json data_obj;
		for (const auto &[key, value] : cfg.DATA) {
			json arr = json::array();
			for (uint64_t val : value) {
				arr.push_back(fmt_hex(val));
			}
			data_obj[key] = arr;
		}
		j["DATA"] = data_obj;

		j["INST"] = fmt_hex(cfg.INST);

		if (cfg.INST64)
			j["INST64"] = fmt_hex(cfg.INST64);

		j["DESC"] = cfg.DESC;

		return j;
	}

	/* Parse a numeric string supporting binary (0b), hex (0x), and decimal formats. */
	static uint64_t parse_value(const std::string &str)
	{
		if (starts_with(str, "0b") || starts_with(str, "0B")) {
			return std::stoull(str.substr(2), nullptr, 2);
		} else if (starts_with(str, "0x") || starts_with(str, "0X")) {
			return std::stoull(str, nullptr, 16);
		} else {
			return std::stoull(str, nullptr, 10);
		}
	}

	/* Format a uint64_t value as a "0x" prefixed hex string. */
	static std::string fmt_hex(uint64_t value)
	{
		std::stringstream ss;
		ss << "0x" << std::hex << value;
		return ss.str();
	}

	/* Load a vector of c_cfg instances from a JSON file. */
	static std::vector<c_cfg> from_json_file(const std::string &filename)
	{
		INFO << "get c_cfg from json file... \n";
		std::ifstream file(filename);
		if (!file.is_open()) {
			ERROR << "Failed to read JSON file: " << filename
			      << std::endl;
			exit(EXIT_FAILURE);
		}

		try {
			json j;
			file >> j;
			return j.get<std::vector<c_cfg> >();
		} catch (const std::exception &e) {
			ERROR << "Failed to parse JSON file: "
			      << std::string(e.what()) << std::endl;
			exit(EXIT_FAILURE);
		}
	}

	/* Save a vector of c_cfg instances to a JSON file with pretty-print. */
	static void to_json_file(const std::string &filename,
				 const std::vector<c_cfg> &configs)
	{
		INFO << "Saving c_cfg to JSON file...\n";
		json j = configs;

		std::ofstream file(filename);

		if (!file.is_open()) {
			ERROR << "Failed to open JSON file: " << filename
			      << std::endl;
			exit(EXIT_FAILURE);
		}

		file << j.dump(2) << std::endl;
		if (file.fail()) {
			ERROR << "Failed to write to JSON file: " << filename
			      << std::endl;
			exit(EXIT_FAILURE);
		}
	}
};

namespace nlohmann
{
inline void adl_serializer<c_cfg>::from_json(const json &j, c_cfg &cfg)
{
	cfg = c_cfg::from_json(j);
}

inline void adl_serializer<c_cfg>::to_json(json &j, const c_cfg &cfg)
{
	j = c_cfg::to_json(cfg);
}
}

enum class RegClass { NotReg, Vector, Float, Int, Csr };

struct InstField {
	int front_pos;
	int rear_pos;
	uint64_t default_val;
	bool is_fix;
	RegClass reg_class;
	std::string DESC;

	constexpr int width() const
	{
		return front_pos - rear_pos + 1;
	}

	InstField(int fp, int rp, uint64_t dv, bool fix, RegClass rc,
		  const std::string &desc)
		: front_pos(fp)
		, rear_pos(rp)
		, default_val(dv)
		, is_fix(fix)
		, reg_class(rc)
		, DESC(desc)
	{
	}
};

std::vector<c_cfg> global_cfg;

struct c_flag {
	uint32_t illegal;
	uint32_t check_illegal_error;
};
c_flag *global_flag_ptr = nullptr;

int global_signal_cnt = 0;

/* SIGILL signal handler: captures illegal instruction exceptions,
 * logs the faulting PC and instruction encoding, and advances PC by 4
 * to skip the illegal instruction and continue execution. */
void signal_handler(int signal_number, siginfo_t *si, void *uc)
{
	global_signal_cnt = 1;

	unsigned long pc = ((ucontext_t *)uc)->uc_mcontext.__gregs[0];
	uint32_t inst = *(uint32_t *)pc;
	INFO << "Illegal instruction detected at PC 0x" << std::hex << pc
	     << ", encoding 0x" << inst << std::dec << std::endl;

	if (global_flag_ptr && !global_flag_ptr->illegal) {
		ERROR << "Unexpected illegal instruction signal\n";
		global_flag_ptr->check_illegal_error = 1;
	}
	((ucontext_t *)uc)->uc_mcontext.__gregs[0] += 4;
}

/* Register the SIGILL signal handler for illegal instruction detection. */
void set_signal_handler()
{
	struct sigaction sa;

	sa.sa_sigaction = signal_handler;
	sigemptyset(&sa.sa_mask);
	sa.sa_flags = SA_SIGINFO;

	if (sigaction(SIGILL, &sa, NULL) == -1) {
		throw std::runtime_error("Failed to set signal handler");
	}
}

/* Verify that an expected SIGILL signal was raised for an illegal instruction.
 * If the instruction was marked illegal but no signal was received, flag an error. */
void check_if_sigill()
{
	INFO << "Checking for expected SIGILL signal...\n";
	if (global_flag_ptr && global_flag_ptr->illegal) {
		if (global_signal_cnt == 0) {
			ERROR << "Expected SIGILL signal was not raised\n";
			global_flag_ptr->check_illegal_error = 1;
		}
		global_flag_ptr->illegal = 0;
	}
	global_signal_cnt = 0;
}

bool random_mode = true;
int run_times = 1000;
unsigned long seed = 0;
bool record_mode = false;
bool early_stop = false;
bool baremetal_mode = false;
/* Vector register file initialization mode (--vreg-init): zero|ones|none. */
std::string vreg_init_mode = "zero";
/* Vector start-index generation policy, fixed at compile time by
 * VSTART_MODE_DEFAULT: "random" (default) draws vstart over [0, VLMAX-1] in
 * m_rand(); "zero" pins vstart=0.  Pinning focuses stimulus on the legal
 * execution path for implementations that trap on non-zero vstart (permitted
 * by SPEC norm:vstart_vtype_dep); loads/stores accept non-zero vstart and keep
 * "random".  A test set bakes in its default via CXXFLAGS (vector.int /
 * vector.float define VSTART_MODE_DEFAULT to "zero"). */
#ifndef VSTART_MODE_DEFAULT
#define VSTART_MODE_DEFAULT "random"
#endif
std::string vstart_mode = VSTART_MODE_DEFAULT;

argparse::ArgumentParser parser("damo-rv-ats");
std::mt19937_64 global_rng;
std::fstream dataFile;
std::ofstream outFile;
std::string filename;
std::string datafile;
std::string outfile;

/* Initialize the test program: parse command-line arguments (log level, runtime,
 * seed, record mode, illegal percent, etc.), set up the random engine, load
 * data file if in fixed mode, and register the SIGILL signal handler. */
void init_program(int argc, char *argv[])
{
	std::cout << "Starting testcase: " << filename << std::endl;
	INFO << "Initializing program...\n";

	parser.add_argument("--log-level", "-l")
		.default_value(std::string("ERROR"))
		.help("Set log level: NONE, ERROR, WARN, INFO, DETAIL, VERBOSE, DEBUG")
		.action([](const std::string &value) {
			std::string upper_value = value;
			std::transform(upper_value.begin(), upper_value.end(),
				       upper_value.begin(), ::toupper);
			if (!set_log_level(upper_value)) {
				std::cerr << "Invalid log level: " << value
					  << "\n";
				std::exit(1);
			}
			return value;
		});

	parser.add_argument("--runtime", "-r")
		.help("Number of iterations. In data mode without this flag, all cases are executed")
		.default_value(1000)
		.scan<'i', int>();
	parser.add_argument("--early-stop", "-e")
		.help("Stop Early on first error. Default is print ERROR without stopping")
		.default_value(false)
		.implicit_value(true);
	parser.add_argument("--seed", "-s")
		.help("Fix random seed for reproducibility")
		.default_value(0UL)
		.scan<'u', unsigned long>();
	parser.add_argument("--record")
		.help("Record execution trace into data file")
		.default_value(false)
		.implicit_value(true);
	parser.add_argument("--data")
		.help("Switch to Fixed mode (default is Fuzzing mode). Read instruction form data file")
		.default_value(false)
		.implicit_value(true);
	parser.add_argument("--baremetal")
		.help("Generate baremetal assembly code (.baremetal.S and .baremetal.ld) alongside data file")
		.default_value(false)
		.implicit_value(true);
	parser.add_argument("--vreg-init")
		.default_value(std::string("zero"))
		.help("Vector register file init: zero (all-0), ones (all-1), none (skip)")
		.action([](const std::string &value) {
			if (value != "zero" && value != "ones" &&
			    value != "none") {
				std::cerr << "Invalid --vreg-init: " << value
					  << " (use zero|ones|none)\n";
				std::exit(1);
			}
			return value;
		});

	try {
		parser.parse_args(argc, argv);
	} catch (const std::exception &err) {
		ERROR << "Failed to parse arguments: " << err.what()
		      << std::endl;
		exit(EXIT_FAILURE);
	}

	run_times = parser.get<int>("--runtime");
	seed = parser.get<unsigned long>("--seed");
	record_mode = parser.get<bool>("--record");
	early_stop = parser.get<bool>("--early-stop");
	random_mode = !parser.get<bool>("--data");
	baremetal_mode = parser.get<bool>("--baremetal");
	vreg_init_mode = parser.get<std::string>("--vreg-init");

	INFO << "Random mode: " << random_mode << std::endl;
	INFO << "Number of iterations: " << run_times << std::endl;
	INFO << "Record mode: " << record_mode << std::endl;
	INFO << "Early stop: " << early_stop << std::endl;
	INFO << "Vreg init mode: " << vreg_init_mode << std::endl;
	INFO << "Vstart mode: " << vstart_mode << std::endl;

	seed = seed ? seed : std::random_device{}();
	INFO << "Random seed: " << seed << std::endl;

	global_rng = std::mt19937_64(seed);

	if (!random_mode) {
		global_cfg = c_cfg::from_json_file(datafile);

		/* In data replay mode, adjust run_times based on actual data size:
		 * - If --runtime was not explicitly specified, run all cases in the data file
		 * - If --runtime was explicitly specified, run the minimum of runtime and data size */
		if (!parser.is_used("--runtime")) {
			run_times = static_cast<int>(global_cfg.size());
		} else {
			run_times = std::min(
				run_times, static_cast<int>(global_cfg.size()));
		}
		INFO << "Data mode: adjusted iterations to " << run_times
		     << " (data file contains " << global_cfg.size()
		     << " cases)" << std::endl;
	}

	/* Initialize baremetal generator (vector-pattern layers only; see the
	 * DAMO_BAREMETAL_GEN note above - every other layer rejects the flag). */
#if DAMO_BAREMETAL_GEN
	if (baremetal_mode) {
		global_baremetal_gen.set_enabled(true);
		global_baremetal_gen.set_test_name(filename);
		/* Baremetal mode implies record mode */
		record_mode = true;
	}
#endif

	set_signal_handler();
}

/* Generate a uniformly distributed random value of the specified integral type T. */
template <typename T> T get_rand()
{
	if constexpr (std::is_integral_v<T>) {
		std::uniform_int_distribution<T> dist;
		return dist(global_rng);
	} else if constexpr (!std::is_fundamental_v<T>) {
		return T::get_class_rand();
	} else {
		throw std::runtime_error("Unsupported type in get_rand<T>");
	}
}

/* Generate a random value within [minm, maxm] with boundary bias:
 * 10% chance to return minm, 10% chance to return maxm, 80% uniform random.
 * This helps stress-test edge cases at boundary values. */
template <typename T>
T get_rand_bound(T minm = std::numeric_limits<T>::min(),
		 T maxm = std::numeric_limits<T>::max())
{
	if constexpr (!std::is_fundamental_v<T>) {
		return T::get_class_rand_bound(minm, maxm);
	}
	if (minm > maxm) {
		std::swap(minm, maxm);
	}

	std::uniform_int_distribution<int> choice(0, 9);

	int behavior = choice(global_rng);

	switch (behavior) {
	case 0:
		return minm;
	case 1:
		return maxm;
	default: {
		if constexpr (std::is_integral_v<T>) {
			std::uniform_int_distribution<T> dist(minm, maxm);
			return dist(global_rng);
		} else if constexpr (std::is_floating_point_v<T>) {
			std::uniform_real_distribution<T> dist(minm, maxm);
			return dist(global_rng);
		} else {
			return static_cast<T>(
				(static_cast<uint64_t>(global_rng()) %
				 (static_cast<uint64_t>(maxm - minm + 1))) +
				minm);
		}
	}
	}
}

/* Randomly generate a 32-bit RISC-V instruction encoding from the given field
 * definitions. Fixed fields use their default values; register and other fields
 * are randomized. Handles 16-bit compressed instruction padding (C.NOP). */
uint32_t get_inst(const std::vector<InstField> &fields)
{
	uint32_t inst = 0;
	bool is_16bit_inst = true;
	INFO << "Randomizing Vector Instruction Fileds..." << std::endl;

	for (const auto &f : fields) {
		uint64_t val = 0;

		if (f.is_fix) {
			val = f.default_val;
		} else if (f.reg_class == RegClass::Vector ||
			   f.reg_class == RegClass::Float ||
			   f.reg_class == RegClass::Csr) {
			uint64_t bits = f.width();
			val = get_rand_bound<uint64_t>() &
			      low_mask<uint64_t>(bits);
		} else if (f.reg_class == RegClass::Int) {
			val = get_rand_bound<uint64_t>(
				8,
				27); //x0-x4 is reserved for special registers
		} else {
			uint64_t bits = f.width();
			val = get_rand_bound<uint64_t>() &
			      low_mask<uint64_t>(bits);
		}
		inst |= static_cast<uint32_t>(val << f.rear_pos);

		if (f.front_pos > 15) {
			is_16bit_inst = false;
		}

		if (f.DESC == "funct6" || f.DESC == "funct3" ||
		    f.DESC == "opcode") {
			// funct6 , funct3 , opcode though generate randomly, but never used these value
		} else if (f.DESC == "vm") {
			INFO << "- " << f.DESC << " = 0x" << std::hex << val
			     << std::dec << " (" << val << ") " << vm_str(val)
			     << std::endl;
		} else {
			INFO << "- " << f.DESC << " = 0x" << std::hex << val
			     << std::dec << " (" << val << ") " << std::endl;
		}
	}

	if (is_16bit_inst && inst != 0) {
		INFO << "inst is 16bit inst,generate c.nop" << std::endl;
		uint32_t c_nop_high = 0x0001u << 16;
		inst = c_nop_high | inst;
	} else if (is_16bit_inst && inst == 0) {
		INFO << "Emitting pure C.NOP (0x0001)" << std::endl;
		inst = 0x0001U | (0x0001U << 16);
	}

	INFO << "- Instruction : 0x" << std::hex << inst << std::dec
	     << std::endl;
	return inst;
}

/* Finalize the test program: print summary statistics (illegal count, iterations),
 * save recorded data to JSON file if in record mode, close the data file, and
 * enforce the process exit code from the global ERROR count.
 *
 * This is the single choke point every test-case main() passes through, and those
 * mains all `return 0` afterwards, so a run that reported any ERROR has to be
 * terminated with a non-zero code here -- otherwise the Makefile / summarize.sh
 * pass-fail accounting silently counts a failing case as passed. */
void end_program(int it)
{
	/* Keep this line byte-identical to the historical format: the remote
	 * runner's summarize.sh greps "expect illegal: N" / "iterations: N" out
	 * of it, and its anomaly scan matches any line containing "error". */
	std::cout << "Finalizing program (expect illegal: " << illegal_counter
		  << ", iterations: " << it << ", "
		  << (100 * illegal_counter / (uint64_t)it) << "% ) ..."
		  << std::endl;

	if (random_mode && record_mode) {
		c_cfg::to_json_file(datafile, global_cfg);
	}
#if DAMO_BAREMETAL_GEN
	if (baremetal_mode) {
		global_baremetal_gen.generate(filename);
	}
#endif
	dataFile.close();

	if (global_error_cnt) {
		/* Plain cerr, not ERROR: the verdict line must not inflate the
		 * count it is reporting. Flush everything first so the captured
		 * log stays complete even though we terminate here. */
		std::cerr << "[ERROR] run FAILED: " << global_error_cnt
			  << " error(s) detected" << std::endl;
		std::cout.flush();
		std::cerr.flush();
		std::fflush(nullptr);
		std::exit(1);
	}
}

using SafeVoidPtr = std::shared_ptr<void>;
/* Allocate a zero-initialized aligned buffer for 'count' elements of type T.
 * Returns a shared_ptr with a custom deleter for safe automatic deallocation. */
template <typename T> SafeVoidPtr make_zero_buffer(size_t count)
{
	if (count == 0)
		return nullptr;
	void *raw = malloc(sizeof(T) * count);
	if (!raw)
		throw std::bad_alloc();
	std::memset(raw, 0, sizeof(T) * count);
	return SafeVoidPtr(raw, [](void *p) { std::free(p); });
}

template <typename T> uint64_t save_to_uint64(T val)
{
	if constexpr (!std::is_fundamental_v<T>) {
		return T::save_class_to_uint64(val);
	} else {
		return static_cast<uint64_t>(val);
	}
}

template <typename T> T load_from_uint64(uint64_t val)
{
	if constexpr (!std::is_fundamental_v<T>) {
		return T::load_class_from_uint64(val);
	} else {
		return static_cast<T>(val);
	}
}

struct c_data {
	std::map<std::string, uint64_t> map_reg_index;

	std::map<std::string, std::vector<uint64_t> > map_reg_value;
	std::map<std::string, SafeVoidPtr> map_reg_typed_value;

	std::map<std::string, std::vector<uint64_t> > map_preinst_reg_value;
	std::map<std::string, SafeVoidPtr> map_preinst_typed_value;

	std::map<std::string, std::vector<uint64_t> > map_afterinst_reg_value;
	std::map<std::string, SafeVoidPtr> map_afterinst_typed_value;

	std::map<std::string, std::vector<uint64_t> > map_selfcheck_reg_value;
	std::map<std::string, SafeVoidPtr> map_selfcheck_typed_value;

	void set_value_from_cfg(const c_cfg &cfg)
	{
		INFO << "Loading c_data values from c_cfg...\n";
		for (auto &[key, value] : cfg.DATA) {
			map_reg_value[key] = value;
		}
	}

	void set_value_to_cfg(c_cfg &cfg)
	{
		INFO << "Saving c_data values to c_cfg...\n";
		for (auto &[key, value] : map_reg_value) {
			cfg.DATA[key] = value;
		}
	}

	/* Extract each instruction field value from the 32-bit encoding
	 * and store them in the register index map (map_reg_index). */
	void set_value_from_inst(std::vector<InstField> inst_field,
				 uint32_t inst)
	{
		for (auto f : inst_field) {
			map_reg_index[f.DESC] =
				get_bits_range(inst, f.front_pos, f.rear_pos);
		}
	}

	/* Build a descriptive string of all instruction fields and their values
	 * extracted from the given 32-bit instruction encoding. */
	std::string get_DESC_from_inst(std::vector<InstField> inst_field,
				       uint32_t inst)
	{
		std::stringstream ss;
		for (auto f : inst_field) {
			ss << f.DESC << "="
			   << get_bits_range(inst, f.front_pos, f.rear_pos)
			   << ",";
		}
		return ss.str();
	}

	/* Generate 'count' random values of type T and store them as the
	 * test data for the specified register in map_reg_value. */
	template <typename T>
	void register_type_with_random(const std::string &reg_name,
				       size_t count)
	{
		INFO << "Randomizing " << reg_name << " data with " << std::dec
		     << count << " elements..." << std::endl;
		std::vector<uint64_t> raw_values;
		raw_values.reserve(count);

		for (size_t i = 0; i < count; ++i) {
			T val = get_rand<T>();
			raw_values.push_back(save_to_uint64<T>(val));
		}

		map_reg_value[reg_name] = std::move(raw_values);
	}

	/* Generate 'count' random values of type T within [min_val, max_val]
	 * and store them as the test data for the specified register. */
	template <typename T>
	void register_type_with_bounded_random(const std::string &reg_name,
					       T min_val, T max_val,
					       size_t count)
	{
		INFO << "Randomizing " << reg_name << std::dec
		     << " data with bounded range [" << min_val << ", "
		     << max_val << "], " << count << " elements" << std::endl;
		std::vector<uint64_t> raw_values;
		raw_values.reserve(count);

		for (size_t i = 0; i < count; ++i) {
			T val = get_rand_bound<T>(min_val, max_val);
			raw_values.push_back(save_to_uint64<T>(val));
		}

		map_reg_value[reg_name] = std::move(raw_values);
	}

	/* Convert a typed memory buffer (SafeVoidPtr) into a common uint64_t vector
	 * representation for uniform storage and comparison. */
	template <typename T>
	static std::vector<uint64_t> process_to_common(const SafeVoidPtr &ptr,
						       size_t len)
	{
		if (!ptr || len == 0)
			return {};
		const T *p = static_cast<const T *>(ptr.get());
		std::vector<uint64_t> result;
		result.reserve(len);
		for (size_t i = 0; i < len; ++i) {
			result.push_back(save_to_uint64<T>(p[i]));
		}
		return result;
	}

	/* Convert a common uint64_t vector back into a typed, aligned memory buffer
	 * (SafeVoidPtr) for use in instruction execution. */
	template <typename T>
	static SafeVoidPtr
	process_from_common(const std::vector<uint64_t> &data)
	{
		if (data.empty())
			return nullptr;

		size_t bytes = data.size() * sizeof(T);
		// aligned_alloc requires size to be a multiple of alignment.
		// Round up bytes to the nearest multiple of align to satisfy this.
		size_t align = (alignof(T) < 16) ? 16 : alignof(T);
		size_t aligned_bytes = (bytes + align - 1) / align * align;

		void *raw = std::aligned_alloc(align, aligned_bytes);
		if (!raw)
			throw std::bad_alloc();
		std::memset(raw, 0, aligned_bytes);
		for (size_t i = 0; i < data.size(); ++i) {
			static_cast<T *>(raw)[i] = load_from_uint64<T>(data[i]);
		}

		return SafeVoidPtr(raw, [](void *p) { std::free(p); });
	}
};

void to_json(json &j, const c_data &data)
{
	j = { { "map_reg_index", data.map_reg_index },
	      { "map_reg_value", data.map_reg_value },
	      { "map_preinst_reg_value", data.map_preinst_reg_value },
	      { "map_afterinst_reg_value", data.map_afterinst_reg_value },
	      { "map_selfcheck_reg_value", data.map_selfcheck_reg_value } };
}

/* Save a single register's pre-instruction typed value into the common
 * uint64_t vector format. Skips if the register is not found or if
 * the mask register (vm) is in unmasked mode. */
template <typename T>
void save_single_preinst_value_to_common(c_data &cur_data,
					 std::string &reg_name, uint64_t len)
{
	if (cur_data.map_reg_index.find(reg_name) ==
	    cur_data.map_reg_index.end()) {
		INFO << "Pre-instruction value not found for register: "
		     << reg_name << ", skipping\n";
		return;
	}

	if (reg_name == "vm" && cur_data.map_reg_index["vm"]) {
		INFO << "Mask register " << reg_name
		     << " is unmasked, skipping pre-instruction save\n";
		return;
	}

	cur_data.map_preinst_reg_value[reg_name] = c_data::process_to_common<T>(
		cur_data.map_preinst_typed_value[reg_name], len);
}

/* Recursively save multiple registers' pre-instruction values to common format.
 * Each type in the template parameter pack corresponds to one register. */
template <typename T, typename... Rest>
void save_multi_preinst_value_to_common(c_data &cur_data,
					std::vector<std::string> reg_names,
					std::vector<uint64_t> lens)
{
	if (reg_names.size() != lens.size()) {
		throw std::runtime_error(
			"Mismatched sizes: reg_names and lens must have the same length");
	}

	save_single_preinst_value_to_common<T>(cur_data, *reg_names.begin(),
					       *lens.begin());

	auto reg_names_rest = std::vector<std::string>(reg_names.begin() + 1,
						       reg_names.end());
	auto lens_rest = std::vector<uint64_t>(lens.begin() + 1, lens.end());

	if constexpr (sizeof...(Rest) > 0) {
		save_multi_preinst_value_to_common<Rest...>(
			cur_data, reg_names_rest, lens_rest);
	}
}

/* Sign-extend a value of the given bit width to a full 64-bit integer.
 * Uses arithmetic shift to propagate the sign bit. */
inline int64_t sign_extend(int64_t val, int width)
{
	int64_t shift = 64 - width;
	return (val << shift) >> shift;
}

/* Increment the global illegal instruction counter and log the legality status. */
void inline print_illegal_status(int illegal)
{
	illegal_counter += illegal;
	INFO << "Checking illegal instruction... "
	     << (illegal ? "illegal" : "legal") << std::endl;
}

void inline print_runtime_iteration(int it)
{
	INFO << "----------------"
	     << " Begin of per instruction test "
	     << "----------------" << std::endl;
	INFO << "Current run times: " << std::dec << it << std::endl;
}

void inline print_runtime_iteration_end(void)
{
	INFO << "----------------"
	     << "  End of per instruction test  "
	     << "----------------" << std::endl;
}

/* Compare a single register's post-instruction value against the golden model
 * (selfcheck) result element by element. On mismatch, logs pre-instruction
 * values and the differing elements for debugging. Returns 1 on error. */
template <typename T>
int check_single_error(c_data &cur_data, std::string reg_name, uint64_t len)
{
	if (cur_data.map_afterinst_typed_value.find(reg_name) ==
		    cur_data.map_afterinst_typed_value.end() ||
	    cur_data.map_selfcheck_typed_value.find(reg_name) ==
		    cur_data.map_selfcheck_typed_value.end()) {
		/* This is a harness error, not an informational skip: the caller
		* asked to verify a register that has no after-instruction or no
		* golden data, so the assertion never ran. Reported through ERROR
		* (it used to be INFO) so it is counted into the exit code --
		* otherwise a misspelled key, or a key colliding with an
		* instruction-field name, silently turns the check into a no-op
		* and the case still exits 0. */
		ERROR << "check_single_error: " << reg_name
		      << " not found in afterinst or selfcheck data\n";
		return 1;
	}

	cur_data.map_afterinst_reg_value[reg_name] =
		c_data::process_to_common<T>(
			cur_data.map_afterinst_typed_value[reg_name], len);

	cur_data.map_selfcheck_reg_value[reg_name] =
		c_data::process_to_common<T>(
			cur_data.map_selfcheck_typed_value[reg_name], len);

	/* Record selfcheck result for baremetal verification. */
#if DAMO_BAREMETAL_GEN
	if (global_baremetal_gen.is_enabled()) {
		void *data = cur_data.map_selfcheck_typed_value[reg_name].get();
		size_t data_size = sizeof(T) * len;

		if (cur_data.map_reg_index.find(reg_name) !=
		    cur_data.map_reg_index.end()) {
			/* Vector register result: store vd via vse8.v */
			uint32_t vreg = cur_data.map_reg_index[reg_name];
			global_baremetal_gen.append_expected_to_last(vreg, data,
								     data_size);
		} else {
			/* Memory result (e.g. "mem_result" from store
			 * instructions): compare the mem_op buffer directly. */
			global_baremetal_gen.append_mem_expected_to_last(
				data, data_size);
		}
	}
#endif

	int has_error = 0;
	int is_error = 0;
	auto afterinst_value = cur_data.map_afterinst_reg_value[reg_name];
	auto selfcheck_value = cur_data.map_selfcheck_reg_value[reg_name];

	for (int i = 0; i < afterinst_value.size(); i++) {
		is_error = afterinst_value[i] != selfcheck_value[i];

		for (auto &[preinst_key, preinst_value] :
		     cur_data.map_preinst_reg_value) {
			if (preinst_value.empty() ||
			    (size_t)i >= preinst_value.size()) {
				VERBOSE << preinst_key << std::dec
					<< " element[" << i
					<< "] before value (empty)"
					<< std::endl;
				continue;
			}
			auto value = preinst_value[i];
			if (preinst_key == "vm") {
				int row = i / 8;
				int col = i % 8;
				if ((size_t)row < preinst_value.size()) {
					value = (preinst_value[row] &
						 (1ULL << col));
				}
			}

			VERBOSE << preinst_key << std::dec << " element[" << i
				<< "] before value " << std::hex << "0x"
				<< value << std::dec << std::endl;
		}
		VERBOSE << std::dec << "VD element[" << i << "] after value "
			<< std::hex << "0x" << afterinst_value[i]
			<< " selfcheck value "
			<< "0x" << selfcheck_value[i] << std::dec << std::endl;
		if (is_error) {
			has_error = is_error;
			ERROR << reg_name << std::dec << " element[" << i
			      << "] after value " << std::hex << "0x"
			      << afterinst_value[i]
			      << " is not match selfcheck value "
			      << "0x" << selfcheck_value[i] << std::dec
			      << std::endl;
		}
	}
	return has_error;
}

/* Recursively check multiple registers for errors against their golden model
 * results. Returns on the first register that has a mismatch. */
template <typename T, typename... Rest>
int check_multi_error(c_data &cur_data, std::vector<std::string> reg_names,
		      std::vector<uint64_t> lens)
{
	if (reg_names.size() != lens.size()) {
		throw std::runtime_error(
			"check multi error: reg_names.size() != lens.size()");
	}

	int is_error = check_single_error<T>(cur_data, reg_names[0], lens[0]);
	if (is_error)
		return is_error;
	auto reg_names_rest = std::vector<std::string>(reg_names.begin() + 1,
						       reg_names.end());
	auto lens_rest = std::vector<int>(lens.begin() + 1, lens.end());

	if constexpr (sizeof...(Rest) > 0) {
		return check_multi_error<Rest...>(cur_data, reg_names_rest,
						  lens_rest);
	}
	return is_error;
}

/* Encode a RISC-V ADDI instruction: rd = rs1 + sign_extend(imm[11:0]). */
uint32_t get_addi_inst(uint32_t rd, uint32_t rs1, uint32_t imm)
{
	uint32_t inst = 0;
	inst = (imm << 20) + (rs1 << 15) + (rd << 7) + (0x13);
	return inst;
}

/* Encode a RISC-V MUL instruction: rd = rs1 * rs2 (lower XLEN bits). */
uint32_t get_mul_inst(uint32_t rd, uint32_t rs1, uint32_t rs2)
{
	uint32_t inst = 0;
	inst = (1 << 25) + (rs2 << 20) + (rs1 << 15) + (0 << 12) + (rd << 7) +
	       (0x33);
	return inst;
}

/* Encode a RISC-V ADD instruction: rd = rs1 + rs2. */
uint32_t get_add_inst(uint32_t rd, uint32_t rs1, uint32_t rs2)
{
	uint32_t inst = 0;
	inst = (0 << 25) + (rs2 << 20) + (rs1 << 15) + (0 << 12) + (rd << 7) +
	       (0x33);
	return inst;
}

/* Encode a RISC-V SD (store doubleword) instruction: M[rs1 + imm] = rs2. */
uint32_t get_sd_inst(uint32_t rs2, uint32_t rs1, uint32_t imm)
{
	uint32_t inst = 0;
	uint32_t imm_1 = get_bits_range(imm, 11, 5);
	uint32_t imm_2 = get_bits_range(imm, 4, 0);
	inst = (imm_1 << 25) + (rs2 << 20) + (rs1 << 15) + (0x3 << 12) +
	       (imm_2 << 7) + (0x23);
	return inst;
}

/* Encode a RISC-V SW (store word) instruction: M[rs1 + imm] = rs2. */
uint32_t get_sw_inst(uint32_t rs2, uint32_t rs1, uint32_t imm)
{
	uint32_t inst = 0;
	uint32_t imm_1 = get_bits_range(imm, 11, 5);
	uint32_t imm_2 = get_bits_range(imm, 4, 0);
	inst = (imm_1 << 25) + (rs2 << 20) + (rs1 << 15) + (0x2 << 12) +
	       (imm_2 << 7) + (0x23);
	return inst;
}

/* Encode a RISC-V LD (load doubleword) instruction: rd = M[rs1 + imm]. */
uint32_t get_ld_inst(uint32_t rd, uint32_t rs1, uint32_t imm)
{
	uint32_t inst = 0;
	inst = (imm << 20) + (rs1 << 15) + (0x3 << 12) + (rd << 7) + (0x3);
	return inst;
}

/* Encode a RISC-V LW (load word) instruction: rd = M[rs1 + imm]. */
uint32_t get_lw_inst(uint32_t rd, uint32_t rs1, uint32_t imm)
{
	uint32_t inst = 0;
	inst = (imm << 20) + (rs1 << 15) + (0x2 << 12) + (rd << 7) + (0x3);
	return inst;
}

/* xlen-aware load/store: use ld/sd on RV64, lw/sw on RV32. */
#if __riscv_xlen == 32
constexpr int XLEN_BYTES = 4;
inline uint32_t get_load_inst(uint32_t rd, uint32_t rs1, uint32_t imm)
{
	return get_lw_inst(rd, rs1, imm);
}
inline uint32_t get_store_inst(uint32_t rs2, uint32_t rs1, uint32_t imm)
{
	return get_sw_inst(rs2, rs1, imm);
}
#else
constexpr int XLEN_BYTES = 8;
inline uint32_t get_load_inst(uint32_t rd, uint32_t rs1, uint32_t imm)
{
	return get_ld_inst(rd, rs1, imm);
}
inline uint32_t get_store_inst(uint32_t rs2, uint32_t rs1, uint32_t imm)
{
	return get_sd_inst(rs2, rs1, imm);
}
#endif

/* Generate instructions to save all general-purpose registers (x1-x31, except
 * x2/sp) onto the stack. Decrements sp by 8*31 bytes to allocate stack space. */
void save_context(std::vector<uint32_t> &insts)
{
	uint32_t imm;
	uint32_t maxm_12 = 1u << 12;

	imm = maxm_12 - (XLEN_BYTES * 31);
	insts.push_back(get_addi_inst(2, 2, imm));

	for (int i = 1; i < 32; i++) {
		if (i != 2)
			insts.push_back(
				get_store_inst(i, 2, XLEN_BYTES * (i - 1)));
	}
}

/* Generate instructions to restore all general-purpose registers (x1-x31,
 * except x2/sp) from the stack and deallocate the stack frame. */
void restore_context(std::vector<uint32_t> &insts)
{
	uint32_t imm;
	uint32_t maxm_12 = 1u << 12;

	for (int i = 1; i < 32; i++) {
		if (i != 2)
			insts.push_back(
				get_load_inst(i, 2, XLEN_BYTES * (i - 1)));
	}

	insts.push_back(get_addi_inst(2, 2, XLEN_BYTES * 31));
}

/* Generate an instruction sequence to load a value from memory address
 * 'ptr' into register 'reg'. Constructs the address by splitting
 * it into 10-bit segments and combining them via ADDI+MUL chains. Uses x28-x31
 * as temporary registers. Supports both RV32 and RV64. */
void load_reg(std::vector<uint32_t> &insts, uintptr_t ptr, uint64_t reg)
{
	uint64_t inst = 0;

	inst = get_addi_inst(30, 0, 1ull << 10);
	insts.push_back(inst);

#if __riscv_xlen == 32
	uint32_t high2 = (ptr >> 30) & 0x3;
	if (high2 != 0) {
		inst = get_addi_inst(29, 0, high2);
		insts.push_back(inst);
		for (int j = 0; j < 3; j++) {
			inst = get_mul_inst(29, 29, 30);
			insts.push_back(inst);
		}
		inst = get_add_inst(31, 0, 29);
		insts.push_back(inst);
	} else {
		inst = get_add_inst(31, 0, 0);
		insts.push_back(inst);
	}

	for (int i = 20; i >= 0; i -= 10) {
		uint64_t t_ptr = get_bits_range(ptr, i + 9, i);
		inst = get_addi_inst(29, 0, t_ptr);
		insts.push_back(inst);
		for (int j = 0; j < i / 10; j++) {
			inst = get_mul_inst(29, 29, 30);
			insts.push_back(inst);
		}
		inst = get_add_inst(31, 31, 29);
		insts.push_back(inst);
	}

	inst = get_lw_inst(reg, 31, 0);
	insts.push_back(inst);
#else
	uint64_t high4 = (ptr >> 60) & 0xf;
	if (high4 != 0) {
		inst = get_addi_inst(29, 0, high4);
		insts.push_back(inst);

		for (int j = 0; j < 6; j++) {
			inst = get_mul_inst(29, 29, 30);
			insts.push_back(inst);
		}
		inst = get_add_inst(31, 0, 29);
		insts.push_back(inst);
	} else {
		inst = get_add_inst(31, 0, 0);
		insts.push_back(inst);
	}

	for (int i = 50; i >= 0; i -= 10) {
		uint64_t t_ptr = get_bits_range(ptr, i + 9, i);
		inst = get_addi_inst(29, 0, t_ptr);
		insts.push_back(inst);

		for (int j = 0; j < i / 10; j++) {
			inst = get_mul_inst(29, 29, 30);
			insts.push_back(inst);
		}

		inst = get_add_inst(31, 31, 29);
		insts.push_back(inst);
	}

	inst = get_ld_inst(reg, 31, 0);
	insts.push_back(inst);
#endif
}

/* Generate an instruction sequence to store the value of register 'reg' to
 * memory address 'ptr'. Constructs the address using ADDI+MUL chains
 * in 10-bit segments. Uses x28-x31 as temporary registers. */
void store_reg(std::vector<uint32_t> &insts, uintptr_t ptr, uint64_t reg)
{
	uint64_t inst = 0;

	inst = get_addi_inst(30, 0, 1ull << 10);
	insts.push_back(inst);

#if __riscv_xlen == 32
	for (int i = 20; i >= 0; i -= 10) {
		uint64_t t_ptr = get_bits_range(ptr, i + 9, i);
		inst = get_addi_inst(29, 0, t_ptr);
		insts.push_back(inst);

		for (int j = 0; j < i / 10; j++) {
			inst = get_mul_inst(29, 29, 30);
			insts.push_back(inst);
		}

		if (i == 20) {
			inst = get_add_inst(31, 0, 29);
			insts.push_back(inst);
		} else {
			inst = get_add_inst(31, 31, 29);
			insts.push_back(inst);
		}
	}

	inst = get_sw_inst(reg, 31, 0);
	insts.push_back(inst);
#else
	for (int i = 50; i >= 0; i -= 10) {
		uint64_t t_ptr = get_bits_range(ptr, i + 9, i);
		inst = get_addi_inst(29, 0, t_ptr);
		insts.push_back(inst);

		for (int j = 0; j < i / 10; j++) {
			inst = get_mul_inst(29, 29, 30);
			insts.push_back(inst);
		}

		if (i == 50) {
			inst = get_add_inst(31, 0, 29);
			insts.push_back(inst);
		} else {
			inst = get_add_inst(31, 31, 29);
			insts.push_back(inst);
		}
	}

	inst = get_sd_inst(reg, 31, 0);
	insts.push_back(inst);
#endif
}

/* Load a single scalar integer register value from test data into the target
 * register by generating load_reg instructions. Converts common format to
 * typed buffer and loads the memory address into the register. */
template <typename T>
void load_single_int(std::vector<uint32_t> &insts, c_data &cur_data,
		     const std::string &reg_name)
{
	if (cur_data.map_reg_index.find(reg_name) ==
	    cur_data.map_reg_index.end()) {
		INFO << "load multi int:" << reg_name << " not found in data\n";
		return;
	}

	int vd = cur_data.map_reg_index[reg_name];

	/* The register index came from DESC, so this register is an operand of
	 * the instruction and its value has to be in DATA.  An absent or empty
	 * entry means the data file was generated without that key:
	 * process_from_common() returns nullptr on empty input, load_reg() would
	 * then encode address 0 and the replay would die on an opaque SIGSEGV
	 * (and the baremetal path below would dereference the null pointer on the
	 * host).  Count it as an error - the run exits non-zero, so a starved
	 * operand can never pass as green - and load a single zero element to
	 * keep the iteration structurally valid, so the diagnosis is not buried
	 * under cascading self-check mismatches. */
	auto value_it = cur_data.map_reg_value.find(reg_name);
	if (value_it == cur_data.map_reg_value.end() ||
	    value_it->second.empty()) {
		ERROR << "load_single_int: no DATA value for \"" << reg_name
		      << "\" (x" << vd
		      << " is an operand of this instruction); the data file is "
			 "missing that key"
		      << std::endl;
		cur_data.map_reg_value[reg_name] = { 0 };
	}

	cur_data.map_reg_typed_value[reg_name] = c_data::process_from_common<T>(
		cur_data.map_reg_value[reg_name]);

	void *data = cur_data.map_reg_typed_value[reg_name].get();

	/* Record scalar load for baremetal generation */
#if DAMO_BAREMETAL_GEN
	if (global_baremetal_gen.is_enabled()) {
		T val = *static_cast<T *>(data);
		global_baremetal_gen.record_scalar_load(
			vd, static_cast<uint64_t>(val));
	}
#endif

	load_reg(insts, (uintptr_t)data, vd);
}

/* Recursively load multiple scalar integer registers from test data.
 * Each type in the template parameter pack corresponds to one register. */
template <typename T, typename... Rest>
void load_multi_int(std::vector<uint32_t> &insts, c_data &cur_data,
		    std::vector<std::string> reg_names)
{
	load_single_int<T>(insts, cur_data, *reg_names.begin());

	auto reg_names_rest = std::vector<std::string>(reg_names.begin() + 1,
						       reg_names.end());

	if constexpr (sizeof...(Rest) > 0) {
		load_multi_int<Rest...>(insts, cur_data, reg_names_rest);
	}
}

/* Save a single scalar register's value before instruction execution by
 * generating store_reg instructions into a zero-initialized buffer. */
template <typename T>
void store_single_preinst_int(std::vector<uint32_t> &insts, c_data &cur_data,
			      const std::string &reg_name)
{
	if (cur_data.map_reg_index.find(reg_name) ==
	    cur_data.map_reg_index.end()) {
		INFO << __func__ << " : " << reg_name << " not found in data\n";
		return;
	}

	int vd = cur_data.map_reg_index[reg_name];
	cur_data.map_preinst_typed_value[reg_name] = make_zero_buffer<T>(1);

	void *data = cur_data.map_preinst_typed_value[reg_name].get();
	store_reg(insts, (uintptr_t)data, vd);
}

/* Recursively save multiple scalar registers' pre-instruction values. */
template <typename T, typename... Rest>
void store_multi_preinst_int(std::vector<uint32_t> &insts, c_data &cur_data,
			     std::vector<std::string> reg_names)
{
	store_single_preinst_int<T>(insts, cur_data, *reg_names.begin());

	auto reg_names_rest = std::vector<std::string>(reg_names.begin() + 1,
						       reg_names.end());

	if constexpr (sizeof...(Rest) > 0) {
		store_multi_preinst_int<Rest...>(insts, cur_data,
						 reg_names_rest);
	}
}

/* Save a single scalar register's value after instruction execution by
 * generating store_reg instructions into a zero-initialized buffer. */
template <typename T>
void store_single_afterinst_int(std::vector<uint32_t> &insts, c_data &cur_data,
				const std::string &reg_name)
{
	if (cur_data.map_reg_index.find(reg_name) ==
	    cur_data.map_reg_index.end()) {
		INFO << __func__ << " : " << reg_name << " not found in data\n";
		return;
	}

	int vd = cur_data.map_reg_index[reg_name];
	cur_data.map_afterinst_typed_value[reg_name] = make_zero_buffer<T>(1);

	void *data = cur_data.map_afterinst_typed_value[reg_name].get();
	store_reg(insts, (uintptr_t)data, vd);
}

/* Recursively save multiple scalar registers' post-instruction values. */
template <typename T, typename... Rest>
void store_multi_afterinst_int(std::vector<uint32_t> &insts, c_data &cur_data,
			       std::vector<std::string> reg_names)
{
	store_single_afterinst_int<T>(insts, cur_data, *reg_names.begin());

	auto reg_names_rest = std::vector<std::string>(reg_names.begin() + 1,
						       reg_names.end());

	if constexpr (sizeof...(Rest) > 0) {
		store_multi_afterinst_int<Rest...>(insts, cur_data,
						   reg_names_rest);
	}
}

/* --- JIT scratch placeholder pools ----------------------------------------
 * Anything a generated stream has to see before it runs - a CSR write value, a
 * 64-bit address, a row stride, a CSR read-back slot - is parked in one of
 * these pools so it outlives run_instruction(), with the matching _top index as
 * the allocation cursor.  They are base-layer resources shared by every datapath
 * (the vector layer owns one more pool, vl_placeholder, which stays there
 * because only vsetvli consumes it).  Every round must release its slots,
 * otherwise the indices walk past the array: each layer's reset_*() entry point
 * is a thin wrapper around reset_placeholders(). */
uint64_t val_placeholder[10000];
int val_top = 0;
void *addr_placeholder[10000];
int addr_top = 0;

/* Release every base-layer slot taken so far. */
void reset_placeholders()
{
	val_top = 0;
	addr_top = 0;
}
/* Generate a CSRRS instruction to read a CSR value into memory.
 * Emits csrrs x28, csr, x0 (read CSR into x28 without modifying it),
 * then stores x28 into val_placeholder via store_reg.
 * Returns the val_placeholder slot index; after run_instruction(),
 * read the result from val_placeholder[returned_index].
 * Encoding: csrrs rd=x28, csr, rs1=x0 */
int csrr(std::vector<uint32_t> &insts, uint32_t csr)
{
	uint32_t inst = (csr << 20) | (0 << 15) | (0b010 << 12) | (28 << 7) |
			0b1110011;
	insts.push_back(inst);
	val_placeholder[val_top] = 0;
	store_reg(insts, (uintptr_t)&val_placeholder[val_top], 28);
	return val_top++;
}

/* Generate a CSRRW instruction to write a value into the specified CSR.
 * First loads the value into temporary register x28 via load_reg, then
 * emits csrrw with rd=x0 (discard old CSR value).
 * Encoding: csrrw x0, csr, x28 */
void csrrw(std::vector<uint32_t> &insts, uint32_t reg, uint64_t val)
{
	val_placeholder[val_top++] = val;
	uintptr_t ptr = (uintptr_t)(&(val_placeholder[val_top - 1]));
	load_reg(insts, ptr, 28);
	uint32_t inst = (reg << 20) + (28 << 15) + (0b001 << 12) + (0 << 7) +
			(0b1110011);
	insts.push_back(inst);
}

/* JIT-execute a sequence of RISC-V instructions. Writes the instruction binary
 * to a file, maps it into an executable memory page via mmap, appends a
 * JALR return instruction, issues fence.i to synchronize the instruction cache,
 * then calls the code as a function pointer. Cleans up mmap after execution. */
void run_instruction(std::vector<uint32_t> &instructions_queue)
{
	DEBUG << "run_instruction using jit "
	      << "with inst count " << instructions_queue.size() << "...\n";
	//output instructions to file
	int kInstructionCount = instructions_queue.size();

	// 使用智能指针确保异常安全
	auto instructions =
		std::unique_ptr<uint32_t[]>(new uint32_t[kInstructionCount]);
	for (int i = 0; i < kInstructionCount; ++i) {
		instructions[i] = instructions_queue[i];
	}

	std::string binfilename = filename + ".bin";
	std::ofstream outFile(binfilename, std::ios::binary);
	if (!outFile) {
		std::cerr << "Failed to open output file." << std::endl;
		exit(1);
	}
	outFile.write(reinterpret_cast<char *>(instructions.get()),
		      kInstructionCount * sizeof(uint32_t));
	outFile.close();

	//mmap instructions to memory
	const size_t kInstructionSize = kInstructionCount * sizeof(uint32_t);
	void *codeMemory = mmap(nullptr, kInstructionSize + 4,
				PROT_READ | PROT_WRITE | PROT_EXEC,
				MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (codeMemory == MAP_FAILED) {
		std::cerr << "Failed to allocate executable memory."
			  << std::endl;
		exit(1);
	}

	// 使用 RAII 包装器确保 munmap 总是被调用
	struct MmapGuard {
		void *ptr;
		size_t size;
		~MmapGuard()
		{
			if (ptr && ptr != MAP_FAILED) {
				munmap(ptr, size);
			}
		}
	} mmap_guard{ codeMemory, kInstructionSize + 4 };

	/* Fill the executable buffer straight from the in-memory instruction
	 * array.  This used to read the bytes back from the shared
	 * "<test>.cpp.bin" file written above, which raced whenever two
	 * instances of the same test ran concurrently: each rewrites that
	 * fixed-name file every iteration, so a process could read back
	 * another's torn / different-length bytes and execute garbage,
	 * faulting with SIGSEGV.  The .bin artifact is still written above for
	 * debugging, but execution no longer depends on it. */
	memcpy(codeMemory, instructions.get(), kInstructionSize);

	uint32_t retInstruction = 0x8067; //jalr x0, 0(x1)
	memcpy(reinterpret_cast<uint8_t *>(codeMemory) + kInstructionSize,
	       &retInstruction, sizeof(retInstruction));
	//execute instructions
	void (*func)() = reinterpret_cast<void (*)()>(codeMemory);
	__asm__ volatile("fence.i");
	func();

	// munmap 由 MmapGuard 自动处理
	// instructions 由 unique_ptr 自动释放
}

#endif
