# Algorithms, data structures and correctness

## 1. Message format (wire header, 48 bytes, little-endian)

| Offset | Size | Field | Purpose |
|---:|---:|---|---|
| 0 | 4 | `magic` = "SDR1" | reject foreign data |
| 4 | 1 | `version` | protocol evolution |
| 5 | 1 | `flags` | PARITY, RETX, LAST |
| 6 | 2 | `reserved` (=0) | |
| 8 | 4 | `msg_id` | **message identity / sequence information** |
| 12 | 4 | `chunk_id` | data index or global parity index |
| 16 | 4 | `total_chunks` | geometry check |
| 20 | 4 | `payload_len` | length check |
| 24 | 8 | `msg_size` | geometry check |
| 32 | 4 | `chunk_size` | geometry check |
| 36 | 4 | `payload_crc` | per-chunk integrity |
| 40 | 4 | `msg_crc` | end-to-end integrity |
| 44 | 4 | `header_crc` | header integrity |

In SDR-RDMA the equivalent identity information travels in the 32-bit RDMA
immediate (10-bit message id, 18-bit packet offset, 4-bit user immediate,
paper Sec. 3.2.4).  We use an explicit header instead because our transport is
an application-level model (no RDMA immediates); this is a documented
deviation.

## 2. Data structures
* `sdr_bitmap_t` — 64-bit words + population count; `set()` returns *false* for
  duplicates; `missing()` skips full words.
* `sdr_rx_msg_t` — posted receive: geometry, zero-padded buffer, bitmap,
  learned `msg_crc`, counters (accepted, duplicates, recovered, rejected).
* `sdr_rx_table_t` — slots for several concurrent message ids (+ generation).
* `sdr_ec_layout_t` — M data chunks → L submessages of k (last may be shorter),
  P parity chunks in total.
* `sdr_estimator_t` — forgotten counts (n, l, n1, l11), prior, λ.
* `sdr_controller_t` — candidate strategies, CPU rates, ablation switches.

## 3. Receiver acceptance (pseudocode)

```
accept(rx, header, payload):
    h ← decode(header)                         # magic, version, reserved, header CRC
    if invalid(h)                         → reject (counts as LOST)
    if h.flags has PARITY                 → reject (EC layer handles parity)
    if h.msg_id ≠ rx.msg_id               → reject WRONG_MESSAGE
    if geometry(h) ≠ geometry(rx)         → reject BAD_LENGTH
    if h.chunk_id ≥ rx.n_chunks           → reject OUT_OF_RANGE
    if len ≠ expected_len(h.chunk_id)     → reject BAD_LENGTH
    if CRC(payload) ≠ h.payload_crc       → reject PAYLOAD_CRC
    if rx.msg_crc known and ≠ h.msg_crc   → reject MESSAGE_CRC
    if bitmap[h.chunk_id]                 → DUPLICATE (never overwrite)
    copy payload; bitmap.set(h.chunk_id); learn msg_crc
finalize(rx):
    success ⇔ bitmap full ∧ msg_crc known ∧ CRC(buffer[0:size]) = msg_crc
```

## 4. Selective repeat
* **Sender**: transmit chunks in order; each transmission arms a timer
  `RTO = (1+α)·RTT`; a timer fires a retransmission only if (i) it belongs to
  the newest transmission of that chunk and (ii) the chunk is not yet
  acknowledged.  Retransmissions have priority over not-yet-sent chunks.
* **Receiver**: every accepted chunk is acknowledged (cumulative + selective
  ACK, `sdr_sack_t`, 256-bit window).  With `SR_NACK`, a gap in the packet
  sequence numbers (or a CRC-rejected chunk) triggers an immediate NACK.
* **Termination**: the transfer completes when the bitmap is full; the final
  ACK reaches the sender RTT/2 later.

## 5. Erasure coding with fallback
```
sender:   for s in 0..L-1: send data(s); wait until parity(s) encoded; send parity(s)
receiver: on first arrival: arm FTO = T_inject_all + β·RTT
          on each arrival of submessage s: if recoverable(s): decode(s); done(s)
          if all submessages done: ACK → complete
          on FTO: for each failed s: request ← all k chunks (paper)
                                         or minimal_request(s) (ext.)
                  NACK(request)          # retransmitted with SR timers
sender global timeout (no arrival at all): resend all data with SR
```
**XOR recoverable(s)** ⇔ every modulo group `{i : i mod m = g}` has at most one
missing data chunk, and if one is missing its parity `g` arrived.
**MDS recoverable(s)** ⇔ missing data ≤ received parity.
**Minimal request**: XOR — per group `missing − 1` if its parity arrived else
`missing`; MDS — `missing − received_parity`.

## 6. Adaptive controller (flowchart)

