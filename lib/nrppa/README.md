# NRPPa

The NRPPa layer implements the NR Positioning Protocol A interface between the CU-CP and the Location Management Function (LMF) (TS 38.455). NRPPa messages are transported by NGAP (via UE-associated and non-UE-associated transport), but are handled independently of NGAP by this layer.

Responsibilities:

- Dispatch incoming NRPPa PDUs from the LMF to the appropriate procedure.
- Coordinate with the F1AP layer to request DU-side positioning measurements and configuration.
- Aggregate measurement results from multiple DUs and return them to the LMF.
- Maintain per-UE and per-DU measurement contexts for periodic measurements.

The NRPPa layer interfaces with:
- `nrppa_cu_cp_notifier` — to request TRP information or aggregate results from all DUs via CU-CP.
- `du_ctxt_list[du_index].f1ap` — to send F1AP positioning requests to individual DUs.

The public contract is expressed through `include/ocudu/nrppa/nrppa.h`.

---

## Procedures

| Procedure | File | 3GPP reference |
|-----------|------|----------------|
| E-CID Measurement Initiation | `e_cid_measurement_initiation_procedure.cpp` | TS 38.455 section 8.2.1 |
| E-CID Measurement Termination | `e_cid_measurement_termination_procedure.cpp` | TS 38.455 section 8.2.4 |
| Measurement | `measurement_procedure.cpp` | TS 38.455 section 8.5.1 |
| Positioning Information Exchange | `positioning_information_exchange_procedure.cpp` | TS 38.455 section 8.2.6 |
| Positioning Activation | `positioning_activation_procedure.cpp` | TS 38.455 section 8.2.9 |
| TRP Information Exchange | `trp_information_exchange_procedure.cpp` | TS 38.455 section 8.2.8 |

### End-to-End Positioning Flow

A complete positioning session requires four NRPPa exchanges in sequence. TRP information and positioning information are typically fetched once per session; activation and measurements repeat as needed.

```mermaid
sequenceDiagram
    participant UE
    participant DU
    box CU-CP
        participant F1AP as F1AP (CU)
        participant NRPPa
    end
    participant LMF

    Note over LMF: Step 1 — Retrieve TRP geometry (once per session)
    LMF->>NRPPa: TRP Information Request
    NRPPa->>F1AP: TRP Information Request
    F1AP->>DU: F1AP TRPInformationRequest
    Note over DU: Return TRP coordinates and capabilities
    DU->>F1AP: F1AP TRPInformationResponse
    F1AP->>NRPPa: TRP Information Response
    NRPPa->>LMF: TRP Information Response

    Note over LMF: Step 2 — Retrieve UE SRS configuration
    LMF->>NRPPa: Positioning Information Request
    NRPPa->>F1AP: Positioning Information Request
    F1AP->>DU: F1AP PositioningInformationRequest
    Note over DU: Collect UE SRS config
    DU->>F1AP: F1AP PositioningInformationResponse
    F1AP->>NRPPa: Positioning Information Response
    NRPPa->>LMF: Positioning Information Response

    Note over LMF: Step 3 — Activate SRS transmission at DU
    LMF->>NRPPa: Positioning Activation Request
    NRPPa->>F1AP: Positioning Activation Request
    F1AP->>DU: F1AP PositioningActivationRequest
    Note over DU: Activate SRS transmission
    DU->>F1AP: F1AP PositioningActivationResponse
    F1AP->>NRPPa: Positioning Activation Response
    NRPPa->>LMF: Positioning Activation Response
    Note over UE: Transmitting SRS

    Note over LMF: Step 4 — Collect measurements from all TRPs
    LMF->>NRPPa: Measurement Request
    loop For each DU / TRP
        NRPPa->>F1AP: Positioning Measurement Request
        F1AP->>DU: F1AP PositioningMeasurementRequest
        Note over DU: Measure UE SRS (RSTD / RSRP)
        DU->>F1AP: F1AP PositioningMeasurementResponse
        F1AP->>NRPPa: Positioning Measurement Response
    end
    Note over NRPPa: Aggregate results from all DUs
    NRPPa->>LMF: Measurement Response
    Note over LMF: Compute UE position
```

### E-CID Measurement Initiation

Requests Enhanced Cell ID (E-CID) measurements for a specific UE (TS 38.455 section 8.2.1). Supports on-demand (single-shot) and periodic measurement modes. Neither mode contacts F1AP/the DU directly: both pull already-cached measurement results from the UE's CU-CP context.

