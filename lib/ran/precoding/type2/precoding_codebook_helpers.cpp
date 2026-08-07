// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#include "ocudu/ran/precoding/precoding_codebook_helpers.h"
#include "ocudu/adt/to_array.h"
#include "ocudu/support/math/math_utils.h"
#include "ocudu/support/ocudu_assert.h"
#include <algorithm>
#include <array>
#include <cmath>

using namespace ocudu;

/// Wideband amplitude coefficients \f$p^{(1)}\f$ indexed by \f$k^{(1)}\f$, as per TS38.214 Table 5.2.2.2.3-2.
static const auto typeII_wideband_amplitudes = to_array<float>({0.0F,
                                                                std::sqrt(1.0F / 64),
                                                                std::sqrt(1.0F / 32),
                                                                std::sqrt(1.0F / 16),
                                                                std::sqrt(1.0F / 8),
                                                                std::sqrt(1.0F / 4),
                                                                std::sqrt(1.0F / 2),
                                                                1.0F});

/// Subband amplitude coefficients \f$p^{(2)}\f$ indexed by \f$k^{(2)}\f$, as per TS38.214 Table 5.2.2.2.3-3.
static const auto typeII_subband_amplitudes = to_array<float>({std::sqrt(1.0F / 2), 1.0F});

/// \brief Combinatorial coefficients \f$C(x, y)\f$ as per TS38.214 Table 5.2.2.2.3-1, indexed as [x][y-1].
///
/// The table is extended with the row \f$x = 16\f$, which is not needed by the beam group decoding algorithm but is
/// required for evaluating the number of beam group combinations \f$C(N_1N_2, L)\f$ for 32 CSI-RS antenna ports.
static constexpr std::array<std::array<unsigned, max_nof_typeII_beams>, 17> combinatorial_coefficient_table = {
    {{0, 0, 0, 0},
     {1, 0, 0, 0},
     {2, 1, 0, 0},
     {3, 3, 1, 0},
     {4, 6, 4, 1},
     {5, 10, 10, 5},
     {6, 15, 20, 15},
     {7, 21, 35, 35},
     {8, 28, 56, 70},
     {9, 36, 84, 126},
     {10, 45, 120, 210},
     {11, 55, 165, 330},
     {12, 66, 220, 495},
     {13, 78, 286, 715},
     {14, 91, 364, 1001},
     {15, 105, 455, 1365},
     {16, 120, 560, 1820}}};

/// Returns the combinatorial coefficient \f$C(x, y)\f$ from TS38.214 Table 5.2.2.2.3-1.
static unsigned combinatorial_coefficient(unsigned x, unsigned y)
{
  ocudu_assert((x < combinatorial_coefficient_table.size()) && (y >= 1) && (y <= max_nof_typeII_beams),
               "The combinatorial coefficient C({}, {}) is out of the table range.",
               x,
               y);
  return combinatorial_coefficient_table[x][y - 1];
}

pmi_typeII_beam_selection ocudu::get_typeII_beam_selection(unsigned i_1_1, unsigned o1, unsigned o2)
{
  ocudu_assert((o1 != 0) && (o2 != 0), "The oversampling factors must be non-zero.");

  // O2 is always a power of two, so extracting those subfields is equivalent to a plain division/modulo.
  unsigned q2 = i_1_1 % o2;
  unsigned q1 = i_1_1 / o2;

  ocudu_assert(q1 < o1, "The decoded beam selection q1={} is out of range (O1={}).", q1, o1);
  ocudu_assert(q2 < o2, "The decoded beam selection q2={} is out of range (O2={}).", q2, o2);

  return {q1, q2};
}

static_vector<pmi_typeII_beam_group, max_nof_typeII_beams>
ocudu::get_typeII_beam_groups(unsigned i_1_2, unsigned n1, unsigned n2, unsigned nof_beams)
{
  unsigned n1n2 = n1 * n2;

  ocudu_assert((nof_beams != 0) && (nof_beams <= max_nof_typeII_beams) && (nof_beams <= n1n2),
               "Invalid number of beams L={} for N1 * N2={}.",
               nof_beams,
               n1n2);

  // Greedy decode combinatorial index i_1_2. The search starts from the largest allowed value downwards. Each linear
  // position n^(i) is then split into its (n1, n2) indices.
  static_vector<pmi_typeII_beam_group, max_nof_typeII_beams> beam_groups;
  unsigned                                                   remaining = i_1_2;
  unsigned                                                   upper     = n1n2 - 1;
  for (unsigned i = 0; i != nof_beams; ++i) {
    unsigned x = upper;
    unsigned y = nof_beams - i;
    unsigned comb_coef;
    while ((comb_coef = combinatorial_coefficient(x, y)) > remaining) {
      --x;
    }
    remaining -= comb_coef;

    unsigned linear = n1n2 - 1 - x;
    beam_groups.push_back({linear % n1, linear / n1});
    upper = (x == 0) ? 0 : (x - 1);
  }

  return beam_groups;
}

float ocudu::get_typeII_wideband_amplitude(unsigned k1)
{
  ocudu_assert(k1 < typeII_wideband_amplitudes.size(),
               "The wideband amplitude index (i.e., {}) is out of range (i.e., {}).",
               k1,
               typeII_wideband_amplitudes.size());
  return typeII_wideband_amplitudes[k1];
}

