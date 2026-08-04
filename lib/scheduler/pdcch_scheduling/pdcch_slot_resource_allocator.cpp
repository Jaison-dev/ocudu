// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#include "pdcch_slot_resource_allocator.h"
#include "../cell/resource_grid.h"
#include "../support/pdcch/pdcch_mapping.h"
#include "ocudu/ran/pdcch/cce_to_prb_mapping.h"

using namespace ocudu;

/// Maximum number of CCE-position permutations of previously placed PDCCHs that are tried to fit a new PDCCH. Bounds
/// the rearrangement backtracking so it cannot blow up when the CORESET is congested.
static constexpr unsigned MAX_NOF_DFS_ITERATIONS = 64;

pdcch_slot_allocator::pdcch_slot_allocator()
{
  dfs_tree.reserve(MAX_DL_PDCCH_PDUS_PER_SLOT + MAX_UL_PDCCH_PDUS_PER_SLOT);
  saved_dfs_tree.reserve(MAX_DL_PDCCH_PDUS_PER_SLOT + MAX_UL_PDCCH_PDUS_PER_SLOT);
  unallocatable_positions.reserve(MAX_NOF_CORESETS_PER_BWP);
}

bounded_bitset<pdcch_slot_allocator::MAX_NOF_CORESET_CCES>&
pdcch_slot_allocator::get_unallocatable_positions(const sched_coreset_config& cs_cfg, aggregation_level aggr_lvl)
{
  const size_t cs_idx = static_cast<size_t>(cs_cfg.id());
  if (cs_idx >= unallocatable_positions.size()) {
    unallocatable_positions.resize(cs_idx + 1);
  }
  unallocatable_positions_per_al& per_al = unallocatable_positions[cs_idx];

  // Size each aggregation level's bitset to this CORESET's number of CCEs on its first use (gap entries created while
  // growing the vector are left empty and sized when their own CORESET is accessed).
  const unsigned nof_cces = cs_cfg.cfg().get_nof_cces();
  if (per_al[0].size() != nof_cces) {
    for (auto& bitset : per_al) {
      bitset.resize(nof_cces);
    }
  }
  return per_al[to_aggregation_level_index(aggr_lvl)];
}

pdcch_slot_allocator::~pdcch_slot_allocator() {}

void pdcch_slot_allocator::clear()
{
  records.clear();
  dfs_tree.clear();
  saved_dfs_tree.clear();
  for (auto& per_cs : unallocatable_positions) {
    for (auto& bitset : per_cs) {
      bitset.reset();
    }
  }
}

