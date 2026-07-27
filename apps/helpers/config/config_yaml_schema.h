// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#pragma once

#include "ocudu/support/config_schema.h"
#include <string>

namespace ocudu {
namespace app_helpers {

/// \brief Generates a YAML Schema document describing the configuration captured in \c root.
///
/// The output follows the ASDF "YAML Schema" dialect (JSON Schema semantics serialised as YAML,
/// \c $schema: http://stsci.edu/schemas/yaml-schema/draft-01): every option becomes a typed property, sections
/// become nested objects, and list-of-struct options become arrays of objects. Required options are listed in the
/// enclosing object's \c required array and carry no default. This first version describes names, types, defaults
/// and descriptions; value constraints (ranges, enumerations) are added later.
///
/// \param root Fully-populated configuration-schema tree (see config_schema.h).
/// \param title Human-readable schema title.
/// \return The schema as a YAML document (ending in a newline).
std::string generate_yaml_config_schema(const config::schema_node& root, const std::string& title);

/// \brief Registers \c root as \c app's configuration-schema root and adds a --emit-config-schema option.
///
/// Combines \ref config::register_schema_root with a CLI11 option that emits the YAML schema built from \c root - to
/// the optional file-path argument, or to stdout - and exits. The schema is titled with \c root's description. The
/// option is registered directly on CLI11 rather than through the schema-aware helpers, so it does not itself appear
/// in the schema; it triggers on parse, before requirement checks, so the schema can be produced without a valid
/// configuration. This keeps the emit boilerplate out of the individual application main files.
///
/// \param app Application the schema root and option are attached to.
/// \param root Schema root node; kept alive by the caller. Its description is the schema title (see \ref schema_node).
void register_config_schema(CLI::App& app, config::schema_node& root);

} // namespace app_helpers
} // namespace ocudu
