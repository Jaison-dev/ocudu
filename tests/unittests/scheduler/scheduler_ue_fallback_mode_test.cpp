// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

/// \file
/// \brief In this file, we test the correct behaviour of the scheduler when handling UE contention resolution, and
/// TC-RNTI to C-RNTI transitions.

#include "test_utils/indication_generators.h"
#include "test_utils/result_test_helpers.h"
#include "test_utils/scheduler_test_simulator.h"
#include "tests/test_doubles/scheduler/cell_config_builder_profiles.h"
#include "tests/test_doubles/scheduler/pucch_res_test_builder_helper.h"
#include "tests/test_doubles/scheduler/scheduler_config_helper.h"
#include "tests/test_doubles/utils/test_rng.h"
#include "ocudu/ran/du_types.h"
#include "ocudu/ran/duplex_mode.h"
#include <functional>
#include <gtest/gtest.h>

using namespace ocudu;

ocudulog::basic_levels sched_log_level = ocudulog::basic_levels::warning;

static bool is_f1_pucch_with_harq_bits(const pucch_info& pucch, bool is_common, bool has_sr)
{
  return pucch.format() == pucch_format::FORMAT_1 and ((pucch.uci_bits.sr_bits != sr_nof_bits::no_sr) == has_sr) and
         pucch.uci_bits.harq_ack_nof_bits > 0 and (not pucch.res->second_hop_prb.has_value() != is_common);
}

class base_scheduler_conres_test : public scheduler_test_simulator
{
public:
  base_scheduler_conres_test(duplex_mode duplx_mode) :
    scheduler_test_simulator(4, duplx_mode == duplex_mode::FDD ? subcarrier_spacing::kHz15 : subcarrier_spacing::kHz30)
  {
    ocudulog::fetch_basic_logger("SCHED", true).set_level(sched_log_level);
    builder_params = cell_config_builder_profiles::create(duplx_mode);
  }

  const pucch_info* run_until_common_pucch_with_harq(rnti_t rnti_to_find)
  {
    const pucch_info* first_conres_msg4_pucch = nullptr;
    run_slot_until([this, &first_conres_msg4_pucch, rnti_to_find]() {
      return std::any_of(this->last_sched_result()->ul.pucchs.begin(),
                         this->last_sched_result()->ul.pucchs.end(),
                         [&first_conres_msg4_pucch, rnti_to_find](const pucch_info& pucch) mutable {
                           first_conres_msg4_pucch = &pucch;
                           return pucch.crnti == rnti_to_find and is_f1_pucch_with_harq_bits(pucch, true, false);
                         });
    });
    return first_conres_msg4_pucch;
  }

  bool run_until_conres_msg4_scheduled(rnti_t rnti_to_find, lcid_dl_sch_t grant_lcid)
  {
    bool grant_allocated = false;
    this->run_slot_until([this, &grant_allocated, rnti_to_find, grant_lcid]() {
      const pdcch_dl_information* dl_pdcch = find_ue_dl_pdcch(rnti_to_find);
      if (dl_pdcch != nullptr) {
        const dl_msg_alloc* pdsch_alloc = find_ue_pdsch(rnti_to_find, *this->last_sched_result());
        // These conditions must be verified to consider the ConRes correctly scheduled.
        const bool conres_tc_rnti_check =
            grant_lcid != lcid_dl_sch_t::UE_CON_RES_ID or dl_pdcch->dci.type() == dci_dl_rnti_config_type::tc_rnti_f1_0;
        if (not conres_tc_rnti_check or pdsch_alloc == nullptr or not pdsch_alloc->pdsch_cfg.codewords[0].new_data or
            pdsch_alloc->tb_list.size() != 1) {
          return false;
        }
        for (const auto& lg_ch : pdsch_alloc->tb_list[0].lc_chs_to_sched) {
          if (lg_ch.lcid == grant_lcid) {
            grant_allocated = true;
            return true;
          }
        }
      }

      return false;
    });
    return grant_allocated;
  }

  bool run_until_pucch_scheduled_and_received(rnti_t rnti_to_find, du_ue_index_t ue_index, bool ack)
  {
    // Check whether PUCCH (i) has been allocated and (ii) on common resources.
    const pucch_info* first_conres_pucch = run_until_common_pucch_with_harq(rnti_to_find);
    if (first_conres_pucch == nullptr) {
      return false;
    }

    // If only the ConRes was scheduled, we need to wait for the PUCCH to be sent and inject an ACK, to confirm the
    // ConRes was received by the UE. Without this, the scheduler won't allocate any other PDSCH grant.
    uci_indication uci =
        test_helper::create_uci_indication(next_slot.without_hyper_sfn() - 1, ue_index, *first_conres_pucch);
    std::get<uci_indication::uci_pdu::uci_pucch_f0_or_f1_pdu>(uci.ucis[0].pdu).harqs[0] =
        ack ? mac_harq_ack_report_status::ack : mac_harq_ack_report_status::nack;
    this->sched->handle_uci_indication(uci);

    return true;
  }

  const dl_msg_lc_info* get_msg4_msg_lc_info(rnti_t rnti_to_find, lcid_t msg4_lcid) const
  {
    const dl_msg_alloc* pdsch_alloc = find_ue_pdsch(rnti_to_find, *this->last_sched_result());
    if (pdsch_alloc == nullptr or not pdsch_alloc->pdsch_cfg.codewords[0].new_data or
        pdsch_alloc->tb_list.size() != 1) {
      return nullptr;
    }

    for (const auto& lg_ch : pdsch_alloc->tb_list[0].lc_chs_to_sched) {
      if (lg_ch.lcid == msg4_lcid) {
        if (lg_ch.lcid == LCID_SRB0 or lg_ch.lcid == LCID_SRB1) {
          return &lg_ch;
        }
      }
    }
    return nullptr;
  }

  cell_config_builder_params builder_params{};
};

class base_single_ue_scheduler_conres_test : public base_scheduler_conres_test
{
public:
  base_single_ue_scheduler_conres_test(duplex_mode duplx_mode = duplex_mode::FDD) :
    base_scheduler_conres_test(duplx_mode)
  {
    // Create cell config with space for two PDCCHs in the SearchSpace#1.
    add_cell(sched_config_helper::make_default_sched_cell_configuration_request(builder_params));

    ocudu_assert(not this->cell_cfg(to_du_cell_index(0)).nzp_csi_rs_list.empty(),
                 "This test assumes a setup with NZP CSI-RS enabled");
    ocudu_assert(not this->cell_cfg(to_du_cell_index(0)).zp_csi_rs_list.empty(),
                 "This test assumes a setup with ZP CSI-RS enabled");

    // Create a UE with a DRB active.
    auto ue_cfg =
        sched_config_helper::create_default_sched_ue_creation_request(cell_cfg(to_du_cell_index(0)).params, {});
    ue_cfg.ue_index           = ue_index;
    ue_cfg.crnti              = rnti;
    ue_cfg.starts_in_fallback = true;
    ue_cfg.ul_ccch_slot_rx    = this->next_slot.without_hyper_sfn();
    scheduler_test_simulator::add_ue(ue_cfg, false);
  }

  du_ue_index_t ue_index = to_du_ue_index(0);
  rnti_t        rnti     = to_rnti(0x4601);
};

/// \brief Test to verify that when a PDSCH with ConRes CE is scheduled even when there is no LCID0/LCID1 PDU passed
/// down to the scheduler.
class scheduler_conres_without_pdu_test : public base_single_ue_scheduler_conres_test, public ::testing::Test
{};

