// Emit the six Documentary Evidence plans as native RenderPlan V3 JSON.
//
// Usage:
//   chronontemplate_emit_documentary_evidence [output-dir]
//
// Plans are 1920x1080, 30 fps, 240 frames (8 s), ready for:
//   chronon3d_cli validate --plan <file> --assets-root <workspace>
//   chronon3d_cli render   --plan <file> --assets-root <workspace> -o <mp4>

#include "chronontemplate/documentary_evidence/DocumentaryEvidence.hpp"
#include "chronontemplate/web/WebFontMeasure.hpp"

#include <chronon3d/text/font_engine.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace de = chronontemplate::documentary_evidence;
using Json = nlohmann::json;
namespace fs = std::filesystem;

constexpr int kFrames = 240;
constexpr int kFps = 30;

std::size_t utf8Length(unsigned char lead) {
    if ((lead & 0x80U) == 0U) return 1;
    if ((lead & 0xE0U) == 0xC0U) return 2;
    if ((lead & 0xF0U) == 0xE0U) return 3;
    return 4;
}

/// Deterministic fallback shaper built on the same measured advance the plan
/// box uses (WebFontMeasure -> stb/FreeType).  A production host should bind
/// `web::chrononTextShaper` to a Chronon3D FontEngine instead; the pack takes
/// any TextShaper and never embeds a width table.
chronontemplate::web::TextShaper approximateShaper(std::string font, float size) {
    return [font = std::move(font), size](std::string_view text)
               -> std::optional<chronon3d::GlyphRun> {
        chronon3d::GlyphRun run;
        run.font_size = size;
        run.ascent = size * 0.78f;
        run.descent = size * 0.22f;
        run.line_height = size * 1.3f;
        float x = 0.f;
        for (std::size_t i = 0; i < text.size();) {
            const std::size_t length =
                std::min(utf8Length(static_cast<unsigned char>(text[i])), text.size() - i);
            const std::string prefix(text.substr(0, i + length));
            float next = chronontemplate::web::shot::measuredTextWidth(prefix, size, font);
            if (!(next > x)) next = x + size * 0.55f;
            chronon3d::GlyphPosition glyph;
            glyph.x = x;
            glyph.y = 0.f;
            glyph.advance_x = next - x;
            glyph.cluster = static_cast<std::uint32_t>(i);
            glyph.is_cluster_start = true;
            run.glyphs.push_back(glyph);
            x = next;
            i += length;
        }
        run.width = x;
        return run;
    };
}

de::EvidenceSpec documentSpec(de::EvidenceRecipe recipe) {
    de::EvidenceSpec spec;
    spec.recipe = recipe;
    spec.title = "THE LEDGER PROBLEM";
    spec.body =
        "Federal investigators spent three years reconstructing the chain of custody.\n"
        "The warehouse ledger was signed twice, and the second signature was never\n"
        "witnessed. Every page of the file now points to the same window: the night\n"
        "of 14 March 1987, between 21:04 and 21:26.\n"
        "The guard on duty later changed his statement. The loading bay camera was\n"
        "offline for eleven minutes. Nobody has explained the gap.";
    spec.source = "SOURCE: NATIONAL ARCHIVE, BOX 44 / FILE 19";
    spec.font = "ChrononTemplate/assets/fonts/Inter-Regular.ttf";
    spec.fontSize = 31.f;
    spec.textLeft = 230.f;
    spec.textTop = 360.f;
    spec.textWidth = 1420.f;
    spec.durationFrames = kFrames;
    spec.fps = kFps;

    const std::size_t begin = spec.body.find("signed twice");
    const std::size_t end = spec.body.find("witnessed.") + std::string("witnessed.").size();
    spec.highlights.push_back({begin, end, "#FFD11F", 42, 30, 0.62f});
    spec.camera.move = de::EvidenceCameraMove::PushIn;
    spec.camera.amount = 0.08f;
    return spec;
}

de::EvidenceSpec cinematicQuote() {
    de::EvidenceSpec spec;
    spec.recipe = de::EvidenceRecipe::CinematicQuote;
    spec.quote = "THE LEDGER DOES NOT LIE. PEOPLE DO.";
    spec.source = "TESTIMONY  ·  14 MARCH 1987";
    spec.font = "ChrononTemplate/assets/fonts/HelveticaNeue-Bold.otf";
    spec.fontSize = 88.f;
    spec.lineSpacing = 1.16f;
    spec.backgroundImage = "ChrononTemplate/assets/documentary_evidence/quote_backdrop.jpg";
    spec.durationFrames = kFrames;
    spec.fps = kFps;
    spec.grain = 0.026f;
    spec.vignette = 0.86f;
    spec.camera.move = de::EvidenceCameraMove::PushIn;
    spec.camera.amount = 0.05f;
    spec.camera.depthOfField = true;
    return spec;
}

de::EvidenceSpec extraction() {
    de::EvidenceSpec spec = documentSpec(de::EvidenceRecipe::EvidenceExtraction);
    spec.title = "EXHIBIT 44-B";
    spec.quote.clear();
    spec.camera.amount = 0.09f;
    return spec;
}

