// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#include "prach_detector_generic_impl.h"
#include "prach_detector_generic_thresholds.h"
#include "ocudu/adt/interval.h"
#include "ocudu/ocuduvec/accumulate.h"
#include "ocudu/ocuduvec/add.h"
#include "ocudu/ocuduvec/compare.h"
#include "ocudu/ocuduvec/conversion.h"
#include "ocudu/ocuduvec/copy.h"
#include "ocudu/ocuduvec/dot_prod.h"
#include "ocudu/ocuduvec/modulus_square.h"
#include "ocudu/ocuduvec/prod.h"
#include "ocudu/ocuduvec/sc_prod.h"
#include "ocudu/ocuduvec/zero.h"
#include "ocudu/phy/upper/channel_processors/prach/prach_detector_phy_validator.h"
#include "ocudu/ran/prach/prach_cyclic_shifts.h"
#include "ocudu/ran/prach/prach_preamble_information.h"
#include "ocudu/support/math/math_utils.h"

using namespace ocudu;

error_type<std::string> prach_detector_validator_impl::is_valid(const prach_detector::configuration& config) const
{
  return validate_prach_detector_phy(config.format, config.ra_scs, config.zero_correlation_zone, config.nof_rx_ports);
}

prach_detector_generic_impl::prach_detector_generic_impl(std::unique_ptr<dft_processor>   idft_long_,
                                                         std::unique_ptr<dft_processor>   idft_short_,
                                                         std::unique_ptr<prach_generator> generator_,
                                                         float                            th_scaling) :
  threshold_scaling(th_scaling),
  mod_square_storage(),
  idft_long(std::move(idft_long_)),
  idft_short(std::move(idft_short_)),
  generator(std::move(generator_))
{
  static constexpr interval<unsigned, true> idft_long_sz_range(prach_constants::LONG_SEQUENCE_LENGTH, MAX_IDFT_SIZE);
  static constexpr interval<unsigned, true> idft_short_sz_range(prach_constants::SHORT_SEQUENCE_LENGTH, MAX_IDFT_SIZE);

  // Verify IDFT for long preambles.
  ocudu_assert(idft_long, "Invalid IDFT processor.");
  ocudu_assert(idft_long->get_direction() == dft_processor::direction::INVERSE, "Expected IDFT.");
  ocudu_assert(idft_long_sz_range.contains(idft_long->get_size()),
               "IDFT size for long preambles (i.e., {}) must be in range {}.",
               idft_long->get_size(),
               idft_long_sz_range);

  // Verify IDFT for short preambles.
  ocudu_assert(idft_short, "Invalid IDFT processor.");
  ocudu_assert(idft_short->get_direction() == dft_processor::direction::INVERSE, "Expected IDFT.");
  ocudu_assert(idft_short_sz_range.contains(idft_short->get_size()),
               "IDFT size for short preambles (i.e., {}) must be in range {}.",
               idft_short->get_size(),
               idft_long_sz_range);

  ocudu_assert(threshold_scaling >= 0,
               "The PRACH threshold scaling factor should be a nonnegative number, given {}.",
               threshold_scaling);
}