TEST_F(scheduler_conres_without_pdu_test, when_conres_ce_is_enqueued_and_no_msg4_is_enqueued_then_pdsch_is_scheduled)
{
  // Ensure the ConRes CE is scheduled without a Msg4 SDU.
  ASSERT_TRUE(this->run_slot_until([this]() { return find_ue_pdsch(rnti, *this->last_sched_result()) != nullptr; }));
  const dl_msg_alloc* conres_alloc = find_ue_pdsch(rnti, *this->last_sched_result());
  ASSERT_EQ(conres_alloc->tb_list.size(), 1);
  ASSERT_EQ(conres_alloc->tb_list[0].lc_chs_to_sched.size(), 1);
  ASSERT_EQ(conres_alloc->tb_list[0].lc_chs_to_sched[0].lcid, lcid_dl_sch_t::UE_CON_RES_ID);
  ASSERT_EQ(find_ue_dl_pdcch(rnti)->dci.type(), dci_dl_rnti_config_type::tc_rnti_f1_0);
  ASSERT_TRUE(this->last_sched_result()->dl.csi_rs.empty());
}

// ------------------------------------------------------------------------------------------------------------------ //

struct conres_test_params {
  lcid_t      msg4_lcid;
  duplex_mode duplx_mode;
};

/// Formatter for test params.
void PrintTo(const conres_test_params& value, ::std::ostream* os)
{
  *os << fmt::format(
      "LCID={}, mode={}", fmt::underlying(value.msg4_lcid), value.duplx_mode == duplex_mode::TDD ? "TDD" : "FDD");
}

/// \brief Test to verify the correct scheduling of the ConRes CE and Msg4 LCID0/1 PDU even when multiple PRACH
/// preambles are detected.
class scheduler_con_res_msg4_test : public base_single_ue_scheduler_conres_test,
                                    public ::testing::TestWithParam<conres_test_params>
{
public:
  scheduler_con_res_msg4_test() : base_single_ue_scheduler_conres_test(GetParam().duplx_mode), params(GetParam()) {}

  /// Enqueues several RACH indications with RNTI different than the created UE.
  void enqueue_random_number_of_rach_indications()
  {
    rach_indication_message rach_ind{to_du_cell_index(0), next_slot_rx(), {{0, 0, {}}}};
    auto                    nof_preambles = test_rng::uniform_int<unsigned>(1, 10);
    for (unsigned i = 0; i != nof_preambles; ++i) {
      rach_ind.occasions[0].preambles.push_back({i, to_rnti(static_cast<uint16_t>(rnti) + 1 + i), phy_time_unit{}});
    }
    this->sched->handle_rach_indication(rach_ind);
  }

  const unsigned msg4_size = 128;

  conres_test_params params;
};

TEST_P(scheduler_con_res_msg4_test,
       when_conres_ce_and_srb_pdu_are_enqueued_then_tc_rnti_is_used_and_multiplexing_with_csi_rs_is_avoided)
{
  // Enqueue several RACH indications, so that RARs that need to be scheduled may fight for RB space with the Msg4.
  enqueue_random_number_of_rach_indications();

  // Enqueue Msg4 in SRB0/SRB1.
  this->push_dl_buffer_state(dl_buffer_state_indication_message{this->ue_index, params.msg4_lcid, msg4_size});

  // Wait for ConRes (and optionally Msg4) to be scheduled.
  ASSERT_TRUE(run_until_conres_msg4_scheduled(rnti, lcid_dl_sch_t::UE_CON_RES_ID)) << "ConRes not scheduled";
  const dl_msg_alloc* conres_alloc = find_ue_pdsch(rnti, *this->last_sched_result());
  ASSERT_EQ(conres_alloc->tb_list.size(), 1);
  ASSERT_FALSE(conres_alloc->tb_list[0].lc_chs_to_sched.empty());
  ASSERT_EQ(conres_alloc->tb_list[0].lc_chs_to_sched[0].lcid, lcid_dl_sch_t::UE_CON_RES_ID);
  ASSERT_TRUE(this->last_sched_result()->dl.csi_rs.empty());

  // If the allocation is done in a slot where the SSB is also allocated, then there is only space for ConRes. The Msg4
  // will be sent in a separate PDSCH grant.
  const auto* msg4_lc_info = get_msg4_msg_lc_info(rnti, params.msg4_lcid);
  if (msg4_lc_info == nullptr) {
    // If only the ConRes was scheduled, we need to wait for the PUCCH to be sent and inject an ACK, to confirm the
    // ConRes was received by the UE. Without this, the scheduler won't allocate any other PDSCH grant.
    ASSERT_TRUE(run_until_pucch_scheduled_and_received(rnti, ue_index, /* ACK */ true));
    ASSERT_TRUE(run_until_conres_msg4_scheduled(rnti, GetParam().msg4_lcid)) << "Msg4 not scheduled";
    msg4_lc_info = get_msg4_msg_lc_info(rnti, params.msg4_lcid);
    ASSERT_TRUE(msg4_lc_info != nullptr);
    ASSERT_TRUE(this->last_sched_result()->dl.csi_rs.empty());
  }

  if (params.msg4_lcid == LCID_SRB0) {
    ASSERT_GE(msg4_lc_info->sched_bytes, msg4_size);
  }
}

