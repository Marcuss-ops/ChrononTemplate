// Documentary Evidence pack contract.
//
// Pins the engine-level byte-range geometry and the six authored recipes:
// one measured layout, one native RenderPlan V3 envelope, deterministic JSON,
// a real multi-line marker, selective focus, extraction, a frame-per-character
// typewriter and the social evidence card.  Fail-closed specs are exercised
// too: a range outside the source must throw rather than paint a guessed box.

#include "chronontemplate/documentary_evidence/DocumentaryEvidence.hpp"

#include "chronon3d/text/text_range_geometry.hpp"

#include "motion_check.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace chronontemplate::documentary_evidence;
using chrononmotion_test::check;
using chrononmotion_test::checkNear;
using chrononmotion_test::report;
using chrononmotion_test::section;
using Json = nlohmann::json;

namespace {

std::size_t utf8Length(unsigned char lead) {
    if ((lead & 0x80U) == 0U) return 1;
    if ((lead & 0xE0U) == 0xC0U) return 2;
    if ((lead & 0xF0U) == 0xE0U) return 3;
    return 4;
}

/// Deterministic shaped run for tests: one cluster per codepoint, real byte
/// offsets, a fixed advance.  The pack only consumes shaping metrics, so this
/// exercises the same code path as a FontEngine-backed shaper.
chronontemplate::web::TextShaper fakeShaper(float size) {
    return [size](std::string_view text) -> std::optional<chronon3d::GlyphRun> {
        chronon3d::GlyphRun run;
        run.font_size = size;
        run.ascent = size * 0.78f;
        run.descent = size * 0.22f;
        run.line_height = size * 1.3f;
        float x = 0.f;
        for (std::size_t i = 0; i < text.size();) {
            const std::size_t length =
                std::min(utf8Length(static_cast<unsigned char>(text[i])), text.size() - i);
            chronon3d::GlyphPosition glyph;
            glyph.x = x;
            glyph.y = 0.f;
            glyph.advance_x = size * 0.56f;
            glyph.cluster = static_cast<std::uint32_t>(i);
            glyph.is_cluster_start = true;
            run.glyphs.push_back(glyph);
            x += glyph.advance_x;
            i += length;
        }
        run.width = x;
        return run;
    };
}

chronon3d::GlyphRun runFor(std::string_view text, float advance, float lineHeight) {
    chronon3d::GlyphRun run;
    run.ascent = 20.f;
    run.descent = 6.f;
    run.line_height = lineHeight;
    run.font_size = 26.f;
    float x = 0.f;
    float y = 0.f;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\n') {
            y += lineHeight;
            x = 0.f;
            continue;
        }
        chronon3d::GlyphPosition glyph;
        glyph.x = x;
        glyph.y = y;
        glyph.advance_x = advance;
        glyph.cluster = static_cast<std::uint32_t>(i);
        glyph.is_cluster_start = true;
        run.glyphs.push_back(glyph);
        x += advance;
    }
    run.width = x;
    return run;
}

const Json* layer(const Json& plan, const std::string& id) {
    for (const Json& candidate : plan.at("layers")) {
        if (candidate.value("id", std::string{}) == id) return &candidate;
    }
    return nullptr;
}

bool hasLayerPrefix(const Json& plan, const std::string& prefix) {
    for (const Json& candidate : plan.at("layers")) {
        if (candidate.value("id", std::string{}).starts_with(prefix)) return true;
    }
    return false;
}

int countLayersWithPrefix(const Json& plan, const std::string& prefix) {
    int count = 0;
    for (const Json& candidate : plan.at("layers")) {
        if (candidate.value("id", std::string{}).starts_with(prefix)) ++count;
    }
    return count;
}

