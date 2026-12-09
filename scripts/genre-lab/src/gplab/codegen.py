"""profiles.json -> self-contained C++17 constexpr header (flash only, no heap).

The header is a DATA layer. Wiring it into GroovePuter's idiom/recipe tables
is a separate, reviewed PR (see docs/AGENT_TASKS.md, PR-4).
"""
from __future__ import annotations

import hashlib
import json
import re
from datetime import date
from pathlib import Path

import yaml

from . import __version__
from .features import INTERVAL_BUCKETS
from .profile import VariantProfile
from .schema import ROLES, STEPS

MAX_CELLS = 8
MAX_HAT_KITS = 8
SOURCES = ("Measured", "Prior", "Unreliable")
VELOCITY_KEYS = ("kick_protected", "kick_other", "clap", "ch_offbeat", "ch_other", "oh")
VOICE_KEYS = ("clap", "clap_snare", "snare")
MEASURED_ROLES = ("kick",)    # owned by the corpus; a priors file can never replace them


class PriorsError(ValueError):
    pass


def _mask(steps) -> int:
    return sum(1 << int(s) for s in steps)


def _q8_dist(weights) -> list[int]:
    """Quantize a distribution (sum 1) to uint8 summing to exactly 255 (largest remainder),
    so a firmware uint8 accumulator over the weights cannot overflow."""
    raw = [float(w) * 255 for w in weights]
    q = [int(x) for x in raw]
    order = sorted(range(len(raw)), key=lambda i: (-(raw[i] - q[i]), i))
    for i in order[: 255 - sum(q)]:
        q[i] += 1
    return q


def _cells_from(pairs) -> list[tuple[int, float]]:
    acc: dict[int, float] = {}
    for m, w in pairs:
        if m:
            acc[int(m)] = acc.get(int(m), 0.0) + float(w)
    return sorted(acc.items(), key=lambda kv: (-kv[1], kv[0]))


def _role_from_cells(cells, protected_mask: int = 0) -> dict:
    step_prob = [sum(w for m, w in cells if m >> s & 1) for s in range(STEPS)]
    density = sum(w * bin(m).count("1") for m, w in cells)
    total = sum(w for _, w in cells) or 1.0
    var = sum(w * (bin(m).count("1") - density / total) ** 2 for m, w in cells) / total
    return {"step_prob": step_prob, "density": density, "density_sd": var ** 0.5,
            "protected": protected_mask, "cells": cells, "q_dist": True}


