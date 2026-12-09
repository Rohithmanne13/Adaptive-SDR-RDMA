/**
 * @file sdrsim.c
 * @brief Command-line driver for all experiments.
 *
 *   sdrsim run      [options]   simulate messages, write one CSV row per message
 *   sdrsim predict  [options]   print the analytical model prediction for each strategy
 *   sdrsim profile  [--chunk B] measure XOR / MDS / CRC CPU throughput on this machine
 *
 * Run `sdrsim help` for the option list.  All randomness derives from --seed.
 */
#include "../simulator/netsim.h"
#include "../adaptive/controller.h"
#include "../profiler/profiler.h"
#include "../common/rng.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { double p, burst; uint32_t n; } phase_t;

typedef struct {
    sdr_net_params_t np;
    uint64_t size; uint32_t chunk;
    double loss, burst;
    phase_t phases[16]; uint32_t nphases;
    char strategy[64];
    int minimal, fallback_nack;
    uint32_t trials, warmup; uint64_t seed;
    int data_mode; double corrupt;
    /* adaptive */
    int use_xor, use_mds, sr_rto;
    char ablation[32];
    double lambda, wcpu, max_overhead; uint32_t cores, k0, m0; uint64_t ref_size;
    double xor_enc, xor_dec, mds_enc, mds_dec;   /* optional fixed CPU rates */
    char label[512];
    int calibrate, cpu_loop;
    const char *out;
    int header;
} opts_t;

static uint64_t parse_size(const char *s)
{
    char *e; double v = strtod(s, &e);
    if (*e == 'K' || *e == 'k') v *= 1024.0;
    else if (*e == 'M' || *e == 'm') v *= 1024.0 * 1024.0;
    else if (*e == 'G' || *e == 'g') v *= 1024.0 * 1024.0 * 1024.0;
    return (uint64_t)(v + 0.5);
}

static void usage(void)
{
    puts("usage: sdrsim run|predict|profile|help [options]\n"
         " network : --bw GBPS(400) --rtt-ms MS(25) --rtt-us US --mtu B(4096) --alpha A(2) --beta B(0.5) --hdr B(0)\n"
         " message : --size B[K|M|G](1M) --chunk B[K|M](4K) --data --corrupt P\n"
         " loss    : --loss P(0) --burst B(1: i.i.d.; >1: Gilbert burst model, mean burst B packets)\n"
         "           --phases p:B:n,p:B:n,...   (non-stationary stream; overrides --loss/--trials)\n"
         " strategy: --strategy none|sr_rto|sr_nack|xor:K:M|mds:K:M|adaptive\n"
         "           --request paper|minimal(paper)  --fallback nack|rto(nack)\n"
         " adaptive: --codes xor|mds|xor,mds(xor,mds) --sr nack|rto(nack) --lambda L(0.9) --cores C(4) --wcpu W(1)\n"
         "           --max-overhead R(1.0) --ablation none|no_size|no_pattern|no_parity|no_cpu|oracle\n"
         "           --k0 K(32) --m0 M(8) --ref-size B(1M) --xor-enc/--xor-dec/--mds-enc/--mds-dec Bps\n"
         " cpu     : --calibrate (measure codec rates now) | --xor-enc ... given rates; CPU time is then also put\n"
         "           on the simulated timeline (encode before parity can be sent, decode before completion);\n"
         "           --no-cpu-loop keeps the rates for the controller only (paper assumption: coding is free)\n"
         " run     : --trials N(100) --warmup W(5) --seed S(1) --label TEXT --out FILE --no-header");
}

static int parse_phases(const char *s, opts_t *o)
{
    o->nphases = 0;
    const char *p = s;
    while (*p && o->nphases < 16) {
        double a, b; unsigned n; int used = 0;
        if (sscanf(p, "%lf:%lf:%u%n", &a, &b, &n, &used) != 3) return -1;
        o->phases[o->nphases++] = (phase_t){ a, b, n };
        p += used;
        if (*p == ',') p++;
    }
    return o->nphases ? 0 : -1;
}

