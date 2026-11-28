#include "chronontemplate/web/DocumentEvidencePack.hpp"

#include "chronontemplate/core/NativePrimitives.hpp"
#include "chronontemplate/elements/HighlightingV2.hpp"
#include "chronontemplate/web/WebFontMeasure.hpp"
#include "chronontemplate/web/WebShotJson.hpp"

#include "chrononmotion/motion/CameraRig.hpp"
#include "chrononmotion/motion/Presets.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace chronontemplate::web {
namespace {
using Json = nlohmann::json;
using Point = native::Paths::Point;
constexpr int kW = 1920, kH = 1080, kFps = 30;
constexpr const char* kInter = "ChrononTemplate/assets/fonts/Inter-Regular.ttf";
constexpr const char* kInterBold = "ChrononTemplate/assets/fonts/Inter-Bold.ttf";
constexpr const char* kSerif = "ChrononTemplate/assets/fonts/PlayfairDisplay.ttf";

struct BodyLine { std::string text; std::size_t begin{}, end{}; float y{}; };

Json color(const std::string& hex, float alpha = 1.f) {
    if (hex.size() != 7 || hex.front() != '#') throw std::invalid_argument("color must be #RRGGBB");
    const auto v = std::stoul(hex.substr(1), nullptr, 16);
    return Json::array({((v >> 16) & 255) / 255.0, ((v >> 8) & 255) / 255.0,
                        (v & 255) / 255.0, alpha});
}

Json rect(const std::string& id, float x, float y, float w, float h,
          const std::string& fill, float alpha, int frames, bool screen = false) {
    Json layer{{"id", id}, {"type", "shape"}, {"enable_3d", !screen},
               {"size", {w, h}}, {"position", {x + w * .5f, y + h * .5f, 0.f}},
               {"start_frame", 0}, {"duration_frames", frames},
               {"shape", {{"type", "rect"}, {"fill", color(fill, alpha)}}}};
    if (screen) { layer["screen_space"] = true; layer["position"] = {0.f, 0.f}; }
    return layer;
}

Json textLayer(const std::string& id, const std::string& text, float x, float y,
               float size, const char* font, const std::string& fill, int frames) {
    Json layer = chronontemplate::web::shot::textLayer(id, text, x, y, size, font, fill, frames);
    layer["enable_3d"] = true;
    const float run = shot::measuredTextWidth(text, size, font);
    const float height = layer["size"][1].get<float>();
    // 3D text positions pass through unchanged in the RenderPlan compiler,
    // so convert canvas pixels to the centered 2.5D world used by the camera.
    layer["position"] = {x + run * .5f - float(kW) * .5f,
                         float(kH) * .5f - (y + height * .5f), -.2f};
    return layer;
}

float measure(const std::string& text, float size, const char* font) {
    return std::max(0.f, shot::measuredTextWidth(text, size, font));
}

std::vector<BodyLine> wrapBody(const std::string& body, float size, const char* font,
                               float maxWidth, float firstY) {
    std::vector<BodyLine> lines;
    std::size_t para = 0;
    float y = firstY;
    while (para <= body.size()) {
        const std::size_t nl = body.find('\n', para);
        const std::size_t paraEnd = nl == std::string::npos ? body.size() : nl;
        std::size_t start = para;
        while (start < paraEnd) {
            while (start < paraEnd && body[start] == ' ') ++start;
            std::size_t end = start;
            std::size_t lastFit = start;
            while (end < paraEnd) {
                const std::size_t space = body.find(' ', end);
                const std::size_t wordEnd = std::min(space == std::string::npos ? paraEnd : space, paraEnd);
                const std::string candidate = body.substr(start, wordEnd - start);
                if (measure(candidate, size, font) > maxWidth && lastFit > start) break;
                if (measure(candidate, size, font) > maxWidth) { lastFit = wordEnd; break; }
                lastFit = wordEnd;
                end = wordEnd;
                if (end >= paraEnd) break;
                end = body.find_first_not_of(' ', end);
                if (end == std::string::npos || end >= paraEnd) break;
            }
            if (lastFit <= start) lastFit = paraEnd;
            const std::size_t visibleEnd = lastFit;
            if (visibleEnd > start) {
                lines.push_back({body.substr(start, visibleEnd - start), start, visibleEnd, y});
            y += size * 1.62f;
            }
            start = visibleEnd;
            while (start < paraEnd && body[start] == ' ') ++start;
        }
        if (nl == std::string::npos) break;
        para = nl + 1;
        if (para < body.size() && body[para] == '\n') { y += size * .78f; ++para; }
    }
    return lines;
}

Json roughMarker(const std::string& id, float x, float y, float width, float height,
                 const std::string& hex, float opacity, bool rough,
                 int start, int reveal, int frames, unsigned seed) {
    native::HighlightStyle style = native::highlightingStyle(rough ? "marker_rough" : "marker_soft");
    style.color = hex;
    style.opacity = opacity;
    style.width = height;
    Json layer = shot::rect(id, x, y - height * .5f, width, height, style.color,
                            style.opacity, shot::sweepTracks(width, start, reveal), frames);
    if (style.rough) layer["effects"] = Json::array({
        Json{{"type", "roughen_edges"}, {"amount", 2.2f}, {"scale", 10.f},
             {"complexity", 2}, {"seed", seed}}});
    layer["blend_mode"] = "normal";
    return layer;
}

Json effectStack(const DocumentEvidenceSpec& spec, unsigned seed) {
    Json effects = Json::array({
        Json{{"type", "noise"}, {"amount", spec.grain}, {"seed", seed}, {"size", 1.f}, {"animated", false}},
        Json{{"type", "chromatic_aberration"}, {"red_offset", .2f}, {"blue_offset", -.2f}},
        Json{{"type", "vignette"}, {"amount", spec.vignette}, {"radius", .58f}, {"softness", .72f}}});
    if (spec.scanlines) effects.push_back(Json{{"type", "scanlines"}, {"spacing_px", 2.5f},
                                               {"amount", .025f}, {"phase", 0.f}});
    return effects;
}

Json cameraPlan(const DocumentEvidenceSpec& spec, bool macro) {
    const float cameraDistance = spec.cameraDistance;
    chrononmotion::motion::CameraRig rig(1, spec.fovDegrees, float(kW) / kH, 1.f, 10000.f);
    constexpr float degToRad = 0.01745329251994329577f;
    const float yaw = (macro || spec.orbitCamera) ? spec.tiltYDegrees * degToRad : 0.f;
    const float pitch = (macro || spec.orbitCamera) ? spec.tiltXDegrees * degToRad : 0.f;
    // CameraRig uses Motion's -Z-forward convention; RenderPlan lowering
    // reflects Z so Chronon3D receives its documented negative-Z camera pose.
    rig.setPosition({-cameraDistance * std::sin(yaw) * std::cos(pitch),
                     cameraDistance * std::sin(pitch),
                     cameraDistance * std::cos(yaw) * std::cos(pitch)});
    rig.setTarget({0.f, 0.f, 0.f});
    if (macro || spec.orbitCamera) rig.setRoll(spec.rollDegrees * degToRad);
    if (std::abs(spec.cameraOrbitYawDegrees) > .001f || std::abs(spec.cameraOrbitPitchDegrees) > .001f) {
        chrononmotion::motion::presets::cameraOrbit(
            rig, 0, spec.durationFrames - 1,
            spec.cameraOrbitYawDegrees * degToRad,
            spec.cameraOrbitPitchDegrees * degToRad, float(spec.fps));
    } else if (std::abs(spec.cameraPanX) > .001f || std::abs(spec.cameraPanY) > .001f) {
        chrononmotion::motion::presets::cameraPan(
            rig, 0, spec.durationFrames - 1,
            {spec.cameraPanX, spec.cameraPanY}, float(spec.fps));
    } else if (std::abs(spec.cameraPush) > .001f) {
        const float dolly = std::abs(std::clamp(spec.cameraPush, -.2f, .2f)) * cameraDistance;
        if (spec.cameraPush > 0.f)
            chrononmotion::motion::presets::cameraPush(rig, 0, spec.durationFrames - 1, dolly, float(spec.fps));
        else
            chrononmotion::motion::presets::cameraPull(rig, 0, spec.durationFrames - 1, dolly, float(spec.fps));
    }
    Json samples = native::Camera::samples(rig, float(spec.fps), spec.durationFrames);
    for (Json& sample : samples) {
        const auto& position = sample["camera"]["position"];
        const float px = position[0].get<float>();
        const float py = position[1].get<float>();
        const float pz = position[2].get<float>();
        const float focus = std::sqrt(px * px + py * py + pz * pz);
        sample["camera"]["dof"] = {{"enabled", spec.depthOfField}, {"focus_distance", focus},
                                     {"max_blur", macro ? 28.f : 18.f}, {"highlight_gain", .2f}};
        if (spec.depthOfField) sample["camera"]["f_stop"] = 2.5f;
    }
    return Json{{"camera", samples.front().at("camera")}, {"camera_samples", std::move(samples)}};
}

} // namespace

