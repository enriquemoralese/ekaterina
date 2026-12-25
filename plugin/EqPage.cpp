#include "EqPage.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr float lowestHz = 20.0f;
constexpr float highestHz = 20000.0f;
constexpr float tallest = ekaterina::eqReach;
constexpr float edge = 0.5f;
constexpr float surgical = 12.0f;
constexpr float side = 8.0f;
constexpr float foot = 20.0f;
constexpr float head = 6.0f;
constexpr float reach = 14.0f;
constexpr float tilt = 4.5f;
constexpr int headerHeight = 38;
constexpr int bandCount = int (ekaterina::eqBandCount);
const std::array<const char*, ekaterina::eqBandCount> bandNames { "Low Cut", "Low Shelf", "Bell 1", "Bell 2", "Bell 3", "Bell 4", "High Shelf", "High Cut" };

juce::String bandId (int band, const char* field) { return "eq" + juce::String (band + 1) + field; }

template <typename Do>
void forEachKnob (Do&& act)
{
    for (size_t i = ekaterina::indexOf (ekaterina::Extra::eq); i < ekaterina::parameterDescriptions.size(); ++i)
        act (ekaterina::parameterDescriptions[i]);
}

bool isLowOrHighCut (int band) { return ekaterina::isCut (ekaterina::eqShape (size_t (band))); }
bool isBell (int band) { return ekaterina::eqShape (size_t (band)) == ekaterina::EqShape::bell; }

float plain (const juce::RangedAudioParameter& p) { return p.convertFrom0to1 (p.getValue()); }

juce::String hertz (float hz)
{
    return hz >= 1000.0f ? juce::String (hz / 1000.0f, hz >= 10000.0f ? 1 : 2) + " kHz" : juce::String (juce::roundToInt (hz)) + " Hz";
}
}

const std::vector<EqPreset>& EqPreset::all()
{
    static const std::vector<EqPreset> list {
        { "Low Cut", { { "eq1On", 1.0f }, { "eq1Freq", 100.0f } } },
        { "High Cut", { { "eq8On", 1.0f }, { "eq8Freq", 6000.0f } } },
        { "Room for the 808", { { "eq1On", 1.0f }, { "eq1Freq", 120.0f }, { "eq3Freq", 250.0f }, { "eq3Gain", -2.5f } } },
        { "Room for Vocals", { { "eq1On", 1.0f }, { "eq1Freq", 60.0f }, { "eq1Slope", 0.0f }, { "eq3Freq", 400.0f }, { "eq3Gain", -1.5f }, { "eq5Freq", 2500.0f }, { "eq5Gain", -3.5f }, { "eq5Q", 0.7071f } } },
        { "Less Mud", { { "eq1On", 1.0f }, { "eq1Freq", 40.0f }, { "eq1Slope", 0.0f }, { "eq3Freq", 300.0f }, { "eq3Gain", -4.0f } } },
        { "Air", { { "eq5Freq", 3500.0f }, { "eq5Gain", -1.0f }, { "eq7Freq", 10000.0f }, { "eq7Gain", 4.0f } } },
        { "Old Radio", { { "eq1On", 1.0f }, { "eq1Freq", 400.0f }, { "eq4Freq", 1200.0f }, { "eq4Gain", 4.0f }, { "eq8On", 1.0f }, { "eq8Freq", 3200.0f } } },
    };
    return list;
}

void EqPreset::flatten (Processor& p)
{
    EqPreset { "", { { "eq", plain (knobParameter (p, "eq")) } } }.apply (p);
}

void EqPreset::apply (Processor& p) const
{
    const bool turnsOn = *name != 0;
    forEachKnob ([&] (const auto& d)
    {
        auto& parameter = knobParameter (p, d.id);
        float wanted = turnsOn && std::string_view (d.id) == "eq" ? 1.0f : d.range.defaultValue;
        for (const auto& [id, value] : knobs)
            if (std::string_view (d.id) == id)
                wanted = value;
        if (std::abs (parameter.getValue() - parameter.convertTo0to1 (wanted)) > 1.0e-6f)
            setWithGesture (parameter, wanted);
    });
}