static int parse_args(int argc, char **argv, opts_t *o)
{
    memset(o, 0, sizeof(*o));
    sdr_net_defaults(&o->np);
    o->size = 1u << 20; o->chunk = 4096; o->burst = 1.0;
    strcpy(o->strategy, "sr_nack");
    o->fallback_nack = 1; o->trials = 100; o->warmup = 5; o->seed = 1;
    o->use_xor = o->use_mds = 1; strcpy(o->ablation, "none");
    o->lambda = 0.9; o->wcpu = 1.0; o->cores = 4; o->k0 = 32; o->m0 = 8; o->ref_size = 1u << 20;
    o->max_overhead = 1.0; o->header = 1; o->cpu_loop = 1;
    for (int i = 2; i < argc; i++) {
        const char *a = argv[i];
#define NEXT() (i + 1 < argc ? argv[++i] : (fprintf(stderr, "missing value for %s\n", a), exit(2), ""))
        if      (!strcmp(a, "--bw"))       o->np.bw_gbps = atof(NEXT());
        else if (!strcmp(a, "--rtt-ms"))   o->np.rtt_s = atof(NEXT()) * 1e-3;
        else if (!strcmp(a, "--rtt-us"))   o->np.rtt_s = atof(NEXT()) * 1e-6;
        else if (!strcmp(a, "--mtu"))      o->np.mtu = (uint32_t)parse_size(NEXT());
        else if (!strcmp(a, "--alpha"))    o->np.alpha = atof(NEXT());
        else if (!strcmp(a, "--beta"))     o->np.beta = atof(NEXT());
        else if (!strcmp(a, "--hdr"))      o->np.hdr_bytes = (uint32_t)atoi(NEXT());
        else if (!strcmp(a, "--size"))     o->size = parse_size(NEXT());
        else if (!strcmp(a, "--chunk"))    o->chunk = (uint32_t)parse_size(NEXT());
        else if (!strcmp(a, "--data"))     o->data_mode = 1;
        else if (!strcmp(a, "--corrupt"))  o->corrupt = atof(NEXT());
        else if (!strcmp(a, "--loss"))     o->loss = atof(NEXT());
        else if (!strcmp(a, "--burst"))    o->burst = atof(NEXT());
        else if (!strcmp(a, "--phases"))   { if (parse_phases(NEXT(), o)) { fprintf(stderr, "bad --phases\n"); return -1; } }
        else if (!strcmp(a, "--strategy")) snprintf(o->strategy, sizeof(o->strategy), "%s", NEXT());
        else if (!strcmp(a, "--request"))  o->minimal = !strcmp(NEXT(), "minimal");
        else if (!strcmp(a, "--fallback")) o->fallback_nack = strcmp(NEXT(), "rto") != 0;
        else if (!strcmp(a, "--codes"))    { const char *v = NEXT(); o->use_xor = strstr(v, "xor") != NULL; o->use_mds = strstr(v, "mds") != NULL; }
        else if (!strcmp(a, "--sr"))       o->sr_rto = !strcmp(NEXT(), "rto");
        else if (!strcmp(a, "--lambda"))   o->lambda = atof(NEXT());
        else if (!strcmp(a, "--cores"))    o->cores = (uint32_t)atoi(NEXT());
        else if (!strcmp(a, "--wcpu"))     o->wcpu = atof(NEXT());
        else if (!strcmp(a, "--max-overhead")) o->max_overhead = atof(NEXT());
        else if (!strcmp(a, "--ablation")) snprintf(o->ablation, sizeof(o->ablation), "%s", NEXT());
        else if (!strcmp(a, "--k0"))       o->k0 = (uint32_t)atoi(NEXT());
        else if (!strcmp(a, "--m0"))       o->m0 = (uint32_t)atoi(NEXT());
        else if (!strcmp(a, "--ref-size")) o->ref_size = parse_size(NEXT());
        else if (!strcmp(a, "--xor-enc"))  o->xor_enc = atof(NEXT());
        else if (!strcmp(a, "--xor-dec"))  o->xor_dec = atof(NEXT());
        else if (!strcmp(a, "--mds-enc"))  o->mds_enc = atof(NEXT());
        else if (!strcmp(a, "--mds-dec"))  o->mds_dec = atof(NEXT());
        else if (!strcmp(a, "--calibrate")) o->calibrate = 1;
        else if (!strcmp(a, "--no-cpu-loop")) o->cpu_loop = 0;
        else if (!strcmp(a, "--trials"))   o->trials = (uint32_t)atoi(NEXT());
        else if (!strcmp(a, "--warmup"))   o->warmup = (uint32_t)atoi(NEXT());
        else if (!strcmp(a, "--seed"))     o->seed = strtoull(NEXT(), NULL, 10);
        else if (!strcmp(a, "--label"))    snprintf(o->label, sizeof(o->label), "%s", NEXT());
        else if (!strcmp(a, "--out"))      o->out = NEXT();
        else if (!strcmp(a, "--no-header")) o->header = 0;
        else { fprintf(stderr, "unknown option %s\n", a); return -1; }
#undef NEXT
    }
    if (o->nphases == 0) { o->phases[0] = (phase_t){ o->loss, o->burst, o->trials }; o->nphases = 1; }
    return 0;
}

