#include "chronontemplate/documentary_evidence/DocumentaryEvidence.hpp"

#include "chronontemplate/core/NativePrimitives.hpp"
#include "chronontemplate/web/WebShotJson.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace chronontemplate::documentary_evidence {
namespace {

using Json = nlohmann::json;
using web::WebTextLayout;
using web::WebTextSegment;

constexpr int kW = 1920;
constexpr int kH = 1080;

constexpr const char* kInterMedium = "ChrononTemplate/assets/fonts/Inter-Medium.ttf";
constexpr const char* kInterBold = "ChrononTemplate/assets/fonts/Inter-Bold.ttf";
constexpr const char* kSerifBold = "ChrononTemplate/assets/fonts/PlayfairDisplay-Bold.ttf";
constexpr const char* kPaper = "#F1EFE8";
constexpr const char* kInk = "#2B2A27";
constexpr const char* kMuted = "#6B6A65";
constexpr float kCameraBaseDistance = 1158.06f;

void requireColor(const std::string& value, const char* field) {
    if (value.size() != 7 || value.front() != '#' ||
        !std::all_of(value.begin() + 1, value.end(), [](unsigned char c) {
            return std::isxdigit(c) != 0;
        }))
        throw std::invalid_argument(std::string("documentary evidence: ") + field +
                                    " must be #RRGGBB");
}

Json effectBlur(float radius) {
    return Json{{"type", "gaussian_blur"}, {"radius", radius}};
}

Json effectNoise(float amount, unsigned seed, bool animated = false) {
    return Json{{"type", "noise"}, {"amount", amount}, {"seed", seed},
                {"size", 1.f}, {"animated", animated}};
}

Json effectVignette(float amount, float radius = 0.62f, float softness = 0.66f) {
    return Json{{"type", "vignette"}, {"amount", amount}, {"radius", radius},
                {"softness", softness}};
}

Json effectGlow(float radius, float intensity, const std::string& color) {
    return Json{{"type", "glow"}, {"radius", radius}, {"intensity", intensity},
                {"color", web::shot::rgba(color, 1.f)}};
}

/// RenderPlan 3D layers are positioned in canvas-centred world coordinates
/// (x right, y up, origin at the canvas centre). The web-shot helpers author
/// in top-left screen coordinates, so every non-screen-space layer needs this
/// single translation before it goes into the plan. Screen-space colour
/// plates already live in canvas coordinates and are left untouched.
Json toWorld(Json layer) {
    if (layer.value("screen_space", false)) return layer;
    if (!layer.contains("position") || !layer["position"].is_array() ||
        layer["position"].size() < 2)
        return layer;
    layer["position"][0] = layer["position"][0].get<float>() - float(kW) * 0.5f;
    layer["position"][1] = layer["position"][1].get<float>() - float(kH) * 0.5f;
    return layer;
}

void addEffects(Json& layer, Json effects) {
    Json current = layer.contains("effects") ? layer["effects"] : Json::array();
    if (!current.is_array()) current = Json::array();
    for (Json& effect : effects) current.push_back(std::move(effect));
    layer["effects"] = std::move(current);
}

Json shapeRect(const std::string& id, float left, float top, float width, float height,
               const std::string& color, float alpha, int duration,
               Json tracks = Json::array(), float z = 0.f,
               const std::string& blend = "normal", float radius = 0.f) {
    Json layer = web::shot::rect(id, left, top, width, height, color, alpha,
                                 std::move(tracks), duration);
    // Full-bleed color plates are screen-space layers with a 2-component
    // position and no enable_3d; adding a third component makes the decoder
    // reject the plan as 3D transform data. Only authored 3D shapes get z.
    if (layer.contains("position") && layer["position"].is_array() &&
        layer["position"].size() >= 3)
        layer["position"][2] = z;
    if (radius > 0.f && layer.contains("shape")) {
        layer["shape"] = Json{{"type", "rounded_rect"},
                              {"fill", web::shot::rgba(color, alpha)},
                              {"radius", radius}};
    }
    if (blend != "normal") layer["blend_mode"] = blend;
    // Shape layers keep the screen/top-left authoring convention used by the
    // web-shot helpers; only text layers need the centred world translation.
    return layer;
}

Json textAt(const std::string& id, const std::string& value, float left, float top,
            float size, const char* font, const std::string& fill, int duration,
            const char* anchor = "la") {
    if (value.empty()) throw std::invalid_argument("documentary evidence: empty text layer " + id);
    return toWorld(web::shot::textLayer(id, value, left, top, size, font, fill, duration,
                                        0.f, -1, 1.f, anchor));
}

void liftTextZ(Json& layer, float z) {
    layer["position"][2] = z;
}

/// Lay out every paragraph at absolute byte offsets.  `web::layoutWebText`
/// wraps one paragraph with the real shaped advances; this wrapper only
/// stitches paragraphs together and keeps `sourceBegin/End` absolute so one
/// byte range can cross a paragraph boundary.
WebTextLayout layoutDocument(const std::string& text, float left, float top,
                             float width, const std::string& font, float size,
                             float spacing, const web::TextShaper& shape) {
    WebTextLayout result;
    result.source = text;
    result.fontPath = font;
    result.fontSize = size;

    const float lineSpacing = size * spacing;
    std::size_t paragraph = 0;
    float y = top;
    bool wroteParagraph = false;

    while (paragraph <= text.size()) {
        const std::size_t newline = text.find('\n', paragraph);
        const std::size_t end = newline == std::string::npos ? text.size() : newline;
        if (end > paragraph) {
            auto part = web::layoutWebText(std::string_view(text).substr(paragraph, end - paragraph),
                                           left, y, width, lineSpacing, font, size, shape);
            for (auto& line : part.lines) {
                line.sourceBegin += paragraph;
                line.sourceEnd += paragraph;
                result.lines.push_back(std::move(line));
            }
            result.width = std::max(result.width, part.width);
            y += part.height;
            wroteParagraph = true;
        }
        if (wroteParagraph) y += lineSpacing * 0.42f;
        if (newline == std::string::npos) break;
        paragraph = newline + 1;
    }
    result.height = std::max(0.f, y - top);
    return result;
}

std::vector<WebTextSegment> segmentsFor(const WebTextLayout& layout,
                                        std::size_t begin, std::size_t end) {
    auto segments = web::resolveWebTextSpan(layout, begin, end);
    if (segments.empty())
        throw std::invalid_argument("documentary evidence: range has no shaped geometry");
    return segments;
}

std::pair<std::size_t, std::size_t> primaryRange(const EvidenceSpec& spec,
                                                 const std::string& source) {
    if (!spec.highlights.empty()) {
        return {spec.highlights.front().byteStart, spec.highlights.front().byteEnd};
    }
    if (!spec.quote.empty()) {
        const std::size_t at = source.find(spec.quote);
        if (at == std::string::npos)
            throw std::invalid_argument("documentary evidence: quote is not in the document");
        return {at, at + spec.quote.size()};
    }
    throw std::invalid_argument("documentary evidence: recipe needs a highlight or quote range");
}

struct Box {
    float left{1e9f};
    float top{1e9f};
    float right{-1e9f};
    float bottom{-1e9f};