TEST_P(scheduler_con_res_msg4_test, while_ue_is_in_fallback_then_common_pucch_is_used)
{
  // TODO: Increase the crnti message size, once PUCCH scheduler handles multiple HARQ-ACKs falling in the same slot
  //  in fallback mode.
  static constexpr unsigned crnti_msg_size = 8;

  // Enqueue ConRes CE + Msg4.
  this->push_dl_buffer_state(dl_buffer_state_indication_message{this->ue_index, params.msg4_lcid, msg4_size});

  ASSERT_TRUE(run_until_conres_msg4_scheduled(rnti, lcid_dl_sch_t::UE_CON_RES_ID)) << "ConRes not scheduled";
  const dl_msg_alloc* conres_alloc = find_ue_pdsch(rnti, *this->last_sched_result());
  ASSERT_EQ(conres_alloc->tb_list.size(), 1);
  ASSERT_FALSE(conres_alloc->tb_list[0].lc_chs_to_sched.empty());
  ASSERT_EQ(conres_alloc->tb_list[0].lc_chs_to_sched[0].lcid, lcid_dl_sch_t::UE_CON_RES_ID);

  // If the allocation is done in a slot where the SSB is also allocated, then there is only space for ConRes. The Msg4
  // will be sent in a separate PDSCH grant.
  const auto* msg4_lc_info = get_msg4_msg_lc_info(rnti, params.msg4_lcid);
  if (msg4_lc_info == nullptr) {
    // If only the ConRes was scheduled, we need to wait for the PUCCH to be sent and inject an ACK, to confirm the
    // ConRes was received by the UE. Without this, the scheduler won't allocate any other PDSCH grant.
    ASSERT_TRUE(run_until_pucch_scheduled_and_received(rnti, ue_index, /* ACK */ true));
    ASSERT_TRUE(run_until_conres_msg4_scheduled(rnti, GetParam().msg4_lcid)) << "Msg4 not scheduled";
  }

  ASSERT_TRUE(run_until_pucch_scheduled_and_received(rnti, ue_index, /* ACK */ true));

  // Enqueue SRB1 data; with the UE in fallback mode, and after the MSG4 has been delivered, both common and dedicated
  // resources should be used.
  this->push_dl_buffer_state(dl_buffer_state_indication_message{this->ue_index, LCID_SRB1, crnti_msg_size});

  // Ensure common resources for PDCCH and PDSCH are used rather than UE-dedicated.
  ASSERT_TRUE(this->run_slot_until([this]() { return find_ue_pdsch(rnti, *this->last_sched_result()) != nullptr; }));
  const pdcch_dl_information& dl_pdcch = *find_ue_dl_pdcch(rnti);
  ASSERT_EQ(dl_pdcch.dci.type(), dci_dl_rnti_config_type::c_rnti_f1_0) << "Invalid format used for UE in fallback mode";
  ASSERT_EQ(dl_pdcch.ctx.coreset_cfg->get_id(), to_coreset_id(0));
  const dl_msg_alloc& pdsch = *find_ue_pdsch(rnti, *this->last_sched_result());
  ASSERT_EQ(pdsch.pdsch_cfg.dci_fmt, dci_dl_format::f1_0);

  // Ensure both common and PUCCH resources are used.
  struct pucch_ptrs {
    const pucch_info* f1_common_ptr = nullptr;
    const pucch_info* f1_ded_ptr    = nullptr;
    const pucch_info* f1_ded_sr_ptr = nullptr;
    const pucch_info* f2_ptr        = nullptr;
  } pucch_res_ptrs;

  ASSERT_TRUE(this->run_slot_until([this, &pucch_res_ptrs]() {
    // Depending on the SR and CSI slots, we can have different combinations of PUCCH grants. There must be at least one
    // PUCCH F1 grant using common resources, and:
    // - No PUCCH F1 ded.
    // - 1 PUCCH F1 ded. with 1 HARQ-ACK bit and NO SR.
    // - 1 PUCCH F1 ded. with 1 HARQ-ACK bit and NO SR and 1 PUCCH F1 ded. with 1 HARQ-ACK bit and SR.
    // - 1 PUCCH F2 ded. with 1 HARQ-ACK bit and CSI, with optional SR.

    const auto& pucchs     = this->last_sched_result()->ul.pucchs;
    unsigned    nof_pucchs = pucchs.size();

    if (nof_pucchs == 1) {
      if (pucchs[0].crnti == rnti and is_f1_pucch_with_harq_bits(pucchs[0], true, false)) {
        pucch_res_ptrs.f1_common_ptr = &pucchs[0];
      }
    } else if (nof_pucchs == 2) {
      for (const auto& pucch : pucchs) {
        if (pucch.crnti != rnti) {
          continue;
        }
        if (is_f1_pucch_with_harq_bits(pucch, true, false)) {
          pucch_res_ptrs.f1_common_ptr = &pucch;
        } else if (is_f1_pucch_with_harq_bits(pucch, false, false)) {
          pucch_res_ptrs.f1_ded_ptr = &pucch;
        } else if (pucch.format() == pucch_format::FORMAT_2 and pucch.uci_bits.harq_ack_nof_bits > 0) {
          pucch_res_ptrs.f2_ptr = &pucch;
        }
      }
    } else if (nof_pucchs == 3) {
      for (const auto& pucch : pucchs) {
        if (pucch.crnti == rnti and pucch.format() == pucch_format::FORMAT_1) {
          if (is_f1_pucch_with_harq_bits(pucch, true, false)) {
            pucch_res_ptrs.f1_common_ptr = &pucch;
          } else if (is_f1_pucch_with_harq_bits(pucch, false, true)) {
            pucch_res_ptrs.f1_ded_sr_ptr = &pucch;
          } else if (is_f1_pucch_with_harq_bits(pucch, false, false)) {
            pucch_res_ptrs.f1_ded_ptr = &pucch;
          }
        }
      }
    }

    return pucch_res_ptrs.f1_common_ptr != nullptr;
  }));

  ASSERT_TRUE(pucch_res_ptrs.f1_common_ptr != nullptr);
  if (pucch_res_ptrs.f1_ded_sr_ptr != nullptr) {
    ASSERT_TRUE(pucch_res_ptrs.f1_ded_ptr != nullptr);
  } else {
    ASSERT_FALSE((pucch_res_ptrs.f1_ded_ptr != nullptr) and (pucch_res_ptrs.f2_ptr != nullptr));
  }
}

TEST_P(scheduler_con_res_msg4_test, while_ue_is_in_fallback_then_common_ss_is_used)
{
  // Enqueue Msg4.
  this->push_dl_buffer_state(dl_buffer_state_indication_message{this->ue_index, params.msg4_lcid, msg4_size});

  // Wait for ConRes + Msg4 PDCCH to be scheduled.
  ASSERT_TRUE(this->run_slot_until([this]() { return find_ue_dl_pdcch(rnti) != nullptr; }));

  const pdcch_dl_information&       dl_pdcch          = *find_ue_dl_pdcch(rnti);
  bool                              is_common_ss_used = false;
  const search_space_configuration* ss_used           = nullptr;
  for (const search_space_configuration& ss :
       cell_cfg(to_du_cell_index(0)).params.dl_cfg_common.init_dl_bwp.pdcch_common.search_spaces) {
    if (dl_pdcch.ctx.context.ss_id == ss.get_id()) {
      is_common_ss_used = true;
      ss_used           = &ss;
      break;
    }
  }
  ASSERT_TRUE(is_common_ss_used) << "UE in fallback should use common SS";
  // PDCCH monitoring must be active in this slot.
  ASSERT_TRUE(ss_used != nullptr and pdcch_helper::is_pdcch_monitoring_active(next_slot.without_hyper_sfn(), *ss_used))
      << fmt::format(
             "Common SS id={} is not monitored at slot={}", fmt::underlying(ss_used->get_id()), next_slot.slot_index());
}

TEST_P(scheduler_con_res_msg4_test, when_msg4_gets_retxed_then_tc_rnti_is_used_and_csi_rs_avoided)
{
  // Enqueue Msg4.
  this->push_dl_buffer_state(dl_buffer_state_indication_message{this->ue_index, params.msg4_lcid, msg4_size});

  // Wait for ConRes + Msg4 PDCCH, PDSCH and PUCCH to be scheduled.
  const pucch_info* first_msg4_pucch = run_until_common_pucch_with_harq(rnti);
  ASSERT_NE(first_msg4_pucch, nullptr)
      << "Failed to schedule ConRes CE and Msg4 PDCCH, PDSCH and PUCCH for UE in fallback mode";

  // Enqueue HARQ NACK for Msg4.
  uci_indication uci =
      test_helper::create_uci_indication(next_slot.without_hyper_sfn() - 1, ue_index, *first_msg4_pucch);
  std::get<uci_indication::uci_pdu::uci_pucch_f0_or_f1_pdu>(uci.ucis[0].pdu).harqs[0] =
      mac_harq_ack_report_status::nack;
  this->sched->handle_uci_indication(uci);

  // Msg4 re-transmission should be scheduled.
  ASSERT_TRUE(this->run_slot_until([this]() { return find_ue_pdsch(rnti, *this->last_sched_result()) != nullptr; }));
  const dl_msg_alloc* msg4_alloc = find_ue_pdsch(rnti, *this->last_sched_result());
  ASSERT_EQ(msg4_alloc->tb_list.size(), 0) << "Retransmissions should not have a TB list";
  ASSERT_EQ(msg4_alloc->pdsch_cfg.dci_fmt, dci_dl_format::f1_0);
  ASSERT_EQ(find_ue_dl_pdcch(rnti)->dci.type(), dci_dl_rnti_config_type::tc_rnti_f1_0);
  ASSERT_TRUE(this->last_sched_result()->dl.csi_rs.empty());

  // Ensure the retransmission uses common PUCCH.
  const pucch_info* msg4_retx_pucch = run_until_common_pucch_with_harq(rnti);
  ASSERT_NE(msg4_retx_pucch, nullptr) << "Failed to schedule Msg4 retransmission PUCCH using common resources";
  bool found_common_pucch = false;
  for (const auto& pucch : this->last_sched_result()->ul.pucchs) {
    found_common_pucch |= is_f1_pucch_with_harq_bits(pucch, true, false);
  }
  ASSERT_TRUE(found_common_pucch) << "Failed to schedule Msg4 retransmission PUCCH using common resources";
}

