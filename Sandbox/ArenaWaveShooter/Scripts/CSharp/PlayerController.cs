using System;
using System.Numerics;

namespace ArenaWaveShooter
{
    public class PlayerController
    {
        public ulong EntityId;
        public float MoveSpeed = 9.5f;
        public float DashImpulse = 18.0f;
        public float FireCooldown = 0.16f;
        public int Health = 100;

        private float _fireTimer = 0.0f;
        private float _dashTimer = 0.0f;
        private Vector3 _facing = new Vector3(0f, 0f, -1f);

        public void OnStart()
        {
            EngineBridge.Log($"[C# PlayerController] Initialized on entity {EntityId}");
        }

        public void OnUpdate(float dt)
        {
            if (Health <= 0) return;

            _fireTimer = MathF.Max(0f, _fireTimer - dt);
            _dashTimer = MathF.Max(0f, _dashTimer - dt);

            Vector3 input = Vector3.Zero;
            if (EngineBridge.IsKeyDown("W")) input.Z -= 1f;
            if (EngineBridge.IsKeyDown("S")) input.Z += 1f;
            if (EngineBridge.IsKeyDown("A")) input.X -= 1f;
            if (EngineBridge.IsKeyDown("D")) input.X += 1f;

            if (input.LengthSquared() > 0.001f)
            {
                _facing = Vector3.Normalize(input);
                EngineBridge.SetLinearVelocity(EntityId, _facing * MoveSpeed);
            }
            else
            {
                EngineBridge.SetLinearVelocity(EntityId, Vector3.Zero);
            }

            if (EngineBridge.IsKeyDown("LeftShift") && _dashTimer <= 0f)
            {
                EngineBridge.ApplyImpulse(EntityId, _facing * DashImpulse);
                _dashTimer = 1.25f;
            }

            if ((EngineBridge.IsKeyDown("Space") || EngineBridge.IsMouseDown(0)) && _fireTimer <= 0f)
            {
                FirePlasmaBolt();
                _fireTimer = FireCooldown;
            }
        }

        private void FirePlasmaBolt()
        {
            Vector3 pos = EngineBridge.GetPosition(EntityId) + _facing * 1.1f;
            ulong boltId = EngineBridge.InstantiatePrefab(
                "Sandbox/ArenaWaveShooter/Prefabs/PlasmaBolt.prefab.json",
                pos
            );
            EngineBridge.SetForward(boltId, _facing);
            EngineBridge.PlayAudioOneShot("Sandbox/ArenaWaveShooter/Audio/laser.wav", pos, 0.7f);
        }

        public void OnTriggerEnter(ulong otherEntity, string otherTag)
        {
            if (otherTag == "Enemy")
            {
                Health = Math.Max(0, Health - 15);
                EngineBridge.Log($"[C# PlayerController] Hit by SeekerDrone! HP: {Health}");
                if (Health == 0)
                {
                    EngineBridge.Log("[C# PlayerController] Player defeated — resetting wave.");
                    WaveDirector.ResetArena();
                }
            }
        }
    }
}