    void include(const WebTextSegment& segment) {
        left = std::min(left, segment.x);
        top = std::min(top, segment.y);
        right = std::max(right, segment.x + segment.width);
        bottom = std::max(bottom, segment.y + segment.height);
    }
    [[nodiscard]] bool valid() const { return right > left && bottom > top; }
};

Json markerLayer(const std::string& id, const WebTextSegment& segment,
                 const std::string& color, float opacity, int begin, int span,
                 int duration, float z = 1.f) {
    const float pad = 6.f;
    const float height = segment.height * 0.74f;
    const float top = segment.y + segment.height * 0.19f;
    begin = std::max(0, begin);
    span = std::max(1, span);
    return shapeRect(id, segment.x - pad, top, segment.width + pad * 2.f, height,
                     color, opacity, duration,
                     web::shot::sweepTracks(segment.width + pad * 2.f, begin, span),
                     z, "normal", 2.f);
}

Json finishPlan(const EvidenceSpec& spec, Json layers) {
    const Json samples = evidenceCameraSamples(spec.camera, spec.durationFrames,
                                               spec.fps, kW, kH);
    const Json camera = samples.front().at("camera");
    return native::TemplateComposition::renderPlan(
        spec.planName(), kW, kH, spec.fps, spec.durationFrames, layers, camera, samples,
        Json{{"path", spec.planName() + ".mp4"}, {"format", "mp4"}, {"codec", "h264"}});
}

Json buildDocumentHighlight(const EvidenceSpec& spec, const web::TextShaper& shape) {
    const WebTextLayout layout = layoutDocument(spec.body, spec.textLeft, spec.textTop,
                                                spec.textWidth, spec.font, spec.fontSize,
                                                spec.lineSpacing, shape);
    Json layers = Json::array();
    layers.push_back(shapeRect("document_desk", 0.f, 0.f, float(kW), float(kH),
                               "#141413", 1.f, spec.durationFrames, Json::array(),
                               0.f, "normal", 0.f));

    Json shadow = shapeRect("document_shadow", 96.f, 70.f, 1748.f, 960.f,
                            "#000000", 0.34f, spec.durationFrames, Json::array(), -1.f);
    addEffects(shadow, Json::array({effectBlur(26.f)}));
    layers.push_back(std::move(shadow));

    Json paper = shapeRect("document_paper", 86.f, 60.f, 1748.f, 960.f,
                           kPaper, 1.f, spec.durationFrames, Json::array(), 0.f);
    addEffects(paper, Json::array({effectNoise(spec.grain, 731),
                                   effectVignette(spec.vignette * 0.45f)}));
    layers.push_back(std::move(paper));

    if (!spec.title.empty()) {
        layers.push_back(textAt("document_title", spec.title, spec.textLeft,
                                std::max(100.f, spec.textTop - 84.f), 44.f, kInterBold,
                                kInk, spec.durationFrames));
    }

    for (std::size_t h = 0; h < spec.highlights.size(); ++h) {
        const EvidenceHighlightRange& highlight = spec.highlights[h];
        const auto segments = segmentsFor(layout, highlight.byteStart, highlight.byteEnd);
        for (std::size_t i = 0; i < segments.size(); ++i) {
            layers.push_back(markerLayer("document_marker_" + std::to_string(h) + "_" +
                                             std::to_string(i),
                                         segments[i], highlight.color, highlight.opacity,
                                         highlight.startFrame + static_cast<int>(i) * 6,
                                         highlight.revealFrames, spec.durationFrames, -0.5f));
        }
    }

    for (std::size_t i = 0; i < layout.lines.size(); ++i) {
        const auto& line = layout.lines[i];
        layers.push_back(textAt("document_line_" + std::to_string(i), line.text,
                                line.x, line.top, spec.fontSize, spec.font.c_str(),
                                kInk, spec.durationFrames));
    }

    if (!spec.source.empty()) {
        layers.push_back(textAt("document_source", spec.source, spec.textLeft,
                                960.f, 18.f, kInterMedium, kMuted, spec.durationFrames));
    }
    return finishPlan(spec, std::move(layers));
}

Json buildCinematicQuote(const EvidenceSpec& spec, const web::TextShaper& shape) {
    Json layers = Json::array();
    layers.push_back(shapeRect("quote_backdrop", 0.f, 0.f, float(kW), float(kH),
                               "#0A0A0C", 1.f, spec.durationFrames));

    if (!spec.backgroundImage.empty()) {
        Json plate = web::shot::image("quote_plate", spec.backgroundImage, 0.f, 0.f,
                                      float(kW), float(kH), spec.durationFrames);
        addEffects(plate, Json::array({effectBlur(18.f), effectNoise(spec.grain, 907),
                                       effectVignette(spec.vignette)}));
        layers.push_back(std::move(plate));
    }

    layers.push_back(shapeRect("quote_darken", 0.f, 0.f, float(kW), float(kH),
                               "#050506", 0.58f, spec.durationFrames));
    layers.push_back(shapeRect("quote_red_tint", 0.f, 0.f, float(kW), float(kH),
                               "#6B0B10", 0.22f, spec.durationFrames, Json::array(),
                               0.f, "multiply"));
    layers.push_back(shapeRect("quote_bar_top", 0.f, 0.f, float(kW), 84.f,
                               "#050506", 1.f, spec.durationFrames));
    layers.push_back(shapeRect("quote_bar_bottom", 0.f, float(kH - 84), float(kW), 84.f,
                               "#050506", 1.f, spec.durationFrames));

    const WebTextLayout layout = layoutDocument(
        spec.quote, 0.f, 0.f, 1500.f, spec.font, spec.fontSize,
        std::max(1.05f, spec.lineSpacing), shape);
    const float startY = (float(kH) - layout.height) * 0.5f - 10.f;

    layers.push_back(textAt("quote_kicker", "FROM THE RECORD", 960.f,
                            std::max(110.f, startY - 66.f), 16.f, kInterBold,
                            "#D6A2A4", spec.durationFrames, "ma"));
    for (std::size_t i = 0; i < layout.lines.size(); ++i) {
        const auto& line = layout.lines[i];
        Json layer = textAt("quote_line_" + std::to_string(i), line.text, 960.f,
                            startY + line.top, spec.fontSize, spec.font.c_str(),
                            "#FFFFFF", spec.durationFrames, "ma");
        addEffects(layer, Json::array({effectGlow(26.f, 0.62f, "#FFFFFF")}));
        layers.push_back(std::move(layer));
    }

    if (!spec.source.empty()) {
        layers.push_back(textAt("quote_source", spec.source, 960.f,
                                std::min(960.f, startY + layout.height + 54.f),
                                18.f, kInterMedium, "#B9B7B1", spec.durationFrames, "ma"));
    }

    Json plan = finishPlan(spec, std::move(layers));
    return plan;
}

Json buildEvidenceExtraction(const EvidenceSpec& spec, const web::TextShaper& shape) {
    const auto range = primaryRange(spec, spec.body);
    const std::string quote = spec.quote.empty()
        ? spec.body.substr(range.first, range.second - range.first) : spec.quote;

    const WebTextLayout document = layoutDocument(spec.body, 96.f, 250.f, 724.f,
                                                  spec.font, 21.f, 1.5f, shape);
    const auto sourceSegments = segmentsFor(document, range.first, range.second);
    Box sourceBox;
    for (const auto& segment : sourceSegments) sourceBox.include(segment);
    if (!sourceBox.valid())
        throw std::invalid_argument("documentary evidence: source range has no box");

    Json layers = Json::array();
    layers.push_back(shapeRect("extract_desk", 0.f, 0.f, float(kW), float(kH),
                               "#121314", 1.f, spec.durationFrames));
    Json paper = shapeRect("extract_evidence_page", 62.f, 62.f, 820.f, 956.f,
                           kPaper, 1.f, spec.durationFrames);
    addEffects(paper, Json::array({effectNoise(spec.grain, 117)}));
    layers.push_back(std::move(paper));
    // Dim the page before the document text is drawn: at equal depth the
    // stable authored order decides, so the words stay at full contrast on
    // top of the dim wash instead of being painted over by it.
    layers.push_back(shapeRect("extract_dim", 62.f, 62.f, 820.f, 956.f,
                               "#050607", 0.28f, spec.durationFrames));
    layers.push_back(textAt("extract_document_title", spec.title.empty() ? "EVIDENCE" : spec.title,
                            96.f, 150.f, 30.f, kInterBold, kInk, spec.durationFrames));
    for (std::size_t i = 0; i < document.lines.size(); ++i) {
        layers.push_back(textAt("extract_document_line_" + std::to_string(i),
                                document.lines[i].text, document.lines[i].x,
                                document.lines[i].top, 21.f, spec.font.c_str(),
                                "#4A4945", spec.durationFrames));
    }
    const float pad = 10.f;
    const std::string outline = "#B3121B";
    layers.push_back(shapeRect("extract_outline_top", sourceBox.left - pad,
                               sourceBox.top - pad, sourceBox.right - sourceBox.left + pad * 2.f,
                               2.f, outline, 0.9f, spec.durationFrames, Json::array(), 2.f));
    layers.push_back(shapeRect("extract_outline_bottom", sourceBox.left - pad,
                               sourceBox.bottom + pad - 2.f,
                               sourceBox.right - sourceBox.left + pad * 2.f,
                               2.f, outline, 0.9f, spec.durationFrames, Json::array(), 2.f));
    layers.push_back(shapeRect("extract_outline_left", sourceBox.left - pad,
                               sourceBox.top - pad, 2.f,
                               sourceBox.bottom - sourceBox.top + pad * 2.f,
                               outline, 0.9f, spec.durationFrames, Json::array(), 2.f));
    layers.push_back(shapeRect("extract_outline_right", sourceBox.right + pad - 2.f,
                               sourceBox.top - pad, 2.f,
                               sourceBox.bottom - sourceBox.top + pad * 2.f,
                               outline, 0.9f, spec.durationFrames, Json::array(), 2.f));

    const float cardX = 972.f, cardY = 264.f, cardW = 812.f, cardH = 520.f;
    Json shadow = shapeRect("extract_card_shadow", cardX + 12.f, cardY + 18.f,
                            cardW, cardH, "#000000", 0.42f, spec.durationFrames,
                            Json::array(), 1.f);
    addEffects(shadow, Json::array({effectBlur(24.f)}));
    layers.push_back(std::move(shadow));
    layers.push_back(shapeRect("extract_card", cardX, cardY, cardW, cardH,
                               "#FAF9F5", 1.f, spec.durationFrames, Json::array(),
                               2.f, "normal", 4.f));
    layers.push_back(shapeRect("extract_card_bar", cardX, cardY, 9.f, cardH,
                               outline, 1.f, spec.durationFrames, Json::array(), -0.5f));
    layers.push_back(textAt("extract_card_label", "EXTRACTED EVIDENCE", cardX + 48.f,
                            cardY + 42.f, 16.f, kInterBold, outline, spec.durationFrames));

    const WebTextLayout quoteLayout = layoutDocument(
        quote, 0.f, 0.f, cardW - 96.f, kSerifBold, 34.f, 1.36f, shape);
    if (quoteLayout.height > cardH - 190.f)
        throw std::invalid_argument("documentary evidence: extracted quote does not fit the card");
    for (std::size_t i = 0; i < quoteLayout.lines.size(); ++i) {
        layers.push_back(textAt("extract_quote_line_" + std::to_string(i),
                                quoteLayout.lines[i].text, cardX + 48.f,
                                cardY + 116.f + quoteLayout.lines[i].top,
                                34.f, kSerifBold, outline, spec.durationFrames));
    }
    if (!spec.source.empty()) {
        layers.push_back(textAt("extract_source", spec.source, cardX + 48.f,
                                cardY + cardH - 54.f, 17.f, kInterMedium, kMuted,
                                spec.durationFrames));
    }

    layers.push_back(web::shot::line("extract_connector",
                                     sourceBox.right + pad,
                                     (sourceBox.top + sourceBox.bottom) * 0.5f,
                                     cardX, cardY + 110.f, 2.f, outline, 0.42f,
                                     spec.durationFrames));

    return finishPlan(spec, std::move(layers));
}

Json buildSelectiveFocus(const EvidenceSpec& spec, const web::TextShaper& shape) {
    const WebTextLayout layout = layoutDocument(spec.body, spec.textLeft, spec.textTop,
                                                spec.textWidth, spec.font, spec.fontSize,
                                                spec.lineSpacing, shape);
    Json layers = Json::array();
    layers.push_back(shapeRect("focus_desk", 0.f, 0.f, float(kW), float(kH),
                               "#111214", 1.f, spec.durationFrames));
    Json shadow = shapeRect("focus_shadow", 96.f, 70.f, 1748.f, 960.f,
                            "#000000", 0.36f, spec.durationFrames, Json::array(), -1.f);
    addEffects(shadow, Json::array({effectBlur(26.f)}));
    layers.push_back(std::move(shadow));
    Json paper = shapeRect("focus_paper", 86.f, 60.f, 1748.f, 960.f,
                           kPaper, 1.f, spec.durationFrames);
    addEffects(paper, Json::array({effectNoise(spec.grain, 401),
                                   effectVignette(spec.vignette * 0.5f)}));
    layers.push_back(std::move(paper));

    if (!spec.title.empty()) {
        layers.push_back(textAt("focus_title", spec.title, spec.textLeft,
                                std::max(100.f, spec.textTop - 84.f), 44.f,
                                kInterBold, kInk, spec.durationFrames));
    }

    // Context: every line carries a whole-run blur animator, so the document
    // stays legible in structure while no context word competes with the
    // selection.
    for (std::size_t i = 0; i < layout.lines.size(); ++i) {
        Json line = textAt("focus_context_" + std::to_string(i), layout.lines[i].text,
                           layout.lines[i].x, layout.lines[i].top, spec.fontSize,
                           spec.font.c_str(), "#6F6D66", spec.durationFrames);
        line["text_animators"] = Json::array(
            {web::shot::blurAnimator("focus_context_" + std::to_string(i), 5.5f,
                                     spec.durationFrames)});
        layers.push_back(std::move(line));
    }

    for (std::size_t h = 0; h < spec.highlights.size(); ++h) {
        const EvidenceHighlightRange& highlight = spec.highlights[h];
        const auto segments = segmentsFor(layout, highlight.byteStart, highlight.byteEnd);
        for (std::size_t i = 0; i < segments.size(); ++i) {
            const WebTextSegment& segment = segments[i];
            const auto& line = layout.lines.at(segment.lineIndex);
            const std::string chunk = layout.source.substr(segment.sourceBegin,
                                                           segment.sourceEnd - segment.sourceBegin);
            const std::string id = std::to_string(h) + "_" + std::to_string(i);
            // Cover the blurred line box, not just the glyph advance: the
            // clean patch must erase the blur fringe above ascenders and
            // below descenders without touching neighbouring lines.
            layers.push_back(shapeRect("focus_clear_" + id, segment.x - 10.f,
                                       segment.y - 8.f, segment.width + 20.f,
                                       segment.height + 16.f, kPaper, 0.99f,
                                       spec.durationFrames, Json::array(), -1.f));
            Json sharp = textAt("focus_selected_" + id, chunk, segment.x, line.top,
                                spec.fontSize, spec.font.c_str(), "#12110F",
                                spec.durationFrames);
            liftTextZ(sharp, -2.f);
            layers.push_back(std::move(sharp));
            Json underline = shapeRect("focus_underline_" + id, segment.x,
                                       line.top + line.lineHeight + 2.f,
                                       segment.width, 4.f, highlight.color,
                                       std::min(1.f, highlight.opacity + 0.25f),
                                       spec.durationFrames,
                                       web::shot::sweepTracks(
                                           segment.width,
                                           highlight.startFrame + static_cast<int>(i) * 6,
                                           highlight.revealFrames),
                                       -3.f);
            addEffects(underline, Json::array({effectGlow(9.f, 0.35f, highlight.color)}));
            layers.push_back(std::move(underline));
        }
    }

    if (!spec.source.empty()) {
        layers.push_back(textAt("focus_source", spec.source, spec.textLeft, 960.f,
                                18.f, kInterMedium, kMuted, spec.durationFrames));
    }
    return finishPlan(spec, std::move(layers));
}

std::string initialsOf(const std::string& value) {
    std::string out;
    bool newWord = true;
    for (unsigned char c : value) {
        if (std::isalnum(c) != 0) {
            if (newWord) {
                out.push_back(static_cast<char>(std::toupper(c)));
                newWord = false;
                if (out.size() == 2) break;
            }
        } else {
            newWord = true;
        }
    }
    return out.empty() ? std::string("EV") : out;
}

Json buildUiTypewriter(const EvidenceSpec& spec, const web::TextShaper& shape) {
    (void) shape;
    const std::string& text = spec.message;
    const float left = 336.f;
    const float top = 448.f;
    const int length = static_cast<int>(text.size());
    const int typeEnd = spec.typeStartFrame + (length - 1) * spec.typeFrameStep;

    Json layers = Json::array();
    layers.push_back(shapeRect("ui_backdrop", 0.f, 0.f, float(kW), float(kH),
                               "#0B0E13", 1.f, spec.durationFrames));
    Json halo = shapeRect("ui_halo", 260.f, 140.f, 1400.f, 820.f,
                          "#1D4ED8", 0.18f, spec.durationFrames, Json::array(), 1.f);
    addEffects(halo, Json::array({effectBlur(90.f)}));
    layers.push_back(std::move(halo));

    Json shadow = shapeRect("ui_window_shadow", 286.f, 216.f, 1348.f, 680.f,
                            "#000000", 0.55f, spec.durationFrames, Json::array(), 2.f);
    addEffects(shadow, Json::array({effectBlur(32.f)}));
    layers.push_back(std::move(shadow));
    layers.push_back(shapeRect("ui_window", 272.f, 202.f, 1348.f, 680.f,
                               "#0F141B", 1.f, spec.durationFrames, Json::array(),
                               3.f, "normal", 12.f));
    layers.push_back(shapeRect("ui_titlebar", 272.f, 202.f, 1348.f, 58.f,
                               "#1A212B", 1.f, spec.durationFrames, Json::array(),
                               4.f, "normal", 12.f));
    layers.push_back(shapeRect("ui_titlebar_rule", 272.f, 259.f, 1348.f, 1.f,
                               "#2A3441", 1.f, spec.durationFrames, Json::array(), 4.f));
    layers.push_back(web::shot::ellipse("ui_dot_red", 300.f, 222.f, 13.f, 13.f,
                                        "#ED6A5E", 1.f, spec.durationFrames));
    layers.push_back(web::shot::ellipse("ui_dot_amber", 324.f, 222.f, 13.f, 13.f,
                                        "#F4BF4F", 1.f, spec.durationFrames));
    layers.push_back(web::shot::ellipse("ui_dot_green", 348.f, 222.f, 13.f, 13.f,
                                        "#61C554", 1.f, spec.durationFrames));
    layers.push_back(textAt("ui_window_title", spec.windowTitle, 946.f, 218.f,
                            19.f, kInterMedium, "#A8B3C1", spec.durationFrames, "ma"));
    layers.push_back(textAt("ui_prompt", "> QUERY  //  ARCHIVE", left, 356.f,
                            18.f, kInterMedium, "#5E7A96", spec.durationFrames));

    for (int i = 1; i <= length; ++i) {
        const int start = spec.typeStartFrame + (i - 1) * spec.typeFrameStep;
        const int duration = i == length ? spec.durationFrames - start : 1;
        Json prefix = textAt("ui_typed_" + std::to_string(i),
                             text.substr(0, static_cast<std::size_t>(i)),
                             left, top, spec.typeSize, spec.uiFont.c_str(),
                             "#E8EDF2", duration);
        prefix["start_frame"] = start;
        prefix["duration_frames"] = duration;
        liftTextZ(prefix, -1.f);
        layers.push_back(std::move(prefix));
    }

    Json cursor = shapeRect("ui_cursor", left + 1.f, top + 3.f, 3.f,
                            spec.typeSize * 1.18f, "#7CD1FF", 1.f,
                            spec.durationFrames, Json::array(), -2.f);
    Json positionKeys = Json::array();
    if (spec.typeStartFrame > 1)
        positionKeys.push_back(Json{{"frame", spec.typeStartFrame - 1}, {"value", 0.0}});
    for (int i = 1; i <= length; ++i) {
        const std::string prefix = text.substr(0, static_cast<std::size_t>(i));
        const float width = web::shot::measuredTextWidth(prefix, spec.typeSize,
                                                          spec.uiFont);
        positionKeys.push_back(Json{{"frame", spec.typeStartFrame + (i - 1) * spec.typeFrameStep},
                                    {"value", width}});
    }
    Json tracks = Json::array();
    tracks.push_back(Json{{"property", "position_x"}, {"easing", "linear"},
                          {"keyframes", std::move(positionKeys)}});
    Json opacityKeys = Json::array();
    opacityKeys.push_back(Json{{"frame", 0}, {"value", 1.0}});
    if (typeEnd < spec.durationFrames) {
        int frame = typeEnd;
        int step = 0;
        while (frame < spec.durationFrames - 1 && step < 4) {
            opacityKeys.push_back(Json{{"frame", frame}, {"value", 1.0}});
            opacityKeys.push_back(Json{{"frame", std::min(spec.durationFrames - 1, frame + 9)},
                                       {"value", 0.15}});
            frame += 18;
            ++step;
        }
    }
    tracks.push_back(Json{{"property", "opacity"}, {"easing", "linear"},
                          {"keyframes", std::move(opacityKeys)}});
    cursor["animation"] = Json{{"tracks", std::move(tracks)}};
    layers.push_back(std::move(cursor));

    layers.push_back(textAt("ui_status", "SOURCE VERIFIED  //  FRAME-PER-CHARACTER REVEAL",
                            336.f, 806.f, 15.f, kInterMedium, "#53657A",
                            spec.durationFrames));

    return finishPlan(spec, std::move(layers));
}

Json buildSocialEvidence(const EvidenceSpec& spec, const web::TextShaper& shape) {
    const float cardX = 340.f, cardY = 220.f, cardW = 1240.f, cardH = 640.f;

    Json layers = Json::array();
    layers.push_back(shapeRect("social_backdrop", 0.f, 0.f, float(kW), float(kH),
                               "#08090C", 1.f, spec.durationFrames));
    if (!spec.backgroundImage.empty()) {
        Json plate = web::shot::image("social_plate", spec.backgroundImage, 0.f, 0.f,
                                      float(kW), float(kH), spec.durationFrames);
        addEffects(plate, Json::array({effectBlur(spec.backgroundBlur),
                                       effectNoise(spec.grain, 511),
                                       effectVignette(spec.vignette)}));
        layers.push_back(std::move(plate));
    }
    layers.push_back(shapeRect("social_darken", 0.f, 0.f, float(kW), float(kH),
                               "#05060A", 0.62f, spec.durationFrames));

    Json glow = shapeRect("social_ambient_glow", 260.f, 120.f, 1400.f, 840.f,
                          spec.accentColor, 0.16f, spec.durationFrames, Json::array(), 1.f);
    addEffects(glow, Json::array({effectBlur(110.f)}));
    layers.push_back(std::move(glow));

    Json shadow = shapeRect("social_card_shadow", cardX + 14.f, cardY + 20.f,
                            cardW, cardH, "#000000", 0.55f, spec.durationFrames,
                            Json::array(), 2.f);
    addEffects(shadow, Json::array({effectBlur(30.f)}));
    layers.push_back(std::move(shadow));
    layers.push_back(shapeRect("social_card", cardX, cardY, cardW, cardH,
                               "#313338", 1.f, spec.durationFrames, Json::array(),
                               3.f, "normal", 16.f));
    layers.push_back(shapeRect("social_accent_bar", cardX, cardY, 8.f, cardH,
                               spec.accentColor, 1.f, spec.durationFrames,
                               Json::array(), -0.5f, "normal", 4.f));

    const float avatarX = cardX + 56.f, avatarY = cardY + 64.f, avatar = 96.f;
    layers.push_back(web::shot::ellipse("social_avatar", avatarX, avatarY, avatar, avatar,
                                        spec.avatarColor, 1.f, spec.durationFrames));
    layers.push_back(textAt("social_avatar_initials", initialsOf(spec.author),
                            avatarX + avatar * 0.5f, avatarY + avatar * 0.5f - 20.f,
                            34.f, kInterBold, "#FFFFFF", spec.durationFrames, "ma"));

    layers.push_back(textAt("social_author", spec.author, cardX + 184.f,
                            cardY + 72.f, 31.f, kInterBold, "#F2F3F5",
                            spec.durationFrames));
    layers.push_back(textAt("social_meta", spec.handle + "   ·   " + spec.timestamp,
                            cardX + 184.f, cardY + 116.f, 17.f, kInterMedium,
                            "#A3A6AA", spec.durationFrames));

    layers.push_back(shapeRect("social_chip", cardX + cardW - 214.f, cardY + 72.f,
                               158.f, 36.f, spec.accentColor, 0.92f,
                               spec.durationFrames, Json::array(), -0.5f, "normal", 18.f));
    layers.push_back(textAt("social_chip_text", "EVIDENCE", cardX + cardW - 135.f,
                            cardY + 80.f, 15.f, kInterBold, "#FFFFFF",
                            spec.durationFrames, "ma"));

    layers.push_back(shapeRect("social_divider", cardX + 56.f, cardY + 178.f,
                               cardW - 112.f, 1.f, "#45474C", 1.f, spec.durationFrames));

    const float messageLeft = cardX + 64.f;
    const float messageTop = cardY + 212.f;
    const WebTextLayout message = layoutDocument(spec.message, messageLeft, messageTop,
                                                 cardW - 128.f, spec.font, 31.f, 1.45f,
                                                 shape);
    if (message.height > cardH - 250.f)
        throw std::invalid_argument("documentary evidence: social message does not fit the card");

    std::vector<EvidenceHighlightRange> highlights = spec.highlights;
    if (highlights.empty() && !spec.quote.empty()) {
        const std::size_t at = spec.message.find(spec.quote);
        if (at != std::string::npos) {
            highlights.push_back({at, at + spec.quote.size(), spec.accentColor, 40, 26, 0.55f});
        }
    }
    for (std::size_t h = 0; h < highlights.size(); ++h) {
        const EvidenceHighlightRange& highlight = highlights[h];
        const auto segments = segmentsFor(message, highlight.byteStart, highlight.byteEnd);
        for (std::size_t i = 0; i < segments.size(); ++i) {
            Json marker = markerLayer("social_marker_" + std::to_string(h) + "_" +
                                          std::to_string(i),
                                      segments[i], highlight.color,
                                      std::max(0.42f, highlight.opacity),
                                      highlight.startFrame + static_cast<int>(i) * 8,
                                      highlight.revealFrames, spec.durationFrames, -0.5f);
            addEffects(marker, Json::array({effectGlow(12.f, 0.34f, highlight.color)}));
            layers.push_back(std::move(marker));
        }
    }
    for (std::size_t i = 0; i < message.lines.size(); ++i) {
        Json line = textAt("social_message_" + std::to_string(i), message.lines[i].text,
                           message.lines[i].x, message.lines[i].top, 31.f,
                           spec.font.c_str(), "#DBDEE1", spec.durationFrames);
        liftTextZ(line, -1.f);
        layers.push_back(std::move(line));
    }

    layers.push_back(textAt("social_footer", "DISCORD  ·  #evidence-archive",
                            cardX + 64.f, cardY + cardH - 54.f, 16.f,
                            kInterMedium, "#8E9297", spec.durationFrames));
    return finishPlan(spec, std::move(layers));
}

} // namespace

