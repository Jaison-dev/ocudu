// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#include <gtest/gtest.h>

#include "lib/e2/common/e2_impl.h"
#include "common/e2ap_asn1_packer.h"
#include "tests/unittests/e2/common/e2_test_helpers.h"

using namespace ocudu;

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