prach_detection_result prach_detector_generic_impl::detect(const prach_buffer& input, const configuration& config)
{
  ocudu_assert(config.start_preamble_index + config.nof_preamble_indices <= prach_constants::MAX_NUM_PREAMBLES,
               "The start preamble index (i.e., {}) and the number of preambles to detect (i.e., {}), exceed the "
               "maximum of 64.",
               config.start_preamble_index,
               config.nof_preamble_indices);

  // Get preamble information.
  prach_preamble_information preamble_info;
  if (is_long_preamble(config.format)) {
    preamble_info = get_prach_preamble_long_info(config.format);
  } else {
    preamble_info = get_prach_preamble_short_info(config.format, config.ra_scs, false);
  }

  // Create range of preambles to detect.
  interval<unsigned> preamble_indices(config.start_preamble_index,
                                      config.start_preamble_index + config.nof_preamble_indices);

  // Get cyclic shift.
  unsigned N_cs = prach_cyclic_shifts_get(config.ra_scs, config.restricted_set, config.zero_correlation_zone);
  ocudu_assert(N_cs != PRACH_CYCLIC_SHIFTS_RESERVED, "Reserved cyclic shift.");

  // Get sequence length.
  unsigned L_ra = prach_constants::LONG_SEQUENCE_LENGTH;
  if (is_short_preamble(config.format)) {
    L_ra = prach_constants::SHORT_SEQUENCE_LENGTH;
  }

  // Gets the number of preambles using the same root sequence (i.e., the number of cyclic shifts) and the total
  // number of root sequences needed.
  unsigned nof_shifts    = 1;
  unsigned nof_sequences = 64;
  if (N_cs != 0) {
    nof_shifts    = std::min(prach_constants::MAX_NUM_PREAMBLES, L_ra / N_cs);
    nof_sequences = divide_ceil(64, nof_shifts);
  }

  // Select IDFT processor.
  dft_processor& idft = is_long_preamble(config.format) ? *idft_long : *idft_short;

  // Get DFT size.
  unsigned dft_size = idft.get_size();

  // Deduce sampling rate.
  double sampling_rate_Hz = dft_size * ra_scs_to_Hz(preamble_info.scs);

  // Calculate cyclic prefix duration in seconds.
  double cp_duration = preamble_info.cp_length.to_seconds();

  // Calculate cyclic prefix duration in the same units as Ncs.
  auto cp_prach = static_cast<unsigned>(std::floor(cp_duration * L_ra * ra_scs_to_Hz(preamble_info.scs)));

  // Calculate the window width for each shift and convert it to the correlation sampling rate.
  // TODO(david): setting the maximum window width to be equal to the cyclic prefix (when N_cs is very large), may
  // possibly be too restrictive. Simulations show that the preamble can still be detected even if received with a delay
  // longer than the CP.
  unsigned window_width = std::min(N_cs, cp_prach);
  if (N_cs == 0) {
    window_width = cp_prach;
  }
  // When the window width is equal to the sequence length, reduce it slightly to avoid numerical issues. This happens
  // with PRACH Format C2 (for which cp_prach == L_ra) and N_cs == 0.
  if (window_width == L_ra) {
    window_width -= 20;
  }
  window_width = (window_width * dft_size) / L_ra - 2;

  // Select window margin and threshold.
  detail::threshold_params th_params;
  th_params.nof_rx_ports          = config.nof_rx_ports;
  th_params.scs                   = config.ra_scs;
  th_params.format                = config.format;
  th_params.zero_correlation_zone = config.zero_correlation_zone;

  // Get detector derived configuration.
  // float    threshold         - detection threshold;
  // bool     combine_symbols   - boolean flag specifying whether the symbols in the preamble are combined together
  //                              (thus ignoring CFO) or not;
  // unsigned window_margin     - number of samples in the detection window guard band.
  auto [threshold, combine_symbols, window_margin_default] = detail::get_threshold_and_margin(th_params);

  ocudu_assert((window_margin_default > 0) && (threshold > 0.0),
               "Window margin and threshold are not selected for the number of ports (i.e., {}) and the preamble "
               "format (i.e., {}).",
               config.nof_rx_ports,
               to_string(config.format));

  // Scale the threshold (scaling factor is 1 by default but it can be configured).
  threshold *= threshold_scaling;

  // Resize the window margin with respect to the iDFT size.
  window_margin_default = window_margin_default * dft_size / L_ra;

  // Calculate maximum delay.
  unsigned max_delay_samples = (N_cs == 0) ? cp_prach : std::min(std::max(N_cs, 1U) - 1U, cp_prach);
  max_delay_samples          = (max_delay_samples * dft_size) / L_ra;

  // Get number of symbols.
  unsigned nof_symbols = preamble_info.nof_symbols;

  unsigned i_td_occasion = 0;
  unsigned i_fd_occasion = 0;

  // Calculate RSSI.
  float rssi = 0.0F;
  for (unsigned i_port = 0; i_port != config.nof_rx_ports; ++i_port) {
    for (unsigned i_symbol = 0; i_symbol != nof_symbols; ++i_symbol) {
      rssi += ocuduvec::average_power(input.get_symbol(i_port, i_td_occasion, i_fd_occasion, i_symbol));
    }
  }
  rssi /= static_cast<float>(config.nof_rx_ports * nof_symbols);

  // Prepare results.
  prach_detection_result result;
  result.rssi_dB         = convert_power_to_dB(rssi);
  result.time_resolution = phy_time_unit::from_seconds(1.0 / sampling_rate_Hz);
  result.time_advance_max =
      phy_time_unit::from_seconds(static_cast<double>(max_delay_samples) * 0.8 / sampling_rate_Hz);
  result.preambles.clear();

  // Early stop if the RSSI is zero.
  if (!std::isnormal(rssi)) {
    return result;
  }

  // Get view of the IDFT input and zero it.
  span<cf_t> idft_input = idft.get_input();
  ocuduvec::zero(idft_input);

  for (unsigned i_sequence = 0; i_sequence != nof_sequences; ++i_sequence) {
    // Range of preambles to detect within this sequence.
    interval<unsigned> sequence_preambles(i_sequence * nof_shifts, (i_sequence + 1) * nof_shifts);

    // Skip sequence if it does not overlap with the preambles to detect.
    if (!preamble_indices.overlaps(sequence_preambles)) {
      continue;
    }

    // Prepare root sequence configuration.
    prach_generator::configuration generator_config;
    generator_config.format                = config.format;
    generator_config.root_sequence_index   = config.root_sequence_index;
    generator_config.preamble_index        = i_sequence * nof_shifts;
    generator_config.restricted_set        = config.restricted_set;
    generator_config.zero_correlation_zone = config.zero_correlation_zone;

    // Generate root sequence.
    span<const cf_t> root = generator->generate(generator_config);

    // Reserve memory for the LSEs.
    span<float> mod_square_global = span<float>(mod_square_global_storage).first(dft_size);

    // Iterate over all receive ports.
    for (unsigned i_port = 0; i_port != config.nof_rx_ports; ++i_port) {
      // Iterate all PRACH symbols if they are not combined, otherwise process only one PRACH symbol.
      for (unsigned i_symbol = 0, i_symbol_end = (combine_symbols) ? 1 : nof_symbols; i_symbol != i_symbol_end;
           ++i_symbol) {
        // Get a temporary destination for the symbol combination.
        span<cf_t> combined_symbols = span<cf_t>(combined_symbols_storage).first(L_ra);

        // Get view of the preamble.
        span<const cbf16_t> preamble = input.get_symbol(i_port, i_td_occasion, i_fd_occasion, i_symbol);

        // Copy the first PRACH symbol.
        ocuduvec::convert(combined_symbols, preamble);

        // Combine the rest of PRACH symbols.
        if (combine_symbols && (nof_symbols > 1)) {
          for (unsigned i_comb_symbol = 1; i_comb_symbol != nof_symbols; ++i_comb_symbol) {
            ocuduvec::add(combined_symbols,
                          combined_symbols,
                          input.get_symbol(i_port, i_td_occasion, i_fd_occasion, i_comb_symbol));
          }
        }

        // Multiply the preamble by the complex conjugate of the root sequence.
        std::array<cf_t, prach_constants::LONG_SEQUENCE_LENGTH> no_root_temp;
        span<cf_t>                                              no_root = span<cf_t>(no_root_temp).first(L_ra);
        ocuduvec::prod_conj(no_root, combined_symbols, root);

        // Prepare IDFT for correlation.
        ocuduvec::copy(idft_input.first(L_ra / 2 + 1), no_root.last(L_ra / 2 + 1));
        ocuduvec::copy(idft_input.last(L_ra / 2), no_root.first(L_ra / 2));

        // Perform IDFT.
        span<const cf_t> no_root_time_simple = idft.run();

        // Perform the modulus square of the correlation.
        span<float> mod_square = span<float>(mod_square_storage).first(dft_size);
        // The first time, we use the destination storage.
        if ((i_port == 0) && (i_symbol == 0)) {
          mod_square = span<float>(mod_square_global_storage).first(dft_size);
        }
        ocuduvec::modulus_square(mod_square, no_root_time_simple);

        // Normalize the signal: we divide by the DFT size to compensate for the inherent scaling of the DFT, and by
        // L_ra to compensate for the amplitude of the ZC sequence in the frequency domain (provided by
        // by the internal generator in the span "root").
        ocuduvec::sc_prod(mod_square, mod_square, 1.0F / static_cast<float>(dft_size * L_ra));

        // Accumulate the correlation across ports and symbols (we've already selected the right destination if i_port
        // and i_symbol are both zero).
        if ((i_port != 0) || (i_symbol != 0)) {
          ocuduvec::add(mod_square_global, mod_square_global, mod_square);
        }
      }
    }

    // Now, look for a preamble inside each NCS window.
    for (unsigned i_window = 0; i_window != nof_shifts; ++i_window) {
      // Calculate preamble index corresponding to this sequence and shift.
      unsigned preamble_index = i_sequence * nof_shifts + i_window;

      // Skip preamble if it is not contained within the preambles to detect.
      if (!preamble_indices.contains(preamble_index)) {
        continue;
      }

      // window_start corresponds to the ideal position of the current preamble, however, because of channel and delay,
      // we look for it in a window of size window_width, which is computed to be shorter than the NCS because a
      // preamble in the next window may cause undesired peaks and false alarms. The window is extended by window_margin
      // units to the left (before the start) when computing the reference noise level.
      unsigned window_start  = (dft_size - divide_ceil(N_cs * i_window * dft_size, L_ra)) % dft_size;
      unsigned window_margin = std::min(window_margin_default, window_width);

      // Calculate reference energy.
      unsigned reference_start = ((window_start + dft_size) - window_margin) % dft_size;
      unsigned reference_end   = reference_start + window_width + window_margin;
      float    reference       = ocuduvec::accumulate(
          mod_square_global.subspan(reference_start, std::min(reference_end, dft_size) - reference_start));
      if (reference_end > dft_size) {
        reference += ocuduvec::accumulate(mod_square_global.first(reference_end - dft_size));
      }

      // Select modulus square view for the window.
      span<float> window_mod_square = mod_square_global.subspan(window_start, window_width);

      // Find maximum.
      // unsigned delay  - index of the maximum mod square element
      // float    peak   - value of the maximum mod square element
      auto [delay, peak] = ocuduvec::max_element(window_mod_square);

      // We assume that the energy of the correlation is concentrated in lobe_width samples (the Sinc resulting from
      // taking the iDFT of the samples after matching the root sequence is very "tall", i.e. the main lobe is very
      // short, since L_ra is close to dft_size).
      unsigned lobe_width = 3;
      ocudu_assert(lobe_width < window_margin,
                   "PRACH: window width {} and lobe width {} are incompatible.",
                   window_width,
                   lobe_width);
      unsigned lobe_start = ((window_start + delay + dft_size) - lobe_width / 2) % dft_size;
      unsigned lobe_end   = lobe_start + lobe_width;
      float    lobe_energy =
          ocuduvec::accumulate(mod_square_global.subspan(lobe_start, std::min(lobe_end, dft_size) - lobe_start));
      if (lobe_end > dft_size) {
        lobe_energy += ocuduvec::accumulate(mod_square_global.first(lobe_end - dft_size));
      }

      unsigned reference_width        = window_width + window_margin + 1;
      float    correction_coefficient = static_cast<float>(reference_width) / lobe_width - 1.0F;
      float    metric                 = lobe_energy * correction_coefficient / (reference - lobe_energy);

      // Compare with the threshold.
      if (metric > threshold) {
        prach_detection_result::preamble_indication& info = result.preambles.emplace_back();
        info.preamble_index                               = preamble_index;
        info.time_advance = phy_time_unit::from_seconds(static_cast<double>(delay) / sampling_rate_Hz);
        // Normalize the detection metric with respect to the threshold.
        info.detection_metric = metric / threshold;

        // Compute preamble power.
        unsigned power_normalization = config.nof_rx_ports * L_ra * nof_symbols;
        if (combine_symbols) {
          power_normalization *= nof_symbols;
        }
        float preamble_power   = lobe_energy / static_cast<float>(power_normalization);
        info.preamble_power_dB = convert_power_to_dB(preamble_power);
      }
    }
  }

  return result;
}
