#include "Theme.h"

#include "loading/SampleLoader.h"

#include <cmath>

namespace theme
{
namespace
{
constexpr float turn = juce::MathConstants<float>::twoPi;
constexpr float canvasWidth = 1180.0f;
constexpr float fadeSeconds = 0.5f;
constexpr float fastest = 3.0f;
constexpr float brightest = 1.5625f;
constexpr float pace = 1.6f;
constexpr float wash = 0.028f;
constexpr std::array<float, count> light { 0.0f, 0.35f, 1.0f, 0.75f, 0.4f };

struct State
{
    Name now = Name::original;
    Name before = Name::original;
    float fade = 1.0f;
    float brightness = usualBrightness;
    float speed = usualSpeed;
    double flow = 0.0;
    double last = 0.0;
    juce::File file;
};

State& state()
{
    static State s;
    return s;
}

float mixed (float a, float b, float t) { return a + (b - a) * t; }

juce::Colour oklch (float lightness, float chroma, float degrees)
{
    const float angle = juce::degreesToRadians (degrees);
    const float a = chroma * std::cos (angle);
    const float b = chroma * std::sin (angle);
    const auto cube = [] (float v) { return v * v * v; };
    const float l = cube (lightness + 0.3963377774f * a + 0.2158037573f * b);
    const float m = cube (lightness - 0.1055613458f * a - 0.0638541728f * b);
    const float s = cube (lightness - 0.0894841775f * a - 1.291485548f * b);
    const auto shown = [] (float v)
    {
        const float x = juce::jlimit (0.0f, 1.0f, v);
        return x <= 0.0031308f ? 12.92f * x : 1.055f * std::pow (x, 1.0f / 2.4f) - 0.055f;
    };
    return juce::Colour::fromFloatRGBA (shown (4.0767416621f * l - 3.3077115913f * m + 0.2309699292f * s), shown (-1.2684380046f * l + 2.6097574011f * m - 0.3413193965f * s),
                                        shown (-0.0041960863f * l - 0.7034186147f * m + 1.707614701f * s), 1.0f);
}

juce::Point<float> origin (const juce::Component& c)
{
    juce::Point<float> sum;
    for (const auto* p = &c; p != nullptr && p->getComponentID() != canvasId; p = p->getParentComponent())
        sum += p->getPosition().toFloat();
    return sum;
}

juce::Colour shown (juce::Point<float> place, juce::Colour accent)
{
    const auto& s = state();
    const auto colour = shade (s.now, place, accent);
    return s.fade >= 1.0f ? colour : shade (s.before, place, accent).interpolatedWith (colour, s.fade);
}

juce::FillType spread (juce::Rectangle<float> area, float every, const std::function<juce::Colour (juce::Point<float>)>& colour)
{
    const bool wide = area.getWidth() > 1.3f * area.getHeight();
    const bool tall = area.getHeight() > 1.3f * area.getWidth();
    const auto from = wide ? juce::Point<float> (area.getX(), area.getCentreY()) : tall ? juce::Point<float> (area.getCentreX(), area.getY()) : area.getTopLeft();
    const auto to = wide ? juce::Point<float> (area.getRight(), area.getCentreY()) : tall ? juce::Point<float> (area.getCentreX(), area.getBottom()) : area.getBottomRight();
    const int steps = juce::jlimit (2, 48, juce::roundToInt (from.getDistanceFrom (to) / every));
    juce::ColourGradient gradient (colour (from), from, colour (to), to, false);
    for (int i = 1; i < steps; ++i)
    {
        const float t = float (i) / float (steps);
        gradient.addColour (double (t), colour (from + (to - from) * t));
    }
    return juce::FillType (gradient);
}
}

Name chosen() { return state().now; }
float brightness() { return state().brightness; }
float speed() { return state().speed; }
void setBrightness (float v) { state().brightness = juce::jlimit (0.0f, 1.0f, v); }
void setSpeed (float v) { state().speed = juce::jlimit (0.0f, 1.0f, v); }

void choose (Name wanted)
{
    auto& s = state();
    if (wanted == s.now)
        return;
    s.before = s.now;
    s.now = wanted;
    s.fade = 0.0f;
}

juce::File file() { return state().file != juce::File() ? state().file : ekaterina::installedDataFolder().getChildFile ("settings.json"); }
void keepIn (const juce::File& f) { state().file = f; }

void load()
{
    const auto json = juce::JSON::parse (file().loadFileAsString());
    const auto number = [&json] (const char* id, float usual)
    {
        const auto v = json[id];
        const auto n = float (double (v));
        return (v.isDouble() || v.isInt()) && std::isfinite (n) ? juce::jlimit (0.0f, 1.0f, n) : usual;
    };
    auto& s = state();
    const auto wanted = json["theme"].toString();
    s.now = Name::original;
    for (int i = 0; i < count; ++i)
        if (wanted == names[size_t (i)])
            s.now = Name (i);
    s.before = s.now;
    s.fade = 1.0f;
    s.brightness = number ("brightness", usualBrightness);
    s.speed = number ("speed", usualSpeed);
}

void save (Setting setting)
{
    auto json = juce::JSON::parse (file().loadFileAsString());
    if (json.getDynamicObject() == nullptr)
        json = juce::var (new juce::DynamicObject());
    auto* object = json.getDynamicObject();
    switch (setting)
    {
        case Setting::theme: object->setProperty ("theme", names[size_t (state().now)]); break;
        case Setting::brightness: object->setProperty ("brightness", state().brightness); break;
        case Setting::speed: object->setProperty ("speed", state().speed); break;
    }
    file().getParentDirectory().createDirectory();
    file().replaceWithText (juce::JSON::toString (json));
}

void advance()
{
    auto& s = state();
    const double now = juce::Time::getMillisecondCounterHiRes();
    const double seconds = juce::jlimit (0.0, 0.1, (now - s.last) / 1000.0);
    s.last = now;
    s.fade = std::min (1.0f, s.fade + float (seconds) / fadeSeconds);
    if (s.now != Name::original)
        s.flow += seconds * double (pace * fastest * s.speed);
}

bool isPlain() { return state().now == Name::original && state().fade >= 1.0f; }
bool isMoving() { return state().fade < 1.0f || (state().now != Name::original && state().speed > 0.0f); }

float strength()
{
    const auto& s = state();
    return brightest * s.brightness * mixed (light[size_t (s.before)], light[size_t (s.now)], s.fade);
}

juce::Colour shade (Name name, juce::Point<float> place, juce::Colour accent)
{
    const float x = place.x / canvasWidth;
    const float y = place.y / canvasWidth;
    const double flow = state().flow;
    const auto wave = [flow] (double rate) { return float (std::fmod (flow * rate, juce::MathConstants<double>::twoPi)); };
    const auto cycle = [flow] (double rate) { return float (std::fmod (flow * rate, 1.0)); };
    switch (name)
    {
        case Name::original:
            return accent;
        case Name::rainbow:
            return oklch (0.76f, 0.165f, 360.0f * (1.05f * x + 0.4f * y - cycle (0.07)));
        case Name::neon:
        {
            const float u = 0.5f + 0.5f * std::sin (turn * (0.85f * x + 0.55f * y - cycle (0.09)));
            return oklch (mixed (0.68f, 0.87f, u * u), mixed (0.29f, 0.16f, u), mixed (342.0f, 196.0f, u));
        }
        case Name::psychedelic:
        {
            const float a = std::sin (7.0f * x + wave (0.5) + 2.2f * std::sin (5.0f * y - wave (0.4)));
            const float b = std::sin (9.0f * y - wave (0.35) + 2.4f * std::sin (6.0f * x + wave (0.3) + a));
            return oklch (0.75f + 0.07f * b, 0.2f, 360.0f * (0.38f * a + 0.3f * b + cycle (0.05)));
        }
        case Name::holo:
            return oklch (0.87f + 0.04f * std::sin (16.0f * x - 9.0f * y + wave (1.0)), 0.085f,
                          265.0f + 95.0f * std::sin (7.0f * x + 4.5f * y - wave (0.5)) + 35.0f * std::sin (17.0f * x - 11.0f * y + wave (0.8)));
    }
    return accent;
}

juce::Colour at (const juce::Component& c, juce::Point<float> point, juce::Colour accent) { return isPlain() ? accent : shown (origin (c) + point, accent); }

juce::FillType ink (const juce::Component& c, juce::Rectangle<float> area, juce::Colour accent, float alpha, const Change& change)
{
    const auto finished = [&] (juce::Colour colour) { return (change != nullptr ? change (colour) : colour).withAlpha (alpha); };
    if (isPlain())
        return juce::FillType (finished (accent));
    const auto from = origin (c);
    return spread (area, 14.0f, [&] (juce::Point<float> p) { return finished (shown (from + p, accent)); });
}

juce::Colour lit (juce::Colour base, juce::Colour colour)
{
    const float amount = wash * strength();
    return juce::Colour::fromFloatRGBA (std::min (1.0f, base.getFloatRed() + amount * colour.getFloatRed()), std::min (1.0f, base.getFloatGreen() + amount * colour.getFloatGreen()),
                                        std::min (1.0f, base.getFloatBlue() + amount * colour.getFloatBlue()), base.getFloatAlpha());
}

juce::FillType surface (const juce::Component& c, juce::Rectangle<float> area, juce::Colour base, juce::Colour accent)
{
    if (isPlain())
        return juce::FillType (base);
    const auto from = origin (c);
    return spread (area, 24.0f, [&] (juce::Point<float> p) { return lit (base, shown (from + p, accent)); });
}

void glow (juce::Graphics& g, const juce::Component& c, const juce::Path& path, juce::Rectangle<float> area, juce::Colour accent, float reach)
{
    const float amount = strength();
    if (amount < 0.01f)
        return;
    for (const auto& [part, alpha] : std::initializer_list<std::pair<float, float>> { { 1.0f, 0.05f }, { 0.72f, 0.07f }, { 0.46f, 0.1f } })
    {
        g.setFillType (ink (c, area, accent, std::min (0.4f, alpha * amount)));
        g.strokePath (path, juce::PathStrokeType (2.0f * reach * part, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}
}
