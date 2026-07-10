#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
# SPDX-License-Identifier: BSD-3-Clause-Open-MPI

"""Validate configs/qos.yml against the authoritative DU QoS helper.

This is the WP7/T4 regression guard from 5QI_Improvement_Specifications.md. It asserts:
  * configs/qos.yml is valid YAML;
  * every entry under `qos:` has a `five_qi` key and all values are unique;
  * the set of 5QIs in qos.yml equals the set defined in the DU helper
    (include/ocudu/du/du_high/du_qos_config_helpers.h).

Exit code 0 on success, 1 on any mismatch (so it can gate a CI pipeline).
"""

import argparse
import re
import sys
from pathlib import Path

try:
    import yaml
except ImportError:
    sys.stderr.write("error: PyYAML is required (pip install pyyaml)\n")
    sys.exit(2)

# Repository root, relative to this script (scripts/check_qos_config.py).
REPO_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_QOS_YML = REPO_ROOT / "configs" / "qos.yml"
DEFAULT_DU_HELPER = REPO_ROOT / "include" / "ocudu" / "du" / "du_high" / "du_qos_config_helpers.h"

# Matches `qos_list[uint_to_five_qi(<N>)]` assignments in the DU helper.
DU_FIVE_QI_RE = re.compile(r"qos_list\[uint_to_five_qi\((\d+)\)\]")


def yaml_five_qis(qos_yml_path):
    """Return the list of five_qi values from qos.yml (may contain duplicates)."""
    with open(qos_yml_path, "r", encoding="utf-8") as handle:
        doc = yaml.safe_load(handle)

    if not isinstance(doc, dict) or "qos" not in doc or not isinstance(doc["qos"], list):
        raise ValueError("qos.yml must contain a top-level 'qos' list")

    five_qis = []
    for index, entry in enumerate(doc["qos"]):
        if not isinstance(entry, dict) or "five_qi" not in entry:
            raise ValueError(f"qos.yml entry #{index} is missing a 'five_qi' key")
        five_qis.append(int(entry["five_qi"]))
    return five_qis


def du_helper_five_qis(du_helper_path):
    """Return the set of 5QIs defined in the DU QoS helper header."""
    text = Path(du_helper_path).read_text(encoding="utf-8")
    return {int(m) for m in DU_FIVE_QI_RE.findall(text)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qos-yml", type=Path, default=DEFAULT_QOS_YML)
    parser.add_argument("--du-helper", type=Path, default=DEFAULT_DU_HELPER)
    args = parser.parse_args()

    errors = []

    try:
        yaml_list = yaml_five_qis(args.qos_yml)
    except (yaml.YAMLError, ValueError, OSError) as exc:
        sys.stderr.write(f"error: failed to parse {args.qos_yml}: {exc}\n")
        return 1

    # Uniqueness check.
    seen = set()
    duplicates = sorted({fq for fq in yaml_list if fq in seen or seen.add(fq)})
    if duplicates:
        errors.append(f"duplicate five_qi entries in {args.qos_yml.name}: {duplicates}")

    yaml_set = set(yaml_list)

    try:
        du_set = du_helper_five_qis(args.du_helper)
    except OSError as exc:
        sys.stderr.write(f"error: failed to read {args.du_helper}: {exc}\n")
        return 1

    missing_from_yaml = sorted(du_set - yaml_set)
    if missing_from_yaml:
        errors.append(f"5QIs in DU helper but missing from qos.yml: {missing_from_yaml}")

    missing_from_du = sorted(yaml_set - du_set)
    if missing_from_du:
        errors.append(f"5QIs in qos.yml but missing from DU helper: {missing_from_du}")

    if errors:
        sys.stderr.write("QoS config validation FAILED:\n")
        for error in errors:
            sys.stderr.write(f"  - {error}\n")
        return 1

    print(f"QoS config validation OK: {len(yaml_set)} 5QIs consistent across qos.yml and the DU helper.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
