#!/usr/bin/env python3

# SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
# SPDX-License-Identifier: BSD-3-Clause-Open-MPI

"""
Check that the include directives respect the architecture rules.
"""

import sys
import re
from pathlib import Path

# Third-party folders always allowed regardless of source module.
EXTERNAL_ALLOWED = {
    'Backward', 'cameron314', 'CLI', 'cmake-sbom', 'fmt',
    'nlohmann', 'rigtorp', 'TartanLlama', 'uWebSockets',
}

# Allowed modules per source module.
ALLOWED_INCLUDES = {
    'adt': {'adt', 'ocudulog', 'support'},
    'asn1': {'adt', 'asn1', 'ocudulog', 'support'},
    'cu_cp': {'adt', 'asn1', 'cu_cp', 'e1ap/common', 'e1ap/cu_cp', 'f1ap/cu_cp', 'gateways', 'ngap', 'nrppa',
              'ocudulog', 'pdcp', 'ran', 'rrc', 'sdap', 'security', 'support', 'xnap'},
    'cu_up': {'adt', 'cu_up', 'e1ap', 'e2', 'f1u', 'gtpu', 'nru', 'ocudulog', 'pcap', 'pdcp', 'ran', 'rohc',
              'sdap', 'support'},
    'du': {'adt', 'asn1/f1ap', 'du', 'f1ap/du', 'f1u', 'mac', 'ntn', 'ocudulog', 'pcap', 'phy', 'ran', 'rlc',
           'scheduler', 'support'},
    'du/du_high': {'adt', 'asn1', 'du', 'du/du_high', 'f1ap', 'f1u', 'gtpu', 'mac', 'ntn', 'ocudulog', 'pcap', 'ran',
                   'rlc', 'scheduler', 'support'},
    'du/du_low': {'adt', 'du', 'du/du_low', 'ocudulog', 'pcap', 'phy', 'ran', 'support'},
    'e1ap': {'adt', 'asn1/e1ap', 'e1ap', 'gateways', 'ocudulog', 'pcap', 'ran', 'security', 'support'},
    'e2': {'adt', 'asn1/e2', 'asn1/e2ap', 'asn1/e2sm', 'cu_cp', 'du/du_high', 'e2', 'f1ap', 'f1u', 'gateways',
           'ocudulog', 'pcap', 'pdcp', 'ran', 'rlc', 'scheduler', 'security', 'support'},
    'f1ap': {'adt', 'asn1/f1ap', 'f1ap', 'gateways', 'pcap', 'ocudulog', 'ran', 'support'},
    'fapi': {'adt', 'fapi', 'ocudulog', 'ocuduvec', 'ran', 'support'},
    'fapi_adaptor': {'adt', 'fapi', 'fapi_adaptor', 'ocudulog', 'ocuduvec', 'ran', 'support'},
    'fapi_adaptor/mac': {'adt', 'fapi', 'fapi_adaptor', 'fapi_adaptor/mac', 'mac', 'ocudulog', 'ocuduvec', 'ran',
                         'scheduler', 'support'},
    'fapi_adaptor/phy': {'adt', 'fapi', 'fapi_adaptor', 'fapi_adaptor/phy', 'ocudulog', 'ocuduvec', 'phy', 'ran',
                         'support'},
    'gateways': {'adt', 'gateways', 'ocudulog', 'support'},
    'gtpu': {'adt', 'gateways', 'gtpu', 'nru', 'ocudulog', 'pcap', 'psup', 'ran', 'support'},
    'hal': {'adt', 'hal', 'ocudulog', 'ocuduvec', 'ran', 'support'},
    'instrumentation': {'adt', 'instrumentation', 'ocudulog', 'ran', 'support', 'tracy'},
    'mac': {'adt', 'mac', 'ocudulog', 'pcap', 'ran', 'scheduler', 'support'},
    'ngap': {'adt', 'asn1/ngap', 'gateways', 'pcap', 'ngap', 'ocudulog', 'ran', 'security', 'support'},
    'nrppa': {'adt', 'asn1/nrppa', 'nrppa', 'ocudulog', 'ran', 'support'},
    'nru': {'adt', 'nru', 'ocudulog', 'ran', 'support'},
    'ntn': {'adt', 'ntn', 'ocudulog', 'ran', 'support'},
    'ocudulog': {'ocudulog'},
    'ocuduvec': {'adt', 'ocudulog', 'ocuduvec', 'support'},
    'ofh': {'adt', 'ocudulog', 'ocuduvec', 'ofh', 'phy', 'ran', 'support'},
    'pcap': {'adt', 'ocudulog', 'ocuduvec', 'pcap', 'ran', 'rlc', 'support'},
    'pdcp': {'adt', 'ocudulog', 'pdcp', 'ran', 'rohc', 'security', 'support'},
    'phy': {'adt', 'gateways/baseband', 'ocudulog', 'ocuduvec', 'phy', 'ran', 'support'},
    'phy/lower': {'adt', 'gateways/baseband', 'hal', 'ocudulog', 'ocuduvec', 'phy', 'phy/lower', 'ran', 'support'},
    'phy/upper': {'adt', 'hal', 'ocudulog', 'ocuduvec', 'phy', 'phy/upper', 'ran', 'support'},
    'psup': {'adt', 'ocudulog', 'psup', 'ran', 'support'},
    'radio': {'adt', 'gateways', 'ocudulog', 'ocuduvec', 'radio', 'ran', 'support'},
    'ran': {'adt', 'ocudulog', 'ocuduvec', 'ran', 'support'},
    'rlc': {'adt', 'ocudulog', 'pcap', 'ran', 'rlc', 'support'},
    'rohc': {'adt', 'ocudulog', 'ran', 'rohc', 'support'},
    'rrc': {'adt', 'asn1/rrc', 'asn1/rrc_nr', 'ocudulog', 'ran', 'rrc', 'security', 'support'},
    'ru': {'adt', 'instrumentation', 'ntn', 'ocudulog', 'ocuduvec', 'ofh', 'phy/support', 'phy/upper', 'radio', 'ran',
           'ru', 'support'},
    'ru/dummy': {'adt', 'instrumentation', 'ntn', 'ocudulog', 'ocuduvec', 'phy/support', 'radio', 'ran', 'ru',
                 'support'},
    'ru/ofh': {'adt', 'gateways/baseband', 'instrumentation', 'ntn', 'ocudulog', 'ocuduvec', 'ofh', 'phy', 'radio',
               'ran', 'ru', 'support'},
    'ru/sdr': {'adt', 'gateways/baseband', 'instrumentation', 'ntn', 'ocudulog', 'ocuduvec', 'phy', 'radio', 'ran',
               'ru', 'sdr', 'support'},
    'scheduler': {'adt', 'ntn', 'ocudulog', 'ran', 'scheduler', 'support'},
    'sdap': {'adt', 'ocudulog', 'ran', 'sdap', 'support'},
    'security': {'adt', 'asn1', 'ocudulog', 'ocuduvec', 'ran', 'security', 'support'},
    'support': {'adt', 'ocudulog', 'ocuduvec', 'support'},
    'xnap': {'adt', 'asn1/xnap', 'gateways', 'ocudulog', 'pcap', 'ran', 'security', 'support', 'xnap'},
}

