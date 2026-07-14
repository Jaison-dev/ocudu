// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#include "ocudu/ran/precoding/precoding_codebook_helpers.h"
#include "ocudu/adt/to_array.h"
#include "ocudu/support/math/math_utils.h"

using namespace ocudu;

/// Contains the parameters describing the antenna single-panel configurations according to TS38.214 Table 5.2.2.2.1-2.
static constexpr auto single_panel_antenna_configurations = to_array<pmi_codebook_single_panel_info>({
    {2, 1, 4, 1},  // Row 0
    {2, 2, 4, 4},  // Row 1
    {4, 1, 4, 1},  // Row 2
    {3, 2, 4, 4},  // Row 3
    {6, 1, 4, 1},  // Row 4
    {4, 2, 4, 4},  // Row 5
    {8, 1, 4, 1},  // Row 6
    {4, 3, 4, 4},  // Row 7
    {6, 2, 4, 4},  // Row 8
    {12, 1, 4, 1}, // Row 9
    {4, 4, 4, 4},  // Row 10
    {8, 2, 4, 4},  // Row 11
    {16, 1, 4, 1}, // Row 12
});

const pmi_codebook_single_panel_info& ocudu::get_single_panel_info(pmi_codebook_single_panel_config n1_n2)
{
  ocudu_assert(n1_n2 <= pmi_codebook_single_panel_config::sixteen_one, "Row index exceeds the table size.");
  return single_panel_antenna_configurations[static_cast<unsigned>(n1_n2)];
}

pmi_typeI_single_panel_param_sizes
ocudu::get_pmi_sizes_typeI_single_panel(const pmi_codebook_single_panel_info& panel_info, uint8_t ri)
{
  unsigned nof_csi_rs_antenna_ports = 2 * panel_info.n1 * panel_info.n2;
  unsigned N1                       = panel_info.n1;
  unsigned N2                       = panel_info.n2;
  unsigned O1                       = panel_info.o1;
  unsigned O2                       = panel_info.o2;

  if ((ri == 1) && (nof_csi_rs_antenna_ports > 2)) {
    return {log2_ceil(N1 * O1), log2_ceil(N2 * O2), 0, 2};
  }

  if ((ri == 2) && (nof_csi_rs_antenna_ports == 4) && (N2 == 1)) {
    return {log2_ceil(N1 * O1), log2_ceil(N2 * O2), 1, 1};
  }

  if ((ri == 2) && (nof_csi_rs_antenna_ports > 4)) {
    return {log2_ceil(N1 * O1), log2_ceil(N2 * O2), 2, 1};
  }

  if (((ri == 3) || (ri == 4)) && (nof_csi_rs_antenna_ports == 4)) {
    return {log2_ceil(N1 * O1), log2_ceil(N2 * O2), 0, 1};
  }

  if (((ri == 3) || (ri == 4)) && (nof_csi_rs_antenna_ports == 8)) {
    return {log2_ceil(N1 * O1), log2_ceil(N2 * O2), 2, 1};
  }

  if ((ri == 5) || (ri == 6)) {
    return {log2_ceil(N1 * O1), log2_ceil(N2 * O2), 0, 1};
  }

  if (((ri == 7) || (ri == 8)) && ((panel_info.n1 == 4) && (panel_info.n2 == 1))) {
    return {log2_ceil((N1 * O1) / 2), log2_ceil(N2 * O2), 0, 1};
  }

  if (((ri == 7) || (ri == 8)) && ((panel_info.n1 == 2) && (panel_info.n2 == 2))) {
    return {log2_ceil(N1 * O1), log2_ceil(N2 * O2), 0, 1};
  }

  report_error("Unhandled case with ri={} nof_csi_rs_antenna_ports={} N2={}.", ri, nof_csi_rs_antenna_ports, N2);
}

