# Original SDR-RDMA work versus this project

Legend — **Verified in paper**: the feature is described in the cited section
of SDR-RDMA (we checked, we did not assume).  **Ours**: status in this project.

| Feature | Verified in SDR-RDMA? (where) | This project | Genuinely additional? |
|---|---|---|---|
| Software-defined reliability architecture (SDK between unreliable RDMA and reliability layer) | Yes (Sec. 3, Fig. 1) | Modelled in software: explicit chunk protocol + bitmap receiver (`src/baseline`) | No |
| Receive-buffer bitmap / partial completion | Yes (Sec. 3.1.1) | `src/common/bitmap.*`, `sdr_rx_msg_t` | No |
| Chunk tracking, MTU-multiple chunk size | Yes (Sec. 3.1.1, 3.2) | chunk = c packets; chunk lost if any packet lost (as Sec. 5.4.2) | No |
| Late-packet protection / generations | Yes (Sec. 3.3) | simplified: receive table rejects chunks of released messages (`SDR_ERR_STALE`) | No (simplified) |
| Selective repeat with RTO and SACK | Yes (Sec. 4.1.1) | `SR_RTO`; SACK encoding in `src/retransmission` | No |
| NACK for SR | Approximated as RTO = 1 RTT (Sec. 5.1.1) | real gap detection on sequence numbers + RTO fallback (`SR_NACK`) | Refinement |
| XOR modulo-group EC | Yes (Sec. 5.1.1, App. B) | `src/erasure_coding/xor_ec.c` | No |
| MDS (Reed–Solomon) EC | Yes, via Intel ISA-L (Sec. 5.1.1) | own Cauchy-RS over GF(2^8) (unoptimised) | No |
| EC→SR fallback with FTO, global timeout | Yes (Sec. 4.1.2) | implemented (paper mode) | No |
| Parity-aware **minimal** NACK | No (whole failed submessage is resent) | `--request minimal` | **Yes (small)** |
| Completion-time model (i.i.d.) | Yes (Sec. 4.2, App. A/B; artifact `fct_model.py`) | re-implemented in C, matches the artifact to floating-point precision (R2) | No |
| **Burst-aware** completion-time model (Markov loss) | No — i.i.d. assumption (Sec. 4.2.1) | exact DP for submessage failure + PGF for SR rounds (`src/adaptive/cost_model.c`) | **Yes (main candidate)** |
| **Online loss & burstiness estimation** from bitmaps | No | `sdr_estimator_t` (forgetting factor λ) | **Yes** |
| **Automatic per-message strategy & parity selection** | No (manual "guided choice", Fig. 9) | `sdr_controller_t` | Yes for SDR (idea known from HARQ) |
| CPU cost of coding in the decision | Measured (Fig. 11) but model assumes full overlap | CPU-in-the-loop simulation + exposed-CPU term | Yes for SDR (idea known) |
| DPA / BlueField offload | Yes (Sec. 3.4, 5.4) | **Not available — not reproduced** | — |
| Real 400 Gbit/s hardware evaluation | Yes (Israel-1) | **Not possible** (1 usable node, no second endpoint) | — |
| Ring-Allreduce cost accumulation | Yes (Sec. 5.3, App. C) | re-used as a scalability **model** driven by our simulator (S1) | Extension of the analysis |
