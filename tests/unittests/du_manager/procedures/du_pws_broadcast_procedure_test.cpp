// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#include "../du_manager_test_helpers.h"
#include "ocudu/asn1/rrc_nr/sys_info.h"
#include "ocudu/du/du_cell_config_helpers.h"
#include "ocudu/du/du_high/du_manager/du_manager_factory.h"
#include "ocudu/ran/sib/system_info_config.h"
#include "ocudu/support/async/async_test_utils.h"
#include "ocudu/support/error_handling.h"
#include "ocudu/support/executors/task_worker.h"
#include <gtest/gtest.h>

using namespace ocudu;
using namespace odu;

namespace {

/// A cell configured with a reserved (dormant) SI-message occasion for SIB6, but no etws_cfg content -- i.e. the
/// SI-message requires activation and has no matching entry in si_config->sibs yet.
du_cell_config make_cell_config_with_dormant_pws_si_message()
{
  du_cell_config cfg = config_helpers::make_default_du_cell_config();

  cfg.si.si_config.emplace();
  cfg.si.si_config->si_window_len_slots = 10;

  si_message_sched_info si_msg;
  si_msg.sib_mapping_info       = {sib_type::sib6};
  si_msg.si_period_radio_frames = 32;
  si_msg.requires_activation    = true;
  cfg.si.si_config->si_sched_info.push_back(si_msg);

  return cfg;
}

/// Builds a minimal, validly-packed SIB6 PDU, as if it had come from the CU over F1AP.
byte_buffer pack_valid_sib6_pdu()
{
  asn1::rrc_nr::sib6_s sib6;
  sib6.msg_id.from_number(0x1112);
  sib6.serial_num.from_number(0x3210);
  sib6.warning_type.from_number(0x8000);

  byte_buffer   buf;
  asn1::bit_ref bref{buf};
  report_fatal_error_if_not(sib6.pack(bref) == asn1::OCUDUASN_SUCCESS, "Failed to pack test SIB6");
  return buf;
}

/// Builds a Write-Replace Warning request carrying a single, validly-packed SIB6 PDU, targeting cell 0.
write_replace_warning_information make_sib6_write_replace_warning_request()
{
  write_replace_warning_information req;
  req.sib_type = 6;
  req.sib_msgs.push_back(pack_valid_sib6_pdu());
  req.repeat_period            = std::chrono::seconds{60};
  req.nof_broadcasts_requested = 4;
  req.cells                    = {du_cell_index_t::MIN_DU_CELL_INDEX};
  return req;
}

class du_pws_broadcast_procedure_test : public ::testing::Test
{
protected:
  explicit du_pws_broadcast_procedure_test(du_cell_config cell_cfg = config_helpers::make_default_du_cell_config()) :
    cell_cfgs({std::move(cell_cfg)}),
    dependencies(cell_cfgs),
    du_mng(create_du_manager(dependencies.params))
  {
    dependencies.f1ap.wait_f1_setup.result.value().cells_to_activate.resize(1);
    dependencies.f1ap.wait_f1_setup.result.value().cells_to_activate[0].cgi = cell_cfgs[0].nr_cgi;
    dependencies.f1ap.wait_f1_setup.ready_ev.set();
    dependencies.f1ap.wait_f1_removal.ready_ev.set();
    dependencies.mac.mac_cell.wait_start.ready_ev.set();
    dependencies.mac.mac_cell.wait_stop.ready_ev.set();

    du_mng->get_controller().start();
  }
  ~du_pws_broadcast_procedure_test() override
  {
    std::atomic<bool> done{false};
    worker.push_task_blocking([this, &done]() {
      du_mng->get_controller().stop();
      done = true;
    });
    while (not done) {
      dependencies.worker.run_pending_tasks();
      std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    worker.wait_pending_tasks();
  }

  task_worker                 worker{"worker", 16};
  std::vector<du_cell_config> cell_cfgs;
  du_manager_test_bench       dependencies;
  std::unique_ptr<du_manager> du_mng;
};

/// Fixture whose cell has a statically-provisioned, dormant SI-message occasion for SIB6.
class du_pws_broadcast_procedure_provisioned_test : public du_pws_broadcast_procedure_test
{
protected:
  du_pws_broadcast_procedure_provisioned_test() :
    du_pws_broadcast_procedure_test(make_cell_config_with_dormant_pws_si_message())
  {
  }
};

} // namespace

TEST_F(du_pws_broadcast_procedure_test, when_cell_not_provisioned_for_sib_type_then_it_is_not_accepted)
{
  write_replace_warning_information req;
  req.sib_type = 6;
  req.sib_msgs.push_back(byte_buffer::create({0x1, 0x2, 0x3}).value());
  req.repeat_period            = std::chrono::seconds{60};
  req.nof_broadcasts_requested = 4;
  req.cells                    = {du_cell_index_t::MIN_DU_CELL_INDEX};

  // The default cell config has no static SI window for SIB6/7/8 (no etws_cfg/cmas_cfg provisioned).
  async_task<std::vector<du_cell_index_t>> t =
      du_mng->get_f1ap_event_handler().get_pws_handler().handle_write_replace_warning(req);
  lazy_task_launcher<std::vector<du_cell_index_t>> launcher{t};

  ASSERT_TRUE(t.ready());
  ASSERT_TRUE(t.get().empty());
  ASSERT_FALSE(dependencies.mac.mac_cell.last_cell_recfg_req.has_value());
}

TEST_F(du_pws_broadcast_procedure_provisioned_test,
      when_first_write_replace_warning_is_accepted_then_sib1_broadcast_status_is_activated)
{
  write_replace_warning_information req = make_sib6_write_replace_warning_request();

  async_task<std::vector<du_cell_index_t>> t =
      du_mng->get_f1ap_event_handler().get_pws_handler().handle_write_replace_warning(req);
  lazy_task_launcher<std::vector<du_cell_index_t>> launcher{t};

  ASSERT_TRUE(t.ready());
  ASSERT_EQ(t.get(), std::vector<du_cell_index_t>{du_cell_index_t::MIN_DU_CELL_INDEX});

  // The warning content is pushed straight to MAC, as before...
  ASSERT_TRUE(dependencies.mac.mac_cell.last_cell_recfg_req.has_value());
  EXPECT_TRUE(dependencies.mac.mac_cell.last_cell_recfg_req->new_si_pdu_info.has_value());

  // ...and, since this is the first Write-Replace Warning for this SI-message, SIB1 is repacked and pushed too, with
  // si-BroadcastStatus flipped from notBroadcasting to broadcasting.
  ASSERT_TRUE(dependencies.mac.mac_cell.last_cell_recfg_req->new_sys_info.has_value());
  const byte_buffer& sib1_pdu = dependencies.mac.mac_cell.last_cell_recfg_req->new_sys_info->sib1;

  asn1::cbit_ref       bref{sib1_pdu};
  asn1::rrc_nr::sib1_s sib1;
  ASSERT_EQ(sib1.unpack(bref), asn1::OCUDUASN_SUCCESS);
  ASSERT_TRUE(sib1.si_sched_info_present);
  ASSERT_EQ(sib1.si_sched_info.sched_info_list.size(), 1);
  EXPECT_EQ(sib1.si_sched_info.sched_info_list[0].si_broadcast_status.value,
           asn1::rrc_nr::sched_info_s::si_broadcast_status_opts::broadcasting);
}

TEST_F(du_pws_broadcast_procedure_provisioned_test,
      when_repeat_write_replace_warning_is_received_then_sib1_is_not_repacked_again)
{
  write_replace_warning_information req = make_sib6_write_replace_warning_request();

  {
    async_task<std::vector<du_cell_index_t>> t =
        du_mng->get_f1ap_event_handler().get_pws_handler().handle_write_replace_warning(req);
    lazy_task_launcher<std::vector<du_cell_index_t>> launcher{t};
    ASSERT_TRUE(t.ready());
  }
  ASSERT_TRUE(dependencies.mac.mac_cell.last_cell_recfg_req.has_value());
  ASSERT_TRUE(dependencies.mac.mac_cell.last_cell_recfg_req->new_sys_info.has_value());
  dependencies.mac.mac_cell.last_cell_recfg_req.reset();

  // A second, repeat broadcast for the same (already activated) SI-message...
  async_task<std::vector<du_cell_index_t>> t2 =
      du_mng->get_f1ap_event_handler().get_pws_handler().handle_write_replace_warning(req);
  lazy_task_launcher<std::vector<du_cell_index_t>> launcher2{t2};

  ASSERT_TRUE(t2.ready());
  ASSERT_EQ(t2.get(), std::vector<du_cell_index_t>{du_cell_index_t::MIN_DU_CELL_INDEX});

  // ...still pushes the (repeated) warning content...
  ASSERT_TRUE(dependencies.mac.mac_cell.last_cell_recfg_req.has_value());
  EXPECT_TRUE(dependencies.mac.mac_cell.last_cell_recfg_req->new_si_pdu_info.has_value());
  // ...but does not needlessly repack/re-push SIB1 again, since si-BroadcastStatus was already broadcasting.
  EXPECT_FALSE(dependencies.mac.mac_cell.last_cell_recfg_req->new_sys_info.has_value());
}