INSTANTIATE_TEST_SUITE_P(scheduler_con_res_msg4_test_with_different_srb,
                         scheduler_con_res_msg4_test,
                         ::testing::Values(conres_test_params{LCID_SRB0, duplex_mode::TDD},
                                           conres_test_params{LCID_SRB0, duplex_mode::FDD},
                                           conres_test_params{LCID_SRB1, duplex_mode::FDD},
                                           conres_test_params{LCID_SRB1, duplex_mode::TDD}));

struct conres_expiry_params {
  subcarrier_spacing max_scs        = subcarrier_spacing::kHz15;
  unsigned           ntn_cs_koffset = 0;
};

/// Formatter for test params.
void PrintTo(const conres_expiry_params& value, ::std::ostream* os)
{
  *os << fmt::format("SCS={}, Cell-Specific-K-Offset={}", to_string(value.max_scs), value.ntn_cs_koffset);
}

class scheduler_conres_expiry_test : public scheduler_test_simulator,
                                     public ::testing::TestWithParam<conres_expiry_params>
{
protected:
  scheduler_conres_expiry_test() :
    scheduler_test_simulator(
        scheduler_test_sim_config{.max_scs        = GetParam().max_scs,
                                  .ntn_cs_koffset = std::chrono::milliseconds(GetParam().ntn_cs_koffset)})
  {
    // Create cell.
    auto cell_cfg_req = sched_config_helper::make_default_sched_cell_configuration_request(builder_params);
    if (ntn_cs_koffset != std::chrono::milliseconds{0}) {
      cell_cfg_req.ran.ntn_params.emplace();
      cell_cfg_req.ran.ntn_params->ntn_cfg.cell_specific_koffset = ntn_cs_koffset;
    }
    add_cell(cell_cfg_req);
    nof_rtt_slots    = ntn_cs_koffset.count() * next_slot.nof_slots_per_subframe();
    conres_win_slots = cell_cfg(cell_index).params.ul_cfg_common.init_ul_bwp.rach_cfg_common->ra_con_res_timer.count() *
                       next_slot.nof_slots_per_subframe();
  }

  void create_ue(unsigned ue_creation_delay_slots = 0)
  {
    auto ue_cfg     = sched_config_helper::create_default_sched_ue_creation_request(cell_cfg(cell_index).params, {});
    ue_cfg.ue_index = ue_index;
    ue_cfg.crnti    = rnti;
    ue_cfg.starts_in_fallback = true;
    ul_ccch_slot_rx           = next_slot.without_hyper_sfn() - ue_creation_delay_slots;
    ue_cfg.ul_ccch_slot_rx    = ul_ccch_slot_rx;
    scheduler_test_simulator::add_ue(ue_cfg, false);
    conres_expiry_slot = ul_ccch_slot_rx + conres_win_slots + nof_rtt_slots;
  }

  cell_config_builder_params builder_params{cell_config_builder_profiles::create(duplex_mode::TDD)};
  const du_cell_index_t      cell_index = to_du_cell_index(0);
  const du_ue_index_t        ue_index   = to_du_ue_index(0);
  const rnti_t               rnti       = to_rnti(0x4601);
  unsigned                   nof_rtt_slots;
  unsigned                   conres_win_slots;
  slot_point                 ul_ccch_slot_rx;
  slot_point                 conres_expiry_slot;
};

TEST_P(scheduler_conres_expiry_test, when_conres_ce_arrives_after_conres_timer_expires_then_no_pdsch_is_scheduled)
{
  // Create UE with a delay large enough that the ConRes timer is already expired at creation time. The
  // auto-injected ConRes CE should be immediately discarded by the scheduler.
  create_ue(conres_win_slots + nof_rtt_slots + test_rng::uniform_int<unsigned>(0, 10));

  // Ensure the ConRes CE is not scheduled.
  ASSERT_FALSE(this->run_slot_until(
      [this]() { return find_ue_pdsch(rnti, *this->last_sched_result(cell_index)) != nullptr; }, 100));
}

TEST_P(scheduler_conres_expiry_test, when_conres_retx_goes_after_conres_timer_expiry_it_is_not_scheduled)
{
  // Create UE with a delay close to the ConRes window so the first newTx is scheduled near expiry.
  create_ue(conres_win_slots + nof_rtt_slots - 10);
  auto pdsch_is_sched = [this]() { return find_ue_pdsch(rnti, *this->last_sched_result(cell_index)) != nullptr; };

  // Get closer to the conRes expiry slot (0 iterations with the chosen delay).
  while (next_slot.without_hyper_sfn() < conres_expiry_slot - 10) {
    run_slot();
    ASSERT_FALSE(pdsch_is_sched());
  }

  // Wait for newTx with ConRes CE to be scheduled (auto-injected at UE creation).
  ASSERT_TRUE(this->run_slot_until(pdsch_is_sched, 100));

  // Wait for common PUCCH.
  ASSERT_TRUE(this->run_slot_until(
      [this]() { return find_ue_pucch(rnti, *this->last_sched_result(cell_index)) != nullptr; }, 100));

  // Enqueue a NACK after ConRes timer expires.
  uci_indication uci_ind;
  uci_ind.cell_index = cell_index;
  uci_ind.slot_rx    = next_slot.without_hyper_sfn() - 1;
  for (const pucch_info& pucch : this->last_sched_result(cell_index)->ul.pucchs) {
    uci_ind.ucis.push_back(test_helper::create_uci_indication_pdu(ue_index, pucch, mac_harq_ack_report_status::nack));
  }
  while (next_slot.without_hyper_sfn() < conres_expiry_slot) {
    run_slot();
    ASSERT_FALSE(pdsch_is_sched());
  }
  this->sched->handle_uci_indication(uci_ind);

  // No PDSCH should be scheduled, as the ConRes timer has expired.
  ASSERT_FALSE(this->run_slot_until(pdsch_is_sched, 100));
}

TEST_P(scheduler_conres_expiry_test, when_ntn_cell_conres_timer_extended_with_rtt)
{
  // Create UE with a delay equal to conres_win_slots when NTN RTT extension is enabled.
  create_ue(nof_rtt_slots > 0 ? conres_win_slots : 0);
  static constexpr unsigned msg4_size = 128;
  auto pdsch_is_sched = [this]() { return find_ue_pdsch(rnti, *this->last_sched_result(cell_index)) != nullptr; };

  this->push_dl_buffer_state(dl_buffer_state_indication_message{this->ue_index, LCID_SRB1, msg4_size});

  // ConRes CE was auto-injected at UE creation; PDSCH should be scheduled within the remaining timer window.
  ASSERT_TRUE(this->run_slot_until(pdsch_is_sched, 100));
}