void rangeGeometryFollowsTwoLines() {
    section("range geometry");
    const std::string text = "THE CASE\nCONTINUES TODAY";
    const auto run = runFor(text, 10.f, 40.f);
    const auto begin = text.find("CASE");
    const auto end = text.find("TODAY");
    const auto geometry = chronon3d::resolve_text_range_geometry(run, text, begin, end);

    check(geometry.valid, "a range inside the shaped run resolves");
    check(geometry.line_rects.size() == 2, "the range crosses exactly two physical lines");
    check(geometry.line_rects[0].line == 0 && geometry.line_rects[1].line == 1,
          "line indices follow the source newline");
    checkNear(geometry.line_rects[0].top, -20.f, 1e-4f, "first line top uses the run ascent");
    checkNear(geometry.line_rects[1].top, 20.f, 1e-4f, "second line top carries the baseline");
    check(geometry.right > geometry.left && geometry.bottom > geometry.top,
          "the union box is non-degenerate");
    check(!geometry.clusters.empty(), "clusters are reported with the line rects");
    check(geometry.clusters.front().source_begin >= begin &&
          geometry.clusters.back().source_end <= end,
          "cluster source extents stay inside the requested range");

    const auto empty = chronon3d::resolve_text_range_geometry(run, text, begin, begin);
    check(!empty.valid && empty.line_rects.empty(), "an empty range is rejected, not fabricated");

    const auto outside = chronon3d::resolve_text_range_geometry(run, text, text.size() + 4,
                                                                text.size() + 9);
    check(!outside.valid, "a range past the source is rejected");
}

EvidenceSpec documentSpec() {
    EvidenceSpec spec;
    spec.recipe = EvidenceRecipe::DocumentHighlight;
    spec.title = "THE LEDGER PROBLEM";
    spec.body =
        "Federal investigators spent three years reconstructing the chain of custody.\n"
        "The warehouse ledger was signed twice, and the second signature was never\n"
        "witnessed. Every page of the file now points to the same window: the night\n"
        "of 14 March 1987.";
    spec.source = "SOURCE: NATIONAL ARCHIVE, BOX 44 / FILE 19";
    spec.font = "ChrononTemplate/assets/fonts/Inter-Regular.ttf";
    spec.fontSize = 31.f;
    spec.textLeft = 230.f;
    spec.textTop = 360.f;
    spec.textWidth = 1420.f;
    const std::size_t begin = spec.body.find("signed twice");
    const std::size_t end = spec.body.find("witnessed.") + std::string("witnessed.").size();
    spec.highlights.push_back({begin, end, "#FFD11F", 42, 30, 0.62f});
    spec.camera.move = EvidenceCameraMove::PushIn;
    spec.camera.amount = 0.08f;
    return spec;
}

void documentHighlightWrapsTheRange() {
    section("document highlight");
    const EvidenceSpec spec = documentSpec();
    const auto plan = buildEvidencePlan(spec, fakeShaper(spec.fontSize));

    check(plan["schema"] == "chronon.render-plan.v3", "the plan is RenderPlan V3");
    check(plan["canvas"]["width"] == 1920 && plan["canvas"]["height"] == 1080,
          "the plan is 1920x1080");
    check(plan["canvas"]["duration_frames"] == 240 && plan["canvas"]["fps_num"] == 30,
          "the plan is eight seconds at 30 fps");
    check(layer(plan, "document_paper") != nullptr, "the paper plate exists");
    check(layer(plan, "document_line_0") != nullptr, "measured body lines author one layer each");
    check(hasLayerPrefix(plan, "document_marker_0_0"), "the marker starts on the first line");
    check(layer(plan, "document_marker_0_1") != nullptr,
          "the wrapped phrase gets a second marker segment");
    const Json* marker = layer(plan, "document_marker_0_1");
    check(marker != nullptr && marker->contains("animation"), "the second marker sweeps");
    check(plan.contains("camera_samples") && plan["camera_samples"].is_array(),
          "the camera is baked to per-frame samples");
    check(!plan["camera_samples"].empty(), "camera samples are non-empty");
}

