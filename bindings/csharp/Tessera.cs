// Tessera for C# (Unity, Godot .NET, Stride, plain .NET). P/Invoke over the
// C ABI; JSON in, JSON out. Put the native library next to this file
// (Unity: Assets/Plugins/<platform>/) and use:
//
//   using var world = new Tessera.Host("world", "{\"size\":257,\"device\":\"auto\"}");
//   world.Call("terrain.generate", "{\"amplitude\":14}");
//   world.Call("export", "{\"out\":\"Assets/World\",\"profile\":\"unity\"}");
using System;
using System.Runtime.InteropServices;

namespace Tessera
{
    public sealed class TesseraException : Exception
    {
        public TesseraException(string message) : base(message) { }
    }

    internal static class Native
    {
        const string Lib = "tessera";
        [DllImport(Lib)] public static extern IntPtr ts_version();
        [DllImport(Lib)] public static extern IntPtr ts_open(byte[] engine, byte[] options, out IntPtr error);
        [DllImport(Lib)] public static extern void ts_close(IntPtr host);
        [DllImport(Lib)] public static extern IntPtr ts_call(IntPtr host, byte[] op, byte[] args);
        [DllImport(Lib)] public static extern int ts_tick(IntPtr host, double dt);
        [DllImport(Lib)] public static extern IntPtr ts_channel(IntPtr host, byte[] name, out int n, out int comps);
        [DllImport(Lib)] public static extern void ts_free(IntPtr text);

        public static byte[] Utf8(string s) => System.Text.Encoding.UTF8.GetBytes((s ?? "") + "\0");

        public static string Take(IntPtr p)
        {
            if (p == IntPtr.Zero) return null;
            int len = 0;
            while (Marshal.ReadByte(p, len) != 0) len++;
            var bytes = new byte[len];
            Marshal.Copy(p, bytes, 0, len);
            ts_free(p);
            return System.Text.Encoding.UTF8.GetString(bytes);
        }
    }

    /// <summary>One Tessera host: the world engine or a single branch engine.</summary>
    public sealed class Host : IDisposable
    {
        IntPtr handle;

        public Host(string engine = "world", string optionsJson = "{}")
        {
            handle = Native.ts_open(Native.Utf8(engine), Native.Utf8(optionsJson), out var error);
            if (handle == IntPtr.Zero) throw new TesseraException(Native.Take(error) ?? "open failed");
        }

        public static string Version => Marshal.PtrToStringAnsi(Native.ts_version());

        /// <summary>Runs an op and returns the full reply JSON: {"ok":..,"result":..}.</summary>
        public string CallRaw(string op, string argsJson = "{}") =>
            Native.Take(Native.ts_call(handle, Native.Utf8(op), Native.Utf8(argsJson)));

        /// <summary>Runs an op; throws on failure; returns the reply JSON.</summary>
        public string Call(string op, string argsJson = "{}")
        {
            string reply = CallRaw(op, argsJson);
            if (reply == null || !reply.StartsWith("{\"ok\":true")) throw new TesseraException(reply);
            return reply;
        }

        /// <summary>Realtime step. True while something still moves.</summary>
        public bool Tick(double dt) => Native.ts_tick(handle, dt) != 0;

        /// <summary>Copies a grid channel (e.g. "terrain.height") into a float array.</summary>
        public float[] Channel(string name, out int size, out int comps)
        {
            IntPtr p = Native.ts_channel(handle, Native.Utf8(name), out size, out comps);
            if (p == IntPtr.Zero) throw new TesseraException("no channel " + name);
            var data = new float[size * size * comps];
            Marshal.Copy(p, data, 0, data.Length);
            return data;
        }

        public void Dispose()
        {
            if (handle != IntPtr.Zero) Native.ts_close(handle);
            handle = IntPtr.Zero;
        }
    }
}
