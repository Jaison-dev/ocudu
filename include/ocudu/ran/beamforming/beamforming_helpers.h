// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#pragma once

#include "ocudu/adt/span.h"
#include "ocudu/ran/beamforming/beam_identifier.h"
#include "ocudu/ran/precoding/precoding_matrix_indicator.h"

namespace ocudu {

/// Get the number of beams given the number of transmission layers - one beam per polarization per layer.
constexpr unsigned get_nof_beams_from_nof_layers(unsigned nof_layers)
{
  return 2 * nof_layers;
}

/// \brief Get the list of beams described by a Precoding Matrix Indicator for a given number of layers.
///
/// \param[out] beams      List of beams identifiers.
/// \param[in]  pmi        Precoding matrix Indicator (PMI).
/// \param[in]  nof_layers Number of transmission layers.
/// \remark An assertion is triggered if the beam list size does not match \c get_nof_beams_from_nof_layers or if the
///         PMI is invalid for the given number of layers.
void get_beams_from_pmi(span<beam_identifier> beams, precoding_matrix_indicator pmi, unsigned nof_layers);

} // namespace ocudu
