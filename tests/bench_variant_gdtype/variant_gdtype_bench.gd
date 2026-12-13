extends SceneTree

# GDScript VariantGDType indirection benchmark.
#
# Companion to the C++ benchmark (tests/core/test_variant_gdtype_bench.cpp).
# Exercises GDScript workloads that hit `Variant::get_type()`, `~Variant()`,
# `Variant::reference()`, `Variant::evaluate()`, `variant_setget.cpp`, and
# `Variant::callp()`. Untyped (`Variant`) variables go through the dynamic
# Variant paths; typed variables serve as controls.
#
# Output format matches the C++ benchmark, so `compare_bench.py` works on both.
#
# Usage (run with the same build config on baseline and HEAD):
#   godot --headless --script tests/bench_variant_gdtype/variant_gdtype_bench.gd > out.txt
# Optional user args after `--`:
#   --raw    don't subtract the empty-loop overhead
#   --dump   print the generated benchmark source and exit

const ITERS := 1_000_000
const SAMPLES := 9
const MIN_NS := 0.01 # Floor after loop-overhead subtraction, keeps ratios finite.

const PRELUDE := """extends RefCounted

func _id_var(x):
	return x

func _id_int(x: int) -> int:
	return x

func _make_mixed(with_nulls: bool) -> Array:
	var out: Array = []
	for i in 64:
		if with_nulls and ((i * 2654435761) & 0x80000000) != 0:
			out.append(null)
			continue
		match i % 10:
			0: out.append(true)
			1: out.append(42 + i)
			2: out.append(3.14 + i)
			3: out.append("hello world")
			4: out.append(Vector2(1.0, 2.0))
			5: out.append(Vector3(1.0, 2.0, 3.0))
			6: out.append(Color(0.2, 0.4, 0.6, 1.0))
			7: out.append(&"sample_name")
			8: out.append([1, 2, 3])
			_: out.append({"a": 1})
	return out

func _make_dict() -> Dictionary:
	var d: Dictionary = {}
	for i in 64:
		d["key_%d" % i] = i
	return d

func _make_keys() -> Array:
	var keys: Array = []
	for i in 64:
		keys.append("key_%d" % i)
	return keys

func _make_sort_arr() -> Array:
	var a: Array = []
	for i in 64:
		a.append((i * 37 + 13) % 64)
	return a

"""

# Row = [section, name, setup, statement, expected_result_of_one_iteration (or null), teardown, iteration_divisor].
var rows: Array = []
var sink := 0

func _add(p_section: String, p_name: String, p_setup: String, p_stmt: String, p_expect: Variant = null, p_teardown: String = "", p_div: int = 1) -> void:
	rows.append([p_section, p_name, p_setup, p_stmt, p_expect, p_teardown, p_div])

