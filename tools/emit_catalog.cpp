// ChrononTemplate — catalog emitter.
//
// This tool is the producer of the canonical catalog artifact the renderer
// consumes. The data file (`catalog/motion_catalog.v1.json`) owns the motion
// vocabulary, the overlay preset-id vocabulary and the corpus selections; this
// program owns everything that is genuinely C++-owned — the template catalog
// and the composition presets — and it is the only writer of the emitted
// document, so a consumer can never read a half-owned catalog:
//
//   catalog/motion_catalog.v1.json   data      (ids, keyframes, selections)
//   chrononmotion::templates         C++       (TemplateId -> name)
//   chronontemplate::Final3DPreset   C++       (Final3DPreset -> name, glow policy)
//                 │
//                 ▼  emit_catalog
//   chronontemplate_catalog.v1.json  emitted   (consumed by RenderingGen)
//
// Validation is fail-closed: a duplicate id, a malformed keyframe or a
// selection that names an id the catalog no longer defines aborts the emit
// instead of shipping a catalog the renderer would resolve to nothing.
//
// Usage:
//   chronontemplate_emit_catalog [--catalog <in.json>] [--out <out.json>]
//
// With no arguments it reads the checked-in data file and writes the emitted
// document to stdout.

#include <nlohmann/json.hpp>

#include "chrononmotion/templates/Templates.hpp"
#include "chronontemplate/core/Presets.hpp"
#include "chronontemplate/multiple_images/MultiImagePack.hpp"
#include "chronontemplate/backgrounds/ProceduralBackground.hpp"
#include "chronontemplate/elements/HighlightingV2.hpp"
#include "chronontemplate/important_phrases/apple/ApplePhrasePack.hpp"
#include "chronontemplate/entities_with_text/DocumentarySnapshotPack.hpp"
#include "chronontemplate/important_phrases/ImportantPhrasePack.hpp"
#include "chronontemplate/short_phrases/WebPhrasePack.hpp"

#include "MotionCapability.hpp"

