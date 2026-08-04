# CU-CP

![image](cu_cp.png)

The CU-CP, or Central Unit - Control Plane, is responsible for the handling of control plane messaging, specifically, the control plane part of the PDCP protocol. The CU-CP communicates directly with the 5G Core (via the N2 interface), the CU-UP (via the E1 interface), the DU-high (via the F1-c interface), neighbouring gNBs (via the Xn-c interface), the LMF (via NRPPa), and can also be connected to the near-RT RIC (via the E2 interface). This implementation takes a UE-centric approach.

[Return to top level architecture diagram](../README.md).

## Components

- **[CU-CP Controller](cu_cp_controller/README.md)**: Controls and monitors all remote node connections (AMF, DU, CU-UP, XN-C peer). Enforces UE admission control and gates DU setup requests on AMF availability. Drives NG Setup on startup and reconnects automatically after N2 link loss.
- **[CU-UP Processor](cu_up_processor/README.md)**: Handles each connected CU-UP via the E1 interface. Multiple CU-UPs can be connected to a single CU-CP; a dedicated E1AP instance is created inside the CU-UP Processor for each.
- **[DU Processor](du_processor/README.md)**: Handles each connected DU. Bundles the F1AP entity, SRB PDCP contexts, and RRC handler per DU instance. Responsible for creating and managing UE RRC and PDCP contexts when UEs attach to the DU.
- **[SRB PDCP](pdcp/README.md)**: Per-UE PDCP entities for SRB1 and SRB2, owned by the DU Processor. Bridges F1AP and RRC on the SRB data path, handling encryption, decryption, integrity protection, and security configuration.
- **[UE Manager](ue_manager/README.md)**: Central UE lifecycle manager. Allocates and removes UE contexts, provides UE lookups by PCI/C-RNTI and I-RNTI, and owns per-UE task schedulers.
- **[UE Security Manager](ue_security_manager/README.md)**: Holds the per-UE NR security context. Selects AS algorithms, derives RRC and UP keys, and supports horizontal key derivation for handover and reestablishment.
- **[UP Resource Manager](up_resource_manager/README.md)**: Maintains the per-UE user-plane resource state. Validates NGAP PDU session requests, allocates DRB IDs, and computes E1AP and F1AP configuration updates.
- **[Cell Measurement Manager](cell_meas_manager/README.md)**: Tracks cell measurement configurations and neighbour relationships. Notifies the Mobility Manager when a neighbour cell becomes better than the serving cell.
- **[Mobility Manager](mobility_manager/README.md)**: Orchestrates handover decisions and mobility procedures (intra/inter-gNB, conditional handover). Interfaces with the Cell Measurement Manager, NGAP, F1AP, and XnAP.
- **[UE Location Manager](ue_location_manager/README.md)**: Manages per-UE location reporting configuration from the AMF and generates location reports from UE measurement data.
- **[Metrics Handler](metrics_handler/README.md)**: Aggregates performance counters from all sub-components and delivers periodic reports to registered consumers.

## Interfaces

- **F1-c**: Control plane interface with the DU (TS 38.473).
- **N2**: Control plane interface with the 5G Core AMF (TS 38.413).
- **E1**: Interface with the CU-UP (TS 37.483).
- **Xn-c**: Inter-gNB control plane interface for handover coordination (TS 38.423).
- **NRPPa**: Interface with the Location Management Function (LMF) for UE positioning (TS 38.455).
- **E2**: Interface with the near-RT RIC (O-RAN).

---

## Procedures

### Infrastructure Setup

#### F1 Setup

Establishes the F1-c connection between a DU and the CU-CP (TS 38.473 section 8.2.3).

```mermaid
sequenceDiagram
    participant DU
    box CU-CP
        participant F1AP as F1AP (CU)
        participant DUP as DU Processor
    end

    DU->>F1AP: F1SetupRequest
    Note over F1AP: Validate DU name and served cells
    F1AP->>DUP: on_new_du_setup_request()
    Note over DUP: Register DU, activate served cells
    F1AP->>DU: F1SetupResponse
```

#### NG Setup

Establishes the N2 connection between the CU-CP and the AMF (TS 38.413 section 8.7.1). Retries with the AMF-provided back-off timer on failure.

```mermaid
sequenceDiagram
    box CU-CP
        participant NGAP
    end
    participant AMF

    NGAP->>AMF: NGSetupRequest
    Note over AMF: Validate gNB configuration
    AMF->>NGAP: NGSetupResponse
    Note over NGAP: Store GUAMI list and PLMN support
```

