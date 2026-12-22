#include "Eclipse.h"

#include "Widgets.h"

#include <cmath>

namespace
{
constexpr float turn = juce::MathConstants<float>::twoPi;
}

Eclipse::Eclipse()
{
    for (int i = 0; i <= falloff; ++i)
        decay[size_t (i)] = i == falloff ? 0.0f : std::exp (-float (i) * 9.0f / float (falloff));
    setInterceptsMouseClicks (false, true);
}

float Eclipse::angleOf (int note) noexcept
{
    const float place = juce::jlimit (0.0f, 1.0f, float (note - 24) / 80.0f);
    return turn * (0.375f + 0.75f * place);
}

void Eclipse::strike (int note, float velocity)
{
    glow[size_t (note & 127)] = std::max (glow[size_t (note & 127)], 0.45f + 0.85f * velocity);
    ripples[nextRipple] = { 0.0f, 0.25f + 0.55f * velocity };
    nextRipple = (nextRipple + 1) % ripples.size();
}

void Eclipse::advance (float seconds, float level, float pump, juce::Colour accent)
{
    time += seconds;
    colour = accent;
    loudness += (level > loudness ? 0.35f : 0.06f) * (level - loudness);
    duck = pump;
    moving = loudness > 0.004f;
    for (size_t n = 0; n < glow.size(); ++n)
    {
        const float target = 0.62f * held[n];
        glow[n] += (target > glow[n] ? 0.4f : std::min (1.0f, 2.4f * seconds)) * (target - glow[n]);
        moving = moving || glow[n] > 0.01f;
    }
    for (auto& r : ripples)
    {
        r.radius += 0.85f * seconds;
        r.strength *= std::exp (-1.9f * seconds);
        moving = moving || r.strength > 0.01f;
    }
    for (int i = 0; i < angles; ++i)
    {
        const float a = turn * float (i) / float (angles);
        const float slow = std::sin (2.0f * a + 0.21f * time) + 0.8f * std::sin (3.0f * a - 0.33f * time + 1.7f) + 0.6f * std::sin (5.0f * a + 0.47f * time + 0.6f);
        const float fine = std::sin (19.0f * a + 0.9f * std::sin (4.0f * a + 0.3f * time) - 0.4f * time) * std::sin (31.0f * a + 0.27f * time);
        const float hair = std::sin (67.0f * a + 2.0f * std::sin (7.0f * a - 0.2f * time)) * std::sin (43.0f * a - 0.35f * time);
        height[size_t (i)] = (0.34f + 0.055f * slow + 0.75f * loudness) * (1.0f + 0.13f * fine + 0.09f * hair);
        ring[size_t (i)] = 0.62f + 0.1f * slow + 0.8f * loudness;
    }
    for (int note = 0; note < 128; ++note)
    {
        const float amount = glow[size_t (note)];
        if (amount < 0.004f)
            continue;
        const int centre = int (angleOf (note) / turn * float (angles));
        constexpr int reach = 90;
        for (int d = -reach; d <= reach; ++d)
        {
            const auto i = size_t ((centre + d + 2 * angles) % angles);
            const float x = float (d) / 26.0f;
            const float bump = amount * std::exp (-x * x);
            height[i] += 0.95f * bump * (0.88f + 0.12f * std::sin (0.9f * float (d) + 5.0f * time));
            ring[i] += 1.5f * bump;
        }
    }
    shade();
    repaint();
}

