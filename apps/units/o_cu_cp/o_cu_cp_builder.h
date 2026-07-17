// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#pragma once

#include "apps/services/metrics/metrics_config.h"
#include "apps/units/application_unit_commands.h"
#include "ocudu/cu_cp/o_cu_cp.h"

namespace ocudu {

namespace app_services {
class metrics_notifier;
class remote_server_metrics_gateway;
} // namespace app_services

namespace ocucp {
class cu_cp_executor_mapper;
} // namespace ocucp

class dlt_pcap;
class io_broker;
struct o_cu_cp_unit_config;
struct o_cu_cp_unit_dependencies;

template <typename ConnectorType, typename NotifierType, typename InterfaceType>
class e2_metric_connector_manager;
class e2_connection_client;

/// O-RAN CU-CP unit.
struct o_cu_cp_unit {
  std::unique_ptr<ocucp::o_cu_cp>           unit;
  application_unit_commands                 commands;
  std::vector<app_services::metrics_config> metrics;
};

/// Builds an O-RAN CU-CP unit with the given configuration and dependencies.
o_cu_cp_unit build_o_cu_cp(const o_cu_cp_unit_config& unit_cfg, const o_cu_cp_unit_dependencies& dependencies);

} // namespace ocudu