#### E1 Setup

Establishes the E1 connection between the CU-CP and a CU-UP (TS 37.483 section 8.2.3). The CU-UP initiates the procedure by sending a GNB-CU-UP E1 Setup Request.

```mermaid
sequenceDiagram
    box CU-CP
        participant E1AP as E1AP (CU-CP)
        participant CUUPP as CU-UP Processor
    end
    participant CUUP as CU-UP

    CUUP->>E1AP: GNB-CU-UP E1 Setup Request
    E1AP->>CUUPP: on_cu_up_e1_setup_request_received()
    Note over CUUPP: Register CU-UP and its capabilities
    E1AP->>CUUP: GNB-CU-UP E1 Setup Response
```

#### Xn Setup

Establishes a direct Xn-c connection between two gNBs for handover without AMF involvement (TS 38.423 section 8.4.1). Retries with the peer-provided back-off timer on failure.

```mermaid
sequenceDiagram
    box CU-CP
        participant Ctrl as CU-CP Controller
        participant XnAP
    end
    participant PeerGNB as Peer gNB

    Ctrl->>XnAP: handle_xn_setup_request_required()
    XnAP->>PeerGNB: XnSetupRequest
    Note over PeerGNB: Validate gNB configuration
    PeerGNB->>XnAP: XnSetupResponse
    Note over XnAP: Store peer gNB context (peer_ctxt)
    XnAP->>Ctrl: success/failure
```

---

### Connection Establishment

#### RRC Setup

Establishes the initial RRC connection for a UE (TS 38.331 section 5.3.3). The F1AP layer creates the UE context in the DU Processor on the first uplink message, the RRC UE procedure creates SRB1, exchanges `RRCSetup` / `RRCSetupComplete` with the UE, validates the selected PLMN, and forwards the NAS PDU to the AMF via NGAP.

```mermaid
sequenceDiagram
    participant UE
    participant DU
    box CU-CP
        participant F1AP as F1AP (CU)
        participant DUP as DU Processor
        participant PDCP as SRB PDCP
        participant RRC as RRC UE
        participant CUCPP as CU-CP
        participant NGAP
    end
    participant AMF

    UE->>DU: RRCSetupRequest (UL-CCCH)
    DU->>F1AP: Initial UL RRC Message Transfer
    F1AP->>DUP: on_ue_rrc_context_creation_request()
    Note over DUP: Allocate UE, create PDCP context, connect F1AP/PDCP/RRC
    DUP->>RRC: add_ue()
    F1AP->>RRC: on_ul_ccch_pdu() [RRCSetupRequest]
    Note over RRC: handle_rrc_setup_request()<br/>Create SRB1
    RRC->>F1AP: handle_dl_rrc_message_transfer() [RRCSetup]
    F1AP->>DU: DL RRC Message Transfer
    DU->>UE: RRCSetup (DL-CCCH)

    Note over RRC: Await RRCSetupComplete (T300)

    UE->>DU: RRCSetupComplete (UL-DCCH)
    DU->>F1AP: UL RRC Message Transfer
    F1AP->>PDCP: on_ul_dcch_pdu() [RRCSetupComplete]
    Note over PDCP: Decrypt and deliver to RRC
    PDCP->>RRC: handle_ul_dcch_pdu() [RRCSetupComplete]
    Note over RRC: Validate selected PLMN
    RRC->>CUCPP: on_ue_setup_complete_received()
    Note over CUCPP: Verify PLMN is supported
    Note over RRC: UE state → Connected
    RRC->>NGAP: on_initial_ue_message()
    NGAP->>AMF: Initial UE Message (NAS PDU)
    Note over AMF: Begin NAS authentication
```

#### Initial Context Setup

Triggered by the AMF after NAS authentication to activate security and optionally set up PDU sessions (TS 38.413 section 8.3.1).

```mermaid
sequenceDiagram
    participant UE
    participant DU
    box CU-CP
        participant F1AP as F1AP (CU)
        participant RRC as RRC UE
        participant CUCPP as CU-CP
        participant E1AP as E1AP (CU-CP)
        participant NGAP
    end
    participant CUUP as CU-UP
    participant AMF

    AMF->>NGAP: InitialContextSetupRequest
    NGAP->>CUCPP: on_new_initial_context_setup_request()
    Note over CUCPP: Activate security context
    CUCPP->>E1AP: BearerContextSetupRequest
    E1AP->>CUUP: E1AP BearerContextSetupRequest
    Note over CUUP: Allocate GTP-U tunnels
    CUUP->>E1AP: E1AP BearerContextSetupResponse
    CUCPP->>F1AP: UEContextSetupRequest (SRBs + DRBs)
    F1AP->>DU: F1AP UEContextSetupRequest
    Note over DU: Allocate radio resources
    DU->>F1AP: F1AP UEContextSetupResponse
    F1AP->>CUCPP: UEContextSetupResponse
    CUCPP->>RRC: Trigger RRCReconfiguration
    RRC->>UE: RRCReconfiguration (DL-DCCH)
    Note over UE: Apply security and bearer config
    UE->>RRC: RRCReconfigurationComplete
    NGAP->>AMF: InitialContextSetupResponse
```