pmi_typeI_single_panel_param_ranges
ocudu::get_pmi_ranges_typeI_single_panel(const pmi_codebook_typeI_single_panel& panel, uint8_t ri)
{
  // Currently, only codebook mode 1 is supported.
  ocudu_assert(panel.mode == pmi_codebook_typeI_mode::one, "Only codebook mode 1 is supported.");

  // Extract Type-I Single-Panel antenna panel information.
  const pmi_codebook_single_panel_info& panel_info = get_single_panel_info(panel.n1_n2);

  unsigned N1   = panel_info.n1;
  unsigned N2   = panel_info.n2;
  unsigned N1O1 = N1 * panel_info.o1;
  unsigned N2O2 = N2 * panel_info.o2;

  if (ri == 1) {
    return {N1O1, N2O2, 1, 4};
  }

  if ((ri == 2) && (N1 == 2) && (N2 == 1)) {
    return {N1O1, N2O2, 2, 2};
  }

  if ((ri == 2) && (N1 > 2) && (N2 == 1)) {
    return {N1O1, N2O2, 4, 2};
  }

  if ((ri == 2) && (N1 > 1) && (N2 > 1)) {
    return {N1O1, N2O2, 4, 2};
  }

  if ((ri == 2) && (N1 == N2)) {
    return {N1O1, N2O2, 4, 2};
  }

  if (((ri == 3) || (ri == 4)) && (N1 == 2) && (N2 == 1)) {
    return {N1O1, N2O2, 1, 2};
  }

  if (((ri == 3) || (ri == 4)) && (N1 == 4) && (N2 == 1)) {
    return {N1O1, N2O2, 3, 2};
  }

  if (((ri == 3) || (ri == 4)) && (N1 == 6) && (N2 == 1)) {
    return {N1O1, N2O2, 4, 2};
  }

  if (((ri == 3) || (ri == 4)) && (N1 == 2) && (N2 == 2)) {
    return {N1O1, N2O2, 3, 2};
  }

  if (((ri == 3) || (ri == 4)) && (N1 == 3) && (N2 == 2)) {
    return {N1O1, N2O2, 4, 2};
  }

  if (((ri == 5) || (ri == 6)) && (N2 > 1)) {
    return {N1O1, N2O2, 1, 2};
  }

  if (((ri == 5) || (ri == 6)) && (N1 > 2) && (N2 == 1)) {
    return {N1O1, 1, 1, 2};
  }

  if (((ri == 7) || (ri == 8)) && (N1 == 4) && (N2 == 1)) {
    return {N1O1 / 2, 1, 1, 2};
  }

  if (((ri == 7) || (ri == 8)) && (N1 > 4) && (N2 == 1)) {
    return {N1O1, 1, 1, 2};
  }

  if (((ri == 7) || (ri == 8)) && (N1 == 2) && (N2 == 2)) {
    return {N1O1, N2O2, 1, 2};
  }

  if (((ri == 7) || (ri == 8)) && (N1 > 2) && (N2 == 2)) {
    return {N1O1, N2O2 / 2, 1, 2};
  }

  if (((ri == 7) || (ri == 8)) && (N1 > 2) && (N2 > 2)) {
    return {N1O1, N2O2, 1, 2};
  }

  report_error("Unhandled case with ri={} panel={}.", ri, to_string(panel));
}

