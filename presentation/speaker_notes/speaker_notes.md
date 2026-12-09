# Speaker notes — final presentation

Target: ~12 minutes, ~50 s per slide. Language aimed at a 10th-standard student.

## Slide 1: Adaptive and Performance-Aware Software-Defined Reliability for RDMA

Good morning. My project builds on an SC'25 paper about making RDMA reliable over very long, lossy links between datacenters. I will explain the problem with a simple story about sending a book, show what the paper did, what I added, and what my experiments show. Everything I measured is in a simulator, because my account can use only one node of our cluster; I will be clear about that throughout.

## Slide 2: What is RDMA?

RDMA means remote direct memory access. Imagine a courier who walks directly into your friend's room and places the parcel on the desk, instead of leaving it at reception where someone must carry it upstairs. That is why it is fast. Our course used it with InfiniBand and MPI.

## Slide 3: Why is reliability a problem?

Inside one building, InfiniBand almost never loses packets. Between cities, packets do get lost, and one round trip takes 25 milliseconds. If the network card has to ask again for a lost packet, the whole message waits. The graph, recomputed from the paper's own model, shows the message taking up to several times longer than without losses.

## Slide 4: What the SDR-RDMA paper does

The paper puts a small software layer between the unreliable hardware and the application. The hardware fills a checklist, a bitmap, that says which pieces arrived. Software can then choose how to recover. Their main message: there is no single best way; it depends on distance, loss rate and message size. But they leave the choice to a human.

## Slide 5: Method 1 — Selective retransmission

Selective retransmission is like sending a book page by page; your friend tells you which pages did not arrive, and you resend only those. It wastes no paper, but you must wait for your friend's message to come back, which on a 3750 km link is 25 milliseconds, or 75 if you wait for a timeout.

## Slide 6: Method 2 — Erasure coding (XOR)

Erasure coding is like keeping extra mathematical recovery information. XOR is a simple operation where anything XOR itself gives zero, so knowing the other pages and the recovery page gives back the missing one. Here the numbers: 5 XOR 7 XOR 9 is 11, and 5 XOR 9 XOR 11 gives back 7. The price: more pages to send, and one XOR group can only fix one missing page.

## Slide 7: Limitations of the paper → my motivation

Two gaps. First, the choice is manual; a datacenter link changes over time. Second, the paper's math assumes losses are independent, like coin flips. But congestion causes bursts: several pages in a row disappear. With the same average loss, bursts put two losses into one XOR group, which cannot be repaired. A good chooser must know about bursts.

## Slide 8: My idea: an adaptive, burst-aware controller

My helper watches the checklist of every message: how many pages were lost, and whether losses came in a row. Before each new message, it calculates how long each option would take, using the paper's own formula, which I extended so it understands bursts and the CPU time for coding, and picks the fastest. Adaptive error correction exists in other networking areas; the new part here is the burst-aware model on top of SDR's bitmap.

## Slide 9: Implementation

I implemented everything in C: chunk headers with checksums, the bitmap receiver, both recovery methods, a Reed–Solomon code, the loss models, a discrete event simulator and the controller. The rule is strict: a message counts as delivered only if every piece is there and the whole-message checksum matches. Forty tests, run with memory-error checkers, all pass.

## Slide 10: Experimental setup — and reproducing the paper

Because my account can use only one node, I cannot send RDMA between two independent machines, so I use a simulator, and I label every number as simulated. First I checked that my simulator agrees with the authors' own model: the median difference is below one percent. I also ran the authors' own code, unmodified, on our cluster: six of the paper's nine numbers match directly and three partially, and my re-implementation gives identical results.

## Slide 11: Results — adaptive vs fixed strategies

Each bar compares a strategy with the best fixed choice picked with hindsight for each of 182 settings; 1.0 means as good as that. On the left the average: adaptive is 1.0, the best single fixed choice is about 10 percent worse. On the right the worst case: every fixed choice is at least 1.8 times slower somewhere, some almost 8 times; adaptive's worst is 1.22, under heavy bursty loss. Over all 182 settings, it is within 5 percent of a choice made with perfect hindsight 93 percent of the time.

## Slide 12: Ablation and analysis — what matters?

Then I switched off one piece at a time. Without burst knowledge, the helper becomes up to 1.7 times slower. Without choosing the parity amount, 2.5 times. Without considering CPU cost, when coding is slow, up to 13 times in one case. And if I give it the true loss statistics, it gains almost nothing, meaning it learns well from the bitmap alone.

## Slide 13: Limitations and future work

I want to be honest about limits. This is a simulation; real hardware could behave differently. My controller is not perfect: with heavy, bursty loss it can be up to 22 percent slower than the strongest fixed code, and with heavy loss on small messages inside a datacenter up to 16 percent slower, because its loss model is simplified. Next steps would be a real two-machine version, real loss traces, faster coding libraries, and putting the logic on the network card.

## Slide 14: Conclusion

To summarise: the paper made reliability programmable; my project makes the choice automatic and aware of bursts and CPU cost. In simulation it stays close to the best possible fixed choice everywhere, and everything can be re-run with one command. Thank you, I am happy to take questions.