---

### Bearer Management

#### PDU Session Resource Setup

Establishes PDU session resources for a connected UE (TS 38.413 section 8.2.1).

```mermaid
sequenceDiagram
    participant UE
    participant DU
    box CU-CP
        participant F1AP as F1AP (CU)
        participant RRC as RRC UE
        participant CUCPP as CU-CP
        participant E1AP as E1AP (CU-CP)
        participant NGAP
    end
    participant CUUP as CU-UP
    participant AMF

    AMF->>NGAP: PDUSessionResourceSetupRequest
    NGAP->>CUCPP: on_new_pdu_session_resource_setup_request()
    Note over CUCPP: Validate PDU sessions and security context
    CUCPP->>E1AP: BearerContextSetupRequest
    E1AP->>CUUP: E1AP BearerContextSetupRequest
    Note over CUUP: Allocate GTP-U tunnels
    CUUP->>E1AP: E1AP BearerContextSetupResponse
    CUCPP->>F1AP: UEContextModificationRequest (DRBs)
    F1AP->>DU: F1AP UEContextModificationRequest
    Note over DU: Setup DRB radio resources
    DU->>F1AP: F1AP UEContextModificationResponse
    F1AP->>CUCPP: UEContextModificationResponse
    CUCPP->>RRC: Trigger RRCReconfiguration (DRBs)
    RRC->>UE: RRCReconfiguration (DL-DCCH)
    Note over UE: Activate data bearers
    UE->>RRC: RRCReconfigurationComplete
    NGAP->>AMF: PDUSessionResourceSetupResponse
```

#### PDU Session Resource Modify

Modifies existing PDU session resources for a connected UE, e.g. to add or remove QoS flows/DRBs (TS 38.413 section 8.2.3). Follows the same E1AP/F1AP/RRC sequence as Setup, but may release bearer resources at E1AP/F1AP instead of only adding them.

```mermaid
sequenceDiagram
    participant UE
    participant DU
    box CU-CP
        participant F1AP as F1AP (CU)
        participant RRC as RRC UE
        participant CUCPP as CU-CP
        participant E1AP as E1AP (CU-CP)
        participant NGAP
    end
    participant CUUP as CU-UP
    participant AMF

    AMF->>NGAP: PDUSessionResourceModifyRequest
    NGAP->>CUCPP: on_new_pdu_session_resource_modify_request()
    Note over CUCPP: Validate requested QoS flow/DRB changes
    CUCPP->>E1AP: BearerContextModificationRequest
    E1AP->>CUUP: E1AP BearerContextModificationRequest
    Note over CUUP: Update GTP-U tunnels and PDCP entities
    CUUP->>E1AP: E1AP BearerContextModificationResponse
    CUCPP->>F1AP: UEContextModificationRequest (DRBs)
    F1AP->>DU: F1AP UEContextModificationRequest
    Note over DU: Update DRB radio resources
    DU->>F1AP: F1AP UEContextModificationResponse
    F1AP->>CUCPP: UEContextModificationResponse
    CUCPP->>RRC: Trigger RRCReconfiguration (DRBs)
    RRC->>UE: RRCReconfiguration (DL-DCCH)
    Note over UE: Apply updated data bearers
    UE->>RRC: RRCReconfigurationComplete
    NGAP->>AMF: PDUSessionResourceModifyResponse
```

#### PDU Session Resource Release

Releases PDU session resources for a connected UE at the AMF's request (TS 38.413 section 8.2.2). If every PDU session is being removed, the bearer context is released outright at E1AP instead of being modified.

