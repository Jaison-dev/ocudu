// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#include "common/e2ap_asn1_packer.h"
#include "tests/unittests/e2/common/e2_test_helpers.h"
#include <gtest/gtest.h>

using namespace ocudu;

// Reproduces _bugs/e2ap_indication_procedure_cpp_56_crash/Bug_Report.md:
// A duplicate RICsubscriptionRequest with an active RICrequestID used to call
// add_sub_del_req() again, destroying the running indication transaction and
// segfaulting in e2ap_indication_procedure when report_service was null.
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