INSTANTIATE_TEST_SUITE_P(scheduler_conres_expiry_test,
                         scheduler_conres_expiry_test,
                         ::testing::Values(conres_expiry_params{subcarrier_spacing::kHz30, 0},
                                           conres_expiry_params{subcarrier_spacing::kHz30, 240},
                                           conres_expiry_params{subcarrier_spacing::kHz30, 480}));

class scheduler_ue_no_config_test : public base_scheduler_conres_test, public ::testing::Test
{
protected:
  scheduler_ue_no_config_test() : base_scheduler_conres_test(duplex_mode::TDD)
  {
    // Create cell.
    auto cell_cfg_req = sched_config_helper::make_default_sched_cell_configuration_request(builder_params);
    add_cell(cell_cfg_req);

    // Create a UE without serv cell config.
    auto ue_cfg     = sched_config_helper::create_empty_spcell_cfg_sched_ue_creation_request(cell_cfg_req.ran);
    ue_cfg.ue_index = ue_index;
    ue_cfg.crnti    = rnti;
    ue_cfg.starts_in_fallback = true;
    ue_cfg.ul_ccch_slot_rx    = next_slot.without_hyper_sfn();
    scheduler_test_simulator::add_ue(ue_cfg, false);
  }

  const du_cell_index_t cell_index = to_du_cell_index(0);
  const du_ue_index_t   ue_index   = to_du_ue_index(0);
  const rnti_t          rnti       = to_rnti(0x4601);
  const unsigned        msg4_size  = 128;
};

TEST_F(scheduler_ue_no_config_test, when_ue_has_no_serv_cell_cfg_then_msg4_and_conres_are_still_scheduled)
{
  this->push_dl_buffer_state(dl_buffer_state_indication_message{this->ue_index, LCID_SRB0, msg4_size});

  // Wait for ConRes (and optionally Msg4) to be scheduled.
  ASSERT_TRUE(run_until_conres_msg4_scheduled(rnti, lcid_dl_sch_t::UE_CON_RES_ID)) << "ConRes not scheduled";
  const dl_msg_alloc* conres_alloc = find_ue_pdsch(rnti, *this->last_sched_result());
  ASSERT_EQ(conres_alloc->tb_list.size(), 1);
  ASSERT_FALSE(conres_alloc->tb_list[0].lc_chs_to_sched.empty());
  ASSERT_EQ(conres_alloc->tb_list[0].lc_chs_to_sched[0].lcid, lcid_dl_sch_t::UE_CON_RES_ID);

  // If the allocation is done in a slot where the SSB is also allocated, then there is only space for ConRes. The Msg4
  // will be sent in a separate PDSCH grant.
  const auto* msg4_lc_info = get_msg4_msg_lc_info(rnti, LCID_SRB0);
  if (msg4_lc_info == nullptr) {
    // If only the ConRes was scheduled, we need to wait for the PUCCH to be sent and inject an ACK, to confirm the
    // ConRes was received by the UE. Without this, the scheduler won't allocate any other PDSCH grant.
    ASSERT_TRUE(run_until_pucch_scheduled_and_received(rnti, ue_index, /* ACK */ true));
    ASSERT_TRUE(run_until_conres_msg4_scheduled(rnti, LCID_SRB0)) << "Msg4 not scheduled";
  }

  // Enqueue HARQ NACK for Msg4.
  ASSERT_TRUE(run_until_pucch_scheduled_and_received(rnti, ue_index, /* ACK */ false));

  // Wait for Msg4 re-transmission to be scheduled.
  ASSERT_TRUE(this->run_slot_until([this]() { return find_ue_dl_pdcch(rnti) != nullptr; }));
  const dl_msg_alloc* msg4_retx_alloc = find_ue_pdsch(rnti, *this->last_sched_result());
  ASSERT_FALSE(msg4_retx_alloc->pdsch_cfg.codewords[0].new_data);
}

// ------------------------------------------------------------------------------------------------------------------ //

/// Fixture that wires together a full scheduler instance with a cell configured for CFRA (preamble IDs [60, 64))
/// and a pre-created CFRA UE.
class cfra_scheduler_test : public scheduler_test_simulator, public ::testing::Test
{
  static constexpr unsigned NOF_CB_PREAMBLES = 60;

public:
  cfra_scheduler_test()
  {
    cell_config_builder_params bparams;
    auto                       cell_req = sched_config_helper::make_default_sched_cell_configuration_request(bparams);
    cell_req.ran.ul_cfg_common.init_ul_bwp.rach_cfg_common->nof_cb_preambles_per_ssb = NOF_CB_PREAMBLES;
    add_cell(cell_req);

    auto ue_req = sched_config_helper::create_default_sched_ue_creation_request(
        cell_cfg().params, std::array<lcid_t, 3>{lcid_t::LCID_SRB1, lcid_t::LCID_SRB2, lcid_t::LCID_MIN_DRB});
    ue_req.crnti              = cfra_tc_rnti;
    ue_req.ue_index           = cfra_ue_index;
    ue_req.starts_in_fallback = true;
    ue_req.cfra_enabled       = true;
    ue_req.ul_ccch_slot_rx    = std::nullopt;
    add_ue(ue_req);
  }

  rach_indication_message create_cfra_rach_indication() const
  {
    const unsigned cfra_preamble_id =
        cell_cfg().params.ul_cfg_common.init_ul_bwp.rach_cfg_common->nof_cb_preambles_per_ssb;
    auto preamble = test_helper::create_preamble(cfra_preamble_id, cfra_tc_rnti);
    return test_helper::create_rach_indication(next_slot_rx(), {preamble});
  }

  void send_cfra_crc(bool success)
  {
    ul_crc_indication crc_ind;
    crc_ind.cell_index = to_du_cell_index(0);
    crc_ind.sl_rx      = last_result_slot();
    auto& pdu          = crc_ind.crcs.emplace_back();
    pdu.rnti           = cfra_tc_rnti;
    pdu.ue_index       = cfra_ue_index;
    pdu.harq_id        = to_harq_id(0);
    pdu.tb_crc_success = success;
    sched->handle_crc_indication(crc_ind);
  }

  const du_ue_index_t cfra_ue_index = to_du_ue_index(0);
  const rnti_t        cfra_tc_rnti  = to_rnti(0x4601);
};

/// Verify that no PUCCH is scheduled for the CFRA UE in the same slot as its Msg3 PUSCH.
///
/// A CFRA UE has UCI scheduling active from creation (it holds its dedicated config from the handover command),
/// so it would multiplex a coincident periodic CSI report onto the Msg3 PUSCH, which the RA scheduler builds
/// without UCI. The scheduler also forbids a UE from holding a PUCCH and a PUSCH in the same slot. The RA
/// scheduler therefore keeps the Msg3 PUSCH off any slot carrying a PUCCH for the UE.
TEST_F(cfra_scheduler_test, no_pucch_in_msg3_slot_while_cfra_pending)
{
  sched->handle_rach_indication(create_cfra_rach_indication());

  bool msg3_found = false;
  ASSERT_TRUE(run_slot_until([this, &msg3_found]() {
    const auto& puschs = last_sched_result()->ul.puschs;
    for (const auto& pusch : puschs) {
      if (pusch.pusch_cfg.rnti == cfra_tc_rnti) {
        EXPECT_EQ(find_ue_pucch(cfra_tc_rnti, last_sched_result()->ul.pucchs), nullptr)
            << "PUCCH scheduled for CFRA UE in the same slot as Msg3 PUSCH";
        msg3_found = true;
        return true;
      }
    }
    return false;
  })) << "Msg3 PUSCH was not scheduled within the timeout";

  ASSERT_TRUE(msg3_found);
}

