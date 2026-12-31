// C# side of BriansGameEngine. Compile this file into every game assembly:
//   <Compile Include="path/to/Sandbox/CSharpScripts/BGE/Engine.cs" />
#nullable enable
using System;
using System.Collections.Generic;
using System.Numerics;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;

namespace BGE
{
    /// <summary>Base class for gameplay scripts. One instance is created per entity.</summary>
    public abstract class Behaviour
    {
        public uint EntityId { get; internal set; }
        public Vector3 Position { get => Engine.GetPosition(EntityId); set => Engine.SetPosition(EntityId, value); }

        public virtual void OnStart() { }
        public virtual void OnUpdate(float dt) { }
        public virtual void OnTriggerEnter(uint otherEntity, string otherTag) { }
        public virtual void OnDestroy() { }
    }

    public static unsafe class Engine
    {
        /// <summary>Returned when a lookup or spawn finds nothing.</summary>
        public const uint NullEntity = 0xFFFFFFFF;

        // Must match NativeApi in Engine/Scripting/CSharpHost.cpp.
        [StructLayout(LayoutKind.Sequential)]
        private struct NativeApi
        {
            public int Size;
            public delegate* unmanaged<byte*, void> Log;
            public delegate* unmanaged<byte*, int> KeyDown;
            public delegate* unmanaged<int, int> MouseDown;
            public delegate* unmanaged<uint, Vector3*, void> GetPosition;
            public delegate* unmanaged<uint, Float3, void> SetPosition;
            public delegate* unmanaged<uint, Vector3*, void> GetForward;
            public delegate* unmanaged<uint, Float3, void> SetForward;
            public delegate* unmanaged<uint, Vector3*, void> GetVelocity;
            public delegate* unmanaged<uint, Float3, void> SetVelocity;
            public delegate* unmanaged<uint, Float3, void> ApplyImpulse;
            public delegate* unmanaged<byte*, Float3, uint> Spawn;
            public delegate* unmanaged<byte*, Float3, uint> InstantiatePrefab;
            public delegate* unmanaged<uint, void> Destroy;
            public delegate* unmanaged<byte*, uint> FindByName;
            public delegate* unmanaged<byte*, uint> FindByTag;
            public delegate* unmanaged<byte*, int> CountWithTag;
            public delegate* unmanaged<uint, byte*, int, int> GetTag;
            public delegate* unmanaged<uint, byte*, float, void> PlayAnimation;
            public delegate* unmanaged<byte*, Float3, int, void> SpawnParticles;
            public delegate* unmanaged<byte*, Float3, float, void> PlaySound;
            public delegate* unmanaged<float, float, Float3, float, void> PlayBeep;
            public delegate* unmanaged<byte*, void> LoadScene;
            public delegate* unmanaged<byte*, byte*, byte*, float, void> EmitNarrative;
            public delegate* unmanaged<Vector3*, int*, int*, void> GetRemote;
            public delegate* unmanaged<int> ConsumeStrike;
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct Float3
        {
            public float X, Y, Z;
            public static implicit operator Float3(Vector3 v) => new() { X = v.X, Y = v.Y, Z = v.Z };
        }

        private static NativeApi _api;
        private static readonly Dictionary<uint, Behaviour> _instances = new();

        private static byte[] Utf8(string s) => Encoding.UTF8.GetBytes((s ?? "") + "\0");

        public static void Log(string message) { fixed (byte* p = Utf8(message)) _api.Log(p); }
        public static bool IsKeyDown(string key) { fixed (byte* p = Utf8(key)) return _api.KeyDown(p) != 0; }
        public static bool IsMouseDown(int button) => _api.MouseDown(button) != 0;

        public static Vector3 GetPosition(uint entity) { Vector3 v; _api.GetPosition(entity, &v); return v; }
        public static void SetPosition(uint entity, Vector3 position) => _api.SetPosition(entity, position);
        public static Vector3 GetForward(uint entity) { Vector3 v; _api.GetForward(entity, &v); return v; }
        public static void SetForward(uint entity, Vector3 forward) => _api.SetForward(entity, forward);
        public static Vector3 GetLinearVelocity(uint entity) { Vector3 v; _api.GetVelocity(entity, &v); return v; }
        public static void SetLinearVelocity(uint entity, Vector3 velocity) => _api.SetVelocity(entity, velocity);
        public static void ApplyImpulse(uint entity, Vector3 impulse) => _api.ApplyImpulse(entity, impulse);

        public static uint SpawnEntity(string name, Vector3 position) { fixed (byte* p = Utf8(name)) return _api.Spawn(p, position); }
        public static uint InstantiatePrefab(string path, Vector3 position) { fixed (byte* p = Utf8(path)) return _api.InstantiatePrefab(p, position); }
        public static void DestroyEntity(uint entity) => _api.Destroy(entity);
        public static uint FindEntityByName(string name) { fixed (byte* p = Utf8(name)) return _api.FindByName(p); }
        public static uint FindEntityByTag(string tag) { fixed (byte* p = Utf8(tag)) return _api.FindByTag(p); }
        public static int CountEntitiesWithTag(string tag) { fixed (byte* p = Utf8(tag)) return _api.CountWithTag(p); }
        public static string GetTag(uint entity)
        {
            byte* buffer = stackalloc byte[256];
            return Encoding.UTF8.GetString(buffer, _api.GetTag(entity, buffer, 256));
        }