void DocumentEvidenceSpec::validate() const {
    if (fps != kFps) throw std::invalid_argument("DocumentEvidencePack fps must be 30");
    if (durationFrames < 30 || durationFrames > 300) throw std::invalid_argument("durationFrames must be in [30,300]");
    if (title.empty() && body.empty() && sourceImage.empty()) throw std::invalid_argument("document content is empty");
    if (grain < 0.f || grain > .1f || vignette < 0.f || vignette > 1.f ||
        cameraPush < -.2f || cameraPush > .2f || cameraDistance < 250.f || cameraDistance > 10000.f)
        throw std::invalid_argument("document optical settings are out of range");
    for (const auto& h : highlights) {
        if (h.byteStart >= h.byteEnd || h.byteEnd > body.size() || h.startFrame < 0 ||
            h.revealFrames < 1 || h.startFrame + h.revealFrames >= durationFrames ||
            h.opacity < 0.f || h.opacity > 1.f)
            throw std::invalid_argument("document highlight range or timing is invalid");
    }
}

std::string DocumentEvidenceSpec::planName() const {
    const std::string base = recipe == DocumentEvidenceRecipe::CinematicMacro
        ? "document_evidence_cinematic_macro_v1" : "document_evidence_marker_highlight_v1";
    return base + variantSuffix;
}

