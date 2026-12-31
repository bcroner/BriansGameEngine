using System;
using System.Numerics;
using BGE;

namespace ArenaWaveShooter
{
    public class WaveDirector : Behaviour
    {
        public static int CurrentWave = 1;
        public static int Score = 0;

        private float _spawnTimer = 1.5f;
        private int _remainingToSpawn = 4;
        private const float MinPlayerDistance = 6.0f;
        private float _arenaRadius = 14.0f;
        private Random _rng = new Random();

        public override void OnStart()
        {
            CurrentWave = 1;
            Score = 0;
            _remainingToSpawn = 4;
            Engine.Log("[WaveDirector] Arena Wave 1 started!");
        }

        public override void OnUpdate(float dt)
        {
            _spawnTimer -= dt;
            if (_remainingToSpawn > 0 && _spawnTimer <= 0f)
            {
                SpawnSeekerDrone();
                _remainingToSpawn--;
                _spawnTimer = MathF.Max(0.45f, 1.8f - CurrentWave * 0.12f);
            }
            else if (_remainingToSpawn == 0 && Engine.CountEntitiesWithTag("Enemy") == 0)
            {
                CurrentWave++;
                _remainingToSpawn = 3 + CurrentWave * 2;
                _spawnTimer = 2.0f;
                Engine.Log($"[WaveDirector] Advancing to Wave {CurrentWave} ({_remainingToSpawn} drones)");
            }
        }

        private void SpawnSeekerDrone()
        {
            // Never appear on top of the player: try again until there is time to react.
            uint player = Engine.FindEntityByTag("Player");
            Vector3 spawnPos;
            int tries = 0;
            do
            {
                double angle = _rng.NextDouble() * Math.PI * 2.0;
                spawnPos = new Vector3((float)Math.Cos(angle) * _arenaRadius, 1.2f, (float)Math.Sin(angle) * _arenaRadius);
            }
            while (player != Engine.NullEntity && Vector3.Distance(spawnPos, Engine.GetPosition(player)) < MinPlayerDistance && ++tries < 32);

            Engine.InstantiatePrefab(
                "Sandbox/ArenaWaveShooter/Prefabs/DroneEnemy.prefab.json",
                spawnPos
            );
        }

        public static void RegisterKill(int points)
        {
            Score += points;
            Engine.Log($"[WaveDirector] Drone neutralized! Score: {Score}");
        }

        public static void ResetArena()
        {
            CurrentWave = 1;
            Score = 0;
            Engine.LoadScene("Sandbox/ArenaWaveShooter/ArenaWaveShooter.bge.json");
        }
    }
}