        public static void PlayAnimation(uint entity, string clip, float blendSeconds = 0.25f) { fixed (byte* p = Utf8(clip)) _api.PlayAnimation(entity, p, blendSeconds); }
        public static void SpawnParticles(string preset, Vector3 position, int count = 16) { fixed (byte* p = Utf8(preset)) _api.SpawnParticles(p, position, count); }
        public static void PlaySound(string path, Vector3 position, float volume = 1f) { fixed (byte* p = Utf8(path)) _api.PlaySound(p, position, volume); }
        public static void PlayBeep(float hz, float seconds, Vector3 position, float volume = 0.35f) => _api.PlayBeep(hz, seconds, position, volume);
        public static void LoadScene(string path) { fixed (byte* p = Utf8(path)) _api.LoadScene(p); }

        public static void EmitNarrativeEvent(string type, string actor, string target, float magnitude)
        {
            fixed (byte* t = Utf8(type), a = Utf8(actor), g = Utf8(target)) _api.EmitNarrative(t, a, g, magnitude);
        }

        /// <summary>Phone gamepad state: stick direction on X/Z plus the fire and dash buttons.</summary>
        public static Vector3 GetRemoteMove(out bool fire, out bool dash)
        {
            Vector3 v; int f, d;
            _api.GetRemote(&v, &f, &d);
            fire = f != 0; dash = d != 0;
            return v;
        }
        public static bool ConsumeFireTvStrike() => _api.ConsumeStrike() != 0;

        // ---- Called by the engine -------------------------------------------------------------

        // An exception must never cross back into native code, so every entry point catches.
        private static void Guard(string where, Action action)
        {
            try { action(); }
            catch (Exception ex)
            {
                var inner = ex is TargetInvocationException { InnerException: { } i } ? i : ex;
                Log($"{where} threw {inner.GetType().Name}: {inner.Message}\n{inner.StackTrace}");
            }
        }

        [UnmanagedCallersOnly]
        internal static void Initialize(IntPtr api)
        {
            var given = Marshal.ReadInt32(api);
            if (given != sizeof(NativeApi)) { Console.Error.WriteLine($"BGE: Engine.cs is out of date (table is {given} bytes, expected {sizeof(NativeApi)})"); return; }
            _api = *(NativeApi*)api;
        }

        [UnmanagedCallersOnly]
        internal static int Create(uint entity, IntPtr className)
        {
            if (_api.Size == 0) return 0;
            var name = Marshal.PtrToStringUTF8(className) ?? "";
            var ok = false;
            Guard(name + ".OnStart", () =>
            {
                var type = typeof(Engine).Assembly.GetType(name);
                if (type == null) { Log($"Class {name} was not found"); return; }
                if (!typeof(Behaviour).IsAssignableFrom(type) || type.IsAbstract) { Log($"{name} must derive from BGE.Behaviour"); return; }
                var b = (Behaviour)Activator.CreateInstance(type)!;
                b.EntityId = entity;
                _instances[entity] = b;
                ok = true;
                b.OnStart();
            });
            return ok ? 1 : 0;
        }

        [UnmanagedCallersOnly]
        internal static void Update(uint entity, float dt)
        {
            if (_instances.TryGetValue(entity, out var b)) Guard(b.GetType().Name + ".OnUpdate", () => b.OnUpdate(dt));
        }

        [UnmanagedCallersOnly]
        internal static void Trigger(uint entity, uint other)
        {
            if (_instances.TryGetValue(entity, out var b)) Guard(b.GetType().Name + ".OnTriggerEnter", () => b.OnTriggerEnter(other, GetTag(other)));
        }

        [UnmanagedCallersOnly]
        internal static void DestroyInstance(uint entity)
        {
            if (_instances.Remove(entity, out var b)) Guard(b.GetType().Name + ".OnDestroy", b.OnDestroy);
        }

        [UnmanagedCallersOnly]
        internal static void ResetAll() => _instances.Clear();

        [UnmanagedCallersOnly]
        internal static int InvokeStatic(IntPtr className, IntPtr method, int value)
        {
            var cls = Marshal.PtrToStringUTF8(className) ?? "";
            var name = Marshal.PtrToStringUTF8(method) ?? "";
            var target = typeof(Engine).Assembly.GetType(cls)?.GetMethod(name, BindingFlags.Public | BindingFlags.Static, new[] { typeof(int) });
            if (target == null) return 0;
            Guard($"{cls}.{name}", () => target.Invoke(null, new object[] { value }));
            return 1;
        }
    }
}
