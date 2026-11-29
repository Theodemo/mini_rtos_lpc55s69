"""Figure for the README: task stack frame and context switch sequence.
Usage: python docs/plot_context_switch.py [output.png]
"""
import sys
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import FancyBboxPatch, Rectangle

fig, ax = plt.subplots(figsize=(14, 7), dpi=130)
ax.set_xlim(0, 140); ax.set_ylim(0, 70); ax.axis("off")
HW, SW, META = "#dbe9f6", "#fde3c8", "#e6e6e6"

# ---- left: initial stack of a task (high addresses on top)
words = [("xPSR = 0x01000000 (T bit)", HW), ("PC = task entry", HW), ("LR = task_kill", HW),
         ("R12", HW), ("R3", HW), ("R2", HW), ("R1", HW), ("R0", HW),
         ("R11", SW), ("R10", SW), ("R9", SW), ("R8", SW), ("R7", SW), ("R6", SW), ("R5", SW), ("R4", SW),
         ("EXC_RETURN = 0xFFFFFFFD", META), ("CONTROL = 0x3 (unpriv., PSP)", META)]
x0, y0, w, h = 4, 60, 34, 2.9
ax.text(x0 + w / 2, 66.5, "Initial stack of a task (sys_task_new)", ha="center", fontsize=12, weight="bold")
for i, (label, col) in enumerate(words):
    y = y0 - i * h
    ax.add_patch(Rectangle((x0, y), w, h, fc=col, ec="#555", lw=0.8))
    ax.text(x0 + w / 2, y + h / 2, label, ha="center", va="center", fontsize=8.5, family="DejaVu Sans Mono")
ax.annotate("Task.sp", xy=(x0 + w, y0 - 17 * h + h / 2), xytext=(x0 + w + 7, y0 - 17 * h + h / 2),
            va="center", fontsize=9, arrowprops=dict(arrowstyle="-|>", lw=1))
for (a, b, txt) in [(0, 7, "stacked / unstacked\nby the hardware"), (8, 15, "saved / restored\nby PendSV_Handler"),
                    (16, 17, "saved by PendSV")]:
    ya, yb = y0 - a * h + h, y0 - b * h
    ax.plot([x0 - 1.5, x0 - 1.5], [yb, ya], color="#333", lw=1)
    ax.text(x0 - 2.2, (ya + yb) / 2, txt, ha="right", va="center", fontsize=8, rotation=90)
ax.text(x0 + w / 2, y0 - 18 * h - 1.5, "Task.splim = bottom of the stack (PSPLIM: overflow -> UsageFault)",
        ha="center", fontsize=8.5, style="italic")

# ---- right: context switch sequence
def box(x, y, bw, bh, text, col):
    ax.add_patch(FancyBboxPatch((x, y), bw, bh, boxstyle="round,pad=0.4", fc=col, ec="#333", lw=1))
    ax.text(x + bw / 2, y + bh / 2, text, ha="center", va="center", fontsize=9)

def arrow(p, q):
    ax.annotate("", xy=q, xytext=p, arrowprops=dict(arrowstyle="-|>", lw=1.2, color="#333"))

ax.text(98, 66.5, "Context switch (every 10 ms, or on wait / P / kill / yield)", ha="center", fontsize=12, weight="bold")
box(60, 55, 22, 6, "Task A runs\n(thread mode, PSP A)", "#d9f0d9")
box(88, 55, 22, 6, "SysTick or SVC\n(priority 6)", HW)
box(116, 53.5, 21, 9, "kernel updates lists:\ntsk_prev = A\ntsk_running = B", SW)
box(116, 41, 21, 8, "sets PendSV pending\n(lowest priority:\nruns when all other\nhandlers are done)", SW)
box(88, 41, 22, 8, "PendSV_Handler:\npush R4-R11, CONTROL,\nEXC_RETURN on PSP A\nA.sp = PSP", META)
box(60, 40, 22, 10, "load B.sp: pop CONTROL,\nEXC_RETURN, R4-R11\nPSP = B.sp\nPSPLIM = B.splim", META)
box(60, 27, 22, 6, "bx EXC_RETURN:\nhardware pops R0-R3,\nR12, LR, PC, xPSR", HW)
box(88, 27, 22, 6, "Task B runs\n(thread mode, PSP B)", "#d9f0d9")
arrow((82.4, 58), (87.6, 58)); arrow((110.4, 58), (115.6, 58)); arrow((126.5, 53.1), (126.5, 49.4))
arrow((115.6, 45), (110.4, 45)); arrow((87.6, 45), (82.4, 45)); arrow((71, 39.6), (71, 33.4)); arrow((82.4, 30), (87.6, 30))

ax.text(60, 18, "System calls: tasks execute  svc #n  (n in kernel/syscalls.h); SVC_Handler reads n from the\n"
                "instruction and calls svc_dispatch() with the stacked R0-R3, then writes the result back to R0.\n"
                "SVC, SysTick and driver interrupts share one priority, so they never interrupt each other\n"
                "while the task lists change. An idle task runs (WFI) when no other task is ready.",
        fontsize=9, va="top")
fig.savefig(sys.argv[1] if len(sys.argv) > 1 else "context_switch.png", bbox_inches="tight")
