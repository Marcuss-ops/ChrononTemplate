#include "chronontemplate/web/DocumentEvidencePack.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace fs = std::filesystem;
using chronontemplate::web::DocumentEvidenceRecipe;
using chronontemplate::web::DocumentEvidenceSpec;
using chronontemplate::web::DocumentHighlight;

namespace {
void writePlan(const fs::path& out, const DocumentEvidenceSpec& spec) {
    const fs::path path = out / (spec.planName() + ".plan.json");
    std::ofstream file(path);
    if (!file) throw std::runtime_error("cannot write plan: " + path.string());
    file << chronontemplate::web::buildDocumentEvidencePlan(spec).dump(2) << '\n';
    std::cout << path.string() << '\n';
}

DocumentEvidenceSpec pillPress() {
    DocumentEvidenceSpec spec;
    spec.recipe = DocumentEvidenceRecipe::MarkerHighlight;
    spec.title = "Pill Press Threat";
    spec.body =
        "Drug traffickers use pill presses to press fentanyl into pills and punches and dies to imprint markings and logos onto those pills, producing pills that look like legitimate prescription medication — like oxycodone, Xanax, and Adderall — when those pills actually contain fentanyl, methamphetamine, and other deadly drugs.\n\n"
        "In 2023, the Drug Enforcement Administration seized over 79 million fake pills containing fentanyl — a more than 33% increase from the year before. DEA laboratory testing currently indicates that 7 out of 10 pills contain a potentially deadly dose of fentanyl.";
    const auto green = spec.body.find("Drug traffickers use pill presses to press fentanyl into pills");
    const auto yellow = spec.body.find("when those pills actually contain fentanyl, methamphetamine, and other deadly drugs.");
    if (green == std::string::npos || yellow == std::string::npos)
        throw std::logic_error("reference highlight phrase not found in body copy");
    spec.highlights.push_back({green, green + std::string("Drug traffickers use pill presses to press fentanyl into pills").size(),
                               "#69BC43", 20, 24, .86f, true});
    spec.highlights.push_back({yellow, yellow + std::string("when those pills actually contain fentanyl, methamphetamine, and other deadly drugs.").size(),
                               "#E7C132", 48, 30, .84f, true});
    spec.durationFrames = 180;
    spec.vignette = .78f;
    spec.grain = .018f;
    spec.fovDegrees = 50.f;
    spec.cameraPush = 0.f;
    spec.depthOfField = false;
    spec.scanlines = true;
    return spec;
}

DocumentEvidenceSpec archiveMacro() {
    DocumentEvidenceSpec spec;
    spec.recipe = DocumentEvidenceRecipe::CinematicMacro;
    spec.title = "Ecco, Rick Rosso è diventato ricco";
    spec.body =
        "Dietro la sua nuova fortuna c'è una scalata costruita passo dopo passo: decisioni rischiose, occasioni colte al momento giusto e una rete di contatti che gli ha aperto porte decisive.\n"
        "Ma il successo non racconta tutta la storia. Seguendo le tracce lasciate da accordi, documenti e testimonianze, emerge il percorso che ha trasformato Rick Rosso da sconosciuto a uno dei nomi più discussi della vicenda.";
    spec.durationFrames = 180;
    spec.grain = .018f;
    spec.vignette = .72f;
    spec.cameraPush = .07f;
    spec.fovDegrees = 40.f;
    spec.cameraDistance = 850.f;
    spec.tiltXDegrees = 25.f;
    spec.tiltYDegrees = 12.f;
    spec.rollDegrees = -3.f;
    spec.depthOfField = true;
    spec.scanlines = false;
    return spec;
}

void addHighlight(DocumentEvidenceSpec& spec, const std::string& phrase,
                  const std::string& color, int startFrame) {
    const std::size_t start = spec.body.find(phrase);
    if (start == std::string::npos) throw std::logic_error("highlight phrase not found: " + phrase);
    spec.highlights.push_back({start, start + phrase.size(), color, startFrame, 30, .78f, false});
}

std::vector<DocumentEvidenceSpec> variations() {
    std::vector<DocumentEvidenceSpec> specs;
    struct Variation {
        const char* suffix;
        float pitch, yaw, roll, distance;
        float orbitYaw, orbitPitch, panX, panY, push;
        const char* first, *second;
    };
    const Variation variants[] = {
        {"_story_01_orbit_sinistra", 17.f, -7.f, -.8f, 1500.f,  1.5f, -.3f,  0.f,  0.f,  0.f,
         "scalata costruita passo dopo passo", "una rete di contatti"},
        {"_story_02_orbit_destra",   19.f,  7.f,  .8f, 1480.f, -1.4f,  .3f,  0.f,  0.f,  0.f,
         "decisioni rischiose", "porte decisive"},
        {"_story_03_pan_lento",      16.f, -4.f, -.4f, 1530.f,  0.f,   0.f, 20.f, -3.f,  0.f,
         "occasioni colte al momento giusto", "il successo non racconta tutta la storia"},
        {"_story_04_dolly_in",       18.f,  3.f,  .3f, 1510.f,  0.f,   0.f,  0.f,  0.f, .018f,
         "una rete di contatti", "accordi, documenti e testimonianze"},
        {"_story_05_dolly_out",      20.f, -6.f, -.9f, 1540.f,  0.f,   0.f,  0.f,  0.f,-.018f,
         "il successo non racconta tutta la storia", "il percorso che ha trasformato Rick Rosso"},
        {"_story_06_orbit_diagonale",18.f,  5.f, 1.0f, 1490.f, -1.8f, -.25f, 0.f, 0.f, 0.f,
         "da sconosciuto", "uno dei nomi più discussi della vicenda"},
        {"_story_07_pan_verticale",  17.f,  2.f, -.2f, 1520.f,  0.f,  0.f, -6.f, 14.f, 0.f,
         "scalata costruita passo dopo passo", "il percorso che ha trasformato Rick Rosso"},
        {"_story_08_orbit_morbida",  21.f, -3.f,  .6f, 1500.f,  1.2f, .35f,  0.f,  0.f, 0.f,
         "decisioni rischiose", "occasioni colte al momento giusto"},
        {"_story_09_tilt_minimo",    15.f,  6.f, -.7f, 1550.f, -1.0f, -.2f, 0.f, 0.f, 0.f,
         "porte decisive", "accordi, documenti e testimonianze"},
        {"_story_10_drift",          19.f, -2.f,  .4f, 1535.f,  0.f,   0.f, 15.f, 3.f, 0.f,
         "da sconosciuto", "uno dei nomi più discussi della vicenda"}
    };
    for (std::size_t i = 0; i < std::size(variants); ++i) {
        const Variation& v = variants[i];
        auto spec = archiveMacro();
        spec.variantSuffix = v.suffix;
        spec.cameraDistance = v.distance;
        spec.fovDegrees = 40.f;
        spec.tiltXDegrees = v.pitch;
        spec.tiltYDegrees = v.yaw;
        spec.rollDegrees = v.roll;
        spec.cameraOrbitYawDegrees = v.orbitYaw;
        spec.cameraOrbitPitchDegrees = v.orbitPitch;
        spec.cameraPanX = v.panX;
        spec.cameraPanY = v.panY;
        spec.cameraPush = v.push;
        spec.depthOfField = true;
        spec.highlights.clear();
        addHighlight(spec, v.first, i % 2 == 0 ? "#69BC43" : "#F6EB50", 24);
        addHighlight(spec, v.second, i % 2 == 0 ? "#F6EB50" : "#69BC43", 70);
        specs.push_back(std::move(spec));
    }
    return specs;
}
}

int main(int argc, char** argv) try {
    if (argc != 2) throw std::runtime_error("usage: chronontemplate_emit_user_reference_recreations <output-dir>");
    const fs::path out = fs::absolute(argv[1]);
    fs::create_directories(out);
    writePlan(out, pillPress());
    writePlan(out, archiveMacro());
    for (const auto& spec : variations()) writePlan(out, spec);
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
