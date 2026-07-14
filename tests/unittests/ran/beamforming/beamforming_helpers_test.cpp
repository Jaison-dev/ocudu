// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#include "ocudu/ran/antenna_topology.h"
#include "ocudu/ran/beamforming/beamforming_helpers.h"
#include "ocudu/ran/precoding/precoding_codebook_properties.h"
#include "ocudu/ran/precoding/precoding_matrix_indicator.h"
#include <gtest/gtest.h>
#include <ocudu/ran/beamforming/beam_identifier_helpers.h>
#include <optional>

using namespace ocudu;

namespace ocudu {

static std::ostream& operator<<(std::ostream& os, beam_identifier beam_id)
{
  return os << to_uint(beam_id);
}

} // namespace ocudu

namespace {

struct test_case_t {
  /// Single-panel codebook configuration \f$(N_1, N_2)\f$.
  pmi_codebook_single_panel_config config;
  /// Number of transmission layers.
  unsigned nof_layers;
  /// PMI parameter \f$i_{1,1}\f$.
  unsigned i_1_1;
  /// PMI parameter \f$i_{1,2}\f$.
  std::optional<unsigned> i_1_2;
  /// PMI parameter \f$i_{1,3}\f$.
  std::optional<unsigned> i_1_3;
  /// Expected beam coordinates \f$(l, m)\f$ for each layer.
  std::vector<std::pair<unsigned, unsigned>> expected_layer_beams;
};

class BeamformingHelpersFixture : public ::testing::TestWithParam<test_case_t>
{};

} // namespace

TEST_P(BeamformingHelpersFixture, GetBeamsFromPMI)
{
  const test_case_t& test_case = GetParam();

  // Get the antenna topology from the test case.
  antenna_topology topology = to_antenna_topology(test_case.config);

  // Build the expected beam list from the known per-layer beam coordinates.
  std::vector<beam_identifier> expected_beams;
  for (const auto& [dim1, dim2] : test_case.expected_layer_beams) {
    expected_beams.push_back(get_beam_id(topology, 0, 0, dim1, dim2));
    expected_beams.push_back(get_beam_id(topology, 0, 1, dim1, dim2));
  }

  // Each layer carries two beams, one per polarization.
  ASSERT_EQ(expected_beams.size(), get_nof_beams_from_nof_layers(test_case.nof_layers))
      << "The number of expected beams does not match the number of layers.";

  // Build the PMI.
  pmi_typeI_single_panel type1_sp_pmi;
  type1_sp_pmi.panel_config      = {test_case.config, pmi_codebook_typeI_mode::one};
  type1_sp_pmi.i_1_1             = test_case.i_1_1;
  type1_sp_pmi.i_1_2             = test_case.i_1_2;
  type1_sp_pmi.i_1_3             = test_case.i_1_3;
  type1_sp_pmi.i_2               = 0;
  precoding_matrix_indicator pmi = type1_sp_pmi;

  // Get the beam list.
  std::vector<beam_identifier> beams(get_nof_beams_from_nof_layers(test_case.nof_layers));
  get_beams_from_pmi(beams, pmi, test_case.nof_layers);

  ASSERT_EQ(beams, expected_beams);
}

/// Hard-coded test cases, with the input values and the respective expected output. Each test holds the PMI parameters
/// and the expected beam coordinates (l, m) they generate, as per TS38.214 Section 5.2.2.2.
static std::vector<test_case_t> test_cases = {
    // Single layer, N1 = 2, N2 = 1: a single beam (l = i_1_1, m = 0) is used for both polarizations.
    {pmi_codebook_single_panel_config::two_one, 1, 3, std::nullopt, std::nullopt, {{3, 0}}},

    // Two layers, N1 = 2, N2 = 1, i_1_3 = 1: k1 = O1 = 4, so the second layer beam is offset by 4 in the first
    // dimension.
    {pmi_codebook_single_panel_config::two_one, 2, 1, std::nullopt, 1, {{1, 0}, {5, 0}}},

    // Two layers, N1 = 2, N2 = 1, i_1_3 = 0: k1 = k2 = 0, so both layers share the same beam.
    {pmi_codebook_single_panel_config::two_one, 2, 2, std::nullopt, 0, {{2, 0}, {2, 0}}},

    // Single layer, N1 = 4, N2 = 1.
    {pmi_codebook_single_panel_config::four_one, 1, 5, std::nullopt, std::nullopt, {{5, 0}}},

    // Four layers, N1 = 4, N2 = 1, i_1_3 = 1: k1 = 2 * O1 = 8, with wrap-around at N1 * O1 = 16.
    {pmi_codebook_single_panel_config::four_one, 4, 1, 0, 1, {{1, 0}, {9, 0}, {1, 0}, {9, 0}}},

    // Single layer, N1 = 2, N2 = 2: beam uses both dimensions (l = i_1_1, m = i_1_2).
    {pmi_codebook_single_panel_config::two_two, 1, 3, 5, std::nullopt, {{3, 5}}},

    // Two layers, N1 = 2, N2 = 2 (N1 = N2), i_1_3 = 2: k1 = 0, k2 = O2 = 4, offset applied in the second dimension.
    {pmi_codebook_single_panel_config::two_two, 2, 1, 1, 2, {{1, 1}, {1, 5}}},

    // Four layers, N1 = 2, N2 = 2, i_1_3 = 2: k1 = O1 = 4, k2 = O2 = 4, with wrap-around at N1 * O1 = 8 and N2 * O2
    // = 8.
    {pmi_codebook_single_panel_config::two_two, 4, 0, 0, 2, {{0, 0}, {4, 4}, {0, 0}, {4, 4}}},
};

INSTANTIATE_TEST_SUITE_P(BeamformingHelpers, BeamformingHelpersFixture, ::testing::ValuesIn(test_cases));