/// Verify that after the Msg3 ACK (cfra_msg3_acked), the scheduler runs stably without any resource conflicts.
///
/// The CFRA UE transitions from pending_cfra to conres_completed, and uci_sched.add_ue is called.
/// Subsequent slots must not trigger any scheduling assertions.
TEST_F(cfra_scheduler_test, scheduler_is_stable_after_msg3_ack)
{
  sched->handle_rach_indication(create_cfra_rach_indication());

  // Run until Msg3 PUSCH is scheduled.
  ASSERT_TRUE(run_slot_until([this]() {
    const auto& puschs = last_sched_result()->ul.puschs;
    return std::any_of(
        puschs.begin(), puschs.end(), [this](const ul_sched_info& p) { return p.pusch_cfg.rnti == cfra_tc_rnti; });
  })) << "Msg3 PUSCH was not scheduled within the timeout";

  // Send CFRA CRC ACK: routes through both RA scheduler (clears Msg3 HARQ) and UE event manager
  // (cfra_msg3_acked → conres_completed → uci_sched.add_ue).
  send_cfra_crc(true);

  // Run several more slots to confirm no assertions fire after UCI scheduling is activated.
  for (unsigned i = 0; i < 30; ++i) {
    run_slot();
  }
}

// ------------------------------------------------------------------------------------------------------------------ //

struct fallback_ul_starvation_params {
  // Applied to both min_k1 and min_k2.
  uint8_t min_k;
};

void PrintTo(const fallback_ul_starvation_params& value, ::std::ostream* os)
{
  *os << fmt::format("min_k={}", value.min_k);
}

/// \brief Reproduces fallback-UL starvation under a saturated UL grid caused by a min_k1/min_k2 k2-asymmetry.
///
/// For a DL-heavy TDD pattern with min_k1 < the slice scheduler's builder k2, the fallback scheduler reaches each full
/// UL slot from a LATER PDCCH slot than the slice scheduler (get_pusch_td_resource_indices caps k2 <= min_k1, whereas
/// get_pusch_td_resource_indices_per_slot assigns a larger k2). The dedicated (slice-managed) UEs therefore fill the UL
/// grid one PDCCH-slot iteration before the fallback UE's only opportunity, and the fallback grant finds no contiguous
/// PRBs (ue_fallback_scheduler find_empty_interval_of_length bail). The UE never gets a UL grant.
///
/// With min_k1 == min_k2 == builder_k2 (3 for this geometry) the mappings coincide; since the fallback scheduler runs
/// before the slice within a slot, the fallback UE grabs its small grant first.
///
/// Both parameterizations assert the desired post-fix behaviour (the fallback UE eventually gets a UL grant): min_k=2
/// is the bug repro and is expected to FAIL until the fallback k2 alignment is fixed; min_k=3 is the control and passes
/// today. The control passing under the same saturating load shows the min_k=2 failure is the k2 misalignment and not a
/// categorically blocked grid.
class scheduler_fallback_ul_starvation_test : public scheduler_test_simulator,
                                              public ::testing::TestWithParam<fallback_ul_starvation_params>
{
protected:
  // Sized to fully pack the 51-PRB (20 MHz, 30 kHz) UL slots.
  static constexpr unsigned nof_dedicated_ues = 16;
  // SR_GRANT_BYTES: the pending UL a fallback UE has from a single SR.
  static constexpr unsigned sr_grant_bytes = 512;

  scheduler_fallback_ul_starvation_test() :
    scheduler_test_simulator(scheduler_test_sim_config{.sched_cfg =
                                                           []() {
                                                             scheduler_expert_config cfg =
                                                                 config_helpers::make_default_scheduler_expert_config();
                                                             cfg.ue.max_pucchs_per_slot    = 120;
                                                             cfg.ue.max_ul_grants_per_slot = 128;
                                                             return cfg;
                                                           }(),
                                                       .max_scs  = subcarrier_spacing::kHz30,
                                                       .auto_uci = true,
                                                       .auto_crc = true})
  {
    this->logger.set_level(sched_log_level);

    // DL-heavy TDD pattern: period 10 = 6 full DL + 1 special (6 DL / 4 UL sym) + 3 full UL.
    cell_config_builder_params builder_params = cell_config_builder_profiles::create(duplex_mode::TDD);
    builder_params.tdd_ul_dl_cfg_common =
        tdd_ul_dl_config_common{.ref_scs = subcarrier_spacing::kHz30, .pattern1 = {10, 6, 6, 3, 4}};
    builder_params.min_k1 = GetParam().min_k;
    builder_params.min_k2 = GetParam().min_k;

    auto cell_cfg_req = sched_config_helper::make_default_sched_cell_configuration_request(builder_params);
    // Provide enough cell PUCCH SR/CSI resources for the dedicated UEs.
    pucch_resource_builder_params pucch_basic_params{
        .res_set_size = 8, .nof_cell_res_set_configs = 2, .nof_cell_sr_resources = 80, .nof_cell_csi_resources = 80};
    auto& f1_params                           = pucch_basic_params.f0_or_f1_params.emplace<pucch_f1_params>();
    f1_params.nof_cyc_shifts                  = pucch_nof_cyclic_shifts::twelve;
    f1_params.occ_supported                   = true;
    cell_cfg_req.ran.init_bwp.pucch.resources = pucch_basic_params;
    this->add_cell(cell_cfg_req);

    pucch_cfg_builder.setup(cell_cfg().params);

    // Add dedicated (non-fallback) UEs that saturate the UL grid.
    for (unsigned i = 0; i != nof_dedicated_ues; ++i) {
      add_dedicated_ue(to_rnti(static_cast<uint16_t>(dedicated_rnti_start) + i), to_du_ue_index(1 + i));
    }
  }

  void add_dedicated_ue(rnti_t rnti, du_ue_index_t ue_idx)
  {
    auto ue_cfg     = sched_config_helper::create_default_sched_ue_creation_request(cell_cfg().params, {LCID_MIN_DRB});
    ue_cfg.ue_index = ue_idx;
    ue_cfg.crnti    = rnti;
    report_fatal_error_if_not(pucch_cfg_builder.add_build_new_ue_pucch_cfg(ue_cfg.cfg.cells.value()[0]),
                              "Failed to allocate PUCCH resources");
    this->add_ue(ue_cfg, true);
    dedicated_ues.push_back({ue_idx, rnti});
  }

  void add_fallback_ue()
  {
    auto ue_cfg               = sched_config_helper::create_default_sched_ue_creation_request(cell_cfg().params, {});
    ue_cfg.ue_index           = fallback_ue_index;
    ue_cfg.crnti              = fallback_rnti;
    ue_cfg.starts_in_fallback = true;
    ue_cfg.ul_ccch_slot_rx    = next_slot.without_hyper_sfn();
    report_fatal_error_if_not(pucch_cfg_builder.add_build_new_ue_pucch_cfg(ue_cfg.cfg.cells.value()[0]),
                              "Failed to allocate PUCCH resources");
    this->add_ue(ue_cfg, false);
  }

  void push_bsr(du_ue_index_t ue_idx, rnti_t rnti, unsigned nof_bytes, unsigned lcg_id)
  {
    ul_bsr_indication_message bsr{to_du_cell_index(0),
                                  ue_idx,
                                  rnti,
                                  bsr_format::LONG_BSR,
                                  ul_bsr_lcg_report_list{{uint_to_lcg_id(lcg_id), nof_bytes}}};
    scheduler_test_simulator::push_bsr(bsr);
  }

  // Re-arm the dedicated UEs' BSRs each slot to keep the UL grid saturated.
  void run_slot_with_load()
  {
    const unsigned huge_bsr = std::numeric_limits<uint32_t>::max() / 2;
    for (const auto& u : dedicated_ues) {
      push_bsr(u.first, u.second, huge_bsr, 2);
    }
    this->run_slot();
  }

  static constexpr unsigned                     dedicated_rnti_start = 0x4602;
  const du_ue_index_t                           fallback_ue_index    = to_du_ue_index(0);
  const rnti_t                                  fallback_rnti        = to_rnti(0x4601);
  pucch_res_builder_test_helper                 pucch_cfg_builder{120};
  std::vector<std::pair<du_ue_index_t, rnti_t>> dedicated_ues;
};

