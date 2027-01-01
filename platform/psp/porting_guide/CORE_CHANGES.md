# Changes to the engine outside of `platform/psp`

Every change that the port makes to existing files, in the order in which it makes sense to do them, with the reason for each. Context lines show where a change belongs. The base is Godot 4.9-dev at commit [`b729a56c89`](https://github.com/godotengine/godot/commit/b729a56c899680fdc5093270d727c5c8f31479a9). In other versions, search for the surrounding code.

Changes of white space are left out. Most code is behind `#ifdef PSP_ENABLED` or a define of its own (`LAZY_CLASS_BINDING`, `COMPACT_BINDINGS`, `SILENT_ERROR_MACROS`), which only `platform/psp/detect.py` sets, so desktop builds are as before.

**Which of them are needed?** The first version that ran 2D games changed nine lines: group 1, `safe_refcount.h`, and soon after `worker_thread_pool.cpp`. Everything else saves memory or time, or is for 3D. For a PSP-2000 or later much of it is optional, for a PSP-1000 it is not. The [guide](README.md#10-memory) has the gains.

| # | Group | Files |
| --- | --- | --- |
| 1 | [The platform becomes known](#1-the-platform-becomes-known) | 3 |
| 2 | [Fixes for builds without threads](#2-fixes-for-builds-without-threads) | 7 |
| 3 | [LAZY_CLASS_BINDING](#3-lazy_class_binding) | 18 |
| 4 | [COMPACT_BINDINGS](#4-compact_bindings) | 11 |
| 5 | [SILENT_ERROR_MACROS](#5-silent_error_macros) | 1 |
| 6 | [Smaller first allocations](#6-smaller-first-allocations) | 3 |
| 7 | [Asset cache, and trying again when memory runs out](#7-asset-cache-and-trying-again-when-memory-runs-out) | 9 |
| 8 | [Start and shutdown](#8-start-and-shutdown) | 5 |
| 9 | [Parts left out of the core](#9-parts-left-out-of-the-core) | 5 |
| 10 | [GDScript: smaller syntax trees](#10-gdscript-smaller-syntax-trees) | 5 |
| 11 | [Modules](#11-modules) | 4 |
| 12 | [Interface and theme](#12-interface-and-theme) | 6 |
| 13 | [3D and rendering](#13-3d-and-rendering) | 7 |

## 1. The platform becomes known

Without the first two, SCons refuses `arch=mips32` and `Engine.get_architecture_name()` does not compile. The change in `os.cpp` adds the feature tag and leaves out the remote file system.

### `platform_methods.py`

```diff
@@ compatibility_platform_aliases = {
 
 # CPU architecture options.
-architectures = ["x86_32", "x86_64", "arm32", "arm64", "rv64", "ppc64", "wasm32", "loongarch64"]
+architectures = ["x86_32", "x86_64", "arm32", "arm64", "rv64", "ppc64", "wasm32", "loongarch64", "mips32"]
 architecture_aliases = {
     "x86": "x86_32",
```

### `core/config/engine.cpp`

```diff
@@ String Engine::get_architecture_name() const {
 #elif defined(__wasm32__)
 	return "wasm32";
+#elif defined(__mips__)
+	return "mips32";
 #endif
 }
```

### `core/os/os.cpp`

```diff
@@ bool OS::has_feature(const String &p_feature) {
 		return true;
 	}
+#elif defined(__mips__)
+	if (p_feature == "mips32") {
+		return true;
+	}
 #endif
 
@@ void OS::add_frame_delay(bool p_can_draw, bool p_wake_for_events) {
 
 Error OS::setup_remote_filesystem(const String &p_server_host, int p_port, const String &p_password, String &r_project_path) {
+#ifdef PSP_ENABLED
+	return ERR_UNAVAILABLE;
+#else
 	return default_rfs.synchronize_with_server(p_server_host, p_port, p_password, r_project_path);
+#endif
 }
```

## 2. Fixes for builds without threads

**Do these first, they are bugs or traps in any `threads=no` build.** `worker_thread_pool.cpp` leaks a `Group` for every group task, and physics starts several in each step: so a game runs out of memory after some time. `safe_refcount.h` refuses to compile without lock-free 64-bit atomics, which a build with one thread does not need. The command queues of rendering and physics reserve memory for other threads, and push commands that nobody else could run.

### `core/object/worker_thread_pool.cpp`

```diff
@@ void WorkerThreadPool::wait_for_group_task_completion(GroupID p_group) {
 	MutexLock task_lock(task_mutex); // This mutex is needed when Physics 2D and/or 3D is selected to run on a separate thread.
 	groups.erase(p_group);
+#else
+	// Tasks already ran when they were added, so only the group is left to clean up.
+	Group **groupp = groups.getptr(p_group);
+	ERR_FAIL_NULL_MSG(groupp, "Invalid Group ID.");
+	Group *group = *groupp;
+	if (group->finished.increment() == group->tasks_used + 1) {
+		group_allocator.free(group);
+	}
+	groups.erase(p_group);
 #endif
 }
```

### `core/templates/safe_refcount.h`

```diff
@@ class SafeNumeric {
 	std::atomic<T> value;
 
+#ifdef THREADS_ENABLED
 	static_assert(std::atomic<T>::is_always_lock_free);
+#endif // Without threads, 32-bit CPUs that lack 64-bit atomics are fine too.
 
 public:
```

### `core/templates/command_queue_mt.h`

```diff
@@ public:
 
 	CommandQueueMT() {
+#ifdef THREADS_ENABLED
 		command_mem.reserve(DEFAULT_COMMAND_MEM_SIZE_KB * 1024);
+#endif
 	}
 };
```

### `servers/rendering/rendering_server_default.h`

```diff
@@ public:
 
 #define WRITE_ACTION redraw_request();
+#ifdef THREADS_ENABLED
 #define ASYNC_COND_PUSH (Thread::get_caller_id() != server_thread)
 #define ASYNC_COND_PUSH_AND_RET (Thread::get_caller_id() != server_thread)
 #define ASYNC_COND_PUSH_AND_SYNC (Thread::get_caller_id() != server_thread)
+#else
+// Lets the compiler drop all code that queues commands.
+#define ASYNC_COND_PUSH false
+#define ASYNC_COND_PUSH_AND_RET false
+#define ASYNC_COND_PUSH_AND_SYNC false
+#endif
 
 #ifdef DEBUG_SYNC
```

### `servers/rendering/rendering_server_default.cpp`

```diff
@@
 #include "servers/display/display_server.h"
 #include "servers/rendering/renderer_canvas_cull.h"
+#ifdef PSP_ENABLED
+#include "platform/psp/rendering_method_psp.h"
+#else
 #include "servers/rendering/renderer_scene_cull.h"
+#endif
 #include "servers/rendering/rendering_device.h"
 #include "servers/rendering/rendering_server_globals.h"
@@ void RenderingServerDefault::_init() {
 	RSG::canvas = memnew(RendererCanvasCull);
 	RSG::viewport = memnew(RendererViewport);
+#ifdef PSP_ENABLED
+	RenderingMethodPSP *sr = RenderingMethodPSP::create();
+#else
 	RendererSceneCull *sr = memnew(RendererSceneCull);
+#endif
 	RSG::camera_attributes = memnew(RendererCameraAttributes);
 	RSG::scene = sr;
@@ void RenderingServerDefault::_init() {
 	RSG::fog = RSG::rasterizer->get_fog();
 	RSG::canvas_render = RSG::rasterizer->get_canvas();
+#ifndef PSP_ENABLED
 	sr->set_scene_render(RSG::rasterizer->get_scene());
+#endif
 }
```

### `servers/physics_2d/physics_server_2d_wrap_mt.h`

```diff
@@
 #include "servers/physics_2d/physics_server_2d.h"
 
+#ifdef THREADS_ENABLED
 #define ASYNC_COND_PUSH (Thread::get_caller_id() != server_thread && !(doing_sync.is_set() && Thread::is_main_thread()))
 #define ASYNC_COND_PUSH_AND_RET (Thread::get_caller_id() != server_thread && !(doing_sync.is_set() && Thread::is_main_thread()))
 #define ASYNC_COND_PUSH_AND_SYNC (Thread::get_caller_id() != server_thread && !(doing_sync.is_set() && Thread::is_main_thread()))
+#else
+// Lets the compiler drop all code that queues commands.
+#define ASYNC_COND_PUSH false
+#define ASYNC_COND_PUSH_AND_RET false
+#define ASYNC_COND_PUSH_AND_SYNC false
+#endif
 
 #ifdef DEBUG_SYNC
```

### `modules/godot_physics_2d/register_types.cpp`

```diff
@@ static PhysicsServer2D *_createGodotPhysics2DCallback() {
 	PhysicsServer2D *physics_server_2d = memnew(GodotPhysicsServer2D(using_threads));
 
+#ifdef THREADS_ENABLED
 	return memnew(PhysicsServer2DWrapMT(physics_server_2d, using_threads));
+#else
+	return physics_server_2d; // Nothing to wrap, all calls come from the same thread.
+#endif
 }
```

## 3. LAZY_CLASS_BINDING

Godot calls `_bind_methods()` of about 500 classes at the start, which fills hash maps with every method, property, signal and constant. This postpones it until something asks for a member of the class. Together with the smaller first allocations below it frees about 10 MiB, more than all other changes together.

How it works: `GDCLASS` stores a pointer to the class's bind function in its `GDType`. Each lookup calls `ensure_bound()` first, which binds the parents and then the class. The merged table with the members of all parents is gone too, a lookup walks up the parents and remembers the last results in a small cache.

**The trap:** some `_bind_methods()` do more than register members, for example theme items (`BIND_THEME_ITEM`), the `base_property_helper` of numbered properties, and project settings. An instance made before its class is bound then misses them, or crashes. These classes call `ensure_bound()` in their constructor or where the data is used. To find such classes, create every class without touching its members and draw all controls, as the test `controls` does.

### `core/object/gdtype.h`

```diff
@@ protected:
 	AHashMap<StringName, LocalVector<MethodBind *>> self_compatibility_method_map;
 
+#ifdef LAZY_CLASS_BINDING
+	/// Registers the members. Runs when somebody asks for them for the first time.
+	void (*binder)() = nullptr;
+
+	void _bind() const;
+#else
 	/// Contains all members that can be obtained or set with dot notation (`object.member`).
 	AHashMap<StringName, Member> _members;
+#endif
 	AHashMap<StringName, Member> _self_members;
 	LocalVector<const PropertyInfo *> ordered_self_properties;
 
+	// Including inherited ones.
+	const Member *_get_member(const StringName &p_name) const;
+	void _insert_member(const StringName &p_name, const Member &p_member);
+
 public:
 	GDType(const GDType *p_super_type, StringName p_name);
@@ public:
 
 	bool bind_compatibility_method(MethodBind *p_method);
-	const AHashMap<StringName, LocalVector<MethodBind *>> &get_self_compatibility_method_map() const { return self_compatibility_method_map; }
+	const AHashMap<StringName, LocalVector<MethodBind *>> &get_self_compatibility_method_map() const {
+		ensure_bound();
+		return self_compatibility_method_map;
+	}
 
 	void add_property(const PropertyInfo &p_pinfo, const StringName &p_setter, const StringName &p_getter, int p_index);
 	void add_to_ordered_properties(const PropertyInfo &p_pinfo);
-	const LocalVector<const PropertyInfo *> &get_ordered_self_properties() const { return ordered_self_properties; }
+	const LocalVector<const PropertyInfo *> &get_ordered_self_properties() const {
+		ensure_bound();
+		return ordered_self_properties;
+	}
 
 	// Access
+#ifdef LAZY_CLASS_BINDING
+	void set_binder(void (*p_binder)()) { binder = p_binder; }
+	_FORCE_INLINE_ void ensure_bound() const {
+		if (unlikely(init_state == InitState::UNINITIALIZED && binder)) {
+			_bind();
+		}
+	}
+
+	/// Looks like a map of all members, but walks through the super types instead of
+	/// keeping a copy of their members in each type.
+	class MemberView {
+		const GDType *type;
+		bool no_inheritance;
+
+	public:
+		class Iterator {
+			const GDType *type;
+			bool no_inheritance;
+			AHashMap<StringName, Member>::ConstIterator it;
+
+			void _skip_empty() {
+				while (!it) {
+					type = no_inheritance ? nullptr : type->super_type;
+					if (!type) {
+						return;
+					}
+					type->ensure_bound();
+					it = type->_self_members.begin();
+				}
+			}
+
+		public:
+			const KeyValue<StringName, Member> &operator*() const { return *it; }
+			Iterator &operator++() {
+				++it;
+				_skip_empty();
+				return *this;
+			}
+			bool operator!=(const Iterator &p_other) const { return type != p_other.type || (type && it != p_other.it); }
+			Iterator() :
+					type(nullptr), no_inheritance(true) {}
+			Iterator(const GDType *p_type, bool p_no_inheritance) :
+					type(p_type), no_inheritance(p_no_inheritance), it(p_type->_self_members.begin()) { _skip_empty(); }
+		};
+
+		Iterator begin() const { return Iterator(type, no_inheritance); }
+		Iterator end() const { return Iterator(); }
+		const Member *getptr(const StringName &p_name) const { return no_inheritance ? type->_self_members.getptr(p_name) : type->_get_member(p_name); }
+		bool has(const StringName &p_name) const { return getptr(p_name) != nullptr; }
+		const Member &operator[](const StringName &p_name) const {
+			const Member *member = getptr(p_name);
+			CRASH_COND(!member);
+			return *member;
+		}
+		MemberView(const GDType *p_type, bool p_no_inheritance) :
+				type(p_type), no_inheritance(p_no_inheritance) {}
+	};
+	friend class MemberView;
+	friend class MemberView::Iterator;
+
+	MemberView members(bool p_no_inheritance = false) const {
+		ensure_bound();
+		return MemberView(this, p_no_inheritance);
+	}
+#else
+	_FORCE_INLINE_ void ensure_bound() const {}
 	const AHashMap<StringName, Member> &members(bool p_no_inheritance = false) const { return p_no_inheritance ? _self_members : _members; }
+#endif
 	const EnumInfo *get_integer_constant_enum(const StringName &p_name, bool p_no_inheritance = false) const;
 };
```

### `core/object/gdtype.cpp`

```diff
@@ GDType::~GDType() {
 }
 
+#ifdef LAZY_CLASS_BINDING
+void GDType::_bind() const {
+	GDType *type = const_cast<GDType *>(this);
+	type->initialize();
+	binder();
+	finalize();
+}
+
+const GDType::Member *GDType::_get_member(const StringName &p_name) const {
+	// Members of finalized types stay where they are, so repeated lookups can skip the walk.
+	// Failed ones are not remembered: nothing keeps their name alive.
+	struct CacheEntry {
+		const GDType *type = nullptr;
+		const void *name = nullptr;
+		const Member *member = nullptr;
+	};
+	static constexpr uint32_t CACHE_SIZE = 256;
+	static CacheEntry cache[CACHE_SIZE];
+
+	const void *id = p_name.data_unique_pointer();
+	CacheEntry &entry = cache[(uint32_t)(((uintptr_t)id >> 3) ^ ((uintptr_t)this >> 4)) % CACHE_SIZE];
+	if (entry.type == this && entry.name == id) {
+		return entry.member;
+	}
+	for (const GDType *type = this; type; type = type->super_type) {
+		type->ensure_bound();
+		const Member *member = type->_self_members.getptr(p_name);
+		if (member) {
+			if (type->init_state == InitState::FINALIZED && init_state == InitState::FINALIZED) {
+				entry = { this, id, member };
+			}
+			return member;
+		}
+	}
+	return nullptr;
+}
+#else
+const GDType::Member *GDType::_get_member(const StringName &p_name) const {
+	return _members.getptr(p_name);
+}
+#endif
+
+void GDType::_insert_member(const StringName &p_name, const Member &p_member) {
+#ifndef LAZY_CLASS_BINDING
+	_members.insert(p_name, p_member);
+#endif
+	_self_members.insert(p_name, p_member);
+}
+
 void GDType::initialize() {
 	ERR_FAIL_COND(init_state != InitState::UNINITIALIZED);
@@ void GDType::initialize() {
 
 	if (super_type) {
+		super_type->ensure_bound();
 		if (super_type->init_state != InitState::FINALIZED) {
 			// Now that a subtype is registered, the supertype cannot change anymore.
@@ void GDType::initialize() {
 		}
 
+#ifndef LAZY_CLASS_BINDING
 		_members = super_type->_members;
+#endif
 	}
 
@@ void GDType::bind_integer_constant(const StringName &p_enum, const StringName &p
 	ERR_FAIL_COND(Thread::get_caller_id() != owning_thread_id);
 	ERR_FAIL_COND(init_state != InitState::MUTABLE);
-	ERR_FAIL_COND_MSG(_members.has(p_name), vformat("Object '%s' already has member '%s'.", get_name(), p_name));
+	ERR_FAIL_COND_MSG(_get_member(p_name), vformat("Object '%s' already has member '%s'.", get_name(), p_name));
 
 	EnumInfo *enum_info = nullptr;
@@ void GDType::bind_integer_constant(const StringName &p_enum, const StringName &p
 
 		const Member *enum_member = _self_members.getptr(enum_name);
-		ERR_FAIL_COND_MSG(!enum_member && _members.has(enum_name), vformat("Cannot bind integer constant '%s' to enum '%s' from class '%s' because the enum belongs to a parent class.", p_name, enum_name, get_name()));
+		ERR_FAIL_COND_MSG(!enum_member && _get_member(enum_name), vformat("Cannot bind integer constant '%s' to enum '%s' from class '%s' because the enum belongs to a parent class.", p_name, enum_name, get_name()));
 		ERR_FAIL_COND_MSG(enum_member && enum_member->type != Member::Type::ENUM, vformat("Object '%s' already has member '%s'.", get_name(), enum_name));
 
@@ void GDType::bind_integer_constant(const StringName &p_enum, const StringName &p
 			enum_info->is_bitfield = p_is_bitfield;
 			enum_info->values.insert(p_name, p_constant);
-			_self_members.insert(enum_name, Member::create_enum(enum_info));
-			_members.insert(enum_name, Member::create_enum(enum_info));
+			_insert_member(enum_name, Member::create_enum(enum_info));
 		}
 	}
 
 	Member::IntegerConstant entry{ p_constant, enum_info };
-	_members.insert(p_name, Member::create_integer_constant(entry));
-	_self_members.insert(p_name, Member::create_integer_constant(entry));
+	_insert_member(p_name, Member::create_integer_constant(entry));
 }
 
@@ void GDType::add_signal(MethodInfo p_signal) {
 
 	const StringName signal_name(p_signal.name);
-	ERR_FAIL_COND_MSG(_members.has(signal_name), vformat("Object '%s' already has member '%s'.", get_name(), signal_name));
+	ERR_FAIL_COND_MSG(_get_member(signal_name), vformat("Object '%s' already has member '%s'.", get_name(), signal_name));
 
 	const MethodInfo *ptr = memnew(MethodInfo(std::move(p_signal)));
 
-	_members.insert(ptr->name, Member::create_signal(ptr));
-	_self_members.insert(ptr->name, Member::create_signal(ptr));
+	_insert_member(ptr->name, Member::create_signal(ptr));
 }
 
@@ bool GDType::bind_method(MethodBind *p_method, bool p_take_ownership) {
 	ERR_FAIL_COND_V(init_state != InitState::MUTABLE, false);
 
-	if (_members.has(p_method->get_name())) {
+	if (_get_member(p_method->get_name())) {
 		ERR_PRINT(vformat("Object '%s' already has member '%s'.", get_name(), p_method->get_name()));
 		if (p_take_ownership) {
@@ bool GDType::bind_method(MethodBind *p_method, bool p_take_ownership) {
 		owned_method_map.push_back(p_method);
 	}
-	_members.insert(p_method->get_name(), Member::create_method(p_method));
-	_self_members.insert(p_method->get_name(), Member::create_method(p_method));
+	_insert_member(p_method->get_name(), Member::create_method(p_method));
 
 	return true;
@@ void GDType::add_property(const PropertyInfo &p_pinfo, const StringName &p_sette
 	ERR_FAIL_COND(init_state != InitState::MUTABLE);
 
-	ERR_FAIL_COND_MSG(_members.has(p_pinfo.name), vformat("Object '%s' already has member '%s'.", get_name(), p_pinfo.name));
+	ERR_FAIL_COND_MSG(_get_member(p_pinfo.name), vformat("Object '%s' already has member '%s'.", get_name(), p_pinfo.name));
 
 	const MethodBind *mb_set = nullptr;
 	if (p_setter) {
-		const Member *set_member = _members.getptr(p_setter);
+		const Member *set_member = _get_member(p_setter);
 
 		ERR_FAIL_COND_MSG(!set_member || set_member->type != Member::Type::METHOD, vformat("Invalid setter '%s::%s' for property '%s'.", get_name(), p_setter, p_pinfo.name));
@@ void GDType::add_property(const PropertyInfo &p_pinfo, const StringName &p_sette
 	const MethodBind *mb_get = nullptr;
 	if (p_getter) {
-		const Member *get_member = _members.getptr(p_getter);
+		const Member *get_member = _get_member(p_getter);
 
 		ERR_FAIL_COND_MSG(!get_member || get_member->type != Member::Type::METHOD, vformat("Invalid getter '%s::%s' for property '%s'.", get_name(), p_getter, p_pinfo.name));
@@ void GDType::add_property(const PropertyInfo &p_pinfo, const StringName &p_sette
 	psg.index = p_index;
 
-	_members.insert(p_pinfo.name, Member::create_property(psg));
-	_self_members.insert(p_pinfo.name, Member::create_property(psg));
+	_insert_member(p_pinfo.name, Member::create_property(psg));
 	ordered_self_properties.push_back(info);
 }
```

### `core/object/object.h`

```diff
@@
 #include "core/variant/variant.h"
 
+#ifdef LAZY_CLASS_BINDING
+// Only when the members of the class are used. This saves memory and startup time, but code
+// that relies on side effects of _bind_methods has to call ensure_bound() first.
+#define GDTYPE_BIND_MEMBERS(m_gdtype, m_function) \
+	m_gdtype.set_binder(m_function);
+#else
+#define GDTYPE_BIND_MEMBERS(m_gdtype, m_function) \
+	m_gdtype.initialize(); \
+	m_function(); \
+	m_gdtype.finalize();
+#endif
+
 #define ADD_SIGNAL(m_signal) get_gdtype_static_mutable().add_signal(m_signal)
 #define ADD_PROPERTY(m_property, m_setter, m_getter) ::ClassDB::add_property(get_class_static(), m_property, StringName(m_setter), StringName(m_getter))
@@ protected: \
 		return &m_class::_bind_compatibility_methods; \
 	} \
+\
+	static void _bind_class_members() { \
+		if (m_class::_get_bind_methods() != m_inherits::_get_bind_methods()) { \
+			_bind_methods(); \
+		} \
+		if (m_class::_get_bind_compatibility_methods() != m_inherits::_get_bind_compatibility_methods()) { \
+			_bind_compatibility_methods(); \
+		} \
+	} \
 \
 public: \
@@ public: \
 		m_inherits::initialize_class(); \
 		_add_class_to_classdb(get_gdtype_static_mutable(), &super_type::get_gdtype_static()); \
-		get_gdtype_static_mutable().initialize(); \
-		if (m_class::_get_bind_methods() != m_inherits::_get_bind_methods()) { \
-			_bind_methods(); \
-		} \
-		if (m_class::_get_bind_compatibility_methods() != m_inherits::_get_bind_compatibility_methods()) { \
-			_bind_compatibility_methods(); \
-		} \
-		get_gdtype_static_mutable().finalize(); \
+		GDTYPE_BIND_MEMBERS(get_gdtype_static_mutable(), _bind_class_members) \
 		initialized.set(); \
 	} \
@@ protected:
 	static void _bind_methods();
 	static void _bind_compatibility_methods();
+	static void _bind_class_members() {
+		_bind_methods();
+		_bind_compatibility_methods();
+	}
 	bool _set(const StringName &p_name, const Variant &p_property) { return false; }
 	bool _get(const StringName &p_name, Variant &r_property) const { return false; }
```

### `core/object/object.cpp`

```diff
@@ void Object::initialize_class() {
 	}
 	_add_class_to_classdb(get_gdtype_static_mutable(), nullptr);
-	get_gdtype_static_mutable().initialize();
-	_bind_methods();
-	_bind_compatibility_methods();
-	get_gdtype_static_mutable().finalize();
+	GDTYPE_BIND_MEMBERS(get_gdtype_static_mutable(), _bind_class_members)
 	initialized.set();
 }
```

### `core/object/class_db.cpp`

```diff
@@ bool ClassDB::is_default_array_arg(const Array &p_array) {
 ClassDB::Locker::Lock::Lock(Locker::State p_state) {
 	DEV_ASSERT(p_state != STATE_UNLOCKED);
+#ifdef LAZY_CLASS_BINDING
+	// Any query can end up binding a class, and there is only one thread.
+	return;
+#endif
 	if (p_state == STATE_READ) {
 		if (Locker::thread_state == STATE_UNLOCKED) {
```

### `scene/theme/theme_db.cpp`

```diff
@@ void ThemeDB::update_class_instance_items(Node *p_instance) {
 	ERR_FAIL_NULL(p_instance);
 
+	p_instance->get_gdtype().ensure_bound(); // Theme items are registered in _bind_methods.
+
 	// Use the hierarchy to initialize all inherited theme caches. Setters carry the necessary
 	// context and will set the values appropriately.
@@ void ThemeDB::get_class_list(HashSet<StringName> &r_list) const {
 
 void ThemeDB::get_class_items(const StringName &p_class_name, List<ThemeItemBind> *r_list, bool p_include_inherited, Theme::DataType p_filter_type) {
+	const ObjectGDType *gdtype = ClassDB::get_gdtype(p_class_name);
+	if (gdtype) {
+		gdtype->ensure_bound(); // Theme items are registered in _bind_methods.
+	}
+
 	List<StringName> class_hierarchy;
 	StringName class_name = p_class_name;
```

### `scene/gui/file_dialog.cpp`

```diff
@@ FileDialog::FileDialog() {
 	}
 
+	get_gdtype_static().ensure_bound(); // Fills base_property_helper.
 	property_helper.setup_for_instance(base_property_helper, this);
 }
```

### `scene/gui/item_list.cpp`

```diff
@@ ItemList::ItemList() {
 	set_clip_contents(true);
 
+	get_gdtype_static().ensure_bound(); // Fills base_property_helper.
 	property_helper.setup_for_instance(base_property_helper, this);
 }
```

### `scene/gui/menu_button.cpp`

```diff
@@ MenuButton::MenuButton(const String &p_text) :
 	popup->connect("popup_hide", callable_mp(this, &MenuButton::_popup_visibility_changed).bind(false));
 
+	get_gdtype_static().ensure_bound(); // Fills base_property_helper.
 	property_helper.setup_for_instance(base_property_helper, this);
 }
```

### `scene/gui/option_button.cpp`

```diff
@@ OptionButton::OptionButton(const String &p_text) :
 	popup->connect("popup_hide", callable_mp((BaseButton *)this, &BaseButton::set_pressed).bind(false));
 
+	get_gdtype_static().ensure_bound(); // Fills base_property_helper.
 	property_helper.setup_for_instance(base_property_helper, this);
 }
```

### `scene/gui/popup_menu.cpp`

```diff
@@ PopupMenu::PopupMenu() {
 	add_child(close_suspended_timer, false, INTERNAL_MODE_FRONT);
 
+	get_gdtype_static().ensure_bound(); // Fills base_property_helper.
 	property_helper.setup_for_instance(base_property_helper, this);
```

### `scene/gui/scroll_container.cpp`

```diff
@@ bool ScrollContainer::child_has_focus() {
 
 ScrollContainer::ScrollContainer() {
+	get_gdtype_static().ensure_bound(); // Defines the project setting that is used below.
 	scroll_hint_top_left = memnew(TextureRect);
 	scroll_hint_top_left->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
```

### `scene/gui/tab_bar.cpp`

```diff
@@ TabBar::TabBar() {
 	add_child(hover_switch_delay, false, INTERNAL_MODE_FRONT);
 
+	get_gdtype_static().ensure_bound(); // Fills base_property_helper.
 	property_helper.setup_for_instance(base_property_helper, this);
 }
```

### `scene/gui/tab_container.cpp`

```diff
@@ TabContainer::TabContainer() {
 	tab_bar->connect("active_tab_rearranged", callable_mp(this, &TabContainer::_on_active_tab_rearranged));
 
+	get_gdtype_static().ensure_bound(); // Fills base_property_helper.
 	property_helper.setup_for_instance(base_property_helper, this);
 	property_helper.enable_out_of_bounds_assign();
```

### `scene/resources/3d/mesh_library.cpp`

```diff
@@ void MeshLibrary::_bind_methods() {
 
 MeshLibrary::MeshLibrary() {
+	get_gdtype_static().ensure_bound(); // Fills base_property_helper.
 	property_helper.setup_for_instance(base_property_helper, this);
 	property_helper.enable_out_of_bounds_assign();
```

### `scene/resources/audio/audio_stream_randomizer.cpp`

```diff
@@ void AudioStreamRandomizer::_bind_methods() {
 
 AudioStreamRandomizer::AudioStreamRandomizer() {
+	get_gdtype_static().ensure_bound(); // Fills base_property_helper.
 	property_helper.setup_for_instance(base_property_helper, this);
 }
```

### `scene/resources/curve.cpp`

```diff
@@ const char *Curve::SIGNAL_DOMAIN_CHANGED = "domain_changed";
 
 Curve::Curve() {
+	get_gdtype_static().ensure_bound(); // Fills base_property_helper.
 	property_helper.setup_for_instance(base_property_helper, this);
 }
@@ void Curve2D::_bind_methods() {
 
 Curve2D::Curve2D() {
+	get_gdtype_static().ensure_bound(); // Fills base_property_helper.
 	property_helper.setup_for_instance(base_property_helper, this);
 }
@@ void Curve3D::_bind_methods() {
 
 Curve3D::Curve3D() {
+	get_gdtype_static().ensure_bound(); // Fills base_property_helper.
 	property_helper.setup_for_instance(base_property_helper, this);
 }
```

### `scene/resources/label_settings.h`

```diff
@@ public:
 
 	LabelSettings() {
+		get_gdtype_static().ensure_bound(); // Fills the base property helpers.
 		stacked_outline_property_helper.setup_for_instance(stacked_outline_base_property_helper, this);
 		stacked_shadow_property_helper.setup_for_instance(stacked_shadow_base_property_helper, this);
```

## 4. COMPACT_BINDINGS

Each bound method has up to three generated ways to be called: with `Variant`s and checks, with `Variant`s that the GDScript compiler checked, and with raw pointers for GDExtension and C#. The last one is removed, and the second goes through the first. For built-in types (`String`, `Array`, `Vector2`...), the generated functions of every method are replaced by constant tables and one shared function. Scripts run at the same speed.

This also means: **no GDExtension and no C#**.

### `core/object/method_bind.h`

```diff
@@ public:
 
 	virtual Variant call(Object *p_object, const Variant **p_args, int p_arg_count, Callable::CallError &r_error) const = 0;
+#ifdef COMPACT_BINDINGS
+	// One implementation for all methods, in place of two more functions for each signature.
+	virtual void validated_call(Object *p_object, const Variant **p_args, Variant *r_ret) const;
+	virtual void ptrcall(Object *p_object, const void **p_args, void *r_ret) const;
+#else
 	virtual void validated_call(Object *p_object, const Variant **p_args, Variant *r_ret) const = 0;
 
 	virtual void ptrcall(Object *p_object, const void **p_args, void *r_ret) const = 0;
+#endif
 
 	StringName get_name() const;
```

### `core/object/method_bind.cpp`

```diff
@@ MethodBind::~MethodBind() {
 	}
 }
+
+#ifdef COMPACT_BINDINGS
+void MethodBind::validated_call(Object *p_object, const Variant **p_args, Variant *r_ret) const {
+	Callable::CallError error;
+	if (r_ret) {
+		*r_ret = call(p_object, p_args, argument_count, error);
+	} else {
+		call(p_object, p_args, argument_count, error);
+	}
+}
+
+void MethodBind::ptrcall(Object *p_object, const void **p_args, void *r_ret) const {
+	ERR_FAIL_MSG("ptrcall is not available in this build.");
+}
+#endif // COMPACT_BINDINGS
```

### `core/object/method_bind_common.h`

```diff
@@ public:
 	}
 
+#ifndef COMPACT_BINDINGS
 	virtual void validated_call(Object *p_object, const Variant **p_args, Variant *r_ret) const override {
 #ifdef TOOLS_ENABLED
@@ public:
 #endif
 	}
+#endif // COMPACT_BINDINGS
 
 	MethodBindT(void (MB_T::*p_method)(P...)) {
@@ public:
 	}
 
+#ifndef COMPACT_BINDINGS
 	virtual void validated_call(Object *p_object, const Variant **p_args, Variant *r_ret) const override {
 #ifdef TOOLS_ENABLED
@@ public:
 #endif
 	}
+#endif // COMPACT_BINDINGS
 
 	MethodBindTC(void (MB_T::*p_method)(P...) const) {
@@ public:
 	}
 
+#ifndef COMPACT_BINDINGS
 	virtual void validated_call(Object *p_object, const Variant **p_args, Variant *r_ret) const override {
 #ifdef TOOLS_ENABLED
@@ public:
 #endif
 	}
+#endif // COMPACT_BINDINGS
 
 	MethodBindTR(R (MB_T::*p_method)(P...)) {
@@ public:
 	}
 
+#ifndef COMPACT_BINDINGS
 	virtual void validated_call(Object *p_object, const Variant **p_args, Variant *r_ret) const override {
 #ifdef TOOLS_ENABLED
@@ public:
 #endif
 	}
+#endif // COMPACT_BINDINGS
 
 	MethodBindTRC(R (MB_T::*p_method)(P...) const) {
@@ public:
 	}
 
+#ifndef COMPACT_BINDINGS
 	virtual void validated_call(Object *p_object, const Variant **p_args, Variant *r_ret) const override {
 		call_with_validated_variant_args_static_method(function, p_args);
@@ public:
 		call_with_ptr_args_static_method(function, p_args);
 	}
+#endif // COMPACT_BINDINGS
 
 	MethodBindTS(void (*p_function)(P...)) {
@@ public:
 	}
 
+#ifndef COMPACT_BINDINGS
 	virtual void validated_call(Object *p_object, const Variant **p_args, Variant *r_ret) const override {
 		call_with_validated_variant_args_static_method_ret(function, p_args, r_ret);
@@ public:
 		call_with_ptr_args_static_method_ret(function, p_args, r_ret);
 	}
+#endif // COMPACT_BINDINGS
 
 	MethodBindTRS(R (*p_function)(P...)) {
```

### `core/variant/variant_call.cpp`

```diff
@@ static _FORCE_INLINE_ void vc_convert_ptrcall(void (T::*p_method)(P...) const, v
 
 template <typename R, typename T, typename... P>
-static _FORCE_INLINE_ int vc_get_argument_count(R (T::*p_method)(P...)) {
+static constexpr _FORCE_INLINE_ int vc_get_argument_count(R (T::*p_method)(P...)) {
 	return sizeof...(P);
 }
 template <typename R, typename T, typename... P>
-static _FORCE_INLINE_ int vc_get_argument_count(R (T::*p_method)(P...) const) {
+static constexpr _FORCE_INLINE_ int vc_get_argument_count(R (T::*p_method)(P...) const) {
 	return sizeof...(P);
 }
 
 template <typename T, typename... P>
-static _FORCE_INLINE_ int vc_get_argument_count(void (T::*p_method)(P...)) {
+static constexpr _FORCE_INLINE_ int vc_get_argument_count(void (T::*p_method)(P...)) {
 	return sizeof...(P);
 }
 
 template <typename T, typename... P>
-static _FORCE_INLINE_ int vc_get_argument_count(void (T::*p_method)(P...) const) {
+static constexpr _FORCE_INLINE_ int vc_get_argument_count(void (T::*p_method)(P...) const) {
 	return sizeof...(P);
 }
 
 template <typename R, typename T, typename... P>
-static _FORCE_INLINE_ int vc_get_argument_count(R (*p_method)(T *, P...)) {
+static constexpr _FORCE_INLINE_ int vc_get_argument_count(R (*p_method)(T *, P...)) {
 	return sizeof...(P);
 }
 
 template <typename R, typename... P>
-static _FORCE_INLINE_ int vc_get_argument_count_static(R (*p_method)(P...)) {
+static constexpr _FORCE_INLINE_ int vc_get_argument_count_static(R (*p_method)(P...)) {
 	return sizeof...(P);
 }
@@ static _FORCE_INLINE_ Variant::Type vc_get_argument_type_static(R (*p_method)(P.
 
 template <typename R, typename T, typename... P>
-static _FORCE_INLINE_ Variant::Type vc_get_return_type(R (T::*p_method)(P...)) {
+static constexpr _FORCE_INLINE_ Variant::Type vc_get_return_type(R (T::*p_method)(P...)) {
 	return GetTypeInfo<R>::VARIANT_TYPE;
 }
 
 template <typename R, typename T, typename... P>
-static _FORCE_INLINE_ Variant::Type vc_get_return_type(R (T::*p_method)(P...) const) {
+static constexpr _FORCE_INLINE_ Variant::Type vc_get_return_type(R (T::*p_method)(P...) const) {
 	return GetTypeInfo<R>::VARIANT_TYPE;
 }
 
 template <typename T, typename... P>
-static _FORCE_INLINE_ Variant::Type vc_get_return_type(void (T::*p_method)(P...)) {
+static constexpr _FORCE_INLINE_ Variant::Type vc_get_return_type(void (T::*p_method)(P...)) {
 	return Variant::NIL;
 }
 
 template <typename T, typename... P>
-static _FORCE_INLINE_ Variant::Type vc_get_return_type(void (T::*p_method)(P...) const) {
+static constexpr _FORCE_INLINE_ Variant::Type vc_get_return_type(void (T::*p_method)(P...) const) {
 	return Variant::NIL;
 }
 
 template <typename R, typename... P>
-static _FORCE_INLINE_ Variant::Type vc_get_return_type(R (*p_method)(P...)) {
+static constexpr _FORCE_INLINE_ Variant::Type vc_get_return_type(R (*p_method)(P...)) {
 	return GetTypeInfo<R>::VARIANT_TYPE;
 }
 
 template <typename... P>
-static _FORCE_INLINE_ Variant::Type vc_get_return_type(void (*p_method)(P...)) {
+static constexpr _FORCE_INLINE_ Variant::Type vc_get_return_type(void (*p_method)(P...)) {
 	return Variant::NIL;
 }
 
 template <typename R, typename T, typename... P>
-static _FORCE_INLINE_ bool vc_has_return_type(R (T::*p_method)(P...)) {
+static constexpr _FORCE_INLINE_ bool vc_has_return_type(R (T::*p_method)(P...)) {
 	return true;
 }
 template <typename R, typename T, typename... P>
-static _FORCE_INLINE_ bool vc_has_return_type(R (T::*p_method)(P...) const) {
+static constexpr _FORCE_INLINE_ bool vc_has_return_type(R (T::*p_method)(P...) const) {
 	return true;
 }
 
 template <typename T, typename... P>
-static _FORCE_INLINE_ bool vc_has_return_type(void (T::*p_method)(P...)) {
+static constexpr _FORCE_INLINE_ bool vc_has_return_type(void (T::*p_method)(P...)) {
 	return false;
 }
 
 template <typename T, typename... P>
-static _FORCE_INLINE_ bool vc_has_return_type(void (T::*p_method)(P...) const) {
+static constexpr _FORCE_INLINE_ bool vc_has_return_type(void (T::*p_method)(P...) const) {
 	return false;
 }
 
 template <typename... P>
-static _FORCE_INLINE_ bool vc_has_return_type_static(void (*p_method)(P...)) {
+static constexpr _FORCE_INLINE_ bool vc_has_return_type_static(void (*p_method)(P...)) {
 	return false;
 }
 
 template <typename R, typename... P>
-static _FORCE_INLINE_ bool vc_has_return_type_static(R (*p_method)(P...)) {
+static constexpr _FORCE_INLINE_ bool vc_has_return_type_static(R (*p_method)(P...)) {
 	return true;
 }
 
 template <typename R, typename T, typename... P>
-static _FORCE_INLINE_ bool vc_is_const(R (T::*p_method)(P...)) {
+static constexpr _FORCE_INLINE_ bool vc_is_const(R (T::*p_method)(P...)) {
 	return false;
 }
 template <typename R, typename T, typename... P>
-static _FORCE_INLINE_ bool vc_is_const(R (T::*p_method)(P...) const) {
+static constexpr _FORCE_INLINE_ bool vc_is_const(R (T::*p_method)(P...) const) {
 	return true;
 }
 
 template <typename T, typename... P>
-static _FORCE_INLINE_ bool vc_is_const(void (T::*p_method)(P...)) {
+static constexpr _FORCE_INLINE_ bool vc_is_const(void (T::*p_method)(P...)) {
 	return false;
 }
 
 template <typename T, typename... P>
-static _FORCE_INLINE_ bool vc_is_const(void (T::*p_method)(P...) const) {
+static constexpr _FORCE_INLINE_ bool vc_is_const(void (T::*p_method)(P...) const) {
 	return true;
 }
 
 template <typename R, typename T, typename... P>
-static _FORCE_INLINE_ Variant::Type vc_get_base_type(R (T::*p_method)(P...)) {
+static constexpr _FORCE_INLINE_ Variant::Type vc_get_base_type(R (T::*p_method)(P...)) {
 	return GetTypeInfo<T>::VARIANT_TYPE;
 }
 template <typename R, typename T, typename... P>
-static _FORCE_INLINE_ Variant::Type vc_get_base_type(R (T::*p_method)(P...) const) {
+static constexpr _FORCE_INLINE_ Variant::Type vc_get_base_type(R (T::*p_method)(P...) const) {
 	return GetTypeInfo<T>::VARIANT_TYPE;
 }
 
 template <typename T, typename... P>
-static _FORCE_INLINE_ Variant::Type vc_get_base_type(void (T::*p_method)(P...)) {
+static constexpr _FORCE_INLINE_ Variant::Type vc_get_base_type(void (T::*p_method)(P...)) {
 	return GetTypeInfo<T>::VARIANT_TYPE;
 }
 
 template <typename T, typename... P>
-static _FORCE_INLINE_ Variant::Type vc_get_base_type(void (T::*p_method)(P...) const) {
+static constexpr _FORCE_INLINE_ Variant::Type vc_get_base_type(void (T::*p_method)(P...) const) {
 	return GetTypeInfo<T>::VARIANT_TYPE;
 }
@@ static _FORCE_INLINE_ Variant::Type vc_get_base_type(void (T::*p_method)(P...) c
 			vc_ptrcall(m_method_ptr, p_base, p_args, r_ret); \
 		} \
-		static int get_argument_count() { \
+		static constexpr int get_argument_count() { \
 			return vc_get_argument_count(m_method_ptr); \
 		} \
@@ static _FORCE_INLINE_ Variant::Type vc_get_base_type(void (T::*p_method)(P...) c
 			return vc_get_argument_type(m_method_ptr, p_arg); \
 		} \
-		static Variant::Type get_return_type() { \
+		static constexpr Variant::Type get_return_type() { \
 			return vc_get_return_type(m_method_ptr); \
 		} \
-		static bool has_return_type() { \
+		static constexpr bool has_return_type() { \
 			return vc_has_return_type(m_method_ptr); \
 		} \
-		static bool is_const() { \
+		static constexpr bool is_const() { \
 			return vc_is_const(m_method_ptr); \
 		} \
-		static bool is_static() { \
+		static constexpr bool is_static() { \
 			return false; \
 		} \
-		static bool is_vararg() { \
+		static constexpr bool is_vararg() { \
 			return false; \
 		} \
-		static Variant::Type get_base_type() { \
+		static constexpr Variant::Type get_base_type() { \
 			return vc_get_base_type(m_method_ptr); \
 		} \
-		static StringName get_name() { \
+		static constexpr const char *get_name() { \
 			return #m_exposed_name; \
 		} \
@@ static _FORCE_INLINE_ Variant::Type vc_get_base_type(void (T::*p_method)(P...) c
 			vc_convert_ptrcall<m_class>(m_method_ptr, p_base, p_args, r_ret); \
 		} \
-		static int get_argument_count() { \
+		static constexpr int get_argument_count() { \
 			return vc_get_argument_count(m_method_ptr); \
 		} \
@@ static _FORCE_INLINE_ Variant::Type vc_get_base_type(void (T::*p_method)(P...) c
 			return vc_get_argument_type(m_method_ptr, p_arg); \
 		} \
-		static Variant::Type get_return_type() { \
+		static constexpr Variant::Type get_return_type() { \
 			return vc_get_return_type(m_method_ptr); \
 		} \
-		static bool has_return_type() { \
+		static constexpr bool has_return_type() { \
 			return vc_has_return_type(m_method_ptr); \
 		} \
-		static bool is_const() { \
+		static constexpr bool is_const() { \
 			return vc_is_const(m_method_ptr); \
 		} \
-		static bool is_static() { \
+		static constexpr bool is_static() { \
 			return false; \
 		} \
-		static bool is_vararg() { \
+		static constexpr bool is_vararg() { \
 			return false; \
 		} \
-		static Variant::Type get_base_type() { \
+		static constexpr Variant::Type get_base_type() { \
 			return GetTypeInfo<m_class>::VARIANT_TYPE; \
 		} \
-		static StringName get_name() { \
+		static constexpr const char *get_name() { \
 			return #m_exposed_name; \
 		} \
@@ static _FORCE_INLINE_ void vc_static_ptrcall(void (*p_method)(P...), const void
 			vc_static_ptrcall(m_method_ptr, p_args, r_ret); \
 		} \
-		static int get_argument_count() { \
+		static constexpr int get_argument_count() { \
 			return vc_get_argument_count_static(m_method_ptr); \
 		} \
@@ static _FORCE_INLINE_ void vc_static_ptrcall(void (*p_method)(P...), const void
 			return vc_get_argument_type_static(m_method_ptr, p_arg); \
 		} \
-		static Variant::Type get_return_type() { \
+		static constexpr Variant::Type get_return_type() { \
 			return vc_get_return_type(m_method_ptr); \
 		} \
-		static bool has_return_type() { \
+		static constexpr bool has_return_type() { \
 			return vc_has_return_type_static(m_method_ptr); \
 		} \
-		static bool is_const() { \
+		static constexpr bool is_const() { \
 			return false; \
 		} \
-		static bool is_static() { \
+		static constexpr bool is_static() { \
 			return true; \
 		} \
-		static bool is_vararg() { \
+		static constexpr bool is_vararg() { \
 			return false; \
 		} \
-		static Variant::Type get_base_type() { \
+		static constexpr Variant::Type get_base_type() { \
 			return GetTypeInfo<m_class>::VARIANT_TYPE; \
 		} \
-		static StringName get_name() { \
+		static constexpr const char *get_name() { \
 			return #m_exposed_name; \
 		} \
@@ static _FORCE_INLINE_ void vc_ptrcall(void (*p_method)(T *, P...), void *p_base,
 			vc_ptrcall(m_method_ptr, p_base, p_args, r_ret); \
 		} \
-		static int get_argument_count() { \
+		static constexpr int get_argument_count() { \
 			return vc_get_argument_count(m_method_ptr); \
 		} \
@@ static _FORCE_INLINE_ void vc_ptrcall(void (*p_method)(T *, P...), void *p_base,
 			return vc_get_argument_type(m_method_ptr, p_arg); \
 		} \
-		static Variant::Type get_return_type() { \
+		static constexpr Variant::Type get_return_type() { \
 			return vc_get_return_type(m_method_ptr); \
 		} \
-		static bool has_return_type() { \
+		static constexpr bool has_return_type() { \
 			return vc_has_return_type_static(m_method_ptr); \
 		} \
-		static bool is_const() { \
+		static constexpr bool is_const() { \
 			return m_const; \
 		} \
-		static bool is_static() { \
+		static constexpr bool is_static() { \
 			return false; \
 		} \
-		static bool is_vararg() { \
+		static constexpr bool is_vararg() { \
 			return false; \
 		} \
-		static Variant::Type get_base_type() { \
+		static constexpr Variant::Type get_base_type() { \
 			return GetTypeInfo<m_class>::VARIANT_TYPE; \
 		} \
-		static StringName get_name() { \
+		static constexpr const char *get_name() { \
 			return #m_exposed_name; \
 		} \
@@ static _FORCE_INLINE_ void vc_ptrcall(void (*p_method)(T *, P...), void *p_base,
 			} \
 		} \
-		static int get_argument_count() { \
+		static constexpr int get_argument_count() { \
 			return 0; \
 		} \
@@ static _FORCE_INLINE_ void vc_ptrcall(void (*p_method)(T *, P...), void *p_base,
 			return Variant::NIL; \
 		} \
-		static Variant::Type get_return_type() { \
+		static constexpr Variant::Type get_return_type() { \
 			return GetTypeInfo<m_return_type>::VARIANT_TYPE; \
 		} \
-		static bool has_return_type() { \
+		static constexpr bool has_return_type() { \
 			return m_has_return; \
 		} \
-		static bool is_const() { \
+		static constexpr bool is_const() { \
 			return true; \
 		} \
-		static bool is_static() { \
+		static constexpr bool is_static() { \
 			return false; \
 		} \
-		static bool is_vararg() { \
+		static constexpr bool is_vararg() { \
 			return true; \
 		} \
-		static Variant::Type get_base_type() { \
+		static constexpr Variant::Type get_base_type() { \
 			return GetTypeInfo<m_class>::VARIANT_TYPE; \
 		} \
-		static StringName get_name() { \
+		static constexpr const char *get_name() { \
 			return #m_exposed_name; \
 		} \
@@ static _FORCE_INLINE_ void vc_ptrcall(void (*p_method)(T *, P...), void *p_base,
 			m_method_ptr(&base, vars_ptrs.ptr(), p_argcount, ret, ce); \
 		} \
-		static int get_argument_count() { \
+		static constexpr int get_argument_count() { \
 			return 1; \
 		} \
@@ static _FORCE_INLINE_ void vc_ptrcall(void (*p_method)(T *, P...), void *p_base,
 			return m_arg_type; \
 		} \
-		static Variant::Type get_return_type() { \
+		static constexpr Variant::Type get_return_type() { \
 			return Variant::NIL; \
 		} \
-		static bool has_return_type() { \
+		static constexpr bool has_return_type() { \
 			return false; \
 		} \
-		static bool is_const() { \
+		static constexpr bool is_const() { \
 			return true; \
 		} \
-		static bool is_static() { \
+		static constexpr bool is_static() { \
 			return false; \
 		} \
-		static bool is_vararg() { \
+		static constexpr bool is_vararg() { \
 			return true; \
 		} \
-		static Variant::Type get_base_type() { \
+		static constexpr Variant::Type get_base_type() { \
 			return GetTypeInfo<m_class>::VARIANT_TYPE; \
 		} \
-		static StringName get_name() { \
+		static constexpr const char *get_name() { \
 			return #m_exposed_name; \
 		} \
@@ static BuiltinCompatMethodMap *builtin_compat_method_info;
 #endif
 
+#if !defined(COMPACT_BINDINGS) || !defined(DISABLE_DEPRECATED)
 template <typename T>
 static void _populate_variant_builtin_method_info(VariantBuiltInMethodInfo &r_imi, const Vector<String> &p_argnames, const Vector<Variant> &p_def_args) {
@@ static void _populate_variant_builtin_method_info(VariantBuiltInMethodInfo &r_im
 	r_imi.get_argument_type = T::get_argument_type;
 }
+#endif
+
+#ifdef COMPACT_BINDINGS
+// All that differs between methods, so that registering them needs no code of their own.
+struct VariantBuiltInMethodData {
+	const char *name;
+	void (*call)(Variant *p_base, const Variant **p_args, int p_argcount, Variant &r_ret, const Vector<Variant> &p_defvals, Callable::CallError &r_error);
+	Variant::ValidatedBuiltInMethod validated_call;
+	Variant::Type (*get_argument_type)(int p_arg);
+	uint8_t base_type;
+	uint8_t return_type;
+	uint8_t argument_count;
+	bool is_const : 1;
+	bool is_static : 1;
+	bool is_vararg : 1;
+	bool has_return_type : 1;
+};
+
+template <typename T>
+static constexpr VariantBuiltInMethodData get_builtin_method_data() {
+	VariantBuiltInMethodData data = {};
+	data.name = T::get_name();
+	if constexpr (T::is_vararg()) {
+		data.call = T::call;
+	}
+	data.validated_call = T::validated_call;
+	data.get_argument_type = T::get_argument_type;
+	data.base_type = T::get_base_type();
+	data.return_type = T::get_return_type();
+	data.argument_count = T::get_argument_count();
+	data.is_const = T::is_const();
+	data.is_static = T::is_static();
+	data.is_vararg = T::is_vararg();
+	data.has_return_type = T::has_return_type();
+	return data;
+}
+
+static _NO_INLINE_ void register_builtin_method_data(const VariantBuiltInMethodData &p_data, const Vector<String> &p_argnames, const Vector<Variant> &p_def_args) {
+	VariantBuiltInMethodInfo imi;
+	imi.call = p_data.call;
+	imi.validated_call = p_data.validated_call;
+	imi.default_arguments = p_def_args;
+	imi.argument_names = p_argnames;
+	imi.is_const = p_data.is_const;
+	imi.is_static = p_data.is_static;
+	imi.is_vararg = p_data.is_vararg;
+	imi.has_return_type = p_data.has_return_type;
+	imi.return_type = Variant::Type(p_data.return_type);
+	imi.argument_count = p_data.argument_count;
+	imi.get_argument_type = p_data.get_argument_type;
+
+	const StringName name = p_data.name;
+	builtin_method_info[p_data.base_type].insert(name, imi);
+	builtin_method_names[p_data.base_type].push_back(name);
+}
+
+template <typename T>
+static _FORCE_INLINE_ void register_builtin_method(const Vector<String> &p_argnames, const Vector<Variant> &p_def_args) {
+	static constexpr VariantBuiltInMethodData data = get_builtin_method_data<T>();
+	register_builtin_method_data(data, p_argnames, p_def_args);
+}
+
+// Checks and converts the arguments, then uses the validated call. This replaces a function for each method.
+static void call_builtin_method(const VariantBuiltInMethodInfo *p_info, Variant *p_base, const Variant **p_args, int p_argcount, Variant &r_ret, Callable::CallError &r_error) {
+	if (p_info->is_vararg) {
+		p_info->call(p_base, p_args, p_argcount, r_ret, p_info->default_arguments, r_error);
+		return;
+	}
+
+	const int argument_count = p_info->argument_count;
+	const int default_count = p_info->default_arguments.size();
+	if (p_argcount > argument_count) {
+#ifdef DEBUG_ENABLED
+		r_error.error = Callable::CallError::CALL_ERROR_TOO_MANY_ARGUMENTS;
+		r_error.expected = argument_count;
+		return;
+#else
+		p_argcount = argument_count;
+#endif
+	}
+	if (argument_count - p_argcount > default_count) {
+		r_error.error = Callable::CallError::CALL_ERROR_TOO_FEW_ARGUMENTS;
+		r_error.expected = argument_count - default_count;
+		return;
+	}
 
+	constexpr int MAX_ARGUMENTS = 12;
+	DEV_ASSERT(argument_count <= MAX_ARGUMENTS);
+	Variant converted[MAX_ARGUMENTS];
+	const Variant *args[MAX_ARGUMENTS];
+	for (int i = 0; i < argument_count; i++) {
+		const Variant *arg = i < p_argcount ? p_args[i] : &p_info->default_arguments[i - (argument_count - default_count)];
+		const Variant::Type to = p_info->get_argument_type(i);
+		if (to != Variant::NIL && arg->get_type() != to) {
+#ifdef DEBUG_ENABLED
+			if (!Variant::can_convert_strict(arg->get_type(), to)) {
+				r_error.error = Callable::CallError::CALL_ERROR_INVALID_ARGUMENT;
+				r_error.argument = i;
+				r_error.expected = to;
+				return;
+			}
+#endif
+			Callable::CallError error;
+			Variant::construct(to, converted[i], &arg, 1, error);
+			if (error.error != Callable::CallError::CALL_OK) {
+				Variant::construct(to, converted[i], nullptr, 0, error);
+			}
+			arg = &converted[i];
+		}
+		args[i] = arg;
+	}
+
+	Variant ret;
+	if (p_info->has_return_type) {
+		VariantInternal::initialize(&ret, p_info->return_type);
+	}
+	p_info->validated_call(p_base, args, argument_count, &ret);
+	r_ret = std::move(ret);
+}
+#else
 template <typename T>
 static void register_builtin_method(const Vector<String> &p_argnames, const Vector<Variant> &p_def_args) {
@@ static void register_builtin_method(const Vector<String> &p_argnames, const Vect
 }
 
+static _FORCE_INLINE_ void call_builtin_method(const VariantBuiltInMethodInfo *p_info, Variant *p_base, const Variant **p_args, int p_argcount, Variant &r_ret, Callable::CallError &r_error) {
+	p_info->call(p_base, p_args, p_argcount, r_ret, p_info->default_arguments, r_error);
+}
+#endif // COMPACT_BINDINGS
+
 #ifndef DISABLE_DEPRECATED
 template <typename T>
@@ void Variant::callp(const StringName &p_method, const Variant **p_args, int p_ar
 		}
 
-		imf->call(this, p_args, p_argcount, r_ret, imf->default_arguments, r_error);
+		call_builtin_method(imf, this, p_args, p_argcount, r_ret, r_error);
 	}
 }
@@ void Variant::call_const(const StringName &p_method, const Variant **p_args, int
 		}
 
-		imf->call(this, p_args, p_argcount, r_ret, imf->default_arguments, r_error);
+		call_builtin_method(imf, this, p_args, p_argcount, r_ret, r_error);
 	}
 }
@@ void Variant::call_static(Variant::Type p_type, const StringName &p_method, cons
 	}
 
-	imf->call(nullptr, p_args, p_argcount, r_ret, imf->default_arguments, r_error);
+	call_builtin_method(imf, nullptr, p_args, p_argcount, r_ret, r_error);
 }
 
@@ String Variant::get_builtin_method_argument_name(Variant::Type p_type, const Str
 #ifdef DEBUG_ENABLED
 	ERR_FAIL_INDEX_V(p_argument, method->argument_count, String());
-	return method->argument_names[p_argument];
+	return p_argument < method->argument_names.size() ? method->argument_names[p_argument] : "arg" + itos(p_argument + 1);
 #else
 	return "arg" + itos(p_argument + 1);
```

### `core/variant/variant_construct.cpp`

```diff
@@
 #include "variant_construct.h"
 
+#if defined(COMPACT_BINDINGS) && !defined(DEBUG_ENABLED)
+// Argument names are for errors and the editor.
+#define sarray(...) Vector<String>()
+#define ARGUMENT_NAMES_DISABLED
+#endif
+
 struct VariantConstructData {
 	void (*construct)(Variant &r_base, const Variant **p_args, Callable::CallError &r_error) = nullptr;
@@ static LocalVector<VariantConstructData> construct_data[Variant::VARIANT_MAX];
 template <typename T>
 static void add_constructor(const Vector<String> &p_arg_names) {
+#ifndef ARGUMENT_NAMES_DISABLED
 	ERR_FAIL_COND_MSG(p_arg_names.size() != T::get_argument_count(), vformat("Argument names size mismatch for '%s'.", Variant::get_type_name(T::get_base_type())));
+#endif
 
 	VariantConstructData cd;
 	cd.construct = T::construct;
 	cd.validated_construct = T::validated_construct;
+#ifndef COMPACT_BINDINGS
 	cd.ptr_construct = T::ptr_construct;
+#endif
 	cd.get_argument_type = T::get_argument_type;
 	cd.argument_count = T::get_argument_count();
@@ String Variant::get_constructor_argument_name(Variant::Type p_type, int p_constr
 	ERR_FAIL_INDEX_V(p_type, Variant::VARIANT_MAX, String());
 	ERR_FAIL_INDEX_V(p_constructor, (int)construct_data[p_type].size(), String());
+#ifdef ARGUMENT_NAMES_DISABLED
+	return "arg" + itos(p_argument + 1);
+#else
 	return construct_data[p_type][p_constructor].arg_names[p_argument];
+#endif
 }
```

### `core/variant/variant_destruct.cpp`

```diff
@@ static Variant::PTRDestructor destruct_pointers[Variant::VARIANT_MAX] = { nullpt
 template <typename T>
 static void add_destructor() {
+#ifndef COMPACT_BINDINGS
 	destruct_pointers[T::get_base_type()] = T::ptr_destruct;
+#endif
 }
```

### `core/variant/variant_op.cpp`

```diff
@@
 typedef void (*VariantEvaluatorFunction)(const Variant &p_left, const Variant &p_right, Variant *r_ret, bool &r_valid);
 
+#ifdef COMPACT_BINDINGS
+// Only about 1 of 40 combinations exists, so the table holds indices into a list.
+struct OperatorInfo {
+	Variant::Type return_type = Variant::NIL;
+	VariantEvaluatorFunction evaluator = nullptr;
+	Variant::ValidatedOperatorEvaluator validated_evaluator = nullptr;
+};
+static uint16_t operator_index_table[Variant::OP_MAX][Variant::VARIANT_MAX][Variant::VARIANT_MAX];
+static LocalVector<OperatorInfo, uint32_t, false, true> operator_infos;
+
+static _FORCE_INLINE_ const OperatorInfo &get_operator_info(Variant::Operator p_op, Variant::Type p_type_a, Variant::Type p_type_b) {
+	return operator_infos[operator_index_table[p_op][p_type_a][p_type_b]];
+}
+
+static void add_operator_info(Variant::Operator p_op, Variant::Type p_type_a, Variant::Type p_type_b, const OperatorInfo &p_info) {
+	operator_index_table[p_op][p_type_a][p_type_b] = operator_infos.size();
+	operator_infos.push_back(p_info);
+}
+
+template <typename T>
+void register_op(Variant::Operator p_op, Variant::Type p_type_a, Variant::Type p_type_b) {
+	add_operator_info(p_op, p_type_a, p_type_b, { T::get_return_type(), T::evaluate, T::validated_evaluate });
+}
+#else
 static Variant::Type operator_return_type_table[Variant::OP_MAX][Variant::VARIANT_MAX][Variant::VARIANT_MAX];
 static VariantEvaluatorFunction operator_evaluator_table[Variant::OP_MAX][Variant::VARIANT_MAX][Variant::VARIANT_MAX];
@@ void register_op(Variant::Operator p_op, Variant::Type p_type_a, Variant::Type p
 	ptr_operator_evaluator_table[p_op][p_type_a][p_type_b] = T::ptr_evaluate;
 }
+#endif // COMPACT_BINDINGS
 
 // Special cases that can't be done otherwise because of the forced casting to float.
@@ public:
 
 void Variant::_register_variant_operators() {
+#ifdef COMPACT_BINDINGS
+	operator_infos.push_back(OperatorInfo()); // For all combinations that do not exist.
+#else
 	memset(operator_return_type_table, 0, sizeof(operator_return_type_table));
 	memset(operator_evaluator_table, 0, sizeof(operator_evaluator_table));
 	memset(validated_operator_evaluator_table, 0, sizeof(validated_operator_evaluator_table));
 	memset(ptr_operator_evaluator_table, 0, sizeof(ptr_operator_evaluator_table));
+#endif
 
 	register_op<OperatorEvaluatorAdd<int64_t, int64_t, int64_t>>(Variant::OP_ADD, Variant::INT, Variant::INT);
@@ void Variant::evaluate(const Operator &p_op, const Variant &p_a,
 	ERR_FAIL_INDEX(type_b, Variant::VARIANT_MAX);
 
+#ifdef COMPACT_BINDINGS
+	VariantEvaluatorFunction ev = get_operator_info(p_op, type_a, type_b).evaluator;
+#else
 	VariantEvaluatorFunction ev = operator_evaluator_table[p_op][type_a][type_b];
+#endif
 	if (unlikely(!ev)) {
 		r_valid = false;
@@ Variant::Type Variant::get_operator_return_type(Operator p_operator, Type p_type
 	ERR_FAIL_INDEX_V(p_type_b, Variant::VARIANT_MAX, Variant::NIL);
 
+#ifdef COMPACT_BINDINGS
+	return get_operator_info(p_operator, p_type_a, p_type_b).return_type;
+#else
 	return operator_return_type_table[p_operator][p_type_a][p_type_b];
+#endif
 }
 
@@ Variant::ValidatedOperatorEvaluator Variant::get_validated_operator_evaluator(Op
 	ERR_FAIL_INDEX_V(p_type_a, Variant::VARIANT_MAX, nullptr);
 	ERR_FAIL_INDEX_V(p_type_b, Variant::VARIANT_MAX, nullptr);
+#ifdef COMPACT_BINDINGS
+	return get_operator_info(p_operator, p_type_a, p_type_b).validated_evaluator;
+#else
 	return validated_operator_evaluator_table[p_operator][p_type_a][p_type_b];
+#endif
 }
 
@@ Variant::PTROperatorEvaluator Variant::get_ptr_operator_evaluator(Operator p_ope
 	ERR_FAIL_INDEX_V(p_type_a, Variant::VARIANT_MAX, nullptr);
 	ERR_FAIL_INDEX_V(p_type_b, Variant::VARIANT_MAX, nullptr);
+#ifdef COMPACT_BINDINGS
+	return nullptr;
+#else
 	return ptr_operator_evaluator_table[p_operator][p_type_a][p_type_b];
+#endif
 }
```

### `core/variant/variant_setget.cpp`

```diff
@@ struct VariantSetterGetterInfo {
 	Variant::ValidatedSetter validated_setter;
 	Variant::ValidatedGetter validated_getter;
-	Variant::PTRSetter ptr_setter;
-	Variant::PTRGetter ptr_getter;
+	Variant::PTRSetter ptr_setter = nullptr;
+	Variant::PTRGetter ptr_getter = nullptr;
 	Variant::Type member_type;
 };
@@ static void register_member(Variant::Type p_type, const StringName &p_member) {
 	sgi.setter = T::set;
 	sgi.validated_setter = T::validated_set;
+#ifndef COMPACT_BINDINGS
 	sgi.ptr_setter = T::ptr_set;
+#endif
 
 	sgi.getter = T::get;
 	sgi.validated_getter = T::validated_get;
+#ifndef COMPACT_BINDINGS
 	sgi.ptr_getter = T::ptr_get;
+#endif
 
 	sgi.member_type = T::get_type();
@@ static void register_indexed_member(Variant::Type p_type) {
 	sgi.setter = T::set;
 	sgi.validated_setter = T::validated_set;
+#ifndef COMPACT_BINDINGS
 	sgi.ptr_setter = T::ptr_set;
+#endif
 
 	sgi.getter = T::get;
 	sgi.validated_getter = T::get;
+#ifndef COMPACT_BINDINGS
 	sgi.ptr_getter = T::ptr_get;
+#endif
 
 	sgi.index_type = T::get_index_type();
@@ static void register_keyed_member(Variant::Type p_type) {
 
 	sgi.validated_setter = T::set;
+#ifndef COMPACT_BINDINGS
 	sgi.ptr_setter = T::ptr_set;
+#endif
 
 	sgi.validated_getter = T::get;
+#ifndef COMPACT_BINDINGS
 	sgi.ptr_getter = T::ptr_get;
+#endif
 
 	sgi.validated_checker = T::has;
+#ifndef COMPACT_BINDINGS
 	sgi.ptr_checker = T::ptr_has;
+#endif
 
 	sgi.valid = true;
```

### `core/variant/variant_utility.cpp`

```diff
@@ static _FORCE_INLINE_ Variant::Type get_ret_type_helper(void (*p_func)(P...)) {
 	register_utility_function<Func_##m_func>(#m_func, m_args)
 
+#if defined(COMPACT_BINDINGS) && !defined(DEBUG_ENABLED)
+// Argument names are for errors and the editor.
+#define sarray(...) Vector<String>()
+#define ARGUMENT_NAMES_DISABLED
+#endif
+
 struct VariantUtilityFunctionInfo {
 	void (*call_utility)(Variant *r_ret, const Variant **p_args, int p_argcount, Callable::CallError &r_error) = nullptr;
@@ static void register_utility_function(const String &p_name, const Vector<String>
 	bfi.call_utility = T::call;
 	bfi.validated_call_utility = T::validated_call;
+#ifndef COMPACT_BINDINGS
 	bfi.ptr_call_utility = T::ptrcall;
+#endif
 	bfi.is_vararg = T::is_vararg();
 	bfi.argnames = p_argnames;
 	bfi.argcount = T::get_argument_count();
+#ifndef ARGUMENT_NAMES_DISABLED
 	if (!bfi.is_vararg) {
 		ERR_FAIL_COND_MSG(p_argnames.size() != bfi.argcount, vformat("Wrong number of arguments binding utility function: '%s'.", name));
 	}
+#endif
 	bfi.get_arg_type = T::get_argument_type;
 	bfi.return_type = T::get_return_type();
@@ MethodInfo Variant::get_utility_function_info(const StringName &p_name) {
 			info.flags |= METHOD_FLAG_VARARG;
 		}
-		for (int i = 0; i < bfi->argnames.size(); ++i) {
+#ifdef ARGUMENT_NAMES_DISABLED
+		const int argument_count = bfi->is_vararg ? 0 : bfi->argcount;
+#else
+		const int argument_count = bfi->argnames.size();
+#endif
+		for (int i = 0; i < argument_count; ++i) {
 			PropertyInfo p_arg;
 			p_arg.type = bfi->get_arg_type(i);
+#ifdef ARGUMENT_NAMES_DISABLED
+			p_arg.name = "arg" + itos(i + 1);
+#else
 			p_arg.name = bfi->argnames[i];
+#endif
 			info.arguments.push_back(p_arg);
 		}
@@ String Variant::get_utility_function_argument_name(const StringName &p_name, int
 		return String();
 	}
+#ifdef ARGUMENT_NAMES_DISABLED
+	return "arg" + itos(p_arg + 1);
+#else
 	ERR_FAIL_INDEX_V(p_arg, bfi->argnames.size(), String());
 	ERR_FAIL_COND_V(bfi->is_vararg, String());
 	return bfi->argnames[p_arg];
+#endif
 }
```

### `core/extension/gdextension_manager.cpp`

```diff
@@ GDExtensionManager::GDExtensionManager() {
 
 #ifndef DISABLE_DEPRECATED
+#ifndef COMPACT_BINDINGS
 	GDExtensionSpecialCompatHashes::initialize();
 #endif
+#endif
 }
```

### `modules/text_server_fb/text_server_fb.h`

```diff
@@
 #include FT_MODULE_H
 #include FT_CONFIG_OPTIONS_H
-#if !defined(FT_CONFIG_OPTION_USE_BROTLI) && !defined(_MSC_VER)
+#if !defined(FT_CONFIG_OPTION_USE_BROTLI) && !defined(_MSC_VER) && !defined(PSP_ENABLED)
 #warning FreeType is configured without Brotli support, built-in fonts will not be available.
 #endif
@@
 /*************************************************************************/
 
-class TextServerFallback : public TextServerExtension {
-	GDCLASS(TextServerFallback, TextServerExtension);
+#ifdef COMPACT_BINDINGS
+// Nothing but this class implements a text server, so the class for scripted ones is not needed.
+#define TextServerFallbackBase TextServer
+#else
+#define TextServerFallbackBase TextServerExtension
+#endif
+
+class TextServerFallback : public TextServerFallbackBase {
+	GDCLASS(TextServerFallback, TextServerFallbackBase);
 	_THREAD_SAFE_CLASS_
```

## 5. SILENT_ERROR_MACROS

Removes the text and the reporting call of all `ERR_FAIL_*`, `ERR_CONTINUE_*`, `ERR_BREAK_*` and `CRASH_*` macros. The checks stay. Only for release templates: without the messages, wrong use of the engine is silent.

### `core/error/error_macros.h`

After adding this, replace `_err_print_error(` with `_ERR_MACRO_PRINT(` and `_err_print_index_error(` with `_ERR_MACRO_PRINT_INDEX(` **inside of all macros whose name starts with `ERR_FAIL`, `ERR_CONTINUE`, `ERR_BREAK` or `CRASH`**. Leave `ERR_PRINT*`, `WARN_PRINT*` and the declarations of the functions alone.

```diff
@@ void _physics_interpolation_warning(const char *p_function, const char *p_file,
 #endif
 
+#ifdef SILENT_ERROR_MACROS
+// The checks stay, but without the text and the calls that report them. Both take up a large
+// part of a small build. ERR_PRINT, WARN_PRINT and script errors still print.
+#define _ERR_MACRO_PRINT(...) ((void)0)
+#define _ERR_MACRO_PRINT_INDEX(...) ((void)0)
+#else
+#define _ERR_MACRO_PRINT(...) _err_print_error(__VA_ARGS__)
+#define _ERR_MACRO_PRINT_INDEX(...) _err_print_index_error(__VA_ARGS__)
+#endif
+
 #if defined(_MSC_VER) && !defined(__clang__)
 /**
```

## 6. Smaller first allocations

The defaults are made for thousands of objects of each type: 64 KiB for each `RID_Owner`, 4096 elements for each `PagedAllocator`, 65,536 entries (256 KiB) for `StringName`. The first two become defines, which `detect.py` sets to 1024 bytes and 128 elements.

### `core/templates/rid_owner.h`

```diff
@@ public:
 };
 
-template <typename T, bool THREAD_SAFE = false>
+template <typename T, bool USE_THREADS = false>
 class RID_Alloc : public RID_AllocBase {
+#ifdef THREADS_ENABLED
+	static constexpr bool THREAD_SAFE = USE_THREADS;
+#else
+	static constexpr bool THREAD_SAFE = false; // Avoids large arrays that can't move.
+#endif
+
 	struct Chunk {
 		T data;
@@ public:
 
 	RID_Alloc(uint32_t p_target_chunk_byte_size = 65536, uint32_t p_maximum_number_of_elements = 262144) {
+#ifdef RID_ALLOC_MAX_CHUNK_BYTE_SIZE
+		p_target_chunk_byte_size = MIN(p_target_chunk_byte_size, (uint32_t)RID_ALLOC_MAX_CHUNK_BYTE_SIZE);
+#endif
 		elements_in_chunk = sizeof(T) > p_target_chunk_byte_size ? 1 : (p_target_chunk_byte_size / sizeof(T));
 		if constexpr (THREAD_SAFE) {
```

### `core/templates/paged_allocator.h`

```diff
@@
 #include <typeinfo> // IWYU pragma: keep // Used in macro.
 
-template <typename T, bool thread_safe = false, uint32_t DEFAULT_PAGE_SIZE = 4096>
+#ifndef PAGED_ALLOCATOR_DEFAULT_PAGE_SIZE
+#define PAGED_ALLOCATOR_DEFAULT_PAGE_SIZE 4096
+#endif
+
+template <typename T, bool thread_safe = false, uint32_t DEFAULT_PAGE_SIZE = PAGED_ALLOCATOR_DEFAULT_PAGE_SIZE>
 class PagedAllocator {
 	T **page_pool = nullptr;
```

### `core/string/string_name.cpp`

```diff
@@ const StringName StringName::EMPTY;
 
 struct StringName::Table {
+#ifdef PSP_ENABLED
+	constexpr static uint32_t TABLE_BITS = 13; // 32 KiB instead of 256.
+#else
 	constexpr static uint32_t TABLE_BITS = 16;
+#endif
 	constexpr static uint32_t TABLE_LEN = 1 << TABLE_BITS;
 	constexpr static uint32_t TABLE_MASK = TABLE_LEN - 1;
```

## 7. Asset cache, and trying again when memory runs out

A list of references to assets keeps them loaded after their last user is gone. `Memory::low_memory_handler` lets a failed allocation ask the cache to drop something, and then tries again. The platform sets it, see `free_unused_asset()` in [PLATFORM_CODE.md](PLATFORM_CODE.md). `malloc()` of third party code gets the same through the linker's `--wrap`.

### `core/io/resource_keep_alive.h` (new)

```cpp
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
```

### `core/io/resource_keep_alive.cpp` (new)

```cpp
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
```

### `core/io/resource_loader.h`

```diff
@@ public:
 		uint32_t user_rc = 0; // Having user RC implies regular RC incremented in one, until the user RC reaches zero.
 		ThreadLoadTask *task_if_unregistered = nullptr;
+		bool was_cached = false;
 
 		void clear();
```

### `core/io/resource_loader.cpp`

```diff
@@
 #include "core/io/file_access.h"
 #include "core/io/resource_importer.h"
+#include "core/io/resource_keep_alive.h"
 #include "core/object/callable_mp.h"
 #include "core/object/class_db.h"
@@ Ref<Resource> ResourceLoader::_load(const String &p_path, const String &p_origin
 
 	print_verbose(vformat("Loading resource: %s remapped: %s", p_path, _path_remap(p_path)));
+	ResourceKeepAlive::make_room();
 
 	// Try all loaders and pick the first match for the type hint
@@ Ref<ResourceLoader::LoadToken> ResourceLoader::_load_start(const String &p_path,
 					load_task.status = THREAD_LOAD_LOADED;
 					load_task.progress = 1.0;
+					load_token->was_cached = true;
 					DEV_ASSERT(!thread_load_tasks.has(local_path));
 					thread_load_tasks[local_path] = load_task;
@@ Ref<Resource> ResourceLoader::load_threaded_get(const String &p_path, Error *r_e
 
 Ref<Resource> ResourceLoader::_load_complete(LoadToken &p_load_token, Error *r_error) {
+	Ref<Resource> res;
+	{
 		MutexLock thread_load_lock(thread_load_mutex);
-	return _load_complete_inner(p_load_token, r_error, thread_load_lock);
+		res = _load_complete_inner(p_load_token, r_error, thread_load_lock);
+	}
+	ResourceKeepAlive::touch(res, p_load_token.was_cached);
+	return res;
 }
 
@@ Vector<String> ResourceLoader::list_directory(const String &p_directory) {
 void ResourceLoader::initialize() {}
 
-void ResourceLoader::finalize() {}
+void ResourceLoader::finalize() {
+	ResourceKeepAlive::clear();
+}
 
 ResourceLoadErrorNotify ResourceLoader::err_notify = nullptr;
```

### `core/core_bind.h`

```diff
@@ public:
 	bool has_cached(const String &p_path);
 	Ref<Resource> get_cached_ref(const String &p_path);
+	void set_keep_unused_assets(bool p_enabled);
+	bool is_keeping_unused_assets() const;
+	void free_unused_assets();
+	Dictionary get_kept_assets_info() const;
 	bool exists(const String &p_path, const String &p_type_hint = "");
 	ResourceUID::ID get_resource_uid(const String &p_path);
```

### `core/core_bind.cpp`

```diff
@@
 #include "core/io/file_access.h"
 #include "core/io/marshalls.h"
+#include "core/io/resource_keep_alive.h"
 #include "core/math/geometry_2d.h"
 #include "core/math/geometry_3d.h"
@@ Ref<Resource> ResourceLoader::get_cached_ref(const String &p_path) {
 }
 
+void ResourceLoader::set_keep_unused_assets(bool p_enabled) {
+	ResourceKeepAlive::set_enabled(p_enabled);
+}
+
+bool ResourceLoader::is_keeping_unused_assets() const {
+	return ResourceKeepAlive::is_enabled();
+}
+
+void ResourceLoader::free_unused_assets() {
+	while (ResourceKeepAlive::evict_one()) {
+	}
+}
+
+Dictionary ResourceLoader::get_kept_assets_info() const {
+	Dictionary info;
+	info["count"] = ResourceKeepAlive::get_count();
+	info["hits"] = ResourceKeepAlive::get_hits();
+	info["evictions"] = ResourceKeepAlive::get_evictions();
+	return info;
+}
+
 bool ResourceLoader::exists(const String &p_path, const String &p_type_hint) {
 	return ::ResourceLoader::exists(p_path, p_type_hint);
@@ void ResourceLoader::_bind_methods() {
 	ClassDB::bind_method(D_METHOD("set_abort_on_missing_resources", "abort"), &ResourceLoader::set_abort_on_missing_resources);
 	ClassDB::bind_method(D_METHOD("get_dependencies", "path"), &ResourceLoader::get_dependencies);
+	ClassDB::bind_method(D_METHOD("set_keep_unused_assets", "enabled"), &ResourceLoader::set_keep_unused_assets);
+	ClassDB::bind_method(D_METHOD("is_keeping_unused_assets"), &ResourceLoader::is_keeping_unused_assets);
+	ClassDB::bind_method(D_METHOD("free_unused_assets"), &ResourceLoader::free_unused_assets);
+	ClassDB::bind_method(D_METHOD("get_kept_assets_info"), &ResourceLoader::get_kept_assets_info);
 	ClassDB::bind_method(D_METHOD("has_cached", "path"), &ResourceLoader::has_cached);
 	ClassDB::bind_method(D_METHOD("get_cached_ref", "path"), &ResourceLoader::get_cached_ref);
```

### `core/os/memory.h`

```diff
@@ inline constexpr size_t ELEMENT_OFFSET = get_aligned_address(SIZE_OFFSET + sizeo
 inline constexpr size_t DATA_OFFSET = get_aligned_address(ELEMENT_OFFSET + sizeof(uint64_t), MAX_ALIGN);
 
+#ifdef PSP_ENABLED
+// Frees something that can be loaded again and returns true, or returns false.
+extern bool (*low_memory_handler)();
+// Makes room for a large buffer. Free memory may be plenty, but in pieces.
+void ensure_block(size_t p_bytes);
+#endif
+
 template <bool p_ensure_zero = false>
 void *alloc_static(size_t p_bytes, bool p_pad_align = false);
```

### `core/os/memory.cpp`

```diff
@@
 #include <cstdlib>
 
+#ifdef PSP_ENABLED
+// Failed malloc() calls of libraries free unused assets and try again, see libc_psp.cpp. The
+// engine's own must not: a container that is about to grow could change while they do.
+extern "C" void *__real_malloc(size_t p_bytes);
+extern "C" void *__real_calloc(size_t p_count, size_t p_bytes);
+#define malloc __real_malloc
+#define calloc __real_calloc
+#endif
+
 #ifdef DEBUG_ENABLED
 static SafeNumeric<uint64_t> _current_mem_usage;
@@ void Memory::free_aligned_static(void *p_memory) {
 }
 
+#ifdef PSP_ENABLED
+bool (*Memory::low_memory_handler)() = nullptr;
+
+void Memory::ensure_block(size_t p_bytes) {
+	if (p_bytes < 4096 || !low_memory_handler) {
+		return;
+	}
+	while (true) {
+		void *block = malloc(p_bytes + DATA_OFFSET);
+		if (block) {
+			free(block);
+			return;
+		}
+		if (!low_memory_handler()) {
+			return;
+		}
+	}
+}
+#endif
+
 template <bool p_ensure_zero>
 void *Memory::alloc_static(size_t p_bytes, bool p_pad_align) {
```

### `core/templates/cowdata.h`

```diff
@@ Error CowData<T>::_alloc_exact(USize p_capacity) {
 	DEV_ASSERT(!_ptr);
 
+#ifdef PSP_ENABLED
+	Memory::ensure_block(p_capacity * sizeof(T) + DATA_OFFSET);
+#endif
 	uint8_t *mem_new = (uint8_t *)Memory::alloc_static(p_capacity * sizeof(T) + DATA_OFFSET, false);
 	ERR_FAIL_NULL_V(mem_new, ERR_OUT_OF_MEMORY);
@@ Error CowData<T>::_realloc_exact(USize p_capacity) {
 	DEV_ASSERT(_ptr);
 
+#ifdef PSP_ENABLED
+	Memory::ensure_block(p_capacity * sizeof(T) + DATA_OFFSET);
+#endif
 	uint8_t *mem_new = (uint8_t *)Memory::realloc_static(((uint8_t *)_ptr) - DATA_OFFSET, p_capacity * sizeof(T) + DATA_OFFSET, false);
 	ERR_FAIL_NULL_V(mem_new, ERR_OUT_OF_MEMORY);
```

## 8. Start and shutdown

Starts the cache, and leaves out the help text and the dummy text server. Nothing is registered for classes that the build profile disables: `GD_IS_CLASS_ENABLED()` is Godot's own check for this.

### `main/main.cpp`

```diff
@@
 #include "core/io/image.h"
 #include "core/io/image_loader.h"
+#include "core/io/resource_keep_alive.h"
 #include "core/io/resource_loader.h"
 #include "core/io/resource_saver.h"
@@ void Main::print_help_option(const char *p_option, const char *p_description, CL
 
 void Main::print_help(const char *p_binary) {
+#ifndef PSP_ENABLED
 	print_header(true);
 	print_help_copyright("Free and open source software under the terms of the MIT license.");
@@ void Main::print_help(const char *p_binary) {
 #endif // TESTS_ENABLED
 	OS::get_singleton()->print("\n");
+#endif
 }
 
@@ Error Main::setup(const char *execpath, int argc, char *argv[], bool p_second_ph
 	OS::get_singleton()->set_cmdline(execpath, main_args, user_args);
 
+	ResourceKeepAlive::initialize();
 	Engine::get_singleton()->set_physics_ticks_per_second(GLOBAL_DEF_BASIC(PropertyInfo(Variant::INT, "physics/common/physics_ticks_per_second", PROPERTY_HINT_RANGE, "1,1000,1"), 60));
 	Engine::get_singleton()->set_max_physics_steps_per_frame(GLOBAL_DEF_BASIC(PropertyInfo(Variant::INT, "physics/common/max_physics_steps_per_frame", PROPERTY_HINT_RANGE, "1,100,1"), 8));
@@ Error Main::setup2(bool p_show_boot_logo) {
 	tsman = memnew(TextServerManager);
 	if (tsman) {
+#ifndef PSP_ENABLED
 		Ref<TextServerDummy> ts;
 		ts.instantiate();
 		tsman->add_interface(ts);
+#endif
 	}
 
@@ bool Main::iteration() {
 #endif
 
+	ResourceKeepAlive::frame();
+
 	if (fixed_fps != -1) {
 		return exit;
@@ void Main::cleanup(bool p_force) {
 
 	ResourceLoader::clear_thread_load_tasks();
+	ResourceKeepAlive::set_enabled(false);
 
 	ResourceLoader::remove_custom_loaders();
```

### `core/register_core_types.cpp`

```diff
@@ void register_core_types() {
 	GDREGISTER_ABSTRACT_CLASS(WorkerThreadPool);
 
+	if constexpr (GD_IS_CLASS_ENABLED(HTTPClient)) {
 		ClassDB::register_custom_instance_class<HTTPClient>();
+	}
 
 	// Crypto
 	GDREGISTER_CLASS(HashingContext);
 	GDREGISTER_CLASS(AESContext);
+	if constexpr (GD_IS_CLASS_ENABLED(X509Certificate)) {
 		ClassDB::register_custom_instance_class<X509Certificate>();
+	}
+	if constexpr (GD_IS_CLASS_ENABLED(CryptoKey)) {
 		ClassDB::register_custom_instance_class<CryptoKey>();
+	}
 	GDREGISTER_ABSTRACT_CLASS(TLSOptions);
+	if constexpr (GD_IS_CLASS_ENABLED(HMACContext)) {
 		ClassDB::register_custom_instance_class<HMACContext>();
+	}
+	if constexpr (GD_IS_CLASS_ENABLED(Crypto)) {
 		ClassDB::register_custom_instance_class<Crypto>();
+	}
+	if constexpr (GD_IS_CLASS_ENABLED(StreamPeerTLS)) {
 		ClassDB::register_custom_instance_class<StreamPeerTLS>();
+	}
+	if constexpr (GD_IS_CLASS_ENABLED(PacketPeerDTLS)) {
 		ClassDB::register_custom_instance_class<PacketPeerDTLS>();
+	}
+	if constexpr (GD_IS_CLASS_ENABLED(DTLSServer)) {
 		ClassDB::register_custom_instance_class<DTLSServer>();
+	}
 
 	if constexpr (GD_IS_CLASS_ENABLED(Crypto)) {
@@ void register_core_types() {
 	GDREGISTER_ABSTRACT_CLASS(IP);
 	GDREGISTER_CLASS(CoreBind::Geometry2D);
+#if !defined(PSP_ENABLED) || !defined(_3D_DISABLED)
 	GDREGISTER_CLASS(CoreBind::Geometry3D);
+#endif
 	GDREGISTER_CLASS(CoreBind::ResourceLoader);
 	GDREGISTER_CLASS(CoreBind::ResourceSaver);
@@ void register_core_types() {
 
 	_geometry_2d = memnew(CoreBind::Geometry2D);
+#if !defined(PSP_ENABLED) || !defined(_3D_DISABLED)
 	_geometry_3d = memnew(CoreBind::Geometry3D);
+#endif
 
 	_resource_loader = memnew(CoreBind::ResourceLoader);
@@ void register_core_singletons() {
 	Engine::get_singleton()->add_singleton(Engine::Singleton("IP", IP::get_singleton(), "IP"));
 	Engine::get_singleton()->add_singleton(Engine::Singleton("Geometry2D", CoreBind::Geometry2D::get_singleton()));
+#if !defined(PSP_ENABLED) || !defined(_3D_DISABLED)
 	Engine::get_singleton()->add_singleton(Engine::Singleton("Geometry3D", CoreBind::Geometry3D::get_singleton()));
+#endif
 	Engine::get_singleton()->add_singleton(Engine::Singleton("ResourceLoader", CoreBind::ResourceLoader::get_singleton()));
 	Engine::get_singleton()->add_singleton(Engine::Singleton("ResourceSaver", CoreBind::ResourceSaver::get_singleton()));
@@ void register_core_extensions() {
 
 	// Hardcoded for now.
+#ifndef COMPACT_BINDINGS
 	GDExtension::initialize_gdextensions();
+#endif
 	gdextension_manager->load_extensions();
 	gdextension_manager->initialize_extensions(GDExtension::INITIALIZATION_LEVEL_CORE);
@@ void unregister_core_types() {
 	memdelete(_resource_loader);
 
+#if !defined(PSP_ENABLED) || !defined(_3D_DISABLED)
 	memdelete(_geometry_3d);
+#endif
 	memdelete(_geometry_2d);
```

### `scene/register_scene_types.cpp`

```diff
@@ void register_scene_types() {
 	GDREGISTER_CLASS(ParticleProcessMaterial);
 	SceneTree::add_idle_callback(ParticleProcessMaterial::flush_changes);
+	if constexpr (GD_IS_CLASS_ENABLED(ParticleProcessMaterial)) {
 		ParticleProcessMaterial::init_shaders();
+	}
 
 	GDREGISTER_VIRTUAL_CLASS(Mesh);
@@ void register_scene_types() {
 	GDREGISTER_CLASS(PhysicalSkyMaterial);
 	SceneTree::add_idle_callback(BaseMaterial3D::flush_changes);
+	if constexpr (GD_IS_CLASS_ENABLED(BaseMaterial3D)) {
 		BaseMaterial3D::init_shaders();
+	}
 
 	GDREGISTER_CLASS(MeshLibrary);
@@ void register_scene_types() {
 	OS::get_singleton()->yield(); // may take time to init
 
+#ifndef PSP_ENABLED // Only the editor uses the names of the layers.
 	for (int i = 0; i < 20; i++) {
 		GLOBAL_DEF_BASIC(vformat("%s/layer_%d", PNAME("layer_names/2d_render"), i + 1), "");
@@ void register_scene_types() {
 		GLOBAL_DEF_BASIC(vformat("%s/layer_%d", PNAME("layer_names/avoidance"), i + 1), "");
 	}
+#endif
 
 	if (RenderingServer::get_singleton()) {
 		// RenderingServer needs to exist for this to succeed.
+		if constexpr (GD_IS_CLASS_ENABLED(ColorPicker)) {
 			ColorPickerShape::init_shaders();
+		}
+		if constexpr (GD_IS_CLASS_ENABLED(GraphEdit)) {
 			GraphEdit::init_shaders();
+		}
 #ifndef _3D_DISABLED
 		Trail3D::init_shaders();
@@ void unregister_scene_types() {
 	// StandardMaterial3D is not initialized when 3D is disabled, so it shouldn't be cleaned up either
 #ifndef _3D_DISABLED
+	if constexpr (GD_IS_CLASS_ENABLED(BaseMaterial3D)) {
 		BaseMaterial3D::finish_shaders();
+	}
 	PhysicalSkyMaterial::cleanup_shader();
 	PanoramaSkyMaterial::cleanup_shader();
@@ void unregister_scene_types() {
 #endif // _3D_DISABLED
 
+	if constexpr (GD_IS_CLASS_ENABLED(ParticleProcessMaterial)) {
 		ParticleProcessMaterial::finish_shaders();
+	}
 	CanvasItemMaterial::finish_shaders();
+	if constexpr (GD_IS_CLASS_ENABLED(ColorPicker)) {
 		ColorPickerShape::finish_shaders();
+	}
+	if constexpr (GD_IS_CLASS_ENABLED(BlitMaterial)) {
 		BlitMaterial::cleanup_shader();
+	}
+	if constexpr (GD_IS_CLASS_ENABLED(GraphEdit)) {
 		GraphEdit::finish_shaders();
+	}
 	SceneStringNames::free();
```

### `servers/register_server_types.cpp`

```diff
@@ void register_server_types() {
 	OS::get_singleton()->benchmark_begin_measure("Servers", "Register Extensions");
 
+#ifndef PSP_ENABLED
 	shader_types = memnew(ShaderTypes);
+#endif
 
 	GDREGISTER_CLASS(TextServerManager);
@@ void unregister_server_types() {
 	ServersDebugger::deinitialize();
 #endif
+#ifndef PSP_ENABLED
 	memdelete(shader_types);
+#endif
 	if constexpr (GD_IS_CLASS_ENABLED(MovieWriterPNGWAV)) {
 		memdelete(writer_pngwav);
```

### `servers/display/display_server.cpp`

```diff
@@ bool DisplayServer::window_early_clear_override_enabled = false;
 Color DisplayServer::window_early_clear_override_color = Color(0, 0, 0, 0);
 
+#ifdef PSP_ENABLED
+// The last entry has to be the headless one. This stands in for it without the code for it.
+static DisplayServer *_create_no_display_server(const String &, DisplayServerEnums::WindowMode, DisplayServerEnums::VSyncMode, uint32_t, const Vector2i *, const Vector2i &, int, DisplayServerEnums::Context, int64_t, Error &r_error) {
+	r_error = ERR_UNAVAILABLE;
+	return nullptr;
+}
+
+static Vector<String> _get_no_rendering_drivers() {
+	return Vector<String>();
+}
+
+DisplayServer::DisplayServerCreate DisplayServer::server_create_functions[DisplayServer::MAX_SERVERS] = {
+	{ "headless", &_create_no_display_server, &_get_no_rendering_drivers }
+};
+#else
 DisplayServer::DisplayServerCreate DisplayServer::server_create_functions[DisplayServer::MAX_SERVERS] = {
 	{ "headless", &DisplayServerHeadless::create_func, &DisplayServerHeadless::get_rendering_drivers_func }
 };
+#endif
 
 int DisplayServer::server_create_count = 1;
```

## 9. Parts left out of the core

- `compression.cpp`: the Zstandard compressor takes 260 KiB. **Also a trap:** the decompressor's context is `thread_local`. This port defines that word away, so the context became a local variable, created again for every file. `static thread_local` is right in both cases.
- `logger.*`: removes colour codes without the `RegEx` class, which brings PCRE2 with it.
- `input.cpp`: no table of gamepad mappings. `translation_server.cpp`: no names of languages and countries.

### `core/io/compression.cpp`

```diff
@@ int64_t Compression::compress(uint8_t *p_dst, const uint8_t *p_src, int64_t p_sr
 		} break;
 		case MODE_ZSTD: {
+#ifdef PSP_ENABLED
+			ERR_PRINT("Only Zstandard decompression is supported. Compress with Deflate.");
+			return -1; // The compressor takes up 260 KiB.
+#else
 			ZSTD_CCtx *cctx = ZSTD_createCCtx();
 			ZSTD_CCtx_setParameter(cctx, ZSTD_c_compressionLevel, zstd_level);
@@ int64_t Compression::compress(uint8_t *p_dst, const uint8_t *p_src, int64_t p_sr
 			ZSTD_freeCCtx(cctx);
 			return (int64_t)ret;
+#endif
 		} break;
 	}
@@ int64_t Compression::decompress(uint8_t *p_dst, int64_t p_dst_max_size, const ui
 		} break;
 		case MODE_ZSTD: {
-			thread_local ZstdDecompressorContext decompressor_ctx;
+			static thread_local ZstdDecompressorContext decompressor_ctx; // Static, for platforms without thread_local.
 			decompressor_ctx.invalidate(zstd_long_distance_matching, zstd_window_log_size);
 
+			ERR_FAIL_NULL_V(decompressor_ctx.zstd_d_ctx, -1);
+
 			size_t ret = ZSTD_decompressDCtx(decompressor_ctx.zstd_d_ctx, p_dst, p_dst_max_size, p_src, p_src_size);
 			return (int64_t)ret;
```

### `core/io/logger.h`

```diff
@@ class RotatedFileLogger : public Logger {
 	void rotate_file();
 
-	Ref<RegEx> strip_ansi_regex;
 
 public:
```

### `core/io/logger.cpp`

```diff
@@
 #include "core/object/script_backtrace.h"
 #include "core/os/time.h"
-#include "core/string/regex.h"
+#include "core/string/char_utils.h"
+#include "core/string/string_builder.h"
 #include "core/templates/rb_set.h"
 
@@ RotatedFileLogger::RotatedFileLogger(const String &p_base_path, int p_max_files)
 		max_files(p_max_files > 0 ? p_max_files : 1) {
 	rotate_file();
+}
 
-	strip_ansi_regex.instantiate();
-	strip_ansi_regex->detach_from_objectdb(); // Note: This RegEx instance will exist longer than ObjectDB, therefore can't be registered in ObjectDB.
-	strip_ansi_regex->compile("\u001b\\[((?:\\d|;)*)([a-zA-Z])");
+static String strip_ansi_codes(const String &p_text) {
+	if (!p_text.contains_char(0x1b)) {
+		return p_text;
+	}
+	StringBuilder result;
+	int from = 0;
+	for (int i = 0; i + 1 < p_text.length(); i++) {
+		if (p_text[i] != 0x1b || p_text[i + 1] != '[') {
+			continue;
+		}
+		int end = i + 2;
+		while (is_digit(p_text[end]) || p_text[end] == ';') {
+			end++;
+		}
+		if (is_ascii_alphabet_char(p_text[end])) {
+			result += p_text.substr(from, i - from);
+			from = end + 1;
+			i = end;
+		}
+	}
+	result += p_text.substr(from);
+	return result.as_string();
 }
 
@@ void RotatedFileLogger::logv(const char *p_format, va_list p_list, bool p_err) {
 		// before writing to file, as text editors cannot display those
 		// correctly.
-		file->store_string(strip_ansi_regex->sub(String::utf8(buf), "", true));
+		file->store_string(strip_ansi_codes(String::utf8(buf)));
 
 		if (len >= static_buf_size) {
```

### `core/input/input.cpp`

```diff
@@ Input::Input() {
 	singleton = this;
 
+#ifndef PSP_ENABLED // The only pad is the built-in one, which needs no mapping.
 	// Parse default mappings.
 	{
@@ Input::Input() {
 		}
 	}
+#endif
 
 	// If defined, parse SDL_GAMECONTROLLERCONFIG for possible new mappings/overrides.
```

### `core/string/translation_server.cpp`

```diff
@@
 
 void TranslationServer::init_locale_info() {
+	int idx = 0;
+#ifndef PSP_ENABLED // Saves memory, these are only for showing names and choosing fonts.
 	// Init locale info.
 	language_map.clear();
-	int idx = 0;
 	while (language_list[idx][0] != nullptr) {
 		language_map[language_list[idx][0]] = String::utf8(language_list[idx][1]);
 		idx++;
 	}
+#endif
 
 	// Init locale-script map.
@@ void TranslationServer::init_locale_info() {
 	}
 
+#ifndef PSP_ENABLED // Saves memory, these are only for showing names and choosing fonts.
 	// Init locale scripts.
 	language_script_map.clear();
@@ void TranslationServer::init_locale_info() {
 		idx++;
 	}
+#endif
 
+#ifndef PSP_ENABLED // Saves memory, these are only for showing names and choosing fonts.
 	// Init country names.
 	country_name_map.clear();
@@ void TranslationServer::init_locale_info() {
 		idx++;
 	}
+#endif
 
 	// Init country renames.
```

## 10. GDScript: smaller syntax trees

All scripts that refer to each other are parsed together, and their trees exist at the same time. Two rarely used members take up a large part of every node. `Rare<T>` stores them only if they are set. Without this, 160 KB of scripts did not fit on a PSP-1000.

### `modules/gdscript/gdscript_parser.h`

```diff
@@ public:
 	struct WhileNode;
 
+	// Something only few of the many nodes of a syntax tree have. Costs a single pointer for the others.
+	template <typename T>
+	class Rare {
+		T *value = nullptr;
+
+	public:
+		const T &get() const {
+			static const T empty;
+			return value ? *value : empty;
+		}
+		T &edit() {
+			if (!value) {
+				value = memnew(T);
+			}
+			return *value;
+		}
+		void operator=(const T &p_value) { edit() = p_value; }
+		void operator=(const Rare &p_other) {
+			if (this == &p_other) {
+				return;
+			}
+			if (p_other.value) {
+				edit() = *p_other.value;
+			} else if (value) {
+				memdelete(value);
+				value = nullptr;
+			}
+		}
+		Rare() {}
+		Rare(const Rare &p_other) { *this = p_other; }
+		~Rare() {
+			if (value) {
+				memdelete(value);
+			}
+		}
+	};
+
 	class DataType {
 	public:
@@ public:
 		ClassNode *class_type = nullptr;
 
-		MethodInfo method_info; // For callable/signals.
-		HashMap<StringName, int64_t> enum_values; // For enums.
+		Rare<MethodInfo> method_info; // For callable/signals.
+		Rare<HashMap<StringName, int64_t>> enum_values; // For enums.
 
 		_FORCE_INLINE_ bool is_set() const { return kind != RESOLVING && kind != UNRESOLVED; }
```

### `modules/gdscript/gdscript_parser.cpp`

```diff
@@ bool GDScriptParser::_export_annotations(AnnotationNode *p_annotation, Node *p_t
 					String enum_hint_string;
 					bool first = true;
-					for (const KeyValue<StringName, int64_t> &E : export_type.enum_values) {
+					for (const KeyValue<StringName, int64_t> &E : export_type.enum_values.get()) {
 						if (first) {
 							first = false;
@@ bool GDScriptParser::_export_annotations(AnnotationNode *p_annotation, Node *p_t
 						String enum_hint_string;
 						bool first = true;
-						for (const KeyValue<StringName, int64_t> &E : export_type.enum_values) {
+						for (const KeyValue<StringName, int64_t> &E : export_type.enum_values.get()) {
 							if (first) {
 								first = false;
```

### `modules/gdscript/gdscript_analyzer.cpp`

```diff
@@ static GDScriptParser::DataType make_native_enum_type(const StringName &p_enum_n
 
 	for (const StringName &E : enum_values) {
-		type.enum_values[E] = ClassDB::get_integer_constant(native_base, E);
+		type.enum_values.edit()[E] = ClassDB::get_integer_constant(native_base, E);
 	}
 
@@ static GDScriptParser::DataType make_builtin_enum_type(const StringName &p_enum_
 
 	for (const StringName &E : enum_values) {
-		type.enum_values[E] = Variant::get_enum_value(p_type, p_enum_name, E);
+		type.enum_values.edit()[E] = Variant::get_enum_value(p_type, p_enum_name, E);
 	}
 
@@ static GDScriptParser::DataType make_global_enum_type(const StringName &p_enum_n
 	CoreConstants::get_enum_values(type.native_type, &enum_values);
 	for (const KeyValue<StringName, int64_t> &element : enum_values) {
-		type.enum_values[element.key] = element.value;
+		type.enum_values.edit()[element.key] = element.value;
 	}
 
@@ void GDScriptAnalyzer::resolve_class_member(GDScriptParser::ClassNode *p_class,
 					}
 
-					enum_type.enum_values[element.identifier->name] = element.value;
+					enum_type.enum_values.edit()[element.identifier->name] = element.value;
 					dictionary[String(element.identifier->name)] = element.value;
 
@@ void GDScriptAnalyzer::resolve_assignable(GDScriptParser::AssignableNode *p_assi
 		// Warn about enum variables without default value. Unless the enum defines the "0" value, then it's fine.
 		bool has_zero_value = false;
-		for (const KeyValue<StringName, int64_t> &kv : specified_type.enum_values) {
+		for (const KeyValue<StringName, int64_t> &kv : specified_type.enum_values.get()) {
 			if (kv.value == 0) {
 				has_zero_value = true;
@@ void GDScriptAnalyzer::reduce_array(GDScriptParser::ArrayNode *p_array) {
 #ifdef DEBUG_ENABLED
 static bool enum_has_value(const GDScriptParser::DataType p_type, int64_t p_value) {
-	for (const KeyValue<StringName, int64_t> &E : p_type.enum_values) {
+	for (const KeyValue<StringName, int64_t> &E : p_type.enum_values.get()) {
 		if (E.value == p_value) {
 			return true;
@@ void GDScriptAnalyzer::reduce_identifier_from_base(GDScriptParser::IdentifierNod
 	if (base.kind == GDScriptParser::DataType::ENUM) {
 		if (base.is_meta_type) {
-			if (base.enum_values.has(name)) {
+			if (base.enum_values.get().has(name)) {
 				p_identifier->type_constraint = type_from_metatype(base);
 				p_identifier->is_constant = true;
-				p_identifier->reduced_value = base.enum_values[name];
+				p_identifier->reduced_value = base.enum_values.get()[name];
 				return;
 			}
```

### `modules/gdscript/gdscript_compiler.cpp`

```diff
@@ Error GDScriptCompiler::_prepare_compilation(GDScript *p_script, const GDScriptP
 						String enum_hint_string;
 						bool first = true;
-						for (const KeyValue<StringName, int64_t> &E : variable_type.enum_values) {
+						for (const KeyValue<StringName, int64_t> &E : variable_type.enum_values.get()) {
 							if (first) {
 								first = false;
```

### `modules/gdscript/gdscript_editor.cpp`

```diff
@@ static bool _guess_expecting_callable(GDScriptParser::CompletionContext &p_conte
 		if (_guess_expression_type(p_context, call_node->callee, ci)) {
 			if (ci.type.kind == GDScriptParser::DataType::BUILTIN && ci.type.builtin_type == Variant::CALLABLE) {
-				if (p_context.call.argument >= 0 && p_context.call.argument < ci.type.method_info.arguments.size()) {
-					return ci.type.method_info.arguments.get(p_context.call.argument).type == Variant::CALLABLE;
+				if (p_context.call.argument >= 0 && p_context.call.argument < ci.type.method_info.get().arguments.size()) {
+					return ci.type.method_info.get().arguments.get(p_context.call.argument).type == Variant::CALLABLE;
 				}
 			}
@@ static Error _lookup_symbol_from_base(const GDScriptParser::DataType &p_base, co
 			case GDScriptParser::DataType::ENUM: {
 				if (base_type.is_meta_type) {
-					if (base_type.enum_values.has(p_symbol)) {
+					if (base_type.enum_values.get().has(p_symbol)) {
 						String doc_type_name;
 						String doc_enum_name;
```

## 11. Modules

FreeType gets a shorter list of drivers (`ftmodule_psp.h` contains only `FT_USE_MODULE` lines for `tt_driver_class`, `sfnt_module_class` and `ft_smooth_renderer_class`, so only TrueType outlines work). WebP only decodes. The BC6H decoder checks that its memory was allocated.

### `modules/freetype/SCsub`

```diff
@@ if env["builtin_freetype"]:
         env_freetype.Prepend(CPPPATH=["#thirdparty/libpng"])
 
+    if env["platform"] == "psp":
+        env_freetype.Append(CPPDEFINES=[("FT_CONFIG_MODULES_H", '\\"platform/psp/ftmodule_psp.h\\"')])
+
     if "text_server_adv" in env.module_list:
         # HarfBuzz is only available if TextServerAdvanced is enabled
```

### `modules/webp/image_loader_webp.cpp`

```diff
@@ void ImageLoaderWebP::get_recognized_extensions(List<String> *p_extensions) cons
 ImageLoaderWebP::ImageLoaderWebP() {
 	Image::_webp_mem_loader_func = _webp_mem_loader_func;
+#ifndef PSP_ENABLED
 	Image::webp_lossy_packer = WebPCommon::_webp_lossy_pack;
 	Image::webp_lossless_packer = WebPCommon::_webp_lossless_pack;
+#endif
 	Image::webp_unpacker = WebPCommon::_webp_unpack;
 }
```

### `modules/webp/register_types.cpp`

```diff
@@
 
 static Ref<ImageLoaderWebP> image_loader_webp;
+#ifndef PSP_ENABLED // Leaves out the encoder, 135 KiB.
 static Ref<ResourceSaverWebP> resource_saver_webp;
+#endif
 
 void initialize_webp_module(ModuleInitializationLevel p_level) {
@@ void initialize_webp_module(ModuleInitializationLevel p_level) {
 	ImageLoader::add_image_format_loader(image_loader_webp);
 
+#ifndef PSP_ENABLED
 	resource_saver_webp.instantiate();
 	ResourceSaver::add_resource_format_saver(resource_saver_webp);
+#endif
 }
 
@@ void uninitialize_webp_module(ModuleInitializationLevel p_level) {
 	image_loader_webp.unref();
 
+#ifndef PSP_ENABLED
 	ResourceSaver::remove_resource_format_saver(resource_saver_webp);
 	resource_saver_webp.unref();
+#endif
 }
```

### `modules/bcdec/image_decompress_bcdec.cpp`

```diff
@@ void image_decompress_bcdec(Image *p_image) {
 	// Decompressed data.
 	Vector<uint8_t> data;
-	data.resize(target_size);
+	ERR_FAIL_COND(data.resize(target_size) != OK);
 	uint8_t *wb = data.ptrw();
```

## 12. Interface and theme

The default theme creates styles for every control, also for those that are not compiled in. Each part is put into `if constexpr (GD_IS_CLASS_ENABLED(...))`, which also lets the linker drop the classes it used. Icons are replaced by one empty texture. The default font is a Latin subset stored without compression, 24 KiB instead of 64 KiB and the Brotli decoder. `LineEdit` and `RichTextLabel` create no context menu if `PopupMenu` is missing.

Watch out for code that expects icons of different sizes, and for controls that read an icon without checking it: a slider without one crashed.

### `scene/theme/SCsub`

```diff
@@ env.add_source_files(env.scene_sources, "*.cpp")
 SConscript("icons/SCsub")
 
+default_font = "#thirdparty/fonts/OpenSans_SemiBold.woff2"
+if env["platform"] == "psp":
+    default_font = "#platform/psp/fonts/OpenSans_SemiBold.ttf"  # Uncompressed, with fewer characters.
+
 env.CommandNoCache(
     "#scene/theme/default_font.gen.h",
-    "#thirdparty/fonts/OpenSans_SemiBold.woff2",
+    default_font,
     env.Run(default_theme_builders.make_fonts_header),
 )
```

### `scene/theme/default_theme.cpp`

```diff
@@
 
 #include "core/io/image.h"
+#include "core/object/class_db.h"
+#include "scene/gui/code_edit.h"
+#include "scene/gui/color_picker.h"
+#include "scene/gui/file_dialog.h"
+#include "scene/gui/graph_edit.h"
+#include "scene/gui/item_list.h"
+#include "scene/gui/link_button.h"
+#include "scene/gui/menu_bar.h"
+#include "scene/gui/menu_button.h"
+#include "scene/gui/option_button.h"
+#include "scene/gui/rich_text_label.h"
+#include "scene/gui/spin_box.h"
+#include "scene/gui/tab_container.h"
+#include "scene/gui/tree.h"
+#include "scene/gui/virtual_joystick.h"
 #include "scene/resources/dpi_texture.h"
 #include "scene/resources/font.h"
@@
 #include "servers/text/text_server.h"
 
-#ifdef BROTLI_ENABLED
+#if defined(BROTLI_ENABLED) || defined(PSP_ENABLED) // Uncompressed on the PSP.
 #include "scene/theme/default_font.gen.h"
 #endif
@@ static Ref<StyleBoxFlat> sb_expand(Ref<StyleBoxFlat> p_sbox, float p_left, float
 
 // See also `editor_generate_icon()` in `editor/themes/editor_icons.cpp`.
+#ifndef PSP_ENABLED
 static Ref<DPITexture> generate_icon(int p_index, float p_scale = 1) {
 	return DPITexture::create_from_string(default_theme_icons_sources[p_index], p_scale * scale);
 }
+#endif
 
 static Ref<StyleBox> make_empty_stylebox(float p_margin_left = -1, float p_margin_top = -1, float p_margin_right = -1, float p_margin_bottom = -1) {
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 	// Unlike the editor icons, there is no central repository of icons in the Theme resource itself to keep it tidy.
 	Dictionary icons;
+#ifdef PSP_ENABLED
+	// Can't draw SVG files. Controls need a texture, but it can be the same empty one for all.
+	const Ref<ImageTexture> no_icon(memnew(ImageTexture));
+	for (int i = 0; i < default_theme_icons_count; i++) {
+		icons[default_theme_icons_names[i]] = no_icon;
+	}
+#else
 	for (int i = 0; i < default_theme_icons_count; i++) {
 		icons[default_theme_icons_names[i]] = generate_icon(i);
 	}
+#endif
 
 	// Panel
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 
 	// MenuBar
+
+	if constexpr (GD_IS_CLASS_ENABLED(MenuBar)) {
 		theme->set_stylebox(CoreStringName(normal), "MenuBar", button_normal);
 		theme->set_stylebox(SceneStringName(hover), "MenuBar", button_hover);
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 
 		theme->set_constant("h_separation", "MenuBar", Math::round(4 * scale));
+	}
 
 	// LinkButton
 
+	if constexpr (GD_IS_CLASS_ENABLED(LinkButton)) {
 		theme->set_stylebox("focus", "LinkButton", focus);
 
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 		theme->set_constant("outline_size", "LinkButton", 0);
 		theme->set_constant("underline_spacing", "LinkButton", Math::round(2 * scale));
+	}
 
 	// OptionButton
+
+	if constexpr (GD_IS_CLASS_ENABLED(OptionButton)) {
 		theme->set_stylebox("focus", "OptionButton", focus);
 
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 		theme->set_constant("outline_size", "OptionButton", 0);
 		theme->set_constant("modulate_arrow", "OptionButton", false);
+	}
 
 	// MenuButton
 
+	if constexpr (GD_IS_CLASS_ENABLED(MenuButton)) {
 		theme->set_stylebox(CoreStringName(normal), "MenuButton", button_normal);
 		theme->set_stylebox(SceneStringName(pressed), "MenuButton", button_pressed);
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 		theme->set_constant("h_separation", "MenuButton", Math::round(4 * scale));
 		theme->set_constant("outline_size", "MenuButton", 0);
+	}
 
 	// CheckBox
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 	// TextEdit
 
+	if constexpr (GD_IS_CLASS_ENABLED(TextEdit)) {
 		theme->set_stylebox(CoreStringName(normal), "TextEdit", style_line_edit);
 		theme->set_stylebox("focus", "TextEdit", focus);
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 		theme->set_constant("caret_width", "TextEdit", 1);
 		theme->set_constant("wrap_offset", "TextEdit", 10);
+	}
 
 	// CodeEdit
 
+	if constexpr (GD_IS_CLASS_ENABLED(CodeEdit)) {
 		theme->set_stylebox(CoreStringName(normal), "CodeEdit", style_line_edit);
 		theme->set_stylebox("focus", "CodeEdit", focus);
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 		theme->set_constant("line_spacing", "CodeEdit", Math::round(4 * scale));
 		theme->set_constant("outline_size", "CodeEdit", 0);
+	}
+
+	// HScrollBar
 
 	Ref<Texture2D> empty_icon = memnew(ImageTexture);
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 	Ref<StyleBoxFlat> style_scrollbar_grabber_pressed = make_flat_stylebox(style_focus_color * Color(0.75, 0.75, 0.75), 4, 4, 4, 4, 10);
 
-	// HScrollBar
-
 	theme->set_stylebox("scroll", "HScrollBar", style_h_scrollbar);
 	theme->set_stylebox("scroll_focus", "HScrollBar", focus);
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 	// SpinBox
 
+	if constexpr (GD_IS_CLASS_ENABLED(SpinBox)) {
 		theme->set_icon("updown", "SpinBox", empty_icon);
 		theme->set_icon("up", "SpinBox", icons["value_up"]);
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 		theme->set_constant("set_min_buttons_width_from_icons", "SpinBox", 1);
 #endif
+	}
 
 	// ScrollContainer
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 	// Virtual Joystick
 
+	if constexpr (GD_IS_CLASS_ENABLED(VirtualJoystick)) {
 		Ref<StyleBoxFlat> style_joystick = make_flat_stylebox(style_normal_color, 0, 0, 0, 0, 10000, false, 4 * scale);
 		style_joystick->set_corner_detail(24 * scale);
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 		theme->set_stylebox("pressed_joystick", "VirtualJoystick", style_joystick);
 		theme->set_stylebox("pressed_tip", "VirtualJoystick", style_joystick_tip);
+	}
 
 	// Window
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 	// File Dialog
 
+	if constexpr (GD_IS_CLASS_ENABLED(FileDialog)) {
 		theme->set_constant("thumbnail_size", "FileDialog", 64);
 		theme->set_icon("parent_folder", "FileDialog", icons["folder_up"]);
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 		theme->set_color("file_icon_color", "FileDialog", Color(1, 1, 1));
 		theme->set_color("file_disabled_color", "FileDialog", Color(1, 1, 1, 0.25));
+	}
 
 	// Popup
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 	theme->set_stylebox(SceneStringName(panel), "PopupDialog", make_flat_stylebox(style_normal_color));
 
-	// PopupMenu
-
 	Ref<StyleBoxLine> separator_horizontal = memnew(StyleBoxLine);
 	separator_horizontal->set_thickness(Math::round(scale));
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 	separator_vertical->set_content_margin_individual(0, default_margin, 0, default_margin);
 
+	// PopupMenu
+
+	if constexpr (GD_IS_CLASS_ENABLED(PopupMenu)) {
+
 		// Always display a border for PopupMenus so they can be distinguished from their background.
 		Ref<StyleBoxFlat> style_popup_panel = make_flat_stylebox(style_popup_color);
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 		theme->set_constant("icon_max_width", "PopupMenu", 0);
 		theme->set_constant("gutter_compact", "PopupMenu", 1);
+	}
 
 	// GraphNode
 
+	if constexpr (GD_IS_CLASS_ENABLED(GraphEdit)) {
 		Ref<StyleBoxFlat> graphnode_normal = make_flat_stylebox(style_normal_color, 18, 12, 18, 12);
 		graphnode_normal->set_border_color(Color(0.325, 0.325, 0.325, 0.6));
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 		theme->set_constant("shadow_outline_size", "GraphFrameTitleLabel", 1 * scale);
 		theme->set_constant("line_spacing", "GraphFrameTitleLabel", 3 * scale);
+	}
 
 	// Tree
 
+	if constexpr (GD_IS_CLASS_ENABLED(Tree)) {
 		theme->set_stylebox(SceneStringName(panel), "Tree", make_flat_stylebox(style_normal_color, 4, 4, 4, 5));
 		theme->set_stylebox("focus", "Tree", focus);
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 		theme->set_constant("scrollbar_h_separation", "Tree", Math::round(4 * scale));
 		theme->set_constant("scrollbar_v_separation", "Tree", Math::round(4 * scale));
+	}
 
 	// ItemList
 
+	if constexpr (GD_IS_CLASS_ENABLED(ItemList)) {
 		theme->set_stylebox(SceneStringName(panel), "ItemList", make_flat_stylebox(style_normal_color));
 		theme->set_stylebox("focus", "ItemList", focus);
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 
 		theme->set_constant("outline_size", "ItemList", 0);
+	}
 
 	// TabContainer
 
+	if constexpr (GD_IS_CLASS_ENABLED(TabBar)) {
 		Ref<StyleBoxFlat> style_tab_selected = make_flat_stylebox(style_normal_color, 10, 4, 10, 4, 0);
 		style_tab_selected->set_border_width(SIDE_TOP, Math::round(2 * scale));
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 		theme->set_constant("outline_size", "TabBar", 0);
 		theme->set_constant("hover_switch_wait_msec", "TabBar", 500);
+	}
 
 	// Separators
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 
 	// ColorPicker
+
+	if constexpr (GD_IS_CLASS_ENABLED(ColorPicker)) {
 		Ref<StyleBoxFlat> focus_circle = make_flat_stylebox(style_focus_color, default_margin, default_margin, default_margin, default_margin, default_corner_radius, false, 2);
 		focus_circle->set_corner_radius_all(Math::round(256 * scale));
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 		theme->set_icon("preset_bg", "ColorPresetButton", icons["mini_checkerboard"]);
 		theme->set_icon("overbright_indicator", "ColorPresetButton", icons["color_picker_overbright"]);
+	}
 
 	// TooltipPanel + TooltipLabel
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 	// RichTextLabel
 
+	if constexpr (GD_IS_CLASS_ENABLED(RichTextLabel)) {
 		theme->set_stylebox("focus", "RichTextLabel", focus);
 		theme->set_stylebox(CoreStringName(normal), "RichTextLabel", make_empty_stylebox(0, 0, 0, 0));
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 		theme->set_constant("underline_alpha", "RichTextLabel", 50);
 		theme->set_constant("strikethrough_alpha", "RichTextLabel", 50);
+	}
 
 	// Containers
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 	// Visual Node Ports
 
+	if constexpr (GD_IS_CLASS_ENABLED(GraphEdit)) {
 		theme->set_constant("port_hotzone_inner_extent", "GraphEdit", 22 * scale);
 		theme->set_constant("port_hotzone_outer_extent", "GraphEdit", 26 * scale);
@@ void fill_default_theme(Ref<Theme> &theme, const Ref<Font> &default_font, const
 		theme->set_icon("resizer", "GraphEditMinimap", icons["resizer_nw"]);
 		theme->set_color("resizer_color", "GraphEditMinimap", Color(1, 1, 1, 0.85));
+	}
 
 	// Runtime Node Manipulation
@@ void make_default_theme(float p_scale, Ref<Font> p_font, TextServer::SubpixelPos
 		Ref<FontFile> dynamic_font;
 		dynamic_font.instantiate();
-#ifdef BROTLI_ENABLED
+#if defined(BROTLI_ENABLED) || defined(PSP_ENABLED) // Uncompressed on the PSP.
 		dynamic_font->set_data_ptr(_font_OpenSans_SemiBold, _font_OpenSans_SemiBold_size);
 		dynamic_font->set_subpixel_positioning(p_font_subpixel);
```

### `scene/gui/line_edit.h`

```diff
@@ private:
 	bool emoji_menu_enabled = true;
 	bool backspace_deletes_composite_character_enabled = false;
+#ifdef PSP_ENABLED
+	// Nobody can use them without a mouse, and they would pull in PopupMenu.
+	static constexpr bool CONTEXT_MENU_AVAILABLE = false;
+	static constexpr PopupMenu *menu = nullptr;
+	static constexpr PopupMenu *menu_dir = nullptr;
+	static constexpr PopupMenu *menu_ctl = nullptr;
+#else
+	static constexpr bool CONTEXT_MENU_AVAILABLE = true;
 	PopupMenu *menu = nullptr;
 	PopupMenu *menu_dir = nullptr;
 	PopupMenu *menu_ctl = nullptr;
+#endif
 
 	bool caret_mid_grapheme_enabled = false;
```

### `scene/gui/line_edit.cpp`

```diff
@@ void LineEdit::gui_input(const Ref<InputEvent> &p_event) {
 			}
 
-			if (context_menu_enabled) {
+			if (CONTEXT_MENU_AVAILABLE && context_menu_enabled) {
 				_update_context_menu();
 				menu->set_position(get_screen_transform().xform(get_local_mouse_position()));
@@ void LineEdit::gui_input(const Ref<InputEvent> &p_event) {
 
 	// Open context menu.
-	if (context_menu_enabled) {
+	if (CONTEXT_MENU_AVAILABLE && context_menu_enabled) {
 		if (p_event->is_action("ui_menu", true)) {
 			_update_context_menu();
@@ void LineEdit::_accessibility_action_set_value(const Variant &p_data) {
 
 void LineEdit::_accessibility_action_menu(const Variant &p_data) {
+	if (!CONTEXT_MENU_AVAILABLE) {
+		return;
+	}
 	_update_context_menu();
 
@@ Key LineEdit::_get_menu_action_accelerator(const String &p_action) {
 
 void LineEdit::_generate_context_menu() {
+#ifndef PSP_ENABLED
 	menu = memnew(PopupMenu);
 	add_child(menu, false, INTERNAL_MODE_FRONT);
@@ void LineEdit::_generate_context_menu() {
 	menu->connect(SceneStringName(focus_entered), callable_mp(this, &LineEdit::_validate_caret_can_draw));
 	menu->connect(SceneStringName(focus_exited), callable_mp(this, &LineEdit::_validate_caret_can_draw));
+#endif
 }
 
 void LineEdit::_update_context_menu() {
+#ifndef PSP_ENABLED
 	if (!menu) {
 		_generate_context_menu();
@@ void LineEdit::_update_context_menu() {
 #undef MENU_ITEM_DISABLED
 #undef MENU_ITEM_CHECKED
+#endif
 }
```

### `scene/gui/rich_text_label.h`

```diff
@@ private:
 
 	// Context menu.
+#ifdef PSP_ENABLED
+	// Nobody can use them without a mouse, and they would pull in PopupMenu.
+	static constexpr bool CONTEXT_MENU_AVAILABLE = false;
+	static constexpr PopupMenu *menu = nullptr;
+#else
+	static constexpr bool CONTEXT_MENU_AVAILABLE = true;
 	PopupMenu *menu = nullptr;
+#endif
 	void _generate_context_menu();
 	void _update_context_menu();
```

### `scene/gui/rich_text_label.cpp`

```diff
@@ void RichTextLabel::_accessibility_update_line(RID p_id, ItemFrame *p_frame, int
 
 void RichTextLabel::_accessibility_action_menu(const Variant &p_data) {
-	if (context_menu_enabled) {
+	if (CONTEXT_MENU_AVAILABLE && context_menu_enabled) {
 		_update_context_menu();
 		menu->set_position(get_screen_position());
@@ void RichTextLabel::gui_input(const Ref<InputEvent> &p_event) {
 		}
 
-		if (b->get_button_index() == MouseButton::RIGHT && context_menu_enabled) {
+		if (b->get_button_index() == MouseButton::RIGHT && CONTEXT_MENU_AVAILABLE && context_menu_enabled) {
 			_update_context_menu();
 			menu->set_position(get_screen_transform().xform(b->get_position()));
@@ void RichTextLabel::gui_input(const Ref<InputEvent> &p_event) {
 			}
 			if (k->is_action("ui_menu", true)) {
-				if (context_menu_enabled) {
+				if (CONTEXT_MENU_AVAILABLE && context_menu_enabled) {
 					_update_context_menu();
 					menu->set_position(get_screen_position());
@@ Size2 RichTextLabel::get_minimum_size() const {
 // Context menu.
 void RichTextLabel::_generate_context_menu() {
+#ifndef PSP_ENABLED
 	menu = memnew(PopupMenu);
 	add_child(menu, false, INTERNAL_MODE_FRONT);
@@ void RichTextLabel::_generate_context_menu() {
 	menu->add_item(ETR("Copy"), MENU_COPY);
 	menu->add_item(ETR("Select All"), MENU_SELECT_ALL);
+#endif
 }
 
 void RichTextLabel::_update_context_menu() {
+#ifndef PSP_ENABLED
 	if (!menu) {
 		_generate_context_menu();
@@ void RichTextLabel::_update_context_menu() {
 
 #undef MENU_ITEM_ACTION_DISABLED
+#endif
 }
```

## 13. 3D and rendering

`BaseMaterial3D` normally writes a shader of several hundred lines. Here it writes a few words, which the PSP's `shader_set_code()` looks for. The 3D methods of `RenderingServer` are not bound to scripts, and `RenderingMethodPSP` takes the place of `RendererSceneCull`. The dummy `MaterialStorage`, which the PSP's derives from, loses its shader compiler. `LightmapGI.bake()` for scripts is a convenience for the desktop editor and not needed on the console.

### `scene/resources/material.cpp`

```diff
@@ void BaseMaterial3D::_update_shader() {
 	code += ";\n";
 
+#ifdef PSP_ENABLED
+	// The renderer only looks for these, see MaterialStoragePSP. Leaves out the real shader.
+	if (transparency == TRANSPARENCY_ALPHA_SCISSOR || transparency == TRANSPARENCY_ALPHA_HASH) {
+		code += "ALPHA_SCISSOR_THRESHOLD;";
+	} else if (transparency != TRANSPARENCY_DISABLED || blend_mode != BLEND_MODE_MIX || flags[FLAG_USE_SHADOW_TO_OPACITY]) {
+		code += "ALPHA =;";
+	}
+	if (flags[FLAG_ALBEDO_FROM_VERTEX_COLOR]) {
+		code += "COLOR;";
+	}
+	if (billboard_mode != BILLBOARD_DISABLED) {
+		code += billboard_mode == BILLBOARD_FIXED_Y ? "billboard_y;" : "billboard;";
+	}
+	if (features[FEATURE_EMISSION]) {
+		code += "EMISSION;";
+	}
+	if (texture_filter == TEXTURE_FILTER_NEAREST || texture_filter == TEXTURE_FILTER_NEAREST_WITH_MIPMAPS || texture_filter == TEXTURE_FILTER_NEAREST_WITH_MIPMAPS_ANISOTROPIC) {
+		code += "filter_nearest;";
+	}
+#else
+
+
 	if (stencil_mode != STENCIL_MODE_DISABLED && stencil_flags != 0) {
 		code += "stencil_mode ";
@@ void fragment() {)";
 
 	code += "}\n";
+#endif // PSP_ENABLED
 
 	// We must create the shader outside the shader_map_mutex to avoid potential deadlocks with
```

### `scene/resources/mesh.cpp`

```diff
@@ void ArrayMesh::_bind_methods() {
 	ClassDB::bind_method(D_METHOD("surface_set_name", "surf_idx", "name"), &ArrayMesh::surface_set_name);
 	ClassDB::bind_method(D_METHOD("surface_get_name", "surf_idx"), &ArrayMesh::surface_get_name);
+#ifndef PSP_ENABLED // Only for 3D.
 	ClassDB::bind_method(D_METHOD("regen_normal_maps"), &ArrayMesh::regen_normal_maps);
 	ClassDB::set_method_flags(get_class_static(), StringName("regen_normal_maps"), METHOD_FLAGS_DEFAULT | METHOD_FLAG_EDITOR);
 	ClassDB::bind_method(D_METHOD("lightmap_unwrap", "transform", "texel_size"), &ArrayMesh::lightmap_unwrap);
 	ClassDB::set_method_flags(get_class_static(), StringName("lightmap_unwrap"), METHOD_FLAGS_DEFAULT | METHOD_FLAG_EDITOR);
+#endif
 
 	ClassDB::bind_method(D_METHOD("set_custom_aabb", "aabb"), &ArrayMesh::set_custom_aabb);
```

### `scene/3d/lightmap_gi.h`

```diff
@@ public:
 
 	BakeError bake(Node *p_from_node, String p_image_data_path = "", Lightmapper::BakeStepFunc p_bake_step = nullptr, void *p_bake_userdata = nullptr);
+#ifdef TOOLS_ENABLED
+	int _bake_bind(Node *p_from_node, const String &p_image_data_path); // For scripts that build levels.
+#endif
 
 	virtual PackedStringArray get_configuration_warnings() const override;
```

### `scene/3d/lightmap_gi.cpp`

```diff
@@ void LightmapGI::_build_area_light_texture_atlas(const Vector<LightmapGI::Lights
 }
 
+#ifdef TOOLS_ENABLED
+int LightmapGI::_bake_bind(Node *p_from_node, const String &p_image_data_path) {
+	return bake(p_from_node, p_image_data_path);
+}
+#endif
+
 LightmapGI::BakeError LightmapGI::bake(Node *p_from_node, String p_image_data_path, Lightmapper::BakeStepFunc p_bake_step, void *p_bake_userdata) {
 	if (p_image_data_path.is_empty()) {
@@ void LightmapGI::_bind_methods() {
 	ClassDB::bind_method(D_METHOD("get_specular_intensity"), &LightmapGI::get_specular_intensity);
 
-	//	ClassDB::bind_method(D_METHOD("bake", "from_node"), &LightmapGI::bake, DEFVAL(Variant()));
+#ifdef TOOLS_ENABLED
+	ClassDB::bind_method(D_METHOD("bake", "from_node", "image_data_path"), &LightmapGI::_bake_bind, DEFVAL(String()));
+#endif
 
 	ADD_PROPERTY(PropertyInfo(Variant::INT, "quality", PROPERTY_HINT_ENUM, "Low,Medium,High,Ultra"), "set_bake_quality", "get_bake_quality");
```

### `servers/rendering/rendering_server.cpp`

```diff
@@ void RenderingServer::_bind_methods() {
 	ClassDB::bind_method(D_METHOD("skeleton_set_base_transform_2d", "skeleton", "base_transform"), &RenderingServer::skeleton_set_base_transform_2d);
 
+#ifndef PSP_ENABLED // 3D only.
 	/* Light API */
 
@@ void RenderingServer::_bind_methods() {
 
 	ClassDB::bind_method(D_METHOD("lightmap_set_probe_capture_update_speed", "speed"), &RenderingServer::lightmap_set_probe_capture_update_speed);
+#endif
 
 	/* PARTICLES API */
@@ void RenderingServer::_bind_methods() {
 	BIND_ENUM_CONSTANT(RSE::PARTICLES_DRAW_ORDER_VIEW_DEPTH);
 
+#ifndef PSP_ENABLED // 3D only.
 	/* PARTICLES COLLISION */
 
@@ void RenderingServer::_bind_methods() {
 	ClassDB::bind_method(D_METHOD("camera_set_compositor", "camera", "compositor"), &RenderingServer::camera_set_compositor);
 	ClassDB::bind_method(D_METHOD("camera_set_use_vertical_aspect", "camera", "enable"), &RenderingServer::camera_set_use_vertical_aspect);
+#endif
 
 	/* VIEWPORT */
@@ void RenderingServer::_bind_methods() {
 	BIND_ENUM_CONSTANT(RSE::VIEWPORT_VRS_UPDATE_MAX);
 
+#ifndef PSP_ENABLED // 3D only.
 	/* SKY API */
 
@@ void RenderingServer::_bind_methods() {
 	BIND_ENUM_CONSTANT(RSE::BAKE_CHANNEL_ORM);
 	BIND_ENUM_CONSTANT(RSE::BAKE_CHANNEL_EMISSION);
+#endif
 
 	/* CANVAS (2D) */
```

### `servers/rendering/dummy/storage/material_storage.h`

```diff
@@ private:
 	mutable RID_Owner<DummyShader, true> shader_owner;
 
+#ifndef PSP_ENABLED // Has its own parser for the few things that work.
 	ShaderCompiler dummy_compiler;
+#endif
 	HashSet<RID> dummy_embedded_set;
```

### `servers/rendering/dummy/storage/material_storage.cpp`

```diff
@@ MaterialStorage *MaterialStorage::singleton = nullptr;
 MaterialStorage::MaterialStorage() {
 	singleton = this;
+#ifndef PSP_ENABLED
 	ShaderCompiler::DefaultIdentifierActions actions;
 	dummy_compiler.initialize(actions);
+#endif
 }
 
@@ void MaterialStorage::shader_free(RID p_rid) {
 
 void MaterialStorage::shader_set_code(RID p_shader, const String &p_code) {
+#ifndef PSP_ENABLED
 	DummyShader *shader = shader_owner.get_or_null(p_shader);
 	ERR_FAIL_NULL(shader);
@@ void MaterialStorage::shader_set_code(RID p_shader, const String &p_code) {
 	Error err = MaterialStorage::get_singleton()->dummy_compiler.compile(new_mode, p_code, &actions, "", gen_code);
 	ERR_FAIL_COND_MSG(err != OK, "Shader compilation failed.");
+#endif
 }
 
 void MaterialStorage::get_shader_parameter_list(RID p_shader, List<PropertyInfo> *p_param_list) const {
+#ifndef PSP_ENABLED
 	DummyShader *shader = shader_owner.get_or_null(p_shader);
 	ERR_FAIL_NULL(shader);
@@ void MaterialStorage::get_shader_parameter_list(RID p_shader, List<PropertyInfo>
 		p_param_list->push_back(pi);
 	}
+#endif
 }
 
@@ void MaterialStorage::material_set_next_pass(RID p_material, RID p_next_material
 
 void MaterialStorage::material_get_instance_shader_parameters(RID p_material, List<InstanceShaderParam> *r_parameters) {
+#ifndef PSP_ENABLED
 	DummyMaterial *material = material_owner.get_or_null(p_material);
 	ERR_FAIL_NULL(material);
@@ void MaterialStorage::material_get_instance_shader_parameters(RID p_material, Li
 		material_get_instance_shader_parameters(material->next_pass, r_parameters);
 	}
+#endif
 }
```

## Documentation and other files

- `doc/classes/ProjectSettings.xml`, `doc/classes/ResourceLoader.xml`: descriptions of the new settings and methods. Needed only for `--doctool` checks.
