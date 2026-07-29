// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#include "du_ue_reset_procedure.h"
#include "../du_ue/du_ue_manager.h"
#include "await_all_ues.h"
#include "ue_deletion_procedure.h"

using namespace ocudu;
using namespace odu;

du_ue_reset_procedure::du_ue_reset_procedure(const std::vector<du_ue_index_t>&                  ues_to_reset_,
                                             du_ue_manager&                                     ue_mng_,
                                             const du_manager_params&                           du_params_,
                                             const std::optional<f1_reset_request::cause_type>& cause_) :
  ues_to_reset(ues_to_reset_), ue_mng(ue_mng_), du_params(du_params_), cause(cause_)
{
}

void du_ue_reset_procedure::operator()(coro_context<async_task<void>>& ctx)
{
  CORO_BEGIN(ctx);

  // Launch tasks to remove UEs in their respective schedulers.
  CORO_AWAIT(reset_ues());

  if (cause.has_value()) {
    // Trigger F1 Reset towards CU.
    CORO_AWAIT(du_params.f1ap.conn_mng.handle_f1_reset_request(f1_reset_request{ues_to_reset, cause.value()}));
  }

  CORO_RETURN();
}

async_task<void> du_ue_reset_procedure::reset_ues()
{
  if (ues_to_reset.empty()) {
    // Need to delete all UEs. Update ues_to_reset with current UEs.
    auto& ue_db = ue_mng.get_du_ues();
    ues_to_reset.reserve(ue_db.size());
    for (const auto& u : ue_db) {
      ues_to_reset.push_back(u.ue_index);
    }
  }

  return launch_async([this, i = 0U](coro_context<async_task<void>>& ctx) mutable {
    CORO_BEGIN(ctx);

    // Remove UEs from within their own task scheduler.
    // Note: This is needed to ensure sequential handling of the UE procedures and state. If a UE's removal
    // was already initiated by another procedure (e.g. an independent F1AP UE Context Release Command),
    // its ue_deletion_procedure instance here just no-ops (see ue_deletion_procedure::being_removed) or
    // gets discarded before ever running (see du_ue_manager::remove_ue, which clears pending tasks in the
    // UE's scheduler before finalizing the removal).
    CORO_AWAIT(delete_ues());

    // Confirm every UE has actually been removed. The await above is not sufficient on its own: a
    // discarded ue_deletion_procedure instance can make await_all_ues report completion before the UE,
    // which is actually being removed elsewhere, is really gone.
    for (; i != ues_to_reset.size(); ++i) {
      CORO_AWAIT(ue_mng.await_ue_removal(ues_to_reset[i]));
    }

    CORO_RETURN();
  });
}

async_task<void> du_ue_reset_procedure::delete_ues()
{
  return await_all_ues(ue_mng, ues_to_reset, [this](du_ue& u) {
    return launch_async<ue_deletion_procedure>(u.ue_index, ue_mng, du_params);
  });
}