#include <cstdint>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

    using json = nlohmann::ordered_json;

    constexpr std::int64_t kSchemaVersion = 1;
    constexpr const char* kSource = "ChrononTemplate";

    json phraseTrack(const chronontemplate::PhraseTrack& track) {
        json keys = json::array();
        for (const auto& key : track.keyframes) {
            keys.push_back({{"frame", key.frame}, {"value", key.value}});
        }
        return {{"property", track.property}, {"keyframes", keys}, {"easing", track.easing}};
    }

    json applePhraseMotions() {
        json rows = json::array();
        for (const auto animation : chronontemplate::applePhraseAnimations()) {
            const auto definition = chronontemplate::definition(animation);
            json tracks = json::array();
            for (const auto& track : definition.tracks) tracks.push_back(phraseTrack(track));
            json animators = json::array();
            for (const auto& animator : definition.textAnimators) {
                std::string shape = "square";
                if (animator.selector.window == "reveal") shape = "square";
                else if (animator.selector.window == "reveal_soft") shape = "smooth";
                else if (animator.selector.window == "band") shape = "square";
                json properties = json::array();
                for (const auto& track : animator.properties) properties.push_back(phraseTrack(track));
                animators.push_back({{"id", definition.id + "_text"},
                                     {"selector", {{"kind", animator.selector.unit},
                                                    {"shape", shape},
                                                    {"order", animator.selector.order},
                                                    {"stagger", animator.selector.window == "full" ? 0 : 1}}},
                                     {"properties", properties}});
            }
            rows.push_back({{"id", definition.id}, {"category", "apple_phrase_v1"},
                            {"targets", json::array({"text", "phrase"})},
                            {"unit", definition.textAnimators.empty() ? "glyph" : definition.textAnimators.front().selector.unit},
                            {"enter", definition.enter}, {"tracks", tracks},
                            {"text_animators", animators}});
        }
        return rows;
    }


    json canonicalTextTrack(const chronontemplate::PhraseTrack& track);

    json webPhraseCatalogMotions() {
        json rows = json::array();
        for (const auto& recipe : chronontemplate::web_phrase::webPhraseRecipes()) {
            const auto& def = recipe.definition;
            json tracks = json::array();
            for (const auto& track : def.tracks) tracks.push_back(phraseTrack(track));
            json animators = json::array();
            for (const auto& animator : def.textAnimators) {
                json properties = json::array();
                for (const auto& track : animator.properties) properties.push_back(canonicalTextTrack(track));
                std::string shape = "square";
                if (animator.selector.window == "reveal_soft") shape = "smooth";
                animators.push_back({{"id", def.id + "_text"},
                                     {"selector", {{"kind", animator.selector.unit},
                                                    {"shape", shape},
                                                    {"order", animator.selector.order},
                                                    {"stagger", animator.selector.window == "full" ? 0 : 1}}},
                                     {"properties", properties}});
            }
            json targets = json::array();
            for (const auto& target : recipe.targets) targets.push_back(target);
            // The web presets are layer motions. A depth/rotation track needs
            // Chronon's camera-backed 3D path even though the projected layer is
            // text: `web_phrase_v1` must not advertise these rows as flat.
            bool requires3d = false;
            for (const auto& track : def.tracks) {
                if (track.property == "position_z" || track.property == "rotation_x" ||
                    track.property == "rotation_y") {
                    requires3d = true;
                    break;
                }
            }
            rows.push_back({{"id", def.id}, {"category", "web_phrase_v1"},
                            {"targets", targets},
                            {"unit", def.textAnimators.empty() ? "layer" : def.textAnimators.front().selector.unit},
                            {"duration_bounds", {{"minimum_frames", 60}, {"maximum_frames", 240}}},
                            {"render_safe", true}, {"requires_3d", requires3d}, {"requires_camera", requires3d},
                            {"enter", def.enter}, {"exit", 15}, {"tracks", tracks},
                            {"text_animators", animators}, {"adaptation_note", def.adaptation_note}});
        }
        return rows;
    }

    /// Canonical phrase rows must use the renderer's native RGBA fill_color,
    /// just like the short-phrase runtime catalog does. The C++ pack authors
    /// the convenient fill_blue/fill_gray/fill_orange scalar mix; project it
    /// once at the catalog boundary so the two artifacts cannot drift.
    json canonicalTextTrack(const chronontemplate::PhraseTrack& track) {
        if (track.property != "fill_blue" && track.property != "fill_gray" &&
            track.property != "fill_orange") {
            return phraseTrack(track);
        }
        double target[4] = {1.0, 1.0, 1.0, 1.0};
        if (track.property == "fill_blue") {
            target[0] = 0.30; target[1] = 0.55; target[2] = 1.00;
        } else if (track.property == "fill_orange") {
            target[0] = 1.00; target[1] = 0.38; target[2] = 0.12;
        } else {
            target[0] = target[1] = target[2] = 0.62;
        }
        json keys = json::array();
        for (const auto& key : track.keyframes) {
            const double mix = std::clamp(static_cast<double>(key.value), 0.0, 1.0);
            json color = json::array();
            for (int channel = 0; channel < 4; ++channel) {
                const double rest = 1.0;
                color.push_back(rest + (target[channel] - rest) * mix);
            }
            keys.push_back({{"frame", key.frame}, {"value", color}});
        }
        return {{"property", "fill_color"}, {"easing", track.easing}, {"keyframes", keys}};
    }

    json documentarySnapshotRecipes() {
        json rows = json::array();
        for (const auto& id : chronontemplate::documentaryRecipeIds()) {
            const bool cameraOnly = id != "doc_title_foreground_photo_pass";
            const bool multiImage = id == "doc_title_photo_stack" ||
                                    id == "doc_title_filmstrip_handoff" ||
                                    id == "doc_archive_crane_reveal";
            rows.push_back({{"id", id}, {"family", "documentary_title_snapshot_v1"},
                            {"requires_camera", true}, {"camera_only", cameraOnly},
                            {"minimum_snapshots", multiImage ? 3 : 1}});
        }
        return rows;
    }

    json documentarySnapshotStyles() {
        json rows = json::array();
        for (const auto& id : chronontemplate::snapshotStyleIds()) {
            rows.push_back({{"id", id}, {"implementation", "image_frame_and_grade"}});
        }
        return rows;
    }


    bool nativePhraseMotion(const json& motion, const std::set<std::string>& candidates) {
        const std::string id = motion.value("id", "");
        if (candidates.find(id) == candidates.end()) return false;
        const std::set<std::string> layerProperties{
            "position", "position_x", "position_y", "scale", "scale_x", "scale_y",
            "rotation", "rotation_x", "rotation_y", "rotation_z", "position_z", "opacity"};
        const std::set<std::string> gpuTextAnimatorProperties{
            "position", "position_x", "position_y", "scale", "scale_x", "scale_y",
            "opacity", "tracking", "fill_color"};
        for (const auto& track : motion.value("tracks", json::array())) {
            if (!layerProperties.contains(track.value("property", ""))) return false;
        }
        const auto recipe = motion.value("image_recipe", json::object());
        for (const auto& component : recipe.value("components", json::array())) {
            if (component.value("type", "") != "shape" ||
                component.value("shape", "") != "rounded_rect" ||
                component.value("placement", "") != "before_image") return false;
            for (const auto& track : component.value("tracks", json::array())) {
                if (!layerProperties.contains(track.value("property", ""))) return false;
            }
        }
        for (const auto& component : motion.value("layer_components", json::array())) {
            if (component.value("type", "") != "shape" ||
                component.value("shape", "") != "rect" ||
                component.value("placement", "") != "before_image") return false;
            for (const auto& track : component.value("tracks", json::array())) {
                if (!layerProperties.contains(track.value("property", ""))) return false;
            }
        }
        for (const auto& animator : motion.value("text_animators", json::array())) {
            const auto selector = animator.value("selector", json::object());
            const std::string unit = selector.value("kind", "glyph");
            const std::string shape = selector.value("shape", "square");
            const std::string order = selector.value("order", "forward");
            if ((unit != "glyph" && unit != "character" && unit != "grapheme" &&
                 unit != "word" && unit != "line") ||
                (shape != "square" && shape != "smooth" && shape != "triangle") ||
                (order != "forward" && order != "reverse" &&
                 order != "from_center" && order != "to_center")) return false;
            for (const auto& track : animator.value("properties", json::array())) {
                if (!gpuTextAnimatorProperties.contains(track.value("property", ""))) return false;
            }
        }
        return true;
    }

    [[noreturn]] void fail(const std::string& message) {
        throw std::runtime_error("emit_catalog: " + message);
    }

    void requireObject(const json& value, const std::string& where) {
        if (!value.is_object()) fail(where + " must be a JSON object");
    }

    void requireArray(const json& value, const std::string& where) {
        if (!value.is_array()) fail(where + " must be a JSON array");
    }

    /// A keyframe is the one structure whose shape a consumer blindly trusts:
    /// `frame` is an integer index and `value` is a number or a string. A
    /// malformed keyframe would surface as a render-time type error, so it is
    /// rejected here instead.
    void validateKeyframe(const json& keyframe, const std::string& where) {
        requireObject(keyframe, where);
        if (!keyframe.contains("frame") || !keyframe["frame"].is_number_integer()) {
            fail(where + " needs an integer `frame`");
        }
        if (!keyframe.contains("value")) fail(where + " needs a `value`");
        const json& value = keyframe["value"];
        if (value.is_array()) {
            if (value.empty() || value.size() > 4) {
                fail(where + " has an array `value` with wrong arity (need 1..4 numbers)");
            }
            for (std::size_t i = 0; i < value.size(); ++i) {
                if (!value[i].is_number()) {
                    fail(where + " has an array `value` whose element " + std::to_string(i) + " is not a number");
                }
            }
            return;
        }
        if (!value.is_number() && !value.is_string() && !value.is_boolean()) {
            fail(where + " has a `value` that is not a number, string or boolean");
        }
    }

    void validateTrack(const json& track, const std::string& where) {
        requireObject(track, where);
        if (!track.contains("property") || !track["property"].is_string() ||
            track["property"].get<std::string>().empty()) {
            fail(where + " needs a non-empty `property`");
        }
        if (!track.contains("keyframes")) fail(where + " needs `keyframes`");
        requireArray(track["keyframes"], where + ".keyframes");
        if (track["keyframes"].size() < 2) fail(where + " needs at least two keyframes");
        for (std::size_t i = 0; i < track["keyframes"].size(); ++i) {
            validateKeyframe(track["keyframes"][i], where + ".keyframes[" + std::to_string(i) + "]");
            const auto frame = track["keyframes"][i]["frame"].get<std::int64_t>();
            if (frame < 0) fail(where + " has a negative keyframe frame");
            if (i == 0 && frame != 0) fail(where + " must start at frame 0");
            if (i > 0) {
                const auto previous = track["keyframes"][i - 1]["frame"].get<std::int64_t>();
                if (frame <= previous) fail(where + " keyframe frames must be strictly increasing");
            }
        }
    }

    /// The two properties whose resting value is 1. A `scale` or `opacity`
    /// entrance track that does not END there is not an entrance, it is a
    /// vanishing act: the compiler treats `tracks` as the entrance and
    /// synthesizes the exit from the resting value, so a track ending at 0 makes
    /// the text disappear as it enters and then reel it back in — which is how
    /// `scale_out` shipped a clip whose text collapsed to nothing at frame 24,
    /// sat clipped at the canvas edge, and popped back at frame 119.
    ///
    /// Every other track in this catalog already follows the convention (all 91
    /// of them end at 1); this gate is what keeps the next one honest. It is
    /// deliberately scoped to `motions[].tracks[]`: those are the layer-level
    /// entrances with the contract above, while `text_animators[].properties[]`
    /// are per-unit dynamics whose resting values are per-property.
    void validateRestingEntrance(const json& track, const std::string& where) {
        const std::string property = track["property"].get<std::string>();
        if (property != "scale" && property != "opacity") return;
        const json& keyframes = track["keyframes"];
        const json& last = keyframes[keyframes.size() - 1]["value"];
        if (!last.is_number() || last.get<double>() != 1.0) {
            fail(where + " (" + property + ") must end at the resting value 1; an entrance that "
                 "scales or fades the text to nothing hides it instead of revealing it");
        }
    }

    /// Validates the motion catalog and returns the set of defined motion ids.
    std::set<std::string> validateMotions(const json& motions) {
        requireArray(motions, "motions");
        if (motions.empty()) fail("motions must not be empty");
        std::set<std::string> ids;
        for (std::size_t i = 0; i < motions.size(); ++i) {
            const json& motion = motions[i];
            const std::string where = "motions[" + std::to_string(i) + "]";
            requireObject(motion, where);
            if (!motion.contains("id") || !motion["id"].is_string() ||
                motion["id"].get<std::string>().empty()) {
                fail(where + " needs a non-empty `id`");
            }
            const std::string id = motion["id"].get<std::string>();
            if (!ids.insert(id).second) fail("duplicate motion id \"" + id + "\"");
            if (!motion.contains("unit") || !motion["unit"].is_string() ||
                motion["unit"].get<std::string>().empty()) {
                fail(where + " (\"" + id + "\") needs a non-empty `unit`");
            }
            if (motion.contains("tracks")) {
                requireArray(motion["tracks"], where + ".tracks");
                for (std::size_t j = 0; j < motion["tracks"].size(); ++j) {
                    const std::string trackWhere = where + ".tracks[" + std::to_string(j) + "]";
                    validateTrack(motion["tracks"][j], trackWhere);
                    validateRestingEntrance(motion["tracks"][j], trackWhere);
                }
            }
            if (motion.contains("text_animators")) {
                requireArray(motion["text_animators"], where + ".text_animators");
                for (std::size_t j = 0; j < motion["text_animators"].size(); ++j) {
                    const std::string animatorWhere =
                        where + ".text_animators[" + std::to_string(j) + "]";
                    const json& animator = motion["text_animators"][j];
                    requireObject(animator, animatorWhere);
                    if (!animator.contains("selector")) {
                        fail(animatorWhere + " needs a `selector`");
                    }
                    if (!animator.contains("properties")) {
                        fail(animatorWhere + " needs `properties`");
                    }
                    requireArray(animator["properties"], animatorWhere + ".properties");
                    for (std::size_t k = 0; k < animator["properties"].size(); ++k) {
                        validateTrack(animator["properties"][k],
                                      animatorWhere + ".properties[" + std::to_string(k) + "]");
                    }
                }
            }
        }
        return ids;
    }

    /// Validates one preset-id list and returns it as a set.
    std::set<std::string> validatePresetIDs(const json& ids, const std::string& where) {
        requireArray(ids, where);
        if (ids.empty()) fail(where + " must not be empty");
        std::set<std::string> out;
        for (std::size_t i = 0; i < ids.size(); ++i) {
            if (!ids[i].is_string() || ids[i].get<std::string>().empty()) {
                fail(where + "[" + std::to_string(i) + "] must be a non-empty string");
            }
            const std::string id = ids[i].get<std::string>();
            if (!out.insert(id).second) fail(where + " repeats \"" + id + "\"");
        }
        return out;
    }

    /// Every id a selection names must still exist in the catalog it selects
    /// from: renaming or deleting a motion without updating its corpus is the
    /// one drift a reader cannot see by looking at either file alone.
    void validateSelections(const json& selections,
                            const std::set<std::string>& motionIDs,
                            const std::set<std::string>& imagePresetIDs) {
        requireObject(selections, "selections");
        for (const char* key : {"tyson_phrase_motions", "matrix_image_overlays", "matrix_phrase_overlays"}) {
            if (!selections.contains(key)) fail(std::string("selections needs \"") + key + "\"");
        }

        const json& phraseMotions = selections["tyson_phrase_motions"];
        requireArray(phraseMotions, "selections.tyson_phrase_motions");
        if (phraseMotions.empty()) fail("selections.tyson_phrase_motions must not be empty");
        for (std::size_t i = 0; i < phraseMotions.size(); ++i) {
            if (!phraseMotions[i].is_string()) {
                fail("selections.tyson_phrase_motions[" + std::to_string(i) + "] must be a string");
            }
            const std::string id = phraseMotions[i].get<std::string>();
            if (motionIDs.find(id) == motionIDs.end()) {
                fail("selections.tyson_phrase_motions names unknown motion \"" + id + "\"");
            }
        }

        const json& imageOverlays = selections["matrix_image_overlays"];
        requireArray(imageOverlays, "selections.matrix_image_overlays");
        if (imageOverlays.empty()) fail("selections.matrix_image_overlays must not be empty");
        for (std::size_t i = 0; i < imageOverlays.size(); ++i) {
            if (!imageOverlays[i].is_string()) {
                fail("selections.matrix_image_overlays[" + std::to_string(i) + "] must be a string");
            }
            const std::string id = imageOverlays[i].get<std::string>();
            if (imagePresetIDs.find(id) == imagePresetIDs.end()) {
                fail("selections.matrix_image_overlays names unknown image preset \"" + id + "\"");
            }
        }

        const json& phraseOverlays = selections["matrix_phrase_overlays"];
        requireArray(phraseOverlays, "selections.matrix_phrase_overlays");
        if (phraseOverlays.empty()) fail("selections.matrix_phrase_overlays must not be empty");
        std::set<std::string> overlayIDs;
        for (std::size_t i = 0; i < phraseOverlays.size(); ++i) {
            const json& row = phraseOverlays[i];
            const std::string where = "selections.matrix_phrase_overlays[" + std::to_string(i) + "]";
            requireObject(row, where);
            if (!row.contains("id") || !row["id"].is_string() || row["id"].get<std::string>().empty()) {
                fail(where + " needs a non-empty `id`");
            }
            if (!overlayIDs.insert(row["id"].get<std::string>()).second) {
                fail(where + " repeats overlay \"" + row["id"].get<std::string>() + "\"");
            }
            if (!row.contains("motion") || !row["motion"].is_string()) {
                fail(where + " needs a `motion`");
            }
            const std::string motion = row["motion"].get<std::string>();
            if (motionIDs.find(motion) == motionIDs.end()) {
                fail(where + " names unknown motion \"" + motion + "\"");
            }
        }
    }

    /// The image-group motions are certified in exactly one place: the C++
    /// pack (`multiImageMotionIds`, at least two choreographies per layout).
    /// The data file owns the keyframe payload, but every certified id must
    /// resolve to an `image_group_v1` motion there, and no `image_group_v1`
    /// motion may exist without C++ certification — otherwise the catalog
    /// would offer a group animation the pack rejects (or the pack would
    /// animate an id the catalog never offers for random group-animation
    /// selection).
    void validateMultiImageGroupMotions(const json& motions) {
        constexpr chronontemplate::MultiImageLayout kLayouts[]{
            chronontemplate::MultiImageLayout::Duo, chronontemplate::MultiImageLayout::Trio,
            chronontemplate::MultiImageLayout::Quad, chronontemplate::MultiImageLayout::Penta};
        std::set<std::string> certified;
        for (const auto layout : kLayouts) {
            const std::vector<std::string> ids = chronontemplate::multiImageMotionIds(layout);
            if (ids.size() < 2) fail("each multi-image layout must certify at least two group motions");
            for (const auto& id : ids) {
                const bool reusable = id.rfind("image_group_", 0) == 0;
                if (!certified.insert(id).second && !reusable)
                    fail("layout-bound group motion \"" + id + "\" is certified twice");
            }
        }
        std::set<std::string> catalogued;
        for (const auto& motion : motions) {
            if (motion.value("category", "") != "image_group_v1") continue;
            const std::string id = motion.value("id", "");
            if (id.empty() || !catalogued.insert(id).second) fail("empty or duplicate image_group_v1 motion \"" + id + "\"");
            if (certified.find(id) == certified.end()) {
                // Count-specific recipes remain readable by old saved plans,
                // but are intentionally absent from the current picker and
                // random-selection inventory.
                if (id.rfind("image_group_", 0) == 0) {
                    fail("reusable image-group motion \"" + id + "\" is not certified by the C++ pack");
                }
            }
        }
        for (const auto& id : certified) {
            if (catalogued.find(id) == catalogued.end()) {
                fail("certified group motion \"" + id + "\" has no image_group_v1 row in the data catalog");
            }
        }
    }

    /// The template list is C++-owned: it is read from the same enum the packs
    /// are built from, so the emitted catalog cannot list a template the module
    /// cannot build.
    json templateCatalog() {
        json out = json::array();
        for (const auto id : chrononmotion::templates::available()) {
            out.push_back(json{{"id", chrononmotion::templates::name(id)},
                               {"name", chrononmotion::templates::name(id)}});
        }
        return out;
    }

    /// The stable wire name of a material kind. Spelled out rather than derived
    /// from the enumerator so that reordering the enum cannot renumber the
    /// artifact a consumer matches on.
    std::string materialKindName(chrononmotion::MaterialKind kind) {
        switch (kind) {
            case chrononmotion::MaterialKind::Unlit: return "unlit";
            case chrononmotion::MaterialKind::Lambert: return "lambert";
            case chrononmotion::MaterialKind::Emissive: return "emissive";
        }
        fail("composition declares an unknown material kind");
    }

    /// The preset list is C++-owned for the same reason as the template list.
    ///
    /// Material facts are emitted for consumers that need to know whether a
    /// composition is emissive; glow rendering itself is handled by Chronon3D's
    /// single simple effect and is not a per-preset quality policy.
    json final3DPresets() {
        json out = json::array();
        for (const auto preset : chronontemplate::final3DPresets()) {
            const chronontemplate::Composition composition = chronontemplate::build(preset);
            out.push_back(json{
                    {"id", chronontemplate::name(preset)},
                    {"name", chronontemplate::name(preset)},
                    {"material", {{"kind", materialKindName(composition.material.kind)},
                                  {"emissive_strength", composition.material.emissiveStrength}}}});
        }
        return out;
    }

    /// The native phrase projection is C++-owned just like the final 3D
    /// presets.  Publishing it here lets the plan emitter consume the exact
    /// font, canvas geometry and white-glow policy without re-authoring them.
    json nativePhraseStyle() {
        const auto style = chronontemplate::nativePhraseStyle();
        json out = json::object();
        out["font"] = style.font;
        out["font_size"] = style.font_size;
        out["box"] = json::array({style.box[0], style.box[1]});
        out["position"] = json::array({style.position[0], style.position[1]});
        out["background"] = json::array({style.background[0], style.background[1],
                                          style.background[2], style.background[3]});
        out["fill"] = style.fill;
        out["stroke"] = json::object({{"color", style.stroke}, {"width", style.stroke_width}});
        out["glow"] = json::object({{"radius", style.glow_radius},
                                     {"intensity", style.glow_intensity},
                                     {"color", style.glow}});
        return out;
    }

    /// The pack/preset rule, enforced at the publish boundary. A pack is a
    /// recipe and a preset is a parameter set over one, so the two published
    /// namespaces must stay disjoint and each must be unique on its own: an id
    /// in both lists is the same overlay described twice, with two timings that
    /// are free to drift. This is the only writer of the artifact, so the gate
    /// belongs here rather than in a consumer's good intentions.
    void validateIDSeparation(const json& packs, const json& presets) {
        std::map<std::string, std::string> owner;
        for (const json& row : packs) {
            const std::string id = row["id"].get<std::string>();
            if (!owner.emplace(id, "pack").second) {
                fail("pack \"" + id + "\" is listed twice");
            }
        }
        for (const json& row : presets) {
            const std::string id = row["id"].get<std::string>();
            const auto inserted = owner.emplace(id, "preset");
            if (!inserted.second) {
                fail("id \"" + id + "\" is published as both a " + inserted.first->second +
                     " and a preset; a pack is the recipe and a preset is a parameter set over one, "
                     "so the same overlay cannot be described twice");
            }
        }
    }

    std::string readFile(const std::string& path) {
        std::ifstream in(path, std::ios::binary);
        if (!in) fail("cannot read catalog data file \"" + path + "\"");
        std::ostringstream buffer;
        buffer << in.rdbuf();
        return buffer.str();
    }

    void writeFile(const std::string& path, const std::string& contents) {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (!out) fail("cannot write emitted catalog \"" + path + "\"");
        out << contents;
    }

}// namespace

