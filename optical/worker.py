"""Versioned, one-request optical adapter. stdout is reserved for JSON."""

import argparse
import contextlib
import json
import math
import sys
from pathlib import Path

# The engine checkout is a read-only dependency of this application.
sys.dont_write_bytecode = True


def validate(request):
    if request.get("protocol") != 1:
        raise ValueError("Unsupported optical protocol")
    defaults = dict(pitch_nm=400., opening_nm=200., wavelength_nm=248.,
                    na=.85, reduction=4., mask_thickness_nm=80.,
                    substrate_n=1.5, absorber_n=2.5, absorber_k=3.,
                    order=5, samples_x=256, samples_y=32, pattern="line_space")
    unknown = set(request) - set(defaults) - {"protocol"}
    if unknown:
        raise ValueError(f"Unknown optical parameters: {sorted(unknown)}")
    p = defaults | {k: v for k, v in request.items() if k != "protocol"}
    for key, value in p.items():
        if key == "pattern":
            continue
        if isinstance(value, bool) or not isinstance(value, (int, float)) or not math.isfinite(value):
            raise ValueError(f"{key} must be a finite number")
    for key in ("pitch_nm", "wavelength_nm", "reduction", "mask_thickness_nm", "substrate_n", "absorber_n"):
        if p[key] <= 0:
            raise ValueError(f"{key} must be positive")
    if not (0 < p["na"] <= 1 and p["reduction"] >= 1 and p["absorber_k"] >= 0):
        raise ValueError("Invalid dry NA, reduction or extinction coefficient")
    if p["pattern"] not in ("line_space", "openframe"):
        raise ValueError("Only line_space and openframe are supported")
    if not 0 < p["opening_nm"] < p["pitch_nm"]:
        raise ValueError("Opening must be positive and smaller than pitch")
    for key, lo, hi in (("order", 1, 15), ("samples_x", 32, 512), ("samples_y", 1, 128)):
        if int(p[key]) != p[key] or not lo <= p[key] <= hi:
            raise ValueError(f"{key} must be an integer in [{lo}, {hi}]")
        p[key] = int(p[key])
    if p["samples_x"] < 2 * p["order"] + 1:
        raise ValueError("Image sampling does not meet the retained-order Nyquist bound")
    return p


def solve(request):
    p = validate(request)
    import numpy as np
    from lithorcwa.config import SystemConfig
    from lithorcwa.illumination import IlluminationConfig, PointSource
    from lithorcwa.imaging import ProjectionConfig, ProjectionSystem, Pupil
    from lithorcwa.imaging.evaluations import EvaluationPlan, evaluate
    from lithorcwa.mask import MaskStack, SemiInfiniteBottomLayer, SemiInfiniteTopLayer, HeterogeneousLayer
    from lithorcwa.mask.config import MaskConfig
    from lithorcwa.metrology import MetrologyConfig
    from lithorcwa.patterns import LineSpacePattern
    from lithorcwa.system import LithoSystem
    from lithorcwa._version import __version__, __git_commit__

    illumination_cfg = IlluminationConfig(wavelength_nm=p["wavelength_nm"])
    projection_cfg = ProjectionConfig(illumination_cfg=illumination_cfg, reduction_factor=p["reduction"])
    mask_cfg = MaskConfig(
        metrology_cfg=MetrologyConfig(wafer_period_x_nm=p["pitch_nm"], wafer_period_y_nm=p["pitch_nm"]),
        illumination_cfg=illumination_cfg, projection_cfg=projection_cfg,
        Mx=0 if p["pattern"] == "openframe" else p["order"], My=0, backend="numpy")
    layers = [SemiInfiniteBottomLayer(n=p["substrate_n"])]
    if p["pattern"] == "line_space":
        pattern = LineSpacePattern(wafer_pitch_x_nm=p["pitch_nm"], wafer_line_width_nm=p["opening_nm"])
        # Pattern=1 is the clear opening, not the absorber. Only thickness
        # crosses the physical-mask -> wafer-scale API boundary here.
        layers.append(HeterogeneousLayer(
            wafer_thickness_nm=p["mask_thickness_nm"] / p["reduction"], pattern=pattern,
            n_a=1., k_a=0., n_b=p["absorber_n"], k_b=p["absorber_k"]))
    layers.append(SemiInfiniteTopLayer(n=1.))
    system = LithoSystem(
        illumination=PointSource(0., 0., config=illumination_cfg, dose=1.),
        projection=ProjectionSystem(pupil=Pupil(na=p["na"]), config=projection_cfg),
        mask_stack=MaskStack(layers, config=mask_cfg), config=SystemConfig(threads=1))
    system.enable_stages("mask", "imaging")
    image = system.run_process()["step_2.imaging_result"]
    out = evaluate(image, EvaluationPlan(
        names=["wafer_grid", "intensity_T_src"], intensity_T_normalization="openframe",
        options={"wafer_grid": {"wafer_resolution_x": p["pitch_nm"] / p["samples_x"],
                                "wafer_resolution_y": p["pitch_nm"] / p["samples_y"]}}))
    intensity = np.asarray(out["intensity_T_src_openframe"], dtype=float)
    x, y = np.asarray(out["wafer_x_nm"]), np.asarray(out["wafer_y_nm"])
    if intensity.shape != (y.size, x.size) or not np.isfinite(intensity).all() or (intensity < 0).any():
        raise ValueError("Engine returned an invalid intensity field")
    lo, hi = float(intensity.min()), float(intensity.max())
    return dict(protocol=1, ok=True, engine="lithorcwa", normalization="openframe",
                engine_version=__version__, engine_revision=__git_commit__, backend="numpy",
                dose_applied=False, parameters=p, x_nm=x.tolist(), y_nm=y.tolist(),
                intensity=intensity.tolist(), minimum=lo, maximum=hi,
                contrast=(hi-lo)/(hi+lo) if hi+lo > 0 else 0.,
                model="single_point_unpolarized_dry_zero_defocus",
                warning="Example mask n/k are user inputs, not calibrated material data. No resist/develop model.")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--request", required=True)
    parser.add_argument("--engine-root", default="")
    parser.add_argument("--deps-root", default="")
    args = parser.parse_args()
    for root in (args.deps_root, args.engine_root):
        if root:
            sys.path.insert(0, str(Path(root).resolve()))
    try:
        request = json.loads(Path(args.request).read_text(encoding="utf-8-sig"))
        with contextlib.redirect_stdout(sys.stderr):
            response = solve(request)
        code = 0
    except Exception as exc:
        response = dict(protocol=1, ok=False, error=f"{type(exc).__name__}: {exc}")
        code = 1
    print(json.dumps(response, allow_nan=False, ensure_ascii=True))
    return code


if __name__ == "__main__":
    sys.exit(main())