void everyRecipeBuilds() {
    section("six recipes");

    {
        EvidenceSpec spec;
        spec.recipe = EvidenceRecipe::CinematicQuote;
        spec.quote = "The ledger does not lie. People do.";
        spec.source = "TESTIMONY, 1987";
        spec.font = "ChrononTemplate/assets/fonts/HelveticaNeue-Bold.otf";
        spec.fontSize = 84.f;
        spec.title.clear();
        spec.camera.move = EvidenceCameraMove::PushIn;
        spec.camera.amount = 0.05f;
        const auto plan = buildEvidencePlan(spec, fakeShaper(spec.fontSize));
        check(layer(plan, "quote_line_0") != nullptr, "the cinematic quote is authored");
        check(layer(plan, "quote_bar_top") != nullptr, "cinema letterbox bars exist");
        check(layer(plan, "quote_red_tint") != nullptr, "the red tint plate exists");
        const Json* text = layer(plan, "quote_line_0");
        check(text != nullptr && text->contains("effects"), "the quote carries the native glow");
    }

    {
        EvidenceSpec spec = documentSpec();
        spec.recipe = EvidenceRecipe::SelectiveFocus;
        spec.highlights.front().color = "#E8B84A";
        const auto plan = buildEvidencePlan(spec, fakeShaper(spec.fontSize));
        check(hasLayerPrefix(plan, "focus_context_0"), "context lines are authored");
        const Json* context = layer(plan, "focus_context_0");
        check(context != nullptr && context->contains("text_animators"),
              "context lines carry the whole-run blur animator");
        check(hasLayerPrefix(plan, "focus_selected_0_0"), "the focused chunk stays sharp");
        check(hasLayerPrefix(plan, "focus_clear_0_0"), "a clean patch sits under the sharp chunk");
        check(hasLayerPrefix(plan, "focus_underline_0_0"), "the selection gets its marker underline");
    }

    {
        EvidenceSpec spec = documentSpec();
        spec.recipe = EvidenceRecipe::EvidenceExtraction;
        spec.quote.clear();
        const auto plan = buildEvidencePlan(spec, fakeShaper(spec.fontSize));
        check(layer(plan, "extract_card") != nullptr, "the extraction card exists");
        check(hasLayerPrefix(plan, "extract_quote_line_0"), "the quote is set on the card");
        check(layer(plan, "extract_outline_top") != nullptr, "the source range is outlined");
        check(layer(plan, "extract_connector") != nullptr, "a connector ties source to card");
        check(hasLayerPrefix(plan, "extract_document_line_0"), "the source document stays visible");
    }

    {
        EvidenceSpec spec;
        spec.recipe = EvidenceRecipe::UiTypewriter;
        spec.message = "The second signature was never witnessed by a clerk.";
        spec.windowTitle = "WITNESS_02.TXT";
        spec.typeStartFrame = 30;
        spec.typeFrameStep = 1;
        const auto plan = buildEvidencePlan(spec, fakeShaper(30.f));
        const int length = static_cast<int>(spec.message.size());
        check(countLayersWithPrefix(plan, "ui_typed_") == length,
              "one prefix layer exists per typed character");
        const Json* first = layer(plan, "ui_typed_1");
        const Json* second = layer(plan, "ui_typed_2");
        check(first != nullptr && second != nullptr, "the first prefixes exist");
        check(first != nullptr && first->value("start_frame", -1) == 30,
              "the first character appears on its authored frame");
        check(second != nullptr && second->value("start_frame", -1) == 31,
              "the next character appears one frame later");
        check(layer(plan, "ui_cursor") != nullptr, "the block cursor is authored");
        check(layer(plan, "ui_window") != nullptr, "the UI window is authored");
    }

    {
        EvidenceSpec spec;
        spec.recipe = EvidenceRecipe::SocialEvidence;
        spec.author = "ARCHIVE DESK";
        spec.handle = "@archivedesk";
        spec.timestamp = "TODAY AT 21:04";
        spec.message = "we found the ledger in the warehouse. the second signature was never witnessed.";
        const std::size_t at = spec.message.find("never witnessed");
        spec.highlights.push_back({at, at + std::string("never witnessed").size(),
                                   "#ED4245", 40, 26, 0.55f});
        spec.camera.move = EvidenceCameraMove::Drift;
        const auto plan = buildEvidencePlan(spec, fakeShaper(31.f));
        check(layer(plan, "social_card") != nullptr, "the Discord-style card exists");
        check(layer(plan, "social_author") != nullptr, "the author line exists");
        check(hasLayerPrefix(plan, "social_marker_0_0"), "the red evidence marker exists");
        check(layer(plan, "social_chip") != nullptr, "the EVIDENCE chip exists");
    }
}

