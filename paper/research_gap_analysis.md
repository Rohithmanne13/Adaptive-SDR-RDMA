# Research gap analysis

## The gap in one sentence
SDR-RDMA shows that the best reliability scheme for long-haul RDMA depends on
message size, drop rate, distance and bandwidth, and makes custom schemes
*possible* through its bitmap — but it leaves **choosing and tuning** the scheme
to a human, and its model assumes **independent** losses although real
inter-datacenter loss is congestion-driven and therefore often bursty.

## Evidence for the gap (from the paper itself)
1. "Achieving optimal message completion times in this scenario may require
   per-connection reliability protocol provisioning." (Sec. 2.1) — no
   provisioning mechanism is presented.
2. The headline improvement comes from "the guided choice and performance tuning
   of an optimal reliability algorithm" (Sec. 1) — the guide is a heat map
   (Fig. 9) computed offline.
3. "We assume that P_drop is i.i.d for each chunk" (Sec. 4.2.1).
4. Fig. 2 shows drop rates that vary by orders of magnitude between trials and
   correlate with packet size, which the authors attribute to switch-buffer
   congestion — a mechanism that typically produces correlated losses (this
   last step is our interpretation, not a claim of the paper).

## Why the gap matters
* A static choice tuned for one drop rate can be several times slower at
  another (paper Fig. 3c/10; our E4/E7).
* XOR parity protects against ≤ 1 loss per modulo group; under bursts the same
  average loss rate concentrates losses and breaks groups, so an i.i.d. model
  **over-estimates** what XOR/low-parity EC can repair (our unit test
  `adaptive_decisions_are_sane` and experiment E8).

## What this project contributes towards closing it
* An online controller that re-evaluates the paper's own cost model, extended
  to Markov losses and to CPU cost, using estimates learned from the bitmap.
* An evaluation methodology (E4, E8, E9, E11, E12) that compares the controller
  against every fixed strategy *and* against an oracle with true loss
  parameters, plus ablations of every input.

## What would still be needed (see docs/future_work.md)
Real long-haul or emulated WAN experiments, real loss traces, a DPA/NIC
implementation of the decision logic, comparison against optimised codecs
(ISA-L), a broader hybrid-ARQ literature search, and multi-flow interactions
(congestion control, fairness).
