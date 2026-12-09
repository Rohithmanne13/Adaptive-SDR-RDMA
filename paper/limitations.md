# Limitations (of this project) and deviations from the original paper

## 1. Hardware and environment
| Limitation | Consequence | How it is handled |
|---|---|---|
| The `student4` account can run only on the head node (compute-node jobs are held by PBS) | no real RDMA transfer between two hosts, no switch/link involved | software simulator; head-node perftest **loopback** used only as calibration (E13) |
| No NVIDIA DPA / BlueField | SDR backend offload and line-rate results not reproduced | stated explicitly; out of scope |
| No long-haul link, no WAN emulator | network times are virtual | every number labelled "virtual time" |
| Main campaign on a WSL2 laptop CPU | measured CPU costs differ from the cluster | E10 re-run on the cluster head node (XOR 3–6× cheaper there); E13 uses the cluster profile |

## 2. Modelling assumptions (simulator)
* Losses are **simulated** (Bernoulli or two-state Gilbert at packet level),
  not real traces and not physical InfiniBand losses (InfiniBand inside a
  cluster is essentially lossless).
* No packet reordering, no duplication by the network, no congestion
  control, a single flow, a lossless control path (ACK/NACK), and no ACK
  bandwidth. The last two are the same assumptions the SDR-RDMA model makes.
* One sender link serialises transmissions; receiver processing time is 0
  except for the modelled decode time.
* CPU-in-the-loop uses fixed per-byte rates (paper-derived or measured);
  cache effects and contention are not modelled.

## 3. Controller assumptions
* Chunk-level two-state Markov loss model. Submessages are treated as
  independent, and retransmissions as independent losses with the marginal
  rate. These approximations are least accurate at high loss rates, where
  the controller's weaker cases occur: heavy bursty loss on the long-haul link
  (up to 1.22× behind MDS(32,8)) and heavy loss for small messages on the
  datacenter link (up to 1.16×) (E4/E8).
* The candidate set is finite (SR plus 30 EC configurations); chunk size is an
  input, not optimised online.
* The estimator learns only from first-pass transmissions and uses a fixed
  forgetting factor (λ = 0.9; sensitivity in E12).
* The objective is mean completion time. Tail latency is reported but not
  optimised.

## 4. Implementation limitations
* The Reed–Solomon codec is a correct but **unoptimised** reference (≈0.11–0.19
  GB/s per core depending on load); ISA-L is much faster. The `paper` CPU profile is therefore
  derived from the paper's statement, not measured with our codec.
* The XOR kernel is portable C (auto-vectorised), not hand-written AVX-512.
* The late-packet protection is simplified to a receive table with stale-id
  rejection (no NULL memory key, no QP generations).

## 5. Deviations from the original paper (explained)
| Original | Ours | Why |
|---|---|---|
| RDMA immediate carries msg id / packet offset | explicit 48-byte header | no verbs; makes integrity checks explicit |
| SR "NACK" approximated as RTO = 1 RTT | real gap detection + RTO fallback | more realistic; model includes a tail term |
| EC model: all parity on the critical path | receiver completes as soon as data is decodable | matches the protocol description (ACK when recoverable) |
| Fallback resends whole submessages | paper mode **and** minimal-request mode | extension, evaluated in E3 |
| Python stochastic model | C discrete-event simulator | protocol-level detail, real bytes in data mode |
| Artifact model executed | official file executed on the course cluster (18 Nov 2026) and transcription executed on the dev PC; identical outputs | the dev-PC session could not execute downloaded code; resolved on the cluster |

## 6. Statistical limitations
5 repetitions per configuration. p99.9 is estimated from ≤ 1 500 messages and
is only indicative. "Best fixed strategy" is chosen in hindsight per
configuration from noisy medians, which slightly favours the fixed baselines.

## 7. Novelty limitations
Adaptive ARQ/FEC selection and adaptive redundancy are established ideas in
hybrid-ARQ research. The candidate novelty is the burst-aware generalisation of
the SDR-RDMA model and its online use on SDR bitmaps, assessed only by the
literature review in `literature_review.md`.
