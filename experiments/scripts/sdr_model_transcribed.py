"""
sdr_model_transcribed.py — faithful TRANSCRIPTION of the official SDR-RDMA
artifact model  sdr-model/fct_model.py
(https://github.com/spcl/sdr-rdma-artifact, commit 49a24af61dd1326fa91e0e93062ff2c15ec3f229).

Why a transcription?  In the environment used to prepare this project,
executing code downloaded from the internet was not permitted, so the
artifact's equations were transcribed function by function (same names,
same arguments, same arithmetic, same constants).  The reproduction script
can run EITHER this module (`--backend transcribed`, default) OR the
unmodified official file (`--backend official`, after scripts/fetch_artifact.sh);
`experiments/scripts/compare_backends.py` checks that both give identical
numbers.  Equations correspond to SDR-RDMA paper Sec. 4.2 and Appendices A/B.

Confirmed 18 Nov 2026: the unmodified official file was run on the course cluster
(cluster_jobs/run_official_artifact.sh); every output is identical to this
transcription (max. relative difference 3.4e-13, results/logs/cluster/R1_official_cluster.log).
"""
import math
import sys

import numpy as np

default_tolerance = 1e-15
seed = 12345


def sr_expected_R_max_tail(msg_size, P, tol=1e-5, max_sum_terms=1000):
    """E[R_max] = sum_k 1 - (1 - P^k)^msg_size (tail-sum formula), truncated at tol."""
    total = 0.0
    for k in range(max_sum_terms):
        term = 1 - (1 - (P ** k)) ** msg_size
        total += term
        if term < tol:
            break
    return total


def sr_model_tail_sum_msg_time(msg_size, P, D_inj, RTT, RTO, tol=default_tolerance):
    """T = K*D_inj + (E[R_max]-1)*(RTO + D_inj) + RTT."""
    E_R_max = sr_expected_R_max_tail(msg_size, P, tol)
    return msg_size * D_inj + (E_R_max - 1) * (RTO + D_inj) + RTT


def sr_simulate_msg_time(msg_size, P, D_inj, RTT, RTO, num_simulations=100000):
    n_transmissions = np.random.geometric(p=1 - P, size=(num_simulations, msg_size))
    pkt_indices = np.arange(1, msg_size + 1)
    msg_times = pkt_indices * D_inj + (n_transmissions - 1) * (RTO + D_inj) + RTT
    return np.max(msg_times, axis=1)


def lossless_msg_time(msg_size, D_inj, RTT):
    return D_inj * msg_size + RTT


def packet_drop_probability(P_drop_per_hop, num_hops=1):
    return 1 - (1 - P_drop_per_hop) ** (2 * num_hops)


def chunk_drop_probability(n_pkts_per_chunk, P_pkt_drop):
    return 1 - (1 - P_pkt_drop) ** n_pkts_per_chunk


def fec_binom_term(K, M, i, P_drop):
    if not (0 <= i <= K + M):
        sys.exit("i must be between 0 and K+M inclusive.")
    if K < 0 or M < 0:
        sys.exit("K and M must be non-negative.")
    if P_drop < 0 or P_drop > 1:
        sys.exit("P_drop must be between 0 and 1.")
    log_comb = math.lgamma(K + M + 1) - math.lgamma(i + 1) - math.lgamma(K + M - i + 1)
    log_term = log_comb + i * math.log(P_drop) + (K + M - i) * math.log(1 - P_drop)
    return math.exp(log_term)


def fec_mds_fail_probability(K, M, P_drop):
    P_fec_succ = 0
    for i in range(M + 1):
        P_fec_succ += fec_binom_term(K, M, i, P_drop)
    return 1 - max(0, min(1 - default_tolerance, P_fec_succ))


def fec_xor_fail_probability(K, M, P_drop):
    pkts_per_modulo_group = int(K / M) + 1
    P_xor_succ = ((1 - P_drop) ** pkts_per_modulo_group
                  + pkts_per_modulo_group * P_drop * ((1 - P_drop) ** (pkts_per_modulo_group - 1))) ** M
    return 1 - max(0, min(1 - default_tolerance, P_xor_succ))


