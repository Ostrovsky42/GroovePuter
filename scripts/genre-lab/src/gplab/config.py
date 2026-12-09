from __future__ import annotations

from pathlib import Path

import yaml

REQUIRED = ("family", "variants")


def load_config(path) -> dict:
    cfg = yaml.safe_load(Path(path).read_text(encoding="utf-8"))
    for k in REQUIRED:
        if k not in cfg:
            raise ValueError(f"{path}: missing '{k}'")
    # A cross-family control config (stage 6.1 positive/negative control) compares variants of
    # different families on purpose; it is only valid for holdout/validate, never for corpus/codegen.
    cross = cfg.get("cross_family_control", False)
    for v in cfg["variants"]:
        if not cross and not v.startswith(cfg["family"] + "."):
            raise ValueError(f"variant '{v}' must start with '{cfg['family']}.'")
    return cfg