const char* recipeName(EvidenceRecipe recipe) {
    switch (recipe) {
        case EvidenceRecipe::DocumentHighlight: return "document_highlight";
        case EvidenceRecipe::CinematicQuote: return "cinematic_quote";
        case EvidenceRecipe::EvidenceExtraction: return "evidence_extraction";
        case EvidenceRecipe::SelectiveFocus: return "selective_focus";
        case EvidenceRecipe::UiTypewriter: return "ui_typewriter";
        case EvidenceRecipe::SocialEvidence: return "social_evidence";
    }
    throw std::invalid_argument("documentary evidence: unknown recipe");
}

void EvidenceSpec::validate() const {
    if (fps != 30) throw std::invalid_argument("documentary evidence: fps must be 30");
    if (durationFrames < 30 || durationFrames > 300)
        throw std::invalid_argument("documentary evidence: duration must be in [30, 300] frames");
    if (font.empty() || !std::isfinite(fontSize) || fontSize <= 0.f ||
        !std::isfinite(textWidth) || textWidth <= 0.f ||
        !std::isfinite(textLeft) || !std::isfinite(textTop) ||
        !std::isfinite(lineSpacing) || lineSpacing <= 0.f)
        throw std::invalid_argument("documentary evidence: text metrics are invalid");
    if (!std::isfinite(grain) || grain < 0.f || grain > 0.1f ||
        !std::isfinite(vignette) || vignette < 0.f || vignette > 1.f)
        throw std::invalid_argument("documentary evidence: optical settings are out of range");
    if (!std::isfinite(camera.amount) || camera.amount < 0.f || camera.amount > 600.f)
        throw std::invalid_argument("documentary evidence: camera amount is invalid");

    requireColor(accentColor, "accentColor");
    requireColor(avatarColor, "avatarColor");

    std::string source;
    switch (recipe) {
        case EvidenceRecipe::DocumentHighlight:
        case EvidenceRecipe::SelectiveFocus:
        case EvidenceRecipe::EvidenceExtraction:
            source = body;
            break;
        case EvidenceRecipe::CinematicQuote:
            if (quote.empty())
                throw std::invalid_argument("documentary evidence: quote is empty");
            source = body;
            break;
        case EvidenceRecipe::UiTypewriter:
            if (message.empty())
                throw std::invalid_argument("documentary evidence: typewriter message is empty");
            if (message.find('\n') != std::string::npos)
                throw std::invalid_argument("documentary evidence: typewriter needs a single line");
            if (message.size() > 96)
                throw std::invalid_argument("documentary evidence: typewriter message is too long");
            if (std::any_of(message.begin(), message.end(),
                            [](unsigned char c) { return c >= 0x80U; }))
                throw std::invalid_argument("documentary evidence: typewriter message must be ASCII");
            if (typeStartFrame < 0 || typeFrameStep < 1 ||
                typeStartFrame + static_cast<int>(message.size()) * typeFrameStep >=
                    durationFrames)
                throw std::invalid_argument("documentary evidence: typewriter timing does not fit");
            source = message;
            break;
        case EvidenceRecipe::SocialEvidence:
            if (message.empty())
                throw std::invalid_argument("documentary evidence: social message is empty");
            source = message;
            break;
    }

    if ((recipe == EvidenceRecipe::DocumentHighlight ||
         recipe == EvidenceRecipe::SelectiveFocus ||
         recipe == EvidenceRecipe::EvidenceExtraction ||
         recipe == EvidenceRecipe::SocialEvidence) && source.empty())
        throw std::invalid_argument("documentary evidence: document body is empty");

    if ((recipe == EvidenceRecipe::DocumentHighlight ||
         recipe == EvidenceRecipe::SelectiveFocus) &&
        highlights.empty() && quote.empty())
        throw std::invalid_argument("documentary evidence: a callout range is required");
    if (!quote.empty() && recipe != EvidenceRecipe::CinematicQuote &&
        recipe != EvidenceRecipe::UiTypewriter &&
        source.find(quote) == std::string::npos)
        throw std::invalid_argument("documentary evidence: quote is not in the source text");

    for (const EvidenceHighlightRange& highlight : highlights) {
        if (highlight.byteStart >= highlight.byteEnd || highlight.byteEnd > source.size() ||
            highlight.startFrame < 0 || highlight.revealFrames < 1 ||
            highlight.startFrame + highlight.revealFrames >= durationFrames ||
            !std::isfinite(highlight.opacity) || highlight.opacity < 0.f ||
            highlight.opacity > 1.f)
            throw std::invalid_argument("documentary evidence: highlight range or timing is invalid");
        requireColor(highlight.color, "highlight color");
    }

    if (recipe == EvidenceRecipe::EvidenceExtraction && highlights.empty()) {
        if (quote.empty() || body.find(quote) == std::string::npos)
            throw std::invalid_argument("documentary evidence: extraction quote is not in the body");
    }
    if (recipe == EvidenceRecipe::SocialEvidence && highlights.empty() && !quote.empty() &&
        message.find(quote) == std::string::npos)
        throw std::invalid_argument("documentary evidence: social quote is not in the message");
}

