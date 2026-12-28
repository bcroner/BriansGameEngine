using System;
using System.Numerics;

namespace ArenaWaveShooter
{
    public class WaveDirector
    {
        public ulong EntityId;
        public static int CurrentWave = 1;
        public static int Score = 0;

        private float _spawnTimer = 1.5f;
        private int _remainingToSpawn = 4;
        private float _arenaRadius = 16.0f;
        private Random _rng = new Random();

        public void OnStart()
        {
            CurrentWave = 1;
            Score = 0;
            _remainingToSpawn = 4;
            EngineBridge.Log("[C# WaveDirector] Arena Wave 1 started!");
        }

        public void OnUpdate(float dt)
        {
            _spawnTimer -= dt;
            if (_remainingToSpawn > 0 && _spawnTimer <= 0f)
            {
                SpawnSeekerDrone();
                _remainingToSpawn--;
                _spawnTimer = MathF.Max(0.45f, 1.8f - CurrentWave * 0.12f);
            }
            else if (_remainingToSpawn == 0 && EngineBridge.CountEntitiesWithTag("Enemy") == 0)
            {
                CurrentWave++;
                _remainingToSpawn = 3 + CurrentWave * 2;
                _spawnTimer = 2.0f;
                EngineBridge.Log($"[C# WaveDirector] Advancing to Wave {CurrentWave} ({_remainingToSpawn} drones)");
            }
        }

        private void SpawnSeekerDrone()
        {
            double angle = _rng.NextDouble() * Math.PI * 2.0;
            Vector3 spawnPos = new Vector3(
                (float)Math.Cos(angle) * _arenaRadius,
                1.2f,
                (float)Math.Sin(angle) * _arenaRadius
            );
            EngineBridge.InstantiatePrefab(
                "Sandbox/ArenaWaveShooter/Prefabs/DroneEnemy.prefab.json",
                spawnPos
            );
        }

        public static void RegisterKill(int points)
        {
            Score += points;
            EngineBridge.Log($"[C# WaveDirector] Drone neutralized! Score: {Score}");
        }

        public static void ResetArena()
        {
            CurrentWave = 1;
            Score = 0;
            EngineBridge.LoadScene("Sandbox/ArenaWaveShooter/ArenaWaveShooter.bge.json");
        }
    }
}