```mermaid
sequenceDiagram
    participant UE
    participant DU
    box CU-CP
        participant F1AP as F1AP (CU)
        participant RRC as RRC UE
        participant CUCPP as CU-CP
        participant E1AP as E1AP (CU-CP)
        participant NGAP
    end
    participant CUUP as CU-UP
    participant AMF

    AMF->>NGAP: PDUSessionResourceReleaseCommand
    NGAP->>CUCPP: on_new_pdu_session_resource_release_command()
    alt All PDU sessions released
        CUCPP->>E1AP: BearerContextReleaseCommand
        E1AP->>CUUP: E1AP BearerContextReleaseCommand
        Note over CUUP: Release GTP-U tunnels and PDCP entities
        CUUP->>E1AP: E1AP BearerContextReleaseComplete
    else Some PDU sessions remain
        CUCPP->>E1AP: BearerContextModificationRequest
        E1AP->>CUUP: E1AP BearerContextModificationRequest
        Note over CUUP: Release the affected DRBs only
        CUUP->>E1AP: E1AP BearerContextModificationResponse
    end
    CUCPP->>F1AP: UEContextModificationRequest (DRBs to release)
    F1AP->>DU: F1AP UEContextModificationRequest
    Note over DU: Release DRB radio resources
    DU->>F1AP: F1AP UEContextModificationResponse
    F1AP->>CUCPP: UEContextModificationResponse
    CUCPP->>RRC: Trigger RRCReconfiguration (DRBs to release)
    RRC->>UE: RRCReconfiguration (DL-DCCH)
    UE->>RRC: RRCReconfigurationComplete
    NGAP->>AMF: PDUSessionResourceReleaseResponse
```

---

### Mobility

#### Intra-gNB (Inter-DU) Handover

Moves a UE between two DUs connected to the same CU-CP without involving the AMF or any peer gNB (TS 38.401 section 8.2.1.1). The CU-CP sets up the UE context in the target DU while the UE is still connected to the source, sends the RRC reconfiguration through the source DU, then releases the source context once the UE completes the handover.

```mermaid
sequenceDiagram
    participant UE
    participant SourceDU as Source DU
    participant CUCPP as CU-CP
    participant TargetDU as Target DU

    Note over CUCPP: Measurement report triggers intra-gNB HO decision
    CUCPP->>TargetDU: F1AP UEContextSetupRequest
    Note over TargetDU: Allocate radio resources in target cell
    TargetDU->>CUCPP: F1AP UEContextSetupResponse
    CUCPP->>SourceDU: DL RRC Message Transfer [RRCReconfiguration]
    SourceDU->>UE: RRCReconfiguration (DL-DCCH)
    Note over UE: Detach from source cell, attach to target cell
    UE->>TargetDU: RRCReconfigurationComplete (UL-DCCH)
    TargetDU->>CUCPP: UL RRC Message Transfer
    CUCPP->>SourceDU: F1AP UEContextReleaseCommand
    Note over SourceDU: Release radio resources
    SourceDU->>CUCPP: F1AP UEContextReleaseComplete
```

#### RRC Reestablishment

Re-establishes the RRC connection after a radio link failure (TS 38.331 section 5.3.7). The CU-CP looks up the old UE context by C-RNTI and PCI, verifies the ShortMAC-I, transfers the security and UP contexts to the new UE, and triggers a context modification at the DU.

```mermaid
sequenceDiagram
    participant UE
    participant DU
    box CU-CP
        participant F1AP as F1AP (CU)
        participant DUP as DU Processor
        participant RRC as RRC UE
        participant CUCPP as CU-CP
    end

    UE->>DU: RRCReestablishmentRequest (UL-CCCH)
    DU->>F1AP: Initial UL RRC Message Transfer
    F1AP->>DUP: on_ue_rrc_context_creation_request()
    Note over DUP: Allocate new UE and PDCP contexts
    DUP->>RRC: add_ue()
    F1AP->>RRC: on_ul_ccch_pdu() [RRCReestablishmentRequest]
    RRC->>CUCPP: on_rrc_reestablishment_request()
    Note over CUCPP: Look up old UE context by C-RNTI/PCI
    RRC->>CUCPP: on_ue_transfer_required()
    Note over CUCPP: Transfer context from old UE
    Note over RRC: Update security keys, create SRB1
    RRC->>UE: RRCReestablishment (DL-DCCH)
    UE->>RRC: RRCReestablishmentComplete
    Note over RRC: UE state → Connected
    RRC->>CUCPP: on_rrc_reestablishment_context_modification_required()
    Note over CUCPP: Trigger UE context modification at DU
    RRC->>CUCPP: on_rrc_reestablishment_complete()
    Note over CUCPP: Remove old UE context
```

#### RRC Resume

Resumes a UE from RRC Inactive state (TS 38.331 section 5.3.13). The CU-CP verifies the ResumeMAC-I, updates the security keys, and restores the UE's suspended context.