def load_priors(path, variant_names) -> tuple[dict, str]:
    """Read and check a priors YAML. Returns (priors, sha256 of the file bytes)."""
    raw = Path(path).read_bytes()
    pr = yaml.safe_load(raw.decode("utf-8")) or {}
    v = pr.get("variant")
    if v not in variant_names:
        raise PriorsError(f"priors are for {v!r}, not among variants {sorted(variant_names)}")
    if "swing" in pr or "swing" in (pr.get("roles") or {}):
        raise PriorsError("swing is measured; priors may not set it")
    measured = set(MEASURED_ROLES) | set(pr.get("measured_roles") or [])
    unreliable = set(pr.get("unreliable_roles") or [])
    roles = pr.get("roles") or {}
    for r in unreliable:
        if r not in ROLES:
            raise PriorsError(f"unknown role {r!r}")
        if r in roles:
            raise PriorsError(f"role {r!r} cannot be both prior and unreliable")
    for r, spec in roles.items():
        if r not in ROLES:
            raise PriorsError(f"unknown role {r!r}")
        if r in measured:
            raise PriorsError(f"role {r!r} is measured; priors may not override it")
        if (spec or {}).get("source") != "prior":
            raise PriorsError(f"role {r!r}: source must be 'prior'")
        if not (spec or {}).get("rationale"):
            raise PriorsError(f"role {r!r}: rationale is required")
    if measured & unreliable:
        raise PriorsError("a role cannot be both measured and unreliable")
    kits = pr.get("hat_kits") or []
    if ({"hat", "ohat"} & set(roles)) and not kits:
        raise PriorsError("hat/ohat priors need hat_kits")
    if len(kits) > MAX_HAT_KITS:
        raise PriorsError(f"at most {MAX_HAT_KITS} hat kits")
    for k in kits:
        ch, oh = int(k["ch"]), int(k["oh"])
        if not (0 <= ch < 1 << STEPS and 0 <= oh < 1 << STEPS):
            raise PriorsError(f"kit {k.get('name')}: mask out of range")
        if ch & oh:
            raise PriorsError(f"kit {k.get('name')}: closed and open hat share a step")
    weights = ([float(k["weight"]) for k in kits]
               + [float(w) for _, w in ((roles.get("snare") or {}).get("cells") or [])]
               + [float(w) for w in (pr.get("snare_voices") or {}).values()])
    if any(not 0.0 <= w <= 1.0 for w in weights):
        raise PriorsError("weights must be within 0..1")
    if kits and abs(sum(float(k["weight"]) for k in kits) - 1.0) > 1e-6:
        raise PriorsError("hat kit weights must sum to 1")
    sn = roles.get("snare")
    if sn:
        pmask = _mask(sn.get("protected") or [])
        cells = sn.get("cells") or []
        if len(cells) > MAX_CELLS:
            raise PriorsError(f"at most {MAX_CELLS} snare cells")
        if abs(sum(float(w) for _, w in cells) - 1.0) > 1e-6:
            raise PriorsError("snare cell weights must sum to 1")
        for m, _ in cells:
            if int(m) & pmask != pmask:
                raise PriorsError(f"snare cell 0x{int(m):04X} drops a protected step")
    voices = pr.get("snare_voices") or {}
    if set(voices) != set(VOICE_KEYS):
        raise PriorsError(f"snare_voices needs exactly {list(VOICE_KEYS)}")
    if abs(sum(float(voices[k]) for k in VOICE_KEYS) - 1.0) > 1e-6:
        raise PriorsError("snare voice weights must sum to 1")
    vel = pr.get("velocities") or {}
    if set(vel) != set(VELOCITY_KEYS):
        raise PriorsError(f"velocities needs exactly {list(VELOCITY_KEYS)} (0 would be note-off)")
    for k, x in vel.items():
        if not 1 <= int(x) <= 127:
            raise PriorsError(f"velocity {k}={x} invalid")
    fill = pr.get("snare_fill") or {}
    if fill:
        if not all(0 <= int(st) < STEPS for st in fill.get("steps") or []):
            raise PriorsError("snare_fill steps must be 0..15")
        if not 1 <= int(fill.get("phrase_bar") or 0) <= 16:
            raise PriorsError("snare_fill phrase_bar must be 1..16 (1-based)")
    return pr, hashlib.sha256(raw).hexdigest()


def _role_data(p: VariantProfile, pr: dict | None) -> dict[str, dict]:
    """Per-role header data: measured from the profile, replaced by priors where declared."""
    out = {}
    for r in ROLES:
        out[r] = {"step_prob": list(p.step_prob[r]), "density": p.density[r][0],
                  "density_sd": p.density[r][1] or 0.0,
                  "protected": _mask(p.protected.get(r, [])),
                  "cells": [(int(m), float(fq)) for m, fq in p.cells.get(r, [])],
                  "source": "Measured"}
    if not pr:
        return out
    for r in pr.get("unreliable_roles") or []:
        out[r]["source"] = "Unreliable"
    roles = pr.get("roles") or {}
    kits = pr.get("hat_kits") or []
    for r in roles:
        if r == "snare":
            sn = roles[r]
            d = _role_from_cells(_cells_from(sn["cells"]), _mask(sn.get("protected") or []))
        elif r in ("hat", "ohat"):
            key = "ch" if r == "hat" else "oh"
            pairs = [(int(k[key]), float(k["weight"])) for k in kits]
            d = _role_from_cells(_cells_from(pairs))
            # sd over ALL kits (a kit without this hat plays 0 hits), like the density
            mean = sum(w * bin(m).count("1") for m, w in pairs)
            d["density_sd"] = sum(w * (bin(m).count("1") - mean) ** 2 for m, w in pairs) ** 0.5
        else:
            raise PriorsError(f"no prior builder for role {r!r}")
        out[r] = {**d, "source": "Prior"}
    return out


def _ident(v: str) -> str:
    return "k" + "".join(p.capitalize() for p in re.split(r"[^A-Za-z0-9]+", v) if p)


def _q8(x: float | None, scale: float = 255.0) -> int:
    if x is None:
        return 0
    return max(0, min(255, int(round(x * scale))))


