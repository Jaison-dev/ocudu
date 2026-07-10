// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#include "precoding_matrix_test_doubles.h"
#include "ocudu/adt/static_vector.h"
#include "ocudu/phy/generic_functions/precoding/precoding_factories.h"
#include "ocudu/phy/support/precoding_configuration.h"
#include "ocudu/phy/support/re_buffer.h"
#include "ocudu/phy/support/re_pattern.h"
#include "ocudu/phy/support/resource_grid.h"
#include "ocudu/phy/support/resource_grid_mapper.h"
#include "ocudu/phy/support/resource_grid_reader.h"
#include "ocudu/phy/support/support_factories.h"
#include "ocudu/ran/beamforming/beam_weights_codebook.h"
#include "ocudu/ran/beamforming/beam_weights_codebook_generator.h"
#include "ocudu/ran/cyclic_prefix.h"
#include "ocudu/ran/precoding/precoding_codebooks.h"
#include <cmath>
#include <gtest/gtest.h>
#include <numeric>
#include <random>

using namespace ocudu;

namespace {

class PrecodingMatrixResourceGridFixture : public precoding_matrix_fixture
{
protected:
  static std::shared_ptr<channel_precoder_factory>     precoder_factory;
  static std::shared_ptr<resource_grid_factory>        rg_factory;
  static std::shared_ptr<resource_grid_mapper_factory> mapper_factory;
  static std::unique_ptr<resource_grid_mapper>         mapper;

  static void SetUpTestSuite()
  {
    if (!precoder_factory) {
      precoder_factory = create_channel_precoder_factory("generic");
      ASSERT_NE(precoder_factory, nullptr) << "Cannot create channel precoder factory.";
    }

    if (!rg_factory) {
      rg_factory = create_resource_grid_factory();
      ASSERT_NE(rg_factory, nullptr) << "Cannot create resource grid factory.";
    }

    if (!mapper_factory) {
      mapper_factory = create_resource_grid_mapper_factory(precoder_factory);
      ASSERT_NE(mapper_factory, nullptr) << "Cannot create resource grid mapper factory.";
    }

    if (!mapper) {
      mapper = mapper_factory->create();
      ASSERT_NE(mapper, nullptr) << "Cannot create resource grid mapper.";
    }
  }
};

} // namespace

std::shared_ptr<channel_precoder_factory>     PrecodingMatrixResourceGridFixture::precoder_factory = nullptr;
std::shared_ptr<resource_grid_mapper_factory> PrecodingMatrixResourceGridFixture::mapper_factory   = nullptr;
std::shared_ptr<resource_grid_factory>        PrecodingMatrixResourceGridFixture::rg_factory       = nullptr;
std::unique_ptr<resource_grid_mapper>         PrecodingMatrixResourceGridFixture::mapper           = nullptr;

