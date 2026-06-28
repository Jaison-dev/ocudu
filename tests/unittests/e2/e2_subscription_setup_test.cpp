// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#include "common/e2ap_asn1_packer.h"
#include "lib/e2/common/e2ap_asn1_utils.h"
#include "tests/unittests/e2/common/e2_test_helpers.h"
#include "ocudu/asn1/asn1_utils.h"
#include "ocudu/e2/e2_event_manager.h"
#include "ocudu/support/async/async_test_utils.h"
#include "ocudu/support/async/coroutine.h"
#include "ocudu/support/test_utils.h"
#include <gtest/gtest.h>

using namespace ocudu;
/// Test successful cu-cp initiated e2 setup procedure
TEST_F(e2_test_subscriber, when_e2_subscription_request_correct_sent_subscription_response)
{
  using namespace asn1::e2ap;
  // Action 1: Create valid e2 message
  uint8_t e2ap_sub_req[] = {0x00, 0x08, 0x40, 0x2b, 0x00, 0x00, 0x03, 0x00, 0x1d, 0x00, 0x05, 0x00,
                            0x00, 0x7b, 0x00, 0x15, 0x00, 0x05, 0x00, 0x02, 0x00, 0x01, 0x00, 0x1e,
                            0x00, 0x15, 0x00, 0x04, 0x01, 0x02, 0x03, 0x04, 0x00, 0x00, 0x13, 0x40,
                            0x0a, 0x60, 0x01, 0x00, 0x04, 0x01, 0x02, 0x03, 0x04, 0x02, 0x00};

  byte_buffer e2ap_sub_req_buf = byte_buffer::create(e2ap_sub_req, e2ap_sub_req + sizeof(e2ap_sub_req)).value();
  packer->handle_packed_pdu(std::move(e2ap_sub_req_buf));

  e2_message& msg = e2_client->last_tx_e2_pdu;
  ASSERT_EQ(msg.pdu.type().value, asn1::e2ap::e2ap_pdu_c::types_opts::successful_outcome);
  e2_subscription_mngr->stop();
  e2->handle_e2_disconnection_request();
}
TEST_F(e2_test_subscriber, when_e2_subscription_request_received_start_indication_procedure)
{
  using namespace asn1::e2ap;
  // Action 1: Create valid e2 message
  uint8_t e2ap_sub_req[] = {0x00, 0x08, 0x40, 0x2b, 0x00, 0x00, 0x03, 0x00, 0x1d, 0x00, 0x05, 0x00,
                            0x00, 0x7b, 0x00, 0x15, 0x00, 0x05, 0x00, 0x02, 0x00, 0x01, 0x00, 0x1e,
                            0x00, 0x15, 0x00, 0x04, 0x01, 0x02, 0x03, 0x04, 0x00, 0x00, 0x13, 0x40,
                            0x0a, 0x60, 0x01, 0x00, 0x04, 0x01, 0x02, 0x03, 0x04, 0x02, 0x00};

  byte_buffer e2ap_sub_req_buf = byte_buffer::create(e2ap_sub_req, e2ap_sub_req + sizeof(e2ap_sub_req)).value();
  packer->handle_packed_pdu(std::move(e2ap_sub_req_buf));

  e2_message& msg = e2_client->last_tx_e2_pdu;
  ASSERT_EQ(msg.pdu.type().value, asn1::e2ap::e2ap_pdu_c::types_opts::successful_outcome);
  for (int i = 0; i < 1500; i++) {
    this->tick();
  }
  e2_message& msg1 = e2_client->last_tx_e2_pdu;
  ASSERT_EQ(msg1.pdu.init_msg().value.type(), e2ap_elem_procs_o::init_msg_c::types_opts::ric_ind);
  e2_subscription_mngr->stop();
  e2->handle_e2_disconnection_request();
}