def generate_header(profiles: dict[str, VariantProfile], meta: dict,
                    namespace: str = "gp::genre_lab", priors: dict | None = None,
                    priors_sha: str | None = None) -> str:
    """priors: {variant: checked priors dict} (see load_priors). Deterministic: the date comes
    from meta['built'] (falls back to today only when the profile has none)."""
    priors = priors or {}
    src_hash = hashlib.sha256(json.dumps({k: p.to_json() for k, p in profiles.items()},
                                         sort_keys=True).encode()).hexdigest()[:12]
    built = meta.get("built") or date.today().isoformat()
    roles_enum = ", ".join(r.capitalize() for r in ROLES)
    out = [
        "// AUTO-GENERATED by gplab codegen. Do not edit by hand.",
        f"// tool {__version__}, profile built {built}, profiles sha256:{src_hash}",
        f"// corpus: {meta.get('corpus', 'unknown')}",
    ]
    if priors_sha:
        out.append(f"// priors sha256:{priors_sha[:12]} (genre knowledge, NOT measured)")
    out += [
        "// Quantization: probabilities and frequencies are uint8 (value/255).",
        "#pragma once",
        "#include <cstdint>",
        "",
        f"namespace {namespace} {{",
        "",
        f"enum class Role : uint8_t {{ {roles_enum}, Count }};",
        "// Measured: from the audio corpus. Prior: genre knowledge, not measured.",
        "// Unreliable: measured but not trustworthy; kept for review, do not read in firmware.",
        "enum class RoleSource : uint8_t { Measured, Prior, Unreliable };",
        f"inline constexpr uint8_t kRoleCount = {len(ROLES)};",
        f"inline constexpr uint8_t kSteps = {STEPS};",
        f"inline constexpr uint8_t kMaxCells = {MAX_CELLS};",
        f"inline constexpr uint8_t kMaxHatKits = {MAX_HAT_KITS};",
        f"inline constexpr uint8_t kIntervalBuckets = {len(INTERVAL_BUCKETS)};  // "
        + ", ".join(INTERVAL_BUCKETS),
        "",
        "struct RhythmCell { uint16_t mask; uint8_t weight; };  // bit s = onset at step s",
        "",
        "struct RoleProfile {",
        "  uint8_t stepProb[kSteps];      // P(onset) per step",
        "  uint8_t densityX16;            // mean hits per bar * 16",
        "  uint8_t densitySdX16;          // standard deviation of hits per bar * 16",
        "  uint16_t protectedMask;        // steps the variant (almost) always plays",
        "  RhythmCell cells[kMaxCells];   // frequent whole-bar patterns (Prior: weights sum to 255)",
        "  uint8_t cellCount;",
        "  RoleSource source;",
        "};",
        "",
        "struct BassProfile {",
        "  uint8_t restQ;                 // share of silent steps",
        "  uint8_t durX16;                // mean note length in steps * 16",
        "  uint8_t kickOverlapQ;          // share of bass onsets on kick steps",
        "  uint8_t medianPitch;           // MIDI note, 0 = unknown",
        "  uint8_t intervals[kIntervalBuckets];",
        "};",
        "",
        "// One hat kit per take; closed and open masks never share a step. Kit weights sum to 255.",
        "// The hat/ohat RoleProfile of a Prior variant is a weighted summary of these kits for",
        "// review; choose kits from DrumPriors::hatKits, never from the hat/ohat cells.",
        "struct HatKit { uint16_t closedMask; uint16_t openMask; uint8_t weight; };",
        "",
        "struct DrumPriors {               // genre knowledge, NOT measured",
        "  HatKit hatKits[kMaxHatKits];",
        "  uint8_t hatKitCount;",
        "  uint16_t snareFillMask;        // fill steps, only on bar snareFillPhraseBar of a phrase",
        "  uint8_t snareFillPhraseBar;    // 1-based (4 = 0-based bar 3); shorter phrases: no fill",
        "  uint8_t voiceClapQ, voiceClapSnareQ, voiceSnareQ;  // snare-role voice weights, sum 255",
        "  uint8_t velKickProtected, velKickOther, velClap, velChOffbeat, velChOther, velOh;",
        "};",
        "",
        "struct VariantProfile {",
        "  const char* id;",
        "  uint8_t swingPctX2;            // swing % * 2 (100 = straight 50%)",
        "  RoleSource swingSource;        // always Measured: priors may not set swing",
        "  uint16_t sources;              // tracks the profile was measured on",
        "  RoleProfile roles[kRoleCount];",
        "  BassProfile bass;",
        "  const DrumPriors* priors;      // nullptr when the variant has no priors",
        "};",
        "",
    ]
    names, asserts = [], []
    for v, p in sorted(profiles.items()):
        name = _ident(v)
        names.append(name)
        pr = priors.get(v)
        rd = _role_data(p, pr)
        pname = "nullptr"
        if pr:
            pname = "&" + name + "Priors"
            kits = pr.get("hat_kits") or []
            kq = _q8_dist([k["weight"] for k in kits]) if kits else []
            ks = ", ".join(f"{{0x{int(k['ch']):04X}, 0x{int(k['oh']):04X}, {w}}}"
                           for k, w in zip(kits, kq)) or "{0, 0, 0}"
            fill = pr.get("snare_fill") or {}
            vo = pr.get("snare_voices") or {}
            ve = pr.get("velocities") or {}
            out.append(f"// PRIOR (genre knowledge, not measured) for {v}")
            out.append(f"inline constexpr DrumPriors {name}Priors = {{")
            out.append(f"  {{{ks}}}, {len(kits)},")
            out.append(f"  0x{_mask(fill.get('steps') or []):04X}, {int(fill.get('phrase_bar') or 0)},")
            out.append("  " + ", ".join(str(w) for w in _q8_dist([vo[k] for k in VOICE_KEYS])) + ",")
            out.append("  " + ", ".join(str(int(ve[k])) for k in VELOCITY_KEYS))
            out.append("};")
            out.append("")
        out.append(f"inline constexpr VariantProfile {name} = {{")
        out.append(f'  "{v}", {int(round((p.swing[0] or 50.0) * 2))}, RoleSource::Measured, {p.n_sources},')
        out.append("  {")
        for i, r in enumerate(ROLES):
            d = rd[r]
            probs = ", ".join(str(_q8(x)) for x in d["step_prob"])
            dens = max(0, min(255, int(round(d["density"] * 16))))
            sd = max(0, min(255, int(round(d["density_sd"] * 16))))
            cells = d["cells"][:MAX_CELLS]
            # A prior distribution summing to 1 is quantized to exactly 255; a partial one
            # (hat cells: kits without closed hat are not a cell) stays per-cell, sum < 255.
            full = d.get("q_dist") and abs(sum(fq for _, fq in cells) - 1.0) < 1e-9
            cq = _q8_dist([fq for _, fq in cells]) if full else [_q8(fq) for _, fq in cells]
            cell_s = ", ".join(f"{{0x{int(m):04X}, {w}}}" for (m, _), w in zip(cells, cq)) or "{0, 0}"
            tag = "  // PRIOR, not measured" if d["source"] == "Prior" else (
                "  // UNRELIABLE, do not read" if d["source"] == "Unreliable" else "")
            out.append(f"    /* {r:5s} */ {{ {{{probs}}}, {dens}, {sd}, 0x{d['protected']:04X}, "
                       f"{{{cell_s}}}, {len(cells)}, RoleSource::{d['source']} }},{tag}")
            asserts.append(f"static_assert({name}.roles[{i}].source == RoleSource::{d['source']}, "
                           f"\"{v}: {r} must be {d['source']}\");")
        out.append("  },")
        b = p.bass or {}
        iv = ", ".join(str(_q8(x)) for x in (b.get("intervals") or [0.0] * len(INTERVAL_BUCKETS)))
        out.append(f"  {{ {_q8(b.get('rest'))}, {max(0, min(255, int(round((b.get('dur') or 0) * 16))))}, "
                   f"{_q8(b.get('kick_overlap'))}, {int(round(b.get('median_pitch') or 0))}, {{{iv}}} }},")
        out.append(f"  {pname}")
        out.append("};")
        out.append("")
        asserts.append(f"static_assert({name}.swingSource == RoleSource::Measured, \"swing is measured\");")
    out.append(f"inline constexpr const VariantProfile* kVariants[] = {{ {', '.join('&' + n for n in names)} }};")
    out.append(f"inline constexpr uint8_t kVariantCount = {len(names)};")
    out.append(f"static_assert(sizeof(VariantProfile) <= 512, \"profile must stay compact\");")
    out += asserts
    out.append("")
    out.append(f"}}  // namespace {namespace}")
    return "\n".join(out) + "\n"


def select_variants(profiles: dict, variants) -> dict:
    if not variants:
        return profiles
    missing = [v for v in variants if v not in profiles]
    if missing:
        raise ValueError(f"variants not in profiles: {missing}")
    return {v: profiles[v] for v in variants}


def write_header(profiles, meta, path, priors=None, priors_sha=None) -> int:
    text = generate_header(profiles, meta, priors=priors, priors_sha=priors_sha)
    Path(path).parent.mkdir(parents=True, exist_ok=True)
    Path(path).write_text(text, encoding="utf-8")
    return len(text)