```mermaid
sequenceDiagram
    participant UE
    participant DU
    box CU-CP
        participant F1AP as F1AP (CU)
        participant DUP as DU Processor
        participant RRC as RRC UE
        participant CUCPP as CU-CP
    end

    UE->>DU: RRCResumeRequest (UL-CCCH)
    DU->>F1AP: Initial UL RRC Message Transfer
    F1AP->>DUP: on_ue_rrc_context_creation_request()
    Note over DUP: Allocate new UE and PDCP contexts
    DUP->>RRC: add_ue()
    F1AP->>RRC: on_ul_ccch_pdu() [RRCResumeRequest]
    Note over RRC: Verify ResumeMAC-I, update security keys
    RRC->>CUCPP: on_rrc_resume_request()
    Note over CUCPP: Restore UE context from inactive state
    RRC->>UE: RRCResume (DL-DCCH)
    UE->>RRC: RRCResumeComplete
    Note over RRC: UE state → Connected
```

#### Inter-gNB Handover via NGAP — End-to-End

Complete flow for a handover between two gNBs coordinated by the AMF (TS 38.413 section 8.4). The source CU-CP prepares the handover, the AMF forwards the request to the target, and the UE executes the handover autonomously. After the UE connects to the target, the AMF switches the downlink path and instructs the source to release the UE context.

```mermaid
sequenceDiagram
    participant UE
    participant SourceCUCP as Source CU-CP
    participant AMF
    participant TargetCUCP as Target CU-CP

    Note over SourceCUCP: Measurement report triggers HO decision
    SourceCUCP->>AMF: HandoverRequired
    Note over AMF: Select target gNB
    AMF->>TargetCUCP: HandoverRequest
    Note over TargetCUCP: Allocate UE context and radio resources
    TargetCUCP->>AMF: HandoverRequestAck
    AMF->>SourceCUCP: HandoverCommand
    SourceCUCP->>UE: RRCReconfiguration (DL-DCCH)
    Note over UE: Detach from source, attach to target
    UE->>TargetCUCP: RRCReconfigurationComplete
    TargetCUCP->>AMF: Handover Notify
    Note over AMF: Downlink path switched to target
    AMF->>SourceCUCP: UEContextReleaseCommand
    Note over SourceCUCP: Release UE context
```

#### Inter-gNB Handover Preparation — NGAP (Source)

Prepares an inter-gNB handover via AMF on the source side (TS 38.413 section 8.4.1). Triggered by the Mobility Manager based on measurement reports.

```mermaid
sequenceDiagram
    participant UE
    box Source CU-CP
        participant RRC as RRC UE
        participant CUCPP as CU-CP
        participant NGAP
    end
    participant AMF

    Note over CUCPP: Measurement report triggers HO decision
    CUCPP->>NGAP: Trigger Handover Preparation
    NGAP->>RRC: on_handover_preparation_message_required()
    Note over RRC: Prepare RRC container for target gNB
    NGAP->>AMF: HandoverRequired
    Note over AMF: Coordinate with target gNB
    AMF->>NGAP: HandoverCommand
    NGAP->>CUCPP: on_new_rrc_handover_command()
    CUCPP->>RRC: Trigger RRCReconfiguration (HO command)
    RRC->>UE: RRCReconfiguration (DL-DCCH)
    Note over UE: Execute handover to target cell
```

#### Inter-gNB Handover Resource Allocation — NGAP (Target)

Allocates resources on the target gNB side when the AMF sends a Handover Request (TS 38.413 section 8.4.2).

```mermaid
sequenceDiagram
    participant DU
    box Target CU-CP
        participant F1AP as F1AP (CU)
        participant DUP as DU Processor
        participant RRC as RRC UE
        participant CUCPP as CU-CP
        participant NGAP
    end
    participant AMF

    AMF->>NGAP: HandoverRequest
    NGAP->>CUCPP: on_ngap_handover_request()
    Note over CUCPP: Allocate UE context, setup bearers
    CUCPP->>F1AP: UEContextSetupRequest
    F1AP->>DUP: on_ue_rrc_context_creation_request()
    Note over DUP: Create UE and PDCP contexts in target cell
    DUP->>RRC: add_ue()
    F1AP->>DU: F1AP UEContextSetupRequest
    Note over DU: Allocate resources in target cell
    DU->>F1AP: F1AP UEContextSetupResponse
    NGAP->>AMF: HandoverRequestAck
    Note over NGAP,CUCPP: Await RRCReconfigurationComplete and DL Status Transfer
```