bool EqPreset::isIn (const Processor& p) const
{
    bool same = true;
    forEachKnob ([&] (const auto& d)
    {
        if (std::string_view (d.id) == "eq")
            return;
        float wanted = d.range.defaultValue;
        for (const auto& [id, value] : knobs)
            if (std::string_view (d.id) == id)
                wanted = value;
        same = same && std::abs (p.knob (d.id) - wanted) <= 1.0e-3f * std::max (1.0f, std::abs (wanted));
    });
    return same;
}

bool Spectrum::follow (const Scope& scope, double sampleRate, float seconds)
{
    const auto now = scope.written();
    const bool heard = now != seen;
    seen = now;
    still = heard ? 0.0f : still + seconds;
    std::array<float, size_t (columns)> target;
    target.fill (lowest);
    if (still < 0.25f && sampleRate > 0.0 && scope.holds (length))
    {
        if (window.empty())
            for (int i = 0; i < length; ++i)
                window.push_back (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * float (i) / float (length)));
        std::fill (power.begin(), power.end(), 0.0f);
        for (int c = 0; c < 2; ++c)
        {
            scope.read (c, time.data(), length);
            juce::FloatVectorOperations::multiply (time.data(), window.data(), length);
            fourier.forward (time.data(), bins.data());
            for (int i = 1; i < length / 2; ++i)
                power[size_t (i)] += bins[size_t (i)] * bins[size_t (i)] + bins[size_t (i + length / 2)] * bins[size_t (i + length / 2)];
        }
        const float perBin = float (sampleRate) / float (length);
        const float unit = 2.0f / (float (length) * float (length));
        const float half = std::pow (highestHz / lowestHz, 0.5f / float (columns - 1));
        for (int i = 0; i < columns; ++i)
        {
            const float hz = lowestHz * std::pow (highestHz / lowestHz, float (i) / float (columns - 1));
            const float from = hz / half / perBin;
            const float to = hz * half / perBin;
            if (to >= float (length / 2 - 1))
                break;
            float most = 0.0f;
            const auto reading = [this] (float bin) { const int b = int (bin); const float t = bin - float (b); return power[size_t (b)] + t * (power[size_t (b + 1)] - power[size_t (b)]); };
            most = std::max (reading (from), reading (to));
            for (int b = int (std::ceil (from)); b <= int (to); ++b)
                most = std::max (most, power[size_t (b)]);
            target[size_t (i)] = juce::jlimit (lowest, 0.0f, 10.0f * std::log10 (unit * most + 1.0e-12f) + tilt * std::log2 (hz / 1000.0f));
        }
    }
    bool changed = false;
    const float rise = 1.0f - std::exp (-seconds / 0.03f);
    const float fall = 1.0f - std::exp (-seconds / 0.22f);
    for (size_t i = 0; i < target.size(); ++i)
    {
        const float wanted = std::max (target[i], 0.5f * (target[i > 0 ? i - 1 : 0] + target[std::min (i + 1, target.size() - 1)]));
        const float next = shown[i] + (wanted > shown[i] ? rise : fall) * (wanted - shown[i]);
        changed = changed || std::abs (next - shown[i]) > 0.02f;
        shown[i] = next < lowest + 0.05f ? lowest : next;
    }
    const float peak = std::max (quietest, *std::max_element (shown.begin(), shown.end()));
    const float step = (peak > loudest ? rise : 1.0f - std::exp (-seconds / 1.5f)) * (peak - loudest);
    loudest += step;
    return changed || std::abs (step) > 0.02f;
}

EqGraph::EqGraph (Processor& p) : owner (p)
{
    forEachKnob ([this] (const auto& d) { knobs.push_back (&knobParameter (owner, d.id)); });
    values.resize (knobs.size(), -1.0f);
    setTitle ("EQ curve");
    follow (0.0f);
}

EqGraph::~EqGraph() { release(); }

void EqGraph::choose (int band)
{
    chosen = band;
    repaint();
}

float EqGraph::xOf (float hz) const { return side + std::log (hz / lowestHz) / std::log (highestHz / lowestHz) * (float (getWidth()) - 2.0f * side); }
float EqGraph::hzAt (float x) const { return lowestHz * std::pow (highestHz / lowestHz, (x - side) / (float (getWidth()) - 2.0f * side)); }
float EqGraph::yOf (float decibels) const { return head + (1.0f - float (ekaterina::eqKnob (double (decibels))) / tallest) * 0.5f * (float (getHeight()) - foot - head); }
float EqGraph::knobAt (float y) const
{
    const float at = tallest * (1.0f - (y - head) / (0.5f * (float (getHeight()) - foot - head)));
    return at < edge - tallest ? -tallest : std::min (at, tallest);
}

