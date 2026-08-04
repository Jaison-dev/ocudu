# UE Manager

The UE Manager is the central UE lifecycle manager within the CU-CP. It owns the full collection of UE contexts and is the single point responsible for allocating and removing them.

Responsibilities:

- Allocate new `cu_cp_ue` contexts with a unique `cu_cp_ue_index_t`, and remove them on release.
- Provide UE lookups by PCI / C-RNTI (for reestablishment) and by I-RNTI (for resume).
- Own per-UE task schedulers so that concurrent procedures for the same UE are serialised.
- Enforce PLMN blocking: reject UE allocation if the UE's PLMN is not in the allowed list.
- Expose the RRC, NGAP, and measurement adapter notifiers that other CU-CP layers use to reach a specific UE.

The public contract is expressed through `ue_manager_impl.h` and the `ue_manager` interface. There is no separate public header under `include/ocudu/cu_cp/` for it — consumers depend on the concrete class directly.

---

## UE Context Lifecycle

`ue_manager` itself has no coroutine-based procedures of its own; UE removal and RRC-Inactive suspension are driven by `cu_cp_impl` via dedicated routines in `lib/cu_cp/routines/` (`ue_removal_routine.cpp`, `ue_suspend_routine.cpp`) that call into `ue_manager::remove_ue()`/`set_inactive()` alongside the RRC, F1AP, E1AP, NGAP, NRPPa, and XnAP layers — see the [CU-CP](../README.md) main README for those end-to-end flows.

```mermaid
sequenceDiagram
    participant F1AP as F1AP (CU)
    participant DUP as DU Processor
    participant UEM as UE Manager
    participant RRC as RRC UE

    F1AP->>DUP: on_ue_rrc_context_creation_request()
    DUP->>UEM: add_ue()
    Note over UEM: Allocate ue_index, create per-UE task scheduler
    UEM->>RRC: create rrc_ue_impl
    Note over RRC: Initialise RRC context
    UEM-->>DUP: ue_index + SRB notifiers

    Note over UEM: UE is alive until release
```
