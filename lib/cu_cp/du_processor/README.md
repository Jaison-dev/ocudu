# DU Processor

The DU Processor is the CU-CP component responsible for managing a single connected DU. One `du_processor_impl` instance is created per DU when the F1 Setup completes. It owns the F1AP entity and the RRC handler for that DU and acts as the coordination point between them.

Responsibilities:

- Own and drive the F1AP CU instance for the DU.
- Create and remove RRC UE instances when UEs attach or detach from the DU.
- Create and remove per-UE `srb_pdcp_ue_context` instances ([SRB PDCP](../pdcp/README.md)) that hold the SRB1 and SRB2 PDCP entities.
- Wire up the per-UE adapters that connect F1AP to SRB PDCP (UL path) and SRB PDCP to the RRC UE (decrypted SDU delivery).
- Answer cell info and mobility queries used during handover (`has_cell()`, `get_cgi()`, `get_packed_sib1()`).
- Report per-DU metrics via `get_metrics_handler()`.
- Forward paging messages received from the core via `du_processor_f1ap_paging_notifier`.
- Forward DU configuration update requests to the F1AP layer (`gnb_cu_configuration_update`).

The public contract is expressed through `du_processor.h` and the `du_processor` interface. Inbound events from F1AP arrive via `f1ap_du_processor_notifier`; outbound events toward the CU-CP go via `du_processor_cu_cp_notifier`. Per-UE PDCP teardown is exposed via `pdcp_ue_context_removal_handler`.

---

## Procedures

| Procedure | File | 3GPP reference |
|-----------|------|----------------|
| UE RRC Context Creation | *(inline in `du_processor_impl.cpp`)* | TS 38.473 section 8.3.1 |

### UE RRC Context Creation

Creates a new RRC UE instance together with its SRB PDCP context and connects all per-UE adapters. Called by the F1AP layer when it receives the first UL-CCCH message for a UE.

```mermaid
sequenceDiagram
    participant F1AP as F1AP (CU)
    participant DUP as DU Processor
    participant PDCP as SRB PDCP
    participant RRC as RRC UE

    F1AP->>DUP: on_ue_rrc_context_creation_request()
    Note over DUP: Allocate UE in UE Manager
    Note over DUP: Create srb_pdcp_ue_context (SRB1/SRB2)
    DUP->>RRC: add_ue() [with pdcp_manager]
    Note over RRC: Initialise RRC context and SRB0
    Note over DUP: Connect PDCP → RRC for UL SDU delivery
    Note over DUP: Connect F1AP → PDCP adapters (SRB1/SRB2)
    DUP->>F1AP: SRB0/SRB1/SRB2 notifiers
```

The UE context modification that re-anchors a UE on its DU cell after RRC Reestablishment is driven directly by `cu_cp_impl` (`reestablishment_context_modification_routine`, in `lib/cu_cp/routines/`), not by the DU Processor — see the RRC Reestablishment flow in the [CU-CP](../README.md) main README.
