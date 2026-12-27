using System.Runtime.InteropServices;

namespace GameScripts
{
    public static class Engine
    {
        [DllImport("__Internal", EntryPoint = "BGE_PlayAnimation", CallingConvention = CallingConvention.Cdecl)]
        private static extern void NativePlayAnimation(
            [MarshalAs(UnmanagedType.LPUTF8Str)] string entityName,
            [MarshalAs(UnmanagedType.LPUTF8Str)] string clipName,
            float blendTime);

        [DllImport("__Internal", EntryPoint = "BGE_PlayAnimationById", CallingConvention = CallingConvention.Cdecl)]
        private static extern void NativePlayAnimationById(
            uint entityId,
            [MarshalAs(UnmanagedType.LPUTF8Str)] string clipName,
            float blendTime);

        public static void PlayAnimation(string entityName, string clipName, float blendTime = 0.25f)
            => NativePlayAnimation(entityName, clipName, blendTime);

        public static void PlayAnimation(uint entityId, string clipName, float blendTime = 0.25f)
            => NativePlayAnimationById(entityId, clipName, blendTime);
    }
}
