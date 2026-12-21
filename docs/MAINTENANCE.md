# Repository maintenance

## Which branch or version to use

| Purpose | Source |
| --- | --- |
| Install or troubleshoot the released binary | [v0.9.38 release](https://github.com/Ostrovsky42/GroovePuter/releases/tag/v0.9.38) and its pinned [manual](https://github.com/Ostrovsky42/GroovePuter/blob/v0.9.38/MANUAL.md) |
| Start a new, independent change | `main`, the default branch. It contains the unreleased recipe work from [#535](https://github.com/Ostrovsky42/GroovePuter/pull/535). |
| Review the combined SEQTRAK Studio and SONG TAKE candidate | `integration/seqtrak-take` / [draft #536](https://github.com/Ostrovsky42/GroovePuter/pull/536). Keep device acceptance and candidate-only docs on that line. |
| Revisit an older experiment | Start from the original PR, immutable commit or tag, not a branch name that happens to contain `dev` or `release`. |

## What still needs review

- **Integration:** [#536](https://github.com/Ostrovsky42/GroovePuter/pull/536) is a draft. The PR records the exact CI head and the hardware checklist. Check the actual device build; older flashes and mock-only writes are not Yamaha read-back.
- **Separate follow-ups:** [#514](https://github.com/Ostrovsky42/GroovePuter/pull/514) is research; [#505](https://github.com/Ostrovsky42/GroovePuter/pull/505) is historical hardware evidence; [#506](https://github.com/Ostrovsky42/GroovePuter/pull/506) is a MATERIAL/GENRE UX candidate. Review or extract each on its own merits rather than pulling it into #536.
- **Historical review queue:** [#500](https://github.com/Ostrovsky42/GroovePuter/pull/500), [#502](https://github.com/Ostrovsky42/GroovePuter/pull/502), [#490](https://github.com/Ostrovsky42/GroovePuter/pull/490), [#492](https://github.com/Ostrovsky42/GroovePuter/pull/492) and [#493](https://github.com/Ostrovsky42/GroovePuter/pull/493) use older baselines. Compare each to current source and split out any unique work before merging or closing. In [#493](https://github.com/Ostrovsky42/GroovePuter/pull/493), the FORM transitions are already reachable from `main` via [`50ed4048`](https://github.com/Ostrovsky42/GroovePuter/commit/50ed4048). Its remaining commits cover an alternative PERFORM/ARP and scene-persistence implementation plus a boot-memory change. Preserve that branch for separate review; do not merge it as a FORM fix.
- **Closed without a new merge:** [#494](https://github.com/Ostrovsky42/GroovePuter/pull/494), [#495](https://github.com/Ostrovsky42/GroovePuter/pull/495) and [#496](https://github.com/Ostrovsky42/GroovePuter/pull/496) have heads already reachable from `main`. [#489](https://github.com/Ostrovsky42/GroovePuter/pull/489) was patch-equivalent to [`fbbf0105`](https://github.com/Ostrovsky42/GroovePuter/commit/fbbf0105) already on `main`.

## Safe branch retirement

1. Fetch `main` and resolve the exact branch tip; list both heads and bases of open PRs. Exclude the default and protected branches, active integration/development, release lines, and branches still named in active tooling or evidence.
2. For other branches, require the exact tip to be an ancestor of the current `main`. In a normal clone: `git merge-base --is-ancestor origin/<branch> origin/main` (exit 0). If not, review the branch separately. A clean patch-equivalence check can justify closing a PR, but is not proof the branch's original commits are reachable.
3. Record branch names and full SHAs before any remote deletion. Recheck the live ref against that manifest and do not delete a moved branch. Keep historical tags and links to immutable commits. Never use age, a name prefix or a closed PR alone as the deletion criterion.

Use [the documentation index](README.md) to find user, developer and historical docs. Only the release tag and its acceptance evidence describe what shipped.