TEST_P(scheduler_fallback_ul_starvation_test, fallback_ue_with_pending_ul_is_served_under_saturated_grid)
{
  // Ramp up the dedicated UL load (CQI reports + standing BSRs) until the UL grid is saturated.
  for (unsigned i = 0, nof_ramp_slots = 40; i != nof_ramp_slots; ++i) {
    run_slot_with_load();
  }

  // Add the victim: a UE in fallback with a pending UL equivalent to a single SR (SR_GRANT_BYTES).
  add_fallback_ue();
  push_bsr(fallback_ue_index, fallback_rnti, sr_grant_bytes, 0);

  // Over a full window, the fallback UE must receive at least one UL grant.
  bool got_ul_grant = false;
  for (unsigned i = 0, slots_ul_timeout = 80; i != slots_ul_timeout and not got_ul_grant; ++i) {
    run_slot_with_load();
    // A real fallback UE keeps an SR pending until it is granted; re-arm the pending UL.
    push_bsr(fallback_ue_index, fallback_rnti, sr_grant_bytes, 0);
    got_ul_grant =
        find_ue_pusch(fallback_rnti, *last_sched_result()) != nullptr or find_ue_ul_pdcch(fallback_rnti) != nullptr;
  }

  ASSERT_TRUE(got_ul_grant) << fmt::format("Fallback UE was starved of UL grants (min_k1=min_k2={})", GetParam().min_k);
}

INSTANTIATE_TEST_SUITE_P(scheduler_fallback_ul_starvation_test,
                         scheduler_fallback_ul_starvation_test,
                         ::testing::Values(fallback_ul_starvation_params{2}, fallback_ul_starvation_params{3}));

// ------------------------------------------------------------------------------------------------------------------ //

/// Fixture identical to \ref cfra_scheduler_test but with a dense periodic-CSI period, so that — once the RACH
/// trigger is swept across the CSI grid — a CSI report occasion reliably lands on a Msg3 candidate slot. This
/// exercises the RA-scheduler avoidance: Msg3 must never share a slot with the UE's CSI PUCCH.
class cfra_csi_collision_test : public scheduler_test_simulator, public ::testing::TestWithParam<unsigned>
{
  static constexpr unsigned NOF_CB_PREAMBLES = 60;

public:
  cfra_csi_collision_test()
  {
    cell_config_builder_params bparams;
    auto                       cell_req = sched_config_helper::make_default_sched_cell_configuration_request(bparams);
    cell_req.ran.ul_cfg_common.init_ul_bwp.rach_cfg_common->nof_cb_preambles_per_ssb = NOF_CB_PREAMBLES;
    // Dense CSI so an occasion reliably collides with a swept Msg3 slot.
    if (cell_req.ran.init_bwp.csi.has_value()) {
      cell_req.ran.init_bwp.csi->csi_rs_period = csi_resource_periodicity::slots20;
    }
    add_cell(cell_req);

    auto ue_req = sched_config_helper::create_default_sched_ue_creation_request(
        cell_cfg().params, std::array<lcid_t, 3>{lcid_t::LCID_SRB1, lcid_t::LCID_SRB2, lcid_t::LCID_MIN_DRB});
    ue_req.crnti              = cfra_tc_rnti;
    ue_req.ue_index           = cfra_ue_index;
    ue_req.starts_in_fallback = true;
    ue_req.cfra_enabled       = true;
    ue_req.ul_ccch_slot_rx    = std::nullopt;
    add_ue(ue_req);
  }

  rach_indication_message create_cfra_rach_indication() const
  {
    const unsigned cfra_preamble_id =
        cell_cfg().params.ul_cfg_common.init_ul_bwp.rach_cfg_common->nof_cb_preambles_per_ssb;
    auto preamble = test_helper::create_preamble(cfra_preamble_id, cfra_tc_rnti);
    return test_helper::create_rach_indication(next_slot_rx(), {preamble});
  }

  void send_cfra_crc(bool success)
  {
    ul_crc_indication crc_ind;
    crc_ind.cell_index = to_du_cell_index(0);
    crc_ind.sl_rx      = last_result_slot();
    auto& pdu          = crc_ind.crcs.emplace_back();
    pdu.rnti           = cfra_tc_rnti;
    pdu.ue_index       = cfra_ue_index;
    pdu.harq_id        = to_harq_id(0);
    pdu.tb_crc_success = success;
    sched->handle_crc_indication(crc_ind);
  }

  const du_ue_index_t cfra_ue_index = to_du_ue_index(0);
  const rnti_t        cfra_tc_rnti  = to_rnti(0x4601);
};

TEST_P(cfra_csi_collision_test, msg3_pusch_never_shares_slot_with_csi_pucch)
{
  // Sweep the RACH trigger across the periodic-CSI grid so that, for some alignments, a CSI occasion would
  // otherwise fall on the Msg3 slot.
  for (unsigned i = 0; i != GetParam(); ++i) {
    run_slot();
  }

  sched->handle_rach_indication(create_cfra_rach_indication());

  bool msg3_seen      = false;
  bool csi_pucch_seen = false;
  for (unsigned i = 0; i != 40; ++i) {
    run_slot();
    const auto& res = *last_sched_result();
    if (find_ue_pucch_with_csi(cfra_tc_rnti, res.ul.pucchs) != nullptr) {
      csi_pucch_seen = true;
    }
    if (find_ue_pusch(cfra_tc_rnti, res.ul.puschs) != nullptr) {
      // While pending CFRA the only PUSCH for this RNTI is Msg3 (initial or retx). No PUCCH for the UE may
      // share its slot (a coincident CSI would otherwise be multiplexed onto the UCI-free Msg3 grant).
      msg3_seen = true;
      EXPECT_EQ(find_ue_pucch(cfra_tc_rnti, res.ul.pucchs), nullptr)
          << "PUCCH coincides with Msg3 PUSCH (rach_lead=" << GetParam() << ")";
    }
  }
  // Msg3 must still be scheduled (avoidance shifts it to a CSI-free slot rather than blocking it forever).
  EXPECT_TRUE(msg3_seen) << "Msg3 PUSCH was not scheduled (rach_lead=" << GetParam() << ")";
  // The early-activated periodic CSI PUCCH must be observable for the still-pending CFRA UE.
  EXPECT_TRUE(csi_pucch_seen) << "No CSI PUCCH observed for the pending CFRA UE (rach_lead=" << GetParam() << ")";
}