juce::Point<float> EqGraph::placeOf (int band) const
{
    const float up = isLowOrHighCut (band) ? 20.0f * std::log10 (juce::MathConstants<float>::sqrt2 * plain (knob (band, width))) : float (ekaterina::eqDecibels (double (plain (knob (band, height)))));
    return { xOf (plain (knob (band, frequency))), yOf (up) };
}

void EqGraph::follow (float seconds)
{
    bool changed = spectrum.follow (owner.scope(), owner.songRate(), seconds);
    for (size_t i = 0; i < knobs.size(); ++i)
        if (const float now = plain (*knobs[i]); ! juce::exactlyEqual (now, values[i]))
        {
            values[i] = now;
            changed = true;
        }
    if (changed)
    {
        settings = ekaterina::eqSettings ([this] (size_t i) { return values[i]; });
        repaint();
    }
}

int EqGraph::find (juce::Point<float> at) const
{
    int best = -1;
    float nearest = reach;
    for (int b = 0; b < bandCount; ++b)
        if (const float d = at.getDistanceFrom (placeOf (b)) - (b == chosen ? 0.5f : 0.0f); d < nearest)
        {
            nearest = d;
            best = b;
        }
    return best;
}

void EqGraph::point (int band)
{
    if (hovered != band)
        repaint();
    hovered = band;
    setMouseCursor (band < 0 ? juce::MouseCursor::NormalCursor : juce::MouseCursor::UpDownLeftRightResizeCursor);
}

/** Ends a drag as a single step of undo. */
void EqGraph::release()
{
    if (std::exchange (moved, false))
        for (auto* p : { &power(), &knob (held, on), &knob (held, frequency), &knob (held, isLowOrHighCut (held) ? width : height) })
            p->endChangeGesture();
    held = -1;
}

void EqGraph::change (std::initializer_list<std::pair<juce::RangedAudioParameter*, float>> wanted)
{
    for (const auto& [p, value] : wanted)
        p->beginChangeGesture();
    for (const auto& [p, value] : wanted)
        p->setValueNotifyingHost (p->convertTo0to1 (value));
    for (const auto& [p, value] : wanted)
        p->endChangeGesture();
    follow (0.0f);
}

void EqGraph::mouseMove (const juce::MouseEvent& e) { point (find (e.position)); }

void EqGraph::mouseExit (const juce::MouseEvent&)
{
    if (held < 0)
        point (-1);
}

void EqGraph::mouseDown (const juce::MouseEvent& e)
{
    release();
    const int band = find (e.position);
    if (band < 0)
        return;
    chosen = band;
    point (band);
    repaint();
    if (e.mods.isPopupMenu())
    {
        showMenu (band);
        return;
    }
    held = band;
    last = e.position;
    place = placeOf (band);
}

void EqGraph::mouseDrag (const juce::MouseEvent& e)
{
    if (held < 0 || (! moved && e.getDistanceFromDragStart() < 2))
        return;
    auto& up = knob (held, isLowOrHighCut (held) ? width : height);
    if (! std::exchange (moved, true))
    {
        for (auto* p : { &power(), &knob (held, on), &knob (held, frequency), &up })
            p->beginChangeGesture();
        power().setValueNotifyingHost (1.0f);
        knob (held, on).setValueNotifyingHost (1.0f);
    }
    place += (e.position - last) * (e.mods.isShiftDown() ? 0.15f : 1.0f);
    last = e.position;
    const float hz = juce::jlimit (lowestHz, highestHz, hzAt (place.x));
    const float level = knobAt (place.y);
    knob (held, frequency).setValueNotifyingHost (knob (held, frequency).convertTo0to1 (hz));
    const auto& range = up.getNormalisableRange();
    const float wanted = isLowOrHighCut (held) ? std::pow (10.0f, level / 20.0f) / juce::MathConstants<float>::sqrt2 : ! e.mods.isShiftDown() && std::abs (level) < 0.25f ? 0.0f : level;
    up.setValueNotifyingHost (up.convertTo0to1 (juce::jlimit (range.start, range.end, wanted)));
    follow (0.0f);
}

