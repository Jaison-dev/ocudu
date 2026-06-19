// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#include "lib/e2/procedures/e2ap_indication_procedure.h"
#include "tests/unittests/e2/common/e2_test_helpers.h"
#include "ocudu/e2/e2_event_manager.h"
#include "ocudu/support/async/coroutine.h"
#include <gtest/gtest.h>

using namespace ocudu;

namespace {

// timers.cpp caps durations at std::numeric_limits<unsigned>::max() / 2.
// E2SM KPM event triggers allow report_period up to 4294967295 (ASN.1 max).
constexpr uint64_t INVALID_REPORT_PERIOD_MS = 4294967295U;

} // namespace

class e2ap_indication_invalid_report_period_test : public ::testing::Test
{
protected:
  void SetUp() override
  {
    ocudulog::init();
    factory = timer_factory{timers, task_worker};
    ev_mng  = std::make_unique<e2_event_manager>(factory);
    msg_notifier = std::make_unique<dummy_e2_pdu_notifier>(nullptr);
  }

  void TearDown() override { ocudulog::flush(); }

  timer_manager                  timers;
  manual_task_worker             task_worker{64};
  timer_factory                  factory;
  std::unique_ptr<e2_event_manager>        ev_mng;
  std::unique_ptr<dummy_e2_pdu_notifier>   msg_notifier;
  ocudulog::basic_logger&        test_logger = ocudulog::fetch_basic_logger("TEST");
};

// Reproduces _bugs/timers_cpp_217_assertion/Bug_Report.md:
// e2ap_indication_procedure passes subscription.report_period to the transaction
// timeout timer without bounds checking; values above MAX_TIMER_DURATION abort in
// timers.cpp:217 (is_valid / duration assertion).
TEST_F(e2ap_indication_invalid_report_period_test, ric_subscription_with_excessive_report_period_crashes_in_timer_set)
{
  e2_subscription_info_t sub_info{};
  sub_info.request_id.ric_requestor_id = 2;
  sub_info.request_id.ric_instance_id  = 1;
  sub_info.report_period               = INVALID_REPORT_PERIOD_MS;

  ev_mng->add_sub_del_req(sub_info.request_id, factory);

  (void)launch_async<e2ap_indication_procedure>(*msg_notifier, *ev_mng, sub_info, test_logger);
}
