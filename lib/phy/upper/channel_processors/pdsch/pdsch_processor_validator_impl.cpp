// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#include "pdsch_processor_validator_impl.h"
#include "ocudu/ran/dmrs/dmrs.h"

using namespace ocudu;

/// Checks that reserved elements do not collide with DM-RS.
static bool check_dmrs_and_reserved_collision(const pdsch_processor::pdu_t& config)
{
  // Create an OFDM symbol mask of all reserved elements to check it doesn't collide with the DM-RS one.
  symbol_slot_mask reserved_symbol_mask(config.dmrs_symbol_mask.size());
  for (const re_pattern& reserved_pattern : config.reserved.get_re_patterns()) {
    reserved_symbol_mask |= reserved_pattern.symbols;
  }
  reserved_symbol_mask &= config.dmrs_symbol_mask;

  return reserved_symbol_mask.any();
}

/// \brief Check if the given precoding configuration is valid for two codewords.
///
/// In a two-codeword transmission, each one is mapped to a different layer as per TS38.212 Table 7.3.1.3-1. E.g., in a
/// five-layer transmission, the first codeword is mapped to layers 0...1 and the second codeword to layers 2...4. In
/// addition, for contention-free mapping, each codeword must be mapped to a different set of resource grid ports. Under
/// this layout, the precoding must follow a structure such that the upper-left diagonal subset of coefficients is
/// associated to the first codeword (columns 0...L0, rows 0...P/2) and the lower-right diagonal for the second codeword
/// (columns L0...L1, rows P/2...P-1).
static bool is_precoding_valid_for_two_codewords(const precoding_configuration& precoding)
{
  // Number of layers from the precoding.
  unsigned nof_layers = precoding.get_nof_layers();
  // Number of ports from the precoding.
  unsigned nof_ports = precoding.get_nof_ports();

  // If the number of layers is less than four, only one codeword is transmitted.
  if (nof_layers <= 4) {
    return false;
  }

  // For two codewords, the number of ports must be at least eight to allow more than four layers.
  if (nof_ports < 8) {
    return false;
  }

  // Number of layers for the first codeword as per TS38.211 Table 7.3.1.3-1.
  unsigned nof_layers_cw0 = nof_layers / 2;

  // Half the number of ports.
  unsigned nof_half_ports = nof_ports / 2;

  // Floating point error tolerance to compare against zero.
  static constexpr float floating_tolerance = 1e-6;
  auto                   is_cf_zero         = [](cf_t value) { return std::abs(value) < floating_tolerance; };

  // Check the upper-left diagonal subset of coefficients for the first codeword.
  for (unsigned i_layer = 0; i_layer != nof_layers; ++i_layer) {
    for (unsigned i_port = 0; i_port != nof_ports; ++i_port) {
      // Extract the precoding coefficient for that layer-port combination.
      cf_t coeff = precoding.get_coefficient(i_layer, i_port, 0);

      bool is_upper_left  = (i_port < nof_half_ports) && (i_layer < nof_layers_cw0);
      bool is_lower_right = (i_port >= nof_half_ports) && (i_layer >= nof_layers_cw0);

      if (!is_upper_left && !is_lower_right && !is_cf_zero(coeff)) {
        return false;
      }
    }
  }

  return true;
}

