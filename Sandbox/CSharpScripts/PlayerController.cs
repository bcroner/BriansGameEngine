using System.Numerics;
using BGE;

namespace GameScripts
{
    /// <summary>Minimal example: WASD moves the entity, Space makes it jump.</summary>
    public class PlayerController : Behaviour
    {
        public float MoveSpeed = 5f;

        public override void OnStart() => Engine.Log($"PlayerController started on entity {EntityId}");

        public override void OnUpdate(float dt)
        {
            var move = Vector3.Zero;
            if (Engine.IsKeyDown("W")) move.Z -= 1f;
            if (Engine.IsKeyDown("S")) move.Z += 1f;
            if (Engine.IsKeyDown("A")) move.X -= 1f;
            if (Engine.IsKeyDown("D")) move.X += 1f;
            if (move != Vector3.Zero) move = Vector3.Normalize(move) * MoveSpeed;

            // Keep the vertical speed so gravity still works.
            var velocity = Engine.GetLinearVelocity(EntityId);
            var grounded = MathF.Abs(velocity.Y) < 0.05f;
            velocity = new Vector3(move.X, Engine.IsKeyDown("Space") && grounded ? 5f : velocity.Y, move.Z);
            Engine.SetLinearVelocity(EntityId, velocity);
        }
    }
}
