// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#include "o_cu_cp_builder.h"
#include "apps/helpers/metrics/metrics_helpers.h"
#include "apps/services/metrics/metrics_config.h"
#include "apps/units/o_cu_cp/cu_cp/metrics/cu_cp_metrics.h"
#include "apps/units/o_cu_cp/cu_cp/metrics/cu_cp_metrics_consumers.h"
#include "apps/units/o_cu_cp/cu_cp/metrics/cu_cp_metrics_producer.h"
#include "cu_cp/cu_cp_cmdline_commands.h"
#include "cu_cp/cu_cp_config_translators.h"
#include "e2/o_cu_cp_e2_config_translators.h"
#include "o_cu_cp_unit_config.h"
#include "o_cu_cp_unit_impl.h"
#include "ocudu/cu_cp/cu_cp.h"
#include "ocudu/cu_cp/cu_cp_executor_mapper.h"
#include "ocudu/cu_cp/o_cu_cp_config.h"
#include "ocudu/cu_cp/o_cu_cp_factory.h"
#include "ocudu/cu_up/cu_up_config.h"

using namespace ocudu;

/// Creates the metrics configuration and returns it.
static app_services::metrics_config
build_cu_cp_metrics_config(std::unique_ptr<cu_cp_metrics_producer_impl> metrics_notifier,
                           app_services::remote_server_metrics_gateway* remote_metrics_gateway,
                           const app_helpers::metrics_config&           metrics_cfg,
                           bool                                         e2_enabled,
                           e2_cu_metrics_notifier&                      e2_notifier)
{
  app_services::metrics_config cfg;

  cfg.metric_name = cu_cp_metrics_properties_impl().name();
  cfg.callback    = cu_cp_metrics_callback;
  cfg.producers.push_back(std::move(metrics_notifier));

  if (metrics_cfg.enable_json_metrics) {
    report_error_if_not(remote_metrics_gateway,
                        "Invalid remote server gateway for sending JSON metrics. Check that remote server is enabled");
    cfg.consumers.push_back(std::make_unique<cu_cp_metrics_consumer_json>(*remote_metrics_gateway));
  }
  if (metrics_cfg.enable_log_metrics) {
    cfg.consumers.push_back(
        std::make_unique<cu_cp_metrics_consumer_log>(app_helpers::fetch_logger_metrics_log_channel()));
  }
  if (e2_enabled) {
    cfg.consumers.push_back(std::make_unique<cu_cp_metrics_consumer_e2>(e2_notifier));
  }

  return cfg;
}

/// Creates the list of N2 client gateways and returns it.
static std::vector<std::unique_ptr<ocucp::n2_connection_client>>
create_n2_client_gateways(const cu_cp_unit_amf_config&           amf_cfg,
                          span<const cu_cp_unit_amf_config_item> extra_amfs,
                          const o_cu_cp_unit_dependencies&       dependencies)
{
  std::vector<std::unique_ptr<ocucp::n2_connection_client>> n2_clients;

  n2_clients.push_back(
      ocucp::create_n2_connection_client(generate_n2_client_config(amf_cfg.no_core,
                                                                   amf_cfg.amf,
                                                                   *dependencies.ngap_pcap,
                                                                   *dependencies.broker,
                                                                   dependencies.executor_mapper->n2_rx_executor())));

  for (const auto& amf : extra_amfs) {
    n2_clients.push_back(
        ocucp::create_n2_connection_client(generate_n2_client_config(amf_cfg.no_core,
                                                                     amf,
                                                                     *dependencies.ngap_pcap,
                                                                     *dependencies.broker,
                                                                     dependencies.executor_mapper->n2_rx_executor())));
  }
  return n2_clients;
}

/// Creates the CU-CP dependencies and returns them.
static ocucp::cu_cp_dependencies
create_cu_cp_dependencies(const o_cu_cp_unit_dependencies&                         dependencies,
                          cu_cp_metrics_report_notifier*                           metrics_notifier,
                          span<const std::unique_ptr<ocucp::n2_connection_client>> n2_clients)
{
  auto cu_cp_deps = ocucp::cu_cp_dependencies{
      .services =
          ocucp::cu_cp_dependencies::service_dependencies{.cu_cp_executor =
                                                              &dependencies.executor_mapper->ctrl_executor(),
                                                          .cu_cp_e2_exec = &dependencies.executor_mapper->e2_executor(),
                                                          .timers        = dependencies.timers},
      .ngap             = ocucp::cu_cp_dependencies::ngap_dependencies{.n2_gws = {}, .ng_setup_notifier = nullptr},
      .xnap             = ocucp::cu_cp_dependencies::xnap_dependencies{.xnc_gws = dependencies.xnc_gws},
      .metrics_notifier = metrics_notifier};

  cu_cp_deps.ngap.n2_gws.resize(n2_clients.size());
  for (unsigned i = 0, e = n2_clients.size(); i != e; ++i) {
    cu_cp_deps.ngap.n2_gws[i] = n2_clients[i].get();
  }

  return cu_cp_deps;
}

