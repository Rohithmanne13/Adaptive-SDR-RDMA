/* minimal_controller.c — the API example from docs/api.md, compiled by `make examples`.
 * 100 simulated 4 MiB messages over a long-haul link with SIMULATED burst losses;
 * the adaptive controller picks a strategy per message and learns from the bitmap trace. */
#include "../src/simulator/netsim.h"
#include "../src/adaptive/controller.h"
#include <stdio.h>

int main(void)
{
    sdr_net_params_t np; sdr_net_defaults(&np);              /* 400 Gbit/s, 25 ms RTT */
    sdr_cpu_params_t cpu = { 12.5e9, 12.5e9, 6.25e9, 6.25e9, 4, 1.0 };
    static sdr_controller_t ctl;
    sdr_ctrl_init(&ctl, &np, &cpu, 1, 1, 0, 0, 0, 32, 8);
    sdr_loss_model_t lm; sdr_loss_gilbert(&lm, 1e-3, 8.0);
    sdr_rng_t rng; sdr_rng_seed(&rng, 1);
    static uint8_t trace[1 << 16];
    double sum = 0;
    for (int i = 0; i < 100; i++) {
        const sdr_strategy_t *st = sdr_ctrl_decide(&ctl, 4u << 20, 4096, NULL);
        sdr_msg_params_t mp = { 4u << 20, 4096, 0, 0.0, (uint32_t)i };
        sdr_msg_result_t r;
        sdr_sim_message(&np, &mp, st, &lm, &rng, &r, trace, sizeof trace);
        sdr_est_update(&ctl.est, trace, r.trace_len);
        sum += r.completion_s;
        if (i % 25 == 0) {
            char nm[32]; sdr_strategy_name(st, nm, sizeof nm);
            sdr_chunk_loss_t e; sdr_est_get(&ctl.est, &e);
            printf("msg %3d: %-12s completion %.2f ms   estimate p=%.2e q11=%.2f\n", i, nm, r.completion_s * 1e3, e.p, e.q11);
        }
    }
    printf("mean completion over 100 messages: %.3f ms (virtual time, simulated losses)\n", sum / 100 * 1e3);
    return 0;
}
