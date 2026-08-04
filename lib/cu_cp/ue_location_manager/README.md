# UE Location Manager

The UE Location Manager handles per-UE location reporting as requested by the AMF via NGAP (TS 38.413 section 8.12.1). It validates and stores location report configurations (event types, areas of interest), generates location reports from UE measurement data, and provides location information for inclusion in Xn and NGAP handover requests.

Responsibilities:

- Process `location_report_request` messages from the AMF and store per-UE reporting configuration.
- Generate `cu_cp_user_location_info` from incoming UE measurement updates.
- Provide the current location report request for inclusion in Xn Handover Requests.
- Produce direct (immediate) location reports for NGAP responses.

The public contract is the `ue_location_manager` class (`ue_location_manager.h`), embedded directly in the per-UE `cu_cp_ue_impl`. Its request/report types (`location_report_request`, `area_of_interest`) live in `include/ocudu/ran/cu_cp_location_reporting_types.h`; `cu_cp_user_location_info_nr` is in `include/ocudu/ran/cu_cp_types.h`.

---

## Message Flow

### Location Reporting Configuration

The AMF requests location reporting as part of the Initial Context Setup or UE Context Modification procedures (TS 38.413 section 8.12.1). The CU-CP stores the configuration in the UE Location Manager and applies it to subsequent measurement updates.

```mermaid
sequenceDiagram
    participant NGAP
    participant CUCPP as CU-CP
    participant LocMgr as UE Location Manager

    NGAP->>CUCPP: on_new_initial_context_setup_request() [with location_report_request]
    CUCPP->>LocMgr: configure_location_reporting()
    Note over LocMgr: Store event type and area-of-interest config
```

### Location Report Generation

When a UE sends a measurement report, the CU-CP updates the UE Location Manager with the new location information and, if the configured trigger condition is met, sends a Location Report to the AMF (TS 38.413 section 8.12.3).

```mermaid
sequenceDiagram
    participant CUCPP as CU-CP
    participant LocMgr as UE Location Manager
    participant NGAP
    participant AMF

    Note over CUCPP: Measurement update received
    CUCPP->>LocMgr: get_location_report()
    Note over LocMgr: Build report from CGI and TAI
    LocMgr->>CUCPP: cu_cp_user_location_info
    CUCPP->>NGAP: Trigger Location Report
    NGAP->>AMF: LocationReport
```