o_cu_cp_unit ocudu::build_o_cu_cp(const o_cu_cp_unit_config& unit_cfg, const o_cu_cp_unit_dependencies& dependencies)
{
  ocudu_assert(dependencies.executor_mapper, "Invalid CU-CP executor mapper");
  ocudu_assert(dependencies.ngap_pcap, "Invalid NGAP PCAP");
  ocudu_assert(dependencies.broker, "Invalid IO broker");
  ocudu_assert(dependencies.metrics_notifier, "Invalid metrics notifier");

  const bool is_e2_enabled = unit_cfg.e2_cfg.base_config.enable_unit_e2;

  if (is_e2_enabled) {
    ocudu_assert(!unit_cfg.cucp_cfg.amf_config.amf.supported_tas.empty() &&
                     !unit_cfg.cucp_cfg.amf_config.amf.supported_tas.front().plmn_list.empty(),
                 "CU-CP AMF config must have at least one supported TA with a PLMN");
  }

  o_cu_cp_unit ocucp;

  auto e2_metric_connectors = std::make_unique<e2_cu_metrics_connector_manager>();
  auto metrics_notifier     = std::make_unique<cu_cp_metrics_producer_impl>(*dependencies.metrics_notifier);

  // Build O-CU-CP configuration.
  auto o_cu_cp_cfg = ocucp::o_cu_cp_config{
      .cu_cp_cfg = generate_cu_cp_config(unit_cfg.cucp_cfg),
      .e2ap_cfg =
          unit_cfg.e2_cfg.base_config.enable_unit_e2
              ? generate_e2_config(unit_cfg.e2_cfg,
                                   unit_cfg.cucp_cfg.gnb_id,
                                   unit_cfg.cucp_cfg.amf_config.amf.supported_tas.front().plmn_list.front().plmn_id)
              : e2ap_configuration{}};

  // Build O-CU-CP dependencies.
  std::vector<std::unique_ptr<ocucp::n2_connection_client>> n2_clients =
      create_n2_client_gateways(unit_cfg.cucp_cfg.amf_config, unit_cfg.cucp_cfg.extra_amfs, dependencies);

  ocucp::o_cu_cp_dependencies ocu_dependencies{
      .cu_cp_deps         = create_cu_cp_dependencies(dependencies, metrics_notifier.get(), n2_clients),
      .e2_client          = is_e2_enabled ? dependencies.e2_gw : nullptr,
      .e2_cu_metric_iface = is_e2_enabled ? &e2_metric_connectors->get_e2_metrics_interface(0) : nullptr,
      .cu_cfg             = nullptr};

  ocucp.metrics.emplace_back(build_cu_cp_metrics_config(std::move(metrics_notifier),
                                                        dependencies.remote_metrics_gateway,
                                                        unit_cfg.cucp_cfg.metrics.common_metrics_cfg,
                                                        unit_cfg.e2_cfg.base_config.enable_unit_e2,
                                                        e2_metric_connectors->get_e2_metric_notifier(0)));

  // Create the unit.
  ocucp.unit = std::make_unique<o_cu_cp_unit_impl>(
      std::move(n2_clients), std::move(e2_metric_connectors), ocucp::create_o_cu_cp(o_cu_cp_cfg, ocu_dependencies));

  // Add the commands;
  ocucp.commands.cmdline.commands.push_back(
      std::make_unique<handover_app_command>(ocucp.unit->get_cu_cp().get_command_handler()));
  ocucp.commands.cmdline.commands.push_back(
      std::make_unique<cho_app_command>(ocucp.unit->get_cu_cp().get_command_handler(),
                                        std::chrono::milliseconds{unit_cfg.cucp_cfg.mobility_config.cho_timeout_ms}));
  ocucp.commands.cmdline.commands.push_back(
      std::make_unique<release_app_command>(ocucp.unit->get_cu_cp().get_command_handler()));

  return ocucp;
}