void EqGraph::mouseUp (const juce::MouseEvent& e)
{
    release();
    point (find (e.position));
}

void EqGraph::mouseDoubleClick (const juce::MouseEvent& e)
{
    release();
    if (e.mods.isPopupMenu() || e.getNumberOfClicks() % 2 != 0)
        return;
    if (const int band = find (e.position); band >= 0)
    {
        const bool turnOn = plain (knob (band, on)) < 0.5f || plain (power()) < 0.5f;
        change ({ { &knob (band, on), turnOn ? 1.0f : 0.0f }, { &power(), turnOn ? 1.0f : plain (power()) } });
        return;
    }
    const float hz = juce::jlimit (lowestHz, highestHz, hzAt (e.position.x));
    int free = -1;
    for (int b = 0; b < bandCount; ++b)
        if (isBell (b) && (plain (knob (b, on)) < 0.5f || std::abs (plain (knob (b, height))) < 0.05f))
            if (free < 0 || std::abs (std::log (plain (knob (b, frequency)) / hz)) < std::abs (std::log (plain (knob (free, frequency)) / hz)))
                free = b;
    if (free < 0)
    {
        owner.showNotice ("All four bells are in use");
        return;
    }
    chosen = free;
    const float level = knobAt (e.position.y);
    change ({ { &power(), 1.0f }, { &knob (free, on), 1.0f }, { &knob (free, frequency), hz }, { &knob (free, height), level }, { &knob (free, width), level < ekaterina::eqStraight ? surgical : 1.0f } });
    point (free);
}

void EqGraph::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (w.isInertial || held >= 0)
        return;
    const int band = find (e.position) >= 0 ? find (e.position) : chosen;
    wheel += (std::abs (w.deltaX) > std::abs (w.deltaY) ? -w.deltaX : w.deltaY) * (w.isReversed ? -1.0f : 1.0f);
    if (std::abs (wheel) < (w.isSmooth ? 0.08f : 0.03f))
        return;
    auto& p = knob (band, width);
    const auto steps = Steps::of (p);
    const double from = Steps::placeOf (steps, p, plain (p));
    const double to = wheel > 0.0f ? std::floor (from + 1.001) : std::ceil (from - 1.001);
    wheel = 0.0f;
    chosen = band;
    change ({ { &p, steps.values[size_t (juce::jlimit (0, int (steps.values.size()) - 1, juce::roundToInt (to)))] } });
    repaint();
}

void EqGraph::showMenu (int band)
{
    const bool isOn = plain (knob (band, on)) > 0.5f;
    juce::PopupMenu menu;
    menu.addSectionHeader (bandNames[size_t (band)]);
    menu.addItem (1, isOn ? "Turn off" : "Turn on");
    menu.addItem (2, "Reset");
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (juce::Rectangle<float> (2.0f, 2.0f).withCentre (placeOf (band)).toNearestInt())), [safe = juce::Component::SafePointer<EqGraph> (this), band, isOn] (int choice)
    {
        if (safe == nullptr || choice == 0)
            return;
        auto& g = *safe;
        if (choice == 1)
            g.change ({ { &g.knob (band, on), isOn ? 0.0f : 1.0f } });
        else
        {
            const auto usual = [] (juce::RangedAudioParameter& p) { return std::pair<juce::RangedAudioParameter*, float> { &p, p.convertFrom0to1 (p.getDefaultValue()) }; };
            g.change ({ usual (g.knob (band, on)), usual (g.knob (band, frequency)), usual (g.knob (band, height)), usual (g.knob (band, width)) });
        }
    });
}

juce::String EqGraph::reading (int band) const
{
    return hertz (plain (knob (band, frequency))) + "   " + knob (band, height).getCurrentValueAsText();
}

/** The spectrum seen from above: every frequency is a line, brighter the louder it is. */
void EqGraph::paintHeat (juce::Graphics& g, juce::Rectangle<float> screen)
{
    {
        juce::Image::BitmapData pixels (heat, juce::Image::BitmapData::writeOnly);
        for (int i = 0; i < Spectrum::columns; ++i)
        {
            const float level = spectrum.glow (i);
            const float x = screen.getX() + screen.getWidth() * float (i) / float (Spectrum::columns - 1);
            const auto base = settings.on ? theme::at (*this, { x, screen.getCentreY() }, accent) : look::quiet;
            const auto hot = base.interpolatedWith (look::text, 0.75f * juce::jlimit (0.0f, 1.0f, (level - 0.75f) / 0.25f));
            pixels.setPixelColour (i, 0, hot.withAlpha (juce::jlimit (0.0f, 1.0f, (settings.on ? 0.63f : 0.35f) * level * level)));
        }
    }
    const juce::Graphics::ScopedSaveState saved (g);
    g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
    g.setOpacity (1.0f);
    g.drawImage (heat, screen, juce::RectanglePlacement::stretchToFit);
}

