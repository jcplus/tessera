import createModule from "./tessera.mjs";

export async function createTessera(config = {}) {
  const m = await createModule(config);

  function take(ptr) {
    if (!ptr) throw new Error("No Tessera response");
    try {
      return m.UTF8ToString(ptr);
    } finally {
      m._ts_free(ptr);
    }
  }

  return {
    version: m.UTF8ToString(m._ts_version()),
    open(engine = "world", options = {}) {
      const error = m._malloc(4);
      let handle;
      try {
        m.setValue(error, 0, "i32");
        handle = m.ccall("ts_open", "number", ["string", "string", "number"],
                         [engine, JSON.stringify(options), error]);
        if (!handle) throw new Error(take(m.getValue(error, "i32")));
      } finally {
        m._free(error);
      }
      function current() {
        if (!handle) throw new Error("Tessera session closed");
        return handle;
      }
      return {
        call(op, args = {}) {
          const host = current();
          const data = m.stringToNewUTF8(JSON.stringify(args));
          try {
            const ptr = m.ccall("ts_call", "number", ["number", "string", "number"],
                                [host, op, data]);
            const reply = JSON.parse(take(ptr));
            if (!reply.ok) throw new Error(reply.error);
            return reply.result;
          } finally {
            m._free(data);
          }
        },
        // A live view of a grid channel, or null; take it anew after each call or tick.
        channel(name) {
          const host = current(), out = m._malloc(8);
          try {
            const ptr = m.ccall("ts_channel", "number", ["number", "string", "number", "number"],
                                [host, name, out, out + 4]);
            if (!ptr) return null;
            const size = m.getValue(out, "i32"), comps = m.getValue(out + 4, "i32");
            return { size, comps, values: new Float32Array(m.HEAPF32.buffer, ptr, size * size * comps) };
          } finally {
            m._free(out);
          }
        },
        // Rows of numbers as they lie in memory, or null: a list of a mesh that
        // call("present") laid out, or without a part a table such as
        // "physics.poses". Take it anew after each call or tick; `version`
        // tells whether it changed.
        view(name, part = null) {
          const host = current(), out = m._malloc(16);
          try {
            if (!m.ccall("ts_view", "number", ["number", "string", "string", "number"], [host, name, part, out])) return null;
            const [ptr, count, comps, version] = [0, 4, 8, 12].map(at => m.getValue(out + at, "i32"));
            const Kind = part === "indices" || part === "ids" ? Uint32Array : Float32Array;
            return { count, comps, version, values: new Kind(m.HEAPF32.buffer, ptr, count * comps) };
          } finally {
            m._free(out);
          }
        },
        tick(seconds) { return Boolean(m._ts_tick(current(), seconds)); },
        close() {
          if (handle) m._ts_close(handle);
          handle = 0;
        }
      };
    }
  };
}
