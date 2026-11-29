// ChrononTemplate — short-phrase catalog emitter.
//
// Prints `catalog/short_phrase_motion.v1.json` to stdout from the C++-owned
// ShortPhrasePack: the short-phrase archetypes, their selector windows, their tracks
// (layer + per-unit), the semantic emphasis, the exit mode and the decor
// bumper, plus the timing envelope and the RenderingGen selection table.
//
// It is deliberately thin: the recipes live in
// include/chronontemplate/short_phrases/ShortPhrasePack.hpp and this program
// only projects them into the catalog document. Validation is fail-closed, so
// a malformed pack aborts the emit instead of shipping a catalog the consumer
// would reject halfway through a job.
//
// Usage:
//   chronontemplate_emit_short_phrase_catalog > catalog/short_phrase_motion.v1.json

#include <nlohmann/json.hpp>

#include "chronontemplate/short_phrases/ShortPhrasePack.hpp"
#include "chronontemplate/short_phrases/WebPhrasePack.hpp"

#include "../MotionCapability.hpp"

#include <exception>
#include <iostream>
#include <set>
#include <string>
#include <vector>

namespace {

    using json = nlohmann::ordered_json;
    using chronontemplate::PhraseKeyframe;
    using chronontemplate::PhraseSelector;
    using chronontemplate::PhraseTrack;
    using chronontemplate::ShortPhraseAnimation;
    using chronontemplate::ShortPhraseDecor;
    using chronontemplate::ShortPhraseDecorDefinition;
    using chronontemplate::ShortPhraseDefinition;
    using chronontemplate::ShortPhraseExit;
    using chronontemplate::ShortPhraseTiming;

    [[noreturn]] void fail(const std::string& message);

    constexpr int kWidth = 1920;
    constexpr int kHeight = 1080;
    constexpr int kFps = 30;
    constexpr int kMaxEnterFrames = 150; // Product styles may spend up to 5 s on a deliberate build.

    const chronontemplate::ShortPhraseRecipeSpec& recipeSpec(const std::string& id) {
        const auto& specs = chronontemplate::shortPhraseRecipeSpecs();
        const auto found = std::find_if(specs.begin(), specs.end(),
                                        [&](const auto& spec) { return id == spec.id; });
        if (found == specs.end()) fail(id + ": missing declarative recipe spec");
        return *found;
    }

    std::string familyId(const std::string& id) {
        return recipeSpec(id).family;
    }

    std::string subcategoryId(const std::string& id) {
        if (id.find("digital_assembly") != std::string::npos ||
            id.find("chromatic_fringe_title") != std::string::npos) return "computer_character_assembly";
        if (id.find("letter_rise") != std::string::npos || id.find("weight_wave") != std::string::npos ||
            id.find("character") != std::string::npos || id.find("glyph") != std::string::npos ||
            id.find("write_on") != std::string::npos) return "letter_by_letter_reveal";
        if (id.find("word") != std::string::npos || id.find("ticker") != std::string::npos ||
            id.find("swap") != std::string::npos || id.find("progressive") != std::string::npos ||
            id.find("line_by_line") != std::string::npos || id.find("split_flap") != std::string::npos) return "word_sequence";
        if (id.find("tracking") != std::string::npos || id.find("weight") != std::string::npos ||
            id.find("color") != std::string::npos || id.find("contrast") != std::string::npos) return "typographic_motion";
        if (id.find("glint") != std::string::npos || id.find("gradient") != std::string::npos ||
            id.find("underline") != std::string::npos || id.find("rule") != std::string::npos) return "light_and_accent";
        if (id.find("parallax") != std::string::npos || id.find("glide") != std::string::npos ||
            id.find("slide") != std::string::npos || id.find("curve") != std::string::npos) return "depth_and_space";
        if (id.find("pill") != std::string::npos || id.find("shape") != std::string::npos) return "shape_reveal";
        return "kinetic_reveal";
    }

    [[noreturn]] void fail(const std::string& message) {
        throw std::runtime_error("emit_short_phrase_catalog: " + message);
    }

    void validateTrack(const PhraseTrack& track, const std::string& where) {
        if (track.property.empty()) fail(where + " needs a non-empty property");
        if (track.keyframes.size() < 2) fail(where + " needs at least two keyframes");
        if (track.keyframes.front().frame != 0) fail(where + " must start at frame 0");
        int previous = -1;
        for (const PhraseKeyframe& key : track.keyframes) {
            if (key.frame < 0) fail(where + " has a negative keyframe frame");
            if (key.frame <= previous) fail(where + " keyframe frames must be strictly increasing");
            previous = key.frame;
        }
    }