static int make_loss(sdr_loss_model_t *lm, double p, double burst)
{
    if (p <= 0) { sdr_loss_none(lm); return 0; }
    if (burst <= 1.0) { sdr_loss_bernoulli(lm, p); return 0; }
    return sdr_loss_gilbert(lm, p, burst);
}

static void cpu_from_opts(const opts_t *o, sdr_cpu_params_t *cpu, int calibrate)
{
    memset(cpu, 0, sizeof(*cpu));
    cpu->ec_cores = o->cores; cpu->w_cpu = o->wcpu;
    if (calibrate && (o->xor_enc <= 0 || o->mds_enc <= 0)) {
        sdr_profile_t pr;
        if (sdr_profile_codes(o->chunk, 15.0, &pr) == SDR_OK) {
            sdr_profile_to_cpu(&pr, cpu);
            fprintf(stderr, "# calibrated (chunk %u B): xor enc %.3g B/s dec %.3g B/s | mds enc %.3g B/s dec %.3g B/s per core\n",
                    o->chunk, pr.xor_enc_Bps, pr.xor_dec_Bps, pr.mds_enc_Bps, pr.mds_dec_Bps);
        }
    }
    if (o->xor_enc > 0) cpu->xor_enc_Bps = o->xor_enc;
    if (o->xor_dec > 0) cpu->xor_dec_Bps = o->xor_dec;
    if (o->mds_enc > 0) cpu->mds_enc_Bps = o->mds_enc;
    if (o->mds_dec > 0) cpu->mds_dec_Bps = o->mds_dec;
}

/* Copy the CPU rates into the simulator's network parameters (CPU-in-the-loop). */
static void cpu_to_net(const sdr_cpu_params_t *cpu, sdr_net_params_t *np)
{
    np->xor_enc_Bps = cpu->xor_enc_Bps; np->xor_dec_Bps = cpu->xor_dec_Bps;
    np->mds_enc_Bps = cpu->mds_enc_Bps; np->mds_dec_Bps = cpu->mds_dec_Bps;
    np->ec_cores = (cpu->xor_enc_Bps > 0 || cpu->mds_enc_Bps > 0) ? cpu->ec_cores : 0;
}