func _build_rows() -> void:
	var CAL := "GDScript loop overhead"
	_add(CAL, "empty loop (acc += i)", "", "acc += _i", 0)
	_add(CAL, "control: typed int + int", "var a: int = 7\nvar b: int = 3\n", "acc += a + b", 10)

	# --- Type queries & booleanize (direct Variant::get_type() in VM). ---
	var TQ := "GDScript type queries (untyped Variant)"
	_add(TQ, "typeof(v) on untyped int", "var v: Variant = 42\n", "acc += typeof(v)", TYPE_INT)
	_add(TQ, "typeof(arr[i & 63]) mixed non-null", "var arr: Array = _make_mixed(false)\n", "acc += typeof(arr[_i & 63])", TYPE_BOOL)
	_add(TQ, "typeof(arr[i & 63]) mixed ~50% null", "var arr: Array = _make_mixed(true)\n", "acc += typeof(arr[_i & 63])")
	_add(TQ, "v is int (untyped mixed)", "var arr: Array = _make_mixed(false)\n", "if arr[_i & 63] is int:\n\tacc += 1", 0)
	_add(TQ, "v == null (mixed ~50% null)", "var arr: Array = _make_mixed(true)\n", "if arr[_i & 63] == null:\n\tacc += 1")
	_add(TQ, "if v: booleanize (mixed ~50% null)", "var arr: Array = _make_mixed(true)\n", "if arr[_i & 63]:\n\tacc += 1")

	# --- Untyped (Variant::evaluate) vs typed operators. ---
	var OP := "GDScript operators (untyped vs typed)"
	_add(OP, "untyped int + int", "var a: Variant = 7\nvar b: Variant = 3\nvar r: Variant\n", "r = a + b\nacc += r", 10)
	_add(OP, "untyped float + float", "var a: Variant = 1.5\nvar b: Variant = 2.5\nvar r: Variant\n", "r = a + b\nfacc += r", 4)
	_add(OP, "untyped Vector3 + Vector3", "var a: Variant = Vector3(1, 2, 3)\nvar b: Variant = Vector3(4, 5, 6)\nvar r: Variant\n", "r = a + b", 0)
	_add(OP, "untyped int < int", "var a: Variant = 3\nvar b: Variant = 7\n", "if a < b:\n\tacc += 1", 1)
	_add(OP, "untyped String == String", "var a: Variant = \"hello world\"\nvar b: Variant = \"hello world\"\n", "if a == b:\n\tacc += 1", 1)
	_add(OP, "typed float + float (control)", "var a: float = 1.5\nvar b: float = 2.5\n", "facc += a + b", 4)
	_add(OP, "typed Vector3 + Vector3 (control)", "var a: Vector3 = Vector3(1, 2, 3)\nvar b: Vector3 = Vector3(4, 5, 6)\nvar r: Vector3\n", "r = a + b", 0)

	# --- Assignment, copy, and function calls (Variant::reference + ~Variant). ---
	var CP := "GDScript assignment & calls (Variant lifecycle)"
	_add(CP, "untyped assign int -> Variant", "var src: Variant = 42\nvar dst: Variant = 0\n", "dst = src", 0)
	_add(CP, "untyped assign String -> Variant", "var src: Variant = \"hello world\"\nvar dst: Variant = \"\"\n", "dst = src", 0)
	_add(CP, "untyped assign mixed ~50% null -> Variant", "var arr: Array = _make_mixed(true)\nvar dst: Variant\n", "dst = arr[_i & 63]", 0)
	_add(CP, "untyped call _id_var(Variant) -> Variant", "var v: Variant = 42\nvar r: Variant\n", "r = _id_var(v)", 0)
	_add(CP, "untyped -> typed call _id_int(Variant)", "var v: Variant = 42\n", "acc += _id_int(v)", 42)
	_add(CP, "typed call _id_int(int) -> int (control)", "var v: int = 42\n", "acc += _id_int(v)", 42)

	# --- Member / indexed / keyed access (variant_setget.cpp). ---
	var SG := "GDScript member / indexed / keyed access"
	_add(SG, "untyped Vector3.x get", "var v: Variant = Vector3(1, 2, 3)\n", "facc += v.x", 1)
	_add(SG, "untyped Vector3.x set", "var v: Variant = Vector3(1, 2, 3)\nvar x: Variant = 5.0\n", "v.x = x", 0)
	_add(SG, "typed Vector3.x get (control)", "var v: Vector3 = Vector3(1, 2, 3)\n", "facc += v.x", 1)
	_add(SG, "untyped Array[i & 63] get", "var a: Variant = _make_mixed(false)\nvar r: Variant\n", "r = a[_i & 63]", 0)
	_add(SG, "untyped Array[i & 63] set", "var a: Variant = _make_sort_arr()\nvar v: Variant = 7\n", "a[_i & 63] = v", 0)
	_add(SG, "untyped Dictionary[k] get", "var d: Variant = _make_dict()\nvar ks: Array = _make_keys()\nvar r: Variant\n", "r = d[ks[_i & 63]]", 0)
	_add(SG, "untyped Dictionary[k] set", "var d: Variant = _make_dict()\nvar ks: Array = _make_keys()\nvar v: Variant = 7\n", "d[ks[_i & 63]] = v", 0)
	_add(SG, "untyped Dictionary.has(k)", "var d: Variant = _make_dict()\nvar ks: Array = _make_keys()\n", "if d.has(ks[_i & 63]):\n\tacc += 1", 1)

	# --- Dynamic method calls (Variant::callp). ---
	var MC := "GDScript dynamic method calls (Variant::callp)"
	_add(MC, "untyped String.length()", "var s: Variant = \"hello world\"\n", "acc += s.length()", 11)
	_add(MC, "untyped Vector3.dot(Vector3)", "var v: Variant = Vector3(1, 2, 3)\nvar w: Variant = Vector3(4, 5, 6)\n", "facc += v.dot(w)", 32)
	_add(MC, "untyped Array.size()", "var a: Variant = [1, 2, 3]\n", "acc += a.size()", 3)
	_add(MC, "untyped Object.get_instance_id()", "var n := Node.new()\nvar o: Variant = n\n", "acc += o.get_instance_id()", null, "n.free()")
	_add(MC, "typed String.length() (control)", "var s: String = \"hello world\"\n", "acc += s.length()", 11)

	# --- Iteration & container workloads. ---
	var CT := "GDScript iteration & containers"
	var iter_untyped_setup := "var a: Variant = _make_mixed(false).slice(0, 16)\n"
	var iter_typed_setup := "var a: Array[int] = [0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15]\n"
	_add(CT, "for x in untyped Array (16 mixed)", iter_untyped_setup, "for x in a:\n\tacc += typeof(x)", null, "", 16)
	_add(CT, "for x in typed Array[int] (16 ints)", iter_typed_setup, "for x in a:\n\tacc += x", 120, "", 16)
	_add(CT, "Array.duplicate + sort (64 ints)", "var tmpl: Array = _make_sort_arr()\n", "var c: Array = tmpl.duplicate(false)\nc.sort()\nacc += c.size()", 64, "", 200)

