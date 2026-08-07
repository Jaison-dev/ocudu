// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#include "ocudu/ran/csi_report/csi_report_configuration.h"
#include "ocudu/ran/csi_report/csi_report_formatters.h"
#include "ocudu/ran/csi_report/csi_report_on_pusch_helpers.h"
#include "ocudu/ran/precoding/precoding_codebook_helpers.h"
#include <fmt/ostream.h>
#include <gtest/gtest.h>
#include <random>

using namespace ocudu;

namespace ocudu {

static bool operator==(const pmi_typeII::layer_coefficients& left, const pmi_typeII::layer_coefficients& right)
{
  return (left.i_1_3 == right.i_1_3) &&
         std::equal(left.i_1_4.begin(), left.i_1_4.end(), right.i_1_4.begin(), right.i_1_4.end()) &&
         std::equal(left.i_2_1.begin(), left.i_2_1.end(), right.i_2_1.begin(), right.i_2_1.end()) &&
         std::equal(left.i_2_2.begin(), left.i_2_2.end(), right.i_2_2.begin(), right.i_2_2.end());
}

static bool operator==(const pmi_typeII& left, const pmi_typeII& right)
{
  return (left.i_1_1 == right.i_1_1) && (left.i_1_2 == right.i_1_2) &&
         std::equal(left.layers.begin(), left.layers.end(), right.layers.begin(), right.layers.end());
}

std::ostream& operator<<(std::ostream& os, const csi_report_data& data)
{
  fmt::print(os, "{}", data);
  return os;
}

} // namespace ocudu

namespace {

/// Number of full resolution subband coefficients \f$K^{(2)}\f$, as per TS38.214 Table 5.2.2.2.3-4.
static unsigned get_nof_full_res_coefficients(unsigned nof_beams)
{
  return (nof_beams == 4) ? 6 : 4;
}

/// Number of beam group combinations \f$C(N_1N_2, L)\f$, as per TS38.214 Table 5.2.2.2.3-1.
static unsigned get_nof_beam_group_combinations(unsigned nof_beam_groups, unsigned nof_beams)
{
  unsigned result = 1;
  for (unsigned i = 0; i != nof_beams; ++i) {
    result = result * (nof_beam_groups - i) / (i + 1);
  }
  return result;
}

/// \brief Sorts the reported combining coefficients from strongest to weakest.
///
/// Coefficients with a zero wideband amplitude and the strongest coefficient are excluded. Coefficients with identical
/// wideband amplitudes keep the increasing coefficient index order.
static std::vector<unsigned> get_strength_order(span<const uint8_t> i_1_4, unsigned strongest)
{
  std::vector<unsigned> order;
  for (unsigned i = 0, i_end = i_1_4.size(); i != i_end; ++i) {
    if ((i != strongest) && (i_1_4[i] != 0)) {
      order.push_back(i);
    }
  }

  std::stable_sort(
      order.begin(), order.end(), [i_1_4](unsigned left, unsigned right) { return i_1_4[left] > i_1_4[right]; });

  return order;
}

/// Emulates the CSI Part 2 size calculation performed by the PHY from the CSI Part 1 contents.
static unsigned get_part2_size(const csi_report_packed& part1, const uci_part2_size_description& description)
{
  unsigned result = 0;

  for (const uci_part2_size_description::entry& entry : description.entries) {
    unsigned index          = 0;
    unsigned index_bitwidth = 0;

    for (const uci_part2_size_description::parameter& parameter : entry.parameters) {
      unsigned value = (parameter.width == 0) ? 0 : part1.extract(parameter.offset, parameter.width);
      index          = (index << parameter.width) | value;
      index_bitwidth += parameter.width;
    }

    EXPECT_EQ(entry.map.size(), 1U << index_bitwidth);
    EXPECT_LT(index, entry.map.size());
    result += entry.map[index];
  }

  return result;
}

struct test_case_t {
  pmi_codebook_typeII   codebook;
  csi_report_quantities quantities;
  /// Number of ranks allowed by the RI restriction, in {1, 2}.
  unsigned nof_allowed_ranks;
};

std::ostream& operator<<(std::ostream& os, const test_case_t& test_case)
{
  fmt::print(os,
             "{} L={} N_PSK={} subband_amplitude={} {} nof_allowed_ranks={}",
             to_string(pmi_codebook_config{test_case.codebook}),
             test_case.codebook.nof_beams,
             static_cast<unsigned>(test_case.codebook.phase_alphabet_size),
             test_case.codebook.subband_amplitude,
             to_string(test_case.quantities),
             test_case.nof_allowed_ranks);
  return os;
}

const std::vector<test_case_t> typeII_test_cases = {
    // Four CSI-RS ports, where the number of beams is fixed to two and the beam group selection is not reported.
    {{pmi_codebook_single_panel_config::two_one, 2, pmi_codebook_typeII_phase_size::qpsk, false},
     csi_report_quantities::cri_ri_pmi_cqi,
     1},
    {{pmi_codebook_single_panel_config::two_one, 2, pmi_codebook_typeII_phase_size::psk8, true},
     csi_report_quantities::cri_ri_li_pmi_cqi,
     2},
    // Eight CSI-RS ports.
    {{pmi_codebook_single_panel_config::two_two, 3, pmi_codebook_typeII_phase_size::qpsk, false},
     csi_report_quantities::cri_ri_li_pmi_cqi,
     2},
    {{pmi_codebook_single_panel_config::four_one, 4, pmi_codebook_typeII_phase_size::psk8, false},
     csi_report_quantities::cri_ri_pmi_cqi,
     2},
    {{pmi_codebook_single_panel_config::four_one, 4, pmi_codebook_typeII_phase_size::psk8, true},
     csi_report_quantities::cri_ri_li_pmi_cqi,
     2},
    // Sixteen CSI-RS ports.
    {{pmi_codebook_single_panel_config::four_two, 4, pmi_codebook_typeII_phase_size::psk8, false},
     csi_report_quantities::cri_ri_li_pmi_cqi,
     2},
    {{pmi_codebook_single_panel_config::four_two, 3, pmi_codebook_typeII_phase_size::qpsk, true},
     csi_report_quantities::cri_ri_pmi_cqi,
     2},
    // Thirty-two CSI-RS ports, the largest possible report.
    {{pmi_codebook_single_panel_config::four_four, 4, pmi_codebook_typeII_phase_size::psk8, false},
     csi_report_quantities::cri_ri_li_pmi_cqi,
     2},
    {{pmi_codebook_single_panel_config::sixteen_one, 4, pmi_codebook_typeII_phase_size::psk8, true},
     csi_report_quantities::cri_ri_li_pmi_cqi,
     2},
};

class CsiReportTypeIIPuschFixture : public ::testing::TestWithParam<test_case_t>
{
protected:
  csi_report_configuration configuration = {};
  csi_report_packed        csi1_packed;
  csi_report_packed        csi2_packed;
  csi_report_data          expected_data;
  unsigned                 expected_part1_size = 0;

