// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#pragma once

#include "ocudu/adt/span.h"
#include "ocudu/cu_cp/cu_cp_configuration.h"
#include "ocudu/ocudulog/ocudulog.h"
#include "ocudu/ran/cu_cp_types.h"
#include "ocudu/ran/nr_cgi.h"
#include "ocudu/ran/pci.h"
#include <map>
#include <optional>

namespace ocudu::ocucp {

/// CU-CP-side managed object for a cell: operator intent plus its realization by a connected DU.
///
/// The intent half (\c admin_locked, \c barred) is owned by the CU-CP — declared in configuration and
/// mutated by operator commands — and outlives any DU connection. The realization half tracks whether (and
/// where) a connected DU currently serves the cell; it is filled at F1 setup and cleared when the DU is
/// removed. Operational state (served vs deactivated) intentionally stays in the DU configuration records:
/// the logical cell stores what the operator wants, not what the network currently does.
struct logical_cell {
  /// NR Cell Identity of the cell.
  nr_cell_identity nci;
  /// Administrative state: when locked, the CU-CP does not activate the cell.
  bool admin_locked = false;
  /// Intended MIB cellBarred state, applied via the TS 38.473 Cells to be Barred List whenever active.
  bool barred = false;
  /// Whether the cell was declared in configuration (as opposed to learned dynamically from a DU).
  bool declared = false;

  /// Whether a connected DU currently serves this cell.
  bool realized = false;
  /// Index of the realizing DU. Only valid when realized.
  cu_cp_du_index_t du_index = cu_cp_du_index_t::invalid;
  /// PCI reported by the realizing DU, if any.
  std::optional<pci_t> pci;
  /// Full CGI reported by the realizing DU. Only valid when realized.
  nr_cell_global_id_t cgi;
};

/// Registry of the CU-CP's logical cells, keyed by NR Cell Identity.
///
/// Declared cells are seeded from configuration at construction and exist before any DU connects. Cells
/// reported by DUs that were not declared are added dynamically with default (unlocked, unbarred) intent,
/// preserving the pre-logical-cell behaviour for undeclared deployments. Intent survives DU removal.
class logical_cell_manager
{
public:
  explicit logical_cell_manager(span<const cu_cp_logical_cell_config> declared_cells);

  /// Find the logical cell with the given NCI. Returns nullptr if unknown.
  logical_cell*       find_cell(nr_cell_identity nci);
  const logical_cell* find_cell(nr_cell_identity nci) const;

  /// \brief Realize a cell reported by a DU, creating a dynamic logical cell if it was not declared.
  /// \return The (created or updated) logical cell record.
  logical_cell& realize_cell(nr_cell_identity           nci,
                             cu_cp_du_index_t           du_index,
                             const nr_cell_global_id_t& cgi,
                             std::optional<pci_t>       pci);

  /// De-realize all cells realized by the given DU, keeping their operator intent.
  void derealize_du_cells(cu_cp_du_index_t du_index);

  /// Number of logical cells (declared and dynamic).
  size_t nof_cells() const { return cells.size(); }

  /// Apply \c fn to every logical cell.
  template <typename Fn>
  void for_each_cell(Fn&& fn)
  {
    for (auto& [nci, cell] : cells) {
      fn(cell);
    }
  }

private:
  std::map<nr_cell_identity, logical_cell> cells;

  ocudulog::basic_logger& logger;
};

} // namespace ocudu::ocucp
