#ifndef CHRONONTEMPLATE_WEB_DOCUMENT_EVIDENCE_PACK_HPP
#define CHRONONTEMPLATE_WEB_DOCUMENT_EVIDENCE_PACK_HPP

#include <nlohmann/json.hpp>

#include <cstddef>
#include <string>
#include <vector>

namespace chronontemplate::web {

enum class DocumentEvidenceRecipe : unsigned char { CinematicMacro, MarkerHighlight };

struct DocumentHighlight {
    std::size_t byteStart{};
    std::size_t byteEnd{};
    std::string color{"#E7C132"};
    int startFrame{30};
    int revealFrames{24};
    float opacity{0.85f};
    bool rough{true};
};

struct DocumentEvidenceSpec {
    DocumentEvidenceRecipe recipe{DocumentEvidenceRecipe::CinematicMacro};
    std::string title;
    std::string body;
    std::string sourceImage;
    std::vector<DocumentHighlight> highlights;
    std::string variantSuffix;
    int durationFrames{180};
    int fps{30};
    float vignette{0.78f};
    float grain{0.018f};
    float cameraPush{0.08f};
    float fovDegrees{36.f};
    float tiltXDegrees{10.f};
    float tiltYDegrees{25.f};
    float rollDegrees{10.f};
    float cameraDistance{850.f};
    float cameraOrbitYawDegrees{};
    float cameraOrbitPitchDegrees{};
    float cameraPanX{};
    float cameraPanY{};
    bool orbitCamera{false};
    bool depthOfField{true};
    bool scanlines{false};

    void validate() const;
    [[nodiscard]] std::string planName() const;
};

[[nodiscard]] nlohmann::json buildDocumentEvidencePlan(const DocumentEvidenceSpec& spec);

} // namespace chronontemplate::web

#endif