static int cmd_run(const opts_t *o)
{
    FILE *f = o->out ? fopen(o->out, "w") : stdout;
    if (!f) { perror(o->out); return 1; }
    if (o->header)
        fprintf(f, "label,seed,msg_idx,phase,size,chunk,mtu,bw_gbps,rtt_us,loss,burst,strategy_cfg,strategy_used,"
                   "success,verified,completion_us,lossless_us,slowdown,tx_chunks,retx_chunks,data_chunks,parity_chunks,"
                   "wire_bytes,parity_bytes,retx_bytes,overhead_ratio,initial_lost,lost_total,ec_recovered,duplicates,"
                   "rejected,rto_events,nack_events,fallback,cpu_encode_us,cpu_decode_us,cpu_rx_us,sim_wall_us,"
                   "pred_us,est_p,est_q11\n");

    int adaptive = !strcmp(o->strategy, "adaptive");
    sdr_strategy_t fixed; memset(&fixed, 0, sizeof(fixed));
    if (!adaptive && sdr_strategy_parse(o->strategy, &fixed) != 0) { fprintf(stderr, "bad --strategy\n"); return 2; }
    fixed.minimal_request = o->minimal; fixed.fallback_nack = o->fallback_nack;

    sdr_controller_t *ctl = NULL;
    sdr_cpu_params_t cpu;
    cpu_from_opts(o, &cpu, o->calibrate);
    sdr_net_params_t netp = o->np;
    if (o->cpu_loop) cpu_to_net(&cpu, &netp);
    const sdr_net_params_t *np = &netp;
    if (adaptive) {
        ctl = (sdr_controller_t *)calloc(1, sizeof(*ctl));
        if (!ctl) return 1;
        int nopar = !strcmp(o->ablation, "no_parity");
        sdr_ctrl_init(ctl, np, &cpu, o->use_xor, o->use_mds, o->sr_rto, o->minimal, nopar, o->k0, o->m0);
        ctl->max_overhead = o->max_overhead;
        ctl->no_size = !strcmp(o->ablation, "no_size");
        ctl->no_pattern = !strcmp(o->ablation, "no_pattern");
        ctl->no_cpu = !strcmp(o->ablation, "no_cpu");
        ctl->ref_size = o->ref_size;
        sdr_est_init(&ctl->est, o->lambda, 1e-4, 100.0);
        for (uint32_t i = 0; i < ctl->ncand; i++) ctl->cand[i].fallback_nack = o->fallback_nack;
    }
    int oracle = adaptive && !strcmp(o->ablation, "oracle");

    sdr_rng_t rng; sdr_rng_seed(&rng, o->seed);
    uint32_t cap = sdr_num_chunks(o->size, o->chunk) * 2 + 1024;
    uint8_t *trace = (uint8_t *)malloc(cap);
    if (!trace) return 1;

    uint32_t idx = 0, ok = 0, total = 0;
    double sum_c = 0;
    for (uint32_t ph = 0; ph < o->nphases; ph++) {
        sdr_loss_model_t lm;
        if (make_loss(&lm, o->phases[ph].p, o->phases[ph].burst) != 0) { fprintf(stderr, "infeasible loss parameters\n"); return 2; }
        uint32_t pk = (uint32_t)sdr_ceil_div_u64(o->chunk, o->np.mtu);
        sdr_chunk_loss_t truth; sdr_chunk_loss_from_model(&lm, pk, &truth);
        uint32_t n = o->phases[ph].n + (ph == 0 ? o->warmup : 0);
        for (uint32_t t = 0; t < n; t++, idx++) {
            const sdr_strategy_t *st = &fixed;
            sdr_chunk_loss_t est = { 0, 0 };
            if (adaptive) {
                sdr_est_get(&ctl->est, &est);
                st = sdr_ctrl_decide(ctl, o->size, o->chunk, oracle ? &truth : NULL);
            }
            sdr_prediction_t pred; sdr_predict(np, o->size, o->chunk, st, oracle ? &truth : (adaptive ? &est : &truth), &cpu, &pred);
            sdr_msg_params_t mp = { o->size, o->chunk, o->data_mode, o->corrupt, idx };
            sdr_msg_result_t r;
            if (sdr_sim_message(np, &mp, st, &lm, &rng, &r, trace, cap) != SDR_OK) { fprintf(stderr, "simulation error\n"); return 1; }
            if (adaptive) sdr_est_update(&ctl->est, trace, r.trace_len < cap ? r.trace_len : cap);
            if (ph == 0 && t < o->warmup) continue;            /* warm-up: not recorded */
            char cfg[64], used[64];
            snprintf(cfg, sizeof(cfg), "%s%s%s", o->strategy, adaptive ? "/" : "", adaptive ? o->ablation : "");
            sdr_strategy_name(st, used, sizeof(used));
            double comp = r.completion_s * 1e6, ll = r.lossless_s * 1e6;
            fprintf(f, "%s,%llu,%u,%u,%llu,%u,%u,%.3f,%.3f,%.6g,%.3f,%s,%s,%d,%d,%.6f,%.6f,%.6f,%u,%u,%u,%u,"
                       "%llu,%llu,%llu,%.6f,%u,%u,%u,%u,%u,%u,%u,%d,%.3f,%.3f,%.3f,%.3f,%.6f,%.6g,%.6g\n",
                    o->label, (unsigned long long)o->seed, idx, ph, (unsigned long long)o->size, o->chunk, o->np.mtu,
                    o->np.bw_gbps, o->np.rtt_s * 1e6, o->phases[ph].p, o->phases[ph].burst, cfg, used,
                    r.success, r.verified, comp, ll, r.success ? comp / ll : NAN,
                    r.tx_chunks, r.retx_chunks, r.data_chunks, r.parity_chunks,
                    (unsigned long long)r.wire_bytes, (unsigned long long)r.parity_bytes, (unsigned long long)r.retx_bytes,
                    (double)(r.wire_bytes - r.payload_bytes) / (double)r.payload_bytes,
                    r.initial_lost, r.lost_total, r.ec_recovered, r.duplicates, r.rejected, r.rto_events, r.nack_events,
                    r.fallback_used, r.cpu_encode_ns / 1e3, r.cpu_decode_ns / 1e3, r.cpu_rx_ns / 1e3, r.sim_wall_ns / 1e3,
                    pred.t_total * 1e6, est.p, est.q11);
            total++; if (r.success) { ok++; sum_c += comp; }
        }
    }
    fprintf(stderr, "# %s: %u/%u messages succeeded, mean completion %.3f us\n",
            o->label[0] ? o->label : o->strategy, ok, total, ok ? sum_c / ok : NAN);
    free(trace); free(ctl);
    if (f != stdout) fclose(f);
    return 0;
}

