#include "Steps.h"

#include "Processor.h"

#include <algorithm>
#include <cmath>

namespace
{
using List = std::vector<float>;

const List times { 0.001f, 0.002f, 0.003f, 0.005f, 0.0075f, 0.01f, 0.015f, 0.02f, 0.03f, 0.05f, 0.075f, 0.1f, 0.15f, 0.2f, 0.3f, 0.4f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 5.0f, 7.5f, 10.0f, 15.0f, 20.0f };
const List timeMarks { 0.001f, 0.002f, 0.005f, 0.01f, 0.02f, 0.05f, 0.1f, 0.2f, 0.5f, 1.0f, 2.0f, 5.0f, 10.0f, 20.0f };
const List levels { -48.0f, -42.0f, -36.0f, -30.0f, -24.0f, -21.0f, -18.0f, -15.0f, -12.0f, -10.0f, -8.0f, -7.0f, -6.0f, -5.0f, -4.0f, -3.0f, -2.0f, -1.0f, 0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 8.0f, 10.0f, 12.0f };
const List pitches { 40.0f, 50.0f, 60.0f, 80.0f, 100.0f, 120.0f, 150.0f, 200.0f, 250.0f, 300.0f, 400.0f, 500.0f, 600.0f, 700.0f, 800.0f, 900.0f, 1000.0f, 1200.0f, 1500.0f, 2000.0f, 2500.0f, 3000.0f, 4000.0f, 5000.0f, 6000.0f, 7000.0f, 8000.0f, 10000.0f, 12000.0f, 15000.0f, 18000.0f, 20000.0f };
const List widePitches { 20.0f, 25.0f, 30.0f, 35.0f, 40.0f, 50.0f, 60.0f, 70.0f, 80.0f, 100.0f, 120.0f, 150.0f, 175.0f, 200.0f, 250.0f, 300.0f, 350.0f, 400.0f, 500.0f, 600.0f, 700.0f, 800.0f, 1000.0f, 1200.0f, 1500.0f, 2000.0f, 2500.0f, 3000.0f, 3500.0f, 4000.0f, 5000.0f, 6000.0f, 7000.0f, 8000.0f, 10000.0f, 12000.0f, 14000.0f, 16000.0f, 20000.0f };
const List gains { -30.0f, -29.0f, -28.0f, -27.0f, -24.0f, -21.0f, -18.0f, -15.0f, -12.0f, -10.0f, -8.0f, -6.0f, -5.0f, -4.0f, -3.0f, -2.5f, -2.0f, -1.5f, -1.0f, -0.5f, 0.0f, 0.5f, 1.0f, 1.5f, 2.0f, 2.5f, 3.0f, 4.0f, 5.0f, 6.0f, 8.0f, 10.0f, 12.0f, 15.0f, 18.0f, 21.0f, 24.0f, 27.0f, 30.0f };
const List rates { 0.02f, 0.03f, 0.05f, 0.075f, 0.1f, 0.15f, 0.2f, 0.25f, 0.3f, 0.4f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 8.0f, 10.0f, 12.0f, 15.0f, 20.0f };

List every (float from, float to, float step)
{
    List list;
    for (int i = 0; i <= juce::roundToInt ((to - from) / step); ++i)
        list.push_back (from + float (i) * step);
    return list;
}

List scaled (const List& list, float factor)
{
    List out;
    for (const float v : list)
        out.push_back (v * factor);
    return out;
}

Steps choose (const juce::String& id, const juce::String& unit, float low, float high, bool whole)
{
    if (whole)
        return { every (low, high, 1.0f), every (low, high, high - low > 14.0f ? 2.0f : 1.0f) };
    if (id == "attack")
        return { scaled (times, 1000.0f), scaled (timeMarks, 1000.0f) };
    if (id == "vocalFormant" || id == "air")
        return { every (low, high, 1.0f), every (low, high, 2.0f) };
    if (id == "vocalSpeed")
        return { { 0.25f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f, 0.75f, 0.8f, 0.9f, 1.0f, 1.1f, 1.2f, 1.25f, 1.3f, 1.4f, 1.5f, 1.6f, 1.75f, 2.0f }, { 0.25f, 0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 2.0f } };
    if (id == "vocalSwing")
        return { every (low, high, 0.02f), every (low, high, 0.1f) };
    if (id == "lfo1Fade" || id == "lfo2Fade")
        return { every (low, high, 0.25f), every (low, high, 0.5f) };
    if (id == "glide")
        return { { 0.0f, 0.01f, 0.02f, 0.03f, 0.05f, 0.075f, 0.1f, 0.15f, 0.2f, 0.25f, 0.3f, 0.4f, 0.5f, 0.75f, 1.0f, 1.25f, 1.5f }, every (low, high, 0.25f) };
    if (id.startsWith ("eq") && unit == "dB")
        return { gains, every (low, high, 6.0f) };
    if (id.startsWith ("eq") && unit == "Hz")
        return { widePitches, { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f } };
    if (id.startsWith ("eq") && id.endsWith ("Q"))
        return { { 0.3f, 0.4f, 0.5f, 0.6f, 0.7071f, 0.85f, 1.0f, 1.2f, 1.4f, 1.7f, 2.0f, 2.5f, 3.0f, 4.0f, 5.0f, 6.0f, 8.0f, 10.0f, 12.0f, 16.0f, 20.0f, 25.0f, 30.0f, 40.0f }, { 0.5f, 1.0f, 2.0f, 4.0f, 8.0f, 16.0f, 40.0f } };
    if (unit == "dB" || id == "vocalLevel")
        return { levels, { -48.0f, -36.0f, -24.0f, -12.0f, -6.0f, 0.0f, 6.0f, 12.0f } };
    if (unit == "s" || id == "vocalAttack" || id == "vocalRelease")
        return { times, timeMarks };
    if (id == "lfo1Rate" || id == "lfo2Rate")
        return { rates, { 0.02f, 0.05f, 0.1f, 0.2f, 0.5f, 1.0f, 2.0f, 5.0f, 10.0f, 20.0f } };
    if (unit == "Hz")
        return { pitches, { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f } };
    return { every (low, high, 0.05f), every (low, high, high - low > 1.0f ? 0.2f : 0.1f) };
}

List inside (const List& list, float low, float high, bool withEnds)
{
    List out;
    const float slack = 1.0e-4f * (high - low);
    if (withEnds)
        out.push_back (low);
    for (const float v : list)
        if (v > low + slack && v < high - slack)
            out.push_back (v);
        else if (! withEnds && std::abs (v - juce::jlimit (low, high, v)) <= slack)
            out.push_back (juce::jlimit (low, high, v));
    if (withEnds)
        out.push_back (high);
    return out;
}
}

