#pragma once

#include "Engine.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace ekaterina
{
/** A second sound with its own effects, played by the same notes and joined to the first under one limiter. The plugin and the renderer share it. */
class Blend
{
public:
    static constexpr size_t eventRoom = 8192;

    void prepare (double sampleRate, size_t room)
    {
        second.prepare (sampleRate);
        limiter.prepare (sampleRate);
        left.assign (room, 0.0f);
        right.assign (room, 0.0f);
        events.reserve (eventRoom);
    }

    void process (const Engine& first, float* outLeft, float* outRight, int numSamples, const MidiEvent* list, size_t count, bool on) noexcept
    {
        if (! on && second.programInUse() == nullptr)
        {
            resting = true;
            return;
        }
        if (std::exchange (resting, false))
            second.adoptControllers (first);

        for (const auto id : { &Parameters::volume, &Parameters::dynamics, &Parameters::bendRange })
            (second.parameters.*id).store ((first.parameters.*id).load (std::memory_order_relaxed), std::memory_order_relaxed);
        for (const auto e : { Extra::glide, Extra::voiceMode, Extra::mpe, Extra::human, Extra::halfTime, Extra::halfTimeLength })
            second.parameters.extra[size_t (e)].store (first.parameters.get (e), std::memory_order_relaxed);
        for (size_t e = size_t (Extra::eq); e < size_t (Extra::eq) + eqKnobCount; ++e)
            second.parameters.extra[e].store (first.parameters.extra[e].load (std::memory_order_relaxed), std::memory_order_relaxed);
        const float goal = on ? first.parameters.get (Extra::blend) : 0.0f;
        const int wanted = 12 * int (std::lround (first.parameters.get (Extra::blendOctave)));
        size_t next = 0;
        for (int done = 0; done < numSamples;)
        {
            const int chunk = std::min (numSamples - done, int (left.size()));
            events.clear();
            if (wanted != shift)
            {
                events.push_back ({ 0, 0xB0, 123, 0 });
                shift = wanted;
            }
            while (next < count && (list[next].sample < done + chunk || done + chunk >= numSamples))
            {
                auto e = list[next++];
                e.sample = std::max (0, e.sample - done);
                const int type = e.status & 0xF0;
                if (type == 0x80 || type == 0x90 || type == 0xA0)
                {
                    const int note = e.data1 + wanted;
                    if (note < 0 || note > 127)
                        continue;
                    e.data1 = uint8_t (note);
                }
                if (events.size() < events.capacity())
                    events.push_back (e);
            }
            second.process (left.data(), right.data(), chunk, events.data(), int (events.size()));
            const float step = (goal - gain) / float (chunk);
            for (int i = 0; i < chunk; ++i)
            {
                gain += step;
                outLeft[done + i] += gain * left[size_t (i)];
                outRight[done + i] += gain * right[size_t (i)];
                limiter.process (outLeft[done + i], outRight[done + i]);
            }
            gain = goal;
            done += chunk;
        }
    }

    Engine second;

private:
    Limiter limiter;
    std::vector<float> left;
    std::vector<float> right;
    std::vector<MidiEvent> events;
    int shift = 0;
    float gain = 0.0f;
    bool resting = true;
};
}
