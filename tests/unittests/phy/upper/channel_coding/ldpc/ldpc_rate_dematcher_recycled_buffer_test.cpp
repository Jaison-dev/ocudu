// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

/// \file
/// \brief Tests LDPC rate dematching into a recycled soft-bit buffer.
///
/// On a new transmission, the rate dematcher must overwrite or zero every position of the output buffer so that soft
/// bits of a previous transmission cannot leak into the decoder.

#include "ocudu/ocuduvec/bit.h"
#include "ocudu/phy/upper/channel_coding/channel_coding_factories.h"
#include "ocudu/phy/upper/channel_coding/ldpc/ldpc_decoder.h"
#include "ocudu/phy/upper/channel_coding/ldpc/ldpc_encoder.h"
#include "ocudu/phy/upper/channel_coding/ldpc/ldpc_encoder_buffer.h"
#include "ocudu/phy/upper/channel_coding/ldpc/ldpc_segmenter_buffer.h"
#include <gtest/gtest.h>
#include <random>

using namespace ocudu;
using namespace ocudu::ldpc;

static std::mt19937                           rgen(12345);
static std::uniform_int_distribution<uint8_t> byte_gen(0, 255);

// Fixed log-likelihood ratio amplitude representing an ideal channel.
static constexpr log_likelihood_ratio LLRS_AMPL = 10;

namespace {

struct test_parameters {
  std::string implementation;
  /// Transport block size in bytes.
  unsigned tbs_bytes;
  /// Rate-matched codeblock length (\f$E\f$).
  unsigned rm_length;
  /// Limited buffer rate matching length (\f$N_{ref}\f$), zero for unlimited.
  unsigned nref;
  /// Redundancy version.
  unsigned rv;
};

std::ostream& operator<<(std::ostream& os, const test_parameters& tp)
{
  return os << fmt::format(
             "{}, TBS={}, E={}, Nref={}, rv={}", tp.implementation, tp.tbs_bytes, tp.rm_length, tp.nref, tp.rv);
}

class LDPCRateDematcherRecycledBufferFixture : public ::testing::TestWithParam<test_parameters>
{
protected:
  void SetUp() override
  {
    const std::string& impl = GetParam().implementation;

    segmenter_tx = create_ldpc_segmenter_tx_factory_sw(create_crc_calculator_factory_sw("auto"))->create();
    ASSERT_NE(segmenter_tx, nullptr);
    segmenter_rx = create_ldpc_segmenter_rx_factory_sw()->create();
    ASSERT_NE(segmenter_rx, nullptr);
    encoder = create_ldpc_encoder_factory_sw("auto")->create();
    ASSERT_NE(encoder, nullptr);
    rate_matcher = create_ldpc_rate_matcher_factory_sw()->create();
    ASSERT_NE(rate_matcher, nullptr);
    rate_dematcher = create_ldpc_rate_dematcher_factory_sw(impl)->create();
    ASSERT_NE(rate_dematcher, nullptr);
    decoder = create_ldpc_decoder_factory_sw(impl, {.force_decoding = false, .early_stop_syndrome = false})->create();
    ASSERT_NE(decoder, nullptr);
  }