bool pdcch_slot_allocator::alloc_pdcch(dci_context_information&          pdcch_ctx,
                                       cell_slot_resource_allocator&     slot_alloc,
                                       const sched_coreset_config&       cs_cfg,
                                       const search_space_configuration& ss_cfg,
                                       span<const pdcch_candidate_type>  ss_candidates)
{
  saved_dfs_tree.clear();

  // Create an DL Allocation Record.
  alloc_record record{};
  record.is_dl            = true;
  record.pdcch_ctx        = &pdcch_ctx;
  record.cs_cfg           = &cs_cfg;
  record.ss_cfg           = &ss_cfg;
  record.pdcch_candidates = ss_candidates;

  // Memoized set of candidate CCE positions that already proved unallocatable this slot for this (CORESET, AL).
  bounded_bitset<MAX_NOF_CORESET_CCES>& unalloc = get_unallocatable_positions(cs_cfg, pdcch_ctx.cces.aggr_lvl);

  // If every candidate position already failed this slot, the rearrangement search would fail again: skip it.
  bool all_unallocatable = not ss_candidates.empty();
  for (uint8_t ncce : ss_candidates) {
    if (not unalloc.test(ncce)) {
      all_unallocatable = false;
      break;
    }
  }
  if (all_unallocatable) {
    return false;
  }

  // Try to allocate PDCCH for one of the possible CCE positions. If this operation fails, retry it, but using a
  // different permutation of past grant CCE positions.
  // Note: The rearrangement search is bounded. With an accurate resource grid, the DFS would otherwise explore the
  // full permutation space of the previously placed PDCCHs, which becomes prohibitively expensive (and breaks the
  // scheduler real-time deadline) when the CORESET is congested with many grants.
  unsigned nof_dfs_iterations = 0;
  do {
    if (alloc_dfs_node(slot_alloc, record, 0)) {
      // Set CCE start index.
      record.pdcch_ctx->cces.ncce = dfs_tree.back().ncce;
      // DCI record was successfully allocated.
      records.push_back(record);
      // If the previous branches of the DFS changed in order for this new PDCCH to be allocated, update previous
      // PDCCH ncces
      if (not saved_dfs_tree.empty()) {
        for (unsigned i = 0; i != dfs_tree.size() - 1; ++i) {
          records[dfs_tree[i].record_index].pdcch_ctx->cces.ncce = dfs_tree[i].ncce;
        }
      }
      return true;
    }
    if (saved_dfs_tree.empty()) {
      saved_dfs_tree = dfs_tree;
    }
  } while (++nof_dfs_iterations < MAX_NOF_DFS_ITERATIONS and get_next_dfs(slot_alloc));

  // Revert to the state before this allocation was attempted. Clear whatever the in-progress DFS currently reserves on
  // the grid, then restore the saved allocation's reservations. (When get_next_dfs exhausted all permutations, dfs_tree
  // is already empty and the first loop is a no-op.)
  for (const tree_node& node : dfs_tree) {
    deallocate_cce(slot_alloc, records[node.record_index], node.dci_iter_index);
  }
  dfs_tree.swap(saved_dfs_tree);
  for (const tree_node& node : dfs_tree) {
    allocate_cce(slot_alloc, records[node.record_index], node.dci_iter_index);
  }

  // Memoize that none of the candidate positions could be allocated, so future attempts at this (CORESET, AL) skip
  // the rearrangement search.
  for (uint8_t ncce : ss_candidates) {
    unalloc.set(ncce);
  }

  return false;
}

bool pdcch_slot_allocator::cancel_last_pdcch(cell_slot_resource_allocator& slot_alloc)
{
  if (records.empty()) {
    return false;
  }
  auto& last_rec = records.back();

  if (not slot_alloc.result.dl.dl_pdcchs.empty() and last_rec.pdcch_ctx == &slot_alloc.result.dl.dl_pdcchs.back().ctx) {
    slot_alloc.result.dl.dl_pdcchs.pop_back();
  } else if (not slot_alloc.result.dl.ul_pdcchs.empty() and
             last_rec.pdcch_ctx == &slot_alloc.result.dl.ul_pdcchs.back().ctx) {
    slot_alloc.result.dl.ul_pdcchs.pop_back();
  } else {
    return false;
  }

  // Clear allocation on resource grid.
  const sched_coreset_config& cs_cfg   = *last_rec.cs_cfg;
  const crb_index_list_span pdcch_crbs = cs_cfg.candidate_crbs(dfs_tree.back().ncce, last_rec.pdcch_ctx->cces.aggr_lvl);
  ofdm_symbol_range         symbols{0, (uint8_t)cs_cfg.cfg().duration()};
  slot_alloc.dl_res_grid.clear(last_rec.pdcch_ctx->bwp_cfg->scs, symbols, pdcch_crbs);

  dfs_tree.pop_back();
  records.pop_back();

  // Freeing CCEs may make previously unallocatable positions fit again: invalidate the memoized set.
  for (auto& per_cs : unallocatable_positions) {
    for (auto& bitset : per_cs) {
      bitset.reset();
    }
  }

  return true;
}

