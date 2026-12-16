# RCWA optical preview adapter

The Qt workflow toolbar opens **RCWA 光学预览**. Select a line/space
exposure node to seed pitch, opening, and wavelength, or open with no
exposure selection for defaults. Bias and mask shifts are not implemented
in this adapter and are explicitly rejected. Computation alone does not
change the workflow. With an exposure node selected, **应用到曝光节点**
stores the computed optical response and selects **RCWA + 简化阈值显影**.
Then set dose and the positive-resist clearing threshold in the node
properties and run the workflow. Development generates a material snapshot
that downstream etch and deposition nodes consume normally.

The simplified model samples periodic intensity bilinearly at each 50 nm
voxel column centre, relative to the centre of the wafer domain. Where
`dose_mJ_cm2 * normalized_intensity >= threshold_mJ_cm2`, it clears the
entire surface-connected resist column, leaving every other material intact.
It has no depth absorption, PEB, photochemistry, sidewall prescription or
development kinetics. The default 12.5 mJ/cm² threshold is illustrative,
not calibrated. Zero clearing and complete clearing are valid outcomes.
Geometry/wavelength changes reject stale optical data; dose and threshold
changes reuse it. Optical response and provenance persist in node parameters,
and each developed snapshot records the model inputs and limitations.
Openframe is a validation-only response and cannot be applied to a node.

## Runtime

Use Python 3.10+ with `optical/requirements.txt` installed. The engine can be
an installed `lithorcwa` package (leave engine directory empty), or a source
checkout containing `lithorcwa/` and `pyproject.toml`. The adapter explicitly
selects the NumPy backend, so these cases do not require a compiled `_core`
extension. The source checkout is imported with bytecode writing disabled.

Choose the Python executable, engine checkout and optional extra dependency
directory in the dialog. These paths persist in local application settings.
For development, an ignored `optical/local-runtime.json` may supply defaults:

```json
{
  "python": "C:/path/to/python.exe",
  "engine_root": "C:/workplace/litho-optical-dev",
  "deps_root": ""
}
```

Reconfigure CMake after creating that file. CMake copies the worker and
optional runtime defaults to `build/optical/`. When distributing the app,
include that folder and configure an independent compatible Python runtime;
the EXE does not bundle Python or the optical engine. Local machine paths
and downloaded dependencies are excluded from Git.

## Physics and coordinates

- Single on-axis point source; unpolarized; dry NA <= 1; zero defocus.
- Periodic line/space, invariant along Y; centred transparent opening is
  material A (`n=1,k=0`), absorber is material B. No resist/wafer film stack.
- Substrate `n=1.5`, absorber `n=2.5,k=3`, and 80 nm physical mask thickness
  are illustrative editable inputs, not a calibrated chromium data set.
- Public lateral geometry is wafer-scale nm. Physical mask thickness is
  divided by reduction exactly once for the engine's wafer-thickness API.
- Source dose is fixed at 1. Returned intensity is normalized against the
  clear-field response and excludes physical exposure dose. Threshold
  development applies physical dose exactly once.
- The result covers one centred half-pixel cell, `intensity[y][x]`, with
  explicit increasing `x_nm` and `y_nm` coordinates. Default sampling is
  256 x 32, independent of the 50 nm three-dimensional voxel grid.
- `openframe` omits the absorber layer and is a normalization check, not
  a second patterning process. A blank field should have I/I0 = 1.

## Protocol

The worker consumes a UTF-8 JSON file via `--request`, optionally accepts
`--engine-root` and `--deps-root`, and emits exactly one JSON document on
stdout. Library stdout is redirected to stderr. Nonzero exit and a response
with `ok=false` report failure. Request/response schema version is
`protocol=1`. No shell command strings are used to launch the worker.

```json
{"protocol":1,"pattern":"line_space","pitch_nm":400,"opening_nm":200,
 "wavelength_nm":248,"na":0.85,"reduction":4,"mask_thickness_nm":80,
 "substrate_n":1.5,"absorber_n":2.5,"absorber_k":3,"order":5,
 "samples_x":256,"samples_y":32}
```

Success contains `engine`, `engine_version`, `engine_revision`, `backend`,
`normalization="openframe"`, `dose_applied=false`, resolved `parameters`,
coordinates, `intensity`, and metrics. Qt validates the matrix dimensions,
finite nonnegative intensity, monotonic coordinates and normalization,
then recomputes displayed metrics. JSON export preserves these inputs and
provenance. Failed/cancelled reruns clear the previous result.

Qt runs asynchronously with cancellation, a 120-second timeout, an 8 MB
stdout cap and a bounded stderr tail. Each dialog owns its temporary files.

## Validation

```powershell
python -m unittest discover -s optical -p test_worker.py -v
$env:LITHOPRO_TEST_ENGINE = 'C:/workplace/litho-optical-dev'
python -m unittest discover -s optical -p test_worker.py -v
C:/Qt/Tools/CMake_64/bin/ctest.exe --preset windows-qt
```

If dependencies are in a separate directory, set `PYTHONPATH` for the Python
tests. Real tests check openframe=1, line/space symmetry, Y invariance and
Mx=5/9/13 refinement for the illustrative default case. This is an
integration regression check, not a general numerical accuracy certificate.
With `LITHOPRO_TEST_ENGINE` set and the local runtime configured, the Qt
preview test runs the real worker, checks completion/cancellation, and saves
`build/optical-preview.png`. Without that variable, engine-dependent tests
skip; parser and invalid-request tests still run.
