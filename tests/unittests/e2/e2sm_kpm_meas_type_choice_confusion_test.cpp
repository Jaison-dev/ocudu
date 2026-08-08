// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#include <gtest/gtest.h>

#define private public
#include "lib/e2/e2sm/e2sm_kpm/e2sm_kpm_impl.h"
#undef private

#include "lib/e2/e2sm/e2sm_kpm/e2sm_kpm_asn1_packer.h"
#include "tests/unittests/e2/common/e2_test_helpers.h"

using namespace ocudu;
using namespace asn1::e2sm;

namespace {

void corrupt_meas_type_as_invalid_meas_name(meas_type_c& meas_type)
{
  meas_type.set_meas_id() = 1;
  uint8_t* raw = reinterpret_cast<uint8_t*>(&meas_type.c.buffer);
  *reinterpret_cast<uint64_t*>(raw)     = 1; 
  *reinterpret_cast<uint64_t*>(raw + 8) = 1;
}

}

class e2sm_kpm_meas_type_choice_confusion_test : public ::testing::Test
{
protected:
  void SetUp() override
  {
    ocudulog::init();
    du_meas_provider = std::make_unique<dummy_e2sm_kpm_du_meas_provider>();
    e2sm_kpm_packer  = std::make_unique<e2sm_kpm_asn1_packer>(*du_meas_provider);
    e2sm_kpm_iface   = std::make_unique<e2sm_kpm_impl>(test_logger, *e2sm_kpm_packer, *du_meas_provider);
  }

  void TearDown() override { ocudulog::flush(); }
  ocudulog::basic_logger&                          test_logger = ocudulog::fetch_basic_logger("TEST");
  std::unique_ptr<dummy_e2sm_kpm_du_meas_provider> du_meas_provider;
  std::unique_ptr<e2sm_kpm_asn1_packer>            e2sm_kpm_packer;
  std::unique_ptr<e2sm_kpm_impl>                   e2sm_kpm_iface;
};

TEST_F(e2sm_kpm_meas_type_choice_confusion_test, ric_subscription_with_meas_id_crashes_on_meas_name_access)
{
  meas_info_list_l meas_info_list;
  meas_info_item_s meas_info_item;
  meas_info_item.meas_type.set_meas_id() = 1;
  meas_info_list.push_back(meas_info_item);
  corrupt_meas_type_as_invalid_meas_name(meas_info_list[0].meas_type);
  (void)e2sm_kpm_iface->process_action_def_meas_info_list(meas_info_list, UE_LEVEL, false);
}
