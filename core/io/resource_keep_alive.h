/**************************************************************************/
/*  resource_keep_alive.h                                                 */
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

#include "core/io/resource.h"
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "core/templates/list.h"

// ResourceCache only knows resources that something uses, they are freed with their last user.
// This holds on to loaded assets after that, until memory gets short. Going back to a level that
// was visited before then costs no loading. The least recently used assets go first.
class ResourceKeepAlive {
	static inline Mutex mutex;
	static inline List<Ref<Resource>> order; // Least recently used first.
	static inline HashMap<const Resource *, List<Ref<Resource>>::Element *> lookup;
	static inline bool enabled = false;
	static inline uint64_t min_free_memory = 0;
	static inline int max_count = 0;
	static inline int frames_to_check = 0;
	static inline uint32_t hits = 0;
	static inline uint32_t evictions = 0;

	static bool _should_keep(const Ref<Resource> &p_resource);
	static bool _is_unused(const Ref<Resource> &p_resource);
	static bool _is_memory_low();

public:
	static void initialize(); // After the project settings are loaded.
	static void set_enabled(bool p_enabled);
	static bool is_enabled() { return enabled; }

	static void touch(const Ref<Resource> &p_resource, bool p_was_cached); // Called for each load.
	static bool evict_one(); // Frees one unused asset. False if there is none.
	static void make_room(); // Frees unused assets until enough memory is free.
	static void frame(); // Called once per frame.
	static void clear();

	static int get_count();
	static uint32_t get_hits() { return hits; }
	static uint32_t get_evictions() { return evictions; }
};