void cameraContract() {
    section("camera");
    const auto hold = evidenceCameraSamples({EvidenceCameraMove::Hold, 0.f, false}, 60, 30);
    check(hold.size() == 60, "the camera has one sample per frame");
    checkNear(hold.front()["camera"].value("zoom", 0.0), 1.0, 1e-9,
              "hold starts at unit zoom");
    checkNear(hold.back()["camera"].value("zoom", 0.0), 1.0, 1e-9,
              "hold keeps unit zoom");

    const double holdZ = hold.front()["camera"]["position"][2].get<double>();
    const auto push = evidenceCameraSamples({EvidenceCameraMove::PushIn, 0.1f, false}, 60, 30);
    checkNear(push.back()["camera"].value("zoom", 0.0), 1.0, 1e-9,
              "push-in keeps optical zoom neutral");
    checkNear(push.back()["camera"]["position"][2].get<double>(), holdZ / 1.1, 1e-3,
              "push-in dollies the camera to the authored zoom");

    const auto drift = evidenceCameraSamples({EvidenceCameraMove::Drift, 0.f, true}, 60, 30);
    check(drift.back()["camera"].contains("dof"), "depth of field is carried per sample");
    check(drift.back()["camera"]["dof"].value("enabled", false),
          "the requested depth of field is enabled");
    checkNear(drift.back()["camera"]["dof"].value("focus_distance", 0.0),
              -drift.back()["camera"]["position"][2].get<double>(), 1e-3,
              "dof focus follows the dolly distance");
}

void deterministicAndFailClosed() {
    section("determinism and fail-closed");
    const EvidenceSpec spec = documentSpec();
    const auto first = buildEvidencePlan(spec, fakeShaper(spec.fontSize));
    const auto second = buildEvidencePlan(spec, fakeShaper(spec.fontSize));
    check(first == second, "identical inputs produce identical plans");
    check(first.at("job_id") == spec.planName(), "the plan id is stable");

    bool emptyShaper = false;
    try {
        (void) buildEvidencePlan(spec, {});
    } catch (const std::invalid_argument&) {
        emptyShaper = true;
    }
    check(emptyShaper, "a missing shaper is rejected");

    EvidenceSpec badRange = spec;
    badRange.highlights.front().byteEnd = spec.body.size() + 8;
    bool rangeThrew = false;
    try {
        (void) buildEvidencePlan(badRange, fakeShaper(spec.fontSize));
    } catch (const std::invalid_argument&) {
        rangeThrew = true;
    }
    check(rangeThrew, "an out-of-source highlight is rejected");

    EvidenceSpec badType;
    badType.recipe = EvidenceRecipe::UiTypewriter;
    badType.message = "two\nlines";
    bool typeThrew = false;
    try {
        (void) buildEvidencePlan(badType, fakeShaper(30.f));
    } catch (const std::invalid_argument&) {
        typeThrew = true;
    }
    check(typeThrew, "a multi-line typewriter message is rejected");

    EvidenceSpec noCallout = spec;
    noCallout.highlights.clear();
    bool noCalloutThrew = false;
    try {
        (void) buildEvidencePlan(noCallout, fakeShaper(spec.fontSize));
    } catch (const std::invalid_argument&) {
        noCalloutThrew = true;
    }
    check(noCalloutThrew, "a document highlight without a callout is rejected");
}

} // namespace

int main() {
    rangeGeometryFollowsTwoLines();
    documentHighlightWrapsTheRange();
    everyRecipeBuilds();
    cameraContract();
    deterministicAndFailClosed();
    return report();
}