    json trackJson(const PhraseTrack& track) {
        json keys = json::array();
        for (const PhraseKeyframe& key : track.keyframes) {
            keys.push_back({{"frame", key.frame}, {"value", key.value}});
        }
        return json{{"property", track.property}, {"easing", track.easing}, {"keyframes", keys}};
    }

    json selectorJson(const PhraseSelector& selector) {
        return json{{"unit", selector.unit}, {"order", selector.order}, {"window", selector.window}};
    }

    /// The selector the text engine is configured with: the recipe's first text
    /// animator, or a neutral whole-run window for a layer-only entrance.
    json recipeSelector(const ShortPhraseDefinition& def) {
        if (def.textAnimators.empty()) {
            return json{{"unit", "layer"}, {"order", "forward"}, {"window", "full"}};
        }
        return selectorJson(def.textAnimators.front().selector);
    }

    const char* exitId(ShortPhraseExit exit) noexcept {
        switch (exit) {
            case ShortPhraseExit::Reverse: return "reverse";
            case ShortPhraseExit::Forward: return "forward";
            case ShortPhraseExit::Wipe: return "wipe";
            case ShortPhraseExit::Scatter: return "scatter";
            case ShortPhraseExit::ArcDissolve: return "arc_dissolve";
        }
        return "unknown";
    }

    const char* decorId(ShortPhraseDecor decor) noexcept {
        switch (decor) {
            case ShortPhraseDecor::None: return "none";
            case ShortPhraseDecor::StarBumper: return "star_bumper";
        }
        return "unknown";
    }