TEST_F(e2_test_subscriber, start_indication_procedure_check_contents)
{
  using namespace asn1::e2ap;
  // subscription info
  e2_subscription_info_t sub_info        = {};
  sub_info.report_period                 = 1000;
  sub_info.request_id.ric_instance_id    = 1;
  sub_info.request_id.ric_requestor_id   = 2;
  ric_action_t                    action = {};
  asn1::unbounded_octstring<true> action_def;
  action_def.from_number(01020304);
  std::unique_ptr<e2sm_report_service> report_service =
      e2sm_mngr->get_e2sm_interface("1.3.6.1.4.1.53148.1.2.2.2")->get_e2sm_report_service(action_def);
  sub_info.action_list.push_back(
      {action_def.deep_copy().value(), 1, asn1::e2ap::ric_action_type_e::report, std::move(report_service)});
  std::unique_ptr<e2_event_manager> ev_mng = std::make_unique<e2_event_manager>(factory);
  ev_mng->add_sub_del_req(sub_info.request_id, factory);
  auto task = launch_async<e2ap_indication_procedure>(*msg_notifier, *ev_mng, sub_info, test_logger);

  ASSERT_FALSE(task.ready());
  for (int i = 0; i < 1500; i++) {
    this->tick();
  }

  asn1::cbit_ref                 bref1(msg_notifier->last_e2_msg.pdu.init_msg().value.ric_ind()->ric_ind_msg);
  asn1::e2sm::e2sm_kpm_ind_msg_s ind_msg1 = {};
  if (ind_msg1.unpack(bref1) != asn1::OCUDUASN_SUCCESS) {
    printf("Couldn't unpack E2 PDU");
  }
  ASSERT_EQ(ind_msg1.ind_msg_formats.type(),
            asn1::e2sm::e2sm_kpm_ind_msg_s::ind_msg_formats_c_::types_opts::ind_msg_format2);

  ASSERT_EQ(ind_msg1.ind_msg_formats.ind_msg_format2().granul_period, 10);
  // If no conditions provided in the RIC Subscription Request, then we fill it with no_label
  for (auto& meas_item : ind_msg1.ind_msg_formats.ind_msg_format2().meas_cond_ue_id_list) {
    for (auto match_cond_it : meas_item.matching_cond) {
      ASSERT_EQ(match_cond_it.matching_cond_choice.meas_label().no_label_present, true);
    }
  }
  e2->handle_e2_disconnection_request();
}

TEST_F(e2_test_subscriber, start_subscription_then_delete_subscription)
{
  using namespace asn1::e2ap;
  // Action 1: Create valid e2 message
  uint8_t e2ap_sub_req[] = {0x00, 0x08, 0x40, 0x2b, 0x00, 0x00, 0x03, 0x00, 0x1d, 0x00, 0x05, 0x00,
                            0x00, 0x7b, 0x00, 0x15, 0x00, 0x05, 0x00, 0x02, 0x00, 0x01, 0x00, 0x1e,
                            0x00, 0x15, 0x00, 0x04, 0x01, 0x02, 0x03, 0x04, 0x00, 0x00, 0x13, 0x40,
                            0x0a, 0x60, 0x01, 0x00, 0x04, 0x01, 0x02, 0x03, 0x04, 0x02, 0x00};

  byte_buffer e2ap_sub_req_buf = byte_buffer::create(e2ap_sub_req, e2ap_sub_req + sizeof(e2ap_sub_req)).value();
  packer->handle_packed_pdu(std::move(e2ap_sub_req_buf));

  e2_message& msg = e2_client->last_tx_e2_pdu;
  ASSERT_EQ(msg.pdu.type().value, asn1::e2ap::e2ap_pdu_c::types_opts::successful_outcome);
  ASSERT_EQ(msg.pdu.successful_outcome().value.type(),
            e2ap_elem_procs_o::successful_outcome_c::types_opts::ric_sub_resp);

  uint8_t     sub_del_req[]   = {0x00, 0x09, 0x00, 0x12, 0x00, 0x00, 0x02, 0x00, 0x1d, 0x00, 0x05,
                                 0x00, 0x00, 0x7b, 0x00, 0x15, 0x00, 0x05, 0x00, 0x02, 0x00, 0x93};
  byte_buffer sub_del_req_buf = byte_buffer::create(sub_del_req, sub_del_req + sizeof(sub_del_req)).value();

  packer->handle_packed_pdu(std::move(sub_del_req_buf));

  e2_message& msg1 = e2_client->last_tx_e2_pdu;
  ASSERT_EQ(msg1.pdu.type().value, asn1::e2ap::e2ap_pdu_c::types_opts::successful_outcome);
  ASSERT_EQ(msg1.pdu.successful_outcome().value.type(),
            e2ap_elem_procs_o::successful_outcome_c::types_opts::ric_sub_delete_resp);
  e2->handle_e2_disconnection_request();
}