#### Inter-gNB Handover via Xn — End-to-End

Complete flow for a direct inter-gNB handover over the Xn interface, without involving the AMF for the preparation phase (TS 38.423 section 8.2). After the UE connects to the target, the source transfers PDCP state via SN Status Transfer, and the target CU-CP switches the downlink path with the AMF via Path Switch Request.

```mermaid
sequenceDiagram
    participant UE
    participant SourceCUCP as Source CU-CP
    participant TargetCUCP as Target CU-CP
    participant AMF

    Note over SourceCUCP: Measurement report triggers HO decision
    SourceCUCP->>TargetCUCP: HandoverRequest (Xn)
    Note over TargetCUCP: Allocate UE context and radio resources
    TargetCUCP->>SourceCUCP: HandoverRequestAck (Xn)
    SourceCUCP->>UE: RRCReconfiguration (DL-DCCH)
    Note over UE: Detach from source, attach to target
    UE->>TargetCUCP: RRCReconfigurationComplete
    SourceCUCP->>TargetCUCP: SNStatusTransfer (Xn)
    Note over TargetCUCP: Apply PDCP COUNT values
    TargetCUCP->>AMF: PathSwitchRequest (NGAP)
    Note over AMF: Switch downlink path to target
    AMF->>TargetCUCP: PathSwitchRequestAck
    TargetCUCP->>SourceCUCP: UEContextRelease (Xn)
    Note over SourceCUCP: Release UE context
```

#### Inter-gNB Handover Preparation — Xn (Source)

Prepares an inter-gNB handover directly to the target gNB via the Xn interface, bypassing the AMF (TS 38.423 section 8.2.1).

```mermaid
sequenceDiagram
    participant UE
    box Source CU-CP
        participant RRC as RRC UE
        participant CUCPP as CU-CP
        participant XnAP
    end
    participant PeerGNB as Target gNB

    Note over CUCPP: Measurement report triggers HO decision
    CUCPP->>XnAP: Trigger Handover Preparation
    XnAP->>RRC: on_handover_preparation_message_required()
    Note over RRC: Prepare RRC container for target gNB
    XnAP->>PeerGNB: HandoverRequest
    Note over PeerGNB: Allocate resources in target cell
    PeerGNB->>XnAP: HandoverRequestAck
    XnAP->>CUCPP: on_new_rrc_handover_command()
    CUCPP->>RRC: Trigger RRCReconfiguration (HO command)
    RRC->>UE: RRCReconfiguration (DL-DCCH)
    Note over UE: Execute handover to target cell
```

#### Inter-gNB Handover Resource Allocation — Xn (Target)

Allocates resources on the target gNB side when a peer gNB sends a Handover Request over Xn (TS 38.423 section 8.2.1).

```mermaid
sequenceDiagram
    participant DU
    box Target CU-CP
        participant F1AP as F1AP (CU)
        participant DUP as DU Processor
        participant RRC as RRC UE
        participant CUCPP as CU-CP
        participant XnAP
    end
    participant PeerGNB as Source gNB

    PeerGNB->>XnAP: HandoverRequest
    XnAP->>CUCPP: on_xnap_handover_request()
    Note over CUCPP: Allocate UE context, setup bearers
    CUCPP->>F1AP: UEContextSetupRequest
    F1AP->>DUP: on_ue_rrc_context_creation_request()
    Note over DUP: Create UE and PDCP contexts in target cell
    DUP->>RRC: add_ue()
    F1AP->>DU: F1AP UEContextSetupRequest
    Note over DU: Allocate resources in target cell
    DU->>F1AP: F1AP UEContextSetupResponse
    XnAP->>PeerGNB: HandoverRequestAck
    Note over XnAP,CUCPP: Await RRCReconfigurationComplete and SN Status Transfer
```

#### SN Status Transfer

Transfers PDCP sequence number state (COUNT values) from the source gNB to the target gNB after the UE executes an Xn handover, ensuring lossless bearer continuity (TS 38.423 section 8.2.2). This is pull-based: the target CU-CP asks XnAP to await the transfer rather than XnAP pushing a notification when it arrives.

```mermaid
sequenceDiagram
    box Target CU-CP
        participant CUCPP as CU-CP
        participant XnAP
    end
    participant SourceGNB as Source gNB

    CUCPP->>XnAP: handle_sn_status_transfer_expected()
    Note over XnAP: Await SNStatusTransfer from source gNB
    SourceGNB->>XnAP: SNStatusTransfer
    Note over XnAP: Convert ASN.1 to internal SN status format
    Note over CUCPP: Apply PDCP COUNT values to target bearers
```

