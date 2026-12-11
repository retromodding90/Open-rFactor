# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""The cost model: the passes' times measured on the RTX 4090 turned into predictions for smaller cards.

    python -I tools/perf_model.py <results.json of tools/perf_bench.py> [--scene rain] [--view tv]

Every figure printed by this model is a PREDICTION, never a measure: no RTX 5070, no Intel UHD Graphics 610 and no
Radeon 780M (the ROG Ally X's) ran it.

The method (model version MODEL_VERSION):
  1. Each pass of the bench (perf_bench.py's columns) is given its limiter (PASSES): "compute" (the shader's arithmetic:
     the sky's march, the ambient occlusion, the lit scene), "fill" (the pixels written and blended: depth-only passes,
     the particles, the rain's streaks), "texture" (texels read) or "bandwidth" (full-screen reads and writes: the tone
     curve, the bloom), and whether its work grows with the screen's pixels (per_pixel) or is fixed (the sun's shadow
     maps, the rain's maps, the reflections' probe: their sizes do not follow the screen).
  2. The pass's time on the target = the 4090's time x the 4090/target ratio of its limiter's published peak rate.
  3. The cross-check: the ratio of one standard bench's published scores for both cards (3DMark Time Spy Graphics,
     and Time Spy Extreme Graphics where both were published). Each pass keeps the larger, more pessimistic, of its
     limiter's ratio and the bench's ratio.
  4. A written margin (MARGIN) multiplies the result: what the peaks do not tell (the target's power limit and clocks
     under load, the shared memory's traffic from the processor).
  5. A change of definition multiplies the per_pixel passes by the pixels' ratio; the fixed passes keep their time even
     when the target draws fewer pixels (pessimistic). The 4090 is measured at the definition predicted where the
     bench has it (the 5070 at 4K from the 4K runs); a smaller definition is predicted from the 1,080p runs, whose
     time a pixel on the 4090 is the higher (the card not filled): pessimistic again.
  6. The processor: a run of the bench under --affinity 0xF0000 (four E-cores of the i9-13900KS, Gracemont) gives the
     processor's time a frame; the target's = that time x CPU_RATIO x MARGIN. The frame predicted is the larger of the
     card's and the processor's (both work at once, one frame apart). A run on all the cores predicts the card only.

The figures and their sources (read 2026-12-08):
  RTX 4090 (measured card): NVIDIA Ada GPU Architecture whitepaper, Appendix A "GeForce RTX 4090 Full Specifications"
    (images.nvidia.com/aem-dam/Solutions/geforce/ada/nvidia-ada-gpu-architecture.pdf, p. 31): FP32 82.6 TFLOPS,
    memory 1,008 GB/s, 176 ROPs, pixel fill 443.5 Gpixel/s, 512 texture units, texel fill 1,290.2 Gtexel/s.
  RTX 5070: NVIDIA RTX Blackwell GPU Architecture whitepaper, Appendix C, Table 6
    (images.nvidia.com/aem-dam/Solutions/geforce/blackwell/nvidia-rtx-blackwell-gpu-architecture.pdf, p. 55):
    FP32 30.9 TFLOPS, memory 672 GB/s, 80 ROPs, pixel fill 201 Gpixel/s, 192 texture units, texel fill 482.3 Gtexel/s.
  Intel UHD Graphics 610 (the smallest Vulkan 1.3 iGPU: Intel's Windows graphics driver 31.0.101.2141 release notes,
    "Vulkan 1.3" for "6th Generation Intel Core processors and higher", its table naming "Intel UHD Graphics 610"
    among the Kaby Lake-R / Coffee Lake / Comet Lake graphics; GT1, 12 execution units, 900-950 MHz in the 15 W
    Celeron 4205U / Pentium Gold 5405U and 6405U): FP32 12 EU x 16 flops a clock (two SIMD-4 FMA units an EU,
    Intel's "The Compute Architecture of Intel Processor Graphics Gen9") x 0.90 GHz = 0.173 TFLOPS; 2 ROPs and 12
    texture units at 0.90 GHz: pixel fill 1.8 Gpixel/s, texel fill 10.8 Gtexel/s (TechPowerUp GPU database, "UHD
    Graphics 610 Mobile"); memory: the system's, one channel of DDR4-2133 in the cheapest laptops, 2,133 MT/s x 8
    bytes = 17.1 GB/s, shared with the processor.
  Radeon 780M of the ASUS ROG Ally X (AMD Ryzen Z1 Extreme; model version 2): 12 compute units, 768 shading units,
    48 texture units, 32 ROPs, 2,700 MHz at most (TechPowerUp GPU database, "AMD Radeon 780M"; Notebookcheck's Ally X
    review lists the same clock): FP32 768 x 2 x 2.7 GHz = 4.15 TFLOPS (RDNA 3's second issue left out: rarely found
    in a game's shaders, so pessimistic), pixel fill 86.4 Gpixel/s, texel fill 129.6 Gtexel/s; memory: 24 GB of
    LPDDR5X-7500 on 128 bits (Notebookcheck, "Asus ROG Ally X Review"), 7,500 MT/s x 16 bytes = 120 GB/s, shared with
    the processor. Time Spy Graphics of the Ally X (the same review): 2,800 in its "Performance" mode (17 W held, the
    battery's), 3,017 in "Turbo" on battery (25 W), 3,196 in "Turbo" on the mains (30 W); the model takes 2,800.
  3DMark Time Spy Graphics: RTX 4090 35,679 and RTX 5070 22,846; Time Spy Extreme Graphics: RTX 4090 19,220 and
    RTX 5070 10,190 (Wccftech, "MSI GeForce RTX 5070 Gaming Trio OC review", page 6, same test bench for both);
    UHD Graphics 610 194 (Notebookcheck, "Intel UHD Graphics 610" page: Lenovo V340-17IWL, Pentium Gold 5405U).
  The processor: PassMark single-thread ratings (cpubenchmark.net): Intel Celeron 4205U (the UHD 610's slowest
    companion, 2 cores at 1.8 GHz without turbo) 1,021; Intel N100 (four Gracemont E-cores at up to 3.4 GHz) 1,880.
    The i9-13900KS's E-cores (Gracemont at up to 4.3 GHz, Intel ARK) are taken as the N100 x 4.3 / 3.4 = 2,378
    (the clock's ratio: an upper bound, so the target's ratio below is pessimistic): CPU_RATIO = 2,378 / 1,021 = 2.33.
    The target has two cores where the measure had four: the margin covers the game's worker threads sharing them.
"""
import argparse
import json
import sys

MODEL_VERSION = 2

# the cards' published peaks: FP32 TFLOPS, memory GB/s, pixel fill Gpixel/s, texel fill Gtexel/s (sources above)
CARDS = {
    "RTX 4090": {"compute": 82.6, "bandwidth": 1008.0, "fill": 443.5, "texture": 1290.2},
    "RTX 5070": {"compute": 30.9, "bandwidth": 672.0, "fill": 201.0, "texture": 482.3},
    "UHD 610": {"compute": 0.1728, "bandwidth": 17.1, "fill": 1.8, "texture": 10.8},
    "Radeon 780M": {"compute": 4.15, "bandwidth": 120.0, "fill": 86.4, "texture": 129.6},
}
MEASURED = "RTX 4090"
# the published bench's ratio 4090 / target, the larger of its tests (Time Spy Graphics, Time Spy Extreme Graphics)
BENCH_RATIO = {
    "RTX 5070": max(35679.0 / 22846.0, 19220.0 / 10190.0),   # 1.56 and 1.89
    "UHD 610": 35679.0 / 194.0,                               # 184
    "Radeon 780M": 35679.0 / 2800.0,                          # 12.7
}
# the written margin, a multiplier: the 5070 reviewed is a factory-overclocked card (a few %) and a card's clock under
# load varies (+10 %); the iGPU shares a 15 W package and its memory with the processor and throttles when hot (+25 %)
MARGIN = {"RTX 5070": 1.10, "UHD 610": 1.25, "Radeon 780M": 1.25}
# the processor's ratio from the i9-13900KS's E-cores to the target's processor (sources above); None: not predicted
CPU_RATIO = {"RTX 5070": None, "UHD 610": 2378.0 / 1021.0, "Radeon 780M": None}
CPU_NAME = {"UHD 610": "Celeron 4205U"}
TARGETS = ["RTX 5070", "UHD 610", "Radeon 780M"]

# the bench's passes: their limiter, and whether their work follows the screen's pixels
PASSES = {
    "sun": ("fill", False),          # the shadow maps' depth: fixed sizes
    "prepass": ("fill", True),       # depth only
    "ao": ("compute", True),         # many depth taps and their weights a pixel
    "scene": ("compute", True),      # the lit opaque scene, the wet ground's reflections march in it
    "cars": ("compute", True),       # the cars' lit materials
    "blended": ("fill", True),
    "veil": ("fill", True),          # the splashes' veil: screen-sized blended quads
    "splash": ("fill", True),        # the splashes' particles: overdraw
    "spray": ("fill", True),
    "streaks": ("fill", True),
    "drips": ("fill", True),
    "beams": ("fill", True),         # the headlights' beams on the surfaces: blended screen pieces
    "view_other": ("compute", True),
    "sky": ("compute", True),        # the clouds' march a pixel
    "mirror": ("compute", False),    # the rear view's own small target
    "refl": ("compute", False),      # the reflections' probe: fixed faces
    "tone": ("bandwidth", True),     # the picture read and written once
    "rainmaps": ("compute", False),  # the rain's wetness maps: fixed sizes
    "air": ("compute", True),        # the air's light a pixel
    "exposure": ("bandwidth", False),
    "bloom": ("bandwidth", True),
    "copies": ("bandwidth", True),   # the beams in the air, the view's copies (resolved, read and written once)
    "hud": ("fill", True),           # the interface's 2D over the picture
    "rest": ("compute", False),      # the frame's start (uploads, the game's shadow maps, clears): fixed
}
MAIN_PARTS = ["prepass", "ao", "scene", "cars", "blended", "veil", "splash", "spray", "streaks", "drips", "beams",
              "view_other"]
TOP_PASSES = ["sun", "main", "sky", "mirror", "refl", "tone", "rainmaps", "air", "exposure", "bloom", "copies", "hud",
              "rest"]


def ratio(target, limiter):
    """The 4090's time to the target's for a pass of that limiter: the peaks' ratio or the bench's, the larger."""
    return max(CARDS[MEASURED][limiter] / CARDS[target][limiter], BENCH_RATIO[target])


def predict(d, scale, fsaa, target, to_scale=None, on_ecores=False):
    """A perf span's fields (perf_bench.parse_span) measured at RenderScale `scale` predicted for `target` at
    `to_scale` (the surface's scale of a 1,280 x 720 window: 1.5 is 1,080p; default the measured one), same FSAA.
    on_ecores: the span was measured under --affinity on four E-cores (the processor's time is then predicted)."""
    to_scale = scale if to_scale is None else to_scale
    pixels = (to_scale / scale) ** 2
    out = {}
    for name, (limiter, per_pixel) in PASSES.items():
        t = d.get(name, 0.0) * ratio(target, limiter) * MARGIN[target]
        out[name] = t * pixels if per_pixel else t
    out["main"] = sum(out[p] for p in MAIN_PARTS)
    out["gpu"] = sum(out[p] for p in TOP_PASSES)
    cpu = None
    if on_ecores and CPU_RATIO[target]:
        cpu = (d.get("frame", 0.0) - d.get("wait", 0.0)) * CPU_RATIO[target] * MARGIN[target]
    out["cpu"] = cpu
    out["frame"] = max(out["gpu"], cpu or 0.0)
    out["wait"] = out["frame"] - (cpu if cpu is not None else out["frame"])
    return out


def costliest(p, n=4):
    """The passes costing the most in a prediction (the main view's parts in it), largest first."""
    names = [k for k in PASSES if k not in ("main",)]
    return sorted(((p[k], k) for k in names), reverse=True)[:n]


def report(results, scene=None, view=None):
    """The predictions of the bench's targets: the 5070 at 4K with 8 samples from the 4K runs, the iGPU at 1,080p
    from the 1,080p runs without anti-aliasing, at render scales 1, 0.75 and 0.5 (its surface 1,080p, 810p, 540p), the
    ROG Ally X's Radeon 780M at 1,080p from the same runs (the launcher's preset run on the 4090 at its own scale)."""
    on_ecores = bool(results.get("affinity"))
    lines = ["perf_model v%d: PREDICTIONS from the RTX 4090's measures (%s), never measures" % (
        MODEL_VERSION, results.get("label", ""))]
    for r in results["runs"]:
        if scene and r["scene"] != scene:
            continue
        for v, d in r["views"].items():
            if view and v != view:
                continue
            todo = []
            if r["scale"] == 3 and r["fsaa"] == 8:
                todo.append(("RTX 5070", "4K FSAA 8", 3.0))
            if r["scale"] == 1.5 and r["fsaa"] == 0:
                todo += [("UHD 610", "1080p render scale %g" % k, 1.5 * k) for k in (1.0, 0.75, 0.5)]
                todo.append(("Radeon 780M", "1080p (ROG Ally X)", 1.5))
            for target, what, to in todo:
                p = predict(d, r["scale"], r["fsaa"], target, to, on_ecores)
                cpu = ""
                if p["cpu"] is not None:
                    cpu = "; its processor (%s) %.1f ms" % (CPU_NAME.get(target, "?"), p["cpu"])
                lines.append("%-6s %-10s %-9s %-26s %6.1f fps predicted: the card %.1f ms%s; costliest: %s" % (
                    r["scene"], v, target, what, 1000.0 / p["frame"] if p["frame"] else 0.0, p["gpu"], cpu,
                    ", ".join("%s %.1f" % (k, t) for t, k in costliest(p))))
    return "\n".join(lines) + "\n"


def main(argv):
    ap = argparse.ArgumentParser(description="The cost model's predictions from a perf_bench results.json.")
    ap.add_argument("results")
    ap.add_argument("--scene")
    ap.add_argument("--view")
    a = ap.parse_args(argv[1:])
    with open(a.results) as f:
        results = json.load(f)
    sys.stdout.write(report(results, a.scene, a.view))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
