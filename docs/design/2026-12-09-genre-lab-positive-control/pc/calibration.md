# Holdout calibration: 10 seeds, 8 held-out tracks/variant

Pass rate per check (real music judged as takes). Target: >= 90%.

| variant | fidelity | accuracy | diversity | identity | protected |
|---|---|---|---|---|---|
| house.base | ⚠️ 70% | ⚠️ 60% | ✅ 100% | ⚠️ 0% | ✅ 100% |
| techno.base | ✅ 90% | ⚠️ 20% | ✅ 100% | ⚠️ 0% | ✅ 100% |

Suggested thresholds = what real music reaches in 90% of seeds:

- fidelity: <= 1.042 (worst variant p90)
- accuracy: >= 0.375 (worst variant p10)
- diversity: >= 8.0 (worst variant p10)
- identity: <= 1.043 (worst variant p90)