static int cmd_predict(const opts_t *o)
{
    sdr_loss_model_t lm;
    if (make_loss(&lm, o->loss, o->burst) != 0) { fprintf(stderr, "infeasible loss parameters\n"); return 2; }
    uint32_t pk = (uint32_t)sdr_ceil_div_u64(o->chunk, o->np.mtu);
    sdr_chunk_loss_t cl; sdr_chunk_loss_from_model(&lm, pk, &cl);
    sdr_cpu_params_t cpu; cpu_from_opts(o, &cpu, o->calibrate);
    sdr_controller_t *ctl = (sdr_controller_t *)calloc(1, sizeof(*ctl));
    if (!ctl) return 1;
    sdr_ctrl_init(ctl, &o->np, &cpu, o->use_xor, o->use_mds, o->sr_rto, o->minimal, 0, o->k0, o->m0);
    /* also include sr_rto for completeness */
    sdr_strategy_t extra; sdr_strategy_parse(o->sr_rto ? "sr_nack" : "sr_rto", &extra);
    ctl->cand[ctl->ncand++] = extra;
    printf("strategy,chunk_p,chunk_q11,pred_net_us,pred_cpu_us,pred_total_us,p_fallback,e_failures,overhead\n");
    for (uint32_t i = 0; i < ctl->ncand; i++) {
        sdr_strategy_t s = ctl->cand[i]; s.fallback_nack = o->fallback_nack; s.minimal_request = o->minimal;
        sdr_prediction_t p; sdr_predict(&o->np, o->size, o->chunk, &s, &cl, &cpu, &p);
        char nm[64]; sdr_strategy_name(&s, nm, sizeof(nm));
        printf("%s,%.6g,%.6g,%.6f,%.6f,%.6f,%.6g,%.6g,%.6f\n", nm, cl.p, cl.q11, p.t_net * 1e6, p.t_cpu_exposed * 1e6,
               p.t_total * 1e6, p.p_fallback, p.e_failures, p.overhead_ratio);
    }
    free(ctl);
    return 0;
}

static int cmd_profile(const opts_t *o)
{
    sdr_profile_t p;
    if (sdr_profile_codes(o->chunk, 200.0, &p) != SDR_OK) return 1;
    printf("chunk_bytes,k,m,xor_enc_GBps,xor_dec_GBps,mds_enc_GBps,mds_dec_GBps,crc32_GBps\n");
    printf("%u,%u,%u,%.4f,%.4f,%.4f,%.4f,%.4f\n", p.chunk_size, p.k, p.m, p.xor_enc_Bps / 1e9, p.xor_dec_Bps / 1e9,
           p.mds_enc_Bps / 1e9, p.mds_dec_Bps / 1e9, p.crc_Bps / 1e9);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 2 || !strcmp(argv[1], "help") || !strcmp(argv[1], "--help")) { usage(); return argc < 2 ? 2 : 0; }
    opts_t o;
    if (parse_args(argc, argv, &o) != 0) { usage(); return 2; }
    if (!strcmp(argv[1], "run"))     return cmd_run(&o);
    if (!strcmp(argv[1], "predict")) return cmd_predict(&o);
    if (!strcmp(argv[1], "profile")) return cmd_profile(&o);
    usage();
    return 2;
}
