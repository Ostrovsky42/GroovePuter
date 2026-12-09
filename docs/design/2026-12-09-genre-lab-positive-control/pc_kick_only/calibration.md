# Holdout calibration: 10 seeds, 8 held-out tracks/variant

Pass rate per check (real music judged as takes). Target: >= 90%.

| variant | fidelity | accuracy | diversity | identity | protected |
|---|---|---|---|---|---|
| house.base | ⚠️ 80% | ⚠️ 60% | ⚠️ 30% | ✅ 100% | ✅ 100% |
| techno.base | ✅ 90% | ⚠️ 0% | ✅ 100% | ⚠️ 0% | ✅ 100% |

Suggested thresholds = what real music reaches in 90% of seeds:

- fidelity: <= 1.135 (worst variant p90)
- accuracy: >= 0.237 (worst variant p10)
- diversity: >= 1.9 (worst variant p10)
- identity: <= 1.443 (worst variant p90)