TEST_P(PrecodingMatrixResourceGridFixture, PrecodingMatrixResourceGrid)
{
  // Get the test parameters.
  const test_case_t params = GetParam();

  // Antenna topology.
  const antenna_topology topology = params.topology;
  // Precoding Matrix Indicator parameters.
  pmi_typeI_single_panel pmi = params.pmi;
  // Number of antenna ports.
  const unsigned nof_antenna_ports = get_precoding_codebook_antenna_ports(pmi.panel_config);
  // Number of transmission layers.
  const unsigned nof_layers = params.nof_layers;

  // Allocate a few PRB on a single OFDM symbol.
  static constexpr unsigned nof_prb  = 2;
  static constexpr unsigned nof_re   = nof_prb * NOF_SUBCARRIERS_PER_RB;
  static constexpr unsigned i_symbol = 0;

  // Build the reference, compact, full-form, precoding matrix.
  const precoding_configuration reference =
      precoding_configuration::make_wideband(make_type1_sp_mode1(pmi, nof_layers));

  // Beam weights codebook for the antenna topology; it provides the coefficients of the BF matrix.
  beam_weights_codebook codebook = generate_beam_weights_codebook(topology);

  // Extract the MIMO matrix from the test Precoding Matrix Indicator.
  const precoding_configuration mimo =
      precoding_configuration::make_wideband(get_mimo_matrix_from_pmi(pmi, nof_layers));
  // The number of ports of the precoding matrix must equal the number of beams allocated in the PMI.
  ASSERT_EQ(mimo.get_nof_ports(), beams.size());

  // Generate random data for each layer.
  std::mt19937                       rgen(1234);
  std::uniform_int_distribution<int> dist(-120, 120);
  std::vector<ci8_t>                 data(nof_re * nof_layers);
  for (ci8_t& sample : data) {
    sample = ci8_t(static_cast<int8_t>(dist(rgen)), static_cast<int8_t>(dist(rgen)));
  }

  // Allocate nof_prb contiguous PRB from CRB 0, a single OFDM symbol, shared by both precodings.
  const resource_grid_mapper::allocation_configuration allocation = {
      .bwp        = crb_interval(0, nof_prb),
      .freq_alloc = rb_allocation::make_type1(0, nof_prb),
      .time_alloc = ofdm_symbol_range(i_symbol, i_symbol + 1)};
  const re_pattern_list reserved;

  // Generate a list of resource grid port identifiers - which is just each beam identifier converted to integer.
  static_vector<uint8_t, 2 * max_nof_layers> beam_ports;
  for (beam_identifier beam : beams) {
    beam_ports.push_back(static_cast<uint8_t>(to_uint(beam)));
  }

  // Create a resource grid with the number of ports equal to the total number of beams.
  const unsigned                 nof_grid_beams = get_total_nof_beams(topology);
  std::unique_ptr<resource_grid> beam_grid      = rg_factory->create(nof_grid_beams, MAX_NSYMB_PER_SLOT, nof_re);
  beam_grid->set_all_zero();
  resource_grid_mapper::symbol_buffer_adapter mimo_buffer(data);

  // Apply layer mapping and precoding as per the MIMO precoding matrix.
  mapper->map(beam_grid->get_writer(), mimo_buffer, allocation, reserved, beam_ports, mimo);

  // Create a buffer for each antenna port to hold the symbols after applying the beam weights.
  static_re_buffer<precoding_constants::MAX_NOF_PORTS, MAX_NOF_SUBCARRIERS> beamformed(nof_antenna_ports, nof_re);
  for (unsigned i_port = 0; i_port != nof_antenna_ports; ++i_port) {
    for (cf_t& re : beamformed.get_slice(i_port)) {
      re = {};
    }
  }

  // Apply the beam weights to the MIMO-precoded resource grid. Accumulate the magnitude of the per-beam contributions,
  // which will be used to scale the error tolerance, to account for cbf16-quantization errors in the resource grid.
  std::vector<std::vector<float>> error_scale(nof_antenna_ports, std::vector<float>(nof_re, 0.0F));
  std::vector<cf_t>               beam_re(nof_re);
  for (unsigned i_beam = 0; i_beam != nof_grid_beams; ++i_beam) {
    // Only the beams actually written by the MIMO precoding carry data; each occupied beam is combined once.
    if (beam_grid->get_reader().is_empty(i_beam)) {
      continue;
    }
    beam_grid->get_reader().get(beam_re, i_beam, i_symbol, 0, 1);
    for (unsigned i_port = 0; i_port != nof_antenna_ports; ++i_port) {
      cf_t       weight = codebook.get_coefficient(to_beam_id(i_beam), i_port);
      span<cf_t> out    = beamformed.get_slice(i_port);
      for (unsigned i_re = 0; i_re != nof_re; ++i_re) {
        out[i_re] += weight * beam_re[i_re];
        error_scale[i_port][i_re] += std::abs(weight) * std::abs(beam_re[i_re]);
      }
    }
  }

  // Apply layer mapping and precoding with the reference, compact, precoding matrix.
  static_vector<uint8_t, precoding_constants::MAX_NOF_PORTS> antenna_ports(nof_antenna_ports);
  std::iota(antenna_ports.begin(), antenna_ports.end(), 0);
  std::unique_ptr<resource_grid> ref_grid = rg_factory->create(nof_antenna_ports, MAX_NSYMB_PER_SLOT, nof_re);
  ref_grid->set_all_zero();
  resource_grid_mapper::symbol_buffer_adapter ref_buffer(data);
  mapper->map(ref_grid->get_writer(), ref_buffer, allocation, reserved, antenna_ports, reference);

  // Ensure that the result matches the reference precoding matrix.
  std::vector<cf_t> ref_re(nof_re);
  for (unsigned i_port = 0; i_port != nof_antenna_ports; ++i_port) {
    ref_grid->get_reader().get(ref_re, i_port, i_symbol, 0, 1);
    span<const cf_t> got = beamformed.get_slice(i_port);
    for (unsigned i_re = 0; i_re != nof_re; ++i_re) {
      // Tolerance accounts for the brain-float (cbf16) storage of both resource grids, scaled by the accumulated
      // magnitude of the beam contributions. Bf16 keeps 8 significant bits, allow some margin.
      static constexpr float bf16_rel_error = 2.0F / 256.0F;
      float                  tolerance      = error_scale[i_port][i_re] * bf16_rel_error + 1e-2F;
      ASSERT_NEAR(got[i_re].real(), ref_re[i_re].real(), tolerance);
      ASSERT_NEAR(got[i_re].imag(), ref_re[i_re].imag(), tolerance);
    }
  }
}

static constexpr std::array<antenna_topology, 2> topologies = {antenna_topology::single_panel_two_one,
                                                               antenna_topology::single_panel_four_one};

static constexpr std::array<pmi_codebook_typeI_single_panel, 2> panels = {
    pmi_codebook_typeI_single_panel{pmi_codebook_single_panel_config::two_one, pmi_codebook_typeI_mode::one},
    pmi_codebook_typeI_single_panel{pmi_codebook_single_panel_config::four_one, pmi_codebook_typeI_mode::one}};

static const std::vector<test_case_t> test_cases = generate_precoding_matrix_test_cases(topologies, panels);

INSTANTIATE_TEST_SUITE_P(PrecodingMatrixResourceGridTest,
                         PrecodingMatrixResourceGridFixture,
                         ::testing::ValuesIn(test_cases));