INSTANTIATE_TEST_SUITE_P(cfra_csi_sweep, cfra_csi_collision_test, ::testing::Range(0U, 20U));

/// Verify that a Msg3 *retransmission* for a CFRA UE also avoids slots carrying a PUCCH for it.
///
/// The initial Msg3 avoidance lives in schedule_rar; the retx path (schedule_msg3_retx) has its own guard. NACK
/// the initial Msg3 and check the retransmission never shares a slot with the UE's PUCCH.
TEST_P(cfra_csi_collision_test, msg3_retx_never_shares_slot_with_pucch)
{
  // Sweep the RACH trigger across the periodic-CSI grid to vary the retx/PUCCH alignment.
  for (unsigned i = 0; i != GetParam(); ++i) {
    run_slot();
  }

  sched->handle_rach_indication(create_cfra_rach_indication());

  // Wait for the initial Msg3 transmission.
  ASSERT_TRUE(run_slot_until([this]() {
    const ul_sched_info* pusch = find_ue_pusch(cfra_tc_rnti, last_sched_result()->ul.puschs);
    return pusch != nullptr and pusch->context.nof_retxs == 0;
  })) << "Initial Msg3 PUSCH was not scheduled (rach_lead="
      << GetParam() << ")";

  // NACK the initial Msg3 so a retransmission is scheduled.
  send_cfra_crc(false);

  // Wait for the retransmission and verify it does not share a slot with a PUCCH for the UE.
  bool retx_found = false;
  ASSERT_TRUE(run_slot_until([this, &retx_found]() {
    const ul_sched_info* pusch = find_ue_pusch(cfra_tc_rnti, last_sched_result()->ul.puschs);
    if (pusch != nullptr and pusch->context.nof_retxs > 0) {
      EXPECT_EQ(find_ue_pucch(cfra_tc_rnti, last_sched_result()->ul.pucchs), nullptr)
          << "PUCCH coincides with Msg3 retx (rach_lead=" << GetParam() << ")";
      retx_found = true;
      return true;
    }
    return false;
  })) << "Msg3 retx was not scheduled (rach_lead="
      << GetParam() << ")";

  ASSERT_TRUE(retx_found);
}

/// Fixture for a single RAR grouping a CFRA UE (with dense periodic CSI) and a CBRA UE. Used to verify that the
/// per-UE Msg3 PUCCH avoidance does not push the CBRA UE off a slot just because the CFRA UE has a PUCCH there.
class cfra_multi_ue_rar_test : public scheduler_test_simulator, public ::testing::TestWithParam<unsigned>
{
  static constexpr unsigned NOF_CB_PREAMBLES = 60;

public:
  // Set to true by any iteration that schedules the CBRA Msg3 in a slot where the CFRA UE has a PUCCH, i.e. the
  // CFRA UE's PUCCH skip did not block the CBRA UE. Checked once for the whole sweep in TearDownTestSuite.
  static bool saw_cbra_msg3_with_cfra_pucch;

  cfra_multi_ue_rar_test()
  {
    cell_config_builder_params bparams;
    auto                       cell_req = sched_config_helper::make_default_sched_cell_configuration_request(bparams);
    cell_req.ran.ul_cfg_common.init_ul_bwp.rach_cfg_common->nof_cb_preambles_per_ssb = NOF_CB_PREAMBLES;
    // Dense CSI so the CFRA UE reliably has a PUCCH coinciding with a Msg3 candidate slot.
    if (cell_req.ran.init_bwp.csi.has_value()) {
      cell_req.ran.init_bwp.csi->csi_rs_period = csi_resource_periodicity::slots20;
    }
    add_cell(cell_req);

    auto ue_req = sched_config_helper::create_default_sched_ue_creation_request(
        cell_cfg().params, std::array<lcid_t, 3>{lcid_t::LCID_SRB1, lcid_t::LCID_SRB2, lcid_t::LCID_MIN_DRB});
    ue_req.crnti              = cfra_tc_rnti;
    ue_req.ue_index           = cfra_ue_index;
    ue_req.starts_in_fallback = true;
    ue_req.cfra_enabled       = true;
    ue_req.ul_ccch_slot_rx    = std::nullopt;
    add_ue(ue_req);
  }

  static void TearDownTestSuite()
  {
    EXPECT_TRUE(saw_cbra_msg3_with_cfra_pucch)
        << "No iteration scheduled the CBRA Msg3 in a slot where the CFRA UE had a PUCCH; the per-UE avoidance "
           "evidence is missing";
  }

  const du_ue_index_t cfra_ue_index    = to_du_ue_index(0);
  const rnti_t        cfra_tc_rnti     = to_rnti(0x4601);
  const rnti_t        cbra_tc_rnti     = to_rnti(0x4602);
  const unsigned      cbra_preamble_id = 0;
};

bool cfra_multi_ue_rar_test::saw_cbra_msg3_with_cfra_pucch = false;

TEST_P(cfra_multi_ue_rar_test, cfra_pucch_does_not_block_other_ue_msg3_in_same_rar)
{
  // Sweep the RACH trigger across the periodic-CSI grid to vary the CFRA-PUCCH/Msg3 alignment.
  for (unsigned i = 0; i != GetParam(); ++i) {
    run_slot();
  }

  // Single RAR grouping one CFRA and one CBRA preamble in the same occasion (same RA-RNTI).
  const unsigned cfra_preamble_id =
      cell_cfg().params.ul_cfg_common.init_ul_bwp.rach_cfg_common->nof_cb_preambles_per_ssb;
  const std::vector<rach_indication_message::preamble> preambles = {
      test_helper::create_preamble(cfra_preamble_id, cfra_tc_rnti),
      test_helper::create_preamble(cbra_preamble_id, cbra_tc_rnti)};
  sched->handle_rach_indication(test_helper::create_rach_indication(next_slot_rx(), preambles));

  bool cfra_msg3_seen = false;
  bool cbra_msg3_seen = false;
  for (unsigned i = 0; i != 40; ++i) {
    run_slot();
    const auto& res            = *last_sched_result();
    const bool  cfra_has_pucch = find_ue_pucch(cfra_tc_rnti, res.ul.pucchs) != nullptr;
    if (find_ue_pusch(cfra_tc_rnti, res.ul.puschs) != nullptr) {
      cfra_msg3_seen = true;
      EXPECT_FALSE(cfra_has_pucch) << "CFRA Msg3 shares a slot with the CFRA UE's PUCCH (rach_lead=" << GetParam()
                                   << ")";
    }
    if (find_ue_pusch(cbra_tc_rnti, res.ul.puschs) != nullptr) {
      cbra_msg3_seen = true;
      // The CBRA UE has no dedicated config, so it never has a PUCCH; if it is scheduled in a slot where the CFRA
      // UE does have one, the per-UE avoidance correctly served the CBRA UE without being blocked by the CFRA UE.
      if (cfra_has_pucch) {
        saw_cbra_msg3_with_cfra_pucch = true;
      }
    }
  }

  EXPECT_TRUE(cfra_msg3_seen) << "CFRA Msg3 was not scheduled (rach_lead=" << GetParam() << ")";
  EXPECT_TRUE(cbra_msg3_seen) << "CBRA Msg3 was not scheduled (rach_lead=" << GetParam() << ")";
}

INSTANTIATE_TEST_SUITE_P(cfra_multi_ue_sweep, cfra_multi_ue_rar_test, ::testing::Range(0U, 20U));
