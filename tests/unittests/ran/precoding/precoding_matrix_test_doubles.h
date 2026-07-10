// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#pragma once

#include "ocudu/adt/span.h"
#include "ocudu/ran/antenna_topology.h"
#include "ocudu/ran/beamforming/beam_identifier.h"
#include "ocudu/ran/beamforming/beam_identifier_helpers.h"
#include "ocudu/ran/precoding/precoding_codebook_configuration.h"
#include "ocudu/ran/precoding/precoding_codebook_helpers.h"
#include "ocudu/ran/precoding/precoding_matrix_indicator.h"
#include <gtest/gtest.h>
#include <ostream>
#include <vector>

namespace ocudu {

/// Maximum number of layers supported.
static constexpr unsigned max_nof_layers = 4;

/// Hard-coded \c i_1_3 value if 1 or 2 layers are used.
static constexpr unsigned i_1_3_two_layers = 1;
/// Hard-coded \c i_1_3 value if 3 or 4 layers are used.
static constexpr unsigned i_1_3_three_four_layers = 0;

/// Parameters of a single test case: an antenna topology, a Type I single-panel PMI and the number of layers.
struct test_case_t {
  antenna_topology       topology;
  pmi_typeI_single_panel pmi;
  unsigned               nof_layers;
};

inline std::ostream& operator<<(std::ostream& os, const test_case_t& test_case)
{
  return os << "nof_layers=" << test_case.nof_layers << " i_1_1=" << test_case.pmi.i_1_1
            << " i_1_3=" << test_case.pmi.i_1_3.value_or(0) << " i_2=" << test_case.pmi.i_2;
}

class precoding_matrix_fixture : public ::testing::TestWithParam<test_case_t>
{
protected:
  /// List of beams used for the test case - it is generated from the test PMI.
  std::vector<beam_identifier> beams;

  void SetUp() override
  {
    // Get the test parameters.
    const test_case_t& test_case = GetParam();

    // Get the panel information.
    const pmi_codebook_single_panel_info& info = get_single_panel_info(test_case.pmi.panel_config.n1_n2);
    const unsigned                        O1   = info.o1;
    // Number of distinct horizontal beams in the codebook.
    const unsigned N1O1 = info.n1 * info.o1;

    // Number of different beams described in the PMI. A single layer uses one beam, while 2, 3 and 4 layers use two
    // beams.
    const unsigned nof_beams = (test_case.nof_layers == 1) ? 1 : 2;

    // Extract the rest of PMI values.
    const unsigned i_1_1 = test_case.pmi.i_1_1;
    const unsigned i_1_2 = test_case.pmi.i_1_2.value_or(0);

    // Horizontal beam offset between the two beams. For the hard-coded i_1_3 values used in this test, the offset is
    // always k1 = O1 (and k2 = 0).
    const unsigned k1 = O1;

    for (unsigned i_beam = 0; i_beam != nof_beams; ++i_beam) {
      // Horizontal beam index for this beam, wrapped into the codebook range.
      const unsigned horizontal_beam = (i_1_1 + i_beam * k1) % N1O1;

      // Add the beam for both polarizations.
      beams.push_back(pmi_codebook_beam_to_beam_id(test_case.topology, 0, 0, horizontal_beam, i_1_2));
      beams.push_back(pmi_codebook_beam_to_beam_id(test_case.topology, 0, 1, horizontal_beam, i_1_2));
    }
  }
};

inline std::vector<test_case_t> generate_precoding_matrix_test_cases(span<const antenna_topology> topologies,
                                                                     span<const pmi_codebook_typeI_single_panel> panels)
{
  std::vector<test_case_t> test_cases;

  for (unsigned nof_layers = 1; nof_layers != max_nof_layers + 1; ++nof_layers) {
    for (unsigned i_panel = 0; i_panel != panels.size(); ++i_panel) {
      const pmi_codebook_typeI_single_panel&    panel  = panels[i_panel];
      const pmi_typeI_single_panel_param_ranges ranges = get_pmi_ranges_typeI_single_panel(panel, nof_layers);

      for (unsigned i_1_1 = 0; i_1_1 != ranges.i_1_1; ++i_1_1) {
        for (unsigned i_1_2 = 0; i_1_2 != ranges.i_1_2; ++i_1_2) {
          for (unsigned i_2 = 0; i_2 != ranges.i_2; ++i_2) {
            // Use hard-coded values for i_1_3 depending on the number of layers. This is done for simplicity, to be
            // able to hard-code the beam offset between layers. Otherwise, the whole k1 and k2 computation would be
            // required.
            unsigned i_1_3 = 0;
            if (nof_layers == 2) {
              i_1_3 = i_1_3_two_layers;
            } else if (nof_layers > 2) {
              i_1_3 = i_1_3_three_four_layers;
            }

            pmi_typeI_single_panel pmi = {
                .panel_config = panel,
                .i_1_1        = i_1_1,
                .i_1_2        = i_1_2,
                .i_1_3        = i_1_3,
                .i_2          = i_2,
            };

            test_cases.push_back({.topology = topologies[i_panel], .pmi = pmi, .nof_layers = nof_layers});
          }
        }
      }
    }
  }

  return test_cases;
}

} // namespace ocudu
