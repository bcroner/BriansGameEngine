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

// Extension methods for LAN Phone Gamepad & Fire TV Receiver (:8081)
namespace ArenaWaveShooter
{
    public static class RemoteBridge
    {
        [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.InternalCall)]
        public static extern Vector3 GetPhoneLeftStick();

        [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.InternalCall)]
        public static extern Vector3 GetPhoneRightStick();

        [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.InternalCall)]
        public static extern bool IsPhoneTriggerDown();

        [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.InternalCall)]
        public static extern bool ConsumeFireTvStrike();

        [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.InternalCall)]
        public static extern void EmitNarrativeEvent(string eventType, string actorRole, string targetRole, float magnitude);
    }
}