    json recipeJson(ShortPhraseAnimation animation, std::set<std::string>& ids) {
        const ShortPhraseDefinition def = chronontemplate::definition(animation);
        if (def.id != chronontemplate::name(animation)) fail(def.id + ": id disagrees with name()");
        if (def.id.rfind("short_phrase_", 0) != 0) fail(def.id + ": wire id needs the short_phrase_ prefix");
        if (!ids.insert(def.id).second) fail("duplicate recipe id " + def.id);
        if (def.title.empty()) fail(def.id + ": needs a human title");
        if (def.phrase.empty()) fail(def.id + ": needs a showcase phrase");
        if (def.enter <= 0 || def.enter > kMaxEnterFrames) fail(def.id + ": enter is outside the short-phrase range");

        const std::size_t words = chronontemplate::shortPhraseWordCount(def.phrase);
        if (words == 0) fail(def.id + ": the showcase phrase has no words");
        for (const std::size_t word : def.emphasis) {
            if (word >= words) fail(def.id + ": emphasis names a word the phrase does not have");
        }

        json tracks = json::array();
        for (std::size_t i = 0; i < def.tracks.size(); ++i) {
            validateTrack(def.tracks[i], def.id + ".tracks[" + std::to_string(i) + "]");
            tracks.push_back(trackJson(def.tracks[i]));
        }

        bool closesOpacity = false;
        bool hasRevealWindow = false;
        json animators = json::array();
        for (std::size_t i = 0; i < def.textAnimators.size(); ++i) {
            const auto& animator = def.textAnimators[i];
            const std::string where = def.id + ".textAnimators[" + std::to_string(i) + "]";
            const std::string unit = animator.selector.unit;
            const std::string window = animator.selector.window;
            if (unit != "glyph" && unit != "word" && unit != "line") fail(where + ": unit must be glyph, word, or line");
            const bool indexedWindow = window.rfind("pick:", 0) == 0;
            if (window != "full" && window != "reveal" && window != "reveal_soft" && window != "band" && !indexedWindow) {
                fail(where + ": window must be full | reveal | reveal_soft | band");
            }
            if (window == "reveal" || window == "reveal_soft") hasRevealWindow = true;

            json properties = json::array();
            for (std::size_t j = 0; j < animator.properties.size(); ++j) {
                const PhraseTrack& track = animator.properties[j];
                validateTrack(track, where + ".properties[" + std::to_string(j) + "]");
                if (track.property == "opacity" && track.keyframes.back().value < 1.f) closesOpacity = true;
                properties.push_back(trackJson(track));
            }
            if (properties.empty()) fail(where + ": needs at least one property");
            animators.push_back({{"selector", selectorJson(animator.selector)}, {"properties", properties}});
        }
        for (const PhraseTrack& track : def.tracks) {
            if (track.property == "opacity" && track.keyframes.back().value < 1.f) closesOpacity = true;
        }
        // A reveal window arrives visible by construction; anything else must end open.
        // Product videos can deliberately hand the final beat to a native
        // text overlay (for example a line replacement), or close the layer
        // on the exit. The reveal-window invariant applies to entrance
        // recipes only; applying it to the product composition falsely
        // rejected those valid handoffs.
        const bool productVideo = def.id.rfind("short_phrase_product_", 0) == 0;
        if (closesOpacity && !hasRevealWindow && !productVideo) {
            fail(def.id + ": opacity closes without a reveal window");
        }

        const ShortPhraseTiming timing = chronontemplate::shortPhraseTiming(static_cast<int>(words));
        const int total = timing.inFrames + timing.holdFrames + timing.outFrames;
        if (timing.minFrames <= 0 || timing.minFrames > timing.maxFrames) {
            fail(def.id + ": the frame bracket is not ordered");
        }
        if (total < timing.minFrames || total > timing.maxFrames) {
            fail(def.id + ": in + hold + out sits outside its bracket");
        }

        json accents = json::array();
        for (const auto& accent : def.accents) {
            json accentTracks = json::array();
            for (const auto& t : accent.tracks) {
                validateTrack(t, def.id + "." + accent.id);
                accentTracks.push_back(trackJson(t));
            }
            accents.push_back({{"id", accent.id}, {"color", accent.color},
                               {"width", accent.width}, {"height", accent.height},
                               {"y_offset", accent.y_offset}, {"radius", accent.radius},
                               {"opacity", accent.opacity}, {"tracks", accentTracks}});
        }
        json emphasis = json::array();
        for (const std::size_t word : def.emphasis) emphasis.push_back(word);
        const auto& spec = recipeSpec(def.id);
        json targets = json::array();
        for (const char* target : spec.targets) {
            if (target == nullptr || std::string(target).empty()) fail(def.id + ": empty target in recipe spec");
            targets.push_back(target);
        }
        if (targets.empty()) fail(def.id + ": recipe spec must declare at least one target");
        json overlays = json::array();
        for (const auto& overlay : def.textOverlays) {
            json overlayTracks = json::array();
            for (const auto& track : overlay.tracks) {
                validateTrack(track, def.id + "." + overlay.id);
                overlayTracks.push_back(trackJson(track));
            }
            overlays.push_back({{"id", overlay.id}, {"text", overlay.text},
                                {"fill", overlay.fill}, {"offset_x", overlay.offset_x},
                                {"offset_y", overlay.offset_y}, {"opacity", overlay.opacity},
                                {"tracks", overlayTracks}});
        }

        return json{
                {"id", def.id},
                {"family", familyId(def.id)},
                {"subcategory", subcategoryId(def.id)},
                {"targets", targets},
                {"runtime_enabled", spec.runtime_enabled},
                {"title", def.title},
                {"phrase", def.phrase},
                {"enter", def.enter},
                {"word_count", words},
                {"selector", recipeSelector(def)},
                {"tracks", tracks},
                {"text_animators", animators},
                {"text_overlays", overlays},
                {"accents", accents},
                {"font_size", def.font_size},
                {"light", def.light},
                {"white_background", def.white_background},
                {"emphasis", emphasis},
                {"exit", exitId(def.exit)},
                {"decor", def.decor == ShortPhraseDecor::None ? json(nullptr) : json(decorId(def.decor))},
                {"adaptation_note", def.adaptation_note},
                {"timing", {{"min_frames", timing.minFrames},
                            {"max_frames", timing.maxFrames},
                            {"in_frames", timing.inFrames},
                            {"hold_frames", timing.holdFrames},
                            {"out_frames", timing.outFrames}}}};
    }

    json decorJson(ShortPhraseDecor decor) {
        const ShortPhraseDecorDefinition def = chronontemplate::shortPhraseDecor(decor);
        if (def.id.empty()) fail("decor needs an id");
        if (def.shape.empty()) fail(def.id + ": needs a shape");
        if (def.tracks.empty()) fail(def.id + ": needs motion");
        json tracks = json::array();
        for (std::size_t i = 0; i < def.tracks.size(); ++i) {
            validateTrack(def.tracks[i], def.id + ".tracks[" + std::to_string(i) + "]");
            tracks.push_back(trackJson(def.tracks[i]));
        }
        return json{{"id", def.id}, {"shape", def.shape}, {"tracks", tracks}};
    }