float ocudu::get_typeII_subband_amplitude(unsigned k2)
{
  ocudu_assert(k2 < typeII_subband_amplitudes.size(),
               "The subband amplitude index (i.e., {}) is out of range (i.e., {}).",
               k2,
               typeII_subband_amplitudes.size());
  return typeII_subband_amplitudes[k2];
}

unsigned ocudu::get_typeII_nof_full_res_coefficients(unsigned nof_beams)
{
  ocudu_assert(
      (nof_beams >= 2) && (nof_beams <= max_nof_typeII_beams), "Invalid number of beams (i.e., {}).", nof_beams);
  return (nof_beams == max_nof_typeII_beams) ? 6 : 4;
}

unsigned ocudu::get_typeII_nof_nz_amplitudes_size(unsigned nof_beams)
{
  ocudu_assert(
      (nof_beams >= 2) && (nof_beams <= max_nof_typeII_beams), "Invalid number of beams (i.e., {}).", nof_beams);
  return log2_ceil(2 * nof_beams - 1);
}

static_vector<uint8_t, max_nof_typeII_coefficients>
ocudu::get_typeII_coefficient_strength_order(span<const uint8_t> wideband_amplitudes, unsigned strongest_coefficient)
{
  ocudu_assert(wideband_amplitudes.size() <= max_nof_typeII_coefficients,
               "The number of wideband amplitudes (i.e., {}) exceeds the maximum (i.e., {}).",
               wideband_amplitudes.size(),
               max_nof_typeII_coefficients);
  ocudu_assert(strongest_coefficient < wideband_amplitudes.size(),
               "The strongest coefficient index (i.e., {}) exceeds the number of coefficients (i.e., {}).",
               strongest_coefficient,
               wideband_amplitudes.size());

  // Gather the indices of the non-zero coefficients, excluding the strongest one.
  static_vector<uint8_t, max_nof_typeII_coefficients> result;
  for (unsigned i = 0, i_end = wideband_amplitudes.size(); i != i_end; ++i) {
    if ((i != strongest_coefficient) && (wideband_amplitudes[i] != 0)) {
      result.push_back(i);
    }
  }

  // Sort by decreasing wideband amplitude. The sort must be stable, so that coefficients with identical amplitudes
  // keep the increasing coefficient index order.
  std::stable_sort(result.begin(), result.end(), [&wideband_amplitudes](uint8_t left, uint8_t right) {
    return wideband_amplitudes[left] > wideband_amplitudes[right];
  });

  return result;
}

pmi_typeII_param_sizes ocudu::get_pmi_sizes_typeII(const pmi_codebook_typeII&      codebook,
                                                   const typeII_nof_nz_amplitudes& nof_nz_amplitudes)
{
  const pmi_codebook_single_panel_info& panel_info = get_single_panel_info(codebook.n1_n2);

  unsigned nof_beams        = codebook.nof_beams.value();
  unsigned nof_coefficients = 2 * nof_beams;
  unsigned nof_beam_groups  = panel_info.n1 * panel_info.n2;
  unsigned nof_phase_bits   = log2_ceil(static_cast<unsigned>(codebook.phase_alphabet_size));

  ocudu_assert(nof_beams <= nof_beam_groups,
               "The number of beams (i.e., {}) exceeds the number of beam groups (i.e., {}).",
               nof_beams,
               nof_beam_groups);
  ocudu_assert(nof_nz_amplitudes.size() <= max_nof_typeII_layers,
               "The number of layers (i.e., {}) exceeds the maximum (i.e., {}).",
               nof_nz_amplitudes.size(),
               max_nof_typeII_layers);

  pmi_typeII_param_sizes result;

  // Wideband information fields, common to all the reported layers.
  result.i_1_1 = log2_ceil(panel_info.o1 * panel_info.o2);
  result.i_1_2 = log2_ceil(combinatorial_coefficient(nof_beam_groups, nof_beams));
  result.i_1_3 = log2_ceil(nof_coefficients);
  result.i_1_4 = nof_typeII_wideband_amplitude_bits * (nof_coefficients - 1);

  // Coefficient fields, which depend on the number of non-zero wideband amplitudes reported for each layer.
  for (uint8_t nof_nz_amplitudes_layer : nof_nz_amplitudes) {
    ocudu_assert((nof_nz_amplitudes_layer >= 1) && (nof_nz_amplitudes_layer <= nof_coefficients),
                 "The number of non-zero wideband amplitudes (i.e., {}) is out of range [1, {}].",
                 nof_nz_amplitudes_layer,
                 nof_coefficients);

    if (!codebook.subband_amplitude) {
      // All the reported coefficients other than the strongest one carry a full resolution phase.
      result.i_2_1.push_back((nof_nz_amplitudes_layer - 1) * nof_phase_bits);
      result.i_2_2.push_back(0);
      continue;
    }

    // The strongest coefficients carry a full resolution phase and an amplitude, while the weakest non-zero
    // coefficients carry a QPSK phase.
    unsigned nof_full_res =
        std::min<unsigned>(nof_nz_amplitudes_layer, get_typeII_nof_full_res_coefficients(nof_beams));
    result.i_2_1.push_back((nof_full_res - 1) * nof_phase_bits +
                           nof_typeII_qpsk_phase_bits * (nof_nz_amplitudes_layer - nof_full_res));
    result.i_2_2.push_back(nof_full_res - 1);
  }

  return result;
}