TEST_F(e2_test_subscriber, when_start_subscription_called_twice_on_active_ric_request_id_then_second_call_is_ignored)
{
  using namespace asn1::e2ap;

  const uint8_t e2ap_sub_req[] = {0x00, 0x08, 0x40, 0x2b, 0x00, 0x00, 0x03, 0x00, 0x1d, 0x00, 0x05, 0x00,
                                  0x00, 0x7b, 0x00, 0x15, 0x00, 0x05, 0x00, 0x02, 0x00, 0x01, 0x00, 0x1e,
                                  0x00, 0x15, 0x00, 0x04, 0x01, 0x02, 0x03, 0x04, 0x00, 0x00, 0x13, 0x40,
                                  0x0a, 0x60, 0x01, 0x00, 0x04, 0x01, 0x02, 0x03, 0x04, 0x02, 0x00};

  byte_buffer sub_req = byte_buffer::create(e2ap_sub_req, e2ap_sub_req + sizeof(e2ap_sub_req)).value();
  packer->handle_packed_pdu(std::move(sub_req));

  ASSERT_EQ(e2_client->last_tx_e2_pdu.pdu.type().value, e2ap_pdu_c::types_opts::successful_outcome);

  for (int i = 0; i < 5; ++i) {
    tick();
  }

  const ric_sub_resp_s&              sub_resp = e2_client->last_tx_e2_pdu.pdu.successful_outcome().value.ric_sub_resp();
  const asn1::e2ap::ric_request_id_s request_id  = sub_resp->ric_request_id;
  const uint16_t                     ran_func_id = sub_resp->ran_function_id;

  // A second start_subscription() for an already-active RIC request ID must be rejected. The event manager and notifier
  // passed here are never used, since the call is rejected before they are accessed.
  e2_event_manager      duplicate_ev_mng(factory);
  dummy_e2_pdu_notifier duplicate_notifier(nullptr);
  ASSERT_FALSE(
      e2_subscription_mngr->start_subscription(request_id, ran_func_id, duplicate_ev_mng, duplicate_notifier, factory));

  for (int i = 0; i < 5; ++i) {
    tick();
  }

  ASSERT_EQ(e2_client->last_tx_e2_pdu.pdu.init_msg().value.type(), e2ap_elem_procs_o::init_msg_c::types_opts::ric_ind);

  e2_subscription_mngr->stop();
  e2->handle_e2_disconnection_request();
}

TEST_F(e2_test_subscriber, when_duplicate_ric_subscription_request_reuses_active_request_id_then_rejects_without_crash)
{
  using namespace asn1::e2ap;

  const uint8_t e2ap_sub_req[] = {0x00, 0x08, 0x40, 0x2b, 0x00, 0x00, 0x03, 0x00, 0x1d, 0x00, 0x05, 0x00,
                                  0x00, 0x7b, 0x00, 0x15, 0x00, 0x05, 0x00, 0x02, 0x00, 0x01, 0x00, 0x1e,
                                  0x00, 0x15, 0x00, 0x04, 0x01, 0x02, 0x03, 0x04, 0x00, 0x00, 0x13, 0x40,
                                  0x0a, 0x60, 0x01, 0x00, 0x04, 0x01, 0x02, 0x03, 0x04, 0x02, 0x00};

  byte_buffer first_sub_req = byte_buffer::create(e2ap_sub_req, e2ap_sub_req + sizeof(e2ap_sub_req)).value();
  packer->handle_packed_pdu(std::move(first_sub_req));

  ASSERT_EQ(e2_client->last_tx_e2_pdu.pdu.type().value, e2ap_pdu_c::types_opts::successful_outcome);
  ASSERT_EQ(e2_client->last_tx_e2_pdu.pdu.successful_outcome().value.type(),
            e2ap_elem_procs_o::successful_outcome_c::types_opts::ric_sub_resp);

  for (int i = 0; i < 30; ++i) {
    tick();
  }

  byte_buffer duplicate_sub_req = byte_buffer::create(e2ap_sub_req, e2ap_sub_req + sizeof(e2ap_sub_req)).value();
  packer->handle_packed_pdu(std::move(duplicate_sub_req));

  ASSERT_EQ(e2_client->last_tx_e2_pdu.pdu.type().value, e2ap_pdu_c::types_opts::unsuccessful_outcome);
  ASSERT_EQ(e2_client->last_tx_e2_pdu.pdu.unsuccessful_outcome().value.type(),
            e2ap_elem_procs_o::unsuccessful_outcome_c::types_opts::ric_sub_fail);

  for (int i = 0; i < 30; ++i) {
    tick();
  }

  ASSERT_EQ(e2_client->last_tx_e2_pdu.pdu.init_msg().value.type(), e2ap_elem_procs_o::init_msg_c::types_opts::ric_ind);

  e2_subscription_mngr->stop();
  e2->handle_e2_disconnection_request();
}
