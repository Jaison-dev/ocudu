# Mobility Manager

The Mobility Manager orchestrates all UE mobility decisions and handover procedures within the CU-CP. It is notified by the Cell Measurement Manager when a neighbour cell becomes better and decides whether and how to trigger a handover.

Responsibilities:

- Evaluate measurement reports and select the handover target cell.
- Trigger intra-gNB (inter-DU) handovers directly via the DU Processor.
- Trigger inter-gNB handovers via the NGAP or XnAP layer.
- Trigger and manage Conditional Handover (CHO) preparation and execution.
- Report handover metrics via `mobility_manager_metrics_handler`.

The Mobility Manager interfaces with:
- `cell_meas_manager` — to receive neighbour-better events and to build CHO measurement configs.
- `ngap_repository` — to reach the NGAP layer for inter-gNB (N2) handovers.
- `xnap_repository` — to reach the XnAP layer for inter-gNB (Xn) handovers, including resolving Xn peers for inter-CU CHO candidates.
- `du_processor_repository` — to reach DU Processors for intra-gNB handovers and CGI lookups.
- `ue_manager` — to look up UE contexts.
- `cu_cp_mobility_command_handler` — implemented by `mobility_manager` itself; lets external callers (e.g. O&M/E2) drive `trigger_handover()` / `trigger_conditional_handover()` directly, bypassing the measurement-report path.

`mobility_manager` makes the handover decision and builds the request, but does not execute the resulting procedure itself: intra-CU handover is scheduled as an inline task on the UE's task scheduler, while inter-CU and Conditional Handover requests are handed off to `cu_cp_impl`, which launches the actual coroutine (`lib/cu_cp/routines/mobility/`). The diagrams below show `mobility_manager`'s role in each flow; see the [CU-CP](../README.md) main README for the full end-to-end sequence including the DU/AMF/peer-gNB signalling.

---

## Triggers

| Trigger | File | 3GPP reference |
|---------|------|----------------|
| Intra-gNB (Inter-DU) Handover | `routines/mobility/intra_cu_handover_routine.cpp` | TS 38.401 section 8.2.1.1 |
| Inter-gNB Handover (NGAP) | `routines/mobility/inter_cu_handover_source_routine.cpp` | TS 38.413 section 8.4 |
| Inter-gNB Handover (XnAP) | `routines/mobility/inter_cu_handover_source_routine.cpp`, `lib/xnap/procedures/xnap_source_handover_preparation_procedure.cpp` | TS 38.423 section 8.2 |
| Conditional Handover — Preparation | `routines/mobility/conditional_handover_coordinator_routine.cpp`, `conditional_handover_source_routine.cpp` | TS 38.331 section 5.3.5.13 |
| Conditional Handover — Execution | `routines/mobility/conditional_handover_target_routine.cpp` | TS 38.331 section 5.3.5.13 |

Other mobility routines launched from `cu_cp_impl` on the decisions below, not covered by a dedicated diagram in either README: `conditional_handover_cancellation_routine`, `conditional_handover_reconfiguration_routine`, `handover_reconfiguration_routine`, `intra_cu_handover_target_routine`, `inter_cu_handover_target_routine`, `inter_cu_handover_execution_target_routine`, `inter_cu_conditional_handover_source_completion_routine`, `inter_cu_conditional_handover_target_execution_routine` (all in `lib/cu_cp/routines/mobility/`).

### Intra-gNB (Inter-DU) Handover

Moves a UE between two DUs connected to the same CU-CP. `mobility_manager` resolves the target cell's CGI and hands the request to `cu_cp_notifier`, which schedules `intra_cu_handover_routine` on the UE's task scheduler to drive the F1AP UE Context Setup on the target DU and UE Context Release on the source DU.

```mermaid
sequenceDiagram
    participant CellMeas as Cell Meas Manager
    participant MobMgr as Mobility Manager
    participant DUP_TGT as DU Processor (Target)
    participant CUCPP as CU-CP

    CellMeas->>MobMgr: on_neighbor_better_than_spcell()
    Note over MobMgr: Trigger handover decision
    MobMgr->>DUP_TGT: get_cgi(neighbor_pci)
    Note over MobMgr: Build cu_cp_intra_cu_handover_request
    MobMgr->>CUCPP: on_intra_cu_handover_required()
    Note over CUCPP: Schedule intra_cu_handover_routine on UE task scheduler
```

### Inter-gNB Handover (NGAP / XnAP)

Hands over a UE to a neighbouring gNB. `mobility_manager` first checks whether an Xn peer exists for the target gNB-ID: if so it builds an XnAP handover request and hands it to the XnAP layer directly; otherwise it builds an NGAP Handover Preparation request and hands it to the NGAP layer (via the AMF).

```mermaid
sequenceDiagram
    participant CellMeas as Cell Meas Manager
    participant MobMgr as Mobility Manager
    participant NGAP
    participant XnAP

    CellMeas->>MobMgr: on_neighbor_better_than_spcell()
    Note over MobMgr: Trigger inter-gNB HO decision
    alt Xn peer found for target gNB-ID
        MobMgr->>XnAP: handle_handover_request_required()
        Note over XnAP: Run XnAP HO preparation procedure (direct to target gNB)
    else No Xn peer — fall back to NGAP
        MobMgr->>NGAP: handle_handover_preparation_request()
        Note over NGAP: Run NGAP HO preparation procedure (via AMF)
    end
```

### Conditional Handover (CHO) Preparation

Prepares one or more candidate target cells for a Conditional Handover, either from a measurement-driven decision, an explicit `trigger_conditional_handover()` call, or automatically on UE setup when `cfg.trigger_cho_on_ue_setup` is enabled (`trigger_auto_conditional_handover()`). Each candidate PCI is resolved either to a local DU cell (intra-CU candidate) or, if not locally served, to a neighbour gNB reachable over Xn (inter-CU candidate, via `xnap_db.find_xnap_index()`).

```mermaid
sequenceDiagram
    participant MobMgr as Mobility Manager
    participant DUP as DU Processor (Local Candidate)
    participant XnAP as XnAP (Peer Candidate)
    participant CUCPP as CU-CP

    Note over MobMgr: CHO policy, explicit trigger, or auto-CHO on UE setup
    loop For each candidate PCI
        alt Candidate cell served by a local DU
            MobMgr->>DUP: get_cgi(target_pci)
        else Candidate cell served by a peer gNB
            MobMgr->>XnAP: find_xnap_index(target_gnb_id)
        end
    end
    Note over MobMgr: Build CHO candidate list
    MobMgr->>CUCPP: Trigger conditional_handover_coordinator_routine
    Note over CUCPP: Prepare each candidate (F1AP UEContextSetup or Xn HandoverRequest)<br/>Deliver CHO config to UE via RRCReconfiguration
```
