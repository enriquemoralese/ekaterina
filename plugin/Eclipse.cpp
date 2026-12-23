#include "Eclipse.h"

#include "Widgets.h"

#include <bit>
#include <cmath>

namespace
{
constexpr float turn = juce::MathConstants<float>::twoPi;

/** exp (-x) for x from 0 to 9, with no branches or tables so a whole row is worked out several points at a time. */
inline float fall (float x) noexcept
{
    const float power = 127.0f - 1.44269504f * std::min (x, 9.0f);
    const auto whole = int32_t (power);
    const float part = power - float (whole);
    return std::bit_cast<float> (whole << 23) * (1.0f + part * (0.69314718f + part * (0.24022651f + part * (0.05550411f + part * (0.00961813f + part * 0.00133336f)))));
}
}

Eclipse::Eclipse()
{
    for (auto& g : grain)
    {
        random = random * 1664525u + 1013904223u;
        g = float (random >> 24) / 255.0f;
    }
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

void Eclipse::catchUp()
{
    for (size_t n = 0; n < glow.size(); ++n)
        glow[n] = 0.62f * held[n];
    ripples.fill ({});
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
    image = juce::Image (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
    large = {};
    radius.resize (size_t (w * h));
    direction.resize (size_t (w * h));
    fade.resize (size_t (w * h));
    row.resize (size_t (w));
    const float cx = 0.5f * float (w);
    const float cy = 0.5f * float (h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const float dx = float (x) + 0.5f - cx;
            const float dy = float (y) + 0.5f - cy;
            const auto i = size_t (y * w + x);
            const float away = std::sqrt (dx * dx + dy * dy) / (discRadius * scale) - 1.0f;
            radius[i] = away < 0.0f && away > -0.05f ? 0.0f : away;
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

void Eclipse::enlarge (int across, int down)
{
    const bool fresh = large.isNull() || large.getWidth() != across || large.getHeight() != down;
    if (! fresh && ! stale)
        return;
    stale = false;
    const int from = image.getWidth();
    const int rows = image.getHeight();
    if (fresh)
    {
        large = juce::Image (juce::Image::ARGB, across, down, false, juce::SoftwareImageType());
        column.resize (size_t (across));
        share.resize (size_t (across));
        for (auto& line : wide)
            line.resize (size_t (4 * across));
        for (int x = 0; x < across; ++x)
        {
            const float at = juce::jlimit (0.0f, float (from) - 1.001f, (float (x) + 0.5f) * float (from) / float (across) - 0.5f);
            column[size_t (x)] = 4 * int (at);
            share[size_t (x)] = uint16_t (128.0f * (at - std::floor (at)));
        }
    }
    const juce::Image::BitmapData source (image, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData target (large, juce::Image::BitmapData::writeOnly);
    const auto widen = [&] (int y, std::vector<uint16_t>& line)
    {
        const auto* in = source.getLinePointer (y);
        auto* out = line.data();
        for (size_t x = 0; x < size_t (across); ++x)
        {
            const auto* p = in + column[x];
            const int t = share[x];
            for (int c = 0; c < 4; ++c)
                out[4 * x + size_t (c)] = uint16_t ((128 - t) * p[c] + t * p[c + 4]);
        }
    };
    int held0 = -1;
    int held1 = -1;
    for (int y = 0; y < down; ++y)
    {
        const float at = juce::jlimit (0.0f, float (rows) - 1.001f, (float (y) + 0.5f) * float (rows) / float (down) - 0.5f);
        const int top = int (at);
        const auto t = uint32_t (128.0f * (at - float (top)));
        if (held1 == top)
        {
            std::swap (wide[0], wide[1]);
            std::swap (held0, held1);
        }
        if (held0 != top)
            widen (held0 = top, wide[0]);
        if (held1 != top + 1)
            widen (held1 = top + 1, wide[1]);
        const auto* a = wide[0].data();
        const auto* b = wide[1].data();
        auto* out = target.getLinePointer (y);
        for (int i = 0; i < 4 * across; ++i)
            out[i] = juce::uint8 (((128u - t) * a[i] + t * b[i] + 8192u) >> 14);
    }
}

void Eclipse::shade()
{
    if (image.isNull())
        return;
    stale = true;
    const bool plain = theme::isPlain();
    const float gain = 0.35f + 0.65f * duck;
    juce::Image::BitmapData pixels (image, juce::Image::BitmapData::writeOnly);
    const int w = image.getWidth();
    constexpr int cell = 8;
    const auto columns = size_t (w / cell + 2);
    for (size_t i = 0; i < rays.size(); ++i)
    {
        const float h = height[i];
        rays[i] = { 0.95f * h, 1.0f / (0.07f + 0.62f * h), 0.34f * h, 1.0f / (0.5f + 0.9f * h), 0.035f * h, ring[i] };
    }
    const auto sample = [&] (std::vector<std::array<float, 3>>& colours, int line, bool background)
    {
        colours.resize (columns);
        for (size_t i = 0; i < columns; ++i)
        {
            const juce::Point<float> place (float (i) * float (cell) / scale, background ? 0.5f * float (look::canvasHeight) - float (getY()) : float (line) / scale);
            const auto c = background ? theme::lit (look::background, theme::at (*this, place, colour)) : theme::at (*this, place, colour);
            colours[i] = { c.getFloatRed(), c.getFloatGreen(), c.getFloatBlue() };
        }
    };
    const auto across = [&] (const std::vector<std::array<float, 3>>& colours, size_t channel, int x)
    {
        const auto left = size_t (x / cell);
        return colours[left][channel] + float (x % cell) / float (cell) * (colours[left + 1][channel] - colours[left][channel]);
    };
    const std::array<float, 3> accent { colour.getFloatRed(), colour.getFloatGreen(), colour.getFloatBlue() };
    const std::array<float, 3> dark { look::backgroundRed, look::backgroundGreen, look::backgroundBlue };
    if (! plain)
    {
        sample (ground, 0, true);
        sample (below, 0, false);
    }
    for (size_t c = 0; c < 3; ++c)
        for (int x = 0; x < w; ++x)
        {
            row.tint[c][size_t (x)] = accent[c];
            row.base[c][size_t (x)] = plain ? dark[c] : 255.0f * across (ground, c, x);
        }
    for (int y = 0; y < image.getHeight(); ++y)
    {
        if (! plain)
        {
            if (y % cell == 0)
            {
                std::swap (above, below);
                sample (below, y + cell, false);
            }
            const float down = float (y % cell) / float (cell);
            for (size_t c = 0; c < 3; ++c)
                for (int x = 0; x < w; ++x)
                {
                    const float top = across (above, c, x);
                    row.tint[c][size_t (x)] = top + down * (across (below, c, x) - top);
                }
        }
        shadeRow (size_t (y) * size_t (w), size_t (w), gain);
        auto* line = reinterpret_cast<juce::PixelARGB*> (pixels.getLinePointer (y));
        for (int x = 0; x < w; ++x)
            line[x].setARGB (255, row.shown[0][size_t (x)], row.shown[1][size_t (x)], row.shown[2][size_t (x)]);
    }
}

void Eclipse::shadeRow (size_t first, size_t count, float gain)
{
    const float* const away = radius.data() + first;
    const float* const edge = fade.data() + first;
    const uint16_t* const towards = direction.data() + first;
    float* const light = row.light.data();
    float* const core = row.core.data();
    for (size_t x = 0; x < count; ++x)
    {
        const auto& ray = rays[towards[x]];
        for (size_t part = 0; part < ray.size(); ++part)
            row.ray[part][x] = ray[part];
    }
    const float* const nearGain = row.ray[0].data();
    const float* const nearScale = row.ray[1].data();
    const float* const farGain = row.ray[2].data();
    const float* const farScale = row.ray[3].data();
    const float* const inner = row.ray[4].data();
    const float* const rim = row.ray[5].data();
    for (size_t x = 0; x < count; ++x)
    {
        const float r = away[x];
        const float out = std::max (r, 0.0f);
        const float in = std::max (-r, 0.0f);
        const float outside = nearGain[x] * fall (out * nearScale[x]) + farGain[x] * fall (out * farScale[x]);
        const float inside = 0.22f * rim[x] * fall (in * 24.0f) + inner[x] * fall (in * 2.5f);
        light[x] = r < 0.0f ? inside : outside;
        core[x] = r < 0.0f ? 0.0f : rim[x] * fall (out * 26.0f);
    }
    for (const auto& ripple : ripples)
        if (ripple.strength > 0.01f)
            for (size_t x = 0; x < count; ++x)
            {
                const float d = (away[x] - ripple.radius) * 9.0f;
                light[x] += away[x] < 0.0f ? 0.0f : 0.17f * ripple.strength * fall (d * d);
            }
    for (size_t x = 0; x < count; ++x)
    {
        light[x] *= gain * edge[x];
        core[x] *= gain;
    }
    random = random * 1664525u + 1013904223u;
    const float* const noise = grain.data() + (random >> 20);
    constexpr std::array<float, 3> white { 1.0f, 0.94f, 0.86f };
    for (size_t c = 0; c < 3; ++c)
    {
        const float* const tint = row.tint[c].data();
        const float* const base = row.base[c].data();
        juce::uint8* const shown = row.shown[c].data();
        const float bright = white[c];
        for (size_t x = 0; x < count; ++x)
        {
            const float v = tint[x] * tint[x] * (1.15f * light[x] + 0.8f * core[x]) + bright * core[x] * 0.34f + 0.1f * bright * light[x] * light[x];
            shown[x] = juce::uint8 (std::min (255.0f, base[x] + 255.0f * (1.0f - fall (1.35f * v)) + noise[x]));
        }
    }
}

void Eclipse::paint (juce::Graphics& g)
{
    const float pixels = g.getInternalContext().getPhysicalPixelScaleFactor();
    enlarge (std::max (8, juce::roundToInt (pixels * float (getWidth()))), std::max (8, juce::roundToInt (pixels * float (getHeight()))));
    g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
    g.drawImage (large, getLocalBounds().toFloat());
    const auto disc = juce::Rectangle<float> (2.0f * discRadius, 2.0f * discRadius).withCentre (getLocalBounds().toFloat().getCentre());
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff08060a), disc.getCentreX(), disc.getCentreY(),
                                             look::background.interpolatedWith (theme::at (*this, disc.getCentre(), colour), 0.1f), disc.getCentreX(), disc.getY(), true));
    g.fillEllipse (disc);
    g.setFillType (theme::ink (*this, disc, colour, 0.55f, [] (juce::Colour c) { return c.interpolatedWith (juce::Colours::white, 0.55f); }));
    g.drawEllipse (disc, 1.2f);
}