```mermaid
flowchart TD
  A[new message: size S, chunk c] --> B[read estimator p̂, q̂11]
  B --> C{for each candidate<br/>SR, XOR k,m, MDS k,m}
  C --> D["E[T_net]: SR tail-sum with Markov PGF<br/>or EC base + P_fb·(β+1)RTT + E[T_SR(retx)]"]
  D --> E["E[T_cpu]: max(0, S/enc − S/BW) + decode of last submessage"]
  E --> F{overhead ≤ budget?}
  F -- no --> C
  F -- yes --> G[J = E[T_net] + w·E[T_cpu]]
  G --> C
  C -- all evaluated --> H[choose argmin J]
  H --> I[transfer message]
  I --> J[first-pass loss trace from bitmap/sequence gaps]
  J --> K["estimator: n,l,n1,l11 ← λ·(…) + counts"]
  K --> A
```

### 6.1 Cost model (interpretable; no hand-tuned thresholds)
* Chunk-level Markov chain: `P(L|L)=q11`, `P(L|N)=r=p(1−q11)/(1−p)`; i.i.d. when `q11 = p`.
* `G_N(s) = E[s^N]` for N first-pass losses among n chunks via a 2×2 matrix power.
* `E[R_max] = 1 + Σ_{q≥2} [1 − G_N(1 − p^{q−2})]`  (retransmissions independent).
* `T_SR = M·T_c + (E[R_max]−1)(RTO_eff+T_c) + RTT`, `RTO_eff = RTO` (SR_RTO) or
  `RTT` (+ tail term `p·(RTO−RTT)·E[R_max]`) for SR_NACK.
* `P_fail(submessage)` exact by dynamic programming over the wire order with
  state (previous lost?, groups already hit) for XOR or (previous lost?, #losses)
  for MDS; validated against brute-force enumeration (unit test) and against the
  paper's closed forms in the i.i.d. case.
* `T_EC = (M+P)·T_c + RTT·(1 + P_fb(β+1)) + T_SR(n_retx) − RTT` — identical to the
  artifact model when losses are i.i.d. and CPU is free (validated, R2).

**Why these and not thresholds?** Every switching point (SR↔EC, more/less parity)
emerges from comparing expected times computed from measurable quantities
(BW, RTT, size, chunk, p̂, q̂11, CPU rates); `w_cpu = 1` means CPU seconds on the
critical path count like network seconds.

### 6.2 Estimator
`p̂ = (l + a0)/(n + a0 + b0)` with prior `p0 = 1e-4`, weight 100;
`q̂11 = (l11 + 2p̂)/(n1 + 2)` clipped to `≥ p̂`; counts multiplied by λ (default 0.9)
before each message's update.  Complexity O(chunks) per message.

## 7. Failure, timeout and sequence handling
| Situation | Handling |
|---|---|
| chunk lost | SR: timer/NACK; EC: parity, else FTO-NACK |
| last chunk lost (no later packet reveals the gap) | RTO timer |
| retransmission lost again | its own RTO timer (stale timers ignored via transmission counter) |
| parity lost | counts as an erasure; XOR group with lost parity cannot repair its data loss |
| every chunk of a message lost | sender global timeout resends all data |
| corrupted chunk | CRC rejects it → treated as lost (NACK if enabled) |
| duplicate chunk | counted, never overwrites accepted data |
| late chunk after release | rejected as stale (receive table) |
| wrong/foreign message id | rejected |
| simulation safety | abort after 200·(M+P)+100000 transmissions → reported as failure, never as success |

## 8. Correctness arguments
1. **No incomplete message is reported as delivered**: success requires
   `finalize()`, which requires a full bitmap; bits are only set by `accept()`
   after all checks, or by `mark_recovered()` after a successful decode.
2. **No corrupted message is reported as delivered**: `finalize()` compares
   the CRC-32 of the reconstructed buffer with the sender's message CRC
   (carried in every authenticated header); in data mode the simulator
   additionally compares the bytes with the original (`verified`).  A test
   installs a wrong "recovered" chunk and checks that finalize fails.
3. **XOR decoding is correct**: in a group with exactly one missing member
   `d_j = p ⊕ (⊕_{i≠j} d_i)` because `p = ⊕_i d_i` and `x ⊕ x = 0`; tested for
   every single missing chunk for 28 (k, m) pairs.
4. **RS decoding is correct**: every square submatrix of a Cauchy matrix is
   non-singular, so any e ≤ m erasures with e surviving parity rows give a
   solvable system; tested exhaustively for all 512 loss patterns of k=6, m=3.
5. **Termination**: each lost chunk has an armed timer or a pending NACK; each
   retransmission is lost with probability < 1, so delivery happens with
   probability 1; the safety cap turns pathological cases into reported failures.
6. **Message identity**: chunks of another message id are rejected; chunks for
   released ids are stale; geometry fields must match the posted buffer.
