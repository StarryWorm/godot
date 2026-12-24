/**************************************************************************/
/*  object_gdtype.h                                                       */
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

#pragma once

#include "core/object/gdtype.h"

struct ObjectGDExtension;

class ObjectGDType : public GDType {
public:
	enum APIType {
		API_CORE,
		API_EDITOR,
		API_EXTENSION,
		API_EDITOR_EXTENSION,
		API_NONE
	};

protected:
#ifdef TOOLS_ENABLED
	AHashMap<StringName, LocalVector<StringName>> self_linked_properties;
	List<StringName> dependency_list;
#endif // TOOLS_ENABLED

#ifdef DEBUG_ENABLED
	HashMap<StringName, MethodInfo> virtual_methods_map;
	HashMap<StringName, MethodInfo> self_virtual_methods_map;
	HashMap<StringName, Vector<Error>> method_error_values;
#endif // DEBUG_ENABLED

	HashMap<StringName, Vector<uint32_t>> virtual_methods_compatibility_hashes;

	ObjectGDExtension *gdextension = nullptr;

	bool exposed = false;
	bool reloadable = false;
	bool _virtual = false;
	bool _runtime = false;

	APIType api = API_NONE;

	// The bool argument indicates the need to postinitialize.
	Object *(*creation_func)(bool) = nullptr;

public:
	ObjectGDType(const GDType *p_super_type, StringName p_name) : GDType(p_super_type, p_name) {}

	void initialize() override;

#ifdef TOOLS_ENABLED
	void link_properties(const StringName &p_property, const StringName &p_linked_property);
	const AHashMap<StringName, LocalVector<StringName>> &get_self_linked_properties() const { return self_linked_properties; }
	void add_dependency(const StringName &p_dependency);
	const List<StringName> &get_dependency_list() const { return dependency_list; }
#endif

#ifdef DEBUG_ENABLED
	void add_virtual_method(const MethodInfo &p_method, bool p_virtual = true, const Vector<String> &p_arg_names = Vector<String>(), bool p_object_core = false);
	const HashMap<StringName, MethodInfo> &get_virtual_methods_map(bool p_no_inheritance = false) const { return p_no_inheritance ? self_virtual_methods_map : virtual_methods_map; }
	void set_method_error_return_values(const StringName &p_method, const Vector<Error> &p_values);
	const HashMap<StringName, Vector<Error>> &get_method_error_return_values() const { return method_error_values; }
#endif // DEBUG_ENABLED

	void add_virtual_compatibility_method(const MethodInfo &p_method);
	const Vector<uint32_t> get_virtual_method_compatibility_hashes(const StringName &p_name) const;

	void set_gdextension(ObjectGDExtension *p_extension) { gdextension = p_extension; }
	ObjectGDExtension *get_gdextension() const { return gdextension; }

	void set_exposed(bool p_exposed);
	bool is_exposed() const { return exposed; }
	void set_reloadable(bool p_reloadable);
	bool is_reloadable() const { return reloadable; }
	void set_virtual(bool p_virtual);
	bool is_virtual() const { return _virtual; }
	void set_runtime(bool p_runtime);
	bool is_runtime() const { return _runtime; }

	void set_api_type(APIType p_api);
	APIType get_api_type() const { return api; }

	void set_creation_func(Object *(*p_creation_func)(bool));
	Object *(*get_creation_func() const)(bool) { return creation_func; }
	Object *create_instance(bool p_notify_postinitialize) const;
};

// Migration notes:
// The initialize() override is needed for the virtual method maps. The other approach would be to make `get_virtual_methods_map` walk up the inheritance chain.
// add_virtual_method() only checks for self because for some reason we seem to allow some shenaniganry with super methods. See https://docs.godotengine.org/en/stable/classes/class_physicsserver2dextension.html#class-physicsserver2dextension-private-method-init (3D and ScriptLanguageExtension have the same)
