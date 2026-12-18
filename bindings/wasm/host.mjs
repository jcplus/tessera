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
        tick(seconds) { return Boolean(m._ts_tick(current(), seconds)); },
        close() {
          if (handle) m._ts_close(handle);
          handle = 0;
        }
      };
    }
  };
}