```mermaid
sequenceDiagram
    box CU-CP
        participant CUCPP as CU-CP
        participant NRPPa
    end
    participant LMF

    LMF->>NRPPa: E-CID Measurement Initiation Request
    Note over NRPPa: Identify target UE
    NRPPa->>CUCPP: on_measurement_results_required()
    Note over CUCPP: Return cached cell-ID measurement results
    NRPPa->>LMF: E-CID Measurement Initiation Response
    Note over LMF: Compute UE location estimate
```

### E-CID Measurement Termination

Stops an ongoing periodic E-CID measurement session for a UE (TS 38.455 section 8.2.4).

```mermaid
sequenceDiagram
    box CU-CP
        participant NRPPa
    end
    participant LMF

    LMF->>NRPPa: E-CID Measurement Termination Command
    Note over NRPPa: Cancel periodic measurement timer
    NRPPa->>LMF: E-CID Measurement Termination Response
```

### Measurement

Coordinates positioning measurements across multiple DUs for a given measurement request (TS 38.455 section 8.5.1). The NRPPa layer fans out F1AP Positioning Measurement Requests to each relevant DU, aggregates the results, and returns them to the LMF.

```mermaid
sequenceDiagram
    participant DU as DU (one per TRP)
    box CU-CP
        participant F1AP as F1AP (CU)
        participant NRPPa
    end
    participant LMF

    LMF->>NRPPa: Measurement Request
    Note over NRPPa: Create measurement context, allocate RAN Meas ID
    loop For each DU / TRP
        NRPPa->>F1AP: Positioning Measurement Request
        F1AP->>DU: F1AP PositioningMeasurementRequest
        Note over DU: Perform RSTD / RSRP measurements
        DU->>F1AP: F1AP PositioningMeasurementResponse
        F1AP->>NRPPa: Positioning Measurement Response
    end
    Note over NRPPa: Aggregate results from all DUs
    NRPPa->>LMF: Measurement Response
    Note over LMF: Compute UE position
```

### Positioning Information Exchange

Retrieves SRS configuration and other positioning-related information for a UE from its serving DU (TS 38.455 section 8.2.6).

```mermaid
sequenceDiagram
    participant UE
    participant DU
    box CU-CP
        participant F1AP as F1AP (CU)
        participant NRPPa
    end
    participant LMF

    LMF->>NRPPa: Positioning Information Request
    NRPPa->>F1AP: Positioning Information Request
    F1AP->>DU: F1AP PositioningInformationRequest
    Note over DU: Collect UE SRS and positioning config
    DU->>F1AP: F1AP PositioningInformationResponse
    F1AP->>NRPPa: Positioning Information Response
    NRPPa->>LMF: Positioning Information Response
```

### Positioning Activation

Activates semi-persistent or aperiodic SRS transmission at the DU for a UE, enabling uplink reference signal measurements (TS 38.455 section 8.2.9).

```mermaid
sequenceDiagram
    participant UE
    participant DU
    box CU-CP
        participant F1AP as F1AP (CU)
        participant NRPPa
    end
    participant LMF

    LMF->>NRPPa: Positioning Activation Request
    NRPPa->>F1AP: Positioning Activation Request
    F1AP->>DU: F1AP PositioningActivationRequest
    Note over DU: Configure and activate SRS transmission
    DU->>F1AP: F1AP PositioningActivationResponse
    F1AP->>NRPPa: Positioning Activation Response
    NRPPa->>LMF: Positioning Activation Response
    Note over UE: Begins transmitting SRS
```

### TRP Information Exchange

Retrieves Transmission/Reception Point (TRP) information from connected DUs (TS 38.455 section 8.2.8). If the requested TRP list is empty, or contains any TRP ID not already cached in `trp_id_to_du_idx` from a previous exchange, NRPPa asks the CU-CP to aggregate fresh TRP info from all DUs over F1AP.

```mermaid
sequenceDiagram
    participant DU
    box CU-CP
        participant F1AP as F1AP (CU)
        participant CUCPP as CU-CP
        participant NRPPa
    end
    participant LMF

    LMF->>NRPPa: TRP Information Request
    alt TRP list empty, or any TRP ID not yet cached
        NRPPa->>CUCPP: on_trp_information_request()
        CUCPP->>F1AP: TRP Information Request
        F1AP->>DU: F1AP TRPInformationRequest
        Note over DU: Return TRP geometry and capabilities
        DU->>F1AP: F1AP TRPInformationResponse
        F1AP->>CUCPP: TRP Information Response
        Note over CUCPP: Aggregate TRP info from all DUs
        CUCPP->>NRPPa: TRP Information
        Note over NRPPa: Cache TRP ID → DU index mapping
    else All requested TRP IDs already cached
        Note over NRPPa: Currently always fails — the cached mapping only tracks<br/>which DU owns a TRP ID, not the TRP info itself
    end
    NRPPa->>LMF: TRP Information Response
```
