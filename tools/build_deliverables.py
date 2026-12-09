#!/usr/bin/env python3
"""
build_deliverables.py — produce every submission file from the project sources.

    python3 tools/build_deliverables.py            # everything (incl. ZIP archives)
    python3 tools/build_deliverables.py --no-zip

Creates
  admin/        project_registration.xlsx/.csv
  presentation/ slides/final_presentation.pptx (+ .pdf handout), speaker_notes/speaker_notes.md(.pdf)
  report/       proposal + final report DOCX/PDF
  deliverables/ 01..07 folder structure (Part 4 of the brief) + NWC_Project_Complete.zip (without the bulk raw data)
Only existing results are used; nothing is invented.  Placeholders stay visible.
"""
from __future__ import annotations

import argparse
import csv
import datetime
import hashlib
import shutil
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import mdconvert  # noqa: E402

PAPER_TITLE = ("SDR-RDMA: Software-Defined Reliability Architecture for Planetary Scale RDMA Communication "
               "(Khalilov et al., SC'25, DOI 10.1145/3712285.3759902)")
DIAG = ROOT / "docs" / "diagrams"
FIG = ROOT / "results" / "figures"
MERMAID = {
    "docs/system_architecture.md": [DIAG / "architecture.png", DIAG / "dataflow.png"],
    "docs/algorithm.md": [DIAG / "controller_flowchart.png"],
}