func _indent(p_text: String, p_tabs: int) -> String:
	if p_text.is_empty():
		return ""
	var prefix := "\t".repeat(p_tabs)
	var out := ""
	for line in p_text.strip_edges(false, true).split("\n"):
		out += prefix + line + "\n"
	return out

func _generate() -> String:
	var src := PRELUDE
	for i in rows.size():
		var r: Array = rows[i]
		src += "func b%d(n_iters: int) -> int:\n" % i
		src += "\tvar acc := 0\n\tvar facc := 0.0\n"
		src += _indent(r[2], 1)
		src += "\tfor _i in range(n_iters):\n"
		src += _indent(r[3], 2)
		src += _indent(r[5], 1)
		src += "\treturn acc + int(facc)\n\n"
	return src

func _measure(p_inst: Object, p_fn: StringName, p_iters: int) -> Array[float]:
	sink += int(p_inst.call(p_fn, maxi(p_iters / 10, 1))) # Warmup.
	var samples: Array[float] = []
	for _s in SAMPLES:
		var t0 := Time.get_ticks_usec()
		sink += int(p_inst.call(p_fn, p_iters))
		var t1 := Time.get_ticks_usec()
		samples.append(float(t1 - t0) * 1000.0 / p_iters)
	samples.sort()
	return samples

func _report(p_name: String, p_samples: Array[float], p_subtract: float) -> void:
	var s: Array[float] = []
	for x in p_samples:
		s.append(maxf(x - p_subtract, MIN_NS))
	var median := s[SAMPLES / 2]
	var spread := (s[SAMPLES - 1] - s[0]) / median * 100.0
	print("  %-46s min %8.2f   med %8.2f   spread %6.2f%%" % [p_name, s[0], median, spread])

func _fail(p_message: String) -> void:
	print("SANITY FAIL: ", p_message)
	quit(1)

func _init() -> void:
	var user_args := OS.get_cmdline_user_args()
	var raw := "--raw" in user_args

	_build_rows()
	var source := _generate()
	if "--dump" in user_args:
		print(source)
		quit()
		return

	var gd := GDScript.new()
	gd.source_code = source
	var err := gd.reload()
	if err != OK:
		_fail("generated benchmark script failed to compile (error %d); rerun with -- --dump to inspect it" % err)
		return
	var inst: Object = gd.new()

	# Sanity: one iteration of each row must produce the expected result.
	for i in rows.size():
		var r: Array = rows[i]
		var result := int(inst.call("b%d" % i, 1))
		if r[4] != null and result != int(r[4]):
			_fail("[%s] %s: expected %s, got %d" % [r[0], r[1], str(r[4]), result])
			return

	print("GDScript VariantGDType benchmark (%d x %d iterations, ns/op, spread = (max-min)/median)" % [SAMPLES, ITERS])
	var build_kind := "debug" if OS.is_debug_build() else "release"
	print("  build: %s, %s" % [build_kind, "editor" if OS.has_feature("editor") else "template"])
	print("  loop overhead %s" % ("NOT subtracted (--raw)" if raw else "subtracted from every row below the first"))

	var overhead := 0.0
	var section := ""
	for i in rows.size():
		var r: Array = rows[i]
		if r[0] != section:
			section = r[0]
			print("\n== %s" % section)
		var samples := _measure(inst, "b%d" % i, ITERS / int(r[6]))
		if i == 0:
			overhead = 0.0 if raw else samples[0]
			_report(r[1], samples, 0.0)
		else:
			_report(r[1], samples, overhead)

	print("\n(sink %d)" % sink)
	quit()
