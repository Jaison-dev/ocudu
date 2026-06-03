# CU-CP Controller

The CU-CP Controller manages the lifecycle of all remote node connections (AMF, DU, CU-UP, XN-C peer) and enforces admission control for new UE connections. It owns a dedicated connection manager for each interface type and tracks whether critical connections (especially the AMF N2 link) are available before allowing DU setup requests or new UE admissions.

Responsibilities:

- Track the connection status of all AMF, DU, CU-UP, and XN-C peer associations.
- Drive the NG Setup procedure on startup and reconnect automatically after N2 link loss.
- Gate DU F1 Setup requests and new UE admissions on AMF availability.
- Provide the external handler interfaces (`get_f1c_handler()`, `get_e1_handler()`, `get_xnc_handler()`) for the CU-CP's external connections.

The public contract is expressed through `include/ocudu/cu_cp/cu_cp.h`.

---

## Procedures

| Procedure | File | 3GPP reference |
|-----------|------|----------------|
| AMF Connection Setup | `routines/amf_connection_setup_routine.cpp` (driven by `amf_connection_manager.cpp`) | TS 38.413 section 8.7.1 |
| AMF Reconnection | `routines/amf_reconnection_routine.cpp` (driven by `amf_connection_manager.cpp`) | TS 38.413 section 8.7.1 |
| AMF Connection Loss | `routines/amf_connection_loss_routine.cpp` | — |

### AMF Connection Setup

On startup the CU-CP Controller runs the NG Setup procedure (TS 38.413 section 8.7.1). DU F1 Setups and new UE connections are held back until NG Setup completes successfully.

```mermaid
sequenceDiagram
    box CU-CP
        participant Ctrl as CU-CP Controller
        participant NGAP
    end
    participant AMF

    Note over Ctrl: CU-CP started
    Ctrl->>NGAP: Trigger NG Setup
    NGAP->>AMF: NGSetupRequest
    AMF->>NGAP: NGSetupResponse
    Note over Ctrl: AMF connection established<br/>DU/UE admission unblocked
```

### AMF Connection Loss

Triggered when NGAP detects the N2 TNL association has dropped. There is no 3GPP procedure for this recovery flow itself; it blocks admission, deactivates affected cells, and then falls back to the AMF Connection Setup flow above to reconnect.

```mermaid
sequenceDiagram
    box CU-CP
        participant NGAP
        participant CUCPP as CU-CP
        participant Ctrl as CU-CP Controller
        participant DUP as DU Processor
    end
    participant AMF

    Note over NGAP,AMF: N2 TNL association lost
    NGAP->>CUCPP: on_n2_disconnection()
    CUCPP->>Ctrl: handle_amf_connection_loss()
    Note over Ctrl: Mark AMF disconnected
    Note over CUCPP: Block new UE admissions for the AMF's PLMNs
    CUCPP->>DUP: Deactivate cells served by the AMF
    Note over DUP: cell_deactivation_routine
    CUCPP->>Ctrl: reconnect_to_amf()
    Ctrl->>NGAP: Trigger NG Setup (retry)
    NGAP->>AMF: NGSetupRequest
    AMF->>NGAP: NGSetupResponse
    Note over Ctrl: AMF connection restored<br/>Admission unblocked
```
