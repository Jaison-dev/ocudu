# E1AP (CU-CP side)

The E1AP CU-CP layer implements the E1 interface between the CU-CP and each connected CU-UP (TS 37.483). It maintains one `e1ap_cu_cp_impl` instance per CU-UP, owned by the CU-UP Processor.

Responsibilities:

- Handle the E1 association lifecycle (E1 Setup, E1 Reset, E1 Release).
- Send bearer context requests to the CU-UP and correlate responses via a transaction manager.
- Translate between E1AP ASN.1 message types and the CU-CP's internal bearer context types.
- Notify the CU-UP Processor of incoming CU-UP-initiated messages via `e1ap_cu_cp_notifier`.

The public contract is expressed through `include/ocudu/e1ap/cu_cp/e1ap_cu_cp.h`.

---

## Procedures

### Association Management

Procedures that establish and reset the E1 connection between the CU-CP and a CU-UP.

| Procedure | File | 3GPP reference |
|-----------|------|----------------|
| E1 Setup | *(CU-UP initiates; handled in `e1ap_cu_cp_impl.cpp`)* | TS 37.483 section 8.2.3 |
| E1 Reset | `cu_cp_e1_reset_procedure.cpp` | TS 37.483 section 8.2.1 |
| E1 Release | `e1_release_procedure.cpp` | TS 37.483 section 8.2.7 |

#### E1 Setup

The CU-UP initiates the E1 association by sending a GNB-CU-UP E1 Setup Request (TS 37.483 section 8.2.3). The E1AP CU-CP layer forwards it to the CU-UP Processor, which registers the CU-UP and returns its capabilities. Retries with the CU-CP-provided back-off timer on failure.

```mermaid
sequenceDiagram
    participant CUUPP as CU-UP Processor
    participant E1AP as E1AP (CU-CP)
    participant CUUP as CU-UP

    CUUP->>E1AP: GNB-CU-UP E1 Setup Request
    E1AP->>CUUPP: on_cu_up_e1_setup_request_received()
    Note over CUUPP: Register CU-UP and its capabilities
    E1AP->>CUUP: GNB-CU-UP E1 Setup Response
```

#### E1 Reset

Initiated by the CU-CP, either for the whole E1 interface or for a specific set of UEs (TS 37.483 section 8.2.1). If there are no UEs to reset in a partial reset, the request is skipped rather than sent. The request may also be skipped entirely if its transaction is already aborted, e.g. because the E1AP instance is being stopped.

```mermaid
sequenceDiagram
    participant CU-CP
    participant E1AP as E1AP (CU-CP)
    participant CUUP as CU-UP

    CU-CP->>E1AP: Trigger E1 Reset
    Note over E1AP: Skip if transaction already aborted (E1AP stopping)
    E1AP->>CUUP: E1AP Reset [all UEs, or a specific UE-associated subset]
    Note over CUUP: Reset E1 interface / affected UE bearer contexts
    CUUP->>E1AP: E1AP ResetAcknowledge
```

#### E1 Release

Initiated by the CU-UP to tear down the E1 association (TS 37.483 section 8.2.7). The E1AP layer releases every UE still active on that CU-UP before acknowledging, then notifies the CU-UP Processor.

```mermaid
sequenceDiagram
    participant CUUP as CU-UP
    participant E1AP as E1AP (CU-CP)
    participant CUUPP as CU-UP Processor

    CUUP->>E1AP: E1AP E1ReleaseRequest
    loop For each active UE on this CU-UP
        E1AP->>CUUPP: on_ue_release_required()
        Note over CUUPP: Release UE context
    end
    E1AP->>CUUPP: on_e1_release_request_received()
    E1AP->>CUUP: E1AP E1ReleaseResponse
```

### Bearer Context Management

Procedures that create, modify, and release PDCP entities and GTP-U tunnels on the CU-UP for a given UE.

| Procedure | File | 3GPP reference |
|-----------|------|----------------|
| Bearer Context Setup | `bearer_context_setup_procedure.cpp` | TS 37.483 section 8.3.1 |
| Bearer Context Modification | `bearer_context_modification_procedure.cpp` | TS 37.483 section 8.3.2 |
| Bearer Context Release | `bearer_context_release_procedure.cpp` | TS 37.483 section 8.3.4 |

#### Bearer Context Setup

Establishes bearer contexts (PDCP + GTP-U tunnels) on the CU-UP for a UE's PDU sessions (TS 37.483 section 8.3.1).

```mermaid
sequenceDiagram
    participant CU-CP
    participant E1AP as E1AP (CU-CP)
    participant CUUP as CU-UP

    CU-CP->>E1AP: BearerContextSetupRequest
    E1AP->>CUUP: E1AP BearerContextSetupRequest
    Note over CUUP: Allocate PDCP entities and GTP-U tunnels
    CUUP->>E1AP: E1AP BearerContextSetupResponse
    E1AP->>CU-CP: BearerContextSetupResponse
```

#### Bearer Context Modification

Modifies existing bearer contexts on the CU-UP, for example to add or remove DRBs (TS 37.483 section 8.3.2).

```mermaid
sequenceDiagram
    participant CU-CP
    participant E1AP as E1AP (CU-CP)
    participant CUUP as CU-UP

    CU-CP->>E1AP: BearerContextModificationRequest
    E1AP->>CUUP: E1AP BearerContextModificationRequest
    Note over CUUP: Modify PDCP entities and GTP-U tunnels
    CUUP->>E1AP: E1AP BearerContextModificationResponse
    E1AP->>CU-CP: BearerContextModificationResponse
```

#### Bearer Context Release

Releases all bearer contexts for a UE on the CU-UP (TS 37.483 section 8.3.4).

```mermaid
sequenceDiagram
    participant CU-CP
    participant E1AP as E1AP (CU-CP)
    participant CUUP as CU-UP

    CU-CP->>E1AP: BearerContextReleaseCommand
    E1AP->>CUUP: E1AP BearerContextReleaseCommand
    Note over CUUP: Release PDCP entities and GTP-U tunnels
    CUUP->>E1AP: E1AP BearerContextReleaseComplete
    Note over E1AP: Remove UE bearer context
    E1AP->>CU-CP: BearerContextReleaseComplete
```

### Lifecycle Management

| Procedure | File | 3GPP reference |
|-----------|------|----------------|
| E1AP Stop | `e1ap_stop_procedure.cpp` | — |

#### E1AP Stop

Runs when the E1AP instance for a CU-UP is being torn down. There is no 3GPP procedure for this; it exists purely to prevent in-flight coroutines from being resumed against a CU-UP connection that is going away. It cancels all UE-associated bearer-context transactions and stops the remaining CU-CP-wide transactions (E1 Setup, E1 Reset), so their affected procedures return failure instead of hanging.

```mermaid
sequenceDiagram
    participant E1AP as E1AP (CU-CP)
    participant CUUPP as CU-UP Processor

    Note over E1AP: E1AP instance is being stopped
    E1AP->>CUUPP: Cancel all UE-associated bearer-context transactions
    Note over E1AP: Stop all CU-CP-wide transactions
```
