# Cell Measurement Manager

The Cell Measurement Manager generates and evaluates RRC measurement configurations for connected UEs (TS 38.331 section 5.5). It translates the configured neighbour cell topology into `rrc_meas_cfg` structures (measurement objects, report configurations, and measurement IDs) that are delivered to UEs via `RRCReconfiguration`. When a UE reports that a neighbour cell is stronger than its serving cell, the Cell Measurement Manager notifies the Mobility Manager to trigger a handover decision.

Responsibilities:

- Build `rrc_meas_cfg` from serving and neighbour cell configuration for each UE.
- Track per-UE measurement context (active measurement objects and IDs).
- Evaluate incoming measurement reports and detect neighbour-better-than-serving-cell events.
- Notify the Mobility Manager via `cell_meas_mobility_manager_notifier` when a handover candidate is identified.
- Build Conditional Handover (CHO) measurement configurations for a given set of candidate cells.

The public contract is the `cell_meas_manager` class (`cell_meas_manager_impl.h`); there is no separate public header under `include/ocudu/cu_cp/` for it.

---

## Message Flow

### Measurement Report Evaluation

A UE in RRC Connected state sends `MeasurementReport` messages when configured event conditions (e.g. A3: neighbour becomes offset better than serving cell) are triggered (TS 38.331 section 5.5.5). The RRC UE layer forwards the decoded results to the Cell Measurement Manager, which checks whether any reported neighbour cell exceeds the serving cell quality threshold and, if so, triggers a handover decision.

```mermaid
sequenceDiagram
    participant UE
    participant RRC as RRC UE
    participant CellMeas as Cell Meas Manager
    participant MobMgr as Mobility Manager

    UE->>RRC: MeasurementReport (UL-DCCH)
    Note over RRC: Decode A3/A5 event results
    RRC->>CellMeas: report_measurement()
    Note over CellMeas: Evaluate neighbour vs serving cell
    CellMeas->>MobMgr: on_neighbor_better_than_spcell()
    Note over MobMgr: Trigger handover decision
```

### Measurement Configuration Update

When a UE's serving cell changes or a new neighbour is configured, the Cell Measurement Manager recalculates the measurement configuration (TS 38.331 section 5.5.2) and the CU-CP delivers it to the UE via `RRCReconfiguration`. `get_measurement_config()` also accepts a `cond_meas` flag and a candidate PCI list, used by the Mobility Manager to build the CHO-specific measurement config sent to a UE ahead of Conditional Handover execution.

```mermaid
sequenceDiagram
    participant UE
    participant RRC as RRC UE
    participant CellMeas as Cell Meas Manager
    participant CUCPP as CU-CP

    CUCPP->>CellMeas: get_measurement_config(nci, current_cfg, cond_meas, candidate_pcis)
    Note over CellMeas: Build meas objects and report configs<br/>(CHO event configs if cond_meas is set)
    CellMeas->>CUCPP: rrc_meas_cfg
    CUCPP->>RRC: Trigger RRCReconfiguration (meas cfg)
    RRC->>UE: RRCReconfiguration (DL-DCCH)
    UE->>RRC: RRCReconfigurationComplete
```