    /// The 30 web-phrase recipes are authored by WebPhrasePack, not by the
    /// ShortPhraseRecipes.def roster. They still publish the same catalog shape,
    /// so the runtime has one selection contract for both packs.
    json webRecipeJson(const chronontemplate::web_phrase::WebPhraseRecipe& recipe,
                      std::set<std::string>& ids) {
        const ShortPhraseDefinition& def = recipe.definition;
        if (def.id.rfind("short_phrase_", 0) != 0) fail(def.id + ": wire id needs the short_phrase_ prefix");
        if (!ids.insert(def.id).second) fail("duplicate recipe id " + def.id);
        if (def.title.empty()) fail(def.id + ": needs a human title");
        if (def.phrase.empty()) fail(def.id + ": needs a showcase phrase");
        if (def.enter <= 0 || def.enter > kMaxEnterFrames) fail(def.id + ": enter is outside the short-phrase range");
        if (def.emphasis.size() != 0 || !def.accents.empty() || !def.textOverlays.empty()) {
            fail(def.id + ": web phrases must be text-only (no accents, overlays or emphasis)");
        }
        if (recipe.family.empty() || recipe.subcategory.empty()) fail(def.id + ": needs a family and subcategory");
        if (recipe.targets.empty()) fail(def.id + ": needs at least one target");
        const std::size_t words = chronontemplate::shortPhraseWordCount(def.phrase);
        if (words == 0 || words > 5) fail(def.id + ": web phrases must have 1..5 words");

        json tracks = json::array();
        for (std::size_t i = 0; i < def.tracks.size(); ++i) {
            validateTrack(def.tracks[i], def.id + ".tracks[" + std::to_string(i) + "]");
            tracks.push_back(trackJson(def.tracks[i]));
        }
        json animators = json::array();
        for (std::size_t i = 0; i < def.textAnimators.size(); ++i) {
            const auto& animator = def.textAnimators[i];
            const std::string where = def.id + ".textAnimators[" + std::to_string(i) + "]";
            const std::string unit = animator.selector.unit;
            const std::string window = animator.selector.window;
            if (unit != "glyph" && unit != "word" && unit != "line") fail(where + ": unit must be glyph, word, or line");
            if (window != "full" && window != "reveal" && window != "reveal_soft" && window != "band") {
                fail(where + ": window must be full | reveal | reveal_soft | band");
            }
            json properties = json::array();
            for (std::size_t j = 0; j < animator.properties.size(); ++j) {
                validateTrack(animator.properties[j], where + ".properties[" + std::to_string(j) + "]");
                properties.push_back(trackJson(animator.properties[j]));
            }
            if (properties.empty()) fail(where + ": needs at least one property");
            animators.push_back({{"selector", selectorJson(animator.selector)}, {"properties", properties}});
        }
        json targets = json::array();
        for (const auto& target : recipe.targets) targets.push_back(target);
        const ShortPhraseTiming timing = chronontemplate::shortPhraseTiming(static_cast<int>(words));
        return json{
            {"id", def.id}, {"family", recipe.family}, {"subcategory", recipe.subcategory},
            {"targets", targets}, {"runtime_enabled", true}, {"title", def.title},
            {"phrase", def.phrase}, {"enter", def.enter}, {"word_count", words},
            {"selector", recipeSelector(def)}, {"tracks", tracks}, {"text_animators", animators},
            {"text_overlays", json::array()}, {"accents", json::array()},
            {"font_size", def.font_size}, {"light", def.light},
            {"white_background", def.white_background}, {"emphasis", json::array()},
            {"exit", exitId(def.exit)}, {"decor", nullptr}, {"adaptation_note", def.adaptation_note},
            {"timing", {{"min_frames", timing.minFrames}, {"max_frames", timing.maxFrames},
                        {"in_frames", timing.inFrames}, {"hold_frames", timing.holdFrames},
                        {"out_frames", timing.outFrames}}}};
    }