std::pair<unsigned, unsigned> ocudu::get_k1_and_k2_2_layers(const pmi_codebook_single_panel_info& panel_info,
                                                            unsigned                              i_1_3)
{
  if (panel_info.n1 > panel_info.n2 && panel_info.n2 > 1) {
    // Case: N1 > N2 > 1.
    if (i_1_3 == 0) {
      return {0, 0};
    } else if (i_1_3 == 1) {
      return {panel_info.o1, 0};
    } else if (i_1_3 == 2) {
      return {0, panel_info.o2};
    } else if (i_1_3 == 3) {
      return {2 * panel_info.o1, 0};
    }
  } else if (panel_info.n1 == panel_info.n2) {
    // Case: N1 = N2.
    if (i_1_3 == 0) {
      return {0, 0};
    } else if (i_1_3 == 1) {
      return {panel_info.o1, 0};
    } else if (i_1_3 == 2) {
      return {0, panel_info.o2};
    } else if (i_1_3 == 3) {
      return {panel_info.o1, panel_info.o2};
    }
  } else if (panel_info.n1 == 2 && panel_info.n2 == 1) {
    // Case: N1 = 2, N2 = 1.
    // Note: The table shows empty cells for i_1_3 = 2 and 3 in this column. This implies i_1_3 is restricted to {0, 1}
    // for this specific configuration.
    if (i_1_3 == 0) {
      return {0, 0};
    } else if (i_1_3 == 1) {
      return {panel_info.o1, 0};
    }
  } else if (panel_info.n1 > 2 && panel_info.n2 == 1) {
    // Case: N1 > 2, N2 = 1.
    if (i_1_3 == 0) {
      return {0, 0};
    } else if (i_1_3 == 1) {
      return {panel_info.o1, 0};
    } else if (i_1_3 == 2) {
      return {2 * panel_info.o1, 0};
    } else if (i_1_3 == 3) {
      return {3 * panel_info.o1, 0};
    }
  }

  return {0, 0};
}

std::pair<unsigned, unsigned> ocudu::get_k1_and_k2_3_4_layers(const pmi_codebook_single_panel_info& panel_info,
                                                              unsigned                              i_1_3)
{
  if (panel_info.n1 == 2 && panel_info.n2 == 1) {
    // Case: N1 = 2, N2 = 1. Note: The table only defines i_1_3 = 0 for this column.
    ocudu_assert(i_1_3 == 0, "For N1 = 2, N2 = 1, the parameter i_1_3 can only be 0.");
    return {panel_info.o1, 0};
  } else if (panel_info.n1 == 4 && panel_info.n2 == 1) {
    // Case: N1 = 4, N2 = 1. The table leaves i_1_3 = 3 empty for this column.
    ocudu_assert(i_1_3 <= 2, "For N1 = 4, N2 = 1, the parameter i_1_3 can only take values {0, 1, 2}.");
    if (i_1_3 == 0) {
      return {panel_info.o1, 0};
    } else if (i_1_3 == 1) {
      return {2 * panel_info.o1, 0};
    } else if (i_1_3 == 2) {
      return {3 * panel_info.o1, 0};
    }
  } else if (panel_info.n1 == 6 && panel_info.n2 == 1) {
    // Case: N1 = 6, N2 = 1.
    if (i_1_3 == 0) {
      return {panel_info.o1, 0};
    } else if (i_1_3 == 1) {
      return {2 * panel_info.o1, 0};
    } else if (i_1_3 == 2) {
      return {3 * panel_info.o1, 0};
    } else if (i_1_3 == 3) {
      return {4 * panel_info.o1, 0};
    }
  } else if (panel_info.n1 == 2 && panel_info.n2 == 2) {
    // Case: N1 = 2, N2 = 2. Note: The table leaves i_1_3 = 3 empty for this column.
    ocudu_assert(i_1_3 <= 2, "For N1 = 2, N2 = 2, the parameter i_1_3 can only take values {0, 1, 2}.");
    if (i_1_3 == 0) {
      return {panel_info.o1, 0};
    } else if (i_1_3 == 1) {
      return {0, panel_info.o2};
    } else if (i_1_3 == 2) {
      return {panel_info.o1, panel_info.o2};
    }
  } else if (panel_info.n1 == 3 && panel_info.n2 == 2) {
    // Case: N1 = 3, N2 = 2.
    if (i_1_3 == 0) {
      return {panel_info.o1, 0};
    } else if (i_1_3 == 1) {
      return {0, panel_info.o2};
    } else if (i_1_3 == 2) {
      return {panel_info.o1, panel_info.o2};
    } else if (i_1_3 == 3) {
      return {2 * panel_info.o1, 0};
    }
  }

  return {0, 0};
}