  void SetUp() override
  {
    const test_case_t& test_case = GetParam();
    const auto&        codebook  = test_case.codebook;

    const pmi_codebook_single_panel_info& panel_info = get_single_panel_info(codebook.n1_n2);

    unsigned nof_beams        = codebook.nof_beams.value();
    unsigned nof_coefficients = 2 * nof_beams;
    unsigned nof_phase_bits   = (codebook.phase_alphabet_size == pmi_codebook_typeII_phase_size::qpsk) ? 2 : 3;

    // Prepare the CSI report configuration. The UE shall not report RI greater than two.
    configuration.nof_csi_rs_resources = nof_csi_rs_resources_dist(rgen);
    configuration.nof_reported_rs      = 1;
    configuration.pmi_codebook         = codebook;
    configuration.ri_restriction       = ri_restriction_type(max_nof_typeII_layers);
    configuration.quantities           = test_case.quantities;
    for (unsigned i_rank = 0; i_rank != test_case.nof_allowed_ranks; ++i_rank) {
      configuration.ri_restriction.set(i_rank);
    }

    // CSI Part 1 field bit-widths, as per TS38.212 Table 6.3.1.1.2-5.
    unsigned cri_size               = log2_ceil(configuration.nof_csi_rs_resources);
    unsigned ri_size                = (test_case.nof_allowed_ranks == 2) ? 1 : 0;
    unsigned cqi_size               = 4;
    unsigned nof_nz_amplitudes_size = log2_ceil(nof_coefficients - 1);

    // Select a rank among the allowed ones.
    unsigned ri_packed  = std::uniform_int_distribution<unsigned>(0, test_case.nof_allowed_ranks - 1)(rgen);
    unsigned nof_layers = ri_packed + 1;

    // Pack CSI Part 1 following the order in TS38.212 Table 6.3.2.1.2-3.
    expected_data.cri.push_back(rgen() & mask_lsb_ones<unsigned>(cri_size));
    if (cri_size > 0) {
      csi1_packed.push_back(expected_data.cri.back(), cri_size);
    }

    expected_data.ri.emplace(nof_layers);
    if (ri_size > 0) {
      csi1_packed.push_back(ri_packed, ri_size);
    }

    expected_data.first_tb_wideband_cqi.emplace(rgen() & mask_lsb_ones<unsigned>(cqi_size));
    csi1_packed.push_back(expected_data.first_tb_wideband_cqi.value().value(), cqi_size);

    // Number of non-zero wideband amplitude coefficients of each layer. The indicator of the second layer is present
    // whenever the rank restriction allows two layer PMI reporting, and it is set to zero if the reported rank is one.
    static_vector<unsigned, max_nof_typeII_layers> nof_nz_amplitudes;
    for (unsigned i_layer = 0; i_layer != test_case.nof_allowed_ranks; ++i_layer) {
      unsigned nof_nz = (i_layer < nof_layers) ? std::uniform_int_distribution<unsigned>(1, nof_coefficients)(rgen) : 1;
      csi1_packed.push_back(nof_nz - 1, nof_nz_amplitudes_size);

      if (i_layer < nof_layers) {
        nof_nz_amplitudes.push_back(nof_nz);
      }
    }

    expected_part1_size = cri_size + ri_size + cqi_size + test_case.nof_allowed_ranks * nof_nz_amplitudes_size;

    // Pack CSI Part 2 following the order in TS38.212 Table 6.3.2.1.2-4.
    if (test_case.quantities == csi_report_quantities::cri_ri_li_pmi_cqi) {
      unsigned li_size = std::min(2U, log2_ceil(nof_layers));
      expected_data.li.emplace(rgen() & mask_lsb_ones<unsigned>(li_size));
      if (li_size > 0) {
        csi2_packed.push_back(expected_data.li.value().value(), li_size);
      }
    }

    pmi_typeII expected_pmi;
    expected_pmi.config = codebook;

    // Beam rotation, as per TS38.212 Table 6.3.2.1.2-1.
    unsigned i_1_1_size = log2_ceil(panel_info.o1 * panel_info.o2);
    expected_pmi.i_1_1  = rgen() & mask_lsb_ones<unsigned>(i_1_1_size);
    if (i_1_1_size > 0) {
      csi2_packed.push_back(expected_pmi.i_1_1, i_1_1_size);
    }

    // Beam group selection.
    unsigned i_1_2_size = log2_ceil(get_nof_beam_group_combinations(panel_info.n1 * panel_info.n2, nof_beams));
    expected_pmi.i_1_2  = rgen() & mask_lsb_ones<unsigned>(i_1_2_size);
    if (i_1_2_size > 0) {
      csi2_packed.push_back(expected_pmi.i_1_2, i_1_2_size);
    }

    // Strongest coefficient and wideband amplitudes of each layer.
    expected_pmi.layers.resize(nof_layers);
    for (unsigned i_layer = 0; i_layer != nof_layers; ++i_layer) {
      pmi_typeII::layer_coefficients& layer = expected_pmi.layers[i_layer];

      layer.i_1_3 = std::uniform_int_distribution<unsigned>(0, nof_coefficients - 1)(rgen);
      csi2_packed.push_back(layer.i_1_3, log2_ceil(nof_coefficients));

      // Select which of the reported coefficients have a non-zero wideband amplitude.
      std::vector<unsigned> reported;
      for (unsigned i = 0; i != nof_coefficients; ++i) {
        if (i != layer.i_1_3) {
          reported.push_back(i);
        }
      }
      std::shuffle(reported.begin(), reported.end(), rgen);
      std::vector<bool> is_nz(nof_coefficients, false);
      for (unsigned i = 0, i_end = nof_nz_amplitudes[i_layer] - 1; i != i_end; ++i) {
        is_nz[reported[i]] = true;
      }

      layer.i_1_4.assign(nof_coefficients, static_cast<uint8_t>(7));
      for (unsigned i = 0; i != nof_coefficients; ++i) {
        if (i == layer.i_1_3) {
          continue;
        }
        layer.i_1_4[i] = is_nz[i] ? std::uniform_int_distribution<unsigned>(1, 7)(rgen) : 0;
        csi2_packed.push_back(layer.i_1_4[i], 3);
      }
    }

    // Split the reported coefficients of each layer into the ones that carry a full resolution phase and the ones that
    // carry a QPSK phase.
    std::array<std::vector<unsigned>, max_nof_typeII_layers> full_res_coefficients;
    std::array<std::vector<unsigned>, max_nof_typeII_layers> qpsk_coefficients;
    for (unsigned i_layer = 0; i_layer != nof_layers; ++i_layer) {
      const pmi_typeII::layer_coefficients& layer = expected_pmi.layers[i_layer];

      std::vector<unsigned> order = get_strength_order(layer.i_1_4, layer.i_1_3);

      unsigned nof_full_res = order.size();
      if (codebook.subband_amplitude) {
        nof_full_res = std::min<unsigned>(nof_nz_amplitudes[i_layer], get_nof_full_res_coefficients(nof_beams)) - 1;
      }

      full_res_coefficients[i_layer].assign(order.begin(), order.begin() + nof_full_res);
      qpsk_coefficients[i_layer].assign(order.begin() + nof_full_res, order.end());
      std::sort(full_res_coefficients[i_layer].begin(), full_res_coefficients[i_layer].end());
      std::sort(qpsk_coefficients[i_layer].begin(), qpsk_coefficients[i_layer].end());
    }

    // Phases of each layer.
    for (unsigned i_layer = 0; i_layer != nof_layers; ++i_layer) {
      pmi_typeII::layer_coefficients& layer = expected_pmi.layers[i_layer];
      layer.i_2_1.assign(nof_coefficients, static_cast<uint8_t>(0));

      for (unsigned i_coefficient : full_res_coefficients[i_layer]) {
        layer.i_2_1[i_coefficient] = rgen() & mask_lsb_ones<unsigned>(nof_phase_bits);
        csi2_packed.push_back(layer.i_2_1[i_coefficient], nof_phase_bits);
      }

      for (unsigned i_coefficient : qpsk_coefficients[i_layer]) {
        layer.i_2_1[i_coefficient] = rgen() & mask_lsb_ones<unsigned>(2);
        csi2_packed.push_back(layer.i_2_1[i_coefficient], 2);
      }
    }

    // Subband amplitudes of each layer, if enabled.
    if (codebook.subband_amplitude) {
      for (unsigned i_layer = 0; i_layer != nof_layers; ++i_layer) {
        pmi_typeII::layer_coefficients& layer = expected_pmi.layers[i_layer];
        layer.i_2_2.assign(nof_coefficients, static_cast<uint8_t>(1));

        for (unsigned i_coefficient : full_res_coefficients[i_layer]) {
          layer.i_2_2[i_coefficient] = rgen() & 1U;
          csi2_packed.push_back(layer.i_2_2[i_coefficient], 1);
        }
      }
    }

    expected_data.pmi.emplace(expected_pmi);
    expected_data.valid = true;
  }

private:
  static std::mt19937                            rgen;
  static std::uniform_int_distribution<unsigned> nof_csi_rs_resources_dist;
};

std::mt19937                            CsiReportTypeIIPuschFixture::rgen(1234);
std::uniform_int_distribution<unsigned> CsiReportTypeIIPuschFixture::nof_csi_rs_resources_dist(1, 16);

TEST_P(CsiReportTypeIIPuschFixture, ReportSize)
{
  csi_report_size size = get_csi_report_pusch_size(configuration);

  ASSERT_EQ(size.part1_size.value(), expected_part1_size);
  ASSERT_EQ(size.part1_size.value(), csi1_packed.size());

  // The description must fit within the CSI Part 1 payload and its tables must be complete.
  ASSERT_TRUE(size.part2_correspondence.is_valid(size.part1_size.value()));
  ASSERT_LE(size.part2_correspondence.entries.size(), uci_part2_size_description::max_nof_entries);

  // The CSI Part 2 size derived from the CSI Part 1 contents must match the actual CSI Part 2 payload size.
  ASSERT_EQ(get_part2_size(csi1_packed, size.part2_correspondence), csi2_packed.size());

  ASSERT_LE(size.part2_min_size.value(), csi2_packed.size());
  ASSERT_GE(size.part2_max_size.value(), csi2_packed.size());
  ASSERT_LE(size.part2_max_size, csi_report_max_size);
}

TEST_P(CsiReportTypeIIPuschFixture, Validate)
{
  ASSERT_TRUE(validate_pusch_csi_payload(csi1_packed, csi2_packed, configuration));
}

TEST_P(CsiReportTypeIIPuschFixture, Unpack)
{
  csi_report_data data = csi_report_unpack_pusch(csi1_packed, csi2_packed, configuration);

  ASSERT_TRUE(data.valid);
  ASSERT_EQ(data.cri, expected_data.cri);
  ASSERT_EQ(data.ri, expected_data.ri);
  ASSERT_EQ(data.li, expected_data.li);
  ASSERT_EQ(data.first_tb_wideband_cqi, expected_data.first_tb_wideband_cqi);
  ASSERT_TRUE(data.pmi.has_value());
  ASSERT_TRUE(std::holds_alternative<pmi_typeII>(data.pmi.value()));
  ASSERT_TRUE(std::get<pmi_typeII>(data.pmi.value()) == std::get<pmi_typeII>(expected_data.pmi.value()))
      << "Unpacked " << data << " does not match the expected " << expected_data;
}

INSTANTIATE_TEST_SUITE_P(CsiReportTypeIIPusch, CsiReportTypeIIPuschFixture, ::testing::ValuesIn(typeII_test_cases));

// Verifies the PMI field bit-widths against TS38.212 Table 6.3.2.1.2-1.
TEST(CsiReportTypeIIParamSizes, FieldBitWidths)
{
  // Sixteen CSI-RS ports with (N1, N2) = (4, 2), hence (O1, O2) = (4, 4), L = 4, 8-PSK and no subband amplitude.
  {
    pmi_codebook_typeII codebook = {
        pmi_codebook_single_panel_config::four_two, 4, pmi_codebook_typeII_phase_size::psk8, false};

    // Both layers report all their eight coefficients.
    pmi_typeII_param_sizes sizes = get_pmi_sizes_typeII(codebook, {8, 8});

    // ceil(log2(O1 * O2)) = ceil(log2(16)).
    ASSERT_EQ(sizes.i_1_1, 4);
    // ceil(log2(C(8, 4))) = ceil(log2(70)).
    ASSERT_EQ(sizes.i_1_2, 7);
    // ceil(log2(2 * L)).
    ASSERT_EQ(sizes.i_1_3, 3);
    // 3 * (2 * L - 1).
    ASSERT_EQ(sizes.i_1_4, 21);
    // (M_l - 1) * log2(N_PSK).
    ASSERT_EQ(sizes.i_2_1[0], 21);
    ASSERT_EQ(sizes.i_2_1[1], 21);
    ASSERT_EQ(sizes.i_2_2[0], 0);
    ASSERT_EQ(sizes.i_2_2[1], 0);
  }

  // Same configuration with subband amplitude reporting, where K^(2) is six for L = 4.
  {
    pmi_codebook_typeII codebook = {
        pmi_codebook_single_panel_config::four_two, 4, pmi_codebook_typeII_phase_size::psk8, true};

    pmi_typeII_param_sizes sizes = get_pmi_sizes_typeII(codebook, {8, 4});

    // (min(M_l, K2) - 1) * log2(N_PSK) + 2 * (M_l - min(M_l, K2)).
    ASSERT_EQ(sizes.i_2_1[0], 5 * 3 + 2 * 2);
    ASSERT_EQ(sizes.i_2_1[1], 3 * 3);
    // min(M_l, K2) - 1.
    ASSERT_EQ(sizes.i_2_2[0], 5);
    ASSERT_EQ(sizes.i_2_2[1], 3);
  }

  // Four CSI-RS ports with (N1, N2) = (2, 1), hence (O1, O2) = (4, 1) and L = 2. The beam group selection is not
  // reported, since there is a single possible combination.
  {
    pmi_codebook_typeII codebook = {
        pmi_codebook_single_panel_config::two_one, 2, pmi_codebook_typeII_phase_size::qpsk, false};

    pmi_typeII_param_sizes sizes = get_pmi_sizes_typeII(codebook, {3});

    ASSERT_EQ(sizes.i_1_1, 2);
    ASSERT_EQ(sizes.i_1_2, 0);
    ASSERT_EQ(sizes.i_1_3, 2);
    ASSERT_EQ(sizes.i_1_4, 9);
    ASSERT_EQ(sizes.i_2_1[0], 4);
    ASSERT_EQ(sizes.i_2_2[0], 0);
  }

  // Thirty-two CSI-RS ports with (N1, N2) = (4, 4) and L = 4, which gives the largest beam group selection field.
  {
    pmi_codebook_typeII codebook = {
        pmi_codebook_single_panel_config::four_four, 4, pmi_codebook_typeII_phase_size::psk8, false};

    pmi_typeII_param_sizes sizes = get_pmi_sizes_typeII(codebook, {});

    // ceil(log2(C(16, 4))) = ceil(log2(1820)).
    ASSERT_EQ(sizes.i_1_2, 11);
  }
}

} // namespace
