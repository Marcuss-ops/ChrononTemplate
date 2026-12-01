#include "chronontemplate/important_phrases/ImportantPhrasePack.hpp"

namespace chronontemplate {

    ClassicPhraseStyle classicPhraseStyle() {
        // The single important-phrase look, shared by every family. Consumers
        // render it through Chronon3D's one glow effect; nothing downstream
        // restates these values.
        return ClassicPhraseStyle{};
    }

    ClassicPhraseStyle documentaryWhiteGlowPhraseStyle() {
        ClassicPhraseStyle style;
        style.font = "assets/fonts/HelveticaNeue-Bold.otf";
        style.font_size = 124.f;
        style.box = {1700.f, 360.f};
        style.background = {0.f, 0.f, 0.f, 1.f};
        style.fill = "#FFFFFF";
        style.stroke_width = 0.f;
        style.glow = "#FFFFFF";
        style.glow_radius = 18.f;
        style.glow_intensity = 0.65f;
        return style;
    }

}// namespace chronontemplate