  // Generates a random single-codeblock transmission and returns the received rate-matched LLRs with metadata.
  void transmit(std::vector<log_likelihood_ratio>& llrs,
                codeblock_metadata&                cb_meta,
                dynamic_bit_buffer&                message_packed,
                const segmenter_config&            cfg_seg,
                span<const uint8_t>                transport_block)
  {
    const ldpc_segmenter_buffer& segment_buffer = segmenter_tx->new_transmission(cfg_seg);
    ASSERT_EQ(segment_buffer.get_nof_codeblocks(), 1U);

    codeblock_metadata metadata = segment_buffer.get_cb_metadata(0);

    message_packed.resize(segment_buffer.get_segment_length().value());
    segment_buffer.read_codeblock(message_packed, transport_block, 0);

    ldpc_encoder::configuration cfg_enc = {.base_graph   = metadata.tb_common.base_graph,
                                           .lifting_size = metadata.tb_common.lifting_size};
    const ldpc_encoder_buffer&  enc_buf = encoder->encode(message_packed, cfg_enc);

    unsigned           rm_length = segment_buffer.get_rm_length(0);
    dynamic_bit_buffer rm_packed(rm_length);
    rate_matcher->rate_match(rm_packed, enc_buf, metadata);

    // Ideal channel: BPSK LLRs with fixed amplitude.
    std::vector<uint8_t> codeword(rm_length);
    ocuduvec::bit_unpack(codeword, rm_packed);
    llrs.resize(rm_length);
    std::transform(codeword.begin(), codeword.end(), llrs.begin(), [](uint8_t b) {
      return log_likelihood_ratio::copysign(LLRS_AMPL, 1 - 2 * b);
    });

    static_vector<described_rx_codeblock, MAX_NOF_SEGMENTS> codeblocks;
    segmenter_rx->segment(codeblocks, llrs, cfg_seg);
    ASSERT_EQ(codeblocks.size(), 1U);
    cb_meta = codeblocks[0].second;
  }

  std::unique_ptr<ldpc_segmenter_tx>   segmenter_tx;
  std::unique_ptr<ldpc_segmenter_rx>   segmenter_rx;
  std::unique_ptr<ldpc_encoder>        encoder;
  std::unique_ptr<ldpc_rate_matcher>   rate_matcher;
  std::unique_ptr<ldpc_rate_dematcher> rate_dematcher;
  std::unique_ptr<ldpc_decoder>        decoder;
};

} // namespace

// On a new transmission, rate dematching into a buffer holding stale soft bits must produce the same output as rate
// dematching into a freshly allocated zeroed buffer.
TEST_P(LDPCRateDematcherRecycledBufferFixture, NewDataOverwritesRecycledBuffer)
{
  const test_parameters& tp = GetParam();

  segmenter_config cfg_seg = {.transport_block_size = units::bytes(tp.tbs_bytes),
                              .base_graph           = ldpc_base_graph_type::BG1,
                              .rv                   = tp.rv,
                              .mod                  = modulation_scheme::QAM256,
                              .Nref                 = tp.nref,
                              .nof_layers           = 1,
                              .nof_ch_symbols       = tp.rm_length / 8};

  std::vector<uint8_t> transport_block(tp.tbs_bytes);
  std::generate(transport_block.begin(), transport_block.end(), []() { return byte_gen(rgen); });

  std::vector<log_likelihood_ratio> llrs;
  codeblock_metadata                cb_meta;
  dynamic_bit_buffer                message_packed(0);
  transmit(llrs, cb_meta, message_packed, cfg_seg, transport_block);

  // Dematch into a zeroed buffer.
  std::vector<log_likelihood_ratio> out_clean(cb_meta.cb_specific.full_length);
  rate_dematcher->rate_dematch(out_clean, llrs, /*new_data=*/true, cb_meta);

  // Dematch into a buffer filled with stale soft bits of a previous transmission.
  std::vector<log_likelihood_ratio> out_recycled(cb_meta.cb_specific.full_length);
  std::generate(out_recycled.begin(), out_recycled.end(), []() {
    std::uniform_int_distribution<int> stale_gen(-60, 60);
    return log_likelihood_ratio(stale_gen(rgen));
  });
  rate_dematcher->rate_dematch(out_recycled, llrs, /*new_data=*/true, cb_meta);

  ASSERT_EQ(span<const log_likelihood_ratio>(out_clean), span<const log_likelihood_ratio>(out_recycled))
      << "Stale soft bits leaked through the rate dematcher.";
}

