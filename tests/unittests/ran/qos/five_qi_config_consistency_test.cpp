// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

/// \file
/// \brief Cross-source consistency test for the per-5QI radio-bearer configuration.
///
/// A 5QI missing from any of the DU, CU-CP or CU-UP maps causes DRB setup to be rejected (no fallback), so the three
/// configuration sources must stay aligned. This test guards against silent drift between them (see WP7/T3 in
/// 5QI_Improvement_Specifications.md).

#include "ocudu/cu_cp/cu_cp_configuration_helpers.h"
#include "ocudu/cu_up/cu_up_configuration_helpers.h"
#include "ocudu/du/du_high/du_qos_config_helpers.h"
#include "ocudu/ran/qos/five_qi_qos_mapping.h"
#include <gtest/gtest.h>
#include <set>

using namespace ocudu;

namespace {

/// Returns true if the CU-CP PDCP rlc_mode is consistent with the DU RLC mode.
bool pdcp_rlc_mode_matches(pdcp_rlc_mode pdcp_mode, rlc_mode du_mode)
{
  switch (du_mode) {
    case rlc_mode::am:
      return pdcp_mode == pdcp_rlc_mode::am;
    case rlc_mode::um_bidir:
    case rlc_mode::um_unidir_ul:
    case rlc_mode::um_unidir_dl:
      return pdcp_mode == pdcp_rlc_mode::um;
    case rlc_mode::tm:
    default:
      return false;
  }
}

class five_qi_config_consistency_test : public ::testing::Test
{
protected:
  const std::map<five_qi_t, ocucp::cu_cp_qos_config> cu_cp_qos = config_helpers::make_default_cu_cp_qos_config_list();
  const std::map<five_qi_t, odu::du_qos_config>      du_qos =
      config_helpers::make_default_du_qos_config_list(/* warn_on_drop */ true, /* rlc_metrics_report */ 0);
  const std::map<five_qi_t, ocuup::cu_up_qos_config> cu_up_qos =
      config_helpers::make_default_cu_up_qos_config_list(/* warn_on_drop */ true,
                                                         /* metrics_period */ timer_duration{0},
                                                         /* test_mode */ false);

  std::set<five_qi_t> all_five_qis() const
  {
    std::set<five_qi_t> five_qis;
    for (const auto& [five_qi, cfg] : cu_cp_qos) {
      five_qis.insert(five_qi);
    }
    for (const auto& [five_qi, cfg] : du_qos) {
      five_qis.insert(five_qi);
    }
    for (const auto& [five_qi, cfg] : cu_up_qos) {
      five_qis.insert(five_qi);
    }
    return five_qis;
  }
};

// (a) Every 5QI present in any map must be present in all three maps.
TEST_F(five_qi_config_consistency_test, every_five_qi_is_present_in_all_three_maps)
{
  for (five_qi_t five_qi : all_five_qis()) {
    EXPECT_EQ(cu_cp_qos.count(five_qi), 1U) << "5QI " << five_qi_to_uint(five_qi) << " missing from CU-CP map";
    EXPECT_EQ(du_qos.count(five_qi), 1U) << "5QI " << five_qi_to_uint(five_qi) << " missing from DU map";
    EXPECT_EQ(cu_up_qos.count(five_qi), 1U) << "5QI " << five_qi_to_uint(five_qi) << " missing from CU-UP map";
  }
}

// (b) CU-CP PDCP rlc_mode must match the DU RLC mode for every 5QI present in both maps.
TEST_F(five_qi_config_consistency_test, cu_cp_pdcp_rlc_mode_matches_du_rlc_mode)
{
  for (const auto& [five_qi, du_cfg] : du_qos) {
    auto cu_cp_it = cu_cp_qos.find(five_qi);
    if (cu_cp_it == cu_cp_qos.end()) {
      continue; // covered by the presence test
    }
    EXPECT_TRUE(pdcp_rlc_mode_matches(cu_cp_it->second.pdcp.rlc_mode, du_cfg.rlc.mode))
        << "5QI " << five_qi_to_uint(five_qi) << " has a PDCP-vs-RLC mode contradiction";
  }
}

// (c) Every configured 5QI must exist in the standardized characteristics mapping.
TEST_F(five_qi_config_consistency_test, every_configured_five_qi_has_standardized_characteristics)
{
  for (five_qi_t five_qi : all_five_qis()) {
    EXPECT_NE(get_5qi_to_qos_characteristics_mapping(five_qi), nullptr)
        << "5QI " << five_qi_to_uint(five_qi) << " has no standardized QoS characteristics";
  }
}

// (d) 5QI 75 is not standardized for bearer configuration (TS 23.501 NOTE 14) and must be absent from all maps.
TEST_F(five_qi_config_consistency_test, five_qi_75_is_absent_from_all_maps)
{
  const five_qi_t five_qi_75 = uint_to_five_qi(75);
  EXPECT_EQ(cu_cp_qos.count(five_qi_75), 0U) << "5QI 75 must not be present in the CU-CP map";
  EXPECT_EQ(du_qos.count(five_qi_75), 0U) << "5QI 75 must not be present in the DU map";
  EXPECT_EQ(cu_up_qos.count(five_qi_75), 0U) << "5QI 75 must not be present in the CU-UP map";
}

} // namespace