_INCLUDE_RE = re.compile(r'^\s*#\s*include\s+"([^"]+)"')

# Folders within a module that are treated as distinct sub-modules.
# Maps module -> {subfolder_name -> ALLOWED_INCLUDES key}.
_SUB_MODULES: dict[str, dict[str, str]] = {
    'du': {'du_high': 'du/du_high', 'du_low': 'du/du_low'},
    'fapi_adaptor': {'mac': 'fapi_adaptor/mac', 'phy': 'fapi_adaptor/phy'},
    'phy': {'lower': 'phy/lower', 'upper': 'phy/upper'},
    'ru': {'dummy': 'ru/dummy', 'ofh': 'ru/ofh', 'sdr': 'ru/sdr'},
}

# Extra allowed modules for files whose name starts with a given prefix.
# Maps module -> [(filename_prefix, {extra_allowed_modules})].
_FILENAME_PREFIX_EXTRAS: dict[str, list[tuple[str, set[str]]]] = {
    'du': [('o_du', {'fapi', 'fapi_adaptor', 'hal'})],
    'du/du_high': [('o_du_high', {'e2', 'fapi', 'fapi_adaptor', 'hal'})],
    'du/du_low': [('o_du_low', {'fapi', 'fapi_adaptor', 'hal'})],
    'cu_cp': [('o_cu_cp', {'e2'})],
}

# Extra allowed especific files for a given module.
_SPECIFIC_ALLOWED_FILES: dict[str, list[str]] = {
    'cu_cp': ['ocudu/f1ap/f1ap_ue_id_types.h', 'ocudu/f1ap/f1ap_message.h'],
    'e2': ['ocudu/asn1/asn1_utils.h', 'ocudu/asn1/asn1_ap_utils.h'],
    'e1ap': ['ocudu/asn1/asn1_utils.h'],
    'f1ap': ['ocudu/asn1/asn1_utils.h'],
    'fapi_adaptor/phy': ['ocudu/instrumentation/traces/critical_traces.h', 'ocudu/instrumentation/traces/du_traces.h'],
    'ngap': ['ocudu/asn1/asn1_utils.h'],
    'nrppa': ['ocudu/asn1/asn1_utils.h'],
    'mac': ['ocudu/instrumentation/traces/du_traces.h', 'ocudu/instrumentation/traces/up_traces.h'],
    'ofh': ['ocudu/instrumentation/traces/ofh_traces.h'],
    'pdcp': ['ocudu/instrumentation/traces/up_traces.h', 'ocudu/instrumentation/traces/tracy_profiler.h'],
    'phy': ['ocudu/instrumentation/traces/du_traces.h'],
    'phy/lower': ['ocudu/instrumentation/traces/ru_traces.h', 'ocudu/instrumentation/traces/critical_traces.h'],
    'phy/upper': ['ocudu/instrumentation/traces/du_traces.h'],
    'rlc': ['ocudu/asn1/asn1_utils.h', 'ocudu/instrumentation/traces/du_traces.h',
            'ocudu/instrumentation/traces/up_traces.h'],
    'rrc': ['ocudu/asn1/asn1_utils.h'],
    'xnap': ['ocudu/asn1/asn1_utils.h']
}


