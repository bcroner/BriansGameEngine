using System.Numerics;
using System.Runtime.CompilerServices;

namespace ArenaWaveShooter
{
    // InternalCall bindings exposed by BriansGameEngine CSharpScriptingHost
    public static class EngineBridge
    {
        [MethodImpl(MethodImplOptions.InternalCall)]
        public static extern void Log(string msg);

        [MethodImpl(MethodImplOptions.InternalCall)]
        public static extern bool IsKeyDown(string keyName);

        [MethodImpl(MethodImplOptions.InternalCall)]
        public static extern bool IsMouseDown(int button);

        [MethodImpl(MethodImplOptions.InternalCall)]
        public static extern Vector3 GetPosition(ulong entityId);

        [MethodImpl(MethodImplOptions.InternalCall)]
        public static extern void SetForward(ulong entityId, Vector3 forward);

        [MethodImpl(MethodImplOptions.InternalCall)]
        public static extern void SetLinearVelocity(ulong entityId, Vector3 velocity);

        [MethodImpl(MethodImplOptions.InternalCall)]
        public static extern void ApplyImpulse(ulong entityId, Vector3 impulse);

        [MethodImpl(MethodImplOptions.InternalCall)]
        public static extern ulong InstantiatePrefab(string prefabPath, Vector3 position);

        [MethodImpl(MethodImplOptions.InternalCall)]
        public static extern int CountEntitiesWithTag(string tag);

        [MethodImpl(MethodImplOptions.InternalCall)]
        public static extern void PlayAudioOneShot(string clipPath, Vector3 pos, float volume);

        [MethodImpl(MethodImplOptions.InternalCall)]
        public static extern void LoadScene(string scenePath);
    }
}
