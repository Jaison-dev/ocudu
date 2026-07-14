// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#include "ocudu/ran/beamforming/beamforming_helpers.h"
#include <ocudu/ran/beamforming/beam_identifier_helpers.h>
#include <ocudu/ran/precoding/precoding_codebook_helpers.h>

using namespace ocudu;

void ocudu::get_beams_from_pmi(span<beam_identifier> beams, precoding_matrix_indicator pmi, unsigned nof_layers)
{
  [[maybe_unused]] unsigned nof_beams = get_nof_beams_from_nof_layers(nof_layers);
  ocudu_assert(
      nof_beams == beams.size(),
      "The size of the beam list (i.e., {}) does not match the number of beams for the number of layers (i.e., {}).",
      beams.size(),
      nof_beams);

  // Get the Type-1 Single-Panel Precoding Matrix Indicator.
  const auto* type1_sp_pmi = std::get_if<pmi_typeI_single_panel>(&pmi);
  ocudu_assert(type1_sp_pmi != nullptr, "Only Type-1 Single-Panel codebook is supported for beamforming");

  // Get the panel information.
  const pmi_codebook_single_panel_info& info = get_single_panel_info(type1_sp_pmi->panel_config.n1_n2);

  // Number of beams in the horizontal dimension.
  unsigned n1o1 = info.n1 * info.o1;
  // Number of beams in the vertical dimension.
  unsigned n2o2 = info.n2 * info.o2;

  // Extract the PMI attributes describing the allocated beams.
  unsigned i_1_1 = type1_sp_pmi->i_1_1;
  unsigned i_1_3 = type1_sp_pmi->i_1_3.value_or(0);
  unsigned i_1_2 = type1_sp_pmi->i_1_2.value_or(0);

  // The i_1_3 PMI parameter describes the beam offset between layers - if undefined, the same beam is used. For one or
  // two layers, a single beam can be used. For more than two layers, two beams are required.
  [[maybe_unused]] bool more_than_one_beam = type1_sp_pmi->i_1_3.has_value();
  ocudu_assert((nof_layers <= 2) || (more_than_one_beam), "For more than two layers, the parameter i_1_3 is required.");

  // Beam offset between layers in the horizontal dimension.
  unsigned k1 = 0;
  // Beam offset between layers in the vertical dimension.
  unsigned k2 = 0;

  // Get the values of the beam offset depending on i_1_3 and the number of layers.
  if (nof_layers == 2) {
    std::tie(k1, k2) = get_k1_and_k2_2_layers(info, i_1_3);
  } else if (nof_layers > 2) {
    std::tie(k1, k2) = get_k1_and_k2_3_4_layers(info, i_1_3);
  }

  // Get the antenna topology from the Type-1 Single-Panel configuration.
  antenna_topology topology = to_antenna_topology(type1_sp_pmi->panel_config.n1_n2);

  for (unsigned i_layer = 0; i_layer != nof_layers; ++i_layer) {
    unsigned i_beam    = i_layer % 2;
    unsigned beam_dim1 = (i_1_1 + i_beam * k1) % n1o1;
    unsigned beam_dim2 = (i_1_2 + i_beam * k2) % n2o2;

    // Add the beam for both polarizations.
    beams[2 * i_layer]     = get_beam_id(topology, 0, 0, beam_dim1, beam_dim2);
    beams[2 * i_layer + 1] = get_beam_id(topology, 0, 1, beam_dim1, beam_dim2);
  }
}
