# System architecture

## 1. Layers

```mermaid
flowchart TB
  subgraph APP[Application / experiment driver]
    CLI["sdrsim CLI (src/tools/sdrsim.c)"]
  end
  subgraph CTRL[Adaptive reliability controller — project contribution]
    EST["Loss estimator<br/>p̂, q̂11 from first-pass bitmap trace"]
    CM["Cost model<br/>E[T] for SR / XOR(k,m) / MDS(k,m)<br/>Markov-loss DP + CPU term"]
    SEL["Selector: argmin E[T] + w·CPU<br/>(parity budget)"]
    EST --> CM --> SEL
  end
  subgraph REL[Reliability protocols]
    SR["Selective repeat<br/>RTO / NACK / SACK"]
    EC["Erasure coding<br/>XOR modulo groups · Cauchy-RS<br/>FTO → (minimal) NACK fallback"]
  end
  subgraph SDR[SDR abstraction (software model of SDR-RDMA Sec. 3)]
    CP["Chunk protocol: 48-byte header, CRC-32,<br/>message/chunk ids, receive table"]
    BM["Receive-buffer bitmap"]
  end
  subgraph NET[Channel model — VIRTUAL time]
    DES["Discrete-event simulator<br/>link serialization, RTT/2 delay"]
    LM["Loss models: Bernoulli / Gilbert-Elliott<br/>(SIMULATED losses)"]
  end
  CLI --> SEL --> REL
  REL --> CP --> BM
  CP <--> DES
  DES --> LM
  BM -- "first-pass loss trace" --> EST
```

Rendered PNG versions of every diagram are in `docs/diagrams/`.

## 2. Components and source files

| Component (brief) | Responsibility | Files |
|---|---|---|
| A — baseline transfer | chunking, wire header, integrity, reconstruction, multiple message ids | `src/baseline/chunk_protocol.{h,c}`, `src/common/{bitmap,crc32}.{h,c}` |
| B — selective retransmission | missing-chunk detection, NACK list, SACK, untimed reference transfer | `src/retransmission/selective_repeat.{h,c}` |
| C — XOR erasure coding (+ MDS) | encode/decode, recoverability, minimal request | `src/erasure_coding/{ec.h,ec_layout.c,xor_ec.c,rs_ec.c}` |
| D — adaptive controller | estimator, candidate set, selection | `src/adaptive/controller.{h,c}` |
| E — adaptive parity | (k, m, code) are part of the candidate set | same |
| F — performance analysis | completion/recovery latency, bytes, CPU, goodput | `src/simulator/netsim.{h,c}`, `src/profiler/`, `experiments/scripts/analyze.py` |
| Simulator | discrete-event timing, loss injection | `src/simulator/{netsim,loss_model}.{h,c}` |
| Profiler | measured codec/CRC throughput | `src/profiler/profiler.{h,c}` |

## 3. Data flow of one message

```mermaid
sequenceDiagram
  participant C as Controller
  participant S as Sender
  participant L as Link + loss model
  participant R as Receiver (bitmap)
  C->>S: strategy for this message (e.g. MDS(16,4))
  S->>S: chunk + header (+ encode parity)
  loop first pass, wire order
    S->>L: chunk / parity
    L-->>R: delivered after T_tx + RTT/2 (or dropped)
  end
  alt SR
    R-->>S: SACK per chunk / NACK on sequence gap
    S->>L: retransmit only missing chunks (RTO fallback)
  else EC
    R->>R: decode submessages as soon as recoverable
    R-->>S: after FTO: NACK of undecodable submessages (paper: all k / ext.: minimal)
    S->>L: fallback SR for requested chunks
  end
  R->>R: finalize: full bitmap AND whole-message CRC
  R-->>S: final ACK (completion time recorded)
  R-->>C: first-pass loss trace → estimator update
```

## 4. Memory and buffer management
* **Sender**: the message buffer is borrowed (`sdr_tx_msg_t.data`); per-chunk
  CRCs are pre-computed once.  Parity buffers (`P × chunk_size`) are allocated
  per message in data mode.
* **Receiver**: one zero-padded buffer of `n_chunks × chunk_size` bytes per
  posted message, so the short last chunk can take part in coding without
  special cases; padding is re-zeroed after decoding (`sdr_rx_mark_recovered`).
* **Receive table**: fixed number of slots; posting a message reuses a free
  slot and increments its generation; releasing frees all memory, after which
  late chunks are rejected as stale.
* Every allocation is checked; every error path frees what was allocated
  (verified with AddressSanitizer, `make sanitize`).

## 5. What is modelled and what is real
| Aspect | Real (measured/executed) | Modelled |
|---|---|---|
| Chunking, headers, CRC, bitmap, duplicates, reconstruction | ✔ (data mode) | |
| XOR / RS encoding and decoding of real bytes | ✔ (data mode) | |
| CPU time of encode/decode/receive processing | ✔ measured (thread CPU clock) | |
| Network transmission time, RTT, link serialization | | ✔ virtual time |
| Packet loss | | ✔ pseudo-random (Bernoulli / Gilbert) |
| RDMA verbs, NIC, InfiniBand fabric, DPA | | ✗ not used |
