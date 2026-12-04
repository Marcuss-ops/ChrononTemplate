#pragma once

// ChrononTemplate — Documentary Evidence composition pack.
//
// One contract for the six editorial treatments that recur in documentary
// explainers:
//
//   DocumentHighlight  — a yellow marker growing behind a multi-line phrase.
//   CinematicQuote     — white glowing quote over blurred footage, red tint.
//   EvidenceExtraction — a quote lifted out of the document onto a white card.
//   SelectiveFocus     — the selected phrase stays sharp, the rest blurs.
//   UiTypewriter       — a real character-by-character reveal inside a UI.
//   SocialEvidence     — a Discord-style message card with a red marker.
//
// Every recipe is a native RenderPlan V3: text and shapes stay separate,
// editable layers.  Text geometry comes from Chronon3D's shaped glyph metrics
// through `web::TextShaper`; nothing here estimates a word width from a
// character count.  The engine-level byte-range contract is
// `chronon3d::resolve_text_range_geometry` in
// `chronon3d/text/text_range_geometry.hpp`.
//
// The camera is this pack's configuration of the existing camera contract
// (`web::shot::cameraSamples`): a zero-ambiguity perspective camera with
// authored zoom and centre drift, baked to per-frame samples.  There is no
// second camera implementation.

#include "chronontemplate/web/WebTextLayout.hpp"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <string>
#include <vector>

namespace chronontemplate::documentary_evidence {

enum class EvidenceRecipe : unsigned char {
    DocumentHighlight,
    CinematicQuote,
    EvidenceExtraction,
    SelectiveFocus,
    UiTypewriter,
    SocialEvidence,
};

enum class EvidenceCameraMove : unsigned char {
    Hold,
    PushIn,
    PanRight,
    PanLeft,
    Drift,
};

struct EvidenceCameraSpec {
    EvidenceCameraMove move{EvidenceCameraMove::PushIn};
    /// PushIn/Drift: zoom fraction in [0, 0.2].
    /// PanRight/PanLeft: travel in pixels, clamped to [0, 600].
    float amount{0.08f};
    bool depthOfField{false};
};

/// A semantic range to call out.  For document recipes the offsets index
/// `EvidenceSpec::body`; for SocialEvidence they index `message`.
struct EvidenceHighlightRange {
    std::size_t byteStart{0};
    std::size_t byteEnd{0};
    std::string color{"#FFD11F"};
    int startFrame{30};
    int revealFrames{24};
    float opacity{0.62f};
};

struct EvidenceSpec {
    EvidenceRecipe recipe{EvidenceRecipe::DocumentHighlight};
    std::string title;
    std::string body;
    std::string quote;
    std::string source;

    /// Body font and run size.  The document recipes use the real measured
    /// advance of this face; no width table is embedded in the pack.
    std::string font{"ChrononTemplate/assets/fonts/Inter-Regular.ttf"};
    float fontSize{31.f};
    float textLeft{230.f};
    float textTop{392.f};
    float textWidth{1420.f};
    float lineSpacing{1.62f};
    std::vector<EvidenceHighlightRange> highlights{};

    EvidenceCameraSpec camera{};
    int durationFrames{240};
    int fps{30};
    float grain{0.018f};
    float vignette{0.78f};

    // SocialEvidence card
    std::string author{"ARCHIVE DESK"};
    std::string handle{"@evidence"};
    std::string timestamp{"TODAY AT 21:04"};
    std::string message;
    std::string avatarColor{"#5865F2"};
    std::string accentColor{"#ED4245"};
    std::string backgroundImage{};
    float backgroundBlur{18.f};

    // UiTypewriter window
    std::string windowTitle{"EVIDENCE.TXT"};
    std::string uiFont{"ChrononTemplate/assets/fonts/LiberationMono-Bold.ttf"};
    float typeSize{30.f};
    int typeStartFrame{36};
    int typeFrameStep{1};

    /// Fail-closed range and content checks.  Throws std::invalid_argument.
    void validate() const;
    [[nodiscard]] std::string planName() const;
};

[[nodiscard]] const char* recipeName(EvidenceRecipe recipe);

/// Per-frame camera samples in the canonical RenderPlan V3 shape.  `Hold`
/// emits a constant camera; the other moves are slow, deterministic and
/// centre-safe so authored layer coordinates stay registered.
[[nodiscard]] nlohmann::json evidenceCameraSamples(const EvidenceCameraSpec& camera,
                                                   int durationFrames,
                                                   int fps,
                                                   int width = 1920,
                                                   int height = 1080);

/// Build the native RenderPlan V3 for `spec`.  `shape` must be the same
/// shaping authority the renderer uses (bind `web::chrononTextShaper` to a
/// Chronon3D FontEngine in production).  Deterministic for identical inputs.
[[nodiscard]] nlohmann::json buildEvidencePlan(const EvidenceSpec& spec,
                                               const web::TextShaper& shape);

} // namespace chronontemplate::documentary_evidence
