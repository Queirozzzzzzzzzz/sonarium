#include "ui/themes/Icons.h"

#include <map>

namespace sonarium::icons {

namespace {

/** Bodies on a 24x24 canvas. `{gold}`, `{blue}`, `{green}`, `{red}`, `{steel}` and `{paper}` are fills with a
    matching outline; `[blue]` and so on are outline-only strokes. */
const char* bodyOf(Icon icon) {
    switch (icon) {
        case Icon::play: return R"x(<path {green} d="M7 4.5l12 7.5-12 7.5z"/>)x";
        case Icon::pause: return R"x(<rect {blue} x="6" y="5" width="4.5" height="14" rx="1"/><rect {blue} x="13.5" y="5" width="4.5" height="14" rx="1"/>)x";
        case Icon::stop: return R"x(<rect {blue} x="6" y="6" width="12" height="12" rx="1.5"/>)x";
        case Icon::record: return R"x(<circle {red} cx="12" cy="12" r="6.5"/>)x";
        case Icon::loop: return R"x(<path [blue] d="M4 12V9.5A3.5 3.5 0 017.500 6H19M16 3l3 3-3 3M20 12v2.500a3.500 3.500 0 01-3.500 3.500H5M8 15l-3 3 3 3"/>)x";
        case Icon::metronome: return R"x(<path {gold} d="M9 3.500h6l3.500 17h-13z"/><path [steel] d="M12 16l6-10"/><path [gold] d="M7 16h10"/>)x";
        case Icon::pattern: return R"x(<rect {blue} x="3" y="4" width="5" height="7" rx="1"/><rect {blue} x="9.500" y="4" width="5" height="7" rx="1"/><rect {paper} x="16" y="4" width="5" height="7" rx="1"/><rect {paper} x="3" y="13" width="5" height="7" rx="1"/><rect {blue} x="9.500" y="13" width="5" height="7" rx="1"/><rect {paper} x="16" y="13" width="5" height="7" rx="1"/>)x";
        case Icon::song: return R"x(<rect {green} x="3" y="4" width="9" height="4.500" rx="1"/><rect {blue} x="8" y="10" width="13" height="4.500" rx="1"/><rect {gold} x="5" y="16" width="8" height="4.500" rx="1"/>)x";
        case Icon::playlist: return R"x(<rect {paper} x="2.500" y="3.500" width="19" height="17" rx="2"/><rect {green} x="5" y="6" width="7" height="3" rx=".8"/><rect {blue} x="9" y="10.500" width="10" height="3" rx=".8"/><rect {gold} x="5" y="15" width="9" height="3" rx=".8"/>)x";
        case Icon::pianoRoll: return R"x(<rect {paper} x="2.500" y="3.500" width="19" height="17" rx="2"/><path fill="#3b5268" stroke="none" d="M3 6h5v2.500H3zM3 11h5v2.500H3zM3 16h5v2.500H3z"/><rect {green} x="10" y="6" width="5" height="3" rx=".8"/><rect {green} x="14" y="10.500" width="6" height="3" rx=".8"/><rect {green} x="10" y="15" width="7" height="3" rx=".8"/>)x";
        case Icon::channelRack: return R"x(<rect {paper} x="2.500" y="3.500" width="19" height="17" rx="2"/><circle {gold} cx="6" cy="8" r="1.700"/><circle {gold} cx="6" cy="16" r="1.700"/><rect {blue} x="9.500" y="6" width="2.600" height="4" rx=".6"/><rect {red} x="13" y="6" width="2.600" height="4" rx=".6"/><rect {blue} x="16.500" y="6" width="2.600" height="4" rx=".6"/><rect {red} x="9.500" y="14" width="2.600" height="4" rx=".6"/><rect {blue} x="13" y="14" width="2.600" height="4" rx=".6"/><rect {red} x="16.500" y="14" width="2.600" height="4" rx=".6"/>)x";
        case Icon::mixer: return R"x(<path [steel] d="M6 3v18M12 3v18M18 3v18"/><rect {blue} x="3.500" y="12" width="5" height="4" rx="1"/><rect {green} x="9.500" y="6" width="5" height="4" rx="1"/><rect {gold} x="15.500" y="14" width="5" height="4" rx="1"/>)x";
        case Icon::browser: return R"x(<path {gold} d="M2.500 6.500a1.500 1.500 0 011.500-1.500h5l2 2.500h8.500a1.500 1.500 0 011.500 1.500v9a1.500 1.500 0 01-1.500 1.500H4a1.500 1.500 0 01-1.500-1.500z"/><circle {blue} cx="15.500" cy="14" r="3.500"/><path [steel] d="M18 16.500l3.500 3.500"/>)x";
        case Icon::newFile: return R"x(<path {paper} d="M6 2.500h8.500L19 7v14.500H6z"/><path {paper} d="M14.500 2.500V7H19"/><path [green] stroke-width="2.200" d="M12.500 11v7M9 14.500h7"/>)x";
        case Icon::open: return R"x(<path {gold} d="M2.500 19V5.500h6l2 2.500H19v3"/><path {gold} d="M5.500 11H22l-3 8.500H2.500z"/>)x";
        case Icon::save: return R"x(<path {blue} d="M3.500 3.500h14l3 3v14h-17z"/><rect {paper} x="7" y="3.500" width="9" height="6"/><rect {paper} x="6.500" y="12.500" width="11" height="8"/>)x";
        case Icon::undo: return R"x(<path [blue] stroke-width="2.200" d="M8 5L3.500 9.500 8 14M4 9.500h10a5.500 5.500 0 010 11h-3"/>)x";
        case Icon::redo: return R"x(<path [blue] stroke-width="2.200" d="M16 5l4.500 4.500L16 14M20 9.500H10a5.500 5.500 0 000 11h3"/>)x";
        case Icon::folder: return R"x(<path {gold} d="M2.500 6.500A1.500 1.500 0 014 5h5l2 2.500h9A1.500 1.500 0 0121.500 9v9a1.500 1.500 0 01-1.500 1.500H4A1.500 1.500 0 012.500 18z"/>)x";
        case Icon::audioFile: return R"x(<path {paper} d="M5 2.500h9.500L19 7v14.500H5z"/><path [blue] d="M8 13v3M10.200 10.500v8M12.400 12v5M14.600 9.500v10M16.500 13v3"/>)x";
        case Icon::midiFile: return R"x(<path {paper} d="M5 2.500h9.500L19 7v14.500H5z"/><path {green} d="M10 17.500V10l5-1v7"/><circle {green} cx="8.700" cy="17.500" r="1.600"/><circle {green} cx="13.700" cy="16" r="1.600"/>)x";
        case Icon::projectFile: return R"x(<path {paper} d="M5 2.500h9.500L19 7v14.500H5z"/><path {blue} d="M12 9.500c0 0-3.500 4-3.500 6a3.500 3.500 0 007 0c0-2-3.500-6-3.500-6z"/>)x";
        case Icon::plus: return R"x(<path [green] stroke-width="2.600" d="M12 5v14M5 12h14"/>)x";
        case Icon::minus: return R"x(<path [blue] stroke-width="2.600" d="M5 12h14"/>)x";
        case Icon::close: return R"x(<path [red] stroke-width="2.400" d="M6 6l12 12M18 6L6 18"/>)x";
        case Icon::settings: return R"x(<path {steel} d="M10 2.500h4l.6 2.700 1.900.8 2.400-1.400 2.700 2.800-1.400 2.300.8 2 2.500.6v3.600l-2.600.6-.8 1.900 1.400 2.300-2.700 2.700-2.300-1.400-1.900.8-.6 2.600h-4l-.6-2.600-1.900-.8-2.300 1.400-2.700-2.700 1.400-2.300-.8-1.900L.600 15.900v-3.600l2.500-.6.8-2-1.400-2.300 2.700-2.800 2.300 1.400 1.900-.8z" transform="translate(1.200 .3) scale(.9)"/><circle {paper} cx="12" cy="12.800" r="3.200"/>)x";
        case Icon::pencil: return R"x(<path {gold} d="M4 20l1-4.500L16 4.500l3.500 3.500L8.500 19z"/><path {red} d="M16 4.500l1.500-1.500a1.200 1.200 0 011.700 0l1.800 1.800a1.200 1.200 0 010 1.700L19.500 8z"/>)x";
        case Icon::select: return R"x(<path [blue] stroke-dasharray="3 2" d="M4 4h12v12H4z"/><path {paper} d="M11 10l9 4-4 1.500L14.500 20z"/>)x";
        case Icon::slice: return R"x(<path {steel} d="M4 15.500L17 3c2.500 1.500 3 4 1 6.500L9 18z"/><path [red] stroke-dasharray="2.500 2" d="M4 21h16"/>)x";
        case Icon::erase: return R"x(<path {red} d="M8 19.500l-4.500-4.500L13 5.500l6.500 6.500-7.500 7.500z"/><path {paper} d="M8 19.500l-4.500-4.500 4-4 6.500 6.500-2 2z"/>)x";
        case Icon::mute: return R"x(<path {steel} d="M3 9h4l5-4.500v15L7 15H3z"/><path [red] stroke-width="2" d="M15 9l6 6M21 9l-6 6"/>)x";
        case Icon::magnet: return R"x(<path {red} d="M4 4h5v8.500a3 3 0 006 0V4h5v8.500a8 8 0 01-16 0z"/><path {paper} d="M4 4h5v3.500H4zM15 4h5v3.500h-5z"/>)x";
        case Icon::synth: return R"x(<rect {steel} x="2.500" y="5" width="19" height="14" rx="1.500"/><circle {blue} cx="6.500" cy="8.500" r="1.500"/><circle {blue} cx="11" cy="8.500" r="1.500"/><circle {gold} cx="15.500" cy="8.500" r="1.500"/><path {paper} d="M4 12h16v5.500H4z"/><path fill="#3b5268" stroke="none" d="M6.500 12h1.700v3H6.500zM9.700 12h1.700v3H9.700zM14 12h1.700v3H14z"/>)x";
        case Icon::drum: return R"x(<path {red} d="M3 9v7c0 2 4 4 9 4s9-2 9-4V9"/><ellipse {paper} cx="12" cy="9" rx="9" ry="3.700"/><path [gold] stroke-width="1.800" d="M5 2.500l6 5.500M19 2.500l-6 5.500"/>)x";
        case Icon::plugin: return R"x(<path {green} d="M7 9h10v4a5 5 0 01-10 0z"/><path [steel] stroke-width="2.200" d="M9.500 9V4M14.500 9V4M12 18v4"/>)x";
        case Icon::effect: return R"x(<path {blue} d="M12 2.500l2.300 6.200 6.200 2.300-6.200 2.300L12 19.500l-2.300-6.200L3.500 11l6.200-2.300z"/><path {gold} d="M19 15l1 2.500 2.500 1-2.500 1L19 22l-1-2.500-2.500-1 2.500-1z"/>)x";
        case Icon::search: return R"x(<circle {blue} cx="10" cy="10" r="6"/><path [steel] stroke-width="2.800" d="M14.700 14.700L20.500 20.500"/>)x";
        case Icon::refresh: return R"x(<path [green] stroke-width="2.200" d="M19.500 12a7.500 7.500 0 11-2.300-5.400M19.500 3.500v4.500H15"/>)x";
        case Icon::note: return R"x(<path {blue} d="M9 18V6l10-2v11.500" fill-opacity="0"/><circle {blue} cx="6.500" cy="18" r="2.700"/><circle {blue} cx="16.500" cy="15.500" r="2.700"/>)x";
        case Icon::sun: return R"x(<circle {gold} cx="12" cy="12" r="4.500"/><path [gold] stroke-width="2" d="M12 2v2.500M12 19.500V22M2 12h2.500M19.500 12H22M5 5l1.700 1.700M17.300 17.300L19 19M19 5l-1.700 1.700M6.700 17.300L5 19"/>)x";
        case Icon::moon: return R"x(<path {gold} d="M20 14.500A8.500 8.500 0 119.500 4a7 7 0 0010.500 10.500z"/>)x";
        case Icon::keyboard: return R"x(<rect {steel} x="2" y="6" width="20" height="12" rx="2"/><path stroke="#24384c" stroke-width="1.600" fill="none" d="M5 9.500h1.500M8.500 9.500H10M12 9.500h1.500M15.500 9.500H17M6.500 12.500H8M10 12.500h1.500M13.500 12.500H15M17 12.500h1.500M8 15.300h8"/>)x";
        case Icon::microphone: return R"x(<rect {steel} x="9" y="2.500" width="6" height="11" rx="3"/><path [blue] stroke-width="1.900" d="M5.500 11a6.500 6.500 0 0013 0M12 17.500V21M8.500 21.500h7"/>)x";
        case Icon::exportAudio: return R"x(<path {paper} d="M4 2.500h9.500L18 7v14.500H4z"/><path [blue] d="M7 13v3M9 10.500v8M11 12v5"/><path {green} d="M13 13h5V9.500l5 5.500-5 5.500V17h-5z"/>)x";
        case Icon::piano: return R"x(<rect {paper} x="3" y="4" width="18" height="16" rx="1.500"/><path stroke="#7690a6" stroke-width="1" d="M9 4v16M15 4v16"/><path fill="#2b3f52" stroke="none" d="M7 4h4v9H7zM13 4h4v9h-4z"/>)x";
        case Icon::chevronDown: return R"x(<path [steel] stroke-width="2.200" d="M6 9.500l6 6 6-6"/>)x";
        case Icon::up: return R"x(<path [blue] stroke-width="2.200" d="M6 14.500l6-6 6 6"/>)x";
        case Icon::down: return R"x(<path [blue] stroke-width="2.200" d="M6 9.500l6 6 6-6"/>)x";
        case Icon::power: return R"x(<path [green] stroke-width="2.200" d="M12 3v8M7 6a7.500 7.500 0 1010 0"/>)x";
        case Icon::bubble: return R"x(<circle {blue} cx="12" cy="12" r="9"/><ellipse cx="8.800" cy="7.800" rx="3" ry="1.800" transform="rotate(-35 8.800 7.800)" fill="#fff" fill-opacity=".85" stroke="none"/>)x";
        case Icon::count: break;
    }
    return "";
}

struct Ink { const char* name; const char* light; const char* middle; const char* deep; const char* outline; const char* outlineOnDark; };
constexpr Ink inks[] = {
    { "gold", "#fff3b8", "#f7cf5a", "#e3a520", "#9a6a08", "#ffe08a" },
    { "paper", "#ffffff", "#eef6fd", "#c3dcf2", "#4d7ea3", "#a4dcff" },
    { "blue", "#d4f0ff", "#5db8f0", "#1877c4", "#17669f", "#a4dcff" },
    { "green", "#e2fbc8", "#7fd063", "#2f9440", "#25762f", "#a5eb8f" },
    { "red", "#ffd5cc", "#f27563", "#c23324", "#a62c1d", "#ffa696" },
    { "steel", "#ffffff", "#d3dfe8", "#93a9bc", "#4f6a82", "#cfe0ee" },
};

juce::String document(Icon icon, bool colourful, bool dark, juce::Colour single) {
    juce::String defs, body(bodyOf(icon));
    const auto plain = "#" + single.toDisplayString(false);
    for (const auto& ink : inks) {
        const juce::String name(ink.name);
        const juce::String outline = colourful ? juce::String(dark ? ink.outlineOnDark : ink.outline) : plain;
        if (colourful)
            defs << "<linearGradient id=\"" << name << "\" x1=\"0\" y1=\"0\" x2=\"0\" y2=\"1\"><stop offset=\"0\" stop-color=\"" << ink.light
                 << "\"/><stop offset=\".5\" stop-color=\"" << ink.middle << "\"/><stop offset=\"1\" stop-color=\"" << ink.deep << "\"/></linearGradient>";
        const auto fill = colourful ? "fill=\"url(#" + name + ")\"" : "fill=\"" + plain + "\" fill-opacity=\".22\"";
        body = body.replace("{" + name + "}", fill + " stroke=\"" + outline + "\"")
                   .replace("[" + name + "]", "fill=\"none\" stroke=\"" + outline + "\"");
    }
    if (! colourful)
        body = body.replace("#3b5268", plain).replace("#24384c", plain).replace("#7690a6", plain).replace("#2b3f52", plain);
    return "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\"><defs>" + defs + "</defs><g stroke-width=\""
         + juce::String(colourful ? "1.1" : "1.6") + "\" stroke-linecap=\"round\" stroke-linejoin=\"round\">" + body + "</g></svg>";
}

const juce::Drawable* cached(Icon icon, bool colourful, bool dark, juce::Colour single) {
    static std::map<std::tuple<int, bool, bool, juce::uint32>, std::unique_ptr<juce::Drawable>> cache;
    auto& entry = cache[{ (int) icon, colourful, dark, colourful ? 0u : single.getARGB() }];
    if (entry == nullptr)
        entry = juce::Drawable::createFromSVGString(document(icon, colourful, dark, single));
    return entry.get();
}

void drawIn(juce::Graphics& g, const juce::Drawable* d, juce::Rectangle<float> r, float opacity) {
    if (d == nullptr)
        return;
    const float size = juce::jmin(r.getWidth(), r.getHeight());
    r = r.withSizeKeepingCentre(size, size);
    d->draw(g, opacity, juce::AffineTransform::scale(size / 24.0f).translated(r.getX(), r.getY()));
}

} // namespace

void draw(juce::Graphics& g, Icon icon, juce::Rectangle<float> r, const Theme& t, float opacity) {
    drawIn(g, cached(icon, t.aero, t.dark, t.aero ? juce::Colours::black : t.accent), r, opacity);
}

void draw(juce::Graphics& g, Icon icon, juce::Rectangle<float> r, juce::Colour colour) {
    drawIn(g, cached(icon, false, false, colour.withAlpha(1.0f)), r, colour.getFloatAlpha());
}

std::unique_ptr<juce::Drawable> create(Icon icon, const Theme& t) {
    return juce::Drawable::createFromSVGString(document(icon, t.aero, t.dark, t.accent));
}

void drawLogo(juce::Graphics& g, juce::Rectangle<float> r) {
    // A water drop carrying a waveform, on Aerium's sky-blue tile.
    static const auto logo = juce::Drawable::createFromSVGString(R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1024 1024"><defs>
<linearGradient id="bg" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#c4f3f0"/><stop offset=".55" stop-color="#3fc1d6"/><stop offset="1" stop-color="#1377b8"/></linearGradient>
<linearGradient id="drop" x1="0" y1="0" x2=".3" y2="1"><stop offset="0" stop-color="#ffffff"/><stop offset="1" stop-color="#cdf1fb"/></linearGradient>
<linearGradient id="leaf" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#a8e27a"/><stop offset="1" stop-color="#2f9f5a"/></linearGradient>
<linearGradient id="sea" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#4bbdf0"/><stop offset="1" stop-color="#1166ad"/></linearGradient>
<linearGradient id="gloss" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#ffffff" stop-opacity=".78"/><stop offset="1" stop-color="#ffffff" stop-opacity=".05"/></linearGradient></defs>
<rect x="48" y="48" width="928" height="928" rx="220" fill="url(#bg)"/>
<path d="M512 170C512 170 262 462 262 634c0 140 112 236 250 236s250-96 250-236C762 462 512 170 512 170z" fill="url(#drop)"/>
<g stroke-linecap="round" stroke-width="44" fill="none"><path d="M360 622v64" stroke="url(#sea)"/><path d="M436 560v188" stroke="#2f9fd8"/><path d="M512 470v300" stroke="#3fae6a"/><path d="M588 550v200" stroke="#2f9fd8"/><path d="M664 616v76" stroke="#1f86c6"/></g>
<path d="M96 270C96 160 180 80 290 80h444c110 0 194 80 194 190 0 90-190 150-416 150S96 360 96 270z" fill="url(#gloss)"/></svg>)svg");
    if (logo != nullptr)
        logo->draw(g, 1.0f, juce::AffineTransform::scale(r.getWidth() / 1024.0f).translated(r.getX(), r.getY()));
}

} // namespace sonarium::icons
