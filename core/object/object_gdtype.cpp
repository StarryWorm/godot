/**************************************************************************/
/*  object_gdtype.cpp                                                     */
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

#include "core/object/object_gdtype.h"

#include "core/os/thread.h"

void ObjectGDType::initialize() {
	GDType::initialize();
#ifdef DEBUG_ENABLED
	const ObjectGDType *obj_super_type = dynamic_cast<const ObjectGDType *>(get_super_type());
	if (obj_super_type) {
		virtual_methods_map = obj_super_type->virtual_methods_map;
		virtual_methods_compatibility_hashes = obj_super_type->virtual_methods_compatibility_hashes;
	}
#endif // DEBUG_ENABLED
}

#ifdef TOOLS_ENABLED
void ObjectGDType::link_properties(const StringName &p_property, const StringName &p_linked_property) {
	ERR_FAIL_COND(Thread::get_caller_id() != owning_thread_id);
	ERR_FAIL_COND(init_state != InitState::MUTABLE);

	const Member *member = _self_members.getptr(p_property);
	ERR_FAIL_NULL(member);
	ERR_FAIL_COND(member->type != GDType::Member::Type::PROPERTY);

	const Member *linked_property = _self_members.getptr(p_linked_property);
	ERR_FAIL_NULL(linked_property);
	ERR_FAIL_COND(linked_property->type != GDType::Member::Type::PROPERTY);

	if (!self_linked_properties.has(p_property)) {
		self_linked_properties.insert(p_property, LocalVector<StringName>());
	}
	self_linked_properties[p_property].push_back(p_linked_property);
}

void ObjectGDType::add_dependency(const StringName &p_dependency) {
	ERR_FAIL_COND(Thread::get_caller_id() != owning_thread_id);
	ERR_FAIL_COND(init_state != InitState::MUTABLE);

	ERR_FAIL_COND_MSG(dependency_list.find(p_dependency), vformat("Dependency '%s' already exists for class '%s'.", p_dependency, name));
	dependency_list.push_back(p_dependency);
}
#endif // TOOLS_ENABLED

#ifdef DEBUG_ENABLED
void ObjectGDType::add_virtual_method(const MethodInfo &p_method, bool p_virtual, const Vector<String> &p_arg_names, bool p_object_core) {
	ERR_FAIL_COND(Thread::get_caller_id() != owning_thread_id);
	ERR_FAIL_COND(init_state != InitState::MUTABLE);

	MethodInfo mi = p_method;
	if (p_virtual) {
		mi.flags |= METHOD_FLAG_VIRTUAL;
	}
	if (p_object_core) {
		mi.flags |= METHOD_FLAG_OBJECT_CORE;
	}

	if (!p_object_core) {
		if (p_arg_names.size() != mi.arguments.size()) {
			WARN_PRINT(vformat("Mismatch argument name count for virtual method: '%s::%s'.", name, p_method.name));
		} else {
			for (int64_t i = 0; i < p_arg_names.size(); ++i) {
				mi.arguments.write[i].name = p_arg_names[i];
			}
		}
	}

	if (self_virtual_methods_map.has(p_method.name)) {
		// overloading not supported
		ERR_FAIL_MSG(vformat("Virtual method already bound '%s::%s'.", name, p_method.name));
	}
	virtual_methods_map[p_method.name] = mi;
	self_virtual_methods_map[p_method.name] = mi;
}

void ObjectGDType::set_method_error_return_values(const StringName &p_method, const Vector<Error> &p_values) {
	ERR_FAIL_COND(Thread::get_caller_id() != owning_thread_id);
	ERR_FAIL_COND(init_state != InitState::MUTABLE);

	method_error_values[p_method] = p_values;
}
#endif // DEBUG_ENABLED

void ObjectGDType::add_virtual_compatibility_method(const MethodInfo &p_method) {
	ERR_FAIL_COND(Thread::get_caller_id() != owning_thread_id);
	ERR_FAIL_COND(init_state != InitState::MUTABLE);

	Vector<uint32_t> &compat_hashes = virtual_methods_compatibility_hashes[p_method.name];
	compat_hashes.push_back(p_method.get_compatibility_hash());
}

const Vector<uint32_t> ObjectGDType::get_virtual_method_compatibility_hashes(const StringName &p_name) const {
	if (!virtual_methods_compatibility_hashes.has(p_name)) {
		return Vector<uint32_t>();
	}
	return virtual_methods_compatibility_hashes[p_name];
}

void ObjectGDType::set_exposed(bool p_exposed) {
	ERR_FAIL_COND(Thread::get_caller_id() != owning_thread_id);
	ERR_FAIL_COND(init_state != InitState::MUTABLE && !gdextension); // If this is a GDExtension, we allow it to change after finalization due to ClassDB::register_extension_class() forcefully exposing all ancestor classes.

	exposed = p_exposed;
}

void ObjectGDType::set_reloadable(bool p_reloadable) {
	ERR_FAIL_COND(Thread::get_caller_id() != owning_thread_id);
	ERR_FAIL_COND(init_state != InitState::MUTABLE);

	reloadable = p_reloadable;
}

void ObjectGDType::set_virtual(bool p_virtual) {
	ERR_FAIL_COND(Thread::get_caller_id() != owning_thread_id);
	ERR_FAIL_COND(init_state != InitState::MUTABLE);

	_virtual = p_virtual;
}

void ObjectGDType::set_runtime(bool p_runtime) {
	ERR_FAIL_COND(Thread::get_caller_id() != owning_thread_id);
	ERR_FAIL_COND(init_state != InitState::MUTABLE);

	_runtime = p_runtime;
}

void ObjectGDType::set_api_type(APIType p_api) {
	ERR_FAIL_COND(Thread::get_caller_id() != owning_thread_id);
	ERR_FAIL_COND(init_state != InitState::MUTABLE);

	api = p_api;
}

void ObjectGDType::set_creation_func(Object *(*p_creation_func)(bool)) {
	ERR_FAIL_COND(Thread::get_caller_id() != owning_thread_id);
	ERR_FAIL_COND(init_state != InitState::MUTABLE);

	creation_func = p_creation_func;
}

Object *ObjectGDType::create_instance(bool p_notify_postinitialize) const {
	ERR_FAIL_COND_V(!creation_func, nullptr);
	Object *instance = creation_func(p_notify_postinitialize);
	ERR_FAIL_NULL_V(instance, nullptr);
	return instance;
}
