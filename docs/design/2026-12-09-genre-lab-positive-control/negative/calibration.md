# Holdout calibration: 10 seeds, 8 held-out tracks/variant

Pass rate per check (real music judged as takes). Target: >= 90%.

| variant | fidelity | accuracy | diversity | identity | protected |
|---|---|---|---|---|---|
| house.a | ⚠️ 0% | ⚠️ 10% | ✅ 100% | ⚠️ 0% | ✅ 100% |
| house.b | ⚠️ 0% | ⚠️ 10% | ✅ 100% | ⚠️ 0% | ✅ 100% |

Suggested thresholds = what real music reaches in 90% of seeds:

- fidelity: <= 1.133 (worst variant p90)
- accuracy: >= 0.125 (worst variant p10)
- diversity: >= 8.0 (worst variant p10)
- identity: <= 0.913 (worst variant p90)
