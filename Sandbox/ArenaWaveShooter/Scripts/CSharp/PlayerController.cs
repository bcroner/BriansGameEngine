using System;
using System.Numerics;
using BGE;

namespace ArenaWaveShooter
{
    public class PlayerController : Behaviour
    {
        public float MoveSpeed = 9.5f;
        public float DashSpeed = 26.0f;
        public float FireCooldown = 0.16f;
        public int Health = 100;

        private float _fireTimer = 0.0f;
        private float _dashTimer = 0.0f;
        private float _dashTime = 0.0f;
        private float _hurtTimer = 0.0f;
        private Vector3 _facing = new Vector3(0f, 0f, -1f);

        public override void OnStart()
        {
            Engine.Log($"[Player] Initialized on entity {EntityId}");
        }

        public override void OnUpdate(float dt)
        {
            if (Health <= 0) return;

            _fireTimer = MathF.Max(0f, _fireTimer - dt);
            _dashTimer = MathF.Max(0f, _dashTimer - dt);
            _dashTime = MathF.Max(0f, _dashTime - dt);
            _hurtTimer = MathF.Max(0f, _hurtTimer - dt);

            Vector3 input = Vector3.Zero;
            if (Engine.IsKeyDown("W")) input.Z -= 1f;
            if (Engine.IsKeyDown("S")) input.Z += 1f;
            if (Engine.IsKeyDown("A")) input.X -= 1f;
            if (Engine.IsKeyDown("D")) input.X += 1f;

            if (input.LengthSquared() > 0.001f)
            {
                _facing = Vector3.Normalize(input);
                Engine.SetForward(EntityId, _facing);
            }

            if (Engine.IsKeyDown("LeftShift") && _dashTimer <= 0f)
            {
                _dashTimer = 1.1f;
                _dashTime = 0.14f;
            }

            Vector3 velocity = _dashTime > 0f ? _facing * DashSpeed
                             : input.LengthSquared() > 0.001f ? _facing * MoveSpeed
                             : Vector3.Zero;
            velocity.Y = Engine.GetLinearVelocity(EntityId).Y; // keep gravity
            Engine.SetLinearVelocity(EntityId, velocity);

            if ((Engine.IsKeyDown("Space") || Engine.IsMouseDown(0)) && _fireTimer <= 0f)
            {
                FirePlasmaBolt();
                _fireTimer = FireCooldown;
            }
        }

        private void FirePlasmaBolt()
        {
            Vector3 pos = Engine.GetPosition(EntityId) + _facing * 1.1f;
            uint boltId = Engine.InstantiatePrefab(
                "Sandbox/ArenaWaveShooter/Prefabs/PlasmaBolt.prefab.json",
                pos
            );
            Engine.SetForward(boltId, _facing);
            Engine.PlaySound("Sandbox/ArenaWaveShooter/Audio/laser.wav", pos, 0.7f);
        }

        public override void OnTriggerEnter(uint otherEntity, string otherTag)
        {
            if (otherTag == "Enemy" && _hurtTimer <= 0f)
            {
                _hurtTimer = 0.4f;
                Engine.DestroyEntity(otherEntity);
                Health = Math.Max(0, Health - 15);
                Engine.Log($"[Player] Hit by SeekerDrone! HP: {Health}");
                if (Health == 0)
                {
                    Engine.Log("[Player] Player defeated - resetting wave.");
                    WaveDirector.ResetArena();
                }
            }
        }
    }
}