def fec_blocking_fail_probability(total_elems, fec_config, P_drop, fec_scheme="mds"):
    assert fec_scheme == "xor" or fec_scheme == "mds"
    K = fec_config[0]
    M = fec_config[1]
    assert total_elems % K == 0
    n_blocks = total_elems / K
    P_block_succ = 0
    if fec_scheme == "mds":
        P_block_succ = 1 - fec_mds_fail_probability(K, M, P_drop)
    elif fec_scheme == "xor":
        P_block_succ = 1 - fec_xor_fail_probability(K, M, P_drop)
    return 1 - P_block_succ ** n_blocks


def fec_config_get_str(fec_config_list):
    assert len(fec_config_list) == 2
    return f"{fec_config_list[0]},{fec_config_list[1]}"


def pad_to_multiple(a, k):
    if a % k == 0:
        return a
    return int(a + (k - a % k))


def fec_model_msg_time(msg_size, fec_config, P_drop, D_inj, RTT, RTO, fec_scheme="mds"):
    """T = T_base_fec + T_fallback_sr + RTT*(1 + P_fail_any*(0.5+1))."""
    assert fec_scheme == "xor" or fec_scheme == "mds"
    K = fec_config[0]
    M = fec_config[1]
    msg_size_padded = pad_to_multiple(msg_size, K)
    n_blocks = msg_size_padded / K
    T_base_fec = n_blocks * (K + M) * D_inj
    P_block_fail = 0
    if fec_scheme == "mds":
        P_block_fail = fec_mds_fail_probability(K, M, P_drop)
    elif fec_scheme == "xor":
        P_block_fail = fec_xor_fail_probability(K, M, P_drop)
    N_expected_block_failures = n_blocks * P_block_fail
    T_fallback_sr = 0
    if N_expected_block_failures > 0:
        T_fallback_sr = sr_model_tail_sum_msg_time(K * N_expected_block_failures, P_drop, D_inj, RTT, RTO,
                                                   tol=default_tolerance) - RTT
    P_at_least_one_block_failed = 1 - (1 - P_block_fail) ** n_blocks
    Ack_overhead = RTT * (1 + P_at_least_one_block_failed * (0.5 + 1))
    return T_base_fec + T_fallback_sr + Ack_overhead


def fec_simulate_msg_time(msg_size, fec_config, P_drop, D_inj, RTT, RTO, fec_scheme="mds", num_simulations=100000):
    assert fec_scheme == "xor" or fec_scheme == "mds"
    K = fec_config[0]
    M = fec_config[1]
    msg_size_padded = pad_to_multiple(msg_size, K)
    n_blocks = msg_size_padded / K
    T_base_fec = n_blocks * (K + M) * D_inj
    P_block_fail = 0
    if fec_scheme == "mds":
        P_block_fail = fec_mds_fail_probability(K, M, P_drop)
    elif fec_scheme == "xor":
        P_block_fail = fec_xor_fail_probability(K, M, P_drop)
    simulated_fec_successes = np.random.binomial(n=n_blocks, p=1 - P_block_fail, size=num_simulations)
    n_failed_blocks = n_blocks - simulated_fec_successes
    n_failed_packets = (K * n_failed_blocks).astype(int)
    T_fallback_sr_times = np.zeros(num_simulations)
    for i in range(num_simulations):
        if n_failed_packets[i] > 0:
            T_sr = sr_simulate_msg_time(n_failed_packets[i], P_drop, D_inj, RTT, RTO, num_simulations=1).mean()
            T_fallback_sr_times[i] = T_sr - RTT
    T_ack_overheads = np.where(simulated_fec_successes < n_blocks, RTT * 2.5, RTT)
    return T_base_fec + T_fallback_sr_times + T_ack_overheads