nlohmann::json buildDocumentEvidencePlan(const DocumentEvidenceSpec& spec) {
    spec.validate();
    const bool macro = spec.recipe == DocumentEvidenceRecipe::CinematicMacro;
    const bool camera3d = macro || spec.orbitCamera;
    const float textSize = macro ? 31.f : 29.f;
    const char* bodyFont = macro ? kSerif : kInter;
    const float left = macro ? 230.f : 260.f;
    const float maxWidth = macro ? 1420.f : 1400.f;
    const float bodyY = spec.title.empty() ? 325.f : 392.f;
    const float pageW = camera3d ? (macro ? 20000.f : 3400.f) : float(kW);
    const float pageH = camera3d ? (macro ? 14000.f : 2600.f) : float(kH);
    const float pageX = camera3d ? (float(kW) - pageW) * .5f : 0.f;
    const float pageY = camera3d ? (float(kH) - pageH) * .5f : 0.f;
    Json layers = Json::array();

    Json desk = rect("document_desk", 0.f, 0.f, float(kW), float(kH),
                     macro ? "#E9E8E6" : "#111315", 1.f,
                     spec.durationFrames, true);
    if (macro) desk["effects"] = effectStack(spec, 731);
    layers.push_back(std::move(desk));
    Json paper = rect("document_paper", pageX, pageY, pageW, pageH,
                      macro ? "#E9E8E6" : "#E6E3E1", 1.f, spec.durationFrames, !camera3d);
    if (macro) {
        paper["effects"] = effectStack(spec, 731);
    } else {
        paper["effects"] = Json::array({Json{{"type", "noise"}, {"amount", spec.grain},
                                             {"seed", 2203}, {"size", 1.f}, {"animated", false}},
                                        Json{{"type", "vignette"}, {"amount", spec.vignette},
                                             {"radius", .58f}, {"softness", .72f}}});
    }
    layers.push_back(std::move(paper));

    if (!spec.sourceImage.empty()) {
        layers.push_back(shot::image("document_source", spec.sourceImage, pageX, pageY, pageW, pageH,
                                     spec.durationFrames));
    }

    const auto lines = wrapBody(spec.body, textSize, bodyFont, maxWidth, bodyY);
    if (!macro || !spec.highlights.empty()) {
        for (const DocumentHighlight& h : spec.highlights) {
            for (std::size_t n = 0; n < lines.size(); ++n) {
                const BodyLine& line = lines[n];
                const std::size_t begin = std::max(h.byteStart, line.begin);
                const std::size_t end = std::min(h.byteEnd, line.end);
                if (begin >= end) continue;
                const float prefix = measure(line.text.substr(0, begin - line.begin), textSize, bodyFont);
                const float width = measure(line.text.substr(begin - line.begin, end - begin), textSize, bodyFont);
                layers.push_back(roughMarker("marker_" + std::to_string(n) + "_" + std::to_string(h.startFrame),
                    left + prefix, line.y + textSize * .65f, width + 5.f, textSize * 1.06f,
                    h.color, h.opacity, h.rough, h.startFrame + static_cast<int>(n) * 8,
                    h.revealFrames, spec.durationFrames, 731U + static_cast<unsigned>(n)));
            }
        }
    }

    if (!spec.title.empty()) {
        Json title = textLayer("document_title", spec.title, left, 320.f, 40.f, kInterBold,
                               "#353535", spec.durationFrames);
        if (macro) title["effects"] = Json::array({Json{{"type", "gaussian_blur"}, {"radius", 1.4f}}});
        layers.push_back(std::move(title));
    }
    for (std::size_t i = 0; i < lines.size(); ++i)
        layers.push_back(textLayer("document_body_" + std::to_string(i), lines[i].text,
                                   left, lines[i].y, textSize, bodyFont, "#353535", spec.durationFrames));

    Json camera = camera3d
        ? cameraPlan(spec, macro)
        : Json{{"camera", shot::staticCamera()}, {"camera_samples", nullptr}};
    Json plan = native::TemplateComposition::renderPlan(spec.planName(), kW, kH, spec.fps,
        spec.durationFrames, layers, camera["camera"], camera["camera_samples"],
        {{"path", spec.planName() + ".mp4"}, {"format", "mp4"}, {"codec", "h264"}});
    plan["lighting_rig"] = {{"key_direction", {0.f, 0.f, 1.f}}, {"key_intensity", 0.f},
                            {"key_color", {1.f, 1.f, 1.f, 1.f}}, {"ambient_intensity", 1.f},
                            {"ambient_color", {1.f, 1.f, 1.f, 1.f}}, {"rim_enabled", false}};
    return plan;
}

} // namespace chronontemplate::web
