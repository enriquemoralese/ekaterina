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
    /** Forgets the lights of notes played while it was out of sight. */
    void catchUp();
    bool isMoving() const noexcept { return moving; }

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    static constexpr int angles = 1024;
    static constexpr float scale = 0.5f;

    struct Ripple
    {
        float radius = 0.0f;
        float strength = 0.0f;
    };

    /** What every point in one direction shares: near gain and reach, far gain and reach, light inside the disc, rim. */
    using Ray = std::array<float, 6>;

    struct Row
    {
        std::array<std::vector<float>, 6> ray;
        std::vector<float> light, core;
        std::array<std::vector<float>, 3> tint, base;
        std::array<std::vector<juce::uint8>, 3> shown;

        void resize (size_t width)
        {
            for (auto& v : ray)
                v.resize (width);
            for (auto* v : { &light, &core, &tint[0], &tint[1], &tint[2], &base[0], &base[1], &base[2] })
                v->resize (width);
            for (auto& v : shown)
                v.resize (width);
        }
    };

    static float angleOf (int note) noexcept;
    void shade();
    void shadeRow (size_t first, size_t count, float gain);
    /** Brings the picture to the exact pixels of the screen. The system does the same some twenty times slower. */
    void enlarge (int across, int down);

    juce::Image image;
    juce::Image large;
    bool stale = true;
    std::vector<int> column;
    std::vector<uint16_t> share;
    std::array<std::vector<uint16_t>, 2> wide;
    std::vector<float> radius;
    std::vector<uint16_t> direction;
    std::vector<float> fade;
    Row row;
    std::array<float, 8192> grain {};
    std::array<float, 128> held {};
    std::array<float, 128> glow {};
    std::array<float, angles> height {};
    std::array<float, angles> ring {};
    std::array<Ray, angles> rays {};
    std::vector<std::array<float, 3>> above, below, ground;
    std::array<Ripple, 8> ripples {};
    size_t nextRipple = 0;
    juce::Colour colour { 0xffe3a869 };
    float time = 0.0f;
    float loudness = 0.0f;
    float duck = 1.0f;
    uint32_t random = 1u;
    bool moving = true;
};
