#include "session.hpp"
#include <cstring>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/godot.hpp>

namespace godot {

class TesseraWorld : public RefCounted {
  GDCLASS(TesseraWorld, RefCounted)
  tessera_binding::Session session;

 protected:
  static void _bind_methods() {
    ClassDB::bind_method(D_METHOD("open_world", "engine", "options"), &TesseraWorld::open_world);
    ClassDB::bind_method(D_METHOD("request", "op", "args"), &TesseraWorld::request);
    ClassDB::bind_method(D_METHOD("view", "name", "part"), &TesseraWorld::view);
    ClassDB::bind_method(D_METHOD("step", "seconds"), &TesseraWorld::step);
    ClassDB::bind_method(D_METHOD("close_world"), &TesseraWorld::close_world);
  }

 public:
  String open_world(const String& engine, const String& options) {
    auto error = session.open(engine.utf8().get_data(), options.utf8().get_data());
    return error ? String::utf8(error.get()) : String();
  }
  String request(const String& op, const String& args) {
    auto reply = session.request(op.utf8().get_data(), args.utf8().get_data());
    return String::utf8(reply.get());
  }
  // {count, comps, version, values}, empty when there is none. "indices" and
  // "ids" come as whole numbers, all else as floats.
  Dictionary view(const String& name, const String& part) {
    Dictionary out;
    ts_rows rows{};
    if (!session.view(name.utf8().get_data(), part.utf8().get_data(), rows)) return out;
    const int64_t size = int64_t(rows.count) * rows.comps;
    out["count"] = rows.count, out["comps"] = rows.comps, out["version"] = rows.version;
    if (part == "indices" || part == "ids") {
      PackedInt32Array values;
      values.resize(size);
      if (size) std::memcpy(values.ptrw(), rows.data, size_t(size) * 4);
      out["values"] = values;
    } else {
      PackedFloat32Array values;
      values.resize(size);
      if (size) std::memcpy(values.ptrw(), rows.data, size_t(size) * 4);
      out["values"] = values;
    }
    return out;
  }
  bool step(double seconds) { return session.step(seconds); }
  void close_world() { session.close(); }
};

static void initialize(ModuleInitializationLevel level) {
  if (level == MODULE_INITIALIZATION_LEVEL_SCENE) ClassDB::register_class<TesseraWorld>();
}

static void terminate(ModuleInitializationLevel) {}

}  // namespace godot

extern "C" GDExtensionBool GDE_EXPORT tessera_init(GDExtensionInterfaceGetProcAddress get_proc,
    GDExtensionClassLibraryPtr library, GDExtensionInitialization* init) {
  godot::GDExtensionBinding::InitObject binding(get_proc, library, init);
  binding.register_initializer(godot::initialize);
  binding.register_terminator(godot::terminate);
  binding.set_minimum_library_initialization_level(godot::MODULE_INITIALIZATION_LEVEL_SCENE);
  return binding.init();
}
