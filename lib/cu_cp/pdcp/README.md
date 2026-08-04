# SRB PDCP

The SRB PDCP component owns and manages the PDCP entities for Signalling Radio Bearers (SRB1 and SRB2) on a per-UE basis. One `srb_pdcp_ue_context` instance is held inside `du_processor_impl` per UE and acts as the bridge between F1AP and the RRC UE layer on the SRB data path (TS 38.323). Internally, each `srb_pdcp_entry` owns the `pdcp_entity` for one SRB, following the same per-bearer entity pattern used by PDCP in the CU-UP (one entity per DRB) and RLC in the DU (one entity per radio bearer).

Responsibilities:

- Create and hold `pdcp_entity` instances for SRB1 and SRB2 on behalf of the RRC UE.
- Decrypt incoming UL DCCH PDUs received from F1AP and deliver the plaintext RRC SDUs to the RRC UE.
- Encrypt outgoing DL RRC PDUs requested by the RRC UE and return the ciphertext for F1AP transmission.
- Configure PDCP ciphering and integrity protection on TX and RX paths independently.
- Reestablish PDCP entities after handover or radio link failure with updated AS security keys.
- Trigger UE release via the CU-CP when PDCP detects an unrecoverable error (integrity failure, protocol failure, COUNT wraparound).

The public contract toward the RRC UE is expressed through two interfaces in `include/ocudu/rrc/rrc_ue.h`: `rrc_ue_srb_pdcp_manager` (per-UE, implemented by `srb_pdcp_ue_context`) for SRB lifecycle operations (`create_srb`, `has_srb`, `get_srb_ids`), and `rrc_ue_pdcp_notifier` (per-SRB, implemented by `srb_pdcp_entry`) for data-path operations (`on_new_pdu`, `enable_tx_security`, `enable_rx_security`, `reestablish`). The F1AP side connects via `f1ap_pdcp_ul_dcch_adapter` in `lib/cu_cp/adapters/pdcp_adapters.h`. Per-UE teardown is handled through `pdcp_ue_context_removal_handler`. The procedures that trigger SRB creation and security configuration are documented in the [DU Processor](../du_processor/README.md) and [RRC UE](../../rrc/ue/README.md) layers.

---

## Data Paths

### Uplink: F1AP → PDCP → RRC

UL DCCH PDUs arrive from F1AP already encrypted. The `f1ap_pdcp_ul_dcch_adapter` routes them into `srb_pdcp_ue_context::handle_ul_dcch_pdu()`, which feeds them into the PDCP RX entity. After decryption and integrity verification the plaintext RRC SDU is delivered to the RRC UE via `rrc_ul_pdu_handler`.

```mermaid
sequenceDiagram
    participant DU
    box CU-CP
        participant F1AP as F1AP (CU)
        participant PDCP as SRB PDCP<br/>(DU Processor)
        participant RRC as RRC UE
    end

    DU->>F1AP: UL RRC Message Transfer (SRB1/SRB2)
    F1AP->>PDCP: on_ul_dcch_pdu() [via f1ap_pdcp_ul_dcch_adapter]
    Note over PDCP: Decrypt and verify integrity
    PDCP->>RRC: handle_ul_dcch_pdu() [plaintext RRC SDU]
    Note over RRC: Handle RRC message
```

### Downlink: RRC → PDCP → F1AP

When the RRC UE builds a DL RRC message it retrieves the per-SRB notifier via `rrc_ue_context_t::get_pdcp_notifier()` and calls `rrc_ue_pdcp_notifier::on_new_pdu()`. The PDCP TX entity encrypts and integrity-protects the PDU synchronously using an inline executor and returns the ciphertext in a `pdcp_tx_result`. The RRC UE then forwards the ciphertext to F1AP for transmission toward the DU.

```mermaid
sequenceDiagram
    participant DU
    box CU-CP
        participant F1AP as F1AP (CU)
        participant PDCP as SRB PDCP<br/>(DU Processor)
        participant RRC as RRC UE
    end

    Note over RRC: Build DL RRC message
    RRC->>PDCP: on_new_pdu(rrc_pdu) [via rrc_ue_pdcp_notifier]
    Note over PDCP: Encrypt and integrity-protect
    PDCP-->>RRC: pdcp_tx_result [ciphertext]
    RRC->>F1AP: handle_dl_rrc_message_transfer() [ciphertext]
    F1AP->>DU: DL RRC Message Transfer
```