bool pdcch_slot_allocator::alloc_dfs_node(cell_slot_resource_allocator& slot_alloc,
                                          const alloc_record&           record,
                                          unsigned                      dci_iter_index)
{
  // Get CCE location table, i.e. the current node possible leaves.
  span<const uint8_t> cce_locs = record.pdcch_candidates;
  if (dci_iter_index >= cce_locs.size()) {
    // All possible CCE position leaves have been attempted. Early return.
    return false;
  }

  // Create new tree leave.
  tree_node node{};
  node.dci_iter_index = dci_iter_index;
  node.record_index   = dfs_tree.size();

  // Find in the list of possible CCEs, a CCE that does not cause PDCCH collisions.
  for (; node.dci_iter_index < cce_locs.size(); ++node.dci_iter_index) {
    node.ncce = cce_locs[node.dci_iter_index];

    // Attempt to allocate PDCCH with provided CCE position.
    if (not allocate_cce(slot_alloc, record, node.dci_iter_index)) {
      continue;
    }

    // Allocation successful. Add node to tree.
    dfs_tree.push_back(node);
    return true;
  }
  return false;
}

bool pdcch_slot_allocator::get_next_dfs(cell_slot_resource_allocator& slot_alloc)
{
  do {
    if (dfs_tree.empty()) {
      // If we reach root, the allocation failed.
      return false;
    }
    // Attempt to re-add last tree node, but with a higher leaf index. Clear its grid reservation first, so the grid
    // keeps matching the live DFS tree.
    uint32_t start_child_idx = dfs_tree.back().dci_iter_index + 1;
    deallocate_cce(slot_alloc, records[dfs_tree.back().record_index], dfs_tree.back().dci_iter_index);
    dfs_tree.pop_back();
    while (dfs_tree.size() < records.size() and alloc_dfs_node(slot_alloc, records[dfs_tree.size()], start_child_idx)) {
      start_child_idx = 0;
    }
  } while (dfs_tree.size() < records.size());

  // Finished computation of next DFS node.
  return true;
}

bool pdcch_slot_allocator::allocate_cce(cell_slot_resource_allocator& slot_alloc,
                                        const alloc_record&           record,
                                        unsigned                      dci_iter_index)
{
  const bwp_configuration&     bwp_cfg = *record.pdcch_ctx->bwp_cfg;
  const coreset_configuration& cs_cfg  = *record.pdcch_ctx->coreset_cfg;
  const crb_index_list_span    pdcch_crbs =
      record.cs_cfg->candidate_crbs(record.pdcch_candidates[dci_iter_index], record.pdcch_ctx->cces.aggr_lvl);
  ocudu_sanity_check(pdcch_crbs.size() > 0, "PDCCH candidate CRB list is empty");
  grant_info grant;
  grant.scs = bwp_cfg.scs;

  // Check the current CCE position collides with an existing one.
  ofdm_symbol_range symbols{0, (uint8_t)cs_cfg.duration()};
  if (slot_alloc.dl_res_grid.collides(record.pdcch_ctx->bwp_cfg->scs, symbols, pdcch_crbs)) {
    // Collision detected. Try another CCE position.
    return false;
  }

  // Allocation successful.
  slot_alloc.dl_res_grid.fill(record.pdcch_ctx->bwp_cfg->scs, symbols, pdcch_crbs);

  return true;
}

void pdcch_slot_allocator::deallocate_cce(cell_slot_resource_allocator& slot_alloc,
                                          const alloc_record&           record,
                                          unsigned                      dci_iter_index)
{
  const coreset_configuration& cs_cfg = *record.pdcch_ctx->coreset_cfg;
  const crb_index_list_span    pdcch_crbs =
      record.cs_cfg->candidate_crbs(record.pdcch_candidates[dci_iter_index], record.pdcch_ctx->cces.aggr_lvl);
  const ofdm_symbol_range symbols{0, (uint8_t)cs_cfg.duration()};
  slot_alloc.dl_res_grid.clear(record.pdcch_ctx->bwp_cfg->scs, symbols, pdcch_crbs);
}