void Eclipse::resized()
{
    const int w = std::max (8, int (float (getWidth()) * scale));
    const int h = std::max (8, int (float (getHeight()) * scale));
    image = juce::Image (juce::Image::RGB, w, h, true, juce::SoftwareImageType());
    radius.resize (size_t (w * h));
    direction.resize (size_t (w * h));
    fade.resize (size_t (w * h));
    const float cx = 0.5f * float (w);
    const float cy = 0.5f * float (h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const float dx = float (x) + 0.5f - cx;
            const float dy = float (y) + 0.5f - cy;
            const auto i = size_t (y * w + x);
            radius[i] = std::sqrt (dx * dx + dy * dy) / (discRadius * scale) - 1.0f;
            float a = std::atan2 (dy, dx);
            if (a < 0.0f)
                a += turn;
            direction[i] = uint16_t (int (a / turn * float (angles)) % angles);
            const float ex = std::min (1.0f, (cx - std::abs (dx)) / (0.3f * cx));
            const float ey = std::min (1.0f, (cy - std::abs (dy)) / (0.28f * cy));
            fade[i] = ex * ex * (3.0f - 2.0f * ex) * ey * ey * (3.0f - 2.0f * ey);
        }
    shade();
}

void Eclipse::shade()
{
    if (image.isNull())
        return;
    const auto fall = [this] (float x) { return x >= 9.0f ? 0.0f : decay[size_t (std::max (0.0f, x) * (float (falloff) / 9.0f))]; };
    const float red = colour.getFloatRed();
    const float green = colour.getFloatGreen();
    const float blue = colour.getFloatBlue();
    const float gain = 0.35f + 0.65f * duck;
    juce::Image::BitmapData pixels (image, juce::Image::BitmapData::writeOnly);
    const int w = image.getWidth();
    for (int y = 0; y < image.getHeight(); ++y)
    {
        auto* line = pixels.getLinePointer (y);
        for (int x = 0; x < w; ++x)
        {
            const auto i = size_t (y * w + x);
            const float r = radius[i] < 0.0f && radius[i] > -0.05f ? 0.0f : radius[i];
            const size_t a = direction[i];
            float light = 0.0f;
            float core = 0.0f;
            if (r >= 0.0f)
            {
                const float h = height[a];
                light = 0.95f * h * fall (r / (0.07f + 0.62f * h)) + 0.34f * h * fall (r / (0.5f + 0.9f * h));
                core = ring[a] * fall (r * 26.0f);
                for (const auto& ripple : ripples)
                    if (ripple.strength > 0.01f)
                    {
                        const float d = (r - ripple.radius) * 9.0f;
                        light += 0.17f * ripple.strength * fall (d * d);
                    }
            }
            else
                light = 0.22f * ring[a] * fall (-r * 24.0f) + 0.035f * height[a] * fall (-r * 2.5f);
            light *= gain * fade[i];
            core *= gain;
            grain = grain * 1664525u + 1013904223u;
            const float noise = float (grain >> 24) / 255.0f;
            const auto tone = [&] (float base, float channel, float white) -> juce::uint8
            {
                const float v = channel * channel * (1.15f * light + 0.8f * core) + white * core * 0.34f + 0.1f * white * light * light;
                return juce::uint8 (juce::jlimit (0.0f, 255.0f, base + 255.0f * (1.0f - fall (1.35f * v)) + noise));
            };
            auto* p = reinterpret_cast<juce::PixelRGB*> (line + x * pixels.pixelStride);
            p->setARGB (255, tone (look::backgroundRed, red, 1.0f), tone (look::backgroundGreen, green, 0.94f), tone (look::backgroundBlue, blue, 0.86f));
        }
    }
}

void Eclipse::paint (juce::Graphics& g)
{
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.drawImage (image, getLocalBounds().toFloat());
    const auto disc = juce::Rectangle<float> (2.0f * discRadius, 2.0f * discRadius).withCentre (getLocalBounds().toFloat().getCentre());
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff08060a), disc.getCentreX(), disc.getCentreY(),
                                             look::background.interpolatedWith (colour, 0.1f), disc.getCentreX(), disc.getY(), true));
    g.fillEllipse (disc);
    g.setColour (colour.interpolatedWith (juce::Colours::white, 0.55f).withAlpha (0.55f));
    g.drawEllipse (disc, 1.2f);
}