    json selectionJson() {
        json selection = json::object();
        const auto& webRecipes = chronontemplate::web_phrase::webPhraseRecipes();
        for (int words = 1; words <= 5; ++words) {
            const std::vector<ShortPhraseAnimation> picks = chronontemplate::shortPhraseSuggestions(words);
            if (picks.empty()) fail("word count " + std::to_string(words) + " has no suggested recipe");
            json ids = json::array();
            for (const ShortPhraseAnimation pick : picks) ids.push_back(chronontemplate::name(pick));
            for (const auto& web : webRecipes) ids.push_back(web.definition.id);
            selection[std::to_string(words)] = ids;
        }
        return selection;
    }

}// namespace

int main() {
    try {
        const auto& specs = chronontemplate::shortPhraseRecipeSpecs();
        const std::vector<ShortPhraseAnimation> animations = chronontemplate::shortPhraseAnimations();
        if (animations.size() != specs.size()) fail("recipe specs and animation list have different sizes");
        std::set<std::string> specIds;
        for (const auto& spec : specs) {
            if (spec.id == nullptr || std::string(spec.id).empty() || !specIds.insert(spec.id).second)
                fail("recipe specs must carry unique non-empty ids");
            if (spec.family == nullptr || std::string(spec.family).empty()) fail(std::string(spec.id) + ": missing family");
            if (spec.min_words < 1 || spec.max_words < spec.min_words || spec.max_words > 5)
                fail(std::string(spec.id) + ": invalid word-count range");
            if (spec.targets.empty()) fail(std::string(spec.id) + ": recipe spec must declare at least one target");
            for (const char* target : spec.targets) {
                if (target == nullptr || std::string(target).empty())
                    fail(std::string(spec.id) + ": recipe spec contains an empty target");
            }
        }

        std::set<std::string> ids;
        json recipes = json::array();
        for (std::size_t index = 0; index < animations.size(); ++index) {
            const auto& spec = specs[index];
            if (animations[index] != spec.animation || chronontemplate::name(spec.animation) != spec.id)
                fail(std::string(spec.id) + ": recipe spec, enum handle and public name disagree");
            const bool hasShortPhraseTarget = std::any_of(
                spec.targets.begin(), spec.targets.end(),
                [](const char* target) { return target != nullptr && std::string(target) == "short_phrase"; });
            if (spec.runtime_enabled && !hasShortPhraseTarget)
                fail(std::string(spec.id) + ": runtime-enabled recipe must declare short_phrase target");
            const auto definition = chronontemplate::definition(spec.animation);
            const auto wordCount = static_cast<int>(chronontemplate::shortPhraseWordCount(definition.phrase));
            if (wordCount < spec.min_words || wordCount > spec.max_words)
                fail(std::string(spec.id) + ": authored phrase word count is outside its family spec");
            recipes.push_back(recipeJson(animations[index], ids));
        }

        for (const auto& web : chronontemplate::web_phrase::webPhraseRecipes()) {
            recipes.push_back(webRecipeJson(web, ids));
        }

        if (!chronontemplate::shortPhraseSuggestions(0).empty() ||
            !chronontemplate::shortPhraseSuggestions(6).empty()) {
            fail("the short-phrase family must cover exactly 1..5 words");
        }

        json out = json::object();
        out["schema"] = "chronontemplate.short-phrase-motion.v1";
        out["version"] = 1;
        out["catalog_id"] = "short_phrase_motion_v1";
        out["source"] = "chronontemplate::ShortPhrasePack";
        out["canvas"] = {{"width", kWidth}, {"height", kHeight}, {"fps", kFps}};
        out["word_range"] = json::array({1, 5});
        out["exit_modes"] = json::array({"reverse", "forward", "wipe", "scatter", "arc_dissolve"});
        out["decor"] = json::array({decorJson(ShortPhraseDecor::StarBumper)});
        out["recipes"] = recipes;
        out["selection"] = selectionJson();
        std::vector<json> capabilityRows;
        capabilityRows.reserve(recipes.size());
        for (const auto& recipe : recipes) {
            std::vector<std::string> targets;
            for (const auto& target : recipe.value("targets", json::array())) {
                targets.push_back(target.get<std::string>());
            }
            capabilityRows.push_back(chronontemplate::catalog_capabilities::row(
                recipe.value("id", ""), targets));
        }
        out["motion_capabilities"] = chronontemplate::catalog_capabilities::document(
            capabilityRows, ids);

        std::cout << out.dump(2) << "\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << "\n";
        return 1;
    }
}