#### Conditional Handover — Preparation

Prepares one or more candidate target cells ahead of time so the UE can execute the handover autonomously once its own trigger condition is met (TS 38.331 section 5.3.5.13). Triggered by a measurement report, an explicit external command, or automatically on UE setup. Each candidate is resolved either to a local DU cell or, if not locally served, to a neighbour gNB reachable over Xn.

```mermaid
sequenceDiagram
    participant UE
    participant DU as DU (Candidate)
    box CU-CP
        participant RRC as RRC UE
        participant CUCPP as CU-CP
        participant F1AP as F1AP (CU)
        participant XnAP
    end
    participant PeerGNB as Peer gNB (Candidate)

    Note over CUCPP: CHO policy, explicit trigger, or auto-CHO on UE setup
    loop For each candidate PCI
        alt Candidate cell served by a local DU
            CUCPP->>F1AP: UEContextSetupRequest (CHO candidate)
            F1AP->>DU: F1AP UEContextSetupRequest
            Note over DU: Allocate UE context with CHO trigger config
            DU->>F1AP: F1AP UEContextSetupResponse
        else Candidate cell served by a peer gNB
            CUCPP->>XnAP: handle_handover_request_required() (CHO candidate)
            XnAP->>PeerGNB: HandoverRequest
            Note over PeerGNB: Allocate UE context with CHO trigger config
            PeerGNB->>XnAP: HandoverRequestAck
        end
    end
    CUCPP->>RRC: Trigger RRCReconfiguration (CHO config, candidate cells)
    RRC->>UE: RRCReconfiguration (DL-DCCH, condReconfigToAddModList)
    Note over UE: Monitor trigger conditions autonomously
```

#### Conditional Handover — Execution

Once a candidate's trigger condition is met, the UE executes the handover to that cell on its own, without a further network command. The CU-CP releases the source (and any non-selected candidate) resources afterwards. Cancellation (a prepared candidate becomes invalid before execution) and reconfiguration (updating a still-pending candidate's config) follow a similar shape via `conditional_handover_cancellation_routine` / `conditional_handover_reconfiguration_routine`, not diagrammed separately here.

```mermaid
sequenceDiagram
    participant UE
    participant TargetDU as DU (Selected Candidate)
    box CU-CP
        participant CUCPP as CU-CP
        participant F1AP as F1AP (CU)
    end
    participant SourceDU as DU (Source)

    Note over UE: CHO trigger condition met
    UE->>TargetDU: RRCReconfigurationComplete (UL-DCCH)
    TargetDU->>F1AP: UL RRC Message Transfer
    F1AP->>CUCPP: Notify CHO execution on selected candidate
    Note over CUCPP: Mark other prepared candidates as no longer needed
    CUCPP->>F1AP: UEContextReleaseCommand (source + non-selected candidates)
    F1AP->>SourceDU: F1AP UEContextReleaseCommand
    Note over SourceDU: Release radio resources
    SourceDU->>F1AP: F1AP UEContextReleaseComplete
```

---

### Connection Release

#### UE Context Release

Releases the UE context following an AMF-initiated release command (TS 38.413 section 8.3.3).

```mermaid
sequenceDiagram
    participant UE
    participant DU
    box CU-CP
        participant RRC as RRC UE
        participant CUCPP as CU-CP
        participant F1AP as F1AP (CU)
        participant E1AP as E1AP (CU-CP)
        participant NGAP
    end
    participant CUUP as CU-UP
    participant AMF

    AMF->>NGAP: UEContextReleaseCommand
    NGAP->>CUCPP: on_new_ue_context_release_command()
    Note over CUCPP: Initiate UE release sequence
    CUCPP->>RRC: Trigger RRCRelease
    RRC->>UE: RRCRelease (DL-DCCH)
    Note over UE: Enter RRC Idle state
    CUCPP->>F1AP: UEContextReleaseCommand
    F1AP->>DU: F1AP UEContextReleaseCommand
    Note over DU: Release radio resources
    DU->>F1AP: F1AP UEContextReleaseComplete
    CUCPP->>E1AP: BearerContextReleaseCommand
    E1AP->>CUUP: E1AP BearerContextReleaseCommand
    Note over CUUP: Release GTP-U tunnels
    CUUP->>E1AP: E1AP BearerContextReleaseComplete
    NGAP->>AMF: UEContextReleaseComplete
```

#### UE Suspend