// End-to-end check for the self-decodable case: a codeblock received over an ideal channel into a recycled buffer
// must decode without errors.
TEST_P(LDPCRateDematcherRecycledBufferFixture, DecodesHighRateWithRecycledBuffer)
{
  const test_parameters& tp = GetParam();
  if (tp.rv != 0) {
    GTEST_SKIP() << "Only rv=0 transmissions are self-decodable at high code rates.";
  }

  segmenter_config cfg_seg = {.transport_block_size = units::bytes(tp.tbs_bytes),
                              .base_graph           = ldpc_base_graph_type::BG1,
                              .rv                   = 0,
                              .mod                  = modulation_scheme::QAM256,
                              .Nref                 = tp.nref,
                              .nof_layers           = 1,
                              .nof_ch_symbols       = tp.rm_length / 8};

  std::vector<uint8_t> transport_block(tp.tbs_bytes);
  std::generate(transport_block.begin(), transport_block.end(), []() { return byte_gen(rgen); });

  std::vector<log_likelihood_ratio> llrs;
  codeblock_metadata                cb_meta;
  dynamic_bit_buffer                message_packed(0);
  transmit(llrs, cb_meta, message_packed, cfg_seg, transport_block);

  // Dematch into a buffer filled with stale soft bits of a previous transmission.
  std::vector<log_likelihood_ratio> llr_dematched(cb_meta.cb_specific.full_length);
  std::generate(llr_dematched.begin(), llr_dematched.end(), []() {
    std::uniform_int_distribution<int> stale_gen(-60, 60);
    return log_likelihood_ratio(stale_gen(rgen));
  });
  rate_dematcher->rate_dematch(llr_dematched, llrs, /*new_data=*/true, cb_meta);

  ldpc_decoder::configuration cfg_dec = {.base_graph      = cb_meta.tb_common.base_graph,
                                         .lifting_size    = cb_meta.tb_common.lifting_size,
                                         .nof_filler_bits = cb_meta.cb_specific.nof_filler_bits,
                                         .nof_crc_bits    = cb_meta.cb_specific.nof_crc_bits,
                                         .max_iterations  = 6};

  dynamic_bit_buffer decoded_bits(message_packed.size());
  ASSERT_TRUE(decoder->decode(decoded_bits, llr_dematched, nullptr, cfg_dec).has_value())
      << "Decoding failed on a recycled soft-bit buffer.";

  unsigned nof_message_bits = message_packed.size() - cb_meta.cb_specific.nof_filler_bits;
  for (unsigned i = 0; i != nof_message_bits; ++i) {
    ASSERT_EQ(decoded_bits.extract(i, 1), message_packed.extract(i, 1)) << "Bit mismatch at position " << i;
  }
}

static std::vector<test_parameters> generate_cases()
{
  std::vector<test_parameters>          out;
  static const std::vector<std::string> implementations = {"generic"
#ifdef __AVX2__
                                                           ,
                                                           "avx2"
#endif // __AVX2__
#if defined(__AVX512F__) && defined(__AVX512BW__) && defined(__AVX512VBMI__)
                                                           ,
                                                           "avx512"
#endif // defined(__AVX512F__) && defined(__AVX512BW__) && defined(__AVX512VBMI__)
#ifdef __ARM_NEON
                                                           ,
                                                           "neon"
#endif // __ARM_NEON
  };
  for (const auto& impl : implementations) {
    for (unsigned rv : {0U, 1U, 2U, 3U}) {
      // Replica of a PUSCH 256QAM MCS 26 codeblock (273 PRB, 4 layers): K'=8416, E=9376, N_cb=15585.
      out.push_back({impl, 1049, 9376, 15585, rv});
      // Replica of a PUSCH 256QAM MCS 27 codeblock (273 PRB, 4 layers): K'=8408, E=8928, N_cb=14860.
      // Rate matching stops inside the base graph high-rate parity region, which exposed the stale soft bits.
      out.push_back({impl, 1048, 8928, 14860, rv});
      // Same codeblock without LBRM.
      out.push_back({impl, 1048, 8928, 0, rv});
    }
  }
  return out;
}

INSTANTIATE_TEST_SUITE_P(LDPCRateDematcherRecycledBuffer,
                         LDPCRateDematcherRecycledBufferFixture,
                         ::testing::ValuesIn(generate_cases()));
