// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#include "precoding_matrix_test_doubles.h"
#include "ocudu/phy/support/precoding_configuration.h"
#include "ocudu/ran/beamforming/beam_weights_codebook.h"
#include "ocudu/ran/beamforming/beam_weights_codebook_generator.h"
#include "ocudu/ran/precoding/precoding_codebooks.h"
#include <gtest/gtest.h>

using namespace ocudu;

/// Tolerance for floating-point arithmetics equality comparisons.
static constexpr float TOLERANCE_FLOATING_POINT = 1e-5;

/// Assert that two float-based complex values are equal.
#define ASSERT_CF_EQ(val1, val2)                                                                                       \
  do {                                                                                                                 \
    ASSERT_NEAR((val1).real(), (val2).real(), TOLERANCE_FLOATING_POINT);                                               \
    ASSERT_NEAR((val1).imag(), (val2).imag(), TOLERANCE_FLOATING_POINT);                                               \
  } while (false)

namespace {

class PrecodingMatrixFactorizationFixture : public precoding_matrix_fixture
{};

} // namespace

TEST_P(PrecodingMatrixFactorizationFixture, PrecodingMatrixFactorization)
{
  // Get the test parameters.
  const test_case_t params = GetParam();

  // Antenna topology.
  const antenna_topology topology = params.topology;
  // Precoding Matrix Indicator parameters.
  pmi_typeI_single_panel pmi = params.pmi;
  // Number of antenna ports.
  unsigned nof_ports = get_precoding_codebook_antenna_ports(pmi.panel_config);
  // Number of transmission layers.
  const unsigned nof_layers = params.nof_layers;

  // Build the reference, compact, full-form, precoding matrix.
  const precoding_configuration reference =
      precoding_configuration::make_wideband(make_type1_sp_mode1(pmi, nof_layers));
  ASSERT_EQ(reference.get_nof_layers(), nof_layers);
  ASSERT_EQ(reference.get_nof_ports(), nof_ports);

  // Beam weights codebook for the antenna topology; it provides the coefficients of the BF matrix.
  beam_weights_codebook codebook = generate_beam_weights_codebook(topology);

  // Extract the MIMO matrix from the test Precoding Matrix Indicator.
  const precoding_configuration mimo =
      precoding_configuration::make_wideband(get_mimo_matrix_from_pmi(pmi, nof_layers));
  // The number of ports of the precoding matrix must equal the number of beams allocated in the PMI.
  ASSERT_EQ(mimo.get_nof_ports(), beams.size());

  // Transform the MIMO precoding matrix to a beam space layout. The beam codebook is indexed by beam identifiers, which
  // take into account the whole beam identifier space. The MIMO matrix is indexed by allocated beams, i.e., a reduced
  // subset of the whole beam space. Therefore, the MIMO matrix is redistributed such that each column represents a beam
  // from the whole beam space.
  const unsigned                 nof_grid_beams = get_total_nof_beams(topology);
  std::vector<std::vector<cf_t>> beamspace(nof_grid_beams, std::vector<cf_t>(nof_layers, cf_t()));
  for (unsigned i_col = 0, nof_cols = beams.size(); i_col != nof_cols; ++i_col) {
    const unsigned beam = to_uint(beams[i_col]);
    for (unsigned i_layer = 0; i_layer != nof_layers; ++i_layer) {
      beamspace[beam][i_layer] = mimo.get_coefficient(i_layer, i_col, 0);
    }
  }

  // Apply the beam weights to the MIMO precoding matrix.
  precoding_weight_matrix result_weights(nof_layers, nof_ports);
  for (unsigned i_layer = 0; i_layer != nof_layers; ++i_layer) {
    for (unsigned i_port = 0; i_port != nof_ports; ++i_port) {
      cf_t coefficient = {};
      for (unsigned beam = 0; beam != nof_grid_beams; ++beam) {
        coefficient += beamspace[beam][i_layer] * codebook.get_coefficient(to_beam_id(beam), i_port);
      }
      result_weights.set_coefficient(coefficient, i_layer, i_port);
    }
  }

  const precoding_configuration result = precoding_configuration::make_wideband(result_weights);
  ASSERT_EQ(result.get_nof_layers(), reference.get_nof_layers());
  ASSERT_EQ(result.get_nof_ports(), reference.get_nof_ports());

  // Ensure that the result matches the reference precoding matrix.
  for (unsigned i_layer = 0; i_layer != nof_layers; ++i_layer) {
    for (unsigned i_port = 0; i_port != nof_ports; ++i_port) {
      ASSERT_CF_EQ(result.get_coefficient(i_layer, i_port, 0), reference.get_coefficient(i_layer, i_port, 0));
    }
  }
}

static constexpr std::array<antenna_topology, 3> topologies = {antenna_topology::single_panel_two_one,
                                                               antenna_topology::single_panel_four_one,
                                                               antenna_topology::single_panel_two_two};

static constexpr std::array<pmi_codebook_typeI_single_panel, 3> panels = {
    pmi_codebook_typeI_single_panel{pmi_codebook_single_panel_config::two_one, pmi_codebook_typeI_mode::one},
    pmi_codebook_typeI_single_panel{pmi_codebook_single_panel_config::four_one, pmi_codebook_typeI_mode::one},
    pmi_codebook_typeI_single_panel{pmi_codebook_single_panel_config::two_two, pmi_codebook_typeI_mode::one}};

static const std::vector<test_case_t> test_cases = generate_precoding_matrix_test_cases(topologies, panels);

INSTANTIATE_TEST_SUITE_P(PrecodingMatrixFactorizationTest,
                         PrecodingMatrixFactorizationFixture,
                         ::testing::ValuesIn(test_cases));
