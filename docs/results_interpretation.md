# How to read the results

## Metrics
| Metric | Meaning | Real or modelled |
|---|---|---|
| completion time | first byte injected → sender receives final ACK | **virtual** |
| loss-free time | data injection time + 1 RTT | virtual |
| slowdown | completion / loss-free | virtual |
| recovery latency | median completion − loss-free (time lost to recovery) | virtual |
| bytes on the wire, parity bytes, retransmitted bytes, overhead ratio | counted transmissions | exact counts in the simulation |
| fallback rate | share of EC messages that needed the SR fallback | simulated |
| CPU encode/decode/receive time | thread CPU time spent on real bytes (data mode only) | **measured** |
| codec throughput | `sdrsim profile` (GB/s per core) | **measured** |
| goodput | message bits / completion time | virtual |

## Reading the summary tables (`results/processed/<ID>_summary.csv`)
* `median_ms` — median over the 5 repetitions of each repetition's mean
  completion (robust to one unlucky repetition); `q25_ms`/`q75_ms` its IQR;
  `mean_ms ± ci95_ms` — Student-t 95 % interval of the repetition means.
* `p99_ms`, `p999_ms` — tail over all messages pooled (with ~150–1500 messages per
  configuration, p99.9 is only indicative).
* `top_choice`, `top_choice_share` — for adaptive runs: the strategy used most
  often and how often.
* `<ID>_adaptive_vs_fixed.csv` — `ratio_to_best` = adaptive / best fixed
  strategy **chosen in hindsight per configuration** (a demanding baseline:
  no single fixed strategy achieves it everywhere); `speedup_vs_worst`.

## Typical patterns and why
* **Small messages on long links** are RTT-dominated: any retransmission costs
  ≥ 1 RTT (NACK) or ≥ 3 RTT (RTO), so EC (even plain replication of 1 chunk) wins.
* **Huge messages** (≫ bandwidth-delay product) hide retransmissions behind
  injection, so SR wins and parity is wasted bandwidth (paper Fig. 3a).
* **High loss** breaks low-parity EC (fallback), MDS with more parity survives.
* **Bursts** concentrate losses: XOR modulo groups fail more often than an
  i.i.d. model predicts; the burst-aware controller anticipates this.
* **Intra-cluster (DC)**: RTT of a few µs makes SR almost free; EC only adds
  bytes and CPU.

## Caveats when quoting numbers
Always add: "simulated losses, virtual network time, development PC (or
cluster) CPU, CPU profile = paper/measured".  Never call them InfiniBand
measurements.
