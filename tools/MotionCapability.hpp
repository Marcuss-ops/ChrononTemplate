// ChrononTemplate — motion capability policy.
//
// The catalog emitter is the only writer of the emitted artifact, so the
// capability rows are produced here from the same motion ids and target
// declarations the renderer already consumes. This is deliberately a policy,
// not a prefix rule: the explicit overrides below are the motions whose
// participation differs from the conservative default, and a future catalog
// motion still gets a row (fail-closed false for hold, opt-out for maps and
// short-phrase recipes).
//
// The contract generator in PipelineGen projects these rows onto the registry
// and fills the metadata (`family`, exact registry target) it owns. Keeping the
// policy here means ChrononTemplate remains the owner of what its motions can
// do, while the registry remains the owner of which ids exist.
#pragma once

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace chronontemplate::catalog_capabilities {

    using json = nlohmann::ordered_json;

    struct Override {
        const char* target;
        bool chain;
        bool shared;
        bool hold;
        std::int64_t max_hold_us;
    };

    /// The motions whose participation is not the conservative default.
    /// These are the ids already certified by the editorial-composition
    /// contract; keeping them explicit is what lets the generated catalog grow
    /// without silently changing a verdict.
    inline const std::map<std::string, Override>& overrides() {
        static const std::map<std::string, Override> rows{
            {"short_phrase_burst", {"phrase", false, false, false, 0}},
            {"short_phrase_editorial_focus_resolve", {"phrase", true, true, true, 9'000'000}},
            {"short_phrase_editorial_contrast_sweep", {"phrase", true, true, true, 9'000'000}},
            {"typewriter_glyph_square_short", {"phrase", false, false, false, 0}},
            {"doc_04_archival_source_highlight", {"phrase", true, true, false, 0}},
            {"doc_05_selective_phrase_tracking", {"phrase", true, true, true, 9'000'000}},
            {"image_focus_reveal", {"image", true, true, true, 12'000'000}},
            {"image_scale_reveal", {"map_callout", false, true, false, 0}},
            {"date_didone_era_settle", {"date", false, true, true, 8'000'000}},
            {"date_typewriter_year_type", {"date", false, true, false, 0}},
            {"metric_odometer_vertical", {"metric", false, true, false, 0}},
            {"text_word_rise", {"caption", false, true, true, 12'000'000}},
            {"map_image_dark_map_italy_radar_lock", {"map", false, false, false, 0}},
        };
        return rows;
    }

    inline bool hasTarget(const std::vector<std::string>& targets, const char* wanted) {
        return std::find(targets.begin(), targets.end(), std::string(wanted)) != targets.end();
    }

    /// One contract target per motion. A motion that owns a specialised card
    /// (date, metric, chart, map) keeps that role even when it also carries
    /// text; the selector needs the content role, not a second motion id.
    inline std::string targetFor(const std::string& id, const std::vector<std::string>& targets) {
        if (const auto found = overrides().find(id); found != overrides().end()) {
            return found->second.target;
        }
        if (hasTarget(targets, "data")) return "chart";
        if (hasTarget(targets, "date")) return "date";
        if (hasTarget(targets, "metric")) return "metric";
        if (hasTarget(targets, "short_phrase") || hasTarget(targets, "phrase") ||
            hasTarget(targets, "important_phrase") || hasTarget(targets, "long_phrase")) {
            return "phrase";
        }
        if (hasTarget(targets, "map_view") && !hasTarget(targets, "image") &&
            !hasTarget(targets, "image_group")) {
            return "map";
        }
        if (hasTarget(targets, "image") || hasTarget(targets, "image_group") ||
            hasTarget(targets, "web") || hasTarget(targets, "shape") ||
            hasTarget(targets, "entity")) {
            return "image";
        }
        if (hasTarget(targets, "caption")) return "caption";
        return "phrase";
    }

    inline json row(const std::string& id, const std::vector<std::string>& targets) {
        const std::string target = targetFor(id, targets);
        const bool isMap = target == "map";
        // A motion that only declares the short-phrase lane is standalone. A
        // shared repertoire motion declares `phrase` or `long_phrase` too and
        // keeps the conservative chain default. This is lane metadata, not an
        // id prefix, so a future short-only motion cannot be misclassified by
        // its name. Every known exception is an override above.
        const bool shortOnly = hasTarget(targets, "short_phrase") &&
                               !hasTarget(targets, "phrase") &&
                               !hasTarget(targets, "long_phrase");
        const bool defaultChain = !isMap && !shortOnly;
        json out{
            {"motion_id", id},
            {"target", target},
            {"supports_chain", defaultChain},
            {"supports_shared_canvas", !isMap},
            {"supports_persistent_hold", false},
        };
        if (const auto found = overrides().find(id); found != overrides().end()) {
            const Override& override = found->second;
            out["target"] = override.target;
            out["supports_chain"] = override.chain;
            out["supports_shared_canvas"] = override.shared;
            out["supports_persistent_hold"] = override.hold;
            if (override.max_hold_us > 0) out["max_hold_us"] = override.max_hold_us;
        }
        if (!out["supports_persistent_hold"].get<bool>()) out.erase("max_hold_us");
        return out;
    }

    inline bool isKnownTarget(const std::string& target) {
        return target == "phrase" || target == "image" || target == "date" ||
               target == "metric" || target == "caption" || target == "map" ||
               target == "map_callout" || target == "chart";
    }

    /// Validates one emitted capability document. Every motion the producer
    /// emits must have exactly one row; a row for an unknown motion, a chain
    /// verdict without a shared canvas, or a hold without a ceiling aborts the
    /// emit instead of shipping a catalog the selector cannot trust.
    inline json document(const std::vector<json>& rows, const std::set<std::string>& motionIDs) {
        if (rows.size() != motionIDs.size()) {
            throw std::runtime_error("motion capabilities: " + std::to_string(rows.size()) +
                                     " rows for " + std::to_string(motionIDs.size()) + " motions");
        }
        std::set<std::string> seen;
        for (const auto& capability : rows) {
            const std::string id = capability.value("motion_id", "");
            if (id.empty() || !seen.insert(id).second) {
                throw std::runtime_error("motion capabilities: empty or duplicate id \"" + id + "\"");
            }
            if (motionIDs.find(id) == motionIDs.end()) {
                throw std::runtime_error("motion capabilities: unknown motion \"" + id + "\"");
            }
            const std::string target = capability.value("target", "");
            if (!isKnownTarget(target)) {
                throw std::runtime_error("motion capabilities: " + id + " has unknown target \"" + target + "\"");
            }
            if (capability.value("supports_chain", false) &&
                !capability.value("supports_shared_canvas", false)) {
                throw std::runtime_error("motion capabilities: " + id + " chains without a shared canvas");
            }
            if (target == "map" && capability.value("supports_chain", false)) {
                throw std::runtime_error("motion capabilities: map motion " + id + " cannot chain");
            }
            if (capability.value("supports_persistent_hold", false) &&
                capability.value("max_hold_us", 0) <= 0) {
                throw std::runtime_error("motion capabilities: " + id + " holds without max_hold_us");
            }
        }
        return json{{"schema_version", "motion_capabilities.v1"},
                    {"source", "ChrononTemplate"},
                    {"motions", rows}};
    }

}// namespace chronontemplate::catalog_capabilities
