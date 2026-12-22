#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <vector>

class Eclipse final : public juce::Component
{
public:
    static constexpr float discRadius = 124.0f;

    Eclipse();

    void strike (int note, float velocity);
    void hold (int note, float level) { held[size_t (note & 127)] = level; }
    void advance (float seconds, float level, float pump, juce::Colour accent);
    bool isMoving() const noexcept { return moving; }

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    static constexpr int angles = 1024;
    static constexpr int falloff = 2048;
    static constexpr float scale = 0.5f;

    struct Ripple
    {
        float radius = 0.0f;
        float strength = 0.0f;
    };

    static float angleOf (int note) noexcept;
    void shade();

    juce::Image image;
    std::vector<float> radius;
    std::vector<uint16_t> direction;
    std::vector<float> fade;
    std::array<float, falloff + 1> decay {};
    std::array<float, 128> held {};
    std::array<float, 128> glow {};
    std::array<float, angles> height {};
    std::array<float, angles> ring {};
    std::array<Ripple, 8> ripples {};
    size_t nextRipple = 0;
    juce::Colour colour { 0xffe3a869 };
    float time = 0.0f;
    float loudness = 0.0f;
    float duck = 1.0f;
    uint32_t grain = 1u;
    bool moving = true;
};
