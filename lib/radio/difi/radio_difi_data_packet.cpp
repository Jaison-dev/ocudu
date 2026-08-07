// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI

#include "radio_difi_data_packet.h"
#include <arpa/inet.h>
#include <cstring>

using namespace ocudu;

/// Header template: type=0x1 (IF data), class-id present, POSIX timestamp mode.
static constexpr uint32_t DATA_STATIC_BITS = 0x18e00000U;
/// DIFI Organizational Unique Identifier — written into the class ID field so
/// Wireshark's DIFI dissector can identify data packets by the same OUI used
/// in context packets.
static constexpr uint64_t DATA_CLASS_ID = (static_cast<uint64_t>(0x6a621eU) << 32) | 0U;

// ---- Big-endian packing helpers ---------------------------------------------

static inline void pack_u32(uint8_t* dst, uint32_t v)
{
  v = htonl(v);
  std::memcpy(dst, &v, 4);
}

static inline void pack_u64(uint8_t* dst, uint64_t v)
{
  pack_u32(dst, static_cast<uint32_t>(v >> 32));
  pack_u32(dst + 4, static_cast<uint32_t>(v & 0xFFFFFFFFU));
}

/// Number of picoseconds in one second — the DIFI fractional timestamp unit.
static constexpr uint64_t PICO_PER_SEC = 1000000000000ULL;

// ---- Public API -------------------------------------------------------------

void ocudu::difi_ticks_to_time(uint64_t ticks, double sample_rate_Hz, uint32_t& full_secs, uint64_t& frac_ps)
{
  if (sample_rate_Hz <= 0.0) {
    full_secs = 0;
    frac_ps   = 0;
    return;
  }

  const uint64_t srate = static_cast<uint64_t>(sample_rate_Hz);
  full_secs            = static_cast<uint32_t>(ticks / srate);
  const uint64_t rem   = ticks % srate;

  // frac_ps = rem * PICO_PER_SEC / srate, split into quotient and remainder of srate because a direct
  // multiplication reaches 1e20, beyond the range of uint64_t. Exact, since
  // rem * PICO_PER_SEC == rem * q * srate + rem * r.
  const uint64_t q = PICO_PER_SEC / srate;
  const uint64_t r = PICO_PER_SEC % srate;
  frac_ps          = rem * q + (rem * r) / srate;
}

uint64_t ocudu::difi_time_to_ticks(uint32_t full_secs, uint64_t frac_ps, double sample_rate_Hz)
{
  if (sample_rate_Hz <= 0.0) {
    return 0;
  }

  // Whole seconds are exact integers; only the sub-second quotient goes through floating point, and it
  // never exceeds the sample rate. Rounding rather than truncating makes difi_ticks_to_time() round-trip
  // to the same tick, since a one-tick error would look like a lost sample.
  const double frac_ticks = static_cast<double>(frac_ps) * sample_rate_Hz / static_cast<double>(PICO_PER_SEC);

  return static_cast<uint64_t>(full_secs) * static_cast<uint64_t>(sample_rate_Hz) +
         static_cast<uint64_t>(frac_ticks + 0.5);
}

size_t ocudu::difi_data_packet_size(unsigned bit_depth, unsigned nof_samples)
{
  const size_t payload_bytes = (bit_depth == 8) ? nof_samples * 2UL : nof_samples * 4UL;
  // Pad to 4-byte (32-bit word) boundary.
  const size_t payload_padded = (payload_bytes + 3U) & ~3UL;
  return DIFI_DATA_HEADER_SIZE + payload_padded;
}

size_t ocudu::build_difi_data_packet(uint8_t* buf, const difi_data_packet_params& p, span<const ci16_t> samples)
{
  const size_t total_bytes = difi_data_packet_size(p.bit_depth, samples.size());
  const size_t total_words = total_bytes / 4;

  // Zero the entire buffer so any padding bytes are already clean.
  std::memset(buf, 0, total_bytes);

  // Offset 0: header word — static bits | pkt_n in bits[19:16] | size in words.
  const uint32_t header =
      DATA_STATIC_BITS | (static_cast<uint32_t>(p.pkt_n & 0xFU) << 16) | static_cast<uint32_t>(total_words);
  pack_u32(buf + 0, header);

  // Offset 4: stream ID.
  pack_u32(buf + 4, p.stream_id);

  // Offset 8: class ID — DIFI OUI (0x6a621e) in upper 32-bit word, device class in lower.
  pack_u64(buf + 8, DATA_CLASS_ID);

  // Offset 16: timestamp — full seconds.
  pack_u32(buf + 16, p.full_secs);

  // Offset 20: timestamp — fractional picoseconds (8 bytes).
  pack_u64(buf + 20, p.frac_ps);

  // Offset 28: IQ payload, in host byte order while every metadata field above is big endian. That
  // asymmetry is the DIFI convention: the Consortium's certification transmitter and gr-difi both
  // serialise the payload natively while byte-swapping the header.
  uint8_t* dst = buf + DIFI_DATA_HEADER_SIZE;

  if (p.bit_depth == 16) {
    for (const ci16_t& s : samples) {
      const int16_t re = s.real();
      const int16_t im = s.imag();
      std::memcpy(dst, &re, 2);
      dst += 2;
      std::memcpy(dst, &im, 2);
      dst += 2;
    }
  } else {
    // 8-bit: upper byte of each int16 component is the int8 sample value.
    for (const ci16_t& s : samples) {
      *dst++ = static_cast<uint8_t>(static_cast<int8_t>(s.real() >> 8));
      *dst++ = static_cast<uint8_t>(static_cast<int8_t>(s.imag() >> 8));
    }
    // Padding bytes are already zero from memset above.
  }

  return total_bytes;
}
