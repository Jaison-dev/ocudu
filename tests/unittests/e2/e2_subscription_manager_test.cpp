// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#include <gtest/gtest.h>

#define private public
#include "../../../lib/e2/common/e2_subscription_manager_impl.h"
#undef private

#include "ocudu/e2/e2_event_manager.h"
#include "ocudu/e2/e2_messages.h"
#include "ocudu/support/executors/sync_task_executor.h"
#include "ocudu/support/timers.h"

using namespace ocudu;

class e2_subscription_manager_test : public ::testing::Test
{
protected:
  void SetUp() override {}
  void TearDown() override {}
};

TEST_F(e2_subscription_manager_test, when_event_source_missing_on_delete_then_no_crash)
{
  auto&                        logger = ocudulog::fetch_basic_logger("TEST");
  e2sm_manager                 e2sm_mngr(logger);
  e2_subscription_manager_impl manager(e2sm_mngr);

  timer_manager timer_mng;
  class dummy_executor : public task_executor
  {
  public:
    bool execute(unique_task task) override
    {
      task();
      return true;
    }
    bool defer(unique_task task) override
    {
      task();
      return true;
    }
  };
  dummy_executor    exec;
  timer_factory     tf(timer_mng, exec);
  e2_event_manager  event_manager(tf);

  e2_subscription_t sub;
  sub.subscription_info.request_id.ric_requestor_id = 123;
  sub.subscription_info.request_id.ric_instance_id  = 456;
  manager.subscriptions[{123, 456}]                 = std::move(sub);

  asn1::e2ap::ric_sub_delete_request_s msg;
  msg->ric_request_id.ric_requestor_id = 123;
  msg->ric_request_id.ric_instance_id  = 456;

  manager.stop_subscription(msg->ric_request_id, event_manager, msg);

  EXPECT_EQ(manager.subscriptions.count({123, 456}), 0);
}
