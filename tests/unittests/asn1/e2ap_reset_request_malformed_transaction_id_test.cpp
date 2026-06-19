// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#include "ocudu/asn1/e2ap/e2ap.h"
#include <gtest/gtest.h>

using namespace asn1;
using namespace ocudu;

TEST(e2ap_reset_request_malformed_transaction_id_test,
     malformed_reset_request_with_oversized_transaction_id_is_rejected)
{
  const uint8_t malformed_reset_req[] = {0x00, 0x03, 0x00, 0x11, 0x00, 0x00, 0x02, 0x00, 0x31, 0x00, 0x05, 0x80,
                                         0x03, 0x00, 0xff, 0xff, 0x00, 0x01, 0x00, 0x01, 0x54};

  byte_buffer pdu = byte_buffer::create(malformed_reset_req, malformed_reset_req + sizeof(malformed_reset_req)).value();
  cbit_ref    bref(pdu);
  e2ap::e2ap_pdu_c e2ap_pdu;

  ASSERT_NE(e2ap_pdu.unpack(bref), OCUDUASN_SUCCESS);
}