# ------------------------------------------------------------------ spreadsheets
def spreadsheets():
    from openpyxl import Workbook
    from openpyxl.styles import Alignment, Font, PatternFill
    adm = ROOT / "admin"
    hdr = ["Name", "ID", "Project paper title", "Weekly updates"]       # EXACT column names required
    row = ["Rohith Sai Manne", "BT2024144", PAPER_TITLE,
           "31 Oct 2026: paper + artifact studied; simulator, SR/EC, adaptive controller implemented and tested; "
           "full simulation campaign run on development PC; on the course cluster head node (master.local): build + 40 tests "
           "with gcc 4.8.5 and 9.3.1, environment report, IB loopback, measured CPU costs (E10) and a smoke run of every "
           "experiment. Two-node run pending (PBS holds the jobs)."]
    wb = Workbook(); ws = wb.active; ws.title = "Registration"
    ws.append(hdr); ws.append(row)
    for c in ws[1]:
        c.font = Font(bold=True, color="FFFFFF"); c.fill = PatternFill("solid", fgColor="0072B2")
    for col, w in zip("ABCD", (26, 18, 70, 80)):
        ws.column_dimensions[col].width = w
    for r in ws.iter_rows(min_row=2):
        for c in r:
            c.alignment = Alignment(wrap_text=True, vertical="top")
    ws.freeze_panes = "A2"
    wb.save(adm / "project_registration.xlsx")
    with open(adm / "project_registration.csv", "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f); w.writerow(hdr); w.writerow(row)



# ------------------------------------------------------------------ presentation
SLIDES = [
    dict(title="Adaptive and Performance-Aware Software-Defined Reliability for RDMA",
         bullets=["Extending SDR-RDMA (Khalilov et al., SC'25; ETH Zurich, NVIDIA, Microsoft, CSCS)",
                  "Rohith Sai Manne · BT2024144 · NWC 883 — Network-based Computing for HPC and AI",
                  "Simulation study: virtual network time, simulated losses (1 usable IB node, no DPA)"],
         notes="Good morning. My project builds on an SC'25 paper about making RDMA reliable over very long, lossy links between datacenters. I will explain the problem with a simple story about sending a book, show what the paper did, what I added, and what my experiments show. Everything I measured is in a simulator, because my account can use only one node of our cluster; I will be clear about that throughout."),
    dict(title="What is RDMA?", image=DIAG / "rdma_analogy.png",
         bullets=["Network card copies data straight from one computer's memory into another's",
                  "No operating system in the way → microseconds latency, 100s of Gbit/s",
                  "Used by MPI, NCCL, AI training — and InfiniBand in our cluster"],
         notes="RDMA means remote direct memory access. Imagine a courier who walks directly into your friend's room and places the parcel on the desk, instead of leaving it at reception where someone must carry it upstairs. That is why it is fast. Our course used it with InfiniBand and MPI."),
    dict(title="Why is reliability a problem?", image=FIG / "R1_fig3_reproduction.png",
         bullets=["AI training now spans datacenters 1000s of km apart: round trip ≈ 25 ms, some packets lost",
                  "NICs fix losses by re-sending — every lost piece costs ≥ 1 round trip",
                  "Retransmission logic is burned into the chip → hard to change"],
         notes="Inside one building, InfiniBand almost never loses packets. Between cities, packets do get lost, and one round trip takes 25 milliseconds. If the network card has to ask again for a lost packet, the whole message waits. The graph, recomputed from the paper's own model, shows the message taking up to several times longer than without losses."),
    dict(title="What the SDR-RDMA paper does", image=DIAG / "bitmap.png",
         bullets=["Software-defined reliability: hardware moves the data, software decides how to recover",
                  "Key idea: a bitmap — one bit per piece of the message: 'arrived' or 'missing'",
                  "Builds two recovery methods on it: selective retransmission and erasure coding",
                  "Shows neither is always best; up to 5× faster with the right choice; DPA offload for 400 Gbit/s+"],
         notes="The paper puts a small software layer between the unreliable hardware and the application. The hardware fills a checklist, a bitmap, that says which pieces arrived. Software can then choose how to recover. Their main message: there is no single best way; it depends on distance, loss rate and message size. But they leave the choice to a human."),
    dict(title="Method 1 — Selective retransmission", image=DIAG / "analogy_book.png",
         bullets=["Like a friend saying: 'pages 3 and 5 are missing' — you resend only those pages",
                  "Cheap in bytes, but costs waiting for a round trip (or a timeout ≈ 3 round trips)",
                  "NACK = friend complains immediately; RTO = you wait and resend if no reply"],
         notes="Selective retransmission is like sending a book page by page; your friend tells you which pages did not arrive, and you resend only those. It wastes no paper, but you must wait for your friend's message to come back, which on a 3750 km link is 25 milliseconds, or 75 if you wait for a timeout."),
    dict(title="Method 2 — Erasure coding (XOR)", image=DIAG / "xor_example.png",
         bullets=["Send an extra 'recovery page': P = A ⊕ B ⊕ C",
                  "Example: A=5, B=7, C=9 → P=11.  B lost?  B = A ⊕ C ⊕ P = 7  ✔",
                  "No waiting — rebuilt immediately; cost: extra pages + CPU work",
                  "Limit: XOR rebuilds only ONE lost page per group; Reed–Solomon (MDS) rebuilds up to m"],
         notes="Erasure coding is like keeping extra mathematical recovery information. XOR is a simple operation where anything XOR itself gives zero, so knowing the other pages and the recovery page gives back the missing one. Here the numbers: 5 XOR 7 XOR 9 is 11, and 5 XOR 9 XOR 11 gives back 7. The price: more pages to send, and one XOR group can only fix one missing page."),
    dict(title="Limitations of the paper → my motivation", image=DIAG / "analogy_burst.png",
         bullets=["The best method changes with message size, distance, loss rate — chosen by hand in the paper",
                  "The paper's model assumes losses are independent (random)",
                  "Real losses often come in bursts → XOR groups break although the average loss is the same"],
         notes="Two gaps. First, the choice is manual; a datacenter link changes over time. Second, the paper's math assumes losses are independent, like coin flips. But congestion causes bursts: several pages in a row disappear. With the same average loss, bursts put two losses into one XOR group, which cannot be repaired. A good chooser must know about bursts."),
    dict(title="My idea: an adaptive, burst-aware controller", image=DIAG / "architecture.png",
         bullets=["Learns loss rate AND burstiness from the bitmap (no extra measurements)",
                  "Predicts completion time of SR and 30 XOR/MDS(k,m) options with the paper's formula, extended to bursts + CPU cost",
                  "Picks the fastest option for every message — no hand-tuned thresholds"],
         notes="My helper watches the checklist of every message: how many pages were lost, and whether losses came in a row. Before each new message, it calculates how long each option would take, using the paper's own formula, which I extended so it understands bursts and the CPU time for coding, and picks the fastest. Adaptive error correction exists in other networking areas; the new part here is the burst-aware model on top of SDR's bitmap."),
    dict(title="Implementation",
         bullets=["C11 library (~3 500 lines) + sdrsim tool; Python for experiments and plots",
                  "Real bytes: 48-byte headers, CRC-32 checks, bitmap, SR, XOR + Reed–Solomon coding",
                  "Never reports success unless all pieces arrived AND the whole-message checksum matches",
                  "40 tests (~207 000 checks) pass, also under AddressSanitizer/UBSan; 810 end-to-end configurations verified byte-exact"],
         notes="I implemented everything in C: chunk headers with checksums, the bitmap receiver, both recovery methods, a Reed–Solomon code, the loss models, a discrete event simulator and the controller. The rule is strict: a message counts as delivered only if every piece is there and the whole-message checksum matches. Forty tests, run with memory-error checkers, all pass."),
    dict(title="Experimental setup — and reproducing the paper", image=FIG / "R2_model_validation.png",
         bullets=["Cluster: head node + 8 compute nodes, but only the head node usable by my account; no DPA → no real 2-endpoint RDMA; documented simulator fallback",
                  "Links: long-haul 400 Gbit/s / 25 ms (paper), datacenter 200 Gbit/s / 5 µs; losses 0–10 %, random & burst",
                  "Reproduced the paper's model with the authors' own code on our cluster: 6/9 statements directly (max EC speed-up 6.59× vs 6.5×), 3 partially",
                  "My simulator vs the official model: median difference ≤ 0.6 %; 35 780 runs, 9.16 M messages, 5 repetitions"],
         notes="Because my account can use only one node, I cannot send RDMA between two independent machines, so I use a simulator, and I label every number as simulated. First I checked that my simulator agrees with the authors' own model: the median difference is below one percent. I also ran the authors' own code, unmodified, on our cluster: six of the paper's nine numbers match directly and three partially, and my re-implementation gives identical results."),
    dict(title="Results — adaptive vs fixed strategies", image=FIG / "E4_summary_bars.png",
         bullets=["182 configurations: adaptive within 5 % of the best fixed choice (picked with hindsight) in 93 %",
                  "Geo-mean vs hindsight optimum: adaptive 0.999 · best single fixed MDS(32,8) 1.10 · SR-RTO 1.35",
                  "Up to 9.9× faster than the worst fixed strategy; any fixed choice is ≥ 1.8× slower somewhere",
                  "Simulated losses, virtual time — not hardware measurements"],
         notes="Each bar compares a strategy with the best fixed choice picked with hindsight for each of 182 settings; 1.0 means as good as that. On the left the average: adaptive is 1.0, the best single fixed choice is about 10 percent worse. On the right the worst case: every fixed choice is at least 1.8 times slower somewhere, some almost 8 times; adaptive's worst is 1.22, under heavy bursty loss. Over all 182 settings, it is within 5 percent of a choice made with perfect hindsight 93 percent of the time."),
    dict(title="Ablation and analysis — what matters?", image=FIG / "E8_random_vs_burst.png",
         bullets=["Ignore bursts → up to 1.73× slower (E8); ignore adaptive parity → up to 2.5× slower (E9/E11)",
                  "Ignore CPU cost with real (slow) codec speed → up to 2.5× (LH) / 13.5× (DC) slower",
                  "Oracle with true loss parameters only ~0.4 % better → estimation from the bitmap works",
                  "Changing network conditions: beats every fixed strategy by 6.5–13 %"],
         notes="Then I switched off one piece at a time. Without burst knowledge, the helper becomes up to 1.7 times slower. Without choosing the parity amount, 2.5 times. Without considering CPU cost, when coding is slow, up to 13 times in one case. And if I give it the true loss statistics, it gains almost nothing, meaning it learns well from the bitmap alone."),
    dict(title="Limitations and future work",
         bullets=["Simulation only: no real 2-node / long-haul / DPA experiments (1 usable node, no BlueField)",
                  "Weak spot: heavy loss (5–10 %) — up to 1.22× slower than MDS(32,8) with bursts; up to 1.16× for small messages in the datacenter",
                  "Next: 2-node verbs prototype + WAN emulation, real loss traces, ISA-L codecs, controller on the NIC/DPA",
                  "Not yet publishable — needs hardware evidence and a broader literature check"],
         notes="I want to be honest about limits. This is a simulation; real hardware could behave differently. My controller is not perfect: with heavy, bursty loss it can be up to 22 percent slower than the strongest fixed code, and with heavy loss on small messages inside a datacenter up to 16 percent slower, because its loss model is simplified. Next steps would be a real two-machine version, real loss traces, faster coding libraries, and putting the logic on the network card."),
    dict(title="Conclusion",
         bullets=["SDR-RDMA makes reliability programmable; I made the choice automatic",
                  "Burst- and CPU-aware prediction keeps it near the best choice across sizes, losses, links",
                  "Everything reproducible with one script; raw data, tests and limitations documented",
                  "Thank you — questions?"],
         notes="To summarise: the paper made reliability programmable; my project makes the choice automatic and aware of bursts and CPU cost. In simulation it stays close to the best possible fixed choice everywhere, and everything can be re-run with one command. Thank you, I am happy to take questions."),
]


def presentation():
    from pptx import Presentation
    from pptx.dml.color import RGBColor
    from pptx.util import Emu, Inches, Pt
    prs = Presentation()
    prs.slide_width, prs.slide_height = Inches(13.333), Inches(7.5)
    blank = prs.slide_layouts[6]
    BLUE = RGBColor(0x00, 0x72, 0xB2)
    for i, s in enumerate(SLIDES, 1):
        sl = prs.slides.add_slide(blank)
        bar = sl.shapes.add_shape(1, 0, 0, prs.slide_width, Inches(1.0))
        bar.fill.solid(); bar.fill.fore_color.rgb = BLUE; bar.line.fill.background()
        tb = sl.shapes.add_textbox(Inches(0.4), Inches(0.12), Inches(12.5), Inches(0.8)).text_frame
        tb.text = s["title"]; p = tb.paragraphs[0]; p.font.size = Pt(28 if i > 1 else 26); p.font.bold = True
        p.font.color.rgb = RGBColor(0xFF, 0xFF, 0xFF)
        img = s.get("image")
        has_img = img is not None and Path(img).exists()
        bw = Inches(5.6) if has_img else Inches(12.3)
        body = sl.shapes.add_textbox(Inches(0.5), Inches(1.3), bw, Inches(5.6)).text_frame
        body.word_wrap = True
        for j, b in enumerate(s["bullets"]):
            p = body.paragraphs[0] if j == 0 else body.add_paragraph()
            p.text = "• " + b; p.font.size = Pt(18 if has_img else 22); p.space_after = Pt(10)
        if has_img:
            from PIL import Image as PI
            w, h = PI.open(img).size
            maxw, maxh = Inches(6.9), Inches(5.7)
            sc = min(maxw / w, maxh / h)
            sl.shapes.add_picture(str(img), Inches(6.2), Inches(1.3), Emu(int(w * sc)), Emu(int(h * sc)))
        foot = sl.shapes.add_textbox(Inches(0.4), Inches(7.05), Inches(12.5), Inches(0.35)).text_frame
        foot.text = f"NWC 883 · SDR-RDMA extension · simulation results (virtual time, simulated losses) · {i}/{len(SLIDES)}"
        foot.paragraphs[0].font.size = Pt(10); foot.paragraphs[0].font.color.rgb = RGBColor(0x66, 0x66, 0x66)
        sl.notes_slide.notes_text_frame.text = s["notes"]
    out = ROOT / "presentation" / "slides" / "final_presentation.pptx"
    out.parent.mkdir(parents=True, exist_ok=True)
    prs.save(out)

    # speaker notes markdown + PDF handout of the slides
    sn = ["# Speaker notes — final presentation", "",
          "Target: ~12 minutes, ~50 s per slide. Language aimed at a 10th-standard student.", ""]
    for i, s in enumerate(SLIDES, 1):
        sn += [f"## Slide {i}: {s['title']}", "", s["notes"], ""]
    (ROOT / "presentation" / "speaker_notes").mkdir(parents=True, exist_ok=True)
    md = "\n".join(sn)
    (ROOT / "presentation" / "speaker_notes" / "speaker_notes.md").write_text(md)
    mdconvert.to_pdf(md, ROOT / "presentation" / "speaker_notes" / "speaker_notes.pdf", ROOT, None, "Speaker notes")
    slides_pdf(ROOT / "presentation" / "slides" / "final_presentation.pdf")


def slides_pdf(out: Path):
    """PDF rendering of the same slide content (16:9 pages)."""
    from reportlab.lib import colors
    from reportlab.lib.utils import ImageReader
    from reportlab.pdfgen import canvas
    from reportlab.pdfbase import pdfmetrics
    from reportlab.pdfbase.ttfonts import TTFont
    W, H = 960, 540
    f, fb = "Helvetica", "Helvetica-Bold"
    dj = Path("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf")
    if dj.exists():
        pdfmetrics.registerFont(TTFont("DJ", str(dj))); pdfmetrics.registerFont(TTFont("DJB", str(dj).replace("Sans.ttf", "Sans-Bold.ttf")))
        f, fb = "DJ", "DJB"
    c = canvas.Canvas(str(out), pagesize=(W, H))
    from reportlab.lib.utils import simpleSplit
    for i, s in enumerate(SLIDES, 1):
        c.setFillColor(colors.HexColor("#0072B2")); c.rect(0, H - 72, W, 72, fill=1, stroke=0)
        c.setFillColor(colors.white); c.setFont(fb, 24); c.drawString(28, H - 46, s["title"][:70])
        img = s.get("image"); has = img is not None and Path(img).exists()
        bw = 400 if has else 880
        y = H - 110
        c.setFillColor(colors.black)
        for b in s["bullets"]:
            for k, line in enumerate(simpleSplit("• " + b, f, 15 if has else 18, bw)):
                c.setFont(f, 15 if has else 18); c.drawString(36 if k == 0 else 48, y, line); y -= 21 if has else 25
            y -= 8
        if has:
            ir = ImageReader(str(img)); iw, ih = ir.getSize()
            sc = min(500 / iw, 400 / ih)
            c.drawImage(ir, 450, H - 95 - ih * sc, iw * sc, ih * sc)
        c.setFont(f, 8); c.setFillColor(colors.grey)
        c.drawString(28, 14, f"NWC 883 · SDR-RDMA extension · simulation results (virtual time, simulated losses) · {i}/{len(SLIDES)}")
        c.showPage()
    c.save()


# ------------------------------------------------------------------ documents
def docs():
    jobs = [
        ("docs/project_proposal.md", "report/proposal/project_proposal", "Project proposal"),
        ("report/final_report/final_report.md", "report/final_report/final_project_report", "Final project report"),
    ]
    pdf_only = [
        ("paper/paper_summary.md", "Paper summary"), ("paper/literature_review.md", "Literature review"),
        ("paper/original_vs_proposed.md", "Original vs proposed work"), ("paper/research_gap_analysis.md", "Research gap analysis"),
        ("paper/reproduction_notes.md", "Reproduction report"), ("paper/limitations.md", "Limitations"),
        ("docs/installation_guide.md", "Installation guide"), ("docs/system_architecture.md", "Architecture documentation"),
        ("docs/algorithm.md", "Algorithm documentation"), ("docs/api.md", "API documentation"), ("docs/user_guide.md", "User manual"),
        ("docs/reproducibility.md", "Reproducibility guide"), ("docs/troubleshooting.md", "Troubleshooting guide"),
        ("docs/cluster_setup.md", "Cluster setup guide"), ("docs/experiment_plan.md", "Experiment plan and ablations"),
        ("docs/results_interpretation.md", "Results interpretation guide"), ("docs/implementation_details.md", "Implementation details"),
        ("docs/future_work.md", "Future-work roadmap"),
        ("README.md", "README"),
        ("docs/test_report.md", "Test report"), ("docs/contributions_dossier.md", "Contribution and experiment dossier"),
        ("docs/environment_report_template.md", "Cluster environment report template"),
    ]
    for src, dst, title in jobs:
        p = ROOT / src
        md = p.read_text()
        mer = {"_order": [str(x) for x in MERMAID.get(src, [])]}
        mdconvert.to_docx(md, ROOT / (dst + ".docx"), p.parent, mer, title)
        mdconvert.to_pdf(md, ROOT / (dst + ".pdf"), p.parent, {"_order": [str(x) for x in MERMAID.get(src, [])]}, title)
    for src, title in pdf_only:
        p = ROOT / src
        mdconvert.to_pdf(p.read_text(), p.with_suffix(".pdf"), p.parent, {"_order": [str(x) for x in MERMAID.get(src, [])]}, title)
    # results-oriented PDFs assembled from figures + tables
    perf = ["# Performance analysis (generated from results/processed)", "",
            "All plots below are produced by experiments/scripts/make_figures.py from the processed results.",
            "Simulation output: virtual network time, simulated losses; CPU plots are measured.", ""]
    for name, cap in [("E4_strategy_comparison_LH_random", "E4 long-haul, random loss"), ("E4_strategy_comparison_LH_burst", "E4 long-haul, burst loss"),
                      ("E4_strategy_comparison_DC_random", "E4 datacenter, random loss"), ("E4_adaptive_vs_fixed_distribution", "E4 distribution"),
                      ("E4_adaptive_selection", "E4 controller choices"), ("E5_recovery_latency_vs_message_size", "E5 recovery latency vs message size"),
                      ("E6_chunk_size", "E6 chunk size"), ("E7_recovery_and_bytes_vs_loss_rate", "E7 recovery latency and bytes vs loss rate"),
                      ("E8_random_vs_burst", "E8 random vs burst"), ("E8_adaptive_selection", "E8 controller choices"),
                      ("E9_parity_overhead_vs_completion", "E9 parity overhead vs completion"), ("E10_cpu_cost_vs_message_size", "E10 CPU cost (measured)"),
                      ("E10_codec_throughput", "E10 codec throughput (measured)"), ("E3_minimal_vs_paper_nack", "E3 minimal vs paper NACK"),
                      ("E12_sensitivity", "E12 sensitivity"), ("E12_cpu_profile_measured", "E12 measured CPU profile"),
                      ("S1_scalability_ring_allreduce_model", "S1 scalability MODEL")]:
        if (FIG / f"{name}.png").exists():
            perf += [f"![{cap}](../results/figures/{name}.png)", ""]
    (ROOT / "report" / "performance_analysis.md").write_text("\n".join(perf))
    mdconvert.to_pdf("\n".join(perf), ROOT / "report" / "performance_analysis.pdf", ROOT / "report", None, "Performance analysis")
    abl = ["# Ablation studies (E11) — generated", "", "See docs/experiment_plan.md §3 for what each variant tests.", ""]
    for b in ("b0", "b1", "cpumeas"):
        if (FIG / f"E11_ablation_{b}.png").exists():
            abl += [f"![E11 block {b}](../results/figures/E11_ablation_{b}.png)", ""]
    t = ROOT / "results" / "tables" / "E11_summary.md"
    if t.exists():
        abl += [t.read_text()]
    (ROOT / "report" / "ablation_studies.md").write_text("\n".join(abl))
    mdconvert.to_pdf("\n".join(abl), ROOT / "report" / "ablation_studies.pdf", ROOT / "report", None, "Ablation studies")
    rr = (ROOT / "paper" / "reproduction_notes.md").read_text() + "\n\n![R1 Fig. 3](../results/figures/R1_fig3_reproduction.png)\n\n" \
        "![R1 Fig. 9 / 10d](../results/figures/R1_fig9_fig10d_reproduction.png)\n\n![R2](../results/figures/R2_model_validation.png)\n"
    mdconvert.to_pdf(rr, ROOT / "report" / "reproduction_results.pdf", ROOT / "report", None, "Reproduction results")


# ------------------------------------------------------------------ deliverables tree + zip
def cp(src, dst):
    src, dst = ROOT / src, ROOT / dst
    if not src.exists():
        print("  [missing]", src.relative_to(ROOT)); return
    dst.parent.mkdir(parents=True, exist_ok=True)
    if src.is_dir():
        # plain copies (no timestamp/permission copying): on /mnt/c a file owned by another WSL user
        # cannot have its times set, which made copy2/copystat fail with "Operation not permitted"
        for f in src.rglob("*"):
            if "__pycache__" in f.parts or not f.is_file():
                continue
            t = dst / f.relative_to(src)
            t.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(f, t)
    else:
        shutil.copyfile(src, dst)


def deliverables(make_zip: bool):
    D = "deliverables/"
    out = ROOT / "deliverables"
    if out.exists():
        shutil.rmtree(out)
    a = D + "01_Project_Registration_and_Administration/"
    for s, d in [("admin/project_registration.xlsx", "project_registration.xlsx"), ("admin/project_registration.csv", "project_registration.csv")]:
        cp(s, a + d)
    b = D + "02_Research_and_Proposal/"
    for s, d in [("report/proposal/project_proposal.pdf", "project_proposal.pdf"), ("report/proposal/project_proposal.docx", "project_proposal.docx"),
                 ("paper/paper_summary.pdf", "paper_summary.pdf"), ("paper/literature_review.pdf", "literature_review.pdf"),
                 ("paper/original_vs_proposed.pdf", "original_vs_proposed_work.pdf"), ("paper/research_gap_analysis.pdf", "research_gap_analysis.pdf"),
                 ("paper/reproduction_notes.pdf", "reproduction_plan.pdf"), ("paper/references.bib", "references.bib"),
                 ("paper/limitations.pdf", "limitations.pdf")]:
        cp(s, b + d)
    c = D + "03_Implementation_and_Source_Code/"
    for s in ["src", "tests", "examples", "experiments", "scripts", "tools", "Makefile", "requirements.txt", "README.md", "LICENSE", "CITATION.cff", ".gitignore"]:
        cp(s, c + s)
    e = D + "04_Experiments_and_Results/"
    (ROOT / e).mkdir(parents=True, exist_ok=True)
    env_dir = ROOT / "results" / "env"
    cluster_envs = sorted(env_dir.glob("environment_master.local_*.txt"))     # course-cluster head node
    dev_envs = sorted(p for p in env_dir.glob("environment_*.txt") if p not in cluster_envs)
    if cluster_envs:
        cp(str(cluster_envs[-1].relative_to(ROOT)), e + "cluster_environment.txt")
    else:
        (ROOT / e / "cluster_environment.txt").write_text(
            "PENDING: run ./scripts/environment_check.sh on the course cluster and replace this file with\n"
            "results/env/environment_<cluster-host>_<date>.txt.\n")
    if dev_envs:
        cp(str(dev_envs[-1].relative_to(ROOT)), e + "development_PC_environment_not_cluster.txt")
    for s, d in [("report/reproduction_results.pdf", "reproduction_results.pdf"), ("experiments/configs", "experiment_configurations"),
                 ("results/processed", "processed_data"), ("results/tables/results_tables.xlsx", "results_tables.xlsx"),
                 ("results/tables", "tables_markdown"), ("results/figures", "performance_graphs"),
                 ("report/ablation_studies.pdf", "ablation_studies.pdf"), ("report/performance_analysis.pdf", "performance_analysis.pdf"),
                 ("results/logs", "logs")]:
        cp(s, e + d)
    (ROOT / e / "raw_data").mkdir(parents=True, exist_ok=True)
    (ROOT / e / "raw_data" / "README.txt").write_text(
        'The complete raw data (one CSV row per simulated message, ~3.1 GB uncompressed) is kept only in\n'
        'results/raw/ of the project folder.  To keep the submission small it is NOT included in\n'
        '07_Complete_Project_Archive/NWC_Project_Complete.zip.  The manifests in raw_data/manifests/ (also in the zip)\n'
        'record the exact command, parameters and random seed of every run, so all raw data can be regenerated\n'
        'with experiments/scripts/run_experiments.py.\n')
    for m in sorted((ROOT / "results" / "raw").glob("*/manifest.jsonl")):
        cp(str(m.relative_to(ROOT)), e + f"raw_data/manifests/{m.parent.name}_manifest.jsonl")
        envj = m.parent / "environment.json"
        if envj.exists():
            cp(str(envj.relative_to(ROOT)), e + f"raw_data/manifests/{m.parent.name}_environment.json")
    t = D + "05_Technical_Documentation/"
    for s, d in [("README.md", "README.md"), ("docs/installation_guide.pdf", "installation_guide.pdf"),
                 ("docs/system_architecture.pdf", "architecture_documentation.pdf"), ("docs/algorithm.pdf", "algorithm_documentation.pdf"),
                 ("docs/api.pdf", "API_documentation.pdf"), ("docs/user_guide.pdf", "user_manual.pdf"),
                 ("docs/reproducibility.pdf", "reproducibility_guide.pdf"), ("docs/troubleshooting.pdf", "troubleshooting_guide.pdf"),
                 ("docs/cluster_setup.pdf", "cluster_setup_guide.pdf"), ("docs/experiment_plan.pdf", "experiment_guide.pdf"),
                 ("docs/results_interpretation.pdf", "results_interpretation_guide.pdf"), ("docs/implementation_details.pdf", "implementation_details.pdf"),
                 ("docs/test_report.pdf", "test_report.pdf"), ("docs/contributions_dossier.pdf", "contributions_dossier.pdf"),
                 ("docs/environment_report_template.pdf", "environment_report_template.pdf"),
                 ("docs/diagrams", "diagrams")]:
        cp(s, t + d)
    f = D + "06_Final_Submission/"
    for s, d in [("report/final_report/final_project_report.pdf", "final_project_report.pdf"),
                 ("report/final_report/final_project_report.docx", "final_project_report.docx"),
                 ("presentation/slides/final_presentation.pptx", "final_presentation.pptx"),
                 ("presentation/slides/final_presentation.pdf", "final_presentation.pdf"),
                 ("presentation/speaker_notes/speaker_notes.pdf", "speaker_notes.pdf"),
                 ("docs/future_work.pdf", "future_work_roadmap.pdf"),
                 ("paper/extended_paper/extended_paper.pdf", "extended_research_paper_2pages.pdf"),
                 ("paper/extended_paper", "extended_research_paper_source")]:
        cp(s, f + d)
    if make_zip:
        archive()


def archive():
    """Write deliverables/07_Complete_Project_Archive/NWC_Project_Complete.zip.

    The per-message raw CSV/log files in results/raw/ (several GB) are NOT included, so the archive stays
    small enough to submit; their manifests (exact commands + seeds) and environment.json files are kept,
    so every run can be regenerated.  The zip is written to a .tmp file and renamed only after a successful
    integrity check, so an interrupted run never leaves a broken NWC_Project_Complete.zip behind.
    """
    z = ROOT / "deliverables" / "07_Complete_Project_Archive"
    z.mkdir(parents=True, exist_ok=True)
    skip_dirs = {"build", "build-asan", "third_party", "deliverables", "__pycache__"}
    final, tmp = z / "NWC_Project_Complete.zip", z / "NWC_Project_Complete.zip.tmp"
    with zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as zf:
        for p in sorted(ROOT.rglob("*")):
            rel = p.relative_to(ROOT)
            if any(part in skip_dirs for part in rel.parts) or p.is_dir():
                continue
            if rel.parts[:2] == ("results", "raw") and p.suffix in (".csv", ".log"):
                continue
            zf.write(p, "NWC_SDR_Adaptive_Project/" + str(rel))
        for p in sorted((ROOT / "deliverables").rglob("*")):
            if p.is_file() and "07_Complete_Project_Archive" not in p.parts:
                zf.write(p, "NWC_SDR_Adaptive_Project/deliverables/" + str(p.relative_to(ROOT / "deliverables")))
    with zipfile.ZipFile(tmp) as zf:
        bad = zf.testzip()
    if bad is not None:
        raise RuntimeError(f"archive integrity check failed at {bad}")
    tmp.replace(final)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--no-zip", action="store_true")
    a = ap.parse_args()
    print("spreadsheets..."); spreadsheets()
    print("presentation..."); presentation()
    print("documents..."); docs()
    print("deliverables..."); deliverables(not a.no_zip)
    print("done")


if __name__ == "__main__":
    main()
