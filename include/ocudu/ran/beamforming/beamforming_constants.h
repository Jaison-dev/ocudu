// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#pragma once

#include "ocudu/ran/antenna_topology.h"

namespace ocudu {

/// Maximum number of possible beams, defined by the supported topology which produces the maximum number of beams.
static constexpr unsigned max_nof_beams = get_total_nof_beams(antenna_topology::single_panel_two_two);

/// Maximum number of layers per transmission supported by beamforming.
static constexpr unsigned max_nof_layers = 4;

/// Maximum number of beams per transmission, fixed by each transmission layer carrying two beams, one per polarization.
static constexpr unsigned max_nof_beams_per_transmission = 2 * max_nof_layers;

} // namespace ocudu