void EqGraph::paint (juce::Graphics& g)
{
    const float left = side;
    const float right = float (getWidth()) - side;
    const float top = yOf (tallest);
    const float bottom = yOf (float (ekaterina::eqSilence));
    const bool lit = settings.on;
    const float light = theme::strength();
    const auto screen = juce::Rectangle<float>::leftTopRightBottom (left, top, right, bottom);

    g.setFont (look::font (11.0f));
    for (int decade = 10; decade <= 10000; decade *= 10)
        for (int i = 1; i < 10; ++i)
            if (const float hz = float (i * decade); hz > lowestHz && hz < highestHz)
            {
                const bool strong = i == 1 || i == 2 || i == 5;
                g.setColour (strong ? look::line : look::line.withAlpha (0.4f));
                g.fillRect (xOf (hz) - 0.5f, top, 1.0f, bottom - top);
                if (strong)
                {
                    g.setColour (look::quiet.withAlpha (0.8f));
                    g.drawText (hz >= 1000.0f ? juce::String (juce::roundToInt (hz / 1000.0f)) + "k" : juce::String (juce::roundToInt (hz)), juce::Rectangle<float> (40.0f, 16.0f).withCentre ({ xOf (hz), bottom + 11.0f }), juce::Justification::centred);
                }
            }
    for (int level = -24; level <= 24; level += 6)
    {
        g.setColour (level == 0 ? look::line.brighter (0.25f) : look::line.withAlpha (0.6f));
        g.fillRect (left, yOf (float (level)) - 0.5f, right - left, 1.0f);
        g.setColour (look::quiet.withAlpha (0.65f));
        g.drawText ((level > 0 ? "+" : "") + juce::String (level), juce::Rectangle<float> (left + 4.0f, yOf (float (level)) - 14.0f, 30.0f, 13.0f), juce::Justification::centredLeft);
    }

    g.drawText ("Muted", juce::Rectangle<float> (left + 4.0f, bottom + 3.0f, 40.0f, 16.0f), juce::Justification::centredLeft);

    const auto columnX = [&] (int i) { return left + float (i) * (right - left) / float (Spectrum::columns - 1); };
    paintHeat (g, screen);
    juce::Path sound;
    bool any = false;
    sound.startNewSubPath (left, bottom);
    for (int i = 0; i < Spectrum::columns; ++i)
    {
        any = any || spectrum.at (i) > Spectrum::lowest;
        sound.lineTo (columnX (i), bottom + (top - bottom) * (spectrum.at (i) - Spectrum::lowest) / -Spectrum::lowest);
    }
    sound.lineTo (right, bottom);
    sound.closeSubPath();
    if (any)
    {
        g.setFillType (lit ? theme::ink (*this, screen, accent, 0.17f + 0.08f * light) : juce::FillType (look::quiet.withAlpha (0.13f)));
        g.fillPath (sound);
        const juce::Graphics::ScopedSaveState saved (g);
        g.reduceClipRegion (screen.withTrimmedBottom (1.0f).toNearestInt());
        g.setFillType (lit ? theme::ink (*this, screen, accent, 0.6f) : juce::FillType (look::quiet.withAlpha (0.45f)));
        g.strokePath (sound, juce::PathStrokeType (1.0f));
    }

    const double rate = owner.soundRate();
    std::vector<float> across;
    for (float x = left; x < right; x += 2.0f)
        across.push_back (x);
    across.push_back (right);
    for (const auto& band : settings.bands)
        for (const float beside : { -1.0f, -0.5f, 0.0f, 0.5f, 1.0f })
            if (const float x = xOf (band.frequency) + beside; band.on && x > left && x < right)
                across.push_back (x);
    std::sort (across.begin(), across.end());
    const auto trace = [&] (const ekaterina::EqSettings& s)
    {
        const ekaterina::EqCurve curve (s, rate);
        juce::Path p;
        for (const float x : across)
        {
            const juce::Point<float> at { x, juce::jlimit (top - 4.0f, bottom + 4.0f, yOf (float (curve.decibels (double (hzAt (x)))))) };
            x <= left ? p.startNewSubPath (at) : p.lineTo (at);
        }
        return p;
    };
    const auto ink = [&] (float alpha) { return lit ? theme::ink (*this, screen, accent, alpha) : juce::FillType (look::line.brighter (0.35f).withMultipliedAlpha (alpha)); };
    {
        const juce::Graphics::ScopedSaveState saved (g);
        g.reduceClipRegion (screen.toNearestInt());
        auto own = settings;
        own.level = 0.0f;
        for (int b = 0; b < bandCount; ++b)
            own.bands[size_t (b)].on = b == chosen && settings.bands[size_t (b)].on;
        auto lone = trace (own);
        lone.lineTo (right, yOf (0.0f));
        lone.lineTo (left, yOf (0.0f));
        lone.closeSubPath();
        g.setFillType (ink (0.16f));
        g.fillPath (lone);
        const auto curve = trace (settings);
        const auto stroke = [&] (float thick, float alpha)
        {
            g.setFillType (ink (alpha));
            g.strokePath (curve, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };
        if (lit && light > 0.01f)
            for (const auto& [thick, alpha] : std::initializer_list<std::pair<float, float>> { { 13.0f, 0.05f }, { 8.5f, 0.08f }, { 5.0f, 0.15f } })
                stroke (thick, alpha * light);
        stroke (2.0f + 0.3f * light, 1.0f);
    }

    const auto dot = [&g] (juce::Point<float> at, float radius) { g.fillEllipse (juce::Rectangle<float> (2.0f * radius, 2.0f * radius).withCentre (at)); };
    const auto ring = [&g] (juce::Point<float> at, float radius, float thick) { g.drawEllipse (juce::Rectangle<float> (2.0f * radius, 2.0f * radius).withCentre (at), thick); };
    const auto drawBand = [&] (int b)
    {
        const auto at = placeOf (b);
        const float radius = b == hovered || b == held ? 7.0f : 6.0f;
        const auto colour = lit ? theme::at (*this, at, accent) : look::quiet;
        g.setColour (look::panel);
        dot (at, radius + 1.5f);
        g.setColour (colour);
        if (settings.bands[size_t (b)].on)
            dot (at, radius);
        else
            ring (at, radius - 0.8f, 1.6f);
        if (b == chosen)
        {
            g.setColour (look::text);
            ring (at, radius + 3.0f, 1.6f);
        }
    };
    for (int b = 0; b < bandCount; ++b)
        if (b != chosen)
            drawBand (b);
    drawBand (chosen);

    if (const int band = held >= 0 ? held : hovered; band >= 0)
    {
        const auto at = placeOf (band);
        const auto box = juce::Rectangle<float> (134.0f, 22.0f).withPosition (juce::jlimit (left, right - 134.0f, at.x - 67.0f), at.y - 38.0f < top ? at.y + 16.0f : at.y - 38.0f);
        g.setColour (juce::Colour (0xff332c39));
        g.fillRoundedRectangle (box, 6.0f);
        g.setColour (look::text);
        g.setFont (look::font (13.0f));
        g.drawText (reading (band), box, juce::Justification::centred);
    }
}

EqPanel::EqPanel (Processor& p)
    : Panel (p, "EQ"),
      graph (p),
      power (knobParameter (p, "eq"))
{
    addAndMakeVisible (graph);
    addAndMakeVisible (presets);
    presets.setTitle ("EQ presets");
    presets.fill = [this] (juce::PopupMenu& menu)
    {
        int id = 1;
        for (const auto& preset : EqPreset::all())
        {
            if (id == 3)
                menu.addSeparator();
            menu.addItem (id++, preset.name, true, preset.isIn (owner));
        }
        menu.addSeparator();
        menu.addItem (id, "Flat");
    };
    presets.chosen = [this] (int id)
    {
        const auto& all = EqPreset::all();
        if (id <= int (all.size()))
        {
            all[size_t (id - 1)].apply (owner);
            graph.choose (all[size_t (id - 1)].mainBand());
        }
        else
            EqPreset::flatten (owner);
        advance (0.0f);
    };
    for (int b = 0; b < bandCount; ++b)
    {
        const auto at = size_t (b);
        addSwitch (bandId (b, "On"), "On");
        frequencies[at] = &addKnob (bandId (b, "Freq"), "Frequency");
        if (isLowOrHighCut (b))
            heights[at] = &addChoice (bandId (b, "Slope"), int (ekaterina::EqPlan::cutSteps));
        else
            heights[at] = &addKnob (bandId (b, "Gain"), "Gain");
        widths[at] = &addKnob (bandId (b, "Q"), isBell (b) ? "Width" : "Resonance");
        if (isBell (b))
            widths[at]->turnRound();
    }
    addKnob ("eqLevel", "Output");
    showBand();
}

void EqPanel::showBand()
{
    shown = graph.chosenBand();
    for (int b = 0; b < bandCount; ++b)
    {
        const auto at = size_t (b);
        for (juce::Component* c : { static_cast<juce::Component*> (switches[at].get()), static_cast<juce::Component*> (frequencies[at]), heights[at], static_cast<juce::Component*> (widths[at]) })
            c->setVisible (b == shown);
    }
    repaint();
}

/** What is not heard looks asleep. */
void EqPanel::dim()
{
    const bool isOn = power.getValue() > 0.5f;
    const bool bandOn = isOn && owner.knob (bandId (shown, "On")) > 0.5f;
    const auto at = size_t (shown);
    for (juce::Component* c : { static_cast<juce::Component*> (frequencies[at]), heights[at], static_cast<juce::Component*> (widths[at]) })
        if (auto* knob = dynamic_cast<Knob*> (c))
            knob->setDimmed (! bandOn);
    knobs.back()->setDimmed (! isOn);
}

void EqPanel::resized()
{
    graph.setBounds (8, headerHeight + 6, getWidth() - 16, getHeight() - headerHeight - 6 - 116);
    presets.setBounds (54, 9, 150, 25);
    const int row = getHeight() - 104;
    for (int b = 0; b < bandCount; ++b)
    {
        const auto at = size_t (b);
        switches[at]->setBounds (18, row + 46, 56, 26);
        frequencies[at]->setBounds (170, row, 84, 94);
        heights[at]->setBounds (isLowOrHighCut (b) ? juce::Rectangle<int> (274, row + 29, 108, 25) : juce::Rectangle<int> (286, row, 84, 94));
        widths[at]->setBounds (402, row, 84, 94);
    }
    knobs.back()->setBounds (getWidth() - 100, row, 84, 94);
}

void EqPanel::advance (float seconds)
{
    Panel::advance (seconds);
    graph.setAccent (accent);
    presets.setAccent (accent);
    graph.follow (seconds);
    const auto& all = EqPreset::all();
    const auto now = std::find_if (all.begin(), all.end(), [this] (const auto& preset) { return preset.isIn (owner); });
    presets.setText (now != all.end() ? now->name : "Presets", now == all.end());
    if (shown != graph.chosenBand())
        showBand();
    dim();
    if (const bool isOn = power.getValue() > 0.5f; isOn != wasOn)
    {
        wasOn = isOn;
        repaint();
    }
}

void EqPanel::mouseMove (const juce::MouseEvent& e)
{
    setMouseCursor (e.y < headerHeight ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void EqPanel::mouseUp (const juce::MouseEvent& e)
{
    if (e.getMouseDownY() < headerHeight)
        setWithGesture (power, power.getValue() > 0.5f ? 0.0f : 1.0f);
    advance (0.0f);
}

void EqPanel::paint (juce::Graphics& g)
{
    Panel::paint (g);
    paintPower (g, *this, power.getValue() > 0.5f, accent);
    g.setColour (look::quiet);
    g.setFont (look::font (12.0f));
    g.drawText ("Drag a point, all the way down to mute. Double-click to add one or switch it off. Scroll for its width.", 218, 10, getWidth() - 270, 22, juce::Justification::centredLeft);
    g.setColour (look::text);
    g.setFont (look::font (15.5f, true));
    g.drawText (bandNames[size_t (std::max (0, shown))], 18, getHeight() - 86, 130, 22, juce::Justification::centredLeft);
}

EqPage::EqPage (Processor& p) { add<EqPanel> (p); }

void EqPage::resized() { panels[0]->setBounds (getLocalBounds()); }