int main(int argc, char** argv) {
    std::string catalogPath = CHRONONTEMPLATE_CATALOG_FILE;
    std::string outPath;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--catalog" && i + 1 < argc) {
            catalogPath = argv[++i];
        } else if (arg == "--out" && i + 1 < argc) {
            outPath = argv[++i];
        } else if (arg == "-h" || arg == "--help") {
            std::cout << "usage: chronontemplate_emit_catalog [--catalog <in.json>] [--out <out.json>]\n";
            return 0;
        } else {
            std::cerr << "emit_catalog: unknown argument \"" << arg << "\"\n";
            return 2;
        }
    }

    try {
        const json data = json::parse(readFile(catalogPath));
        requireObject(data, "catalog");
        if (!data.contains("schema_version") || data["schema_version"] != kSchemaVersion) {
            fail("unsupported schema_version (expected " + std::to_string(kSchemaVersion) + ")");
        }
        if (!data.contains("source") || data["source"] != kSource) {
            fail(std::string("source must be \"") + kSource + "\"");
        }
        if (!data.contains("motions")) fail("catalog needs `motions`");
        if (!data.contains("overlay_presets")) fail("catalog needs `overlay_presets`");
        if (!data.contains("selections")) fail("catalog needs `selections`");
        if (!data.contains("entity_camera_tracks")) fail("catalog needs `entity_camera_tracks`");
        requireObject(data["entity_camera_tracks"], "entity_camera_tracks");
        if (!data.contains("abstract_backgrounds")) fail("catalog needs `abstract_backgrounds`");
        const json& abstractBackgrounds = data["abstract_backgrounds"];
        requireObject(abstractBackgrounds, "abstract_backgrounds");
        if (abstractBackgrounds.value("schema", "") != "chronontemplate.abstract-backgrounds.v1" ||
            abstractBackgrounds.value("version", 0) != 1 ||
            abstractBackgrounds.value("category", "") != "abstract_background_v1" ||
            !abstractBackgrounds.contains("recipes")) {
            fail("abstract_backgrounds has an unsupported schema or missing category/recipes");
        }
        requireArray(abstractBackgrounds["recipes"], "abstract_backgrounds.recipes");
        if (abstractBackgrounds["recipes"].empty()) fail("abstract_backgrounds.recipes must not be empty");
        std::set<std::string> abstractRecipeIDs;
        for (const auto& recipe : abstractBackgrounds["recipes"]) {
            if (!recipe.is_string() || recipe.get<std::string>().empty() ||
                !abstractRecipeIDs.insert(recipe.get<std::string>()).second) {
                fail("abstract_backgrounds.recipes must contain unique non-empty ids");
            }
        }
        if (!data.contains("photo_motion")) fail("catalog needs `photo_motion`");
        const json& photoMotion = data["photo_motion"];
        requireObject(photoMotion, "photo_motion");
        if (photoMotion.value("schema", "") != "chronontemplate.photo-motion.v1" ||
            photoMotion.value("version", 0) != 1 ||
            photoMotion.value("family_id", "") != "photo_motion_v1" ||
            !photoMotion.contains("recipes")) {
            fail("photo_motion has an unsupported schema or missing family/recipes");
        }
        requireArray(photoMotion["recipes"], "photo_motion.recipes");
        if (photoMotion["recipes"].size() != 18)
            fail("photo_motion must define exactly 18 V1 recipe ids");
        std::set<std::string> photoRecipeIDs;
        for (const auto& recipe : photoMotion["recipes"]) {
            if (!recipe.is_string() || recipe.get<std::string>().empty() ||
                !photoRecipeIDs.insert(recipe.get<std::string>()).second) {
                fail("photo_motion.recipes must contain unique non-empty ids");
            }
        }
        if (!data.contains("tech_backgrounds")) fail("catalog needs `tech_backgrounds`");
        const json& techBackgrounds = data["tech_backgrounds"];
        requireObject(techBackgrounds, "tech_backgrounds");
        if (techBackgrounds.value("schema", "") != "chronontemplate.tech-backgrounds.v1" ||
            techBackgrounds.value("version", 0) != 1 ||
            techBackgrounds.value("family_id", "") != "tech_background_v1" ||
            techBackgrounds.value("category", "") != "tech_background_v1" ||
            !techBackgrounds.contains("recipes")) {
            fail("tech_backgrounds has an unsupported schema or missing family/recipes");
        }
        requireArray(techBackgrounds["recipes"], "tech_backgrounds.recipes");
        if (techBackgrounds["recipes"].size() != 6)
            fail("tech_backgrounds must define exactly 6 V1 recipe ids");
        std::set<std::string> techRecipeIDs;
        for (const auto& recipe : techBackgrounds["recipes"]) {
            if (!recipe.is_string() || recipe.get<std::string>().empty() ||
                !techRecipeIDs.insert(recipe.get<std::string>()).second) {
                fail("tech_backgrounds.recipes must contain unique non-empty ids");
            }
        }
        if (!data.contains("transitions")) fail("catalog needs `transitions`");
        const json& transitions = data["transitions"];
        if (!transitions.is_object() || transitions.value("schema", "") != "chronontemplate.transitions.v1" ||
            transitions.value("version", 0) != 1 || transitions.value("family_id", "") != "transitions_v1") {
            fail("transitions has an unsupported schema or missing family id");
        }
        const auto validateFrameRange = [&](const char* key, int lower, int upper) {
            if (!transitions.contains(key) || !transitions[key].is_array() || transitions[key].size() != 2 ||
                !transitions[key][0].is_number_integer() || !transitions[key][1].is_number_integer() ||
                transitions[key][0].get<int>() != lower || transitions[key][1].get<int>() != upper)
                fail(std::string("transitions.") + key + " must be [" + std::to_string(lower) + "," + std::to_string(upper) + "]");
        };
        validateFrameRange("micro_frames", 4, 6);
        validateFrameRange("normal_frames", 7, 10);
        validateFrameRange("hero_frames", 11, 16);
        if (!transitions.contains("recipes") || !transitions["recipes"].is_array() || transitions["recipes"].size() != 8)
            fail("transitions.recipes must define exactly eight rapid looks");
        const std::set<std::string> expectedTransitionIDs{
            "lightleak_flash_sweep", "lightleak_corner_burn", "lightleak_whiteout", "lightleak_diagonal_cut",
            "lightleak_double_pass", "lightleak_film_burn", "lightleak_center_burst", "lightleak_horizontal_whip"};
        std::set<std::string> transitionIDs;
        int rapidWeightTotal = 0;
        for (const auto& recipe : transitions["recipes"]) {
            requireObject(recipe, "transitions recipe");
            const std::string id = recipe.value("id", "");
            if (id.empty() || !transitionIDs.insert(id).second || expectedTransitionIDs.find(id) == expectedTransitionIDs.end())
                fail("transitions contains an empty, duplicate, or unknown id " + id);
            const int minimum = recipe.value("minimum_frames", 0);
            const int maximum = recipe.value("maximum_frames", 0);
            const int recommended = recipe.value("recommended_frames", 0);
            const int weight = recipe.value("weight_percent", -1);
            const std::string timing = recipe.value("timing_class", "");
            if (minimum < 2 || weight < 0 || weight > 100 || recipe.value("implementation", "").empty())
                fail("transition " + id + " has invalid timing, weight, or implementation metadata");
            if (maximum < minimum || recommended < minimum || recommended > maximum ||
                (timing != "micro" && timing != "normal" && timing != "hero"))
                fail("rapid transition " + id + " has an invalid timing range");
            rapidWeightTotal += weight;
        }
        if (transitionIDs != expectedTransitionIDs || rapidWeightTotal != 100)
            fail("transition IDs must match the C++ contract and rapid weights must sum to 100");
        if (!transitions.contains("capability_gaps") || !transitions["capability_gaps"].is_array() ||
            transitions["capability_gaps"].get<std::vector<std::string>>() !=
                std::vector<std::string>{"WarpedLightLeak", "ChannelSplit", "ChannelTrail", "SliceDisplace"})
            fail("transitions.capability_gaps must list the four unsupported renderer primitives");

        if (!data.contains("rgb_motion")) fail("catalog needs `rgb_motion`");
        const json& rgbMotion = data["rgb_motion"];
        requireObject(rgbMotion, "rgb_motion");
        if (rgbMotion.value("schema", "") != "chronontemplate.rgb-motion.v1" ||
            rgbMotion.value("version", 0) != 1 ||
            rgbMotion.value("family_id", "") != "rgb_motion_v1" ||
            rgbMotion.value("category", "") != "rgb_motion_v1" ||
            !rgbMotion.contains("recipes")) {
            fail("rgb_motion has an unsupported schema or missing family/recipes");
        }
        requireArray(rgbMotion["recipes"], "rgb_motion.recipes");
        if (rgbMotion["recipes"].size() != 10)
            fail("rgb_motion must define exactly 10 V1 recipe ids");
        std::set<std::string> rgbRecipeIDs;
        for (const auto& recipe : rgbMotion["recipes"]) {
            if (!recipe.is_string() || recipe.get<std::string>().empty() ||
                !rgbRecipeIDs.insert(recipe.get<std::string>()).second) {
                fail("rgb_motion.recipes must contain unique non-empty ids");
            }
        }
        if (!rgbMotion.contains("rapid_transitions"))
            fail("rgb_motion needs `rapid_transitions`");
        requireArray(rgbMotion["rapid_transitions"], "rgb_motion.rapid_transitions");
        const std::map<std::string, std::pair<int, int>> expectedRgbTransitions{
            {"rgb_split_whip", {5, 8}}, {"rgb_snap", {4, 6}},
            {"rgb_zoom_punch", {6, 10}}, {"rgb_horizontal_tear", {6, 10}},
            {"rgb_glitch_cut", {4, 8}}, {"rgb_lens_snap", {6, 9}},
            {"rgb_spin_blur", {6, 10}}, {"prismatic_flash", {6, 10}},
            {"lightleak_rgb_combo", {8, 12}}, {"film_burn_rgb", {8, 12}}};
        std::set<std::string> emittedRgbTransitionIDs;
        if (rgbMotion["rapid_transitions"].size() != expectedRgbTransitions.size())
            fail("rgb_motion.rapid_transitions must define exactly the ten published rapid presets");
        for (const auto& transition : rgbMotion["rapid_transitions"]) {
            requireObject(transition, "rgb_motion rapid transition");
            const std::string id = transition.value("id", "");
            const auto expected = expectedRgbTransitions.find(id);
            if (id.empty() || expected == expectedRgbTransitions.end() ||
                !emittedRgbTransitionIDs.insert(id).second)
                fail("rgb_motion.rapid_transitions contains an empty, unknown, or duplicate id " + id);
            const int minimum = transition.value("minimum_frames", 0);
            const int maximum = transition.value("maximum_frames", 0);
            const int recommended = transition.value("recommended_frames", 0);
            const std::string timing = transition.value("timing_class", "");
            const std::string expectedTiming = recommended <= 6 ? "micro" : "normal";
            if (minimum != expected->second.first || maximum != expected->second.second ||
                recommended < minimum || recommended > maximum || timing != expectedTiming)
                fail("rgb transition " + id + " has timing metadata outside its published contract");
        }
        if (emittedRgbTransitionIDs.size() != expectedRgbTransitions.size())
            fail("rgb_motion.rapid_transitions omits a published rapid preset");

        json entityPresentation = json::parse(readFile(CHRONONTEMPLATE_ENTITY_PRESENTATION_FILE));
        json animationSections = json::parse(readFile(CHRONONTEMPLATE_ANIMATION_SECTIONS_FILE));
        requireObject(animationSections, "animation_sections");
        if (animationSections.value("schema", "") != "chronontemplate.animation-sections.v1" ||
            animationSections.value("version", 0) != 1 || !animationSections.contains("sections") ||
            !animationSections["sections"].is_array()) {
            fail("animation sections have an unsupported schema or missing sections");
        }
        requireObject(entityPresentation, "entity_presentation");
        if (entityPresentation.value("schema", "") != "chronontemplate.entity-presentation.v1" ||
            entityPresentation.value("version", 0) != 1 || !entityPresentation.contains("families") ||
            !entityPresentation["families"].is_array()) {
            fail("entity presentation catalog has an unsupported schema or missing families");
        }
        std::set<std::string> presentationFamilies;
        std::set<std::string> presentationMotionIDs;
        for (const auto& family : entityPresentation["families"]) {
            requireObject(family, "entity_presentation family");
            const std::string familyID = family.value("id", "");
            if (familyID != "metric_v1" && familyID != "date_v1" && familyID != "entity_card_v1" &&
                familyID != "metric_didone_v1" && familyID != "date_didone_v1" &&
                familyID != "metric_typewriter_v1" && familyID != "date_typewriter_v1") {
                fail("entity presentation catalog declares unknown family " + familyID);
            }
            if (!presentationFamilies.insert(familyID).second) fail("duplicate entity presentation family " + familyID);
            if (!family.contains("presets") || !family["presets"].is_array() || family["presets"].empty()) {
                fail("entity presentation family " + familyID + " must define at least one preset");
            }
            for (const auto& preset : family["presets"]) {
                requireObject(preset, "entity_presentation preset");
                const std::string id = preset.value("id", "");
                if (id.empty() || !presentationMotionIDs.insert(id).second) fail("empty or duplicate entity presentation motion id " + id);
                if (!preset.contains("tracks") || !preset["tracks"].is_array() || preset["tracks"].empty()) fail("entity presentation motion " + id + " has no tracks");
                for (const auto& track : preset["tracks"]) validateTrack(track, "entity presentation motion " + id + ".tracks");
            }
        }
        if (presentationFamilies.size() != 7) fail("entity presentation catalog must contain exactly the seven V1 families");

        json motions = data["motions"];
        for (const auto& family : entityPresentation["families"]) {
            const std::string familyID = family["id"].get<std::string>();
            const json bounds = family["duration_bounds"];
            for (const auto& preset : family["presets"]) {
                json tracks = preset["tracks"];
                if (familyID == "entity_card_v1") {
                    const json fadeTrack = {{"property", "opacity"}, {"easing", "out_cubic"},
                                            {"keyframes", json::array({{{"frame", 0}, {"value", 0.0}}, {{"frame", 22}, {"value", 1.0}}, {{"frame", 72}, {"value", 1.0}}})}};
                    if (tracks.empty() || tracks[0].value("property", "") != "opacity") tracks.insert(tracks.begin(), fadeTrack);
                }
                bool requires3D = false;
                json requiredProperties = json::array();
                for (const auto& track : tracks) {
                    const std::string property = track.value("property", "");
                    requiredProperties.push_back(property);
                    requires3D = requires3D || property == "position_z" || property == "rotation_x" || property == "rotation_y";
                }
                const json targets = family["supported_content"].get<json>();
                // A presentation preset stays a layer entrance by default. The
                // typewriter families also author a per-unit animator: its
                // selector kind is the motion's unit, and the emitter must not
                // flatten that glyph animator back to `layer`, otherwise dates
                // and numbers would keep a typewriter name with no typing.
                const json textAnimators = preset.value("text_animators", json::array());
                std::string unit = "layer";
                if (!textAnimators.empty()) {
                    const json selector = textAnimators.front().value("selector", json::object());
                    unit = selector.value("kind", std::string{});
                    if (unit.empty())
                        fail("entity presentation motion " + preset["id"].get<std::string>() +
                             " text animator needs selector.kind");
                }
                json motion = {{"id", preset["id"]}, {"category", familyID},
                              {"supported_template", family["supported_template"]},
                              {"targets", targets}, {"supported_content", targets}, {"unit", unit},
                              {"duration_bounds", bounds}, {"required_properties", requiredProperties},
                              {"render_safe", true}, {"requires_3d", requires3D}, {"requires_camera", requires3D},
                              {"seeded", false}, {"enter", 48}, {"tracks", tracks}};
                if (!textAnimators.empty()) motion["text_animators"] = textAnimators;
                motions.push_back(motion);
            }
        }
        const json appleMotions = applePhraseMotions();
        for (const auto& row : appleMotions) motions.push_back(row);
        const json webMotions = webPhraseCatalogMotions();
        for (const auto& row : webMotions) motions.push_back(row);
        const std::set<std::string> motionIDs = validateMotions(motions);
        std::vector<json> capabilityRows;
        capabilityRows.reserve(motions.size());
        for (const auto& motion : motions) {
            std::vector<std::string> targets;
            for (const auto& target : motion.value("targets", json::array())) {
                targets.push_back(target.get<std::string>());
            }
            capabilityRows.push_back(chronontemplate::catalog_capabilities::row(
                motion.value("id", ""), targets));
        }
        const json motionCapabilities = chronontemplate::catalog_capabilities::document(
            capabilityRows, motionIDs);
        std::set<std::string> sectionIDs;
        for (const auto& section : animationSections["sections"]) {
            requireObject(section, "animation section");
            const std::string id = section.value("id", "");
            if (id.empty() || !sectionIDs.insert(id).second || section.value("name", "").empty() ||
                !section.contains("motion_ids") || !section["motion_ids"].is_array() ||
                section["motion_ids"].empty()) {
                fail("animation section needs a unique id, display name and non-empty motion_ids");
            }
            for (const auto& motionID : section["motion_ids"]) {
                if (!motionID.is_string() || motionIDs.find(motionID.get<std::string>()) == motionIDs.end()) {
                    fail("animation section " + id + " refers to an unknown motion id");
                }
                const auto found = std::find_if(motions.begin(), motions.end(), [&](const json& motion) {
                    return motion.value("id", "") == motionID.get<std::string>();
                });
                if (found == motions.end() || found->value("category", "") != id) {
                    fail("animation section " + id + " contains a motion from a different category");
                }
            }
        }

        const json& presets = data["overlay_presets"];
        requireObject(presets, "overlay_presets");
        if (!presets.contains("text")) fail("overlay_presets needs `text`");
        if (!presets.contains("image")) fail("overlay_presets needs `image`");
        const std::set<std::string> textPresetIDs = validatePresetIDs(presets["text"], "overlay_presets.text");
        const std::set<std::string> imagePresetIDs = validatePresetIDs(presets["image"], "overlay_presets.image");

        validateSelections(data["selections"], motionIDs, imagePresetIDs);
        validateMultiImageGroupMotions(motions);

        const json packRows = templateCatalog();
        const json presetRows = final3DPresets();
        validateIDSeparation(packRows, presetRows);

        json emitted = json::object();
        emitted["schema_version"] = kSchemaVersion;
        emitted["source"] = kSource;
        emitted["templates"] = packRows;
        emitted["final3d_presets"] = presetRows;
        emitted["native_phrase_style"] = nativePhraseStyle();
        emitted["documentary_snapshot_recipes"] = documentarySnapshotRecipes();
        emitted["documentary_snapshot_styles"] = documentarySnapshotStyles();
        emitted["entity_presentation"] = entityPresentation;
        emitted["animation_sections"] = animationSections;
        emitted["abstract_backgrounds"] = abstractBackgrounds;
        emitted["photo_motion"] = photoMotion;
        emitted["tech_backgrounds"] = techBackgrounds;
        emitted["procedural_backgrounds"] = {
            {"schema","chronontemplate.procedural-backgrounds.v1"},
            {"recipes",chronontemplate::native::proceduralBackgroundPresets()}};
        emitted["documentary_highlighting"] = {
            {"schema","chronontemplate.documentary-highlighting.v2"},
            {"style_tokens",chronontemplate::native::highlightingPresets()},
            {"gpu_native_certification","NOT RUN"}};
        emitted["rgb_motion"] = rgbMotion;
        emitted["transitions"] = transitions;
        emitted["motions"] = motions;
        emitted["motion_capabilities"] = motionCapabilities;
        emitted["overlay_presets"] = data["overlay_presets"];
        emitted["selections"] = data["selections"];
        emitted["entity_camera_tracks"] = data["entity_camera_tracks"];
        std::set<std::string> phraseCandidates;
        for (const auto& id : data["selections"]["tyson_phrase_motions"]) {
            phraseCandidates.insert(id.get<std::string>());
        }
        for (const auto& motion : motions) {
            const std::string id = motion.value("id", "");
            const std::string category = motion.value("category", "");
            const bool phraseFamily =
                category == "apple_phrase_v1" || category == "phrase_apple_clean_v1" ||
                category == "typewriter_phrase_v1" || category == "web_phrase_v1";
            const bool hasUnsupportedGPUTrack = [&] {
                const std::set<std::string> layerProperties{
                    "position", "position_x", "position_y", "scale", "scale_x", "scale_y",
                    "rotation", "rotation_x", "rotation_y", "rotation_z", "position_z", "opacity"};
                const std::set<std::string> textProperties{
                    "position", "position_x", "position_y", "scale", "scale_x", "scale_y",
                    "opacity", "tracking", "fill_color"};
                for (const auto& track : motion.value("tracks", json::array())) {
                    if (!layerProperties.contains(track.value("property", ""))) return true;
                }
                for (const auto& animator : motion.value("text_animators", json::array())) {
                    for (const auto& track : animator.value("properties", json::array())) {
                        if (!textProperties.contains(track.value("property", ""))) return true;
                    }
                }
                return false;
            }();
            if (phraseFamily && !hasUnsupportedGPUTrack) {
                phraseCandidates.insert(id);
            }
        }
        json phrasePool = json::array();
        for (const auto& motion : motions) {
            if (nativePhraseMotion(motion, phraseCandidates)) phrasePool.push_back(motion["id"]);
        }
        if (phrasePool.empty()) fail("no GPU-native phrase motion is eligible for phrase_motion_pool");
        emitted["selections"]["phrase_motion_pool"] = phrasePool;

        std::string rendered = emitted.dump(2);
        rendered.push_back('\n');
        if (outPath.empty()) {
            std::cout << rendered;
        } else {
            writeFile(outPath, rendered);
            std::cerr << "emit_catalog: " << motionIDs.size() << " motions, "
                      << textPresetIDs.size() << " text presets, "
                      << imagePresetIDs.size() << " image presets -> " << outPath << "\n";
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << "\n";
        return 1;
    }
}
