# Holdout calibration: 10 seeds, 8 held-out tracks/variant

Pass rate per check (real music judged as takes). Target: >= 90%.

| variant | fidelity | accuracy | diversity | identity | protected |
|---|---|---|---|---|---|
| house.base | ⚠️ 30% | ⚠️ 60% | ✅ 100% | ⚠️ 0% | ✅ 100% |
| house.deep | ⚠️ 0% | ⚠️ 10% | ✅ 100% | ⚠️ 0% | ✅ 100% |

Suggested thresholds = what real music reaches in 90% of seeds:

- fidelity: <= 1.205 (worst variant p90)
- accuracy: >= 0.35 (worst variant p10)
- diversity: >= 8.0 (worst variant p10)
- identity: <= 1.071 (worst variant p90)
