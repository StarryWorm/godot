#include "tests/test_macros.h"

TEST_FORCE_LINK(test_variant_gdtype_bench)

#include "core/object/object.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"
#include "core/variant/variant.h"
#include "core/variant/variant_internal.h"

#include <algorithm>
#include <chrono>
#include <cstdio>

// VariantGDType indirection benchmark.
//
// Measures the performance impact of storing `const VariantGDType *gdtype`
// instead of `Variant::Type type` inside `Variant` (where `get_type()` becomes
// `gdtype ? gdtype->variant_type : NIL` and type assignment loads from
// `Variant::variant_gdtypes[...]`).
//
// Only APIs that exist both before and after that commit are used, so this same
// file can be built at `master` (baseline) and at `HEAD` and the outputs diffed
// with `tests/bench_variant_gdtype/compare_bench.py`.
// Always compare identical build configs (target, optimize, lto, ...).
//
// Usage: `godot --test variant-gdtype-bench`

namespace TestVariantGDTypeBench {

static constexpr int ITERS = 2'000'000;
static constexpr int SAMPLES = 9;
static constexpr int ARR_SIZE = 64;
static constexpr int ARR_MASK = ARR_SIZE - 1;
static constexpr int BIG_SIZE = 4096;
static constexpr int BIG_MASK = BIG_SIZE - 1;

static uint64_t sink = 0; // Defeats dead-code elimination.

static void section(const char *p_title) {
	printf("\n== %s\n", p_title);
}

// Reports min, median and spread of SAMPLES timed batches.
// spread = (max - min) / median, as a percentage: this is the noise level of the run.
template <typename F>
static void run(const char *p_name, F &&p_fn, int p_iters = ITERS) {
	for (int i = 0; i < p_iters / 10; i++) { // Warmup.
		p_fn(i);
	}

	double samples[SAMPLES];
	for (int s = 0; s < SAMPLES; s++) {
		auto t0 = std::chrono::steady_clock::now();
		for (int i = 0; i < p_iters; i++) {
			p_fn(i);
		}
		auto t1 = std::chrono::steady_clock::now();
		samples[s] = std::chrono::duration<double, std::nano>(t1 - t0).count() / p_iters;
	}
	std::sort(samples, samples + SAMPLES);
	const double median = samples[SAMPLES / 2];
	const double spread = (samples[SAMPLES - 1] - samples[0]) / median * 100.0;
	printf("  %-46s min %8.2f   med %8.2f   spread %6.2f%%\n", p_name, samples[0], median, spread);
}

static Variant make_sample_variant(int p_kind, Object *p_obj) {
	switch (p_kind % 16) {
		case 0:
			return Variant(true);
		case 1:
			return Variant(int64_t(42 + p_kind));
		case 2:
			return Variant(3.14159 + p_kind);
		case 3:
			return Variant(String("hello world"));
		case 4:
			return Variant(Vector2(1.0f, 2.0f));
		case 5:
			return Variant(Vector2i(3, 4));
		case 6:
			return Variant(Vector3(1.0f, 2.0f, 3.0f));
		case 7:
			return Variant(Vector3i(5, 6, 7));
		case 8:
			return Variant(Color(0.2f, 0.4f, 0.6f, 1.0f));
		case 9:
			return Variant(StringName("sample_name"));
		case 10:
			return Variant(Rect2(0, 0, 10, 20));
		case 11:
			return Variant(Quaternion(0, 0, 0, 1));
		case 12:
			return Variant(Transform2D());
		case 13:
			return Variant(p_obj);
		case 14:
			return Variant(Array());
		default:
			return Variant(Dictionary());
	}
}

static int variant_gdtype_bench() {
	setvbuf(stdout, nullptr, _IONBF, 0);

	Object *obj = memnew(Object);

	// Prepare Variant arrays for type-query and lifecycle benchmarks.
	Variant arr_nil[ARR_SIZE];
	Variant arr_int[ARR_SIZE];
	Variant arr_str[ARR_SIZE];
	Variant arr_mixed[ARR_SIZE];
	Variant arr_mixed_nil[ARR_SIZE];
	Vector<Variant> big_mixed;
	big_mixed.resize(BIG_SIZE);

	for (int i = 0; i < ARR_SIZE; i++) {
		arr_nil[i] = Variant();
		arr_int[i] = int64_t(i + 1);
		arr_str[i] = String("hello world");
		arr_mixed[i] = make_sample_variant(i, obj);
		// Pseudo-random ~50% NIL pattern to defeat simple branch predictors.
		const bool is_nil = ((i * 2654435761u) >> 31) != 0;
		arr_mixed_nil[i] = is_nil ? Variant() : make_sample_variant(i, obj);
	}
	for (int i = 0; i < BIG_SIZE; i++) {
		big_mixed.write[i] = make_sample_variant(i, obj);
	}
	const Variant *big_ptr = big_mixed.ptr();

	// Sanity checks.
	bool ok = true;
	auto expect = [&](bool p_cond, const char *p_what) {
		if (!p_cond) {
			printf("SANITY FAIL: %s\n", p_what);
			ok = false;
		}
	};
	{
		expect(arr_nil[0].get_type() == Variant::NIL, "NIL get_type");
		expect(arr_int[0].get_type() == Variant::INT, "INT get_type");
		expect(arr_str[0].get_type() == Variant::STRING, "STRING get_type");
		expect(arr_mixed[13].get_type() == Variant::OBJECT, "OBJECT get_type");

		Variant res;
		bool valid = false;
		Variant::evaluate(Variant::OP_ADD, Variant(7), Variant(5), res, valid);
		expect(valid && int64_t(res) == 12, "evaluate OP_ADD int");

		Variant vv3 = Vector3(1, 2, 3);
		Variant gx = vv3.get_named("x", valid);
		expect(valid && double(gx) == 1.0, "get_named Vector3.x");
	}
	if (!ok) {
		memdelete(obj);
		return 1;
	}

	printf("VariantGDType indirection benchmark (%d x %d iterations, ns/op, spread = (max-min)/median)\n", SAMPLES, ITERS);
	printf("  sizeof(Variant) = %zu bytes\n", sizeof(Variant));
#ifdef DEBUG_ENABLED
	printf("  build: DEBUG_ENABLED\n");
#else
	printf("  build: release\n");
#endif
#ifdef TOOLS_ENABLED
	printf("  build: TOOLS_ENABLED\n");
#endif

	// ------------------------------------------------------------------
	// 1. Type queries (direct get_type() indirection + branch prediction)
	// ------------------------------------------------------------------
	section("Type queries (get_type / predicates)");
	run("get_type() homogeneous NIL (64)", [&](int i) { sink += arr_nil[i & ARR_MASK].get_type(); });
	run("get_type() homogeneous INT (64)", [&](int i) { sink += arr_int[i & ARR_MASK].get_type(); });
	run("get_type() homogeneous STRING (64)", [&](int i) { sink += arr_str[i & ARR_MASK].get_type(); });
	run("get_type() mixed non-NIL (64)", [&](int i) { sink += arr_mixed[i & ARR_MASK].get_type(); });
	run("get_type() mixed ~50% NIL (64)", [&](int i) { sink += arr_mixed_nil[i & ARR_MASK].get_type(); });
	run("get_type() mixed L2 array (4096)", [&](int i) { sink += big_ptr[i & BIG_MASK].get_type(); });
	run("is_num() mixed non-NIL (64)", [&](int i) { sink += arr_mixed[i & ARR_MASK].is_num(); });
	run("is_string() mixed non-NIL (64)", [&](int i) { sink += arr_mixed[i & ARR_MASK].is_string(); });
	run("is_array() mixed non-NIL (64)", [&](int i) { sink += arr_mixed[i & ARR_MASK].is_array(); });
	run("is_zero() mixed ~50% NIL (64)", [&](int i) { sink += arr_mixed_nil[i & ARR_MASK].is_zero(); });
	run("is_null() mixed ~50% NIL (64)", [&](int i) { sink += arr_mixed_nil[i & ARR_MASK].is_null(); });
	run("booleanize() mixed ~50% NIL (64)", [&](int i) { sink += arr_mixed_nil[i & ARR_MASK].booleanize(); });

	// ------------------------------------------------------------------
	// 2. Construction & destruction (variant_gdtypes[T] load + ~Variant())
	// ------------------------------------------------------------------
	section("Construction & destruction");
	{
		const String s = "hello world";
		const Array a;
		const Vector3 v3(1, 2, 3);
		run("construct+destroy NIL", [&](int) {
			Variant v;
			sink += v.get_type();
		});
		run("construct+destroy int64", [&](int i) {
			Variant v(static_cast<int64_t>(i));
			sink += static_cast<uint64_t>(v.get_type());
		});
		run("construct+destroy double", [&](int i) {
			Variant v(static_cast<double>(i));
			sink += static_cast<uint64_t>(v.get_type());
		});
		run("construct+destroy Vector3", [&](int i) {
			Variant v(Vector3(static_cast<real_t>(i), v3.y, v3.z));
			sink += static_cast<uint64_t>(v.get_type());
		});
		run("construct+destroy String (refcopy)", [&](int) {
			Variant v(s);
			sink += static_cast<uint64_t>(v.get_type());
		});
		run("construct+destroy Array (refcopy)", [&](int) {
			Variant v(a);
			sink += static_cast<uint64_t>(v.get_type());
		});
		run("construct+destroy Object*", [&](int) {
			Variant v(obj);
			sink += static_cast<uint64_t>(v.get_type());
		});
		Variant slot;
		run("VariantInternal::initialize INT + clear", [&](int) {
			VariantInternal::initialize(&slot, Variant::INT);
			sink += static_cast<uint64_t>(slot.get_type());
			VariantInternal::clear(&slot);
		});
		run("VariantInternal::initialize VECTOR3 + clear", [&](int) {
			VariantInternal::initialize(&slot, Variant::VECTOR3);
			sink += static_cast<uint64_t>(slot.get_type());
			VariantInternal::clear(&slot);
		});
		run("VariantInternal::initialize STRING + clear", [&](int) {
			VariantInternal::initialize(&slot, Variant::STRING);
			sink += static_cast<uint64_t>(slot.get_type());
			VariantInternal::clear(&slot);
		});
	}

	// ------------------------------------------------------------------
	// 3. Copy, move, and assignment (Variant::reference + clear)
	// ------------------------------------------------------------------
	section("Copy, move, and assignment");
	{
		Variant dst_int = int64_t(1);
		Variant dst_v3 = Vector3(1, 2, 3);
		Variant dst_str = String("init");
		Variant dst_obj = obj;
		Variant dst_mix;

		Variant src_ints[2] = { int64_t(10), int64_t(20) };
		Variant src_alt[2] = { int64_t(10), 3.5 };
		Variant src_v3[2] = { Vector3(1, 2, 3), Vector3(4, 5, 6) };
		Variant src_str[2] = { String("alpha"), String("beta") };
		Variant src_obj[2] = { obj, obj };

		run("copy assign INT -> INT", [&](int i) {
			dst_int = src_ints[i & 1];
			sink += static_cast<uint64_t>(*VariantInternal::get_int(&dst_int));
		});
		run("copy assign INT <-> FLOAT (type change)", [&](int i) {
			dst_mix = src_alt[i & 1];
			sink += static_cast<uint64_t>(dst_mix.get_type());
		});
		run("copy assign VECTOR3 -> VECTOR3", [&](int i) {
			dst_v3 = src_v3[i & 1];
			sink += static_cast<uint64_t>(VariantInternal::get_vector3(&dst_v3)->x);
		});
		run("copy assign STRING -> STRING", [&](int i) {
			dst_str = src_str[i & 1];
			sink += static_cast<uint64_t>(dst_str.get_type());
		});
		run("copy assign OBJECT -> OBJECT", [&](int i) {
			dst_obj = src_obj[i & 1];
			sink += static_cast<uint64_t>(dst_obj.get_type());
		});
		run("copy assign mixed ~50% NIL -> dst (64)", [&](int i) {
			dst_mix = arr_mixed_nil[i & ARR_MASK];
			sink += static_cast<uint64_t>(dst_mix.get_type());
		});
		run("copy construct + destroy mixed (64)", [&](int i) {
			Variant tmp(arr_mixed[i & ARR_MASK]);
			sink += static_cast<uint64_t>(tmp.get_type());
		});
		run("move assign INT -> INT", [&](int i) {
			Variant tmp(static_cast<int64_t>(i));
			dst_int = std::move(tmp);
			sink += static_cast<uint64_t>(*VariantInternal::get_int(&dst_int));
		});
		run("move assign STRING -> STRING", [&](int i) {
			Variant tmp(src_str[i & 1]);
			dst_str = std::move(tmp);
			sink += static_cast<uint64_t>(dst_str.get_type());
		});
	}

	// ------------------------------------------------------------------
	// 4. Conversions (switch (get_type()))
	// ------------------------------------------------------------------
	section("Conversions (Variant::operator T)");
	{
		Variant vf[2] = { 1.5, 2.5 };
		Variant vb[2] = { true, false };
		Variant vv3[2] = { Vector3(1, 2, 3), Vector3(4, 5, 6) };
		Variant vo[2] = { obj, obj };
		run("operator int64_t() from INT", [&](int i) { sink += static_cast<uint64_t>(int64_t(arr_int[i & ARR_MASK])); });
		run("operator double() from FLOAT", [&](int i) { sink += static_cast<uint64_t>(double(vf[i & 1])); });
		run("operator double() from INT", [&](int i) { sink += static_cast<uint64_t>(double(arr_int[i & ARR_MASK])); });
		run("operator bool() from BOOL", [&](int i) { sink += static_cast<uint64_t>(bool(vb[i & 1])); });
		run("operator Vector3() from VECTOR3", [&](int i) {
			Vector3 r = vv3[i & 1];
			sink += static_cast<uint64_t>(r.x);
		});
		run("operator String() from STRING", [&](int i) {
			String r = arr_str[i & ARR_MASK];
			sink += static_cast<uint64_t>(r.length());
		});
		run("operator Object*() from OBJECT", [&](int i) {
			Object *r = vo[i & 1];
			sink += reinterpret_cast<uintptr_t>(r);
		});
	}

	// ------------------------------------------------------------------
	// 5. Operators & Hashing
	// ------------------------------------------------------------------
	section("Operators & hashing");
	{
		Variant ia = int64_t(7), ib = int64_t(3);
		Variant fa = 1.5, fb = 2.5;
		Variant va = Vector3(1, 2, 3), vb = Vector3(4, 5, 6);
		Variant sa = String("hello world"), sb = String("hello world");
		Variant ret;
		bool valid = false;

		run("evaluate ADD (int + int)", [&](int i) {
			Variant::evaluate(Variant::OP_ADD, arr_int[i & ARR_MASK], ib, ret, valid);
			sink += static_cast<uint64_t>(*VariantInternal::get_int(&ret));
		});
		run("evaluate ADD (float + float)", [&](int) {
			Variant::evaluate(Variant::OP_ADD, fa, fb, ret, valid);
			sink += static_cast<uint64_t>(*VariantInternal::get_float(&ret));
		});
		run("evaluate ADD (Vector3 + Vector3)", [&](int) {
			Variant::evaluate(Variant::OP_ADD, va, vb, ret, valid);
			sink += static_cast<uint64_t>(VariantInternal::get_vector3(&ret)->x);
		});
		run("evaluate LESS (int < int)", [&](int i) {
			Variant::evaluate(Variant::OP_LESS, arr_int[i & ARR_MASK], ib, ret, valid);
			sink += static_cast<uint64_t>(*VariantInternal::get_bool(&ret));
		});
		run("operator== (int == int)", [&](int i) { sink += (arr_int[i & ARR_MASK] == ia); });
		run("operator== (String == String)", [&](int i) { sink += (arr_str[i & ARR_MASK] == sb); });
		run("operator< (int < int)", [&](int i) { sink += (arr_int[i & ARR_MASK] < ia); });
		run("operator< (mixed types)", [&](int i) { sink += (arr_mixed[i & ARR_MASK] < arr_mixed[(i + 1) & ARR_MASK]); });
		run("hash() INT", [&](int i) { sink += arr_int[i & ARR_MASK].hash(); });
		run("hash() STRING", [&](int i) { sink += arr_str[i & ARR_MASK].hash(); });
		run("hash() mixed non-NIL (64)", [&](int i) { sink += arr_mixed[i & ARR_MASK].hash(); });
		run("hash_compare() INT == INT", [&](int i) { sink += arr_int[i & ARR_MASK].hash_compare(ia); });
		run("hash_compare() STRING == STRING", [&](int i) { sink += arr_str[i & ARR_MASK].hash_compare(sa); });
	}

	// ------------------------------------------------------------------
	// 6. Set/Get, Indexing, Keyed, Iteration (variant_setget.cpp)
	// ------------------------------------------------------------------
	section("Set/Get, indexing, keyed, iteration");
	{
		Variant vv3 = Vector3(1, 2, 3);
		const StringName sn_x = "x";
		Variant v_fval = 5.0;
		bool valid = false;
		bool oob = false;

		Array a;
		a.resize(ARR_SIZE);
		for (int i = 0; i < ARR_SIZE; i++) {
			a[i] = int64_t(i);
		}
		Variant varr = a;

		PackedInt32Array pa;
		pa.resize(ARR_SIZE);
		for (int i = 0; i < ARR_SIZE; i++) {
			pa.write[i] = i;
		}
		Variant vpa = pa;

		Dictionary d;
		Variant keys[ARR_SIZE];
		for (int i = 0; i < ARR_SIZE; i++) {
			keys[i] = String("key_") + itos(i);
			d[keys[i]] = int64_t(i);
		}
		Variant vdict = d;

		Array small_arr;
		for (int i = 0; i < 16; i++) {
			small_arr.push_back(make_sample_variant(i, obj));
		}
		Variant vsmall_arr = small_arr;

		run("get_named Vector3.x", [&](int) {
			Variant r = vv3.get_named(sn_x, valid);
			sink += static_cast<uint64_t>(r.get_type());
		});
		run("set_named Vector3.x", [&](int) {
			vv3.set_named(sn_x, v_fval, valid);
			sink += valid;
		});
		run("get_indexed Array[i]", [&](int i) {
			Variant r = varr.get_indexed(i & ARR_MASK, valid, oob);
			sink += static_cast<uint64_t>(r.get_type());
		});
		run("set_indexed Array[i]", [&](int i) {
			varr.set_indexed(i & ARR_MASK, arr_int[i & ARR_MASK], valid, oob);
			sink += valid;
		});
		run("get_indexed PackedInt32Array[i]", [&](int i) {
			Variant r = vpa.get_indexed(i & ARR_MASK, valid, oob);
			sink += static_cast<uint64_t>(r.get_type());
		});
		run("get_keyed Dictionary[key]", [&](int i) {
			Variant r = vdict.get_keyed(keys[i & ARR_MASK], valid);
			sink += static_cast<uint64_t>(r.get_type());
		});
		run("set_keyed Dictionary[key]", [&](int i) {
			vdict.set_keyed(keys[i & ARR_MASK], arr_int[i & ARR_MASK], valid);
			sink += valid;
		});
		run("has_key Dictionary[key]", [&](int i) {
			sink += vdict.has_key(keys[i & ARR_MASK], valid);
		});
		run("iter_init/next/get Array(16)", [&](int) {
			Variant iter;
			if (vsmall_arr.iter_init(iter, valid)) {
				do {
					Variant elem = vsmall_arr.iter_get(iter, valid);
					sink += static_cast<uint64_t>(elem.get_type());
				} while (vsmall_arr.iter_next(iter, valid));
			}
		}, ITERS / 16);
	}

	// ------------------------------------------------------------------
	// 7. Dynamic Calls (variant_call.cpp)
	// ------------------------------------------------------------------
	section("Dynamic calls (Variant::callp / has_method)");
	{
		Variant vstr = String("hello world");
		Variant vv3 = Vector3(1, 2, 3);
		Variant vv3_b = Vector3(4, 5, 6);
		Variant varr = Array();
		Variant vobj = obj;
		const Variant *v3_args[1] = { &vv3_b };
		const StringName sn_length = "length";
		const StringName sn_dot = "dot";
		const StringName sn_size = "size";
		const StringName sn_id = "get_instance_id";
		Variant r;
		Callable::CallError ce;

		run("Variant::callp String.length()", [&](int) {
			vstr.callp(sn_length, nullptr, 0, r, ce);
			sink += static_cast<uint64_t>(r.get_type());
		});
		run("Variant::callp Vector3.dot(Vector3)", [&](int) {
			vv3.callp(sn_dot, v3_args, 1, r, ce);
			sink += static_cast<uint64_t>(r.get_type());
		});
		run("Variant::callp Array.size()", [&](int) {
			varr.callp(sn_size, nullptr, 0, r, ce);
			sink += static_cast<uint64_t>(r.get_type());
		});
		run("Variant::callp Object.get_instance_id()", [&](int) {
			vobj.callp(sn_id, nullptr, 0, r, ce);
			sink += static_cast<uint64_t>(r.get_type());
		});
		run("Variant::has_method String \"length\"", [&](int) {
			sink += vstr.has_method(sn_length);
		});
	}

	// ------------------------------------------------------------------
	// 8. Container workloads (Dictionary / Array)
	// ------------------------------------------------------------------
	section("Container workloads (Dictionary / Array)");
	{
		Dictionary d_int;
		Dictionary d_str;
		Variant skeys[ARR_SIZE];
		for (int i = 0; i < ARR_SIZE; i++) {
			d_int[arr_int[i]] = int64_t(i * 3);
			skeys[i] = String("item_") + itos(i);
			d_str[skeys[i]] = int64_t(i * 3);
		}

		Array a_mix;
		for (int i = 0; i < ARR_SIZE; i++) {
			a_mix.push_back(arr_mixed[i]);
		}
		Variant needle = StringName("sample_name");

		Array a_sort_template;
		for (int i = 0; i < ARR_SIZE; i++) {
			a_sort_template.push_back(int64_t((i * 37 + 13) % ARR_SIZE));
		}

		run("Dictionary::get (64 int keys)", [&](int i) {
			const Variant *v = d_int.getptr(arr_int[i & ARR_MASK]);
			sink += v ? static_cast<uint64_t>(v->get_type()) : 0;
		});
		run("Dictionary::get (64 String keys)", [&](int i) {
			const Variant *v = d_str.getptr(skeys[i & ARR_MASK]);
			sink += v ? static_cast<uint64_t>(v->get_type()) : 0;
		});
		run("Array::find (64 mixed elements)", [&](int) {
			sink += static_cast<uint64_t>(a_mix.find(needle));
		}, ITERS / 10);
		run("Array::duplicate + sort (64 ints)", [&](int) {
			Array copy = a_sort_template.duplicate(false);
			copy.sort();
			sink += static_cast<uint64_t>(copy.size());
		}, ITERS / 200);
	}

	printf("\n(sink %llu)\n", (unsigned long long)sink);
	memdelete(obj);
	return 0;
}

REGISTER_TEST_COMMAND("variant-gdtype-bench", &variant_gdtype_bench);

} // namespace TestVariantGDTypeBench
