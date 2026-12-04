# Documentary Evidence — composition contract

`chronontemplate/documentary_evidence/DocumentaryEvidence.hpp` owns six native
documentary treatments. They are RenderPlan V3 documents, not screenshots and
not a second renderer: text and shapes stay separate, editable layers, and
Chronon3D rasterizes them on the existing Vulkan/software lanes.

All six emit at **1920×1080, 30 fps, 240 frames (8 s)** by default. The hard
gate in `EvidenceSpec::validate()` rejects anything longer than 300 frames
(10 s).

## The recipes

| Recipe | What it builds | Motion |
| --- | --- | --- |
| `DocumentHighlight` | Paper plate, measured body lines, one yellow band per wrapped line | Each band sweeps left-to-right, staggered per line; slow camera push |
| `CinematicQuote` | Blurred plate, red tint, letterbox, glowing white quote | Camera push; glow + grain + vignette |
| `EvidenceExtraction` | Dimmed source page with the range outlined, white evidence card with the quote in red | Camera push; connector from source to card |
| `SelectiveFocus` | Body rendered as blurred context; clean patch + sharp chunk over each selected line | Focus underline sweeps; stronger push |
| `UiTypewriter` | UI window, title bar, block cursor, one text prefix per typed frame | Character reveal at 30 fps, cursor travel + blink |
| `SocialEvidence` | Discord-style card, avatar, author/handle, message, red marker, EVIDENCE chip | Slow camera drift, blurred background, glow |

`EvidenceCameraSpec` is this pack's configuration of the existing camera
contract (`web::shot::cameraSamples`) — a perspective camera with a real
z-dolly and centre drift baked to samples. Because the perspective path ignores
`CameraPlan.zoom`, the helper's optical zoom is lowered to camera position and
DOF focus follows the resulting dolly distance. It is not a rival camera
implementation.
`Hold`, `PushIn`, `PanLeft`, `PanRight` and `Drift` are the supported moves;
`depthOfField` is carried per sample when requested.

## Text geometry: no estimated word widths

The engine primitive is **`chronon3d::resolve_text_range_geometry`** in
`Chronon3d/include/chronon3d/text/text_range_geometry.hpp`. Given a shaped
`GlyphRun`, its source text and a byte range, it returns:

```cpp
struct TextRangeGeometry {
    bool valid;
    std::size_t byte_begin, byte_end;
    std::size_t first_glyph, glyph_count;
    float left, top, right, bottom;
    std::vector<TextRangeLineRect> line_rects;   // one per physical line
    std::vector<TextRangeClusterRect> clusters;  // shaped cluster spans
};
```

`line_rects` are what the marker, the focus patch, the extraction outline and
the camera target consume. They come from glyph `x` / `advance_x` / `cluster`
values produced by Chronon3D shaping, and the vertical extent uses the run's
ascent/descent around each glyph baseline. An empty or out-of-source range
returns `valid == false` with empty vectors; no box is fabricated.

`DocumentaryEvidence` wraps that primitive on `web::TextShaper`
(`chronontemplate/web/WebTextLayout.hpp`) and lays out every paragraph at
absolute byte offsets, so a phrase can cross a line break or a paragraph break
and still produce one segment per visual line.

**Production shaper.** Bind `web::chrononTextShaper(engine, font, size)`, which
calls `FontEngine::shape_text`. The emitter uses the documented deterministic
fallback (`WebFontMeasure` advances) so it can run without linking the
renderer; the plan builder itself accepts any `TextShaper` and contains no
width table.

## Selective focus without a second text system

The context lines carry Chronon3D's whole-run `blur` text animator. Over the
selected range the pack stacks:

1. a paper-coloured clean patch (registered on the measured line segment),
2. the sharp substring shaped at the exact segment x,
3. a marker underline.

This is deliberately **not** a DOF trick: document text is all on one plane, so
per-layer DOF would blur the selection too. The patch + sharp overlay is the
reliable GPU path and keeps every selected glyph truly sharp.

## Typewriter: frame-exact, readable

The retired glyph `TypewriterPhrasePack` family failed on the installed Vulkan
lane (unreadable text, retired 2026-10-14). This pack does not revive it. It
authors one measured prefix text layer per character, each visible for exactly
one frame, plus a cursor whose `position_x` track uses the same measured
advance. There is no reliance on a GPU glyph-selector lane and no approximate
character width.

## Emit, validate, render, upload

```bash
# 1. plans + manifest (1920x1080, 8 s each)
chronontemplate_emit_documentary_evidence ChrononTemplate/tools/documentary_evidence/out

# 2. validate / render / ffprobe / Drive
python3 ChrononTemplate/tools/documentary_evidence/render_and_upload.py
```

Useful flags: `--only 01 05`, `--skip-upload`, `--skip-render`, `--force`,
`--backend software`.

The driver refuses a clip that is not 1920×1080, not 30 fps, or longer than
10.05 s. Upload uses `RenderingGen/bin/drive-upload` with the repository
credentials and the shared folder
`1J_xUGo_bchzXDIGqSX04CU44c_Dm3SxS`, under
`documentary_evidence_20261204`.

## Contract test

`tests/documentary_evidence_pack.cpp` runs 58 checks:

* two-line range geometry with real byte clusters, empty/out-of-source
  rejection;
* one marker segment per wrapped line on the authored phrase;
* all six recipes build and expose their signature layers;
* blurred context + sharp selected chunk + clean patch;
* one typewriter prefix per character, consecutive start frames;
* camera hold/push/drift, real dolly distance, per-sample depth of field;
* byte-identical plans for identical inputs;
* fail-closed specs (missing shaper, out-of-source range, multi-line typewriter,
  missing callout).