Steps Steps::of (const juce::RangedAudioParameter& p)
{
    const auto& range = p.getNormalisableRange();
    juce::String unit;
    bool whole = false;
    for (const auto& d : ekaterina::parameterDescriptions)
        if (p.paramID == d.id)
        {
            unit = d.unit;
            whole = d.stepped;
        }
    for (const auto& d : ekaterina::vocalDescriptions)
        if (p.paramID == d.id)
            whole = d.stepped;
    for (const auto& d : ekaterina::moveDescriptions)
        if (p.paramID == d.id)
            whole = d.stepped;
    const auto wanted = choose (p.paramID, unit, range.start, range.end, whole);
    return { inside (wanted.values, range.start, range.end, true), inside (wanted.marks, range.start, range.end, false) };
}

double Steps::placeOf (const Steps& steps, const juce::RangedAudioParameter& p, float value)
{
    const auto& list = steps.values;
    const auto position = [&p] (float v) { return double (p.convertTo0to1 (v)); };
    const double now = position (value);
    size_t i = 0;
    while (i + 2 < list.size() && now > position (list[i + 1]))
        ++i;
    const double from = position (list[i]);
    const double to = position (list[i + 1]);
    return juce::jlimit (0.0, double (list.size() - 1), double (i) + (now - from) / (to - from));
}