Transitions a connected UE to RRC Inactive state (TS 38.331 section 5.3.8), preserving its context for a later RRC Resume instead of a full release. The UE Manager marks the context inactive and stores its I-RNTI for the eventual resume lookup before the CU-CP releases the DU's radio resources and CU-UP bearers as usual.

```mermaid
sequenceDiagram
    participant UE
    participant DU
    box CU-CP
        participant RRC as RRC UE
        participant CUCPP as CU-CP
        participant UEM as UE Manager
        participant F1AP as F1AP (CU)
        participant E1AP as E1AP (CU-CP)
    end
    participant CUUP as CU-UP

    Note over CUCPP: Core Network Assist Info for Inactive available and RRC Inactive supported
    CUCPP->>UEM: set_inactive()
    Note over UEM: Store I-RNTI for resume lookup
    CUCPP->>E1AP: BearerContextModificationRequest (suspend)
    E1AP->>CUUP: E1AP BearerContextModificationRequest
    Note over CUUP: Suspend bearer context
    CUUP->>E1AP: E1AP BearerContextModificationResponse
    CUCPP->>RRC: Trigger RRCRelease (with suspendConfig)
    RRC->>UE: RRCRelease (DL-DCCH)
    Note over UE: Enter RRC Inactive state
    CUCPP->>F1AP: UEContextReleaseCommand
    F1AP->>DU: F1AP UEContextReleaseCommand
    Note over DU: Release radio resources
    DU->>F1AP: F1AP UEContextReleaseComplete
```

---

### UE Capabilities

#### UE Capability Transfer

Requests and stores UE radio access capabilities (TS 38.331 section 5.6.1). Typically triggered after RRC Setup completes.

```mermaid
sequenceDiagram
    participant UE
    box CU-CP
        participant RRC as RRC UE
        participant CUCPP as CU-CP
    end

    Note over CUCPP,RRC: Triggered after connection is established
    CUCPP->>RRC: Trigger UE Capability Transfer
    RRC->>UE: UECapabilityEnquiry (DL-DCCH SRB1)
    UE->>RRC: UECapabilityInformation
    Note over RRC: Parse and store NR capabilities
    RRC->>CUCPP: Return capabilities
```

---

### Public Warning System

#### Write-Replace Warning

Delivers a Write-Replace Warning request from the AMF to all connected DUs, broadcasting an ETWS (SIB6/SIB7) or CMAS (SIB8) warning message (TS 38.413 section 8.9.1 / TS 38.473 section 8.5.1). The CU-CP maps the warning content to the corresponding SIB type(s), filters cells by the NGAP-provided NR CGI list, and fans out one F1AP request per DU in parallel.

```mermaid
sequenceDiagram
    participant AMF
    box CU-CP
        participant NGAP
        participant CUCPP as CU-CP
        participant F1AP as F1AP (CU)
    end
    participant DU as DU (one per connected DU)

    AMF->>NGAP: WriteReplaceWarningRequest
    NGAP->>CUCPP: on_write_replace_warning_request()
    Note over CUCPP: Map warning content to SIB6/SIB7/SIB8, filter cells by NR CGI list
    loop For each connected DU
        CUCPP->>F1AP: WriteReplaceWarningRequest
        F1AP->>DU: F1AP WriteReplaceWarningRequest
        Note over DU: Broadcast SIB6/SIB7/SIB8 warning message
        DU->>F1AP: F1AP WriteReplaceWarningResponse
        F1AP->>CUCPP: WriteReplaceWarningResponse
    end
    NGAP->>AMF: WriteReplaceWarningResponse
```

---

### Positioning

#### E-CID Measurement

Requests Enhanced Cell ID (E-CID) measurements for a UE (TS 38.455 section 8.2.1). This does not contact F1AP/the DU: both the on-demand and periodic modes pull already-cached measurement results from the UE's CU-CP context.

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

#### Measurement

Coordinates positioning measurements across multiple DUs for a given request (TS 38.455 section 8.5.1). The NRPPa layer fans out F1AP Positioning Measurement Requests to each relevant DU, aggregates the results, and returns them to the LMF.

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
```

#### Positioning Information Exchange

Retrieves SRS configuration and positioning-related information for a UE from its serving DU (TS 38.455 section 8.2.6).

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

#### Positioning Activation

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

#### TRP Information Exchange

Retrieves Transmission/Reception Point (TRP) information from connected DUs (TS 38.455 section 8.2.8). If the requested TRP list is empty, or contains any TRP ID not already cached from a previous exchange, NRPPa asks the CU-CP to aggregate fresh TRP info from all DUs over F1AP.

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