error_type<std::string> pdsch_processor_validator_impl::is_valid(const pdsch_processor::pdu_t& pdu) const
{
  using namespace units::literals;

  unsigned         nof_symbols_slot = get_nsymb_per_slot(pdu.cp);
  dmrs_config_type dmrs_config      = pdu.dmrs;

  // The frequency allocation is not compatible with the BWP parameters.
  if (!pdu.freq_alloc.is_bwp_valid(pdu.bwp_start_rb, pdu.bwp_size_rb)) {
    return make_unexpected(
        fmt::format("Invalid BWP configuration, i.e., [{}, {}) for the given RB allocation, i.e., {}.",
                    pdu.bwp_start_rb,
                    pdu.bwp_start_rb + pdu.bwp_size_rb,
                    pdu.freq_alloc));
  }

  // The size of the DM-RS symbol mask must coincide with the number of symbols in the slot.
  if (pdu.dmrs_symbol_mask.size() != nof_symbols_slot) {
    return make_unexpected(
        fmt::format("The DM-RS symbol mask size (i.e., {}) must be equal to the slot size (i.e., {}).",
                    pdu.dmrs_symbol_mask.size(),
                    nof_symbols_slot));
  }

  // The number of OFDM symbols carrying DM-RS must be greater than zero.
  if (pdu.dmrs_symbol_mask.none()) {
    return make_unexpected("The number of OFDM symbols carrying DM-RS must be greater than zero.");
  }

  // The index of the first OFDM symbol carrying DM-RS shall be equal to or greater than the first symbol allocated to
  // transmission.
  int first_dmrs_symbol_index = pdu.dmrs_symbol_mask.find_lowest(true);
  if (static_cast<unsigned>(first_dmrs_symbol_index) < pdu.start_symbol_index) {
    return make_unexpected(fmt::format("The index of the first OFDM symbol carrying DM-RS (i.e., {}) must be equal to "
                                       "or greater than the first symbol allocated to transmission (i.e., {}).",
                                       first_dmrs_symbol_index,
                                       pdu.start_symbol_index));
  }

  // The index of the last OFDM symbol carrying DM-RS shall not be larger than the last symbol allocated to
  // transmission.
  int last_dmrs_symbol_index = pdu.dmrs_symbol_mask.find_highest(true);
  if (static_cast<unsigned>(last_dmrs_symbol_index) >= (pdu.start_symbol_index + pdu.nof_symbols)) {
    return make_unexpected(fmt::format("The index of the last OFDM symbol carrying DM-RS (i.e., {}) must be less than "
                                       "or equal to the last symbol allocated to transmission (i.e., {}).",
                                       last_dmrs_symbol_index,
                                       (pdu.start_symbol_index + pdu.nof_symbols - 1)));
  }

  // None of the occupied symbols must exceed the slot size.
  if (nof_symbols_slot < (pdu.start_symbol_index + pdu.nof_symbols)) {
    return make_unexpected(fmt::format("The symbol allocation (i.e., [{}, {})) exceeds the slot size (i.e., {}).",
                                       pdu.start_symbol_index,
                                       pdu.start_symbol_index + pdu.nof_symbols,
                                       nof_symbols_slot));
  }

  // Only DM-RS Type 1 is supported.
  if (pdu.dmrs != dmrs_config_type::type1) {
    return make_unexpected("Only DM-RS Type 1 is currently supported.");
  }

  // The number of CDM groups without data must not exceed the maximum supported by the DM-RS type.
  if (pdu.nof_cdm_groups_without_data > get_max_nof_cdm_groups_without_data(dmrs_config)) {
    return make_unexpected(fmt::format(
        "The number of CDM groups without data (i.e., {}) must not exceed the maximum supported by the DM-RS "
        "type (i.e., {}).",
        pdu.nof_cdm_groups_without_data,
        get_max_nof_cdm_groups_without_data(dmrs_config)));
  }

  // Only contiguous allocation is currently supported.
  if (!pdu.freq_alloc.is_vrb_mask_contiguous()) {
    return make_unexpected("Only contiguous VRB mask allocation is currently supported.");
  }

  // The maximum number of codewords per transmission is two.
  if (pdu.codewords.size() > 2) {
    return make_unexpected("The maximum number of codewords per transmission is two.");
  }

  // The limited buffer for rate matching size must not be zero.
  if (pdu.tbs_lbrm == 0_bytes) {
    return make_unexpected("Invalid LBRM size (0 bytes).");
  }

  // Make sure the DM-RS and the reserved resource elements do not collide.
  if (check_dmrs_and_reserved_collision(pdu)) {
    return make_unexpected("Reserved REs collide with DM-RS.");
  }

  // Check that the given precoding configuration is valid for two codewords if applicable.
  if (pdu.codewords.size() > 1) {
    ocudu_assert(pdu.precoding.get_nof_layers() > 4,
                 "For two codewords, the number of layers must be higher than four.");
    ocudu_assert(pdu.precoding.get_nof_ports() >= 8,
                 "For two codewords, the number of ports must be higher than or equal to eight.");

    if (!is_precoding_valid_for_two_codewords(pdu.precoding)) {
      ocudu_assertion_failure("The precoding configuration is invalid for two codewords.");
    }
  }

  return default_success_t();
}