de::EvidenceSpec selectiveFocus() {
    de::EvidenceSpec spec = documentSpec(de::EvidenceRecipe::SelectiveFocus);
    spec.highlights.front().color = "#E8B84A";
    spec.highlights.front().opacity = 0.7f;
    spec.camera.amount = 0.1f;
    return spec;
}

de::EvidenceSpec uiTypewriter() {
    de::EvidenceSpec spec;
    spec.recipe = de::EvidenceRecipe::UiTypewriter;
    spec.message = "The second signature was never witnessed by a clerk.";
    spec.windowTitle = "WITNESS_02.TXT";
    spec.typeStartFrame = 42;
    spec.typeFrameStep = 1;
    spec.typeSize = 28.f;
    spec.durationFrames = kFrames;
    spec.fps = kFps;
    spec.font = "ChrononTemplate/assets/fonts/Inter-Regular.ttf";
    spec.camera.move = de::EvidenceCameraMove::PushIn;
    spec.camera.amount = 0.04f;
    return spec;
}

de::EvidenceSpec socialEvidence() {
    de::EvidenceSpec spec;
    spec.recipe = de::EvidenceRecipe::SocialEvidence;
    spec.author = "ARCHIVE DESK";
    spec.handle = "@archivedesk";
    spec.timestamp = "TODAY AT 21:04";
    spec.message =
        "we found the ledger in the warehouse. the second signature was never witnessed. "
        "the camera gap is the whole case.";
    const std::size_t at = spec.message.find("never witnessed");
    spec.highlights.push_back({at, at + std::string("never witnessed").size(),
                               "#ED4245", 48, 30, 0.58f});
    spec.backgroundImage = "ChrononTemplate/assets/documentary_evidence/quote_backdrop.jpg";
    spec.backgroundBlur = 22.f;
    spec.durationFrames = kFrames;
    spec.fps = kFps;
    spec.camera.move = de::EvidenceCameraMove::Drift;
    // The card is a flat UI surface: keep the message sharp on top of the
    // already-blurred backdrop instead of defocusing the copy.
    spec.camera.depthOfField = false;
    return spec;
}

struct Entry {
    const char* file;
    de::EvidenceRecipe recipe;
    std::string title;
    de::EvidenceSpec spec;
};

} // namespace

int main(int argc, char** argv) {
    const fs::path output = argc > 1 ? fs::path(argv[1])
                                     : fs::path("ChrononTemplate/tools/documentary_evidence/out");
    std::error_code error;
    fs::create_directories(output, error);
    if (error) {
        std::cerr << "cannot create " << output << ": " << error.message() << '\n';
        return 1;
    }

    std::vector<Entry> entries = {
        {"01_document_highlight", de::EvidenceRecipe::DocumentHighlight,
         "Document Highlight", documentSpec(de::EvidenceRecipe::DocumentHighlight)},
        {"02_cinematic_quote", de::EvidenceRecipe::CinematicQuote,
         "Cinematic Quote", cinematicQuote()},
        {"03_evidence_extraction", de::EvidenceRecipe::EvidenceExtraction,
         "Evidence Extraction", extraction()},
        {"04_selective_focus", de::EvidenceRecipe::SelectiveFocus,
         "Selective Text Focus", selectiveFocus()},
        {"05_ui_typewriter", de::EvidenceRecipe::UiTypewriter,
         "UI Typewriter", uiTypewriter()},
        {"06_social_evidence", de::EvidenceRecipe::SocialEvidence,
         "Cinematic Social Evidence", socialEvidence()},
    };

    Json manifest = Json::array();
    for (const Entry& entry : entries) {
        const auto shaper = approximateShaper(entry.spec.font, entry.spec.fontSize);
        const Json plan = de::buildEvidencePlan(entry.spec, shaper);
        const fs::path path = output / (std::string(entry.file) + ".plan.json");
        std::ofstream stream(path);
        if (!stream) {
            std::cerr << "cannot write " << path << '\n';
            return 1;
        }
        stream << plan.dump(2) << '\n';
        stream.close();

        manifest.push_back(Json{
            {"file", entry.file},
            {"recipe", de::recipeName(entry.recipe)},
            {"title", entry.title},
            {"plan", path.string()},
            {"video", (output / (std::string(entry.file) + ".mp4")).string()},
            {"width", 1920},
            {"height", 1080},
            {"fps", kFps},
            {"frames", kFrames},
            {"seconds", double(kFrames) / double(kFps)},
            {"layers", plan["layers"].size()},
        });
        std::cout << path.string() << '\n';
    }

    const fs::path manifestPath = output / "manifest.json";
    std::ofstream manifestStream(manifestPath);
    if (!manifestStream) {
        std::cerr << "cannot write " << manifestPath << '\n';
        return 1;
    }
    manifestStream << manifest.dump(2) << '\n';
    std::cout << manifestPath.string() << '\n';
    return 0;
}