std::string EvidenceSpec::planName() const {
    return std::string("documentary_evidence_") + recipeName(recipe) + "_v1";
}

nlohmann::json evidenceCameraSamples(const EvidenceCameraSpec& camera,
                                     int durationFrames, int fps, int width, int height) {
    if (durationFrames <= 0 || fps <= 0 || width <= 0 || height <= 0)
        throw std::invalid_argument("documentary evidence: invalid camera timeline");
    if (!std::isfinite(camera.amount) || camera.amount < 0.f)
        throw std::invalid_argument("documentary evidence: camera amount must be finite and non-negative");

    double zoomFrom = 1.0, zoomTo = 1.0;
    double cxFrom = 0.5, cyFrom = 0.5, cxTo = 0.5, cyTo = 0.5;

    switch (camera.move) {
        case EvidenceCameraMove::Hold:
            break;
        case EvidenceCameraMove::PushIn:
            zoomTo = 1.0 + std::clamp<double>(camera.amount, 0.0, 0.2);
            break;
        case EvidenceCameraMove::PanRight:
            cxTo = 0.5 + std::clamp<double>(camera.amount, 0.0, 600.0) / double(width);
            zoomTo = 1.015;
            break;
        case EvidenceCameraMove::PanLeft:
            cxTo = 0.5 - std::clamp<double>(camera.amount, 0.0, 600.0) / double(width);
            zoomTo = 1.015;
            break;
        case EvidenceCameraMove::Drift:
            zoomTo = 1.025;
            cxTo = 0.504;
            cyTo = 0.497;
            break;
    }

    Json samples = web::shot::cameraSamples(durationFrames, zoomFrom, cxFrom, cyFrom,
                                            zoomTo, cxTo, cyTo);
    // RenderPlan v3 only accepts enabled / focus_distance / max_blur /
    // highlight_gain inside dof; the authored aperture is the camera-level
    // f_stop. Replace the generic helper's block instead of extending it.
    for (Json& sample : samples) {
        Json& cameraJson = sample["camera"];
        // The perspective renderer ignores CameraPlan.zoom; a zoom authored by
        // the web-shot helper must become a real dolly. Keep the optical zoom
        // neutral and move the camera along -z so the projection actually
        // changes while DOF focus follows the new distance to the z=0 plane.
        const double authoredZoom = std::clamp(cameraJson.value("zoom", 1.0), 0.01, 100.0);
        const double dollyZ = -double(kCameraBaseDistance) / authoredZoom;
        cameraJson["position"][2] = dollyZ;
        cameraJson["zoom"] = 1.0;
        const float focusDistance = static_cast<float>(-dollyZ);
        cameraJson["dof"] = Json{{"enabled", camera.depthOfField},
                                  {"focus_distance", focusDistance},
                                  {"max_blur", camera.depthOfField ? 12.f : 0.f}};
        if (camera.depthOfField) {
            cameraJson["dof"]["highlight_gain"] = 0.15f;
            cameraJson["f_stop"] = 2.8f;
        } else {
            cameraJson.erase("f_stop");
        }
    }
    return samples;
}

nlohmann::json buildEvidencePlan(const EvidenceSpec& spec, const web::TextShaper& shape) {
    if (!shape) throw std::invalid_argument("documentary evidence: a text shaper is required");
    spec.validate();
    try {
        switch (spec.recipe) {
            case EvidenceRecipe::DocumentHighlight:
                return buildDocumentHighlight(spec, shape);
            case EvidenceRecipe::CinematicQuote:
                return buildCinematicQuote(spec, shape);
            case EvidenceRecipe::EvidenceExtraction:
                return buildEvidenceExtraction(spec, shape);
            case EvidenceRecipe::SelectiveFocus:
                return buildSelectiveFocus(spec, shape);
            case EvidenceRecipe::UiTypewriter:
                return buildUiTypewriter(spec, shape);
            case EvidenceRecipe::SocialEvidence:
                return buildSocialEvidence(spec, shape);
        }
    } catch (const std::invalid_argument& error) {
        throw std::invalid_argument(std::string("documentary evidence (") +
                                    recipeName(spec.recipe) + "): " + error.what());
    }
    throw std::invalid_argument("documentary evidence: unknown recipe");
}

} // namespace chronontemplate::documentary_evidence