def is_in_include_tree(file_path: Path, root: Path) -> bool:
    """Return True if file_path lives under an include/ directory within root."""
    try:
        parts = file_path.relative_to(root).parts
    except ValueError:
        return False
    return 'include' in parts


def get_module(file_path: Path, root: Path) -> str | None:
    """Return the module name for a file based on its position under include/ or lib/."""
    try:
        parts = file_path.relative_to(root).parts
    except ValueError:
        return None

    for i, part in enumerate(parts):
        if part in ('include', 'lib'):
            if i + 1 >= len(parts):
                return None
            # In order to get the module index we need to see if ocudu is part of the parts (include/ocudu/<module>/...)
            # or it is not (lib/<module>/...)
            next_part = parts[i + 1]
            if next_part == 'ocudu':
                module_idx = i + 2
            else:
                module_idx = i + 1

            if module_idx >= len(parts):
                return None

            module = parts[module_idx]

            # Check if it is a submodule (for example fapi_adaptor/phy)
            sub_modules = _SUB_MODULES.get(module, {})
            if sub_modules and module_idx + 1 < len(parts):
                candidate = parts[module_idx + 1]
                if candidate in sub_modules:
                    return sub_modules[candidate]

            return module

    return None


def included_module(include_path: str) -> str | None:
    """Extract the module identifier from an include path.

    Returns 'module/subfolder' when a subfolder is present (e.g. 'f1ap/cu_cp',
    'ran/bwp'), or just 'module' for direct files (e.g. 'adt', 'ran').
    Handles both 'adt/foo.h' and 'ocudu/adt/foo.h' forms.
    """
    parts = Path(include_path).parts
    if parts[0] == 'ocudu':
        if len(parts) >= 4:
            return f'{parts[1]}/{parts[2]}'
        if len(parts) >= 3:
            return parts[1]
        return None
    if len(parts) >= 3:
        return f'{parts[0]}/{parts[1]}'
    if len(parts) >= 2:
        return parts[0]
    return None


def check_file(file_path: Path, root: Path) -> list[str]:
    """Return a list of violation strings for a single file."""
    module = get_module(file_path, root)
    if module is None:
        return []

    allowed = ALLOWED_INCLUDES.get(module)
    if allowed is None:
        return []

    extras_list = _FILENAME_PREFIX_EXTRAS.get(module, [])
    if extras_list:
        filename = file_path.name
        for prefix, extras in extras_list:
            if filename.startswith(prefix):
                allowed = allowed | extras
                break

    in_include = is_in_include_tree(file_path, root)
    rel = file_path.relative_to(root)
    violations = []
    try:
        with open(file_path, encoding='utf-8', errors='replace') as f:
            for lineno, line in enumerate(f, 1):
                m = _INCLUDE_RE.match(line)
                if not m:
                    continue
                inc = m.group(1)
                if not in_include and not inc.startswith('ocudu/'):
                    continue
                if in_include and '..' in Path(inc).parts:
                    violations.append(
                        f"{rel}:{lineno}: [{module}] forbidden relative include "
                        f"in include/ tree -> #include \"{inc}\""
                    )
                    continue
                inc_module = included_module(inc)
                if inc_module is not None and inc_module.split('/')[0] == '..':
                    continue
                if inc_module is not None and inc_module not in allowed and inc_module not in EXTERNAL_ALLOWED:
                    top_module = inc_module.split('/')[0]
                    if top_module in allowed or top_module in EXTERNAL_ALLOWED:
                        continue
                    if inc in _SPECIFIC_ALLOWED_FILES.get(module, []):
                        continue
                    violations.append(
                        f"{rel}:{lineno}: [{module}] forbidden include of "
                        f"'{inc_module}' -> #include \"{inc}\""
                    )
    except OSError as e:
        print(f"warning: cannot read {file_path}: {e}", file=sys.stderr)

    return violations


def main() -> int:
    if len(sys.argv) != 2:
        print(f"usage: {sys.argv[0]} <project_root>", file=sys.stderr)
        return 2

    root = Path(sys.argv[1]).resolve()
    if not root.is_dir():
        print(f"error: '{root}' is not a directory", file=sys.stderr)
        return 2

    violations: list[str] = []
    for file_path in sorted(root.rglob('*')):
        if file_path.suffix not in ('.h', '.cpp'):
            continue
        parts = file_path.relative_to(root).parts
        if not (parts[0] in ('include', 'lib') or
                (len(parts) > 1 and parts[1] in ('include', 'lib'))):
            continue
        violations.extend(check_file(file_path, root))

    for v in violations:
        print(v)

    print(f"{len(violations)} include directive violation(s) found.")
    return 1 if violations else 0


if __name__ == '__main__':
    sys.exit(main())
