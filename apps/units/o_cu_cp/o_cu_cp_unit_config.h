// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#pragma once

#include "cu_cp/cu_cp_unit_config.h"
#include "e2/o_cu_cp_e2_config.h"
#include "ocudu/e2/e2_cu_metrics_connector.h"
#include "ocudu/xnap/gateways/xnc_connection_gateway.h"

namespace ocudu {

/// O-RAN CU-CP application unit configuration.
struct o_cu_cp_unit_config {
  cu_cp_unit_config cucp_cfg;
  o_cu_cp_e2_config e2_cfg;
};

/// O-RAN CU-CP build dependencies.
struct o_cu_cp_unit_dependencies {
  ocucp::cu_cp_executor_mapper*                executor_mapper        = nullptr;
  timer_manager*                               timers                 = nullptr;
  dlt_pcap*                                    ngap_pcap              = nullptr;
  io_broker*                                   broker                 = nullptr;
  e2_connection_client*                        e2_gw                  = nullptr;
  app_services::metrics_notifier*              metrics_notifier       = nullptr;
  app_services::remote_server_metrics_gateway* remote_metrics_gateway = nullptr;
  std::vector<ocucp::xnc_connection_gateway*>  xnc_gws;
};

} // namespace ocudu
