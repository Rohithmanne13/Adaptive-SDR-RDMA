# Test report

Every test that exists, and its **actual** status in the logged runs of 31 Oct 2026 on the development PC
(`tests_20261031_180948.log`, `tests_asan_20261031_180948.log`).
Tests written = tests executed here (no test is written-but-not-executed).

**Cluster execution (done, 31 Oct 2026, head node `master.local`):** all 40 tests (6 binaries) passed with the
system gcc 4.8.5 and with devtoolset-9 gcc 9.3.1 (`results/logs/cluster/cluster_tests_gcc48.log`,
`results/logs/cluster/cluster_tests_gcc9.log`). The ASan/UBSan builds could not be linked on the cluster because the
sanitizer runtime libraries are not installed there (`results/logs/cluster/cluster_tests_asan_ubsan_gcc9.log`,
`results/logs/cluster/tests_asan_20261031_184029.log`); the sanitizer column below is therefore from the development PC.

| File | Test | Normal build (-O2) | ASan + UBSan build |
|---|---|---|---|
| `tests/correctness/test_e2e_matrix.c` | `matrix_from_project_brief` | executed — passed | passed |
| `tests/correctness/test_e2e_matrix.c` | `edge_cases` | executed — passed | passed |
| `tests/integration/test_netsim.c` | `cpu_in_the_loop_delays_parity_and_decode` | executed — passed | passed |
| `tests/integration/test_netsim.c` | `burst_correlation_decays_with_idle_time` | executed — passed | passed |
| `tests/integration/test_netsim.c` | `lossless_timing_is_exact` | executed — passed | passed |
| `tests/integration/test_netsim.c` | `all_strategies_deliver_under_loss` | executed — passed | passed |
| `tests/integration/test_netsim.c` | `corruption_is_detected_and_repaired` | executed — passed | passed |
| `tests/integration/test_netsim.c` | `no_recovery_fails_under_loss` | executed — passed | passed |
| `tests/integration/test_netsim.c` | `duplicates_handled_paper_mode` | executed — passed | passed |
| `tests/integration/test_netsim.c` | `minimal_request_sends_less` | executed — passed | passed |
| `tests/integration/test_netsim.c` | `large_message_16MiB_data_mode` | executed — passed | passed |
| `tests/integration/test_netsim.c` | `simulation_agrees_with_model_iid` | executed — passed | passed |
| `tests/unit/test_common.c` | `crc32_known_vector` | executed — passed | passed |
| `tests/unit/test_common.c` | `crc32_incremental_equals_oneshot` | executed — passed | passed |
| `tests/unit/test_common.c` | `rng_deterministic_and_uniform` | executed — passed | passed |
| `tests/unit/test_common.c` | `bitmap_set_test_count_duplicates` | executed — passed | passed |
| `tests/unit/test_common.c` | `bitmap_missing_detection` | executed — passed | passed |
| `tests/unit/test_erasure.c` | `xor_brief_example_A5_B7_C9` | executed — passed | passed |
| `tests/unit/test_erasure.c` | `xor_every_single_missing_chunk` | executed — passed | passed |
| `tests/unit/test_erasure.c` | `xor_one_loss_per_group_limitation` | executed — passed | passed |
| `tests/unit/test_erasure.c` | `gf256_field_properties` | executed — passed | passed |
| `tests/unit/test_erasure.c` | `rs_recovers_every_pattern_up_to_m` | executed — passed | passed |
| `tests/unit/test_erasure.c` | `rs_large_k32_m8` | executed — passed | passed |
| `tests/unit/test_erasure.c` | `layout_and_min_request` | executed — passed | passed |
| `tests/unit/test_model.c` | `bernoulli_rate` | executed — passed | passed |
| `tests/unit/test_model.c` | `gilbert_rate_and_burst_length` | executed — passed | passed |
| `tests/unit/test_model.c` | `sub_fail_dp_matches_brute_force` | executed — passed | passed |
| `tests/unit/test_model.c` | `sub_fail_matches_paper_appendix_b_iid` | executed — passed | passed |
| `tests/unit/test_model.c` | `pgf_and_rmax` | executed — passed | passed |
| `tests/unit/test_model.c` | `chunk_level_params_from_packet_model` | executed — passed | passed |
| `tests/unit/test_model.c` | `estimator_converges` | executed — passed | passed |
| `tests/unit/test_model.c` | `adaptive_decisions_are_sane` | executed — passed | passed |
| `tests/unit/test_protocol.c` | `header_roundtrip_and_corruption` | executed — passed | passed |
| `tests/unit/test_protocol.c` | `geometry` | executed — passed | passed |
| `tests/unit/test_protocol.c` | `reassembly_any_order_with_duplicates` | executed — passed | passed |
| `tests/unit/test_protocol.c` | `integrity_and_invalid_metadata_rejected` | executed — passed | passed |
| `tests/unit/test_protocol.c` | `message_crc_catches_bad_reconstruction` | executed — passed | passed |
| `tests/unit/test_protocol.c` | `receive_table_multiple_ids_and_stale` | executed — passed | passed |
| `tests/unit/test_protocol.c` | `sack_encoding` | executed — passed | passed |
| `tests/unit/test_protocol.c` | `selective_repeat_resends_only_missing` | executed — passed | passed |

Total: 40 tests; checks per binary are printed in the logs (≈207 000 in total).

## Coverage of the brief's required tests (§17)

| Required | Test(s) |
|---|---|
| XOR parity generation | `xor_brief_example_A5_B7_C9`, `xor_every_single_missing_chunk` |
| XOR recovery | same + `xor_one_loss_per_group_limitation` |
| Missing-chunk detection | `bitmap_missing_detection`, `sack_encoding`, `selective_repeat_resends_only_missing` |
| Duplicate chunk handling | `bitmap_set_test_count_duplicates`, `reassembly_any_order_with_duplicates`, `duplicates_handled_paper_mode` |
| Message reconstruction | `reassembly_any_order_with_duplicates`, `matrix_from_project_brief` |
| Corrupted-message detection | `header_roundtrip_and_corruption`, `integrity_and_invalid_metadata_rejected`, `message_crc_catches_bad_reconstruction`, `corruption_is_detected_and_repaired` |
| Invalid metadata | `geometry`, `integrity_and_invalid_metadata_rejected` |
| Multiple message IDs | `receive_table_multiple_ids_and_stale` |
| Random-loss recovery | `all_strategies_deliver_under_loss`, `matrix_from_project_brief` |
| Burst-loss recovery | same (burst variants), `gilbert_rate_and_burst_length`, `burst_correlation_decays_with_idle_time` |
| Adaptive decision correctness | `adaptive_decisions_are_sane` (argmin property + sanity cases), `estimator_converges`, `sub_fail_dp_matches_brute_force` |
| Edge cases | `edge_cases` (1-byte message, M<k, M<m, 90 % loss, 1 MiB chunks, timeout paths) |
| Large messages | `large_message_16MiB_data_mode`, `matrix_from_project_brief` (4 MiB), `simulation_agrees_with_model_iid` |
| Sanitizers | whole suite under AddressSanitizer + UndefinedBehaviorSanitizer |
