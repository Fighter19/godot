/**************************************************************************/
/*  resource_keep_alive.cpp                                               */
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

#include "resource_keep_alive.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/os/os.h"

void ResourceKeepAlive::initialize() {
#ifdef PSP_ENABLED
	const bool keep_by_default = true; // A Memory Stick reads a few MB per second.
#else
	const bool keep_by_default = false;
#endif
	enabled = GLOBAL_DEF("memory/resource_cache/keep_unused_assets", keep_by_default);
	min_free_memory = uint64_t(GLOBAL_DEF(PropertyInfo(Variant::INT, "memory/resource_cache/min_free_memory_kb", PROPERTY_HINT_RANGE, "0,65536,1,or_greater,suffix:KiB"), 3072)) * 1024;
	max_count = GLOBAL_DEF(PropertyInfo(Variant::INT, "memory/resource_cache/max_assets", PROPERTY_HINT_RANGE, "0,65536,1,or_greater"), 4096);
#ifdef TOOLS_ENABLED
	if (Engine::get_singleton()->is_editor_hint()) {
		enabled = false; // Edited files have to be reloaded.
	}
#endif
}

void ResourceKeepAlive::set_enabled(bool p_enabled) {
	enabled = p_enabled;
	if (!enabled) {
		clear();
	}
}

bool ResourceKeepAlive::_should_keep(const Ref<Resource> &p_resource) {
	if (p_resource.is_null() || p_resource->get_path().is_empty()) {
		return false;
	}
	// Only what is expensive to load and rarely changed by scripts. Other resources often hold
	// game state, which has to be fresh after loading.
	static const char *classes[] = { "Texture", "Mesh", "Material", "PackedScene", "AudioStream", "LightmapGIData", "Font" };
	for (const char *name : classes) {
		if (p_resource->is_class(name)) {
			return true;
		}
	}
	return false;
}

bool ResourceKeepAlive::_is_unused(const Ref<Resource> &p_resource) {
	return p_resource->get_reference_count() == 1;
}

bool ResourceKeepAlive::_is_memory_low() {
	if (max_count > 0 && order.size() > max_count) {
		return true;
	}
	const int64_t available = OS::get_singleton()->get_memory_info()["available"];
	return available >= 0 && uint64_t(available) < min_free_memory;
}

void ResourceKeepAlive::touch(const Ref<Resource> &p_resource, bool p_was_cached) {
	if (!enabled) {
		return;
	}
	MutexLock lock(mutex);
	HashMap<const Resource *, List<Ref<Resource>>::Element *>::Iterator E = lookup.find(p_resource.ptr());
	if (E) {
		order.move_to_back(E->value);
		hits += p_was_cached ? 1 : 0;
	} else if (_should_keep(p_resource)) {
		lookup[p_resource.ptr()] = order.push_back(p_resource);
	}
}

bool ResourceKeepAlive::evict_one() {
	Ref<Resource> victim; // Freed without the lock, since it may free other resources.
	{
		MutexLock lock(mutex);
		for (List<Ref<Resource>>::Element *E = order.front(); E; E = E->next()) {
			if (_is_unused(E->get())) {
				victim = E->get();
				lookup.erase(victim.ptr());
				order.erase(E);
				evictions++;
				break;
			}
		}
	}
	return victim.is_valid();
}

void ResourceKeepAlive::make_room() {
	if (!enabled) {
		return;
	}
	while (_is_memory_low() && evict_one()) {
	}
}

void ResourceKeepAlive::frame() {
	if (!enabled || --frames_to_check > 0) {
		return;
	}
	frames_to_check = 30; // Asking for the free memory is not free of cost.
	make_room();
}

void ResourceKeepAlive::clear() {
	List<Ref<Resource>> old;
	{
		MutexLock lock(mutex);
		SWAP(old, order);
		lookup.clear();
	}
	old.clear();
}

int ResourceKeepAlive::get_count() {
	MutexLock lock(mutex);
	return order.size();
}
